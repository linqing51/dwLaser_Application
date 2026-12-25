// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------

#ifndef __SPLC_SMBUS_H__
#define __SPLC_SMBUS_H__
// -------------------------------------------------------------------------
#include "stm32f4xx_hal.h"
#include "stdbool.h"
#include "libcpu.h"
#include "sPlcConfig.h"
#include "boardConfig.h"
#include "AppConfig.h"
// --------------------------------------------------------------------------
#ifdef __cplusplus
extern "C" {
#endif

// --------------------------------------------------------------------------
typedef enum{// DAC5578 通道枚举（8路通道 A~H）
  DAC5578_CH_A = 0U,
  DAC5578_CH_B,
  DAC5578_CH_C,
  DAC5578_CH_D,
  DAC5578_CH_E,
  DAC5578_CH_F,
  DAC5578_CH_G,
  DAC5578_CH_H,
  DAC5578_CH_ALL  // 全部通道（广播）
} DAC5578_ChannelTypeDef;

typedef enum{// 函数状态返回值
  DAC5578_OK      = 0U,
  DAC5578_ERROR   = 1U,
  DAC5578_TIMEOUT = 2U
} DAC5578_StatusTypeDef;

// --------------------------------------------------------------------------
DAC5578_StatusTypeDef DAC5578_Init(void);//DAC5578 硬件初始化（I2C自检+软件复位）
DAC5578_StatusTypeDef DAC5578_SetChannel(DAC5578_ChannelTypeDef ch, uint8_t data);//设置单通道DAC输出值（8位数据 0~255）
DAC5578_StatusTypeDef DAC5578_SoftReset(void);//DAC5578 软件复位（恢复上电默认状态）
uint8_t DAC5578_VolToCode(float v_out, float v_ref);
// --------------------------------------------------------------------------

// --------------------------------------------------------------------------
// I2C MUX(PCA9546) 的枚举/原型统一归口公共层 sPlcI2cMux.h(2026-12-25 收口到公共根,
// DEF-M450-026): 总线句柄/复位脚经板级 CONFIG_* 宏间接引用, 通道枚举与收发接口在公共层。
#include "sPlcI2cMux.h"
// ---------------------------------------------------------------------------

#ifdef __cplusplus
}
#endif

#endif

