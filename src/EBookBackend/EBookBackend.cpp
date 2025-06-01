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
#define LOG_TAG    "EBookBak"

#include <dirent.h>

#include <string>
#include <sys/ioctl.h>
#include <sys/mman.h>

#include "EBookBackend/EBookBackend.h"
#include "EBookBackend/EBookBackendType.h"
#include "EBookContext.h"
#include "buffer/drm_fourcc.h"
#include "sw-sync/sync/sync.h"
#include "sw-sync/sw_sync.h"
#include "utils/Log.h"

#include "utils.h"
// Use im2d api
#include <im2d.hpp>
#include "RockchipRga.h"

EBookBackend::EBookBackend() : mInit_(false) {}

EBookBackend::~EBookBackend() {}

EBookError EBookBackend::Init()
{
    int ret = mEBookCvtCommit_.Init();
    if (ret)
    {
        EB_ALOGE("PreProcess init failed ret=%d\n", ret);
        return EBookError::BadInit;
    }

    // 绑定大核
    ret = BindToCpu();
    if (ret)
    {
        EB_ALOGE("Bind to CpuBig fail!");
    }
    else
    {
        EB_ALOGV_IF("Bind to CpuBig Success!");
    }

    mInit_ = true;
    return EBookError::None;
}

int EBookBackend::BindToCpu()
{
    DIR *task_dir;
    struct dirent *tid_dir;
    int pid, tid;
    int ret;
    char filename[64];
    const int max_core_num = 8;
    char cpu_node_name[256];
    FILE *pfile = NULL;
    cpu_set_t mask;
    CPU_ZERO(&mask);
    int big_core_count = 0;

    for (int i = 0; i < max_core_num; i++)
    {
        const int big_core_num = 4;
        sprintf(cpu_node_name, "/sys/devices/system/cpu/cpu%d/cpu_capacity", i);
        pfile = fopen(cpu_node_name, "rb");
        if (pfile != NULL)
        {
            char cpu_capacity[64];
            int fret = fread((void *)cpu_capacity, 1, 8, pfile);
            if (fret > 0)
            {
                int num = atoi(cpu_capacity);
                if (num == 1024)
                {
                    CPU_SET(i + 1, &mask);
                    big_core_count++;
                    EB_ALOGV_IF("bind thread on cpu%d\n", i);
                }
            }
            fclose(pfile);
        }
        else
        {
            EB_ALOGE("fail to open %s \n", cpu_node_name);
            continue;
        }
        if (big_core_count == big_core_num)
        {
            break;
        }
    }

    // bind whole processId to cpu big
    pid = getpid();
    ret = sched_setaffinity(pid, sizeof(mask), &mask);
    if (ret < 0)
    {
        EB_ALOGE("sched_setaffinity return %d \n", ret);
        return -1;
    }
    else
    {
        EB_ALOGV_IF("sched_setaffinity success!");
    }

    // bind all threads before
    sprintf(filename, "/proc/%d/task", pid);
    task_dir = opendir(filename);
    if (!task_dir) EB_ALOGE("opendir failed!");

    while ((tid_dir = readdir(task_dir)))
    {
        if (!isdigit(tid_dir->d_name[0])) continue;
        tid = atoi(tid_dir->d_name);
        ret = sched_setaffinity(tid, sizeof(mask), &mask);
        if (ret < 0)
        {
            EB_ALOGE("thread %d sched_setaffinity return %d\n", tid, ret);
            closedir(task_dir);
            return -1;
        }
        else
        {
            EB_ALOGV_IF("thread %d sched_setaffinity success!", tid);
        }
    }

    closedir(task_dir);
    return 0;
}

EBookError EBookBackend::GetEBookInfo(int *width, int *height, int *width_mm,
                                      int *height_mm)
{
    if (mInit_ == false)
    {
        EB_ALOGE("EBookBackend not initialized, unable to operate ebook.");
        return EBookError::BadInit;
    }

    int ret = mEBookCvtCommit_.GetEBookInfo(width, height, width_mm, height_mm);
    if (ret)
    {
        EB_ALOGE("GetEBookInfo failed ret=%d\n", ret);
        return EBookError::BadInit;
    }

    return EBookError::None;
}

EBookError EBookBackend::SetEBookPowerMode(int power_mode)
{
    if (mInit_ == false)
    {
        EB_ALOGE("EBookBackend not initialized, unable to operate ebook.");
        return EBookError::BadInit;
    }

    int ret = mEBookCvtCommit_.SetEBookPowerMode(power_mode);
    if (ret)
    {
        EB_ALOGE("SetEBookPowerMode failed ret=%d\n", ret);
        return EBookError::BadInit;
    }

    return EBookError::None;
}

int EBookBackend::Commit(const std::shared_ptr<EBookContext> ctx,
                         int *out_fence)
{
    if (mInit_ == false)
    {
        EB_ALOGE("EBookBackend not initialized, unable to operate ebook.");
        return -1;
    }

    // Ctx 转换为 EBookBackendContext
    std::shared_ptr<EBookBackendContext> abCtx =
        std::make_shared<EBookBackendContext>(ctx);

    // 提交异步处理线程
    mEBookCvtCommit_.Queue(abCtx);

    // 提取FinishFence
    *out_fence = abCtx->ufCurrentFinishFence_.Dup();

    return 0;
}
