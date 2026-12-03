// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcFanCtrl.c - 风扇测速与占空比控制(板级无关)
// 职责: FG 脉冲固定窗口换算 RPM、占空比限幅与 PWM 输出; 实例/通道/引脚/脉冲数全部来自 CONFIG_FAN0_* 宏, 定时器由 sPlcFanTim.c 程序化配置
#include "sPlc.h"
#include "sPlcFanTim.h"//风扇 PWM/FG 定时器的程序化配置(时基/通道/引脚/向量)

static int16_t FanSpeed[8] = {0, 0, 0, 0, 0, 0, 0, 0};
// 风扇 FG 转速脉冲捕获: PWM 与 FG 共用一个 TIM(实例/通道/引脚见 BoardConfig.h),
// 每个 FG 上升沿累加一次, 固定窗口换算 RPM
static volatile uint32_t FanPulseTotal = 0;
static uint32_t fanTachLastTick = 0;
static uint32_t fanTachLastPulses = 0;
static uint16_t fanTachRpm = 0;

void fanTachInit(void){//程序化初始化风扇定时器(时基/PWM/FG 捕获/NVIC)并启动计数
  FanPulseTotal = 0;
  fanTachLastPulses = 0;
  fanTachRpm = 0;
  fanTachLastTick = HAL_GetTick();

  // 时基与通道由 sPlcFanTim.c 按实际时钟反算, 不再依赖 CubeMX 的 MX_TIM3_Init
  if(sPlcFanTimInit() == 0U){
    printf("WARN %s:%d fan timer init failed\n", __FILE__, __LINE__);
  }
}

void fanTachSample(void){//按时间窗口统计 FG 脉冲数并换算转速
  uint32_t now = HAL_GetTick();
  uint32_t elapsed = now - fanTachLastTick;
  uint32_t pulses, delta;
  uint64_t rpm;

  if(elapsed < 500U){//窗口过短则沿用上次结果
    return;
  }

  pulses = FanPulseTotal;
  delta = pulses - fanTachLastPulses;
  fanTachLastPulses = pulses;
  fanTachLastTick = now;

  if(CONFIG_FAN0_FG_PULSES_PER_REV == 0){
    fanTachRpm = 0;
    return;
  }
  rpm = ((uint64_t)delta * 60000ULL) /
        ((uint64_t)elapsed * (uint64_t)CONFIG_FAN0_FG_PULSES_PER_REV);
  if(rpm > 65535ULL){
    rpm = 65535ULL;
  }
  fanTachRpm = (uint16_t)rpm;
}

uint16_t getFanRpm(FAN_CHANNLE_ENMU ch){//读取风扇实测转速(RPM), 由 fanTachSample 周期更新
  if(ch != FAN_CH0){
    return 0;
  }
  return fanTachRpm;
}

int16_t getFanSpeed(FAN_CHANNLE_ENMU ch){//读取风扇当前输出占空比(0-100)
  if(ch > FAN_CH7){
    return 0;
  }
  return FanSpeed[ch];
}

// FG 输入捕获回调: 该 TIM 只开了 FG 通道的捕获中断, 每个上升沿累加一次
void HAL_TIM_IC_CaptureCallback(TIM_HandleTypeDef *htim){
  if(htim->Instance == CONFIG_FAN0_TIM){
    FanPulseTotal++;
  }
}

void setFanSpeed(FAN_CHANNLE_ENMU ch, int16_t speed){//设置风扇转速(0-100, 百分比)
    switch(ch){
      case FAN_CH0:{
        if(FanSpeed[0] != speed){
          if(speed > CONFIG_FAN_MAX_DC){
            speed = CONFIG_FAN_MAX_DC;
          }
          if(speed < CONFIG_FAN_MIN_DC){
            speed = CONFIG_FAN_MIN_DC;
          }
          // 占空比按百分比换算 CCR(ARR 由程序反算, 不再是固定的 100 计数)
          SET_FAN0_TIM_PWM(speed);
          if(speed > 0){
            SET_FAN0_ON;
          }
          else{
            SET_FAN0_OFF;
          }
          FanSpeed[0] = speed;
        }
        break;
      }
      case FAN_CH1:{
        break;
      }
      case FAN_CH2:{
        break;
      }
      case FAN_CH3:{
        break;
      }
      case FAN_CH4:{
        break;
      }
      case FAN_CH5:{
        break;
      }
      case FAN_CH6:{
        break;
      }
      case FAN_CH7:{
        break;
      }
      default:{
        break;
      }
    }
    //printf("%s,%d,%s:set ch:%d fan:%d\n",__FILE__, __LINE__, __func__, ch, speed);
}
