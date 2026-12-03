/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file            : usb_host.c
  * @version         : v1.0_Cube
  * @brief           : This file implements the USB Host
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

/* Includes ------------------------------------------------------------------*/

#include "usb_host.h"
#include "usbh_core.h"
#include "usbh_audio.h"
#include "usbh_cdc.h"
#include "usbh_msc.h"
#include "usbh_hid.h"
#include "usbh_mtp.h"

/* USER CODE BEGIN Includes */
#include "fatfs.h"
#include "sPlc.h"
/* USER CODE END Includes */

/* USER CODE BEGIN PV */
/* Private variables ---------------------------------------------------------*/

/* USER CODE END PV */

/* USER CODE BEGIN PFP */
/* Private function prototypes -----------------------------------------------*/

/* USER CODE END PFP */

/* USB Host core handle declaration */
USBH_HandleTypeDef hUsbHostHS;
USBH_HandleTypeDef hUsbHostFS;
ApplicationTypeDef Appli_state = APPLICATION_IDLE;

/*
 * -- Insert your variables declaration here --
 */
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/*
 * user callback declaration
 */
static void USBH_UserProcess1(USBH_HandleTypeDef *phost, uint8_t id);
static void USBH_UserProcess2(USBH_HandleTypeDef *phost, uint8_t id);

/*
 * -- Insert your external function declaration here --
 */
/* USER CODE BEGIN 1 */
#if defined(CONFIG_WFSWITCH_EXPERIMENTAL) && (CONFIG_WFSWITCH_EXPERIMENTAL == 1)
extern void USBH_WfswInstall(void);//experimental WFSW: override HID class callbacks at runtime
#endif
/* USER CODE END 1 */

/**
  * Init USB host library, add supported class and start the library
  * @retval None
  */
void MX_USB_HOST_Init(void)
{
  /* USER CODE BEGIN USB_HOST_Init_PreTreatment */
#if defined(CONFIG_WFSWITCH_EXPERIMENTAL) && (CONFIG_WFSWITCH_EXPERIMENTAL == 1)
  USBH_WfswInstall();
#endif
  /* USER CODE END USB_HOST_Init_PreTreatment */

  /* Init host Library, add supported class and start the library. */
  if (USBH_Init(&hUsbHostHS, USBH_UserProcess1, HOST_HS) != USBH_OK)
  {
    Error_Handler();
  }
  if (USBH_RegisterClass(&hUsbHostHS, USBH_AUDIO_CLASS) != USBH_OK)
  {
    Error_Handler();
  }
  if (USBH_RegisterClass(&hUsbHostHS, USBH_CDC_CLASS) != USBH_OK)
  {
    Error_Handler();
  }
  if (USBH_RegisterClass(&hUsbHostHS, USBH_MSC_CLASS) != USBH_OK)
  {
    Error_Handler();
  }
  if (USBH_RegisterClass(&hUsbHostHS, USBH_HID_CLASS) != USBH_OK)
  {
    Error_Handler();
  }
  if (USBH_RegisterClass(&hUsbHostHS, USBH_MTP_CLASS) != USBH_OK)
  {
    Error_Handler();
  }
  if (USBH_Start(&hUsbHostHS) != USBH_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USB_HOST_Init_PreTreatment */

  /* USER CODE END USB_HOST_Init_PreTreatment */

  /* Init host Library, add supported class and start the library. */
  if (USBH_Init(&hUsbHostFS, USBH_UserProcess2, HOST_FS) != USBH_OK)
  {
    Error_Handler();
  }
  if (USBH_RegisterClass(&hUsbHostFS, USBH_AUDIO_CLASS) != USBH_OK)
  {
    Error_Handler();
  }
  if (USBH_RegisterClass(&hUsbHostFS, USBH_CDC_CLASS) != USBH_OK)
  {
    Error_Handler();
  }
  if (USBH_RegisterClass(&hUsbHostFS, USBH_MSC_CLASS) != USBH_OK)
  {
    Error_Handler();
  }
  if (USBH_RegisterClass(&hUsbHostFS, USBH_HID_CLASS) != USBH_OK)
  {
    Error_Handler();
  }
  if (USBH_RegisterClass(&hUsbHostFS, USBH_MTP_CLASS) != USBH_OK)
  {
    Error_Handler();
  }
  if (USBH_Start(&hUsbHostFS) != USBH_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USB_HOST_Init_PostTreatment */

  /* USER CODE END USB_HOST_Init_PostTreatment */
}

/*
 * user callback definition
 */
static void USBH_UserProcess1  (USBH_HandleTypeDef *phost, uint8_t id)
{
  /* USER CODE BEGIN CALL_BACK_2 */
  switch(id)
  {
  case HOST_USER_SELECT_CONFIGURATION:
  break;

  case HOST_USER_DISCONNECTION:
  Appli_state = APPLICATION_DISCONNECT;
  break;

  case HOST_USER_CLASS_ACTIVE:
  Appli_state = APPLICATION_READY;
  break;

  case HOST_USER_CONNECTION:
  Appli_state = APPLICATION_START;
  break;

  default:
  break;
  }
  /* USER CODE END CALL_BACK_2 */
}

static void USBH_UserProcess2  (USBH_HandleTypeDef *phost, uint8_t id)
{
  /* USER CODE BEGIN CALL_BACK_21 */
  switch(id)
  {
  case HOST_USER_SELECT_CONFIGURATION:
  break;

  case HOST_USER_DISCONNECTION:
  USBH_FatFsInvalidate();//拔盘: 丢弃共享卷挂载缓存
  RRES(R_USB_DISK_PLUG);//拔盘: 清除U盘插入标志
  Appli_state = APPLICATION_DISCONNECT;
  break;

  case HOST_USER_CLASS_ACTIVE:
  if(phost->pActiveClass == USBH_MSC_CLASS){
    SSET(R_USB_DISK_PLUG);//U盘枚举完成: 置插入标志
  }
  else{
    RRES(R_USB_DISK_PLUG);//非U盘设备: 不置插入标志
  }
  Appli_state = APPLICATION_READY;
  break;

  case HOST_USER_CONNECTION:
  USBH_FatFsInvalidate();//换盘/重新插入: 下一次挂载强制重新枚举
  RRES(R_USB_DISK_PLUG);//设备接入但尚未枚举为U盘
  Appli_state = APPLICATION_START;
  break;

  default:
  break;
  }
  /* USER CODE END CALL_BACK_21 */
}

/**
  * @}
  */

/**
  * @}
  */


/* ---------------------------------------------------------------------------
// 板级任务标签(供 sPlcPort/sPlcMon.c 的 mon 任务表使用, DEF-PID-005)
// ST 官方 usbh_core.c 把两个 Host 实例的任务名都写死为 USBH_Queue, 监控里会出现
// 两条同名任务。本函数按 TCB 精确标注 HS/FS, 不依赖任务表枚举顺序: 枚举顺序是
// 就绪链顺序, 任务被唤醒后会排到队尾, 不能当身份判据。
// 依据: 本工程 CMSIS-RTOS2 端口里 osThreadId_t 就是 TaskHandle_t(cmsis_os2.c 直接
//       返回 xTaskCreate 的句柄), 所以可与 uxTaskGetSystemState() 给的 xHandle 直接比较。
// 返回: 1 命中(标签已写入 buf), 0 表示不是本板的 USB Host 任务。
--------------------------------------------------------------------------- */
static void prv_copyTag(char *buf, uint8_t bufLen, const char *tag){
  uint8_t i = 0U;

  if((buf == NULL) || (bufLen == 0U)){
    return;
  }
  while(((uint8_t)(i + 1U) < bufLen) && (tag[i] != '\0')){
    buf[i] = tag[i];
    i ++;
  }
  buf[i] = '\0';
}

uint8_t usbHostTaskTag(const void *tcb, char *buf, uint8_t bufLen){
  if(tcb == NULL){
    return 0U;
  }
  if(tcb == (const void *)hUsbHostHS.thread){
    prv_copyTag(buf, bufLen, "USBH_HS");
    return 1U;
  }
  if(tcb == (const void *)hUsbHostFS.thread){
    prv_copyTag(buf, bufLen, "USBH_FS");
    return 1U;
  }
  return 0U;
}
