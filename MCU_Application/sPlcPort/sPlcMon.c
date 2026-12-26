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
#include "sPlcCal.h"//cal: 一键出厂标定(风扇 + 热管理一次提交)
#include "sPlcBoardCap.h"
#include "BoardConfig.h"//板级能力宏(CONFIG_BOARD_HAS_USB_HOST 等)与 USB Host 句柄声明
#include "FreeRTOS.h"
#include "task.h"
#include "FreeRTOS_CLI.h"
#include "term.h"
#include "tempCtrLoop.h"
#include "tempCtlParam.h"//板级温控参数表(OUT_MAX/设定范围等, 数值在 config/<板>/BoardConfig.h)
#include "treatmentHmi.h"//写门控 treatmentHmiDebugWriteBlock(治疗/核对/USB 流程中禁止破坏性写)
#include "sPlcCli.h"//cal 家族转发: cal fan 的解析入口(sPlcCliFanCalForward)
#include "dcHmiRes.h"//HMI 页面编号(判断是否处于待机页)
#include "MainAppLib.h"//功率标定表反查与 pwrCalDump(pwr 命令)
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

// 监控默认刷新周期(ms): 温控环周期 250ms, 500ms 一帧可看到两拍变化
#define MON_DEFAULT_PERIOD_MS        500U
// 任务状态采样上限 与 固定显示行数(显示行固定才能定点重绘不残留)
#define MON_SAMPLE_TASKS             12U
#define MON_SHOW_TASKS               8U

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

// 任务表按 TCB 地址排序: uxTaskGetSystemState 返回的是就绪链顺序, 任务阻塞后被唤醒
// 会挂到链尾, 于是 mon 的行会自己上下移动。TCB 地址在任务创建后不变(heap_4 单调分配),
// 用它做键即可得到每帧一致的固定顺序; 同名条目的 #n 后缀也随之稳定。
static void prv_sortTasksByHandle(uint8_t n){
  uint8_t i, j;
  TaskStatus_t tmp;

  for(i = 1U; i < n; i ++){
    tmp = s_monTaskStatus[i];
    j = i;
    while((j > 0U) &&
          ((uintptr_t)s_monTaskStatus[j - 1U].xHandle > (uintptr_t)tmp.xHandle)){
      s_monTaskStatus[j] = s_monTaskStatus[j - 1U];
      j --;
    }
    s_monTaskStatus[j] = tmp;
  }
}

static void prv_sampleTasks(void){
  s_monTaskCount = (uint8_t)uxTaskGetSystemState(s_monTaskStatus, MON_SAMPLE_TASKS, &s_monTotalRunTime);
  prv_sortTasksByHandle(s_monTaskCount);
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

// 前向声明: 两路出光回读接口定义在本文件后段(cal therm 段), mon 复用同一口径
// 与后段定义同受 CONFIG_THERM_CTL_ENABLE 守卫: 未启用温控的板不编译这些静态函数,
// 否则声明保留而定义被排除, 链接期报 #114 "referenced but not defined"。
#if CONFIG_THERM_CTL_ENABLE
static uint16_t prvThermAdcLaserCur(void);
static uint16_t prvThermAdcLaserLpd(void);
#endif

// LD0/LD1/TEC 驱动电流码 -> mA: LT3763 ISMON(V=20xVsense, Rsense=3mR) 即 16.667A/V,
// ADC1 为 12 位、3.3V 参考, 故每码 = 3.3/4095*16.667 = 13.43mA;
// 该系数与第24章第10条实测(dac=1500 时 368 码约 4.9A)一致。
// 2026-12-06 原理图核对: TEC 通道 U6 的 Rsense R14 同为 3mR, ISMON 进 ADC_IN6(SPREG_ADC_16),
// 三路检流系数相同, 可直接共用本折算(电阻公差/ISMON 增益误差合计约 ±3%)。
#define MON_ISMON_VREF_MV            3300U
#define MON_ISMON_MA_PER_V           16667U
#define MON_ADC_FULL_SCALE           4095U
static uint32_t prv_ismonMilliAmp(uint16_t code){
  // 必须分两步: code*3300*16667 在 >78 码即溢出 32 位(78*3300*16667 > 2^32),
  // 先算 mV(<=3300) 再折算 mA(<=55.0e6), 两步都在 uint32 内; 半码补偿减少截断误差
  uint32_t mv = ((uint32_t)code * MON_ISMON_VREF_MV + (MON_ADC_FULL_SCALE / 2U)) / MON_ADC_FULL_SCALE;
  return (mv * MON_ISMON_MA_PER_V) / 1000U;
}

// 绘制一帧: 光标归位 + 逐行清行尾, 不滚屏; 行数恒定
static void prv_drawFrame(uint32_t periodMs){
  char laser[14], ht0[14], ht1[14], ht2[14], ht3[14], amb[14], wat[14], hdc[14], tgt[14], err[14];
  int16_t t010 = NVRAM0[EM_LASER_A_DIODE_TEMP];
  int16_t target010 = (s_tempTargetOverride == TEMP_TARGET_OVERRIDE_NONE)
                      ? (int16_t)deviceConfig.laserDiodeA_Temp : s_tempTargetOverride;
  int16_t tecOut = NVRAM0[EM_TPID0_OUT];
  uint32_t upMs = HAL_GetTick();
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
#if CONFIG_THERM_CTL_ENABLE
  term_printf(" FAN0     lvl %u%%  duty %u%%  rpm %u"//DEF-PID-016: 档位与真实占空比分开显示
              TERM_CLEAR_LINE_STR "\r\n",
              (unsigned)laserThermalGetLevel(), (unsigned)laserThermalGetDuty(),
              (unsigned)getFanRpm(FAN_CH0));
#endif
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
  // ---- 电流回读段(LD0/LD1/TEC 均为 LT3763 ISMON 折算) ------------------------
  // 与后段 prvThermAdcLaserCur/Lpd 同受 CONFIG_THERM_CTL_ENABLE 守卫: 未启用温控的板
  // 无 ISMON/LPD 链路, 不编译本段回读与打印。
#if CONFIG_THERM_CTL_ENABLE
  {
    uint16_t curLd0 = prvThermAdcLaserCur();
    uint16_t curLd1 = (uint16_t)NVRAM0[SPREG_ADC_1];
    uint16_t curTec = (uint16_t)NVRAM0[SPREG_ADC_16];
    uint32_t maLd0 = prv_ismonMilliAmp(curLd0);
    uint32_t maLd1 = prv_ismonMilliAmp(curLd1);
    uint32_t maTec = prv_ismonMilliAmp(curTec);

    term_printf(" CURRENT  LD0 %4u %lu.%02luA  LD1 %4u %lu.%02luA"
                TERM_CLEAR_LINE_STR "\r\n",
                (unsigned)curLd0, (unsigned long)(maLd0 / 1000UL), (unsigned long)((maLd0 % 1000UL) / 10UL),
                (unsigned)curLd1, (unsigned long)(maLd1 / 1000UL), (unsigned long)((maLd1 % 1000UL) / 10UL));
    term_printf("          TEC_I %4u %lu.%02luA  LPD %4u  FPD %4u"
                TERM_CLEAR_LINE_STR "\r\n",
                (unsigned)curTec, (unsigned long)(maTec / 1000UL), (unsigned long)((maTec % 1000UL) / 10UL),
                (unsigned)prvThermAdcLaserLpd(), (unsigned)NVRAM0[SPREG_ADC_54]);
  }
#endif
  term_printf("          AMB %s  WATER %s  HDC1080 %s" TERM_CLEAR_LINE_STR "\r\n", amb, wat, hdc);
  // 每一路风扇各自给出占空比(%), 不做求和: 求和会把"某一路被卡在 0"平均掉, 掩盖单路异常
  // 拆两行输出, 保证不超过 80 列, 避免折行破坏 mon 的定行重绘
  term_printf(" FAN      RPM0 %d  CH0 %d%%  CH1 %d%%  CH2 %d%%  CH3 %d%%"
              TERM_CLEAR_LINE_STR "\r\n",
              (int)NVRAM0[EM_FAN0_GET_SPEED],
              (int)NVRAM0[EM_FAN0_SET_SPEED], (int)NVRAM0[EM_FAN0_SET_SPEED + 1],
              (int)NVRAM0[EM_FAN0_SET_SPEED + 2], (int)NVRAM0[EM_FAN0_SET_SPEED + 3]);
  term_printf("          CH4 %d%%  CH5 %d%%  CH6 %d%%  CH7 %d%%"
              TERM_CLEAR_LINE_STR "\r\n",
              (int)NVRAM0[EM_FAN0_SET_SPEED + 4], (int)NVRAM0[EM_FAN0_SET_SPEED + 5],
              (int)NVRAM0[EM_FAN0_SET_SPEED + 6], (int)NVRAM0[EM_FAN0_SET_SPEED + 7]);
  // RTC 时基来源: LSE 正常 / LSI 已降级(精度差, 需校时) / STOP 完全不走时
  term_printf(" RTC      src %-4s  clock %s" TERM_CLEAR_LINE_STR "\r\n",
              RtcClockSourceName(), (RtcClockHwReady() != 0U) ? "ok" : "DOWN");

  // ---- 脚踏来源段(有线/无线) ------------------------------------------------
  // MR 位 12 = 0: 有线(默认); =1: 无线。R_FOOTSWITCH_PLUG/PRESS 是 statusLoop
  // 按当前来源合成后的"有效值", 出光判定只看它们; 两路原始输入恒显示便于定位。
  term_printf(" FSW      src %-8s  eff plug %u  press %u  E63 %u"
              TERM_CLEAR_LINE_STR "\r\n",
              (LD(MR_FOOTSWITCH_WIRELESS) != 0U) ? "WIRELESS" : "WIRED",
              (unsigned)LD(R_FOOTSWITCH_PLUG), (unsigned)LD(R_FOOTSWITCH_PRESS),
              (unsigned)LD(R_WIRELESS_ADAPTER_FAULT));
  term_printf("          wired NC %u  NO %u  wfsw plug %u  no %u  adapter %s"
              TERM_CLEAR_LINE_STR "\r\n",
              (unsigned)LD(X_FOOTSWITCH_NC), (unsigned)LD(X_FOOTSWITCH_NO),
              (unsigned)LD(SPCOIL_WFSWITCH_PLUG), (unsigned)LD(SPCOIL_WFSWITCH_NO),
              (LD(SPCOIL_WFSWITCH_PLUG) != 0U) ? "online" : "offline");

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
  CliPortDiscardInput();//丢掉退出键与 type-ahead, 避免回到控制台后被当成命令重放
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
  if((subLen != 3) || ((strncmp(pcSub, "out", 3) != 0) && (strncmp(pcSub, "cal", 3) != 0))){
    term_printf("tec: unknown subcommand (out|cal)\r\n");
    return pdFALSE;
  }
  if(strncmp(pcSub, "cal", 3) == 0){
    // tec cal: 自动扫出 DAC 码 -> TEC 电流关系。电流由板载 ISMON(SPREG_ADC_16, ADC_IN6) 折算,
    // 不需要外部电流表; 每条一档稳定后取 5 点平均, 输出 CSV 并自动判定线性末端(饱和点)。
    const char *pStep = FreeRTOS_CLIGetParameter(pcCommandString, 2, &subLen);
    const char *pSet  = FreeRTOS_CLIGetParameter(pcCommandString, 3, &subLen);
    const char *pCfm  = FreeRTOS_CLIGetParameter(pcCommandString, 4, &subLen);
    long stepV, settleV;
    uint32_t code, prevCode = 0U, prevMa = 0U, ma0 = 0U, d0 = 0U;
    uint32_t maMax = 0U, codeMax = 0U, saturCode = 0U;
    uint8_t saturFound = 0U, aborted = 0U, firstPoint = 1U;
    uint16_t k;

    if((pStep == NULL) || (pSet == NULL) || (pCfm == NULL) ||
       (subLen != 7) || (strncmp(pCfm, "CONFIRM", 7) != 0)){
      term_printf("tec cal <step 50..%d> <settle_ms 500..5000> CONFIRM\r\n", CONFIG_TEC_DAC_LIMIT_CODE);
      return pdFALSE;
    }
    stepV   = strtol(pStep, NULL, 10);
    settleV = strtol(pSet, NULL, 10);
    if((stepV < 50L) || (stepV > (long)CONFIG_TEC_DAC_LIMIT_CODE) ||
       (settleV < 500L) || (settleV > 5000L)){
      term_printf("tec cal: step 50..%d, settle_ms 500..5000\r\n", CONFIG_TEC_DAC_LIMIT_CODE);
      return pdFALSE;
    }
    term_printf("tec cal: sweep 0..%d step %ld settle %ldms; TEC keeps cooling, stay at the machine\r\n",
                CONFIG_TEC_DAC_LIMIT_CODE, stepV, settleV);
    term_printf("# code,ismon,ma\r\n");
    for(code = 0U; code <= (uint32_t)CONFIG_TEC_DAC_LIMIT_CODE; code += (uint32_t)stepV){
      uint32_t sum = 0U;
      s_tecOutOverride = (int16_t)code;
      vTaskDelay(pdMS_TO_TICKS((uint32_t)settleV / 5U));
      for(k = 0U; k < 5U; k++){
        (void)CliAbortCheck();//必须本命令自己轮询取键: 只读 flag 不会置位(Ctrl-C 无效)
        sum += (uint32_t)NVRAM0[SPREG_ADC_16];
        if(CliAbortRequested() != 0U){ aborted = 1U; break; }
        vTaskDelay(pdMS_TO_TICKS((uint32_t)settleV / 5U));
      }
      if(aborted != 0U){ break; }
      {
        uint16_t codeAvg = (uint16_t)(sum / 5U);
        uint32_t maCur = prv_ismonMilliAmp(codeAvg);
        term_printf("%lu,%u,%lu\r\n", (unsigned long)code, (unsigned)codeAvg, (unsigned long)maCur);
        if(firstPoint != 0U){
          ma0 = maCur;
          firstPoint = 0U;
        }
        else if(code == (uint32_t)stepV){
          d0 = (maCur > ma0) ? (maCur - ma0) : 0U;//首段增量作为"正常斜率"基准
        }
        else if((saturFound == 0U) && (d0 >= 100U)){
          if((((int32_t)maCur - (int32_t)prevMa) * 2) < (int32_t)d0){//增量掉到基准一半以下即判饱和
            saturCode = prevCode;
            saturFound = 1U;
          }
        }
        if(maCur > maMax){
          maMax = maCur;
          codeMax = code;
        }
        prevMa = maCur;
        prevCode = code;
      }
    }
    s_tecOutOverride = TEC_OUT_OVERRIDE_NONE;
    NNPid_A.u_prev = 0.0f;
    NNPid_A.e1 = 0.0f;
    NNPid_A.e2 = 0.0f;
    NNPid_A.first_run = 1;
    CliAbortClear();
    term_printf("# max %lu mA @ code %lu (current is display/diagnostics only)\r\n",
                (unsigned long)maMax, (unsigned long)codeMax);
    term_printf("# zero %lu mA, first-step %lu mA per %ld code\r\n",
                (unsigned long)ma0, (unsigned long)d0, stepV);
    if(saturFound != 0U){
      term_printf("# linear end code %lu (current stops rising above it)\r\n", (unsigned long)saturCode);
      if(saturCode < (uint32_t)CONFIG_TEC_DAC_LIMIT_CODE){
        term_printf("# note: linear end is below the CTRL1 formula limit %d - normal for a TEC load,\r\n",
                    CONFIG_TEC_DAC_LIMIT_CODE);
        term_printf("#       its resistance rises as the cold plate cools, so a fixed 20V output caps the current;\r\n");
        term_printf("#       PID is tuned in DAC code domain, this current is for display only\r\n");
      }
    }
    else{
      term_printf("# linear end: not reached inside 0..%d\r\n", CONFIG_TEC_DAC_LIMIT_CODE);
    }
    term_printf("# note: currents above are ISMON-derived, for display/diagnostics; do NOT use them to tune PID\r\n");
    if(aborted != 0U){
      term_printf("# aborted\r\n");
    }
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
  term_printf("tec: fixed out %ld/%d for %ld s, CSV t_ms,temp0.1C,out\r\n",
              v, CONFIG_TEMP_CTL_OUT_MAX, sec);
  t0 = HAL_GetTick();
  n = (uint32_t)sec * 2U;//500ms 采样
  for(i = 0; i < n; i++){
    vTaskDelay(pdMS_TO_TICKS(500));
    term_printf("%lu,%d,%d\r\n", (unsigned long)(HAL_GetTick() - t0),
                (int)NVRAM0[EM_LASER_A_DIODE_TEMP], (int)NVRAM0[EM_TPID0_OUT]);
    (void)CliAbortCheck();//同 tec cal: 长命令自己不取键, Ctrl-C/X/Z 就不会置位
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

#if CONFIG_THERM_CTL_ENABLE
// ============================================================================
// cal therm: 激光热管理标定(找"最低噪音占空比 + 管芯仍能稳住"的工作点)
//   安全约定(必须保留):
//     1) 固件任何自动流程都不会开激光; 只有本命令的 "laser ... CONFIRM" 分支会开,
//        并要求操作者手动输入 CONFIRM, 说明人已在设备旁;
//     2) 出光时长与电流设定都有编译期硬上限(CONFIG_THERM_CAL_LASER_MAX_SEC /
//        CONFIG_THERM_CAL_LASER_DAC_MAX), 命令参数只能更小;
//     3) 出光期间温度环的 laserThermalTick 每 250ms 独立复查: 到时/管芯接近高温极限/
//        温度故障/联锁断开 -> 立即关光, 不依赖本命令是否还在跑;
//     4) Ctrl-C/Ctrl-X/Ctrl-Z 立即关光; 扫描结束、出错、放弃先关光再退。
// ============================================================================
#define THERM_CAL_MAX_POINTS         12U

typedef struct{
  uint16_t duty;
  int16_t  diode;
  uint16_t tecPct;
  int16_t  hs;
}thermCalPoint_t;

static uint16_t prvThermTecPct(void){
  int16_t out = NVRAM0[EM_TPID0_OUT];
  uint32_t pct;

  if(out <= 0){
    return 0U;
  }
  pct = (((uint32_t)out * 100U) + (uint32_t)(CONFIG_TEMP_CTL_OUT_MAX / 2)) /
        (uint32_t)CONFIG_TEMP_CTL_OUT_MAX;
  return (pct > 100U) ? 100U : (uint16_t)pct;
}

// 激光驱动电流回读(LT3763 ISMON -> LD0_CUR/PA1 -> ADC1_IN1), 单位 = ADC 原始码(0..4095)
static uint16_t prvThermAdcLaserCur(void){
  return (uint16_t)NVRAM0[SPREG_ADC_0];
}

// 激光功率监测二极管回读(LAS_LPD -> PC4 -> ADC1_IN14), 单位 = ADC 原始码
static uint16_t prvThermAdcLaserLpd(void){
  return (uint16_t)NVRAM0[SPREG_ADC_55];
}

// 开光结果自检: 用 ISMON/LPD 两路回读判断"命令了但没出光"的三种情形
//   1) 无驱动电流: LD0_PWM(PC3) 或 CTRL1(LD0_SET) 未真正生效
//   2) 有电流无 LPD: 激光模块/光纤/监测二极管侧问题
//   3) 正常: 两路都随占空比/码值响应
#define THERM_ADC_CUR_PRESENT        10U //ISMON 噪声约 3 码, 10 码以上认为确有驱动电流
#define THERM_ADC_LPD_PRESENT        5U //LPD 噪声约 2 码

static void prvThermCalEmissionCheck(uint16_t curMax, uint16_t lpdMax){
  if(curMax < THERM_ADC_CUR_PRESENT){
    term_printf("cal therm: WARNING no drive current (cur_max=%u) -> DAC/LD0_PWM(PC3) not effective\r\n",
                (unsigned)curMax);
    return;
  }
  if(lpdMax < THERM_ADC_LPD_PRESENT){
    term_printf("cal therm: WARNING current flows (cur_max=%u) but no LPD light (lpd_max=%u)\r\n",
                (unsigned)curMax, (unsigned)lpdMax);
    return;
  }
  term_printf("cal therm: emission ok (cur_max=%u lpd_max=%u)\r\n",
              (unsigned)curMax, (unsigned)lpdMax);
}

// 台架覆盖态(TEC 输出或设定值被 CLI 强制)时, 稳态不代表真实工况:
// 允许继续跑用于"看现象", 但一律禁止落 EPROM。
// 2026-12-05 实测事故: tec 覆盖为 0 时扫描把 minDuty=100% 写进 EPROM。
static uint8_t prvThermCalWritesAllowed(void){
  if(s_tecOutOverride != TEC_OUT_OVERRIDE_NONE){
    term_printf("cal therm: TEC output override active, skip EPROM (let 'tec out' finish)\r\n");
    return 0U;
  }
  if(s_tempTargetOverride != TEMP_TARGET_OVERRIDE_NONE){
    term_printf("cal therm: target override active, skip EPROM ('pid target auto' first)\r\n");
    return 0U;
  }
  return 1U;
}

// 开光页面白名单: 只允许"还没进入治疗流程"的页面(启动/密码/待机 0..13)与
// 信息/诊断服务页(31..34); 病历列表、核对、READY、方案页(14..30)与各种弹窗一律拒绝,
// 避免在治疗相关流程里叠加大电流台架出光。
static uint8_t prvThermPageAllowsLaser(void){
  int16_t page = NVRAM0[EM_DC_PAGE];

  if((page >= 0) && (page <= (int16_t)GDDC_PAGE_STANDBY_TRI_1940_1470_635)){
    return 1U;
  }
  if((page >= (int16_t)GDDC_PAGE_INFORMATION) && (page <= (int16_t)GDDC_PAGE_DIAGNOSIS_CALI)){
    return 1U;
  }
  return 0U;
}

// 可中断等待: 250ms 切片轮询 Ctrl-C/X/Z, 返回 1=被中断
static uint8_t prvThermDelayAbort(uint32_t ms){
  uint32_t elapsed = 0U;

  while(elapsed < ms){
    vTaskDelay(pdMS_TO_TICKS(250));
    elapsed += 250U;
    if(CliAbortRequested() != 0U){
      return 1U;
    }
  }
  return 0U;
}

static void prvThermCalPrintStatus(void){
  char hs[16];
  char dc[16];
  char tg[16];

  prv_fmtTenths(NVRAM0[EM_HT0_TEMP], hs, sizeof(hs));
  prv_fmtTenths(NVRAM0[EM_LASER_A_DIODE_TEMP], dc, sizeof(dc));
  prv_fmtTenths(deviceConfig.laserDiodeA_Temp, tg, sizeof(tg));
  term_printf("cal therm: hs=%sC diode=%sC target=%sC tec=%u%%\r\n",
              hs, dc, tg, (unsigned)prvThermTecPct());
  term_printf("cal therm: fan duty=%u%% min_noise=%u%% trim_floor=%u%%\r\n",
              (unsigned)laserThermalGetDuty(), (unsigned)laserThermalMinDuty(),
              (unsigned)CONFIG_THERM_MIN_DUTY);
  term_printf("cal therm: eprom magic=0x%04X %s, minDuty=%u%%, calDac=%u, calTec=%u%%, flags=0x%04X\r\n",
              (unsigned)deviceConfig.thermCalMagic,
              (deviceConfig.thermCalMagic == DEVICE_CFG_THERM_CAL_MAGIC) ? "(valid)" : "(not calibrated)",
              (unsigned)deviceConfig.thermMinDuty,
              (unsigned)deviceConfig.thermCalLaserDac,
              (unsigned)deviceConfig.thermCalTecPct,
              (unsigned)deviceConfig.thermCalFlags);
  term_printf("cal therm: laser=%s remain=%lu ms, ctl=%s, page=%d, write=%u\r\n",
              (laserThermalLaserIsOn() != 0U) ? "ON" : "off",
              (unsigned long)laserThermalLaserRemainMs(),
              (laserThermalCalBusy() != 0U) ? "CAL" : "auto",
              (int)NVRAM0[EM_DC_PAGE], (unsigned)treatmentHmiDebugWriteBlock());
}
#endif

#if CONFIG_THERM_CTL_ENABLE
// 无激光基线: 用两个极端占空比各跑一段, 让人先看清"光不开时"风扇能带走多少热,
// 以及 TEC 在满载/最低两档的强度差。只观察, 不写 EPROM。
static void prvThermCalBaseline(void){
  uint32_t dwellMs = (uint32_t)CONFIG_THERM_CAL_DWELL_MS * 2U;
  char b0[16];
  char b1[16];
  int16_t hsHigh, dHigh;
  int16_t hsLow, dLow;

  laserThermalCalSetBusy(1U);
  laserThermalCalSetDuty(100U);
  term_printf("cal therm: baseline 100%% duty for %lu ms (laser OFF)\r\n",
              (unsigned long)dwellMs);
  if(prvThermDelayAbort(dwellMs) != 0U){
    term_printf("# aborted\r\n");
    laserThermalCalSetBusy(0U);
    laserThermalCalSetDuty(laserThermalMinDuty());
    CliAbortClear();
    return;
  }
  hsHigh = NVRAM0[EM_HT0_TEMP];
  dHigh = NVRAM0[EM_LASER_A_DIODE_TEMP];
  prv_fmtTenths(hsHigh, b0, sizeof(b0));
  prv_fmtTenths(dHigh, b1, sizeof(b1));
  term_printf("cal therm: duty=100 hs=%s diode=%s tec=%u%%\r\n", b0, b1,
              (unsigned)prvThermTecPct());

  laserThermalCalSetDuty(laserThermalMinDuty());
  term_printf("cal therm: baseline %u%% duty for %lu ms (laser OFF)\r\n",
              (unsigned)laserThermalMinDuty(), (unsigned long)dwellMs);
  if(prvThermDelayAbort(dwellMs) != 0U){
    term_printf("# aborted\r\n");
    laserThermalCalSetBusy(0U);
    laserThermalCalSetDuty(laserThermalMinDuty());
    CliAbortClear();
    return;
  }
  hsLow = NVRAM0[EM_HT0_TEMP];
  dLow = NVRAM0[EM_LASER_A_DIODE_TEMP];
  prv_fmtTenths(hsLow, b0, sizeof(b0));
  prv_fmtTenths(dLow, b1, sizeof(b1));
  term_printf("cal therm: duty=%u hs=%s diode=%s tec=%u%%\r\n",
              (unsigned)laserThermalMinDuty(), b0, b1, (unsigned)prvThermTecPct());
  prv_fmtTenths((int16_t)(hsLow - hsHigh), b0, sizeof(b0));
  prv_fmtTenths((int16_t)(dLow - dHigh), b1, sizeof(b1));
  term_printf("cal therm: rise(min-vs-100%%) hs=%sK diode=%sK\r\n", b0, b1);
  term_printf("cal therm: baseline done, nothing written to EPROM\r\n");

  laserThermalCalSetBusy(0U);
  laserThermalCalSetDuty(laserThermalMinDuty());
  CliAbortClear();
}

// 激光模式扫描: 唯一会开激光的分支, 调用前必须已通过 CONFIRM 与全部前置检查
static void prvThermCalLaser(uint16_t dacCode, uint32_t holdMs){
  thermCalPoint_t pts[THERM_CAL_MAX_POINTS];
  uint8_t cnt = 0U;
  uint8_t i;
  uint8_t aborted = 0U;
  uint8_t best = 0xFFU;
  uint8_t rc;
  uint16_t duty;
  uint16_t cur;
  uint16_t lpd;
  uint16_t curMax;
  uint16_t lpdMax;
  uint32_t settleMs = 0U;
  int16_t target = deviceConfig.laserDiodeA_Temp;
  int16_t limit = (int16_t)(target + (int16_t)CONFIG_THERM_DIODE_TOL_K10);
  char d0[16];
  char h0[16];

  laserThermalCalSetBusy(1U);
  laserThermalCalSetDuty((uint16_t)CONFIG_THERM_CAL_DUTY_START);
  rc = laserThermalLaserOn(dacCode, holdMs);
  if(rc != 0U){
    term_printf("cal therm: laser refused (code %u: 1=busy 2=time 3=dac 4=treating 5=fault)\r\n",
                (unsigned)rc);
    laserThermalCalSetBusy(0U);
    laserThermalCalSetDuty(laserThermalMinDuty());
    return;
  }
  term_printf("cal therm: laser ON dac=%u, settle %lu ms at %u%% duty\r\n",
              (unsigned)dacCode, (unsigned long)CONFIG_THERM_CAL_SETTLE_MS,
              (unsigned)CONFIG_THERM_CAL_DUTY_START);

  while((settleMs < (uint32_t)CONFIG_THERM_CAL_SETTLE_MS) && (aborted == 0U)){
    if((prvThermDelayAbort(1000U) != 0U) || (laserThermalLaserIsOn() == 0U)){
      aborted = 1U;
      break;
    }
    settleMs += 1000U;
  }

  term_printf("# duty,diode,tec_pct,hs,cur,lpd,remain_ms\r\n");
  duty = (uint16_t)CONFIG_THERM_CAL_DUTY_START;
  curMax = 0U;
  lpdMax = 0U;
  while((aborted == 0U) && (laserThermalLaserIsOn() != 0U) &&
        (duty >= (uint16_t)CONFIG_THERM_CAL_DUTY_MIN) && (cnt < THERM_CAL_MAX_POINTS)){
    if(laserThermalLaserRemainMs() < (uint32_t)(CONFIG_THERM_CAL_DWELL_MS + 4000U)){
      term_printf("cal therm: time budget reached at duty=%u%%\r\n", (unsigned)duty);
      break;
    }
    laserThermalCalSetDuty(duty);
    if((prvThermDelayAbort((uint32_t)CONFIG_THERM_CAL_DWELL_MS) != 0U) ||
       (laserThermalLaserIsOn() == 0U)){
      aborted = 1U;
      break;
    }
    pts[cnt].duty = duty;
    pts[cnt].diode = NVRAM0[EM_LASER_A_DIODE_TEMP];
    pts[cnt].tecPct = prvThermTecPct();
    pts[cnt].hs = NVRAM0[EM_HT0_TEMP];
    cur = prvThermAdcLaserCur();
    lpd = prvThermAdcLaserLpd();
    if(cur > curMax){ curMax = cur; }
    if(lpd > lpdMax){ lpdMax = lpd; }
    term_printf("%u,%d,%u,%d,%u,%u,%lu\r\n", (unsigned)pts[cnt].duty, (int)pts[cnt].diode,
                (unsigned)pts[cnt].tecPct, (int)pts[cnt].hs,
                (unsigned)cur, (unsigned)lpd,
                (unsigned long)laserThermalLaserRemainMs());
    cnt++;
    if(duty < ((uint16_t)CONFIG_THERM_CAL_DUTY_MIN + (uint16_t)CONFIG_THERM_CAL_DUTY_STEP)){
      break;
    }
    duty = (uint16_t)(duty - (uint16_t)CONFIG_THERM_CAL_DUTY_STEP);
  }

  // 先关光再判读: 判据看的是"该档稳态时"的管芯温度与 TEC 强度
  laserThermalLaserOff();
  if(cnt > 0U){
    prvThermCalEmissionCheck(curMax, lpdMax);
  }

  if((cnt > 0U) && (aborted == 0U)){
    // 降序记录, 从最小占空比往上找第一个满足(管芯<=设定+容差 且 TEC<=饱和门限)的档
    for(i = cnt; i > 0U; i--){
      uint8_t idx = (uint8_t)(i - 1U);
      if((pts[idx].diode <= limit) &&
         (pts[idx].tecPct <= (uint16_t)CONFIG_THERM_CAL_TEC_LIMIT_PCT)){
        best = idx;
        break;
      }
    }
  }
  if(best != 0xFFU){
    prv_fmtTenths(pts[best].diode, d0, sizeof(d0));
    prv_fmtTenths(pts[best].hs, h0, sizeof(h0));
    term_printf("cal therm: best duty=%u%% diode=%sC hs=%sC tec=%u%%\r\n",
                (unsigned)pts[best].duty, d0, h0, (unsigned)pts[best].tecPct);
    if((treatmentHmiDebugWriteBlock() != 0U) || (prvThermCalWritesAllowed() == 0U)){
      // 扫描过程中若 HMI 进了治疗/核对/USB 流程, 或台架覆盖态, 放弃落盘(数据仍打印在上面, 可人工录入)
      term_printf("cal therm: EPROM NOT written (HMI busy or override active)\r\n");
    }
    else{
      deviceConfig.thermCalMagic = (uint16_t)DEVICE_CFG_THERM_CAL_MAGIC;
      deviceConfig.thermMinDuty = (uint8_t)pts[best].duty;
      deviceConfig.thermCalTecPct = (uint8_t)pts[best].tecPct;
      deviceConfig.thermCalLaserDac = dacCode;
      deviceConfig.thermCalDiodeTempK10 = pts[best].diode;
      deviceConfig.thermCalFlags = 0x0001U;//bit0=激光模式标定
      saveDeviceConfig();
      term_printf("cal therm: saved to EPROM, magic=0x%04X\r\n",
                  (unsigned)deviceConfig.thermCalMagic);
    }
  }
  else{
    term_printf("cal therm: no point met diode<=%d.%dC && tec<=%u%%, EPROM unchanged\r\n",
                (int)(limit / 10), (int)(limit % 10), (unsigned)CONFIG_THERM_CAL_TEC_LIMIT_PCT);
    if(aborted != 0U){
      term_printf("# aborted: laser off, EPROM unchanged\r\n");
    }
  }

  laserThermalCalSetBusy(0U);
  laserThermalCalSetDuty(laserThermalMinDuty());
  CliAbortClear();
  term_printf("cal therm: done, laser off, fan back to auto at %u%%\r\n",
              (unsigned)laserThermalMinDuty());
}

// ----------------------------------------------------------------------------
// cal therm tune: 一次同时整定"最低噪音占空比"与温控 NN-PID 参数
//   A 段(第一次开光): 占空比阶梯扫描, 选"管芯达标 且 TEC 仍留余量"的最低占空比(降噪)
//   B 段(第二次开光): 在选定占空比下保持 -> 目标下切 0.5K 阶跃, 用建立时间/过冲判定
//                    K 缩放; 改动后复测一次, 变差则回滚。全程受激光 120s 硬上限与
//                    250ms 安全复查保护, Ctrl-C 立即关光。
// ----------------------------------------------------------------------------
typedef struct{
  int16_t  endDiode;//观察窗口末尾管芯温度
  int16_t  minDiode;//窗口内最低管芯温度
  int16_t  ripple; //窗口内峰峰值
  uint16_t t90s;   //到达 90% 阶跃的时刻(s), 0=窗口内未到达
}thermStepRes_t;

// 1s 粒度采样阶跃窗口: 返回 1=中断或已关光
static uint8_t prvThermSampleStep(int16_t stepTarget, uint32_t ms, thermStepRes_t *res){
  int16_t v = 0;
  int16_t minV = 0;
  int16_t maxV = 0;
  uint8_t first = 1U;
  uint16_t t90 = 0U;
  uint32_t elapsed = 0U;
  int16_t thr = (int16_t)(stepTarget + 1);//90% 达成: 距新目标 0.1K 以内

  while(elapsed < ms){
    if((prvThermDelayAbort(1000U) != 0U) || (laserThermalLaserIsOn() == 0U)){
      return 1U;
    }
    elapsed += 1000U;
    v = NVRAM0[EM_LASER_A_DIODE_TEMP];
    if(first != 0U){
      minV = v;
      maxV = v;
      first = 0U;
    }
    if(v < minV){ minV = v; }
    if(v > maxV){ maxV = v; }
    if((t90 == 0U) && (v <= thr)){
      t90 = (uint16_t)(elapsed / 1000U);
    }
  }
  res->endDiode = v;
  res->minDiode = minV;
  res->ripple = (int16_t)(maxV - minV);
  res->t90s = t90;
  return 0U;
}

// 稳态保持窗口: 均值 + 波动
static uint8_t prvThermSampleHold(uint32_t ms, int16_t *meanDiode, uint16_t *meanTec,
                                  int16_t *ripple){
  int16_t v = 0;
  int16_t minV = 0;
  int16_t maxV = 0;
  uint8_t first = 1U;
  int32_t sum = 0;
  int32_t tecSum = 0;
  uint32_t elapsed = 0U;
  uint32_t n = 0U;

  while(elapsed < ms){
    if((prvThermDelayAbort(1000U) != 0U) || (laserThermalLaserIsOn() == 0U)){
      return 1U;
    }
    elapsed += 1000U;
    v = NVRAM0[EM_LASER_A_DIODE_TEMP];
    if(first != 0U){
      minV = v;
      maxV = v;
      first = 0U;
    }
    if(v < minV){ minV = v; }
    if(v > maxV){ maxV = v; }
    sum += (int32_t)v;
    tecSum += (int32_t)prvThermTecPct();
    n++;
  }
  if(n == 0U){
    return 1U;
  }
  *meanDiode = (int16_t)(sum / (int32_t)n);
  *meanTec = (uint16_t)(tecSum / (int32_t)n);
  *ripple = (int16_t)(maxV - minV);
  return 0U;
}

// 阶跃评价: 分越低越好(过冲优先惩罚, 其次未建立起)
static int16_t prvThermStepScore(const thermStepRes_t *r, int16_t stepTarget){
  int16_t ov = (int16_t)(stepTarget - r->minDiode);//低于新目标越多=过冲越大
  int16_t score = 0;

  if(ov > 0){ score = (int16_t)(ov * 10); }
  if(r->t90s == 0U){
    score = (int16_t)(score + 200);
  }
  else if(r->t90s > 12U){
    score = (int16_t)(score + 50);
  }
  return score;
}

// out != NULL: 只测量并把结果填进 out, 不写 EPROM(cal 用, 由 cal 统一提交);
// out == NULL: 兼容原 cal therm tune, 测量完直接落盘。
static void prvThermCalTune(uint16_t dacCode, uint32_t scanMs, thermCalRes_t *out){
  thermCalPoint_t pts[THERM_CAL_MAX_POINTS];
  uint8_t cnt = 0U;
  uint8_t i;
  uint8_t rc;
  uint8_t aborted = 0U;
  uint8_t best = 0xFFU;
  uint8_t pidDone = 0U;
  uint16_t duty = (uint16_t)CONFIG_THERM_CAL_DUTY_START;
  uint16_t cur = 0U;
  uint16_t lpd = 0U;
  uint16_t curMax = 0U;
  uint16_t lpdMax = 0U;
  uint32_t settleMs = 0U;
  uint16_t floorDuty;
  uint16_t tecMean = 0U;
  int16_t target = deviceConfig.laserDiodeA_Temp;
  int16_t limit = (int16_t)(target + (int16_t)CONFIG_THERM_DIODE_TOL_K10);
  int16_t stepTarget;
  int16_t holdMean;
  int16_t holdRipple;
  int16_t kNow, kTry;
  uint16_t kTmp;
  uint16_t e1, e2, e3, db;
  uint16_t e1Try, e2Try, e3Try, dbTry;
  thermStepRes_t s1, s2;
  int16_t sc1, sc2;
  char d0[16];
  char h0[16];

  if(out != NULL){
    out->ok = 0U;
    out->pidDone = 0U;
  }
  laserThermalCalSetBusy(1U);
  laserThermalCalSetDuty((uint16_t)CONFIG_THERM_CAL_DUTY_START);
  rc = laserThermalLaserOn(dacCode, scanMs);
  if(rc != 0U){
    term_printf("cal therm: laser refused (code %u: 1=busy 2=time 3=dac 4=treating 5=fault)\r\n",
                (unsigned)rc);
    laserThermalCalSetBusy(0U);
    laserThermalCalSetDuty(laserThermalMinDuty());
    return;
  }
  term_printf("cal therm: tune A - scan dac=%u for %lu ms (settle %lu ms)\r\n",
              (unsigned)dacCode, (unsigned long)scanMs,
              (unsigned long)CONFIG_THERM_CAL_SETTLE_MS);

  while((settleMs < (uint32_t)CONFIG_THERM_CAL_SETTLE_MS) && (aborted == 0U)){
    if((prvThermDelayAbort(1000U) != 0U) || (laserThermalLaserIsOn() == 0U)){
      aborted = 1U;
    }
    settleMs += 1000U;
  }

  if(aborted == 0U){
    term_printf("# duty,diode,tec_pct,hs,cur,lpd,remain_ms\r\n");
    curMax = 0U;
    lpdMax = 0U;
    while((laserThermalLaserIsOn() != 0U) &&
          (duty >= (uint16_t)CONFIG_THERM_CAL_DUTY_MIN) && (cnt < THERM_CAL_MAX_POINTS)){
      if(laserThermalLaserRemainMs() < (uint32_t)(CONFIG_THERM_CAL_DWELL_MS + 4000U)){
        term_printf("cal therm: scan time budget reached at duty=%u%%\r\n", (unsigned)duty);
        break;
      }
      laserThermalCalSetDuty(duty);
      if((prvThermDelayAbort((uint32_t)CONFIG_THERM_CAL_DWELL_MS) != 0U) ||
         (laserThermalLaserIsOn() == 0U)){
        aborted = 1U;
        break;
      }
      pts[cnt].duty = duty;
      pts[cnt].diode = NVRAM0[EM_LASER_A_DIODE_TEMP];
      pts[cnt].tecPct = prvThermTecPct();
      pts[cnt].hs = NVRAM0[EM_HT0_TEMP];
      cur = prvThermAdcLaserCur();
      lpd = prvThermAdcLaserLpd();
      if(cur > curMax){ curMax = cur; }
      if(lpd > lpdMax){ lpdMax = lpd; }
      term_printf("%u,%d,%u,%d,%u,%u,%lu\r\n", (unsigned)pts[cnt].duty, (int)pts[cnt].diode,
                  (unsigned)pts[cnt].tecPct, (int)pts[cnt].hs,
                  (unsigned)cur, (unsigned)lpd,
                  (unsigned long)laserThermalLaserRemainMs());
      cnt++;
      if(duty < ((uint16_t)CONFIG_THERM_CAL_DUTY_MIN + (uint16_t)CONFIG_THERM_CAL_DUTY_STEP)){
        break;
      }
      duty = (uint16_t)(duty - (uint16_t)CONFIG_THERM_CAL_DUTY_STEP);
    }
  }
  laserThermalLaserOff();

  // A 段出光有效性自检: 命令了满码但 ISMON/LPD 都不响应, 说明后面所有温升数据都不可信
  if(cnt > 0U){
    prvThermCalEmissionCheck(curMax, lpdMax);
  }

  // 判据: 先按"管芯达标 + TEC 留余量"从最低档往上找; 找不到再退回旧判据(只看筒芯达标)
  if((cnt > 0U) && (aborted == 0U)){
    for(i = cnt; i > 0U; i--){
      uint8_t idx = (uint8_t)(i - 1U);
      if((pts[idx].diode <= limit) &&
         (pts[idx].tecPct <= (uint16_t)CONFIG_THERM_CAL_TEC_TARGET_PCT)){
        best = idx;
        break;
      }
    }
    if(best == 0xFFU){
      for(i = cnt; i > 0U; i--){
        uint8_t idx = (uint8_t)(i - 1U);
        if(pts[idx].diode <= limit){
          best = idx;
          break;
        }
      }
      if(best != 0xFFU){
        term_printf("cal therm: warning tec=%u%% > %u%%, fan lower would kill control headroom\r\n",
                    (unsigned)pts[best].tecPct, (unsigned)CONFIG_THERM_CAL_TEC_TARGET_PCT);
      }
    }
  }

  if(best == 0xFFU){
    term_printf("cal therm: tune A found no usable point, EPROM unchanged\r\n");
    laserThermalCalSetBusy(0U);
    laserThermalCalSetDuty(laserThermalMinDuty());
    CliAbortClear();
    return;
  }

  floorDuty = pts[best].duty;
  prv_fmtTenths(pts[best].diode, d0, sizeof(d0));
  term_printf("cal therm: tune A best duty=%u%% diode=%sC tec=%u%%\r\n",
              (unsigned)floorDuty, d0, (unsigned)pts[best].tecPct);

  // ---- B 段: 冷却到目标附近后第二次开光, 做保持 + 阶跃整定 ----
  laserThermalCalSetDuty(100U);
  term_printf("cal therm: tune B cooling down (laser off, fan 100%%)\r\n");
  {
    uint32_t coolMs = 0U;
    while(coolMs < (uint32_t)CONFIG_THERM_CAL_TUNE_COOLDOWN_MS){
      if(prvThermDelayAbort(1000U) != 0U){ aborted = 1U; break; }
      coolMs += 1000U;
      if(NVRAM0[EM_LASER_A_DIODE_TEMP] <= (int16_t)(target + 1)){ break; }
    }
  }
  if(aborted != 0U){
    term_printf("cal therm: aborted during cooldown, EPROM unchanged\r\n");
    laserThermalCalSetBusy(0U);
    laserThermalCalSetDuty(laserThermalMinDuty());
    CliAbortClear();
    return;
  }

  laserThermalCalSetDuty(floorDuty);
  rc = laserThermalLaserOn(dacCode,
                           (uint32_t)CONFIG_THERM_CAL_TUNE_HOLD_MS +
                           (uint32_t)CONFIG_THERM_CAL_TUNE_STEP_MS * 3U + 8000U);
  if(rc != 0U){
    term_printf("cal therm: tune B laser refused (code %u), fan point kept in RAM only\r\n",
                (unsigned)rc);
    laserThermalCalSetBusy(0U);
    laserThermalCalSetDuty(laserThermalMinDuty());
    CliAbortClear();
    return;
  }

  prv_fmtTenths((int16_t)CONFIG_THERM_CAL_TUNE_STEP_K10, h0, sizeof(h0));
  term_printf("cal therm: tune B hold %lu ms at %u%%, then step -%sK\r\n",
              (unsigned long)CONFIG_THERM_CAL_TUNE_HOLD_MS, (unsigned)floorDuty, h0);

  if(prvThermSampleHold((uint32_t)CONFIG_THERM_CAL_TUNE_HOLD_MS, &holdMean, &tecMean,
                        &holdRipple) != 0U){
    term_printf("cal therm: tune B hold aborted, EPROM unchanged\r\n");
    laserThermalLaserOff();
    laserThermalCalSetBusy(0U);
    laserThermalCalSetDuty(laserThermalMinDuty());
    CliAbortClear();
    return;
  }
  prv_fmtTenths(holdMean, d0, sizeof(d0));
  prv_fmtTenths(holdRipple, h0, sizeof(h0));
  term_printf("cal therm: tune B hold diode=%sC tec=%u%% ripple=%sK\r\n",
              d0, (unsigned)tecMean, h0);

  stepTarget = (int16_t)(target - (int16_t)CONFIG_THERM_CAL_TUNE_STEP_K10);
  s_tempTargetOverride = stepTarget;
  if(prvThermSampleStep(stepTarget, (uint32_t)CONFIG_THERM_CAL_TUNE_STEP_MS, &s1) != 0U){
    s_tempTargetOverride = TEMP_TARGET_OVERRIDE_NONE;
    term_printf("cal therm: tune B step aborted, EPROM unchanged\r\n");
    laserThermalLaserOff();
    laserThermalCalSetBusy(0U);
    laserThermalCalSetDuty(laserThermalMinDuty());
    CliAbortClear();
    return;
  }
  s_tempTargetOverride = TEMP_TARGET_OVERRIDE_NONE;
  sc1 = prvThermStepScore(&s1, stepTarget);
  prv_fmtTenths((int16_t)(stepTarget - s1.minDiode), h0, sizeof(h0));
  prv_fmtTenths(s1.endDiode, d0, sizeof(d0));
  term_printf("cal therm: tune B step t90=%us overshoot=%sK end=%sC\r\n",
              (unsigned)s1.t90s, h0, d0);

  laserThermalPidGet(&kTmp, &e1, &e2, &e3, &db);
  kNow = (int16_t)kTmp;
  e1Try = e1; e2Try = e2; e3Try = e3; dbTry = db;
  kTry = kNow;

  if(holdRipple > (int16_t)CONFIG_THERM_CAL_TUNE_RIPPLE_K10){
    prv_fmtTenths(holdRipple, h0, sizeof(h0));
    term_printf("cal therm: tune B ripple %sK too noisy, K kept\r\n", h0);
  }
  else{
    if((stepTarget - s1.minDiode) >= 3){
      kTry = (int16_t)(((int32_t)kNow * (int32_t)CONFIG_THERM_CAL_TUNE_K_DN_PCT) / 100);
      term_printf("cal therm: tune B overshoot -> K down\r\n");
    }
    else if(s1.t90s == 0U){
      kTry = (int16_t)(((int32_t)kNow * (int32_t)CONFIG_THERM_CAL_TUNE_K_UP_PCT) / 100);
      term_printf("cal therm: tune B sluggish -> K up\r\n");
    }
    else{
      term_printf("cal therm: tune B response ok -> K kept\r\n");
    }
    if(kTry < (int16_t)CONFIG_THERM_CAL_TUNE_K_MIN){ kTry = (int16_t)CONFIG_THERM_CAL_TUNE_K_MIN; }
    if(kTry > (int16_t)CONFIG_THERM_CAL_TUNE_K_MAX){ kTry = (int16_t)CONFIG_THERM_CAL_TUNE_K_MAX; }
    if((kTry != kNow) && (kNow > 0)){
      // 学习率按同一比例缩放, 保持 K/eta 比不变(改变的是整环强度而不是学习节奏)
      e1Try = (uint16_t)(((uint32_t)e1 * (uint32_t)kTry) / (uint32_t)kNow);
      e2Try = (uint16_t)(((uint32_t)e2 * (uint32_t)kTry) / (uint32_t)kNow);
      e3Try = (uint16_t)(((uint32_t)e3 * (uint32_t)kTry) / (uint32_t)kNow);
      if(e1Try == 0U){ e1Try = 1U; }
      if(e2Try == 0U){ e2Try = 1U; }
      if(e3Try == 0U){ e3Try = 1U; }
    }
  }

  if((kTry != kNow) && (laserThermalLaserIsOn() != 0U)){
    // 复测: 应用候选值 -> 等回稳 -> 同一阶跃, 变差则回滚
    uint32_t settleFlat = 0U;

    term_printf("cal therm: tune B verify K %d -> %d (eta %u/%u/%u)\r\n",
                (int)kNow, (int)kTry, (unsigned)e1Try, (unsigned)e2Try, (unsigned)e3Try);
    laserThermalPidSet((uint16_t)kTry, e1Try, e2Try, e3Try, dbTry);
    while(settleFlat < 10000U){
      if(prvThermDelayAbort(1000U) != 0U){ break; }
      settleFlat += 1000U;
    }
    if((laserThermalLaserIsOn() != 0U) && (CliAbortRequested() == 0U)){
      s_tempTargetOverride = stepTarget;
      if(prvThermSampleStep(stepTarget, (uint32_t)CONFIG_THERM_CAL_TUNE_STEP_MS, &s2) == 0U){
        s_tempTargetOverride = TEMP_TARGET_OVERRIDE_NONE;
        sc2 = prvThermStepScore(&s2, stepTarget);
        prv_fmtTenths((int16_t)(stepTarget - s2.minDiode), h0, sizeof(h0));
        term_printf("cal therm: tune B verify t90=%us overshoot=%sK score %d vs %d\r\n",
                    (unsigned)s2.t90s, h0, (int)sc2, (int)sc1);
        if(sc2 > sc1){
          laserThermalPidSet((uint16_t)kNow, e1, e2, e3, db);
          term_printf("cal therm: tune B verify worse, rolled back to K=%d\r\n", (int)kNow);
          kTry = kNow;
          e1Try = e1; e2Try = e2; e3Try = e3;
        }
        else{
          pidDone = 1U;
          term_printf("cal therm: tune B verify ok, K=%d kept\r\n", (int)kTry);
        }
      }
      else{
        s_tempTargetOverride = TEMP_TARGET_OVERRIDE_NONE;
      }
    }
    else{
      laserThermalPidSet((uint16_t)kNow, e1, e2, e3, db);
      term_printf("cal therm: tune B verify skipped, rolled back to K=%d\r\n", (int)kNow);
      kTry = kNow;
      e1Try = e1; e2Try = e2; e3Try = e3;
    }
  }
  else if(kTry == kNow){
    pidDone = 1U;// 已验证过当前参数可用, 允许落盘
  }
  s_tempTargetOverride = TEMP_TARGET_OVERRIDE_NONE;

  laserThermalLaserOff();
  laserThermalCalSetDuty(100U);
  CliAbortClear();

  if(out != NULL){
    // cal 路径: 只交结果, 落盘由 cal 在两段都成功后一次性完成
    out->ok = 1U;
    out->pidDone = pidDone;
    out->minDuty = (uint8_t)floorDuty;
    out->tecPct = (uint8_t)pts[best].tecPct;
    out->dac = dacCode;
    out->diodeK10 = pts[best].diode;
    out->k = kTry;
    out->eta1 = e1Try;
    out->eta2 = e2Try;
    out->eta3 = e3Try;
    out->deadband = dbTry;
  }
  else if((treatmentHmiDebugWriteBlock() != 0U) || (prvThermCalWritesAllowed() == 0U)){
    term_printf("cal therm: EPROM NOT written (HMI busy or override active)\r\n");
  }
  else{
    deviceConfig.thermCalMagic = (uint16_t)DEVICE_CFG_THERM_CAL_MAGIC;
    deviceConfig.thermMinDuty = (uint8_t)floorDuty;
    deviceConfig.thermCalTecPct = (uint8_t)pts[best].tecPct;
    deviceConfig.thermCalLaserDac = dacCode;
    deviceConfig.thermCalDiodeTempK10 = pts[best].diode;
    deviceConfig.thermCalFlags = 0x0001U;//bit0=激光模式扫描
    if(pidDone != 0U){
      deviceConfig.thermPidMagic = (uint16_t)DEVICE_CFG_THERM_PID_MAGIC;
      deviceConfig.thermPidKMilli = (uint16_t)((kTry < 0) ? 0 : kTry);
      deviceConfig.thermPidEta1Milli = e1Try;
      deviceConfig.thermPidEta2Milli = e2Try;
      deviceConfig.thermPidEta3Milli = e3Try;
      deviceConfig.thermPidDeadbandMilli = dbTry;
      deviceConfig.thermCalFlags |= 0x0002U;//bit1=NN-PID 已验证
    }
    saveDeviceConfig();
    term_printf("cal therm: saved minDuty=%u%% tec=%u%% K=%d pidMagic=0x%04X flags=0x%04X\r\n",
                (unsigned)deviceConfig.thermMinDuty, (unsigned)deviceConfig.thermCalTecPct,
                (int)kTry, (unsigned)deviceConfig.thermPidMagic,
                (unsigned)deviceConfig.thermCalFlags);
  }

  laserThermalCalSetBusy(0U);
  laserThermalCalSetDuty(laserThermalMinDuty());
  CliAbortClear();
  term_printf("cal therm: tune done, laser off, fan back to auto at %u%%\r\n",
              (unsigned)laserThermalMinDuty());
}
#endif

#if CONFIG_THERM_CTL_ENABLE
// 开光前置检查(cal therm laser / tune 共用): 返回 1=允许, 0=已打印拒绝原因
static uint8_t prvThermCalPrecheck(void){
  if(LD(R_ESTOP)){
    term_printf("bench: refused, emergency stop is pressed (release it first)\r\n");
    return 0U;
  }
  if(treatmentHmiDebugWriteBlock() != 0U){
    term_printf("cal therm: refused, HMI busy (treatment/verify/USB)\r\n");
    return 0U;
  }
  if(prvThermPageAllowsLaser() == 0U){
    term_printf("cal therm: refused, page %d is in treatment flow (need 0..13 or 31..34)\r\n",
                (int)NVRAM0[EM_DC_PAGE]);
    return 0U;
  }
  if(LD(R_INTERLOCK)){
    term_printf("cal therm: refused, interlock open\r\n");
    return 0U;
  }
  if(LD(R_TEMP_FAULT)){
    term_printf("cal therm: refused, temp fault active\r\n");
    return 0U;
  }
  if(sPlcLaserIsEmitting() != 0U){
    term_printf("cal therm: refused, treatment laser is running\r\n");
    return 0U;
  }
  return 1U;
}
#endif

#if CONFIG_THERM_CTL_ENABLE
// cal therm [run confirm | laser <dac> <sec 10..120> CONFIRM | tune <dac> <sec 40..120> CONFIRM | clear confirm | abort]
static BaseType_t prvThermCalCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                     const char *pcCommandString){
  const char *pcSub = NULL;
  const char *p1 = NULL;
  const char *p2 = NULL;
  const char *pCf = NULL;
  BaseType_t len = 0;
  long v1, v2;

  (void)pcWriteBuffer;
  (void)xWriteBufferLen;

  pcSub = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  if((pcSub == NULL) || (len == 0)){
    prvThermCalPrintStatus();
    term_printf("cal therm run confirm   : no-laser baseline (100%% vs min duty)\r\n");
    term_printf("cal therm laser <dac 0..%d> <sec 10..%d> CONFIRM : scan with laser ON (manual, needs operator)\r\n",
                CONFIG_THERM_CAL_LASER_DAC_MAX, CONFIG_THERM_CAL_LASER_MAX_SEC);
    term_printf("cal therm tune <dac 1..%d> <sec 40..%d> CONFIRM : auto-tune fan floor + NN-PID (two laser passes)\r\n",
                CONFIG_THERM_CAL_LASER_DAC_MAX, CONFIG_THERM_CAL_LASER_MAX_SEC);
    term_printf("cal therm clear confirm : drop calibration, back to preset\r\n");
    term_printf("cal therm abort         : laser off now (no confirm)\r\n");
    return pdFALSE;
  }

  if((len == 3) && (strncmp(pcSub, "run", 3) == 0)){
    pCf = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
    if((pCf == NULL) || (len != 7) || (strncmp(pCf, "CONFIRM", 7) != 0)){
      term_printf("cal therm run confirm\r\n");
      return pdFALSE;
    }
    prvThermCalBaseline();
    return pdFALSE;
  }

  if((len == 5) && (strncmp(pcSub, "abort", 5) == 0)){
    laserThermalLaserOff();
    laserThermalCalSetBusy(0U);
    laserThermalCalSetDuty(100U);
    term_printf("cal therm: aborted, laser off, fan 100%% until loop takes over\r\n");
    CliAbortClear();
    return pdFALSE;
  }

  if((len == 5) && (strncmp(pcSub, "clear", 5) == 0)){
    pCf = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
    if((pCf == NULL) || (len != 7) || (strncmp(pCf, "CONFIRM", 7) != 0)){
      term_printf("cal therm clear confirm\r\n");
      return pdFALSE;
    }
    if(treatmentHmiDebugWriteBlock() != 0U){
      term_printf("cal therm: refused, HMI busy (treatment/verify/USB)\r\n");
      return pdFALSE;
    }
    deviceConfig.thermCalMagic = 0U;
    deviceConfig.thermMinDuty = (uint8_t)CONFIG_THERM_MIN_DUTY;
    deviceConfig.thermCalTecPct = 0U;
    deviceConfig.thermCalLaserDac = 0U;
    deviceConfig.thermCalDiodeTempK10 = 0;
    deviceConfig.thermCalFlags = 0U;
    deviceConfig.thermPidMagic = 0U;
    deviceConfig.thermPidKMilli = CONFIG_TEMP_CTL_K_MILLI;
    deviceConfig.thermPidEta1Milli = CONFIG_TEMP_CTL_ETA1_MILLI;
    deviceConfig.thermPidEta2Milli = CONFIG_TEMP_CTL_ETA2_MILLI;
    deviceConfig.thermPidEta3Milli = CONFIG_TEMP_CTL_ETA3_MILLI;
    deviceConfig.thermPidDeadbandMilli = CONFIG_TEMP_CTL_DEADBAND_MILLI;
    laserThermalPidSet(CONFIG_TEMP_CTL_K_MILLI, CONFIG_TEMP_CTL_ETA1_MILLI,
                       CONFIG_TEMP_CTL_ETA2_MILLI, CONFIG_TEMP_CTL_ETA3_MILLI,
                       CONFIG_TEMP_CTL_DEADBAND_MILLI);
    saveDeviceConfig();
    term_printf("cal therm: cleared, preset min duty=%u%%, NN-PID back to board default K=%u\r\n",
                (unsigned)CONFIG_THERM_MIN_DUTY, (unsigned)CONFIG_TEMP_CTL_K_MILLI);
    return pdFALSE;
  }

  if((len == 5) && (strncmp(pcSub, "laser", 5) == 0)){
    p1  = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
    p2  = FreeRTOS_CLIGetParameter(pcCommandString, 3, &len);
    pCf = FreeRTOS_CLIGetParameter(pcCommandString, 4, &len);
    if((p1 == NULL) || (p2 == NULL) || (pCf == NULL) ||
       (len != 7) || (strncmp(pCf, "CONFIRM", 7) != 0)){
      term_printf("cal therm laser <dac 0..%d> <sec 10..%d> CONFIRM\r\n",
                  CONFIG_THERM_CAL_LASER_DAC_MAX, CONFIG_THERM_CAL_LASER_MAX_SEC);
      return pdFALSE;
    }
    v1 = strtol(p1, NULL, 10);
    v2 = strtol(p2, NULL, 10);
    if((v1 < 0L) || (v1 > (long)CONFIG_THERM_CAL_LASER_DAC_MAX)){
      term_printf("cal therm: dac 0..%d\r\n", CONFIG_THERM_CAL_LASER_DAC_MAX);
      return pdFALSE;
    }
    if((v2 < 10L) || (v2 > (long)CONFIG_THERM_CAL_LASER_MAX_SEC)){
      term_printf("cal therm: sec 10..%d\r\n", CONFIG_THERM_CAL_LASER_MAX_SEC);
      return pdFALSE;
    }
    // 开光前置检查: 不在治疗/核对/USB 流程、待在待机页、联锁完好、无温度故障、治疗出光未在跑
    if(prvThermCalPrecheck() == 0U){
      return pdFALSE;
    }
    term_printf("cal therm: LASER TEST dac=%ld sec=%ld -> keep hands clear, Ctrl-C aborts\r\n", v1, v2);
    prvThermCalLaser((uint16_t)v1, (uint32_t)(v2 * 1000L));
    return pdFALSE;
  }

  if((len == 4) && (strncmp(pcSub, "tune", 4) == 0)){
    p1  = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
    p2  = FreeRTOS_CLIGetParameter(pcCommandString, 3, &len);
    pCf = FreeRTOS_CLIGetParameter(pcCommandString, 4, &len);
    if((p1 == NULL) || (p2 == NULL) || (pCf == NULL) ||
       (len != 7) || (strncmp(pCf, "CONFIRM", 7) != 0)){
      term_printf("cal therm tune <dac 1..%d> <sec 40..%d> CONFIRM\r\n",
                  CONFIG_THERM_CAL_LASER_DAC_MAX, CONFIG_THERM_CAL_LASER_MAX_SEC);
      return pdFALSE;
    }
    v1 = strtol(p1, NULL, 10);
    v2 = strtol(p2, NULL, 10);
    if((v1 < 1L) || (v1 > (long)CONFIG_THERM_CAL_LASER_DAC_MAX)){
      term_printf("cal therm: dac 1..%d\r\n", CONFIG_THERM_CAL_LASER_DAC_MAX);
      return pdFALSE;
    }
    if((v2 < 40L) || (v2 > (long)CONFIG_THERM_CAL_LASER_MAX_SEC)){
      term_printf("cal therm: sec 40..%d (scan window, second laser pass needs ~80s)\r\n",
                  CONFIG_THERM_CAL_LASER_MAX_SEC);
      return pdFALSE;
    }
    if(prvThermCalPrecheck() == 0U){
      return pdFALSE;
    }
    term_printf("cal therm: TUNE dac=%ld sec=%ld -> laser twice, keep hands clear, Ctrl-C aborts\r\n",
                v1, v2);
    prvThermCalTune((uint16_t)v1, (uint32_t)(v2 * 1000L), NULL);
    return pdFALSE;
  }

  term_printf("cal therm: unknown subcommand (run|laser|tune|clear|abort)\r\n");
  return pdFALSE;
}
#else
static BaseType_t prvThermCalCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                     const char *pcCommandString){
  (void)pcWriteBuffer;
  (void)xWriteBufferLen;
  (void)pcCommandString;
  term_printf("cal therm: disabled (CONFIG_THERM_CTL_ENABLE=0)\r\n");
  return pdFALSE;
}
#endif

#if CONFIG_THERM_CTL_ENABLE
// ----------------------------------------------------------------------------
// cal: 一键出厂标定 = cal fan(风扇转速范围) + cal therm tune(热管理占空比 + NN-PID)
//   设计要点:
//     1) 两段都只"测量", 全部成功才写一次 EPROM: 中途失败/中断 -> EPROM 不变,
//        不会留下"风扇标好了、热管理还是旧值"的半标定状态;
//     2) 开光安全与 cal therm 一致: 只有 CONFIRM 才开光, 需待机页/联锁闭合/无温度故障/
//        治疗未出光, 受 CONFIG_THERM_CAL_LASER_MAX_SEC 硬上限约束, 到时或异常自动关光;
//     3) 跑完打印 BOARD_CAL_* 宏块, 原样粘进 config/<板>/BoardCalib.h 后重编,
//        这批设备的固件就带"出厂标定默认值": 空片首次上电按此播种 EPROM。
// ----------------------------------------------------------------------------
static void prvCalPrintStatus(void){//比 cal therm 多打一行风扇标定与"当前是否带出厂默认"
  uint8_t fanValid = (deviceConfig.fan0CalMagic == DEVICE_CFG_FAN_CAL_MAGIC) ? 1U : 0U;

  term_printf("cal: fan valid=%u start=%u%% run=%u%% rpm_start=%u rpm_max=%u\r\n",
              (unsigned)fanValid, (unsigned)deviceConfig.fan0StartDuty,
              (unsigned)deviceConfig.fan0MinRunDuty,
              (unsigned)deviceConfig.fan0RpmStart, (unsigned)deviceConfig.fan0RpmMax);
#if defined(BOARD_CAL_PRESENT) && (BOARD_CAL_PRESENT == 1)
  term_printf("cal: board default = factory calibrated (BoardCalib.h baked, %s)\r\n",
              BOARD_CAL_SRC);
#else
  term_printf("cal: board default = preset (BoardCalib.h not baked)\r\n");
#endif
}

void sPlcCalPrintMacroBlock(void){//把当前 EPROM 标定输出成可直接粘贴的 BoardCalib.h 宏块
  uint8_t fanValid = (deviceConfig.fan0CalMagic == DEVICE_CFG_FAN_CAL_MAGIC) ? 1U : 0U;
  uint8_t thermValid = (deviceConfig.thermCalMagic == DEVICE_CFG_THERM_CAL_MAGIC) ? 1U : 0U;
  uint8_t pidValid = (deviceConfig.thermPidMagic == DEVICE_CFG_THERM_PID_MAGIC) ? 1U : 0U;

  term_printf("cal: ---- BoardCalib.h BEGIN ----\r\n");
  term_printf("#define BOARD_CAL_PRESENT          1\r\n");
  term_printf("#define BOARD_CAL_SRC              \"%s %s\"\r\n", __DATE__, __TIME__);
  term_printf("#define BOARD_CAL_FAN_VALID        %u\r\n", (unsigned)fanValid);
  term_printf("#define BOARD_CAL_FAN_START        %u\r\n", (unsigned)deviceConfig.fan0StartDuty);
  term_printf("#define BOARD_CAL_FAN_RUN          %u\r\n", (unsigned)deviceConfig.fan0MinRunDuty);
  term_printf("#define BOARD_CAL_FAN_RPM_START    %u\r\n", (unsigned)deviceConfig.fan0RpmStart);
  term_printf("#define BOARD_CAL_FAN_RPM_MAX      %u\r\n", (unsigned)deviceConfig.fan0RpmMax);
  term_printf("#define BOARD_CAL_THERM_VALID      %u\r\n", (unsigned)thermValid);
  term_printf("#define BOARD_CAL_THERM_MIN_DUTY   %u\r\n", (unsigned)deviceConfig.thermMinDuty);
  term_printf("#define BOARD_CAL_THERM_TEC_PCT    %u\r\n", (unsigned)deviceConfig.thermCalTecPct);
  term_printf("#define BOARD_CAL_THERM_DAC        %u\r\n", (unsigned)deviceConfig.thermCalLaserDac);
  term_printf("#define BOARD_CAL_THERM_DIODE_K10  %d\r\n", (int)deviceConfig.thermCalDiodeTempK10);
  term_printf("#define BOARD_CAL_THERM_FLAGS      0x%04X\r\n", (unsigned)deviceConfig.thermCalFlags);
  term_printf("#define BOARD_CAL_PID_VALID        %u\r\n", (unsigned)pidValid);
  term_printf("#define BOARD_CAL_PID_K            %u\r\n", (unsigned)deviceConfig.thermPidKMilli);
  term_printf("#define BOARD_CAL_PID_ETA1         %u\r\n", (unsigned)deviceConfig.thermPidEta1Milli);
  term_printf("#define BOARD_CAL_PID_ETA2         %u\r\n", (unsigned)deviceConfig.thermPidEta2Milli);
  term_printf("#define BOARD_CAL_PID_ETA3         %u\r\n", (unsigned)deviceConfig.thermPidEta3Milli);
  term_printf("#define BOARD_CAL_PID_DEADBAND     %u\r\n", (unsigned)deviceConfig.thermPidDeadbandMilli);
  term_printf("cal: ---- BoardCalib.h END ----\r\n");
}

static void prvCalClearConfig(void){//撤销两块标定: 内存回板级预设并落盘
  deviceConfig.fan0CalMagic = 0U;
  deviceConfig.fan0StartDuty = 0U;
  deviceConfig.fan0MinRunDuty = 0U;
  deviceConfig.fan0RpmStart = 0U;
  deviceConfig.fan0RpmMax = 0U;
  deviceConfig.thermCalMagic = 0U;
  deviceConfig.thermMinDuty = (uint8_t)CONFIG_THERM_MIN_DUTY;
  deviceConfig.thermCalTecPct = 0U;
  deviceConfig.thermCalLaserDac = 0U;
  deviceConfig.thermCalDiodeTempK10 = 0;
  deviceConfig.thermCalFlags = 0U;
  deviceConfig.thermPidMagic = 0U;
  deviceConfig.thermPidKMilli = CONFIG_TEMP_CTL_K_MILLI;
  deviceConfig.thermPidEta1Milli = CONFIG_TEMP_CTL_ETA1_MILLI;
  deviceConfig.thermPidEta2Milli = CONFIG_TEMP_CTL_ETA2_MILLI;
  deviceConfig.thermPidEta3Milli = CONFIG_TEMP_CTL_ETA3_MILLI;
  deviceConfig.thermPidDeadbandMilli = CONFIG_TEMP_CTL_DEADBAND_MILLI;
  saveDeviceConfig();
  fanCalApply();
  laserThermalPidSet(CONFIG_TEMP_CTL_K_MILLI, CONFIG_TEMP_CTL_ETA1_MILLI,
                     CONFIG_TEMP_CTL_ETA2_MILLI, CONFIG_TEMP_CTL_ETA3_MILLI,
                     CONFIG_TEMP_CTL_DEADBAND_MILLI);
  term_printf("cal: cleared, preset fan rpm=%u/%u, preset min duty=%u%%, PID K=%u\r\n",
              (unsigned)CONFIG_FAN0_RPM_MIN, (unsigned)CONFIG_FAN0_RPM_MAX,
              (unsigned)CONFIG_THERM_MIN_DUTY, (unsigned)CONFIG_TEMP_CTL_K_MILLI);
}

static void prvCalRunOneShot(uint16_t dacCode, uint32_t scanMs){
  fanCalRes_t fan;
  thermCalRes_t th;

  // 覆盖态一开始就拒: 跑 3 分钟最后才说"不落盘"没有意义
  if((s_tecOutOverride != TEC_OUT_OVERRIDE_NONE) || (s_tempTargetOverride != TEMP_TARGET_OVERRIDE_NONE)){
    term_printf("cal: refused, 'tec out' or 'pid target' override active -> finish them first\r\n");
    return;
  }
  if(prvThermCalPrecheck() == 0U){
    term_printf("cal: refused, precheck failed\r\n");
    return;
  }

  term_printf("cal: 1/2 fan sweep (laser OFF, ~60s, Ctrl-C aborts)\r\n");
  if(sPlcFanCalMeasure(&fan) == 0U){
    term_printf("cal: EPROM unchanged (fan stage failed/aborted)\r\n");
    return;
  }
  if(CliAbortRequested() != 0U){
    CliAbortClear();
    term_printf("cal: aborted after fan stage, EPROM unchanged\r\n");
    return;
  }

  term_printf("cal: 2/2 thermal tune dac=%u sec=%lu (laser TWICE, ~3min, hands clear, Ctrl-C aborts)\r\n",
              (unsigned)dacCode, (unsigned long)(scanMs / 1000U));
  prvThermCalTune(dacCode, scanMs, &th);
  if(th.ok == 0U){
    term_printf("cal: EPROM unchanged (thermal stage failed/aborted)\r\n");
    return;
  }

  if((treatmentHmiDebugWriteBlock() != 0U) || (prvThermCalWritesAllowed() == 0U)){
    term_printf("cal: EPROM NOT written (HMI busy or override active)\r\n");
    return;
  }

  // 两段都成功: 一次性提交(单次 CRC 写入, 掉电也不会只落一半)
  sPlcFanCalCommit(&fan);
  deviceConfig.thermCalMagic = (uint16_t)DEVICE_CFG_THERM_CAL_MAGIC;
  deviceConfig.thermMinDuty = th.minDuty;
  deviceConfig.thermCalTecPct = th.tecPct;
  deviceConfig.thermCalLaserDac = th.dac;
  deviceConfig.thermCalDiodeTempK10 = th.diodeK10;
  deviceConfig.thermCalFlags = 0x0001U;
  if(th.pidDone != 0U){
    deviceConfig.thermPidMagic = (uint16_t)DEVICE_CFG_THERM_PID_MAGIC;
    deviceConfig.thermPidKMilli = (uint16_t)((th.k < 0) ? 0 : th.k);
    deviceConfig.thermPidEta1Milli = th.eta1;
    deviceConfig.thermPidEta2Milli = th.eta2;
    deviceConfig.thermPidEta3Milli = th.eta3;
    deviceConfig.thermPidDeadbandMilli = th.deadband;
    deviceConfig.thermCalFlags |= 0x0002U;
  }
  saveDeviceConfig();
  fanCalApply();
  laserThermalPidSet((uint16_t)((th.k < 0) ? 0 : th.k), th.eta1, th.eta2, th.eta3, th.deadband);

  term_printf("cal: saved fan(start=%u%% run=%u%% rpm %u/%u) therm(minDuty=%u%% dac=%u K=%d pid=%u flags=0x%04X)\r\n",
              (unsigned)fan.startDuty, (unsigned)fan.runDuty,
              (unsigned)fan.rpmStart, (unsigned)fan.rpmMax,
              (unsigned)deviceConfig.thermMinDuty, (unsigned)deviceConfig.thermCalLaserDac,
              (int)th.k, (unsigned)deviceConfig.thermPidMagic,
              (unsigned)deviceConfig.thermCalFlags);
  sPlcCalPrintMacroBlock();
  term_printf("cal: done, laser off, fan back to auto at %u%%\r\n", (unsigned)laserThermalMinDuty());
}

// cal [CONFIRM | <dac> <sec> CONFIRM | print | clear CONFIRM | abort]
static BaseType_t prvCalCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                const char *pcCommandString){
  const char *p1 = NULL;
  const char *p2 = NULL;
  const char *p3 = NULL;
  BaseType_t len = 0;
  long v1, v2;
  uint16_t dac;
  uint32_t scanMs;

  (void)pcWriteBuffer;
  (void)xWriteBufferLen;

  p1 = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  if((p1 == NULL) || (len == 0)){
    prvCalPrintStatus();
    sPlcCalPrintMacroBlock();
    term_printf("cal factory CONFIRM : one-key factory calibration (fan sweep + thermal tune, laser twice)\r\n");
    term_printf("cal factory <dac 1..%d> <sec 40..%d> CONFIRM : same, custom laser code/window\r\n",
                CONFIG_THERM_CAL_LASER_DAC_MAX, CONFIG_THERM_CAL_LASER_MAX_SEC);
    term_printf("cal factory print : re-print the BoardCalib.h block (RAM only, no EPROM write)\r\n");
    term_printf("cal factory clear CONFIRM / cal factory abort\r\n");
    return pdFALSE;
  }

  if((len == 5) && (strncmp(p1, "print", 5) == 0)){
    sPlcCalPrintMacroBlock();
    return pdFALSE;
  }
  if((len == 5) && (strncmp(p1, "abort", 5) == 0)){
    laserThermalLaserOff();
    laserThermalCalSetBusy(0U);
    laserThermalCalSetDuty(100U);
    sPlcFanCalBusySet(0U);
    CliAbortClear();
    term_printf("cal: aborted, laser off, fan 100%% until loop takes over\r\n");
    return pdFALSE;
  }
  if((len == 5) && (strncmp(p1, "clear", 5) == 0)){
    p2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
    if((p2 == NULL) || (len != 7) || (strncmp(p2, "CONFIRM", 7) != 0)){
      term_printf("cal factory clear CONFIRM\r\n");
      return pdFALSE;
    }
    if(treatmentHmiDebugWriteBlock() != 0U){
      term_printf("cal: refused, HMI busy (treatment/verify/USB)\r\n");
      return pdFALSE;
    }
    prvCalClearConfig();
    return pdFALSE;
  }

  dac = (uint16_t)CONFIG_CAL_DEFAULT_DAC;
  scanMs = (uint32_t)CONFIG_CAL_DEFAULT_SEC * 1000U;
  if((len == 7) && (strncmp(p1, "CONFIRM", 7) == 0)){
    // 裸 factory CONFIRM: 用板级默认开光码与扫描窗口
  }
  else{
    p2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
    p3 = FreeRTOS_CLIGetParameter(pcCommandString, 3, &len);
    if((p2 == NULL) || (p3 == NULL) || (len != 7) || (strncmp(p3, "CONFIRM", 7) != 0)){
      term_printf("cal factory CONFIRM  |  cal factory <dac 1..%d> <sec 40..%d> CONFIRM\r\n",
                  CONFIG_THERM_CAL_LASER_DAC_MAX, CONFIG_THERM_CAL_LASER_MAX_SEC);
      return pdFALSE;
    }
    v1 = strtol(p1, NULL, 10);
    v2 = strtol(p2, NULL, 10);
    if((v1 < 1L) || (v1 > (long)CONFIG_THERM_CAL_LASER_DAC_MAX)){
      term_printf("cal: dac 1..%d\r\n", CONFIG_THERM_CAL_LASER_DAC_MAX);
      return pdFALSE;
    }
    if((v2 < 40L) || (v2 > (long)CONFIG_THERM_CAL_LASER_MAX_SEC)){
      term_printf("cal: sec 40..%d\r\n", CONFIG_THERM_CAL_LASER_MAX_SEC);
      return pdFALSE;
    }
    dac = (uint16_t)v1;
    scanMs = (uint32_t)(v2 * 1000L);
  }

  term_printf("cal: LASER TEST dac=%u sec=%lu -> keep hands clear, Ctrl-C aborts\r\n",
              (unsigned)dac, (unsigned long)(scanMs / 1000U));
  prvCalRunOneShot(dac, scanMs);
  return pdFALSE;
}
#else
static BaseType_t prvCalCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                const char *pcCommandString){
  (void)pcWriteBuffer;
  (void)xWriteBufferLen;
  (void)pcCommandString;
  term_printf("cal: disabled (CONFIG_THERM_CTL_ENABLE=0)\r\n");
  return pdFALSE;
}
#endif

// pwr [ch 0..7] [power_0.1W]
// 只读: 打印功率标定表与代表点反查结果, 不写 EPROM、不动 DAC。
static BaseType_t prvPwrCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                const char *pcCommandString){
  const char *pCh;
  const char *pP;
  BaseType_t parLen = 0;
  long ch;
  long p10;

  (void)pcWriteBuffer;
  (void)xWriteBufferLen;

  pCh = FreeRTOS_CLIGetParameter(pcCommandString, 1, &parLen);
  if((pCh == NULL) || (parLen == 0)){
    pwrCalDump(0U);
    pwrCalDump(1U);
    pwrCalDump(2U);
    return pdFALSE;
  }
  ch = strtol(pCh, NULL, 10);
  if((ch < 0) || (ch > 7)){
    term_printf("pwr: ch must be 0..7\r\n");
    return pdFALSE;
  }
  pP = FreeRTOS_CLIGetParameter(pcCommandString, 2, &parLen);
  if((pP != NULL) && (parLen != 0)){
    p10 = strtol(pP, NULL, 10);
    if((p10 < 0) || (p10 > 2000)){
      term_printf("pwr: power must be 0..2000 (0.1W)\r\n");
      return pdFALSE;
    }
    term_printf("pwr: CH%ld %ld.%ldW -> code %u\r\n", ch, p10 / 10, p10 % 10,
                (unsigned)pwrCalLookup((uint8_t)ch, (int16_t)p10));
    return pdFALSE;
  }
  pwrCalDump((uint8_t)ch);
  return pdFALSE;
}

// ----------------------------------------------------------------------------
// cal pwr: 向导式人工功率标定(台架专用, 必须有人守在机旁)
//   校正表语义 = "DAC 码 -> 实测功率": 第 k 点固定取 5(k+1)% 满码, 值是该码下人工量到的
//   功率(0.1 W)。本命令只负责把 20 个固定码的实测值录进来并落盘; 功率限幅属上层
//   (HMI 设定范围 / 方案加载), 本命令与反查都不夹限幅(见 AI_RULES 第 24 章第 12 条)。
//   防呆: 逐点出光 -> 人填实测值 -> 先关光再校验 -> 必须严格递增 -> 20 点齐全才允许落盘;
//         落盘只走 'save CONFIRM', 中途 Ctrl-C/X/Z 立即关光并丢弃本次暂存(不碰 deviceConfig)。
// ----------------------------------------------------------------------------
#if CONFIG_THERM_CTL_ENABLE

#define PWR_CAL_POINTS               20U
#define PWR_CAL_PCT_STEP             5U

static uint8_t  s_pwrCalCh = 0U;                     //当前测的通道(0/1)
static uint16_t s_pwrCalStage[PWR_CAL_POINTS];       //本次实测暂存(0.1 W), 不碰 EPROM
static uint8_t  s_pwrCalDone = 0U;                   //已按顺序测完的点数
static uint8_t  s_pwrCalAct = 0U;                    //1=有未落盘数据

// 该通道在本固件变体里是否存在且有物理 DAC(0xFFFF 表示无)
static uint8_t prvPwrCalChOk(uint8_t ch){
  if(((CONFIG_LASER_CH_MASK >> ch) & 0x01U) == 0U){
    return 0U;//位图里没有该通道(单路配置的 CH1): 不给标定入口, 免得标出一张永远不会用的表
  }
  if(ch == 0U){
    return (uint8_t)((CONFIG_DAC_MAXBIT_CH0 == 0xFFFF) ? 0U : 1U);
  }
  if(ch == 1U){
    return (uint8_t)((CONFIG_DAC_MAXBIT_CH1 == 0xFFFF) ? 0U : 1U);
  }
  return 0U;
}

// 落盘目标表指针(只 ch0/ch1)
static uint16_t *prvPwrCalTab(uint8_t ch){
  if(ch == 1U){
    return deviceConfig.calibrationPwr1;
  }
  return deviceConfig.calibrationPwr0;
}

// 第 idx(0 起) 点的固定码: 与 HMI 校准页同一口径(满码 5%..100%, +0.5 四舍五入),
// 保证"手测基准码"与"厂商标定页给码"逐点一致, 两套表不会差 1 LSB。
static uint16_t prvPwrCalCode(uint8_t idx){
  float ratio = (float)(idx + 1U) / (float)PWR_CAL_POINTS;

  return (uint16_t)((float)CONFIG_PWR_CAL_DAC_MAX * ratio + 0.5F);
}

static void prvPwrCalDiscard(void){
  uint8_t i;

  for(i = 0U; i < PWR_CAL_POINTS; i++){
    s_pwrCalStage[i] = 0U;
  }
  s_pwrCalDone = 0U;
  s_pwrCalAct = 0U;
}

static void prvPwrCalBar(uint8_t done){
  char bar[PWR_CAL_POINTS + 1U];
  uint8_t i;

  for(i = 0U; i < PWR_CAL_POINTS; i++){
    bar[i] = (i < done) ? '#' : '-';
  }
  bar[PWR_CAL_POINTS] = '\0';
  term_printf("[%s] %u/%u\r\n", bar, (unsigned)done, (unsigned)PWR_CAL_POINTS);
}

// 空行=放弃; 只接受"最多 4 位整数 + 可选 1 位小数"(0.1 W 分辨率), 其余一律拒绝
static uint8_t prvPwrCalParse(const char *s, uint16_t *p10){
  uint32_t ip = 0U;
  uint32_t fp = 0U;
  uint8_t digits = 0U;
  uint8_t frac = 0U;
  uint8_t dot = 0U;

  if(s[0] == '\0'){
    return 0U;
  }
  while(*s != '\0'){
    if(*s == '.'){
      if(dot != 0U){
        return 0U;
      }
      dot = 1U;
    }
    else if((*s >= '0') && (*s <= '9')){
      if(dot == 0U){
        if(digits >= 4U){
          return 0U;
        }
        ip = ip * 10U + (uint32_t)(*s - '0');
        digits++;
      }
      else{
        if(frac >= 1U){
          return 0U;
        }
        fp = (uint32_t)(*s - '0');
        frac++;
      }
    }
    else{
      return 0U;
    }
    s++;
  }
  if(digits == 0U){
    return 0U;
  }
  *p10 = (uint16_t)(ip * 10U + fp);
  return 1U;
}

// 稳定期/输入期的共用轮询: 0=继续 1=操作者中断 2=固件已关光(故障/超时/管芯过温)
static uint8_t prvPwrCalPoll(void){
  int key;

  while((key = CliKeyPoll()) >= 0){
    if((key == 0x03) || (key == 0x18) || (key == 0x1A)){
      return 1U;
    }
  }
  if(laserThermalLaserIsOn() == 0U){
    return 2U;
  }
  return 0U;
}

// 出光兜底时限的预告(只提示一次): 到点固件会自动关光, 已测点保留, 可再次 guide 续测
static void prvPwrCalWarnBudget(uint8_t *warned){
  uint32_t left;

  if(*warned != 0U){
    return;
  }
  left = laserThermalLaserRemainMs();
  if(left <= 60000U){
    *warned = 1U;
    term_color_set(TERM_COLOR_YELLOW);
    term_printf("cal pwr: laser budget %lu s left, Ctrl-C to stop and resume later\r\n",
                (unsigned long)(left / 1000U));
    term_reset();
  }
}

// 出光窗口内读实测功率. 校准要等温度和功率真稳, 因此**不设输入超时**:
//   1=有效值 0=中断/固件已关光 2=格式非法(同一个码上重填)
static uint8_t prvPwrCalReadPower(uint16_t *p10, uint8_t *warned){
  char buf[8];
  uint8_t n = 0U;
  int key;
  uint8_t r;

  term_color_set(TERM_COLOR_YELLOW);
  term_printf("measured power W (Enter alone = stop)> ");
  term_reset();
  for(;;){
    key = CliKeyPoll();
    if(key < 0){
      vTaskDelay(pdMS_TO_TICKS(100));
      r = prvPwrCalPoll();
      if(r != 0U){
        term_printf("\r\ncal pwr: %s, laser off\r\n",
                    (r == 1U) ? "aborted by key" : "laser already off (fault/time/diode limit)");
        return 0U;
      }
      prvPwrCalWarnBudget(warned);
      continue;
    }
    if((key == 0x03) || (key == 0x18) || (key == 0x1A)){
      term_printf("\r\n");
      return 0U;
    }
    if((key == '\r') || (key == '\n')){
      buf[n] = '\0';
      if(n == 0U){
        term_printf("\r\n");
        return 0U;
      }
      if(prvPwrCalParse(buf, p10) == 0U){
        term_printf("\r\ncal pwr: rejected '%s' (digits + max 1 decimal, e.g. 1.6)\r\n", buf);
        return 2U;
      }
      term_printf("\r\n");
      return 1U;
    }
    if((key == 0x08) || (key == 0x7F)){
      if(n > 0U){
        n--;
        term_printf("\b \b");
      }
      continue;
    }
    if(((key >= '0') && (key <= '9')) || (key == '.')){
      if(n < (uint8_t)(sizeof(buf) - 1U)){
        buf[n] = (char)key;
        n++;
        term_putc((char)key);
      }
      continue;
    }
  }
}

static void prvPwrCalOnRefused(uint8_t rc){
  term_printf("cal pwr: laser refused (code %u: 1=busy 2=time 3=dac 4=treating 5=estop/fault)\r\n",
              (unsigned)rc);
}

// 打开激光器前必须出现的红字安全提醒
static void prvPwrCalLaserWarn(void){
  term_color_set(TERM_COLOR_RED);
  term_printf("!! LASER EMISSION - KEEP HANDS AND EYES CLEAR OF THE OPTICAL PATH !!\r\n");
  term_printf("!! Code rises point by point; E-STOP then interlock/temp/diode protection stays active !!\r\n");
  term_reset();
}

// 升码后等出光稳定: 1=ok 0=中断/固件已关光
static uint8_t prvPwrCalSettle(uint8_t *warned){
  uint32_t held = 0U;
  uint8_t r;

  while(held < (uint32_t)CONFIG_PWR_CAL_HOLD_MS){
    vTaskDelay(pdMS_TO_TICKS(100));
    held += 100U;
    r = prvPwrCalPoll();
    if(r != 0U){
      term_printf("cal pwr: %s, laser off\r\n",
                  (r == 1U) ? "aborted by key" : "laser already off (fault/time/diode limit)");
      return 0U;
    }
    prvPwrCalWarnBudget(warned);
  }
  return 1U;
}

// 校验并记入暂存: 1=记下 0=不合格(调用者负责关光)
static uint8_t prvPwrCalStore(uint8_t idx, uint16_t p10){
  uint16_t prev;
  char cur[16];
  char bf[16];

  if((p10 < (uint16_t)CONFIG_PWR_CAL_PMIN_10) || (p10 > (uint16_t)CONFIG_PWR_CAL_PMAX_10)){
    term_printf("cal pwr: power %u.%u W out of %u.%u..%u.%u W, point %u not recorded\r\n",
                (unsigned)(p10 / 10U), (unsigned)(p10 % 10U),
                (unsigned)(CONFIG_PWR_CAL_PMIN_10 / 10), (unsigned)(CONFIG_PWR_CAL_PMIN_10 % 10),
                (unsigned)(CONFIG_PWR_CAL_PMAX_10 / 10), (unsigned)(CONFIG_PWR_CAL_PMAX_10 % 10),
                (unsigned)(idx + 1U));
    return 0U;
  }
  if(idx > 0U){
    prev = s_pwrCalStage[idx - 1U];
    if(p10 <= prev){
      prv_fmtTenths((int16_t)prev, bf, sizeof(bf));
      prv_fmtTenths((int16_t)p10, cur, sizeof(cur));
      term_printf("cal pwr: %s W at point %u must be > point %u (%s W), not recorded\r\n",
                  cur, (unsigned)(idx + 1U), (unsigned)idx, bf);
      return 0U;
    }
  }
  s_pwrCalStage[idx] = p10;
  s_pwrCalDone = (uint8_t)(idx + 1U);
  s_pwrCalAct = 1U;

  prv_fmtTenths((int16_t)p10, cur, sizeof(cur));
  term_color_set(TERM_COLOR_GREEN);
  term_printf("cal pwr: point %u/%u -> %s W recorded\r\n", (unsigned)(idx + 1U),
              (unsigned)PWR_CAL_POINTS, cur);
  term_reset();
  return 1U;
}

// 单点模式: 只开这一点的光 -> 稳定 -> 读值 -> 关光 -> 校验记录
static uint8_t prvPwrCalPoint(uint8_t idx){
  uint16_t code;
  uint16_t p10 = 0U;
  uint8_t rc;
  uint8_t tries;
  uint8_t r = 0U;
  uint8_t warned = 0U;

  code = prvPwrCalCode(idx);
  if(prvThermCalPrecheck() == 0U){
    return 0U;
  }
  prvPwrCalLaserWarn();
  laserThermalCalSetBusy(1U);
  laserThermalCalSetDuty((uint16_t)CONFIG_PWR_CAL_FAN_DUTY);
  rc = laserBenchLaserOn(s_pwrCalCh, code, (uint16_t)CONFIG_PWR_CAL_DAC_MAX,
                         (uint32_t)CONFIG_PWR_CAL_HOLD_MS);
  if(rc != 0U){
    prvPwrCalOnRefused(rc);
    laserThermalCalSetBusy(0U);
    laserThermalCalSetDuty(laserThermalMinDuty());
    return 0U;
  }
  term_printf("\r\ncal pwr: point %u/%u  CH%u  %u%%  code %u  (single point, laser ON)\r\n",
              (unsigned)(idx + 1U), (unsigned)PWR_CAL_POINTS, (unsigned)s_pwrCalCh,
              (unsigned)((idx + 1U) * PWR_CAL_PCT_STEP), (unsigned)code);
  if(prvPwrCalSettle(&warned) != 0U){
    for(tries = 0U; tries < (uint8_t)CONFIG_PWR_CAL_RETRY; tries++){
      r = prvPwrCalReadPower(&p10, &warned);
      if(r == 1U){
        break;
      }
      if(r == 0U){
        break;
      }
    }
  }
  laserThermalLaserOff();
  laserThermalCalSetBusy(0U);
  laserThermalCalSetDuty(laserThermalMinDuty());
  CliAbortClear();
  if(r != 1U){
    term_printf("cal pwr: point %u not recorded, laser off\r\n", (unsigned)(idx + 1U));
    return 0U;
  }
  if(prvPwrCalStore(idx, p10) == 0U){
    return 0U;
  }
  if((idx + 1U) < PWR_CAL_POINTS){
    term_printf("cal pwr: next %u%% code %u : 'cal pwr point %u CONFIRM' or 'cal pwr guide CONFIRM'\r\n",
                (unsigned)((idx + 2U) * PWR_CAL_PCT_STEP),
                (unsigned)prvPwrCalCode((uint8_t)(idx + 1U)), (unsigned)(idx + 2U));
  }
  else{
    term_printf("cal pwr: all 20 points staged, 'cal pwr save CONFIRM' writes EPROM\r\n");
  }
  return 1U;
}

// 整轮模式: 一次开光, 从小到大逐点升码, 跑完 20 点才关光(校准期间功率一直有输出)
static uint8_t prvPwrCalGuide(void){
  uint16_t code;
  uint16_t lastCode;
  uint16_t p10;
  uint8_t i;
  uint8_t rc;
  uint8_t tries;
  uint8_t r;
  uint8_t warned = 0U;

  i = s_pwrCalDone;
  if(i >= PWR_CAL_POINTS){
    term_printf("cal pwr: all points already staged, 'cal pwr save CONFIRM' or 'clear'\r\n");
    return i;
  }
  if(prvThermCalPrecheck() == 0U){
    return i;
  }
  code = prvPwrCalCode(i);
  prvPwrCalLaserWarn();
  laserThermalCalSetBusy(1U);
  laserThermalCalSetDuty((uint16_t)CONFIG_PWR_CAL_FAN_DUTY);
  rc = laserBenchLaserOn(s_pwrCalCh, code, (uint16_t)CONFIG_PWR_CAL_DAC_MAX,
                         (uint32_t)CONFIG_PWR_CAL_LASER_MAX_SEC * 1000U);
  if(rc != 0U){
    prvPwrCalOnRefused(rc);
    laserThermalCalSetBusy(0U);
    laserThermalCalSetDuty(laserThermalMinDuty());
    return i;
  }
  lastCode = code;
  term_printf("cal pwr: guide CH%u from point %u/%u, laser stays ON until point %u\r\n",
              (unsigned)s_pwrCalCh, (unsigned)(i + 1U), (unsigned)PWR_CAL_POINTS,
              (unsigned)PWR_CAL_POINTS);

  while(i < PWR_CAL_POINTS){
    code = prvPwrCalCode(i);
    p10 = 0U;
    r = 0U;
    if(code != lastCode){
      rc = laserBenchLaserSetDac(code);
      if(rc != 0U){
        term_printf("cal pwr: raise to code %u refused (%u)\r\n", (unsigned)code, (unsigned)rc);
        break;
      }
      lastCode = code;
    }
    term_printf("\r\n");
    prvPwrCalBar(i);
    term_color_set(TERM_COLOR_GREEN);
    term_printf("cal pwr");
    term_reset();
    term_printf(": point %u/%u  ", (unsigned)(i + 1U), (unsigned)PWR_CAL_POINTS);
    term_color_set(TERM_COLOR_YELLOW);
    term_printf("%u%%  code %u", (unsigned)((i + 1U) * PWR_CAL_PCT_STEP), (unsigned)code);
    term_reset();
    term_printf("  settling %u ms\r\n", (unsigned)CONFIG_PWR_CAL_HOLD_MS);
    if(prvPwrCalSettle(&warned) == 0U){
      break;
    }
    for(tries = 0U; tries < (uint8_t)CONFIG_PWR_CAL_RETRY; tries++){
      r = prvPwrCalReadPower(&p10, &warned);
      if(r != 2U){
        break;
      }
      term_printf("cal pwr: retype point %u (same code, laser still ON)\r\n", (unsigned)(i + 1U));
    }
    if(r != 1U){
      break;
    }
    if(prvPwrCalStore(i, p10) == 0U){
      break;
    }
    i++;
  }

  laserThermalLaserOff();
  laserThermalCalSetBusy(0U);
  laserThermalCalSetDuty(laserThermalMinDuty());
  CliAbortClear();
  term_printf("\r\n");
  if(i >= PWR_CAL_POINTS){
    term_color_set(TERM_COLOR_GREEN);
    term_printf("cal pwr: all 20 points done, laser off, 'cal pwr save CONFIRM' writes EPROM\r\n");
    term_reset();
  }
  else{
    term_printf("cal pwr: stopped at point %u (staged %u/%u), laser off, data kept in RAM\r\n",
                (unsigned)(i + 1U), (unsigned)s_pwrCalDone, (unsigned)PWR_CAL_POINTS);
  }
  return i;
}

// 0=通过 1=点数不全 2=首点<=0 3=非严格递增; badIdx 为 1 起点的违规点号
static uint8_t prvPwrCalValidate(uint8_t *badIdx){
  uint8_t i;

  if(s_pwrCalDone < PWR_CAL_POINTS){
    *badIdx = (uint8_t)(s_pwrCalDone + 1U);
    return 1U;
  }
  if(s_pwrCalStage[0] == 0U){
    *badIdx = 1U;
    return 2U;
  }
  for(i = 1U; i < PWR_CAL_POINTS; i++){
    if(s_pwrCalStage[i] <= s_pwrCalStage[i - 1U]){
      *badIdx = (uint8_t)(i + 1U);
      return 3U;
    }
  }
  return 0U;
}

static void prvPwrCalShow(void){
  uint8_t i;
  uint16_t *tab;
  char st[16];
  char cv[16];
  char dl[16];

  tab = prvPwrCalTab(s_pwrCalCh);
  term_printf("cal pwr: CH%u staged %u/%u (code step %u%% of %u)\r\n",
              (unsigned)s_pwrCalCh, (unsigned)s_pwrCalDone, (unsigned)PWR_CAL_POINTS,
              (unsigned)PWR_CAL_PCT_STEP, (unsigned)CONFIG_PWR_CAL_DAC_MAX);
  term_printf(" #  pct  code  staged  current  delta\r\n");
  for(i = 0U; i < PWR_CAL_POINTS; i++){
    if(i < s_pwrCalDone){
      prv_fmtTenths((int16_t)s_pwrCalStage[i], st, sizeof(st));
    }
    else{
      strcpy(st, "---");
    }
    prv_fmtTenths((int16_t)tab[i], cv, sizeof(cv));
    if((i < s_pwrCalDone) && (s_pwrCalStage[i] != tab[i])){
      int32_t d = (int32_t)s_pwrCalStage[i] - (int32_t)tab[i];
      if(d >= 0){
        strcpy(dl, "+");
        prv_fmtTenths((int16_t)d, dl + 1, sizeof(dl) - 1U);
      }
      else{
        prv_fmtTenths((int16_t)d, dl, sizeof(dl));
      }
    }
    else{
      strcpy(dl, "0");
    }
    term_printf(" %2u  %3u%%  %4u  %6s  %6s  %6s\r\n", (unsigned)(i + 1U),
                (unsigned)((i + 1U) * PWR_CAL_PCT_STEP), (unsigned)prvPwrCalCode(i),
                st, cv, dl);
  }
  if(s_pwrCalAct != 0U){
    uint8_t bad = 0U;
    uint8_t v = prvPwrCalValidate(&bad);
    if(v == 0U){
      term_color_set(TERM_COLOR_GREEN);
      term_printf("cal pwr: table check OK (20 points, first > 0, strictly increasing)\r\n");
      term_reset();
    }
    else{
      term_color_set(TERM_COLOR_RED);
      if(v == 1U){
        term_printf("cal pwr: incomplete, point %u and later not measured\r\n", (unsigned)bad);
      }
      else if(v == 2U){
        term_printf("cal pwr: point 1 is 0, table invalid\r\n");
      }
      else{
        term_printf("cal pwr: point %u not greater than point %u, table invalid\r\n",
                    (unsigned)bad, (unsigned)(bad - 1U));
      }
      term_reset();
    }
  }
  else{
    term_printf("cal pwr: no staged data (start with 'guide CONFIRM' or 'point 1 CONFIRM')\r\n");
  }
}

static void prvPwrCalHelp(void){
  term_color_set(TERM_COLOR_GREEN);
  term_printf("cal pwr");
  term_reset();
  term_printf(": guided manual power calibration (bench only, human at the machine)\r\n");
  term_printf("  Table meaning: point k = measured power at the fixed code 5(k+1)%% of full scale.\r\n");
  term_printf("  This records what you measure; power limits stay in the upper layer.\r\n");
  term_printf("  ");
  term_color_set(TERM_COLOR_YELLOW);
  term_printf("cal pwr ch <0|1>");
  term_reset();
  term_printf("      select channel (clears staging)\r\n");
  term_printf("  ");
  term_color_set(TERM_COLOR_YELLOW);
  term_printf("cal pwr point <1..20> CONFIRM");
  term_reset();
  term_printf("  measure one point (laser on for that code only)\r\n");
  term_printf("  ");
  term_color_set(TERM_COLOR_YELLOW);
  term_printf("cal pwr guide CONFIRM");
  term_reset();
  term_printf("       one laser-on run: code rises to 100%%, off at the end\r\n");
  term_printf("  ");
  term_color_set(TERM_COLOR_YELLOW);
  term_printf("cal pwr show");
  term_reset();
  term_printf("             staged vs current table + validity check\r\n");
  term_printf("  ");
  term_color_set(TERM_COLOR_YELLOW);
  term_printf("cal pwr save CONFIRM");
  term_reset();
  term_printf("      write to EPROM (needs 20 points, strictly increasing)\r\n");
  term_printf("  ");
  term_color_set(TERM_COLOR_YELLOW);
  term_printf("cal pwr abort / clear");
  term_reset();
  term_printf("     laser off + drop staging (EPROM untouched)\r\n");
  term_printf("  guide: ONE laser-on run, code rises point by point from 5%% to 100%%, off at the end.\r\n");
  term_printf("  point: laser on for that single code only, off right after the value is typed.\r\n");
  term_printf("  Per point: laser ON, settle %u ms, then type measured W (no time limit; the laser\r\n",
              (unsigned)CONFIG_PWR_CAL_HOLD_MS);
  term_printf("  stays on until you finish, Enter alone = stop, Ctrl-C/X/Z = stop). E-STOP kills it.\r\n");
  term_printf("  Safety floor: E-STOP/interlock/temp/diode checked every 250 ms, auto-off at %u s total\r\n",
              (unsigned)CONFIG_PWR_CAL_LASER_MAX_SEC);
  term_printf("  (60 s warning first); staged points survive.\r\n");
  term_printf("  dac <= %u, %u retype attempts per point, values must strictly increase.\r\n",
              (unsigned)CONFIG_PWR_CAL_DAC_MAX, (unsigned)CONFIG_PWR_CAL_RETRY);
  if(s_pwrCalAct != 0U){
    term_printf("cal pwr: staging in progress: CH%u %u/%u points, not saved yet\r\n",
                (unsigned)s_pwrCalCh, (unsigned)s_pwrCalDone, (unsigned)PWR_CAL_POINTS);
  }
}

static BaseType_t prvPwrCalCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString){
  const char *p1;
  const char *p2;
  const char *p3;
  BaseType_t len = 0;
  long v;
  uint8_t i;
  uint8_t bad = 0U;
  uint8_t val;
  uint16_t *tab;

  (void)pcWriteBuffer;
  (void)xWriteBufferLen;

  p1 = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  if((p1 == NULL) || (len == 0)){
    prvPwrCalHelp();
    return pdFALSE;
  }

  if((len == 2) && (strncmp(p1, "ch", 2) == 0)){
    p2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
    if((p2 == NULL) || (len == 0)){
      term_printf("cal pwr ch <0|1>\r\n");
      return pdFALSE;
    }
    v = strtol(p2, NULL, 10);
    if((v < 0L) || (v > 1L) || (prvPwrCalChOk((uint8_t)v) == 0U)){
      term_printf("cal pwr: ch must be 0 or 1 and have a real DAC\r\n");
      return pdFALSE;
    }
    if((uint8_t)v != s_pwrCalCh){
      prvPwrCalDiscard();
      s_pwrCalCh = (uint8_t)v;
    }
    term_printf("cal pwr: CH%ld selected, staging cleared, table now %s\r\n", v,
                (pwrCalTableValid((uint8_t)v) != 0U) ? "VALID" : "INVALID");
    return pdFALSE;
  }

  if((len == 4) && (strncmp(p1, "show", 4) == 0)){
    prvPwrCalShow();
    return pdFALSE;
  }
  if((len == 5) && (strncmp(p1, "clear", 5) == 0)){
    prvPwrCalDiscard();
    term_printf("cal pwr: staging cleared, EPROM unchanged\r\n");
    return pdFALSE;
  }
  if((len == 5) && (strncmp(p1, "abort", 5) == 0)){
    laserThermalLaserOff();
    laserThermalCalSetBusy(0U);
    laserThermalCalSetDuty(laserThermalMinDuty());
    prvPwrCalDiscard();
    CliAbortClear();
    term_printf("cal pwr: aborted, laser off, staging dropped, EPROM unchanged\r\n");
    return pdFALSE;
  }

  if((len == 4) && (strncmp(p1, "save", 4) == 0)){
    p2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
    if((p2 == NULL) || (len != 7) || (strncmp(p2, "CONFIRM", 7) != 0)){
      term_printf("cal pwr save CONFIRM\r\n");
      return pdFALSE;
    }
    val = prvPwrCalValidate(&bad);
    if(val != 0U){
      if(val == 1U){
        term_printf("cal pwr: refused, only %u/%u points staged (point %u missing)\r\n",
                    (unsigned)s_pwrCalDone, (unsigned)PWR_CAL_POINTS, (unsigned)bad);
      }
      else if(val == 2U){
        term_printf("cal pwr: refused, point 1 is 0 (table would be INVALID)\r\n");
      }
      else{
        term_printf("cal pwr: refused, point %u <= point %u (must be strictly increasing)\r\n",
                    (unsigned)bad, (unsigned)(bad - 1U));
      }
      return pdFALSE;
    }
    if(treatmentHmiDebugWriteBlock() != 0U){
      term_printf("cal pwr: refused, HMI busy (treatment/verify/USB)\r\n");
      return pdFALSE;
    }
    tab = prvPwrCalTab(s_pwrCalCh);
    for(i = 0U; i < PWR_CAL_POINTS; i++){
      tab[i] = s_pwrCalStage[i];
    }
    saveDeviceConfig();
    term_color_set(TERM_COLOR_GREEN);
    term_printf("cal pwr: saved CH%u to EPROM, table %s\r\n", (unsigned)s_pwrCalCh,
                (pwrCalTableValid(s_pwrCalCh) != 0U) ? "VALID" : "INVALID");
    term_reset();
    prvPwrCalDiscard();
    pwrCalDump(s_pwrCalCh);
    return pdFALSE;
  }

  if((len == 5) && (strncmp(p1, "guide", 5) == 0)){
    p2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
    if((p2 == NULL) || (len != 7) || (strncmp(p2, "CONFIRM", 7) != 0)){
      term_printf("cal pwr guide CONFIRM\r\n");
      return pdFALSE;
    }
    if(prvPwrCalChOk(s_pwrCalCh) == 0U){
      term_printf("cal pwr: CH%u has no DAC\r\n", (unsigned)s_pwrCalCh);
      return pdFALSE;
    }
    if(s_pwrCalDone >= PWR_CAL_POINTS){
      term_printf("cal pwr: all points already staged, use 'cal pwr save CONFIRM' or 'clear'\r\n");
      return pdFALSE;
    }
    term_color_set(TERM_COLOR_GREEN);
    term_printf("cal pwr: guide CH%u from point %u/%u", (unsigned)s_pwrCalCh,
                (unsigned)(s_pwrCalDone + 1U), (unsigned)PWR_CAL_POINTS);
    term_reset();
    term_printf(", keep hands clear, Ctrl-C stops the run\r\n");
    (void)prvPwrCalGuide();
    CliAbortClear();
    term_printf("\r\n");
    prvPwrCalShow();
    if(s_pwrCalDone >= PWR_CAL_POINTS){
      term_printf("cal pwr: guide done, 'cal pwr save CONFIRM' to write EPROM\r\n");
    }
    return pdFALSE;
  }

  if((len == 5) && (strncmp(p1, "point", 5) == 0)){
    p2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len);
    p3 = FreeRTOS_CLIGetParameter(pcCommandString, 3, &len);
    if((p2 == NULL) || (p3 == NULL) || (len != 7) || (strncmp(p3, "CONFIRM", 7) != 0)){
      term_printf("cal pwr point <1..%u> CONFIRM\r\n", (unsigned)PWR_CAL_POINTS);
      return pdFALSE;
    }
    v = strtol(p2, NULL, 10);
    if((v < 1L) || (v > (long)PWR_CAL_POINTS)){
      term_printf("cal pwr: point 1..%u\r\n", (unsigned)PWR_CAL_POINTS);
      return pdFALSE;
    }
    // 只允许"下一点"或"重测最后一点", 防止跳点把表打乱
    if((v != (long)(s_pwrCalDone + 1U)) && (v != (long)s_pwrCalDone) &&
       !((v == 1L) && (s_pwrCalDone == 0U))){
      term_printf("cal pwr: point %ld not allowed now (staged %u), use 'guide' or 'clear'\r\n",
                  v, (unsigned)s_pwrCalDone);
      return pdFALSE;
    }
    (void)prvPwrCalPoint((uint8_t)(v - 1L));
    CliAbortClear();
    return pdFALSE;
  }

  term_printf("cal pwr: unknown subcommand '%.8s'\r\n", p1);
  prvPwrCalHelp();
  return pdFALSE;
}

#else
static BaseType_t prvPwrCalCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString){
  (void)pcWriteBuffer;
  (void)xWriteBufferLen;
  (void)pcCommandString;
  term_printf("cal pwr: disabled (CONFIG_THERM_CTL_ENABLE=0)\r\n");
  return pdFALSE;
}
#endif

#if CONFIG_THERM_CTL_ENABLE
// ----------------------------------------------------------------------------
// cal 家族: cal fan|therm|pwr|factory -> 转发给各原命令函数。
// 转发方式: 把 "cal <sub> <rest>" 重排成 "<name> <rest>", 因为原命令函数都按
// FreeRTOS_CLIGetParameter 的 token 序号解析, 命令名只是被跳过的第一个词。
// 旧命令名(fan_cal/therm_cal/pwr_cal)与旧 cal 直通语义(CONFIRM/print/clear/abort)已移除, 只认二级子命令。
// ----------------------------------------------------------------------------
#define CAL_FWD_MAX                  96U
static char s_calFwdBuf[CAL_FWD_MAX];

static const char *prvCalFwdRebuild(const char *pcCommandString, const char *name){
  const char *p2;
  size_t nlen;
  BaseType_t len2 = 0;

  nlen = strlen(name);
  if((nlen + 3U) >= (size_t)CAL_FWD_MAX){
    return NULL;
  }
  memcpy(s_calFwdBuf, name, nlen);
  s_calFwdBuf[nlen] = '\0';
  p2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len2);
  if((p2 != NULL) && (len2 > 0)){
    if((nlen + 1U + strlen(p2)) >= (size_t)CAL_FWD_MAX){
      return NULL;
    }
    s_calFwdBuf[nlen] = ' ';
    strcpy(&s_calFwdBuf[nlen + 1U], p2);
  }
  return s_calFwdBuf;
}

static void prvCalFamilyHelp(void){
  term_printf("cal: calibration family (bench only, one human at the machine)\r\n");
  term_printf("  cal fan [run confirm|clear confirm]   FAN0 start-duty / RPM sweep -> EPROM dev cfg\r\n");
  term_printf("  cal therm [run confirm|laser <dac> <sec> CONFIRM|tune <dac> <sec> CONFIRM|clear confirm|abort]\r\n");
  term_printf("  cal pwr [ch <0|1>|point <1..20> CONFIRM|guide CONFIRM|show|save CONFIRM|abort|clear]\r\n");
  term_printf("            MANUAL power calibration: turns the LASER ON (CONFIRM required)\r\n");
  term_printf("  cal factory [CONFIRM|<dac> <sec> CONFIRM|print|clear CONFIRM|abort]\r\n");
  term_printf("            one-key factory calibration (fan sweep + thermal tune, one EPROM write)\r\n");
  term_printf("  Old command names were removed; use these sub-commands only.\r\n");
}

static BaseType_t prvCalFamilyCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                      const char *pcCommandString){
  const char *p1;
  const char *fwd;
  BaseType_t len = 0;

  // CLI 输出缓冲是持久的: 上一条命令(未知命令提示/宏观块)可能留下内容,
  // 本命令走 term_printf 直出, 必须先清空, 否则会把旧缓冲重复打印一遍.
  if(xWriteBufferLen > 0U){
    pcWriteBuffer[0] = '\0';
  }
  p1 = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len);
  if((p1 == NULL) || (len == 0)){
    prvCalFamilyHelp();
    return pdFALSE;
  }
  if((len == 3) && (strncmp(p1, "fan", 3) == 0)){
    fwd = prvCalFwdRebuild(pcCommandString, "fan_cal");
    if(fwd == NULL){
      term_printf("cal: command line too long\r\n");
      return pdFALSE;
    }
    return sPlcCliFanCalForward(pcWriteBuffer, xWriteBufferLen, fwd);
  }
  if((len == 5) && (strncmp(p1, "therm", 5) == 0)){
    fwd = prvCalFwdRebuild(pcCommandString, "therm_cal");
    if(fwd == NULL){
      term_printf("cal: command line too long\r\n");
      return pdFALSE;
    }
    return prvThermCalCommand(pcWriteBuffer, xWriteBufferLen, fwd);
  }
  if((len == 3) && (strncmp(p1, "pwr", 3) == 0)){
    fwd = prvCalFwdRebuild(pcCommandString, "pwr_cal");
    if(fwd == NULL){
      term_printf("cal: command line too long\r\n");
      return pdFALSE;
    }
    return prvPwrCalCommand(pcWriteBuffer, xWriteBufferLen, fwd);
  }
  if((len == 7) && (strncmp(p1, "factory", 7) == 0)){
    fwd = prvCalFwdRebuild(pcCommandString, "cal");
    if(fwd == NULL){
      term_printf("cal: command line too long\r\n");
      return pdFALSE;
    }
    return prvCalCommand(pcWriteBuffer, xWriteBufferLen, fwd);
  }
  // 旧写法(cal CONFIRM / cal print / cal abort ...)已移除: 一律要求显式二级子命令
  term_printf("cal: unknown sub-command, one of fan|therm|pwr|factory\r\n");
  return pdFALSE;
}
#else
static BaseType_t prvCalFamilyCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                      const char *pcCommandString){
  (void)pcWriteBuffer;
  (void)xWriteBufferLen;
  (void)pcCommandString;
  term_printf("cal: disabled (CONFIG_THERM_CTL_ENABLE=0)\r\n");
  return pdFALSE;
}
#endif

// 命令表: 由 CliPortRegisterBoardCommands 统一注册
static const CLI_Command_Definition_t s_cliMonCommands[] = {
  {
    "mon",
    "\r\nmon [period_ms]:\r\n Live monitor (btop-like): sPLC scan period + CPU usage, RTOS tasks/heap,\r\n"
    " thermal loop, laser/TEC drive currents (LD0/LD1/TEC in A, LPD/FPD raw codes),\r\n"
    " fan and temperature channels, foot switch source (wired/wireless + E63).\r\n"
    " period_ms 100..5000 (default 500).\r\n"
    " Exit with q or Ctrl-C/Ctrl-X/Ctrl-Z\r\n",
    prvMonCommand,
    -1
  },
  {
    "pwr",
    "\r\npwr [ch 0..7] [power_0.1W]:\r\n"
    " Read-only power calibration dump: VALID/INVALID, 20 table points (5..100% DAC)\r\n"
    " and the reverse lookup (power -> DAC code) at sample points. No EPROM write, no DAC.\r\n"
    " INVALID means the table is uncalibrated or not monotonic: fitLaserToCode() then\r\n"
    " returns 0 code and the channel will not emit until it is calibrated.\r\n"
    " 'pwr <ch> <p>' prints one point, e.g. 'pwr 0 125' = CH0 12.5W.\r\n",
    prvPwrCommand,
    -1
  },
  {
    "pid",
    "\r\npid [target <0.1C|auto> | gain <Km> <e1m> <e2m> <e3m> CONFIRM | reset CONFIRM | log <sec>]:\r\n"
    " Thermal NN-PID inspect and live tuning (RAM only; reboot restores EPROM/board value)\r\n",
    prvPidCommand,
    -1
  },
  {
    "tec",
    "\r\ntec [out <0..OUT_MAX> <sec 1..120> CONFIRM | cal <step 50..OUT_MAX> <settle_ms 500..5000> CONFIRM]:\r\n"
    " out: fixed TEC current bench test (open loop), CSV t_ms,temp0.1C,out\r\n"
    "      (2nd column is the laser diode temperature in 0.1C, NOT current; use 'mon' TEC_I for current)\r\n"
    " cal: auto sweep DAC code -> TEC current via the on-board LT3763 ISMON (no external meter),\r\n"
    "      prints CSV code,ismon,ma plus the measured linear end / saturation code.\r\n"
    "      Current is DISPLAY/DIAGNOSTICS only: a TEC's resistance rises as it cools, so a fixed\r\n"
    "      20V output caps the current; tune PID in DAC code domain, never against amps.\r\n"
    " OUT_MAX comes from the board table (CONFIG_TEMP_CTL_OUT_MAX, itself = CONFIG_TEC_DAC_LIMIT_CODE)\r\n",
    prvTecCommand,
    -1
  },
  {
    "cal",
    "\r\ncal [fan|therm|pwr|factory] ...:\r\n"
    " Calibration family (bench only, one human at the machine):\r\n"
    "  cal fan [run confirm|clear confirm]    FAN0 start duty / RPM sweep -> EPROM dev cfg\r\n"
    "  cal therm [run|laser|tune|clear|abort] thermal bench calibration (same as cal therm)\r\n"
    "  cal pwr [ch|point|guide|show|save|abort|clear]  MANUAL power calibration, LASER ON\r\n"
    "  cal factory ...  one-key factory calibration: fan sweep (laser OFF) + thermal tune,\r\n"
    "                  then ONE EPROM write; 'cal factory print' re-prints BOARD_CAL_* without EPROM,\r\n"
    "                  'cal factory abort' kills the laser at once. Same CONFIRM / precheck rules.\r\n"
    " Old command names removed; use 'cal factory <dac> <sec> CONFIRM' for the custom-window form.\r\n",
    prvCalFamilyCommand,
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
