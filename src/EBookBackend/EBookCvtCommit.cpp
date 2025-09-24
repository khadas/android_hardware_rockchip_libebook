/****************************************************************************
 *
 *    CopyiRight_ (c) 2023 by Rockchip Corp.  All iRight_s reserved.
 *
 *    The material in this file is confidential and contains trade secrets
 *    of Rockchip Corporation. This is proprietary information owned by
 *    Rockchip Corporation. No part of this work may be disclosed,
 *    reproduced, copied, transmitted, or used in any way for any purpose,
 *    without the express written permission of Rockchip Corporation.
 *
 *****************************************************************************/
#define ATRACE_TAG ATRACE_TAG_GRAPHICS
#define LOG_TAG    "EBookCommit"

#include <sw-sync/sync/sync.h>
#include <inttypes.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>
#include <sys/mman.h>
#include <math.h>
#include <linux/dma-buf.h>
#include <linux/dma-heap.h>

#include "EBookBackend/EBookBackend.h"
#include "EBookBackend/EBookCvtCommit.h"
#include "buffer/drm_fourcc.h"
#include "im2d.hpp"
#include "sw-sync/sw_sync.h"
#include "utils/utils.h"
#include "utils/Log.h"
#include "utils/Effect.h"
#include "EBookType.h"

#include <sys/ioctl.h>
#include <fcntl.h>
#include <arm_neon.h>

#define HAL_PRIORITY_URGENT_DISPLAY (-8)

#ifndef gettid
#define gettid() syscall(SYS_gettid)
#endif

#ifndef PROPERTY_VALUE_MAX
#define PROPERTY_VALUE_MAX 92
#endif

EBookCvtCommit::EBookCvtCommit()
	: Worker("EBookCvtCommit", HAL_PRIORITY_URGENT_DISPLAY),
	timeline_fd_(-1),
	iTimeline_(-1),
	iCurrentTimeline_(0),
	totalTime_(0),
	lastAvgCostTime_(0),
	avgCnt_(0),
	bSchedConfig_(false),
	mPtrY8CacheBQ_(std::make_shared<EBookBufferQueue>(2)),
	mPtrAbgr8888CacheBQ_(std::make_shared<EBookBufferQueue>(2)),
	mPtrC2PCacheBQ_(std::make_shared<EBookBufferQueue>(5))
{
	for (int i = 0; i < MaxRgaBuffers; i ++) {
		rgaBuffer_infos[i].index = i;
	}
}

EBookCvtCommit::~EBookCvtCommit() {
	munmap(ebc_buffer_base, EBOOK_FB_SIZE * 4);
	if (ebc_fd > 0) {
		close(ebc_fd);
		ebc_fd = -1;
	}

	rkcfa_deinit(rkcfa_ctx);
	pthread_mutex_destroy(&mDumpPropMutex_);
	Exit();
}

int EBookCvtCommit::Init(void)
{
	int ret = sw_sync_timeline_create();
	if (ret < 0)
	{
		EB_ALOGE("Failed to create sw sync timeline %d", ret);
		return ret;
	}
	timeline_fd_ = ret;
	iTimeline_ = 0;
	iCurrentTimeline_ = 0;

	ret = pthread_mutex_init(&mDumpPropMutex_, NULL);
	if (ret != 0) {
		EB_ALOGE("Failed to init dump prop mutex %d", ret);
		return ret;
	}

	ebc_fd = open("/dev/ebc", O_RDWR, 0);
	if (ebc_fd < 0) {
		EB_ALOGE("open /dev/ebc failed\n");
		return -1;
	}
	memset(&ebc_buf_info, 0x00, sizeof(struct ebc_buf_info_t));
	if (ioctl(ebc_fd, EBC_GET_BUFFER_INFO, &ebc_buf_info) != 0) {
		EB_ALOGE("EBC_GET_BUFFER_INFO failed\n");
		close(ebc_fd);
		return -1;
	}

	ebc_buffer_base = mmap(0, EBOOK_FB_SIZE * 4, PROT_READ | PROT_WRITE, MAP_SHARED, ebc_fd, 0);
	if (ebc_buffer_base == MAP_FAILED) {
		EB_ALOGE("Error mapping the ebc buffer (%s)\n", strerror(errno));
		close(ebc_fd);
		return -1;
	}

	snprintf(commit_buf_info.tid_name, 16, "libebook");

	if (ioctl(ebc_fd, EBC_GET_PREV_BUFFER, &commit_buf_info) != 0) {
		EB_ALOGE("EBC_GET_PREV_BUFFER failed\n");
		close(ebc_fd);
		return -1;
	}
	unsigned long vaddr_real = intptr_t(ebc_buffer_base);
	gray_pre_buffer = (int*)(vaddr_real + commit_buf_info.offset);
	gray_pre_fd = commit_buf_info.dma_buf_fd;
	gray_cur_buffer = gray_pre_buffer;
	gray_cur_fd = gray_pre_fd;

	if (ioctl(ebc_fd, EBC_GET_BUFFER, &commit_buf_info) != 0) {
		EB_ALOGE("EBC_GET_BUFFER failed\n");
		close(ebc_fd);
		return -1;
	}
	gray16_buffer = (int *)(vaddr_real + commit_buf_info.offset);
	gray16_fd = commit_buf_info.dma_buf_fd;

	ioctl(ebc_fd, EBC_GET_SUPPORT_REGAL, &ebc_support_regal);
	ioctl(ebc_fd, EBC_GET_NORMAL_REPAIR, &normal_support_repair);

	//init rkcfa
	ret = rkcfa_init(&rkcfa_ctx);
	if (ret) {
		EB_ALOGE("rkcfa_init error, ret = %d", ret);
		return -1;
	}

	memset(&rkcfa_para, 0, sizeof(rkcfa_para));
	ret = rkcfa_reset_params(&rkcfa_para);
	if (ret) {
		EB_ALOGE("rkcfa_reset_params error, ret = %d\n", ret);
		return -1;
	}

	// rkcfa invariant parameters
	rkcfa_para.nImgWid = ebc_buf_info.width;  // unit: pixel
	rkcfa_para.nImgHgt = ebc_buf_info.height;  // unit: pixel
	rkcfa_para.nDstWidStride = ebc_buf_info.width * 1;  // unit: byte,  x1 for gray buffer
	rkcfa_para.nDstHgtStride = ebc_buf_info.height;  // unit: pixel, no padding on the output buffer in this case
	rkcfa_para.nPrevWidStride = ebc_buf_info.width;
	rkcfa_para.nPrevHgtStride = ebc_buf_info.height;
	rkcfa_para.nPrevC2pWidStride = ebc_buf_info.width;
	rkcfa_para.nPrevC2pHgtStride = ebc_buf_info.height;
	rkcfa_para.nCurrC2pWidStride = ebc_buf_info.width;
	rkcfa_para.nCurrC2pHgtStride = ebc_buf_info.height;

	return InitWorker();
}

int EBookCvtCommit::GetEBookInfo(int *width, int *height, int *width_mm, int *height_mm)
{
	*width     = ebc_buf_info.width;
	*height    = ebc_buf_info.height;
	*width_mm  = ebc_buf_info.width_mm;
	*height_mm = ebc_buf_info.height_mm;

	return 0;
}
int EBookCvtCommit::SetEBookPowerMode(int power_mode)
{
	return set_ebc_power_mode(power_mode);
}

void EBookCvtCommit::Queue(std::shared_ptr<EBookBackendContext> abCtx)
{
	// ATRACE_CALL();

	iTimeline_++;
	EB_ALOGD_IF("FrameNo = %d", iTimeline_);
	abCtx->iFenceTimeline_ = iTimeline_;
	sprintf(cFenceName_, "EBook-%d", abCtx->iFenceTimeline_);
	int iFinishFence =
		sw_sync_fence_create(timeline_fd_, cFenceName_, abCtx->iFenceTimeline_);
	abCtx->ufCurrentFinishFence_.Set(iFinishFence);

	if (!is_drm_fourcc(abCtx->mNext_.mBufferInfo_.iFormat_)) {
		uint32_t origin_format = abCtx->mNext_.mBufferInfo_.iFormat_;
		abCtx->mNext_.mBufferInfo_.iFormat_ =
			lookup_fourcc_by_rga_format(get_format_from_android_hal(origin_format));
		EB_ALOGD_IF("fix format from 0x%x to 0x%x", origin_format,
			abCtx->mNext_.mBufferInfo_.iFormat_);
	}

	EB_ALOGD_IF("FrameNo=%d Creat Fence %s next-Buffer-Id=0x%" PRIx64
			" iFinishFence=%d refreshMode=%d onceFullRefresh=%s"
			" bIsSuspend_=%s bIsResume_=%s bIsPowerOff_=%s bIsPowerOn_=%s",
			abCtx->iFenceTimeline_, cFenceName_,
			abCtx->mNext_.mBufferInfo_.uBufferId_, iFinishFence,
			abCtx->mRefreshInfo_.mRefreshMode_,
			abCtx->mRefreshInfo_.bOnceFullRefresh_ ? "true" : "false",
			abCtx->mRefreshInfo_.bIsSuspend_ ? "true" : "false",
			abCtx->mRefreshInfo_.bIsResume_ ? "true" : "false",
			abCtx->mRefreshInfo_.bIsPowerOff_ ? "true" : "false",
			abCtx->mRefreshInfo_.bIsPowerOn_ ? "true" : "false");

	if (abCtx->mNext_.mAcquireFence_.get() > 0)
	{
		int ret = sync_wait(abCtx->mNext_.mAcquireFence_.get(), 1500);
		if (ret)
		{
			EB_ALOGE("Failed to wait for FrameNo=%d acquire %d/%d 1500ms",
						abCtx->iFenceTimeline_, abCtx->mNext_.mAcquireFence_.get(),
						ret);
			return;
		}
	}

	if (abCtx->mRefreshInfo_.mRefreshMode_ == EPD_RESET) {
		gray_pre_buffer = gray_cur_buffer;
		gray_pre_fd = gray_cur_fd;
		gray_cur_buffer = gray16_buffer;
		gray_cur_fd = gray16_fd;

		memset((void *)gray16_buffer, 0xf0, ebc_buf_info.width * ebc_buf_info.height);

		commit_buf_info.win_x1 = 0;
		commit_buf_info.win_x2 = ebc_buf_info.width;
		commit_buf_info.win_y1 = 0;
		commit_buf_info.win_y2 = ebc_buf_info.height;
		commit_buf_info.epd_mode = EPD_RESET;
		commit_buf_info.undroppable = 1;

		if (ioctl(ebc_fd, EBC_SEND_BUFFER, &commit_buf_info) != 0) {
			EB_ALOGE("EBC_SEND_BUFFER failed\n");
			return;
		}

		if (ioctl(ebc_fd, EBC_GET_BUFFER, &commit_buf_info) != 0) {
			EB_ALOGE("EBC_GET_BUFFER failed\n");
			return;
		}

		unsigned long vaddr_real = intptr_t(ebc_buffer_base);
		gray16_buffer = (int*)(vaddr_real + commit_buf_info.offset);
		gray16_fd = commit_buf_info.dma_buf_fd;

		return;
	} else {
		CacheBuffer(abCtx);
	}

	SignalFinishFence(abCtx);
}

void EBookCvtCommit::Routine()
{
	if (!bSchedConfig_)
	{
		bSchedConfig_ = true;
		setUtilMin(gettid(), EB_SCHED_UTIL_MIN);
	}

	FetchAndProcessBuffer();
}

int EBookCvtCommit::AllocRgaBuffer(std::shared_ptr<EBookBuffer> &dstBuffer, enum rga_buffer_type type, int width, int height, int32_t format)
{
	std::shared_ptr<EBookBufferQueue> mPtrCacheBQ;

	if (dstBuffer && dstBuffer->GetFourccFormat() == format &&
	    dstBuffer->GetWidth() == width && dstBuffer->GetHeight() == height)
		return 0;

	dstBuffer = NULL;

	if (type == RGA_BUFFER_C2P_CACHE) {
		mPtrCacheBQ = mPtrC2PCacheBQ_;
	} else {
		if (format == DRM_FORMAT_ABGR8888)
			mPtrCacheBQ = mPtrAbgr8888CacheBQ_;
		else
			mPtrCacheBQ = mPtrY8CacheBQ_;
	}

	dstBuffer = mPtrCacheBQ->DequeueBuffer(
		width, height, width, format, 0, format == DRM_FORMAT_ABGR8888 ? "EBookAbgrNext" : "EBookNv12Next");
	if (dstBuffer == NULL) {
		EB_ALOGE("w=%d h=%d f=%s dequeue fail.", width, height, getDrmFourccString(format));
		return -1;
	}

	if (mPtrCacheBQ->QueueBuffer(dstBuffer)) {
		EB_ALOGE("w=%d h=%d f=%s queue fail.", width, height, getDrmFourccString(format));
	}

	return 0;
}

int EBookCvtCommit::ConvertByRga(const EBookImageInfo &srcBuffer,
                                 const std::shared_ptr<EBookBuffer> dstBuffer)
{
	rga_buffer_t src;
	rga_buffer_t dst;
	rga_buffer_t pat;
	im_rect src_rect;
	im_rect dst_rect;
	im_rect pat_rect;

	memset(&src, 0, sizeof(src));
	memset(&dst, 0, sizeof(dst));
	memset(&pat, 0, sizeof(pat));
	memset(&src_rect, 0, sizeof(src_rect));
	memset(&dst_rect, 0, sizeof(dst_rect));
	memset(&pat_rect, 0, sizeof(pat_rect));

	int src_rga_format = 0;
	if (srcBuffer.mBufferInfo_.iFormat_ == DRM_FORMAT_XBGR8888)
		src_rga_format = fourcc_cvt_to_rga_format(DRM_FORMAT_ABGR8888);
	else
		src_rga_format =
			fourcc_cvt_to_rga_format(srcBuffer.mBufferInfo_.iFormat_);

	src = wrapbuffer_fd(srcBuffer.mBufferInfo_.iFd_, srcBuffer.mBufferInfo_.iWidth_,
		srcBuffer.mBufferInfo_.iHeight_, src_rga_format, srcBuffer.mBufferInfo_.iStride_,
		srcBuffer.mBufferInfo_.iHeightStride_);

	// AFBC format
	if (srcBuffer.mBufferInfo_.uMask_ & EBookBufferMask::EB_AFBC_FORMATE)
	{
		src.rd_mode = IM_FBC_MODE;
		src.format  = rga_afbc_yuv_format_cvt(src_rga_format);
	}

	// Set src rect info
	src_rect.x      = ALIGN_DOWN(srcBuffer.mCrop_.iLeft_, YUV_ALIGN);
	src_rect.y      = ALIGN_DOWN(srcBuffer.mCrop_.iTop_, YUV_ALIGN);
	src_rect.width  = ALIGN_DOWN(srcBuffer.mCrop_.Width(), YUV_ALIGN);
	src_rect.height = ALIGN_DOWN(srcBuffer.mCrop_.Height(), YUV_ALIGN);

	int dst_rga_format = 0;
	if (dstBuffer->GetFourccFormat() == DRM_FORMAT_XBGR8888)
		dst_rga_format = fourcc_cvt_to_rga_format(DRM_FORMAT_ABGR8888);
	else
		dst_rga_format = fourcc_cvt_to_rga_format(dstBuffer->GetFourccFormat());

	dst = wrapbuffer_fd(dstBuffer->GetFd(), dstBuffer->GetWidth(),
		dstBuffer->GetHeight(), dst_rga_format, dstBuffer->GetStride(),
		dstBuffer->GetHeightStride());

	// Set src rect info
	dst_rect.x      = 0;
	dst_rect.y      = 0;
	dst_rect.width  = ALIGN_DOWN(dstBuffer->GetWidth(), YUV_ALIGN);
	dst_rect.height = ALIGN_DOWN(dstBuffer->GetHeight(), YUV_ALIGN);

	// Src is rgb?
	bool srcIsRgb = false;
	switch (srcBuffer.mBufferInfo_.iFormat_)
	{
		case DRM_FORMAT_RGB888:
		case DRM_FORMAT_BGR888:
		case DRM_FORMAT_XRGB8888:
		case DRM_FORMAT_XBGR8888:
		case DRM_FORMAT_RGBX8888:
		case DRM_FORMAT_BGRX8888:
		case DRM_FORMAT_ARGB8888:
		case DRM_FORMAT_ABGR8888:
		case DRM_FORMAT_RGBA8888:
		case DRM_FORMAT_BGRA8888: srcIsRgb = true; break;
		default: srcIsRgb = false; break;
	}

	bool dstIsRgb = false;
	switch (dstBuffer->GetFourccFormat())
	{
		case DRM_FORMAT_RGB888:
		case DRM_FORMAT_BGR888:
		case DRM_FORMAT_XRGB8888:
		case DRM_FORMAT_XBGR8888:
		case DRM_FORMAT_RGBX8888:
		case DRM_FORMAT_BGRX8888:
		case DRM_FORMAT_ARGB8888:
		case DRM_FORMAT_ABGR8888:
		case DRM_FORMAT_RGBA8888:
		case DRM_FORMAT_BGRA8888: dstIsRgb = true; break;
		default: dstIsRgb = false; break;
	}

	// 输出色域修改为 BT601 FULL RANGE
	if (srcIsRgb && !dstIsRgb)
	{
		dst.color_space_mode = IM_RGB_TO_YUV_BT601_FULL;
	}

	IM_STATUS im_state = imcheck(src, dst, src_rect, dst_rect);
	if (im_state != IM_STATUS_NOERROR)
		goto ERR_OUT;

	// Call Im2d 格式转换
	im_state = improcess(src, dst, pat, src_rect, dst_rect, pat_rect, IM_SYNC);
	if (im_state != IM_STATUS_SUCCESS)
		goto ERR_OUT;

	EB_ALOGD_IF("call im2d convert %s to %s Success",
				getDrmFourccString(srcBuffer.mBufferInfo_.iFormat_),
				getDrmFourccString(dstBuffer->GetFourccFormat()));
	return 0;

ERR_OUT:
	EB_ALOGE("call im2d convert %s to %s fail, ret=%d Error=%s",
				getDrmFourccString(srcBuffer.mBufferInfo_.iFormat_),
				getDrmFourccString(dstBuffer->GetFourccFormat()), im_state,
				imStrError(im_state));
	return -1;
}

int EBookCvtCommit::SignalFinishFence(std::shared_ptr<EBookBackendContext> abCtx)
{
	// ATRACE_CALL();
	EB_ALOGD_IF("want to signal buffer_id=0x%" PRIx64
				" abCtx->iFenceTimeline_=%d iCurrentTimeline_=%d ",
				abCtx->mNext_.mBufferInfo_.uBufferId_, abCtx->iFenceTimeline_,
				iCurrentTimeline_);
	// Signal Rga FinishFence
	int ret = sw_sync_timeline_inc(timeline_fd_, abCtx->iFenceTimeline_ - iCurrentTimeline_);
	if (ret)
	{
		EB_ALOGE("Failed to increment sync timeline %d", ret);
		return ret;
	}

	iCurrentTimeline_ = abCtx->iFenceTimeline_;

	return 0;
}

static int DumpSurfaceCount[DUMP_LAYER_TYPE_CNT] = {0};
int EBookCvtCommit::DumpLayer(const char* layer_name, enum DumpLayerType type, DumpBufInfo buf, int mode, uint32_t timeline)
{
	size_t layer_size = 0;
	void *buffer = NULL;
	int layer_width = 0, layer_height = 0;
	int dump_layer_cnt = 0;
	bool multiframe = false;
	char data_name[100];
	char format_str[5] = {0,0,0,0,0};
	char suffix[4];
	FILE * pfile = NULL;

	char pro_value[PROPERTY_VALUE_MAX];
	property_get("vendor.ebook.dump", pro_value, "0");
	int dump_index = atoi(pro_value), index = -1, dump_cnt = 0;
	if (dump_index == 0)
		return 0;

	property_get("vendor.ebook.dump_multiframe", pro_value, "100");
	if (!strcmp(pro_value, "true"))
		dump_layer_cnt = 20;
	else
		dump_layer_cnt = atoi(pro_value);
	if (dump_layer_cnt >= 1)
		multiframe = true;
	else
		dump_layer_cnt = 20;

	for (int i = 0; i < DUMP_LAYER_TYPE_CNT; i++) {
		if (type & (1 << i) && dump_index & (1 << i)) {
			index = i;
			if (DumpSurfaceCount[i] <= 0 || DumpSurfaceCount[i] > dump_layer_cnt)
				DumpSurfaceCount[i] = dump_layer_cnt;
		} else if (type & (1 << i)) {
			DumpSurfaceCount[i] = 0;
		}
	}
	if (index < 0) {
		EB_ALOGD("dump layer type %d not support", dump_index);
		return -1;
	}

	dump_cnt = dump_layer_cnt - DumpSurfaceCount[index] + 1;
	if (DumpSurfaceCount[index] <= 0 || dump_cnt < 0)
		goto OUT;

	system("mkdir -p /data/dump/ && chmod 777 /data/dump/");
	if (buf.mbuffer) {
		buf.width = buf.mbuffer->GetWidth();
		buf.height = buf.mbuffer->GetHeight();
		buf.format = static_cast<int>(buf.mbuffer->GetFourccFormat());
	}
	layer_width = buf.width;
	layer_height = buf.height;
	switch(buf.format) {
		case DRM_FORMAT_RGB888:
		case DRM_FORMAT_BGR888:
			strncpy(suffix, "rgb", 4);
			layer_size = buf.size ? buf.size : layer_width * layer_height * 3;
			break;
		case DRM_FORMAT_XRGB8888:
		case DRM_FORMAT_XBGR8888:
		case DRM_FORMAT_RGBX8888:
		case DRM_FORMAT_BGRX8888:
		case DRM_FORMAT_ARGB8888:
		case DRM_FORMAT_ABGR8888:
		case DRM_FORMAT_RGBA8888:
		case DRM_FORMAT_BGRA8888:
			strncpy(suffix, "rgb", 4);
			layer_size = buf.size ? buf.size : layer_width * layer_height * 4;
			break;
		case DRM_FORMAT_NV12:
		case DRM_FORMAT_Y8:
			buf.format = DRM_FORMAT_Y8;
			strncpy(suffix, "yuv", 4);
			layer_size = buf.size ? buf.size : layer_width * layer_height;
			break;
		default:
			strncpy(suffix, "bin", 4);
			layer_size = buf.size ? buf.size : layer_width * layer_height;
			break;
	}

	if (buf.buffer) {
		buffer = buf.buffer;
	} else if (buf.mbuffer) {
		int ret = buf.mbuffer->Lock(&buffer);
		if (ret || !buffer) {
			EB_ALOGE("dump surface layer_name: %s, no buffer", layer_name);
			return -1;
		}
	} else if (buf.fd > 0) {
		buffer = mmap(NULL, layer_size, PROT_READ, MAP_SHARED, buf.fd, 0);
		if (buffer == MAP_FAILED) {
			EB_ALOGE("dump surface layer_name: %s, mmap fail", layer_name);
			return -1;
		}
	} else {
		EB_ALOGE("dump surface layer_name: %s, no buffer", layer_name);
		return -1;
	}

	strncpy(format_str, (char *)&buf.format, 4);
	for (int i = 4; i >= 0; i--) {
		if (format_str[i] == ' ')
			format_str[i] = '\0';
	}
	if (!multiframe) {
		if (mode >= 0)
			sprintf(data_name,"/data/dump/dmlayer_%s_%s_%u_%d_%d_%d_%d.%s", layer_name,
				format_str, timeline, dump_cnt, mode, layer_width,
				layer_height, suffix);
		else
			sprintf(data_name,"/data/dump/dmlayer_%s_%s_%u_%d_%d_%d.%s", layer_name,
				format_str, timeline, dump_cnt, layer_width, layer_height,
				suffix);
		pfile = fopen(data_name,"wb");
	} else {
		sprintf(data_name,"/data/dump/dmlayer_%s_%s_%d_%d.%s", layer_name,
			format_str, layer_width, layer_height, suffix);
		if (DumpSurfaceCount[index] == dump_layer_cnt) {
			pfile = fopen(data_name,"wb");
		} else {
			pfile = fopen(data_name,"ab");
		}
	}

	EB_ALOGD("dump surface: %s, w:%d, h:%d, format:%s", data_name, layer_width, layer_height, format_str);

	if(pfile) {
		if (!multiframe) {
			fwrite(buffer, layer_size, 1, pfile);
		} else {
			fwrite(buffer, layer_size - 4, 1, pfile);
			uint32_t timelinemark = ((timeline & 0x000000FF) << 24) |
						((timeline & 0x0000FF00) << 8) |
						((timeline & 0x00FF0000) >> 8) |
						((timeline & 0xFF000000) >> 24);
			fwrite(&timelinemark, 1, 4, pfile);
		}
		fflush(pfile);
		fclose(pfile);
	} else {
		EB_ALOGE("Open %s fail", data_name);
	}

	if (buf.mbuffer)
		buf.mbuffer->UnLock(buffer);
	if (buf.fd > 0)
		munmap(buffer, layer_size);

	DumpSurfaceCount[index]--;
OUT:
	if(DumpSurfaceCount[index] <= 0 || dump_cnt < 0) {
		pthread_mutex_lock(&mDumpPropMutex_);
		property_get("vendor.ebook.dump", pro_value, "0");
		dump_index = atoi(pro_value);
		snprintf(pro_value, sizeof(pro_value), "%d", dump_index & ~type);
		property_set("vendor.ebook.dump", pro_value);
		pthread_mutex_unlock(&mDumpPropMutex_);
	}

	return 0;
}

int EBookCvtCommit::Abgr8888CopyByRga(rgaBuffer_info_t &rgaBuffer_info, const EBookImageInfo &srcBuffer)
{
	// ATRACE_CALL();
	rgaBuffer_info.UnLock();

	if (!rgaBuffer_info.fb_rga || rgaBuffer_info.fb_rga->GetFourccFormat() != DRM_FORMAT_ABGR8888) {
		rgaBuffer_info.UnLock();
		if (AllocRgaBuffer(rgaBuffer_info.fb_rga, RGA_BUFFER_EBOOK_CACHE, ebc_buf_info.width, ebc_buf_info.height, DRM_FORMAT_ABGR8888))
			return -1;
	}

	int ret = ConvertByRga(srcBuffer, rgaBuffer_info.fb_rga);
	if (ret)
		return ret;

	ret = rgaBuffer_info.Lock();
	if (ret)
		return ret;

	return 0;
}

int EBookCvtCommit::Abgr8888ToNv12ByRga(rgaBuffer_info_t &rgaBuffer_info, const EBookImageInfo &srcBuffer)
{
	// ATRACE_CALL();
	rgaBuffer_info.UnLock();

	if (!rgaBuffer_info.fb_rga || rgaBuffer_info.fb_rga->GetFourccFormat() != DRM_FORMAT_NV12) {
		if (AllocRgaBuffer(rgaBuffer_info.fb_rga, RGA_BUFFER_EBOOK_CACHE, ebc_buf_info.width, ebc_buf_info.height, DRM_FORMAT_NV12))
			return -1;
	}

	int ret = ConvertByRga(srcBuffer, rgaBuffer_info.fb_rga);
	if (ret)
		return ret;

	ret = rgaBuffer_info.Lock();
	if (ret)
		return ret;

	return 0;
}

int EBookCvtCommit::update_fullmode_num(void)
{
	char value[PROPERTY_VALUE_MAX];
	property_get("persist.ebook.fullmode_cnt", value, "0");

	fullmode_num = atoi(value);
	if (fullmode_num <= 0)
		return 0;
	frame_count++;
	if (frame_count >= fullmode_num) {
		frame_count = 0;
		return 1;
	}
	return 0;
}

int EBookCvtCommit::reduce_fullmode_num(void)
{
	char value[PROPERTY_VALUE_MAX];
	property_get("persist.ebook.fullmode_cnt", value, "0");

	fullmode_num = atoi(value);
	if (fullmode_num <= 0)
		return 0;
	if (frame_count)
		frame_count--;
	return 0;
}

int EBookCvtCommit::clear_fullmode_num(void)
{
	frame_count = 0;
	return 0;
}

int EBookCvtCommit::update_bw_repair(void)
{
	char value[PROPERTY_VALUE_MAX];
	int enable;

	property_get("persist.ebook.bw_balance_ctl", value, "0");
	enable = atoi(value);
	if (bw_balance_ctl != enable) {
		bw_balance_ctl = enable;
		ioctl(ebc_fd, EBC_BALANCE_CTL, &bw_balance_ctl);
	}

	property_get("persist.ebook.bw_repair_en", value, "1"); //0: disabled repair; 1: enable repair
	enable = atoi(value);
	if (bw_repair_en != enable) {
		bw_repair_en = enable;
		ioctl(ebc_fd, EBC_ENABLE_REPAIR, &bw_repair_en);
		if (enable)
			return 1;
	}

	return 0;
}

int EBookCvtCommit::update_diff_percent(void)
{
	char value[PROPERTY_VALUE_MAX];
	property_get("persist.ebook.diff_percent", value, "50"); //for regal part or full
	int percent;

	percent = atoi(value);
	if (percent != diff_percent) {
		ioctl(ebc_fd, EBC_SET_DIFF_PERCENT, &percent);
		diff_percent = percent;
	}

	return diff_percent;
}

int EBookCvtCommit::update_force_temperature(void)
{
	char value[PROPERTY_VALUE_MAX];
	property_get("persist.ebook.force_temperature", value, "-1");
	int temp;

	temp = atoi(value);
	if (temp != force_temperature) {
		ioctl(ebc_fd, EBC_SET_FORCE_TEMPERATURE, &temp);
		force_temperature = temp;
	}

	return 0;
}

int EBookCvtCommit::update_enable_waveform_fix(void)
{
	char value[PROPERTY_VALUE_MAX];
	property_get("persist.ebook.enable_waveform_fix", value, "1");
	int temp;

	temp = atoi(value);
	if (temp != enable_waveform_fix) {
		ioctl(ebc_fd, EBC_ENABLE_WAVEFORM_FIX, &temp);
		enable_waveform_fix = temp;
	}

	return 0;
}

int EBookCvtCommit::set_force_full_use_regal(void)
{
	char value[PROPERTY_VALUE_MAX];
	property_get("persist.ebook.force_full_use_regal", value, "0");
	int temp;

	temp = atoi(value);
	if (temp != force_full_user_regal) {
		ioctl(ebc_fd, EBC_FORCE_FULL_USE_REGAL, &temp);
		force_full_user_regal = temp;
	}

	return temp;
}

int EBookCvtCommit::set_normal_repair(void)
{
	char value[PROPERTY_VALUE_MAX];
	property_get("persist.ebook.normal_repair_en", value, "1");
	int temp = atoi(value);
	if (temp != normal_repair_en) {
		ioctl(ebc_fd, EBC_ENABLE_NORMAL_REPAIR, &temp);
		normal_repair_en = temp;
	}

	return temp;
}

int EBookCvtCommit::update_waiting_time(int *method)
{
	char value[PROPERTY_VALUE_MAX];
	int temp;

	/* method & (1 << 0) == (0: 开始变化的第一帧有效, 1: 每次丢帧后的第一帧有效)
	   method & (1 << 1) == (0: 超时或新帧来临时丢帧 1: 超时时丢帧) */
	property_get("persist.ebook.waiting_time_method", value, "0");
	*method = atoi(value);

	property_get("persist.ebook.waiting_time", value, "-1");
	temp = atoi(value);
	if (temp != waiting_time)
		waiting_time = temp;

	return temp;
}

int EBookCvtCommit::update_resume_waiting_time(bool resume, int *method)
{
	char value[PROPERTY_VALUE_MAX];
	int temp;

	if (!resume)
		return -1;

	*method = 3;

	property_get("persist.ebook.resume_waiting_time", value, "-1");
	temp = atoi(value);
	if (temp != waiting_time)
		waiting_time = temp;

	return temp;
}

int EBookCvtCommit::update_auto_clear_a2comp(void)
{
	char value[PROPERTY_VALUE_MAX];
	property_get("persist.ebook.auto_clear_a2comp", value, "1");

	auto_clear_a2comp = atoi(value);

	return auto_clear_a2comp;
}

int EBookCvtCommit::set_ebc_power_mode(int power_mode)
{
	EB_ALOGD_IF("set ebook power mode: %d\n", power_mode);
	if (power_mode) {
		ioctl(ebc_fd, EBC_SET_FB_UNBLANK, NULL);
	} else {
		ioctl(ebc_fd, EBC_SET_FB_BLANK, NULL);
	}

	return 0;
}

bool EBookCvtCommit::is_non_droppable_frame(EBookRefreshInfo &ebook_refresh_info) {
	if (ebook_refresh_info.mRefreshMode_ == EPD_FORCE_FULL ||
	    ebook_refresh_info.bOnceFullRefresh_ ||
	    ebook_refresh_info.bIsSuspend_ ||
	    ebook_refresh_info.bIsResume_ ||
	    ebook_refresh_info.bIsPowerOff_ ||
	    ebook_refresh_info.bIsPowerOn_)
		return true;
	else
		return false;
}

bool EBookCvtCommit::is_fast_refresh_mode(enum EBookMode mode) {
	if (mode == EPD_A2 || mode == EPD_A2_FAST || mode == EPD_DU || mode == EPD_DU4)
		return true;
	else
		return false;
}

bool EBookCvtCommit::is_normal_or_regal_refresh_mode(enum EBookMode mode) {
	if (mode >= EPD_FULL_GC16 && mode <= EPD_PART_GCC16)
		return true;
	else
		return false;
}

bool EBookCvtCommit::is_delay_power_mode() {
	if (delay_power_on || delay_suspend ||
	    delay_resume || delay_power_off)
		return true;
	else
		return false;
}

bool EBookCvtCommit::update_delay_power_mode(EBOOK_POWER_STATE mEbookPowerState) {
	char value[PROPERTY_VALUE_MAX];
	property_get("persist.ebook.delay_power_mode", value, "0");

	int mask = 1 << (int)mEbookPowerState;
	bool delay = !!(atoi(value) & mask);

	return delay;
}

bool EBookCvtCommit::update_commit_white_frame(EBOOK_POWER_STATE mEbookPowerState) {
	char value[PROPERTY_VALUE_MAX];
	property_get("persist.ebook.commit_white_frame", value, "0");

	int mask = 1 << (int)mEbookPowerState;
	bool commit = !!(atoi(value) & mask);

	return commit;
}

int EBookCvtCommit::check_transition_rendering(void)
{
	char value_str[PROPERTY_VALUE_MAX];
	int is_transition_enable, value;

	property_get("sys.ebook.transition_enable", value_str, "0");
	is_transition_enable = atoi(value_str);

	property_get("sys.ebook.transition_type", value_str, "0");
	value = atoi(value_str);
	if (!is_transition_enable || value < 0)
		value = 0;
	if (transition_type != value) {
		ioctl(ebc_fd, EBC_SET_FULL_REFRESH_TYPE, &value);
		transition_type = value;
	}

	property_get("sys.ebook.transition_step", value_str, "-1");
	value = atoi(value_str);
	if (!is_transition_enable || value < 0)
		value = ebc_buf_info.width;
	if (transition_step != value) {
		ioctl(ebc_fd, EBC_SET_FULL_REFRESH_WIDTH, &value);
		transition_step = value;
	}

	return is_transition_enable;
}

bool EBookCvtCommit::skip_no_diff_frame(void)
{
	char value_str[PROPERTY_VALUE_MAX];

	property_get("persist.ebook.skip_no_diff_frame", value_str, "1");
	return !!atoi(value_str);
}

bool EBookCvtCommit::EBookDropPrevBuffer(void) {
	if (ioctl(ebc_fd, EBC_DROP_PREV_BUFFER, NULL)) {
		EB_ALOGD_IF("regal: drop prev kernel dsp buf failed\n");
		return false;
	} else {
		EB_ALOGD_IF("regal: drop prev kernel dsp buf ok\n");
		gray_cur_buffer = gray_pre_buffer;
		gray_cur_fd = gray_pre_fd;
		reduce_fullmode_num();
		return true;
	}
}

int EBookCvtCommit::CreateC2pBuf(c2p_buf_info_t &c2p_buf, int cfa_fd)
{
	std::shared_ptr<EBookBuffer> c2p_rga_buf;
	void *buf_vir = NULL;
	int width = ebc_buf_info.width, height = ebc_buf_info.height;
	int ret;

	if (AllocRgaBuffer(c2p_rga_buf, RGA_BUFFER_C2P_CACHE, width, height, DRM_FORMAT_NV12)) {
		EB_ALOGE("Failed to allocate c2p buffer with size %dx%d", width, height);
		return -1;
	}

	ret = c2p_rga_buf->Lock(&buf_vir);
	if (ret || buf_vir == NULL) {
		EB_ALOGE("Failed to lock fb buffer, fb_vir =%p, ret=%d", buf_vir, ret);
		c2p_rga_buf = NULL;
		return ret;
	}

	c2p_buf.cfa_fd = cfa_fd;
	c2p_buf.fb_rga = c2p_rga_buf;
	c2p_buf.fd = c2p_rga_buf->GetFd();
	c2p_buf.buf = buf_vir;

	c2p_buf_infos.push_back(c2p_buf);

	EB_ALOGD("Create c2p buffer cache fd=%d(match cfa_fd=%d)", c2p_buf.fd, c2p_buf.cfa_fd);

	return 0;
}

int EBookCvtCommit::GetC2pBufUseCfaFd(c2p_buf_info_t &c2p_buf, int cfa_fd)
{
	int ret = 0;

	for (auto c2p_buf_temp : c2p_buf_infos) {
		if (c2p_buf_temp.cfa_fd == cfa_fd)
			c2p_buf = c2p_buf_temp;
	}

	if (c2p_buf.cfa_fd == -1) {
		ret = CreateC2pBuf(c2p_buf, cfa_fd);
	}

	return ret;
}

static int check_diff_percent(const uint8_t *p1, const uint8_t *p2, int percent, size_t remaining)
{
	size_t diff_count = 0;
	size_t total = remaining;
	size_t threshold  = (remaining * percent) / 100;
	int result = 0;

	while (remaining >= 64) {
		uint8x16_t cmp0 = vshrq_n_u8(vceqq_u8(vld1q_u8(p1), vld1q_u8(p2)), 7);
		uint8x16_t cmp1 = vshrq_n_u8(vceqq_u8(vld1q_u8(p1 + 16), vld1q_u8(p2 + 16)), 7);
		uint8x16_t cmp2 = vshrq_n_u8(vceqq_u8(vld1q_u8(p1 + 32), vld1q_u8(p2 + 32)), 7);
		uint8x16_t cmp3 = vshrq_n_u8(vceqq_u8(vld1q_u8(p1 + 48), vld1q_u8(p2 + 48)), 7);
		uint8x16_t cmp = vaddq_u8(vaddq_u8(cmp0, cmp1), vaddq_u8(cmp2, cmp3));

		p1 += 64;
		p2 += 64;
		remaining -= 64;

		uint64x2_t diff = vpaddlq_u32(vpaddlq_u16(vpaddlq_u8(cmp)));
		diff_count += (64 - (vgetq_lane_u64(diff, 0) + vgetq_lane_u64(diff, 1)));
		if (diff_count > threshold) {
			result = 2;
			goto out;
		} else if (diff_count > 0 && diff_count + remaining <= threshold) {
			result = 1;
			goto out;
		}
	}

	while (remaining >= 16) {
		uint8x16_t cmp = vshrq_n_u8(vceqq_u8(vld1q_u8(p1), vld1q_u8(p2)), 7);

		p1 += 16;
		p2 += 16;
		remaining -= 16;

		uint64x2_t diff = vpaddlq_u32(vpaddlq_u16(vpaddlq_u8(cmp)));
		diff_count += (16 - (vgetq_lane_u64(diff, 0) + vgetq_lane_u64(diff, 1)));
		if (diff_count > threshold) {
			result = 2;
			goto out;
		} else if (diff_count > 0 && diff_count + remaining <= threshold) {
			result = 1;
			goto out;
		}
	}

	while (remaining > 0) {
		if (*p1 != *p2) {
			diff_count++;
			break;
		}
		p1++;
		p2++;
		remaining--;
	}

	if (diff_count > 0)
		result = 1;

out:
	EB_ALOGD_IF("threshold = %zu/%zu(%d%%), diff_count = %zu(result = %d)",
		threshold, total, percent, diff_count, result);

	return result;
}

static int check_diff(const uint8_t *p1, const uint8_t *p2, size_t remaining)
{
	while (remaining >= 64) {
		uint8x16_t cmp0 = vshrq_n_u8(vceqq_u8(vld1q_u8(p1), vld1q_u8(p2)), 7);
		uint8x16_t cmp1 = vshrq_n_u8(vceqq_u8(vld1q_u8(p1 + 16), vld1q_u8(p2 + 16)), 7);
		uint8x16_t cmp2 = vshrq_n_u8(vceqq_u8(vld1q_u8(p1 + 32), vld1q_u8(p2 + 32)), 7);
		uint8x16_t cmp3 = vshrq_n_u8(vceqq_u8(vld1q_u8(p1 + 48), vld1q_u8(p2 + 48)), 7);
		uint8x16_t cmp = vaddq_u8(vaddq_u8(cmp0, cmp1), vaddq_u8(cmp2, cmp3));

		p1 += 64;
		p2 += 64;
		remaining -= 64;

		uint64x2_t diff = vpaddlq_u32(vpaddlq_u16(vpaddlq_u8(cmp)));
		if (64 - (vgetq_lane_u64(diff, 0) + vgetq_lane_u64(diff, 1)))
			return 1;
	}

	while (remaining >= 16) {
		uint8x16_t cmp = vshrq_n_u8(vceqq_u8(vld1q_u8(p1), vld1q_u8(p2)), 7);

		p1 += 16;
		p2 += 16;
		remaining -= 16;

		uint64x2_t diff = vpaddlq_u32(vpaddlq_u16(vpaddlq_u8(cmp)));
		if (16 - (vgetq_lane_u64(diff, 0) + vgetq_lane_u64(diff, 1)))
			return 1;
	}

	while (remaining > 0) {
		if (*p1 != *p2) {
			return 1;
		}
		p1++;
		p2++;
		remaining--;
	}

	return 0;
}

/* sync start before CPU access (device_to_cpu) */
static void rgabuf_sync_start(int fd)
{
	int ret;
	struct dma_buf_sync sync = { 0 };

	sync.flags = DMA_BUF_SYNC_START | DMA_BUF_SYNC_RW;
	ret = ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync);
	if (ret)
		EB_ALOGE("sync start for fd-buffer(%d) failed! %s\n", fd, strerror(errno));
}

/* sync end after CPU access (cpu_to_device) */
static void rgabuf_sync_end(int fd)
{
	int ret;
	struct dma_buf_sync sync = { 0 };

	sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_RW;
	ret = ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync);
	if (ret)
		EB_ALOGE("sync end for fd-buffer(%d) failed! %s\n",  fd, strerror(errno));
}

static rkcfa_pattern convert_panel_color_to_rkcfa_pattern(int color)
{
	switch (color) {
	case RKCFA_PLAT_EC060KC1:
		return RKCFA_PATTERN_3X3_RGBGBRBRG;
	case RKCFA_PLAT_EC060KH3:
		return RKCFA_PATTERN_2x6_GBBRRGRRGGBB;
	case RKCFA_PLAT_EC060KH4:
		return RKCFA_PATTERN_2x6_GBBRRGRRGGBB;
	case RKCFA_PLAT_EC070KC1:
		return RKCFA_PATTERN_3X3_GBRBRGRGB;
	case RKCFA_PLAT_EC078KH3:
		return RKCFA_PATTERN_2x6_GBBRRGRRGGBB;
	case RKCFA_PLAT_EC078KH6:
		return RKCFA_PATTERN_3X3_GBRBRGRGB;
	case RKCFA_PLAT_EC103KH3:
		return RKCFA_PATTERN_3x3_RBGGRBBGR;
	case RKCFA_PLAT_OPM103E5:
		return RKCFA_PATTERN_2x2_BWGR;
	case RKCFA_PLAT_OPM133C1:
		return RKCFA_PATTERN_2x2_BWGR;
	default:
		return (rkcfa_pattern)color;
	}
}

void EBookCvtCommit::CacheBuffer(std::shared_ptr<EBookBackendContext> abCtx)
{
	char value[PROPERTY_VALUE_MAX];
	int ret;

	Lock();

	// 因为 FetchAndProcessBuffer 线程会插入补偿帧，所以不使用 abCtx->iFenceTimeline_
	buffer_time_line++;

	const EBookImageInfo &srcBuffer = abCtx->mNext_;
	rgaBuffer_info_t &rgaBuffer_info = rgaBuffer_infos[rgaBuffer_index];

	rgaBuffer_info.buffer_time_line = buffer_time_line;

	if (rgaBuffer_info.state == RGA_BUFFER_PENDING) {
		if (!is_non_droppable_frame(rgaBuffer_info.mRefreshInfo)) {
			rgaBuffer_info.mRefreshInfo = abCtx->mRefreshInfo_;
		}
		rgaBuffer_info.state = RGA_BUFFER_IDLE;
	} else { // rgaBuffer_info.state == RGA_BUFFER_IDLE
		rgaBuffer_info.mRefreshInfo = abCtx->mRefreshInfo_;
	}

	DumpLayer("src", DUMP_SRC, {.fd = srcBuffer.mBufferInfo_.iFd_,
		  .width = srcBuffer.mBufferInfo_.iStride_,
		  .height = srcBuffer.mBufferInfo_.iHeight_,
		  .format = srcBuffer.mBufferInfo_.iFormat_},
		  -1, rgaBuffer_info.buffer_time_line);

	rgaBuffer_info.panel_color = ebc_buf_info.panel_color;
	if (ebc_buf_info.panel_color) {
		property_get("persist.vendor.forceblackwhite", value, "0");
		int forceblackwhite = atoi(value);
		if (forceblackwhite == 1) {
			rgaBuffer_info.panel_color = 0;
		} else {
			rgaBuffer_info.panel_color = ebc_buf_info.panel_color;
		}
	}

	if (!rgaBuffer_info.panel_color) { // convert from ABGR8888 to NV12
		ret = Abgr8888ToNv12ByRga(rgaBuffer_info, srcBuffer);
		if (ret) {
			EB_ALOGE("Failed to prepare rga buffer for RGA rotate %d", ret);
			goto out;
		}
	} else { // copy ABGR8888
		ret = Abgr8888CopyByRga(rgaBuffer_info, srcBuffer);
		if (ret) {
			EB_ALOGE("Failed to prepare rga buffer for RGA rotate %d", ret);
			goto out;
		}
	}
	DumpLayer("cache", DUMP_CACHE, {.mbuffer = rgaBuffer_info.fb_rga},
		  -1, rgaBuffer_info.buffer_time_line);

	rgaBuffer_info.state = RGA_BUFFER_PENDING;

out:
	Signal();
	Unlock();
}

void EBookCvtCommit::FetchAndProcessBuffer(void)
{
	static bool drop_due_to_new_frame = false;
	static EBookRefreshInfo lastRefreshInfo;
	static EBookMode last_mode = EPD_NULL;
	static bool last_once_full_refresh = false;
	int ret;
	int check_size = 0;
	int diff = 2;
	int wait_ret = 0;
	int drop_method = 0;
	bool first_fetch_buffer = false;

	Lock();

	if (rgaBuffer_infos[rgaBuffer_index].state != RGA_BUFFER_PENDING) {
		if (is_fast_refresh_mode(rgaBuffer_infos[1 - rgaBuffer_index].mRefreshMode) &&
		    update_auto_clear_a2comp() >= 0 && !clear_a2comp) {
			// 若上一帧为A2/DU, 且不是补刷帧, 则补刷一帧清历史帧纹理残留
			if (auto_clear_a2comp == 0)
				wait_ret = -ETIMEDOUT;
			else
				wait_ret = WaitForSignalOrExitLocked(auto_clear_a2comp * 1000000);
			if (wait_ret == -ETIMEDOUT) {
				clear_a2comp = true;
			} else if (wait_ret) {
				Unlock();
				return;
			}
		} else if (is_delay_power_mode() && rgaBuffer_infos[1 - rgaBuffer_index].state == RGA_BUFFER_IDLE) {
			// 若是延迟全刷，且没有等待显示内容，则补刷一帧
			clear_a2comp = false;
			wait_ret = 0;
		} else {
			clear_a2comp = false;
			wait_ret = WaitForSignalOrExitLocked();
			first_fetch_buffer = true;
			if (wait_ret) {
				Unlock();
				return;
			}
		}
	} else {
		clear_a2comp = false;
	}

	// 若当前缓冲区没有等待显示内容，则继续显示上一个缓冲区的内容
	if (rgaBuffer_infos[rgaBuffer_index].state != RGA_BUFFER_PENDING &&
	    rgaBuffer_infos[1 - rgaBuffer_index].state == RGA_BUFFER_IDLE)
		rgaBuffer_index = 1 - rgaBuffer_index;

	// 取帧
	rgaBuffer_info_t &rgaBuffer_info = rgaBuffer_infos[rgaBuffer_index];
	rgaBuffer_info_t &last_rgaBuffer_info = rgaBuffer_infos[1 - rgaBuffer_index];
	rgaBuffer_info.state = RGA_BUFFER_DISPLAYING;
	rgaBuffer_index = 1 - rgaBuffer_index;

	if (clear_a2comp)
		rgaBuffer_info.bClearA2comp = true;
	else
		rgaBuffer_info.bClearA2comp = false;
	rgaBuffer_info.eRkcfaAlgoType = RKCFA_TYPE_DEFAULT;
	rgaBuffer_info.drop_prev = 1;
	rgaBuffer_info.undroppable = 0;
	rgaBuffer_info.bCommitWhiteFrame = false;

	// 无差异时丢帧判断
	if (last_rgaBuffer_info.panel_color == rgaBuffer_info.panel_color &&
	    rgaBuffer_info.fb_vir != NULL && last_rgaBuffer_info.fb_vir != NULL) {
		EB_ALOGD_IF("check diff: last timeline = %u index = %d rga = %p vir = %p"
			    ", curr timeline = %u index = %d rga = %p vir = %p",
			    last_rgaBuffer_info.buffer_time_line, last_rgaBuffer_info.index,
			    last_rgaBuffer_info.fb_rga.get(), last_rgaBuffer_info.fb_vir,
			    rgaBuffer_info.buffer_time_line, rgaBuffer_info.index,
			    rgaBuffer_info.fb_rga.get(), rgaBuffer_info.fb_vir);
		DumpLayer("diff_last", DUMP_OTHER, {.mbuffer = last_rgaBuffer_info.fb_rga},
			  -1, last_rgaBuffer_info.buffer_time_line);
		DumpLayer("diff_curr", DUMP_OTHER, {.mbuffer = rgaBuffer_info.fb_rga},
			  -1, rgaBuffer_info.buffer_time_line);

		check_size = ebc_buf_info.width * ebc_buf_info.height * (rgaBuffer_info.panel_color ? 4 : 1);
		if (is_normal_or_regal_refresh_mode(rgaBuffer_info.mRefreshInfo.mRefreshMode_))
			diff = check_diff_percent((uint8_t *)rgaBuffer_info.fb_vir, (uint8_t *)last_rgaBuffer_info.fb_vir,
						  update_diff_percent(), check_size);
		else
			diff = check_diff((uint8_t *)rgaBuffer_info.fb_vir, (uint8_t *)last_rgaBuffer_info.fb_vir, check_size);
	}
	if (skip_no_diff_frame() && !diff && // 当前帧与上一帧相同
	    !is_non_droppable_frame(rgaBuffer_info.mRefreshInfo) && // 不是不可丢帧
	    !drop_due_to_new_frame && // 不是帧等待的新帧
	    !rgaBuffer_info.bClearA2comp && // 不是A2补偿帧
	    !is_delay_power_mode()) //不是延迟电源模式
	{
		// 不带模式继承地跳过当前帧
		EB_ALOGD_IF("same frame, drop this frame, timeline = %d index = %d",
			rgaBuffer_info.buffer_time_line, rgaBuffer_info.index);
		Unlock();
		goto OUT;
	}
	rgaBuffer_info.diff = diff;

	// 帧等待判断
	if (drop_due_to_new_frame) {
		// 继承上一帧的刷新模式
		EB_ALOGD_IF("last mRefreshInfo: refreshMode=%d onceFullRefresh=%s"
				" bIsSuspend_=%s bIsResume_=%s bIsPowerOff_=%s bIsPowerOn_=%s",
				lastRefreshInfo.mRefreshMode_,
				lastRefreshInfo.bOnceFullRefresh_ ? "true" : "false",
				lastRefreshInfo.bIsSuspend_ ? "true" : "false",
				lastRefreshInfo.bIsResume_ ? "true" : "false",
				lastRefreshInfo.bIsPowerOff_ ? "true" : "false",
				lastRefreshInfo.bIsPowerOn_ ? "true" : "false");
		if (is_non_droppable_frame(lastRefreshInfo))
			rgaBuffer_info.mRefreshInfo = lastRefreshInfo;
	} else {
		if ((update_resume_waiting_time(rgaBuffer_info.mRefreshInfo.bIsResume_, &drop_method) > 0 ||
		     (update_waiting_time(&drop_method) > 0 && ((drop_method & 1) || first_fetch_buffer))) &&
		    !is_fast_refresh_mode(rgaBuffer_info.mRefreshInfo.mRefreshMode_)) { // 不是快速刷新模式
			EB_ALOGD_IF("waiting for new frame");
			if (drop_method & (1 << 1)) {
				wait_ret = WaitForTimeoutOrExitLocked(waiting_time * 1000000);
				if (wait_ret == -EINTR) {
					Unlock();
					goto OUT;
				} else if (rgaBuffer_infos[rgaBuffer_index].state == RGA_BUFFER_PENDING) {
					lastRefreshInfo = rgaBuffer_info.mRefreshInfo;
					drop_due_to_new_frame = true;
					EB_ALOGD_IF("new frame signal or work exit, drop this frame"
						    ", timeline = %d index = %d",
						    rgaBuffer_info.buffer_time_line,
						    rgaBuffer_info.index);
					Unlock();
					goto OUT;
				}
			} else {
				EB_ALOGD_IF("waiting for new frame");
				//wait for new frame
				wait_ret = WaitForSignalOrExitLocked(waiting_time * 1000000);
				if (wait_ret == -EINTR) {
					Unlock();
					goto OUT;
				} else if (wait_ret != -ETIMEDOUT) {
					lastRefreshInfo = rgaBuffer_info.mRefreshInfo;
					drop_due_to_new_frame = true;
					EB_ALOGD_IF("new frame signal or work exit, drop this frame"
						    ", timeline = %d index = %d",
						    rgaBuffer_info.buffer_time_line,
						    rgaBuffer_info.index);
					Unlock();
					goto OUT;
				}
			}
		}
	}
	drop_due_to_new_frame = false;
	EB_ALOGD_IF("fetch frame done, do next process, refreshMode=%d onceFullRefresh=%s"
			" bIsSuspend_=%s bIsResume_=%s bIsPowerOff_=%s bIsPowerOn_=%s",
			rgaBuffer_info.mRefreshInfo.mRefreshMode_,
			rgaBuffer_info.mRefreshInfo.bOnceFullRefresh_ ? "true" : "false",
			rgaBuffer_info.mRefreshInfo.bIsSuspend_ ? "true" : "false",
			rgaBuffer_info.mRefreshInfo.bIsResume_ ? "true" : "false",
			rgaBuffer_info.mRefreshInfo.bIsPowerOff_ ? "true" : "false",
			rgaBuffer_info.mRefreshInfo.bIsPowerOn_ ? "true" : "false");

	Unlock();

	// 处理和送帧，此处往后不丢帧
	ret = SetEbookMode(rgaBuffer_info);
	if (ret) {
		EB_ALOGE("SetEbookMode failed, ret=%d, frame timeline = %d index = %d",
			ret, rgaBuffer_info.buffer_time_line, rgaBuffer_info.index);
		goto OUT;
	}
	if (rgaBuffer_info.bCommitWhiteFrame) {
		ret = EbcCommitWhiteFrame(rgaBuffer_info);
		if (ret) {
			EB_ALOGE("EbcCommitWhiteFrame failed, ret=%d"
				 ", frame timeline = %d index = %d",
				 ret, rgaBuffer_info.buffer_time_line, rgaBuffer_info.index);
			goto OUT;
		}
	}
	ret = ConvertToY8ByRkcfa(rgaBuffer_info);
	if (ret) {
		EB_ALOGE("ConvertToY8ByRkcfa failed, ret=%d, frame timeline = %d index = %d",
			ret, rgaBuffer_info.buffer_time_line, rgaBuffer_info.index);
		goto OUT;
	}
	ret = EbcCommit(rgaBuffer_info);
	if (ret) {
		EB_ALOGE("EbcCommit failed, ret=%d, frame timeline = %d index = %d",
			ret, rgaBuffer_info.buffer_time_line, rgaBuffer_info.index);
		goto OUT;
	}

OUT:
	if (rgaBuffer_info.state == RGA_BUFFER_DISPLAYING)
		rgaBuffer_info.state = RGA_BUFFER_IDLE;
}

int EBookCvtCommit::SetEbookMode(rgaBuffer_info_t &rgaBuffer_info)
{
	// ATRACE_CALL();

	if (rgaBuffer_info.mRefreshInfo.bIsPowerOn_) { // 开机帧
		rgaBuffer_info.mRefreshInfo.bIsPowerOn_ = false;
		mEbookPowerState = EBOOK_POWERON;
		rgaBuffer_info.bCommitWhiteFrame = update_commit_white_frame(mEbookPowerState);
		delay_power_on = update_delay_power_mode(mEbookPowerState);
		if (!delay_power_on) {
			rgaBuffer_info.mRefreshMode = EPD_PART_GLR16;
			mEbookPowerState = EBOOK_RESUMED;
		} else {
			rgaBuffer_info.mRefreshMode = rgaBuffer_info.mRefreshInfo.mRefreshMode_;
		}
	} else if (delay_power_on) { // 延迟开机帧
		delay_power_on = false;
		rgaBuffer_info.mRefreshMode = EPD_PART_GLR16;
		mEbookPowerState = EBOOK_RESUMED;
	} else if (rgaBuffer_info.mRefreshInfo.bIsSuspend_) { // 休眠帧
		rgaBuffer_info.mRefreshInfo.bIsSuspend_ = false;
		mEbookPowerState = EBOOK_SUSPENDING;
		rgaBuffer_info.bCommitWhiteFrame = update_commit_white_frame(mEbookPowerState);
		delay_suspend = update_delay_power_mode(mEbookPowerState);
		if (!delay_suspend) {
			rgaBuffer_info.mRefreshMode = EPD_SUSPEND;
			mEbookPowerState = EBOOK_SUSPENDED;
		} else {
			rgaBuffer_info.mRefreshMode = rgaBuffer_info.mRefreshInfo.mRefreshMode_;
		}
	} else if (delay_suspend) { // 延迟休眠帧
		delay_suspend = false;
		rgaBuffer_info.mRefreshMode = EPD_SUSPEND;
		mEbookPowerState = EBOOK_SUSPENDED;
	} else if (rgaBuffer_info.mRefreshInfo.bIsResume_) { // 唤醒帧
		rgaBuffer_info.mRefreshInfo.bIsResume_ = false;
		mEbookPowerState = EBOOK_RESUMING;
		rgaBuffer_info.bCommitWhiteFrame = update_commit_white_frame(mEbookPowerState);
		delay_resume = update_delay_power_mode(mEbookPowerState);
		if (!delay_resume) {
			rgaBuffer_info.mRefreshMode = EPD_RESUME;
			mEbookPowerState = EBOOK_RESUMED;
		} else {
			rgaBuffer_info.mRefreshMode = rgaBuffer_info.mRefreshInfo.mRefreshMode_;
		}
	} else if (delay_resume) { // 延迟唤醒帧
		delay_resume = false;
		rgaBuffer_info.mRefreshMode = EPD_RESUME;
		mEbookPowerState = EBOOK_RESUMED;
	} else if (rgaBuffer_info.mRefreshInfo.bIsPowerOff_) { // 关机帧
		rgaBuffer_info.mRefreshInfo.bIsPowerOff_ = false;
		mEbookPowerState = EBOOK_POWEROFF;
		rgaBuffer_info.bCommitWhiteFrame = update_commit_white_frame(mEbookPowerState);
		delay_power_off = update_delay_power_mode(mEbookPowerState);
		if (!delay_power_off) {
			rgaBuffer_info.mRefreshMode = EPD_POWER_OFF;
		} else {
			rgaBuffer_info.mRefreshMode = rgaBuffer_info.mRefreshInfo.mRefreshMode_;
		}
	} else if (delay_power_off) { // 延迟关机帧
		delay_power_off = false;
		rgaBuffer_info.mRefreshMode = EPD_POWER_OFF;
	} else if (mEbookPowerState == EBOOK_SUSPENDED || mEbookPowerState == EBOOK_POWEROFF) { // 休眠后或关机后
		rgaBuffer_info.mRefreshMode = EPD_PART_GLR16;
	} else if (rgaBuffer_info.mRefreshInfo.bOnceFullRefresh_ || update_bw_repair() || update_fullmode_num()) {// 单次全刷
		rgaBuffer_info.mRefreshMode = EPD_FORCE_FULL;
	} else {
		rgaBuffer_info.mRefreshMode = rgaBuffer_info.mRefreshInfo.mRefreshMode_;
	}
	EB_ALOGD_IF("mRefreshMode = %d\n", rgaBuffer_info.mRefreshMode);

	if (rgaBuffer_info.mRefreshMode == EPD_FORCE_FULL) {
		check_transition_rendering();
		clear_fullmode_num();
	}
	update_force_temperature();
	update_enable_waveform_fix();

	if (rgaBuffer_info.diff == 2) {
		if (rgaBuffer_info.mRefreshMode == EPD_PART_GC16)
			rgaBuffer_info.mRefreshMode = EPD_FULL_GC16;
		else if (rgaBuffer_info.mRefreshMode == EPD_PART_GL16)
			rgaBuffer_info.mRefreshMode = EPD_FULL_GL16;
		else if (rgaBuffer_info.mRefreshMode == EPD_PART_GLD16)
			rgaBuffer_info.mRefreshMode = EPD_FULL_GLD16;
		else if (rgaBuffer_info.mRefreshMode == EPD_PART_GLR16)
			rgaBuffer_info.mRefreshMode = EPD_FULL_GLR16;
	}

	switch (rgaBuffer_info.mRefreshMode) {
		case EPD_PART_GC16:
		case EPD_PART_GL16:
			EBookDropPrevBuffer();
			if (normal_support_repair && set_normal_repair()) {
				rgaBuffer_info.eRkcfaAlgoType = RKCFA_TYPE_REGAL;
				rgaBuffer_info.drop_prev = 0;
			}
			break;
		case EPD_FULL_GLD16:
		case EPD_FULL_GLR16:
		case EPD_PART_GLD16:
		case EPD_PART_GLR16:
			EBookDropPrevBuffer();
			if (ebc_support_regal) {
				rgaBuffer_info.eRkcfaAlgoType = RKCFA_TYPE_REGAL;
				rgaBuffer_info.drop_prev = 0;
			}
			break;
		case EPD_A2:
		case EPD_A2_FAST:
		case EPD_DU:
		case EPD_DU4:
			rgaBuffer_info.eRkcfaAlgoType = RKCFA_TYPE_A2;
			rgaBuffer_info.undroppable = 0;
			if (!is_fast_refresh_mode(gLastEpdMode)) {
				rgaBuffer_info.undroppable = 1;
				rgaBuffer_info.mRefreshMode = EPD_PART_GLR16;
				rgaBuffer_info.bClearA2comp = true;
			}
			break;
		case EPD_FORCE_FULL:
		case EPD_RESUME:
			rgaBuffer_info.mRefreshMode = EPD_FORCE_FULL;
			rgaBuffer_info.undroppable = 1;
			if (is_fast_refresh_mode(rgaBuffer_info.mRefreshInfo.mRefreshMode_)) {
				rgaBuffer_info.eRkcfaAlgoType = RKCFA_TYPE_A2;
				rgaBuffer_info.bClearA2comp = true;
			} else if (ebc_support_regal && set_force_full_use_regal()) {
				rgaBuffer_info.eRkcfaAlgoType = RKCFA_TYPE_REGAL;
				rgaBuffer_info.drop_prev = 0;
			}
			break;
		case EPD_SUSPEND:
		case EPD_POWER_OFF:
			rgaBuffer_info.mRefreshMode = EPD_FORCE_FULL;
			rgaBuffer_info.undroppable = 1;
			if (ebc_support_regal && set_force_full_use_regal()) {
				rgaBuffer_info.eRkcfaAlgoType = RKCFA_TYPE_REGAL;
				rgaBuffer_info.drop_prev = 0;
			}
			break;
		default:
			break;
	}

	gLastEpdMode = rgaBuffer_info.mRefreshInfo.mRefreshMode_;

	return 0;
}

int EBookCvtCommit::ConvertToY8ByRkcfa(rgaBuffer_info_t &rgaBuffer_info)
{
	EB_ALOGD_IF("fb fd = %d", rgaBuffer_info.fb_fd);
	char value[PROPERTY_VALUE_MAX];
	void *ptr_c2p_curr_buf_addr = NULL;
	void *ptr_c2p_next_buf_addr = NULL;
	c2p_buf_info_t c2p_curr_buf, c2p_next_buf;
	c2p_curr_buf.cfa_fd = -1;
	c2p_next_buf.cfa_fd = -1;
	GetC2pBufUseCfaFd(c2p_curr_buf, gray_cur_fd);
	GetC2pBufUseCfaFd(c2p_next_buf, gray16_fd);

	rkcfa_para.eAlgoType = rgaBuffer_info.eRkcfaAlgoType;
	rkcfa_para.eCfaPattern = convert_panel_color_to_rkcfa_pattern(rgaBuffer_info.panel_color);
	rkcfa_para.eDisplayMode = rgaBuffer_info.mRefreshMode;
	rkcfa_para.pSrcBuffer = (unsigned char *)rgaBuffer_info.fb_vir;
	rkcfa_para.nSrcBufFd = rgaBuffer_info.fb_fd;
	rkcfa_para.pDstBuffer = (unsigned char *)gray16_buffer;
	rkcfa_para.nDstBufFd = gray16_fd;
	rkcfa_para.pPrevBuffer = (unsigned char *)gray_cur_buffer;
	rkcfa_para.nPrevBufFd = gray_cur_fd;
	rkcfa_para.pPrevC2pBuffer = (unsigned char *)c2p_curr_buf.buf;
	rkcfa_para.nPrevC2pBufFd = c2p_curr_buf.fd;
	rkcfa_para.pCurrC2pBuffer = (unsigned char *)c2p_next_buf.buf;
	rkcfa_para.nCurrC2pBufFd = c2p_next_buf.fd;
	property_get("persist.ebook.contgain", value, "64");
	rkcfa_para.nContrastGain = atoi(value);  // contrast gain,   range: [0, 128], default: 64
	property_get("persist.ebook.satugain", value, "64");
	rkcfa_para.nSaturationGain = atoi(value);  // saturation gain, range: [0, 128], default: 64
	property_get("persist.ebook.lumagain", value, "64");
	rkcfa_para.nLuminanceGain = atoi(value);  // luminance gain,  range: [0, 128], default: 64
	property_get("persist.ebook.shargain", value, "32");
	rkcfa_para.nSharpenGain = atoi(value);  // sharpen gain,  range: [0, 128], default: 32

	// 黑白屏和彩屏差异配置
	if (rgaBuffer_info.panel_color == 0) {
		rkcfa_para.eImgFormat = RKCFA_FMT_GRAY;  // input image format, one of the RGB family
		rkcfa_para.nSrcWidStride = ebc_buf_info.width * 1;  // unit: byte,  x4 for RGBA8888 buffer
		rkcfa_para.nSrcHgtStride = ebc_buf_info.height;  // unit: pixel, no padding on the input buffer in this case
		property_get("persist.ebook.contequal", value, "0");
		rkcfa_para.bContrastEqual = atoi(value);  // contrast equal dis/enable, range: [0, 1], default: 0
	} else {
		rkcfa_para.eImgFormat = RKCFA_FMT_RGBA8888;  // input image format, one of the RGB family
		rkcfa_para.nSrcWidStride = ebc_buf_info.width * 4;  // unit: byte,  x4 for RGBA8888 buffer
		rkcfa_para.nSrcHgtStride = ebc_buf_info.height;  // unit: pixel, no padding on the input buffer in this case
		property_get("persist.ebook.defalsecolor", value, "0");
		rkcfa_para.bDeFalseColor4Gray = atoi(value);  // remove falsecolor effect, 0: disable, 1: enable, default: 0
	}

	// A2 模式相关配置
	property_get("persist.ebook.a2modulate", value, "1");
	rkcfa_para.bA2Modulate = atoi(value); // switch modulate ON or OFF for A2 type, solving regular pseudo-textures, default: ON
	if (rgaBuffer_info.bClearA2comp) {
		rkcfa_para.nA2CompLevel = 0;
		EB_ALOGD_IF("clear a2 compensation once.");
	} else {
		property_get("persist.ebook.a2complevel", value, "64");
		rkcfa_para.nA2CompLevel = atoi(value);  // A2 compensation level, range: [0, 128], default: 64
	}
	property_get("persist.ebook.a2algotype", value, "1");
	rkcfa_para.nA2AlgoType = atoi(value);  // A2 algorithm type, default: 1

	// normal or regal 模式相关配置
	property_get("persist.ebook.regaltype", value, "0");
	rkcfa_para.nRegalType = atoi(value); // regal algorithm type
	property_get("persist.ebook.gray256_enable", value, "0");
	rkcfa_para.bDither = atoi(value); // do dither on regal or normal

	// 色彩拉伸属性，是否拉伸建议按是否抖动差异配置
	if (rkcfa_para.eAlgoType == RKCFA_TYPE_A2) {
		property_get("persist.ebook.a2_stretchblack", value, "31");
		rkcfa_para.nStretchBlack = atoi(value); // stretch black level, range: [0, 127], default: 31
		property_get("persist.ebook.a2_stretchwhite", value, "224");
		rkcfa_para.nStretchWhite = atoi(value); // stretch white level, range: [128, 255], default: 224
	} else if (rkcfa_para.eAlgoType != RKCFA_TYPE_A2 && rkcfa_para.bDither) {
		property_get("persist.ebook.gray256_stretchblack", value, "0");
		rkcfa_para.nStretchBlack = atoi(value); // stretch black level, range: [0, 127], default: 0
		property_get("persist.ebook.gray256_stretchwhite", value, "255");
		rkcfa_para.nStretchWhite = atoi(value); // stretch white level, range: [128, 255], default: 255
	} else {
		property_get("persist.ebook.stretchblack", value, "0");
		rkcfa_para.nStretchBlack = atoi(value); // stretch black level, range: [0, 127], default: 0
		property_get("persist.ebook.stretchwhite", value, "255");
		rkcfa_para.nStretchWhite = atoi(value); // stretch white level, range: [128, 255], default: 255
	}

	if (rkcfa_proc(rkcfa_ctx, &rkcfa_para))
		EB_ALOGE("rkcfa_proc failed!!!!");

	return 0;
}

int EBookCvtCommit::EbcCommitWhiteFrame(rgaBuffer_info_t &rgaBuffer_info)
{
	bool drop = true;
	if (rgaBuffer_info.drop_prev)
		drop = EBookDropPrevBuffer();
	else
		drop = false;
	if (!drop)
		last_show_time_line = show_time_line;

	rgaBuffer_info.drop_prev = 0;

	c2p_buf_info_t c2p_buf;
	c2p_buf.cfa_fd = -1;
	GetC2pBufUseCfaFd(c2p_buf, gray16_fd);
	rgabuf_sync_start(c2p_buf.fd);
	memset(c2p_buf.buf, 0xff, ebc_buf_info.width * ebc_buf_info.height);
	rgabuf_sync_end(c2p_buf.fd);
	memset(gray16_buffer, 0xf0, ebc_buf_info.width * ebc_buf_info.height);

	gray_pre_buffer = gray_cur_buffer;
	gray_pre_fd = gray_cur_fd;
	gray_cur_buffer = gray16_buffer;
	gray_cur_fd = gray16_fd;

	DumpLayer("rkcfa", DUMP_RKCFA, {.buffer = gray16_buffer, .width = ebc_buf_info.width,
		  .height = ebc_buf_info.height, .format = DRM_FORMAT_Y8},
		  rgaBuffer_info.mRefreshMode, rgaBuffer_info.buffer_time_line);

	commit_buf_info.win_x1 = 0;
	commit_buf_info.win_x2 = ebc_buf_info.width;
	commit_buf_info.win_y1 = 0;
	commit_buf_info.win_y2 = ebc_buf_info.height;
	commit_buf_info.epd_mode = EPD_DU4;
	commit_buf_info.undroppable = rgaBuffer_info.undroppable;

	EB_ALOGD_IF("mode = %d, (x1,x2,y1,y2) = (%d,%d,%d,%d) ", rgaBuffer_info.mRefreshMode,
			commit_buf_info.win_x1, commit_buf_info.win_x2,
			commit_buf_info.win_y1, commit_buf_info.win_y2);

	if (ioctl(ebc_fd, EBC_SEND_BUFFER, &commit_buf_info) != 0) {
		EB_ALOGE("EBC_SEND_BUFFER failed\n");
		return -1;
	}

	show_time_line = rgaBuffer_info.buffer_time_line;

	if (ioctl(ebc_fd, EBC_GET_BUFFER, &commit_buf_info) != 0) {
		EB_ALOGE("EBC_GET_BUFFER failed\n");
		return -1;
	}

	unsigned long vaddr_real = intptr_t(ebc_buffer_base);
	gray16_buffer = (int*)(vaddr_real + commit_buf_info.offset);
	gray16_fd = commit_buf_info.dma_buf_fd;

	return 0;
}

int EBookCvtCommit::EbcCommit(rgaBuffer_info_t &rgaBuffer_info)
{
	bool drop = true;
	if (rgaBuffer_info.drop_prev)
		drop = EBookDropPrevBuffer();
	else
		drop = false;
	if (!drop)
		last_show_time_line = show_time_line;

	gray_pre_buffer = gray_cur_buffer;
	gray_pre_fd = gray_cur_fd;
	gray_cur_buffer = gray16_buffer;
	gray_cur_fd = gray16_fd;

	DumpLayer("rkcfa", DUMP_RKCFA, {.buffer = gray16_buffer, .width = ebc_buf_info.width,
		  .height = ebc_buf_info.height, .format = DRM_FORMAT_Y8},
		  rgaBuffer_info.mRefreshMode, rgaBuffer_info.buffer_time_line);

	commit_buf_info.win_x1 = 0;
	commit_buf_info.win_x2 = ebc_buf_info.width;
	commit_buf_info.win_y1 = 0;
	commit_buf_info.win_y2 = ebc_buf_info.height;
	commit_buf_info.epd_mode = rgaBuffer_info.mRefreshMode;
	commit_buf_info.undroppable = rgaBuffer_info.undroppable;

	EB_ALOGD_IF("mode = %d, (x1,x2,y1,y2) = (%d,%d,%d,%d) ", rgaBuffer_info.mRefreshMode,
			commit_buf_info.win_x1, commit_buf_info.win_x2,
			commit_buf_info.win_y1, commit_buf_info.win_y2);

	if (ioctl(ebc_fd, EBC_SEND_BUFFER, &commit_buf_info) != 0) {
		EB_ALOGE("EBC_SEND_BUFFER failed\n");
		return -1;
	}

	show_time_line = rgaBuffer_info.buffer_time_line;

	if (ioctl(ebc_fd, EBC_GET_BUFFER, &commit_buf_info) != 0) {
		EB_ALOGE("EBC_GET_BUFFER failed\n");
		return -1;
	}

	unsigned long vaddr_real = intptr_t(ebc_buffer_base);
	gray16_buffer = (int*)(vaddr_real + commit_buf_info.offset);
	gray16_fd = commit_buf_info.dma_buf_fd;

	return 0;
}
