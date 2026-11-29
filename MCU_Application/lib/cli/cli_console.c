// cli_console.c - FreeRTOS+CLI 控制台任务(board 无关)
// 职责: 行编辑(上下方向键翻阅历史、Tab 补全命令名)、回显、调用
// FreeRTOS_CLIProcessCommand 解释并输出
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

// ESC 转义序列解析状态(方向键以 ESC 引导, 必须整条消费, 否则残留字节会混入命令行)
typedef enum {
  ESC_STATE_NONE = 0, // 不在转义序列中
  ESC_STATE_ESC,      // 已收到 ESC, 等待 CSI 引导符 '[' 或 'O'
  ESC_STATE_CSI       // 已收到 CSI, 等待终结字节(0x40-0x7E)
} escState_t;

// ---- 命令名登记表(Tab 补全用) ---------------------------------------------
// help 由官方 FreeRTOS_CLI.c 内部注册, 不经 CliRegisterCommand, 故单独列出
static const char *const s_builtinCmdNames[] = {"help"};
// 通用命令与板级命令注册时登记的命令名
static const char *s_cmdNames[CONFIG_CLI_CMD_TABLE_SIZE];
static size_t s_cmdNameCount = 0;

// ---- 命令行历史(上下方向键翻阅) ------------------------------------------
static char s_history[CONFIG_CLI_HISTORY_DEPTH][CLI_INPUT_MAX_LEN];
static size_t s_historyCount = 0;        // 已保存条数, s_history[0] 为最旧
static size_t s_browseIndex = 0;         // 浏览位置, 等于 s_historyCount 表示在编辑新行
static char s_draft[CLI_INPUT_MAX_LEN];  // 翻阅历史期间暂存的未提交输入

// 重画当前命令行: 回到行首、擦除到行尾、重打提示符与缓冲, 再用退格把光标退回原位
static void prv_redrawLine(const char *line, size_t len, size_t cursor){
  static const char head[] = "\r" TERM_CLEAR_LINE_STR;
  char buf[sizeof(head) + sizeof(CLI_PROMPT) + (2 * CLI_INPUT_MAX_LEN)];
  size_t promptLen = strlen(CLI_PROMPT);
  size_t n = 0;

  if(len > (CLI_INPUT_MAX_LEN - 1)){
    len = CLI_INPUT_MAX_LEN - 1;
  }
  if(cursor > len){
    cursor = len;
  }
  memcpy(buf + n, head, sizeof(head) - 1);
  n += sizeof(head) - 1;
  memcpy(buf + n, CLI_PROMPT, promptLen);
  n += promptLen;
  memcpy(buf + n, line, len);
  n += len;
  while(len > cursor){
    buf[n++] = '\b';
    cursor++;
  }
  term_write(buf, n);
}

// 命令名总数(内建 + 登记)
static size_t prv_cmdTotal(void){
  return (sizeof(s_builtinCmdNames) / sizeof(s_builtinCmdNames[0])) + s_cmdNameCount;
}

// 按下标取命令名, 越界返回 NULL
static const char *prv_cmdNameAt(size_t index){
  size_t builtinCount = sizeof(s_builtinCmdNames) / sizeof(s_builtinCmdNames[0]);

  if(index < builtinCount){
    return s_builtinCmdNames[index];
  }
  index -= builtinCount;
  if(index < s_cmdNameCount){
    return s_cmdNames[index];
  }
  return NULL;
}

// 列出与已输入前缀匹配的全部命令(黄字着色后复位), 输出结束回到下一行行首
static void prv_listCommands(const char *prefix, size_t prefixLen){
  size_t total = prv_cmdTotal();
  size_t i;

  term_write("\r\n", 2);
  term_color_set(TERM_COLOR_YELLOW);
  for(i = 0; i < total; i++){
    const char *name = prv_cmdNameAt(i);

    if((name != NULL) && (strncmp(name, prefix, prefixLen) == 0)){
      term_write(name, strlen(name));
      term_write("  ", 2);
    }
  }
  term_reset();
  term_write("\r\n", 2);
}

// Tab 补全命令名(只补第一个词, 参数不补): 唯一匹配补全命令并加空格;
// 多个匹配补到公共前缀, 已无公共前缀可补时列出全部候选
static void prv_completeCommand(char *line, size_t *len, size_t *cursor){
  char common[CLI_INPUT_MAX_LEN];
  size_t prefixLen = *cursor;
  size_t commonLen = 0;
  size_t matchCount = 0;
  size_t total = prv_cmdTotal();
  size_t i;

  if(*cursor != *len){
    return; // 光标不在行尾, 无法确定待补全的词
  }
  for(i = 0; i < prefixLen; i++){
    if(line[i] == ' '){
      return; // 已输入参数, 不支持参数补全
    }
  }

  for(i = 0; i < total; i++){
    const char *name = prv_cmdNameAt(i);

    if((name == NULL) || (strlen(name) >= CLI_INPUT_MAX_LEN) ||
       (strncmp(name, line, prefixLen) != 0)){
      continue;
    }
    matchCount++;
    if(matchCount == 1U){
      commonLen = strlen(name);
      memcpy(common, name, commonLen + 1);
    }
    else{
      size_t keep = 0;

      while((keep < commonLen) && (common[keep] == name[keep])){
        keep++;
      }
      commonLen = keep;
      common[commonLen] = 0;
    }
  }

  if(matchCount == 0U){
    return; // 无匹配: 不做任何改动
  }

  if(commonLen > prefixLen){
    memcpy(line, common, commonLen);
    line[commonLen] = 0;
    *len = commonLen;
    if((matchCount == 1U) && ((commonLen + 1U) < CLI_INPUT_MAX_LEN)){
      line[commonLen] = ' ';
      line[commonLen + 1U] = 0;
      *len = commonLen + 1U;
    }
    *cursor = *len;
  }
  else if((matchCount == 1U) && ((*len + 1U) < CLI_INPUT_MAX_LEN)){
    // 命令已完整输入且唯一: 只补一个空格, 便于接着输入参数
    line[*len] = ' ';
    line[*len + 1U] = 0;
    (*len)++;
    *cursor = *len;
  }
  else{
    // 前缀已确定, 再按 Tab 列出候选(空行按 Tab 即列出全部命令)
    prv_listCommands(line, prefixLen);
  }
  prv_redrawLine(line, *len, *cursor);
}

// 命令入历史: 全空白行不入列, 与最近一条重复不入列, 超出深度丢弃最旧一条
static void prv_pushHistory(const char *line, size_t len){
  size_t i;

  if(len > (CLI_INPUT_MAX_LEN - 1)){
    len = CLI_INPUT_MAX_LEN - 1;
  }
  for(i = 0; i < len; i++){
    if(line[i] != ' '){
      break;
    }
  }
  if(i >= len){
    return;
  }
  if((s_historyCount > 0U) && (strcmp(s_history[s_historyCount - 1U], line) == 0)){
    return;
  }
  if(s_historyCount >= (size_t)CONFIG_CLI_HISTORY_DEPTH){
    memmove(&s_history[0][0], &s_history[1][0],
            ((size_t)CONFIG_CLI_HISTORY_DEPTH - 1U) * CLI_INPUT_MAX_LEN);
    s_historyCount = (size_t)CONFIG_CLI_HISTORY_DEPTH - 1U;
  }
  memcpy(s_history[s_historyCount], line, len);
  s_history[s_historyCount][len] = 0;
  s_historyCount++;
}

// 方向键翻阅历史: older 非 0 取更旧一条; 离开新行前暂存当前输入, 翻回新行时恢复
static void prv_recallHistory(uint8_t older, char *line, size_t *len, size_t *cursor){
  size_t index = s_browseIndex;

  if(older != 0U){
    if(index == 0U){
      return; // 已是最旧一条
    }
    if(index == s_historyCount){
      memcpy(s_draft, line, *len + 1U);
    }
    index--;
  }
  else{
    if(index >= s_historyCount){
      return; // 已是最新一条
    }
    index++;
  }
  s_browseIndex = index;
  if(index == s_historyCount){
    strcpy(line, s_draft);
  }
  else{
    strcpy(line, s_history[index]);
  }
  *len = strlen(line);
  *cursor = *len;
  prv_redrawLine(line, *len, *cursor);
}

// 处理已收齐的 CSI 序列: A/B/C/D 为上下左右方向键, 其余序列(PageUp/Home 等)忽略
static void prv_handleCsi(uint8_t final, char *line, size_t *len, size_t *cursor){
  switch(final){
    case 'A':
      prv_recallHistory(1U, line, len, cursor);
      break;
    case 'B':
      prv_recallHistory(0U, line, len, cursor);
      break;
    case 'C':
      if(*cursor < *len){
        term_putc(line[*cursor]); // 回显光标处已有字符, 等效光标右移一列
        (*cursor)++;
      }
      break;
    case 'D':
      if(*cursor > 0U){
        (*cursor)--;
        term_putc('\b');
      }
      break;
    default:
      break;
  }
}

void CliRegisterCommand(const CLI_Command_Definition_t *const pxCommandToRegister){
  if(pxCommandToRegister == NULL){
    return;
  }
  if(s_cmdNameCount < (size_t)CONFIG_CLI_CMD_TABLE_SIZE){
    s_cmdNames[s_cmdNameCount++] = pxCommandToRegister->pcCommand;
  }
  (void)FreeRTOS_CLIRegisterCommand(pxCommandToRegister);
}

void StartCliTask(void *argument){
  char cRxedChar;
  char pcInputString[CLI_INPUT_MAX_LEN];
  size_t uxInputStringLength = 0;
  size_t uxCursorPos = 0;
  escState_t eEscState = ESC_STATE_NONE;
  BaseType_t xMoreDataToFollow;

  (void)argument;

  // 注册通用命令(见 cmd_fun.c)
  CMD_Init();

  // 初始化板级移植(队列、板级命令、中断接收, 见各板 sPlcCli.c)
  CliPortInit();

  pcInputString[0] = 0;

  term_printf(TERM_GREEN_STR "\r\nFreeRTOS+CLI console ready. Type 'help' for command list,"
                " press Tab to complete, Up/Down to recall history.\r\n" TERM_RESET_STR);
  term_printf(CLI_PROMPT);

  for(;;){
    // 无字符时在 port 层阻塞, 任务挂起不占 CPU
    cRxedChar = CliPortGetChar();

    // 转义序列续字节: 整条消费, 不允许落入命令行
    if(eEscState != ESC_STATE_NONE){
      if(eEscState == ESC_STATE_ESC){
        eEscState = ((cRxedChar == '[') || (cRxedChar == 'O')) ? ESC_STATE_CSI : ESC_STATE_NONE;
      }
      else if(((uint8_t)cRxedChar >= 0x40U) && ((uint8_t)cRxedChar <= 0x7EU)){
        eEscState = ESC_STATE_NONE;
        prv_handleCsi((uint8_t)cRxedChar, pcInputString, &uxInputStringLength, &uxCursorPos);
      }
      continue;
    }

    if((cRxedChar == '\r') || (cRxedChar == '\n')){
      // 回车: 若有内容则入历史并执行命令行
      if(uxInputStringLength > 0){
        pcInputString[uxInputStringLength] = 0;
        prv_pushHistory(pcInputString, uxInputStringLength);
        uxInputStringLength = 0;
        uxCursorPos = 0;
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
      // 换行并重新显示彩色提示符, 历史浏览位置回到新行
      pcInputString[0] = 0;
      s_browseIndex = s_historyCount;
      s_draft[0] = 0;
      term_printf("\r\n");
      term_printf(CLI_PROMPT);
    }
    else if((cRxedChar == '\b') || (cRxedChar == 0x7F)){
      // 退格/删除: 删除光标前一个字符并重画
      if(uxCursorPos > 0U){
        memmove(pcInputString + uxCursorPos - 1U, pcInputString + uxCursorPos,
                uxInputStringLength - uxCursorPos);
        uxCursorPos--;
        uxInputStringLength--;
        pcInputString[uxInputStringLength] = 0;
        prv_redrawLine(pcInputString, uxInputStringLength, uxCursorPos);
      }
    }
    else if(cRxedChar == '\t'){
      // Tab: 补全命令名
      prv_completeCommand(pcInputString, &uxInputStringLength, &uxCursorPos);
    }
    else if(cRxedChar == '\033'){
      // 方向键等转义序列起始, 后续字节由上方状态机消费
      eEscState = ESC_STATE_ESC;
    }
    else if(((uint8_t)cRxedChar >= 0x20U) && (uxInputStringLength < (CLI_INPUT_MAX_LEN - 1))){
      // 可打印字符: 在光标处入行缓冲并回显(行尾直接回显, 行中插入整行重画)
      if(uxCursorPos == uxInputStringLength){
        pcInputString[uxInputStringLength++] = cRxedChar;
        pcInputString[uxInputStringLength] = 0;
        term_putc(cRxedChar);
      }
      else{
        memmove(pcInputString + uxCursorPos + 1U, pcInputString + uxCursorPos,
                uxInputStringLength - uxCursorPos);
        pcInputString[uxCursorPos] = cRxedChar;
        uxCursorPos++;
        uxInputStringLength++;
        pcInputString[uxInputStringLength] = 0;
        prv_redrawLine(pcInputString, uxInputStringLength, uxCursorPos);
      }
    }
  }
}
