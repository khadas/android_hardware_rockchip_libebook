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

#include "EBookBuffer.h"
#include <queue>
#include <memory>
#include <mutex>

class EBookBufferQueue
{
public:
    EBookBufferQueue(int max_size = 4);
    ~EBookBufferQueue();
    bool NeedsReallocation(int w, int h, int stride, int fourcc_format,
                           uint64_t usage);
    std::shared_ptr<EBookBuffer> FrontBuffer();
    std::shared_ptr<EBookBuffer> BackBuffer();

    std::shared_ptr<EBookBuffer> DequeueBuffer(int w, int h, int stride,
                                               int32_t fourcc_format,
                                               uint64_t usage,
                                               const char* name);
    int QueueBuffer(const std::shared_ptr<EBookBuffer> buffer);
    int ReleaseBuffer();

private:
    std::string sName_;
    int iMaxBufferSize_;
    std::shared_ptr<EBookBuffer> currentBuffer_;
    std::queue<std::shared_ptr<EBookBuffer>> bufferQueue_;
    mutable std::mutex mtx_;
};