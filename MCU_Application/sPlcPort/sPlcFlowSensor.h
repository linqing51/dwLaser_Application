//----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
//----------------------------------------------------------------------------
#ifndef SPLC_FLOW_SENSOR_H
#define SPLC_FLOW_SENSOR_H

#include "sPlc.h"

// 液冷流量计脉冲系数: 每升对应脉冲数(板级传感器常量, BoardConfig.h 给出; 未给兜底 596.0f)
#ifndef CONFIG_FLOW_PULSE_PER_LITER
#define CONFIG_FLOW_PULSE_PER_LITER        596.0f
#endif

typedef struct
{
  uint64_t pulse_total;    // 累计总脉冲
  uint32_t pulse_period;   // 本次采样周期脉冲数
  float    flow_rate;      // 瞬时流量 L/min
  float    volume_total;   // 累计总流量 L
} sPlcFlowSensorTypeDef;

void sPlcFlowSensorInit(void);
void sPlcFlowSensorCaptureCallback(void);          // TIM 输入捕获中断回调, 每来一个脉冲调用一次
void sPlcFlowSensorCalcPeriod(uint32_t sample_ms);// 按采样周期(ms)换算瞬时流量与累计体积
float sPlcFlowSensorGetFlowRate(void);             // 读取瞬时流量 L/min
float sPlcFlowSensorGetVolume(void);               // 读取累计体积 L

#endif
