// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcDiskPort.c - G5_TRI_A1_20260915 U 盘介质端口适配
// 只负责 USBH MSC 在位检测、共享卷挂载重试与卷根路径; DOS 命令语义在 sPlcDisk.c
#include "sPlcDiskPort.h"
#include "fatfs.h"
#include "treatmentCsv.h"
#include "AppConfig.h"
#include "FreeRTOS.h"
#include "task.h"

// U 盘在位且 MSC 单元就绪
uint8_t sPlcDiskPortPresent(void){
  return treatmentUsbDiskPresent();
}

// 挂载共享卷(枚举偶发慢, 重试 3 次); 不卸载, 由 fatfs.c 统一管理
FRESULT sPlcDiskPortMount(void){
  FRESULT fr = FR_INT_ERR;
  uint8_t retry;

  for(retry = 0U; retry < 3U; retry++){
    fr = USBH_FatFsMount();
    if(fr == FR_OK){
      break;
    }
    vTaskDelay(pdMS_TO_TICKS(500));
  }
  return fr;
}

// 共享卷不随命令卸载
void sPlcDiskPortUnmount(void){
}

// 共享卷根路径
const char *sPlcDiskPortRoot(void){
  return FATFS_ROOT;
}
