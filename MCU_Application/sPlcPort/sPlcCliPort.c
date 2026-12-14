// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcCliPort.c - 硬件相关 CLI 命令(板级无关, 2026-12-03 上移公共区)
// 职责: led_ctrl/dac_set/fan_info/irq_info 四个直接操作硬件的命令, 与 system_info
//       的硬件信息行; 每处硬件都在 sPlcBoardCap.h 的能力开关/presence 宏后面,
//       板上有就执行, 没有就回一句 "not available on this board", 不删命令、不改语义。
//       队列/ISR 入口/通用命令见 sPlcPort/sPlcCli.c。
#include "cliPort.h"
#include "cli_console.h"
#include "sPlcCli.h"
#include "sPlcBoardCap.h"//板级能力开关: 有没有 DAC/ADC 等
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "timers.h"
#include "FreeRTOS_CLI.h"
#include "sPlc.h"
#include "sPlcTimBase.h"//sPlcTimIrqN/sPlcTimClockHz: 定时器实例->中断号与时钟换算
#include "sPlcFanTim.h"//风扇 PWM 周期/占空比回读
#include "sPlcBoot.h"//system_info 读取 bootloader CRC/版本
#include "version_generated.h"//构建时自动生成的Git版本信息(与bootloader共用)
#include "myConfig.h"
#if CONFIG_BOARD_HAS_PHY_DAC
#include "dac.h"//CONFIG_BOARD_DAC_HANDLE / DAC 通道定义(片内 DAC 专有; TEC DAC8 走 tim.h)
#endif
#if CONFIG_BOARD_HAS_ADC_SCAN
#include "adc.h"//CONFIG_BOARD_ADC_HANDLE
#endif
#if CONFIG_BOARD_HAS_RTC
#include "rtc.h"//CONFIG_BOARD_RTC_HANDLE / RtcGetDateTime
#endif
#if CONFIG_BOARD_HAS_TEC_DAC8
#include "tim.h"//CONFIG_BOARD_TEC_TIM_HANDLE(TEC PWM)
#endif
#include "tempCtrLoop.h"
#include "sPlcMon.h"//mon/pid 命令注册
#include "hmiDriver.h"
#include "hmiLib.h"//HMI发送统计接口
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

// 板级命令处理函数前向声明
static BaseType_t prvLedCtrlCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString);
static BaseType_t prvDacSetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString);
static BaseType_t prvFanInfoCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString);
static BaseType_t prvIrqInfoCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString);
#if defined(CONFIG_WFSWITCH_EXPERIMENTAL) && (CONFIG_WFSWITCH_EXPERIMENTAL == 1)
extern void wfswDiagPrint(char *pcWriteBuffer, size_t xWriteBufferLen);//MainApp/wfswLoop.c
extern void wfswVbusSet(uint8_t level);//MainApp/wfswLoop.c
extern void wfswTraceSet(uint8_t on);//MainApp/wfswLoop.c
extern void wfswPauseSet(uint8_t on);//MainApp/wfswLoop.c
extern void wfswMonSet(uint16_t seconds);//MainApp/wfswLoop.c
extern void wfswSniff(uint16_t seconds);//MainApp/wfswLoop.c
extern void wfswProbeRequest(uint8_t repeat);//MainApp/wfswLoop.c
static BaseType_t prvWfswCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                 const char *pcCommandString);
#endif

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
  }
#if defined(CONFIG_WFSWITCH_EXPERIMENTAL) && (CONFIG_WFSWITCH_EXPERIMENTAL == 1)
  ,{
    "wfsw",
    "\r\nwfsw [status]:\r\n Shows USB HS wireless foot switch snapshot (host/descriptors/plug/press/stats)\r\nwfsw vbus <0|1>:\r\n Drives HS VBUS enable pin (PB2) for level polarity check\r\nwfsw trace <0|1>:\r\n Enables/disables press-edge printing on CLI serial\r\nwfsw sniff [sec]:\r\n Sniffs all IN endpoints (default 10s) to find the real report endpoint\r\nwfsw pause <0|1>:\r\n Stops/resumes class polling so sniff owns EP0x81 exclusively\r\nwfsw mon [sec]:\r\n Prints every received report with tick (default 10s)\r\nwfsw probe [n]:\r\n Sends SET_IDLE/SET_PROTOCOL then GET_REPORT n times (300ms apart)\r\n",
    prvWfswCommand,
    -1
  }
#endif
};

// 板级命令注册: 由公共 CliPortInit() 调用, 板型实现只提供自己的命令表
void CliPortRegisterBoardCommands(void){
  size_t cnt = sizeof(s_cliCommands) / sizeof(CLI_Command_Definition_t);
  size_t i;

  for(i = 0; i < cnt; i ++){
    CliRegisterCommand(&s_cliCommands[i]);
  }
  // 监控/调参命令(mon/pid): 与板级外设读取强相关, 一并在此注册
  sPlcMonRegisterCommands();
}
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

// 工具: 将非 null 结尾的参数复制并转为整数(仅 dac_set 用, 本板无 DAC 时不编译)
#if CONFIG_BOARD_HAS_PHY_DAC || CONFIG_BOARD_HAS_TEC_DAC8
static int prvParamToInt(const char *pcParam, BaseType_t xLen){
  char buf[16];

  if(xLen >= (BaseType_t)sizeof(buf)){
    xLen = (BaseType_t)sizeof(buf) - 1;
  }
  memcpy(buf, pcParam, (size_t)xLen);
  buf[xLen] = 0;
  return atoi(buf);
}
#endif

// led_ctrl 命令实现: 解析参数并控制蓝色 LED
#if !defined(SET_BLUE_LED_ON) || !defined(SET_BLUE_LED_OFF)
static BaseType_t prvLedCtrlCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString){
  // 本板没有可控 LED: 命令保留(脚本兼容), 只回一条提示, 不报错、不改状态
  (void)pcCommandString;
  snprintf(pcWriteBuffer, xWriteBufferLen, "led_ctrl: " SPLC_CAP_MSG_UNAVAILABLE);
  return pdFALSE;
}
#else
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
#endif
}

// dac_set 命令实现: 直接写物理 DAC 通道(本板无 DAC 时只提示)
#if !CONFIG_BOARD_HAS_PHY_DAC && !CONFIG_BOARD_HAS_TEC_DAC8
static BaseType_t prvDacSetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString){
  (void)pcCommandString;
  snprintf(pcWriteBuffer, xWriteBufferLen, "dac_set: " SPLC_CAP_MSG_UNAVAILABLE);
  return pdFALSE;
}
#else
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
#if CONFIG_BOARD_HAS_PHY_DAC
    case 1:
      HAL_DAC_SetValue(&CONFIG_BOARD_DAC_HANDLE, DAC_CHANNEL_1, DAC_ALIGN_12B_R, (uint32_t)value);
      break;
    case 2:
      HAL_DAC_SetValue(&CONFIG_BOARD_DAC_HANDLE, DAC_CHANNEL_2, DAC_ALIGN_12B_R, (uint32_t)value);
      break;
#endif
#if CONFIG_BOARD_HAS_TEC_DAC8
    case 8:
      __HAL_TIM_SET_COMPARE(&CONFIG_BOARD_TEC_TIM_HANDLE, TIM_CHANNEL_2, (uint32_t)value);
      break;
#endif
    default:
#if CONFIG_BOARD_HAS_PHY_DAC && CONFIG_BOARD_HAS_TEC_DAC8
      sprintf(pcWriteBuffer, "Unsupported channel. Physical channels: 1, 2, 8\r\n");
#elif CONFIG_BOARD_HAS_PHY_DAC
      sprintf(pcWriteBuffer, "Unsupported channel. Physical channels: 1, 2\r\n");
#else
      sprintf(pcWriteBuffer, "Unsupported channel. Physical channels: 8\r\n");
#endif
      return pdFALSE;
  }

  sprintf(pcWriteBuffer, "DAC channel %d set to %d.\r\n", channel, value);
  return pdFALSE;
}
#endif

// fan_info 命令实现: 读取 FAN0 实测转速与当前 PWM 占空比(本板无受控风扇时只提示)
#if !defined(CONFIG_FAN0_TIM)
static BaseType_t prvFanInfoCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString){
  (void)pcCommandString;
  snprintf(pcWriteBuffer, xWriteBufferLen, "fan_info: " SPLC_CAP_MSG_UNAVAILABLE);
  return pdFALSE;
}
#else
static BaseType_t prvFanInfoCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString){
#if CONFIG_FAN_CLOSED_LOOP
  const char *modeText = "closed-loop";
#else
  const char *modeText = "open-loop";
#endif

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
  // 回读定时器真实配置: 频率/周期由 sPlcFanTim.c 按实际时钟反算, 占空比按百分比换算
  {
    size_t used = strlen(pcWriteBuffer);

    if(used < xWriteBufferLen){
      snprintf(pcWriteBuffer + used, xWriteBufferLen - used,
               "PWM: freq=%luHz period=%luus duty=%lu%%\r\n",
               (unsigned long)sPlcFanPwmFreqHz(), (unsigned long)sPlcFanPwmPeriodUs(),
               (unsigned long)sPlcFanPwmDutyPercent());
    }
  }
  return pdFALSE;
}
#endif//CONFIG_FAN0_TIM


#if defined(CONFIG_WFSWITCH_EXPERIMENTAL) && (CONFIG_WFSWITCH_EXPERIMENTAL == 1)
// wfsw 命令实现: 打印USB HS口无线脚踏的枚举/按键快照(实验性功能, 只读);
// wfsw vbus <0|1> 额外直接驱动HS口VBUS使能脚, 用于确认板级有效电平
static BaseType_t prvWfswCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                 const char *pcCommandString){
  const char *pcParam;
  const char *pcLevel;
  BaseType_t xParamLen = 0;
  BaseType_t xLevelLen = 0;

  pcParam = FreeRTOS_CLIGetParameter(pcCommandString, 1, &xParamLen);
  if((pcParam != NULL) && (xParamLen == 4U) && (strncmp(pcParam, "vbus", 4) == 0)){
    pcLevel = FreeRTOS_CLIGetParameter(pcCommandString, 2, &xLevelLen);
    if((pcLevel != NULL) && (xLevelLen == 1U) && ((pcLevel[0] == '0') || (pcLevel[0] == '1'))){
      wfswVbusSet((pcLevel[0] == '1') ? 1U : 0U);
      wfswDiagPrint(pcWriteBuffer, xWriteBufferLen);
      return pdFALSE;
    }
    snprintf(pcWriteBuffer, xWriteBufferLen, "usage: wfsw vbus <0|1>\r\n");
    return pdFALSE;
  }
  if((pcParam != NULL) && (xParamLen == 5U) && (strncmp(pcParam, "trace", 5) == 0)){//踩键沿打印开关
    pcLevel = FreeRTOS_CLIGetParameter(pcCommandString, 2, &xLevelLen);
    if((pcLevel != NULL) && (xLevelLen == 1U) && ((pcLevel[0] == '0') || (pcLevel[0] == '1'))){
      wfswTraceSet((pcLevel[0] == '1') ? 1U : 0U);
      wfswDiagPrint(pcWriteBuffer, xWriteBufferLen);
      return pdFALSE;
    }
    snprintf(pcWriteBuffer, xWriteBufferLen, "usage: wfsw trace <0|1>\r\n");
    return pdFALSE;
  }
  if((pcParam != NULL) && (xParamLen == 5U) && (strncmp(pcParam, "pause", 5) == 0)){//暂停类取数(让sniff独占端点)
    pcLevel = FreeRTOS_CLIGetParameter(pcCommandString, 2, &xLevelLen);
    if((pcLevel != NULL) && (xLevelLen == 1U) && ((pcLevel[0] == '0') || (pcLevel[0] == '1'))){
      wfswPauseSet((pcLevel[0] == '1') ? 1U : 0U);
      wfswDiagPrint(pcWriteBuffer, xWriteBufferLen);
      return pdFALSE;
    }
    snprintf(pcWriteBuffer, xWriteBufferLen, "usage: wfsw pause <0|1>\r\n");
    return pdFALSE;
  }
  if((pcParam != NULL) && (xParamLen == 3U) && (strncmp(pcParam, "mon", 3) == 0)){//逐包打印(生产取数路径)
    uint16_t seconds = 10U;
    pcLevel = FreeRTOS_CLIGetParameter(pcCommandString, 2, &xLevelLen);
    if((pcLevel != NULL) && (xLevelLen > 0U)){
      seconds = (uint16_t)atoi(pcLevel);
    }
    wfswMonSet(seconds);
    wfswDiagPrint(pcWriteBuffer, xWriteBufferLen);
    return pdFALSE;
  }
  if((pcParam != NULL) && (xParamLen == 5U) && (strncmp(pcParam, "sniff", 5) == 0)){//全端点嗅探
    uint16_t seconds = 10U;
    pcLevel = FreeRTOS_CLIGetParameter(pcCommandString, 2, &xLevelLen);
    if((pcLevel != NULL) && (xLevelLen >= 1U) && (xLevelLen <= 3U)){
      seconds = (uint16_t)atoi(pcLevel);
    }
    wfswSniff(seconds);
    snprintf(pcWriteBuffer, xWriteBufferLen, "sniff done\r\n");
    return pdFALSE;
  }
  if((pcParam != NULL) && (xParamLen == 5U) && (strncmp(pcParam, "probe", 5) == 0)){//HID控制通道探针
    uint8_t repeat = 1U;
    pcLevel = FreeRTOS_CLIGetParameter(pcCommandString, 2, &xLevelLen);
    if((pcLevel != NULL) && (xLevelLen >= 1U) && (xLevelLen <= 2U)){
      repeat = (uint8_t)atoi(pcLevel);
      if(repeat == 0U){
        repeat = 1U;
      }
    }
    wfswProbeRequest(repeat);
    snprintf(pcWriteBuffer, xWriteBufferLen, "probe queued n=%u\r\n", (unsigned)repeat);
    return pdFALSE;
  }
  wfswDiagPrint(pcWriteBuffer, xWriteBufferLen);
  return pdFALSE;
}
#endif

// irq_info / system_info 第 2 段: 读取 NVIC 实际优先级与使能状态,
// 用于确认激光脉冲中断不受 FreeRTOS 临界区影响
typedef struct{
  const char *pcName;
  IRQn_Type eIrq;
}IRQ_INFO_ITEM;

static const IRQ_INFO_ITEM s_irqInfoItems[] = {
  {"ADC", ADC_IRQn},
  {"DMA2S0 ADC", DMA2_Stream0_IRQn},
  {"USART1 HMI", USART1_IRQn},
  {"USART3 CLI", USART3_IRQn},
  {"DMA2S7 HMI_TX", DMA2_Stream7_IRQn},
  {"OTG_FS USB", OTG_FS_IRQn},
  {"OTG_HS USB", OTG_HS_IRQn}
};

// 该中断号在 NVIC->ISER 中是否已使能(负数 IRQn 无对应向量, 按未使能处理)
static uint8_t prvIrqEnabled(IRQn_Type eIrq){
  uint32_t ulIrq;

  if((int32_t)eIrq < 0){
    return 0U;
  }
  ulIrq = (uint32_t)eIrq;
  return (uint8_t)(((NVIC->ISER[ulIrq >> 5U] >> (ulIrq & 0x1FU)) & 0x1UL) != 0UL);
}

// 打印一行: 名称 + 中断号 + 优先级 + 使能; 中断号按实例反查, 换 TIM 后自动跟随
static size_t prvIrqInfoAppend(char *pcWriteBuffer, size_t xWriteBufferLen, size_t xUsed,
                               const char *pcName, IRQn_Type eIrq){
  if((int32_t)eIrq < 0){
    return CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                            "%-16s -\r\n", pcName);
  }
  return CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                          "%-16s irq=%-3d prio=%-2lu en=%d\r\n", pcName, (int)eIrq,
                          (unsigned long)NVIC_GetPriority(eIrq), (int)prvIrqEnabled(eIrq));
}

// 中断表本体: irq_info 命令与 system_info 第 2 段共用, 两处输出永不漂移
static size_t prvIrqInfoDump(char *pcWriteBuffer, size_t xWriteBufferLen, size_t xUsed){
  uint32_t i;

  xUsed = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                          "\r\nIRQ (prio 0=highest, FreeRTOS syscall floor=5, en=NVIC enabled)\r\n");
  // 两个业务定时器: 中断号由 sPlcTimIrqN() 按 BoardConfig.h 的实例宏反查
  xUsed = prvIrqInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                          "LASER TIM", sPlcTimIrqN(CONFIG_LASER_TIM));
  xUsed = prvIrqInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                          "SPLC TIM", sPlcTimIrqN(CONFIG_SPLC_TIM));
  for(i = 0U; i < (sizeof(s_irqInfoItems) / sizeof(s_irqInfoItems[0])); i ++){
    xUsed = prvIrqInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                            s_irqInfoItems[i].pcName, s_irqInfoItems[i].eIrq);
  }
  return xUsed;
}

static BaseType_t prvIrqInfoCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString){
  (void)pcCommandString;
  (void)prvIrqInfoDump(pcWriteBuffer, xWriteBufferLen, 0U);
  return pdFALSE;
}

void CliSystemInfoExtra(char *pcWriteBuffer, size_t xWriteBufferLen, size_t xUsed, uint8_t ucPart){
  uint8_t epId[4] = {0};
  HAL_StatusTypeDef epSt;
#if CONFIG_BOARD_HAS_RTC
  uint16_t year;
  uint8_t mon, day, hour, min, sec;
#endif
  uint8_t crcFail;
#if CONFIG_BOARD_HAS_PHY_DAC || CONFIG_BOARD_HAS_TEC_DAC8
  uint32_t dac1, dac2, dac8;//dac8 = TIM9 CH2 CCR(逻辑 DAC8)
#endif
#if CONFIG_BOARD_HAS_ADC_SCAN
  const char *adcStateText;
#endif
  uint32_t ulAppStoredCrc = 0xFFFFFFFFUL;
  uint32_t ulHmiCrc = 0xFFFFFFFFUL;
  uint32_t ulBootCrc;
  uint8_t ucBootMain;
  uint8_t ucBootMinor;
  char pcBootGit[BOOTLOAD_GIT_VERSION_SIZE];
#if CONFIG_BOARD_HAS_RTC
  uint32_t lRtcSel;//RCC_BDCR.RTCSEL 实测值
  const char *pcRtcClk;//RTC 时钟源名(LSE/LSI/HSE/25/NONE)
#endif
  const char *pcAppMatch;
  uint32_t ulHmiTxDrop;
  uint32_t ulHmiTxErr;

  // 第2段: 中断表与优先级(与 irq_info 同一份输出, 不在两处各写一套)
  if(ucPart == 2U){
    (void)prvIrqInfoDump(pcWriteBuffer, xWriteBufferLen, xUsed);
    return;
  }

  if(ucPart == 0U){
    // MCU 规格: 型号/封装/内核/主频/Flash/总SRAM(128K主SRAM+64K CCM)
    xUsed = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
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

    sPlcBootReadGitVersion(pcBootGit, sizeof(pcBootGit));
    ulBootCrc = sPlcBootCurrentCrc();
    ucBootMain = *((volatile uint8_t *)BOOTLOAD_MAIN_ADDRESS);
    ucBootMinor = *((volatile uint8_t *)BOOTLOAD_MINOR_ADDRESS);

    xUsed = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                             "FW APP ver=%s git=%s crc=%08lX store=%08lX match=%s rel=%d\r\n",
                             SW_VERSION, FW_VERSION_GIT, (unsigned long)ApplicationCrc,
                             (unsigned long)ulAppStoredCrc, pcAppMatch, (int)FW_RELEASE_APP_EXACT);
    xUsed = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                             "FW BOOT ver=%c.%c git=%s crc=%08lX\r\n",
                             (int)ucBootMain, (int)ucBootMinor, pcBootGit,
                             (unsigned long)ulBootCrc);

    // EPROM: 容量/分区/ID/核对结果/四区CRC失败标志
    crcFail = (uint8_t)((LD(SPCOIL_MR_CRC_FAIL) ? 1U : 0U) |
                        (LD(SPCOIL_DM_CRC_FAIL) ? 2U : 0U) |
                        (LD(SPCOIL_FD_CRC_FAIL) ? 4U : 0U) |
                        (LD(SPCOIL_BK_CRC_FAIL) ? 8U : 0U));

    if(epSt == HAL_OK){
      xUsed = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                               "EPROM ID=%02X%02X%02X%02X SZ=%luB APP=%lu CFG=%lu LOG=%lu IDSTAT=%s ",
                               epId[0], epId[1], epId[2], epId[3],
                               (unsigned long)CONFIG_EPROM_SIZE,
                               (unsigned long)CONFIG_EPROM_TREATMENT_SIZE,
                               (unsigned long)(CONFIG_EPROM_CONFIG_END - CONFIG_EPROM_CONFIG_START + 1L),
                               (unsigned long)(CONFIG_EPROM_LOGINFO_END - CONFIG_EPROM_LOGINFO_START + 1L),
                               CliSysInfoEpromIdText(epromGetIdStatus()));
    }
    else{
      xUsed = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                               "EPROM SZ=%luB APP=%lu CFG=%lu LOG=%lu IDSTAT=%s RD_ERR=%d ",
                               (unsigned long)CONFIG_EPROM_SIZE,
                               (unsigned long)CONFIG_EPROM_TREATMENT_SIZE,
                               (unsigned long)(CONFIG_EPROM_CONFIG_END - CONFIG_EPROM_CONFIG_START + 1L),
                               (unsigned long)(CONFIG_EPROM_LOGINFO_END - CONFIG_EPROM_LOGINFO_START + 1L),
                               CliSysInfoEpromIdText(epromGetIdStatus()), (int)epSt);
    }

    if(crcFail == 0U){
      xUsed = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed, "CRC=OK\r\n");
    }
    else{
      xUsed = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                               "CRC=FAIL(MR=%d DM=%d FD=%d BK=%d)\r\n",
                               (int)LD(SPCOIL_MR_CRC_FAIL), (int)LD(SPCOIL_DM_CRC_FAIL),
                               (int)LD(SPCOIL_FD_CRC_FAIL), (int)LD(SPCOIL_BK_CRC_FAIL));
    }

    return;
  }

  // TIM: 只列本板实际初始化/运行的定时器, 含 PSC/ARR/CNT/换算频率;
  // 时钟用 sPlcTimClockHz() 按总线与 APB 分频现场换算, 不再假定 84MHz
  xUsed = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                           "CLK HCLK=%luM PCLK1=%luM PCLK2=%luM\r\n",
                           (unsigned long)(HAL_RCC_GetHCLKFreq() / 1000000UL),
                           (unsigned long)(HAL_RCC_GetPCLK1Freq() / 1000000UL),
                           (unsigned long)(HAL_RCC_GetPCLK2Freq() / 1000000UL));
  xUsed = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                           "TIM name st role clk PSC ARR CNT freq\r\n");
#if defined(CONFIG_FAN0_TIM)
  xUsed = CliSysInfoAppendTim(pcWriteBuffer, xWriteBufferLen, xUsed, "T3", "FAN/FG",
                              CONFIG_FAN0_TIM,
                              CONFIG_FAN0_TIM_HANDLE.Init.Prescaler,
                              CONFIG_FAN0_TIM_HANDLE.Init.Period,
                              sPlcTimClockHz(CONFIG_FAN0_TIM));
#endif
#if defined(CONFIG_RGB_LED_TIM_HANDLE)
  xUsed = CliSysInfoAppendTim(pcWriteBuffer, xWriteBufferLen, xUsed, "T4", "RGB",
                              CONFIG_RGB_LED_TIM,
                              CONFIG_RGB_LED_TIM_HANDLE.Init.Prescaler,
                              CONFIG_RGB_LED_TIM_HANDLE.Init.Period,
                              sPlcTimClockHz(CONFIG_RGB_LED_TIM));
#endif
#if defined(CONFIG_AIM_HANDLE)
  xUsed = CliSysInfoAppendTim(pcWriteBuffer, xWriteBufferLen, xUsed, "T5", "AIM",
                              CONFIG_AIM_HANDLE.Instance,
                              CONFIG_AIM_HANDLE.Init.Prescaler,
                              CONFIG_AIM_HANDLE.Init.Period,
                              sPlcTimClockHz(CONFIG_AIM_HANDLE.Instance));
#endif
  xUsed = CliSysInfoAppendTim(pcWriteBuffer, xWriteBufferLen, xUsed, "TLAS", "LASER",
                              CONFIG_LASER_TIM,
                              CONFIG_LASER_TIM_HANDLE.Init.Prescaler,
                              CONFIG_LASER_TIM_HANDLE.Init.Period,
                              sPlcTimClockHz(CONFIG_LASER_TIM));
#if defined(CONFIG_SPK_HANDLE)
  xUsed = CliSysInfoAppendTim(pcWriteBuffer, xWriteBufferLen, xUsed, "T8", "SPK",
                              CONFIG_SPK_TIM,
                              CONFIG_SPK_HANDLE.Init.Prescaler,
                              CONFIG_SPK_HANDLE.Init.Period,
                              sPlcTimClockHz(CONFIG_SPK_TIM));
#endif
#if CONFIG_BOARD_HAS_TEC_DAC8
  xUsed = CliSysInfoAppendTim(pcWriteBuffer, xWriteBufferLen, xUsed, "T9", "DAC8/TEC", TIM9,
                              CONFIG_BOARD_TEC_TIM_HANDLE.Init.Prescaler, CONFIG_BOARD_TEC_TIM_HANDLE.Init.Period, sPlcTimClockHz(TIM9));
#endif
  xUsed = CliSysInfoAppendTim(pcWriteBuffer, xWriteBufferLen, xUsed, "TSPL", "SPLC",
                              CONFIG_SPLC_TIM,
                              CONFIG_SPLC_TIM_HANDLE.Init.Prescaler,
                              CONFIG_SPLC_TIM_HANDLE.Init.Period,
                              sPlcTimClockHz(CONFIG_SPLC_TIM));
  xUsed = CliSysInfoAppendTim(pcWriteBuffer, xWriteBufferLen, xUsed, "T2", "CLI-STAT", TIM2,
                              TIM2->PSC, 0U, sPlcTimClockHz(TIM2));
  xUsed = CliSysInfoAppendTim(pcWriteBuffer, xWriteBufferLen, xUsed, "T13", "HAL-1MS", TIM13,
                              TIM13->PSC, TIM13->ARR, sPlcTimClockHz(TIM13));
  xUsed = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                           "T-BASE LASER=%luus(target %lu) SPLC=%luus(target %lu)\r\n",
                           (unsigned long)sPlcTimGetPeriodUs(&CONFIG_LASER_TIM_HANDLE),
                           (unsigned long)CONFIG_LASER_TIM_PERIOD_US,
                           (unsigned long)sPlcTimGetPeriodUs(&CONFIG_SPLC_TIM_HANDLE),
                           (unsigned long)CONFIG_SPLC_TIM_PERIOD_US);

  // DAC: 两个真实 DAC 通道 + 逻辑 DAC8(TIM9_CH2) + 输出缓冲状态(本板无该硬件则整行省略)
#if CONFIG_BOARD_HAS_PHY_DAC || CONFIG_BOARD_HAS_TEC_DAC8
#if CONFIG_BOARD_HAS_PHY_DAC
  dac1 = HAL_DAC_GetValue(&CONFIG_BOARD_DAC_HANDLE, DAC_CHANNEL_1);
  dac2 = HAL_DAC_GetValue(&CONFIG_BOARD_DAC_HANDLE, DAC_CHANNEL_2);
#else
  dac1 = 0U;
  dac2 = 0U;
#endif
#if CONFIG_BOARD_HAS_TEC_DAC8
  dac8 = TIM9->CCR2;
#else
  dac8 = 0U;
#endif
  xUsed = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                           "DAC CH1=%lu CH2=%lu DAC8=%lu(TIM9) BUF=%s TRIG=NONE\r\n",
                           (unsigned long)dac1, (unsigned long)dac2,
                           (unsigned long)dac8,
                           ((DAC->CR & DAC_CR_BOFF1) == 0U) ? "ON" : "OFF");
#endif

  // ADC: ADC1 扫描 + DMA, 后一行给关键滤波后原始值(本板无 ADC 扫描则整段省略)
#if CONFIG_BOARD_HAS_ADC_SCAN
  adcStateText = ((CONFIG_BOARD_ADC_HANDLE.State & HAL_ADC_STATE_REG_BUSY) != 0U) ? "RUN" : "IDLE";
  xUsed = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                           "ADC1 12B %luCH DMA=%s STATE=%s\r\n",
                           (unsigned long)CONFIG_BOARD_ADC_HANDLE.Init.NbrOfConversion,
                           (CONFIG_BOARD_ADC_HANDLE.DMA_Handle != NULL) ? "ON" : "OFF", adcStateText);
  xUsed = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                           "ADC RAW LD0=%d TEC=%d NTC=%d HT0=%d LD1=%d LPD=%d FPD=%d VBAT=%d\r\n",
                           (int)NVRAM0[SPREG_ADC_0], (int)NVRAM0[SPREG_ADC_16],
                           (int)NVRAM0[SPREG_ADC_40], (int)NVRAM0[SPREG_ADC_32],
                           (int)NVRAM0[SPREG_ADC_1], (int)NVRAM0[SPREG_ADC_55],
                           (int)NVRAM0[SPREG_ADC_54], (int)NVRAM0[SPREG_ADC_60]);
#endif

  // RTC: 时钟源按 RCC_BDCR.RTCSEL 实测上报(2026-12-03 起 .ioc 由 LSI 改为 LSE, 不再写死)
#if CONFIG_BOARD_HAS_RTC
  RtcGetDateTime(&year, &mon, &day, &hour, &min, &sec);
  lRtcSel = (uint32_t)((RCC->BDCR & RCC_BDCR_RTCSEL) >> RCC_BDCR_RTCSEL_Pos);
  pcRtcClk = (lRtcSel == 1U) ? "LSE" : (lRtcSel == 2U) ? "LSI" :
             (lRtcSel == 3U) ? "HSE/25" : "NONE";
  xUsed = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                           "RTC %s %04u-%02u-%02u %02u:%02u:%02u P=%lu/%lu STATE=%s\r\n",
                           pcRtcClk,
                           (unsigned int)year, (unsigned int)mon, (unsigned int)day,
                           (unsigned int)hour, (unsigned int)min, (unsigned int)sec,
                           (unsigned long)CONFIG_BOARD_RTC_HANDLE.Init.AsynchPrediv,
                           (unsigned long)CONFIG_BOARD_RTC_HANDLE.Init.SynchPrediv,
                           (CONFIG_BOARD_RTC_HANDLE.State == HAL_RTC_STATE_READY) ? "READY" : "BUSY");
#endif

  // HMI: 串口/波特率/当前页面/操作步骤/复位与恢复状态; IMG_CRC为最近一次屏幕固件升级写入值
  ulHmiTxDrop = hmiUartGetTxDropCount();
  ulHmiTxErr = hmiUartGetTxErrorCount();
  if((ulHmiCrc == 0U) || (ulHmiCrc == 0xFFFFFFFFUL)){
    xUsed = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                             "HMI USART1 %lu PAGE=%d STEP=%d RST=%d RSTORE=%d UPD=%d WARN=%d IMG_CRC=NA DRV=%d TX_DROP=%lu TX_ERR=%lu\r\n",
                             (unsigned long)hmiUartGetBaud(),
                             (int)NVRAM0[EM_DC_PAGE], (int)NVRAM0[EM_HMI_OPERA_STEP],
                             (int)LD(R_DCHMI_RESET_DONE), (int)LD(R_DCHMI_RESTORE_DONE),
                             (int)LD(R_DCHMI_UPDATEUI_DONE), (int)LD(R_DCHMI_DISPLAY_WARN),
                             (int)FIRMWARE_VER, (unsigned long)ulHmiTxDrop, (unsigned long)ulHmiTxErr);
  }
  else{
    xUsed = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                             "HMI USART1 %lu PAGE=%d STEP=%d RST=%d RSTORE=%d UPD=%d WARN=%d IMG_CRC=%08lX DRV=%d TX_DROP=%lu TX_ERR=%lu\r\n",
                             (unsigned long)hmiUartGetBaud(),
                             (int)NVRAM0[EM_DC_PAGE], (int)NVRAM0[EM_HMI_OPERA_STEP],
                             (int)LD(R_DCHMI_RESET_DONE), (int)LD(R_DCHMI_RESTORE_DONE),
                             (int)LD(R_DCHMI_UPDATEUI_DONE), (int)LD(R_DCHMI_DISPLAY_WARN),
                             (unsigned long)ulHmiCrc, (int)FIRMWARE_VER,
                             (unsigned long)ulHmiTxDrop, (unsigned long)ulHmiTxErr);
  }
}
