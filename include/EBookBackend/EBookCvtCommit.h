/****************************************************************************
 *
 *    Copyright (c) 2023 by Rockchip Corp.  All rights reserved.
 *
 *    The material in this file is confidential and contains trade secrets
 *    of Rockchip Corporation. This is proprietary information owned by
 *    Rockchip Corporation. No part of this work may be disclosed,
 *    reproduced, copied, transmitted, or used in any way for any purpose,
 *    without the express written permission of Rockchip Corporation.
 *
 *****************************************************************************/
#pragma once

#include "utils/worker.h"
#include "buffer/EBookBufferQueue.h"
#include "EBookType.h"
#include "EBookBackend/EBookBackendType.h"
#include "rkcfa_api.h"

#include <map>
#include <queue>
#include <memory>
#include <vector>

#define MaxRgaBuffers 2

enum rga_buffer_type {
	RGA_BUFFER_EBOOK_CACHE,
	RGA_BUFFER_C2P_CACHE,
};

enum rga_buffer_state {
	RGA_BUFFER_IDLE,
	RGA_BUFFER_PENDING,
	RGA_BUFFER_DISPLAYING,
};

struct rgaBuffer_info_t {
	int index;
	enum rga_buffer_state state;
	EBookMode mExpectedMode; // The expected refresh mode set by the user
	EBookMode mRefreshMode; // The actual refresh mode set by the driver
	bool bOnceFullRefresh;
	int panel_color;

	int fb_fd;
	void *fb_vir;
};

struct c2p_buf_info_t {
	int fd;
	void *buf;
	int cfa_fd;
};

#define DUMP_LAYER_TYPE_CNT (4)
enum DumpLayerType
{
	/*1*/
	DUMP_Y4 = 1 << 0,
	/*2*/
	DUMP_Y8 = 1 << 1,
	/*4*/
	DUMP_RGBA = 1 << 2,
	/*8*/
	DUMP_OTHER = 1 << 3,
};
struct DumpBufInfo {
	std::shared_ptr<EBookBuffer> mbuffer = nullptr;
	int fd = -1;
	void *buffer = nullptr;
	int width;
	int height;
	int size;
};

class EBookCvtCommit : public Worker
{
public:
	EBookCvtCommit();
	~EBookCvtCommit() override;

	int Init(void);
	int GetEBookInfo(int *width, int *height, int *width_mm, int *height_mm);
	int SetEBookPowerMode(int power_mode);
	void Queue(std::shared_ptr<EBookBackendContext> abCtx);

protected:
	void Routine() override;

private:
	int SignalFinishFence(std::shared_ptr<EBookBackendContext> abCtx);
	int AllocRgaBuffer(std::shared_ptr<EBookBuffer> &dstBuffer, enum rga_buffer_type type, int width, int height, int32_t format);
	int ConvertByRga(const EBookImageInfo &srcBuffer,const std::shared_ptr<EBookBuffer> dstBuffer);
	int DumpLayer(const char* layer_name, enum DumpLayerType type, DumpBufInfo buf, int mode);

	int Rgba8888CopyByRga(std::shared_ptr<EBookBuffer> &dstBuffer, const EBookImageInfo &srcBuffer);
	int Rgba8888ToGray256ByRga(std::shared_ptr<EBookBuffer> &dstBuffer, const EBookImageInfo &srcBuffer);
	int ConvertToY8Color(struct rgaBuffer_info_t &rgaBuffer_info);
	int ConvertToY8Dither(struct rgaBuffer_info_t &rgaBuffer_info);
	int EinkCommit(int epd_mode, int drop_prev, int dropable);
	int update_fullmode_num(void);
	int reduce_fullmode_num(void);
	int clear_fullmode_num(void);
	int update_full_refresh_width(void);
	int update_full_refresh_type(void);
	int update_force_temperature(void);
	int update_enable_waveform_fix(void);
	int set_force_full_use_regal(void);
	int update_waiting_time(void);
	int set_normal_repair(void);
	void CacheBuffer(std::shared_ptr<EBookBackendContext> abCtx);
	void FetchAndProcessBuffer(void);
	int ProcessBuffer(struct rgaBuffer_info_t &rgaBuffer_info);
	int PostEink(int *buffer, int mode, int dropable);
	int SetEinkMode(struct rgaBuffer_info_t &rgaBuffer_info);
	int SetColorEinkMode(struct rgaBuffer_info_t &rgaBuffer_info);
	int update_bw_repair(void);
	int update_diff_percent(void);
	int CreateC2pBuf(c2p_buf_info_t &c2p_buf, int cfa_fd);
	int GetC2pBufUseCfaFd(c2p_buf_info_t &c2p_buf, int cfa_fd);

	char cFenceName_[50];
	int timeline_fd_;
	int iTimeline_;
	int iCurrentTimeline_;

	long totalTime_;
	long lastAvgCostTime_;
	long avgCnt_;

	bool bSchedConfig_ = false;

	mutable pthread_mutex_t eink_lock_;

	int ebc_fd = -1;
	void *ebc_buffer_base = NULL;
	int ebc_support_regal = 0;
	int normal_support_repair = 0;
	int normal_repair_en = 0;
	int bw_repair_en = 0;
	struct ebc_buf_info_t ebc_buf_info;
	struct ebc_buf_info_t commit_buf_info;
	int gLastEpdMode = EPD_PART_GC16;
	int full_refresh_width = -1;
	bool refresh_last_frame = true;
	int waiting_time = -1; //ms
	int force_temperature = -1;
	int enable_waveform_fix = 1;
	int force_full_user_regal = 0;
	bool close_a2comp = false;

	int rgaBuffer_index = 0;
	std::shared_ptr<EBookBufferQueue> mPtrY8CacheBQ_;
	std::shared_ptr<EBookBufferQueue> mPtrRgba8888CacheBQ_;
	std::shared_ptr<EBookBufferQueue> mPtrC2PCacheBQ_;
	struct rgaBuffer_info_t rgaBuffer_infos[MaxRgaBuffers];
	std::shared_ptr<EBookBuffer> rgaBuffers[MaxRgaBuffers];
	int *gray16_buffer = NULL;
	int *gray_pre_buffer = NULL;
	int *gray_cur_buffer = NULL;
	int gray16_fd = 0;
	int gray_pre_fd = 0;
	int gray_cur_fd = 0;

	rkcfa_proc_params rkcfa_para;
	rkcfa_context rkcfa_ctx = 0;
	std::vector<c2p_buf_info_t> c2p_buf_infos;
	std::vector<std::shared_ptr<EBookBuffer>> c2p_bufs;
};
