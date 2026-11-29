// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// cli_utf8.h - 控制台 UTF-8 辅助函数(按码点而非字节处理光标与宽度)
// 说明: 终端输入/output 均为 UTF-8; 行编辑必须按码点前进/后退,
//       中文等全角字符在终端占 2 列, 光标回退数量按列宽计算
#ifndef CLI_UTF8_H
#define CLI_UTF8_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// 首字节对应的 UTF-8 序列长度(1..4); 非法首字节返回 0
size_t cliUtf8SeqLen(uint8_t lead);

// 解码 pos 处的一个码点, 返回 Unicode; 非法/越界返回 0, 实际字节数写入 seq(至少 1)
uint32_t cliUtf8DecodeAt(const char *s, size_t len, size_t pos, size_t *seq);

// 从 pos 向前跨过一个完整码点, 返回新位置(到 0 为止)
size_t cliUtf8Prev(const char *s, size_t pos);

// 从 pos 向后跨过一个完整码点, 返回新位置(到 len 为止)
size_t cliUtf8Next(const char *s, size_t len, size_t pos);

// pos 处码点在终端占用的列数(ASCII=1, CJK/全角=2, 非法=1)
uint16_t cliUtf8WidthAt(const char *s, size_t len, size_t pos);

// [from, to) 区间的终端列宽合计
uint16_t cliUtf8Cols(const char *s, size_t len, size_t from, size_t to);

#ifdef __cplusplus
}
#endif

#endif // CLI_UTF8_H
