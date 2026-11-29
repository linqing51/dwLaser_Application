// sPlcCli.c - G5_TRI_A1_20260915 板级 CLI 移植实现
// 职责: 调试串口(CONFIG_DEBUG_UART)中断接收、字符队列、板级命令
// 本文件直接依赖 HAL 与板级配置, 是唯一与硬件耦合的 CLI 模块
#include "cliPort.h"
#include "cli_console.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "FreeRTOS_CLI.h"
#include "sPlc.h"
#include "dac.h"
#include "tim.h"

// 板级 U 盘(USBH MSC + FatFs) CLI 命令注册(实现在 sPlcDisk.c)
extern void CliDiskInit(void);

// 中断->任务字符队列与单字节接收缓冲(由 HAL 写入)
static QueueHandle_t s_cliRxQueue = NULL;
static uint8_t s_cliUartRxDat;

// 命令处理函数前向声明
static BaseType_t prvLedCtrlCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString);
static BaseType_t prvEpromClearCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                       const char *pcCommandString);
static BaseType_t prvDacSetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString);
static BaseType_t prvRtcGetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString);
static BaseType_t prvRtcSetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString);
static BaseType_t prvBkramClearCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                       const char *pcCommandString);
static BaseType_t prvRtcResetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                     const char *pcCommandString);
static BaseType_t prvEpromTestCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                      const char *pcCommandString);

// 板级命令表(在 CliPortInit 中统一注册)
static const CLI_Command_Definition_t s_cliCommands[] = {
  {
    "led_ctrl",
    "\r\nled_ctrl <on|off>:\r\n Controls the LED state (on/off)\r\n",
    prvLedCtrlCommand,
    1
  },
  {
    "eprom_clear",
    "\r\neprom_clear <region>:\r\n Clears an EPROM region (all nvram fdram bkram mcu_crc lcd_crc dev_cfg log_info treatment)\r\n",
    prvEpromClearCommand,
    1
  },
  {
    "dac_set",
    "\r\ndac_set <channel> <value>:\r\n Writes a physical DAC channel (1/2/8), value 0-4095\r\n",
    prvDacSetCommand,
    2
  },
  {
    "rtc_get",
    "\r\nrtc_get:\r\n Reads the current RTC date and time\r\n",
    prvRtcGetCommand,
    0
  },
  {
    "rtc_set",
    "\r\nrtc_set <year> <month> <day> <hour> <min> <sec>:\r\n Sets the RTC date and time\r\n",
    prvRtcSetCommand,
    6
  },
  {
    "bkram_clear",
    "\r\nbkram_clear:\r\n Clears BKSRAM and the EPROM BK region\r\n",
    prvBkramClearCommand,
    0
  },
  {
    "rtc_reset",
    "\r\nrtc_reset:\r\n Resets the RTC to the default time\r\n",
    prvRtcResetCommand,
    0
  },
  {
    "eprom_test",
    "\r\neprom_test <loops>:\r\n DESTRUCTIVE EPROM self-test (erases all EPROM data), loops=benchmark read/write count (1-200000)\r\n",
    prvEpromTestCommand,
    1
  }
};

// run-time-stats 统计时钟初始化: TIM2 32位自由计数, 20kHz(为 tick 1kHz 的 20 倍)
void vCliPortInitRunTimeStatsTimer(void){
  __HAL_RCC_TIM2_CLK_ENABLE();
  TIM2->PSC = 4199;                 // 84MHz / 4200 = 20kHz
  TIM2->ARR = 0xFFFFFFFFUL;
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

// 初始化板级移植: 队列、板级命令、首次中断接收
void CliPortInit(void){
  size_t cnt = sizeof(s_cliCommands) / sizeof(CLI_Command_Definition_t);
  size_t i;

  // 创建中断->任务字符队列(必须在启动中断接收前完成)
  s_cliRxQueue = xQueueCreate(CONFIG_CLI_RX_QUEUE_LEN, sizeof(char));
  configASSERT(s_cliRxQueue);

  // 注册全部板级命令(经控制台注册入口登记, 使命令名参与 Tab 补全)
  for(i = 0; i < cnt; i++){
    CliRegisterCommand(&s_cliCommands[i]);
  }

  // 注册 U 盘磁盘操作命令(dir/cd/pwd/type/copy/del/ren/mkdir/rmdir/disk)
  CliDiskInit();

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

// eprom_clear 命令实现: 区域名映射 clearEprom 各分区
static BaseType_t prvEpromClearCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                       const char *pcCommandString){
  const char *pcParameter;
  BaseType_t xParameterStringLength;
  static const struct {
    const char *name;
    clarmEpromCmd_t cmd;
  } map[] = {
    {"all", CLEAR_EPROM_ALL},
    {"nvram", CLEAR_EPROM_NVRAM},
    {"fdram", CLEAR_EPROM_FDRAM},
    {"bkram", CLEAR_EPROM_BKRAM},
    {"mcu_crc", CLEAR_EPROM_MCU_FIRMWARE_CRC},
    {"lcd_crc", CLEAR_EPROM_LCD_FIRMWARE_CRC},
    {"dev_cfg", CLEAR_EPROM_DEVICE_CONFIG},
    {"log_info", CLEAR_EPROM_LOG_INFO},
    {"treatment", CLEAR_EPROM_TREATMENT}
  };
  size_t i;
  int found = 0;

  (void)xWriteBufferLen;
  pcParameter = FreeRTOS_CLIGetParameter(pcCommandString, 1, &xParameterStringLength);
  configASSERT(pcParameter);

  for(i = 0; i < (sizeof(map) / sizeof(map[0])); i++){
    if((strncmp(pcParameter, map[i].name, xParameterStringLength) == 0) &&
       (strlen(map[i].name) == (size_t)xParameterStringLength)){
      clearEprom(map[i].cmd);
      sprintf(pcWriteBuffer, "EPROM region '%s' cleared.\r\n", map[i].name);
      found = 1;
      break;
    }
  }

  if(found == 0){
    sprintf(pcWriteBuffer, "Unknown region. Use: all nvram fdram bkram mcu_crc lcd_crc dev_cfg log_info treatment\r\n");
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

// rtc_get 命令实现: 读取当前 RTC
static BaseType_t prvRtcGetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString){
  uint16_t year;
  uint8_t mon, day, hour, min, sec;

  (void)xWriteBufferLen;
  (void)pcCommandString;
  RtcGetDateTime(&year, &mon, &day, &hour, &min, &sec);
  sprintf(pcWriteBuffer, "RTC: %04d-%02d-%02d %02d:%02d:%02d\r\n",
          (int)year, (int)mon, (int)day, (int)hour, (int)min, (int)sec);

  return pdFALSE;
}

// rtc_set 命令实现: 设置 RTC
static BaseType_t prvRtcSetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString){
  const char *p;
  BaseType_t len;
  int year, month, day, hour, min, sec;
  uint8_t ok;

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  year = prvParamToInt(p, len);
  p = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
  month = prvParamToInt(p, len);
  p = FreeRTOS_CLIGetParameter(pcCommandString, 3, &len);
  day = prvParamToInt(p, len);
  p = FreeRTOS_CLIGetParameter(pcCommandString, 4, &len);
  hour = prvParamToInt(p, len);
  p = FreeRTOS_CLIGetParameter(pcCommandString, 5, &len);
  min = prvParamToInt(p, len);
  p = FreeRTOS_CLIGetParameter(pcCommandString, 6, &len);
  sec = prvParamToInt(p, len);

  ok = RtcSetDateTime((uint16_t)year, (uint8_t)month, (uint8_t)day,
                      (uint8_t)hour, (uint8_t)min, (uint8_t)sec);
  if(ok == 1){
    sprintf(pcWriteBuffer, "RTC set to %04d-%02d-%02d %02d:%02d:%02d\r\n",
            year, month, day, hour, min, sec);
  }
  else{
    sprintf(pcWriteBuffer, "Invalid date/time. Check ranges (year 2000-2099).\r\n");
  }

  return pdFALSE;
}

// bkram_clear 命令实现: 清空 BKSRAM 与 EPROM BK 区
static BaseType_t prvBkramClearCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                       const char *pcCommandString){
  (void)xWriteBufferLen;
  (void)pcCommandString;
  sPlcBkramClear();
  sprintf(pcWriteBuffer, "BKRAM cleared.\r\n");

  return pdFALSE;
}

// rtc_reset 命令实现: RTC 恢复默认时间
static BaseType_t prvRtcResetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                     const char *pcCommandString){
  (void)xWriteBufferLen;
  (void)pcCommandString;
  RtcInitTimeDefault();
  sprintf(pcWriteBuffer, "RTC reset to default time.\r\n");

  return pdFALSE;
}

// eprom_test 命令实现: 运行整段 EPROM 自检, 参数为性能基准读写次数
static BaseType_t prvEpromTestCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                      const char *pcCommandString){
  const char *pcParam;
  BaseType_t xParamLen;
  int loops = 1000;
  uint8_t pass;

  (void)xWriteBufferLen;

  pcParam = FreeRTOS_CLIGetParameter(pcCommandString, 1, &xParamLen);
  if(pcParam != NULL){
    loops = prvParamToInt(pcParam, xParamLen);
  }
  if(loops <= 0){
    loops = 1000;
  }
  if(loops > 200000){
    loops = 200000;
  }

  // 自检会覆盖整个 EPROM(含 NVRAM/方案/病历), 仅限产线或调试环境使用
  printf("\r\n[EPROM TEST] DESTRUCTIVE: all EPROM data will be overwritten, loops=%d\r\n", loops);
  pass = sPlcEpromTest((uint32_t)loops);//自检内部取EPROM独占锁: sPLC等所有EPROM访问被阻塞, 结束时保持锁定
  printf("[EPROM TEST] %s\r\n", (pass != 0U) ? "PASS" : "FAIL");

  if(pass != 0U){
    sprintf(pcWriteBuffer, "EPROM self-test PASS (loops=%d).\r\n", loops);
  }
  else{
    sprintf(pcWriteBuffer, "EPROM self-test FAIL (loops=%d), see log above.\r\n", loops);
  }
  return pdFALSE;
}
