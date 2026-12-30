// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
#ifndef __CONFIG_H__
#define __CONFIG_H__
#ifdef __cplusplus
extern "C" {
#endif
#include "version_generated.h"//发布版本由 app/v* tag 派生, 构建前自动生成
// ===========================================================================
#if defined(FW_RELEASE_APP_VER)
#define SW_VERSION                      FW_RELEASE_APP_VER
#else
#define SW_VERSION                      "dev"
#endif
// ===========================================================================
extern const char BootLoadMainVer;
extern const char BootLoadMinorVer;
extern const char BoardVendor;
extern const char LaserVendor;
// ===========================================================================
#if defined(CORE_6M3S_JL_FC_1940_1470_635)
#include ".\6M3S_JL_FC\AppConfig.h"
#include ".\6M3S_JL_FC\BoardConfig.h"
#include ".\6M3S_JL_FC\sPlcConfig.h"
#endif

#if defined(M450_2V0)
#include ".\LYPE_2V0_M450\AppConfig.h"
#include ".\LYPE_2V0_M450\BoardConfig.h"
#include ".\LYPE_2V0_M450\sPlcConfig.h"
#endif

#if defined(G5_TRI_A1_20260915)
#include ".\G5_TRI_A1_20260915\AppConfig.h"
#include ".\G5_TRI_A1_20260915\BoardConfig.h"
#include ".\G5_TRI_A1_20260915\sPlcConfig.h"
#endif
// ===========================================================================
// 指示光增益/偏移写入 deviceConfig_t 的 int8_t 字段, 预编译期拦截配置越界(溢出会静默截断)
#if !defined(CONFIG_LASER_RAIM_GAIN) || !defined(CONFIG_LASER_RAIM_OFFSET) || \
    !defined(CONFIG_LASER_GAIM_GAIN) || !defined(CONFIG_LASER_GAIM_OFFSET)
#error "CONFIG_LASER_RAIM_GAIN/OFFSET and CONFIG_LASER_GAIM_GAIN/OFFSET must be defined"
#endif
#if (CONFIG_LASER_RAIM_GAIN > 127) || (CONFIG_LASER_RAIM_GAIN < -128)
#error "CONFIG_LASER_RAIM_GAIN out of int8_t range [-128,127]"
#endif
#if (CONFIG_LASER_RAIM_OFFSET > 127) || (CONFIG_LASER_RAIM_OFFSET < -128)
#error "CONFIG_LASER_RAIM_OFFSET out of int8_t range [-128,127]"
#endif
#if (CONFIG_LASER_GAIM_GAIN > 127) || (CONFIG_LASER_GAIM_GAIN < -128)
#error "CONFIG_LASER_GAIM_GAIN out of int8_t range [-128,127]"
#endif
#if (CONFIG_LASER_GAIM_OFFSET > 127) || (CONFIG_LASER_GAIM_OFFSET < -128)
#error "CONFIG_LASER_GAIM_OFFSET out of int8_t range [-128,127]"
#endif
// ===========================================================================
//定义分类方案个数
#define CONFIG_PHLEBOLOGY_SIZE          3
#define CONFIG_PROCTOLOGY_SIZE          6
#define CONFIG_GYNECOLOGY_SIZE          23
#define CONFIG_ENT_SIZE                 16
#define CONFIG_ENDOLIFT_SIZE            11

#if defined(APP_CONFIG_WAVE_1470_980_635)
#define CONFIG_NEUROSURGERY_SIZE        5
#endif

#if defined(APP_CONFIG_WAVE_1470_635) || defined(APP_CONFIG_WAVE_1940_1470_635)
#define CONFIG_NEUROSURGERY_SIZE        3
#endif

#define CONFIG_DERMATOLOGY_SIZE         9
#define CONFIG_LIPOSUCTION_SIZE         7
#define CONFIG_DENTISTRY_SIZE           23

#if defined(APP_CONFIG_WAVE_1470_980_635)
#define CONFIG_THERAPY_SIZE             8
#endif

#if defined(APP_CONFIG_WAVE_1470_635) || defined(APP_CONFIG_WAVE_1940_1470_635)
#define CONFIG_THERAPY_SIZE             3
#endif
// ===========================================================================
#ifdef __cplusplus
}
#endif

#endif
