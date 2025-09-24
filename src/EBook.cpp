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

#define LOG_TAG "EBook"

#ifdef __ANDROID__
#define ATRACE_TAG ATRACE_TAG_GRAPHICS
#include <sys/system_properties.h>
#endif

#include <inttypes.h>

#include "utils/autolock.h"
#include "EBook.h"
#include "EBookType.h"
#include "EBookBackend/EBookBackend.h"
#include "utils/Log.h"
#include "EBookVersion.h"

#include "buffer/drm_fourcc.h"
#include "buffer/drm_utils.h"

#define ENHANCEMENT_RATE_MAX 10
#define ENHANCEMENT_RATE_MIN 0
#define CONTRAST_OFFSET_MAX  90
#define CONTRAST_OFFSET_MIN  10

EBook::EBook()
    : mMagic_(EBOOK_MAGIC),
      mVersion_({EBOOK_VERSION_MAJOR, EBOOK_VERSION_MINOR, EBOOK_VERSION_REVISION}),
      bInitState_(EBookError::BadInit),
      mCtx_(std::make_shared<EBookContext>()),
      mEBookBackend_(std::make_shared<EBookBackend>()),
      mValid_(false)
{
    // 初始化版本号
    int ret = sscanf(EBOOK_VERSION, "EBook-%d.%d.%d", &mVersion_.iMajor_,
                     &mVersion_.iMinor_, &mVersion_.iPatchLevel_);
    if (ret != 3)
    {
        EB_ALOGE("libebook.so EBOOK_VERSION=%s is invalid, CreatEBookCtx fail!",
                 EBOOK_VERSION);
        return;
    }

    mCtx_ = std::shared_ptr<EBookContext>(new EBookContext());
    if (mCtx_ == NULL)
    {
        EB_ALOGE("New EBookContext fail! Version=%s", EBOOK_VERSION);
        return;
    }

    // 获取调试日志节点
    InitLogLevel();
    // 初始化上下文参数
    mCtx_->mMagic_    = mMagic_;
    mCtx_->mVersion_  = mVersion_;
    mCtx_->mLogLevel_ = LogLevel();
    mValid_           = true;
}

EBook::~EBook()
{
    mEBookBackend_ = NULL;
    pthread_mutex_destroy(&mLock_);
}

EBookError EBook::Init(const char *version_str)
{
    // 已初始化完成，避免重复初始化
    if (bInitState_ == EBookError::None)
    {
        EB_ALOGD_IF("EBook is ready.");
        return bInitState_;
    }

    // 检查版本号
    EBookError err = CheckVersion(version_str);
    if (err != EBookError::None)
    {
        EB_ALOGE("CheckVersion: fail, please check head version.");
        bInitState_ = err;
        return bInitState_;
    }

    // 初始化ebook backend
    err = mEBookBackend_->Init();
    if (err)
    {
        EB_ALOGD_IF("EBookBackend: Failed to initialize EBook bInitState_=%d\n",
                    bInitState_);
        bInitState_ = err;
        return bInitState_;
    }

    int ret = pthread_mutex_init(&mLock_, NULL);
    if (ret)
    {
        EB_ALOGE("Failed to initialize drm EBook lock %d\n", ret);
        bInitState_ = EBookError::BadInit;
        return EBookError::BadInit;
    }

    bInitState_ = EBookError::None;

#ifdef __ANDROID__
    __system_property_set(EBOOK_VERSION_NAME,
                          EBOOK_VERSION EBOOK_VERSION_SUFFIX);
    EB_ALOGI("EBook init suceess, %s", EBOOK_VERSION);
#endif

    return EBookError::None;
}

EBookError EBook::CheckVersion(const char *version_str)
{
    // 1. 检查调用者传入版本号
    if (version_str == NULL)
    {
        EB_ALOGE("Version_str is NULL, CreatEBookCtx fail!");
        return EBookError::BadParameter;
    }

    // 2. 解析外部传入版本号
    int intput_major      = 0;
    int input_minor       = 0;
    int input_patch_level = 0;
    int ret = sscanf(version_str, "EBook-%d.%d.%d", &intput_major, &input_minor,
                     &input_patch_level);
    if (ret != 3)
    {
        EB_ALOGE("CheckVersion: LibVesion=%s , CallerVersion=%s unable to "
                 "match version, EBookInit fail! ",
                 EBOOK_VERSION, version_str);
        return EBookError::BadVersion;
    }

    // 3. 库的主版本更新存在不兼容API，若目标主版本不等于库主版本号，则认为版本不匹配，失败
    if (intput_major != mVersion_.iMajor_)
    {
        EB_ALOGE(
            "CheckVersion: LibVesion=%s, CallerVersion=%s, caller major does not "
            "match the library version (%d != %d). Please updated version into %s",
            EBOOK_VERSION, version_str, intput_major, mVersion_.iMajor_, EBOOK_VERSION);
        return EBookError::BadVersion;
    }
    // 4. 库的次版本更新向下兼容，若目标次版本高于库次版本号，则认为版本不匹配，失败
    if (input_minor > mVersion_.iMinor_)
    {
        EB_ALOGE(
            "CheckVersion: LibVesion=%s, CallerVersion=%s, caller minor is too "
            "new to EBookInit fail (%d > %d). Please updated version into %s",
            EBOOK_VERSION, version_str, input_minor, mVersion_.iMinor_, EBOOK_VERSION);
        return EBookError::BadVersion;
    }

    // 5. 打印版本号
    EB_ALOGI("CheckVersion Success! LibVesion=%s, CallerVersion=%s",
             EBOOK_VERSION, version_str);
    return EBookError::None;
}

EBookError EBook::GetEBookInfo(int *width, int *height, int *width_mm,
                               int *height_mm)
{
    AutoLock lock(&mLock_, __func__);
    if (lock.Lock()) return EBookError::BadOperate;

    if (bInitState_ != EBookError::None)
    {
        EB_ALOGD_IF("EBook is not ready.");
        return EBookError::None;
    }

    if (mEBookBackend_->GetEBookInfo(width, height, width_mm, height_mm))
    {
        return EBookError::BadOperate;
    }

    return EBookError::None;
}

EBookError EBook::SetEBookPowerMode(int power_mode)
{
    EB_ALOGD_IF("EBook SetEBookPowerMode.");

    AutoLock lock(&mLock_, __func__);
    if (lock.Lock()) return EBookError::BadOperate;

    if (bInitState_ != EBookError::None)
    {
        EB_ALOGD_IF("EBook is not ready.");
        return EBookError::None;
    }

    if (mEBookBackend_->SetEBookPowerMode(power_mode))
    {
        return EBookError::BadOperate;
    }

    return EBookError::None;
}

// Commit
EBookError EBook::Commit(const EBookImageInfo *next_frame,  int *out_fence)
{
    EB_ALOGD_IF("EBook Commit.");

    AutoLock lock(&mLock_, __func__);
    if (lock.Lock()) return EBookError::BadOperate;

    if (bInitState_ != EBookError::None)
    {
        EB_ALOGD_IF("EBook is not ready.");
        return EBookError::None;
    }

    // 更新日志打印等级
    UpdateDebugLog();

    mCtx_->mFrame_.mNext_ = *next_frame;
    mCtx_->mRefreshInfo_ = next_frame->mRefreshInfo_;

    if (mEBookBackend_->Commit(mCtx_, out_fence))
    {
        return EBookError::BadOperate;
    }

    return EBookError::None;
}
