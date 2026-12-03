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

#if CONFIG_USING_NN_PID == 1
// 温控 NN-PID 实例: 供 CLI(mon/pid)在线读取权值、在线改目标与学习率
extern NNPid_t NNPid_A;
#endif

// 温控设定值运行期覆盖(CLI 调参用, 不改 EPROM 里的 deviceConfig):
// 值 = 目标温度 x 10 (0.1℃), 等于 TEMP_TARGET_OVERRIDE_NONE 时用 deviceConfig.laserDiodeA_Temp
#define TEMP_TARGET_OVERRIDE_NONE ((int16_t)-32768)
extern volatile int16_t s_tempTargetOverride;

// TEC 电流设定运行期覆盖(CLI 台架测试用): 值 = DAC 计数 0..CONFIG_TEMP_CTL_OUT_MAX(板级参数表),
// 等于 TEC_OUT_OVERRIDE_NONE 时由温控算法决定; 覆盖期间不参与 PID 学习
#define TEC_OUT_OVERRIDE_NONE ((int16_t)-1)
extern volatile int16_t s_tecOutOverride;
// ***************************************************************************
#ifdef __cplusplus
}
#endif
#endif








