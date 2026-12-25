/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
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
/*----------------------------------------------------------------------------
 * 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 * 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 * 请以 UTF-8 编码保存, 并在文件头保留本注释;
 * 若保存成无BOM的 UTF-8, Keil 会按 GBK 解码, 中文注释将显示为乱码。
 * 本注释位于 USER CODE Header 区, CubeMX 重新生成代码时会保留。
 *----------------------------------------------------------------------------*/
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "cmsis_os.h"
#include "adc.h"
#include "can.h"
#include "dac.h"
#include "dma.h"
#include "fatfs.h"
#include "libjpeg.h"
#include "mbedtls.h"
#include "rng.h"
#include "rtc.h"
#include "spi.h"
#include "tim.h"
#include "usart.h"
#include "usb_host.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "sPlc.h"
#include "sPlcLaserTim.h"//激光脉冲时基: 时钟/时基/NVIC 程序化配置
#include "sPlcScanTim.h"//sPLC 扫描时基: 时钟/时基/NVIC 程序化配置
#if CONFIG_BOARD_HAS_CAN
#include "sPlcCanBus.h"//CAN 外设总线主机侧服务层: 过滤器/启动/FIFO0 中断/收发
#include "sPlcCanDevMgr.h"//CAN 外设设备管理器: 枚举/绑定/心跳在线监管/能力校验
#endif
extern void sPlcTimerIsr(void);
extern void sPlcLaserTimerIsr(void);
extern void sPlcIrqPriorityInit(void);

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
//* 全局FATFS变量在main.c中定义 */
//SemaphoreHandle_t xFatfsMutex = NULL;

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
void MX_FREERTOS_Init(void);
/* USER CODE BEGIN PFP */
static void prvRtcLseInitWithFallback(void);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
// RTC 时钟源兜底(2026-12-25): 32.768kHz 只服务 RTC 走时, 起不来不许把整机判死。
// 单次起振等待预算(ms): 两次共 3s, 远小于 HAL 默认 RCC_LSE_TIMEOUT_VALUE(5s/次)。
#define RTC_LSE_START_TIMEOUT_MS   1500U

// 手动拉起 LSE 并限时等起振: 不走 HAL_RCC_OscConfig, 避免 LSE 超时把 HSE/PLL 一并判失败
static uint8_t prvRtcLseStart(uint32_t timeoutMs)
{
  uint32_t tickstart;

  __HAL_RCC_PWR_CLK_ENABLE();
  HAL_PWR_EnableBkUpAccess();//LSEON 在 BDCR 里, 必须解除备份域写保护
  SET_BIT(RCC->BDCR, RCC_BDCR_LSEON);
  tickstart = HAL_GetTick();
  while((RCC->BDCR & RCC_BDCR_LSERDY) == 0U)
  {
    if((HAL_GetTick() - tickstart) > timeoutMs)
    {
      return 0U;
    }
  }
  return 1U;
}

// LSE 起振 → 正常; 失败关-开重试一次 → 再失败降级 LSI(精度变差但整机照常治疗)
static void prvRtcLseInitWithFallback(void)
{
  if(RtcClockRememberedLsi() != 0U)
  {
    RtcClockMarkLseFailed();//上一轮已确认起不来(备份域记忆), 不再白等
    return;
  }
  if(prvRtcLseStart((uint32_t)RTC_LSE_START_TIMEOUT_MS) != 0U)
  {
    RtcClockMarkLseOk();
    return;
  }
  CLEAR_BIT(RCC->BDCR, RCC_BDCR_LSEON);//先关再开: 冷启动电源斜率慢时第二次常能起振
  if(prvRtcLseStart((uint32_t)RTC_LSE_START_TIMEOUT_MS) != 0U)
  {
    RtcClockMarkLseOk();
    return;
  }
  //两次都不振: 关掉 LSEON, 否则后面换 LSI 时 HAL 会再等一次 LSE 复振(白等 5s)
  CLEAR_BIT(RCC->BDCR, RCC_BDCR_LSEON);
  RtcClockMarkLseFailed();
}
/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */
  //RTC 时基(32.768kHz)独立起振: 失败降级 LSI, 绝不因晶振不启振而停摆
  prvRtcLseInitWithFallback();
  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_ADC1_Init();
  MX_CAN2_Init();
  MX_DAC_Init();
  MX_SPI3_Init();
  MX_TIM5_Init();
  MX_TIM8_Init();
  MX_TIM9_Init();
  MX_USART1_UART_Init();
  MX_USART3_UART_Init();
  MX_TIM4_Init();
  MX_RNG_Init();
  MX_FATFS_Init();
  MX_LIBJPEG_Init();
  MX_RTC_Init();
  /* Call PreOsInit function */
  MX_MBEDTLS_Init();
  /* USER CODE BEGIN 2 */
  if(RtcClockHwReady() == 0U){
    printf("WARN main: RTC clock unavailable (LSE/LSI both failed), time keeping disabled\n");
  }
  else if(RtcClockIsLsi() != 0U){
    printf("WARN main: LSE start failed, RTC clock degraded to LSI (time drift, please set clock)\n");
  }
  treatmentPvdInit();
  //激光脉冲时基: 自开时钟 + 自设 1ms 时基 + 自使能 NVIC, 替代原 MX_TIM7_Init()
  if(sPlcLaserTimInit() == 0U){
    printf("WARN main: laser tim init failed\n");
  }
  //sPLC 扫描时基: 自开时钟 + 自设 1ms 时基 + 自使能 NVIC, 替代原 MX_TIM14_Init()
  //(起表仍在 sPlcInit 的 sPlcTimerInit 里, 保持扫描从软逻辑初始化那一刻开始)
  if(sPlcScanTimInit() == 0U){
    printf("WARN main: splc scan tim init failed\n");
  }
  sPlcIrqPriorityInit();//统一覆盖其余外设中断优先级, 见 sPlcMisc.c
#if CONFIG_BOARD_HAS_CAN
  //CAN 外设总线(治疗仪作主机): 位定时已在 MX_CAN2_Init() 内定稿 500kbps, 这里只交接过滤器/
  //启动/FIFO0 中断; 失败不阻断启动(总线是可选通道), 由 can_bus stat 的 err 字段暴露原因
  if(sPlcCanBusInit() == 0U){
    printf("WARN main: can bus init failed, see can_bus stat\n");
  }
  //外设设备管理器: 清表并(调度器已起时)建轮询任务; 调度器未起则由 CliPort 注册时补建
  if(sPlcCanDevMgrInit() == 0U){
    printf("WARN main: can dev manager init failed\n");
  }
#endif
  /* USER CODE END 2 */

  /* Init scheduler */
  osKernelInitialize();  /* Call init function for freertos objects (in cmsis_os2.c) */
  MX_FREERTOS_Init();

  /* Start scheduler */
  osKernelStart();

  /* We should never get here as control is now taken by the scheduler */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  // !! 主时钟只配 HSE+PLL, 禁止再把 RCC_OSCILLATORTYPE_LSE 并进这次调用 !!
  // 本 HAL 的 LSE 段在 PLL 之前(RCC_OscConfig 行 389 < 459), LSE 起振超时会让整个
  // 调用返回 HAL_TIMEOUT 且 PLL 根本没配上, 结果是"32.768kHz 没起来 → 整机死循环"。
  // LSE 由 prvRtcLseInitWithFallback() 单独拉起, 失败只降级 LSI, 见 USER CODE BEGIN 0。
  // CubeMX 重新生成后若又变回 HSE|LSE, 必须按本条改回(并复核 .ioc 的 RTC 时钟源口径)。
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 25;
  RCC_OscInitStruct.PLL.PLLN = 336;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 7;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  Period elapsed callback in non blocking mode
  * @note   This function is called  when TIM13 interrupt took place, inside
  * HAL_TIM_IRQHandler(). It makes a direct call to HAL_IncTick() to increment
  * a global variable "uwTick" used as application time base.
  * @param  htim : TIM handle
  * @retval None
  */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  /* USER CODE BEGIN Callback 0 */

  /* USER CODE END Callback 0 */
  if (htim->Instance == TIM13)
  {
    HAL_IncTick();
  }
  /* USER CODE BEGIN Callback 1 */
	if(htim->Instance == CONFIG_SPLC_TIM) {
		sPlcTimerIsr();
	}
	if(htim->Instance == CONFIG_LASER_TIM){
		sPlcLaserTimerIsr();
	}

  /* USER CODE END Callback 1 */
}

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
