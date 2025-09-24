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

#include "utils/worker.h"

#include <sys/prctl.h>
#include <sys/resource.h>

Worker::Worker(const char *name, int priority)
    : name_(name), priority_(priority), exit_(false), initialized_(false)
{
}

Worker::~Worker() { Exit(); }

int Worker::InitWorker()
{
    std::lock_guard<std::mutex> lk(mutex_);
    if (initialized()) return -EALREADY;

    thread_ = std::unique_ptr<std::thread>(
        new std::thread(&Worker::InternalRoutine, this));
    initialized_ = true;
    exit_        = false;

    return 0;
}

void Worker::Exit()
{
    std::unique_lock<std::mutex> lk(mutex_);
    exit_ = true;
    if (initialized())
    {
        lk.unlock();
        cond_.notify_all();
        thread_->join();
        initialized_ = false;
    }
}

int Worker::WaitForSignalOrExitLocked(int64_t max_nanoseconds)
{
    int ret = 0;
    if (should_exit()) return -EINTR;

    std::unique_lock<std::mutex> lk(mutex_, std::adopt_lock);
    if (max_nanoseconds < 0)
    {
        cond_.wait(lk);
    }
    else if (std::cv_status::timeout ==
             cond_.wait_for(lk, std::chrono::nanoseconds(max_nanoseconds)))
    {
        ret = -ETIMEDOUT;
    }

    // exit takes precedence on timeout
    if (should_exit()) ret = -EINTR;

    // release leaves mutex locked when going out of scope
    lk.release();

    return ret;
}

int Worker::WaitForTimeoutOrExitLocked(int64_t max_nanoseconds)
{
    int ret = 0;
    if (should_exit()) return -EINTR;

    std::unique_lock<std::mutex> lk(mutex_, std::adopt_lock);

    lk.unlock();

    if (max_nanoseconds >= 0)
    {
        std::this_thread::sleep_for(std::chrono::nanoseconds(max_nanoseconds));
        ret = -ETIMEDOUT;
    }

    lk.lock();

    // exit takes precedence on timeout
    if (should_exit()) ret = -EINTR;

    // release leaves mutex locked when going out of scope
    lk.release();

    return ret;
}

void Worker::InternalRoutine()
{
    setpriority(PRIO_PROCESS, 0, priority_);
    prctl(PR_SET_NAME, name_.c_str());

    std::unique_lock<std::mutex> lk(mutex_, std::defer_lock);

    while (true)
    {
        lk.lock();
        if (should_exit()) return;
        lk.unlock();

        Routine();
    }
}
