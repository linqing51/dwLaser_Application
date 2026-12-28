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
// DAC8568 寄存器地址 A~H 对应输出脚 VOUTA~VOUTH (A=0, H=7)。
// ALL(0xF) 只用于广播写/更新及全通道命令(电源、LDAC 掩码等)。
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
// 命令字为 4 位(C3C2C1C0), 见 DAC8568 datasheet ZHCSHR4F Table 4 Control Matrix。
typedef enum {
  DAC8568_CMD_WRITE_INPUT_REG        = 0x0,  // 写所选 DAC 输入寄存器(不更新输出)
  DAC8568_CMD_UPDATE_DAC_REG         = 0x1,  // 将所选输入寄存器更新到 DAC 寄存器
  DAC8568_CMD_WRITE_INPUT_UPDATE_ALL = 0x2,  // 写所选输入寄存器并更新全部 DAC(软件 LDAC)
  DAC8568_CMD_WRITE_INPUT_UPDATE_CH  = 0x3,  // 写输入寄存器并更新指定 DAC 寄存器
  DAC8568_CMD_POWER_DOWN             = 0x4,  // 通道掉电/上电(DB9:8 模式, DB7:0 通道掩码)
  DAC8568_CMD_CLEAR_CODE_REG         = 0x5,  // 写 CLR 清零码寄存器(DB1:0)
  DAC8568_CMD_LDAC_REG               = 0x6,  // 写 LDAC 屏蔽寄存器(DB7:0, 1=忽略 LDAC 引脚)
  DAC8568_CMD_SOFTWARE_RESET         = 0x7,  // 软件复位(上电复位)
  DAC8568_CMD_INTERNAL_REF_STATIC    = 0x8,  // 内部基准-静态模式(DB0: 0=关, 1=开)
  DAC8568_CMD_INTERNAL_REF_FLEX      = 0x9   // 内部基准-灵活模式/模式切换(见手册 Table 9~12)
} DAC8568_CmdDef;
// ************************ 掉电模式 *************************
// 对应命令 0x4 的 DB9:DB8; DB7:DB0 为通道掩码(A=bit0 ... H=bit7, 1=选中)。
typedef enum {
  DAC8568_POWER_NORMAL   = 0x0, // 00: 上电/正常工作
  DAC8568_POWER_1K_GND   = 0x1, // 01: 掉电, 输出经 1kΩ 接地
  DAC8568_POWER_100K_GND = 0x2, // 10: 掉电, 输出经 100kΩ 接地
  DAC8568_POWER_HIGH_Z   = 0x3  // 11: 掉电, 输出高阻(High-Z)
} DAC8568_PowerDownMode;
// ************************ CLR 清零码 ***********************
// 对应命令 0x5 的 DB1:DB0, 见手册 Table 5。
typedef enum {
  DAC8568_CLEAR_CODE_ZERO       = 0x0, // 00: 输出清零(默认)
  DAC8568_CLEAR_CODE_MIDSCALE   = 0x1, // 01: 输出中码
  DAC8568_CLEAR_CODE_FULLSCALE  = 0x2, // 10: 输出满量程
  DAC8568_CLEAR_CODE_IGNORE_CLR = 0x3  // 11: 忽略外部 CLR 引脚
} DAC8568_ClearCodeDef;
// ************************ 内部基准模式 *********************
// 上电默认 STATIC_OFF, 内部基准关闭; 使用内部基准需先切 STATIC_ON 或 FLEX_ALWAYS_ON。
typedef enum {
  DAC8568_REF_STATIC_OFF       = 0, // 0x08000000: 静态模式, 内部基准关(默认)
  DAC8568_REF_STATIC_ON        = 1, // 0x08000001: 静态模式, 内部基准开(Table 7)
  DAC8568_REF_FLEX_ON          = 2, // 0x09080000: 灵活模式, 有 DAC 上电时基准开(Table 9)
  DAC8568_REF_FLEX_ALWAYS_ON   = 3, // 0x090A0000: 灵活模式, 基准常开(Table 10)
  DAC8568_REF_FLEX_ALWAYS_OFF  = 4, // 0x090C0000: 灵活模式, 基准常关(Table 11, 需外部基准)
  DAC8568_REF_FLEX_TO_STATIC   = 5  // 0x09000000: 从灵活模式切回静态模式(Table 12)
} DAC8568_InternalRefMode;
// ************************ LDAC 位掩码 *********************
// 写 LDAC 寄存器用: bit0=DAC A ... bit7=DAC H; 位=1 表示忽略外部 LDAC 引脚,
// 由第 32 个 SCLK 下降沿同步更新; 位=0 表示仍受外部 LDAC 引脚控制。
#define DAC8568_LDAC_MASK_A      0x01U
#define DAC8568_LDAC_MASK_B      0x02U
#define DAC8568_LDAC_MASK_C      0x04U
#define DAC8568_LDAC_MASK_D      0x08U
#define DAC8568_LDAC_MASK_E      0x10U
#define DAC8568_LDAC_MASK_F      0x20U
#define DAC8568_LDAC_MASK_G      0x40U
#define DAC8568_LDAC_MASK_H      0x80U
#define DAC8568_LDAC_MASK_ALL    0xFFU
// ************************ 函数声明 *************************
// 32bit 帧: DB31=0, DB27-24=命令, DB23-20=通道地址, DB19-4=16bit 数据, DB3-0=功能位 F3..F0。
// 数据为直二进制, 0x0000=0V, 0xFFFF=满量程 VREF*Gain(DAC8568 C/D 档 Gain=2)。
void dac8568_Init(void);
void dac8568_SoftReset(void);
void dac8568_ClearAllChannels(void);                                  // 拉低 CLR 硬件清零(受清零码寄存器约束, 初始化已设为 ZERO)
void dac8568_SetChannelVoltage(DAC8568_ChannelDef ch, uint16_t data); // 写输入寄存器并立即更新所选通道(命令 0x3)
void dac8568_WriteInputRegister(DAC8568_ChannelDef ch, uint16_t data);// 仅写输入寄存器, 不更新输出(命令 0x0)
void dac8568_UpdateDacRegister(DAC8568_ChannelDef ch);                // 将输入寄存器内容更新到所选 DAC(命令 0x1)
void dac8568_WriteInputUpdateAll(DAC8568_ChannelDef ch, uint16_t data);// 写所选通道输入寄存器并同步更新全部 DAC(命令 0x2)
void dac8568_SetPowerDownMode(DAC8568_ChannelDef chMask, DAC8568_PowerDownMode mode);// 通道掉电/上电(chMask 可为 ALL)
void dac8568_SetClearCode(DAC8568_ClearCodeDef code);                 // 写 CLR 清零码寄存器
void dac8568_SetLdacMask(uint8_t mask);                               // 写 LDAC 屏蔽寄存器, 1=忽略 LDAC 引脚
void dac8568_SetInternalReference(DAC8568_InternalRefMode mode);      // 内部基准静态/灵活模式控制
#endif // __DAC8568_H__
