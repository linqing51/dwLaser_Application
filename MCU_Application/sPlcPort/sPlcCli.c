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
#include "treatment.h"    //病历区调试命令(患者/记录读写与校验)依赖
#include "treatmentHmi.h" //写命令固件门控(treatmentHmiDebugWriteBlock: 治疗/核对/USB流程中禁止写)
#include "hmiLib.h"       //HMI串口运行期波特率(hmiUartGetBaud/hmiUartSetBaud)
#include "sPlcWatchdog.h" //独立看门狗状态查询与使能开关(watchdog 命令)
#include "term.h"         //统一终端输出: 彩色/串行化, 多行输出走 term_printf 不经共享输出缓冲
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
// 病历区调试命令
static BaseType_t prvRecStatCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString);
static BaseType_t prvRecListCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString);
static BaseType_t prvRecPatCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString);
static BaseType_t prvRecShowCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString);
static BaseType_t prvRecCheckCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                     const char *pcCommandString);
static BaseType_t prvRecDelPatCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                      const char *pcCommandString);
static BaseType_t prvRecDelRecCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                      const char *pcCommandString);
static BaseType_t prvRecDemoCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString);
// sPLC 寄存器调试命令
static BaseType_t prvRegMapCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString);
static BaseType_t prvRegGetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString);
static BaseType_t prvRegDumpCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString);
static BaseType_t prvRegSetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString);
static BaseType_t prvRegBitGetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                      const char *pcCommandString);
static BaseType_t prvRegBitSetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                      const char *pcCommandString);
// HMI 串口波特率命令
static BaseType_t prvHmiBaudCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString);
// 独立看门狗命令(状态查询与上电使能开关)
static BaseType_t prvWatchdogCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                     const char *pcCommandString);
// 破坏性写命令门控(实现见下文 prvWriteGated): 1=已拒绝, 0=放行
static uint8_t prvWriteGated(const char *cmd);
// 调试命令统一返回空缓冲(实现见下文)
static BaseType_t prvDbgDone(char *pcWriteBuffer);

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
  },
  {
    "rec_stat",
    "\r\nrec_stat:\r\n Shows treatment area summary (patients, records, free/used bytes, DM counters, row sizes)\r\n",
    prvRecStatCommand,
    0
  },
  {
    "rec_list",
    "\r\nrec_list [start] [count]:\r\n Lists patients by table index (default 0 10, count<=32)\r\n",
    prvRecListCommand,
    -1
  },
  {
    "rec_pat",
    "\r\nrec_pat <id>:\r\n Shows one patient (AR id, name, gender, age) and its treatment records\r\n",
    prvRecPatCommand,
    1
  },
  {
    "rec_show",
    "\r\nrec_show <index>:\r\n Shows one treatment record with all decoded fields\r\n",
    prvRecShowCommand,
    1
  },
  {
    "rec_check",
    "\r\nrec_check:\r\n Read-only consistency scan: row counts vs DM counters and row validity\r\n",
    prvRecCheckCommand,
    0
  },
  {
    "rec_del_pat",
    "\r\nrec_del_pat <id> confirm:\r\n DESTRUCTIVE: deletes a patient and all of its records (needs trailing 'confirm')\r\n",
    prvRecDelPatCommand,
    2
  },
  {
    "rec_del_rec",
    "\r\nrec_del_rec <index> confirm:\r\n DESTRUCTIVE: deletes one treatment record by index (needs trailing 'confirm')\r\n",
    prvRecDelRecCommand,
    2
  },
  {
    "rec_demo",
    "\r\nrec_demo <recMin> <recMax> confirm:\r\n DESTRUCTIVE: fills area with demo patients until full (needs trailing 'confirm')\r\n",
    prvRecDemoCommand,
    3
  },
  {
    "reg_map",
    "\r\nreg_map:\r\n Shows sPLC register address ranges (MR/DM/R/EM/T/X/Y/SPREG/SPCOIL/TMP)\r\n",
    prvRegMapCommand,
    0
  },
  {
    "reg_get",
    "\r\nreg_get <word_addr>:\r\n Reads one 16-bit register (dec + hex + range name)\r\n",
    prvRegGetCommand,
    1
  },
  {
    "reg_dump",
    "\r\nreg_dump <start> [count]:\r\n Dumps 16-bit registers as hex (default 16 words, count<=64)\r\n",
    prvRegDumpCommand,
    -1
  },
  {
    "reg_set",
    "\r\nreg_set <word_addr> <value> confirm:\r\n Writes one 16-bit register (value accepts 0x prefix, needs trailing 'confirm')\r\n",
    prvRegSetCommand,
    3
  },
  {
    "reg_bit",
    "\r\nreg_bit <bit_addr>:\r\n Reads one coil bit (bit_addr = word_addr * 16 + bit)\r\n",
    prvRegBitGetCommand,
    1
  },
  {
    "reg_bit_set",
    "\r\nreg_bit_set <bit_addr> <0|1|t> confirm:\r\n CAUTION: resets/sets/toggles a coil bit (needs trailing 'confirm')\r\n",
    prvRegBitSetCommand,
    3
  },
  {
    "hmi_baud",
    "\r\nhmi_baud [<rate>|default] confirm:\r\n Shows or changes the HMI UART baud rate at runtime (persisted in NVRAM; screen must match)\r\n",
    prvHmiBaudCommand,
    -1
  },
  {
    "watchdog",
    "\r\nwatchdog [status|on|off] [confirm]:\r\n Shows IWDG state (cfg/running/timeout/reset cause); on|off persist the boot enable flag in NVRAM\r\n",
    prvWatchdogCommand,
    -1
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
  if(prvWriteGated("eprom_clear") != 0U){
    return prvDbgDone(pcWriteBuffer);
  }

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
  if(prvWriteGated("bkram_clear") != 0U){
    return prvDbgDone(pcWriteBuffer);
  }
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
  if(prvWriteGated("eprom_test") != 0U){
    return prvDbgDone(pcWriteBuffer);
  }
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

//============================================================================
// 调试命令公共工具
//============================================================================
// 参数转长整数: 支持十进制/0x十六进制/负号(strtol base=0), 参数超长截断
static long prvParamToLong(const char *pcParam, BaseType_t xLen){
  char buf[20];

  if(pcParam == NULL){
    return 0L;
  }
  if(xLen >= (BaseType_t)sizeof(buf)){
    xLen = (BaseType_t)sizeof(buf) - 1;
  }
  memcpy(buf, pcParam, (size_t)xLen);
  buf[xLen] = 0;
  return strtol(buf, NULL, 0);
}

// 参数是否整词等于指定确认令牌(不接受前缀缩写, 防止误触发破坏性命令)
static uint8_t prvParamIs(const char *pcParam, BaseType_t xLen, const char *token){
  size_t n = strlen(token);

  if((pcParam == NULL) || ((size_t)xLen != n)){
    return 0U;
  }
  return (memcmp(pcParam, token, n) == 0) ? 1U : 0U;
}

// 调试命令统一返回空缓冲: 多行输出已经 term_printf 直接写终端(每行一次调用保证不与日志交错)
static BaseType_t prvDbgDone(char *pcWriteBuffer){
  pcWriteBuffer[0] = 0;
  return pdFALSE;
}

// 破坏性写命令的固件门控: 治疗/核对/导入导出流程中一律拒绝(固件硬门控, 不只靠文档约束)
// 返回 1 表示已拒绝并打印原因(调用方直接 prvDbgDone 返回), 0 表示放行
static uint8_t prvWriteGated(const char *cmd){
  uint8_t why = treatmentHmiDebugWriteBlock();

  if(why == 0U){
    return 0U;
  }
  term_printf("%s: refused, %s (page=%u)\r\n", cmd,
              (why == 1U) ? "treatment/verify flow in progress" : "USB import/export in progress",
              (unsigned)NVRAM0[EM_DC_PAGE]);
  term_printf("%s: run it in standby/record pages only\r\n", cmd);
  return 1U;
}

//============================================================================
// sPLC 寄存器调试命令
//   寄存器模型见 config/<board>/sPlcConfig.h: NVRAM0[] 为 16bit 字阵列,
//   字地址按 MR/DM/R/EM/T/TD/X/Y/SPREG/SPCOIL/TMP 顺序连续排布;
//   位地址 = 字地址 * 16 + 位号, 位读写走 LD/SSET/RRES/FLIP。
//============================================================================
static const char* prvRegRangeName(uint32_t wordAdr){
  if(wordAdr <= (uint32_t)MR_END){ return "MR"; }
  if(wordAdr <= (uint32_t)DM_END){ return "DM"; }
  if(wordAdr <= (uint32_t)R_END){ return "R"; }
  if(wordAdr <= (uint32_t)EM_END){ return "EM"; }
  if(wordAdr <= (uint32_t)T_100MS_END){ return "T"; }
  if(wordAdr <= (uint32_t)T_100MS_ENA_END){ return "T_ENA"; }
  if(wordAdr <= (uint32_t)TD_100MS_END){ return "TD"; }
  if(wordAdr <= (uint32_t)X_END){ return "X"; }
  if(wordAdr <= (uint32_t)Y_END){ return "Y"; }
  if(wordAdr <= (uint32_t)SPREG_END){ return "SPREG"; }
  if(wordAdr <= (uint32_t)SPCOIL_END){ return "SPCOIL"; }
  if(wordAdr <= (uint32_t)TMP_END){ return "TMP"; }
  return "?";
}

// reg_map: 打印字寄存器分区表
static BaseType_t prvRegMapCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString){
  (void)xWriteBufferLen;
  (void)pcCommandString;

  term_printf("REG MAP (word=16bit, bit=word*16+n, total=%ld words)\r\n",
              (long)CONFIG_NVRAM_SIZE);
  term_printf(" MR     %4ld..%-4ld (%ld)\r\n", (long)MR_START, (long)MR_END, (long)CONFIG_MR_SIZE);
  term_printf(" DM     %4ld..%-4ld (%ld) power-retained\r\n", (long)DM_START, (long)DM_END, (long)CONFIG_DM_SIZE);
  term_printf(" R      %4ld..%-4ld (%ld)\r\n", (long)R_START, (long)R_END, (long)CONFIG_R_SIZE);
  term_printf(" EM     %4ld..%-4ld (%ld)\r\n", (long)EM_START, (long)EM_END, (long)CONFIG_EM_SIZE);
  term_printf(" T      %4ld..%-4ld (%ld)\r\n", (long)T_1MS_START, (long)T_100MS_END, (long)(CONFIG_T_1MS_SIZE + CONFIG_T_10MS_SIZE + CONFIG_T_100MS_SIZE));
  term_printf(" T_ENA  %4ld..%-4ld (%ld)\r\n", (long)T_1MS_ENA_START, (long)T_100MS_ENA_END, (long)(CONFIG_T_1MS_ENA_SIZE + CONFIG_T_10MS_ENA_SIZE + CONFIG_T_100MS_ENA_SIZE));
  term_printf(" TD     %4ld..%-4ld (%ld)\r\n", (long)TD_1MS_START, (long)TD_100MS_END, (long)(CONFIG_TD_1MS_SIZE + CONFIG_TD_10MS_SIZE + CONFIG_TD_100MS_SIZE));
  term_printf(" X      %4ld..%-4ld (%ld)\r\n", (long)X_START, (long)X_END, (long)CONFIG_X_SIZE);
  term_printf(" Y      %4ld..%-4ld (%ld)\r\n", (long)Y_START, (long)Y_END, (long)CONFIG_Y_SIZE);
  term_printf(" SPREG  %4ld..%-4ld (%ld)\r\n", (long)SPREG_START, (long)SPREG_END, (long)CONFIG_SPREG_SIZE);
  term_printf(" SPCOIL %4ld..%-4ld (%ld)\r\n", (long)SPCOIL_START, (long)SPCOIL_END, (long)CONFIG_SPCOIL_SIZE);
  term_printf(" TMP    %4ld..%-4ld (%ld)\r\n", (long)TMP_START, (long)TMP_END, (long)CONFIG_TMP_SIZE);
  return prvDbgDone(pcWriteBuffer);
}

// reg_get: 读单个字寄存器
static BaseType_t prvRegGetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString){
  const char *p;
  BaseType_t len;
  long adr;
  int16_t v;

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  adr = prvParamToLong(p, len);
  if((adr < 0L) || (adr >= (long)CONFIG_NVRAM_SIZE)){
    term_printf("reg_get: address out of range 0..%ld\r\n", (long)(CONFIG_NVRAM_SIZE - 1));
    return prvDbgDone(pcWriteBuffer);
  }
  v = NVRAM0[adr];
  term_printf("[%4ld] %-5s = %6d (0x%04X)\r\n",
              adr, prvRegRangeName((uint32_t)adr), (int)v, (uint16_t)v);
  return prvDbgDone(pcWriteBuffer);
}

// reg_dump: 连续字寄存器十六进制转储(每行 8 字)
static BaseType_t prvRegDumpCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString){
  const char *p;
  BaseType_t len;
  long start;
  long count = 16L;
  long i, j;
  char line[96];

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  if(p == NULL){
    term_printf("reg_dump: usage reg_dump <start> [count], start 0..%ld count 1..64\r\n",
                (long)(CONFIG_NVRAM_SIZE - 1));
    return prvDbgDone(pcWriteBuffer);
  }
  start = prvParamToLong(p, len);
  p = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
  if(p != NULL){
    count = prvParamToLong(p, len);
  }
  if((start < 0L) || (start >= (long)CONFIG_NVRAM_SIZE) || (count <= 0L)){
    term_printf("reg_dump: usage reg_dump <start> [count], start 0..%ld count 1..64\r\n",
                (long)(CONFIG_NVRAM_SIZE - 1));
    return prvDbgDone(pcWriteBuffer);
  }
  if(count > 64L){
    count = 64L;
  }
  if((start + count) > (long)CONFIG_NVRAM_SIZE){
    count = (long)CONFIG_NVRAM_SIZE - start;//越界自动截断, 不报错
  }
  term_printf("DUMP %4ld..%-4ld %-5s (%ld words)\r\n",
              start, start + count - 1L, prvRegRangeName((uint32_t)start), count);
  for(i = 0L; i < count; i += 8L){
    int off = sprintf(line, "%04lX:", (unsigned long)(start + i));
    for(j = 0L; (j < 8L) && ((i + j) < count); j++){
      off += sprintf(line + off, " %04X", (uint16_t)NVRAM0[start + i + j]);
    }
    term_printf("%s\r\n", line);
  }
  return prvDbgDone(pcWriteBuffer);
}

// reg_set: 写单个字寄存器(须确认令牌)
static BaseType_t prvRegSetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString){
  const char *p;
  BaseType_t len;
  long adr;
  long value;
  int16_t oldV;

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  adr = prvParamToLong(p, len);
  p = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
  value = prvParamToLong(p, len);
  p = FreeRTOS_CLIGetParameter(pcCommandString, 3, &len);
  if(prvParamIs(p, len, "confirm") == 0U){
    term_printf("reg_set: refused, append 'confirm' to write (reg_set <addr> <value> confirm)\r\n");
    return prvDbgDone(pcWriteBuffer);
  }
  if((adr < 0L) || (adr >= (long)CONFIG_NVRAM_SIZE) || (value < -32768L) || (value > 65535L)){
    term_printf("reg_set: address 0..%ld, value -32768..65535\r\n", (long)(CONFIG_NVRAM_SIZE - 1));
    return prvDbgDone(pcWriteBuffer);
  }
  if(prvWriteGated("reg_set") != 0U){
    return prvDbgDone(pcWriteBuffer);
  }
  oldV = NVRAM0[adr];
  NVRAM0[adr] = (int16_t)(uint16_t)value;
  term_printf("[%4ld] %-5s: %d (0x%04X) -> %d (0x%04X)\r\n",
              adr, prvRegRangeName((uint32_t)adr), (int)oldV, (uint16_t)oldV,
              (int)NVRAM0[adr], (uint16_t)NVRAM0[adr]);
  return prvDbgDone(pcWriteBuffer);
}

// reg_bit: 读单个线圈位
static BaseType_t prvRegBitGetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                      const char *pcCommandString){
  const char *p;
  BaseType_t len;
  long bit;

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  bit = prvParamToLong(p, len);
  if((bit < 0L) || (bit >= ((long)CONFIG_NVRAM_SIZE * 16L))){
    term_printf("reg_bit: bit address 0..%ld\r\n", ((long)CONFIG_NVRAM_SIZE * 16L) - 1L);
    return prvDbgDone(pcWriteBuffer);
  }
  term_printf("BIT %5ld (word %4ld bit %2ld) %-5s = %u\r\n",
              bit, bit / 16L, bit % 16L,
              prvRegRangeName((uint32_t)(bit / 16L)), (unsigned)LD((uint16_t)bit));
  return prvDbgDone(pcWriteBuffer);
}

// reg_bit_set: 位复位/置位/翻转(须确认令牌)
static BaseType_t prvRegBitSetCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                      const char *pcCommandString){
  const char *p;
  BaseType_t len;
  long bit;
  uint8_t before;

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  bit = prvParamToLong(p, len);
  p = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
  if((bit < 0L) || (bit >= ((long)CONFIG_NVRAM_SIZE * 16L)) ||
     (prvParamIs(p, len, "0") == 0U && prvParamIs(p, len, "1") == 0U && prvParamIs(p, len, "t") == 0U)){
    term_printf("reg_bit_set: usage reg_bit_set <bit_addr> <0|1|t> confirm\r\n");
    return prvDbgDone(pcWriteBuffer);
  }
  p = FreeRTOS_CLIGetParameter(pcCommandString, 3, &len);
  if(prvParamIs(p, len, "confirm") == 0U){
    term_printf("reg_bit_set: refused, append 'confirm' to write\r\n");
    return prvDbgDone(pcWriteBuffer);
  }
  if(prvWriteGated("reg_bit_set") != 0U){
    return prvDbgDone(pcWriteBuffer);
  }
  before = LD((uint16_t)bit);
  p = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
  if(prvParamIs(p, len, "t") != 0U){
    FLIP((uint16_t)bit);
  }
  else if(prvParamIs(p, len, "1") != 0U){
    SSET((uint16_t)bit);
  }
  else{
    RRES((uint16_t)bit);
  }
  term_printf("BIT %5ld (word %4ld bit %2ld) %-5s: %u -> %u\r\n",
              bit, bit / 16L, bit % 16L,
              prvRegRangeName((uint32_t)(bit / 16L)), (unsigned)before, (unsigned)LD((uint16_t)bit));
  return prvDbgDone(pcWriteBuffer);
}

//============================================================================
// 病历区调试命令(全部经 treatment.h 一级 API, 不直接碰 EPROM 地址)
//============================================================================
// 错误码转短文本
static const char* prvRecErrName(treatmentEpromErr_t e){
  switch(e){
    case TREATMENT_EPROM_OK: return "OK";
    case TREATMENT_EPROM_ERR_PARAM: return "PARAM";
    case TREATMENT_EPROM_ERR_FULL: return "FULL";
    case TREATMENT_EPROM_ERR_EMPTY: return "EMPTY";
    case TREATMENT_EPROM_ERR_IO: return "IO";
    case TREATMENT_EPROM_ERR_PATIENT_NOT_FOUND: return "PATIENT_NOT_FOUND";
    case TREATMENT_EPROM_ERR_PATIENT_FULL: return "PATIENT_FULL";
    case TREATMENT_EPROM_ERR_POWER_LOW: return "POWER_LOW";
    default: return "UNKNOWN";
  }
}

static char prvGenderChar(uint8_t gender){
  if(gender == (uint8_t)MALE){ return 'M'; }
  if(gender == (uint8_t)FEMALE){ return 'F'; }
  return '?';
}

static const char* prvMagicName(uint8_t magic){
  switch(magic){
    case ROW_MAGIC_COMMIT: return "COMMIT";
    case ROW_MAGIC_PENDING: return "PENDING";
    case ROW_MAGIC_TOMB: return "TOMB";
    case ROW_MAGIC_BLANK: return "BLANK";
    default: return "?";
  }
}

static const char* prvPulseName(uint8_t pulse){
  if(pulse == (uint8_t)LASER_MODE_CW){ return "CW"; }
  if(pulse == (uint8_t)LASER_MODE_MP){ return "MP"; }
  return "--";
}

// 打印治疗记录单行(RTC/E/时间/功率 为现场最常看的四项)
static void prvRecPrintRecordLine(uint16_t index, const treatmentRecord_t *r){
  int32_t energy = r->releaseEnergy;

  term_printf("  #%4u rtc=%04u-%02u-%02u %02u:%02u:%02u power=%dW E=%ld.%01ldJ T=%lds pulse=%s\r\n",
              index, (unsigned)(2000U + r->rtcYear), (unsigned)r->rtcMonth, (unsigned)r->rtcDay,
              (unsigned)r->rtcHour, (unsigned)r->rtcMinute, (unsigned)r->rtcSecond,
              (int)r->laserPower,
              (long)(energy / 10), (long)((energy >= 0) ? (energy % 10) : ((-energy) % 10)),
              (long)r->releaseTime, prvPulseName((uint8_t)((r->modeScheme >> 5) & 0x03U)));
}

// rec_stat: 病历区总体规模与计数一致性摘要
static BaseType_t prvRecStatCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString){
  uint16_t pats = treatmentGetPatientCount();
  uint16_t recs = treatmentGetRecordCount();
  uint32_t total = (uint32_t)CONFIG_EPROM_TREATMENT_SIZE;
  uint32_t freeB = treatmentGetFreeBytes();
  uint32_t usedB = (freeB < total) ? (total - freeB) : 0U;
  uint32_t pct = (total != 0U) ? ((usedB * 100U) / total) : 0U;

  (void)xWriteBufferLen;
  (void)pcCommandString;

  term_printf("REC STAT\r\n");
  term_printf(" block  = 0x%04lX..0x%04lX size=%lu\r\n",
              (unsigned long)CONFIG_EPROM_TREATMENT_START,
              (unsigned long)CONFIG_EPROM_TREATMENT_END, (unsigned long)total);
  term_printf(" tables : patients=%u records=%u\r\n", (unsigned)pats, (unsigned)recs);
  term_printf(" DM     : patient_num=%d record_num=%d next_id=%d\r\n",
              (int)NVRAM0[DM_TREATMENT_PATIENT_NUM], (int)NVRAM0[DM_TREATMENT_NUM],
              (int)NVRAM0[DM_TREATMENT_NEXT_ID]);
  term_printf(" space  : free=%lu used=%lu (%lu%%)\r\n",
              (unsigned long)freeB, (unsigned long)usedB, (unsigned long)pct);
  term_printf(" limits : cap_all_records=%u phys_patients=%u writeBlocked=%u\r\n",
              (unsigned)treatmentEpromGetCapacity(), (unsigned)TREATMENT_PHYSICAL_PATIENT_CAP,
              (unsigned)treatmentWriteBlocked());
  term_printf(" rows   : patient=%uB record=%uB\r\n",
              (unsigned)CONFIG_EPROM_PATIENT_RECORD_SIZE, (unsigned)CONFIG_EPROM_TREATMENT_RECORD_SIZE);
  return prvDbgDone(pcWriteBuffer);
}

// rec_list: 按表内索引分批列出患者
static BaseType_t prvRecListCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString){
  const char *p;
  BaseType_t len;
  long start = 0L;
  long count = 10L;
  uint16_t total = treatmentGetPatientCount();
  uint16_t idx;
  patientRecord_t rows[8];

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  if(p != NULL){
    start = prvParamToLong(p, len);
  }
  p = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
  if(p != NULL){
    count = prvParamToLong(p, len);
  }
  if((start < 0L) || (count <= 0L)){
    term_printf("rec_list: usage rec_list [start] [count]\r\n");
    return prvDbgDone(pcWriteBuffer);
  }
  if(count > 32L){
    count = 32L;//单次输出上限, 避免刷屏与长时间占用终端
  }
  term_printf("REC LIST patients=%u start=%ld count=%ld\r\n", (unsigned)total, start, count);
  idx = (uint16_t)start;
  while((idx < total) && (count > 0L)){
    uint16_t got = treatmentPatientReadRows(idx, (uint8_t*)rows, (uint16_t)sizeof(rows));
    uint16_t i;

    if(got == 0U){
      break;
    }
    for(i = 0U; (i < got) && (count > 0L) && ((uint16_t)(idx + i) < total); i++){
      const patientRecord_t *pr = &rows[i];

      if(pr->id == CONFIG_EPROM_TREATMENT_SLOT_EMPTY){
        term_printf("[%4u] BLANK\r\n", (unsigned)(idx + i));
      }
      else{
        term_printf("[%4u] AR %04u %c %3u  %.*s\r\n",
                    (unsigned)(idx + i), (unsigned)pr->id, prvGenderChar(pr->gender),
                    (unsigned)pr->age, (int)CONFIG_TREATMENT_NAME_LEN, pr->name);
      }
      count--;
    }
    idx = (uint16_t)(idx + got);
  }
  if((uint16_t)start >= total){
    term_printf("(no patient at index %ld, total=%u)\r\n", start, (unsigned)total);
  }
  return prvDbgDone(pcWriteBuffer);
}

// rec_pat: 患者资料 + 该患者记录列表(单次扫描, 最多显示 20 条)
static BaseType_t prvRecPatCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString){
  const char *p;
  BaseType_t len;
  long id;
  uint16_t idx = 0U;
  patientRecord_t pat;
  treatmentEpromErr_t e;
  uint16_t total = treatmentGetRecordCount();
  uint16_t cur = 0U;
  uint16_t shown = 0U;
  treatmentRecord_t rows[6];

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  id = prvParamToLong(p, len);
  if((id <= 0L) || (id > (long)PATIENT_ID_LIMIT)){
    term_printf("rec_pat: usage rec_pat <id>, id 1..%u\r\n", (unsigned)PATIENT_ID_LIMIT);
    return prvDbgDone(pcWriteBuffer);
  }
  e = treatmentPatientFind((uint16_t)id, &idx);
  if(e != TREATMENT_EPROM_OK){
    term_printf("rec_pat: AR %04ld not found (%s)\r\n", id, prvRecErrName(e));
    return prvDbgDone(pcWriteBuffer);
  }
  e = treatmentPatientGetByIndex(idx, &pat);
  if(e != TREATMENT_EPROM_OK){
    term_printf("rec_pat: read index %u failed (%s)\r\n", (unsigned)idx, prvRecErrName(e));
    return prvDbgDone(pcWriteBuffer);
  }
  term_printf("PATIENT idx=%u AR %04u %c age=%u name=%.*s records=%u\r\n",
              (unsigned)idx, (unsigned)pat.id, prvGenderChar(pat.gender), (unsigned)pat.age,
              (int)CONFIG_TREATMENT_NAME_LEN, pat.name,
              (unsigned)treatmentGetRecordCountForPatient(pat.id));

  while(cur < total){
    uint16_t got = treatmentRecordReadRows(cur, (uint8_t*)rows, (uint16_t)sizeof(rows));
    uint16_t i;

    if(got == 0U){
      break;
    }
    // 批量读返回递减序: rows[0] 对应最高索引 cur+got-1, 倒序遍历才能按索引升序打印
    for(i = got; i > 0U; i--){
      const treatmentRecord_t *rr = &rows[i - 1U];

      if(rr->patientId == pat.id){
        if(shown < 20U){
          prvRecPrintRecordLine((uint16_t)(cur + (got - i)), rr);
          shown++;
        }
        else if(shown == 20U){
          term_printf("  ... more records omitted\r\n");
          shown++;
        }
      }
    }
    cur = (uint16_t)(cur + got);
  }
  return prvDbgDone(pcWriteBuffer);
}

// rec_show: 单条记录全字段(含状态机与方案/脉宽)
static BaseType_t prvRecShowCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString){
  const char *p;
  BaseType_t len;
  long index;
  treatmentRecord_t r;
  treatmentEpromErr_t e;
  uint8_t wave;
  uint8_t proto;
  uint16_t pidx = 0U;
  patientRecord_t pat;
  uint8_t hasPat = 0U;

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  index = prvParamToLong(p, len);
  if((index < 0L) || (index >= (long)treatmentGetRecordCount())){
    term_printf("rec_show: index 0..%ld\r\n", (long)treatmentGetRecordCount() - 1L);
    return prvDbgDone(pcWriteBuffer);
  }
  e = treatmentRecordGetByIndex((uint16_t)index, &r);
  if(e != TREATMENT_EPROM_OK){
    term_printf("rec_show: read index %ld failed (%s)\r\n", index, prvRecErrName(e));
    return prvDbgDone(pcWriteBuffer);
  }
  wave = (uint8_t)((r.waveProto >> 4) & 0x0FU);
  proto = (uint8_t)(r.waveProto & 0x0FU);
  if((treatmentPatientFind(r.patientId, &pidx) == TREATMENT_EPROM_OK) &&
     (treatmentPatientGetByIndex(pidx, &pat) == TREATMENT_EPROM_OK)){
    hasPat = 1U;
  }
  term_printf("RECORD #%ld\r\n", index);
  term_printf(" patient  = AR %04u %c age=%u %s\r\n",
              (unsigned)r.patientId, (hasPat != 0U) ? prvGenderChar(pat.gender) : '?',
              (hasPat != 0U) ? (unsigned)pat.age : 0U,
              (hasPat != 0U) ? pat.name : "(orphan)");
  term_printf(" state    = %s (0x%02X) recSeq=%u\r\n",
              prvMagicName(r.magic), (unsigned)r.magic, (unsigned)r.recSeq);
  term_printf(" dose     : power=%dW energy=%ld.%01ldJ time=%lds\r\n",
              (int)r.laserPower, (long)(r.releaseEnergy / 10),
              (long)((r.releaseEnergy >= 0) ? (r.releaseEnergy % 10) : ((-r.releaseEnergy) % 10)),
              (long)r.releaseTime);
  term_printf(" scheme   : wave=%s protocol=%s pulse=%s index=%u\r\n",
              treatmentLaserWaveName((LASER_WAVE_ENUM)wave),
              treatmentProtocolName((PROTOCOL_ENUM)proto),
              prvPulseName((uint8_t)((r.modeScheme >> 5) & 0x03U)),
              (unsigned)(r.modeScheme & 0x1FU));
  term_printf(" pulse    : posWidth=%ums negWidth=%ums\r\n",
              (unsigned)r.posWidth, (unsigned)r.negWidth);
  term_printf(" rtc      = %04u-%02u-%02u %02u:%02u:%02u\r\n",
              (unsigned)(2000U + r.rtcYear), (unsigned)r.rtcMonth, (unsigned)r.rtcDay,
              (unsigned)r.rtcHour, (unsigned)r.rtcMinute, (unsigned)r.rtcSecond);
  return prvDbgDone(pcWriteBuffer);
}

// rec_check: 只读一致性扫描(计数 vs DM, 行有效性)
static BaseType_t prvRecCheckCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                     const char *pcCommandString){
  uint16_t apiP = treatmentGetPatientCount();
  uint16_t apiR = treatmentGetRecordCount();
  uint16_t scanP = 0U;
  uint16_t scanR = 0U;
  uint16_t badP = 0U;
  uint16_t badR = 0U;
  uint16_t idx = 0U;
  patientRecord_t prows[8];
  treatmentRecord_t rrows[6];
  uint8_t fail = 0U;

  (void)xWriteBufferLen;
  (void)pcCommandString;

  // 患者表: 逐行校验 id/性别/年龄/名字终止符
  while(idx < apiP){
    uint16_t got = treatmentPatientReadRows(idx, (uint8_t*)prows, (uint16_t)sizeof(prows));
    uint16_t i;

    if(got == 0U){
      break;
    }
    for(i = 0U; i < got; i++){
      const patientRecord_t *pr = &prows[i];

      scanP++;
      if((pr->id == 0U) || (pr->id > PATIENT_ID_LIMIT) ||
         ((pr->gender != (uint8_t)MALE) && (pr->gender != (uint8_t)FEMALE)) ||
         (pr->age > PATIENT_AGE_LIMIT) ||
         (memchr(pr->name, 0, sizeof(pr->name)) == NULL)){
        badP++;
      }
    }
    idx = (uint16_t)(idx + got);
  }

  // 记录表: 逐行校验状态机/外键/波与协议 nibble
  idx = 0U;
  while(idx < apiR){
    uint16_t got = treatmentRecordReadRows(idx, (uint8_t*)rrows, (uint16_t)sizeof(rrows));
    uint16_t i;

    if(got == 0U){
      break;
    }
    for(i = 0U; i < got; i++){
      const treatmentRecord_t *rr = &rrows[i];
      uint8_t wave = (uint8_t)((rr->waveProto >> 4) & 0x0FU);
      uint8_t proto = (uint8_t)(rr->waveProto & 0x0FU);

      scanR++;
      if((rr->magic != ROW_MAGIC_COMMIT) || (rr->patientId == 0U) ||
         (rr->patientId == CONFIG_EPROM_TREATMENT_SLOT_EMPTY) ||
         (wave < (uint8_t)WAVE_450) || (wave > (uint8_t)WAVE_1470_980) ||
         (proto > (uint8_t)eCustiom)){
        badR++;
      }
    }
    idx = (uint16_t)(idx + got);
  }

  term_printf("REC CHECK\r\n");
  term_printf(" patients: api=%u scanned=%u bad=%u dm=%d\r\n",
              (unsigned)apiP, (unsigned)scanP, (unsigned)badP, (int)NVRAM0[DM_TREATMENT_PATIENT_NUM]);
  term_printf(" records : api=%u scanned=%u bad=%u dm=%d\r\n",
              (unsigned)apiR, (unsigned)scanR, (unsigned)badR, (int)NVRAM0[DM_TREATMENT_NUM]);
  if((scanP != apiP) || (scanR != apiR) ||
     (NVRAM0[DM_TREATMENT_PATIENT_NUM] != (int16_t)apiP) ||
     (NVRAM0[DM_TREATMENT_NUM] != (int16_t)apiR) ||
     (badP != 0U) || (badR != 0U)){
    fail = 1U;
  }
  term_printf(" RESULT   : %s\r\n", (fail == 0U) ? "PASS" : "FAIL");
  return prvDbgDone(pcWriteBuffer);
}

// rec_del_pat: 删除患者并级联删其记录(须 confirm)
static BaseType_t prvRecDelPatCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                      const char *pcCommandString){
  const char *p;
  BaseType_t len;
  long id;
  treatmentEpromErr_t e;

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  id = prvParamToLong(p, len);
  p = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
  if(prvParamIs(p, len, "confirm") == 0U){
    term_printf("rec_del_pat: refused, append 'confirm' (rec_del_pat <id> confirm)\r\n");
    return prvDbgDone(pcWriteBuffer);
  }
  if((id <= 0L) || (id > (long)PATIENT_ID_LIMIT)){
    term_printf("rec_del_pat: id 1..%u\r\n", (unsigned)PATIENT_ID_LIMIT);
    return prvDbgDone(pcWriteBuffer);
  }
  if(prvWriteGated("rec_del_pat") != 0U){
    return prvDbgDone(pcWriteBuffer);
  }
  e = treatmentPatientDelete((uint16_t)id);
  term_printf("rec_del_pat AR %04ld: %s\r\n", id, prvRecErrName(e));
  return prvDbgDone(pcWriteBuffer);
}

// rec_del_rec: 按索引删除单条记录(须 confirm)
static BaseType_t prvRecDelRecCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                      const char *pcCommandString){
  const char *p;
  BaseType_t len;
  long index;
  treatmentEpromErr_t e;

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  index = prvParamToLong(p, len);
  p = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
  if(prvParamIs(p, len, "confirm") == 0U){
    term_printf("rec_del_rec: refused, append 'confirm' (rec_del_rec <index> confirm)\r\n");
    return prvDbgDone(pcWriteBuffer);
  }
  if((index < 0L) || (index >= (long)treatmentGetRecordCount())){
    term_printf("rec_del_rec: index 0..%ld\r\n", (long)treatmentGetRecordCount() - 1L);
    return prvDbgDone(pcWriteBuffer);
  }
  if(prvWriteGated("rec_del_rec") != 0U){
    return prvDbgDone(pcWriteBuffer);
  }
  e = treatmentRecordDeleteByIndex((uint16_t)index);
  term_printf("rec_del_rec #%ld: %s\r\n", index, prvRecErrName(e));
  return prvDbgDone(pcWriteBuffer);
}

// rec_demo: 追加虚拟病历直到写满(须 confirm; 耗时长, 只用于容量与压力验证)
static BaseType_t prvRecDemoCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString){
  const char *p;
  BaseType_t len;
  long recMin = 0L;
  long recMax = 0L;
  uint16_t patsWritten = 0U;
  uint16_t recsWritten = 0U;
  treatmentDemoErr_t e;

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  recMin = prvParamToLong(p, len);
  p = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
  recMax = prvParamToLong(p, len);
  p = FreeRTOS_CLIGetParameter(pcCommandString, 3, &len);
  if(prvParamIs(p, len, "confirm") == 0U){
    term_printf("rec_demo: refused, append 'confirm' (rec_demo <recMin> <recMax> confirm)\r\n");
    return prvDbgDone(pcWriteBuffer);
  }
  if((recMin < 0L) || (recMin > 30L) || (recMax < recMin) || (recMax > 30L)){
    term_printf("rec_demo: recMin/recMax 0..30 and recMin <= recMax (0 0 = default 5..19)\r\n");
    return prvDbgDone(pcWriteBuffer);
  }
  if(prvWriteGated("rec_demo") != 0U){
    return prvDbgDone(pcWriteBuffer);
  }
  term_printf("rec_demo: appending until full, please wait...\r\n");
  e = treatmentDemoGenerate((uint32_t)xTaskGetTickCount(),
                            (uint8_t)recMin, (uint8_t)recMax, 0U,
                            &patsWritten, &recsWritten);
  term_printf("rec_demo: %s patients+%u records+%u free=%lu\r\n",
              (e == TREATMENT_DEMO_OK) ? "OK" : "FAIL",
              (unsigned)patsWritten, (unsigned)recsWritten,
              (unsigned long)treatmentGetFreeBytes());
  return prvDbgDone(pcWriteBuffer);
}

//============================================================================
// HMI 串口波特率命令: 运行期修改 USART1 波特率并落盘, 不再依赖 CubeMX 固定值
//============================================================================
static BaseType_t prvHmiBaudCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString){
  const char *p;
  BaseType_t len;
  const char *p2;
  BaseType_t len2;
  uint32_t target;
  uint8_t r;

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  if(p == NULL){
    term_printf("HMI UART baud: current=%lu stored=%lu default=%lu\r\n",
                (unsigned long)hmiUartGetBaud(), (unsigned long)hmiUartStoredBaud(),
                (unsigned long)CONFIG_GDDC_UART_BAUDRATE);
    term_printf(" range=%lu..%lu step=100; usage: hmi_baud <rate|default> confirm\r\n",
                (unsigned long)CONFIG_GDDC_UART_BAUDRATE_MIN,
                (unsigned long)CONFIG_GDDC_UART_BAUDRATE_MAX);
    return prvDbgDone(pcWriteBuffer);
  }
  p2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len2);
  if(prvParamIs(p2, len2, "confirm") == 0U){
    term_printf("hmi_baud: refused, append 'confirm' (set the screen to the same rate first)\r\n");
    return prvDbgDone(pcWriteBuffer);
  }
  if(prvWriteGated("hmi_baud") != 0U){
    return prvDbgDone(pcWriteBuffer);
  }
  if(prvParamIs(p, len, "default") != 0U){
    target = (uint32_t)CONFIG_GDDC_UART_BAUDRATE;
  }
  else{
    long v = prvParamToLong(p, len);

    if(v <= 0L){
      term_printf("hmi_baud: bad rate, usage: hmi_baud <rate|default> confirm\r\n");
      return prvDbgDone(pcWriteBuffer);
    }
    target = (uint32_t)v;
  }
  r = hmiUartSetBaud(target);
  if(r == 0U){
    term_printf("hmi_baud: applied and saved, current=%lu (screen must use the same rate)\r\n",
                (unsigned long)hmiUartGetBaud());
  }
  else if(r == 1U){
    term_printf("hmi_baud: invalid, range=%lu..%lu step=100\r\n",
                (unsigned long)CONFIG_GDDC_UART_BAUDRATE_MIN,
                (unsigned long)CONFIG_GDDC_UART_BAUDRATE_MAX);
  }
  else{
    term_printf("hmi_baud: reconfig FAILED, rolled back to %lu\r\n",
                (unsigned long)hmiUartGetBaud());
  }
  return prvDbgDone(pcWriteBuffer);
}

//============================================================================
// 独立看门狗命令: 寄存器级 IWDG(见 sPlcWatchdog.c), 不依赖 CubeMX 配置
//   status  : 只读打印配置/运行/窗口/喂狗次数/上次复位是否由看门狗触发
//   on|off  : 写 DM 区使能开关并落盘(需 confirm); on 立即启动, off 仅对下次上电生效
//============================================================================
static void prvWatchdogPrint(void){
  term_printf("watchdog: cfg=%u running=%u timeout=%lums pr=%lu reload=%lu feeds=%lu lastreset=%s\r\n",
              (unsigned)sPlcWatchdogGetEnableCfg(), (unsigned)sPlcWatchdogIsRunning(),
              (unsigned long)sPlcWatchdogTimeoutMs(),
              (unsigned long)sPlcWatchdogPrescaler(), (unsigned long)sPlcWatchdogReload(),
              (unsigned long)sPlcWatchdogFeedCount(),
              (sPlcWatchdogLastResetIwdg() != 0U) ? "IWDG" : "other");
}

static BaseType_t prvWatchdogCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                     const char *pcCommandString){
  const char *p;
  BaseType_t len;
  const char *p2;
  BaseType_t len2;
  uint8_t en;

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  if((p == NULL) || (prvParamIs(p, len, "status") != 0U)){
    prvWatchdogPrint();
    term_printf(" usage: watchdog on|off confirm\r\n");
    return prvDbgDone(pcWriteBuffer);
  }
  if(prvParamIs(p, len, "on") != 0U){
    en = 1U;
  }
  else if(prvParamIs(p, len, "off") != 0U){
    en = 0U;
  }
  else{
    term_printf("watchdog: bad argument, usage: watchdog [status|on|off] [confirm]\r\n");
    return prvDbgDone(pcWriteBuffer);
  }
  p2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len2);
  if(prvParamIs(p2, len2, "confirm") == 0U){
    term_printf("watchdog: refused, append 'confirm' (watchdog %s confirm)\r\n",
                (en != 0U) ? "on" : "off");
    return prvDbgDone(pcWriteBuffer);
  }
  if(prvWriteGated("watchdog") != 0U){
    return prvDbgDone(pcWriteBuffer);
  }
  if(sPlcWatchdogSetEnableCfg(en) != 0U){
    term_printf("watchdog: failed to store config\r\n");
    return prvDbgDone(pcWriteBuffer);
  }
  prvWatchdogPrint();
  if(en == 0U){
    term_printf("watchdog: stored off for next power-up; a running IWDG cannot be stopped"
                " (only reset clears it)\r\n");
  }
  return prvDbgDone(pcWriteBuffer);
}
