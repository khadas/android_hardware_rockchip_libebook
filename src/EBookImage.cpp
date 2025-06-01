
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

#include "EBookImage.h"

// EBookRect
int EBookRect::Width() const { return iRight_ - iLeft_; };
int EBookRect::Height() const { return iBottom_ - iTop_; };

EBookRect::EBookRect(const EBookRect& rhs)
{
    iLeft_   = rhs.iLeft_;
    iTop_    = rhs.iTop_;
    iRight_  = rhs.iRight_;
    iBottom_ = rhs.iBottom_;
};

EBookRect& EBookRect::operator=(const EBookRect& rhs)
{
    iLeft_   = rhs.iLeft_;
    iTop_    = rhs.iTop_;
    iRight_  = rhs.iRight_;
    iBottom_ = rhs.iBottom_;
    return *this;
};

bool EBookRect::operator!=(const EBookRect& rhs)
{
    if (iLeft_ != rhs.iLeft_ || iTop_ != rhs.iTop_ || iRight_ != rhs.iRight_ ||
        iBottom_ != rhs.iBottom_)
    {
        return true;
    }
    return false;
};

bool EBookRect::isValid() const { return Width() > 0 && Height() > 0; };

// EBookBufferInfo
EBookBufferInfo::EBookBufferInfo(const EBookBufferInfo& rhs)
{
    iFd_           = rhs.iFd_;
    iWidth_        = rhs.iWidth_;
    iHeight_       = rhs.iHeight_;
    iFormat_       = rhs.iFormat_;
    iStride_       = rhs.iStride_;
    iHeightStride_ = rhs.iHeightStride_;
    iSize_         = rhs.iSize_;
    uBufferId_     = rhs.uBufferId_;
    uColorSpace_   = rhs.uColorSpace_;
    uMask_         = rhs.uMask_;
    memcpy(iReserved_, rhs.iReserved_, sizeof(iReserved_));
};

EBookBufferInfo& EBookBufferInfo::operator=(const EBookBufferInfo& rhs)
{
    iFd_           = rhs.iFd_;
    iWidth_        = rhs.iWidth_;
    iHeight_       = rhs.iHeight_;
    iFormat_       = rhs.iFormat_;
    iStride_       = rhs.iStride_;
    iHeightStride_ = rhs.iHeightStride_;
    iSize_         = rhs.iSize_;
    uBufferId_     = rhs.uBufferId_;
    uColorSpace_   = rhs.uColorSpace_;
    uMask_         = rhs.uMask_;
    memcpy(iReserved_, rhs.iReserved_, sizeof(iReserved_));
    return *this;
};

bool EBookBufferInfo::isValid() const
{
    return iFd_ > 0 && iWidth_ > 0 && iHeight_ > 0 && iStride_ > 0 &&
           iSize_ > 0 && iFormat_ > 0 && iHeightStride_ > 0;
}

// EBookImageInfo
EBookImageInfo::EBookImageInfo(const EBookImageInfo& rhs)
{
    mBufferInfo_   = rhs.mBufferInfo_;
    mCrop_         = rhs.mCrop_;
    mAcquireFence_ = rhs.mAcquireFence_.Dup();
};

EBookImageInfo& EBookImageInfo::operator=(const EBookImageInfo& rhs)
{
    mBufferInfo_   = rhs.mBufferInfo_;
    mCrop_         = rhs.mCrop_;
    mAcquireFence_ = rhs.mAcquireFence_.Dup();
    return *this;
};