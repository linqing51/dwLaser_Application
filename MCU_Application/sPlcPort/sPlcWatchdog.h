//----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
//----------------------------------------------------------------------------
#ifndef SPLC_WATCHDOG_H
#define SPLC_WATCHDOG_H

#include <stdint.h>

// 独立看门狗(IWDG)寄存器级自管理: 不经 STM32CubeMX 的 .ioc / MX_IWDG_Init,
// 也不打开 HAL_IWDG_MODULE_ENABLED, 直接操作 IWDG->KR/PR/RLR/SR。
// 是否启用由 NVRAM DM 区 DM_WATCHDOG_ENABLE(0=关 1=开) 决定; 固件任何构建类型都不自动开启,
// 唯一开关入口是诊断页按键 GDDC_PAGE_DIAGNOSIS_KEY_WATCHDOG, CLI watchdog 仅只读。
// IWDG 一旦启动只能靠复位停止: "关闭"只表示下次上电不再启动, 本次运行继续计数。
// 喂狗点: StartMainAppTask(MainApp.c) 主循环每轮一次; 长操作(引导区擦写/备份)在分块点补喂。

// 上电调用一次(在 NVRAM 载入之后, 由 sPlcInit 调用): 捕获复位原因并按 DM 配置决定是否启动
void sPlcWatchdogInit(void);

// 立即启动看门狗(重复调用无副作用); 参数取 CONFIG_WATCHDOG_PRESCALER / CONFIG_WATCHDOG_RELOAD
void sPlcWatchdogStart(void);

// 喂狗(未启动时直接返回, 可在长操作分块点、临界区内安全调用)
void sPlcWatchdogFeed(void);

// 配置项(DM 区持久值): 0=下次上电不启动 1=下次上电启动; 写配置即落盘, 重启后生效(当轮不启动也不停止);
// 返回 0=成功, 1=参数非法或本板无 DM_WATCHDOG_ENABLE
uint8_t sPlcWatchdogSetEnableCfg(uint8_t en);
uint8_t sPlcWatchdogGetEnableCfg(void);

// 运行状态查询(供 CLI/诊断页只读展示)
uint8_t sPlcWatchdogIsRunning(void);
uint32_t sPlcWatchdogTimeoutMs(void);
uint32_t sPlcWatchdogPrescaler(void);
uint32_t sPlcWatchdogReload(void);
uint32_t sPlcWatchdogFeedCount(void);
uint8_t sPlcWatchdogLastResetIwdg(void);

#endif
