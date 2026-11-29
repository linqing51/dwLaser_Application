// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcUsbLock.c - U 盘业务互斥实现
// 病历导出整段持有本锁; CLI 磁盘命令每次执行前取锁, 避免导出过程中目录/文件被改动
#include "sPlcUsbLock.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

static SemaphoreHandle_t s_usbLock = NULL;

// 创建递归业务锁(同一任务可重入, 便于导出内部再调用磁盘辅助函数)
void sPlcUsbLockInit(void){
  if(s_usbLock == NULL){
    s_usbLock = xSemaphoreCreateRecursiveMutex();
    configASSERT(s_usbLock);
  }
}

// 取业务锁: timeoutMs=0 表示非阻塞尝试
uint8_t sPlcUsbLockTake(uint32_t timeoutMs){
  TickType_t ticks = pdMS_TO_TICKS(timeoutMs);

  if(s_usbLock == NULL){
    return 0U;
  }
  return (xSemaphoreTakeRecursive(s_usbLock, ticks) == pdTRUE) ? 1U : 0U;
}

// 释放业务锁
void sPlcUsbLockGive(void){
  if(s_usbLock != NULL){
    (void)xSemaphoreGiveRecursive(s_usbLock);
  }
}
