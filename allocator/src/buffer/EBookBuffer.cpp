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
#define LOG_TAG    "EbookBuf"

#include <sw-sync/sync/sync.h>
#include <sw-sync/sw_sync.h>
#include <string.h>
#include <inttypes.h>

#include "buffer/EBookBuffer.h"
#include "utils/Log.h"
#include "buffer/drm_utils.h"

static uint64_t getBufferId()
{
    static std::atomic<uint64_t> nextId(0);
    return static_cast<uint64_t>(nextId++);
}

EBookBuffer::EBookBuffer(int w, int h, int stride, uint32_t fourcc_format,
                         const char* name)
    : uId(getBufferId()),
      iFd_(-1),
      iWidth_(w),
      iHeight_(h),
      iStride_(stride),
      iHeightStride_(h),
      uFourccFormat_(fourcc_format),
      iByteStride_(-1),
      iUsage_(-1),
      iFinishFence_(-1),
      iReleaseFence_(-1),
      bInit_(false),
      sName_(std::string(name))
{
}

EBookBuffer::EBookBuffer(int w, int h, int stride, uint32_t fourcc_format,
                         uint64_t usage, const char* name)
    : uId(getBufferId()),
      iFd_(-1),
      iWidth_(w),
      iHeight_(h),
      iStride_(stride),
      iHeightStride_(h),
      uFourccFormat_(fourcc_format),
      iByteStride_(-1),
      iUsage_(0),
      iFinishFence_(-1),
      iReleaseFence_(-1),
      bInit_(false),
      sName_(std::string(name))
{
}

EBookBuffer::EBookBuffer(int w, int h, int stride, int h_stride,
                         uint32_t fourcc_format, uint64_t usage,
                         const char* name)
    : uId(getBufferId()),
      iFd_(-1),
      iWidth_(w),
      iHeight_(h),
      iStride_(stride),
      iHeightStride_(h_stride),
      uFourccFormat_(fourcc_format),
      iByteStride_(-1),
      iUsage_(0),
      iFinishFence_(-1),
      iReleaseFence_(-1),
      bInit_(false),
      sName_(std::string(name))
{
}

EBookBuffer::~EBookBuffer()
{
    WaitFinishFence();
    WaitReleaseFence();

    std::lock_guard<std::mutex> lk(mtx_);

    if (iFd_ > 0)
    {
        close(iFd_);
        iFd_ = -1;
    }

    int ret = mAllocator_->Free(uBufferId_);
    if (ret < 0)
    {
        EB_ALOGE("EBookBuffer free fail, w=%d h=%d format=%s Id=0x%" PRIx64 "",
                 iWidth_, iHeight_, getDrmFourccString(uFourccFormat_),
                 uBufferId_);
    }
    else
    {
        EB_ALOGD_IF(
            "EBookBuffer free success, w=%d h=%d format=%s Id=0x%" PRIx64 "",
            iWidth_, iHeight_, getDrmFourccString(uFourccFormat_), uBufferId_);
    }
}

int EBookBuffer::Init()
{
    std::lock_guard<std::mutex> lk(mtx_);
    if (bInit_)
    {
        EB_ALOGW_IF("EBookBuffer has init, w=%d h=%d format=%s", iWidth_,
                    iHeight_, getDrmFourccString(uFourccFormat_));
        return 0;
    }

    if (iWidth_ <= 0 || iHeight_ <= 0 || uFourccFormat_ <= 0)
    {
        EB_ALOGE("EBookBuffer init fail, w=%d h=%d format=%s", iWidth_,
                 iHeight_, getDrmFourccString(uFourccFormat_));
        return -1;
    }

    mAllocator_ = EBookAllocator::GetInstance();
    if (mAllocator_ == NULL)
    {
        EB_ALOGE("Allocator init fail, w=%d h=%d format=%s", iWidth_, iHeight_,
                 getDrmFourccString(uFourccFormat_));
        return -1;
    }

    int alloc_stride   = (iStride_ > 0 ? iStride_ : iWidth_);
    int alloc_h_stride = (iHeightStride_ > 0 ? iHeightStride_ : iHeight_);

    iFd_ = mAllocator_->Alloc(alloc_stride, alloc_h_stride, uFourccFormat_, 1,
                              sName_, &iByteStride_, &iSize_, &uBufferId_);
    if (iFd_ <= 0)
    {
        EB_ALOGE("Allocator::alloc init fail, w=%d h=%d format=%s", iWidth_,
                 iHeight_, getDrmFourccString(uFourccFormat_));
        return -1;
    }

    EB_ALOGV_IF("Allocator::alloc success, w=%d h=%d s=%d s_h=%d format=%s",
                iWidth_, iHeight_, iStride_, iHeightStride_,
                getDrmFourccString(uFourccFormat_));

    bInit_ = true;
    return 0;
}

bool EBookBuffer::initCheck() { return bInit_; }
std::string EBookBuffer::GetName() { return sName_; }
uint64_t EBookBuffer::GetId() { return uId; }
int EBookBuffer::GetFd() { return iFd_; }
int EBookBuffer::GetWidth() { return iWidth_; }
int EBookBuffer::GetHeight() { return iHeight_; }
int EBookBuffer::GetStride() { return iStride_; }
int EBookBuffer::GetHeightStride() { return iHeightStride_; }
int EBookBuffer::GetByteStride() { return iByteStride_; }
int EBookBuffer::GetSize() { return iSize_; }
int EBookBuffer::GetUsage() { return iUsage_; }
uint32_t EBookBuffer::GetFourccFormat() { return uFourccFormat_; }
uint64_t EBookBuffer::GetBufferId() { return uBufferId_; }
EBookUniqueFd EBookBuffer::GetFinishFence() { return dup(iFinishFence_.get()); }
bool EBookBuffer::GetIsOccupied() { return iIsOccupied_ > 0; }
int EBookBuffer::SetFinishFence(int fence)
{
    std::lock_guard<std::mutex> lk(mtx_);
    int ret = 0;
    if (iFinishFence_.get() > 0)
    {
        int ret = sync_wait(iFinishFence_.get(), 1500);
        if (ret)
        {
            EB_ALOGE("Failed to wait for RGA finish fence %d/%d 1500ms",
                     iFinishFence_.get(), ret);
            return -1;
        }
        iFinishFence_.Close();
    }
    iFinishFence_.Set(fence);
    return 0;
}

int EBookBuffer::Lock(void** vaddr)
{
    std::lock_guard<std::mutex> lk(mtx_);
    int ret = mAllocator_->Lock(iFd_, iSize_, vaddr);
    if (*vaddr == NULL)
    {
        EB_ALOGE("Id=0x%" PRIx64 " lock fail ret = %d ", uId, ret);
        return ret;
    }
    iIsOccupied_++;
    return 0;
}

int EBookBuffer::UnLock(void* vaddr)
{
    std::lock_guard<std::mutex> lk(mtx_);
    int ret = mAllocator_->UnLock(vaddr, iSize_);
    if (ret)
    {
        EB_ALOGE("Id=0x%" PRIx64 " unlock fail ret = %d ", uId, ret);
        return ret;
    }
    if (iIsOccupied_ > 0)
        iIsOccupied_--;
    return 0;
}

int EBookBuffer::WaitFinishFence()
{
    std::lock_guard<std::mutex> lk(mtx_);
    int ret = 0;
    if (iFinishFence_.get() > 0)
    {
        int ret = sync_wait(iFinishFence_.get(), 1500);
        if (ret)
        {
            EB_ALOGE("Failed to wait for RGA finish fence %d/%d 1500ms",
                     iFinishFence_.get(), ret);
        }
        iFinishFence_.Close();
    }
    return ret;
}
EBookUniqueFd EBookBuffer::GetReleaseFence()
{
    return iReleaseFence_.Release();
}
EBookOutputFd EBookBuffer::ReleaseFenceOutput()
{
    std::lock_guard<std::mutex> lk(mtx_);
    int ret = 0;
    if (iReleaseFence_.get() > 0)
    {
        int ret = sync_wait(iReleaseFence_.get(), 1500);
        if (ret)
        {
            EB_ALOGE("Failed to wait for RGA release fence %d/%d 1500ms",
                     iFinishFence_.get(), ret);
            return EBookOutputFd(NULL);
        }
        iReleaseFence_.Close();
    }
    return EBookOutputFd(iReleaseFence_.get_ptr());
}
int EBookBuffer::WaitReleaseFence()
{
    std::lock_guard<std::mutex> lk(mtx_);
    int ret = 0;
    if (iReleaseFence_.get() > 0)
    {
        int ret = sync_wait(iReleaseFence_.get(), 1500);
        if (ret)
        {
            EB_ALOGE("Failed to wait for RGA release fence %d/%d 1500ms",
                     iFinishFence_.get(), ret);
        }
        iReleaseFence_.Close();
    }
    return ret;
}

int EBookBuffer::DumpData()
{
    std::lock_guard<std::mutex> lk(mtx_);
    if (!bInit_)
    {
        EB_ALOGE("EBookBuffer has uninit, w=%d h=%d format=%s", iWidth_,
                 iHeight_, getDrmFourccString(uFourccFormat_));
        return 0;
    }

    void* cpu_addr       = NULL;
    static int frame_cnt = 0;

    int ret              = mAllocator_->Lock(iFd_, iSize_, &cpu_addr);
    if (cpu_addr == NULL)
    {
        EB_ALOGE("Id=0x%" PRIx64 " lock fail ret = %d ", uId, ret);
        return ret;
    }

    FILE* pfile = NULL;
    char data_name[100];
    sprintf(data_name, "/data/dump/I%" PRIu64 "_%s_%dx%d_s%dx%d_%s.bin", uId,
            sName_.size() < 5 ? "unset" : sName_.c_str(), iWidth_, iHeight_,
            iStride_, iHeightStride_, getDrmFourccString(uFourccFormat_));

    pfile = fopen(data_name, "wb");
    if (pfile)
    {
        fwrite((const void*)cpu_addr, (size_t)(iSize_), 1, pfile);
        fflush(pfile);
        fclose(pfile);
        EB_ALOGI("output layer name=%s", data_name);
    }
    else
    {
        EB_ALOGE_IF("Open %s fail, dump surface Id=0x%" PRIx64
                 " w=%d h=%d stride=%d"
                 " format=%s byte_stride=%d size=%zu, cpu_addr=%p",
                 data_name, uId, iWidth_, iHeight_, iStride_,
                 getDrmFourccString(uFourccFormat_), iByteStride_,
                 (size_t)(iSize_), cpu_addr);
    }

    ret = mAllocator_->UnLock(cpu_addr, iSize_);
    if (ret)
    {
        EB_ALOGE("Id=0x%" PRIx64 " unlock fail ret = %d ", uId, ret);
        return ret;
    }

    fprintf(stderr, "Image output to %s\n", data_name);
    return ret;
}

static int GetFileTotalSize(FILE* pfile, int *total_size)
{
    if (pfile == NULL)
        return 0;

    fseek(pfile, 0, SEEK_END);
    *total_size = ftell(pfile);
    fseek(pfile, 0, SEEK_SET);

    return *total_size;
}

int EBookBuffer::FillFromFile(const char* file_name, int *total_size, int offset, int size)
{
    std::lock_guard<std::mutex> lk(mtx_);
    if (!bInit_)
    {
        EB_ALOGE("EBookBuffer has init, w=%d h=%d format=%d", iWidth_, iHeight_,
                 uFourccFormat_);
        return 0;
    }

    void* cpu_addr       = NULL;
    static int frame_cnt = 0;

    int ret              = mAllocator_->Lock(iFd_, iSize_, &cpu_addr);
    if (cpu_addr == NULL)
    {
        EB_ALOGE("Id=0x%" PRIx64 " lock fail ret = %d ", uId, ret);
        return ret;
    }

    FILE* pfile = NULL;
    pfile       = fopen(file_name, "rb");
    if (GetFileTotalSize(pfile, total_size) == 0) {
        EB_ALOGE("Read %s fail, Id=0x%" PRIx64 " w=%d h=%d stride=%d"
                 " format=%s byte_stride=%d offset=%d size=%zu, cpu_addr=%p",
                 file_name, uId, iWidth_, iHeight_, iStride_,
                 getDrmFourccString(uFourccFormat_), iByteStride_,
                 offset, (size_t)(iSize_), cpu_addr);
        goto out;
    }

    if (fseek(pfile, offset, SEEK_SET) != 0) {
        EB_ALOGE("Read %s fail, Id=0x%" PRIx64 " w=%d h=%d stride=%d"
                 " format=%s byte_stride=%d offset=%d size=%zu, cpu_addr=%p",
                 file_name, uId, iWidth_, iHeight_, iStride_,
                 getDrmFourccString(uFourccFormat_), iByteStride_,
                 offset, (size_t)(iSize_), cpu_addr);
        goto out;
    }

    fread(cpu_addr, (size_t)(size), 1, pfile);
    fflush(pfile);
    fclose(pfile);

    EB_ALOGD_IF("Read %s success, Id=0x%" PRIx64 " w=%d h=%d stride=%d"
                 " format=%s byte_stride=%d offset=%d size=%zu, cpu_addr=%p",
                 file_name, uId, iWidth_, iHeight_, iStride_,
                 getDrmFourccString(uFourccFormat_), iByteStride_,
                 offset, (size_t)(iSize_), cpu_addr);

out:
    ret = mAllocator_->UnLock(cpu_addr, iSize_);
    if (ret)
    {
        EB_ALOGE("Id=0x%" PRIx64 " unlock fail ret = %d ", uId, ret);
        return ret;
    }

    return ret;
}
