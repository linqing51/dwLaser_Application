// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcCliPort.c - G5_TRI_A1_20260915 板级 CLI 端口适配
// 职责: 调试串口(CONFIG_DEBUG_UART)中断接收、字符队列、板级硬件命令
// 产品级命令(EPROM/RTC/BKRAM)与磁盘命令在 sPlcPort/sPlcCli.c、sPlcDisk.c
#include "cliPort.h"
#include "cli_console.h"
#include "sPlcCli.h"
#include "sPlcUsbLock.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "timers.h"
#include "FreeRTOS_CLI.h"
#include "sPlc.h"
#include "dac.h"
#include "adc.h"
#include "rtc.h"
#include "tim.h"
#include "tempCtrLoop.h"
#include "hmiDriver.h"
#include <stdarg.h>

// 中断->任务字符队列与单字节接收缓冲(由 HAL 写入)
static QueueHandle_t s_cliRxQueue = NULL;
static uint8_t s_cliUartRxDat;
// MCU 复位延时定时器: 先让CLI把确认信息发完, 再复位
static TimerHandle_t s_resetMcuTimer = NULL;

// 板级硬件命令前向声明
static BaseType_t prvLedCtrlCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString);
static BaseType_t prvDacSetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString);
static BaseType_t prvFanInfoCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString);
static BaseType_t prvResetMcuCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                     const char *pcCommandString);
static BaseType_t prvResetHmiCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                     const char *pcCommandString);
static void prvResetMcuTimerCallback(TimerHandle_t xTimer);

// 板级命令表(仅直接操作本板外设)
static const CLI_Command_Definition_t s_cliCommands[] = {
  {
    "led_ctrl",
    "\r\nled_ctrl <on|off>:\r\n Controls the LED state (on/off)\r\n",
    prvLedCtrlCommand,
    1
  },
  {
    "dac_set",
    "\r\ndac_set <channel> <value>:\r\n Writes a physical DAC channel (1/2/8), value 0-4095\r\n",
    prvDacSetCommand,
    2
  },
  {
    "fan_info",
    "\r\nfan_info:\r\n Shows FAN0 measured RPM, PWM duty and control mode\r\n",
    prvFanInfoCommand,
    0
  },
  {
    "reset_mcu",
    "\r\nreset_mcu:\r\n Resets the MCU after a 100 ms delay\r\n",
    prvResetMcuCommand,
    0
  },
  {
    "reset_hmi",
    "\r\nreset_hmi:\r\n Sends the GDDC HMI reboot command\r\n",
    prvResetHmiCommand,
    0
  }
};

// run-time-stats 统计时钟初始化: TIM2 32位自由计数, 20kHz(为 tick 1kHz 的 20 倍)
void vCliPortInitRunTimeStatsTimer(void){
  __HAL_RCC_TIM2_CLK_ENABLE();
  TIM2->PSC = 4199;                 // 84MHz / 4200 = 20kHz
  TIM2->ARR = 0xFFFFFFFFUL;
  TIM2->EGR = TIM_EGR_UG;           // 立即装载PSC/ARR, 避免首个更新周期前按84MHz计数
  TIM2->SR = 0;
  TIM2->CNT = 0;
  TIM2->CR1 |= TIM_CR1_CEN;         // 启动自由计数
}

// run-time-stats 读取当前计数值
uint32_t ulCliPortGetRunTimeCounter(void){
  return TIM2->CNT;
}

// trace 符号(Percepio 未集成, 命令流程可运行; start 时明确提示未真正录制)
void vTraceStart(void){
  printf("Percepio trace recorder not integrated, no data is recorded.\r\n");
}
void vTraceStop(void){
}
void vTraceClear(void){
}

// 调试串口接收完成 ISR 入口: 由 HAL_UART_RxCpltCallback 按实例分发调用
void CliPortRxFromISR(void){
  BaseType_t xHigherPriorityTaskWoken = pdFALSE;

  // 队列满时直接丢弃该字符(人打字远慢于处理), 不阻塞中断
  (void)xQueueSendFromISR(s_cliRxQueue, &s_cliUartRxDat, &xHigherPriorityTaskWoken);
  // 重新挂起下一字节中断接收
  HAL_UART_Receive_IT(&CONFIG_DEBUG_UART, &s_cliUartRxDat, 1);
  portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

// 调试串口错误 ISR 入口: 由 HAL_UART_ErrorCallback 按实例分发调用
void CliPortErrorFromISR(void){
  // 出错后重新挂起接收, 避免 RxState 停在 BUSY 导致后续中断丢失
  HAL_UART_Receive_IT(&CONFIG_DEBUG_UART, &s_cliUartRxDat, 1);
}

// 初始化板级移植: 队列、板级命令、产品级命令、首次中断接收
void CliPortInit(void){
  size_t cnt = sizeof(s_cliCommands) / sizeof(CLI_Command_Definition_t);
  size_t i;

  // 创建中断->任务字符队列(必须在启动中断接收前完成)
  s_cliRxQueue = xQueueCreate(CONFIG_CLI_RX_QUEUE_LEN, sizeof(char));
  configASSERT(s_cliRxQueue);

  // MCU 复位延时定时器: 100ms 单次, 先让CLI回应发完
  s_resetMcuTimer = xTimerCreate("mcuRst", pdMS_TO_TICKS(100), pdFALSE, NULL,
                                 prvResetMcuTimerCallback);

  // U 盘业务互斥锁供病历导出与磁盘命令共用
  sPlcUsbLockInit();

  // 注册本板硬件命令
  for(i = 0; i < cnt; i++){
    CliRegisterCommand(&s_cliCommands[i]);
  }

  // 注册产品级通用命令与 U 盘磁盘命令
  CliProductInit();

  // 启动首次中断接收(USART3 已在 main 阶段完成初始化)
  s_cliUartRxDat = 0;
  HAL_UART_Receive_IT(&CONFIG_DEBUG_UART, &s_cliUartRxDat, 1);
}

// 任务上下文: 永久阻塞等待并返回一个字符
char CliPortGetChar(void){
  char cRxedChar = 0;

  (void)xQueueReceive(s_cliRxQueue, &cRxedChar, portMAX_DELAY);
  return cRxedChar;
}

// 工具: 将非 null 结尾的参数复制并转为整数
static int prvParamToInt(const char *pcParam, BaseType_t xLen){
  char buf[16];

  if(xLen >= (BaseType_t)sizeof(buf)){
    xLen = (BaseType_t)sizeof(buf) - 1;
  }
  memcpy(buf, pcParam, (size_t)xLen);
  buf[xLen] = 0;
  return atoi(buf);
}

// led_ctrl 命令实现: 解析参数并控制蓝色 LED
static BaseType_t prvLedCtrlCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString){
  const char *pcParameter;
  BaseType_t xParameterStringLength;

  (void)xWriteBufferLen;
  pcParameter = FreeRTOS_CLIGetParameter(pcCommandString, 1, &xParameterStringLength);
  configASSERT(pcParameter);

  if(strncmp(pcParameter, "on", xParameterStringLength) == 0){
    sprintf(pcWriteBuffer, "LED turned on\r\n");
    SET_BLUE_LED_ON;
  }
  else if(strncmp(pcParameter, "off", xParameterStringLength) == 0){
    sprintf(pcWriteBuffer, "LED turned off\r\n");
    SET_BLUE_LED_OFF;
  }
  else{
    sprintf(pcWriteBuffer, "Invalid parameter. Usage: led_ctrl <on|off>\r\n");
  }

  return pdFALSE;
}

// dac_set 命令实现: 直接写物理 DAC 通道
static BaseType_t prvDacSetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString){
  const char *pcCh, *pcVal;
  BaseType_t xChLen, xValLen;
  int channel, value;

  (void)xWriteBufferLen;
  pcCh = FreeRTOS_CLIGetParameter(pcCommandString, 1, &xChLen);
  pcVal = FreeRTOS_CLIGetParameter(pcCommandString, 2, &xValLen);
  configASSERT(pcCh);
  configASSERT(pcVal);

  channel = prvParamToInt(pcCh, xChLen);
  value = prvParamToInt(pcVal, xValLen);

  if((value < 0) || (value > 4095)){
    sprintf(pcWriteBuffer, "Value out of range (0-4095).\r\n");
    return pdFALSE;
  }

  switch(channel){
    case 1:
      HAL_DAC_SetValue(&hdac, DAC_CHANNEL_1, DAC_ALIGN_12B_R, (uint32_t)value);
      break;
    case 2:
      HAL_DAC_SetValue(&hdac, DAC_CHANNEL_2, DAC_ALIGN_12B_R, (uint32_t)value);
      break;
    case 8:
      __HAL_TIM_SET_COMPARE(&htim9, TIM_CHANNEL_2, (uint32_t)value);
      break;
    default:
      sprintf(pcWriteBuffer, "Unsupported channel. Physical channels: 1, 2, 8\r\n");
      return pdFALSE;
  }

  sprintf(pcWriteBuffer, "DAC channel %d set to %d.\r\n", channel, value);
  return pdFALSE;
}

// fan_info 命令实现: 读取 FAN0 实测转速与当前 PWM 占空比
static BaseType_t prvFanInfoCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString){
#if CONFIG_FAN_CLOSED_LOOP
  const char *modeText = "closed-loop";
#else
  const char *modeText = "open-loop";
#endif

  (void)xWriteBufferLen;
  (void)pcCommandString;

#if CONFIG_FAN_CLOSED_LOOP
  sprintf(pcWriteBuffer,
          "FAN0: rpm=%u duty=%d target_rpm=%u target_duty=%u valid=%u mode=%s\r\n",
          (unsigned int)getFanRpm(FAN_CH0),
          (int)getFanSpeed(FAN_CH0),
          (unsigned int)AutoFan0.target_rpm,
          (unsigned int)AutoFan0.target_speed,
          (unsigned int)AutoFan0.feedback_valid,
          modeText);
#else
  sprintf(pcWriteBuffer,
          "FAN0: rpm=%u duty=%d pulses/rev=%u mode=%s\r\n",
          (unsigned int)getFanRpm(FAN_CH0),
          (int)getFanSpeed(FAN_CH0),
          (unsigned int)CONFIG_FAN0_FG_PULSES_PER_REV,
          modeText);
#endif
  return pdFALSE;
}

// 复位定时器回调: 输出已经发完后执行整片 MCU 复位
static void prvResetMcuTimerCallback(TimerHandle_t xTimer){
  (void)xTimer;
  NVIC_SystemReset();
}

// reset_mcu: 延时100ms复位, 避免确认信息还没从调试串口发完就掉电重启
static BaseType_t prvResetMcuCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                     const char *pcCommandString){
  (void)pcCommandString;

  if(s_resetMcuTimer == NULL){
    snprintf(pcWriteBuffer, xWriteBufferLen, "reset_mcu: timer unavailable\r\n");
    return pdFALSE;
  }
  if(xTimerStart(s_resetMcuTimer, 0) != pdPASS){
    snprintf(pcWriteBuffer, xWriteBufferLen, "reset_mcu: failed to schedule reset\r\n");
    return pdFALSE;
  }

  snprintf(pcWriteBuffer, xWriteBufferLen,
           "MCU reset scheduled in 100 ms...\r\n");
  return pdFALSE;
}

// reset_hmi: 发送大彩屏重启命令(EE 07 35 5A 53 A5), 屏会自行重启
static BaseType_t prvResetHmiCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                     const char *pcCommandString){
  (void)pcCommandString;

  resetGddcHmi();
  snprintf(pcWriteBuffer, xWriteBufferLen,
           "HMI reboot command sent (EE 07 35 5A 53 A5).\r\n");
  return pdFALSE;
}

// system_info 板级扩展: 在通用系统信息后追加本板 EPROM/TIM/DAC/ADC/RTC/HMI
// 输出受 FreeRTOS CLI 1024B 缓冲限制, 以下各段均采用紧凑单行格式
static size_t prvSysInfoAppend(char *pcWriteBuffer, size_t xWriteBufferLen,
                               size_t xUsed, const char *pcFormat, ...){
  va_list xArgs;
  int iRet;

  if(xUsed >= xWriteBufferLen){
    return xUsed;
  }

  va_start(xArgs, pcFormat);
  iRet = vsnprintf(pcWriteBuffer + xUsed, xWriteBufferLen - xUsed, pcFormat, xArgs);
  va_end(xArgs);

  if(iRet < 0){
    return xUsed;
  }
  if((size_t)iRet >= (xWriteBufferLen - xUsed)){
    return xWriteBufferLen - 1U;
  }
  return xUsed + (size_t)iRet;
}

// 单个定时器信息: name 运行状态 用途 时钟 PSC ARR CNT 计数频率
static size_t prvSysInfoAppendTim(char *pcWriteBuffer, size_t xWriteBufferLen,
                                  size_t xUsed, const char *pcName, const char *pcRole,
                                  TIM_TypeDef *pTim, uint32_t psc, uint32_t arr,
                                  uint32_t timClkHz){
  uint32_t freq;
  const char *pcOn = ((pTim->CR1 & TIM_CR1_CEN) != 0U) ? "ON" : "OFF";

  if(arr == 0U){
    freq = timClkHz / (psc + 1U);
  }
  else{
    freq = timClkHz / ((psc + 1U) * (arr + 1U));
  }

  if(arr == 0U){
    if(freq >= 1000U){
      return prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                              "%s %s %s %luM P%lu A- C%lu %luk\r\n",
                              pcName, pcOn, pcRole, (unsigned long)(timClkHz / 1000000UL),
                              (unsigned long)psc, (unsigned long)pTim->CNT,
                              (unsigned long)(freq / 1000U));
    }
    return prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                            "%s %s %s %luM P%lu A- C%lu %luHz\r\n",
                            pcName, pcOn, pcRole, (unsigned long)(timClkHz / 1000000UL),
                            (unsigned long)psc, (unsigned long)pTim->CNT,
                            (unsigned long)freq);
  }

  if(freq >= 1000U){
    return prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                            "%s %s %s %luM P%lu A%lu C%lu %luk\r\n",
                            pcName, pcOn, pcRole, (unsigned long)(timClkHz / 1000000UL),
                            (unsigned long)psc, (unsigned long)arr,
                            (unsigned long)pTim->CNT, (unsigned long)(freq / 1000U));
  }
  return prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                          "%s %s %s %luM P%lu A%lu C%lu %luHz\r\n",
                          pcName, pcOn, pcRole, (unsigned long)(timClkHz / 1000000UL),
                          (unsigned long)psc, (unsigned long)arr,
                          (unsigned long)pTim->CNT, (unsigned long)freq);
}

// EPROM 设备 ID 核对结果转文本
static const char *prvSysInfoEpromIdText(epromIdStatus_t status){
  switch(status){
    case EPROM_ID_OK:          return "OK";
    case EPROM_ID_ERR_READ:    return "READ_ERR";
    case EPROM_ID_ERR_UNKNOWN: return "UNKNOWN";
    case EPROM_ID_ERR_MISMATCH:return "SIZE_MISMATCH";
    default:                   return "?";
  }
}

void CliSystemInfoExtra(char *pcWriteBuffer, size_t xWriteBufferLen, size_t xUsed){
  uint8_t epId[4] = {0};
  HAL_StatusTypeDef epSt;
  uint32_t pclk1, pclk2, hclk;
  uint32_t timClk1, timClk2;
  uint16_t year;
  uint8_t mon, day, hour, min, sec;
  uint8_t crcFail;
  uint32_t dac1, dac2;
  const char *adcStateText;

  // EPROM: 容量/分区/ID/核对结果/四区CRC失败标志
  epromLock();
  epSt = epromReadDeviceId(epId);
  epromUnlock();

  crcFail = (uint8_t)((LD(SPCOIL_MR_CRC_FAIL) ? 1U : 0U) |
                      (LD(SPCOIL_DM_CRC_FAIL) ? 2U : 0U) |
                      (LD(SPCOIL_FD_CRC_FAIL) ? 4U : 0U) |
                      (LD(SPCOIL_BK_CRC_FAIL) ? 8U : 0U));

  if(epSt == HAL_OK){
    xUsed = prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                             "EPROM ID=%02X%02X%02X%02X SZ=%luB APP=%lu CFG=%lu LOG=%lu IDSTAT=%s ",
                             epId[0], epId[1], epId[2], epId[3],
                             (unsigned long)CONFIG_EPROM_SIZE,
                             (unsigned long)CONFIG_EPROM_TREATMENT_SIZE,
                             (unsigned long)(CONFIG_EPROM_CONFIG_END - CONFIG_EPROM_CONFIG_START + 1L),
                             (unsigned long)(CONFIG_EPROM_LOGINFO_END - CONFIG_EPROM_LOGINFO_START + 1L),
                             prvSysInfoEpromIdText(epromGetIdStatus()));
  }
  else{
    xUsed = prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                             "EPROM SZ=%luB APP=%lu CFG=%lu LOG=%lu IDSTAT=%s RD_ERR=%d ",
                             (unsigned long)CONFIG_EPROM_SIZE,
                             (unsigned long)CONFIG_EPROM_TREATMENT_SIZE,
                             (unsigned long)(CONFIG_EPROM_CONFIG_END - CONFIG_EPROM_CONFIG_START + 1L),
                             (unsigned long)(CONFIG_EPROM_LOGINFO_END - CONFIG_EPROM_LOGINFO_START + 1L),
                             prvSysInfoEpromIdText(epromGetIdStatus()), (int)epSt);
  }

  if(crcFail == 0U){
    xUsed = prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed, "CRC=OK\r\n");
  }
  else{
    xUsed = prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                             "CRC=FAIL(MR=%d DM=%d FD=%d BK=%d)\r\n",
                             (int)LD(SPCOIL_MR_CRC_FAIL), (int)LD(SPCOIL_DM_CRC_FAIL),
                             (int)LD(SPCOIL_FD_CRC_FAIL), (int)LD(SPCOIL_BK_CRC_FAIL));
  }

  // TIM: 只列本板实际初始化/运行的定时器, 含 PSC/ARR/CNT/换算频率
  pclk1 = HAL_RCC_GetPCLK1Freq();
  pclk2 = HAL_RCC_GetPCLK2Freq();
  hclk = HAL_RCC_GetHCLKFreq();
  timClk1 = (pclk1 == hclk) ? pclk1 : (pclk1 * 2U);
  timClk2 = (pclk2 == hclk) ? pclk2 : (pclk2 * 2U);

  xUsed = prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                           "TIM name st role clk PSC ARR CNT freq\r\n");
  xUsed = prvSysInfoAppendTim(pcWriteBuffer, xWriteBufferLen, xUsed, "T3", "FAN/FG", TIM3,
                              htim3.Init.Prescaler, htim3.Init.Period, timClk1);
  xUsed = prvSysInfoAppendTim(pcWriteBuffer, xWriteBufferLen, xUsed, "T4", "RGB", TIM4,
                              htim4.Init.Prescaler, htim4.Init.Period, timClk1);
  xUsed = prvSysInfoAppendTim(pcWriteBuffer, xWriteBufferLen, xUsed, "T5", "AIM", TIM5,
                              htim5.Init.Prescaler, htim5.Init.Period, timClk1);
  xUsed = prvSysInfoAppendTim(pcWriteBuffer, xWriteBufferLen, xUsed, "T7", "LASER", TIM7,
                              htim7.Init.Prescaler, htim7.Init.Period, timClk1);
  xUsed = prvSysInfoAppendTim(pcWriteBuffer, xWriteBufferLen, xUsed, "T8", "SPK", TIM8,
                              htim8.Init.Prescaler, htim8.Init.Period, timClk2);
  xUsed = prvSysInfoAppendTim(pcWriteBuffer, xWriteBufferLen, xUsed, "T9", "DAC8/TEC", TIM9,
                              htim9.Init.Prescaler, htim9.Init.Period, timClk2);
  xUsed = prvSysInfoAppendTim(pcWriteBuffer, xWriteBufferLen, xUsed, "T14", "SPLC", TIM14,
                              htim14.Init.Prescaler, htim14.Init.Period, timClk1);
  xUsed = prvSysInfoAppendTim(pcWriteBuffer, xWriteBufferLen, xUsed, "T2", "CLI-STAT", TIM2,
                              TIM2->PSC, 0U, timClk1);
  xUsed = prvSysInfoAppendTim(pcWriteBuffer, xWriteBufferLen, xUsed, "T13", "HAL-1MS", TIM13,
                              TIM13->PSC, TIM13->ARR, timClk1);

  // DAC: 两个真实 DAC 通道 + 逻辑 DAC8(TIM9_CH2) + 输出缓冲状态
  dac1 = HAL_DAC_GetValue(&hdac, DAC_CHANNEL_1);
  dac2 = HAL_DAC_GetValue(&hdac, DAC_CHANNEL_2);
  xUsed = prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                           "DAC CH1=%lu CH2=%lu DAC8=%lu(TIM9) BUF=%s TRIG=NONE\r\n",
                           (unsigned long)dac1, (unsigned long)dac2,
                           (unsigned long)TIM9->CCR2,
                           ((DAC->CR & DAC_CR_BOFF1) == 0U) ? "ON" : "OFF");

  // ADC: ADC1 扫描 10 通道 + DMA, 后一行给关键滤波后原始值
  adcStateText = ((hadc1.State & HAL_ADC_STATE_REG_BUSY) != 0U) ? "RUN" : "IDLE";
  xUsed = prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                           "ADC1 12B %luCH DMA=%s STATE=%s\r\n",
                           (unsigned long)hadc1.Init.NbrOfConversion,
                           (hadc1.DMA_Handle != NULL) ? "ON" : "OFF", adcStateText);
  xUsed = prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                           "ADC RAW LD0=%d TEC=%d NTC=%d HT0=%d LD1=%d LPD=%d FPD=%d VBAT=%d\r\n",
                           (int)NVRAM0[SPREG_ADC_0], (int)NVRAM0[SPREG_ADC_16],
                           (int)NVRAM0[SPREG_ADC_40], (int)NVRAM0[SPREG_ADC_32],
                           (int)NVRAM0[SPREG_ADC_1], (int)NVRAM0[SPREG_ADC_55],
                           (int)NVRAM0[SPREG_ADC_54], (int)NVRAM0[SPREG_ADC_60]);

  // RTC: LSI 时钟源, 当前日期时间与预分频
  RtcGetDateTime(&year, &mon, &day, &hour, &min, &sec);
  xUsed = prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                           "RTC LSI %04u-%02u-%02u %02u:%02u:%02u P=%lu/%lu STATE=%s\r\n",
                           (unsigned int)year, (unsigned int)mon, (unsigned int)day,
                           (unsigned int)hour, (unsigned int)min, (unsigned int)sec,
                           (unsigned long)hrtc.Init.AsynchPrediv,
                           (unsigned long)hrtc.Init.SynchPrediv,
                           (hrtc.State == HAL_RTC_STATE_READY) ? "READY" : "BUSY");

  // HMI: 串口/波特率/当前页面/操作步骤/复位与恢复状态
  xUsed = prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                           "HMI USART1 %lu PAGE=%d STEP=%d RST=%d RSTORE=%d UPD=%d WARN=%d\r\n",
                           (unsigned long)huart1.Init.BaudRate,
                           (int)NVRAM0[EM_DC_PAGE], (int)NVRAM0[EM_HMI_OPERA_STEP],
                           (int)LD(R_DCHMI_RESET_DONE), (int)LD(R_DCHMI_RESTORE_DONE),
                           (int)LD(R_DCHMI_UPDATEUI_DONE), (int)LD(R_DCHMI_DISPLAY_WARN));
}
