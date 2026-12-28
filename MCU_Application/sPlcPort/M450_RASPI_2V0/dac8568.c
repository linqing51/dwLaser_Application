// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "dac8568.h"
#include "sPlcSpiBus.h"
// --------------------------------------------------------------------------
// SPI 物理层统一走公共 SPI 总线抽象: 板级在 sPlcPortInit() 注册 "spi_soft0" 实例,
// 并挂载设备 "dac8568"; 本驱动只负责 32bit 命令帧拼装/时序语义, 不再直接翻转
// SCK/DOUT/SYNC 引脚。CLR 引脚仍为芯片专用控制脚, 保留板级 SET_DAC8568_CLR 宏。
// 手册 ZHCSHR4F 7.3 时序: 数据在 SCLK 下降沿采样, SCLK 空闲高(idleHigh=1),
// 每位半周期延时由 SPI 实例配置(当前 1us, 远大于手册 t2>=20ns 最小要求)。
static sPlcBus_t *prv_dac8568Bus(void){
  sPlcDev_t *dev = sPlcDevFind("dac8568");
  return (dev != NULL) ? dev->bus : NULL;
}

static void dac8568_SendFrame(uint32_t frame){
  uint8_t tx[4];
  sPlcBus_t *bus = prv_dac8568Bus();
  if(bus == NULL){
    return;
  }
  tx[0] = (uint8_t)((frame >> 24) & 0xFFU); // MSB 先行
  tx[1] = (uint8_t)((frame >> 16) & 0xFFU);
  tx[2] = (uint8_t)((frame >> 8) & 0xFFU);
  tx[3] = (uint8_t)(frame & 0xFFU);
  (void)sPlcSpiTransaction(bus, tx, NULL, 4U);
}

// 通用数据格式帧(Table 1/4): DB31=0, DB27-24=C3..C0, DB23-20=A3..A0, DB19-4=D15..D0, DB3-0=F3..F0。
// 仅用于带 16bit 数据区的普通读写命令(0x0/0x1/0x2/0x3)。
static uint32_t dac8568_BuildDataFrame(DAC8568_CmdDef cmd, DAC8568_ChannelDef ch, uint16_t data){
  uint32_t frame = 0U;
  frame |= ((uint32_t)((uint32_t)cmd & 0x0FU) << 24);
  frame |= ((uint32_t)((uint32_t)ch  & 0x0FU) << 20);
  frame |= ((uint32_t)data << 4);
  return frame;
}

// 通道枚举转 DB7:0 掩码(A=bit0..H=bit7); ALL 返回 0xFF; 非法返回 0。
static uint8_t dac8568_ChannelMask(DAC8568_ChannelDef ch){
  if(ch == DAC8568_CH_ALL){
    return 0xFFU;
  }
  if((uint32_t)ch <= (uint32_t)DAC8568_CH_H){
    return (uint8_t)(1U << (uint32_t)ch);
  }
  return 0U;
}

void dac8568_SoftReset(void){
  // 软件复位(Table 6): 所有寄存器恢复上电默认, 输出回到零电平/中电平(依具体档位)。
  dac8568_SendFrame(0x07000000UL);
  softDelayUs(2);
}

void dac8568_SetInternalReference(DAC8568_InternalRefMode mode){
  uint32_t frame;
  switch(mode){
    case DAC8568_REF_STATIC_OFF:      frame = 0x08000000UL; break;// 静态模式, 基准关(上电默认)
    case DAC8568_REF_STATIC_ON:       frame = 0x08000001UL; break;// 静态模式, 基准开(Table 7)
    case DAC8568_REF_FLEX_ON:         frame = 0x09080000UL; break;// 灵活模式, 有 DAC 上电时基准开(Table 9)
    case DAC8568_REF_FLEX_ALWAYS_ON:  frame = 0x090A0000UL; break;// 灵活模式, 基准常开(Table 10)
    case DAC8568_REF_FLEX_ALWAYS_OFF: frame = 0x090C0000UL; break;// 灵活模式, 基准常关(Table 11)
    case DAC8568_REF_FLEX_TO_STATIC:  frame = 0x09000000UL; break;// 灵活模式切回静态模式(Table 12)
    default: return;
  }
  dac8568_SendFrame(frame);
  softDelayUs(2);
}

void dac8568_SetClearCode(DAC8568_ClearCodeDef code){
  // Table 5: C=0x5, DB1:DB0 = 清零码。
  uint32_t frame;
  frame = (0x05UL << 24) | ((uint32_t)code & 0x03UL);
  dac8568_SendFrame(frame);
}

void dac8568_SetLdacMask(uint8_t mask){
  // Table 4: C=0x6, DB7:0=通道掩码; 位=1 忽略外部 LDAC 引脚, 由第 32 个 SCLK 下降沿同步更新。
  dac8568_SendFrame((0x06UL << 24) | (uint32_t)mask);
}

void dac8568_SetPowerDownMode(DAC8568_ChannelDef chMask, DAC8568_PowerDownMode mode){
  // Table 4: C=0x4, DB9:DB8=模式, DB7:0=通道掩码; 上电=模式 00 且对应通道位=1。
  uint8_t mask = dac8568_ChannelMask(chMask);
  uint32_t frame;
  if(mask == 0U){
    return;
  }
  frame = (0x04UL << 24) | (((uint32_t)mode & 0x03UL) << 8) | (uint32_t)mask;
  dac8568_SendFrame(frame);
}

void dac8568_Init(void){
  // 上电默认电平: SCK/SYNC 空闲拉高, DOUT 拉低, CLR# 释放(高)
  SET_DAC8568_SYNC(GPIO_PIN_SET);
  SET_DAC8568_SCK(GPIO_PIN_SET);
  SET_DAC8568_DOUT(GPIO_PIN_RESET);
  SET_DAC8568_CLR(GPIO_PIN_SET);
  softDelayUs(2);

  // 1) 软件复位(上电复位), 清掉可能残留的模式/寄存器状态
  dac8568_SoftReset();
  // 2) 使能内部基准(静态模式, Table 7: 0x08000001); 内部基准默认关闭, 不使能则输出不正常
  dac8568_SetInternalReference(DAC8568_REF_STATIC_ON);
  // 3) LDAC 屏蔽全部 8 通道(Table 4: 0x060000FF): 各通道忽略外部 LDAC 引脚,
  //    由第 32 个 SCLK 下降沿同步更新, 不依赖板上 LDAC 引脚电平。
  dac8568_SetLdacMask(DAC8568_LDAC_MASK_ALL);
  // 4) CLR 清零码设为"清零"(Table 5: 0x05000000), 使拉低 CLR# 能真正把全部输出清零;
  //    不可设为 0x3(忽略 CLR 引脚), 否则 dac8568_ClearAllChannels() 失效。
  dac8568_SetClearCode(DAC8568_CLEAR_CODE_ZERO);
  // 5) 初始化完成后用硬件 CLR 再清一次, 保证上电阶段输出为 0
  dac8568_ClearAllChannels();
}

void dac8568_ClearAllChannels(void){
  // 手册 8.2.9 / 7.3 t15: CLR 低脉冲 >=80ns; 这里拉低 1us 再释放。
  SET_DAC8568_CLR(GPIO_PIN_RESET);
  softDelayUs(1);
  SET_DAC8568_CLR(GPIO_PIN_SET);
  softDelayUs(1);
}

void dac8568_WriteInputRegister(DAC8568_ChannelDef ch, uint16_t data){
  // Table 4: C=0x0, 仅写输入寄存器, DAC 输出保持不变(供后续 Update/软件 LDAC 同步更新)
  if((ch != DAC8568_CH_ALL) && ((uint32_t)ch > (uint32_t)DAC8568_CH_H)){
    return;
  }
  dac8568_SendFrame(dac8568_BuildDataFrame(DAC8568_CMD_WRITE_INPUT_REG, ch, data));
}

void dac8568_UpdateDacRegister(DAC8568_ChannelDef ch){
  // Table 4: C=0x1, 把已写入输入寄存器的数据更新到所选 DAC 寄存器(数据位 don't care)
  if((ch != DAC8568_CH_ALL) && ((uint32_t)ch > (uint32_t)DAC8568_CH_H)){
    return;
  }
  dac8568_SendFrame(dac8568_BuildDataFrame(DAC8568_CMD_UPDATE_DAC_REG, ch, 0x0000U));
}

void dac8568_WriteInputUpdateAll(DAC8568_ChannelDef ch, uint16_t data){
  // Table 4: C=0x2, 写所选通道输入寄存器并同步更新全部 DAC(软件 LDAC)
  if((ch != DAC8568_CH_ALL) && ((uint32_t)ch > (uint32_t)DAC8568_CH_H)){
    return;
  }
  dac8568_SendFrame(dac8568_BuildDataFrame(DAC8568_CMD_WRITE_INPUT_UPDATE_ALL, ch, data));
}

void dac8568_SetChannelVoltage(DAC8568_ChannelDef ch, uint16_t data){
  // Table 4: C=0x3, 写输入寄存器并立即更新对应通道; ch=ALL 时广播写全部通道并更新
  if((ch != DAC8568_CH_ALL) && ((uint32_t)ch > (uint32_t)DAC8568_CH_H)){
    return;
  }
  dac8568_SendFrame(dac8568_BuildDataFrame(DAC8568_CMD_WRITE_INPUT_UPDATE_CH, ch, data));
}
