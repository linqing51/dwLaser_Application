//----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
//----------------------------------------------------------------------------
// sPlcFlowSensor.c - 液冷流量脉冲计数与换算(板级无关)
// 职责: TIM 输入捕获脉冲累加, 固定采样窗口换算 L/min 与累计升数; 脉冲系数来自
//       CONFIG_FLOW_PULSE_PER_LITER(板级传感器常量)。定时器实例/通道/引脚/中断入口
//       属板级接线, 由板层在 HAL_TIM_IC_CaptureCallback 内调用本模块捕获回调。
#include "sPlcFlowSensor.h"

static sPlcFlowSensorTypeDef s_flowSensor = {0};
static volatile uint32_t flowPulseBuf = 0;

void sPlcFlowSensorInit(void){
  s_flowSensor.pulse_total = 0;
  s_flowSensor.pulse_period = 0;
  s_flowSensor.flow_rate = 0.0f;
  s_flowSensor.volume_total = 0.0f;
  flowPulseBuf = 0;
}

void sPlcFlowSensorCaptureCallback(void){
  flowPulseBuf++;
}

void sPlcFlowSensorCalcPeriod(uint32_t sample_ms){
  uint32_t tmpPulse;
  float pulsePerMin;

  if(sample_ms == 0U){
    return;
  }
  // 关中断拷贝脉冲计数, 防止累加与读取撕裂
  __disable_irq();
  tmpPulse = flowPulseBuf;
  flowPulseBuf = 0;
  __enable_irq();

  s_flowSensor.pulse_period = tmpPulse;
  s_flowSensor.pulse_total += tmpPulse;

  pulsePerMin = (float)tmpPulse * (60000.0f / (float)sample_ms);
  s_flowSensor.flow_rate = pulsePerMin / CONFIG_FLOW_PULSE_PER_LITER;
  s_flowSensor.volume_total = (float)s_flowSensor.pulse_total / CONFIG_FLOW_PULSE_PER_LITER;
}

float sPlcFlowSensorGetFlowRate(void){
  return s_flowSensor.flow_rate;
}

float sPlcFlowSensorGetVolume(void){
  return s_flowSensor.volume_total;
}
