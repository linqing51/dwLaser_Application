// cli_console.c - FreeRTOS+CLI 控制台任务(board 无关)
// 职责: 行编辑、回显、调用 FreeRTOS_CLIProcessCommand 解释并输出
// 字符来源经 cliPort 抽象接口(CliPortGetChar 阻塞), 输出经统一终端 term, 不直接操作硬件
#include "cli_console.h"
#include "cliPort.h"
#include "FreeRTOS.h"
#include "FreeRTOS_CLI.h"
#include "cmd_fun.h"
#include "term.h"
#include <string.h>

// 控制台彩色提示符(相邻字符串拼接, DUMB 模式下颜色宏自动为空)
#define CLI_PROMPT                     TERM_CYAN_STR "dwLaser:> " TERM_RESET_STR

void StartCliTask(void *argument){
  char cRxedChar;
  char pcInputString[CLI_INPUT_MAX_LEN];
  size_t uxInputStringLength = 0;
  BaseType_t xMoreDataToFollow;

  (void)argument;

  // 注册通用命令(见 cmd_fun.c)
  CMD_Init();

  // 初始化板级移植(队列、板级命令、中断接收, 见各板 sPlcCli.c)
  CliPortInit();

  term_printf(TERM_GREEN_STR "\r\nFreeRTOS+CLI console ready. Type 'help' for command list.\r\n" TERM_RESET_STR);
  term_printf(CLI_PROMPT);

  for(;;){
    // 无字符时在 port 层阻塞, 任务挂起不占 CPU
    cRxedChar = CliPortGetChar();

    if((cRxedChar == '\r') || (cRxedChar == '\n')){
      // 回车: 若有内容则执行命令行
      if(uxInputStringLength > 0){
        pcInputString[uxInputStringLength] = 0;
        uxInputStringLength = 0;
        term_printf("\r\n");
        do{
          // 解释命令, 输出写入 CLI 共享输出缓冲
          xMoreDataToFollow = FreeRTOS_CLIProcessCommand(
                                  pcInputString,
                                  FreeRTOS_CLIGetOutputBuffer(),
                                  configCOMMAND_INT_MAX_OUTPUT_SIZE);
          term_write(FreeRTOS_CLIGetOutputBuffer(),
                     strlen(FreeRTOS_CLIGetOutputBuffer()));
        }while(xMoreDataToFollow != pdFALSE);
      }
      // 换行并重新显示彩色提示符
      term_printf("\r\n");
      term_printf(CLI_PROMPT);
    }
    else if((cRxedChar == '\b') || (cRxedChar == 0x7F)){
      // 退格/删除
      if(uxInputStringLength > 0){
        uxInputStringLength--;
        term_printf("\b \b");
      }
    }
    else if(uxInputStringLength < (CLI_INPUT_MAX_LEN - 1)){
      // 普通字符: 入行缓冲并回显
      pcInputString[uxInputStringLength++] = cRxedChar;
      term_putc(cRxedChar);
    }
  }
}
