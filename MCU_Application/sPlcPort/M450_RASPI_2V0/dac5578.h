// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------

#ifndef __DAC5578_H__
#define __DAC5578_H__
// -------------------------------------------------------------------------
#ifdef __cplusplus
extern "C" {
#endif
// --------------------------------------------------------------------------
#include "sPlc.h"
// --------------------------------------------------------------------------
// ADDR0 = GND  : 0x48 (1001000)
// ADDR0 = VDD  : 0x4A (1001010)
// ADDR0 = 悬空 : 0x4C (1001100)
#define DAC5578_DEV_ADDR           0x48U
#define DAC5578_WR_ADDR            (DAC5578_DEV_ADDR << 1U)
#define DAC5578_RD_ADDR            ((DAC5578_DEV_ADDR << 1U) | 0x01U)
#define DAC5578_I2C_TIMEOUT        100U
// *********************** 私有宏 - 指令码（参考手册CA字节） ************************
// 命令字节：C3 C2 C1 C0 + A3 A2 A1 A0
#define CMD_SOFT_RESET             0x07U // 软件复位指令

// ========= CA命令字节（C3 C2 C1 C0  A2 A1 A0）=========
// C3 C2 C1 C0 = 0000：写输入寄存器，不更新输出
#define DAC_CMD_WRITE_IN_NO_UPDATE(ch)    ((0x00 << 4) | (ch & 0x07))
// C3 C2 C1 C0 = 0001：写输入寄存器 + 更新对应DAC输出（立即生效）
#define DAC_CMD_WRITE_IN_UPDATE(ch)        ((0x03 << 4) | (ch & 0x07))
// C3 C2 C1 C0 = 0010：选择DAC寄存器用于更新（只选择通道，不写数据）
#define DAC_CMD_SELECT_UPDATE(ch)          ((0x02 << 4) | (ch & 0x07))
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
// ---------------------------------------------------------------------------
typedef enum{// 函数状态返回值
  DAC5578_OK      = 0U,
  DAC5578_ERROR   = 1U,
  DAC5578_TIMEOUT = 2U
} DAC5578_StatusTypeDef;
// --------------------------------------------------------------------------
DAC5578_StatusTypeDef dac5578_Init(void);//DAC5578 硬件初始化（I2C自检+软件复位）
DAC5578_StatusTypeDef dac5578_SetChannel(DAC5578_ChannelTypeDef ch, uint8_t data);//设置单通道DAC输出值（8位数据 0~255）
DAC5578_StatusTypeDef dac5578_SoftReset(void);//DAC5578 软件复位（恢复上电默认状态）
// --------------------------------------------------------------------------
#ifdef __cplusplus
}
#endif

#endif

