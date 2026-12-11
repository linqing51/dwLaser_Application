/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : usbh_platform.c

  * @brief          : This file implements the USB platform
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
#include "usbh_platform.h"

/* USER CODE BEGIN INCLUDE */

/* USER CODE END INCLUDE */

/**
  * @brief  Drive VBUS.
  * @param  state : VBUS state
  *          This parameter can be one of the these values:
  *           - 1 : VBUS Active
  *           - 0 : VBUS Inactive
  */
void MX_DriverVbusFS(uint8_t state)
{
  uint8_t data = state;
  /* USER CODE BEGIN PREPARE_GPIO_DATA_VBUS_FS */
  // G5 板 PB9=USB_FS_PSON 直连 U13(MT9700-N) 的 EN 脚(原理图第 7 页),
  // 该 EN 为高有效(规格书: logic high turns on), 高=VBUS 上电, 低=断电;
  // 模板里的 "Charge pump" 注释不适用于本板
  if(state == 0)
  {
    /* VBUS off: EN 拉低 */
    data = GPIO_PIN_RESET;
  }
  else
  {
    /* VBUS on: EN 拉高 */
    data = GPIO_PIN_SET;
  }
  /* USER CODE END PREPARE_GPIO_DATA_VBUS_FS */
  HAL_GPIO_WritePin(GPIOB,GPIO_PIN_9,(GPIO_PinState)data);
}

/**
  * @brief  Drive VBUS.
  * @param  state : VBUS state
  *          This parameter can be one of the these values:
  *          - 1 : VBUS Active
  *          - 0 : VBUS Inactive
  */
void MX_DriverVbusHS(uint8_t state)
{
  uint8_t data = state;
  /* USER CODE BEGIN PREPARE_GPIO_DATA_VBUS_HS */
  // G5 板 PB2=USB_HS_PSON 为高有效(与 PB9=USB_FS_PSON 同极性):
  // 实测 Host 库启动时 USBH_LL_DriverVBUS(TRUE) 让该脚为低, 无线脚踏适配器一直不上电,
  // 端口 HPRT.PCDET 恒为 0; 拉高后适配器正常枚举(VID 0x16C0/PID 0x05E2)
  if(state == 0)
  {
    /* VBUS off */
    data = GPIO_PIN_RESET;
  }
  else
  {
    /* VBUS on */
    data = GPIO_PIN_SET;
  }
  /* USER CODE END PREPARE_GPIO_DATA_VBUS_HS */
  HAL_GPIO_WritePin(GPIOB,GPIO_PIN_2,(GPIO_PinState)data);
}

