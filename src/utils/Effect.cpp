#define LOG_TAG "SvepEff"
#include "utils/Effect.h"
#include "utils/Log.h"

#include <linux/sched.h>
#include <errno.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifndef SCHED_FLAG_KEEP_POLICY
#define SCHED_FLAG_KEEP_POLICY 0x08
#endif

#ifndef SCHED_FLAG_KEEP_PARAMS
#define SCHED_FLAG_KEEP_PARAMS 0x10
#endif

#ifndef SCHED_FLAG_UTIL_CLAMP_MIN
#define SCHED_FLAG_UTIL_CLAMP_MIN 0x20
#endif

#ifndef SCHED_FLAG_KEEP_ALL
#define SCHED_FLAG_KEEP_ALL (SCHED_FLAG_KEEP_POLICY | SCHED_FLAG_KEEP_PARAMS)
#endif

int setUtilMin(pid_t tid, uint32_t utilMin)
{
    typedef struct
    {
        uint32_t size;
        uint32_t sched_policy;
        uint64_t sched_flags;
        int32_t sched_nice;
        uint32_t sched_priority;
        uint64_t sched_runtime;
        uint64_t sched_deadline;
        uint64_t sched_period;
        uint32_t sched_util_min;
        uint32_t sched_util_max;
    } sched_attr_t;
    sched_attr_t attr;
    memset(&attr, 0x0, sizeof(attr));
    attr.size           = sizeof(attr);
    attr.sched_flags    = SCHED_FLAG_KEEP_ALL | SCHED_FLAG_UTIL_CLAMP_MIN;
    attr.sched_util_min = utilMin;

    if (syscall(__NR_sched_setattr, tid, &attr, 0 /* flags */))
    {
        EB_ALOGW("%s: Cannot set sched_util_min for pid %d to %u  %s", __func__,
                 tid, attr.sched_util_min, strerror(errno));
        return -1;
    }
    EB_ALOGI("%s: Successfully set sched_util_min for pid %d to %u", __func__,
             tid, attr.sched_util_min);
    return 0;
}