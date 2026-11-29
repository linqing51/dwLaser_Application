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
#include "FreeRTOS_CLI.h"
#include "sPlc.h"
#include "dac.h"
#include "tim.h"
#include "tempCtrLoop.h"

// 中断->任务字符队列与单字节接收缓冲(由 HAL 写入)
static QueueHandle_t s_cliRxQueue = NULL;
static uint8_t s_cliUartRxDat;

// 板级硬件命令前向声明
static BaseType_t prvLedCtrlCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString);
static BaseType_t prvDacSetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString);
static BaseType_t prvFanInfoCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString);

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

// 初始化板级移植: 队列、板级命令、产品级命令、首次中断接收
void CliPortInit(void){
  size_t cnt = sizeof(s_cliCommands) / sizeof(CLI_Command_Definition_t);
  size_t i;

  // 创建中断->任务字符队列(必须在启动中断接收前完成)
  s_cliRxQueue = xQueueCreate(CONFIG_CLI_RX_QUEUE_LEN, sizeof(char));
  configASSERT(s_cliRxQueue);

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
