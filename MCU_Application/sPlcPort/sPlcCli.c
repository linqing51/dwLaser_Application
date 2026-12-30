// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcCli.c - 与板级无关的产品级 CLI 命令
// 职责: EPROM/RTC/BKRAM 等产品能力命令; 串口端口与板级硬件命令由 sPlcCliPort.c 提供
#include "sPlcCli.h"
#include "sPlcCal.h"
#include "sPlcDisk.h"
#include "cli_console.h"
#include "FreeRTOS_CLI.h"
#include "FreeRTOS.h"
#include "task.h"
#include "sPlc.h"
#include "sPlcInstrTest.h"//splc_test: sPLC 指令功能测试命令
#include "treatment.h"    //病历区调试命令(患者/记录读写与校验)依赖
#include "treatmentHmi.h" //写命令固件门控(treatmentHmiDebugWriteBlock: 治疗/核对/USB流程中禁止写)
#include "dcHmiApp.h"     //time_input: 开机密码阶段强制进入RTC时间设置页(页面6)
#include "tempCtrLoop.h"  //cal fan: 标定结果接入风扇闭环(fanCalApply)与控制器实例
#include "hmiLib.h"       //HMI串口运行期波特率(hmiUartGetBaud/hmiUartSetBaud)
#include "sPlcWatchdog.h" //独立看门狗状态只读查询(watchdog 命令)
#include "sPlcBus.h"      //总线/设备注册表查询(bus_list/dev_list/bus_tree/bus_scan 与 i2c_mux)
#if defined(CONFIG_I2CMUX_BUS)
#include "sPlcI2cMux.h"   //PCA9546 多路复用器通道读写(i2c_mux 命令)
#endif
#include "term.h"         //统一终端输出: 彩色/串行化, 多行输出走 term_printf 不经共享输出缓冲
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "cliPort.h"//CLI 端口公共核心: 队列/ISR 入口/通用命令注册
#include "cli_console.h"//CliRegisterCommand
#include "queue.h"
#include "timers.h"
#include "sPlcBoot.h"//boot_update: bootloader 校验/备份/擦写公共核心
#include "sPlcDiskPort.h"//U 盘在位检测与挂载
#include "sPlcUsbLock.h"//U 盘业务互斥锁
#include "libcpu.h"//softDelayUs/softDelayMs 与 DWT 精度自检
#include <stdarg.h>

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
static BaseType_t prvRtcClkCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString);
static BaseType_t prvTimeInputCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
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
// 公共总线/设备拓扑诊断命令
static BaseType_t prvBusListCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString);
static BaseType_t prvDevListCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString);
static BaseType_t prvBusTreeCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString);
static BaseType_t prvBusScanCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString);
#if defined(CONFIG_I2CMUX_BUS)
// PCA9546 I2C 多路复用器通信自检命令(i2c_mux)
static BaseType_t prvI2cMuxCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString);
#endif
#if (defined(CONFIG_FAN0_TIM) && (CONFIG_FAN_CLOSED_LOOP == 1))
// 风扇转速范围自动标定命令(扫描占空比-转速, 结果写 EPROM 配置区)
static BaseType_t prvFanCalCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString);
#endif
// 破坏性写命令门控(实现见下文 prvWriteGated): 1=已拒绝, 0=放行
static uint8_t prvWriteGated(const char *cmd);
// 调试命令统一返回空缓冲(实现见下文)
static BaseType_t prvDbgDone(char *pcWriteBuffer);

// 产品级通用命令表(在 CliProductInit 中统一注册)
static const CLI_Command_Definition_t s_cliCommands[] = {
  {
    "eprom_clear",
    "\r\neprom_clear <region> [confirm]:\r\n Clears an EPROM region (all nvram fdram bkram mcu_crc lcd_crc dev_cfg log_info treatment)\r\n dev_cfg is the return-to-factory maintenance entry (serial + calibration): needs a trailing 'confirm'.\r\n",
    prvEpromClearCommand,
    -1//参数数不限: dev_cfg 的二次确认要读第 2 个参数, 固定 1 会让 confirm 形式被 CLI 核心直接拒掉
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
    "rtc_clk",
    "\r\nrtc_clk:\r\n Shows RTC clock source (LSE/LSI/STOP) and the 'LSE bad' backup-domain memory\r\n"
    " rtc_clk retry confirm: clears that memory so the next power-up re-probes LSE\r\n"
    " rtc_clk reselect confirm: clears magic+memory so the next power-up fully re-inits RTC (time returns to build time)\r\n",
    prvRtcClkCommand,
    -1
  },
  {
    "time_input",
    "\r\ntime_input:\r\n Forces HMI RTC time-setting page (page 6); only at boot passcode stage\r\n"
    " time_input set <yyyy> <mm> <dd> <hh> <mi>: submit values via the page OK path\r\n",
    prvTimeInputCommand,
    -1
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
    "\r\nwatchdog [status]:\r\n Shows IWDG state (cfg/running/timeout/reset cause); read-only, boot enable is set on the diagnosis page key\r\n",
    prvWatchdogCommand,
    -1
  }
#if defined(CONFIG_I2CMUX_BUS)
  ,{
    "i2c_mux",
    "\r\ni2c_mux [test|ch <0-3>|raw <hex>]:\r\n Reads PCA9546 control register; 'test' verifies all channels, 'ch n' one channel, 'raw m' raw mask 0-F\r\n",
    prvI2cMuxCommand,
    -1
  }
#endif
  ,{
    "bus_list",
    "\r\nbus_list:\r\n Lists registered I2C/SPI buses (type, backend, parent, mux channel, device count)\r\n",
    prvBusListCommand,
    0
  }
  ,{
    "dev_list",
    "\r\ndev_list:\r\n Lists registered devices (name, bus, address/CS, driver/priv flags)\r\n",
    prvDevListCommand,
    0
  }
  ,{
    "bus_tree",
    "\r\nbus_tree:\r\n Prints ASCII topology tree of registered buses, MUX segments and devices\r\n",
    prvBusTreeCommand,
    0
  }
  ,{
    "bus_scan",
    "\r\nbus_scan <bus>:\r\n Scans I2C addresses 0x08..0x77 on a registered bus/segment (SPI has no ACK scan)\r\n",
    prvBusScanCommand,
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
  // sPLC 指令功能测试命令(splc_test): 产品级自检入口
  sPlcInstrTestRegisterCommands();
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
      if(map[i].cmd == CLEAR_EPROM_DEVICE_CONFIG){//设备配置区: 人工维护入口, 必须二次确认(AI_RULES 0.8.3)
        BaseType_t xConfirmLen;
        const char *pcConfirm = FreeRTOS_CLIGetParameter(pcCommandString, 2, &xConfirmLen);
        if((pcConfirm == NULL) || (xConfirmLen != 7) || (strncmp(pcConfirm, "confirm", 7) != 0)){
          sprintf(pcWriteBuffer, "This erases serial & power/fan/therm calibration. Type 'eprom_clear dev_cfg confirm'.\r\n");
          return pdFALSE;
        }
      }
      clearEprom(map[i].cmd);
      if(map[i].cmd == CLEAR_EPROM_TREATMENT){
        //同步清零DM计数与内部序号, 避免清区后rec_check因DM计数未归零判FAIL
        treatmentEpromErr_t te = treatmentEpromClear();
        if(te != TREATMENT_EPROM_OK){
          sprintf(pcWriteBuffer, "EPROM region 'treatment' cleared, counter sync failed (%d).\r\n", (int)te);
          found = 1;
          break;
        }
      }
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

// rtc_clk 命令实现: RTC 时基来源与降级记忆(2026-12-25, DEF-RTC-001)
//   rtc_clk                 查看时基(LSE/LSI/STOP)、RTC 是否可用、"LSE 坏"记忆
//   rtc_clk retry confirm   清"LSE 坏"记忆; 下次上电重新试 LSE(换晶振/修好起振后用)
//   rtc_clk reselect confirm 连魔法字一起清: 下次上电完整重初始化(时间回构建时刻),
//                           用于"RTC 已停走但备份域魔法字还在, 永远不会重新选源"的僵持状态
static BaseType_t prvRtcClkCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString){
  const char *p;
  const char *pConfirm;
  BaseType_t len;
  BaseType_t lenConfirm;

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  if(p == NULL){
    sprintf(pcWriteBuffer,
            "rtc_clk: source=%s hw=%s lse_bad_mem=%u\r\n"
            " LSI source means the time drifts: set the clock after replacing the 32.768kHz crystal\r\n",
            RtcClockSourceName(),
            (RtcClockHwReady() != 0U) ? "ok" : "DOWN",
            (unsigned)RtcClockRememberedLsi());
    return pdFALSE;
  }
  pConfirm = FreeRTOS_CLIGetParameter(pcCommandString, 2, &lenConfirm);
  if((pConfirm == NULL) || (lenConfirm != 7) || (strncmp(pConfirm, "confirm", 7) != 0)){
    sprintf(pcWriteBuffer, "rtc_clk: usage 'rtc_clk | retry | reselect' + ' confirm'\r\n");
    return pdFALSE;
  }
  if((len == 5) && (strncmp(p, "retry", 5) == 0)){
    RtcClockForgetLseFailure();
    sprintf(pcWriteBuffer, "rtc_clk: LSE-failure memory cleared, power up again to re-probe LSE\r\n");
    return pdFALSE;
  }
  if((len == 8) && (strncmp(p, "reselect", 8) == 0)){
    RtcClockForceReselect();
    sprintf(pcWriteBuffer, "rtc_clk: RTC will be re-initialized at next power-up (time -> build time)\r\n");
    return pdFALSE;
  }
  sprintf(pcWriteBuffer, "rtc_clk: usage 'rtc_clk | retry | reselect' + ' confirm'\r\n");
  return pdFALSE;
}

// time_input 命令实现:
//   time_input                         开机密码阶段强制进入页面6(不依赖电池掉电判据)
//   time_input set <yyyy> <mm> <dd> <hh> <mi>  在页面6按OK路径提交一组时间值, 回显校验结果
// set 子命令与屏幕OK键走完成同一函数(timeInputConfirm), 用于脚本化验证成功/早于构建/非法三类分支
static BaseType_t prvTimeInputCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                      const char *pcCommandString){
  const char *p;
  BaseType_t len;
  uint16_t step;
  int year, month, day, hour, minute;
  int8_t result;
  TickType_t t0;

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  if(p == NULL){//无参数: 仅请求切页
    step = NVRAM0[EM_HMI_OPERA_STEP];
    if(step == (uint16_t)FSMSTEP_TIME_INPUT){
      sprintf(pcWriteBuffer, "time_input: already active (step=%u)\r\n", (unsigned)step);
      return pdFALSE;
    }
    if((step != (uint16_t)FSMSTEP_WAIT_ENTER_PASSCODE) && (step != (uint16_t)FSMSTEP_PASSCODE_INPUT)){
      sprintf(pcWriteBuffer, "time_input: rejected, only at boot passcode stage (step=%u)\r\n", (unsigned)step);
      return pdFALSE;
    }
    timeInputRequestPage();
    sprintf(pcWriteBuffer, "time_input: request queued, page 6 opens on next HMI loop\r\n");
    return pdFALSE;
  }
  if((len != 3) || (strncmp(p, "set", 3) != 0)){
    sprintf(pcWriteBuffer, "usage: time_input | time_input set <yyyy> <mm> <dd> <hh> <mi>\r\n");
    return pdFALSE;
  }
  p = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
  if(p == NULL){
    sprintf(pcWriteBuffer, "usage: time_input set <yyyy> <mm> <dd> <hh> <mi>\r\n");
    return pdFALSE;
  }
  year = prvParamToInt(p, len);
  p = FreeRTOS_CLIGetParameter(pcCommandString, 3, &len);
  if(p == NULL){
    sprintf(pcWriteBuffer, "usage: time_input set <yyyy> <mm> <dd> <hh> <mi>\r\n");
    return pdFALSE;
  }
  month = prvParamToInt(p, len);
  p = FreeRTOS_CLIGetParameter(pcCommandString, 4, &len);
  if(p == NULL){
    sprintf(pcWriteBuffer, "usage: time_input set <yyyy> <mm> <dd> <hh> <mi>\r\n");
    return pdFALSE;
  }
  day = prvParamToInt(p, len);
  p = FreeRTOS_CLIGetParameter(pcCommandString, 5, &len);
  if(p == NULL){
    sprintf(pcWriteBuffer, "usage: time_input set <yyyy> <mm> <dd> <hh> <mi>\r\n");
    return pdFALSE;
  }
  hour = prvParamToInt(p, len);
  p = FreeRTOS_CLIGetParameter(pcCommandString, 6, &len);
  if(p == NULL){
    sprintf(pcWriteBuffer, "usage: time_input set <yyyy> <mm> <dd> <hh> <mi>\r\n");
    return pdFALSE;
  }
  minute = prvParamToInt(p, len);

  step = NVRAM0[EM_HMI_OPERA_STEP];
  if((step != (uint16_t)FSMSTEP_TIME_INPUT) ||
     (NVRAM0[EM_DC_PAGE] != (uint16_t)GDDC_PAGE_TIME_INPUT)){
    sprintf(pcWriteBuffer, "time_input set: rejected, page 6 not active (step=%u page=%u)\r\n",
            (unsigned)step, (unsigned)NVRAM0[EM_DC_PAGE]);
    return pdFALSE;
  }
  if(timeInputRequestApply((uint16_t)year, (uint8_t)month, (uint8_t)day,
                           (uint8_t)hour, (uint8_t)minute) != 0U){
    sprintf(pcWriteBuffer, "time_input set: busy, previous request pending\r\n");
    return pdFALSE;
  }
  t0 = xTaskGetTickCount();
  while((timeInputApplyStatus() < 0) &&
        ((xTaskGetTickCount() - t0) < pdMS_TO_TICKS(600))){
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  result = timeInputApplyStatus();
  switch(result){
    case 1:
      sprintf(pcWriteBuffer, "time_input set: OK, RTC set to %04d-%02d-%02d %02d:%02d, back to passcode in 1s\r\n",
              year, month, day, hour, minute);
      break;
    case 2:
      sprintf(pcWriteBuffer, "time_input set: rejected, earlier than build time\r\n");
      break;
    case 0:
      sprintf(pcWriteBuffer, "time_input set: rejected, invalid date/time\r\n");
      break;
    default:
      sprintf(pcWriteBuffer, "time_input set: no HMI response (timeout)\r\n");
      break;
  }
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
         (proto > (uint8_t)eEndolift)){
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
//   CLI 不提供开关写入口: 使能开关仅经诊断页按键 GDDC_PAGE_DIAGNOSIS_KEY_WATCHDOG 修改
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

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  if((p == NULL) || (prvParamIs(p, len, "status") != 0U)){
    prvWatchdogPrint();
    term_printf("watchdog: boot enable is set only on the diagnosis page key,"
                " no CLI write access\r\n");
    return prvDbgDone(pcWriteBuffer);
  }
  term_printf("watchdog: read-only, usage: watchdog [status]\r\n");
  return prvDbgDone(pcWriteBuffer);
}

//============================================================================
// 总线/设备拓扑诊断命令(bus_list / dev_list / bus_tree / bus_scan)
//============================================================================
static const char *prvBusTypeName(sPlcBusType_t type){
  switch(type){
    case SPLC_BUS_TYPE_I2C: return "I2C";
    case SPLC_BUS_TYPE_SPI: return "SPI";
    case SPLC_BUS_TYPE_CAN: return "CAN";
    default:                return "?";
  }
}

static const char *prvBusBackendName(sPlcBusBackend_t backend){
  switch(backend){
    case SPLC_BUS_BACKEND_HW:   return "HW";
    case SPLC_BUS_BACKEND_SOFT: return "SW";
    default:                    return "?";
  }
}

static const char *prvBusStatusName(sPlcBusStatus_t st){
  switch(st){
    case SPLC_BUS_OK:          return "OK";
    case SPLC_BUS_ERR:         return "ERR";
    case SPLC_BUS_BUSY:        return "BUSY";
    case SPLC_BUS_TIMEOUT:     return "TIMEOUT";
    case SPLC_BUS_NACK:        return "NACK";
    case SPLC_BUS_PARAM:       return "PARAM";
    case SPLC_BUS_NOTFOUND:    return "NOTFOUND";
    case SPLC_BUS_UNSUPPORTED: return "UNSUPPORTED";
    default:                   return "UNKNOWN";
  }
}

static uint8_t prvBusDeviceCount(const sPlcBus_t *bus){
  uint8_t i, n = 0U;
  for(i = 0U; i < SPLC_DEV_MAX; i++){
    sPlcDev_t *dev = sPlcDevAt(i);
    if((dev != NULL) && (dev->bus == bus)){
      n++;
    }
  }
  return n;
}

static BaseType_t prvBusListCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString){
  uint8_t slot;
  uint8_t ord = 0U;
  (void)xWriteBufferLen;
  (void)pcCommandString;

  term_printf("bus_list: total=%u\r\n", (unsigned)sPlcBusCount());
  for(slot = 0U; slot < SPLC_BUS_MAX; slot++){
    sPlcBus_t *bus = sPlcBusAt(slot);
    if(bus == NULL){
      continue;
    }
    if(bus->parent == NULL){
      term_printf("bus_list: [%u] %s type=%s backend=%s class=ROOT devs=%u\r\n",
                  (unsigned)ord, bus->name, prvBusTypeName(bus->type),
                  prvBusBackendName(bus->backend), (unsigned)prvBusDeviceCount(bus));
    }
    else{
      term_printf("bus_list: [%u] %s type=%s backend=%s class=SEG parent=%s mux=0x%02X ch=0x%02X devs=%u\r\n",
                  (unsigned)ord, bus->name, prvBusTypeName(bus->type),
                  prvBusBackendName(bus->backend), bus->parent->name,
                  (unsigned)bus->parentAddr, (unsigned)bus->parentChannel,
                  (unsigned)prvBusDeviceCount(bus));
    }
    ord++;
  }
  return prvDbgDone(pcWriteBuffer);
}

static BaseType_t prvDevListCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString){
  uint8_t slot;
  uint8_t ord = 0U;
  (void)xWriteBufferLen;
  (void)pcCommandString;

  term_printf("dev_list: total=%u\r\n", (unsigned)sPlcDevCount());
  for(slot = 0U; slot < SPLC_DEV_MAX; slot++){
    sPlcDev_t *dev = sPlcDevAt(slot);
    if(dev == NULL){
      continue;
    }
    if((dev->bus != NULL) && (dev->bus->type == SPLC_BUS_TYPE_SPI)){
      term_printf("dev_list: [%u] %s bus=%s type=SPI cs=%u drv=%s priv=%s\r\n",
                  (unsigned)ord, dev->name, dev->bus->name, (unsigned)dev->addr,
                  (dev->drv != NULL) ? "set" : "-", (dev->priv != NULL) ? "set" : "-");
    }
    else{
      term_printf("dev_list: [%u] %s bus=%s type=%s addr=0x%02X drv=%s priv=%s\r\n",
                  (unsigned)ord, dev->name, (dev->bus != NULL) ? dev->bus->name : "-",
                  (dev->bus != NULL) ? prvBusTypeName(dev->bus->type) : "?",
                  (unsigned)dev->addr, (dev->drv != NULL) ? "set" : "-",
                  (dev->priv != NULL) ? "set" : "-");
    }
    ord++;
  }
  return prvDbgDone(pcWriteBuffer);
}

static void prvBusTreePrint(const sPlcBus_t *bus, uint8_t depth){
  char pad[SPLC_BUS_MAX * 2U + 1U];
  uint8_t i, n;
  uint8_t slot;
  uint8_t d = (depth < SPLC_BUS_MAX) ? depth : (uint8_t)(SPLC_BUS_MAX - 1U);

  n = (uint8_t)(d * 2U);
  if(n > (SPLC_BUS_MAX * 2U)){
    n = (uint8_t)(SPLC_BUS_MAX * 2U);
  }
  for(i = 0U; i < n; i++){
    pad[i] = ' ';
  }
  pad[n] = '\0';
  if(bus->parent == NULL){
    term_printf("%s%s (%s,%s)\r\n", pad, bus->name, prvBusTypeName(bus->type),
                prvBusBackendName(bus->backend));
  }
  else{
    term_printf("%s%s (%s,%s) mux@0x%02X ch=0x%02X\r\n", pad, bus->name,
                prvBusTypeName(bus->type), prvBusBackendName(bus->backend),
                (unsigned)bus->parentAddr, (unsigned)bus->parentChannel);
  }
  for(slot = 0U; slot < SPLC_DEV_MAX; slot++){
    sPlcDev_t *dev = sPlcDevAt(slot);
    if((dev != NULL) && (dev->bus == bus)){
      if(bus->type == SPLC_BUS_TYPE_SPI){
        term_printf("%s  dev %s cs=%u\r\n", pad, dev->name, (unsigned)dev->addr);
      }
      else{
        term_printf("%s  dev %s @0x%02X\r\n", pad, dev->name, (unsigned)dev->addr);
      }
    }
  }
  if(d < (uint8_t)(SPLC_BUS_MAX - 1U)){
    for(slot = 0U; slot < SPLC_BUS_MAX; slot++){
      sPlcBus_t *child = sPlcBusAt(slot);
      if((child != NULL) && (child->parent == bus)){
        prvBusTreePrint(child, (uint8_t)(d + 1U));
      }
    }
  }
}

static BaseType_t prvBusTreeCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString){
  uint8_t slot;
  uint8_t roots = 0U;
  (void)xWriteBufferLen;
  (void)pcCommandString;

  term_printf("BUS TREE (static registry)\r\n");
  for(slot = 0U; slot < SPLC_BUS_MAX; slot++){
    sPlcBus_t *bus = sPlcBusAt(slot);
    if((bus != NULL) && (bus->parent == NULL)){
      prvBusTreePrint(bus, 0U);
      roots++;
    }
  }
  if(roots == 0U){
    term_printf("(no bus registered)\r\n");
  }
  term_printf("bus_tree: buses=%u devs=%u\r\n",
              (unsigned)sPlcBusCount(), (unsigned)sPlcDevCount());
  return prvDbgDone(pcWriteBuffer);
}

static BaseType_t prvBusScanCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString){
  const char *p;
  BaseType_t len;
  char name[SPLC_BUS_NAME_MAX];
  sPlcBus_t *bus;
  uint8_t a;
  uint8_t found = 0U;

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  if((p == NULL) || (len <= 0)){
    term_printf("bus_scan: usage bus_scan <bus> (use bus_list to see bus names)\r\n");
    return prvDbgDone(pcWriteBuffer);
  }
  if(len >= (BaseType_t)sizeof(name)){
    len = (BaseType_t)sizeof(name) - 1;
  }
  memcpy(name, p, (size_t)len);
  name[len] = '\0';
  bus = sPlcBusFind(name);
  if(bus == NULL){
    term_printf("bus_scan: bus '%s' not found (use bus_list)\r\n", name);
    return prvDbgDone(pcWriteBuffer);
  }
  if(bus->type != SPLC_BUS_TYPE_I2C){
    term_printf("bus_scan: %s type=%s, only I2C supports address scan; use bus_tree/dev_list for SPI/CAN\r\n",
                bus->name, prvBusTypeName(bus->type));
    return prvDbgDone(pcWriteBuffer);
  }
  term_printf("bus_scan: bus=%s I2C 7bit 0x08..0x77\r\n", bus->name);
  for(a = 0x08U; a <= 0x77U; a++){
    uint16_t addr8 = (uint16_t)(((uint16_t)a) << 1);
    sPlcBusStatus_t st;
    // 段扫描跳过父总线上的 MUX 本体地址, 它不属于该下游段挂载设备
    if((bus->parent != NULL) && (addr8 == bus->parentAddr)){
      continue;
    }
    st = sPlcBusProbe(bus, addr8);
    if(st == SPLC_BUS_OK){
      term_printf("bus_scan: found 0x%02X\r\n", (unsigned)a);
      found++;
    }
    else if(st == SPLC_BUS_NACK){
      continue;
    }
    else if(st == SPLC_BUS_UNSUPPORTED){
      term_printf("bus_scan: unsupported by adapter (use bus_tree/dev_list)\r\n");
      return prvDbgDone(pcWriteBuffer);
    }
    else{
      term_printf("bus_scan: aborted at 0x%02X: %s (run reset_mcu if bus is stuck)\r\n",
                  (unsigned)a, prvBusStatusName(st));
      return prvDbgDone(pcWriteBuffer);
    }
  }
  if(found == 0U){
    term_printf("bus_scan: no device ACK\r\n");
  }
  else{
    term_printf("bus_scan: done, found=%u\r\n", (unsigned)found);
  }
  return prvDbgDone(pcWriteBuffer);
}

#if defined(CONFIG_I2CMUX_BUS)
static const char *prvI2cMuxHalName(HAL_StatusTypeDef st){
  switch(st){
    case HAL_OK:      return "OK";
    case HAL_ERROR:   return "ERROR";
    case HAL_BUSY:    return "BUSY";
    case HAL_TIMEOUT: return "TIMEOUT";
    default:          return "UNKNOWN";
  }
}

// i2c_mux: 验证 PCA9546 自身硬 I2C 通信(控制寄存器回读 + CH0..CH3 选通/回读)
static BaseType_t prvI2cMuxCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString){
  static const sPlcI2cMuxChannel_t masks[5] = {
    SPLC_I2CMUX_CH_NONE, SPLC_I2CMUX_CH0, SPLC_I2CMUX_CH1,
    SPLC_I2CMUX_CH2, SPLC_I2CMUX_CH3
  };
  static const char *const names[5] = {"NONE", "CH0", "CH1", "CH2", "CH3"};
  const char *p;
  BaseType_t len;
  uint8_t doTest = 0U;
  uint8_t single = 0xFFU;
  uint8_t raw = 0U;
  uint8_t hasRaw = 0U;
  uint8_t fail = 0U;
  uint8_t i;
  sPlcBus_t *bus = sPlcBusFind(CONFIG_I2CMUX_BUS_NAME);
  sPlcDev_t *dev = sPlcDevFind("pca9546");
  HAL_StatusTypeDef st;
  sPlcI2cMuxChannel_t cur = SPLC_I2CMUX_CH_NONE;

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  if(p != NULL){
    if((len == 4) && (strncmp(p, "test", 4) == 0)){
      doTest = 1U;
    }
    else if((len == 2) && (strncmp(p, "ch", 2) == 0)){
      const char *p2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
      if((p2 != NULL) && (len == 1) && (p2[0] >= '0') && (p2[0] <= '3')){
        single = (uint8_t)(p2[0] - '0');
      }
      else{
        term_printf("i2c_mux: usage i2c_mux [test|ch <0-3>|raw <hex>]\r\n");
        return prvDbgDone(pcWriteBuffer);
      }
    }
    else if((len == 3) && (strncmp(p, "raw", 3) == 0)){
      const char *p2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
      if((p2 != NULL) && (len == 1)){
        char c = p2[0];
        if((c >= '0') && (c <= '9')){
          raw = (uint8_t)(c - '0');
          hasRaw = 1U;
        }
        else if((c >= 'a') && (c <= 'f')){
          raw = (uint8_t)(10 + (c - 'a'));
          hasRaw = 1U;
        }
        else if((c >= 'A') && (c <= 'F')){
          raw = (uint8_t)(10 + (c - 'A'));
          hasRaw = 1U;
        }
      }
      if((hasRaw == 0U) || (raw > 0x0FU)){
        term_printf("i2c_mux: usage i2c_mux [test|ch <0-3>|raw <hex>]\r\n");
        return prvDbgDone(pcWriteBuffer);
      }
    }
    else{
      term_printf("i2c_mux: usage i2c_mux [test|ch <0-3>|raw <hex>]\r\n");
      return prvDbgDone(pcWriteBuffer);
    }
  }

  term_printf("i2c_mux: root=%s bus=%s pca9546=%s addr=0x%02X\r\n",
              CONFIG_I2CMUX_BUS_NAME, (bus != NULL) ? "found" : "missing",
              (dev != NULL) ? "found" : "missing", (unsigned)CONFIG_I2CMUX_DEV_ADDR);
  if((bus == NULL) || (dev == NULL)){
    term_printf("i2c_mux: RESULT FAIL (bus/device not registered)\r\n");
    return prvDbgDone(pcWriteBuffer);
  }

  st = sPlcI2cMuxReadChannel(&cur);
  term_printf("i2c_mux: read ctrl=%s val=0x%02X\r\n",
              prvI2cMuxHalName(st), (unsigned)((uint8_t)cur));
  if(st != HAL_OK){
    fail = 1U;
  }

  if(hasRaw != 0U){
    sPlcI2cMuxChannel_t val = SPLC_I2CMUX_CH_NONE;
    sPlcI2cMuxChannel_t mask = (sPlcI2cMuxChannel_t)raw;
    HAL_StatusTypeDef stW = sPlcI2cMuxSelectChannel(mask);
    HAL_StatusTypeDef stR = sPlcI2cMuxReadChannel(&val);
    uint8_t ok = ((stW == HAL_OK) && (stR == HAL_OK) &&
                  (val == mask)) ? 1U : 0U;
    term_printf("i2c_mux: RAW mask=0x%02X write=%s read=%s val=0x%02X %s\r\n",
                (unsigned)raw, prvI2cMuxHalName(stW), prvI2cMuxHalName(stR),
                (unsigned)((uint8_t)val), (ok != 0U) ? "PASS" : "FAIL");
    if(ok != 0U){
      st = sPlcI2cMuxSelectChannel(SPLC_I2CMUX_CH0);
      term_printf("i2c_mux: restore CH0=%s\r\n", prvI2cMuxHalName(st));
      if(st != HAL_OK){
        fail = 1U;
      }
    }
    else{
      fail = 1U;
      term_printf("i2c_mux: FAIL leaves bus busy, run reset_mcu before next test\r\n");
    }
  }

  if(single != 0xFFU){
    sPlcI2cMuxChannel_t val = SPLC_I2CMUX_CH_NONE;
    HAL_StatusTypeDef stW = sPlcI2cMuxSelectChannel(masks[single + 1U]);
    HAL_StatusTypeDef stR = sPlcI2cMuxReadChannel(&val);
    uint8_t ok = ((stW == HAL_OK) && (stR == HAL_OK) &&
                  (val == masks[single + 1U])) ? 1U : 0U;
    term_printf("i2c_mux: CH%u mask=0x%02X write=%s read=%s val=0x%02X %s\r\n",
                (unsigned)single, (unsigned)masks[single + 1U], prvI2cMuxHalName(stW),
                prvI2cMuxHalName(stR), (unsigned)((uint8_t)val),
                (ok != 0U) ? "PASS" : "FAIL");
    if(ok != 0U){
      st = sPlcI2cMuxSelectChannel(SPLC_I2CMUX_CH0);
      term_printf("i2c_mux: restore CH0=%s\r\n", prvI2cMuxHalName(st));
      if(st != HAL_OK){
        fail = 1U;
      }
    }
    else{
      fail = 1U;
      term_printf("i2c_mux: FAIL leaves bus busy, run reset_mcu before next test\r\n");
    }
  }

  if(doTest != 0U){
    for(i = 0U; i < 5U; i++){
      sPlcI2cMuxChannel_t val = SPLC_I2CMUX_CH_NONE;
      HAL_StatusTypeDef stW = sPlcI2cMuxSelectChannel(masks[i]);
      HAL_StatusTypeDef stR = sPlcI2cMuxReadChannel(&val);
      uint8_t ok = ((stW == HAL_OK) && (stR == HAL_OK) &&
                    (val == masks[i])) ? 1U : 0U;
      term_printf("i2c_mux: %s mask=0x%02X write=%s read=%s val=0x%02X %s\r\n",
                  names[i], (unsigned)masks[i], prvI2cMuxHalName(stW),
                  prvI2cMuxHalName(stR), (unsigned)((uint8_t)val),
                  (ok != 0U) ? "PASS" : "FAIL");
      if(ok == 0U){
        fail = 1U;
        term_printf("i2c_mux: stop at first failure, run reset_mcu before next test\r\n");
        break;
      }
    }
    if(fail == 0U){
      st = sPlcI2cMuxSelectChannel(SPLC_I2CMUX_CH0);
      term_printf("i2c_mux: restore CH0=%s\r\n", prvI2cMuxHalName(st));
      if(st != HAL_OK){
        fail = 1U;
      }
    }
  }

  term_printf("i2c_mux: RESULT %s\r\n", (fail == 0U) ? "PASS" : "FAIL");
  return prvDbgDone(pcWriteBuffer);
}
#endif

//============================================================================
// 风扇转速范围自动标定(cal fan):
//   status : 打印 EPROM 里的标定值与当前实测转速/占空比
//   run    : 0..100% 按步进扫描 FAN0 占空比, 每步等转速稳定后读 FG 换算的 RPM,
//            找最小可靠启动点(startDuty)与满速点(rpmMax), 闭环下限取 start+裕量,
//            结果写 EPROM 配置区(deviceConfig), 闭环按 fan0CalMagic 判有效性
//   clear  : 清标定标志, 闭环回退编译期 CONFIG_FAN0_RPM_MIN/MAX
//   扫描期间 s_fanCalBusy=1, 温控环对 FAN0 的占空比写入被忽略(只继续采样测速)
//============================================================================
#if (defined(CONFIG_FAN0_TIM) && (CONFIG_FAN_CLOSED_LOOP == 1))
static void prvFanCalPrint(void){
  uint8_t valid = (deviceConfig.fan0CalMagic == DEVICE_CFG_FAN_CAL_MAGIC) ? 1U : 0U;

  term_printf("cal fan: valid=%u start=%u%% run=%u%% rpm_start=%u rpm_max=%u rpm_now=%u duty_now=%d\r\n",
              (unsigned)valid, (unsigned)deviceConfig.fan0StartDuty,
              (unsigned)deviceConfig.fan0MinRunDuty,
              (unsigned)deviceConfig.fan0RpmStart, (unsigned)deviceConfig.fan0RpmMax,
              (unsigned)getFanRpm(FAN_CH0), (int)getFanSpeed(FAN_CH0));
  if(valid == 0U){
    term_printf("cal fan: uncalibrated, closed loop uses CONFIG_FAN0_RPM_MIN/MAX=%u/%u\r\n",
                (unsigned)CONFIG_FAN0_RPM_MIN, (unsigned)CONFIG_FAN0_RPM_MAX);
  }
}

static void prvFanCalStore(uint8_t startDuty, uint8_t runDuty, uint16_t rpmStart, uint16_t rpmMax){
  deviceConfig.fan0CalMagic = DEVICE_CFG_FAN_CAL_MAGIC;
  deviceConfig.fan0StartDuty = startDuty;
  deviceConfig.fan0MinRunDuty = runDuty;
  deviceConfig.fan0RpmStart = rpmStart;
  deviceConfig.fan0RpmMax = rpmMax;
}

static void prvFanCalStopFan(void);//先停稳再扫描: 定义在后面, 这里前置声明

// 只测量不落盘: cal 要把风扇与热管理合成一次提交, 所以测量与写 EPROM 分开.
// 返回 1=有效结果已填进 res, 0=失败; 失败时同样已停扇并把 FAN0 交回温控环。
static uint8_t prvFanCalMeasure(fanCalRes_t *res){
  uint16_t duty;
  uint16_t rpm;
  uint8_t startDuty = 0U;
  uint8_t runDuty;
  uint16_t rpmStart = 0U;
  uint16_t rpmMax = 0U;
  uint8_t retry;

  res->ok = 0U;
  res->startDuty = 0U;
  res->runDuty = 0U;
  res->rpmStart = 0U;
  res->rpmMax = 0U;

  sPlcFanCalBusySet(1U);//暂停温控环对 FAN0 的占空比写入, 由本命令独占
  term_printf("cal fan: sweep FAN0 duty 0..100%% step %u%%, %u ms settle + %u ms window\r\n",
              (unsigned)CONFIG_FAN0_CAL_DUTY_STEP, (unsigned)CONFIG_FAN0_CAL_STEP_MS,
              (unsigned)CONFIG_FAN0_CAL_WINDOW_MS);
  // 先 0% 停稳: 风扇惯性会把上一档的 FG 脉冲拖到本档, 不清零则低档读数偏高
  prvFanCalStopFan();
  for(duty = (uint16_t)CONFIG_FAN0_CAL_DUTY_STEP; duty <= 100U;
      duty += (uint16_t)CONFIG_FAN0_CAL_DUTY_STEP){
    sPlcFanCalSetDuty((uint32_t)duty);
    vTaskDelay(pdMS_TO_TICKS(CONFIG_FAN0_CAL_STEP_MS));
    rpm = sPlcFanTachRpmWindow(CONFIG_FAN0_CAL_WINDOW_MS);//只统计本档设定后的脉冲, 避免拖尾
    term_printf("  duty=%3u%% rpm=%u\r\n", (unsigned)duty, (unsigned)rpm);
    if((startDuty == 0U) && (rpm >= CONFIG_FAN0_CAL_RPM_START)){
      startDuty = (uint8_t)duty;
    }
    if(duty >= 100U){
      rpmMax = rpm;
    }
    if(CliAbortRequested() != 0U){
      sPlcFanCalSetDuty(0U);
      sPlcFanCalBusySet(0U);
      CliAbortClear();
      term_printf("cal fan: aborted, no result\r\n");
      return 0U;
    }
  }
  if((startDuty == 0U) || (rpmMax < CONFIG_FAN0_CAL_RPM_START)){
    sPlcFanCalSetDuty(0U);
    sPlcFanCalBusySet(0U);
    term_printf("cal fan: FAIL, no tach response (check FG wiring/pull-up, pulses_per_rev=%u)\r\n",
                (unsigned)CONFIG_FAN0_FG_PULSES_PER_REV);
    return 0U;
  }

  // 闭环下限: 启动点 + 裕量。从 0% 停稳后再起转测一次, 避免 100% 档的拖尾污染;
  // 若该档仍读不到转速(个别风扇启动慢), 每次再加 5% 重试。
  runDuty = (uint8_t)(startDuty + CONFIG_FAN0_CAL_DUTY_MARGIN);
  if(runDuty > 100U){
    runDuty = 100U;
  }
  prvFanCalStopFan();
  for(retry = 0U; retry < 21U; retry++){
    sPlcFanCalSetDuty((uint32_t)runDuty);
    vTaskDelay(pdMS_TO_TICKS(CONFIG_FAN0_CAL_STEP_MS));
    rpmStart = sPlcFanTachRpmWindow(CONFIG_FAN0_CAL_WINDOW_MS);
    term_printf("  run  duty=%3u%% rpm=%u\r\n", (unsigned)runDuty, (unsigned)rpmStart);
    if(rpmStart >= CONFIG_FAN0_CAL_RPM_START){
      break;
    }
    if(runDuty >= 100U){
      break;
    }
    runDuty = (uint8_t)(runDuty + 5U);
    if(runDuty > 100U){
      runDuty = 100U;
    }
  }
  if(rpmStart < CONFIG_FAN0_CAL_RPM_START){
    sPlcFanCalSetDuty(0U);
    sPlcFanCalBusySet(0U);
    term_printf("cal fan: FAIL, no stable rpm at run duty (start=%u%%)\r\n",
                (unsigned)startDuty);
    return 0U;
  }

  res->ok = 1U;
  res->startDuty = startDuty;
  res->runDuty = runDuty;
  res->rpmStart = rpmStart;
  res->rpmMax = rpmMax;
  sPlcFanCalSetDuty((uint32_t)runDuty);//测完停在下限, 下一拍交回温控环
  sPlcFanCalBusySet(0U);
  term_printf("cal fan: measured start=%u%% run=%u%% rpm_start=%u rpm_max=%u\r\n",
              (unsigned)startDuty, (unsigned)runDuty,
              (unsigned)rpmStart, (unsigned)rpmMax);
  return 1U;
}

uint8_t sPlcFanCalMeasure(fanCalRes_t *res){//cal 用: 只测量
  if(res == NULL){
    return 0U;
  }
  return prvFanCalMeasure(res);
}

void sPlcFanCalCommit(const fanCalRes_t *res){//cal 用: 只写内存配置, 由调用者统一落盘
  if((res == NULL) || (res->ok == 0U)){
    return;
  }
  prvFanCalStore(res->startDuty, res->runDuty, res->rpmStart, res->rpmMax);
}

static void prvFanCalStopFan(void){//把 FAN0 拉到 0% 并等到 FG 真正停转(风扇惯性滑行可达数秒)
  uint8_t i;
  uint16_t rpm;

  sPlcFanCalSetDuty(0U);
  vTaskDelay(pdMS_TO_TICKS(CONFIG_FAN0_CAL_STOP_MS));
  rpm = sPlcFanTachRpmWindow(CONFIG_FAN0_CAL_WINDOW_MS);
  for(i = 0U; (i < 5U) && (rpm >= CONFIG_FAN0_CAL_RPM_START); i++){
    vTaskDelay(pdMS_TO_TICKS(2000U));
    rpm = sPlcFanTachRpmWindow(CONFIG_FAN0_CAL_WINDOW_MS);
  }
  term_printf("  duty=  0%% rpm=%u\r\n", (unsigned)rpm);
}

static BaseType_t prvFanCalCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString){
  const char *p;
  BaseType_t len;
  const char *p2;
  BaseType_t len2;

  (void)xWriteBufferLen;
  p = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  if(p == NULL){
    prvFanCalPrint();
    term_printf(" usage: cal fan run confirm | cal fan clear confirm\r\n");
    return prvDbgDone(pcWriteBuffer);
  }
  if((prvParamIs(p, len, "run") == 0U) && (prvParamIs(p, len, "clear") == 0U)){
    term_printf("cal fan: bad argument, usage: cal fan [run|clear] confirm\r\n");
    return prvDbgDone(pcWriteBuffer);
  }
  p2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len2);
  if(prvParamIs(p2, len2, "confirm") == 0U){
    term_printf("cal fan: refused, append 'confirm' (cal fan %s confirm)\r\n",
                (prvParamIs(p, len, "run") != 0U) ? "run" : "clear");
    return prvDbgDone(pcWriteBuffer);
  }
  if(prvWriteGated("cal fan") != 0U){
    return prvDbgDone(pcWriteBuffer);
  }
  if(prvParamIs(p, len, "run") != 0U){
    fanCalRes_t r;

    if(prvFanCalMeasure(&r) != 0U){
      sPlcFanCalCommit(&r);
      saveDeviceConfig();//写入 EPROM 配置区并刷新 CRC
      fanCalApply();//立即按新标定值重配闭环映射
      term_printf("cal fan: saved start=%u%% run=%u%% rpm_start=%u rpm_max=%u\r\n",
                  (unsigned)r.startDuty, (unsigned)r.runDuty,
                  (unsigned)r.rpmStart, (unsigned)r.rpmMax);
    }
  }
  else{
    deviceConfig.fan0CalMagic = 0U;
    deviceConfig.fan0StartDuty = 0U;
    deviceConfig.fan0MinRunDuty = 0U;
    deviceConfig.fan0RpmStart = 0U;
    deviceConfig.fan0RpmMax = 0U;
    saveDeviceConfig();
    fanCalApply();
    term_printf("cal fan: cleared, closed loop falls back to CONFIG_FAN0_RPM_MIN/MAX=%u/%u\r\n",
                (unsigned)CONFIG_FAN0_RPM_MIN, (unsigned)CONFIG_FAN0_RPM_MAX);
  }
  return prvDbgDone(pcWriteBuffer);
}
#else
// 板级未启用风扇闭环/测速时: 保持 cal 可链接, 但明确告知不可用
uint8_t sPlcFanCalMeasure(fanCalRes_t *res){
  (void)res;
  term_printf("cal fan: disabled (need CONFIG_FAN0_TIM + CONFIG_FAN_CLOSED_LOOP=1)\r\n");
  return 0U;
}

void sPlcFanCalCommit(const fanCalRes_t *res){
  (void)res;
}
#endif

// ============================================================================
// CLI 端口公共核心(与板级无关, 2026-12-03 由板型 sPlcCliPort.c 上移)
// 职责: 中断->任务字符队列、调试串口 ISR 入口、通用命令(reset_mcu/reset_hmi/
//       hmi_txstat/delay_test/boot_update)与 system_info 文本拼接工具。
// 板级只需实现 CliPortRegisterBoardCommands() 与 CliSystemInfoExtra()。
// ============================================================================

// 中断->任务字符队列与单字节接收缓冲(由 HAL 写入)
static QueueHandle_t s_cliRxQueue = NULL;
static uint8_t s_cliUartRxDat;
// MCU 复位延时定时器: 先让 CLI 把确认信息发完, 再复位
static TimerHandle_t s_resetMcuTimer = NULL;

// Bootloader 升级块缓冲(定义于 dcHmiApp.c, 位于 CCM 头部), 复用 HMI 升级的同一块内存
extern uint8_t CcmRamBuf[BOOTLOAD_BUF_SIZE];

// 通用命令处理函数前向声明
static BaseType_t prvResetMcuCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                     const char *pcCommandString);
static BaseType_t prvResetHmiCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                     const char *pcCommandString);
static BaseType_t prvHmiTxStatCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                      const char *pcCommandString);
static BaseType_t prvDelayTestCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                      const char *pcCommandString);
static BaseType_t prvBootUpdateCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                       const char *pcCommandString);
static void prvResetMcuTimerCallback(TimerHandle_t xTimer);

// 通用命令表: 与具体外设无关, 任何板型都适用
static const CLI_Command_Definition_t s_cliGenericCommands[] = {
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
    "delay_test",
    "\r\ndelay_test [us] [loops]:\r\n Measures softDelayUs/softDelayMs accuracy with DWT CYCCNT\r\n"
    " and prints nominal vs measured us plus relative error\r\n"
    " no args = built-in 100us x50 / 1000us x5 / 10ms x2 set\r\n",
    prvDelayTestCommand,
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

// 初始化 CLI 端口: 队列、通用命令、板级命令、产品级命令、首次中断接收
void CliPortInit(void){
  size_t cnt = sizeof(s_cliGenericCommands) / sizeof(CLI_Command_Definition_t);
  size_t i;

  // 创建中断->任务字符队列(必须在启动中断接收前完成)
  s_cliRxQueue = xQueueCreate(CONFIG_CLI_RX_QUEUE_LEN, sizeof(char));
  configASSERT(s_cliRxQueue);

  // MCU 复位延时定时器: 100ms 单次, 先让CLI回应发完
  s_resetMcuTimer = xTimerCreate("mcuRst", pdMS_TO_TICKS(100), pdFALSE, NULL,
                                 prvResetMcuTimerCallback);

  // U 盘业务互斥锁供病历导出与磁盘命令共用
  sPlcUsbLockInit();

  // 注册与板级无关的通用命令
  for(i = 0; i < cnt; i ++){
    CliRegisterCommand(&s_cliGenericCommands[i]);
  }

  // 注册板级硬件命令(由各板 sPlcCliPort.c 实现)
  CliPortRegisterBoardCommands();

  // 注册产品级通用命令与 U 盘磁盘命令
  CliProductInit();

  // 启动首次中断接收(调试串口已在 main 阶段完成初始化)
  s_cliUartRxDat = 0;
  HAL_UART_Receive_IT(&CONFIG_DEBUG_UART, &s_cliUartRxDat, 1);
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

// 任务上下文: 永久阻塞等待并返回一个字符
char CliPortGetChar(void){
  char cRxedChar = 0;

  (void)xQueueReceive(s_cliRxQueue, &cRxedChar, portMAX_DELAY);
  return cRxedChar;
}

// 任务上下文: 队列中待处理字符数(供长命令判断是否有输入)
int CliPortRxPending(void){
  return (int)uxQueueMessagesWaiting(s_cliRxQueue);
}

// 任务上下文: 非阻塞取字符, 队列空立即返回 0
int CliPortReadChar(char *pcChar){
  if(pcChar == NULL){
    return 0;
  }
  return (xQueueReceive(s_cliRxQueue, pcChar, 0) == pdTRUE) ? 1 : 0;
}

// 任务上下文: 清空待处理输入(长命令退出前调用, 防止退出键在控制台被重放成命令)
void CliPortDiscardInput(void){
  if(s_cliRxQueue != NULL){
    (void)xQueueReset(s_cliRxQueue);
  }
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

// system_info 文本拼接: 供板级 CliSystemInfoExtra 追加硬件信息行
// 输出受 FreeRTOS CLI 1024B 缓冲限制, 以下各段均采用紧凑单行格式
size_t CliSysInfoAppend(char *pcWriteBuffer, size_t xWriteBufferLen,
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

// 单条延时自检: 连续调用 loops 次, 用 DWT 周期计数器折算实测微秒数与相对误差
static size_t prvDelayTestAppend(char *pcWriteBuffer, size_t xWriteBufferLen, size_t xUsed,
                                 const char *pcName, uint32_t ulArg, uint32_t ulLoops,
                                 uint8_t ucIsMs){
  uint32_t ulHclk = SystemCoreClock;
  uint32_t ulStart, ulCycles, i;
  uint32_t ulTickStart, ulTickMs;
  uint64_t ullNominalUs, ullMeasuredUs;
  int32_t lPpm, lErr100;
  char cSign = '+';

  if(ulHclk == 0U){
    ulHclk = HAL_RCC_GetHCLKFreq();
  }
  if(ulHclk == 0U){
    ulHclk = 1U;
  }

  ulTickStart = HAL_GetTick();//与 DWT 交叉验证: 两者一致说明确实花了这么多时间, 不是计数器偏
  ulStart = DWT->CYCCNT;
  for(i = 0U; i < ulLoops; i ++){
    if(ucIsMs != 0U){
      softDelayMs(ulArg);
    }
    else{
      softDelayUs(ulArg);
    }
  }
  ulCycles = DWT->CYCCNT - ulStart;//无符号差值天然处理 32 位回绕
  ulTickMs = HAL_GetTick() - ulTickStart;

  ullNominalUs = (ucIsMs != 0U) ? ((uint64_t)ulArg * 1000ULL * (uint64_t)ulLoops)
                                : ((uint64_t)ulArg * (uint64_t)ulLoops);
  ullMeasuredUs = ((uint64_t)ulCycles * 1000000ULL) / (uint64_t)ulHclk;
  lPpm = (int32_t)((((int64_t)ullMeasuredUs) - ((int64_t)ullNominalUs)) * 1000000LL /
                   ((int64_t)ullNominalUs));
  if(lPpm < 0){
    cSign = '-';
    lPpm = -lPpm;
  }
  lErr100 = lPpm / 10000;//误差的百分之一, 用于打印 x.xx%

  return CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                          "%s(%lu)x%lu nominal=%luus measured=%luus err=%c%ld.%02ld%% tick=%lums req=%lucyc\r\n",
                          pcName, (unsigned long)ulArg, (unsigned long)ulLoops,
                          (unsigned long)ullNominalUs, (unsigned long)ullMeasuredUs,
                          cSign, (long)lErr100, (long)((lPpm % 10000) / 100),
                          (unsigned long)ulTickMs, (unsigned long)softDelayLastCycles);
}

// delay_test [us] [n]: 证明统一延时实现的实际精度(不依赖推测), 同时给出当前走的分支。
// 带参数时只跑一组, 便于现场用不同"延时值 x 次数"组合区分"每次固定开销"与"斜率误差"
static BaseType_t prvDelayTestCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                      const char *pcCommandString){
  size_t used = 0U;
  uint32_t ulHclk = SystemCoreClock;
  uint8_t ucDwt;
  const char *pcParam;
  BaseType_t xLen = 0;
  uint32_t ulArg = 0U;
  uint32_t ulLoops = 0U;

  if(ulHclk == 0U){
    ulHclk = HAL_RCC_GetHCLKFreq();
  }
  ucDwt = softDelayDwtAvailable();
  used = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, used,
                          "\r\nDELAY TEST hclk=%luHz dwt=%s\r\n",
                          (unsigned long)ulHclk, (ucDwt != 0U) ? "ON" : "OFF(approx)");
  if(ucDwt == 0U){
    // 无 DWT 时无法自证精度, 明确说明走降级分支, 不伪造数据
    used = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, used,
                            "DWT CYCCNT unavailable: fallback NOP loop, approximate\r\n");
    return pdFALSE;
  }

  pcParam = FreeRTOS_CLIGetParameter(pcCommandString, 1U, &xLen);
  if((pcParam != NULL) && (xLen > 0U)){
    ulArg = (uint32_t)strtoul(pcParam, NULL, 10);
    pcParam = FreeRTOS_CLIGetParameter(pcCommandString, 2U, &xLen);
    if((pcParam != NULL) && (xLen > 0U)){
      ulLoops = (uint32_t)strtoul(pcParam, NULL, 10);
    }
    if((ulArg == 0U) || (ulLoops == 0U)){
      used = CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, used,
                              "usage: delay_test [us] [loops]\r\n");
      return pdFALSE;
    }
    // 优先用毫秒实现, 只在明显不是整毫秒时走微秒实现
    if((ulArg % 1000U) == 0U){
      used = prvDelayTestAppend(pcWriteBuffer, xWriteBufferLen, used, "softDelayMs",
                                ulArg / 1000U, ulLoops, 1U);
    }
    else{
      used = prvDelayTestAppend(pcWriteBuffer, xWriteBufferLen, used, "softDelayUs",
                                ulArg, ulLoops, 0U);
    }
    (void)used;
    return pdFALSE;
  }

  used = prvDelayTestAppend(pcWriteBuffer, xWriteBufferLen, used, "softDelayUs", 100U, 50U, 0U);
  used = prvDelayTestAppend(pcWriteBuffer, xWriteBufferLen, used, "softDelayUs", 1000U, 5U, 0U);
  used = prvDelayTestAppend(pcWriteBuffer, xWriteBufferLen, used, "softDelayMs", 10U, 2U, 1U);
  (void)used;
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

static void prvBootShowStatus(char *pcWriteBuffer, size_t xWriteBufferLen){
  size_t xUsed = 0U;
  uint32_t ulCrc;
  uint32_t ulBackupCrc;
  uint8_t ucVerMain;
  uint8_t ucVerMinor;
  char pcGit[BOOTLOAD_GIT_VERSION_SIZE];
  char pcError[80];

  sPlcBootReadGitVersion(pcGit, sizeof(pcGit));
  ulCrc = sPlcBootCurrentCrc();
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
  if(sPlcBootValidateImage(CONFIG_BOOTLOAD_BACKUP_FILENAME, 0U, CcmRamBuf,
                          (uint32_t)sizeof(CcmRamBuf), &ulBackupCrc, NULL,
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

// boot 更新写门控原因(与诊断页共用 treatmentHmiBootUpdateBlock 判定)
static const char *prvBootBlockReason(uint8_t ucBlock){
  switch(ucBlock){
    case 1U:
      return "only on standby/option/diagnosis page";
    case 2U:
      return "USB export busy";
    case 3U:
      return "engineer mode required";
    default:
      return "refused";
  }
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
  uint8_t ucBlock;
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

  // 写门控: 仅待机/选项/诊断页、无治疗与无 U 盘导出、且工程模式可写
  ucBlock = treatmentHmiBootUpdateBlock();
  if(ucBlock != 0U){
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "boot_update: refused (%s), nothing changed.\r\n",
             prvBootBlockReason(ucBlock));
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

  ulCurrentCrc = sPlcBootCurrentCrc();

  if(ucMode == 2U){
    if(sPlcBootBackupCurrent(ulCurrentCrc, CcmRamBuf, (uint32_t)sizeof(CcmRamBuf), pcError, sizeof(pcError)) == 0U){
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
    if(sPlcBootValidateImage(BOOTLOAD_FILENAME, 1U, CcmRamBuf,
                             (uint32_t)sizeof(CcmRamBuf), &ulImageCrc, NULL,
                             NULL, pcError, sizeof(pcError)) == 0U){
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
    if(sPlcBootBackupCurrent(ulCurrentCrc, CcmRamBuf, (uint32_t)sizeof(CcmRamBuf), pcError, sizeof(pcError)) == 0U){
      sPlcUsbLockGive();
      snprintf(pcWriteBuffer, xWriteBufferLen,
               "boot_update: backup FAILED (%s), nothing changed.\r\n", pcError);
      return pdFALSE;
    }
    if(sPlcBootProgramImage(BOOTLOAD_FILENAME, ulImageCrc, CcmRamBuf,
                           (uint32_t)sizeof(CcmRamBuf), &ucFlashTouched,
                           pcError, sizeof(pcError)) == 0U){
      if(ucFlashTouched != 0U){
        printf("boot_update: update failed (%s), restoring /bootload.bak...\r\n",
               pcError);
        if(sPlcBootProgramImage(CONFIG_BOOTLOAD_BACKUP_FILENAME, ulCurrentCrc,
                               CcmRamBuf, (uint32_t)sizeof(CcmRamBuf),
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
  if(sPlcBootValidateImage(CONFIG_BOOTLOAD_BACKUP_FILENAME, 0U, CcmRamBuf,
                          (uint32_t)sizeof(CcmRamBuf), &ulImageCrc, NULL, NULL,
                          pcError, sizeof(pcError)) == 0U){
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
  if(sPlcBootProgramImage(CONFIG_BOOTLOAD_BACKUP_FILENAME, ulImageCrc, CcmRamBuf,
                         (uint32_t)sizeof(CcmRamBuf), &ucFlashTouched,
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

// 单个定时器信息: name 运行状态 用途 时钟 PSC ARR CNT 计数频率
size_t CliSysInfoAppendTim(char *pcWriteBuffer, size_t xWriteBufferLen,
                                  size_t xUsed, const char *pcName, const char *pcRole,
                                  void *pTim, uint32_t psc, uint32_t arr,
                                  uint32_t timClkHz){
  TIM_TypeDef *pTimReg = (TIM_TypeDef *)pTim;
  uint32_t freq;
  const char *pcOn = ((pTimReg->CR1 & TIM_CR1_CEN) != 0U) ? "ON" : "OFF";

  if(arr == 0U){
    freq = timClkHz / (psc + 1U);
  }
  else{
    freq = timClkHz / ((psc + 1U) * (arr + 1U));
  }

  if(arr == 0U){
    if(freq >= 1000U){
      return CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                              "%s %s %s %luM P%lu A- C%lu %luk\r\n",
                              pcName, pcOn, pcRole, (unsigned long)(timClkHz / 1000000UL),
                              (unsigned long)psc, (unsigned long)pTimReg->CNT,
                              (unsigned long)(freq / 1000U));
    }
    return CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                            "%s %s %s %luM P%lu A- C%lu %luHz\r\n",
                            pcName, pcOn, pcRole, (unsigned long)(timClkHz / 1000000UL),
                            (unsigned long)psc, (unsigned long)pTimReg->CNT,
                            (unsigned long)freq);
  }

  if(freq >= 1000U){
    return CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                            "%s %s %s %luM P%lu A%lu C%lu %luk\r\n",
                            pcName, pcOn, pcRole, (unsigned long)(timClkHz / 1000000UL),
                            (unsigned long)psc, (unsigned long)arr,
                            (unsigned long)pTimReg->CNT, (unsigned long)(freq / 1000U));
  }
  return CliSysInfoAppend(pcWriteBuffer, xWriteBufferLen, xUsed,
                          "%s %s %s %luM P%lu A%lu C%lu %luHz\r\n",
                          pcName, pcOn, pcRole, (unsigned long)(timClkHz / 1000000UL),
                          (unsigned long)psc, (unsigned long)arr,
                          (unsigned long)pTimReg->CNT, (unsigned long)freq);
}

// EPROM 设备 ID 核对结果转文本
const char *CliSysInfoEpromIdText(int status){
  switch(status){
    case EPROM_ID_OK:          return "OK";
    case EPROM_ID_OK_DIFFERS:  return "OK_AUTO_SIZE";
    case EPROM_ID_ERR_READ:    return "READ_ERR";
    case EPROM_ID_ERR_UNKNOWN: return "UNKNOWN";
    case EPROM_ID_ERR_INSUFFICIENT: return "INSUFFICIENT";
    case EPROM_ID_ERR_MISMATCH:return "SIZE_MISMATCH";
    default:                   return "?";
  }
}

// trace 符号(Percepio 未集成, 命令流程可运行; start 时明确提示未真正录制)
void vTraceStart(void){
  printf("Percepio trace recorder not integrated, no data is recorded.\r\n");
}
void vTraceStop(void){
}
void vTraceClear(void){
}

// ----------------------------------------------------------------------------
// cal 家族转发入口: sPlcMon.c 的 cal 命令把 "cal fan ..." 重排成 "cal fan ..." 后交给这里,
// 这样 cal fan 的解析器(token 序号)无需改动就能被二级子命令复用。
// ----------------------------------------------------------------------------
BaseType_t sPlcCliFanCalForward(char *pcWriteBuffer, size_t xWriteBufferLen,
                                const char *pcCommandString){
#if (defined(CONFIG_FAN0_TIM) && (CONFIG_FAN_CLOSED_LOOP == 1))
  return prvFanCalCommand(pcWriteBuffer, xWriteBufferLen, pcCommandString);
#else
  (void)pcWriteBuffer;
  (void)xWriteBufferLen;
  (void)pcCommandString;
  term_printf("cal fan: not available (no CONFIG_FAN0_TIM / CONFIG_FAN_CLOSED_LOOP)\r\n");
  return pdFALSE;
#endif
}
