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
#include "sPlcDiskPort.h"
#include "sPlcUsbLock.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "timers.h"
#include "FreeRTOS_CLI.h"
#include "sPlc.h"
#include "version_generated.h"//构建时自动生成的Git版本信息(与bootloader共用)
#include "myConfig.h"
#include "dac.h"
#include "adc.h"
#include "rtc.h"
#include "tim.h"
#include "tempCtrLoop.h"
#include "hmiDriver.h"
#include "hmiLib.h"//HMI发送统计与主循环复位请求接口
#include <stdarg.h>

// 中断->任务字符队列与单字节接收缓冲(由 HAL 写入)
static QueueHandle_t s_cliRxQueue = NULL;
static uint8_t s_cliUartRxDat;
// MCU 复位延时定时器: 先让CLI把确认信息发完, 再复位
static TimerHandle_t s_resetMcuTimer = NULL;

// Bootloader 升级块缓冲(定义于 dcHmiApp.c, 位于 CCM 头部), 复用 HMI 升级的同一块内存
extern uint8_t CcmRamBuf[BOOTLOAD_BUF_SIZE];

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
static BaseType_t prvHmiTxStatCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                      const char *pcCommandString);
static BaseType_t prvBootUpdateCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                       const char *pcCommandString);
static BaseType_t prvIrqInfoCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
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
    "irq_info",
    "\r\nirq_info:\r\n Shows NVIC priorities of laser, SPLC, ADC, UART and USB IRQs\r\n",
    prvIrqInfoCommand,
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
    "\r\nreset_hmi:\r\n Queues the GDDC HMI reboot request\r\n",
    prvResetHmiCommand,
    0
  },
  {
    "hmi_txstat",
    "\r\nhmi_txstat [clear]:\r\n Shows HMI USART1 TX ring drop and DMA error counts; clear resets both\r\n",
    prvHmiTxStatCommand,
    -1
  },
  {
    "boot_update",
    "\r\nboot_update <status|backup|update|restore> [CONFIRM]:\r\n"
    " Bootloader maintenance on U disk. File /bootload.bin must be exactly 64KB;\r\n"
    " update/restore need CONFIRM. Current bootloader is backed up to /bootload.bak\r\n"
    " and restored automatically if programming fails. No automatic reboot.\r\n",
    prvBootUpdateCommand,
    -1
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

// reset_hmi: 只投递复位请求, 由主循环在HMI发送上下文拼帧, 避免CLI任务与主循环争抢串口
static BaseType_t prvResetHmiCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                     const char *pcCommandString){
  (void)pcCommandString;

  hmiRequestReset();
  snprintf(pcWriteBuffer, xWriteBufferLen,
           "HMI reboot request queued (EE 07 35 5A 53 A5).\r\n");
  return pdFALSE;
}

// hmi_txstat: 读取HMI发送环形缓冲丢弃与DMA/HAL发送错误计数; clear 清零便于复测
static BaseType_t prvHmiTxStatCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                      const char *pcCommandString){
  const char *pcParam;
  BaseType_t xParamLen = 0;
  uint32_t ulDrop;
  uint32_t ulErr;

  pcParam = FreeRTOS_CLIGetParameter(pcCommandString, 1, &xParamLen);
  ulDrop = hmiUartGetTxDropCount();
  ulErr = hmiUartGetTxErrorCount();

  if(pcParam == NULL){
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "HMI TX STAT drop=%lu err=%lu\r\n",
             (unsigned long)ulDrop, (unsigned long)ulErr);
    return pdFALSE;
  }

  if((xParamLen == 5) && (strncmp(pcParam, "clear", 5) == 0)){
    hmiUartClearTxStats();
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "HMI TX stats cleared (drop=%lu err=%lu before).\r\n",
             (unsigned long)ulDrop, (unsigned long)ulErr);
    return pdFALSE;
  }

  snprintf(pcWriteBuffer, xWriteBufferLen,
           "hmi_txstat: unknown option, use clear\r\n");
  return pdFALSE;
}

// ============================================================================
// boot_update: Bootloader 维护
// 安全策略: 只接受 U 盘根目录固定文件 /bootload.bin(64KB 完整镜像), 先校验
// 向量表/板卡与激光器识别码/整片 CRC, 再把当前 bootloader 备份到 /bootload.bak,
// 备份校验通过后才擦写; 擦写失败自动用备份回滚, 失败不自动复位。
// 单区 64KB bootloader 无法抵御擦写过程中断电, 断电极端情况需 SWD/BOOT0 恢复。
// ============================================================================
#define BOOT_UPDATE_USAGE \
  "boot_update usage:\r\n" \
  " boot_update status            Show current/backup bootloader CRC\r\n" \
  " boot_update backup            Back up current bootloader to /bootload.bak\r\n" \
  " boot_update update CONFIRM    Program /bootload.bin (64KB, verified)\r\n" \
  " boot_update restore CONFIRM   Restore /bootload.bak\r\n"

static size_t prvBootOut(char *pcWriteBuffer, size_t xWriteBufferLen, size_t xUsed,
                         const char *pcFormat, ...){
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

static void prvBootSetError(char *pcError, size_t xErrorLen, const char *pcFormat, ...){
  va_list xArgs;

  if((pcError == NULL) || (xErrorLen == 0U)){
    return;
  }
  va_start(xArgs, pcFormat);
  (void)vsnprintf(pcError, xErrorLen, pcFormat, xArgs);
  va_end(xArgs);
}

static uint8_t prvBootVersionChar(uint8_t ucChar){
  return ((ucChar >= (uint8_t)'0' && ucChar <= (uint8_t)'9') ||
          (ucChar >= (uint8_t)'A' && ucChar <= (uint8_t)'Z')) ? 1U : 0U;
}

static uint8_t prvBootParamEq(const char *pcParam, BaseType_t xLen, const char *pcText){
  size_t xTextLen = strlen(pcText);

  if((pcParam == NULL) || (xLen < 0)){
    return 0U;
  }
  if((size_t)xLen != xTextLen){
    return 0U;
  }
  return (strncmp(pcParam, pcText, xTextLen) == 0) ? 1U : 0U;
}

static uint32_t prvBootCurrentCrc(void){
  return crc32SwBlock((const void *)BOOTLOADER_FLASH_START_ADDRESS, BOOTLOADER_FLASH_SIZE);
}

// 读取bootloader固定地址的Git版本字符串; 0/0xFF/非可打印字符即视为未写入
static void prvBootReadGitVersion(char *pcGit, size_t xLen){
  size_t i;
  uint8_t ucChar;

  if((pcGit == NULL) || (xLen == 0U)){
    return;
  }
  for(i = 0U; i < (xLen - 1U); i++){
    ucChar = *((volatile uint8_t *)(BOOTLOAD_GIT_VERSION_ADDRESS + i));
    if((ucChar == 0U) || (ucChar == 0xFFU) || (ucChar < 0x20U) || (ucChar > 0x7EU)){
      break;
    }
    pcGit[i] = (char)ucChar;
  }
  pcGit[i] = 0;
  if(i == 0U){
    (void)snprintf(pcGit, xLen, "unknown");
  }
}

// 读取并校验一个 64KB bootloader 镜像。
// compareVendor=1 时要求镜像尾部的板卡/激光器识别码与当前 bootloader 一致;
// 恢复备份时 compareVendor=0, 因为当前 bootloader 可能已被部分擦除。
static uint8_t prvBootValidateImage(const char *pcPath, uint8_t ucCompareVendor,
                                    uint32_t *pulCrc, uint8_t *pucVerMain,
                                    uint8_t *pucVerMinor, char *pcError,
                                    size_t xErrorLen){
  FIL xFile;
  FRESULT xResult;
  UINT xRead;
  uint32_t ulOffset = 0U;
  uint32_t ulChunk;
  uint32_t ulFileSize;
  uint32_t ulCrc = CRC32_SW_INIT;
  uint32_t ulStack;
  uint32_t ulReset;
  uint8_t ucLaserVendor;
  uint8_t ucBoardVendor;
  uint8_t ucVerMain;
  uint8_t ucVerMinor;

  xResult = f_open(&xFile, (const TCHAR *)pcPath, FA_OPEN_EXISTING | FA_READ);
  if(xResult != FR_OK){
    prvBootSetError(pcError, xErrorLen, "open failed (%d)", (int)xResult);
    return 0U;
  }
  ulFileSize = (uint32_t)f_size(&xFile);
  if(ulFileSize != BOOTLOADER_FLASH_SIZE){
    prvBootSetError(pcError, xErrorLen, "size %lu, need %lu",
                    (unsigned long)ulFileSize, (unsigned long)BOOTLOADER_FLASH_SIZE);
    (void)f_close(&xFile);
    return 0U;
  }

  while(ulOffset < ulFileSize){
    ulChunk = ulFileSize - ulOffset;
    if(ulChunk > (uint32_t)BOOTLOAD_BUF_SIZE){
      ulChunk = (uint32_t)BOOTLOAD_BUF_SIZE;
    }
    xResult = f_read(&xFile, CcmRamBuf, (UINT)ulChunk, &xRead);
    if((xResult != FR_OK) || (xRead != (UINT)ulChunk)){
      prvBootSetError(pcError, xErrorLen, "read failed at %lu (%d)",
                      (unsigned long)ulOffset, (int)xResult);
      (void)f_close(&xFile);
      return 0U;
    }

    if(ulOffset == 0U){
      ulStack = *((uint32_t *)CcmRamBuf);
      ulReset = *((uint32_t *)(CcmRamBuf + 4U));
      if((((ulStack >= 0x20000000U) && (ulStack <= 0x20020000U)) ||
          ((ulStack >= 0x10000000U) && (ulStack <= 0x10010000U))) &&
         ((ulStack & 7U) == 0U)){
        /* stack pointer in SRAM/CCM and 8-byte aligned */
      }
      else{
        prvBootSetError(pcError, xErrorLen, "bad stack 0x%08lX", (unsigned long)ulStack);
        (void)f_close(&xFile);
        return 0U;
      }
      if(((ulReset & 1U) == 0U) ||
         (ulReset < BOOTLOADER_FLASH_START_ADDRESS) ||
         (ulReset >= (BOOTLOADER_FLASH_START_ADDRESS + BOOTLOADER_FLASH_SIZE))){
        prvBootSetError(pcError, xErrorLen, "bad reset 0x%08lX", (unsigned long)ulReset);
        (void)f_close(&xFile);
        return 0U;
      }
    }

    if((ulOffset + ulChunk) == ulFileSize){
      ucLaserVendor = CcmRamBuf[ulChunk - 4U];
      ucBoardVendor = CcmRamBuf[ulChunk - 3U];
      ucVerMain = CcmRamBuf[ulChunk - 2U];
      ucVerMinor = CcmRamBuf[ulChunk - 1U];
      if(ucCompareVendor != 0U){
        if((ucLaserVendor != *((volatile uint8_t *)BOOTLOAD_LASER_VENDOR)) ||
           (ucBoardVendor != *((volatile uint8_t *)BOOTLOAD_BOARD_VENDOR))){
          prvBootSetError(pcError, xErrorLen, "vendor mismatch %02X/%02X",
                          (unsigned int)ucLaserVendor, (unsigned int)ucBoardVendor);
          (void)f_close(&xFile);
          return 0U;
        }
      }
      if((prvBootVersionChar(ucVerMain) == 0U) ||
         (prvBootVersionChar(ucVerMinor) == 0U)){
        prvBootSetError(pcError, xErrorLen, "bad version %02X/%02X",
                        (unsigned int)ucVerMain, (unsigned int)ucVerMinor);
        (void)f_close(&xFile);
        return 0U;
      }
      if(pucVerMain != NULL){
        *pucVerMain = ucVerMain;
      }
      if(pucVerMinor != NULL){
        *pucVerMinor = ucVerMinor;
      }
    }

    ulCrc = crc32SwUpdate(ulCrc, CcmRamBuf, ulChunk);
    ulOffset += ulChunk;
  }

  if(pulCrc != NULL){
    *pulCrc = ulCrc;
  }
  (void)f_close(&xFile);
  return 1U;
}

// 把当前 bootloader 备份到 U 盘, 并回读校验; 备份失败绝不进入擦写流程。
static uint8_t prvBootBackupCurrent(uint32_t ulExpectedCrc, char *pcError,
                                    size_t xErrorLen){
  FIL xFile;
  FRESULT xResult;
  UINT xWritten;
  uint32_t ulOffset = 0U;
  uint32_t ulChunk;
  uint32_t ulCrc;

  xResult = f_open(&xFile, (const TCHAR *)CONFIG_BOOTLOAD_BACKUP_FILENAME,
                   FA_CREATE_ALWAYS | FA_WRITE);
  if(xResult != FR_OK){
    prvBootSetError(pcError, xErrorLen, "backup open failed (%d)", (int)xResult);
    return 0U;
  }
  while(ulOffset < BOOTLOADER_FLASH_SIZE){
    ulChunk = BOOTLOADER_FLASH_SIZE - ulOffset;
    if(ulChunk > (uint32_t)BOOTLOAD_BUF_SIZE){
      ulChunk = (uint32_t)BOOTLOAD_BUF_SIZE;
    }
    memcpy(CcmRamBuf, (const void *)(BOOTLOADER_FLASH_START_ADDRESS + ulOffset),
           (size_t)ulChunk);
    xResult = f_write(&xFile, CcmRamBuf, (UINT)ulChunk, &xWritten);
    if((xResult != FR_OK) || (xWritten != (UINT)ulChunk)){
      prvBootSetError(pcError, xErrorLen, "backup write failed (%d)", (int)xResult);
      (void)f_close(&xFile);
      (void)f_unlink((const TCHAR *)CONFIG_BOOTLOAD_BACKUP_FILENAME);
      return 0U;
    }
    ulOffset += ulChunk;
  }
  xResult = f_sync(&xFile);
  if(xResult != FR_OK){
    prvBootSetError(pcError, xErrorLen, "backup sync failed (%d)", (int)xResult);
    (void)f_close(&xFile);
    (void)f_unlink((const TCHAR *)CONFIG_BOOTLOAD_BACKUP_FILENAME);
    return 0U;
  }
  xResult = f_close(&xFile);
  if(xResult != FR_OK){
    prvBootSetError(pcError, xErrorLen, "backup close failed (%d)", (int)xResult);
    (void)f_unlink((const TCHAR *)CONFIG_BOOTLOAD_BACKUP_FILENAME);
    return 0U;
  }

  if(prvBootValidateImage(CONFIG_BOOTLOAD_BACKUP_FILENAME, 0U, &ulCrc, NULL, NULL,
                          pcError, xErrorLen) == 0U){
    (void)f_unlink((const TCHAR *)CONFIG_BOOTLOAD_BACKUP_FILENAME);
    return 0U;
  }
  if(ulCrc != ulExpectedCrc){
    prvBootSetError(pcError, xErrorLen, "backup crc %08lX != %08lX",
                    (unsigned long)ulCrc, (unsigned long)ulExpectedCrc);
    (void)f_unlink((const TCHAR *)CONFIG_BOOTLOAD_BACKUP_FILENAME);
    return 0U;
  }
  return 1U;
}

// 擦除并写入一个已校验的 64KB bootloader 镜像, 写完后按整片 CRC 复核。
// flashTouched 用于告诉调用者是否已经动过 bootloader 区, 失败时需要回滚。
static uint8_t prvBootProgramImage(const char *pcPath, uint32_t ulExpectedCrc,
                                   uint8_t *pucFlashTouched, char *pcError,
                                   size_t xErrorLen){
  FIL xFile;
  FRESULT xResult;
  UINT xRead;
  uint32_t ulOffset = 0U;
  uint32_t ulChunk;
  uint32_t ulCrc = CRC32_SW_INIT;
  uint32_t ulIndex;
  uint32_t ulWord;
  uint32_t ulRemain;
  uint32_t ulPrimask;
  uint8_t ucOk = 1U;
  uint8_t ucEraseOk;

  *pucFlashTouched = 0U;
  xResult = f_open(&xFile, (const TCHAR *)pcPath, FA_OPEN_EXISTING | FA_READ);
  if(xResult != FR_OK){
    prvBootSetError(pcError, xErrorLen, "open failed (%d)", (int)xResult);
    return 0U;
  }
  if((uint32_t)f_size(&xFile) != BOOTLOADER_FLASH_SIZE){
    prvBootSetError(pcError, xErrorLen, "image size changed");
    (void)f_close(&xFile);
    return 0U;
  }

  HAL_FLASH_Unlock();
  __HAL_FLASH_CLEAR_FLAG(FLASH_IF_ALL_CLEAR_FLAGS);
  *pucFlashTouched = 1U;

  // 擦除期间保持 SysTick 运行, 只挂起任务; FLASH_If_Prepare 的 HAL_GetTick 超时仍有效
  (void)vTaskSuspendAll();
  ucEraseOk = (FLASH_If_EraseBootload() == 0U) ? 1U : 0U;
  if(ucEraseOk != 0U){
    ucEraseOk = (checkBlank(BOOTLOADER_FLASH_START_ADDRESS, BOOTLOADER_FLASH_SIZE) != 0U) ? 1U : 0U;
  }
  (void)xTaskResumeAll();
  if(ucEraseOk == 0U){
    HAL_FLASH_Lock();
    (void)f_close(&xFile);
    prvBootSetError(pcError, xErrorLen, "erase/blank check failed");
    return 0U;
  }

  while(ulOffset < BOOTLOADER_FLASH_SIZE){
    ulChunk = BOOTLOADER_FLASH_SIZE - ulOffset;
    if(ulChunk > (uint32_t)BOOTLOAD_BUF_SIZE){
      ulChunk = (uint32_t)BOOTLOAD_BUF_SIZE;
    }
    xResult = f_read(&xFile, CcmRamBuf, (UINT)ulChunk, &xRead);
    if((xResult != FR_OK) || (xRead != (UINT)ulChunk)){
      prvBootSetError(pcError, xErrorLen, "read failed at %lu (%d)",
                      (unsigned long)ulOffset, (int)xResult);
      ucOk = 0U;
      break;
    }

    // 编程窗口内关中断和 SysTick, 避免中断从正在擦写的 Flash 取指
    ulPrimask = __get_PRIMASK();
    (void)vTaskSuspendAll();
    __disable_irq();
    SysTick->CTRL = 0U;
    for(ulIndex = 0U; ulIndex < (uint32_t)xRead; ulIndex += 4U){
      ulWord = 0xFFFFFFFFU;
      ulRemain = (uint32_t)xRead - ulIndex;
      if(ulRemain > 4U){
        ulRemain = 4U;
      }
      memcpy(&ulWord, CcmRamBuf + ulIndex, (size_t)ulRemain);
      if(FLASH_lf_WriteBootload(BOOTLOADER_FLASH_START_ADDRESS + ulOffset + ulIndex,
                                ulWord) != 0U){
        ucOk = 0U;
        prvBootSetError(pcError, xErrorLen, "write failed at %lu",
                        (unsigned long)(ulOffset + ulIndex));
        break;
      }
    }
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_TICKINT_Msk |
                    SysTick_CTRL_ENABLE_Msk;
    __set_PRIMASK(ulPrimask);
    (void)xTaskResumeAll();
    if(ucOk == 0U){
      break;
    }

    ulCrc = crc32SwUpdate(ulCrc, CcmRamBuf, ulChunk);
    ulOffset += ulChunk;
    if((ulOffset % (BOOTLOAD_BUF_SIZE * 2U)) == 0U){
      printf("boot_update: write %lu%%\r\n",
             (unsigned long)((ulOffset * 100U) / BOOTLOADER_FLASH_SIZE));
    }
  }

  (void)f_close(&xFile);
  HAL_FLASH_Lock();
  if(ucOk == 0U){
    return 0U;
  }

  // 以 Flash 实际内容复核, 而不是相信写入过程
  if(prvBootCurrentCrc() != ulExpectedCrc){
    prvBootSetError(pcError, xErrorLen, "verify crc failed (got %08lX want %08lX)",
                    (unsigned long)prvBootCurrentCrc(), (unsigned long)ulExpectedCrc);
    return 0U;
  }
  if(ulCrc != ulExpectedCrc){
    prvBootSetError(pcError, xErrorLen, "stream crc mismatch");
    return 0U;
  }
  return 1U;
}

static void prvBootShowStatus(char *pcWriteBuffer, size_t xWriteBufferLen){
  size_t xUsed = 0U;
  uint32_t ulCrc;
  uint32_t ulBackupCrc;
  uint8_t ucVerMain;
  uint8_t ucVerMinor;
  char pcGit[BOOTLOAD_GIT_VERSION_SIZE];
  char pcError[80];

  prvBootReadGitVersion(pcGit, sizeof(pcGit));
  ulCrc = prvBootCurrentCrc();
  ucVerMain = *((volatile uint8_t *)BOOTLOAD_MAIN_ADDRESS);
  ucVerMinor = *((volatile uint8_t *)BOOTLOAD_MINOR_ADDRESS);
  xUsed = prvBootOut(pcWriteBuffer, xWriteBufferLen, xUsed,
                     "Bootloader: crc=%08lX ver=%c.%c git=%s size=%luB\r\n",
                     (unsigned long)ulCrc, (int)ucVerMain, (int)ucVerMinor, pcGit,
                     (unsigned long)BOOTLOADER_FLASH_SIZE);

  if(sPlcDiskPortPresent() == 0U){
    (void)prvBootOut(pcWriteBuffer, xWriteBufferLen, xUsed, "Backup: no USB disk\r\n");
    return;
  }
  if(sPlcUsbLockTake(0U) == 0U){
    (void)prvBootOut(pcWriteBuffer, xWriteBufferLen, xUsed,
                     "Backup: USB busy, retry later\r\n");
    return;
  }
  if(sPlcDiskPortMount() != FR_OK){
    sPlcUsbLockGive();
    (void)prvBootOut(pcWriteBuffer, xWriteBufferLen, xUsed,
                     "Backup: mount failed\r\n");
    return;
  }
  if(prvBootValidateImage(CONFIG_BOOTLOAD_BACKUP_FILENAME, 0U, &ulBackupCrc, NULL,
                          NULL, pcError, sizeof(pcError)) != 0U){
    xUsed = prvBootOut(pcWriteBuffer, xWriteBufferLen, xUsed,
                       "Backup /bootload.bak: crc=%08lX\r\n",
                       (unsigned long)ulBackupCrc);
    if(ulBackupCrc != ulCrc){
      (void)prvBootOut(pcWriteBuffer, xWriteBufferLen, xUsed,
                       "Backup differs from current bootloader\r\n");
    }
  }
  else{
    xUsed = prvBootOut(pcWriteBuffer, xWriteBufferLen, xUsed,
                       "Backup /bootload.bak: unavailable (%s)\r\n", pcError);
  }
  sPlcUsbLockGive();
}

// boot_update 命令实现
static BaseType_t prvBootUpdateCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                       const char *pcCommandString){
  const char *pcParam1;
  const char *pcParam2;
  BaseType_t xParam1Len = 0;
  BaseType_t xParam2Len = 0;
  uint8_t ucMode = 0U; // 1=status 2=backup 3=update 4=restore
  uint32_t ulCurrentCrc;
  uint32_t ulImageCrc;
  uint8_t ucFlashTouched = 0U;
  char pcError[96];
  FRESULT xMount;

  pcParam1 = FreeRTOS_CLIGetParameter(pcCommandString, 1, &xParam1Len);
  pcParam2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &xParam2Len);
  if(pcParam1 == NULL){
    snprintf(pcWriteBuffer, xWriteBufferLen, "%s", BOOT_UPDATE_USAGE);
    return pdFALSE;
  }

  if(prvBootParamEq(pcParam1, xParam1Len, "status") != 0U){
    ucMode = 1U;
  }
  else if(prvBootParamEq(pcParam1, xParam1Len, "backup") != 0U){
    ucMode = 2U;
  }
  else if((prvBootParamEq(pcParam1, xParam1Len, "CONFIRM") != 0U) &&
          (pcParam2 == NULL)){
    ucMode = 3U;
  }
  else if((prvBootParamEq(pcParam1, xParam1Len, "update") != 0U) &&
          (prvBootParamEq(pcParam2, xParam2Len, "CONFIRM") != 0U)){
    ucMode = 3U;
  }
  else if((prvBootParamEq(pcParam1, xParam1Len, "restore") != 0U) &&
          (prvBootParamEq(pcParam2, xParam2Len, "CONFIRM") != 0U)){
    ucMode = 4U;
  }
  else{
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "boot_update: CONFIRM required for update/restore.\r\n%s",
             BOOT_UPDATE_USAGE);
    return pdFALSE;
  }

  if(ucMode == 1U){
    prvBootShowStatus(pcWriteBuffer, xWriteBufferLen);
    return pdFALSE;
  }

  if(sPlcDiskPortPresent() == 0U){
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "boot_update: no USB disk, nothing changed.\r\n");
    return pdFALSE;
  }
  if(sPlcUsbLockTake(0U) == 0U){
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "boot_update: USB busy (export/disk command), nothing changed.\r\n");
    return pdFALSE;
  }
  xMount = sPlcDiskPortMount();
  if(xMount != FR_OK){
    sPlcUsbLockGive();
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "boot_update: mount failed (%d), nothing changed.\r\n", (int)xMount);
    return pdFALSE;
  }

  ulCurrentCrc = prvBootCurrentCrc();

  if(ucMode == 2U){
    if(prvBootBackupCurrent(ulCurrentCrc, pcError, sizeof(pcError)) == 0U){
      sPlcUsbLockGive();
      snprintf(pcWriteBuffer, xWriteBufferLen,
               "boot_update: backup FAILED (%s), nothing changed.\r\n", pcError);
      return pdFALSE;
    }
    sPlcUsbLockGive();
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "boot_update: backup saved to /bootload.bak, crc=%08lX.\r\n",
             (unsigned long)ulCurrentCrc);
    return pdFALSE;
  }

  if(ucMode == 3U){
    if(prvBootValidateImage(BOOTLOAD_FILENAME, 1U, &ulImageCrc, NULL, NULL,
                            pcError, sizeof(pcError)) == 0U){
      sPlcUsbLockGive();
      snprintf(pcWriteBuffer, xWriteBufferLen,
               "boot_update: /bootload.bin rejected (%s), nothing changed.\r\n",
               pcError);
      return pdFALSE;
    }
    if(ulImageCrc == ulCurrentCrc){
      sPlcUsbLockGive();
      snprintf(pcWriteBuffer, xWriteBufferLen,
               "boot_update: image equals current (crc=%08lX), skipped.\r\n",
               (unsigned long)ulCurrentCrc);
      return pdFALSE;
    }
    if(prvBootBackupCurrent(ulCurrentCrc, pcError, sizeof(pcError)) == 0U){
      sPlcUsbLockGive();
      snprintf(pcWriteBuffer, xWriteBufferLen,
               "boot_update: backup FAILED (%s), nothing changed.\r\n", pcError);
      return pdFALSE;
    }
    if(prvBootProgramImage(BOOTLOAD_FILENAME, ulImageCrc, &ucFlashTouched,
                           pcError, sizeof(pcError)) == 0U){
      if(ucFlashTouched != 0U){
        printf("boot_update: update failed (%s), restoring /bootload.bak...\r\n",
               pcError);
        if(prvBootProgramImage(CONFIG_BOOTLOAD_BACKUP_FILENAME, ulCurrentCrc,
                               &ucFlashTouched, pcError, sizeof(pcError)) != 0U){
          sPlcUsbLockGive();
          snprintf(pcWriteBuffer, xWriteBufferLen,
                   "boot_update: update FAILED, old bootloader restored. "
                   "Do not reset; check /bootload.bin and retry.\r\n");
          return pdFALSE;
        }
      }
      sPlcUsbLockGive();
      snprintf(pcWriteBuffer, xWriteBufferLen,
               "boot_update: CRITICAL update failed (%s) and rollback failed. "
               "Do not power off; use SWD to restore.\r\n", pcError);
      return pdFALSE;
    }
    sPlcUsbLockGive();
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "boot_update: update verified, crc=%08lX. Run reset_mcu to activate.\r\n",
             (unsigned long)ulImageCrc);
    return pdFALSE;
  }

  // restore: 从 /bootload.bak 恢复
  if(prvBootValidateImage(CONFIG_BOOTLOAD_BACKUP_FILENAME, 0U, &ulImageCrc, NULL,
                          NULL, pcError, sizeof(pcError)) == 0U){
    sPlcUsbLockGive();
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "boot_update: /bootload.bak rejected (%s), nothing changed.\r\n",
             pcError);
    return pdFALSE;
  }
  if(ulImageCrc == ulCurrentCrc){
    sPlcUsbLockGive();
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "boot_update: backup equals current (crc=%08lX), skipped.\r\n",
             (unsigned long)ulCurrentCrc);
    return pdFALSE;
  }
  if(prvBootProgramImage(CONFIG_BOOTLOAD_BACKUP_FILENAME, ulImageCrc, &ucFlashTouched,
                         pcError, sizeof(pcError)) == 0U){
    sPlcUsbLockGive();
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "boot_update: CRITICAL restore failed (%s). Do not power off; "
             "use SWD to restore.\r\n", pcError);
    return pdFALSE;
  }
  sPlcUsbLockGive();
  snprintf(pcWriteBuffer, xWriteBufferLen,
           "boot_update: restore verified, crc=%08lX. Run reset_mcu to activate.\r\n",
           (unsigned long)ulImageCrc);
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

// irq_info: 读取 NVIC 实际优先级, 用于确认激光脉冲中断不受 FreeRTOS 临界区影响
typedef struct{
  const char *pcName;
  IRQn_Type eIrq;
}IRQ_INFO_ITEM;

static const IRQ_INFO_ITEM s_irqInfoItems[] = {
  {"TIM7 LASER", TIM7_IRQn},
  {"TIM14 SPLC", TIM8_TRG_COM_TIM14_IRQn},
  {"ADC", ADC_IRQn},
  {"DMA2S0 ADC", DMA2_Stream0_IRQn},
  {"USART1 HMI", USART1_IRQn},
  {"USART3 CLI", USART3_IRQn},
  {"DMA2S7 HMI_TX", DMA2_Stream7_IRQn},
  {"OTG_FS USB", OTG_FS_IRQn},
  {"OTG_HS USB", OTG_HS_IRQn}
};

static BaseType_t prvIrqInfoCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString){
  size_t used = 0;
  uint32_t i;

  (void)pcCommandString;
  used = prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, used,
                          "\r\nIRQ PRIORITY (0=highest, 15=lowest, FreeRTOS syscall floor=5)\r\n");
  for(i = 0; i < (sizeof(s_irqInfoItems) / sizeof(s_irqInfoItems[0])); i ++){
    used = prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, used,
                            "%-16s %lu\r\n", s_irqInfoItems[i].pcName,
                            (unsigned long)NVIC_GetPriority(s_irqInfoItems[i].eIrq));
  }
  return pdFALSE;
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

void CliSystemInfoExtra(char *pcWriteBuffer, size_t xWriteBufferLen, size_t xUsed, uint8_t ucPart){
  uint8_t epId[4] = {0};
  HAL_StatusTypeDef epSt;
  uint32_t pclk1, pclk2, hclk;
  uint32_t timClk1, timClk2;
  uint16_t year;
  uint8_t mon, day, hour, min, sec;
  uint8_t crcFail;
  uint32_t dac1, dac2;
  const char *adcStateText;
  uint32_t ulAppStoredCrc = 0xFFFFFFFFUL;
  uint32_t ulHmiCrc = 0xFFFFFFFFUL;
  uint32_t ulBootCrc;
  uint8_t ucBootMain;
  uint8_t ucBootMinor;
  char pcBootGit[BOOTLOAD_GIT_VERSION_SIZE];
  const char *pcAppMatch;
  uint32_t ulHmiTxDrop;
  uint32_t ulHmiTxErr;

  if(ucPart == 0U){
    // MCU 规格: 型号/封装/内核/主频/Flash/总SRAM(128K主SRAM+64K CCM)
    xUsed = prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                             "MCU STM32F405RGT6 LQFP64 Cortex-M4F %luMHz FLASH=1024K SRAM=192K(128+64CCM)\r\n",
                             (unsigned long)(SystemCoreClock / 1000000U));

    // 固件版本/CRC: APP 当前CRC与bootloader记录的EPROM CRC比较; BOOT为当前完整64KB CRC
    epromLock();
    epSt = epromReadDeviceId(epId);
    (void)epromReadDword(CONFIG_EPROM_MCU_FW_CRC, &ulAppStoredCrc);
    (void)epromReadDword(CONFIG_EPROM_LCD_FW_CRC, &ulHmiCrc);
    epromUnlock();

    if((ulAppStoredCrc == 0U) || (ulAppStoredCrc == 0xFFFFFFFFUL)){
      pcAppMatch = "NA";
    }
    else if(ulAppStoredCrc == ApplicationCrc){
      pcAppMatch = "YES";
    }
    else{
      pcAppMatch = "NO";
    }

    prvBootReadGitVersion(pcBootGit, sizeof(pcBootGit));
    ulBootCrc = prvBootCurrentCrc();
    ucBootMain = *((volatile uint8_t *)BOOTLOAD_MAIN_ADDRESS);
    ucBootMinor = *((volatile uint8_t *)BOOTLOAD_MINOR_ADDRESS);

    xUsed = prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                             "FW APP ver=%s git=%s crc=%08lX store=%08lX match=%s rel=%d\r\n",
                             SW_VERSION, FW_VERSION_GIT, (unsigned long)ApplicationCrc,
                             (unsigned long)ulAppStoredCrc, pcAppMatch, (int)FW_RELEASE_APP_EXACT);
    xUsed = prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                             "FW BOOT ver=%c.%c git=%s crc=%08lX\r\n",
                             (int)ucBootMain, (int)ucBootMinor, pcBootGit,
                             (unsigned long)ulBootCrc);

    // EPROM: 容量/分区/ID/核对结果/四区CRC失败标志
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

    return;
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

  // HMI: 串口/波特率/当前页面/操作步骤/复位与恢复状态; IMG_CRC为最近一次屏幕固件升级写入值
  ulHmiTxDrop = hmiUartGetTxDropCount();
  ulHmiTxErr = hmiUartGetTxErrorCount();
  if((ulHmiCrc == 0U) || (ulHmiCrc == 0xFFFFFFFFUL)){
    xUsed = prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                             "HMI USART1 %lu PAGE=%d STEP=%d RST=%d RSTORE=%d UPD=%d WARN=%d IMG_CRC=NA DRV=%d TX_DROP=%lu TX_ERR=%lu\r\n",
                             (unsigned long)huart1.Init.BaudRate,
                             (int)NVRAM0[EM_DC_PAGE], (int)NVRAM0[EM_HMI_OPERA_STEP],
                             (int)LD(R_DCHMI_RESET_DONE), (int)LD(R_DCHMI_RESTORE_DONE),
                             (int)LD(R_DCHMI_UPDATEUI_DONE), (int)LD(R_DCHMI_DISPLAY_WARN),
                             (int)FIRMWARE_VER, (unsigned long)ulHmiTxDrop, (unsigned long)ulHmiTxErr);
  }
  else{
    xUsed = prvSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                             "HMI USART1 %lu PAGE=%d STEP=%d RST=%d RSTORE=%d UPD=%d WARN=%d IMG_CRC=%08lX DRV=%d TX_DROP=%lu TX_ERR=%lu\r\n",
                             (unsigned long)huart1.Init.BaudRate,
                             (int)NVRAM0[EM_DC_PAGE], (int)NVRAM0[EM_HMI_OPERA_STEP],
                             (int)LD(R_DCHMI_RESET_DONE), (int)LD(R_DCHMI_RESTORE_DONE),
                             (int)LD(R_DCHMI_UPDATEUI_DONE), (int)LD(R_DCHMI_DISPLAY_WARN),
                             (unsigned long)ulHmiCrc, (int)FIRMWARE_VER,
                             (unsigned long)ulHmiTxDrop, (unsigned long)ulHmiTxErr);
  }
}
