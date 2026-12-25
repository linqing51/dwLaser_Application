// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------

#include "sPlc.h"
// --------------------------------------------------------------------------
static void dac8568SpiWrite(uint32_t dat){//DAC8568 SPI写入
  uint8_t tmp, i;
  SET_DAC8568_SYNC(GPIO_PIN_SET);
  __nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();
    SET_DAC8568_SCK(GPIO_PIN_SET);
  __nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();
  SET_DAC8568_SYNC(GPIO_PIN_RESET);
  for(i = 0;i < 32;i ++){
    tmp = (uint8_t)(dat >> (31 - i)) & 0x01;
    SET_DAC8568_DOUT((GPIO_PinState)tmp);
    __nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();
    SET_DAC8568_SCK(GPIO_PIN_RESET);
    __nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();
    SET_DAC8568_SCK(GPIO_PIN_SET);
    __nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();
  }
  __nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();
  SET_DAC8568_SYNC(GPIO_PIN_SET);
  __nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();__nop();
}

static void dac8568_Init(void){//DAC8568初始化
  uint32_t tmp;
  //setCLR0(true);
  //setLDAC0(true);
  tmp = 0x07000000;//Software Reset
  dac8568SpiWrite(tmp);
  tmp = 0x08000001;//Write Sequence for Enabling Internal Reference (Static Mode)
  dac8568SpiWrite(tmp);
  //覆盖LDAC引脚
  tmp = 0x0600000F;
  dac8568SpiWrite(tmp);
  //覆盖CLR引脚
  tmp = 0x05000003;
  dac8568SpiWrite(tmp);
}

static void dac8568_InitNoReset(void){//DAC8568 无复位初始化
  uint32_t tmp;
  //setCLR0(true);
  //setLDAC0(true);
  tmp = 0x08000001;//Write Sequence for Enabling Internal Reference (Static Mode)
  dac8568SpiWrite(tmp);
  //覆盖LDAC引脚
  tmp = 0x0600000F;
  dac8568SpiWrite(tmp);
  //覆盖CLR引脚
  tmp = 0x05000003;
  dac8568SpiWrite(tmp);
}

static void dac8568_WriteDacRegister(uint8_t ch, uint16_t dat){//写入输入寄存器并更新输出
  uint32_t tmp;
  ch &= 0x0F;
  tmp = 0x03000000;
  tmp |= (uint32_t)((uint32_t)ch << 20);
  tmp |= (uint32_t)((uint32_t)dat << 4);
  dac8568SpiWrite(tmp);
}

void sPlcDacInit(void){//DAC初始化
  HAL_DAC_SetValue(&hdac, DAC_CHANNEL_1, DAC_ALIGN_12B_R, 0); // 设置DAC输出值
  HAL_DAC_SetValue(&hdac, DAC_CHANNEL_2, DAC_ALIGN_12B_R, 0); // 设置DAC输出值
  HAL_DAC_Start(&hdac, DAC_CHANNEL_1); // 开启DAC输出
  HAL_DAC_Start(&hdac, DAC_CHANNEL_2); // 开启DAC输出
  dac8568_Init();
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
  dac8568_WriteDacRegister(0x3, temp);//LAS0_DAC <- VOUTD(ch3)
}
void UPDAC1(void){//立即从SPREG_DAC_1中更新DAC1
  uint16_t temp;
  temp = sPlcLaserDacClamp(1U, (uint16_t)(NVRAM0[SPREG_DAC_1] & 0x0FFFU));
  dac8568_WriteDacRegister(0x01, temp);//LAS1_DAC <- VOUTB(ch1)
}
void UPDAC2(void){
  uint16_t temp;
  // 通道硬上限: 与 UPDAC0/1 同口径, 本处是 LAS2 码的唯一写出口; 标定上限由 sPlcDacSetLaserLimit() 后续补齐
  temp = sPlcLaserDacClamp(2U, (uint16_t)(NVRAM0[SPREG_DAC_2] & 0x0FFFU));
  dac8568_WriteDacRegister(0x07, temp);//LAS2_DAC <- VOUTH(ch7)
}
void UPDAC3(void){
  uint16_t temp;
  // 通道硬上限: 与 UPDAC0/1 同口径, 本处是 LAS3 码的唯一写出口; 标定上限由 sPlcDacSetLaserLimit() 后续补齐
  temp = sPlcLaserDacClamp(3U, (uint16_t)(NVRAM0[SPREG_DAC_3] & 0x0FFFU));
  dac8568_WriteDacRegister(0x05, temp);//LAS3_DAC <- VOUTF(ch5)
}
void UPDAC4(void){
  uint16_t temp;
  // 通道硬上限: 与 UPDAC0/1 同口径, 本处是 LAS4 码的唯一写出口; 标定上限由 sPlcDacSetLaserLimit() 后续补齐
  temp = sPlcLaserDacClamp(4U, (uint16_t)(NVRAM0[SPREG_DAC_4] & 0x0FFFU));
  dac8568_WriteDacRegister(0x02, temp);//LAS4_DAC <- VOUTC(ch2)
}
void UPDAC5(void){
  uint16_t temp;
  temp = (uint16_t)NVRAM0[SPREG_DAC_5];
  (void)temp;//LAS5 预留(未贴装): 只读回不写口; 原理图对应 VOUTA=ch0, 上板复核(DEF-M450-018)
  //dac8568_WriteDacRegister(0x00, temp);//LAS5_DAC <- VOUTA(ch0)
}
void UPDAC6(void){
  uint16_t temp;
  temp = (uint16_t)NVRAM0[SPREG_DAC_6];
  (void)temp;//LAS6 预留(未贴装): 只读回不写口; 原理图对应 VOUTG=ch6, 上板复核(DEF-M450-018)
  //dac8568_WriteDacRegister(0x06, temp);//LAS6_DAC <- VOUTG(ch6)
}
void UPDAC7(void){
  uint16_t temp;
  temp = (uint16_t)NVRAM0[SPREG_DAC_7];
  (void)temp;//LAS7 预留(未贴装): 只读回不写口; 原理图对应 VOUTE=ch4, 上板复核(DEF-M450-018)
  //dac8568_WriteDacRegister(0x04, temp);//LAS7_DAC <- VOUTE(ch4)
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

void CLDAC(void){//立即清空全部DAC
  dac8568_WriteDacRegister(0x00, 0x0);
  dac8568_WriteDacRegister(0x01, 0x0);
  dac8568_WriteDacRegister(0x02, 0x0);
  dac8568_WriteDacRegister(0x03, 0x0);
  dac8568_WriteDacRegister(0x04, 0x0);
  dac8568_WriteDacRegister(0x05, 0x0);
  dac8568_WriteDacRegister(0x06, 0x0);
  dac8568_WriteDacRegister(0x07, 0x0);
  HAL_DAC_SetValue(&hdac, DAC_CHANNEL_1, DAC_ALIGN_12B_R, 0); // 设置DAC输出值
  HAL_DAC_SetValue(&hdac, DAC_CHANNEL_2, DAC_ALIGN_12B_R, 1); // 设置DAC输出值
}

