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

#ifndef ANDROID_WORKER_H_
#define ANDROID_WORKER_H_

#include <stdint.h>
#include <stdlib.h>
#include <string>

#include <condition_variable>
#include <mutex>
#include <thread>

class Worker
{
public:
    void Lock() { mutex_.lock(); }
    void Unlock() { mutex_.unlock(); }

    void Signal() { cond_.notify_all(); }

    void Exit();

    bool initialized() const { return initialized_; }

protected:
    Worker(const char *name, int priority);
    virtual ~Worker();

    int InitWorker();
    virtual void Routine() = 0;

    /*
     * Must be called with the lock acquired. max_nanoseconds may be negative to
     * indicate infinite timeout, otherwise it indicates the maximum time span
     * to wait for a signal before returning. Returns -EINTR if interrupted by
     * exit request, or -ETIMEDOUT if timed out
     */
    int WaitForSignalOrExitLocked(int64_t max_nanoseconds = -1);
    int WaitForTimeoutOrExitLocked(int64_t max_nanoseconds = -1);

    bool should_exit() const { return exit_; }

    std::mutex mutex_;
    std::condition_variable cond_;

private:
    void InternalRoutine();

    std::string name_;
    int priority_;

    std::unique_ptr<std::thread> thread_;
    bool exit_;
    bool initialized_;
};
#endif // ANDROID_WORKER_H_
