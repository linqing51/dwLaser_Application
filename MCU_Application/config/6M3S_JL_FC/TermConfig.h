// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// TermConfig.h - 6M3S_RASPI_A1_20260519 板级调试终端(VT100/ANSI)全局配置
// 新增原因(2026-12-23): lib/term 已进板无关公共层, term.h 无条件包含本头;
// 此前仅 G5 板配置目录提供, 其余板 boot/app 一编译即 "cannot open TermConfig.h"。
// 取值与 G5 一致(普通 115200 调试串口, 无外部终端约束), 后续按板实测再调。
#ifndef __TERMCONFIG_H__
#define __TERMCONFIG_H__

// 终端模式: 1 = VT100/ANSI 兼容(输出转义序列); 0 = DUMB 纯文本(不输出任何转义序列)
#define TERM_VT100_ENABLE           1

// 彩色字符使能(仅在 TERM_VT100_ENABLE = 1 时生效)
#define TERM_COLOR_ENABLE           1

// 单字节发送 TXE 有界轮询上限: 串口异常时丢弃字符而非永久阻塞
#define TERM_TXE_TIMEOUT            200000UL

// term_printf 单行格式化缓冲长度(字节)
#define TERM_PRINTF_BUF_SIZE        256

// 终端互斥量获取超时(毫秒), 超时后降级为直接输出避免死等
#define TERM_LOCK_TIMEOUT_MS        1000UL

#endif // __TERMCONFIG_H__
