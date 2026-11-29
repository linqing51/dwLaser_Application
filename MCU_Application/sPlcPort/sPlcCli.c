// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcCli.c - 与板级无关的产品级 CLI 命令
// 职责: EPROM/RTC/BKRAM 等产品能力命令; 串口端口与板级硬件命令由 sPlcCliPort.c 提供
#include "sPlcCli.h"
#include "sPlcDisk.h"
#include "cli_console.h"
#include "FreeRTOS_CLI.h"
#include "FreeRTOS.h"
#include "task.h"
#include "sPlc.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

// 命令处理函数前向声明
static BaseType_t prvEpromClearCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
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

// 产品级通用命令表(在 CliProductInit 中统一注册)
static const CLI_Command_Definition_t s_cliCommands[] = {
  {
    "eprom_clear",
    "\r\neprom_clear <region>:\r\n Clears an EPROM region (all nvram fdram bkram mcu_crc lcd_crc dev_cfg log_info treatment)\r\n",
    prvEpromClearCommand,
    1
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

// 注册产品级命令与磁盘命令
void CliProductInit(void){
  size_t cnt = sizeof(s_cliCommands) / sizeof(CLI_Command_Definition_t);
  size_t i;

  for(i = 0; i < cnt; i++){
    CliRegisterCommand(&s_cliCommands[i]);
  }
  CliDiskInit();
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
