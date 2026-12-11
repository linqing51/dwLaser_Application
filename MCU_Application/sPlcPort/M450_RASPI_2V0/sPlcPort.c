// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------

#include "sPlc.h"
#include "sPlcPort.h"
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

  SET_FAN6_SPEED(10);
  SET_FAN7_SPEED(10);

}

