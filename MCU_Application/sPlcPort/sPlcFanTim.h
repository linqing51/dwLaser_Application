//----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
//----------------------------------------------------------------------------
#ifndef SPLC_FAN_TIM_H
#define SPLC_FAN_TIM_H

#include "sPlc.h"

// 风扇 PWM/测速定时器的运行时自配置(不依赖 CubeMX 的 PSC/ARR/通道配置):
// - 周期由 sPlcTimSetPeriodUs() 按该 TIM 的实际输入时钟反算(4 线风扇标准 25kHz);
// - PWM 通道与 FG 输入捕获通道都在本模块里配置, 占空比按百分比换算成 CCR,
//   所以换任意 ARR(任意 TIM/任意分辨率)都不需要改业务代码;
// - 中断入口名由 BoardConfig.h 的 CONFIG_FAN0_TIM_ISR 指定, 换 TIM 只改宏;
// - 引脚复用属于板级接线, 由 BoardConfig.h 的 CONFIG_FAN0_PWM_*/CONFIG_FAN0_FG_* 给出。
extern TIM_HandleTypeDef sPlcFanTimHandle;

uint8_t sPlcFanTimInit(void);//配置时基+PWM+FG捕获+NVIC, 返回 1=成功
void sPlcFanSetDutyPercent(uint32_t percent);//按百分比设占空比(0-100), 内部换算 CCR
uint32_t sPlcFanPwmFreqHz(void);//回读实际 PWM 频率(Hz)
uint32_t sPlcFanPwmPeriodUs(void);//回读实际 PWM 周期(us)
uint32_t sPlcFanPwmDutyPercent(void);//回读当前占空比(%)

#endif
