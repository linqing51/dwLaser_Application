// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------

#include "sPlc.h"
// --------------------------------------------------------------------------
__IO static uint16_t adcDmaBuffer0[CONFIG_ADC1_CHANNEL];//ADC DMA采集储存池
__IO static uint16_t adcDmaBuffer1[CONFIG_ADC1_CHANNEL];//ADC DMA采集储存池
static float adcFilterBuf[CONFIG_ADC1_CHANNEL] = {0.0f};  // ADC1浮点滤波缓存
static uint8_t adcBufferSelect;//ADC BUFFER选择指示
static uint8_t adcBufferDone;//ADC 采集完毕
// --------------------------------------------------------------------------
void sPlcAdcInit(void){//ADC模块初始化
  uint8_t i;
  adcBufferSelect = 0;
  adcBufferDone = 0;
  memset((uint8_t*)adcDmaBuffer0, 0x0, (CONFIG_ADC1_CHANNEL * 2));
  memset((uint8_t*)adcDmaBuffer1, 0x0, (CONFIG_ADC1_CHANNEL * 2));
  for (i = 0; i < CONFIG_ADC1_CHANNEL; i++){
  adcFilterBuf[i] = 0.0f;
  }
  HAL_ADC_Start_DMA(&hadc1, (uint32_t*)&adcDmaBuffer0, CONFIG_ADC1_CHANNEL); //启用DMA的ADC转换，AD_DMA 0~3 对应ADC 0~3，这里注意最后一个参数的大小
  printf("%s,%d,%s:start adc init......\n",__FILE__, __LINE__, __func__);
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef* hadc){    //ADC转换完成回调
  if(hadc->Instance == ADC1){
    adcBufferDone = 1;
  }
}

void sPlcAdcProcessBuffer(void){//循环采集ADC
  uint8_t i;
  float adcRaw;
  while(adcBufferDone == 0);
  adcBufferDone = 0;
  if(adcBufferSelect == 0){
    HAL_ADC_Stop_DMA(&hadc1);
    HAL_ADC_Start_DMA(&hadc1, (uint32_t*)&adcDmaBuffer1, CONFIG_ADC1_CHANNEL);//再次启动ADC
    adcBufferSelect = 1;
    for(i = 0;i < CONFIG_ADC1_CHANNEL;i ++){
      adcRaw = (float)adcDmaBuffer0[i];
      // 标准一阶滤波公式：Y = (1-α)*Y_last + α*X_new
      adcFilterBuf[i] = (1.0f - ADC_FILTER_ALPHA) * adcFilterBuf[i] + ADC_FILTER_ALPHA * adcRaw;
    }
  }
  else{//adcBufferSelect = 1
    HAL_ADC_Stop_DMA(&hadc1);
    HAL_ADC_Start_DMA(&hadc1, (uint32_t*)&adcDmaBuffer0, CONFIG_ADC1_CHANNEL);//再次启动ADC
    adcBufferSelect = 0;
    for(i = 0;i < CONFIG_ADC1_CHANNEL;i ++){
      adcRaw = (float)adcDmaBuffer1[i];
      adcFilterBuf[i] = (1.0f - ADC_FILTER_ALPHA) * adcFilterBuf[i] + ADC_FILTER_ALPHA * adcRaw;
    }
  }

  // 缓冲下标必须对齐 CubeMX ADC1 规则序列 Rank1..16 的通道顺序(.ioc/ adc.c):
  // rank1..16 = CH10,CH11,CH12,CH13,TS,VREFINT,VBAT,CH1,CH0,CH2,CH3,CH6,CH7,CH14,CH15,CH8
  NVRAM0[SPREG_ADC_40] = (uint16_t)adcFilterBuf[0];//rank1 CH10 激光器 A DIODE NTC
  //adcFilterBuf[1] = CH11 未使用
  NVRAM0[SPREG_ADC_55] = (uint16_t)adcFilterBuf[2];//rank3 CH12 LAS LPD
  NVRAM0[SPREG_ADC_54] = (uint16_t)adcFilterBuf[3];//rank4 CH13 LAS FPD
  NVRAM0[SPREG_ADC_58] = (uint16_t)adcFilterBuf[4];//rank5 TEMPSENSOR CHIP TEMP
  NVRAM0[SPREG_ADC_59] = (uint16_t)adcFilterBuf[5];//rank6 VREFINT
  //adcFilterBuf[6] = rank7 VBAT 未映射
  NVRAM0[SPREG_ADC_56] = (uint16_t)adcFilterBuf[7];//rank8 CH1 AMB0_TEMP环境温度 NTC
  NVRAM0[SPREG_ADC_32] = (uint16_t)adcFilterBuf[8];//rank9 CH0 散热器HT0_NTC
  NVRAM0[SPREG_ADC_36] = (uint16_t)adcFilterBuf[9];//rank10 CH2 冷却液WATER1_NTC->HOT
  //adcFilterBuf[10..15] = rank11..16 CH3,CH6,CH7,CH14,CH15,CH8 未使用

  //温度采集
  TNTUC(EM_HT0_TEMP, SPREG_ADC_32, CONFIG_HT0_NTC_RS, CONFIG_HT0_NTC_B);
  TNTUC(EM_AMBIENT0_TEMP, SPREG_ADC_56, CONFIG_AMBIENT_NTC_RS, CONFIG_AMBIENT_NTC_B);
  TNTUC(EM_HWATER_TEMP, SPREG_ADC_36, CONFIG_WATER_HOT_NTC_RS, CONFIG_WATER_HOT_NTC_B);
  TNTLC(EM_LASER_A_DIODE_TEMP, SPREG_ADC_40, CONFIG_DIODE_NTC_RS, CONFIG_DIODE_NTC_B);
  TENV(EM_MCU_TEMP, SPREG_ADC_58);//CODE转换为MCU温度

  NVRAM0[EM_LASER_LPD] = NVRAM0[SPREG_ADC_55];
  NVRAM0[EM_LASER_FPD] = NVRAM0[SPREG_ADC_54];

}

