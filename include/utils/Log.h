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

#ifndef EB_LOG_H
#define EB_LOG_H

#undef LOGD
#undef LOGI
#undef LOGW
#undef LOGE

enum EB_LOG_LEVEL
{
    // Log level flag
    /*1*/
    EB_DBG_FETAL = 1 << 0,
    /*2*/
    EB_DBG_ERROR = 1 << 1,
    /*4*/
    EB_DBG_WARN = 1 << 2,
    /*8*/
    EB_DBG_INFO = 1 << 3,
    /*16*/
    EB_DBG_DEBUG = 1 << 4,
    /*32*/
    EB_DBG_VERBOSE = 1 << 5,
    /*Mask*/
    EB_DBG_MARSK = 0xFF,
};

#ifdef __ANDROID__
#include <android/log.h>
#include <sys/system_properties.h>

void InitLogLevel();
void UpdateDebugLog();
int LogLevel();

#ifndef EB_ALOGV
#define EB_ALOGV(x, ...)                                                \
    __android_log_print(ANDROID_LOG_VERBOSE, LOG_TAG, "%s,line=%d, " x, \
                        __FUNCTION__, __LINE__, ##__VA_ARGS__)
#endif

#ifndef EB_ALOGD
#define EB_ALOGD(x, ...)                                              \
    __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, "%s,line=%d, " x, \
                        __FUNCTION__, __LINE__, ##__VA_ARGS__)
#endif

#ifndef EB_ALOGI
#define EB_ALOGI(x, ...)                                             \
    __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "%s,line=%d, " x, \
                        __FUNCTION__, __LINE__, ##__VA_ARGS__)
#endif

#ifndef EB_ALOGW
#define EB_ALOGW(x, ...)                                             \
    __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "%s,line=%d, " x, \
                        __FUNCTION__, __LINE__, ##__VA_ARGS__)
#endif

#ifndef EB_ALOGE
#define EB_ALOGE(x, ...)                                              \
    __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "%s,line=%d, " x, \
                        __FUNCTION__, __LINE__, ##__VA_ARGS__)
#endif

#ifndef EB_ALOGV_IF
#define EB_ALOGV_IF(x, ...)                    \
    do                                         \
    {                                          \
        if ((LogLevel() & EB_DBG_VERBOSE) > 0) \
        {                                      \
            EB_ALOGV(x, ##__VA_ARGS__);        \
        }                                      \
    } while (0);
#endif

#ifndef EB_ALOGD_IF
#define EB_ALOGD_IF(x, ...)                  \
    do                                       \
    {                                        \
        if ((LogLevel() & EB_DBG_DEBUG) > 0) \
        {                                    \
            EB_ALOGD(x, ##__VA_ARGS__);      \
        }                                    \
    } while (0);
#endif

#ifndef EB_ALOGI_IF
#define EB_ALOGI_IF(x, ...)                 \
    do                                      \
    {                                       \
        if ((LogLevel() & EB_DBG_INFO) > 0) \
        {                                   \
            EB_ALOGI(x, ##__VA_ARGS__);     \
        }                                   \
    } while (0);
#endif

#ifndef EB_ALOGW_IF
#define EB_ALOGW_IF(x, ...)                 \
    do                                      \
    {                                       \
        if ((LogLevel() & EB_DBG_WARN) > 0) \
        {                                   \
            EB_ALOGW(x, ##__VA_ARGS__);     \
        }                                   \
    } while (0);
#endif

#ifndef EB_ALOGE_IF
#define EB_ALOGE_IF(x, ...)                  \
    do                                       \
    {                                        \
        if ((LogLevel() & EB_DBG_ERROR) > 0) \
        {                                    \
            EB_ALOGE(x, ##__VA_ARGS__);      \
        }                                    \
    } while (0);
#endif

#else

#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>
#include <stdint.h>
#include <string.h>
void InitLogLevel();
void UpdateDebugLog();

int LogLevel();

static size_t getCurrentTime()
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

#define LOG_IF(level, _str, ...)                                        \
    do                                                                  \
    {                                                                   \
        if ((LogLevel() & level) > 0)                                   \
        {                                                               \
            fprintf(stdout, LOG_TAG " %s,line=%d, " _str, __FUNCTION__, \
                    __LINE__, ##__VA_ARGS__);                           \
            fprintf(stdout, "\n");                                      \
        }                                                               \
    } while (0)

#define LOG(level, _str, ...)                                                 \
    do                                                                        \
    {                                                                         \
        fprintf(stdout, LOG_TAG " %s,line=%d, " _str, __FUNCTION__, __LINE__, \
                ##__VA_ARGS__);                                               \
        fprintf(stdout, "\n");                                                \
    } while (0)

#define EB_ALOGV_IF(_str, ...) LOG_IF(EB_DBG_VERBOSE, _str, ##__VA_ARGS__)
#define EB_ALOGD_IF(_str, ...) LOG_IF(EB_DBG_DEBUG, _str, ##__VA_ARGS__)
#define EB_ALOGI_IF(_str, ...) LOG_IF(EB_DBG_INFO, _str, ##__VA_ARGS__)
#define EB_ALOGW_IF(_str, ...) LOG_IF(EB_DBG_WARN, _str, ##__VA_ARGS__)

#define EB_ALOGD(_str, ...)    LOG(ANDROID_LOG_DEBUG, _str, ##__VA_ARGS__)
#define EB_ALOGI(_str, ...)    LOG(ANDROID_LOG_INFO, _str, ##__VA_ARGS__)
#define EB_ALOGW(_str, ...)    LOG(ANDROID_LOG_WARN, _str, ##__VA_ARGS__)
#define EB_ALOGE(_str, ...)    LOG(ANDROID_LOG_ERROR, _str, ##__VA_ARGS__)

#endif

#endif