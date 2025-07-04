//
/////////////////////////////////////////////////////////////////////////
// Copyright(c) 2024 by Rockchip Corp. All right reserved.
//
// This file is Rock-chip's property. It contains Rock-chip's trade secret,
// proprietary and confidential information.
// The information and code contained in this file is only for authorized
// Rock-chip employees to design, create, modify, or review.
// DO NOT DISTRIBUTE, DO NOT DUPLICATE OR TRANSMIT IN ANY FORM WITHOUT
// PROPER AUTHORIZATION.
// If you are not an intended recipient of this file, you must not copy,
// distribute, modify, or take any action in reliance on it.
// If you have received this file in error, please immediately notify
// Rock-chip and permanently delete the original and any copy of any file
// and any printout thereof.
//
//////////////////////////////////////////////////////////////////////////
//
// Last update on 2025-07-04 for SDK version v0.13.0

#ifndef _RKCFA_API_H_
#define _RKCFA_API_H_

#include <stdint.h>
#ifdef __linux__
#include <cstddef>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define RKCFA_API_VERSION_HEX   0x000D00FF  //0xjjnnvvtt: jj-major, nn-minor, vv-revision, tt-patch(FF means a release version)
#define RKCFA_API_VERSION_STR   "0.13.0"

/* forward declaration */
typedef void *rkcfa_context;

/* the CFA target platforms, for different screen & size */
typedef enum _rkcfa_platform    /* DEPRECATED since v0.13.0! use '_rkcfa_pattern' instead! */
{
    /* grayscale screen */
    RKCFA_PLAT_COMMON   = 0,    /* RKCFA_PATTERN_GRAY */
    RKCFA_PLAT_ED060KH6 = 0,    /* RKCFA_PATTERN_GRAY */
    /* color screens */
    RKCFA_PLAT_EC060KC1 = 1,    /* RKCFA_PATTERN_3X3_RGBGBRBRG */
    RKCFA_PLAT_EC060KH3 = 2,    /* TBD, 2x6 rgb pattern */
    RKCFA_PLAT_EC060KH4 = 3,    /* TBD, 2x6 rgb pattern */
    RKCFA_PLAT_EC070KC1 = 4,    /* RKCFA_PATTERN_3X3_GBRBRGRGB */
    RKCFA_PLAT_EC078KH3 = 5,    /* RKCFA_PATTERN_2x6_GBBRRGRRGGBB */
    RKCFA_PLAT_EC078KH6 = 6,    /* RKCFA_PATTERN_3X3_GBRBRGRGB */
    RKCFA_PLAT_EC103KH3 = 7,    /* RKCFA_PATTERN_3x3_RBGGRBBGR */
    RKCFA_PLAT_RESERVED = 8,    /* reserved */
    RKCFA_PLAT_OPM103E5 = 9,    /* RKCFA_PATTERN_2x2_BWGR */
    RKCFA_PLAT_OPM133C1 = 10,   /* RKCFA_PATTERN_2x2_BWGR */
    RKCFA_PLAT_MAX              /* DO NOT USE THIS ITEM! */
} rkcfa_platform; /* DEPRECATED since v0.13.0! */

/* the CFA target platforms, for different screen & size */
typedef enum _rkcfa_pattern
{
    /* grayscale screen */
    RKCFA_PATTERN_GRAY  = 0x0000,           /* grayscale */
    /* color screens */
    RKCFA_PATTERN_3X3_RGBGBRBRG = 0x1000,   /* 3x3 CFA pattern: RGB; GBR; BRG */
    RKCFA_PATTERN_3X3_GBRBRGRGB,            /* 3x3 CFA pattern: GBR; BRG; RGB */
    RKCFA_PATTERN_3x3_RBGGRBBGR,            /* 3x3 CFA pattern: RBG; GRB; BGR */

    RKCFA_PATTERN_2x2_BWGR = 0x2000,        /* 2x2 CFA pattern: BW; GR */
    RKCFA_PATTERN_2x2_RGWB,                 /* 2x2 CFA pattern: RG; WB */

    RKCFA_PATTERN_2x6_GBBRRGRRGGBB = 0x3000,/* 2x6 CFA pattern: GBBRRG; RRGGBB */
    RKCFA_PATTERN_UNKNOWN = 0xFFFFFFFF,     /* unknown pattern */
} rkcfa_pattern;

/* the CFA types */
typedef enum _rkcfa_type
{
    RKCFA_TYPE_DEFAULT  = 0x00, /* default */
    RKCFA_TYPE_REGAL    = 0x01, /* regal mode */
    RKCFA_TYPE_A2       = 0x02, /* video halftoning */
    RKCFA_TYPE_DU       = 0x04, /* reserved, unsupported */
} rkcfa_type;

/* the input image format */
typedef enum _rkcfa_img_fmt {
    RKCFA_FMT_RGBA8888 = 0,     /* [31:0] A:B:G:R 8:8:8:8 */
    RKCFA_FMT_BGRA8888 = 1,     /* [31:0] A:R:G:B 8:8:8:8 */ /* reserved */
    RKCFA_FMT_ARGB8888 = 2,     /* [31:0] B:G:R:A 8:8:8:8 */ /* reserved */
    RKCFA_FMT_ABGR8888 = 3,     /* [31:0] R:G:B:A 8:8:8:8 */ /* reserved */
    RKCFA_FMT_RGB888   = 4,     /* [23:0] B:G:R 8:8:8 */
    RKCFA_FMT_BGR888   = 5,     /* [23:0] R:G:B 8:8:8 */ /* reserved */
    RKCFA_FMT_RGB565   = 6,     /* [15:0] R:G:B 5:6:5 (MSB order) */ /* reserved */
    RKCFA_FMT_BGR565   = 7,     /* [15:0] B:G:R 5:6:5 (MSB order) */ /* reserved */
    // RESERVED_TYPE_8 = 8,     /* reserved */
    // RESERVED_TYPE_9 = 9,     /* reserved */
    RKCFA_FMT_GRAY     = 10,    /* 8bit grayscale */
    RKCFA_FMT_Y8       = 11,    /* 4bit-data(MSB) + 4bit-zero-padding(LSB) for each pixel */
    RKCFA_FMT_Y4       = 12,    /* (TODO) 8bit-data-packed for each 2 pixels */
    RKCFA_FMT_Y1       = 13,    /* (TODO) 8bit-data-packed for each 8 pixels */
    RKCFA_FMT_MAX,              /* DO NOT USE THIS ITEM! */
    RKCFA_FMT_PATTERN  = RKCFA_FMT_Y8,  /* DEPRECATED since v0.13.0! use 'RKCFA_FMT_Y8' instead! */
} rkcfa_img_fmt;

/* the ROI info */
typedef struct _rkcfa_roi
{
    uint32_t    bEnableRoi;     /* is enbale the ROI feature */
    uint32_t    bComplement;    /* is a complement to the ROI */ /* reserved */

    uint32_t    x;     /* the ROI left-top coordinate of x, unit: pixel */
    uint32_t    y;     /* the ROI left-top coordinate of y, unit: pixel */
    uint32_t    w;     /* the ROI size of width , unit: pixel */
    uint32_t    h;     /* the ROI size of height, unit: pixel */
} rkcfa_roi;

/* execution parameters */
typedef struct _rkcfa_proc_params
{
    // buffer info
    uint32_t        nFrameIdx;          // the current input/output/c2p buffer frame index
    uint32_t        nImgWid;            // unit: pixel
    uint32_t        nImgHgt;            // unit: pixel
    uint32_t        nSrcWidStride;      // unit: byte
    uint32_t        nSrcHgtStride;      // unit: pixel
    uint32_t        nDstWidStride;      // unit: byte
    uint32_t        nDstHgtStride;      // unit: pixel
    uint8_t        *pSrcBuffer;         // the virtual address of the input  buffer
    uint8_t        *pDstBuffer;         // the virtual address of the output buffer
    int32_t         nSrcBufFd;          // the file descriptor for hardware input buffer
    int32_t         nDstBufFd;          // the file descriptor for hardware output buffer
    int32_t         nSrcBufFdIdx;       // the buffer index (unique identifier) for hardware input buffer
    int32_t         nDstBufFdIdx;       // the buffer index (unique identifier) for hardware output buffer

    // type & flags
    rkcfa_platform  ePlatform;          // DEPRECATED since v0.13.0! use 'eCfaPattern' instead!
    rkcfa_type      eAlgoType;          // CFA algorithm type
    rkcfa_img_fmt   eImgFormat;         // input image format
    uint32_t        bDither;            // with dither ON or OFF, only valid when rkcfa_type is DEFAULT or REGAL
    uint32_t        nColorDepth;        // DEPRECATED since v0.10.0! use 'nStretchBlack' & 'nStretchWhite' instead!
    uint32_t        nContrastGain;      // contrast gain,   range: [0, 128], default: 64
    uint32_t        nSaturationGain;    // saturation gain, range: [0, 128], default: 64
    uint32_t        nLuminanceGain;     // luminance gain,  range: [0, 128], default: 64

    // previous output buffer to read (8bit single channel, only 4/5bit valid, used in frame-drop mechanism)
    uint8_t        *pPrevBuffer;        // virtual address
    int32_t         nPrevBufFd;         // file descriptor
    int32_t         nPrevBufFdIdx;      // buffer index (unique identifier)
    uint32_t        nPrevWidStride;     // unit: byte
    uint32_t        nPrevHgtStride;     // unit: pixel
    uint32_t        nPrevFrameIdx;      // the previous output/c2p buffer frame index

    // ROI info
    rkcfa_roi       sRoiInfo;           // the ROI info

    // other configs
    uint32_t        bForceRunWithCpu;   // flag to force run with CPU (please enbale this flag when the ROI area is small)
    uint32_t        bDeFalseColor4Gray; // remove falsecolor effect when showing gray image on color screen
    uint32_t        nA2CompLevel;       // compensation level for A2 type, range: [0, 64], default: 16
    uint32_t        nA2AlgoType;        // range: {[0,2], [10,12] [20,24]} default: 1
    uint32_t        nSharpenGain;       // sharpen gain, range: [0, 128], default: 32

    /* new in v0.9.0 */
    // previous c2p pattern buffer to read (8bit single channel, used in frame-drop mechanism)
    uint8_t        *pPrevC2pBuffer;     // virtual address
    int32_t         nPrevC2pBufFd;      // file descriptor
    int32_t         nPrevC2pBufFdIdx;   // buffer index (unique identifier)
    uint32_t        nPrevC2pWidStride;  // unit: byte
    uint32_t        nPrevC2pHgtStride;  // unit: pixel

    // current c2p pattern buffer to write (8bit single channel, used in frame-drop mechanism)
    uint8_t        *pCurrC2pBuffer;     // virtual address
    int32_t         nCurrC2pBufFd;      // file descriptor
    int32_t         nCurrC2pBufFdIdx;   // buffer index (unique identifier)
    uint32_t        nCurrC2pWidStride;  // unit: byte
    uint32_t        nCurrC2pHgtStride;  // unit: pixel

    /* new in v0.10.0 */
    uint32_t        bA2Modulate;        // switch modulate ON or OFF for A2 type, range: [0, 7], default: 1
    uint32_t        nStretchBlack;      // stretch black level, range: [0, 127], default: 0
    uint32_t        nStretchWhite;      // stretch white level, range: [128, 255], default: 255

    /* new in v0.11.0 */
    uint32_t        nRegalType;         // regal type, range: [0,1], default: 5

    /* new in v0.12.0 */
    uint32_t        eDisplayMode;       // display update mode, range: [0, 23], default: 7
    uint32_t        bContrastEqual;     // switch contrast equalization ON or OFF, default: 0. (ONLY for `RKCFA_PLAT_COMMON`)

    /* new in v0.13.0 */
    rkcfa_pattern   eCfaPattern;        // pattern tye of the color filter array
    rkcfa_img_fmt   eOutFormat;         // output image format, default: RKCFA_FMT_Y8

    uint32_t        aReserved[8];       // reserved data, for future use
} rkcfa_proc_params;

/**
 * @function: rkcfa_init()
 * @descrptn: rkcfa_context initialization, create a rkcfa_context instance.
 * @params:
 *      rkcfa_context *pCtxPtr - a pointer of the pq handle of context
 *      flag - not used yet, reserved for future use
 * @return: error code, 0 indicates everything is ok.
 */
int rkcfa_init(rkcfa_context *pCtxPtr, int flag = 0);

/**
 * @function: rkcfa_proc()
 * @descrptn: call a rkcfa_context instance to execute RKCFA
 * @params:
 *      rkcfa_context ctx - the pq handle of context
 *      rkcfa_proc_params *pProcParam - a pointer of the API execution parameters
 * @return: error code, 0 indicates everything is ok.
 */
int rkcfa_proc(rkcfa_context ctx, rkcfa_proc_params *pProcParam);

/**
 * @function: rkcfa_deinit()
 * @descrptn: release rkcfa_context resource created by rkcfa_init().
 * @params:
 *      rkcfa_context ctx - the pq handle of context
 * @return: error code, 0 indicates everything is ok.
 */
int rkcfa_deinit(rkcfa_context ctx);

/**
 * @function: rkcfa_get_version()
 * @descrptn: get the SDK verison string, call this function any time.
 * @params:
 *      int strLength - the string length, better >= 32
 *      char *pVersionStr - the version string, should not be a NULL pointer!
 * @return: error code, 0 indicates everything is ok.
 */
int rkcfa_get_version(int strLength, char *pVersionStr);

/**
 * @function: rkcfa_reset_params()
 * @descrptn: reset the API execution parameters to default values.
 * @params:
 *      rkcfa_proc_params *pProcParam - a pointer of the API execution parameters
 * @return: error code, 0 indicates everything is ok.
 * @details: default parameter values will be set as blow:
 *  - set 'nColorDepth/nContrastGain/nSaturationGain/nLuminanceGain/nSharpenGain' to '64/64/64/64/32'.
 *  - set 'nStretchBlack/nStretchWhite' to '0/255'.
 *  - set 'bDither/nRegalType' to '1/5'.
 *  - set 'nA2AlgoType/nA2CompLevel/bA2Modulate' to '1/16/1'.
 *  - set 'bForceRunWithCpu/bDeFalseColor4Gray' to '0/0'.
 *  - set 'eDisplayMode/bContrastEqual/eOutFormat' to '7/0/11'.
 */
int rkcfa_reset_params(rkcfa_proc_params *pProcParam);

#ifdef __cplusplus
}
#endif


#endif  //__RKCFA_API_H_
