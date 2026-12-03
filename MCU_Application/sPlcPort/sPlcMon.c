// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
// sPlcMon.c - CLI 常驻监控(mon)与温控调参(pid)命令
// 职责: 提供类 btop 的定点重绘监控界面(系统资源 + 温控系统专段), 以及运行期
//       读取/调整 NN-PID 参数与设定值的入口。监控全程只读 NVRAM0 与 RTOS 状态,
//       不写寄存器、不碰 Flash/EPROM。
// 中断: 两命令都在循环里轮询 CliKeyPoll(), 支持 q 退出与 Ctrl+C/X/Z 强制退出。
#include "cliPort.h"
#include "cli_console.h"
#include "sPlcMon.h"
#include "sPlc.h"
#include "sPlcBoardCap.h"
#include "BoardConfig.h"//板级能力宏(CONFIG_BOARD_HAS_USB_HOST 等)与 USB Host 句柄声明
#include "FreeRTOS.h"
#include "task.h"
#include "FreeRTOS_CLI.h"
#include "term.h"
#include "tempCtrLoop.h"
#include "tempCtlParam.h"//板级温控参数表(OUT_MAX/设定范围等, 数值在 config/<板>/BoardConfig.h)
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

// 监控默认刷新周期(ms): 温控环周期 250ms, 500ms 一帧可看到两拍变化
#define MON_DEFAULT_PERIOD_MS 500U
// 任务状态采样上限 与 固定显示行数(显示行固定才能定点重绘不残留)
#define MON_SAMPLE_TASKS 12U
#define MON_SHOW_TASKS   8U

static TaskStatus_t s_monTaskStatus[MON_SAMPLE_TASKS];
static uint32_t s_monTotalRunTime = 0;//uxTaskGetSystemState 输出的累计运行时间基数
static uint8_t s_monTaskCount = 0;

// 把 0.1℃ 定点值打印成 "25.3" / "-0.4"
static void prv_fmtTenths(int16_t v, char *buf, size_t len){
  int32_t t = (int32_t)v;
  const char *sign = "";

  if(t < 0){
    sign = "-";
    t = -t;
  }
  (void)snprintf(buf, len, "%s%ld.%ld", sign, (long)(t / 10), (long)(t % 10));
}

// 浮点权值转千分之一整数(避免 %f: 本工程 printf 不带浮点格式化)
static int32_t prv_milli(float v){
  return (int32_t)(v * 1000.0f);
}

static void prv_sampleTasks(void){
  s_monTaskCount = (uint8_t)uxTaskGetSystemState(s_monTaskStatus, MON_SAMPLE_TASKS, &s_monTotalRunTime);
}

// ---- 任务名去歧义(DEF-PID-005) ---------------------------------------------
// 背景: ST 官方 usbh_core.c 把两个 USB Host 实例(HS/FS)的线程名都写死成 "USBH_Queue",
//       mon 任务表里就出现两条同名任务, 看不出谁是谁。
// 策略: 一、板级能力宏 CONFIG_BOARD_HAS_USB_HOST=1 时先调板级 usbHostTaskTag(), 由板级按
//          TCB 精确标注为 USBH_HS / USBH_FS, 与任务表枚举顺序无关(推荐路径);
//       二、其余仍然同名的条目按枚举顺序追加 #1/#2 后缀, 只保证"不再看起来重复"。
//       枚举顺序是 uxTaskGetSystemState 的遍历顺序(就绪链顺序), 任务阻塞后被唤醒会排到
//       就绪链队尾, 因此 #n 只是显示序号, 不能当作创建顺序或身份判据。
#if defined(CONFIG_BOARD_HAS_USB_HOST) && (CONFIG_BOARD_HAS_USB_HOST == 1)
extern uint8_t usbHostTaskTag(const void *tcb, char *buf, uint8_t bufLen);//板级实现: USB_HOST/App/usb_host.c
#endif

static void prv_taskLabel(uint8_t idx, char *out, size_t len){
  const char *name;
  uint8_t i, dupAll = 0U, dupIdx = 0U;
#if defined(CONFIG_BOARD_HAS_USB_HOST) && (CONFIG_BOARD_HAS_USB_HOST == 1)
  char tag[12];
#endif

  name = s_monTaskStatus[idx].pcTaskName;
  if(name == NULL){
    name = "?";
  }
#if defined(CONFIG_BOARD_HAS_USB_HOST) && (CONFIG_BOARD_HAS_USB_HOST == 1)
  tag[0] = '\0';
  if(usbHostTaskTag((const void *)s_monTaskStatus[idx].xHandle, tag, (uint8_t)sizeof(tag)) != 0U){
    (void)snprintf(out, len, "%s", tag);
    return;
  }
#endif
  for(i = 0U; i < s_monTaskCount; i ++){
    if((s_monTaskStatus[i].pcTaskName != NULL) && (strcmp(s_monTaskStatus[i].pcTaskName, name) == 0)){
      dupAll ++;
      if(i < idx){
        dupIdx ++;
      }
    }
  }
  if(dupAll > 1U){
    (void)snprintf(out, len, "%s#%u", name, (unsigned)(dupIdx + 1U));
  }
  else{
    (void)snprintf(out, len, "%s", name);
  }
}

// ---- CPU 占用率 ------------------------------------------------------------
// 数据源: FreeRTOS 运行时间统计(configGENERATE_RUN_TIME_STATS=1, 板级 CliConfig.h 已开),
// 计数源是 TIM2 自由计数 20kHz(50us 一跳, 32 位约 59.6 小时回绕) —— 与 run-time-stats 命令同源。
// 算法: 忙 = (总时间差 - IDLE 任务时间差) / 总时间差。第一次采样只建立基准。
static uint32_t s_monPrevTotal = 0U;
static uint32_t s_monPrevIdle  = 0U;
static uint8_t  s_monCpuPrimed = 0U;
static uint8_t  s_monCpuValid  = 0U;
static uint32_t s_monCpuBusyPermille = 0U;

static void prv_cpuUsage(void){//依赖 prv_sampleTasks() 刚填好的任务表
#if (configGENERATE_RUN_TIME_STATS == 1)
  uint32_t i, idleCnt = 0U, dTotal, dIdle, busy;

  for(i = 0U; i < s_monTaskCount; i ++){
    if(strncmp(s_monTaskStatus[i].pcTaskName, "IDLE", 4) == 0){
      idleCnt = (uint32_t)s_monTaskStatus[i].ulRunTimeCounter;
      break;
    }
  }
  if(s_monCpuPrimed == 0U){//第一帧: 只记基准, 显示 n/a
    s_monPrevTotal = s_monTotalRunTime;
    s_monPrevIdle  = idleCnt;
    s_monCpuPrimed = 1U;
    s_monCpuValid  = 0U;
    return;
  }
  dTotal = s_monTotalRunTime - s_monPrevTotal;
  dIdle  = idleCnt - s_monPrevIdle;
  s_monPrevTotal = s_monTotalRunTime;
  s_monPrevIdle  = idleCnt;
  if(dTotal == 0U){//计数源没动(DWT 未开或无 CYCCNT)
    s_monCpuValid = 0U;
    return;
  }
  if(dIdle > dTotal){//采样竞争导致的理论越界: 钳位
    dIdle = dTotal;
  }
  busy = (uint32_t)(((uint64_t)(dTotal - dIdle) * 1000ULL) / (uint64_t)dTotal);
  s_monCpuBusyPermille = busy;
  s_monCpuValid = 1U;
#else
  s_monCpuValid = 0U;//该板未开运行时间统计
#endif
}

// 绘制一帧: 光标归位 + 逐行清行尾, 不滚屏; 行数恒定
static void prv_drawFrame(uint32_t periodMs){
  char laser[14], ht0[14], ht1[14], ht2[14], ht3[14], amb[14], wat[14], hdc[14], tgt[14], err[14];
  int16_t t010 = NVRAM0[EM_LASER_A_DIODE_TEMP];
  int16_t target010 = (s_tempTargetOverride == TEMP_TARGET_OVERRIDE_NONE)
                      ? (int16_t)deviceConfig.laserDiodeA_Temp : s_tempTargetOverride;
  int16_t tecOut = NVRAM0[EM_TPID0_OUT];
  uint32_t upMs = HAL_GetTick();
  uint32_t dutySum = 0;
  uint32_t scanMin, scanMax, periodMin, periodMax, loadPct;
  const sPlcScanStat_t *scan;
  uint8_t i;

  prv_sampleTasks();//任务表只采一次: 栈水位与 CPU 占比共用
  prv_cpuUsage();
  scan = sPlcScanStatGet();

  prv_fmtTenths(t010, laser, sizeof(laser));
  prv_fmtTenths(NVRAM0[EM_HT0_TEMP], ht0, sizeof(ht0));
  prv_fmtTenths(NVRAM0[EM_HT1_TEMP], ht1, sizeof(ht1));
  prv_fmtTenths(NVRAM0[EM_HT2_TEMP], ht2, sizeof(ht2));
  prv_fmtTenths(NVRAM0[EM_HT3_TEMP], ht3, sizeof(ht3));
  prv_fmtTenths(NVRAM0[EM_AMBIENT0_TEMP], amb, sizeof(amb));
  prv_fmtTenths(NVRAM0[EM_HWATER_TEMP], wat, sizeof(wat));
  prv_fmtTenths(NVRAM0[EM_HDC1080_TEMP], hdc, sizeof(hdc));
  prv_fmtTenths(target010, tgt, sizeof(tgt));
  prv_fmtTenths((int16_t)(t010 - target010), err, sizeof(err));

  term_printf(TERM_CURSOR_HOME_STR TERM_CLEAR_LINE_STR);
  term_printf(" dwLaser MON  up %lu.%lus  heap free %lu (min %lu)  period %lums  [q]/Ctrl-C/X/Z quit"
              TERM_CLEAR_LINE_STR "\r\n",
              (unsigned long)(upMs / 1000UL), (unsigned long)((upMs % 1000UL) / 100UL),
              (unsigned long)xPortGetFreeHeapSize(),
              (unsigned long)xPortGetMinimumEverFreeHeapSize(),
              (unsigned long)periodMs);
  term_printf("---------------------------------------------------------------------------"
              TERM_CLEAR_LINE_STR "\r\n");

  // ---- 扫描周期与 CPU 占用率 -----------------------------------------------
  scanMin = (scan->scanMinUs == 0xFFFFFFFFU) ? 0UL : (unsigned long)scan->scanMinUs;
  scanMax = (scan->scanMaxUs == 0xFFFFFFFFU) ? 0UL : (unsigned long)scan->scanMaxUs;
  periodMin = (scan->periodMinUs == 0xFFFFFFFFU) ? 0UL : (unsigned long)scan->periodMinUs;
  periodMax = (scan->periodMaxUs == 0xFFFFFFFFU) ? 0UL : (unsigned long)scan->periodMaxUs;
  loadPct = (scan->periodAvgUs > 0UL) ? ((unsigned long)scan->scanAvgUs * 100UL / (unsigned long)scan->periodAvgUs) : 0UL;
  if(scan->valid != 0U){
    term_printf(" SPLC     scan last %luus  min %lu  max %lu  avg %lu" TERM_CLEAR_LINE_STR "\r\n",
                (unsigned long)scan->scanLastUs, scanMin, scanMax,
                (unsigned long)scan->scanAvgUs);
    term_printf("          period %luus (%lu..%lu)  load %lu%%  over(>1ms) %lu/%lu"
                TERM_CLEAR_LINE_STR "\r\n",
                (unsigned long)scan->periodLastUs, periodMin, periodMax, loadPct,
                (unsigned long)scan->overrunCount, (unsigned long)scan->scanTotal);
  }
  else{
    term_printf(" SPLC     scan n/a (No DWT CYCCNT on this core)" TERM_CLEAR_LINE_STR "\r\n");
    term_printf(" " TERM_CLEAR_LINE_STR "\r\n");
  }
  if(s_monCpuValid != 0U){
    term_printf(" CPU      busy %lu.%lu%%  idle %lu.%lu%%  (FreeRTOS run-time, TIM2 20kHz)"
                TERM_CLEAR_LINE_STR "\r\n",
                (unsigned long)(s_monCpuBusyPermille / 10UL), (unsigned long)(s_monCpuBusyPermille % 10UL),
                (unsigned long)((1000UL - s_monCpuBusyPermille) / 10UL),
                (unsigned long)((1000UL - s_monCpuBusyPermille) % 10UL));
  }
  else{
    term_printf(" CPU      n/a (run-time stats off or DWT unavailable)" TERM_CLEAR_LINE_STR "\r\n");
  }

  term_printf("---------------------------------------------------------------------------"
              TERM_CLEAR_LINE_STR "\r\n");
  // ---- 温控系统专段 --------------------------------------------------------
  term_printf(" THERMAL  target %sC  actual %sC  err %sC  TEC out %d (%ld%%)  TEC=%s  Y_TEC=%d"
              TERM_CLEAR_LINE_STR "\r\n",
              tgt, laser, err, (int)tecOut,
              (long)((int32_t)tecOut * 100L / (long)CONFIG_TEMP_CTL_OUT_MAX),
              (tecOut > 0) ? "ON " : "OFF", (LD(Y_TEC) != 0U) ? 1 : 0);
#if CONFIG_USING_NN_PID == 1
  term_printf(" NN-PID   K %ld  w1 %ld  w2 %ld  w3 %ld  eta %ld/%ld/%ld  deadband %ldmC"
              TERM_CLEAR_LINE_STR "\r\n",
              (long)prv_milli(NNPid_A.k_neuron),
              (long)prv_milli(NNPid_A.w1), (long)prv_milli(NNPid_A.w2), (long)prv_milli(NNPid_A.w3),
              (long)prv_milli(NNPid_A.eta1), (long)prv_milli(NNPid_A.eta2), (long)prv_milli(NNPid_A.eta3),
              (long)(int32_t)(NNPid_A.learn_deadband * 1000.0f));
#else
  term_printf(" NN-PID   not compiled in this build" TERM_CLEAR_LINE_STR "\r\n");
#endif
  term_printf(" TEMP     LASER %s  HT0 %s  HT1 %s  HT2 %s  HT3 %s" TERM_CLEAR_LINE_STR "\r\n",
              laser, ht0, ht1, ht2, ht3);
  term_printf("          AMB %s  WATER %s  HDC1080 %s" TERM_CLEAR_LINE_STR "\r\n", amb, wat, hdc);
  for(i = 0; i < 8U; i++){
    dutySum += (uint32_t)((NVRAM0[EM_FAN0_SET_SPEED + i] > 0) ? NVRAM0[EM_FAN0_SET_SPEED + i] : 0);
  }
  term_printf(" FAN      RPM0 %d  duty %d %d %d %d %d %d %d %d  (sum %lu%%)"
              TERM_CLEAR_LINE_STR "\r\n",
              (int)NVRAM0[EM_FAN0_GET_SPEED],
              (int)NVRAM0[EM_FAN0_SET_SPEED], (int)NVRAM0[EM_FAN0_SET_SPEED + 1],
              (int)NVRAM0[EM_FAN0_SET_SPEED + 2], (int)NVRAM0[EM_FAN0_SET_SPEED + 3],
              (int)NVRAM0[EM_FAN0_SET_SPEED + 4], (int)NVRAM0[EM_FAN0_SET_SPEED + 5],
              (int)NVRAM0[EM_FAN0_SET_SPEED + 6], (int)NVRAM0[EM_FAN0_SET_SPEED + 7],
              (unsigned long)dutySum);

  // ---- 系统段 --------------------------------------------------------------
  term_printf("---------------------------------------------------------------------------"
              TERM_CLEAR_LINE_STR "\r\n");
  term_printf(" TASK            stack free(word)" TERM_CLEAR_LINE_STR "\r\n");
  for(i = 0; i < MON_SHOW_TASKS; i++){
    if(i < s_monTaskCount){
      char lbl[24];//名字列宽 14, 留出 USBH_Queue#2 这类后缀空间

      prv_taskLabel((uint8_t)i, lbl, sizeof(lbl));
      term_printf("  %-14s %5u" TERM_CLEAR_LINE_STR "\r\n",
                  lbl,
                  (unsigned)s_monTaskStatus[i].usStackHighWaterMark);
    }
    else{
      term_printf(" " TERM_CLEAR_LINE_STR "\r\n");// 固定行高: 任务数变化时不残留旧行
    }
  }
}

// mon: 常驻监控, 直到 q / Ctrl+C/X/Z
static BaseType_t prvMonCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                const char *pcCommandString){
  const char *pcPar = NULL;
  BaseType_t parLen = 0;
  uint32_t periodMs = MON_DEFAULT_PERIOD_MS;
  uint8_t quit = 0;

  (void)pcWriteBuffer;
  (void)xWriteBufferLen;

  pcPar = FreeRTOS_CLIGetParameter(pcCommandString, 1, &parLen);
  if((pcPar != NULL) && (parLen > 0)){
    long v = strtol(pcPar, NULL, 10);
    if((v >= 100L) && (v <= 5000L)){
      periodMs = (uint32_t)v;
    }
    else{
      term_printf("mon: period %ld out of 100..5000ms, using 500ms\r\n", v);
    }
  }

  term_cursor_hide();
  term_clear_screen();
  sPlcScanStatClear();//每次进入 mon 重开统计窗口: 最值与超时次数只反映本次观察
  while(quit == 0U){
    uint32_t remain = periodMs;

    prv_drawFrame(periodMs);
    // 分片等待: 每 100ms 轮询一次按键, 退出键响应快且不长期占用 CLI 任务
    while((quit == 0U) && (remain > 0U)){
      uint32_t slice = (remain > 100U) ? 100U : remain;
      int key;

      vTaskDelay(pdMS_TO_TICKS(slice));
      remain -= slice;
      while((key = CliKeyPoll()) >= 0){
        if((key == 'q') || (key == 'Q') ||
           (key == 0x03) || (key == 0x18) || (key == 0x1A)){
          quit = 1U;
        }
      }
    }
  }
  term_cursor_show();
  term_clear_screen();
  term_printf(TERM_CURSOR_HOME_STR "mon: exit\r\n");
  CliAbortClear();
  return pdFALSE;
}

// 把板级温控参数表(CONFIG_TEMP_CTL_*, 见 config/<板>/BoardConfig.h)套到控制器上。
// 数值随板变化, 公共代码只做搬运, 不含任何板级常量, 也不依赖 lib/nn_pid.c 的通用默认值。
static void prv_applyBoardTuning(void){
#if CONFIG_USING_NN_PID == 1
  NNPid_A.k_neuron       = (float)CONFIG_TEMP_CTL_K_MILLI / 1000.0f;
  NNPid_A.eta1           = (float)CONFIG_TEMP_CTL_ETA1_MILLI / 1000.0f;
  NNPid_A.eta2           = (float)CONFIG_TEMP_CTL_ETA2_MILLI / 1000.0f;
  NNPid_A.eta3           = (float)CONFIG_TEMP_CTL_ETA3_MILLI / 1000.0f;
  NNPid_A.learn_deadband = (float)CONFIG_TEMP_CTL_DEADBAND_MILLI / 1000.0f;
#endif
}

// pid: 查看/调整温控 NN-PID
static BaseType_t prvPidCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                const char *pcCommandString){
  const char *pcSub = NULL;
  BaseType_t subLen = 0;
  int16_t target010;

  (void)pcWriteBuffer;
  (void)xWriteBufferLen;

  target010 = (s_tempTargetOverride == TEMP_TARGET_OVERRIDE_NONE)
              ? (int16_t)deviceConfig.laserDiodeA_Temp : s_tempTargetOverride;

  pcSub = FreeRTOS_CLIGetParameter(pcCommandString, 1, &subLen);
  if((pcSub == NULL) || (subLen == 0)){
    char tgt[14], act[14], err[14];

    prv_fmtTenths(target010, tgt, sizeof(tgt));
    prv_fmtTenths(NVRAM0[EM_LASER_A_DIODE_TEMP], act, sizeof(act));
    prv_fmtTenths((int16_t)(NVRAM0[EM_LASER_A_DIODE_TEMP] - target010), err, sizeof(err));
    term_printf("pid: target %sC (%s)  actual %sC  err %sC  out %d/%d\r\n",
                tgt,
                (s_tempTargetOverride == TEMP_TARGET_OVERRIDE_NONE) ? "EPROM cfg" : "override",
                act, err, (int)NVRAM0[EM_TPID0_OUT], CONFIG_TEMP_CTL_OUT_MAX);
#if CONFIG_USING_NN_PID == 1
    term_printf("     K %ld  w1 %ld  w2 %ld  w3 %ld  (x0.001)\r\n",
                (long)prv_milli(NNPid_A.k_neuron),
                (long)prv_milli(NNPid_A.w1), (long)prv_milli(NNPid_A.w2), (long)prv_milli(NNPid_A.w3));
    term_printf("     eta %ld/%ld/%ld  w_max %ld  deadband %ld mC\r\n",
                (long)prv_milli(NNPid_A.eta1), (long)prv_milli(NNPid_A.eta2), (long)prv_milli(NNPid_A.eta3),
                (long)prv_milli(NNPid_A.w_max),
                (long)(int32_t)(NNPid_A.learn_deadband * 1000.0f));
#endif
    return pdFALSE;
  }

  if((subLen == 6U) && (strncmp(pcSub, "target", subLen) == 0)){
    const char *pcVal = FreeRTOS_CLIGetParameter(pcCommandString, 2, &subLen);

    if((pcVal == NULL) || (subLen == 0)){
      term_printf("pid target <0.1C|auto>\r\n");
      return pdFALSE;
    }
    if((subLen == 4U) && (strncmp(pcVal, "auto", subLen) == 0)){
      s_tempTargetOverride = TEMP_TARGET_OVERRIDE_NONE;
      term_printf("pid: target override cleared (back to EPROM config)\r\n");
    }
    else{
      long v = strtol(pcVal, NULL, 10);
      if((v < (long)CONFIG_TEMP_CTL_TARGET_MIN10) || (v > (long)CONFIG_TEMP_CTL_TARGET_MAX10)){
        term_printf("pid: target out of range %ld..%ld (0.1C), board table limit\r\n",
                    (long)CONFIG_TEMP_CTL_TARGET_MIN10, (long)CONFIG_TEMP_CTL_TARGET_MAX10);
        return pdFALSE;
      }
      s_tempTargetOverride = (int16_t)v;
      term_printf("pid: target override = %ld (0.1C), RAM only, cleared by reboot\r\n", v);
    }
    return pdFALSE;
  }

  if((subLen == 4U) && (strncmp(pcSub, "gain", subLen) == 0)){
    const char *pK = FreeRTOS_CLIGetParameter(pcCommandString, 2, &subLen);
    const char *pE1 = FreeRTOS_CLIGetParameter(pcCommandString, 3, &subLen);
    const char *pE2 = FreeRTOS_CLIGetParameter(pcCommandString, 4, &subLen);
    const char *pE3 = FreeRTOS_CLIGetParameter(pcCommandString, 5, &subLen);
    const char *pCf = FreeRTOS_CLIGetParameter(pcCommandString, 6, &subLen);

    if((pK == NULL) || (pE1 == NULL) || (pE2 == NULL) || (pE3 == NULL) ||
       (pCf == NULL) || (subLen != 7U) || (strncmp(pCf, "CONFIRM", subLen) != 0)){
      term_printf("pid gain <Km> <eta1m> <eta2m> <eta3m> CONFIRM\r\n"
                  "  values x0.001, e.g. 'pid gain 50 4 1 1 CONFIRM' = K0.050 eta 0.004/0.001/0.001\r\n"
                  "  WARNING: changes the live thermal loop; RAM only, revert on reboot\r\n");
      return pdFALSE;
    }
#if CONFIG_USING_NN_PID == 1
    {
      long vK = strtol(pK, NULL, 10);
      long vE1 = strtol(pE1, NULL, 10);
      long vE2 = strtol(pE2, NULL, 10);
      long vE3 = strtol(pE3, NULL, 10);

      if((vK < 1L) || (vK > 500L) || (vE1 < 0L) || (vE1 > 100L) ||
         (vE2 < 0L) || (vE2 > 100L) || (vE3 < 0L) || (vE3 > 100L)){
        term_printf("pid gain: K 1..500, eta 0..100 (x0.001) required; rejected\r\n");
        return pdFALSE;
      }
      NNPid_A.k_neuron = (float)vK / 1000.0f;
      NNPid_A.eta1 = (float)vE1 / 1000.0f;
      NNPid_A.eta2 = (float)vE2 / 1000.0f;
      NNPid_A.eta3 = (float)vE3 / 1000.0f;
      term_printf("pid: gain applied K %ld eta %ld/%ld/%ld (x0.001)\r\n", vK, vE1, vE2, vE3);
    }
#else
    term_printf("pid gain: NN-PID not compiled in this build\r\n");
#endif
    return pdFALSE;
  }

  if((subLen == 6U) && (strncmp(pcSub, "weight", subLen) == 0)){
    const char *pW1 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &subLen);
    const char *pW2 = FreeRTOS_CLIGetParameter(pcCommandString, 3, &subLen);
    const char *pW3 = FreeRTOS_CLIGetParameter(pcCommandString, 4, &subLen);
    const char *pCf = FreeRTOS_CLIGetParameter(pcCommandString, 5, &subLen);

    if((pW1 == NULL) || (pW2 == NULL) || (pW3 == NULL) ||
       (pCf == NULL) || (subLen != 7U) || (strncmp(pCf, "CONFIRM", subLen) != 0)){
      term_printf("pid weight <w1m> <w2m> <w3m> CONFIRM   (values x0.001)\r\n"
                  "  w1=P channel, w2=rate(D) channel, w3=acceleration channel\r\n"
                  "  WARNING: live thermal loop; RAM only, revert on reboot\r\n");
      return pdFALSE;
    }
#if CONFIG_USING_NN_PID == 1
    {
      long v1 = strtol(pW1, NULL, 10);
      long v2 = strtol(pW2, NULL, 10);
      long v3 = strtol(pW3, NULL, 10);

      if((v1 < -1000L) || (v1 > 1000L) || (v2 < -1000L) || (v2 > 1000L) ||
         (v3 < -1000L) || (v3 > 1000L)){
        term_printf("pid weight: each weight -1.000..1.000 (x0.001) required; rejected\r\n");
        return pdFALSE;
      }
      NNPid_A.w1 = (float)v1 / 1000.0f;
      NNPid_A.w2 = (float)v2 / 1000.0f;
      NNPid_A.w3 = (float)v3 / 1000.0f;
      term_printf("pid: weights applied w1 %ld w2 %ld w3 %ld (x0.001)\r\n", v1, v2, v3);
    }
#else
    term_printf("pid weight: NN-PID not compiled in this build\r\n");
#endif
    return pdFALSE;
  }

  if((subLen == 5U) && (strncmp(pcSub, "reset", subLen) == 0)){
    const char *pCf = FreeRTOS_CLIGetParameter(pcCommandString, 2, &subLen);

    if((pCf == NULL) || (subLen != 7U) || (strncmp(pCf, "CONFIRM", subLen) != 0)){
      term_printf("pid reset CONFIRM  (re-init to board table: CONFIG_TEMP_CTL_* in BoardConfig.h)\r\n");
      return pdFALSE;
    }
#if CONFIG_USING_NN_PID == 1
    NNPid_Init(&NNPid_A, (float)target010 / 10.0f);
    prv_applyBoardTuning();//恢复板级整定值, 不能停在 lib/nn_pid.c 的通用默认值上
    term_printf("pid: NN-PID re-initialized (K %ld, eta %ld/%ld/%ld, deadband %ldmC)\r\n",
                (long)(NNPid_A.k_neuron * 1000.0f),
                (long)(NNPid_A.eta1 * 1000.0f), (long)(NNPid_A.eta2 * 1000.0f), (long)(NNPid_A.eta3 * 1000.0f),
                (long)(NNPid_A.learn_deadband * 1000.0f));
#else
    term_printf("pid reset: NN-PID not compiled in this build\r\n");
#endif
    return pdFALSE;
  }

  if((subLen == 3U) && (strncmp(pcSub, "log", subLen) == 0)){
    const char *pcSec = FreeRTOS_CLIGetParameter(pcCommandString, 2, &subLen);
    long secs = 10;
    uint32_t t0, dur;

    if((pcSec != NULL) && (subLen > 0)){
      secs = strtol(pcSec, NULL, 10);
    }
    if((secs < 1L) || (secs > 60L)){
      term_printf("pid log <1..60 seconds>\r\n");
      return pdFALSE;
    }
    term_printf("t_ms,target_t,actual_t,out,w1,w2,w3\r\n");
    t0 = HAL_GetTick();
    dur = (uint32_t)secs * 1000UL;
    while((HAL_GetTick() - t0) < dur){
      int16_t curTarget = (s_tempTargetOverride == TEMP_TARGET_OVERRIDE_NONE)
                          ? (int16_t)deviceConfig.laserDiodeA_Temp : s_tempTargetOverride;

      term_printf("%lu,%d,%d,%d",
                  (unsigned long)(HAL_GetTick() - t0),
                  (int)curTarget, (int)NVRAM0[EM_LASER_A_DIODE_TEMP],
                  (int)NVRAM0[EM_TPID0_OUT]);
#if CONFIG_USING_NN_PID == 1
      term_printf(",%ld,%ld,%ld\r\n",
                  (long)prv_milli(NNPid_A.w1), (long)prv_milli(NNPid_A.w2), (long)prv_milli(NNPid_A.w3));
#else
      term_printf("\r\n");
#endif
      // 采样周期锁定 250ms(与温控环同拍), 每拍轮询取消键
      vTaskDelay(pdMS_TO_TICKS(250));
      (void)CliAbortCheck();
      if(CliAbortRequested() != 0U){
        term_printf("# aborted at %lu ms\r\n", (unsigned long)(HAL_GetTick() - t0));
        break;
      }
    }
    CliAbortClear();
    return pdFALSE;
  }

  term_printf("pid: unknown subcommand (target|gain|reset|log)\r\n");
  return pdFALSE;
}

#if (CONFIG_TEMP_CTL_HW_DAC == 0)
// 无 TEC 电流 DAC 的板: 命令保留但只给提示(与"能力不足不删命令"的约定一致)
// tec out <0..CONFIG_TEMP_CTL_OUT_MAX> <sec 1..120> CONFIRM
static BaseType_t prvTecCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                const char *pcCommandString){
  (void)pcWriteBuffer;
  (void)xWriteBufferLen;
  (void)pcCommandString;
  term_printf("tec: this board has no TEC current DAC\r\n");
  return pdFALSE;
}
#else
// tec out <0..CONFIG_TEMP_CTL_OUT_MAX> <sec 1..120> CONFIRM
// 台架定标: 用固定 TEC 电流(开环)跑一段时间, 打印 t_ms,actual,out 曲线,
// 用于测被控对象增益/时间常数, 结束后恢复闭环并把学习状态清零。
static BaseType_t prvTecCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                const char *pcCommandString){
  const char *pcSub = NULL;
  const char *pV = NULL;
  const char *pS = NULL;
  const char *pCf = NULL;
  BaseType_t subLen = 0;
  long v, sec;
  uint32_t t0;
  uint32_t i, n;

  (void)pcWriteBuffer;
  (void)xWriteBufferLen;

  pcSub = FreeRTOS_CLIGetParameter(pcCommandString, 1, &subLen);
  if((pcSub == NULL) || (subLen == 0)){
    term_printf("tec out %d/%d%s\r\n", (int)NVRAM0[EM_TPID0_OUT], CONFIG_TEMP_CTL_OUT_MAX,
                (s_tecOutOverride >= 0) ? " (OVERRIDE)" : "");
    term_printf("tec out <0..%d> <sec 1..120> CONFIRM  : fixed TEC current bench test\r\n",
                CONFIG_TEMP_CTL_OUT_MAX);
    return pdFALSE;
  }
  if((subLen != 3) || (strncmp(pcSub, "out", 3) != 0)){
    term_printf("tec: unknown subcommand (out)\r\n");
    return pdFALSE;
  }

  pV  = FreeRTOS_CLIGetParameter(pcCommandString, 2, &subLen);
  pS  = FreeRTOS_CLIGetParameter(pcCommandString, 3, &subLen);
  pCf = FreeRTOS_CLIGetParameter(pcCommandString, 4, &subLen);
  if((pV == NULL) || (pS == NULL) || (pCf == NULL) ||
     (subLen != 7) || (strncmp(pCf, "CONFIRM", 7) != 0)){
    term_printf("tec out <0..%d> <sec 1..120> CONFIRM\r\n", CONFIG_TEMP_CTL_OUT_MAX);
    return pdFALSE;
  }

  v   = strtol(pV, NULL, 10);
  sec = strtol(pS, NULL, 10);
  if((v < 0L) || (v > (long)CONFIG_TEMP_CTL_OUT_MAX) || (sec < 1L) || (sec > 120L)){
    term_printf("tec: out 0..%d, sec 1..120\r\n", CONFIG_TEMP_CTL_OUT_MAX);
    return pdFALSE;
  }

  s_tecOutOverride = (int16_t)v;
  term_printf("tec: fixed out %ld/%d for %ld s, CSV t_ms,actual,out\r\n",
              v, CONFIG_TEMP_CTL_OUT_MAX, sec);
  t0 = HAL_GetTick();
  n = (uint32_t)sec * 2U;//500ms 采样
  for(i = 0; i < n; i++){
    vTaskDelay(pdMS_TO_TICKS(500));
    term_printf("%lu,%d,%d\r\n", (unsigned long)(HAL_GetTick() - t0),
                (int)NVRAM0[EM_LASER_A_DIODE_TEMP], (int)NVRAM0[EM_TPID0_OUT]);
    if(CliAbortRequested() != 0U){
      term_printf("# aborted at %lu ms\r\n", (unsigned long)(HAL_GetTick() - t0));
      break;
    }
  }
  s_tecOutOverride = TEC_OUT_OVERRIDE_NONE;
  //固定电流期间积累的 u/e 历史会与当前工况不符, 清零后回到闭环重新积累
  NNPid_A.u_prev = 0.0f;
  NNPid_A.e1 = 0.0f;
  NNPid_A.e2 = 0.0f;
  NNPid_A.first_run = 1;
  term_printf("tec: override cleared, loop resumed\r\n");
  CliAbortClear();
  return pdFALSE;
}
#endif

// 命令表: 由 CliPortRegisterBoardCommands 统一注册
static const CLI_Command_Definition_t s_cliMonCommands[] = {
  {
    "mon",
    "\r\nmon [period_ms]:\r\n Live monitor (btop-like): sPLC scan period + CPU usage, RTOS tasks/heap,\r\n"
    " thermal loop, fan and temperature channels. period_ms 100..5000 (default 500).\r\n"
    " Exit with q or Ctrl-C/Ctrl-X/Ctrl-Z\r\n",
    prvMonCommand,
    -1
  },
  {
    "pid",
    "\r\npid [target <0.1C|auto> | gain <Km> <e1m> <e2m> <e3m> CONFIRM | reset CONFIRM | log <sec>]:\r\n"
    " Thermal NN-PID inspect and live tuning (RAM only, revert on reboot)\r\n",
    prvPidCommand,
    -1
  },
  {
    "tec",
    "\r\ntec [out <0..OUT_MAX> <sec 1..120> CONFIRM]:\r\n"
    " Fixed TEC current bench test (open loop), CSV t_ms,actual,out\r\n"
    " OUT_MAX comes from the board table (CONFIG_TEMP_CTL_OUT_MAX)\r\n",
    prvTecCommand,
    -1
  }
};

void sPlcMonRegisterCommands(void){
  size_t cnt = sizeof(s_cliMonCommands) / sizeof(CLI_Command_Definition_t);
  size_t i;

  for(i = 0; i < cnt; i++){
    CliRegisterCommand(&s_cliMonCommands[i]);
  }
}
