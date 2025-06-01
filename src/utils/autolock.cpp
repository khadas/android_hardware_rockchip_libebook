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
#define LOG_TAG    "hwc-drm-auto-lock"

#include "utils/autolock.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>

#define EB_ALOGE(x, ...) \
    printf("%s,line=%d " x, __FUNCTION__, __LINE__, ##__VA_ARGS__)

int AutoLock::Lock()
{
    if (locked_)
    {
        EB_ALOGE("Invalid attempt to double lock AutoLock %s", name_);
        return -EINVAL;
    }
    int ret = pthread_mutex_lock(mutex_);
    if (ret)
    {
        EB_ALOGE("Failed to acquire %s lock %d", name_, ret);
        return ret;
    }
    locked_ = true;
    return 0;
}

int AutoLock::Unlock()
{
    if (!locked_)
    {
        EB_ALOGE("Invalid attempt to unlock unlocked AutoLock %s", name_);
        return -EINVAL;
    }
    int ret = pthread_mutex_unlock(mutex_);
    if (ret)
    {
        EB_ALOGE("Failed to release %s lock %d", name_, ret);
        return ret;
    }
    locked_ = false;
    return 0;
}
