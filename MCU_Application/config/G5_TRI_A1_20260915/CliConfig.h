// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// CliConfig.h - G5_TRI_A1_20260915 板级 FreeRTOS+CLI 全局配置
// 本文件集中 CLI 库所需的全局配置, 经 FreeRTOSConfig.h USER CODE 区引入,
// 官方 FreeRTOS_CLI.c/.h 保持原样不改动
#ifndef __CLICONFIG_H__
#define __CLICONFIG_H__
#include <stdint.h>

// FreeRTOS+CLI 命令输出共享缓冲长度(库内 cOutputBuffer 与命令处理长度参数使用)
// system_info 采用多段输出(每段小于 1024B), 不扩大共享缓冲
#define configCOMMAND_INT_MAX_OUTPUT_SIZE               1024

// 启用 query-heap 命令(依赖 xPortGetFreeHeapSize/xPortGetMinimumEverFreeHeapSize)
#define configINCLUDE_QUERY_HEAP_COMMAND                1

// 启用 run-time-stats 命令(运行时间统计时钟由 port 层 TIM2 提供, 20kHz)
#define configGENERATE_RUN_TIME_STATS                   1

// 启用 trace 命令(本工程未集成 Percepio, port 层提供状态桩, 见 sPlcCli.c)
#define configINCLUDE_TRACE_RELATED_CLI_COMMANDS        1

// 命令行历史深度(控制台任务按上下方向键可翻阅的最近命令条数)
#define CONFIG_CLI_HISTORY_DEPTH                        8

// Tab 命令补全表容量(通用命令 + 板级命令总数上限, 超出的命令不参与补全)
// 2026-12-02: 病历区(rec_*)与 sPLC 寄存器(reg_*)调试命令入库后总量超过 32, 提升到 64
#define CONFIG_CLI_CMD_TABLE_SIZE                       64

// run-time-stats 统计时钟 port 函数(在 sPlcCli.c 实现)
void vCliPortInitRunTimeStatsTimer(void);
uint32_t ulCliPortGetRunTimeCounter(void);
#define portCONFIGURE_TIMER_FOR_RUN_TIME_STATS() vCliPortInitRunTimeStatsTimer()
#define portGET_RUN_TIME_COUNTER_VALUE() ulCliPortGetRunTimeCounter()

// trace 命令所需符号(Percepio 未集成, port 层提供明确状态实现)
void vTraceStart(void);
void vTraceStop(void);
void vTraceClear(void);

#endif // __CLICONFIG_H__
