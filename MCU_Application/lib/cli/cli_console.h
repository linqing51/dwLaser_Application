#ifndef __CLI_CONSOLE_H__
#define __CLI_CONSOLE_H__
#ifdef __cplusplus
extern "C" {
#endif
// cli_console.h - FreeRTOS+CLI 控制台(board 无关): 经 cliPort 抽象接口取字符,
// 行编辑(上下键历史/Tab 补全)在 cli_console.c 实现, 不直接依赖硬件
#include "FreeRTOS.h"
#include "FreeRTOS_CLI.h"
// 命令行最大长度(含回车结束符)
#define CLI_INPUT_MAX_LEN        120

// 控制台任务入口(在 freertos.c 中经 osThreadNew 创建)
void StartCliTask(void *argument);

// 注册 CLI 命令并登记命令名(供控制台 Tab 补全), 语义与 FreeRTOS_CLIRegisterCommand
// 一致; 通用命令与板级命令一律经本函数注册, 否则该命令无法被 Tab 补全
void CliRegisterCommand(const CLI_Command_Definition_t *const pxCommandToRegister);

// ---- 长命令协作式中断 ------------------------------------------------------
// 命令在 cliTask 内同步执行, 执行期间控制台不读串口, 因此长命令(监控/测试/大数据遍历)
// 必须自己在循环里调 CliAbortCheck() 轮询取消键: Ctrl+C(0x03)/Ctrl+X(0x18)/Ctrl+Z(0x1A)。
// 返回 1 表示已请求中断, 命令应尽快返回; 返回后控制台照常打印提示符。
uint8_t CliAbortCheck(void);
// 取一个待处理按键(非阻塞), 无按键返回 -1; 监控类界面用它识别 'q' 等退出键
int CliKeyPoll(void);
// 清除中断标志(控制台在每条命令执行前清一次)
void CliAbortClear(void);
// 查询中断标志(不清除), 供命令判断是否需要打印中断原因
uint8_t CliAbortRequested(void);

#ifdef __cplusplus
}
#endif
#endif // __CLI_CONSOLE_H__
