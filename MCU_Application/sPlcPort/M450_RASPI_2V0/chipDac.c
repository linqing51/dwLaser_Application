// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------

#include "sPlc.h"
#include "dac8568.h"
// --------------------------------------------------------------------------
// M450 双 DAC 分工(DEF-M450-006 已确认):
//   1) 片内 DAC1/DAC2 (PA4/PA5) -> TEC 电流设定(UPDAC8/UPDAC9, 12 位右对齐);
//   2) 外部 DAC8568 (SPI 软件位 bang, 独立驱动 dac8568.c/.h) -> 激光器 LAS0~7_DAC。
// 本文件不再内嵌 DAC8568 的初始化/写寄存器实现, DAC8568 的初始化由 sPlcPortInit()
// 调用 dac8568_Init() 完成, 所有通道输出一律经 dac8568_SetChannelVoltage() 写出。
// --------------------------------------------------------------------------
void sPlcDacInit(void){//片内 DAC 初始化(TEC 电流设定); DAC8568 由 dac8568_Init() 独立初始化
  HAL_DAC_SetValue(&hdac, DAC_CHANNEL_1, DAC_ALIGN_12B_R, 0); // 设置DAC输出值
  HAL_DAC_SetValue(&hdac, DAC_CHANNEL_2, DAC_ALIGN_12B_R, 0); // 设置DAC输出值
  HAL_DAC_Start(&hdac, DAC_CHANNEL_1); // 开启DAC输出
  HAL_DAC_Start(&hdac, DAC_CHANNEL_2); // 开启DAC输出
}
// DAC8568 寄存器通道编号: A=0, B=1, C=2, D=3, E=4, F=5, G=6, H=7。
// 激光通道 ↔ DAC8568 通道对应（依据主控板原理图 LYPE_MCU_1V0_20260706.pdf 第2页：
// U25/U26/U27/U28 四路 LTC2051 跟随器, +IN 接 VOUTx、OUT 接 LASx_DAC, 由跟随器换序）：
//   LAS0_DAC <- VOUTD=ch3   LAS1_DAC <- VOUTB=ch1   LAS2_DAC <- VOUTH=ch7   LAS3_DAC <- VOUTF=ch5
//   LAS4_DAC <- VOUTC=ch2   LAS5_DAC <- VOUTA=ch0   LAS6_DAC <- VOUTG=ch6   LAS7_DAC <- VOUTE=ch4
// 实贴装: 升压板 LAS0~3、降压板 LAS4; LAS5~7 预留(未贴装), 写口保持关闭, 通道号待上板逐路点亮复核。
void UPDAC0(void){//立即从SPREG_DAC_0中更新DAC0
  uint16_t temp;
  // 通道硬上限: 与 G5 sPlcDac.c 同口径, 本处是激光 CH0 码的唯一写出口,
  // HMI/协议/标定/NVRAM 的码全部经此钳制(上限由 sPlcDacSetLaserLimit() 按标定表收紧)
  temp = sPlcLaserDacClamp(0U, (uint16_t)(NVRAM0[SPREG_DAC_0] & 0x0FFFU));
  dac8568_SetChannelVoltage(DAC8568_CH_D, temp);//LAS0_DAC <- VOUTD(ch3)
}
void UPDAC1(void){//立即从SPREG_DAC_1中更新DAC1
  uint16_t temp;
  temp = sPlcLaserDacClamp(1U, (uint16_t)(NVRAM0[SPREG_DAC_1] & 0x0FFFU));
  dac8568_SetChannelVoltage(DAC8568_CH_B, temp);//LAS1_DAC <- VOUTB(ch1)
}
void UPDAC2(void){
  uint16_t temp;
  // 通道硬上限: 与 UPDAC0/1 同口径, 本处是 LAS2 码的唯一写出口; 标定上限由 sPlcDacSetLaserLimit() 后续补齐
  temp = sPlcLaserDacClamp(2U, (uint16_t)(NVRAM0[SPREG_DAC_2] & 0x0FFFU));
  dac8568_SetChannelVoltage(DAC8568_CH_H, temp);//LAS2_DAC <- VOUTH(ch7)
}
void UPDAC3(void){
  uint16_t temp;
  // 通道硬上限: 与 UPDAC0/1 同口径, 本处是 LAS3 码的唯一写出口; 标定上限由 sPlcDacSetLaserLimit() 后续补齐
  temp = sPlcLaserDacClamp(3U, (uint16_t)(NVRAM0[SPREG_DAC_3] & 0x0FFFU));
  dac8568_SetChannelVoltage(DAC8568_CH_F, temp);//LAS3_DAC <- VOUTF(ch5)
}
void UPDAC4(void){
  uint16_t temp;
  // 通道硬上限: 与 UPDAC0/1 同口径, 本处是 LAS4 码的唯一写出口; 标定上限由 sPlcDacSetLaserLimit() 后续补齐
  temp = sPlcLaserDacClamp(4U, (uint16_t)(NVRAM0[SPREG_DAC_4] & 0x0FFFU));
  dac8568_SetChannelVoltage(DAC8568_CH_C, temp);//LAS4_DAC <- VOUTC(ch2)
}
void UPDAC5(void){
  uint16_t temp;
  temp = (uint16_t)NVRAM0[SPREG_DAC_5];
  (void)temp;//LAS5 预留(未贴装): 只读回不写口; 原理图对应 VOUTA=ch0, 上板复核(DEF-M450-018)
  //dac8568_SetChannelVoltage(DAC8568_CH_A, temp);//LAS5_DAC <- VOUTA(ch0)
}
void UPDAC6(void){
  uint16_t temp;
  temp = (uint16_t)NVRAM0[SPREG_DAC_6];
  (void)temp;//LAS6 预留(未贴装): 只读回不写口; 原理图对应 VOUTG=ch6, 上板复核(DEF-M450-018)
  //dac8568_SetChannelVoltage(DAC8568_CH_G, temp);//LAS6_DAC <- VOUTG(ch6)
}
void UPDAC7(void){
  uint16_t temp;
  temp = (uint16_t)NVRAM0[SPREG_DAC_7];
  (void)temp;//LAS7 预留(未贴装): 只读回不写口; 原理图对应 VOUTE=ch4, 上板复核(DEF-M450-018)
  //dac8568_SetChannelVoltage(DAC8568_CH_E, temp);//LAS7_DAC <- VOUTE(ch4)
}
void UPDAC8(void){
  uint16_t temp;
  temp = (uint16_t)NVRAM0[SPREG_DAC_8];
  if(temp > 0xFFF){
    temp = 0xFFF;
  }
  //TEC 电流设定走片内 DAC1(PA4): 12 位右对齐, 与 chipDacInit/CLDAC 及 dac.c 封装一致。
  //原为 DAC_ALIGN_8B_R(8 位), 会把 12 位码截成高 8 位, TEC 恒接近满量程 —— 已按 DEF-M450-018① 纠正。
  HAL_DAC_SetValue(&hdac, DAC_CHANNEL_1, DAC_ALIGN_12B_R, temp); // 设置DAC输出值
}
void UPDAC9(void){
  uint16_t temp;
  temp = (uint16_t)NVRAM0[SPREG_DAC_9];
  if(temp > 0xFFF){
    temp = 0xFFF;
  }
  HAL_DAC_SetValue(&hdac, DAC_CHANNEL_2, DAC_ALIGN_12B_R, temp); // 设置DAC输出值
}
void UPDAC10(void){
}
void UPDAC11(void){
}
void UPDAC12(void){
}
void UPDAC13(void){
}
void UPDAC14(void){
}
void UPDAC15(void){
}
void UPDAC16(void){
  setRedLaserPwm(NVRAM0[SPREG_DAC_16]);
}
void UPDAC17(void){
  setGreenLaserPwm(NVRAM0[SPREG_DAC_17]);
}

void CLDAC(void){//立即清空全部DAC(激光 DAC8568 走硬件 CLR, TEC 片内 DAC1/2 清零)
  // DAC8568 初始化已把 CLR 清零码设为 ZERO(0x05000000), 拉低 CLR 可立即把全部通道输出清零。
  dac8568_ClearAllChannels();
  HAL_DAC_SetValue(&hdac, DAC_CHANNEL_1, DAC_ALIGN_12B_R, 0); // 设置DAC输出值
  HAL_DAC_SetValue(&hdac, DAC_CHANNEL_2, DAC_ALIGN_12B_R, 1); // 设置DAC输出值
}

