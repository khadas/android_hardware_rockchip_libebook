/*
 * Copyright (C) 2016 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#define LOG_TAG "SvepAlloc"

#include <inttypes.h>
#include <string>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/dma-buf.h>
#include <linux/dma-heap.h>

#include "allocator/EBookAllocator.h"
#include "allocator/ion.h"
#include "buffer/drm_fourcc.h"

#include "utils/Log.h"

static uint64_t getUniqueId()
{
    static std::atomic<uint64_t> nextId(0);
    uint64_t id = static_cast<uint64_t>(getpid()) << 32;
    id |= static_cast<uint64_t>(nextId++);
    return id;
}

EBookAllocator::EBookAllocator() : bValid_(false), ion_fd_(-1) {}
EBookAllocator::~EBookAllocator()
{
    std::lock_guard<std::mutex> lock(mtx_);
    if (alloc_fds_.size() > 0)
    {
        for (auto dma_buffer_fd : alloc_fds_)
        {
            if (dma_buffer_fd.second > 0)
            {
                EB_ALOGV_IF("~EBookAllocator close buffer-id=0x%" PRIx64
                            " fd=%d",
                            dma_buffer_fd.first, dma_buffer_fd.second);
                close(dma_buffer_fd.second);
                dma_buffer_fd.second = -1;
            }
        }
    }
    if (dmabuf_heap_fds_.size() > 0)
    {
        for (auto dmabuf_heap_fd : dmabuf_heap_fds_)
        {
            if (dmabuf_heap_fd.second > 0)
            {
                close(dmabuf_heap_fd.second);
                EB_ALOGV_IF("~EBookAllocator close heap_name=%s fd=%d",
                            dmabuf_heap_fd.first.c_str(),
                            dmabuf_heap_fd.second);
            }
        }
    }
    if (ion_fd_ > 0)
    {
        close(ion_fd_);
        EB_ALOGV_IF("~EBookAllocator close ion_fd=%d", ion_fd_);
        ion_fd_ = -1;
    }
    bValid_ = false;
}

EBookAllocator* EBookAllocator::GetInstance()
{
    static EBookAllocator alloc;
    if (alloc.Init())
    {
        return NULL;
    }
    else
    {
        return &alloc;
    }
};

// std::string 存在 double free问题
const char* kDmaHeapDevice[] = {
    "/dev/dma_heap/system",
    "/dev/dma_heap/system-dma32",
    "/dev/dma_heap/system-uncached",
    "/dev/dma_heap/system-uncached-dma32",
    "/dev/system",
    "/dev/system-dma32",
    "/dev/system-uncached",
    "/dev/system-uncached-dma32",
};

static constexpr char kIonDevice[] = "/dev/ion";

int EBookAllocator::Init()
{
    std::lock_guard<std::mutex> lock(mtx_);
    if (bValid_) return 0;
    for (auto heap_path : kDmaHeapDevice)
    {
        int fd = open(heap_path, O_RDONLY | O_CLOEXEC);
        if (fd < 0)
        {
            EB_ALOGE("open %s fail!", heap_path);
        }
        else
        {
            auto ret = dmabuf_heap_fds_.insert({heap_path, fd});
            EB_ALOGI("open %s success! fd=%d", heap_path, fd);
        }
    }

    if (dmabuf_heap_fds_.size() == 0)
    {
        ion_fd_ = ion_open();
        if (ion_fd_ < 0)
        {
            EB_ALOGE("open /dev/ion fail!");
            return -1;
        }
    }
    bValid_ = true;
    return 0;
}

int EBookAllocator::GetDmaBufferHeapFd(uint64_t usage)
{
    std::string dmabuffer_device_name;
    // TODO: 目前 EB 要求4G以内内存，故仅使用
    // /dev/dma_heap/system-dma32节点申请内存 switch (usage)
    // {
    //     case 0: dmabuffer_device_name = "/dev/dma_heap/system"; break;
    //     case 1: dmabuffer_device_name = "/dev/dma_heap/system-dma32"; break;
    //     case 2: dmabuffer_device_name = "/dev/dma_heap/system-uncached";
    //     break; case 3:
    //         dmabuffer_device_name = "/dev/dma_heap/system-uncached-dma32";
    //         break;
    //     default:
    //         dmabuffer_device_name = "/dev/dma_heap/system-uncached-dma32";
    //         break;
    // }

    int fd_dmabuffer_heap = 0;
    auto it = dmabuf_heap_fds_.find("/dev/dma_heap/system-dma32");
    if (it != dmabuf_heap_fds_.end()) return it->second;
    it = dmabuf_heap_fds_.find("/dev/system-dma32");
    if (it != dmabuf_heap_fds_.end()) return it->second;

    return -1;
}

int EBookAllocator::GetBufferLen(uint32_t stride, uint32_t height,
                                 uint32_t fourcc_format, uint32_t* byte_stride)
{
    unsigned int bpp;
    unsigned int virtual_height;

    switch (fourcc_format)
    {
        case DRM_FORMAT_Y4: bpp = 4; break;
        case DRM_FORMAT_Y8:
        case DRM_FORMAT_C8:
        case DRM_FORMAT_NV12:
        case DRM_FORMAT_NV21:
        case DRM_FORMAT_NV16:
        case DRM_FORMAT_NV61:
        case DRM_FORMAT_YUV420:
        case DRM_FORMAT_YVU420: bpp = 8; break;

        case DRM_FORMAT_ARGB4444:
        case DRM_FORMAT_XRGB4444:
        case DRM_FORMAT_ABGR4444:
        case DRM_FORMAT_XBGR4444:
        case DRM_FORMAT_RGBA4444:
        case DRM_FORMAT_RGBX4444:
        case DRM_FORMAT_BGRA4444:
        case DRM_FORMAT_BGRX4444:
        case DRM_FORMAT_ARGB1555:
        case DRM_FORMAT_XRGB1555:
        case DRM_FORMAT_ABGR1555:
        case DRM_FORMAT_XBGR1555:
        case DRM_FORMAT_RGBA5551:
        case DRM_FORMAT_RGBX5551:
        case DRM_FORMAT_BGRA5551:
        case DRM_FORMAT_BGRX5551:
        case DRM_FORMAT_RGB565:
        case DRM_FORMAT_BGR565:
        case DRM_FORMAT_UYVY:
        case DRM_FORMAT_VYUY:
        case DRM_FORMAT_YUYV:
        case DRM_FORMAT_YVYU: bpp = 16; break;

        case DRM_FORMAT_BGR888:
        case DRM_FORMAT_RGB888: bpp = 24; break;

        case DRM_FORMAT_ARGB8888:
        case DRM_FORMAT_XRGB8888:
        case DRM_FORMAT_ABGR8888:
        case DRM_FORMAT_XBGR8888:
        case DRM_FORMAT_RGBA8888:
        case DRM_FORMAT_RGBX8888:
        case DRM_FORMAT_BGRA8888:
        case DRM_FORMAT_BGRX8888:
        case DRM_FORMAT_ARGB2101010:
        case DRM_FORMAT_XRGB2101010:
        case DRM_FORMAT_ABGR2101010:
        case DRM_FORMAT_XBGR2101010:
        case DRM_FORMAT_RGBA1010102:
        case DRM_FORMAT_RGBX1010102:
        case DRM_FORMAT_BGRA1010102:
        case DRM_FORMAT_BGRX1010102:
            bpp = 32;
            break;

            // case DRM_FORMAT_XRGB16161616F:
            // case DRM_FORMAT_XBGR16161616F:
            // case DRM_FORMAT_ARGB16161616F:
            // case DRM_FORMAT_ABGR16161616F:
            // 	bpp = 64;
            // 	break;

        default:
            EB_ALOGE("unsupported format 0x%08x", fourcc_format);
            return -1;
    }

    *byte_stride = stride * bpp / 8;

    switch (fourcc_format)
    {
        case DRM_FORMAT_Y4:
        case DRM_FORMAT_Y8: virtual_height = height; break;
        case DRM_FORMAT_NV12:
        case DRM_FORMAT_NV21:
        case DRM_FORMAT_YUV420:
        case DRM_FORMAT_YVU420: virtual_height = height * 3 / 2; break;

        case DRM_FORMAT_NV16:
        case DRM_FORMAT_NV61: virtual_height = height * 2; break;

        default: virtual_height = height; break;
    }

    return *byte_stride * virtual_height;
}

int EBookAllocator::AllocDmaBufferHeap(int fd, size_t len, unsigned int flags,
                                       int* dmabuf_fd)
{
    if (dmabuf_fd == NULL) return -EINVAL;

    struct dma_heap_allocation_data data = {0, 0, 0, 0};
    data.len                             = len;
    data.fd_flags                        = O_RDWR | O_CLOEXEC;
    data.heap_flags                      = flags;

    int ret = ioctl(fd, DMA_HEAP_IOCTL_ALLOC, &data);
    if (ret < 0) return ret;

    *dmabuf_fd = (int)data.fd;
    return ret;
}

int EBookAllocator::Alloc(uint32_t stride, uint32_t h_stride,
                          uint32_t fourcc_format, uint64_t usage,
                          std::string requestorName, uint32_t* byte_stride,
                          int* size, uint64_t* buffer_id)
{
    std::lock_guard<std::mutex> lock(mtx_);

    if (!bValid_)
    {
        EB_ALOGD_IF("EBookAllocator is closed!");
        return -1;
    }

    int len = GetBufferLen(stride, h_stride, fourcc_format, byte_stride);
    if (len <= 0)
    {
        EB_ALOGE("EBookAllocator::GetBufferLen fail stride=%d h_stride=%d "
                 "format=%d ",
                 stride, h_stride, fourcc_format);
        return -1;
    }

    if (dmabuf_heap_fds_.size() > 0)
    {
        EB_ALOGI("alloc dma heap buffer");
        int dma_device_fd = GetDmaBufferHeapFd(usage);
        if (dma_device_fd <= 0)
        {
            EB_ALOGE(
                "EBookAllocator::GetDmaBufferHeapFd fail stride=%d h_stride=%d "
                "format=%d ",
                stride, h_stride, fourcc_format);
            return -1;
        }

        int dma_buffer_fd = 0;
        int ret = AllocDmaBufferHeap(dma_device_fd, len, 0, &dma_buffer_fd);
        if (ret < 0)
        {
            EB_ALOGE(
                "EBookAllocator::AllocDmaBufferHeap fail stride=%d h_stride=%d "
                "format=%d ",
                stride, h_stride, fourcc_format);
            return -1;
        }

        if (dma_buffer_fd > 0)
        {
            *buffer_id = getUniqueId();
            *size      = len;
            alloc_fds_.insert({*buffer_id, dma_buffer_fd});
            EB_ALOGV_IF("Alloc Buffer-Id=0x%" PRIx64
                        " dma_buffer_fd=%d size=%d alloc_fds_.size()=%zu",
                        *buffer_id, dma_buffer_fd, len, alloc_fds_.size());
            return dup(dma_buffer_fd);
        }
    }
    else
    {
        EB_ALOGI("alloc ion buffer");
        size_t align    = 0;
        int prot        = PROT_READ | PROT_WRITE;
        int map_flags   = MAP_SHARED;
        int alloc_flags = 0;
        int heap_mask   = 2;
        int ion_fd      = -1;
        int ret =
            ion_alloc_fd(ion_fd_, len, align, heap_mask, alloc_flags, &ion_fd);
        if (ret != 0)
        {
            EB_ALOGE(
                "EBookAllocator::AllocIonBuffer fail stride=%d h_stride=%d "
                "format=%d ",
                stride, h_stride, fourcc_format);
            return -1;
        }
        else
        {
            if (ion_fd > 0)
            {
                *buffer_id = getUniqueId();
                *size      = len;
                alloc_fds_.insert({*buffer_id, ion_fd});
                EB_ALOGV_IF("Alloc Buffer-Id=0x%" PRIx64
                            " ion_fd=%d size=%d alloc_fds_.size()=%zu",
                            *buffer_id, ion_fd, len, alloc_fds_.size());
                return dup(ion_fd);
            }
        }
    }

    return -1;
}

int EBookAllocator::Lock(int fd, int size, void** vaddr)
{
    std::lock_guard<std::mutex> lock(mtx_);
    *vaddr = (char*)mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (*vaddr == nullptr)
    {
        EB_ALOGE("Can not map input fd %d", fd);
        return -1;
    }
    return 0;
}

int EBookAllocator::UnLock(void* vaddr, int size)
{
    std::lock_guard<std::mutex> lock(mtx_);
    return munmap(vaddr, size);
}

int EBookAllocator::Free(uint64_t buffer_id)
{
    std::lock_guard<std::mutex> lock(mtx_);
    if (!bValid_)
    {
        EB_ALOGD_IF("EBookAllocator is closed!");
        return -1;
    }

    EB_ALOGV_IF("Free Buffer-Id=0x%" PRIx64 " alloc_fds_.size()=%zu ",
                buffer_id, alloc_fds_.size());
    auto it = alloc_fds_.find(buffer_id);
    if (it != alloc_fds_.end())
    {
        close(it->second);
        alloc_fds_.erase(it);
        EB_ALOGV_IF("Free erase Buffer-Id=0x%" PRIx64 " ", buffer_id);
        return 0;
    }

    return -1;
}