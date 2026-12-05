// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// cli_console.c - FreeRTOS+CLI 控制台任务(board 无关)
// 职责: 行编辑(增量回显、光标移动、bash 风格快捷键、上下方向键历史、Tab 补全)、
//       调用 FreeRTOS_CLIProcessCommand 解释并输出
// 字符来源经 cliPort 抽象接口(CliPortGetChar 阻塞), 输出经统一终端 term, 不直接操作硬件
//
// 行编辑约定(对齐 bash 手感):
//   可打印字符   在光标处插入; 行尾直接回显, 行中只重画光标后尾部
//   Backspace    删除光标前一个字符
//   Delete       删除光标处字符(ESC[3~)
//   左/右方向键  移动光标(ESC[D / ESC[C)
//   Home / End   行首 / 行尾(ESC[H / ESC[F, ESC[1~ / ESC[4~)
//   Ctrl-A / E   行首 / 行尾; Ctrl-U 删至行首; Ctrl-K 删至行尾
//   Ctrl-W       删除光标前一个单词; Ctrl-L 清屏并重画; Ctrl-C 放弃当前行
//   上/下方向键  翻阅命令历史
#include "cli_console.h"
#include "cliPort.h"
#include "FreeRTOS.h"
#include "FreeRTOS_CLI.h"
#include "cmd_fun.h"
#include "cli_utf8.h"
#include "term.h"
#include <string.h>

// 控制台彩色提示符(相邻字符串拼接, DUMB 模式下颜色宏自动为空)
#define CLI_PROMPT TERM_CYAN_STR "dwLaser:> " TERM_RESET_STR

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

// 当前编辑行状态(文件级静态, 供异步日志钩子重画提示符时读取)
static char pcInputString[CLI_INPUT_MAX_LEN];
static size_t uxInputStringLength = 0;
static size_t uxCursorPos = 0;
static uint8_t ucPromptShown = 0; // 提示符正在显示(空闲等待输入)时置 1

static void prv_redrawLine(const char *line, size_t len, size_t cursor);

// 异步日志(其它任务 printf)换行后调用: 直接在当前新行重画提示符、当前输入与光标位置
// 对齐 bash 行为: 后台输出不会把用户正在输入的命令行冲掉
// 注意: 钩子由 term_putc 在换行后触发, 此时光标已在新行行首, 不能再额外输出换行
static void prv_asyncRepaint(void){
#if TERM_VT100_ENABLE
  if(ucPromptShown == 0U){
    return;
  }
  prv_redrawLine(pcInputString, uxInputStringLength, uxCursorPos);
#endif
}

// 全量重画: 回到行首、清到行尾、重打提示符与缓冲, 再用退格把光标退回原位
// 用于历史翻阅、Tab 补全与 DUMB 模式降级; 普通编辑走增量重画, 不闪提示符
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
  term_write(buf, n);
  // 按终端列宽回退(中文占 2 列, 不能按字节退格)
  term_cursor_back(cliUtf8Cols(line, len, cursor, len));
}

// 增量重画光标后的尾部: 输出 line[cursor..len), 清掉尾部残留, 再把光标退回原位
// 只动光标右侧, 不重打提示符, 避免每敲一个字符整行闪烁
static void prv_tailRedraw(const char *line, size_t len, size_t cursor){
#if TERM_VT100_ENABLE
  if(cursor < len){
    term_write(line + cursor, len - cursor);
  }
  term_clear_line();
  term_cursor_back(cliUtf8Cols(line, len, cursor, len));
#else
  prv_redrawLine(line, len, cursor);
#endif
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

// help 输出着色: 首行命令名绿色, 同一行的参数摘要黄色, 说明正文白色.
// 帮助串格式为 "\r\n<cmd> [参数]:\r\n <说明>\r\n..."(见各命令定义表), 按此逐行着色;
// 不符合该格式(空串或首行以空格开头)时原样输出, 不影响其它命令输出.
static void prv_helpWriteColored(const char *pcIn, size_t xLen){
  size_t i = 0;
  size_t nameBegin;
  size_t headEnd;
  size_t descEnd;

  // 前导空行原样输出, 保留命令块之间的分隔
  while((i < xLen) && ((pcIn[i] == '\r') || (pcIn[i] == '\n'))){
    i++;
  }

  if(i > 0U){
    term_write(pcIn, i);
  }
  if((i >= xLen) || (pcIn[i] == ' ')){
    // 以空格开头的块是说明正文(或长帮助串被输出缓冲截断后的续块), 统一白色
    term_color_set(TERM_COLOR_WHITE);
    term_write(pcIn + i, xLen - i);
    term_reset();
    return;
  }

  // 命令名: 到空格、冒号或行尾为止
  nameBegin = i;
  while((i < xLen) && (pcIn[i] != ' ') && (pcIn[i] != ':') &&
        (pcIn[i] != '\r') && (pcIn[i] != '\n')){
    i++;
  }
  term_color_set(TERM_COLOR_GREEN);
  term_write(pcIn + nameBegin, i - nameBegin);

  // 同一行余下内容(参数摘要与冒号)用黄色
  headEnd = i;
  while((headEnd < xLen) && (pcIn[headEnd] != '\r') && (pcIn[headEnd] != '\n')){
    headEnd++;
  }
  term_color_set(TERM_COLOR_YELLOW);
  term_write(pcIn + i, headEnd - i);

  // 说明正文白色; 尾部换行先攒着, 复位后再发, 避免 ESC[0m 落在行首
  descEnd = xLen;
  while((descEnd > headEnd) &&
        ((pcIn[descEnd - 1U] == '\r') || (pcIn[descEnd - 1U] == '\n'))){
    descEnd--;
  }
  term_color_set(TERM_COLOR_WHITE);
  term_write(pcIn + headEnd, descEnd - headEnd);
  term_reset();
  if(descEnd < xLen){
    term_write(pcIn + descEnd, xLen - descEnd);
  }
}

// 判断本行输入是否为不带参数的 help(只有 help 的输出是全部命令的帮助串)
static uint8_t prv_isHelpCommand(const char *pcLine){
  size_t i = 0;

  while(pcLine[i] == ' '){
    i++;
  }
  if(strncmp(pcLine + i, "help", 4) != 0){
    return 0U;
  }
  i += 4;
  while((pcLine[i] == ' ') || (pcLine[i] == '\t')){
    i++;
  }
  return (pcLine[i] == 0) ? 1U : 0U;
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

// ---- bash 风格行编辑 -----------------------------------------------------

// 行尾/行中插入一个完整 UTF-8 码点: 行尾直接回显; 行中右移后只重画尾部
static void prv_insertSeq(char *line, size_t *len, size_t *cursor,
                          const char *seq, size_t n){
  if((*len + n) >= CLI_INPUT_MAX_LEN){
    return;
  }
  if(*cursor == *len){
    memcpy(line + *len, seq, n);
    *len += n;
    *cursor += n;
    line[*len] = 0;
    term_write(seq, n);
    return;
  }
  memmove(line + *cursor + n, line + *cursor, *len - *cursor);
  memcpy(line + *cursor, seq, n);
  *len += n;
  *cursor += n;
  line[*len] = 0;
  term_write(seq, n);
  prv_tailRedraw(line, *len, *cursor);
}

// 删除光标前一个码点(Backspace); 中文按整字删除
static void prv_backspace(char *line, size_t *len, size_t *cursor){
  size_t prev;
  uint16_t cols;

  if(*cursor == 0U){
    return;
  }
  prev = cliUtf8Prev(line, *cursor);
  cols = cliUtf8Cols(line, *len, prev, *cursor);
  memmove(line + prev, line + *cursor, *len - *cursor);
  *len -= (*cursor - prev);
  *cursor = prev;
  line[*len] = 0;
  term_cursor_back(cols);
  prv_tailRedraw(line, *len, *cursor);
}

// 删除光标处一个码点(Delete)
static void prv_deleteAt(char *line, size_t *len, size_t *cursor){
  size_t next;

  if(*cursor >= *len){
    return;
  }
  next = cliUtf8Next(line, *len, *cursor);
  memmove(line + *cursor, line + next, *len - next);
  *len -= (next - *cursor);
  line[*len] = 0;
  prv_tailRedraw(line, *len, *cursor);
}

// 光标前一个单词的起始下标(先跳过空格, 再跳过非空格)
static size_t prv_wordStart(const char *line, size_t cursor){
  size_t i = cursor;

  while((i > 0U) && (line[i - 1U] == ' ')){
    i--;
  }
  while((i > 0U) && (line[i - 1U] != ' ')){
    i--;
  }
  return i;
}

// Ctrl-U: 删除光标前全部内容, 保留光标后的部分并前移
static void prv_killStart(char *line, size_t *len, size_t *cursor){
  size_t rest = *len - *cursor;
  uint16_t cols;

  if(*cursor == 0U){
    return;
  }
  cols = cliUtf8Cols(line, *len, 0U, *cursor);
  memmove(line, line + *cursor, rest);
  *len = rest;
  line[*len] = 0;
  term_cursor_back(cols);
  *cursor = 0U;
  prv_tailRedraw(line, *len, *cursor);
}

// Ctrl-K: 删除光标到行尾
static void prv_killEnd(char *line, size_t *len, size_t *cursor){
  *len = *cursor;
  line[*len] = 0;
  term_clear_line();
}

// Ctrl-W: 删除光标前一个单词
static void prv_killWord(char *line, size_t *len, size_t *cursor){
  size_t start = prv_wordStart(line, *cursor);
  size_t removed = *cursor - start;
  uint16_t cols;

  if(removed == 0U){
    return;
  }
  cols = cliUtf8Cols(line, *len, start, *cursor);
  memmove(line + start, line + *cursor, *len - *cursor);
  *len -= removed;
  line[*len] = 0;
  *cursor = start;
  term_cursor_back(cols);
  prv_tailRedraw(line, *len, *cursor);
}

// 光标左移一个码点(中文整字跨过)
static void prv_cursorLeft(const char *line, size_t len, size_t *cursor){
  size_t prev = cliUtf8Prev(line, *cursor);

  if(prev == *cursor){
    return;
  }
  term_cursor_back(cliUtf8Cols(line, len, prev, *cursor));
  *cursor = prev;
}

// 光标右移一个码点: VT100 下发 ESC[C; DUMB 模式回显该码点达到同样效果
static void prv_cursorRight(const char *line, size_t len, size_t *cursor){
  size_t next;
  uint16_t cols;

  if(*cursor >= len){
    return;
  }
  next = cliUtf8Next(line, len, *cursor);
  cols = cliUtf8Cols(line, len, *cursor, next);
#if TERM_VT100_ENABLE
  term_cursor_fwd(cols);
#else
  term_write(line + *cursor, next - *cursor);
#endif
  *cursor = next;
}

// 光标移到行首
static void prv_cursorHome(const char *line, size_t len, size_t *cursor){
  if(*cursor == 0U){
    return;
  }
  term_cursor_back(cliUtf8Cols(line, len, 0U, *cursor));
  *cursor = 0U;
}

// 光标移到行尾
static void prv_cursorEnd(const char *line, size_t len, size_t *cursor){
  if(*cursor >= len){
    return;
  }
  term_write(line + *cursor, len - *cursor);
  *cursor = len;
}

// 解析 CSI 参数中的十进制数字(忽略 ';' 及修饰键段), 无数字返回 -1
static int prv_csiParam(const char *param){
  int value = -1;

  while(*param != 0){
    if((*param >= '0') && (*param <= '9')){
      if(value < 0){
        value = 0;
      }
      if(value < 1000){
        value = (value * 10) + (*param - '0');
      }
    }
    else{
      break; // ';' 之后是修饰键, 本控制台不区分 Ctrl/Alt 组合
    }
    param++;
  }
  return value;
}

// 处理已收齐的 CSI 序列: 方向键 / Home / End / Delete, 其余序列忽略
static void prv_handleCsi(const char *param, uint8_t final, char *line,
                          size_t *len, size_t *cursor){
  int value;

  switch(final){
    case 'A':
      prv_recallHistory(1U, line, len, cursor);
      break;
    case 'B':
      prv_recallHistory(0U, line, len, cursor);
      break;
    case 'C':
      prv_cursorRight(line, *len, cursor);
      break;
    case 'D':
      prv_cursorLeft(line, *len, cursor);
      break;
    case 'H':
      prv_cursorHome(line, *len, cursor);
      break;
    case 'F':
      prv_cursorEnd(line, *len, cursor);
      break;
    case '~':
      value = prv_csiParam(param);
      if((value == 1) || (value == 7)){
        prv_cursorHome(line, *len, cursor); // Home
      }
      else if((value == 4) || (value == 8)){
        prv_cursorEnd(line, *len, cursor); // End
      }
      else if(value == 3){
        prv_deleteAt(line, len, cursor);   // Delete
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

// ---- 长命令协作式中断 ------------------------------------------------------
// 命令是同步函数, 在 cliTask 内执行期间控制台不读串口; 因此取消键由命令自己
// 在循环里轮询(本文件的 3 个函数)。这与 bash 的 SIGINT 语义等价, 只是协作式:
// 命令不轮询就中断不了, 所以只有监控/测试/长遍历类命令提供取消点,
// 写 Flash/EPROM 的破坏性命令(boot_update/eprom_*)故意不提供取消点。
static volatile uint8_t s_cliAbortFlag = 0U;

void CliAbortClear(void){
  s_cliAbortFlag = 0U;
}

uint8_t CliAbortRequested(void){
  return s_cliAbortFlag;
}

int CliKeyPoll(void){
  char cRx = 0;

  if(CliPortReadChar(&cRx) == 0){
    return -1;
  }
  return (int)(uint8_t)cRx;
}

uint8_t CliAbortCheck(void){
  int key;

  while((key = CliKeyPoll()) >= 0){
    if((key == 0x03) || (key == 0x18) || (key == 0x1A)){
      s_cliAbortFlag = 1U;
    }
    // 其余按键在长命令执行期间丢弃: 队列是 FIFO, 不能只看取消键而保留type-ahead
  }
  return s_cliAbortFlag;
}

void StartCliTask(void *argument){
  char cRxedChar;
  escState_t eEscState = ESC_STATE_NONE;
  char csiParam[8];
  size_t csiParamLen = 0;
  BaseType_t xMoreDataToFollow;
  uint8_t ucLastOutputChar = '\n';
  char cUtf8Seq[4];        // 正在收集的 UTF-8 多字节序列
  uint8_t ucUtf8Len = 0U;  // 已收到字节数
  uint8_t ucUtf8Need = 0U; // 该序列总字节数

  (void)argument;

  // 注册通用命令(见 cmd_fun.c)
  CMD_Init();

  // 初始化板级移植(队列、板级命令、中断接收, 见各板 sPlcCli.c)
  CliPortInit();

  // 异步日志换行后自动重画提示符(见 term_set_async_newline_hook)
  term_set_async_newline_hook(prv_asyncRepaint);

  pcInputString[0] = 0;
  uxInputStringLength = 0;
  uxCursorPos = 0;
  s_browseIndex = s_historyCount;

  term_printf(TERM_GREEN_STR "\r\nFreeRTOS+CLI console ready. 'help' lists commands,"
                " Tab completes, Up/Down history, Ctrl-A/E/U/K/W/L/C line editing.\r\n" TERM_RESET_STR);
  term_printf(CLI_PROMPT);
  ucPromptShown = 1U;

  for(;;){
    // 无字符时在 port 层阻塞, 任务挂起不占 CPU
    cRxedChar = CliPortGetChar();

    // 转义序列续字节: 整条消费, 不允许落入命令行
    if(eEscState != ESC_STATE_NONE){
      if(eEscState == ESC_STATE_ESC){
        if((cRxedChar == '[') || (cRxedChar == 'O')){
          eEscState = ESC_STATE_CSI;
          csiParamLen = 0;
          csiParam[0] = 0;
        }
        else{
          eEscState = ESC_STATE_NONE;
        }
      }
      else{
        uint8_t ucByte = (uint8_t)cRxedChar;

        if((ucByte >= 0x40U) && (ucByte <= 0x7EU)){
          eEscState = ESC_STATE_NONE;
          prv_handleCsi(csiParam, ucByte, pcInputString, &uxInputStringLength, &uxCursorPos);
        }
        else if(((ucByte >= '0') && (ucByte <= '9')) || (ucByte == ';')){
          if(csiParamLen < (sizeof(csiParam) - 1U)){
            csiParam[csiParamLen++] = cRxedChar;
            csiParam[csiParamLen] = 0;
          }
        }
        // 其它中间字节(如 '?')忽略, 继续等终结字节
      }
      continue;
    }

    // 多字节 UTF-8 序列只允许续字节跟随; 被其它按键打断则丢弃半截序列
    if((ucUtf8Len != 0U) && ((((uint8_t)cRxedChar & 0xC0U) != 0x80U))){
      ucUtf8Len = 0U;
    }

    if((cRxedChar == '\r') || (cRxedChar == '\n')){
      // 回车: 先换行, 有内容则入历史并执行命令
      ucLastOutputChar = '\n';
      ucPromptShown = 0U;
      term_printf("\r\n");
      if(uxInputStringLength > 0){
        uint8_t ucFirstChunk = 1U;
        uint8_t ucHelpOutput;

        pcInputString[uxInputStringLength] = 0;
        prv_pushHistory(pcInputString, uxInputStringLength);
        CliAbortClear();// 每条命令执行前清中断标志
        // help 的输出是全部命令的帮助串, 按"命令名/参数摘要/说明"分色输出
        ucHelpOutput = prv_isHelpCommand(pcInputString);
        do{
          // 解释命令, 输出写入 CLI 共享输出缓冲
          const char *pcOut = FreeRTOS_CLIGetOutputBuffer();
          size_t outLen;

          xMoreDataToFollow = FreeRTOS_CLIProcessCommand(
                                  pcInputString,
                                  FreeRTOS_CLIGetOutputBuffer(),
                                  configCOMMAND_INT_MAX_OUTPUT_SIZE);
          outLen = strlen(pcOut);
          // 首段输出若以换行开头(命令自身习惯性前置空行), 且命令行已换行,
          // 则跳过该换行, 避免回显与输出之间多出一个空行(bash 不产生空行)
          if((ucFirstChunk != 0U) && (ucLastOutputChar == '\n')){
            if((outLen >= 2U) && (pcOut[0] == '\r') && (pcOut[1] == '\n')){
              pcOut += 2;
              outLen -= 2U;
            }
            else if((outLen >= 1U) && (pcOut[0] == '\n')){
              pcOut += 1;
              outLen--;
            }
          }
          ucFirstChunk = 0U;
          if(outLen > 0U){
            if(ucHelpOutput != 0U){
              prv_helpWriteColored(pcOut, outLen);
            }
            else{
              term_write(pcOut, outLen);
            }
            ucLastOutputChar = (uint8_t)pcOut[outLen - 1U];
          }
        }while(xMoreDataToFollow != pdFALSE);
        // 输出未以换行结束(如无输出命令)时补一个换行, 避免提示符粘在输出尾部
        if(ucLastOutputChar != '\n'){
          term_printf("\r\n");
        }
      }
      // 复位输入缓冲与历史浏览位置, 重新显示彩色提示符
      uxInputStringLength = 0;
      uxCursorPos = 0;
      pcInputString[0] = 0;
      s_browseIndex = s_historyCount;
      s_draft[0] = 0;
      term_printf(CLI_PROMPT);
      ucPromptShown = 1U;
    }
    else if((cRxedChar == '\b') || (cRxedChar == 0x7F)){
      prv_backspace(pcInputString, &uxInputStringLength, &uxCursorPos);
    }
    else if(cRxedChar == '\t'){
      prv_completeCommand(pcInputString, &uxInputStringLength, &uxCursorPos);
    }
    else if(cRxedChar == '\033'){
      // 方向键等转义序列起始, 后续字节由上方状态机消费
      eEscState = ESC_STATE_ESC;
      csiParamLen = 0;
      csiParam[0] = 0;
    }
    else if((uint8_t)cRxedChar == 0x03U){
      // Ctrl-C: bash 习惯放弃当前行, 回到新提示符
      ucPromptShown = 0U;
      term_write("^C\r\n", 4);
      uxInputStringLength = 0;
      uxCursorPos = 0;
      pcInputString[0] = 0;
      s_browseIndex = s_historyCount;
      s_draft[0] = 0;
      term_printf(CLI_PROMPT);
      ucPromptShown = 1U;
    }
    else if((uint8_t)cRxedChar == 0x01U){
      prv_cursorHome(pcInputString, uxInputStringLength, &uxCursorPos); // Ctrl-A
    }
    else if((uint8_t)cRxedChar == 0x02U){
      prv_cursorLeft(pcInputString, uxInputStringLength, &uxCursorPos); // Ctrl-B = 左移一格(与 Ctrl-F 成对)
    }
    else if((uint8_t)cRxedChar == 0x06U){
      prv_cursorRight(pcInputString, uxInputStringLength, &uxCursorPos); // Ctrl-F
    }
    else if((uint8_t)cRxedChar == 0x10U){
      prv_recallHistory(1U, pcInputString, &uxInputStringLength, &uxCursorPos); // Ctrl-P = 上一条
    }
    else if((uint8_t)cRxedChar == 0x0EU){
      prv_recallHistory(0U, pcInputString, &uxInputStringLength, &uxCursorPos); // Ctrl-N = 下一条
    }
    else if((uint8_t)cRxedChar == 0x04U){
      prv_deleteAt(pcInputString, &uxInputStringLength, &uxCursorPos);  // Ctrl-D 删除光标处字符
    }
    else if((uint8_t)cRxedChar == 0x05U){
      prv_cursorEnd(pcInputString, uxInputStringLength, &uxCursorPos); // Ctrl-E
    }
    else if((uint8_t)cRxedChar == 0x15U){
      prv_killStart(pcInputString, &uxInputStringLength, &uxCursorPos); // Ctrl-U
    }
    else if((uint8_t)cRxedChar == 0x0BU){
      prv_killEnd(pcInputString, &uxInputStringLength, &uxCursorPos);   // Ctrl-K
    }
    else if((uint8_t)cRxedChar == 0x17U){
      prv_killWord(pcInputString, &uxInputStringLength, &uxCursorPos);  // Ctrl-W
    }
    else if((uint8_t)cRxedChar == 0x0CU){
      term_clear_screen();                  // Ctrl-L: 清屏并重画当前行
      prv_redrawLine(pcInputString, uxInputStringLength, uxCursorPos);
    }
    else{
      uint8_t ucByte = (uint8_t)cRxedChar;

      if(ucUtf8Len != 0U){
        // 收齐一个完整 UTF-8 序列后再整体插入, 避免半截字节造成光标错位
        cUtf8Seq[ucUtf8Len++] = cRxedChar;
        if(ucUtf8Len >= ucUtf8Need){
          prv_insertSeq(pcInputString, &uxInputStringLength, &uxCursorPos,
                        cUtf8Seq, (size_t)ucUtf8Len);
          ucUtf8Len = 0U;
        }
      }
      else if(ucByte < 0x80U){
        if((ucByte >= 0x20U) && (ucByte <= 0x7EU) &&
           (uxInputStringLength < (CLI_INPUT_MAX_LEN - 1))){
          prv_insertSeq(pcInputString, &uxInputStringLength, &uxCursorPos,
                        (const char *)&cRxedChar, 1U);
        }
      }
      else{
        size_t need = cliUtf8SeqLen(ucByte);

        if(need >= 2U){
          cUtf8Seq[0] = cRxedChar;
          ucUtf8Len = 1U;
          ucUtf8Need = (uint8_t)need;
        }
        // need 为 0/1 表示非法首字节(孤立续字节), 直接丢弃
      }
    }
  }
}
