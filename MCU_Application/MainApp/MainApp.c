// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "MainApp.h"
#include "FreeRTOS.h"
#include "task.h"
#include "sPlcWatchdog.h"
// ***************************************************************************
void StartMainAppTask(void *argument){
  sPlcInit();
  while(1){
    sPlcProcessStart();
    if(LD(SPCOIL_START_UP)){//
      dcHmiLoopInit();
    }
    dcHmiLoop();
    sPlcProcessEnd();
    hmiUartErrorReset();
    sPlcWatchdogFeed();//喂狗点: 主业务每轮一次(见 sPlcWatchdog.c), 主循环停摆即复位
    // 每轮让出至少 1 个 tick(按 tick 计, 不按毫秒换算, 避免低 tick 率下算成 0 而不让出)
    vTaskDelay(1);
  }
}



