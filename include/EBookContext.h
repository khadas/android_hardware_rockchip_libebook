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

class EBookFrame
{
public:
    EBookMode mMode_;
    EBookImageInfo mNext_; /* 源图像数据，用户配置 */
};

class EBookParameter
{
public:
    EBookParameter() = default;
    EBookParameter(const EBookParameter& rhs);
    EBookParameter& operator=(const EBookParameter& rhs);
};

class EBookContext
{
public:
    int mMagic_; /* 魔数，用于头文件校验 */
    EBookVersion mVersion_;
    bool mValid_;
    EBookFrame mFrame_;
    EBookMode mRefreshMode_;
    bool bOnceFullRefresh_;
    EBookParameter mParam_;
    int mLogLevel_;    /* 调试日志登记 */
    int reverserd[20]; /* 预留标志位 */
};