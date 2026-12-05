// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcCal.h - 一键出厂标定(cal)的跨文件接口
// 背景: fan_cal(风扇转速范围) 与 therm_cal tune(热管理占空比 + NN-PID) 原本各自
//       在测量末尾直接写 EPROM; cal 要把两段测量合成"一次提交", 所以把测量与落盘拆开:
//       测量函数只把结果填进下面的结构体, 由 cal 统一校验通过后写一次 deviceConfig。
// 约束: 结果结构体只在 cal / fan_cal / therm_cal 之间传递, 不参与 EPROM 布局。
// ----------------------------------------------------------------------------
#ifndef S_PLC_CAL_H
#define S_PLC_CAL_H

#include <stdint.h>

// 风扇转速标定结果(fan_cal / cal 第 1 段)
typedef struct{
  uint8_t  ok;       //1=测量有效, 0=失败(未出转速/未起转)
  uint8_t  startDuty;//可靠起转占空比(%)
  uint8_t  runDuty;  //闭环下限占空比(%) = start + 裕量
  uint16_t rpmStart; //闭环下限处的实测转速
  uint16_t rpmMax;   //100% 占空比处的实测转速
}fanCalRes_t;

// 热管理 + NN-PID 整定结果(therm_cal tune / cal 第 2 段)
typedef struct{
  uint8_t  ok;       //1=测量有效, 0=失败/中断
  uint8_t  pidDone;  //1=NN-PID 已验证(flag bit1), 0=仍用原值
  uint8_t  minDuty;  //选定最低噪音占空比(%)
  uint8_t  tecPct;   //该点 TEC 强度(%)
  uint16_t dac;      //整定所用激光 DAC 码
  int16_t  diodeK10; //该点管芯温度(0.1C)
  int16_t  k;        //NN-PID 终值(千分之一)
  uint16_t eta1;
  uint16_t eta2;
  uint16_t eta3;
  uint16_t deadband;
}thermCalRes_t;

// 风扇标定: 只测量, 不写 EPROM(sPlcCli.c 实现)
uint8_t sPlcFanCalMeasure(fanCalRes_t *res);
// 风扇标定: 把测量结果写进 deviceConfig 的内存副本, 不落盘
void sPlcFanCalCommit(const fanCalRes_t *res);
// 打印当前 EPROM 标定值对应的 BoardCalib.h 宏块(sPlcMon.c 实现)
void sPlcCalPrintMacroBlock(void);

#endif
