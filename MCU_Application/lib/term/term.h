// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// term.h - 调试终端统一抽象(board 无关)
// 职责: 定义 VT100/ANSI 转义序列与终端 API; 不直接操作硬件, 板级输出经
// term_port_* 接口由 sPlcPort/<board>/sPlcTerm.c 实现
#ifndef __TERM_H__
#define __TERM_H__
#ifdef __cplusplus
extern "C" {
#endif
#include <stddef.h>
#include <stdint.h>
#include "TermConfig.h"

// 终端前景色枚举(映射 ANSI SGR 前景色码)
typedef enum {
  TERM_COLOR_DEFAULT = 0,
  TERM_COLOR_RED,
  TERM_COLOR_GREEN,
  TERM_COLOR_YELLOW,
  TERM_COLOR_BLUE,
  TERM_COLOR_MAGENTA,
  TERM_COLOR_CYAN,
  TERM_COLOR_WHITE
} term_color_t;

// ---- VT100/ANSI 转义序列字符串(DUMB 模式下全部定义为空字符串) -----------
// 可与普通文本相邻拼接, 例如: term_printf(TERM_CYAN_STR "prompt> " TERM_RESET_STR);
#if TERM_VT100_ENABLE
  #define TERM_RESET_STR               "\033[0m"
  #define TERM_CLEAR_SCREEN_STR        "\033[2J"
  #define TERM_CURSOR_HOME_STR         "\033[H"
  #define TERM_CLEAR_LINE_STR          "\033[K"
  #define TERM_CURSOR_HIDE_STR         "\033[?25l"
  #define TERM_CURSOR_SHOW_STR         "\033[?25h"
#else
  #define TERM_RESET_STR               ""
  #define TERM_CLEAR_SCREEN_STR        ""
  #define TERM_CURSOR_HOME_STR         ""
  #define TERM_CLEAR_LINE_STR          ""
  #define TERM_CURSOR_HIDE_STR         ""
  #define TERM_CURSOR_SHOW_STR         ""
#endif

#if (TERM_VT100_ENABLE == 1) && (TERM_COLOR_ENABLE == 1)
  #define TERM_RED_STR                 "\033[31m"
  #define TERM_GREEN_STR               "\033[32m"
  #define TERM_YELLOW_STR              "\033[33m"
  #define TERM_BLUE_STR                "\033[34m"
  #define TERM_MAGENTA_STR             "\033[35m"
  #define TERM_CYAN_STR                "\033[36m"
  #define TERM_WHITE_STR               "\033[37m"
  #define TERM_DEFAULT_STR             "\033[39m"
#else
  #define TERM_RED_STR                 ""
  #define TERM_GREEN_STR               ""
  #define TERM_YELLOW_STR              ""
  #define TERM_BLUE_STR                  ""
  #define TERM_MAGENTA_STR             ""
  #define TERM_CYAN_STR                  ""
  #define TERM_WHITE_STR                 ""
  #define TERM_DEFAULT_STR             ""
#endif

// ---- 板级移植接口(由 sPlcPort/<board>/sPlcTerm.c 实现) -------------------
// 初始化板级终端(创建互斥量等)
void term_port_init(void);
// 板级整段输出(内部串行化), buf 为待发送字节, len 为长度
void term_port_write(const char *buf, size_t len);

// ---- board 无关终端 API --------------------------------------------------
// 终端初始化(调用板级 port 初始化)
void term_init(void);
// 整段输出(经板级互斥串行化)
void term_write(const char *buf, size_t len);
// 单字符输出
void term_putc(char c);
// 格式化输出(内部 vsnprintf 到行缓冲后整段输出, 保证一次调用原子)
void term_printf(const char *fmt, ...);
// 设置前景色 / 复位全部属性
void term_color_set(term_color_t color);
void term_reset(void);
// 清屏并把光标归位 / 仅清屏
void term_clear_screen(void);
// 清除从光标到行尾
void term_clear_line(void);
// 光标定位(行列为 1-based)
void term_cursor_goto(uint16_t row, uint16_t col);
// 光标显示 / 隐藏
void term_cursor_show(void);
void term_cursor_hide(void);

#ifdef __cplusplus
}
#endif
#endif // __TERM_H__
