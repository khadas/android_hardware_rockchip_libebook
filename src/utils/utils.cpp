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

#include "rga.h"
#include "utils/utils.h"

static int get_compatible_format(int format)
{
#if LINUX
    if (format == 0) return format;

    if ((format >> 8) != 0)
    {
        return format;
    }
    else
    {
        return format << 8;
    }
#endif
    return format;
}

int fourcc_cvt_to_rga_format(int fourcc)
{
    return lookup_rga_format_by_fourcc(fourcc);
}

int rga_format_cvt_to_fourcc(int rga_format)
{
    return lookup_fourcc_by_rga_format(rga_format);
}

// RGA 硬件内部支持对 YUV422/YUV420 afbc 所有变种格式解码
// 但是 librga与驱动端没有实现对应的支持通路
// 目前需要上层软件去实现 workaround,将所有变种格式转换成
// 驱动支持格式进行处理
int rga_afbc_yuv_format_cvt(int rga_format)
{
    switch (rga_format)
    {
        case RK_FORMAT_YUYV_422:
        case RK_FORMAT_YVYU_422:
        case RK_FORMAT_UYVY_422:
        case RK_FORMAT_VYUY_422:
        case RK_FORMAT_YCbCr_422_P:
        case RK_FORMAT_YCrCb_422_P: return RK_FORMAT_YCbCr_422_SP;
        case RK_FORMAT_YCbCr_420_P:
        case RK_FORMAT_YCrCb_420_P: return RK_FORMAT_YCbCr_420_SP;
        default: return rga_format;
    }
    return rga_format;
}
