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

#include "utils/Log.h"
#include <stdint.h>
#include <time.h>
#include <vector>
#include <cwchar>
#include <string>
#include <sys/time.h>
#include <memory>

#include "EBookType.h"
#include "EBookContext.h"
#include "buffer/drm_fourcc.h"

#ifndef YUV_ALIGN
#define YUV_ALIGN 2
#endif

#ifndef RGB_ALIGN
#define RGB_ALIGN 1
#endif

#ifndef IS_ALIGN
#define IS_ALIGN(val, align) (((val) & (align - 1)) == 0)
#endif

#ifndef ALIGN
#define ALIGN(value, base) (((value) + ((base)-1)) & ~((base)-1))
#endif

#ifndef ALIGN_DOWN
#define ALIGN_DOWN(value, base) (value & (~(base - 1)))
#endif

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(arr) (sizeof(arr) / sizeof((arr)[0]))
#endif

#define EINK_FB_SIZE 0x500000 /* 5M */

/*
 * ebc system ioctl command
 */
#define EBC_GET_BUFFER             (0x7000)
#define EBC_SEND_BUFFER            (0x7001)
#define EBC_GET_BUFFER_INFO        (0x7002)
#define EBC_SET_FULL_MODE_NUM      (0x7003)
#define EBC_ENABLE_OVERLAY         (0x7004)
#define EBC_DISABLE_OVERLAY        (0x7005)
#define EBC_GET_OSD_BUFFER         (0x7006)
#define EBC_SEND_OSD_BUFFER        (0x7007)
#define EBC_NEW_BUF_PREPARE        (0x7008)
#define EBC_SET_DIFF_PERCENT       (0x7009)
#define EBC_WAIT_NEW_BUF_TIME      (0x700a)
#define EBC_GET_OVERLAY_STATUS     (0x700b)
#define EBC_ENABLE_BG_CONTROL      (0x700c)
#define EBC_DISABLE_BG_CONTROL     (0x700d)
#define EBC_ENABLE_RESUME_COUNT    (0x700e)
#define EBC_DISABLE_RESUME_COUNT   (0x700f)
#define EBC_GET_BUF_FORMAT         (0x7010)
#define EBC_DROP_PREV_BUFFER       (0x7011)
#define EBC_GET_STATUS             (0x7012)
#define EBC_SET_FB_BLANK           (0x7013)
#define EBC_SET_FB_UNBLANK         (0x7014)
#define EBC_ENABLE_REPAIR          (0x7015)
#define EBC_ENABLE_HIGH_FPS        (0x7016)
#define EBC_GET_NORMAL_REPAIR      (0x7017)
#define EBC_SET_FULL_REFRESH_WIDTH (0x7018)
#define EBC_SET_FULL_REFRESH_TYPE  (0x7019)
#define EBC_SET_FORCE_TEMPERATURE  (0x701a)
#define EBC_ENABLE_WAVEFORM_FIX    (0x701b)
#define EBC_SET_REGAL_TYPE         (0x701c)
#define EBC_FORCE_FULL_USE_REGAL   (0x701d)
#define EBC_GET_PREV_BUFFER        (0x701e)
#define EBC_GET_SUPPORT_REGAL      (0x701f)
#define EBC_ENABLE_NORMAL_REPAIR   (0x7020)

/*
 * ebc buf format
 */
#define EBC_Y4 (0)
#define EBC_Y8 (1)

/*
 * IMPORTANT: android hardware use struct, so *FORBID* to changes this, unless
 * you know what you're doing.
 */
struct ebc_buf_info_t
{
    int offset;
    int epd_mode;
    int height;
    int width;
    int panel_color;
    int win_x1;
    int win_y1;
    int win_x2;
    int win_y2;
    int width_mm;
    int height_mm;
    int dropable; // 0: can be drop; 1: can't be drop
    char tid_name[16];
    int dma_buf_fd;
};

long GetCurrentTimeUs();

class TimeStamp
{
public:
    TimeStamp(long time, const char* name)
    {
        mTime_ = time;
        mName_ = std::string(name);
    };

    ~TimeStamp(){};
    long mTime_;
    std::string mName_;
};

#define RECORD_CURRENT_TIME(stage_name)                     \
    do                                                      \
    {                                                       \
        if (LogLevel() > 0)                                 \
        {                                                   \
            abCtx->mTimeStampVec_.push_back(                \
                TimeStamp(GetCurrentTimeUs(), stage_name)); \
        }                                                   \
    } while (0);

#define PRINT_TIME_STAMP()                                                        \
    do                                                                            \
    {                                                                             \
        if (abCtx->mTimeStampVec_.size() > 0 && LogLevel() > 0)                   \
        {                                                                         \
            char data_name[2000];                                                 \
            int j          = sprintf(data_name, "\t%s=%d %s", "FrameNo",          \
                                     abCtx->iFenceTimeline_, "EBookCost(us) : "); \
            long last_time = 0;                                                   \
            for (auto& time : abCtx->mTimeStampVec_)                              \
            {                                                                     \
                if (!strcmp(time.mName_.c_str(), "Start"))                        \
                {                                                                 \
                    last_time = time.mTime_;                                      \
                    continue;                                                     \
                }                                                                 \
                else                                                              \
                {                                                                 \
                    j +=                                                          \
                        sprintf(data_name + j, "%s:%ld ", time.mName_.c_str(),    \
                                time.mTime_ - last_time);                         \
                    last_time = time.mTime_;                                      \
                }                                                                 \
            }                                                                     \
            SR_ALOGI("%s", data_name);                                            \
        }                                                                         \
    } while (0);

class EBookBackendContext
{ /* 内部使用上下文结构 */
public:
    int mMagic_;
    EBookVersion mVersion_;
    EBookMode mRefreshMode_;
    bool bOnceFullRefresh_;
    EBookImageInfo mNext_;
    std::shared_ptr<EBookBuffer> mY4Buffer_;
    std::shared_ptr<EBookBuffer> mY8Buffer_;
    std::shared_ptr<EBookBuffer> mRgba8888Buffer_;
    EBookParameter mParam_;
    int iFenceTimeline_;
    EBookUniqueFd ufCurrentFinishFence_;
    struct timeval mStartTime_;
    std::vector<TimeStamp> mTimeStampVec_;

    EBookBackendContext(const std::shared_ptr<EBookContext> ctx)
        : mMagic_(ctx->mMagic_),
          mVersion_(ctx->mVersion_),
          mRefreshMode_(ctx->mRefreshMode_),
          bOnceFullRefresh_(ctx->bOnceFullRefresh_),
          mNext_(ctx->mFrame_.mNext_),
          mParam_(ctx->mParam_),
          iFenceTimeline_(0){};
};
