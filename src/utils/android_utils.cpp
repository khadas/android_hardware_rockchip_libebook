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

#include <unordered_map>

#include "rga.h"

#include <stdint.h>
#ifdef ANDROID

typedef enum
{
    HAL_PIXEL_FORMAT_RGBA_8888              = 1,
    HAL_PIXEL_FORMAT_RGBX_8888              = 2,
    HAL_PIXEL_FORMAT_RGB_888                = 3,
    HAL_PIXEL_FORMAT_RGB_565                = 4,
    HAL_PIXEL_FORMAT_BGRA_8888              = 5,
    HAL_PIXEL_FORMAT_YCBCR_422_SP           = 16,
    HAL_PIXEL_FORMAT_YCRCB_420_SP           = 17,
    HAL_PIXEL_FORMAT_YCBCR_422_I            = 20,
    HAL_PIXEL_FORMAT_RGBA_FP16              = 22,
    HAL_PIXEL_FORMAT_RAW16                  = 32,
    HAL_PIXEL_FORMAT_BLOB                   = 33,
    HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED = 34,
    HAL_PIXEL_FORMAT_YCBCR_420_888          = 35,
    HAL_PIXEL_FORMAT_RAW_OPAQUE             = 36,
    HAL_PIXEL_FORMAT_RAW10                  = 37,
    HAL_PIXEL_FORMAT_RAW12                  = 38,
    HAL_PIXEL_FORMAT_RGBA_1010102           = 43,
    HAL_PIXEL_FORMAT_Y8                     = 538982489,
    HAL_PIXEL_FORMAT_Y16                    = 540422489,
    HAL_PIXEL_FORMAT_YV12                   = 842094169,
} android_pixel_format_t;

typedef enum
{

    /*
     * sRGB color pixel formats:
     *
     * The red, green and blue components are stored in sRGB space, and
     * converted to linear space when read, using the standard sRGB to linear
     * equation:
     *
     * Clinear = Csrgb / 12.92                  for Csrgb <= 0.04045
     *         = (Csrgb + 0.055 / 1.055)^2.4    for Csrgb >  0.04045
     *
     * When written the inverse transformation is performed:
     *
     * Csrgb = 12.92 * Clinear                  for Clinear <= 0.0031308
     *       = 1.055 * Clinear^(1/2.4) - 0.055  for Clinear >  0.0031308
     *
     *
     *  The alpha component, if present, is always stored in linear space and
     *  is left unmodified when read or written.
     *
     */

    /*
    这里定义 rk_private_hal_formats.
    它们的具体 value "不能" 和框架定义的 hal_formats 的 value 重叠.

    框架定义的 hal_formats 被定义在 system/core/libsystem/include/system/
    下的如下文件中: graphics-base-v1.0.h graphics-base-v1.1.h
    graphics-base-v1.2.h
    graphics-sw.h
    */

    HAL_PIXEL_FORMAT_sRGB_A_8888 = 0xC, // 12
    HAL_PIXEL_FORMAT_sRGB_X_8888 = 0xD, // 13

    HAL_PIXEL_FORMAT_YCrCb_NV12  = 0x15, // YUY2, 21
    HAL_PIXEL_FORMAT_YCrCb_NV12_VIDEO =
        0x16, // 22, 和 HAL_PIXEL_FORMAT_RGBA_FP16 的 value 重叠,
              // 但目前 HAL_PIXEL_FORMAT_YCrCb_NV12_VIDEO 已经不被实际使用.
    HAL_PIXEL_FORMAT_YCrCb_NV12_10   = 0x17, // YUY2_1obit, 23
    HAL_PIXEL_FORMAT_YCbCr_422_SP_10 = 0x18, // 24
    HAL_PIXEL_FORMAT_YCrCb_420_SP_10 = 0x19, // 25

    HAL_PIXEL_FORMAT_YUV420_8BIT_I   = 0x1A, // 420I 8bit, 26
    HAL_PIXEL_FORMAT_YUV420_10BIT_I  = 0x1B, // 420I 10bit, 27
    HAL_PIXEL_FORMAT_Y210            = 0x1C, // 422I 10bit, 28
    HAL_PIXEL_FORMAT_BGR_888         = 29,
    HAL_PIXEL_FORMAT_NV30            = 30,

    HAL_PIXEL_FORMAT_BPP_1           = 0x30, // 48
    HAL_PIXEL_FORMAT_BPP_2           = 0x31, // 49
    HAL_PIXEL_FORMAT_BPP_4           = 0x32, // 50
    HAL_PIXEL_FORMAT_BPP_8           = 0x33, // 51
} rk_pixel_format_t;

#define HAL_PIXEL_FORMAT_YCbCr_420_888 HAL_PIXEL_FORMAT_YCBCR_420_888
#define HAL_PIXEL_FORMAT_YCbCr_422_SP  HAL_PIXEL_FORMAT_YCBCR_422_SP
#define HAL_PIXEL_FORMAT_YCrCb_420_SP  HAL_PIXEL_FORMAT_YCRCB_420_SP
#define HAL_PIXEL_FORMAT_YCbCr_422_I   HAL_PIXEL_FORMAT_YCBCR_422_I

const static std::unordered_map<uint32_t, uint32_t> android_hal_table = {
  // { , RK_FORMAT_ABGR_8888 },
  // { , RK_FORMAT_ARGB_8888 },
    {    HAL_PIXEL_FORMAT_BGRA_8888,        RK_FORMAT_BGRA_8888},
    {    HAL_PIXEL_FORMAT_RGBA_8888,        RK_FORMAT_RGBA_8888},
 // { , RK_FORMAT_XBGR_8888 },
  // { , RK_FORMAT_XRGB_8888 },
  // { , RK_FORMAT_BGRX_8888 },
    {    HAL_PIXEL_FORMAT_RGBX_8888,        RK_FORMAT_RGBX_8888},

 // { , RK_FORMAT_ABGR_5551 },
  // { , RK_FORMAT_ARGB_5551 },
  // { , RK_FORMAT_BGRA_5551 },
  // { , RK_FORMAT_RGBA_5551 },
  // { , RK_FORMAT_ABGR_4444 },
  // { , RK_FORMAT_ARGB_4444 },
  // { , RK_FORMAT_BGRA_4444 },
  // { , RK_FORMAT_RGBA_4444 },

  // { , RK_FORMAT_BGR_888 },
    {      HAL_PIXEL_FORMAT_RGB_888,          RK_FORMAT_RGB_888},
 // { , RK_FORMAT_BGR_565 },
    {      HAL_PIXEL_FORMAT_RGB_565,          RK_FORMAT_RGB_565},

 // { , RK_FORMAT_YCbCr_422_SP },
  // { , RK_FORMAT_YCrCb_422_SP },
  // { , RK_FORMAT_YCbCr_422_P },
  // { , RK_FORMAT_YCrCb_422_P },
  // { , RK_FORMAT_YCbCr_422_SP_10B },
  // { , RK_FORMAT_YCrCb_422_SP_10B },
    {   HAL_PIXEL_FORMAT_YCrCb_NV12,     RK_FORMAT_YCbCr_420_SP},
    { HAL_PIXEL_FORMAT_YCrCb_420_SP,     RK_FORMAT_YCrCb_420_SP},
 // { , RK_FORMAT_YCbCr_420_P },
  // { , RK_FORMAT_YCrCb_420_P },
    {HAL_PIXEL_FORMAT_YCrCb_NV12_10, RK_FORMAT_YCbCr_420_SP_10B},
 // { , RK_FORMAT_YCrCb_420_SP_10B },

  // { , RK_FORMAT_YUYV_422 },
  // { , RK_FORMAT_YVYU_422 },
  // { , RK_FORMAT_UYVY_422 },
  // { , RK_FORMAT_VYUY_422 },
  // { , RK_FORMAT_YUYV_420 },
  // { , RK_FORMAT_YVYU_420 },
  // { , RK_FORMAT_UYVY_420 },
  // { , RK_FORMAT_VYUY_420 },

  // { , RK_FORMAT_Y4 },
  // { , RK_FORMAT_YCbCr_400 },

  // { , RK_FORMAT_BPP1 },
  // { , RK_FORMAT_BPP2 },
  // { , RK_FORMAT_BPP4 },
  // { , RK_FORMAT_BPP8 },
  // { , RK_FORMAT_RGBA2BPP },
  // { , RK_FORMAT_UNKNOWN },
};
#else
const static std::unordered_map<uint32_t, uint32_t> android_hal_table;
#endif

uint32_t get_format_from_android_hal(uint32_t android_hal_format)
{
    auto entry = android_hal_table.find(android_hal_format);
    if (entry == android_hal_table.end()) return RK_FORMAT_UNKNOWN;

    return entry->second;
}
