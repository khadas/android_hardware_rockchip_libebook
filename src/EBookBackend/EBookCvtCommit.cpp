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
// Use im2d api
#include <im2d.hpp>
#include "RockchipRga.h"
#include "sw-sync/sw_sync.h"
#include "utils.h"
#include "EBookBackend/EBookBackend.h"
#include "EBookBackend/EBookCvtCommit.h"
#include "buffer/drm_fourcc.h"
#include "utils/Log.h"
#include "utils/Effect.h"
#include "EBookType.h"

#include <sys/ioctl.h>
#include <fcntl.h>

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
	mPtrRgba8888CacheBQ_(std::make_shared<EBookBufferQueue>(2)),
	mPtrC2PCacheBQ_(std::make_shared<EBookBufferQueue>(5))
{
}

EBookCvtCommit::~EBookCvtCommit() {
	munmap(ebc_buffer_base, EINK_FB_SIZE * 4);
	if (ebc_fd > 0) {
		close(ebc_fd);
		ebc_fd = -1;
	}

	rkcfa_deinit(rkcfa_ctx);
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

	ebc_buffer_base = mmap(0, EINK_FB_SIZE * 4, PROT_READ | PROT_WRITE, MAP_SHARED, ebc_fd, 0);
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

	ioctl(ebc_fd, EBC_GET_NORMAL_REPAIR, &normalSupportRegal);

	int output_format = ebc_buf_info.panel_color ? DRM_FORMAT_ABGR8888 : DRM_FORMAT_NV12;
	for (int i = 0; i < MaxRgaBuffers; i ++) {
		if (AllocRgaBuffer(rgaBuffers[i], RGA_BUFFER_EBOOK_CACHE, ebc_buf_info.width, ebc_buf_info.height, output_format)) {
			EB_ALOGE("%s: Failed to allocate rga buffer with size %dx%d", __FUNCTION__, ebc_buf_info.width, ebc_buf_info.height);
			return -1;
		}
	}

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

	if (ebc_buf_info.panel_color) {
		rkcfa_para.ePlatform = (rkcfa_platform)ebc_buf_info.panel_color;  // target hardware platform
		rkcfa_para.eAlgoType = RKCFA_TYPE_DEFAULT;  // CFA algorithm type
		rkcfa_para.eImgFormat = RKCFA_FMT_RGBA8888;  // input image format, one of the RGB family
		rkcfa_para.nImgWid = ebc_buf_info.width;  // unit: pixel
		rkcfa_para.nImgHgt = ebc_buf_info.height;  // unit: pixel
		rkcfa_para.nSrcWidStride = ebc_buf_info.width * 4;  // unit: byte,  x4 for RGBA8888 buffer
		rkcfa_para.nSrcHgtStride = ebc_buf_info.height;  // unit: pixel, no padding on the input buffer in this case
		rkcfa_para.nDstWidStride = ebc_buf_info.width * 1;  // unit: byte,  x1 for gray buffer
		rkcfa_para.nDstHgtStride = ebc_buf_info.height;  // unit: pixel, no padding on the output buffer in this case
		rkcfa_para.nPrevWidStride = ebc_buf_info.width;
		rkcfa_para.nPrevHgtStride = ebc_buf_info.height;
		rkcfa_para.nPrevC2pWidStride = ebc_buf_info.width;
		rkcfa_para.nPrevC2pHgtStride = ebc_buf_info.height;
		rkcfa_para.nCurrC2pWidStride = ebc_buf_info.width;
		rkcfa_para.nCurrC2pHgtStride = ebc_buf_info.height;
		rkcfa_para.bDither = 0;  // with dither ON or OFF
		rkcfa_para.bA2Modulate = 1; // switch modulate ON or OFF for A2 type, solving regular pseudo-textures, default: ON
		rkcfa_para.nStretchBlack = 31; // stretch black level, range: [0, 127], default: 31
		rkcfa_para.nStretchWhite = 224; // stretch white level, range: [128, 255], default: 224
		rkcfa_para.nContrastGain = 64;  // contrast gain,   range: [0, 128], default: 64
		rkcfa_para.nSaturationGain = 64;  // saturation gain, range: [0, 128], default: 64
		rkcfa_para.nLuminanceGain = 64;  // luminance gain,  range: [0, 128], default: 64
	} else {
		rkcfa_para.ePlatform = RKCFA_PLAT_COMMON;  // target hardware platform
		rkcfa_para.eAlgoType = RKCFA_TYPE_A2;  // CFA algorithm type
		rkcfa_para.eImgFormat = RKCFA_FMT_GRAY;  // input image format, one of the RGB family
		rkcfa_para.nImgWid = ebc_buf_info.width;  // unit: pixel
		rkcfa_para.nImgHgt = ebc_buf_info.height;  // unit: pixel
		rkcfa_para.nSrcWidStride = ebc_buf_info.width * 1;  // unit: byte,  x4 for RGBA8888 buffer
		rkcfa_para.nSrcHgtStride = ebc_buf_info.height;  // unit: pixel, no padding on the input buffer in this case
		rkcfa_para.nDstWidStride = ebc_buf_info.width * 1;  // unit: byte,  x1 for gray buffer
		rkcfa_para.nDstHgtStride = ebc_buf_info.height;  // unit: pixel, no padding on the output buffer in this case
		rkcfa_para.nPrevWidStride = ebc_buf_info.width;
		rkcfa_para.nPrevHgtStride = ebc_buf_info.height;
		rkcfa_para.nPrevC2pWidStride = ebc_buf_info.width;
		rkcfa_para.nPrevC2pHgtStride = ebc_buf_info.height;
		rkcfa_para.nCurrC2pWidStride = ebc_buf_info.width;
		rkcfa_para.nCurrC2pHgtStride = ebc_buf_info.height;
		rkcfa_para.bDither = 0;  // with dither ON or OFF
		rkcfa_para.bA2Modulate = 1; // switch modulate ON or OFF for A2 type, solving regular pseudo-textures, default: ON
		rkcfa_para.nStretchBlack = 31; // stretch black level, range: [0, 127], default: 31
		rkcfa_para.nStretchWhite = 224; // stretch white level, range: [128, 255], default: 224
		rkcfa_para.nContrastGain = 64;  // contrast gain,   range: [0, 128], default: 64
		rkcfa_para.nSaturationGain = 64;  // saturation gain, range: [0, 128], default: 64
		rkcfa_para.nLuminanceGain = 64;  // luminance gain,  range: [0, 128], default: 64
	}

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
	if (power_mode)
		ioctl(ebc_fd, EBC_SET_FB_UNBLANK, NULL);
	else
		ioctl(ebc_fd, EBC_SET_FB_BLANK, NULL);

	return 0;
}

void EBookCvtCommit::Queue(std::shared_ptr<EBookBackendContext> abCtx)
{
	// ATRACE_CALL();

	iTimeline_++;
	EB_ALOGD_IF("%s, line = %d, FrameNo = %d", __FUNCTION__, __LINE__, iTimeline_);
	abCtx->iFenceTimeline_ = iTimeline_;
	sprintf(cFenceName_, "EBook-%d", abCtx->iFenceTimeline_);
	int iFinishFence =
		sw_sync_fence_create(timeline_fd_, cFenceName_, abCtx->iFenceTimeline_);
	abCtx->ufCurrentFinishFence_.Set(iFinishFence);

	EB_ALOGD_IF("\tFrameNo=%d Creat Fence %s next-Buffer-Id=0x%" PRIx64
				" iFinishFence=%d refreshMode=%d onceFullRefresh=%s",
				abCtx->iFenceTimeline_, cFenceName_,
				abCtx->mNext_.mBufferInfo_.uBufferId_, iFinishFence,
				abCtx->mRefreshMode_, abCtx->bOnceFullRefresh_ ? "true" : "false");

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

	CacheBuffer(abCtx);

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

	if (dstBuffer && dstBuffer->GetFourccFormat() == format)
		return 0;

	dstBuffer = NULL;

	if (type == RGA_BUFFER_C2P_CACHE) {
		mPtrCacheBQ = mPtrC2PCacheBQ_;
	} else {
		if (format == DRM_FORMAT_ABGR8888)
			mPtrCacheBQ = mPtrRgba8888CacheBQ_;
		else
			mPtrCacheBQ = mPtrY8CacheBQ_;
	}

	dstBuffer = mPtrCacheBQ->DequeueBuffer(
		width, height, width, format, 0, format == DRM_FORMAT_ABGR8888 ? "EBookRgbaNext" : "EBookY8Next");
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

	rga_buffer_handle_t src_handle = importbuffer_fd(
		srcBuffer.mBufferInfo_.iFd_, srcBuffer.mBufferInfo_.iSize_);
	if (src_handle == 0)
	{
		EB_ALOGE("src import fail, w=%d, h=%d format=%s",
					srcBuffer.mBufferInfo_.iWidth_,
					srcBuffer.mBufferInfo_.iHeight_,
					getDrmFourccString(srcBuffer.mBufferInfo_.iFormat_));
		return -1;
	}

	int src_rga_format = 0;
	if (srcBuffer.mBufferInfo_.iFormat_ == DRM_FORMAT_XBGR8888)
		src_rga_format = fourcc_cvt_to_rga_format(DRM_FORMAT_ABGR8888);
	else
		src_rga_format =
			fourcc_cvt_to_rga_format(srcBuffer.mBufferInfo_.iFormat_);

	src = wrapbuffer_handle(src_handle, srcBuffer.mBufferInfo_.iWidth_,
							srcBuffer.mBufferInfo_.iHeight_, src_rga_format,
							srcBuffer.mBufferInfo_.iStride_,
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

	rga_buffer_handle_t dst_handle =
		importbuffer_fd(dstBuffer->GetFd(), dstBuffer->GetSize());
	if (dst_handle == 0)
	{
		EB_ALOGE("dst import fail, w=%d, h=%d format=%s", dstBuffer->GetWidth(),
					dstBuffer->GetHeight(),
					getDrmFourccString(dstBuffer->GetFourccFormat()));
		if (src_handle) releasebuffer_handle(src_handle);
		return -1;
	}

	int dst_rga_format = 0;
	if (dstBuffer->GetFourccFormat() == DRM_FORMAT_XBGR8888)
		dst_rga_format = fourcc_cvt_to_rga_format(DRM_FORMAT_ABGR8888);
	else
		dst_rga_format = fourcc_cvt_to_rga_format(dstBuffer->GetFourccFormat());

	dst =
		wrapbuffer_handle(dst_handle, dstBuffer->GetWidth(),
							dstBuffer->GetHeight(), dstBuffer->GetFourccFormat(),
							dstBuffer->GetStride(), dstBuffer->GetHeightStride());

	// Set src rect info
	dst_rect.x      = 0;
	dst_rect.y      = 0;
	dst_rect.width  = ALIGN_DOWN(dstBuffer->GetWidth(), YUV_ALIGN);
	dst_rect.height = ALIGN_DOWN(dstBuffer->GetHeight(), YUV_ALIGN);

	// 输出色域修改为 BT601 FULL RANGE
	if (srcIsRgb && !dstIsRgb)
	{
		dst.color_space_mode = IM_RGB_TO_YUV_BT601_FULL;
	}

	// Call Im2d 格式转换
	IM_STATUS im_state =
		improcess(src, dst, pat, src_rect, dst_rect, pat_rect, 0);

	if (im_state == IM_STATUS_SUCCESS)
	{
		EB_ALOGD_IF("call im2d convert %s to %s Success",
					getDrmFourccString(srcBuffer.mBufferInfo_.iFormat_),
					getDrmFourccString(dstBuffer->GetFourccFormat()));

		if (src_handle) releasebuffer_handle(src_handle);
		if (dst_handle) releasebuffer_handle(dst_handle);
		return 0;
	}

	if (src_handle) releasebuffer_handle(src_handle);
	if (dst_handle) releasebuffer_handle(dst_handle);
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
	int ret = sw_sync_timeline_inc(timeline_fd_,
									abCtx->iFenceTimeline_ - iCurrentTimeline_);
	if (ret)
	{
		EB_ALOGE("Failed to increment sync timeline %d", ret);
		return ret;
	}

	iCurrentTimeline_ = abCtx->iFenceTimeline_;

	// Wait FinishFence
	if (abCtx->ufCurrentFinishFence_.get() > 0)
	{
		ret = sync_wait(abCtx->ufCurrentFinishFence_.get(), 1500);
		if (ret)
		{
			EB_ALOGE("Failed to wait for acquire %d/%d 1500ms",
						abCtx->ufCurrentFinishFence_.get(), ret);
			return ret;
		}
	}

	return 0;
}

static int DumpSurfaceCount[DUMP_LAYER_TYPE_CNT] = {0};
int EBookCvtCommit::DumpLayer(const char* layer_name, enum DumpLayerType type, DumpBufInfo buf, int mode)
{
	size_t layer_size = 0;
	void *buffer = NULL;
	int layer_width = 0, layer_height = 0;
	int dump_layer_cnt;
	bool multiframe = false;

	char pro_value[PROPERTY_VALUE_MAX];
	property_get("vendor.ebook.dump", pro_value, "0");
	int value = atoi(pro_value), index = -1;
	if (value == 0)
		return 0;

	char pro_multiframe[PROPERTY_VALUE_MAX];
	property_get("vendor.ebook.dump_multiframe", pro_multiframe, "0");
	if (!strcmp(pro_multiframe, "true"))
		dump_layer_cnt = 20;
	else
		dump_layer_cnt = atoi(pro_multiframe);
	if (dump_layer_cnt >= 1)
		multiframe = true;
	else
		dump_layer_cnt = 20;

	for (int i = 0; i < DUMP_LAYER_TYPE_CNT; i++) {
		if (type & (1 << i) && value & (1 << i)) {
			index = i;
			if (DumpSurfaceCount[i] <= 0)
				DumpSurfaceCount[i] = dump_layer_cnt;
		} else if (type & (1 << i)) {
			DumpSurfaceCount[i] = 0;
		}
	}
	if (index < 0) {
		EB_ALOGD("dump layer type %d not support", type);
		return -1;
	}

	if (buf.buffer) {
		buffer = buf.buffer;
		EB_ALOGD("dump surface layer_name: %s, w:%d, h:%d",
					layer_name, layer_width, layer_height);
	} else if (buf.mbuffer) {
		int ret = buf.mbuffer->Lock(&buffer);
		if (ret) {
			EB_ALOGE("dump surface layer_name: %s, no buffer", layer_name);
			return -1;
		}
	} else if (buf.fd > 0) {
		buffer = mmap(NULL, buf.size, PROT_READ, MAP_SHARED, buf.fd, 0);
		if (buffer == MAP_FAILED) {
			EB_ALOGE("dump surface layer_name: %s, mmap fail", layer_name);
			return -1;
		}
	} else {
		EB_ALOGE("dump surface layer_name: %s, no buffer", layer_name);
		return -1;
	}
	layer_width = buf.width;
	layer_height = buf.height;
	layer_size = buf.size;

	char data_name[100];
	FILE * pfile = NULL;
	system("mkdir /data/dump/ && chmod /data/dump/ 777 ");
	if (!multiframe) {
		if (mode >= 0)
			sprintf(data_name,"/data/dump/dmlayer_%s_%d_%d_%d_%d.bin", layer_name,
				dump_layer_cnt - DumpSurfaceCount[index] + 1, mode, layer_width,layer_height);
		else
			sprintf(data_name,"/data/dump/dmlayer_%s_%d_%d_%d.bin", layer_name,
				dump_layer_cnt - DumpSurfaceCount[index] + 1, layer_width, layer_height);
		pfile = fopen(data_name,"wb");
	} else {
		sprintf(data_name,"/data/dump/dmlayer_%s_%d_%d.bin", layer_name, layer_width, layer_height);
		if (DumpSurfaceCount[index] == dump_layer_cnt)
			pfile = fopen(data_name,"wb");
		else
			pfile = fopen(data_name,"ab");
	}

	if(pfile) {
		fwrite(buffer, layer_size, 1, pfile);
		fflush(pfile);
		fclose(pfile);
	} else {
		EB_ALOGE("Open %s fail", data_name);
	}

	if (buf.mbuffer)
		buf.mbuffer->UnLock(buffer);
	if (buf.fd > 0)
		munmap(buffer, buf.size);

	DumpSurfaceCount[index]--;
	if(DumpSurfaceCount[index] <= 0)
		snprintf(pro_value, sizeof(pro_value), "%d", value & ~type);
		property_set("debug.dump", pro_value);

	return 0;
}

int EBookCvtCommit::Rgba8888CopyByRga(std::shared_ptr<EBookBuffer> &dstBuffer, const EBookImageInfo &srcBuffer)
{
	// ATRACE_CALL();

	if (!dstBuffer || dstBuffer->GetFourccFormat() != DRM_FORMAT_ABGR8888)
		if (AllocRgaBuffer(dstBuffer, RGA_BUFFER_EBOOK_CACHE, ebc_buf_info.width, ebc_buf_info.height, DRM_FORMAT_ABGR8888))
			return -1;

	int ret = ConvertByRga(srcBuffer, dstBuffer);
	if (ret)
		return ret;

	return 0;
}

int EBookCvtCommit::Rgba8888ToGray256ByRga(std::shared_ptr<EBookBuffer> &dstBuffer, const EBookImageInfo &srcBuffer)
{
	// ATRACE_CALL();

	if (!dstBuffer || dstBuffer->GetFourccFormat() != DRM_FORMAT_NV12)
		if (AllocRgaBuffer(dstBuffer, RGA_BUFFER_EBOOK_CACHE, ebc_buf_info.width, ebc_buf_info.height, DRM_FORMAT_NV12))
			return -1;

	int ret = ConvertByRga(srcBuffer, dstBuffer);
	if (ret)
		return ret;

	DumpLayer("y8", DUMP_Y8, {.mbuffer = dstBuffer, .width = ebc_buf_info.width,
		.height = ebc_buf_info.height, .size = ebc_buf_info.width * ebc_buf_info.height}, -1);

	return 0;
}

int EBookCvtCommit::PostEink(int *buffer, int mode, int dropable)
{
	// ATRACE_CALL();

	DumpLayer("y4", DUMP_Y4, {.buffer = buffer, .width = ebc_buf_info.width,
		.height = ebc_buf_info.height, .size = ebc_buf_info.width * ebc_buf_info.height}, mode);

	commit_buf_info.win_x1 = 0;
	commit_buf_info.win_x2 = ebc_buf_info.width;
	commit_buf_info.win_y1 = 0;
	commit_buf_info.win_y2 = ebc_buf_info.height;
	commit_buf_info.epd_mode = mode;
	commit_buf_info.dropable = dropable;

	if (mode == EPD_SUSPEND || mode == EPD_POWER_OFF) {
		commit_buf_info.epd_mode = EPD_FORCE_FULL;
		commit_buf_info.dropable = 1;
	} else if (mode == EPD_FORCE_FULL) {
		commit_buf_info.dropable = 1;
	}

	EB_ALOGD_IF("%s, line = %d ,mode = %d, (x1,x2,y1,y2) = (%d,%d,%d,%d) ",
				__FUNCTION__, __LINE__, mode, commit_buf_info.win_x1, commit_buf_info.win_x2,
				commit_buf_info.win_y1, commit_buf_info.win_y2);

	if (ioctl(ebc_fd, EBC_SEND_BUFFER, &commit_buf_info) != 0) {
		EB_ALOGE("EBC_SEND_BUFFER failed\n");
		return -1;
	}

	if (ioctl(ebc_fd, EBC_GET_BUFFER, &commit_buf_info) != 0) {
		EB_ALOGE("EBC_GET_BUFFER failed\n");
		return -1;
	}

	unsigned long vaddr_real = intptr_t(ebc_buffer_base);
	gray16_buffer = (int*)(vaddr_real + commit_buf_info.offset);
	gray16_fd = commit_buf_info.dma_buf_fd;

	return 0;
}

static int fullmode_num = 50;
static int frame_count = -1;
static int bw_repair_en = 1;
static int diff_percent = 50;

int EBookCvtCommit::ConvertToY8Color(struct rgaBuffer_info_t &rgaBuffer_info)
{
	EB_ALOGD_IF("%s", __FUNCTION__);
	void *fb_vir = rgaBuffer_info.fb_vir;
	int epd_mode = rgaBuffer_info.mRefreshMode;
	int fb_fd = rgaBuffer_info.fb_fd;
	bool repeat_proc = false;

	void *ptr_c2p_curr_buf_addr = NULL;
	void *ptr_c2p_next_buf_addr = NULL;
	c2p_buf_info_t c2p_curr_buf, c2p_next_buf;
	c2p_curr_buf.cfa_fd = -1;
	c2p_next_buf.cfa_fd = -1;
	GetC2pBufUseCfaFd(c2p_curr_buf, gray_cur_fd);
	GetC2pBufUseCfaFd(c2p_next_buf, gray16_fd);

	rkcfa_para.eAlgoType = RKCFA_TYPE_DEFAULT;  // CFA algorithm type
	rkcfa_para.eDisplayMode = epd_mode;
	rkcfa_para.pSrcBuffer = (unsigned char *)fb_vir;
	rkcfa_para.nSrcBufFd = fb_fd;
	rkcfa_para.pDstBuffer = (unsigned char *)gray16_buffer;
	rkcfa_para.nDstBufFd = gray16_fd;
	rkcfa_para.pPrevBuffer = (unsigned char *)gray_cur_buffer;
	rkcfa_para.nPrevBufFd = gray_cur_fd;
	rkcfa_para.pPrevC2pBuffer = (unsigned char *)c2p_curr_buf.buf;
	rkcfa_para.nPrevC2pBufFd = c2p_curr_buf.fd;
	rkcfa_para.pCurrC2pBuffer = (unsigned char *)c2p_next_buf.buf;
	rkcfa_para.nCurrC2pBufFd = c2p_next_buf.fd;

	char value[PROPERTY_VALUE_MAX];
	property_get("persist.ebook.contgain", value, "64");
	rkcfa_para.nContrastGain = atoi(value);  // contrast gain,   range: [0, 128], default: 64
	property_get("persist.ebook.satugain", value, "64");
	rkcfa_para.nSaturationGain = atoi(value);  // saturation gain, range: [0, 128], default: 64
	property_get("persist.ebook.lumagain", value, "64");
	rkcfa_para.nLuminanceGain = atoi(value);  // luminance gain,  range: [0, 128], default: 64
	property_get("persist.ebook.shargain", value, "32");
	rkcfa_para.nSharpenGain = atoi(value);  // sharpen gain,  range: [0, 128], default: 32

	property_get("persist.ebook.defalsecolor", value, "0");
	rkcfa_para.bDeFalseColor4Gray = atoi(value);  // remove falsecolor effect, 0: disable, 1: enable, default: 0

	property_get("persist.ebook.a2modulate", value, "1");
	rkcfa_para.bA2Modulate = atoi(value); // switch modulate ON or OFF for A2 type, solving regular pseudo-textures, default: ON
	if (close_a2comp) {
		rkcfa_para.nA2CompLevel = 0;
		repeat_proc = true;
		close_a2comp = false;
		EB_ALOGD_IF("%s: close a2 compensation once.", __FUNCTION__);
	} else {
		property_get("persist.ebook.a2complevel", value, "64");
		rkcfa_para.nA2CompLevel = atoi(value);  // A2 compensation level, range: [0, 128], default: 64
	}
	property_get("persist.ebook.a2algotype", value, "1");
	rkcfa_para.nA2AlgoType = atoi(value);  // A2 algorithm type, default: 1

	property_get("persist.ebook.regaltype", value, "0");
	rkcfa_para.nRegalType = atoi(value); // regal algorithm type
	property_get("persist.ebook.gray256_enable", value, "0");
	rkcfa_para.bDither = atoi(value); // do dither on regal or normal

	property_get("persist.ebook.normal_support_regal", value, "1");
	int normal_support_regal = atoi(value);

	if (epd_mode == EPD_A2
		|| epd_mode == EPD_A2_FAST
		|| epd_mode == EPD_DU
		|| epd_mode == EPD_AUTO_DU
		|| epd_mode == EPD_DU4
		|| epd_mode == EPD_AUTO_DU4) {
		rkcfa_para.eAlgoType = RKCFA_TYPE_A2;  // CFA algorithm type
	} else if (epd_mode == EPD_FULL_GLD16
		|| epd_mode == EPD_FULL_GLR16
		|| epd_mode == EPD_PART_GLD16
		|| epd_mode == EPD_PART_GLR16
		|| (epd_mode == EPD_FORCE_FULL && set_force_full_use_regal())
		|| ((epd_mode == EPD_PART_GL16 || epd_mode == EPD_PART_GC16) && (normalSupportRegal == 1 && normal_support_regal == 1))) {
		rkcfa_para.eAlgoType = RKCFA_TYPE_REGAL;  // do regal use rkcfa
	}

	if (rkcfa_para.eAlgoType == RKCFA_TYPE_A2 || rkcfa_para.bDither) {
		property_get("persist.ebook.stretchblack", value, "31");
		rkcfa_para.nStretchBlack = atoi(value); // stretch black level, range: [0, 127], default: 31
		property_get("persist.ebook.stretchwhite", value, "224");
		rkcfa_para.nStretchWhite = atoi(value); // stretch white level, range: [128, 255], default: 224
	} else {
		property_get("persist.ebook.stretchblack", value, "0");
		rkcfa_para.nStretchBlack = atoi(value); // stretch black level, range: [0, 127], default: 0
		property_get("persist.ebook.stretchwhite", value, "255");
		rkcfa_para.nStretchWhite = atoi(value); // stretch white level, range: [128, 255], default: 255
	}

	int ret = rkcfa_proc(rkcfa_ctx, &rkcfa_para);
	if (ret)
		EB_ALOGE("%s: rkcfa_proc failed!!!!", __FUNCTION__);

	if (repeat_proc) {
		EB_ALOGD_IF("%s: repeat.\n", __FUNCTION__);
		ConvertToY8Color(rgaBuffer_info);
	}

	return 0;
}

int EBookCvtCommit::ConvertToY8Dither(struct rgaBuffer_info_t &rgaBuffer_info)
{
	EB_ALOGD_IF("%s", __FUNCTION__);
	void *fb_vir = rgaBuffer_info.fb_vir;
	int epd_mode = rgaBuffer_info.mRefreshMode;
	int fb_fd = rgaBuffer_info.fb_fd;
	bool repeat_proc = false;

	void *ptr_c2p_curr_buf_addr = NULL;
	void *ptr_c2p_next_buf_addr = NULL;
	c2p_buf_info_t c2p_curr_buf, c2p_next_buf;
	c2p_curr_buf.cfa_fd = -1;
	c2p_next_buf.cfa_fd = -1;
	GetC2pBufUseCfaFd(c2p_curr_buf, gray_cur_fd);
	GetC2pBufUseCfaFd(c2p_next_buf, gray16_fd);

	rkcfa_para.eAlgoType = RKCFA_TYPE_DEFAULT;  // CFA algorithm type
	rkcfa_para.eDisplayMode = epd_mode;
	rkcfa_para.pSrcBuffer = (unsigned char *)fb_vir;
	rkcfa_para.nSrcBufFd = fb_fd;
	rkcfa_para.pDstBuffer = (unsigned char *)gray16_buffer;
	rkcfa_para.nDstBufFd = gray16_fd;
	rkcfa_para.pPrevBuffer = (unsigned char *)gray_cur_buffer;
	rkcfa_para.nPrevBufFd = gray_cur_fd;
	rkcfa_para.pPrevC2pBuffer = (unsigned char *)c2p_curr_buf.buf;
	rkcfa_para.nPrevC2pBufFd = c2p_curr_buf.fd;
	rkcfa_para.pCurrC2pBuffer = (unsigned char *)c2p_next_buf.buf;
	rkcfa_para.nCurrC2pBufFd = c2p_next_buf.fd;

	char value[PROPERTY_VALUE_MAX];
	property_get("persist.ebook.contgain", value, "64");
	rkcfa_para.nContrastGain = atoi(value);  // contrast gain,   range: [0, 128], default: 64
	property_get("persist.ebook.satugain", value, "64");
	rkcfa_para.nSaturationGain = atoi(value);  // saturation gain, range: [0, 128], default: 64
	property_get("persist.ebook.lumagain", value, "64");
	rkcfa_para.nLuminanceGain = atoi(value);  // luminance gain,  range: [0, 128], default: 64
	property_get("persist.ebook.shargain", value, "32");
	rkcfa_para.nSharpenGain = atoi(value);  // sharpen gain,  range: [0, 128], default: 32

	property_get("persist.ebook.contequal", value, "0");
	rkcfa_para.bContrastEqual = atoi(value);  // contrast equal dis/enable, range: [0, 1], default: 0

	property_get("persist.ebook.a2modulate", value, "1");
	rkcfa_para.bA2Modulate = atoi(value); // switch modulate ON or OFF for A2 type, solving regular pseudo-textures, default: ON
	if (close_a2comp) {
		rkcfa_para.nA2CompLevel = 0;
		repeat_proc = true;
		close_a2comp = false;
		EB_ALOGD_IF("%s: close a2 compensation once.", __FUNCTION__);
	} else {
		property_get("persist.ebook.a2complevel", value, "64");
		rkcfa_para.nA2CompLevel = atoi(value);  // A2 compensation level, range: [0, 128], default: 64
	}
	property_get("persist.ebook.a2algotype", value, "1");
	rkcfa_para.nA2AlgoType = atoi(value);  // A2 algorithm type, default: 1

	property_get("persist.ebook.regaltype", value, "0");
	rkcfa_para.nRegalType = atoi(value); // regal algorithm type
	property_get("persist.ebook.gray256_enable", value, "0");
	rkcfa_para.bDither = atoi(value); // do dither on regal or normal

	property_get("persist.ebook.normal_support_regal", value, "1");
	int normal_support_regal = atoi(value);

	if (epd_mode == EPD_A2
		|| epd_mode == EPD_A2_FAST
		|| epd_mode == EPD_DU
		|| epd_mode == EPD_AUTO_DU
		|| epd_mode == EPD_DU4
		|| epd_mode == EPD_AUTO_DU4) {
		rkcfa_para.eAlgoType = RKCFA_TYPE_A2;  // CFA algorithm type
	} else if (epd_mode == EPD_FULL_GLD16
		|| epd_mode == EPD_FULL_GLR16
		|| epd_mode == EPD_PART_GLD16
		|| epd_mode == EPD_PART_GLR16
		|| (epd_mode == EPD_FORCE_FULL && set_force_full_use_regal())
		|| ((epd_mode == EPD_PART_GL16 || epd_mode == EPD_PART_GC16) && (normalSupportRegal == 1 && normal_support_regal == 1))) {
		rkcfa_para.eAlgoType = RKCFA_TYPE_REGAL;  // do regal use rkcfa
	}

	if (rkcfa_para.eAlgoType == RKCFA_TYPE_A2 || rkcfa_para.bDither) {
		property_get("persist.ebook.stretchblack", value, "31");
		rkcfa_para.nStretchBlack = atoi(value); // stretch black level, range: [0, 127], default: 31
		property_get("persist.ebook.stretchwhite", value, "224");
		rkcfa_para.nStretchWhite = atoi(value); // stretch white level, range: [128, 255], default: 224
	} else {
		property_get("persist.ebook.stretchblack", value, "0");
		rkcfa_para.nStretchBlack = atoi(value); // stretch black level, range: [0, 127], default: 0
		property_get("persist.ebook.stretchwhite", value, "255");
		rkcfa_para.nStretchWhite = atoi(value); // stretch white level, range: [128, 255], default: 255
	}

	int ret = rkcfa_proc(rkcfa_ctx, &rkcfa_para);
	if (ret)
		EB_ALOGE("%s: rkcfa_proc failed!!!!", __FUNCTION__);

	if (repeat_proc) {
		EB_ALOGD_IF("%s: repeat.\n", __FUNCTION__);
		ConvertToY8Dither(rgaBuffer_info);
	}

	return 0;
}

int EBookCvtCommit::EinkCommit(int epd_mode, int drop_prev, int dropable)
{
	if (drop_prev) {
		if (ioctl(ebc_fd, EBC_DROP_PREV_BUFFER, NULL)) {
			EB_ALOGD_IF("normal: drop prev kernel dsp buf failed\n");
			gray_pre_buffer = gray_cur_buffer;
			gray_pre_fd = gray_cur_fd;
			gray_cur_buffer = gray16_buffer;
			gray_cur_fd = gray16_fd;
		} else {
			EB_ALOGD_IF("normal: drop prev kernel dsp buf ok\n");
			gray_cur_buffer = gray16_buffer;
			gray_cur_fd = gray16_fd;
			reduce_fullmode_num();
		}
	} else {
		gray_pre_buffer = gray_cur_buffer;
		gray_pre_fd = gray_cur_fd;
		gray_cur_buffer = gray16_buffer;
		gray_cur_fd = gray16_fd;
	}

	PostEink(gray16_buffer, epd_mode, dropable);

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
	property_get("persist.ebook.bw_repair_en", value, "1"); //0: disabled repair; 1: enable repair
	int enable;

	enable = atoi(value);
	if (bw_repair_en != enable) {
		bw_repair_en = enable;
		ioctl(ebc_fd, EBC_ENABLE_REPAIR, &bw_repair_en);
		if (enable)
			return 1;
	}

	return 0;
}

int EBookCvtCommit::update_full_refresh_width(void)
{
	char value_str[PROPERTY_VALUE_MAX];
	property_get("sys.ebook.full_refresh_width", value_str, "-1");
	int value = atoi(value_str);
	if (value < 0)
		value = ebc_buf_info.width;
	if (full_refresh_width != value) {
		ioctl(ebc_fd, EBC_SET_FULL_REFRESH_WIDTH, &value);
		full_refresh_width = value;
	}

	return 0;
}

int EBookCvtCommit::update_full_refresh_type(void)
{
	char value_str[PROPERTY_VALUE_MAX];
	property_get("sys.ebook.full_refresh_type", value_str, "0");
	int value = atoi(value_str);
	ioctl(ebc_fd, EBC_SET_FULL_REFRESH_TYPE, &value);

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

	return 0;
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

int EBookCvtCommit::update_waiting_time(void)
{
	char value[PROPERTY_VALUE_MAX];
	property_get("persist.ebook.waiting_time", value, "-1");
	int temp;

	temp = atoi(value);
	if (temp != waiting_time)
		waiting_time = temp;

	return 0;
}

static int  check_diff_percent(uint64_t *new_buffer, uint64_t *old_buffer, int percent, int check_size)
{
	int i, vaild_size;
	uint64_t new_buffer_temp;
	uint64_t old_buffer_temp;
	int diff_count =0;

	vaild_size = (check_size * percent) / 800;
	for (i = 0; i < check_size / 8; i++) {
		new_buffer_temp = *new_buffer++;
		old_buffer_temp = *old_buffer++;
		if (new_buffer_temp != old_buffer_temp)
			diff_count++;
		if (diff_count > vaild_size)
			return 1;
	}

	return 0;
}

static int isTransitionRendering(void)
{
	char value[PROPERTY_VALUE_MAX];

	property_get("sys.ebook.transition_rendering", value, "0");

	return atoi(value);
}

int EBookCvtCommit::CreateC2pBuf(c2p_buf_info_t &c2p_buf, int cfa_fd)
{
	std::shared_ptr<EBookBuffer> c2p_rga_buf;
	void *buf_vir = NULL;
	int width = ebc_buf_info.width, height = ebc_buf_info.height;
	int ret;

	if (AllocRgaBuffer(c2p_rga_buf, RGA_BUFFER_C2P_CACHE, width, height, DRM_FORMAT_NV12)) {
		EB_ALOGE("%s: Failed to allocate c2p buffer with size %dx%d", __FUNCTION__, width, height);
		return -1;
	}

	ret = c2p_rga_buf->Lock(&buf_vir);
	if (ret || buf_vir == NULL) {
		EB_ALOGE("%s: Failed to lock fb buffer, fb_vir =%p, ret=%d", __FUNCTION__, buf_vir, ret);
		c2p_rga_buf = NULL;
		return ret;
	}

	c2p_buf.fd = c2p_rga_buf->GetFd();
	c2p_buf.buf = buf_vir;
	c2p_buf.cfa_fd = cfa_fd;

	c2p_bufs.push_back(c2p_rga_buf);
	c2p_buf_infos.push_back(c2p_buf);

	EB_ALOGD("%s: Create c2p buffer cache fd=%d(match cfa_fd=%d)", __FUNCTION__, c2p_buf.fd, c2p_buf.cfa_fd);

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

int EBookCvtCommit::SetColorEinkMode(struct rgaBuffer_info_t &rgaBuffer_info)
{
	// ATRACE_CALL();

	if (!rgaBuffer_info.fb_fd) {
		EB_ALOGE("%s,line=%d fb_fd isn't valid\n", __FUNCTION__, __LINE__);
		return -1;
	}

	switch (rgaBuffer_info.mRefreshMode) {
		case EPD_FULL_GLD16:
		case EPD_FULL_GLR16:
		case EPD_PART_GC16:
		case EPD_PART_GL16:
		case EPD_PART_GLD16:
		case EPD_PART_GLR16:
			if (ioctl(ebc_fd, EBC_DROP_PREV_BUFFER, NULL)) {
				EB_ALOGD_IF("regal: drop prev kernel dsp buf failed\n");
			} else {
				EB_ALOGD_IF("regal: drop prev kernel dsp buf ok\n");
				gray_cur_buffer = gray_pre_buffer;
				gray_cur_fd = gray_pre_fd;
				reduce_fullmode_num();
			}
			update_diff_percent();
			ConvertToY8Color(rgaBuffer_info);
			EinkCommit(rgaBuffer_info.mRefreshMode, 0, 0);
			break;
		case EPD_A2:
		case EPD_A2_FAST:
		case EPD_DU:
		case EPD_DU4:
			if (gLastEpdMode == EPD_A2
				|| gLastEpdMode == EPD_A2_FAST
				|| gLastEpdMode == EPD_DU
				|| gLastEpdMode == EPD_DU4) {
				ConvertToY8Color(rgaBuffer_info);
				EinkCommit(rgaBuffer_info.mRefreshMode, 1, 0);
			} else {
				close_a2comp = true;
				ConvertToY8Color(rgaBuffer_info);
				EinkCommit(EPD_PART_GLR16, 1, 1);
			}
			break;
		case EPD_FORCE_FULL:
			char value[PROPERTY_VALUE_MAX];
			if (rgaBuffer_info.mExpectedMode == EPD_A2
				|| rgaBuffer_info.mExpectedMode == EPD_A2_FAST
				|| rgaBuffer_info.mExpectedMode == EPD_DU
				|| rgaBuffer_info.mExpectedMode == EPD_DU4) {
				rgaBuffer_info.mRefreshMode = rgaBuffer_info.mExpectedMode;
				close_a2comp = true;
				ConvertToY8Color(rgaBuffer_info);
				rgaBuffer_info.mRefreshMode = EPD_FORCE_FULL;
				EinkCommit(rgaBuffer_info.mRefreshMode, 1, 1);
				update_diff_percent();
				gLastEpdMode = rgaBuffer_info.mExpectedMode;
				return 0;
			} else if (set_force_full_use_regal()){
				ConvertToY8Color(rgaBuffer_info);
				EinkCommit(rgaBuffer_info.mRefreshMode, 0, 0);
				break;
			}
			[[fallthrough]];
		default:
			ConvertToY8Color(rgaBuffer_info);
			EinkCommit(rgaBuffer_info.mRefreshMode, 1, 0);
			break;
	}

	gLastEpdMode = rgaBuffer_info.mRefreshMode;
	update_diff_percent();

	return 0;
}

int EBookCvtCommit::SetEinkMode(struct rgaBuffer_info_t &rgaBuffer_info)
{
	// ATRACE_CALL();

	if (!rgaBuffer_info.fb_fd) {
		EB_ALOGE("%s,line=%d fb_fd isn't valid\n", __FUNCTION__, __LINE__);
		return -1;
	}

	switch (rgaBuffer_info.mRefreshMode) {
		case EPD_FULL_GLD16:
		case EPD_FULL_GLR16:
		case EPD_PART_GC16:
		case EPD_PART_GL16:
		case EPD_PART_GLD16:
		case EPD_PART_GLR16:
			if (ioctl(ebc_fd, EBC_DROP_PREV_BUFFER, NULL)) {
				EB_ALOGD_IF("regal: drop prev kernel dsp buf failed\n");
			} else {
				EB_ALOGD_IF("regal: drop prev kernel dsp buf ok\n");
				gray_cur_buffer = gray_pre_buffer;
				gray_cur_fd = gray_pre_fd;
				reduce_fullmode_num();
			}
			update_diff_percent();
			ConvertToY8Dither(rgaBuffer_info);
			EinkCommit(rgaBuffer_info.mRefreshMode, 0, 0);
			break;
		case EPD_A2:
		case EPD_A2_FAST:
		case EPD_DU:
		case EPD_DU4:
			if (gLastEpdMode == EPD_A2
				|| gLastEpdMode == EPD_A2_FAST
				|| gLastEpdMode == EPD_DU
				|| gLastEpdMode == EPD_DU4) {
				ConvertToY8Dither(rgaBuffer_info);
				EinkCommit(rgaBuffer_info.mRefreshMode, 1, 0);
			} else {
				close_a2comp = true;
				ConvertToY8Dither(rgaBuffer_info);
				EinkCommit(EPD_PART_GLR16, 1, 1);
			}
			break;
		case EPD_FORCE_FULL:
			char value[PROPERTY_VALUE_MAX];
			if (rgaBuffer_info.mExpectedMode == EPD_A2
				|| rgaBuffer_info.mExpectedMode == EPD_A2_FAST
				|| rgaBuffer_info.mExpectedMode == EPD_DU
				|| rgaBuffer_info.mExpectedMode == EPD_DU4) {
				rgaBuffer_info.mRefreshMode = rgaBuffer_info.mExpectedMode;
				close_a2comp = true;
				ConvertToY8Dither(rgaBuffer_info);
				rgaBuffer_info.mRefreshMode = EPD_FORCE_FULL;
				EinkCommit(rgaBuffer_info.mRefreshMode, 1, 1);
				update_diff_percent();
				gLastEpdMode = rgaBuffer_info.mExpectedMode;
				return 0;
			} else if (set_force_full_use_regal()){
				ConvertToY8Dither(rgaBuffer_info);
				EinkCommit(rgaBuffer_info.mRefreshMode, 0, 0);
				break;
			}
			[[fallthrough]];
		default:
			ConvertToY8Dither(rgaBuffer_info);
			EinkCommit(rgaBuffer_info.mRefreshMode, 1, 0);
			break;
	}

	gLastEpdMode = rgaBuffer_info.mRefreshMode;
	update_diff_percent();

	return 0;
}

void EBookCvtCommit::CacheBuffer(std::shared_ptr<EBookBackendContext> abCtx)
{
	Lock();
	char value[PROPERTY_VALUE_MAX];

	int ret = pthread_mutex_lock(&eink_lock_);
	if (ret) {
		EB_ALOGE("Failed to acquire refresh lock %d", ret);
	}

	const EBookImageInfo &srcBuffer = abCtx->mNext_;
	struct rgaBuffer_info_t &rgaBuffer_info = rgaBuffer_infos[rgaBuffer_index];
	rgaBuffer_info.index = rgaBuffer_index;
	std::shared_ptr<EBookBuffer> rga_buffer = rgaBuffers[rgaBuffer_info.index];

	if (rgaBuffer_info.state == RGA_BUFFER_PENDING) {
		// 确保全刷不被丢掉
		if (rgaBuffer_info.mExpectedMode != EPD_FORCE_FULL &&
			rgaBuffer_info.mExpectedMode != EPD_POWER_OFF &&
			rgaBuffer_info.mExpectedMode != EPD_SUSPEND &&
			rgaBuffer_info.bOnceFullRefresh == false)
			rgaBuffer_info.mExpectedMode = abCtx->mRefreshMode_;
			rgaBuffer_info.bOnceFullRefresh = abCtx->bOnceFullRefresh_;
		rgaBuffer_info.state = RGA_BUFFER_IDLE;
	} else { // rgaBuffer_info.state == RGA_BUFFER_IDLE
		rgaBuffer_info.mExpectedMode = abCtx->mRefreshMode_;
		rgaBuffer_info.bOnceFullRefresh = abCtx->bOnceFullRefresh_;
	}

	DumpLayer("rgba", DUMP_RGBA, {.fd = srcBuffer.mBufferInfo_.iFd_, .width = ebc_buf_info.width,
		.height = ebc_buf_info.height, .size = ebc_buf_info.width * ebc_buf_info.height * 4}, -1);

	if (ebc_buf_info.panel_color) {
		property_get("persist.vendor.forceblackwhite", value, "0");
		int forceblackwhite = atoi(value);
		if (forceblackwhite == 1) {
			rgaBuffer_info.panel_color = 0;
		} else {
			rgaBuffer_info.panel_color = ebc_buf_info.panel_color;
		}
	}

	if (!rgaBuffer_info.panel_color) { // convert from RGBA8888 to GRAY256
		ret = Rgba8888ToGray256ByRga(rga_buffer, srcBuffer);
		if (ret) {
			EB_ALOGE("%s: Failed to prepare rga buffer for RGA rotate %d", __FUNCTION__, ret);
			goto out;
		}
	} else { // copy RGBA8888
		ret = Rgba8888CopyByRga(rga_buffer, srcBuffer);
		if (ret) {
			EB_ALOGE("%s: Failed to prepare rga buffer for RGA rotate %d", __FUNCTION__, ret);
			goto out;
		}
	}

	rgaBuffers[rgaBuffer_info.index] = rga_buffer;
	rgaBuffer_info.state = RGA_BUFFER_PENDING;

out:
	ret = pthread_mutex_unlock(&eink_lock_);
	if (ret)
		EB_ALOGE("Failed to release refresh lock %d", ret);

	Signal();
	Unlock();
}

void EBookCvtCommit::FetchAndProcessBuffer(void)
{
	static EBookMode last_mode = EPD_NULL;
	static bool last_once_full_refresh = false;
	Lock();

	int ret;
	int wait_ret = 0;

	if (rgaBuffer_infos[rgaBuffer_index].state != RGA_BUFFER_PENDING) {
		// 若上一帧为A2/DU, 且不是补刷帧, 则补刷一帧清历史帧纹理残留
		if ((rgaBuffer_infos[1 - rgaBuffer_index].mRefreshMode == EPD_A2 ||
		     rgaBuffer_infos[1 - rgaBuffer_index].mRefreshMode == EPD_A2_FAST ||
		     rgaBuffer_infos[1 - rgaBuffer_index].mRefreshMode == EPD_DU) &&
		    !refresh_last_frame) {
			wait_ret = 0;
		} else {
			wait_ret = WaitForSignalOrExitLocked();
		}
	}

	ret = pthread_mutex_lock(&eink_lock_);
	if (ret) {
		EB_ALOGE("Failed to acquire refresh lock %d", ret);
	}

	// 若当前缓冲区没有等待显示内容，则继续显示上一个缓冲区的内容
	if (rgaBuffer_infos[rgaBuffer_index].state != RGA_BUFFER_PENDING &&
	    rgaBuffer_infos[1 - rgaBuffer_index].state == RGA_BUFFER_IDLE) {
		rgaBuffer_index = 1 - rgaBuffer_index;
		refresh_last_frame = true;
	} else {
		refresh_last_frame = false;
	}
	struct rgaBuffer_info_t &rgaBuffer_info = rgaBuffer_infos[rgaBuffer_index];
	if (last_mode == EPD_FORCE_FULL || last_mode == EPD_SUSPEND || last_mode == EPD_POWER_OFF || last_once_full_refresh) {
		rgaBuffer_infos[rgaBuffer_index].mExpectedMode = last_mode;
		rgaBuffer_infos[rgaBuffer_index].bOnceFullRefresh = last_once_full_refresh;
	}

	rgaBuffer_info.state = RGA_BUFFER_DISPLAYING;
	rgaBuffer_index = 1 - rgaBuffer_index;

	ret = pthread_mutex_unlock(&eink_lock_);
	if (ret)
		EB_ALOGE("Failed to release refresh lock %d", ret);

	if (wait_ret) {
		Unlock();
		goto OUT;
	}

	update_waiting_time();
	if (waiting_time > 0) {
		//wait for new frame
		wait_ret = WaitForSignalOrExitLocked(waiting_time * 1000000);
	}

	Unlock();

	if (waiting_time <= 0 || wait_ret == -ETIMEDOUT) {
		ProcessBuffer(rgaBuffer_info);
		last_mode = EPD_NULL;
		last_once_full_refresh = false;
	} else {
		last_mode = rgaBuffer_infos[1 - rgaBuffer_index].mExpectedMode;
		last_once_full_refresh = rgaBuffer_infos[1 - rgaBuffer_index].bOnceFullRefresh;
		EB_ALOGD_IF("new frame signal or work exit, drop this frame");
	}

OUT:
	if (rgaBuffer_info.state == RGA_BUFFER_DISPLAYING)
		rgaBuffer_info.state = RGA_BUFFER_IDLE;
}

int EBookCvtCommit::ProcessBuffer(struct rgaBuffer_info_t &rgaBuffer_info)
{
	std::shared_ptr<EBookBuffer> rgaBuffer = rgaBuffers[rgaBuffer_info.index];

	rgaBuffer_info.fb_fd = rgaBuffer->GetFd();
	int ret = rgaBuffer->Lock(&rgaBuffer_info.fb_vir);
	if (ret || rgaBuffer_info.fb_vir == NULL) {
		EB_ALOGE("%s: Failed to lock fb buffer, fb_vir =%p, ret=%d", __FUNCTION__, rgaBuffer_info.fb_vir, ret);
		return ret;
	}

	if (rgaBuffer_info.bOnceFullRefresh)
		rgaBuffer_info.mRefreshMode = EPD_FORCE_FULL;
	else
		rgaBuffer_info.mRefreshMode = rgaBuffer_info.mExpectedMode;

	if (update_bw_repair())
		rgaBuffer_info.mRefreshMode = EPD_FORCE_FULL;

	if (isTransitionRendering()) {
		struct rgaBuffer_info_t &last_rgaBuffer_info = rgaBuffer_infos[1 - rgaBuffer_info.index];
		if (rgaBuffer_info.panel_color != last_rgaBuffer_info.panel_color) {
			rgaBuffer_info.mRefreshMode = EPD_FORCE_FULL;
		} else {
			int check_size = 0;
			if (rgaBuffer_info.panel_color)
				check_size = ebc_buf_info.width * ebc_buf_info.height * 4;
			else
				check_size = ebc_buf_info.width * ebc_buf_info.height;
			if (check_diff_percent((uint64_t *)rgaBuffer_info.fb_vir, (uint64_t *)last_rgaBuffer_info.fb_vir, 1, check_size))
				rgaBuffer_info.mRefreshMode = EPD_FORCE_FULL;
		}
	}

	if (rgaBuffer_info.mRefreshMode == EPD_FORCE_FULL ||
	    rgaBuffer_info.mRefreshMode == EPD_POWER_OFF ||
	    rgaBuffer_info.mRefreshMode == EPD_SUSPEND) {
		clear_fullmode_num();
	} else if (update_fullmode_num()) {
		rgaBuffer_info.mRefreshMode = EPD_FORCE_FULL;
	}

	if (rgaBuffer_info.mRefreshMode == EPD_FORCE_FULL ||
	    rgaBuffer_info.mRefreshMode == EPD_POWER_OFF ||
	    rgaBuffer_info.mRefreshMode == EPD_SUSPEND) {
		update_full_refresh_type();
		update_full_refresh_width();
	}

	update_force_temperature();
	update_enable_waveform_fix();

	if (rgaBuffer_info.panel_color) {
		rkcfa_para.ePlatform = (rkcfa_platform)rgaBuffer_info.panel_color;  // target hardware platform
		rkcfa_para.eAlgoType = RKCFA_TYPE_DEFAULT;  // CFA algorithm type
		rkcfa_para.eImgFormat = RKCFA_FMT_RGBA8888;  // input image format, one of the RGB family
		rkcfa_para.nSrcWidStride = ebc_buf_info.width * 4;  // unit: byte,  x4 for RGBA8888 buffer

		ret = SetColorEinkMode(rgaBuffer_info);
	} else {
		rkcfa_para.ePlatform = RKCFA_PLAT_COMMON;  // target hardware platform
		rkcfa_para.eAlgoType = RKCFA_TYPE_A2;  // CFA algorithm type
		rkcfa_para.eImgFormat = RKCFA_FMT_GRAY;  // input image format, one of the RGB family
		rkcfa_para.nSrcWidStride = ebc_buf_info.width * 1;  // unit: byte,  x4 for RGBA8888 buffer

		ret = SetEinkMode(rgaBuffer_info);
	}

	if (rgaBuffer_info.fb_vir != NULL) {
		rgaBuffer->UnLock(rgaBuffer_info.fb_vir);
		rgaBuffer_info.fb_vir = NULL;
	}

	return ret;
}
