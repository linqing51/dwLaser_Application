// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// term.c - 调试终端统一抽象(board 无关实现)
// 职责: 格式化输出、颜色与光标/清屏序列组装, 硬件写入经 term_port_write
#include "term.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

// 前景色 SGR 序列查找表(下标与 term_color_t 一一对应)
static const char *const s_colorStr[] = {
  TERM_DEFAULT_STR,
  TERM_RED_STR,
  TERM_GREEN_STR,
  TERM_YELLOW_STR,
  TERM_BLUE_STR,
  TERM_MAGENTA_STR,
  TERM_CYAN_STR,
  TERM_WHITE_STR
};

void term_init(void){
  term_port_init();
}

void term_write(const char *buf, size_t len){
  if((buf == NULL) || (len == 0)){
    return;
  }
  term_port_write(buf, len);
}

// 异步输出换行钩子: 其它任务经 printf/fputc 直接打印日志时, 行尾会打断
// 已显示的交互提示符; 控制台登记此钩子后可在日志换行后重画提示符与当前输入行
static void (*s_asyncNewlineHook)(void) = NULL;

void term_set_async_newline_hook(void (*hook)(void)){
  s_asyncNewlineHook = hook;
}

void term_putc(char c){
  if(c == '\n'){
    // 裸 printf/putchar 只发 LF: VT100 语义下 LF 只下移不下移列, 文本会阶梯状错位;
    // 这里统一补 CR, 保证裸日志在终端上整行左对齐(控制台自身的 \r\n 走 term_write 不受影响)
    term_port_write("\r\n", 2);
    if(s_asyncNewlineHook != NULL){
      s_asyncNewlineHook();
    }
    return;
  }
  term_port_write(&c, 1);
}

void term_printf(const char *fmt, ...){
#if defined(TERM_OMIT_LIBC_FORMAT)
  // 精简 microlib 构建(bootloader): 不引用裸 vsnprintf, 避免在 gc 前的符号解析阶段
  // 把 microlib printf 从 printf8 拉到含浮点的 printfa; bootloader 应用直接用 printf 不调用本函数
  (void)fmt;
#else
  char buf[TERM_PRINTF_BUF_SIZE];
  va_list args;
  int len;

  va_start(args, fmt);
  len = vsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);

  // vsnprintf 超长时返回所需长度, 这里按实际缓冲截断发送
  if(len > 0){
    size_t sendLen = (size_t)len;
    if(sendLen >= sizeof(buf)){//vsnprintf 最多写 sizeof(buf)-1 个字符并补 NUL, 不能把结尾 NUL 当正文发出
      sendLen = sizeof(buf) - 1U;
    }
    term_port_write(buf, sendLen);
  }
#endif
}

void term_color_set(term_color_t color){
  if((size_t)color < (sizeof(s_colorStr) / sizeof(s_colorStr[0]))){
    const char *seq = s_colorStr[(size_t)color];
    term_port_write(seq, sizeof(char) * strlen(seq));
  }
}

void term_reset(void){
  term_port_write(TERM_RESET_STR, strlen(TERM_RESET_STR));
}

void term_clear_screen(void){
  term_port_write(TERM_CLEAR_SCREEN_STR, strlen(TERM_CLEAR_SCREEN_STR));
  term_port_write(TERM_CURSOR_HOME_STR, strlen(TERM_CURSOR_HOME_STR));
}

void term_clear_line(void){
  term_port_write(TERM_CLEAR_LINE_STR, strlen(TERM_CLEAR_LINE_STR));
}

// 16 位无符号整数转十进制字符串, 返回写入长度(不含结束符); 仅手工拼装光标定位用
static uint8_t term_u16_to_str(char *out, uint16_t val){
  char tmp[5];
  uint8_t n = 0;
  uint8_t i;

  if(val == 0){
    out[0] = '0';
    return 1;
  }
  while(val > 0){
    tmp[n++] = (char)('0' + (val % 10));
    val = (uint16_t)(val / 10);
  }
  for(i = 0; i < n; i++){
    out[i] = tmp[n - 1 - i];
  }
  return n;
}

void term_cursor_goto(uint16_t row, uint16_t col){
#if TERM_VT100_ENABLE
  char buf[24];
  uint8_t idx = 0;

  // 手工拼装 "\033[row;colH", 不引用裸 snprintf 以免拉高 microlib printf 级别
  buf[idx++] = '\033';
  buf[idx++] = '[';
  idx += term_u16_to_str(buf + idx, row);
  buf[idx++] = ';';
  idx += term_u16_to_str(buf + idx, col);
  buf[idx++] = 'H';
  term_port_write(buf, idx);
#else
  (void)row;
  (void)col;
#endif
}

void term_cursor_back(uint16_t n){
  if(n == 0U){
    return;
  }
#if TERM_VT100_ENABLE
  char buf[16];
  uint8_t idx = 0;

  // 手工拼装 "\033[nD", 不引用裸 snprintf
  buf[idx++] = '\033';
  buf[idx++] = '[';
  idx += term_u16_to_str(buf + idx, n);
  buf[idx++] = 'D';
  term_port_write(buf, idx);
#else
  char bs = '\b';

  while(n > 0U){
    term_port_write(&bs, 1);
    n--;
  }
#endif
}

void term_cursor_fwd(uint16_t n){
  if(n == 0U){
    return;
  }
#if TERM_VT100_ENABLE
  char buf[16];
  uint8_t idx = 0;

  // 手工拼装 "\033[nC"
  buf[idx++] = '\033';
  buf[idx++] = '[';
  idx += term_u16_to_str(buf + idx, n);
  buf[idx++] = 'C';
  term_port_write(buf, idx);
#else
  (void)n; // DUMB 模式无绝对光标定位, 由调用方回显字符替代
#endif
}

void term_cursor_show(void){
  term_port_write(TERM_CURSOR_SHOW_STR, strlen(TERM_CURSOR_SHOW_STR));
}

void term_cursor_hide(void){
  term_port_write(TERM_CURSOR_HIDE_STR, strlen(TERM_CURSOR_HIDE_STR));
}
