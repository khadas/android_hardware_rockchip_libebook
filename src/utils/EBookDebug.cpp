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

#include "EBookType.h"
#include "utils/Log.h"

// #include <cutils/properties.h>
#include <stdlib.h>

long GetCurrentTimeUs()
{
    if (LogLevel() == 0) return 0;

    struct timeval tp;
    gettimeofday(&tp, NULL);
    return static_cast<long>(tp.tv_sec) * 1000000 + tp.tv_usec;
}