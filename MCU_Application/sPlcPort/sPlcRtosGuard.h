// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcRtosGuard.h - RTOS 栈/堆交付值的单一事实源 + 编译期漂移拦截
//
// 背景(CubeMX 重置问题):
//   CubeMX 每次 GENERATE 都会用 .ioc 里的值重写 Core/Inc/FreeRTOSConfig.h、
//   Core/Src/freertos.c 的任务属性, 用 ST 模板重写 USB_HOST/Target/usbh_conf.h,
//   把我们按实测水位调过的栈/堆全部冲回默认值(缩栈 = 溢出钩子触发停机, 医械场景
//   属于不可接受的静默降级)。
//
// 三道防线(从上游到下游):
//   ① .ioc 里已经写入交付值(tools/rtos_guard.ps1 校验), 正常 GENERATE 出来的就是对的;
//   ② 本文件用 #error 在编译期拦截: 只要生成文件里的值与本文件不符, 构建立刻失败,
//      不会出现"烧进去才发现栈小了";
//   ③ tools/rtos_guard.ps1 在每次构建前复核(含 .ioc/freertos.c/usbh_conf.h 这些
//      #error 拦不到的地方), -Fix 按本文件的数值就地恢复。
//
// 维护规则: 改栈/堆只能改这里 + 同步 .ioc, 然后跑 tools/rtos_guard.ps1 -Fix 落地到
//           生成文件; 不要直接手改生成文件(.ioc 不跟着变, 下次 GENERATE 又会冲掉)。
// 包含前置: 本文件只查宏, 不含任何头文件, 调用方须已 #include "FreeRTOS.h"。
#ifndef __SPLC_RTOS_GUARD_H__
#define __SPLC_RTOS_GUARD_H__
#ifdef __cplusplus
extern "C" {
#endif

// ---- 交付值(单位: 堆/字节, 栈/字; 数值来自上板实测水位, 见 AI_RULES 第 23/24 章) ----
#define RTOS_GUARD_HEAP_BYTES               38912U // FreeRTOSConfig.h: configTOTAL_HEAP_SIZE
#define RTOS_GUARD_MINIMAL_STACK_W          256U // configMINIMAL_STACK_SIZE(IDLE 等)
#define RTOS_GUARD_TIMER_STACK_W            256U // configTIMER_TASK_STACK_DEPTH(Tmr Svc)
#define RTOS_GUARD_MAX_TASK_NAME_LEN        16U // configMAX_TASK_NAME_LEN
#define RTOS_GUARD_CHECK_OVERFLOW           2 // configCHECK_FOR_STACK_OVERFLOW(必须开)
#define RTOS_GUARD_STACK_W_DEFAULT          256U // freertos.c: defaultTask_attributes
#define RTOS_GUARD_STACK_W_MAINAPP          6144U // freertos.c: mainAppTask_attributes
#define RTOS_GUARD_STACK_W_CLI              1024U // freertos.c: cliTask_attributes
#define RTOS_GUARD_USBH_STACK_BYTES         1024U // usbh_conf.h: USBH_PROCESS_STACK_SIZE(字节)

// ---- 编译期拦截 ------------------------------------------------------------
// 注意: configTOTAL_HEAP_SIZE/configMINIMAL_STACK_SIZE 在 FreeRTOSConfig.h 里带强制类型转换
//       (((size_t)x) / ((uint16_t)x)), 不能进 #if 表达式(预处理器不认 C 强制转换),
//       所以"数值"用"条件不成立则数组长度为负"的编译期断言(AC5 无 _Static_assert),
//       报错形如 "error: #18: expected a ..." 之外的 "array size ... is negative"
//       —— 断言名 rtos_guard_<项>_ok 直接指明是哪一项漂了。
//       宏缺失仍用 #error 给出可读提示(缺宏 = 生成文件被整体替换, 必须先跑守卫脚本)。
#ifndef configTOTAL_HEAP_SIZE
#error "configTOTAL_HEAP_SIZE missing: FreeRTOSConfig.h was regenerated or replaced (run tools/rtos_guard.ps1 -Fix)"
#endif
#ifndef configMINIMAL_STACK_SIZE
#error "configMINIMAL_STACK_SIZE missing: FreeRTOSConfig.h was regenerated or replaced (run tools/rtos_guard.ps1 -Fix)"
#endif
#ifndef configMAX_TASK_NAME_LEN
#error "configMAX_TASK_NAME_LEN missing: FreeRTOSConfig.h was regenerated or replaced (run tools/rtos_guard.ps1 -Fix)"
#endif
#ifndef configCHECK_FOR_STACK_OVERFLOW
#error "configCHECK_FOR_STACK_OVERFLOW missing: stack overflow detection must stay on (run tools/rtos_guard.ps1 -Fix)"
#endif
#if (configUSE_TIMERS == 1)
#ifndef configTIMER_TASK_STACK_DEPTH
#error "configTIMER_TASK_STACK_DEPTH missing: FreeRTOSConfig.h was regenerated or replaced (run tools/rtos_guard.ps1 -Fix)"
#endif
#endif

#define RTOS_GUARD_ASSERT(cond, tag) typedef char rtos_guard_##tag[(cond) ? 1 : -1]

RTOS_GUARD_ASSERT((configTOTAL_HEAP_SIZE == RTOS_GUARD_HEAP_BYTES), heap_bytes);// 期望 configTOTAL_HEAP_SIZE = 38912 字节
RTOS_GUARD_ASSERT((configMINIMAL_STACK_SIZE == RTOS_GUARD_MINIMAL_STACK_W), minimal_stack);// 期望 configMINIMAL_STACK_SIZE = 256 字
RTOS_GUARD_ASSERT((configMAX_TASK_NAME_LEN == RTOS_GUARD_MAX_TASK_NAME_LEN), name_len);// 期望 configMAX_TASK_NAME_LEN = 16
RTOS_GUARD_ASSERT((configCHECK_FOR_STACK_OVERFLOW == RTOS_GUARD_CHECK_OVERFLOW), check_overflow);// 期望 configCHECK_FOR_STACK_OVERFLOW = 2
#if (configUSE_TIMERS == 1)
RTOS_GUARD_ASSERT((configTIMER_TASK_STACK_DEPTH == RTOS_GUARD_TIMER_STACK_W), timer_stack);// 期望 configTIMER_TASK_STACK_DEPTH = 256 字
#endif

#ifdef __cplusplus
}
#endif
#endif // __SPLC_RTOS_GUARD_H__
