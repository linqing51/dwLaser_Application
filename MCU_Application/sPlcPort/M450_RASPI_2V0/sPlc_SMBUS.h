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
typedef enum{// PCA9546通道枚举
  PCA9546_CHANNEL_0 = 0x01,
  PCA9546_CHANNEL_1 = 0x02,
  PCA9546_CHANNEL_2 = 0x04,
  PCA9546_CHANNEL_3 = 0x08,
  PCA9546_CHANNEL_ALL = 0x0F,
  PCA9546_CHANNEL_NONE = 0x00
} PCA9546_ChannelTypeDef;

HAL_StatusTypeDef PCA9546_HardwareReset(void);//PCA9546硬件复位（低电平复位，延时后释放）
void PCA9546_Reset_GPIO_Init(void);
HAL_StatusTypeDef PCA9546_Init(void);//PCA9546整体初始化（先复位引脚初始化→硬件复位→通道复位）
HAL_StatusTypeDef PCA9546_SelectChannel(PCA9546_ChannelTypeDef channel);//选择PCA9546的指定通道
HAL_StatusTypeDef PCA9546_ReadChannel(PCA9546_ChannelTypeDef *pChannel);//读取PCA9546当前选中的通道
// ---------------------------------------------------------------------------

#ifdef __cplusplus
}
#endif

#endif

