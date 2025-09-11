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

#define ATRACE_TAG ATRACE_TAG_GRAPHICS
#define LOG_TAG    "EBookBQ"

#include <inttypes.h>

#include "buffer/EBookBufferQueue.h"
#include "utils/Log.h"
#include "buffer/drm_utils.h"

#define BufferQeueueMaxSize 4

EBookBufferQueue::EBookBufferQueue(int max_size)
    : sName_(""), iMaxBufferSize_(max_size), currentBuffer_(NULL)
{
}

EBookBufferQueue::~EBookBufferQueue()
{
    std::lock_guard<std::mutex> lk(mtx_);
    while (bufferQueue_.size() > 0)
    {
        bufferQueue_.pop();
    }
}

bool EBookBufferQueue::NeedsReallocation(int w, int h, int stride,
                                         int fourcc_format, uint64_t usage)
{
    if (currentBuffer_->GetWidth() != w || currentBuffer_->GetHeight() != h ||
        currentBuffer_->GetStride() != stride ||
        currentBuffer_->GetFourccFormat() != fourcc_format ||
        currentBuffer_->GetUsage() != usage)
    {
        EB_ALOGD_IF("old[%d,%d,%s]=>[%d,%d,%s] queue.size()=%zu name=%s",
                    currentBuffer_->GetWidth(), currentBuffer_->GetHeight(),
                    getDrmFourccString(currentBuffer_->GetFourccFormat()), w, h,
                    getDrmFourccString(fourcc_format), bufferQueue_.size(),
                    sName_.c_str());
        return true;
    }
    return false;
}

std::shared_ptr<EBookBuffer> EBookBufferQueue::FrontBuffer()
{
    std::lock_guard<std::mutex> lk(mtx_);
    if (bufferQueue_.size() > 0)
    {
        currentBuffer_ = bufferQueue_.front();
        EB_ALOGD_IF(
            "Id=0x%" PRIx64 " Buffer=%p , queue.size()=%zu, Front success!",
            currentBuffer_->GetId(), currentBuffer_.get(), bufferQueue_.size());
        return currentBuffer_;
    }
    return NULL;
}

std::shared_ptr<EBookBuffer> EBookBufferQueue::BackBuffer()
{
    std::lock_guard<std::mutex> lk(mtx_);
    if (bufferQueue_.size() > 0)
    {
        currentBuffer_ = bufferQueue_.back();
        EB_ALOGD_IF(
            "Id=0x%" PRIx64 " Buffer=%p , queue.size()=%zu, Back success!",
            currentBuffer_->GetId(), currentBuffer_.get(), bufferQueue_.size());
        return currentBuffer_;
    }
    return NULL;
}

std::shared_ptr<EBookBuffer> EBookBufferQueue::DequeueBuffer(
    int w, int h, int stride, int32_t fourcc_format, uint64_t usage,
    const char* name)
{
    std::lock_guard<std::mutex> lk(mtx_);
    if (bufferQueue_.size() == iMaxBufferSize_)
    {
        for (int i = 0; i < iMaxBufferSize_; i ++) {
            currentBuffer_ = bufferQueue_.front();
            bufferQueue_.pop();
            if (!currentBuffer_->GetIsOccupied()) {
                break;
            }
            bufferQueue_.push(currentBuffer_);
            currentBuffer_ = NULL;
        }
        if (currentBuffer_ == NULL) {
            EB_ALOGE("No unoccupied buffer");
            return NULL;
        }
        if (NeedsReallocation(w, h, stride, fourcc_format, usage))
        {
            currentBuffer_ = std::make_shared<EBookBuffer>(
                w, h, stride, fourcc_format, usage, name);
            if (currentBuffer_->Init())
            {
                EB_ALOGD_IF("Buffer Init fail, w=%d h=%d format=%s name=%s", w,
                            h, getDrmFourccString(fourcc_format), name);
                return NULL;
            }
            EB_ALOGD_IF(
                " NeedsReallocation sucess! w=%d h=%d format=%s name=%s", w, h,
                getDrmFourccString(fourcc_format), name);
            return currentBuffer_;
        }
        currentBuffer_->WaitReleaseFence();
        currentBuffer_->WaitFinishFence();
        EB_ALOGD_IF("Id=0x%" PRIx64
                    " fd=%d Buffer=%p, queue.size()=%zu, dequeue success!",
                    currentBuffer_->GetId(), currentBuffer_->GetFd(),
                    currentBuffer_.get(), bufferQueue_.size());
        return currentBuffer_;
    }
    else
    {
        currentBuffer_ = std::make_shared<EBookBuffer>(
            w, h, stride, fourcc_format, usage, name);
        if (currentBuffer_->Init())
        {
            EB_ALOGD_IF("Buffer Init fail, w=%d h=%d format=%s name=%s", w, h,
                        getDrmFourccString(fourcc_format), name);
            return NULL;
        }
    }
    EB_ALOGD_IF("Id=0x%" PRIx64
                " fd=%d Buffer=%p, queue.size()=%zu, dequeue success!",
                currentBuffer_->GetId(), currentBuffer_->GetFd(),
                currentBuffer_.get(), bufferQueue_.size());
    return currentBuffer_;
}

int EBookBufferQueue::QueueBuffer(const std::shared_ptr<EBookBuffer> buffer)
{
    std::lock_guard<std::mutex> lk(mtx_);
    if (currentBuffer_ != NULL)
    {
        if (buffer == currentBuffer_)
        {
            EB_ALOGD_IF("Id=0x%" PRIx64
                        " fd=%d Buffer=%p , queue.size()=%zu, queue success!",
                        buffer->GetId(), currentBuffer_->GetFd(), buffer.get(),
                        bufferQueue_.size());
            bufferQueue_.push(currentBuffer_);
            currentBuffer_ = NULL;
            return 0;
        }
    }
    EB_ALOGD_IF("Queue fail, Id=0x%" PRIx64
                " fd=%d current=%p buffer=%p queue.size()=%zu name=%s",
                buffer->GetId(), currentBuffer_->GetFd(), currentBuffer_.get(),
                buffer.get(), bufferQueue_.size(), sName_.c_str());
    return -1;
}

int EBookBufferQueue::ReleaseBuffer()
{
    std::lock_guard<std::mutex> lk(mtx_);
    while (bufferQueue_.size() > 0)
    {
        bufferQueue_.pop();
    }
    currentBuffer_ = NULL;
    return -1;
}