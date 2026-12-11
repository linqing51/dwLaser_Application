// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
// tempCtlParam.h - 温控/PID 参数表(板级作用域)
// 职责: 统一"有哪些温控参数、缺省怎么兜底"的契约。公共代码(MainApp / sPlcPort)
//       只允许引用本文件的 CONFIG_TEMP_CTL_* 名, 不得再出现 4095、250、5.0~60.0℃
//       之类的板级常量 —— 不同板的执行器增益/量程/传感器/节拍本来就不同。
// 规则:
//   1) 在用板必须在自己 config/<板>/BoardConfig.h 里声明 CONFIG_TEMP_CTL_TUNED 1,
//      并给全 §1 的一组参数(整组重标定, 禁止复制别板数值);
//   2) 旧板(6M3S_JL_FC / LYPE_2V0_M450)未声明, 走 §2 兼容默认, 与历史行为一致;
//   3) lib/nn_pid.c 的默认值只是"库的初始值", 任何在用板都不得依赖它作为整定值。
#ifndef __TEMPCTLPARAM_H__
#define __TEMPCTLPARAM_H__

#if defined(CONFIG_TEMP_CTL_TUNED) && (CONFIG_TEMP_CTL_TUNED == 1)
// ---- §1 板级参数表: 只做完整性自检, 数值由 config/<板>/BoardConfig.h 给出 ----
#ifndef CONFIG_TEMP_CTL_HW_DAC
#error "board temp table: CONFIG_TEMP_CTL_HW_DAC missing (1=HW DAC, 0=SW PWM)"
#endif
#ifndef CONFIG_TEMP_CTL_OUT_MAX
#error "board temp table: CONFIG_TEMP_CTL_OUT_MAX missing (actuator full scale counts)"
#endif
#ifndef CONFIG_TEMP_CTL_PREDICT_S10
#error "board temp table: CONFIG_TEMP_CTL_PREDICT_S10 missing (0=no prediction)"
#endif
#ifndef CONFIG_TEMP_CTL_PERIOD_MS
#error "board temp table: CONFIG_TEMP_CTL_PERIOD_MS missing (control period)"
#endif
#ifndef CONFIG_TEMP_CTL_TARGET_MIN10
#error "board temp table: CONFIG_TEMP_CTL_TARGET_MIN10 missing (setpoint low, x0.1C)"
#endif
#ifndef CONFIG_TEMP_CTL_TARGET_MAX10
#error "board temp table: CONFIG_TEMP_CTL_TARGET_MAX10 missing (setpoint high, x0.1C)"
#endif
#else
// ---- §2 旧板兼容默认: 软件 PWM 执行器、无预测、经典 PID, 与历史行为一致 ----
#define CONFIG_TEMP_CTL_HW_DAC               0
#define CONFIG_TEMP_CTL_OUT_MIN              0
#define CONFIG_TEMP_CTL_OUT_MAX              4095
#define CONFIG_TEMP_CTL_PREDICT_S10          0
#define CONFIG_TEMP_CTL_PERIOD_MS            250
#define CONFIG_TEMP_CTL_TARGET_MIN10         50
#define CONFIG_TEMP_CTL_TARGET_MAX10         600
#define CONFIG_TEMP_CTL_CLASSIC_KP           0.21f
#define CONFIG_TEMP_CTL_CLASSIC_KI           0.0046f
#define CONFIG_TEMP_CTL_CLASSIC_KD           0.57f
#endif

// ---- 公共兜底(板级未给的次要项) ----
#ifndef CONFIG_TEMP_CTL_OUT_MIN
#define CONFIG_TEMP_CTL_OUT_MIN              0
#endif
#ifndef CONFIG_TEMP_CTL_CLASSIC_KP
#define CONFIG_TEMP_CTL_CLASSIC_KP           0.21f
#endif
#ifndef CONFIG_TEMP_CTL_CLASSIC_KI
#define CONFIG_TEMP_CTL_CLASSIC_KI           0.0046f
#endif
#ifndef CONFIG_TEMP_CTL_CLASSIC_KD
#define CONFIG_TEMP_CTL_CLASSIC_KD           0.57f
#endif
// HMI 操作员可设的二极管温度范围(x0.1C): 比 CLI 台架范围窄, 默认沿用历史值 15.0~40.0℃
#ifndef CONFIG_TEMP_CTL_HMI_SET_MIN10
#define CONFIG_TEMP_CTL_HMI_SET_MIN10        150
#endif
#ifndef CONFIG_TEMP_CTL_HMI_SET_MAX10
#define CONFIG_TEMP_CTL_HMI_SET_MAX10        400
#endif

// ---- NN-PID 整定值: 只有启用 NN 的板必须给全 ----
#if (CONFIG_USING_NN_PID == 1)
#ifndef CONFIG_TEMP_CTL_K_MILLI
#error "NN-PID enabled but CONFIG_TEMP_CTL_K_MILLI missing (lib default is not a tuning)"
#endif
#ifndef CONFIG_TEMP_CTL_ETA1_MILLI
#error "NN-PID enabled but CONFIG_TEMP_CTL_ETA1_MILLI missing"
#endif
#ifndef CONFIG_TEMP_CTL_ETA2_MILLI
#error "NN-PID enabled but CONFIG_TEMP_CTL_ETA2_MILLI missing"
#endif
#ifndef CONFIG_TEMP_CTL_ETA3_MILLI
#error "NN-PID enabled but CONFIG_TEMP_CTL_ETA3_MILLI missing"
#endif
#ifndef CONFIG_TEMP_CTL_DEADBAND_MILLI
#error "NN-PID enabled but CONFIG_TEMP_CTL_DEADBAND_MILLI missing"
#endif
#endif

// ---- 参数自检: 防止贴表时写反/写漏 ----
#if (CONFIG_TEMP_CTL_OUT_MAX <= CONFIG_TEMP_CTL_OUT_MIN)
#error "temp table: OUT_MAX must be greater than OUT_MIN"
#endif
#if (CONFIG_TEMP_CTL_TARGET_MAX10 <= CONFIG_TEMP_CTL_TARGET_MIN10)
#error "temp table: TARGET_MAX10 must be greater than TARGET_MIN10"
#endif

#endif // __TEMPCTLPARAM_H__
