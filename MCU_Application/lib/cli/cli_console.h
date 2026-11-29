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
#define CLI_INPUT_MAX_LEN 120

// 控制台任务入口(在 freertos.c 中经 osThreadNew 创建)
void StartCliTask(void *argument);

// 注册 CLI 命令并登记命令名(供控制台 Tab 补全), 语义与 FreeRTOS_CLIRegisterCommand
// 一致; 通用命令与板级命令一律经本函数注册, 否则该命令无法被 Tab 补全
void CliRegisterCommand(const CLI_Command_Definition_t *const pxCommandToRegister);

#ifdef __cplusplus
}
#endif
#endif // __CLI_CONSOLE_H__
