// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "sPlc.h"
#include "tim.h"
// ***************************************************************************
void sPlcDacInit(void){//DAC初始化
  HAL_DAC_SetValue(&hdac, DAC_CHANNEL_1, DAC_ALIGN_12B_R, 0); // 设置DAC输出值
  HAL_DAC_SetValue(&hdac, DAC_CHANNEL_2, DAC_ALIGN_12B_R, 0); // 设置DAC输出值
  HAL_DAC_Start(&hdac, DAC_CHANNEL_1); // 开启DAC输出
  HAL_DAC_Start(&hdac, DAC_CHANNEL_2); // 开启DAC输出
  HAL_TIM_PWM_Start(&htim9, TIM_CHANNEL_2);//启动TIM9 CH2 PWM输出(TEC驱动, 经GP8101C-SH转模拟电压)
  //writeDac7311(0);
#if CONFIG_DEBUG_DAC == 1
  printf("%s,%d,%s:DAC1/2 init output 0, TIM9 CH2 PWM started\n",__FILE__, __LINE__, __func__);
#endif
}
void UPDAC0(void){//立即从SPREG_DAC_0中更新DAC0
  uint16_t temp;
  // 通道硬上限: 本处是 DAC0 唯一写出口, HMI/协议/标定/NVRAM 的码全部经此钳制,
  // 上限由 sPlcDacSetLaserLimit() 按标定表收紧(见 sPlcLaser.c)
  temp = sPlcLaserDacClamp(0U, (uint16_t)(NVRAM0[SPREG_DAC_0] & 0x0FFF));
  HAL_DAC_SetValue(&hdac, DAC_CHANNEL_1, DAC_ALIGN_12B_R, temp); // 设置DAC输出值
#if CONFIG_DEBUG_DAC == 1
  printf("%s,%d,%s:SPREG_DAC_0=%d -> DAC1 OUT=%d(0x%03X)\n",__FILE__, __LINE__, __func__, (int)NVRAM0[SPREG_DAC_0], temp, temp);
#endif
}
void UPDAC1(void){//立即从SPREG_DAC_1中更新DAC0
  uint16_t temp;
  temp = sPlcLaserDacClamp(1U, (uint16_t)(NVRAM0[SPREG_DAC_1] & 0x0FFF));
  HAL_DAC_SetValue(&hdac, DAC_CHANNEL_2, DAC_ALIGN_12B_R, temp); // 设置DAC输出值
#if CONFIG_DEBUG_DAC == 1
  printf("%s,%d,%s:SPREG_DAC_1=%d -> DAC2 OUT=%d(0x%03X)\n",__FILE__, __LINE__, __func__, (int)NVRAM0[SPREG_DAC_1], temp, temp);
#endif
}
void UPDAC2(void){}
void UPDAC3(void){}
void UPDAC4(void){}
void UPDAC5(void){}
void UPDAC6(void){}
void UPDAC7(void){}
void UPDAC8(void){//立即从SPREG_DAC_8中更新DAC8(TIM9 CH2 PWM -> GP8101C-SH 模拟电压)
  uint32_t temp;
  temp = NVRAM0[SPREG_DAC_8] & 0x0FFF;
  // 占空比硬上限: 保证 GP8101C -> R73/R10/R6 分压后的 CTRL1 <= LT3763 满量程 1.5V。
  // 超过 1.5V 后输出电流不再随码变化(饱和在 51mV/3mR = 17A)并超出 TEC 端子额定;
  // 本处是 DAC8 唯一写出口, 闭环 PID / "tec out" 覆盖 / 协议直写全部经由此钳制。
  if(temp > (uint32_t)CONFIG_TEC_DAC_LIMIT_CODE){
    temp = (uint32_t)CONFIG_TEC_DAC_LIMIT_CODE;
  }
  __HAL_TIM_SET_COMPARE(&htim9, TIM_CHANNEL_2, temp);
#if CONFIG_DEBUG_DAC == 1
  printf("%s,%d,%s:SPREG_DAC_8=%d -> TIM9 CH2 CCR=%d(0x%04X)\n",__FILE__, __LINE__, __func__, (int)NVRAM0[SPREG_DAC_8], (int)temp, (unsigned int)temp);
#endif
}
void UPDAC9(void){}
void UPDAC10(void){}
void UPDAC11(void){}
void UPDAC12(void){}
void UPDAC13(void){}
void UPDAC14(void){}
void UPDAC15(void){}
void UPDAC16(void){
  if(NVRAM0[SPREG_DAC_16] > CONFIG_DAC_MAXBIT_CH16){
    NVRAM0[SPREG_DAC_16] = CONFIG_DAC_MAXBIT_CH16;
  }
  setRedLaserPwm(NVRAM0[SPREG_DAC_16]);
#if CONFIG_DEBUG_DAC == 1
  printf("%s,%d,%s:SPREG_DAC_16=%d -> red laser PWM(635)\n",__FILE__, __LINE__, __func__, (int)NVRAM0[SPREG_DAC_16]);
#endif
}
void UPDAC17(void){


}

void CLDAC(void){//立即清空全部DAC
  HAL_DAC_SetValue(&hdac, DAC_CHANNEL_1, DAC_ALIGN_12B_R, 0); // 设置DAC输出值
  HAL_DAC_SetValue(&hdac, DAC_CHANNEL_2, DAC_ALIGN_12B_R, 1); // 设置DAC输出值
#if CONFIG_DEBUG_DAC == 1
  printf("%s,%d,%s:DAC1=0 DAC2=1 output cleared\n",__FILE__, __LINE__, __func__);
#endif
}




