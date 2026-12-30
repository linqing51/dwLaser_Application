// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------

//TIM11->计时
#include "sPlc.h"
#include "sPlcTimBase.h"
// ***************************************************************************
// 激光安全加固(GB 9706.222-2022 201.12.4.2 / 201.13.2.101 / 201.13.1.101 c):
// ① 出光期输出窗口监测 CONFIG_LASER_MON_ENABLE, 由各板 AppConfig.h 定义;
//    未定义即默认关闭, 关闭时本文件不产生任何监测代码(零开销);
// ② 脉宽/周期参数合法性校验 sPlcLaserParamCheck(), 与宏无关, 常开。
#ifndef CONFIG_LASER_MON_ENABLE
#define CONFIG_LASER_MON_ENABLE               0
#endif
#if CONFIG_LASER_MON_ENABLE
#ifndef CONFIG_LASER_MON_LPD_MIN
#define CONFIG_LASER_MON_LPD_MIN              100 //"有光"判定门限(LPD ADC码, 12bit)
#endif
#ifndef CONFIG_LASER_MON_LPD_ABS_MAX
#define CONFIG_LASER_MON_LPD_ABS_MAX          0 //绝对上限(ADC码), 0=不启用
#endif
#ifndef CONFIG_LASER_MON_BASE_MS
#define CONFIG_LASER_MON_BASE_MS              100 //基线建立窗口(会话起始)
#endif
#ifndef CONFIG_LASER_MON_NO_LIGHT_MS
#define CONFIG_LASER_MON_NO_LIGHT_MS          300 //判"点亮但无光"的累计点亮时长
#endif
#ifndef CONFIG_LASER_MON_WARN_PCT
#define CONFIG_LASER_MON_WARN_PCT             20 //超基线警示阈值(%)
#endif
#ifndef CONFIG_LASER_MON_STOP_PCT
#define CONFIG_LASER_MON_STOP_PCT             50 //超基线停光阈值(%)
#endif
#ifndef CONFIG_LASER_MON_OVER_MS
#define CONFIG_LASER_MON_OVER_MS              50 //超差持续时长门限
#endif
#ifndef CONFIG_LASER_MON_PERIOD_MS
#define CONFIG_LASER_MON_PERIOD_MS            10 //采样周期
#endif
#endif
// 脉宽/周期合法性上下限: 直接复用产品配置里的量程宏(AppConfig.h), 未定义时给兜底值
#ifndef CONFIG_MIN_LASER_POSWIDTH
#define CONFIG_MIN_LASER_POSWIDTH             1
#endif
#ifndef CONFIG_MAX_LASER_POSWIDTH
#define CONFIG_MAX_LASER_POSWIDTH             16000
#endif
#ifndef CONFIG_MIN_LASER_NEGWIDTH
#define CONFIG_MIN_LASER_NEGWIDTH             1
#endif
#ifndef CONFIG_MAX_LASER_NEGWIDTH
#define CONFIG_MAX_LASER_NEGWIDTH             16000
#endif
#define LASER_PULSE_PERIOD_MAX                30000 //周期上限(int16 计时器, 留裕度)
// 通道 DAC 硬上限默认值: 0x0FFF = 12 位满码(不收紧)。上层(READY 装订/标定)按标定表
// 用 sPlcDacSetLaserLimit() 把它收紧到"本通道最大额定功率对应的码", 作为最靠近硬件的兜底。
#ifndef CONFIG_LASER_DAC_LIMIT_DEFAULT
#define CONFIG_LASER_DAC_LIMIT_DEFAULT        0x0FFF
#endif
// ***************************************************************************
int8_t LaserTimer_Mode;
int16_t LaserTimer_TCounter;
int16_t LaserTimer_TMate;
int16_t LaserTimer_TOvertime;
int16_t LaserTimer_PCounter;
int16_t LaserTimer_PMate;
int16_t LaserTimer_POvertime;
int16_t LaserTimer_ReleaseTime;
int16_t LaserTimer_ReleaseCounter;
// ***************************************************************************
void laserStop(void);
void laserStart(void);
// ***************************************************************************
#if CONFIG_SPLC_USING_LASER_TEST == 1
void sPlcLaserTimerTestBench(uint8_t st){//LASER激光发射测试
  EDLAR();
  if(st == 0){//CH0 CW模式测试
    STLAR();
  }
  if(st == 1){//CH1 CW模式测试
    STLAR();
  }
  if(st == 2){//CH0+CH1 CW模式测试
    LaserTimer_Mode = LASER_MODE_CW;
    STLAR();
  }
  if(st == 3){//CH0 SP模式测试
    LaserTimer_Mode = LASER_MODE_SP;
    LaserTimer_TMate = 5000;//激光脉冲正脉宽 10mS
    STLAR();
  }
  if(st == 4){//CH1 SP模式测试
    LaserTimer_Mode = LASER_MODE_SP;
    LaserTimer_TMate = 25;//激光脉冲正脉宽 10mS
    STLAR();
  }
  if(st == 5){//CH0+CH1 SP模式测试
    LaserTimer_Mode = LASER_MODE_SP;
    LaserTimer_TMate = 30;//激光脉冲正脉宽 10mS
    STLAR();
  }
  if(st == 6){//CH0 MP模式测试
    LaserTimer_Mode = LASER_MODE_MP;
    LaserTimer_TMate = 30;//激光脉冲正脉宽 10mS
    LaserTimer_TOvertime = 90;//激光脉冲周期 25mS
    STLAR();
  }
  if(st == 7){//CH1 MP模式测试
    LaserTimer_Mode = LASER_MODE_MP;
    LaserTimer_TMate = 74;//激光脉冲正脉宽 10mS
    LaserTimer_TOvertime = 96;//激光脉冲周期 25mS
    STLAR();
  }
  if(st == 8){//CH0+CH1 MP模式测试
    LaserTimer_Mode = LASER_MODE_MP;
    LaserTimer_TMate = 53;//激光脉冲正脉宽 10mS
    LaserTimer_TOvertime = 130;//激光脉冲周期 25mS
    STLAR();
  }
  if(st == 9){//CH0 GP模式测试
    LaserTimer_Mode = LASER_MODE_GP;
    LaserTimer_TMate = 10;//激光脉冲正脉宽 10mS
    LaserTimer_TOvertime = 15;//激光脉冲周期 25mS
    LaserTimer_PMate = 10;//10个脉冲
    LaserTimer_POvertime = 33;//间隔33mS
    STLAR();
  }
  if(st == 10){//CH1 GP模式测试
    LaserTimer_Mode = LASER_MODE_GP;
    LaserTimer_TMate = 19;//激光脉冲正脉宽 10mS
    LaserTimer_TOvertime = 86;//激光脉冲周期 25mS
    LaserTimer_PMate = 12;//10个脉冲
    LaserTimer_POvertime = 43;//间隔33mS
    STLAR();
  }
  if(st == 11){//CH0+CH1 GP模式测试
    LaserTimer_Mode = LASER_MODE_GP;
    LaserTimer_TMate = 5;//激光脉冲正脉宽 10mS
    LaserTimer_TOvertime = 24;//激光脉冲周期 25mS
    LaserTimer_PMate = 6;//10个脉冲
    LaserTimer_POvertime = 60;//间隔33mS
    STLAR();
  }
  if(st == 12){//CH0 DERMA模式测试
    LaserTimer_Mode = LASER_MODE_DERMA;
    LaserTimer_TMate = 10;//激光脉冲正脉宽 10mS
    LaserTimer_TOvertime = 15;//激光脉冲周期 25mS
    STLAR();
  }
  if(st == 13){//CH1 DERMA模式测试
    LaserTimer_Mode = LASER_MODE_DERMA;
    LaserTimer_TMate = 19;//激光脉冲正脉宽 10mS
    LaserTimer_TOvertime = 86;//激光脉冲周期 25mS
    STLAR();
  }
  if(st == 14){//CH0+CH1 DERMA模式测试
    LaserTimer_Mode = LASER_MODE_DERMA;
    LaserTimer_TMate = 5;//激光脉冲正脉宽 10mS
    LaserTimer_TOvertime = 24;//激光脉冲周期 25mS
    STLAR();
  }
  if(st == 15){//CH0 SIGNAL模式测试
    LaserTimer_Mode = LASER_MODE_SIGNAL;
    LaserTimer_TMate = 10;//激光脉冲正脉宽 10mS
    LaserTimer_TOvertime = 15;//激光脉冲周期 25mS
    STLAR();
  }
  if(st == 16){//CH1 SIGNAL模式测试
    LaserTimer_Mode = LASER_MODE_SIGNAL;
    STLAR();
  }
  if(st == 17){//CH0+CH1 SIGNAL模式测试
    LaserTimer_Mode = LASER_MODE_SIGNAL;
    STLAR();
  }
}

#endif
//清除激光定时器的更新标志与 NVIC 挂起位: 起振前与停表后都必须做,
//否则残留的 UIF 会让中断多进一次(起振时首脉冲短 1mS / 停表后重新点火)
static void prvLaserTimerClearPending(void){
  IRQn_Type xIrq;

  __HAL_TIM_CLEAR_FLAG(&CONFIG_LASER_TIM_HANDLE, TIM_FLAG_UPDATE);
  xIrq = sPlcTimIrqN(CONFIG_LASER_TIM);
  if((int32_t)xIrq >= 0){
    NVIC_ClearPendingIRQ(xIrq);
  }
}
// ***************************************************************************
// 出光期输出窗口监测(可选, 宏关闭时为空实现)
// 判定对象: SPREG_ADC_55 = LASER_LPD(激光功率监测PD), 只在 R_LASER_FALG_EMITING 点亮段判定,
// 台架标定出光(therm_cal/pwr_cal)不置该标志, 因此不会误触发。
// 三条判据:
//   ① 点亮但无光: LPD < LPD_MIN 且累计点亮时长 >= NO_LIGHT_MS -> 停光(断纤/光头脱落/驱动无输出);
//   ② 绝对上限: LPD >= LPD_ABS_MAX 持续 OVER_MS -> 停光(默认 0 = 不启用, 由产品按实测标定);
//   ③ 相对基线: 超过本次会话基线 WARN_PCT% -> 声光警示; 超过 STOP_PCT% 持续 OVER_MS -> 停光。
// 基线取会话起始 BASE_MS 内的点亮样点均值(健康状态下的真实输出), 因此对"运行中漂移/突增"敏感;
// 若故障从第一个脉冲就存在, 基线会把它吸收, 这种情况由 ② 绝对上限与 DAC 硬上限(UPDAC0/1)兜住。
#define LASER_MON_ERR_NO_LIGHT                1U //映射到 ERR_FIBER_UNPLUG
#define LASER_MON_ERR_OVER                    2U //映射到 ERR_OUT_ENERGY
#if CONFIG_LASER_MON_ENABLE
typedef struct{
  uint8_t  session;  //1=本次出光会话进行中(与激光时基起停同步)
  uint8_t  baseReady;//1=基线已建立
  uint8_t  warn;     //1=超差警示中
  uint8_t  stop;     //1=已判定停光(锁存到下次 READY)
  uint8_t  err;      //停光原因(LASER_MON_ERR_*)
  uint16_t baseSum;  //基线累加
  uint16_t baseCnt;  //基线样点
  uint16_t baseVal;  //基线 LPD 均值
  uint32_t sessionMs;//会话已运行时长
  uint32_t sampleMs; //上次采样时刻
  uint32_t noLightMs;//累计"点亮但无光"时长
  uint32_t overMs;   //累计超差时长
}LASER_MON_T;
static LASER_MON_T s_laserMon;

static void prvLaserMonSessionStart(void){//会话起点: 重建基线, 保留 stop/err 锁存
  s_laserMon.session   = 1U;
  s_laserMon.baseReady = 0U;
  s_laserMon.warn      = 0U;
  s_laserMon.baseSum   = 0U;
  s_laserMon.baseCnt   = 0U;
  s_laserMon.baseVal   = 0U;
  s_laserMon.sessionMs = 0U;
  s_laserMon.sampleMs  = 0U;
  s_laserMon.noLightMs = 0U;
  s_laserMon.overMs    = 0U;
}
static void prvLaserMonSessionStop(void){//会话结束: 时基已停, 不再判定
  s_laserMon.session = 0U;
  s_laserMon.warn    = 0U;
}
void sPlcLaserMonReset(void){
  memset((uint8_t*)&s_laserMon, 0x0, sizeof(s_laserMon));
}
uint8_t sPlcLaserMonLoop(void){
  uint16_t lpd;
  uint16_t hiWarn;
  uint16_t hiStop;
  uint8_t over;
  uint32_t now;
  uint32_t dt;

  if(s_laserMon.stop != 0U){//已锁存: 不再重复判定, 由上层停光并回待机
    return 0U;
  }
  if(s_laserMon.session == 0U){
    return 0U;
  }
  now = HAL_GetTick();
  dt = now - s_laserMon.sampleMs;
  if(dt < (uint32_t)CONFIG_LASER_MON_PERIOD_MS){//采样周期未到
    return 0U;
  }
  s_laserMon.sampleMs = now;
  if(sPlcLaserIsEmitting() == 0U){//时基已停: 会话结束(锁存保留到 READY)
    prvLaserMonSessionStop();
    return 0U;
  }
  s_laserMon.sessionMs += dt;
  if(LD(R_LASER_FALG_EMITING) == 0U){//MP 的关光段: 本周期不判定, 也不累积
    return 0U;
  }
  lpd = (uint16_t)NVRAM0[SPREG_ADC_55];//LASER_LPD(ADC 一阶滤波值)
  if(s_laserMon.baseReady == 0U){//---- 基线建立 ----
    if(s_laserMon.sessionMs <= (uint32_t)CONFIG_LASER_MON_BASE_MS){
      s_laserMon.baseSum += lpd;
      s_laserMon.baseCnt ++;
      return 0U;
    }
    if(s_laserMon.baseCnt == 0U){//基线窗口内没有点亮过, 等下一次点亮
      return 0U;
    }
    s_laserMon.baseVal = (uint16_t)(s_laserMon.baseSum / s_laserMon.baseCnt);
    s_laserMon.baseReady = 1U;
  }
  // ---- ① 点亮但无光 ----
  if(lpd < (uint16_t)CONFIG_LASER_MON_LPD_MIN){
    s_laserMon.noLightMs += dt;
    if(s_laserMon.noLightMs >= (uint32_t)CONFIG_LASER_MON_NO_LIGHT_MS){
      s_laserMon.stop = 1U;
      s_laserMon.err  = LASER_MON_ERR_NO_LIGHT;
      printf("%s,%d,%s:laser mon NO LIGHT stop lpd=%u\n", __FILE__, __LINE__, __func__, (unsigned)lpd);
      return 1U;
    }
  }
  else{
    s_laserMon.noLightMs = 0U;
  }
  // ---- ②/③ 超差 ----
  over = 0U;
  if(((uint16_t)CONFIG_LASER_MON_LPD_ABS_MAX != 0U) &&
     (lpd >= (uint16_t)CONFIG_LASER_MON_LPD_ABS_MAX)){
    over = 1U;
  }
  if(s_laserMon.baseVal != 0U){
    hiWarn = (uint16_t)(((uint32_t)s_laserMon.baseVal * (100U + (uint32_t)CONFIG_LASER_MON_WARN_PCT)) / 100U);
    hiStop = (uint16_t)(((uint32_t)s_laserMon.baseVal * (100U + (uint32_t)CONFIG_LASER_MON_STOP_PCT)) / 100U);
    if(lpd > hiStop){
      over = 1U;
    }
    else if(lpd > hiWarn){
      s_laserMon.warn = 1U;//仅警示, 不停光
    }
  }
  if(over != 0U){
    s_laserMon.warn = 1U;
    s_laserMon.overMs += dt;
    if(s_laserMon.overMs >= (uint32_t)CONFIG_LASER_MON_OVER_MS){
      s_laserMon.stop = 1U;
      s_laserMon.err  = LASER_MON_ERR_OVER;
      printf("%s,%d,%s:laser mon OVER stop lpd=%u base=%u\n", __FILE__, __LINE__, __func__,
             (unsigned)lpd, (unsigned)s_laserMon.baseVal);
      return 1U;
    }
  }
  else{
    s_laserMon.overMs = 0U;
  }
  return 0U;
}
uint8_t sPlcLaserMonStopReq(void){
  return s_laserMon.stop;
}
uint8_t sPlcLaserMonErrCode(void){
  return s_laserMon.err;
}
uint8_t sPlcLaserMonWarn(void){
  return s_laserMon.warn;
}
#define LASER_MON_SESSION_START()  prvLaserMonSessionStart()
#define LASER_MON_SESSION_STOP()   prvLaserMonSessionStop()
#else
void sPlcLaserMonReset(void){
}
uint8_t sPlcLaserMonLoop(void){
  return 0U;
}
uint8_t sPlcLaserMonStopReq(void){
  return 0U;
}
uint8_t sPlcLaserMonErrCode(void){
  return 0U;
}
uint8_t sPlcLaserMonWarn(void){
  return 0U;
}
#define LASER_MON_SESSION_START()  ((void)0)
#define LASER_MON_SESSION_STOP()   ((void)0)
#endif
// ***************************************************************************
// 通道 DAC 硬上限(201.10.4.101 i 限制可得到的输出能量 / 14.8 防护性设计)
// 放在"最靠近硬件的写口"(UPDACn)做钳制, 与 TEC 通道 UPDAC8 的 CONFIG_TEC_DAC_LIMIT_CODE 同思路。
// 上层(READY 装订)按标定表把上限收紧到本通道最大额定功率对应码; 未收紧时按 12 位满码放行。
#define LASER_DAC_CHANNELS                    8U   // LAS0~7, 对应 DAC8568 A~H
static uint16_t s_laserDacLimit[LASER_DAC_CHANNELS] = {
  (uint16_t)CONFIG_LASER_DAC_LIMIT_DEFAULT, (uint16_t)CONFIG_LASER_DAC_LIMIT_DEFAULT,
  (uint16_t)CONFIG_LASER_DAC_LIMIT_DEFAULT, (uint16_t)CONFIG_LASER_DAC_LIMIT_DEFAULT,
  (uint16_t)CONFIG_LASER_DAC_LIMIT_DEFAULT, (uint16_t)CONFIG_LASER_DAC_LIMIT_DEFAULT,
  (uint16_t)CONFIG_LASER_DAC_LIMIT_DEFAULT, (uint16_t)CONFIG_LASER_DAC_LIMIT_DEFAULT
};
void sPlcDacSetLaserLimit(uint8_t ch, uint16_t code){
  if(ch >= LASER_DAC_CHANNELS){
    return;
  }
  if(code > 0x0FFFU){
    code = 0x0FFFU;
  }
  s_laserDacLimit[ch] = code;
}
uint16_t sPlcLaserDacClamp(uint8_t ch, uint16_t code){
  uint16_t lim;

  if(code > 0x0FFFU){
    code = 0x0FFFU;
  }
  if(ch >= LASER_DAC_CHANNELS){
    return code;
  }
  lim = s_laserDacLimit[ch];
  if(code > lim){
    code = lim;
  }
  return code;
}
// ***************************************************************************
// 脉宽/周期/模式合法性校验(常开): 供 READY 装订定时器参数前调用
uint8_t sPlcLaserParamCheck(int8_t mode, int16_t poswidth, int16_t negwidth){
  int32_t period;

  // 本固件只实现 CW 与 MP 两种时序(sPlcLaserTimerIsr), 其余模式一律拒绝,
  // 避免"选了模式却没有脉冲/或出常亮"的不可预期输出
  if((mode != LASER_MODE_CW) && (mode != LASER_MODE_MP)){
    return 1U;
  }
  if(mode == LASER_MODE_CW){
    return 0U;
  }
  if((poswidth < (int16_t)CONFIG_MIN_LASER_POSWIDTH) ||
     (poswidth > (int16_t)CONFIG_MAX_LASER_POSWIDTH)){
    return 2U;
  }
  if((negwidth < (int16_t)CONFIG_MIN_LASER_NEGWIDTH) ||
     (negwidth > (int16_t)CONFIG_MAX_LASER_NEGWIDTH)){
    return 3U;
  }
  period = (int32_t)poswidth + (int32_t)negwidth;
  // 周期必须严格大于正脉宽: 否则 ISR 里 TCounter>=TOvertime 立刻清零计数,
  // 而 TCounter<TMate 恒成立 -> 激光常亮(201.13.1.101 c 关断失效)
  if(period <= (int32_t)poswidth){
    return 4U;
  }
  if(period > (int32_t)LASER_PULSE_PERIOD_MAX){
    return 5U;
  }
  return 0U;
}
// ***************************************************************************
void STLAR(void){//开始发射脉冲
  printf("%s,%d,%s:laser start!\n",__FILE__, __LINE__, __func__);
  if((NVRAM0[DM_SCHEME_CLASSIFY] == SCHEME_PROCTOLOGY) && (NVRAM0[DM_SCHEME_INDEX] <= 2)){
    NVRAM0[SPREG_BEEM_MODE] = BEEM_MODE_5;//PROCTOLOGY专用
  }
  else{
    if(LD(R_ACOUSTIC_ENABLE)){
      NVRAM0[SPREG_BEEM_MODE] = BEEM_MODE_4;//BEEP + 提示音 CW模式
    }
    else{
      NVRAM0[SPREG_BEEM_MODE] = BEEM_MODE_2;//激光发射固定间隔
    }
  }
  NVRAM0[SPREG_BEEM_FREQ] = CONFIG_DEFAULT_SPK_FREQ;
  NVRAM0[SPREG_BEEM_VOLUME] = NVRAM0[DM_BEEM_VOLUME];
  NVRAM0[SPREG_BEEM_COUNTER]= 0;
  LaserTimer_TCounter = 0X0;
  LaserTimer_PCounter = 0X0;
  LaserTimer_ReleaseCounter = 0x0;
  RRES(R_LASER_FALG_EMITING);
  RRES(R_LASER_FLAG_EMITOVER);
  //起振前清掉残留的更新标志与 NVIC 挂起位: 否则上一轮停止瞬间置起的 UIF 会让
  //本次立刻多进一次中断, 首个脉冲短 1mS
  prvLaserTimerClearPending();
  __HAL_TIM_SET_COUNTER(&CONFIG_LASER_TIM_HANDLE, 0x0);//清零计数值
  LASER_MON_SESSION_START();//输出窗口监测: 会话起点(宏关闭时为空)
  HAL_TIM_Base_Start_IT(&CONFIG_LASER_TIM_HANDLE);//打开计时器
}
void EDLAR(void){//停止发射脉冲
  //安全动作先执行、后记录(DEF-SW-008): 本函数会被任务/中断/栈溢出钩子调用,
  //UART 拥塞时 printf 阻塞会把停表与关断推迟到打印返回之后
  HAL_TIM_Base_Stop_IT(&CONFIG_LASER_TIM_HANDLE);//停止计时器
  //停表只关 UIE, 不清 UIF/NVIC 挂起位: 不清的话中断仍会补进一次,
  //CW 模式里 TCounter==0 会把激光重新点亮(松开脚踏后仍有出光), 必须一并清掉
  prvLaserTimerClearPending();
  __HAL_TIM_SET_COUNTER(&CONFIG_LASER_TIM_HANDLE, 0x0);//清零计数值
  laserStop();//关闭DAC输出
  LASER_MON_SESSION_STOP();//输出窗口监测: 会话结束(宏关闭时为空)
  LaserTimer_TCounter = 0X0;
  LaserTimer_PCounter = 0X0;
  RRES(R_LASER_FALG_EMITING);
  SSET(R_LASER_FLAG_EMITOVER);
  //停表与关断全部完成后再打印(DEF-SW-008)
  printf("%s,%d,%s:laser stop!\n",__FILE__, __LINE__, __func__);
}
uint8_t sPlcLaserIsEmitting(void){//1=激光时基正在跑(CR1.CEN=1), 即可能正在出光
  // 以硬件计数器使能位为准: STLAR 后为1, EDLAR 后为0; 不依赖页面状态或软件标志
  return (uint8_t)(((CONFIG_LASER_TIM->CR1 & TIM_CR1_CEN) != 0U) ? 1U : 0U);
}
void laserStart(void){//按通道选择打开激光
  if(LD(R_LASER_FALG_EMITING) == false){
    if(NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH0){
      SET_LASER_CH0_ON;
    }
    if((((CONFIG_LASER_CH_MASK) & 0x02U) != 0U) && (NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH1)){
      // 单路配置不含 980: 不拉驱动使能(GPIO 与 DAC 都保持关断, 不依赖上层是否拦住选择)
      SET_LASER_CH1_ON;
    }
    if(NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH2){//打开红激光
      NVRAM0[SPREG_DAC_16] = (int16_t)((float)NVRAM0[EM_LASER_POWER_CH2] * ((float)(deviceConfig.redLaserDecay) / 100.0F) * 1000.0F);
      UPDAC16();
    }
    SSET(R_LASER_FALG_EMITING);
    SET_BEEM_LED_ON;
  }
}
void laserStop(void){//按通道选择关闭激光
  //关断一律无条件执行(DEF-SW-009): R_LASER_FALG_EMITING 可被校正页/CLI 分支直接
  //RRES, 标志与 GPIO/DAC 一旦失同步, 原写法会让关断整个变成空操作。8 路写低幂等,
  //只写 GPIO 寄存器, 不依赖任何软件标志。
  SET_LASER_CH0_OFF;
  SET_LASER_CH1_OFF;
  SET_LASER_CH2_OFF;
  SET_LASER_CH3_OFF;
  SET_LASER_CH4_OFF;
  SET_LASER_CH5_OFF;
  SET_LASER_CH6_OFF;
  SET_LASER_CH7_OFF;
  //红瞄准 DAC16 复位只对红指示光板有效: G5 的 CH2 红激光功率由 DAC16 承载、CH2 关断宏是空宏,
  //只关 GPIO 覆盖不到这一路; M450 绿指示光走 DAC17, 由 MainApp aimLaserApply 管理, 不在此写红路。
  //setRedLaserPwm 只写 CCR/GPIO, 无总线访问, 初始化与栈溢出钩子里重复执行代价可忽略
#if (CONFIG_AIM_LASER_GREEN == 0)
  NVRAM0[SPREG_DAC_16] = NVRAM0[DM_RAIM_BRG] * deviceConfig.redAimGain + deviceConfig.redAimOffset;
  UPDAC16();
#endif
  RRES(R_LASER_FALG_EMITING);
  SET_BEEM_LED_OFF;
}
void sPlcLaserTimerIsr(void){//TIM 中断回调 激光发射
  //计时器已停(停表后迟到的更新中断): 直接丢弃, 不得再点亮激光
  if((CONFIG_LASER_TIM->CR1 & TIM_CR1_CEN) == 0U){
    return;
  }
  switch(LaserTimer_Mode){
    case LASER_MODE_CW:{//CW连续模式
      if(LaserTimer_TCounter == 0){
        laserStart();
      }
      if(LaserTimer_TCounter < INT16_MAX){//限幅: 原写法在 32767 上自增属有符号溢出(未定义行为)
        LaserTimer_TCounter ++;
      }
      break;
    }
    case LASER_MODE_MP:{//MP多脉冲模式
      if((LaserTimer_TCounter >= 0) && (LaserTimer_TCounter < LaserTimer_TMate)){//激光发射
        laserStart();
      }
      if((LaserTimer_TCounter >= LaserTimer_TMate) && (LaserTimer_TCounter < LaserTimer_TOvertime)){//计时器匹配
        laserStop();
      }
      if(LaserTimer_TCounter >= LaserTimer_TOvertime){//计时器溢出
        LaserTimer_TCounter = -1;//清零
      }
      LaserTimer_TCounter ++;
      break;
    }
    default:{//未实现的时序模式: 按失效安全处理, 立即关光并清计数
      //此前是静默 break: 激光停在上一状态且 TCounter 无界增长, 属"关断失效"风险
      laserStop();
      LaserTimer_TCounter = -1;
      break;
    }
  }
}

void setRedLaserPwm(int16_t pwm){//设置红激光占空比 0-100
  if(pwm < 0){
    pwm = 0;
  }
  SET_RAIM_TIM_PWM(pwm);
  if(pwm != 0){
    SET_RAIM_SHDN_ON;
    __nop();__nop();__nop();__nop();__nop();
    SET_RAIM_TIM_ON;//打开TIM
  }
  else{
    SET_RAIM_TIM_OFF;//关闭TIM
    __nop();__nop();__nop();__nop();__nop();
    SET_RAIM_SHDN_OFF;
  }
#if (CONFIG_DEBUG_AIM == 1)
  printf("%s,%d,%s:set red laser(635) pwm:%d\n",__FILE__, __LINE__, __func__, pwm);
#endif
}

void setGreenLaserPwm(int16_t pwm){//设置绿激光占空比
  if(pwm < 0){
    pwm = 0;
  }
  SET_GAIM_TIM_PWM(pwm);
  if(pwm != 0){
    SET_GAIM_SHDN_ON;
    __nop();__nop();__nop();__nop();__nop();
    SET_GAIM_TIM_ON;//打开TIM
  }
  else{
    SET_GAIM_TIM_OFF;//关闭TIM
    __nop();__nop();__nop();__nop();__nop();
    SET_GAIM_SHDN_OFF;
  }
#if (CONFIG_DEBUG_AIM == 1)
  printf("%s,%d,%s:set laser(535) pwm:%d\n",__FILE__, __LINE__, __func__, pwm);
#endif
}





