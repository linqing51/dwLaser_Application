// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#ifndef __SPLCPORT_H__
#define __SPLCPORT_H__
#ifdef __cplusplus
extern "C" {
#endif
/*****************************************************************************/
#include "dac5578.h"
#include "hdc1080.h"
#include "pca9546.h"
#include "dac8568.h"
#include "tpl0501.h"
#include "fanSpeed.h"
/*****************************************************************************/
void sPlcPortInit(void);
void chipLaserTimerIsr(void);//中断 激光发射
void chipLaserTimerTestBench(uint8_t st);//LASER激光发射测试
void chipTimerInit(void);//硬件sTimer计时器初始化

void chipTimerIsr(void);//硬件sTimer计时器中断 1mS
void chipTimerDisalbe(void);//SPLC关闭计时器
void chipTimerEnable(void);//SPLC打开计时器

void chipInputInit(void);
void chipInputRefresh(void);
void chipOutputInit(void);
void chipOutputRefresh(void);
void chipDacInit(void);//DAC初始化
void chipDacRefresh(void);//刷新DAC
void chipAdcInit(void);
void chipAdcProcessBuffer(void);
void chipLaserInit(void);
/*****************************************************************************/
#ifdef __cplusplus
}
#endif
#endif






