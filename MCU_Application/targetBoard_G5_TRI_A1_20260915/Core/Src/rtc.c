/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    rtc.c
  * @brief   This file provides code for the configuration
  *          of the RTC instances.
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
#include "rtc.h"

/* USER CODE BEGIN 0 */
#include "stdio.h"//printf: 时钟降级/失败告警走调试串口
#include "sPlc.h"//RtcInitTimeDefault(): 备份域掉电时用固件构建时刻初始化RTC
// RTC 时钟源兜底(2026-12-25): 配置失败不再 Error_Handler(整机死循环), 而是换备用源,
// 两个源都配不上只标记"RTC 不走时", 时间功能失效但治疗流程照常。
// 口径与 sPlcRtc.c 的 RtcClock* 状态配套, 见 AI_RULES 24.2 与缺陷台账 DEF-RTC-001。
// LSI(32kHz 内部 RC)起振等待上限(ms): LSI 典型 40us 即稳, 给足余量
#define RTC_LSI_START_TIMEOUT_MS   100U

// 选 LSI 作 RTC 源之前必须先把 LSI 打开并等稳定: LSI 不归备份域管, 每次上电都要重新拉。
// 漏了这一步 RTC 收不到 RTCCLK, HAL_RTC_Init 会一直等 INITF 超时, 表现为 RTC 直接
// DOWN(时间不走), 比精度差严重得多。
static uint8_t prvRtcLsiStart(void)
{
  uint32_t tickstart;

  SET_BIT(RCC->CSR, RCC_CSR_LSION);
  tickstart = HAL_GetTick();
  while((RCC->CSR & RCC_CSR_LSIRDY) == 0U)
  {
    if((HAL_GetTick() - tickstart) > RTC_LSI_START_TIMEOUT_MS)
    {
      return 0U;
    }
  }
  return 1U;
}

// 文件作用域的备份域访问(与 MX_RTC_Init 内的同名宏取同一地址, 便于在 USER CODE 0 里判"已在走时")
#define RTC_VALID_FLAG_RUN     0x52544346U
#define RTC_FLAG_BKP_IDX_RUN   19U
#define RTC_BKP_RUN_(idx)      (*(__IO uint32_t *)((uint32_t)&(RTC->BKP0R) + (((uint32_t)(idx)) << 2)))

static uint8_t prvRtcClockCfg(uint32_t src)
{
  RCC_PeriphCLKInitTypeDef c = {0};
  c.PeriphClockSelection = RCC_PERIPHCLK_RTC;
  c.RTCClockSelection = src;
  if((src == RCC_RTCCLKSOURCE_LSI) && (prvRtcLsiStart() == 0U))
  {
    return 0U;//LSI 都起不来就不用指望 RTC 了, 交给上层换源/标记
  }
  return (HAL_RCCEx_PeriphCLKConfig(&c) == HAL_OK) ? 1U : 0U;
}

// RTC 是否已在走时: 备份域魔法字有效且 BDCR 已选源(有 RTCCLK)。
// 这一支只读不写: 改 RTCSEL 必须复位备份域, 会让秒计数跳变(2026-12-25, DEF-RTC-003)。
static uint8_t prvRtcClockRunning(void)
{
  return ((READ_REG(RTC_BKP_RUN_(RTC_FLAG_BKP_IDX_RUN)) == RTC_VALID_FLAG_RUN) &&
          (READ_BIT(RCC->BDCR, RCC_BDCR_RTCSEL) != 0U)) ? 1U : 0U;
}

// 先按当前判定(默认 LSE)选源; 失败换另一个源; 都失败才判 RTC 不可用
static void prvRtcClockSourceApply(void)
{
  uint32_t first = (RtcClockIsLsi() != 0U) ? RCC_RTCCLKSOURCE_LSI : RCC_RTCCLKSOURCE_LSE;
  uint32_t alt   = (RtcClockIsLsi() != 0U) ? RCC_RTCCLKSOURCE_LSE : RCC_RTCCLKSOURCE_LSI;

  if(prvRtcClockCfg(first) == 0U)
  {
    if(prvRtcClockCfg(alt) == 0U)
    {
      RtcClockSetHwReady(0U);//两个源都配不上: RTC 不走时, 整机继续
      return;
    }
    if(alt == RCC_RTCCLKSOURCE_LSI)
    {
      RtcClockMarkLseFailed();//LSE 配不上, 已退 32kHz LSI
    }
  }
  //换源会复位备份域(BDCR 只能在复位后改), 降级记忆要补写回去
  RtcClockPersistState();
  RtcClockSetHwReady(1U);
}
/* USER CODE END 0 */

RTC_HandleTypeDef hrtc;

/* RTC init function */
void MX_RTC_Init(void)
{

  /* USER CODE BEGIN RTC_Init 0 */
  //RTC/BKSRAM备份域有效标志(与sPlcRtc.c一致)
  #define RTC_VALID_FLAG_    0x52544346U
  #define RTC_FLAG_BKP_REG_  RTC_BKP_DR19
  //STM32F4备份寄存器为BKP0R~BKP19R独立成员(无BKPxR数组),按BKP0R基址+4*索引访问
  #define RTC_BKP_REG_(idx)  (*(__IO uint32_t *)((uint32_t)&(RTC->BKP0R) + (((uint32_t)(idx)) << 2)))
  //先解除备份域写保护并使能BKPSRAM接口时钟(BK 2K区块映射硬件BKSRAM 4K)
  __HAL_RCC_PWR_CLK_ENABLE();
  HAL_PWR_EnableBkUpAccess();
  __HAL_RCC_BKPSRAM_CLK_ENABLE();

  /* USER CODE END RTC_Init 0 */

  RTC_TimeTypeDef sTime = {0};
  RTC_DateTypeDef sDate = {0};

  /* USER CODE BEGIN RTC_Init 1 */
  //时钟源与预分频必须同源: LSE 32768Hz -> 127/255(=32768), LSI 约 32kHz -> 127/249(=32000)
  //否则改走 LSI 后 RTC 每天会慢约 35 分钟(32768/32000 = 1.024)
  //已在走时(魔法字有效 + BDCR 已选源)的机器: 不动 BDCR, 只按硬件实际源同步内存状态。
  //切源必须复位备份域, 会让秒计数跳变/丢时间; 只有本来就要重设时间的初始化路径才允许选源(2026-12-25, DEF-RTC-003)
  if(prvRtcClockRunning() != 0U)
  {
    RtcClockAdoptSource(((RCC->BDCR & RCC_BDCR_RTCSEL_1) != 0U) ? 1U : 0U);
    RtcClockSetHwReady(1U);
  }
  else
  {
    prvRtcClockSourceApply();
  }
  /* USER CODE END RTC_Init 1 */

  /** Initialize RTC Only
  */
  hrtc.Instance = RTC;
  hrtc.Init.HourFormat = RTC_HOURFORMAT_24;
  hrtc.Init.AsynchPrediv = 127;
  //(127+1)*(249+1)=32000 对准 LSI, (127+1)*(255+1)=32768 对准 LSE
  hrtc.Init.SynchPrediv = (RtcClockIsLsi() != 0U) ? 249U : 255U;
  hrtc.Init.OutPut = RTC_OUTPUT_DISABLE;
  hrtc.Init.OutPutPolarity = RTC_OUTPUT_POLARITY_HIGH;
  hrtc.Init.OutPutType = RTC_OUTPUT_TYPE_OPENDRAIN;
  if (HAL_RTC_Init(&hrtc) != HAL_OK)
  {
    //RTC 起不来只丢时间功能, 不许把整机停掉(音/光/治疗/屏 均不依赖 RTC 才可动作)
    RtcClockSetHwReady(0U);
    printf("WARN rtc: HAL_RTC_Init failed, time keeping disabled\n");
    return;
  }

  /* USER CODE BEGIN Check_RTC_BKUP */
  //掉电检测:备份寄存器魔法字有效说明RTC已在走时,跳过时间写入
  //(解决RTC/BKSRAM电池掉电后再次启动初始化RTC模块锁死,并保留已有时间)
  if(READ_REG(RTC_BKP_REG_(RTC_FLAG_BKP_REG_)) == RTC_VALID_FLAG_){
    return;
  }
  //备份域掉电(电池丢失/首次上电): 通知开机流程先进入时间设置页GDDC_PAGE_TIME_INPUT
  RtcMarkBackupLostAtBoot();

  /* USER CODE END Check_RTC_BKUP */

  /** Initialize RTC and set the Time and Date
  */
  sTime.Hours = 0x0;
  sTime.Minutes = 0x0;
  sTime.Seconds = 0x0;
  sTime.DayLightSaving = RTC_DAYLIGHTSAVING_NONE;
  sTime.StoreOperation = RTC_STOREOPERATION_RESET;
  if (HAL_RTC_SetTime(&hrtc, &sTime, RTC_FORMAT_BCD) != HAL_OK)
  {
    RtcClockSetHwReady(0U);//写不进时间只丢时间功能, 不死机
    return;
  }
  sDate.WeekDay = RTC_WEEKDAY_MONDAY;
  sDate.Month = RTC_MONTH_JANUARY;
  sDate.Date = 0x1;
  sDate.Year = 0x0;

  if (HAL_RTC_SetDate(&hrtc, &sDate, RTC_FORMAT_BCD) != HAL_OK)
  {
    RtcClockSetHwReady(0U);
    return;
  }
  /* USER CODE BEGIN RTC_Init 2 */
  //用固件构建时刻覆盖上面的CubeMX固定日期(2020-01-01): 之后不再依赖CubeMX的时间设置
  RtcInitTimeDefault();
  //首次初始化完成,写入RTC有效标志(备份域掉电后该标志被清空,下次上电重新初始化)
  WRITE_REG(RTC_BKP_REG_(RTC_FLAG_BKP_REG_), RTC_VALID_FLAG_);

  /* USER CODE END RTC_Init 2 */

}

void HAL_RTC_MspInit(RTC_HandleTypeDef* rtcHandle)
{

  RCC_PeriphCLKInitTypeDef PeriphClkInitStruct = {0};
  if(rtcHandle->Instance==RTC)
  {
  /* USER CODE BEGIN RTC_MspInit 0 */

  /* USER CODE END RTC_MspInit 0 */

  /** Initializes the peripherals clock
  */
    PeriphClkInitStruct.PeriphClockSelection = RCC_PERIPHCLK_RTC;
    //时钟源由 prvRtcClockSourceApply() 在 MX_RTC_Init 里先定好(含 LSE→LSI 降级),
    //这里只按同一判定重放一次; 源相同不会触发备份域复位, 时间不受影响。
    PeriphClkInitStruct.RTCClockSelection = (RtcClockIsLsi() != 0U) ?
                                            RCC_RTCCLKSOURCE_LSI : RCC_RTCCLKSOURCE_LSE;
    if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInitStruct) != HAL_OK)
    {
      RtcClockSetHwReady(0U);//配置失败不再 Error_Handler: 时间功能失效, 整机照常
    }

    /* RTC clock enable */
    __HAL_RCC_RTC_ENABLE();
  /* USER CODE BEGIN RTC_MspInit 1 */

  /* USER CODE END RTC_MspInit 1 */
  }
}

void HAL_RTC_MspDeInit(RTC_HandleTypeDef* rtcHandle)
{

  if(rtcHandle->Instance==RTC)
  {
  /* USER CODE BEGIN RTC_MspDeInit 0 */

  /* USER CODE END RTC_MspDeInit 0 */
    /* Peripheral clock disable */
    __HAL_RCC_RTC_DISABLE();
  /* USER CODE BEGIN RTC_MspDeInit 1 */

  /* USER CODE END RTC_MspDeInit 1 */
  }
}

/* USER CODE BEGIN 1 */

/* USER CODE END 1 */

