// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------

//TIM11->计时
#include "sPlc.h"
// --------------------------------------------------------------------------
int8_t LaserOn_635;
int8_t LaserOn_535;
int8_t LaserTimer_Mode;
int16_t LaserTimer_TCounter;
int16_t LaserTimer_TMate;
int16_t LaserTimer_TOvertime;
int16_t LaserTimer_PCounter;
int16_t LaserTimer_PMate;
int16_t LaserTimer_POvertime;
int16_t LaserTimer_ReleaseTime;
int16_t LaserTimer_ReleaseCounter;
int8_t LaserFlag_Emiting;//激光发射中标志
int8_t LaserFlag_Request;//激光发射脚踏请求
int8_t LaserFlag_Emitover;//激光发射完毕标志
// --------------------------------------------------------------------------
static void laserStop(void);
static void laserStart(void);
// --------------------------------------------------------------------------
#if CONFIG_SPLC_USING_LASER_TEST == 1
void chipLaserTimerTestBench(uint8_t st){//LASER激光发射测试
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
  LaserFlag_Emiting = false;
  LaserFlag_Emitover = false;
  __HAL_TIM_SET_COUNTER(&CONFIG_LASER_TIM_HANDLE, 0x0);//清零计数值
  HAL_TIM_Base_Start_IT(&CONFIG_LASER_TIM_HANDLE);//打开计时器
}
void EDLAR(void){//停止发射脉冲
  printf("%s,%d,%s:laser stop!\n",__FILE__, __LINE__, __func__);
  __HAL_TIM_SET_COUNTER(&CONFIG_LASER_TIM_HANDLE, 0x0);//清零计数值
  HAL_TIM_Base_Stop_IT(&CONFIG_LASER_TIM_HANDLE);//停止计时器
  laserStop();//关闭DAC输出
  LaserTimer_TCounter = 0X0;
  LaserTimer_PCounter = 0X0;
  LaserFlag_Emiting = false;
  LaserFlag_Emitover = true;
}
void chipLaserInit(void){//激光脉冲功能初始化
  SET_LASER_CH0_OFF;
  SET_LASER_CH1_OFF;
  setRedLaserPwm(0);
  //设定计时器
  LaserTimer_Mode = 0;
  LaserTimer_TCounter = 0;
  LaserTimer_TMate = 0;
  LaserTimer_TOvertime = 0;
  LaserTimer_PCounter = 0;
  LaserTimer_PMate = 0;
  LaserTimer_POvertime = 0;
  LaserTimer_ReleaseTime = 0;
  LaserTimer_ReleaseCounter = 0;
  LaserFlag_Emiting = false;//激光发射中标志
  LaserFlag_Emitover = false;
  printf("%s,%d,%s:laser timer init......\n",__FILE__, __LINE__, __func__);
}
static void laserStart(void){//按通道选择打开激光
  if(LaserFlag_Emiting == false){
    if(NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH0){
      SET_LASER_CH0_ON;
    }
    if(NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH1){
      SET_LASER_CH1_ON;
    }
    if(NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH2){
      NVRAM0[SPREG_DAC_16] = NVRAM0[EM_LASER_POWER_CH2] * 1000;
      UPDAC16();
    }
    LaserFlag_Emiting = true;
    SET_BEEM_LED_ON;
  }
}
static void laserStop(void){//按通道选择关闭激光
  if(LaserFlag_Emiting == true){
    SET_LASER_CH0_OFF;
    SET_LASER_CH1_OFF;
    NVRAM0[SPREG_DAC_16] = NVRAM0[DM_RAIM_BRG] * deviceConfig.redAimGain;
    UPDAC16();
    LaserFlag_Emiting = false;
    SET_BEEM_LED_OFF;
  }
}
void chipLaserTimerIsr(void){//TIM 中断回调 激光发射
  switch(LaserTimer_Mode){
    case LASER_MODE_CW:{//CW连续模式
      if(LaserTimer_TCounter == 0){
          laserStart();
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
    default:break;
  }
}

void setRedLaserPwm(int16_t pwm){//设置红激光占空比 0-100
  if(pwm < 0){
    pwm = 0;
  }
  SET_RAIM_TIM_PWM(pwm);
  if(pwm != 0){
    SET_RAIM_TIM_ON;//打开TIM
    LaserOn_635 = true;
  }
  else{
    SET_RAIM_TIM_OFF;//关闭TIM
    LaserOn_635 = false;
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
    SET_GAIM_TIM_ON;//打开TIM
    LaserOn_535 = true;
  }
  else{
    SET_GAIM_TIM_OFF;//关闭TIM
    LaserOn_535 = false;
  }
#if (CONFIG_DEBUG_AIM == 1)
  printf("%s,%d,%s:set laser(535) pwm:%d\n",__FILE__, __LINE__, __func__, pwm);
#endif
}

// --------------------------------------------------------------------------
// 公共层激光接口板级薄承接(参照 G5 sPlcLaser.c;2026-12-24)。
// 本板保留 chipLaser.c 既有 CW/MP/SP/GP 时序链路,以下仅补齐公共 sPlc.h 声明的
// 监测桩/参数校验/出光状态/DAC 上限接口;行为等价性待上板验证。
#ifndef LASER_PULSE_PERIOD_MAX
#define LASER_PULSE_PERIOD_MAX                30000 //周期上限(int16 计时器, 留裕度)
#endif
#ifndef CONFIG_LASER_DAC_LIMIT_DEFAULT
#define CONFIG_LASER_DAC_LIMIT_DEFAULT        0x0FFF //12 位满码(未收紧)
#endif

static uint16_t s_laserDacLimit[2] = {
  (uint16_t)CONFIG_LASER_DAC_LIMIT_DEFAULT,
  (uint16_t)CONFIG_LASER_DAC_LIMIT_DEFAULT
};
void sPlcDacSetLaserLimit(uint8_t ch, uint16_t code){//设置通道DAC硬上限码(UPDAC写口钳制)
  if(ch > 1U){
    return;
  }
  if(code > 0x0FFFU){
    code = 0x0FFFU;
  }
  s_laserDacLimit[ch] = code;
}
uint16_t sPlcLaserDacClamp(uint8_t ch, uint16_t code){//按通道硬上限钳制DAC码(UPDAC0/1 调用)
  uint16_t lim;

  if(code > 0x0FFFU){
    code = 0x0FFFU;
  }
  if(ch > 1U){
    return code;
  }
  lim = s_laserDacLimit[ch];
  if(code > lim){
    code = lim;
  }
  return code;
}

// 出光期输出窗口监测: 本板 CONFIG_LASER_MON_ENABLE 未启用, 提供空桩对齐公共契约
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

// 模式/脉宽/周期合法性校验(常开), 参照 G5 sPlcLaser.c
// 返回 0=合法; 1=模式非法; 2=正脉宽越界; 3=负脉宽越界; 4=周期<=脉宽; 5=周期超限
uint8_t sPlcLaserParamCheck(int8_t mode, int16_t poswidth, int16_t negwidth){
  int32_t period;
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
  if(period <= (int32_t)poswidth){
    return 4U;
  }
  if(period > (int32_t)LASER_PULSE_PERIOD_MAX){
    return 5U;
  }
  return 0U;
}

// 1=激光时基正在跑(CR1.CEN=1), 不依赖页面状态或软件标志
uint8_t sPlcLaserIsEmitting(void){
  return (uint8_t)(((CONFIG_LASER_TIM->CR1 & TIM_CR1_CEN) != 0U) ? 1U : 0U);
}

