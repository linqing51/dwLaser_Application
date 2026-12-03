// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------

#include "sPlc.h"
#include "sPlcTimBase.h"
// ***************************************************************************
uint32_t sPlcTick;
// ***************************************************************************
void sPlcTimerInit(void){//硬件sTimer计时器初始化
  IRQn_Type xIrq;

  //周期在程序里按实际 TIM 输入时钟反算(CubeMX 的 PSC/ARR 只作初值),
  //换 TIM 或改主频后仍然是精确 1mS; 失败则保留原寄存器值并告警, 便于上板发现
  if(sPlcTimSetPeriodUs(&CONFIG_SPLC_TIM_HANDLE, CONFIG_SPLC_TIM_PERIOD_US) == 0U){
    printf("%s,%d,%s:WARN splc timer period(set %luus) failed, keep cube value\n",
           __FILE__, __LINE__, __func__, (unsigned long)CONFIG_SPLC_TIM_PERIOD_US);
  }
  //NVIC 按实例反查中断号, 换 TIM 不需要改这里
  xIrq = sPlcTimIrqN(CONFIG_SPLC_TIM);
  if((int32_t)xIrq >= 0){
    HAL_NVIC_SetPriority(xIrq, CONFIG_IRQ_PRIO_SPLC_TIM, 0);
    HAL_NVIC_EnableIRQ(xIrq);
  }
  HAL_TIM_Base_Start_IT(&CONFIG_SPLC_TIM_HANDLE);
  TD_10MS_SP = 0;
  TD_100MS_SP = 0;
  TD_200MS_SP = 0;
  TD_250MS_SP = 0;
  TD_500MS_SP = 0;
  TD_1000MS_SP = 0;
  TimerCounter_10mS = 0;//10毫秒
  TimerCounter_100mS = 0;//100毫秒
  TimerCounter_200mS = 0;//200毫秒
  TimerCounter_250mS = 0;//250毫秒
  TimerCounter_500mS = 0;//500毫秒
  TimerCounter_1000mS = 0;//1秒
  TimerCounter_60000mS = 0;//1分钟
  sPlcTick = 0;
  printf("%s,%d,%s:splc timer init %luus actual %luus......\n", __FILE__, __LINE__, __func__,
         (unsigned long)CONFIG_SPLC_TIM_PERIOD_US,
         (unsigned long)sPlcTimGetPeriodUs(&CONFIG_SPLC_TIM_HANDLE));
}
void sPlcTimerDisable(void) {//SPLC关闭计时器
  HAL_TIM_Base_Stop_IT(&CONFIG_SPLC_TIM_HANDLE);
}
void sPlcTimerEnable(void) {//SPLC打开计时器
  HAL_TIM_Base_Start_IT(&CONFIG_SPLC_TIM_HANDLE);
}
void sPlcTimerIsr(void){//硬件sTimer计时器中断 1mS(周期由 sPlcTimBase 运行时配置)
  uint16_t i;

  //先自增, 再与周期比较: 原来"先比较 >N 再在末尾自增"要多跑 1~2 个节拍才触发,
  //10mS 实际约 12mS, 派生节拍(100mS/1S/1min)被同比例拉长
  TimerCounter_10mS ++;//10毫秒
  TimerCounter_100mS ++;//100毫秒
  TimerCounter_200mS ++;//200毫秒
  TimerCounter_250mS ++;//250毫秒
  TimerCounter_500mS ++;//500毫秒
  TimerCounter_1000mS ++;//1秒
  TimerCounter_60000mS ++;//1分钟

  for(i = TD_1MS_START;i <= TD_1MS_END;i ++){
    if(LD(T_1MS_ENA_START * 16 + (i - TD_1MS_START))){
      if(NVRAM0[i] < SHRT_MAX){
        NVRAM0[i] ++;
      }
    }
    else{
      NVRAM0[i] = 0;
    }
  }
  if(TimerCounter_10mS >= 10U){//10mS计算
    for(i = TD_10MS_START;i <= TD_10MS_END;i ++){
      if(LD(T_10MS_ENA_START * 16 + (i - TD_10MS_START))){
        if(NVRAM0[i] < SHRT_MAX){
          NVRAM0[i] ++;
        }
      }
      else{
        NVRAM0[i] = 0;
      }
    }
    TD_10MS_SP = 1;
    TimerCounter_10mS = 0;
  }
  if(TimerCounter_100mS >= 100U){//100ms计算
    for(i = TD_100MS_START;i <= TD_100MS_END;i ++){//END 为闭区间, 原来用 < 会漏掉最后一个寄存器
      if(LD(T_100MS_ENA_START * 16 + (i - TD_100MS_START))){
        if(NVRAM0[i] < SHRT_MAX){
          NVRAM0[i] ++;
        }
      }
      else{
        NVRAM0[i] = 0;
      }
    }
    TD_100MS_SP = 1;
    TimerCounter_100mS = 0;
  }
  if(TimerCounter_200mS >= 200U){//200ms计算
    TD_200MS_SP = 1;
    TimerCounter_200mS = 0;
  }
  if(TimerCounter_250mS >= 250U){//250ms计算
    TD_250MS_SP = 1;
    TimerCounter_250mS = 0;
  }
  if(TimerCounter_500mS >= 500U){//500ms计算
    TD_500MS_SP = 1;
    TimerCounter_500mS = 0;
  }
  if(TimerCounter_1000mS >= 1000U){//1000ms计算
    TD_1000MS_SP = 1;
    TimerCounter_1000mS = 0;
  }
  if(TimerCounter_60000mS >= 60000U){//1分钟计时
    TD_60000MS_SP = 1;
    TimerCounter_60000mS = 0;
  }

  sPlcTick ++;
}

