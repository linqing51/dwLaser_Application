//----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
//----------------------------------------------------------------------------
#ifndef SPLC_SCAN_TIM_H
#define SPLC_SCAN_TIM_H

#include "sPlc.h"

// sPLC 扫描时基(1ms)的运行时自配置(不依赖 CubeMX 的 MX_TIM14_Init/MSP):
// - 时钟由 sPlcTimClockEnable() 按实例打开, 中断号由 sPlcTimIrqN() 按实例反查,
//   换 TIM 或换 STM32 系列只改 BoardConfig.h 的宏;
// - 周期由 sPlcTimSetPeriodUs() 按该 TIM 的实际输入时钟反算(CONFIG_SPLC_TIM_PERIOD_US);
// - 中断向量入口名由 BoardConfig.h 的 CONFIG_SPLC_TIM_ISR 指定, 并由本模块定义;
// - 只做时基配置: 起表/停表与节拍派生仍在板级 sPlcTimer.c 的 sPlcTimerInit/Isr 里。
extern TIM_HandleTypeDef sPlcScanTimHandle;

uint8_t sPlcScanTimInit(void);//配置时钟+时基+NVIC, 返回 1=成功

#endif
