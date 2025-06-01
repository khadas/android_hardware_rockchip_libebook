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
#pragma once

#include "EBookImage.h"
#include "buffer/EBookBufferQueue.h"
#include "EBookContext.h"
#include "EBookBackendType.h"
#include "EBookCvtCommit.h"

class EBookBackend
{
public:
    EBookBackend();
    ~EBookBackend();
    EBookError Init();
    EBookError GetEBookInfo(int *width, int *height, int *width_mm,
                            int *height_mm);
    EBookError SetEBookPowerMode(int power_mode);
    int Commit(const std::shared_ptr<EBookContext> ctx, int *out_fence);

private:
    int BindToCpu();

    bool mInit_;
    EBookCvtCommit mEBookCvtCommit_;
};


int inline property_get(const char *name, char *value, const char *default_value)
{
#ifdef __ANDROID__
    if (__system_property_get(name, value) < 1) {
        if (default_value) strcpy(value, default_value);
    }
#else
    strcpy(value, default_value);
#endif
    return 0;
}

int inline property_set(const char *name, char *value)
{
#ifdef __ANDROID__
    __system_property_set(name, value);
#endif
    return 0;
}
