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
void chipAdcInit(void){//ADC模块初始化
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

void chipAdcProcessBuffer(void){//循环采集ADC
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

  NVRAM0[SPREG_ADC_32] = (uint16_t)adcFilterBuf[0];//IN0 散热器HT0_NTC
  NVRAM0[SPREG_ADC_56] = (uint16_t)adcFilterBuf[1];//IN1 AMB0_TEMP环境温度 NTC
  NVRAM0[SPREG_ADC_36] = (uint16_t)adcFilterBuf[2];//IN2 冷却液WATER1_NTC->HOT
  //NVRAM0[SPREG_ADC_2] = (uint16_t)adcFilterBuf[3];//IN3 NC
  //NVRAM0[SPREG_ADC_51] = (uint16_t)adcFilterBuf[4];//IN6 NC
  //NVRAM0[SPREG_ADC_1] = (uint16_t)adcFilterBuf[5];//IN7  NC
  //NVRAM0[SPREG_ADC_0] = (uint16_t)adcFilterBuf[6];//IN8  NC
  //NVRAM0[SPREG_ADC_6] = (uint16_t)adcFilterBuf[7];//IN9 NC
  NVRAM0[SPREG_ADC_40] = (uint16_t)adcFilterBuf[8];//IN10 激光器 A DIODE NTC
  //NVRAM0[SPREG_ADC_36] = (uint16_t)adcFilterBuf[9];//IN11 NC
  NVRAM0[SPREG_ADC_55] = (uint16_t)adcFilterBuf[10];//IN12 LAS LPD
  NVRAM0[SPREG_ADC_54] = (uint16_t)adcFilterBuf[11];//IN113 LAS FPD
  //NVRAM0[SPREG_ADC_52] = (uint16_t)adcFilterBuf[12];//IN13 NC
  //NVRAM0[SPREG_ADC_33] = (uint16_t)adcFilterBuf[13];//IN14 NC
  NVRAM0[SPREG_ADC_58] = (uint16_t)adcFilterBuf[14];//TMCU
  NVRAM0[SPREG_ADC_59] = (uint16_t)adcFilterBuf[15];//VREFINT

  //温度采集
  TNTUC(EM_HT0_TEMP, SPREG_ADC_32, CONFIG_HT0_NTC_RS, CONFIG_HT0_NTC_B);
  TNTUC(EM_AMBIENT0_TEMP, SPREG_ADC_56, CONFIG_AMBIENT_NTC_RS, CONFIG_AMBIENT_NTC_B);
  TNTUC(EM_HWATER_TEMP, SPREG_ADC_36, CONFIG_WATER_HOT_NTC_RS, CONFIG_WATER_HOT_NTC_B);
  TNTLC(EM_LASER_A_DIODE_TEMP, SPREG_ADC_40, CONFIG_DIODE_NTC_RS, CONFIG_DIODE_NTC_B);
  TENV(EM_MCU_TEMP, SPREG_ADC_58);//CODE转换为MCU温度

  NVRAM0[EM_LASER_LPD] = NVRAM0[SPREG_ADC_55];
  NVRAM0[EM_LASER_FPD] = NVRAM0[SPREG_ADC_54];

}

