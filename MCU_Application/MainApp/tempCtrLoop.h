// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#ifndef __TEMPCTRLOOP_H__
#define __TEMPCTRLOOP_H__
// ***************************************************************************
#ifdef __cplusplus
extern "C" {
#endif
// ***************************************************************************
#include "fan_controller.h"

#if CONFIG_USING_CLASSIC_PID == 1
#include "classic_pid.h"

extern PID_Controller_t TempPid_A,TempPid_B;//恒温控制器
#endif
#if CONFIG_USING_FUZZY_PID == 1
#include "fuzzy_pid.h"
#endif
#if CONFIG_USING_SMART_PID == 1
#include "smart_pid.h"
#endif
#if CONFIG_USING_NN_PID == 1
#include "nn_pid.h"
#endif
#if CONFIG_USING_RLS_PID == 1
#include "rls_pid.h"
#endif
#if CONFIG_USING_ADRC_PID == 1
#include "adrc_pid.h"
#endif
#if CONFIG_USING_MPC_PID == 1
#include "mpc_pid.h"
#endif
#if CONFIG_USING_IMC_PID == 1
#include "imc_pid.h"
#endif
#if CONFIG_USING_ILC_PID == 1
#include "ilc_pid.h"
#endif


// ***************************************************************************



extern void tempControlInit(void);
extern FanController AutoFan0;//FAN0 控制器(供测速/闭环诊断读取)
#if CONFIG_FAN_CLOSED_LOOP
extern void fanCalApply(void);//用 EPROM 里的 fan_cal 标定值重配 FAN0 闭环映射(未标定回退宏)
#endif

#if CONFIG_THERM_CTL_ENABLE
// ============================================================================
// 激光热管理(最低噪音 + 管芯恒温): 实现见 tempCtrLoop.c
//   输入: 散热器 HT0、管芯 A、目标温度、TEC 制冷强度(EM_TPID0_OUT)
//   输出: FAN0 占空比(EM_FAN0_SET_SPEED)
// ============================================================================
extern void laserThermalInit(void);//上电初始化: 关激光(DAC/引脚), 占空比起步于标定下限
extern void laserThermalTick(void);//250ms 节拍: 出光安全复查 + 控制律, 写 FAN0 占空比
extern uint16_t laserThermalGetDuty(void);//当前热管理给出的 FAN0 占空比(%)
extern uint16_t laserThermalGetLevel(void);//当前目标档位(%): 档位->目标转速->转速环落到真实占空比(DEF-PID-016)
extern uint16_t laserThermalMinDuty(void);//当前最低噪音占空比(%): EPROM 标定值与原 fan_cal 下限取大

// 台架出光控制(只允许 therm_cal 命令调用, 固件任何自动流程都不得调用):
// 返回 0=已开光, 1=已在出光, 2=时长非法, 3=DAC 超上限, 4=治疗流程正在出光, 5=故障/联锁
extern uint8_t laserThermalLaserOn(uint16_t dacCode, uint32_t holdMs);
extern uint8_t laserBenchLaserOn(uint8_t lasCh, uint16_t dacCode, uint16_t dacMax, uint32_t holdMs);//pwr_cal 专用
extern uint8_t laserBenchLaserSetDac(uint16_t dacCode);//出光中改码(不关光), 逐点升码用
extern uint8_t laserBenchLaserCh(void);//本次台架出光的通道(0/1)
extern void laserThermalLaserOff(void);
extern uint8_t laserThermalLaserIsOn(void);
extern uint32_t laserThermalLaserRemainMs(void);

// 标定期间由 CLI 独占 FAN0(复用 fan_cal 的 busy 标志), 控制律暂停写占空比
extern void laserThermalCalSetBusy(uint8_t busy);
extern uint8_t laserThermalCalBusy(void);
extern void laserThermalCalSetDuty(uint16_t duty);
#if CONFIG_USING_NN_PID == 1
// NN-PID 参数读写(单位千分之一): therm_cal tune 整定后立即生效并落 EPROM, 开机按 magic 应用
extern void laserThermalPidGet(uint16_t *kMilli, uint16_t *eta1Milli, uint16_t *eta2Milli,
                               uint16_t *eta3Milli, uint16_t *deadbandMilli);
extern void laserThermalPidSet(uint16_t kMilli, uint16_t eta1Milli, uint16_t eta2Milli,
                               uint16_t eta3Milli, uint16_t deadbandMilli);
#endif
#endif

#if CONFIG_USING_NN_PID == 1
// 温控 NN-PID 实例: 供 CLI(mon/pid)在线读取权值、在线改目标与学习率
extern NNPid_t NNPid_A;
#endif

// 温控设定值运行期覆盖(CLI 调参用, 不改 EPROM 里的 deviceConfig):
// 值 = 目标温度 x 10 (0.1℃), 等于 TEMP_TARGET_OVERRIDE_NONE 时用 deviceConfig.laserDiodeA_Temp
#define TEMP_TARGET_OVERRIDE_NONE        ((int16_t)-32768)
extern volatile int16_t s_tempTargetOverride;

// TEC 电流设定运行期覆盖(CLI 台架测试用): 值 = DAC 计数 0..CONFIG_TEMP_CTL_OUT_MAX(板级参数表),
// 等于 TEC_OUT_OVERRIDE_NONE 时由温控算法决定; 覆盖期间不参与 PID 学习
#define TEC_OUT_OVERRIDE_NONE            ((int16_t)-1)
extern volatile int16_t s_tecOutOverride;
// ***************************************************************************
#ifdef __cplusplus
}
#endif
#endif








