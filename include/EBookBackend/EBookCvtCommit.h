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

class rgaBuffer_info_t {
public:
	int Lock() {
		if (fb_rga == NULL)
			return -1;

		fb_fd = fb_rga->GetFd();
		int ret = fb_rga->Lock(&fb_vir);
		if (ret || fb_vir == NULL) {
			EB_ALOGE("%s: Failed to lock fb buffer, fb_vir =%p, ret=%d", __FUNCTION__, fb_vir, ret);
			return -1;
		}

		return 0;
	}
	int UnLock() {
		if (fb_vir != NULL) {
			if (fb_rga != NULL)
				fb_rga->UnLock(fb_vir);
			fb_vir = NULL;
		}

		return 0;
	}

	int index;
	enum rga_buffer_state state;
	std::shared_ptr<EBookBuffer> fb_rga = NULL;
	int fb_fd;
	void *fb_vir = NULL;

	uint32_t buffer_time_line;

	int panel_color = -1;

	EBookRefreshInfo mRefreshInfo; // The expected refresh info set by the user

	rkcfa_type eRkcfaAlgoType;
	bool bClearA2comp;
	bool bCommitWhiteFrame;

	int diff;
	int drop_prev;
	int undroppable;
	EBookMode mRefreshMode; // The actual refresh mode set by the driver
};

struct c2p_buf_info_t {
	int cfa_fd;
	std::shared_ptr<EBookBuffer> fb_rga;
	int fd;
	void *buf;
};

#define DUMP_LAYER_TYPE_CNT (4)
enum DumpLayerType
{
	/*1*/
	DUMP_RKCFA = 1 << 0,
	/*2*/
	DUMP_CACHE = 1 << 1,
	/*4*/
	DUMP_SRC = 1 << 2,
	/*8*/
	DUMP_OTHER = 1 << 3,
};
struct DumpBufInfo {
	std::shared_ptr<EBookBuffer> mbuffer = nullptr;
	int fd = -1;
	void *buffer = nullptr;
	int width;
	int height;
	int size = 0;
	int format;
};

enum EBOOK_POWER_STATE {
	EBOOK_POWERON,
	EBOOK_SUSPENDING,
	EBOOK_SUSPENDED,
	EBOOK_RESUMING,
	EBOOK_RESUMED,
	EBOOK_POWEROFF,
};

class EBookCvtCommit : public Worker
{
public:
	EBookCvtCommit();
	~EBookCvtCommit() override;

	int Init(void);
	int GetEBookInfo(int *width, int *height, int *width_mm, int *height_mm);
	void Queue(std::shared_ptr<EBookBackendContext> abCtx);
	int SetEBookPowerMode(int power_mode);

protected:
	void Routine() override;

private:
	int SignalFinishFence(std::shared_ptr<EBookBackendContext> abCtx);
	int AllocRgaBuffer(std::shared_ptr<EBookBuffer> &dstBuffer, enum rga_buffer_type type, int width, int height, int32_t format);
	int ConvertByRga(const EBookImageInfo &srcBuffer,const std::shared_ptr<EBookBuffer> dstBuffer);
	int DumpLayer(const char* layer_name, enum DumpLayerType type, DumpBufInfo buf, int mode, uint32_t timeline);

	int Abgr8888CopyByRga(rgaBuffer_info_t &rgaBuffer_info, const EBookImageInfo &srcBuffer);
	int Abgr8888ToNv12ByRga(rgaBuffer_info_t &rgaBuffer_info, const EBookImageInfo &srcBuffer);
	int ConvertToY8ByRkcfa(rgaBuffer_info_t &rgaBuffer_info);
	int EbcCommitWhiteFrame(rgaBuffer_info_t &rgaBuffer_info);
	int EbcCommit(rgaBuffer_info_t &rgaBuffer_info);
	int update_fullmode_num(void);
	int reduce_fullmode_num(void);
	int clear_fullmode_num(void);
	int update_force_temperature(void);
	int update_enable_waveform_fix(void);
	int set_force_full_use_regal(void);
	int update_waiting_time(int *method);
	int update_resume_waiting_time(bool resume, int *method);
	int update_auto_clear_a2comp(void);
	int set_ebc_power_mode(int power_mode);
	bool is_non_droppable_frame(EBookRefreshInfo &ebook_refresh_info);
	bool is_fast_refresh_mode(enum EBookMode mode);
	bool is_normal_or_regal_refresh_mode(enum EBookMode mode);
	bool is_delay_power_mode(void);
	bool update_delay_power_mode(EBOOK_POWER_STATE mEbookPowerState);
	bool update_commit_white_frame(EBOOK_POWER_STATE mEbookPowerState);
	int set_normal_repair(void);
	bool EBookDropPrevBuffer(void);
	void CacheBuffer(std::shared_ptr<EBookBackendContext> abCtx);
	void FetchAndProcessBuffer(void);
	int SetEbookMode(rgaBuffer_info_t &rgaBuffer_info);
	int update_bw_repair(void);
	int update_diff_percent(void);
	int check_transition_rendering(void);
	bool skip_no_diff_frame(void);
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

	mutable pthread_mutex_t mDumpPropMutex_;

	int ebc_fd = -1;
	void *ebc_buffer_base = NULL;
	int ebc_support_regal = 0;
	int normal_support_repair = 0;
	int normal_repair_en = 1;
	int bw_repair_en = 1;
	int bw_balance_ctl = 0;
	struct ebc_buf_info_t ebc_buf_info;
	struct ebc_buf_info_t commit_buf_info;
	EBookMode gLastEpdMode = EPD_PART_GC16;
	int transition_type = 0;
	int transition_step = -1;
	bool clear_a2comp = true;
	int waiting_time = -1; //ms
	int force_temperature = -1;
	int enable_waveform_fix = 1;
	int force_full_user_regal = 0;
	int fullmode_num = 50;
	int frame_count = -1;
	int diff_percent = 50;
	int auto_clear_a2comp = 1;
	EBOOK_POWER_STATE mEbookPowerState = EBOOK_POWEROFF;
	bool delay_power_on = false;
	bool delay_suspend = false;
	bool delay_resume = false;
	bool delay_power_off = false;

	uint32_t buffer_time_line = 0;
	uint32_t last_show_time_line = 0;
	uint32_t show_time_line = 0;

	int rgaBuffer_index = 0;
	std::shared_ptr<EBookBufferQueue> mPtrY8CacheBQ_;
	std::shared_ptr<EBookBufferQueue> mPtrAbgr8888CacheBQ_;
	std::shared_ptr<EBookBufferQueue> mPtrC2PCacheBQ_;
	rgaBuffer_info_t rgaBuffer_infos[MaxRgaBuffers];
	int *gray16_buffer = NULL;
	int *gray_pre_buffer = NULL;
	int *gray_cur_buffer = NULL;
	int gray16_fd = 0;
	int gray_pre_fd = 0;
	int gray_cur_fd = 0;

	rkcfa_proc_params rkcfa_para;
	rkcfa_context rkcfa_ctx = 0;
	std::vector<c2p_buf_info_t> c2p_buf_infos;
};
