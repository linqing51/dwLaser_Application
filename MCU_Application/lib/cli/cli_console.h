#ifndef __CLI_CONSOLE_H__
#define __CLI_CONSOLE_H__
#ifdef __cplusplus
extern "C" {
#endif
// FreeRTOS+CLI 控制台任务(board 无关): 经 cliPort 抽象接口取字符, 不直接依赖硬件
// 命令行最大长度(含回车结束符)
#define CLI_INPUT_MAX_LEN 120

// 控制台任务入口(在 freertos.c 中经 osThreadNew 创建)
void StartCliTask(void *argument);

#ifdef __cplusplus
}
#endif
#endif // __CLI_CONSOLE_H__
