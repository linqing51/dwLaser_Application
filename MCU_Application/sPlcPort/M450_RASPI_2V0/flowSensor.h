// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#ifndef __FLOW_SENSOR_H
#define __FLOW_SENSOR_H

#include "stm32f4xx_hal.h"

/* 流量计参数，修改为你的霍尔流量计脉冲系数 */
#define FLOW_PULSE_PER_LITER    596.0f   // 每升对应脉冲数，例：596脉冲/L

typedef struct
{
    uint64_t pulse_total;       // 累计总脉冲
    uint32_t pulse_period;      // 本次采样周期脉冲数
    float    flow_rate;         // 瞬时流量 L/min
    float    volume_total;      // 累计总流量 L
}FlowSensorTypeDef;

extern FlowSensorTypeDef flow_sensor;

void FlowSensor_Init(void);
void FlowSensor_TimCaptureCallback(void);  // TIM12 CH2捕获中断回调
void FlowSensor_CalcPeriod(uint32_t sample_ms); // 定时计算流量

#endif
