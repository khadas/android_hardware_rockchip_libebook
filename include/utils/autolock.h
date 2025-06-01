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

#ifndef ANDROID_AUTO_LOCK_H_
#define ANDROID_AUTO_LOCK_H_

#include <pthread.h>

class AutoLock
{
public:
    AutoLock(pthread_mutex_t *mutex, const char *const name)
        : mutex_(mutex), name_(name)
    {
    }
    ~AutoLock()
    {
        if (locked_) Unlock();
    }

    AutoLock(const AutoLock &rhs)            = delete;
    AutoLock &operator=(const AutoLock &rhs) = delete;

    int Lock();
    int Unlock();

private:
    pthread_mutex_t *const mutex_;
    bool locked_ = false;
    const char *const name_;
};

#endif
