// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------

#include "sPlc.h"
#include "sPlcPort.h"
#include "cmsis_os2.h"
// --------------------------------------------------------------------------
// 板载 HDC1080 环境温湿度采样任务(DEF-M450-022)
// 一次读取含 20ms 转换等待, 且走软 I2C 全程 GPIO 翻转。放在独立低优先级任务里跑:
// 主业务(mainAppTask 的 sPlc 扫描)可随时抢占它; 软 I2C 的 SCL 低电平被拉长是合法的
// (I2C 没有最小时钟下限), 因此不会像放在扫描循环里忙等那样把扫描周期撑大。
// 采样结果按 0.1℃ / 0.1%RH 写入 EM_HDC1080_TEMP / EM_HDC1080_HUMIDITY。
static const osThreadAttr_t s_hdc1080TaskAttr = {
  .name = "hdc1080",
  .stack_size = 256U,//软 I2C 读无深调用, 1KB 足够; 任务走 heap, 不宜占太多(configTOTAL_HEAP_SIZE=38912)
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
  chipDacInit();
  chipAdcInit();
  chipInputInit();
  chipOutputInit();
  chipLaserInit();
  epromInit();
  dac8568_Init();
  pca9546_Init();
  pca9546_SelectChannel(PCA9546_CHANNEL_0);
  dac5578_Init();
  hdc1080_init();
#if (CONFIG_HDC1080_ENABLE == 1)
  (void)osThreadNew(sPlcHdc1080Task, NULL, &s_hdc1080TaskAttr);
#endif



}

