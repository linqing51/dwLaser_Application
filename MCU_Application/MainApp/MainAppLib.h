// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#ifndef __MAINAPPLIB_H__
#define __MAINAPPLIB_H__
// ***************************************************************************
#include "sPlc.h"
#include "preScheme.h"
#include "stm32f4xx_hal.h"
#include "arm_math.h"
// ***************************************************************************
#ifdef __cplusplus
extern "C" {
#endif
// ***************************************************************************
typedef struct{
  float kp;
  float ki;
  float kd;
  float ek0;//e(k-0)
  float ek1;//e(k-1)
  float ek2;//e(k-2)
}IncPid_t;
// ***************************************************************************
void addAcousticTime(void);//增加提示时间 +1
void decAcousticTime(void);//减小提示时间 -1
void addAcousticEnergy(void);//增加提示能量 +1
void decAcousticEnergy(void);//减小提示能量 -1
uint8_t getLcdDuty(int16_t LcdBrg);//屏幕亮度值转换为占空比
int16_t keyRuleAdd(int16_t ps, int16_t max);
int16_t keyRuleDec(int16_t ps, int16_t min);
void loadScheme(void);//DM->EM
void updateSchemeName(void);//TMP->FD
void updateCustomScheme(uint8_t index);//FD->EM
int8_t checkScheme(int8_t cn);//方案检测
void defaultScheme(void);//恢复默认设置
void restoreDefault(void);
void aimLaserSetLevel(int16_t level);//设置公共瞄准亮度逻辑档(按板级红/绿能力自动限幅)
int8_t aimLaserGetGain(void);//读取当前物理指示光通道的增益
void aimLaserSetGain(int16_t gain);//写入当前物理指示光通道的增益
void aimLaserApply(void);//按板级红/绿指示光能力输出当前瞄准亮度
void aimLaserOff(void);//关闭红/绿两路指示光输出
uint16_t fitLaserToCode(uint8_t ch, int16_t power, deviceConfig_t *pcfg, bool caliEna);//功率(0.1W)->DAC 码, 表内 PCHIP 反查
uint8_t pwrCalTableValid(uint8_t ch);//功率标定表是否可反查(严格递增且首点非 0)
uint8_t pwrCalTableCheck(const uint16_t *pCal, uint8_t *pBad);//整表状态, pBad=首个坏点(0 起), 可为 NULL
uint8_t pwrCalPointSet(uint16_t *pCal, uint8_t idx, uint16_t p10);//逐点写表防呆: 0=已写入 1=破坏单调 2=参数非法
uint16_t pwrCalLookup(uint8_t ch, int16_t power);//按当前 deviceConfig 反查 DAC 码(等价 fitLaserToCode(...,true))
void pwrCalDump(uint8_t ch);//打印某通道标定表与代表点反查结果(CLI pwr 用)
uint8_t saveSchemeToUdisk(void);//将FDRAM写入USB DISK
uint8_t loadSchemeFromUdisk(void);//从USB DISK载入FDRAM
// ***************************************************************************
#ifdef __cplusplus
}
#endif
#endif



