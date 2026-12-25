// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "dac8568.h"
// --------------------------------------------------------------------------
// 32bit 帧位 bang: MSB 先行; SCLK 下降沿采样, 先置数据再拉低 SCLK。
static void dac8568_SendFrame(uint32_t frame){
  uint8_t i;

  SET_DAC8568_SYNC(GPIO_PIN_SET);
  SET_DAC8568_SCK(GPIO_PIN_SET);
  SET_DAC8568_SYNC(GPIO_PIN_RESET);
  for(i = 0U; i < 32U; i++){
    uint8_t bit = (uint8_t)((frame >> (31U - i)) & 0x01U);
    SET_DAC8568_DOUT((GPIO_PinState)bit);
    softDelayUs(1);
    SET_DAC8568_SCK(GPIO_PIN_RESET);
    softDelayUs(1);
    SET_DAC8568_SCK(GPIO_PIN_SET);
  }
  SET_DAC8568_SYNC(GPIO_PIN_SET);
}

void dac8568_Send32BitData(DAC8568_CmdDef cmd, DAC8568_ChannelDef ch, uint16_t data, uint8_t feature){
  uint32_t frame = 0U;
  // DB31=0, DB27-24=命令, DB23-20=通道, DB19-4=16bit 数据, DB3-0=功能位 F3F2F1F0
  frame |= ((uint32_t)(cmd & 0x0FU) << 24);
  frame |= ((uint32_t)(ch  & 0x0FU) << 20);
  frame |= ((uint32_t)(data & 0xFFFFU) << 4);
  frame |=  (uint32_t)(feature & 0x0FU);
  dac8568_SendFrame(frame);
}

void dac8568_Init(void){
  // 上电默认电平: SCK/SYNC 空闲拉高, DOUT 拉低, CLR# 释放
  SET_DAC8568_SYNC(GPIO_PIN_SET);
  SET_DAC8568_SCK(GPIO_PIN_SET);
  SET_DAC8568_DOUT(GPIO_PIN_RESET);
  SET_DAC8568_CLR(GPIO_PIN_SET);

  // 特殊命令帧与板内已验证序列逐字对齐(命令/通道/数据/功能位按 datasheet Table 4 落位):
  // 1) 软件复位(上电复位)
  dac8568_SendFrame(0x07000000U);
  softDelayUs(2);
  // 2) 使能内部基准(静态模式); 内部基准默认关闭, 不使能则输出电压不正常
  dac8568_SendFrame(0x08000001U);
  softDelayUs(2);
  // 3) LDAC 屏蔽: 对应位置 1 的通道由 LDAC 引脚覆盖, 改由写指令更新
  dac8568_SendFrame(0x0600000FU);
  // 4) clear code 配置(CLR# 清零码)
  dac8568_SendFrame(0x05000003U);
}

void dac8568_SetChannelVoltage(DAC8568_ChannelDef ch, uint16_t data){
  // 命令: 写输入寄存器并更新指定通道
  dac8568_Send32BitData(DAC8568_CMD_WRITE_INPUT_UPDATE_CH, ch, data, 0x00U);
}

void dac8568_ClearAllChannels(void){
  SET_DAC8568_CLR(GPIO_PIN_RESET);   // 拉低 CLR# 硬件清零
  softDelayUs(1);
  SET_DAC8568_CLR(GPIO_PIN_SET);     // 释放 CLR#
}

void dac8568_SoftReset(void){
  // 软件复位命令; 通道/数据/功能位无意义, 填 0
  dac8568_Send32BitData(DAC8568_CMD_SOFTWARE_RESET, DAC8568_CH_ALL, 0x0000U, 0x00U);
  softDelayUs(1);
}
