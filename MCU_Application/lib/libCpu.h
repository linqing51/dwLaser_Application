// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#ifndef __LIBCPU_H__
#define __LIBCPU_H__
// ***************************************************************************
#ifdef __cplusplus
extern "C" {
#endif
// ***************************************************************************
#include "stdio.h"
// 按具体型号宏探测系列(工程编译选项定义); 若HAL未定义系列宏则在此补齐
#if defined(STM32F100xB)  || defined(STM32F100xE)  || defined(STM32F101x6) || \
    defined(STM32F101xB)  || defined(STM32F101xE)  || defined(STM32F101xG) || \
    defined(STM32F102x6)  || defined(STM32F102xB)  || defined(STM32F103x6) || \
    defined(STM32F103xB)  || defined(STM32F103xE)  || defined(STM32F103xG) || \
    defined(STM32F105xC)  || defined(STM32F107xC)
  #include "stm32f1xx_hal.h"
  #ifndef STM32F1xx
    #define STM32F1xx
  #endif
#elif defined(STM32F405xx) || defined(STM32F415xx) || defined(STM32F407xx) || defined(STM32F417xx) || \
      defined(STM32F427xx) || defined(STM32F437xx) || defined(STM32F429xx) || defined(STM32F439xx) || \
      defined(STM32F401xC) || defined(STM32F401xE) || defined(STM32F410Tx) || defined(STM32F410Cx) || \
      defined(STM32F410Rx) || defined(STM32F411xE) || defined(STM32F446xx) || defined(STM32F469xx) || \
      defined(STM32F479xx) || defined(STM32F412Cx) || defined(STM32F412Zx) || defined(STM32F412Rx) || \
      defined(STM32F412Vx) || defined(STM32F413xx) || defined(STM32F423xx)
  #include "stm32f4xx_hal.h"
  #ifndef STM32F4xx
    #define STM32F4xx
  #endif
#endif
#include "..\config\myConfig.h"
#include "flash_if.h"
#include "libcrc.h"
// ***************************************************************************
extern uint32_t UniqueId[3];//处理器序列号
// ***************************************************************************
extern uint16_t cpuGetFlashSize(void);
extern void readStm32UniqueID(void);
// 软件延时的唯一实现(AI_RULES 第 22 章): 忙等精确延时, 可在任务/中断上下文调用。
 // 计时基于 DWT CYCCNT + SystemCoreClock, 不含系列相关代码; 新系列只需在本头文件
 // 的系列探测段补一条 HAL 包含, 延时算法无需改动。
 // 需要让出 CPU 的任务级延时不走这里, 用 vTaskDelay(); 也不要再用 HAL_Delay()。
// 中断屏蔽原语(AI_RULES 第 20 章第 13 条): 两种粒度分开, 禁止在业务代码里随手用 PRIMASK。
 //  sPlcIrqLockAll/UnlockAll: PRIMASK=1, 屏蔽全部可屏蔽中断——**含 prio0 的 TIM7 激光时基**,
 //    只允许 boot 更新/Flash 编程这类"本来就不发射激光"的路径使用, 必须成对恢复调用前的 PRIMASK。
 //  sPlcIrqLockLow/UnlockLow: BASEPRI=configMAX_SYSCALL_INTERRUPT_PRIORITY(5), 只屏蔽 prio>=5 的
 //    HMI/USB/CLI 中断, prio 0..4(激光/sPLC/ADC) 照常抢占。任务间共享数据的临界区默认用这个。
extern uint32_t sPlcIrqLockAll(void);
extern void sPlcIrqUnlockAll(uint32_t state);
extern uint32_t sPlcIrqLockLow(void);
extern void sPlcIrqUnlockLow(uint32_t state);
extern void softDelayMs(uint32_t ms);//软件延时(毫秒)
extern void softDelayUs(uint32_t us);//软件延时(微秒)
extern uint8_t softDelayDwtAvailable(void);//1=DWT 周期计数可用(精确分支)
extern volatile uint32_t softDelayLastCycles;//最近一次 softDelayUs 的目标周期数, 供 CLI 的 delay_test 对照
extern void tickCheckTask(void);//TICK 检测程序
extern void morseCodeDiag(uint8_t diag);//蜂鸣器诊断声音 摩尔斯电码
// ***************************************************************************
#ifdef __cplusplus
}
#endif
#endif



