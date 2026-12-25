// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#ifndef __DAC8568_H__
#define __DAC8568_H__
// --------------------------------------------------------------------------
#include "sPlc.h"
// ************************ 通道定义 *************************
// DAC8568 寄存器通道 A~H 对应输出脚 VOUTA~VOUTH (A=0, H=7)。
typedef enum {
  DAC8568_CH_A = 0x0,  // 通道A
  DAC8568_CH_B = 0x1,  // 通道B
  DAC8568_CH_C = 0x2,  // 通道C
  DAC8568_CH_D = 0x3,  // 通道D
  DAC8568_CH_E = 0x4,  // 通道E
  DAC8568_CH_F = 0x5,  // 通道F
  DAC8568_CH_G = 0x6,  // 通道G
  DAC8568_CH_H = 0x7,  // 通道H
  DAC8568_CH_ALL = 0xF // 所有通道(广播 / don't-care)
} DAC8568_ChannelDef;
// ************************ 命令字定义 ***********************
// 命令字为 4 位(C3C2C1C0), 见 DAC8568 datasheet Table 4 Control Matrix。
typedef enum {
  DAC8568_CMD_WRITE_INPUT_REG          = 0x0,  // 写所选 DAC 输入寄存器(不更新输出)
  DAC8568_CMD_UPDATE_DAC_REG           = 0x1,  // 更新所选 DAC 寄存器(从输入寄存器)
  DAC8568_CMD_WRITE_INPUT_UPDATE_ALL   = 0x2,  // 广播写所有 DAC 输入寄存器并更新
  DAC8568_CMD_WRITE_INPUT_UPDATE_CH   = 0x3,  // 写输入寄存器并更新指定 DAC
  DAC8568_CMD_POWER_DOWN_UP           = 0x4,  // 掉电/上电(各通道独立, 见数据位)
  DAC8568_CMD_CLEAR_CODE_REG          = 0x5,  // 写 clear code 寄存器(CLR 清零码)
  DAC8568_CMD_LDAC_REG                 = 0x6,  // 写 LDAC 屏蔽寄存器(覆盖 LDAC 引脚)
  DAC8568_CMD_SOFTWARE_RESET           = 0x7,  // 软件复位(上电复位)
  DAC8568_CMD_INTERNAL_REFERENCE      = 0x8   // 内部基准(静态/柔性)模式控制
} DAC8568_CmdDef;
// ************************ 函数声明 *************************
// 32bit 帧: DB31=0, DB27-24=命令, DB23-20=通道, DB19-4=16bit 数据, DB3-0=功能位 F3F2F1F0。
// feature: 命令相关的功能位(基准使能 / clear code / LDAC 通道屏蔽等), 普通写通道填 0。
void dac8568_Init(void);
void dac8568_Send32BitData(DAC8568_CmdDef cmd, DAC8568_ChannelDef ch, uint16_t data, uint8_t feature);
void dac8568_SetChannelVoltage(DAC8568_ChannelDef ch, uint16_t data);
void dac8568_ClearAllChannels(void);
void dac8568_SoftReset(void);
#endif // __DAC8568_H
