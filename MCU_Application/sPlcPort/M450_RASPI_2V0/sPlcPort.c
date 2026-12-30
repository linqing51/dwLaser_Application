// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------

#include "sPlc.h"
#include "sPlcPort.h"
#include "sPlcBus.h"
#include "sPlcI2cBus.h"
#include "sPlcSpiBus.h"
#include "cmsis_os2.h"
// --------------------------------------------------------------------------
// 总线抽象板级胶水(2026-12-28):
//   1) "i2c2": 硬件 I2C(hi2c2, PCA9546 所在主板总线);
//   2) "i2c2.mux0.ch0"~"ch3": PCA9546 下游 4 个段总线(自动选通通道);
//   3) "i2c_soft0": 软件模拟 I2C(HDC1080 所在总线, GPIO PG15/PG14);
//   4) "spi_soft0": 软件模拟 SPI(DAC8568 所在总线, GPIO PH2/PH3/PH4, NSS 低有效)。
// 引脚宏仍由 BoardConfig.h 提供, 驱动层只通过总线/设备名访问。
static void m450HdcScl(uint8_t level){
  SET_HDC1080_SCL((level != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}
static void m450HdcSda(uint8_t level){
  SET_HDC1080_SDA((level != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}
static uint8_t m450HdcSdaRead(void){
  return (GET_HDC1080_SDA == GPIO_PIN_SET) ? 1U : 0U;
}
static const sPlcI2cSoftCtx_t s_hdcI2cSoftCtx = {
  .setScl = m450HdcScl,
  .setSda = m450HdcSda,
  .getSda = m450HdcSdaRead,
  .delayUs = HDC1080_SOFTI2C_DELAY
};

static void m450DacSck(uint8_t level){
  SET_DAC8568_SCK((level != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}
static void m450DacMosi(uint8_t level){
  SET_DAC8568_DOUT((level != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}
static void m450DacCs(uint8_t asserted){
  SET_DAC8568_SYNC((asserted != 0U) ? GPIO_PIN_RESET : GPIO_PIN_SET); // NSS 低有效
  softDelayUs(1);
}
static const sPlcSpiSoftCtx_t s_dacSpiSoftCtx = {
  .setSck = m450DacSck,
  .setMosi = m450DacMosi,
  .setCs = m450DacCs,
  .delayUs = 1U,
  .idleHigh = 1U
};

static const char *const s_muxSegName[4] = {
  "i2c2.mux0.ch0", "i2c2.mux0.ch1", "i2c2.mux0.ch2", "i2c2.mux0.ch3"
};
static const uint8_t s_muxSegMask[4] = {
  (uint8_t)SPLC_I2CMUX_CH0, (uint8_t)SPLC_I2CMUX_CH1,
  (uint8_t)SPLC_I2CMUX_CH2, (uint8_t)SPLC_I2CMUX_CH3
};

static void prv_m450BusInit(void){
  sPlcBus_t *i2cHw;
  uint8_t i;

  sPlcBusInit();
  i2cHw = sPlcI2cHwAdd("i2c2", &CONFIG_MBI2C_BUS, CONFIG_I2CMUX_XFER_TIMEOUT_MS);
  for(i = 0U; (i < 4U) && (i2cHw != NULL); i++){
    (void)sPlcI2cSegmentAdd(s_muxSegName[i], i2cHw, (uint8_t)CONFIG_I2CMUX_DEV_ADDR, s_muxSegMask[i]);
  }
  (void)sPlcDevRegister("pca9546", i2cHw, (uint16_t)CONFIG_I2CMUX_DEV_ADDR, NULL, NULL);
  (void)sPlcI2cSoftAdd("i2c_soft0", &s_hdcI2cSoftCtx);
  (void)sPlcDevRegister("hdc1080", sPlcBusFind("i2c_soft0"), (uint16_t)HDC1080_ADDR, NULL, NULL);
  (void)sPlcSpiSoftAdd("spi_soft0", &s_dacSpiSoftCtx);
  (void)sPlcDevRegister("dac8568", sPlcBusFind("spi_soft0"), 0U, NULL, NULL);
}
// --------------------------------------------------------------------------
// 板载 HDC1080 环境温湿度采样任务(DEF-M450-022)
// 一次读取含 20ms 转换等待, 且走软 I2C 全程 GPIO 翻转。放在独立低优先级任务里跑:
// 主业务(mainAppTask 的 sPlc 扫描)可随时抢占它; 软 I2C 的 SCL 低电平被拉长是合法的
// (I2C 没有最小时钟下限), 因此不会像放在扫描循环里忙等那样把扫描周期撑大。
// 采样结果按 0.1℃ / 0.1%RH 写入 EM_HDC1080_TEMP / EM_HDC1080_HUMIDITY。
static const osThreadAttr_t s_hdc1080TaskAttr = {
  .name = "hdc1080",
  .stack_size = 1024U,//软 I2C 读无深调用, 1KB; 任务走 heap, 不宜占太多(configTOTAL_HEAP_SIZE=38912)
  .priority = osPriorityLow
};

static void sPlcHdc1080Task(void *argument){
  int16_t temp = 0;
  int16_t humi = 0;
  uint8_t ready = 0;
  uint8_t failCount = 0;

  (void)argument;
  osDelay(CONFIG_HDC1080_BOOT_DELAY_MS);//等上电与 I2C 上拉稳定
  for(;;){
    if(ready == 0){
      if(hdc1080_init() == 0){
        ready = 1;
      }
      else{//未应答: 不写 EM(避免把 0 当真实温湿度), 5s 后重试
        osDelay(5000);
        continue;
      }
    }
    if(hdc1080_readValid(&temp, &humi) != 0){
      NVRAM0[EM_HDC1080_TEMP] = temp;
      NVRAM0[EM_HDC1080_HUMIDITY] = humi;
      failCount = 0;
    }
    else if(++failCount >= 5){//连续失败: 重新初始化一次, 防止总线被拉死后再也不恢复
      ready = 0;
      failCount = 0;
    }
    osDelay(CONFIG_HDC1080_PERIOD_MS);
  }
}
// --------------------------------------------------------------------------
void sPlcPortInit(void){
  prv_m450BusInit();
  sPlcDacInit();
  sPlcAdcInit();
  sPlcInputInit();
  sPlcOutputInit();
  epromInit();
  dac8568_Init();
  sPlcI2cMuxInit();
  sPlcI2cMuxSelectChannel(SPLC_I2CMUX_CH0);
  hdc1080_init();
#if (CONFIG_HDC1080_ENABLE == 1)
  (void)osThreadNew(sPlcHdc1080Task, NULL, &s_hdc1080TaskAttr);
#endif



}
