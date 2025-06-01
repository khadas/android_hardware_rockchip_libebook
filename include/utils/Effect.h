

#pragma once
#include <sys/types.h>
#include <cstdint>

/* 设置具体数据可通过 /sys/devices/system/cpu/cpu%d/cpu_capacity 查询
 * 0-1024 为 CPU 性能量化值，1024即为性能最强的核心+最高的频率
 * RK3588 设置 512 相当于设置大核，并将频率提频到1.6GHz
 * rate_limit_us 配置为CPU的调频间隔，1000 即为 1ms
 * echo 1000 > /sys/devices/system/cpu/cpu0/cpufreq/schedutil/rate_limit_us
 * echo 1000 > /sys/devices/system/cpu/cpu4/cpufreq/schedutil/rate_limit_us
 * echo 1000 > /sys/devices/system/cpu/cpu6/cpufreq/schedutil/rate_limit_us
 */
#ifdef ENABLE_RK3588
#define EB_SCHED_UTIL_MIN 512
#else
#define EB_SCHED_UTIL_MIN 1024
#endif

int setUtilMin(pid_t tid, uint32_t utilMin);