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
#include <inttypes.h>
#include "EBookApi.h"
#include "EBook.h"

EBookApi::EBookApi() : mEBook_(std::make_shared<EBook>()) {}

EBookApi::~EBookApi() { mEBook_ = NULL; }

EBookError EBookApi::Init(const char *version_str)
{
    return mEBook_->Init(version_str);
}

EBookError EBookApi::GetEBookInfo(int *width, int *height, int *width_mm,
                                  int *height_mm)
{
    return mEBook_->GetEBookInfo(width, height, width_mm, height_mm);
}

EBookError EBookApi::SetEBookPowerMode(int power_mode)
{
    return mEBook_->SetEBookPowerMode(power_mode);
}

// Commit
EBookError EBookApi::Commit(const EBookImageInfo *next_frame, int *out_fence)
{
    return mEBook_->Commit(next_frame, out_fence);
}
