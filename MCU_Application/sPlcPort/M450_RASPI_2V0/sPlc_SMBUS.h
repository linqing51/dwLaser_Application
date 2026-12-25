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

// 7bit I2C地址，A2 A1 A0全部接地默认0x48，左移1位给HAL库
#define LM75A_A_I2C_ADDR        (0x4A << 1)
#define LM75A_B_I2C_ADDR        (0x4B << 1)
// LM75A内部寄存器地址
#define LM75A_REG_TEMP          0x00U
#define LM75A_REG_CONF          0x01U
#define LM75A_REG_THYST         0x02U
#define LM75A_REG_TOS           0x03U

void LM75A_Init(I2C_HandleTypeDef *hi2c);
float LM75A_ReadTemperature(uint16_t DevAddress);
HAL_StatusTypeDef LM75A_WriteConfig(uint16_t DevAddress, uint8_t cfg);
HAL_StatusTypeDef LM75A_SetTos(uint16_t DevAddress, float temp);
HAL_StatusTypeDef LM75A_SetThyst(uint16_t DevAddress, float temp);
HAL_StatusTypeDef LM75A_DeviceCheck(uint16_t DevAddress);

// --------------------------------------------------------------------------
// PCA9546 的枚举/原型统一归口 pca9546.h(2026-12-25 去重, DEF-M450-008):
// 本头原先另有一份 PCA9546_* 大写原型与同名枚举, 与 pca9546.c 的实现(小写
// pca9546_Init/SelectChannel/ReadChannel)不一致; 谁同时包含两个头还会枚举重定义。
#include "pca9546.h"
// ---------------------------------------------------------------------------

#ifdef __cplusplus
}
#endif

#endif

