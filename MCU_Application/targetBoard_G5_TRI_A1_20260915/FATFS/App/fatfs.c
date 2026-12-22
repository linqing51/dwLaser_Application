/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file   fatfs.c
  * @brief  Code for fatfs applications
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
#include "fatfs.h"
#include "FreeRTOS.h"
#include "task.h"

uint8_t retUSBH;    /* Return value for USBH */
char USBHPath[4];   /* USBH logical drive path */
FATFS USBHFatFS;    /* File system object for USBH logical drive */
FIL USBHFile;       /* File object for USBH */

/* USER CODE BEGIN Variables */
// U盘卷全局唯一挂载状态: CLI/病历导出/固件升级共用 USBHFatFS, 只挂载一次, 不再各自卸载。
static volatile uint8_t s_usbhMounted = 0U;
static volatile uint8_t s_usbhMountBusy = 0U;
static volatile uint32_t s_usbhGeneration = 0U;
/* USER CODE END Variables */

void MX_FATFS_Init(void)
{
  /*## FatFS: Link the USBH driver ###########################*/
  retUSBH = FATFS_LinkDriver(&USBH_Driver, USBHPath);

  /* USER CODE BEGIN Init */
  /* additional user code for init */
  /* USER CODE END Init */
}

/**
  * @brief  Gets Time from RTC
  * @param  None
  * @retval Time in DWORD
  */
DWORD get_fattime(void)
{
  /* USER CODE BEGIN get_fattime */
  return 0;
  /* USER CODE END get_fattime */
}

/* USER CODE BEGIN Application */
// 确保 U 盘卷已挂载: 首次调用挂载, 之后直接复用同一 FATFS 对象。
// 挂载标记用临界区保护, 避免 CLI 与病历导出同时首次挂载同一卷。
FRESULT USBH_FatFsMount(void){
  FRESULT fr;
  uint32_t gen;
  TickType_t start = xTaskGetTickCount();

  for(;;){
    taskENTER_CRITICAL();
    if(s_usbhMounted != 0U){
      taskEXIT_CRITICAL();
      return FR_OK;
    }
    if(s_usbhMountBusy == 0U){
      s_usbhMountBusy = 1U;
      gen = s_usbhGeneration;
      taskEXIT_CRITICAL();
      break;
    }
    taskEXIT_CRITICAL();
    if((xTaskGetTickCount() - start) > pdMS_TO_TICKS(20000)){//另一任务挂载卡死/长时间占用: 有界退出, 不永久等锁
      return FR_NOT_READY;
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }

  fr = f_mount(&USBHFatFS, (const TCHAR*)USBHPath, 1);
  taskENTER_CRITICAL();
  s_usbhMountBusy = 0U;
  if(gen != s_usbhGeneration){
    // 挂载期间发生拔插: 本次结果作废, 由调用方重新检测介质并重试
    s_usbhMounted = 0U;
    fr = FR_NOT_READY;
  }
  else{
    s_usbhMounted = (fr == FR_OK) ? 1U : 0U;
  }
  taskEXIT_CRITICAL();
  return fr;
}

// 拔插失效: USB 断开/重新接入时丢弃挂载缓存, 下次挂载强制重新枚举
void USBH_FatFsInvalidate(void){
  taskENTER_CRITICAL();
  s_usbhGeneration++;
  s_usbhMounted = 0U;
  taskEXIT_CRITICAL();
}

// 强制重挂载同一卷: 仅用于固件升级等独占流程(切换USB供电后FATFS缓存需刷新)
// 必须走与 Mount/Invalidate 相同的 busy+generation 协议(审计 BA-01):
// 直接 f_mount(...,1) 既不置 busy、也不记 generation, 拔盘回调若在 f_mount 返回前失效,
// 本函数会把 s_usbhMounted 再写回 1, 之后 Mount 命中缓存继续使用已拔出的卷。
FRESULT USBH_FatFsRemount(void){
  USBH_FatFsInvalidate();   //丢弃挂载缓存并 generation++, 下一次 Mount 必重新枚举
  return USBH_FatFsMount(); //复用 busy/generation 互斥与 20 s 有界等待
}
/* USER CODE END Application */
