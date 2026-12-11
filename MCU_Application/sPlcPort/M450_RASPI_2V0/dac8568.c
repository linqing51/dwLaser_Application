// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "dac8568.h"
// --------------------------------------------------------------------------
void dac8568_Init(void){
  // 上电默认电平
  SET_DAC8568_SYNC(GPIO_PIN_SET);
  SET_DAC8568_SCK(GPIO_PIN_SET);
  SET_DAC8568_DOUT(GPIO_PIN_RESET);
  SET_DAC8568_CLR(GPIO_PIN_SET);
  dac8568_SoftReset();
  softDelayUs(2);
}

void dac8568_SPI_SendByte(uint8_t byte){
  uint8_t i;
  // 高位先发送
  for(i = 0; i < 8; i++){
    SET_DAC8568_SCK(GPIO_PIN_SET);  // 时钟拉高，准备输出数据
    softDelayUs(1);
    // 发送当前位
    if(byte & 0x80){
      SET_DAC8568_DOUT(GPIO_PIN_SET);
    }
    else{
      SET_DAC8568_DOUT(GPIO_PIN_RESET);
    }
    SET_DAC8568_SCK(GPIO_PIN_RESET); // 时钟拉低，DAC采样数据
    softDelayUs(1);
    byte <<= 1;         // 左移一位，准备下一位
  }
  SET_DAC8568_SCK(GPIO_PIN_SET);      // 发送完成后时钟拉高
}

void dac8568_Send32BitData(DAC8568_CmdDef cmd, DAC8568_ChannelDef ch, uint16_t data){
  uint32_t tx_data = 0;
  // 组装32bit数据
  tx_data |= (0x0UL << 28);          // 前4bit：0
  tx_data |= ((uint32_t)cmd << 24);  // 4bit命令
  tx_data |= ((uint32_t)ch << 20);   // 4bit地址
  tx_data |= ((uint32_t)data << 4);  // 16bit数据
  tx_data |= 0x0UL;                  // 后4bit：0
  // 开始发送数据
  SET_DAC8568_SYNC(GPIO_PIN_RESET);  // 拉低SYNC，选通DAC
  softDelayUs(1);
  // 分4个字节发送32bit数据（高位先行）
  dac8568_SPI_SendByte((tx_data >> 24) & 0xFF); // 第1字节：0 + cmd
  dac8568_SPI_SendByte((tx_data >> 16) & 0xFF); // 第2字节：addr + data高8位
  dac8568_SPI_SendByte((tx_data >> 8) & 0xFF);  // 第3字节：data低8位
  dac8568_SPI_SendByte(tx_data & 0xFF);         // 第4字节：0
  SET_DAC8568_SYNC(GPIO_PIN_SET); // 拉高SYNC，结束发送
  softDelayUs(1);
}

void dac8568_SetChannelVoltage(DAC8568_ChannelDef ch, uint16_t data){
  // 命令：写入输入寄存器并更新指定通道
  dac8568_Send32BitData(DAC8568_CMD_WRITE_INPUT_REG_UPDATE_CH, ch, data);
}

void dac8568_ClearAllChannels(void){
  SET_DAC8568_CLR(GPIO_PIN_RESET);   // 拉低CLR引脚
  softDelayUs(1);                     // 保持低电平至少100ns（延时1ms确保稳定）
  SET_DAC8568_CLR(GPIO_PIN_SET);     // 拉高CLR引脚
}

void dac8568_SoftReset(void){
  // 发送软件复位命令，地址位无意义，数据位填0
  dac8568_Send32BitData(DAC8568_CMD_SW_RESET, DAC8568_CH_ALL, 0x0000);
  softDelayUs(1);
}

