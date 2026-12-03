//----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
//----------------------------------------------------------------------------
#ifndef SPLC_TIM_BASE_H
#define SPLC_TIM_BASE_H

#include "sPlc.h"

// 定时器时基的运行时自配置(不依赖 CubeMX 的 .ioc 固定 PSC/ARR):
// - sPlcTimClockEnable(): 按实例打开该 TIM 的 RCC 时钟(替代 MSP 里的 __HAL_RCC_TIMx_CLK_ENABLE);
// - sPlcTimClockHz():   按 RCC 的 APB 分频与定时器所在总线, 算出该 TIM 的实际输入时钟
//                       (F1/F4 规则: APB 分频 != 1 时 TIMxCLK = PCLK x2);
// - sPlcTimSetPeriodUs(): 在给定 TIM 上把计数周期配成指定微秒数, PSC/ARR 由时钟反算,
//                       只有能整除时才落寄存器(返回 1), 否则保持原值(返回 0)由调用方告警;
// - sPlcTimIrqN():      按 TIM 实例反查中断号, 换 TIM 时 NVIC 优先级/使能不需要改代码;
// - sPlcTimGetPeriodUs(): 由寄存器回读实际周期, 供 system_info/诊断核对。
// 换板/换 TIM 只需改 BoardConfig.h 的 CONFIG_*_TIM / CONFIG_*_TIM_PERIOD_US,
// 并在该 TIM 的中断向量入口保留 HAL_TIM_IRQHandler() 调用。
uint8_t sPlcTimClockEnable(TIM_TypeDef *instance);
uint32_t sPlcTimClockHz(TIM_TypeDef *instance);
uint8_t sPlcTimSetPeriodUs(TIM_HandleTypeDef *htim, uint32_t periodUs);
uint32_t sPlcTimGetPeriodUs(const TIM_HandleTypeDef *htim);
IRQn_Type sPlcTimIrqN(TIM_TypeDef *instance);

#endif
