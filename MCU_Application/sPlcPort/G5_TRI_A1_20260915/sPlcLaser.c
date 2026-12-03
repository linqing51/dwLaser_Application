// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------

//TIM11->计时
#include "sPlc.h"
#include "sPlcTimBase.h"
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
  HAL_TIM_Base_Start_IT(&CONFIG_LASER_TIM_HANDLE);//打开计时器
}
void EDLAR(void){//停止发射脉冲
  printf("%s,%d,%s:laser stop!\n",__FILE__, __LINE__, __func__);
  HAL_TIM_Base_Stop_IT(&CONFIG_LASER_TIM_HANDLE);//停止计时器
  //停表只关 UIE, 不清 UIF/NVIC 挂起位: 不清的话中断仍会补进一次,
  //CW 模式里 TCounter==0 会把激光重新点亮(松开脚踏后仍有出光), 必须一并清掉
  prvLaserTimerClearPending();
  __HAL_TIM_SET_COUNTER(&CONFIG_LASER_TIM_HANDLE, 0x0);//清零计数值
  laserStop();//关闭DAC输出
  LaserTimer_TCounter = 0X0;
  LaserTimer_PCounter = 0X0;
  RRES(R_LASER_FALG_EMITING);
  SSET(R_LASER_FLAG_EMITOVER);
}
void sPlcLaserInit(void){//激光脉冲功能初始化
  IRQn_Type xIrq;

  SET_LASER_CH0_OFF;
  SET_LASER_CH1_OFF;
  setRedLaserPwm(0);
  //脉冲时基在程序里按实际 TIM 输入时钟反算(CubeMX 的 PSC/ARR 只作初值),
  //换 TIM 或改主频后仍是精确 1mS; 失败则保留原寄存器值并告警
  if(sPlcTimSetPeriodUs(&CONFIG_LASER_TIM_HANDLE, CONFIG_LASER_TIM_PERIOD_US) == 0U){
    printf("%s,%d,%s:WARN laser timer period(set %luus) failed, keep cube value\n",
           __FILE__, __LINE__, __func__, (unsigned long)CONFIG_LASER_TIM_PERIOD_US);
  }
  //NVIC 按实例反查中断号, 换 TIM 不需要改这里
  xIrq = sPlcTimIrqN(CONFIG_LASER_TIM);
  if((int32_t)xIrq >= 0){
    HAL_NVIC_SetPriority(xIrq, CONFIG_IRQ_PRIO_LASER_TIM, 0);
    HAL_NVIC_EnableIRQ(xIrq);
  }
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
  RRES(R_LASER_FALG_EMITING);//激光发射中标志
  RRES(R_LASER_FLAG_EMITOVER);
  printf("%s,%d,%s:laser timer init %luus actual %luus......\n",__FILE__, __LINE__, __func__,
         (unsigned long)CONFIG_LASER_TIM_PERIOD_US,
         (unsigned long)sPlcTimGetPeriodUs(&CONFIG_LASER_TIM_HANDLE));
}
void laserStart(void){//按通道选择打开激光
  if(LD(R_LASER_FALG_EMITING) == false){
    if(NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH0){
      SET_LASER_CH0_ON;
    }
    if(NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH1){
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
  if(LD(R_LASER_FALG_EMITING) == true){
    SET_LASER_CH0_OFF;
    SET_LASER_CH1_OFF;
    SET_LASER_CH2_OFF;
    SET_LASER_CH3_OFF;
    SET_LASER_CH4_OFF;
    SET_LASER_CH5_OFF;
    SET_LASER_CH6_OFF;
    SET_LASER_CH7_OFF;
    NVRAM0[SPREG_DAC_16] = NVRAM0[DM_RAIM_BRG] * deviceConfig.redAimGain + deviceConfig.redAimOffset;
    UPDAC16();
    RRES(R_LASER_FALG_EMITING);
    SET_BEEM_LED_OFF;
  }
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
    default:break;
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





