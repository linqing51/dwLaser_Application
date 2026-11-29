// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// cli_utf8.c - 控制台 UTF-8 辅助函数实现
#include "cli_utf8.h"

// 解码 pos 处的一个码点, 返回 Unicode; seq 返回实际字节数(至少 1)
uint32_t cliUtf8DecodeAt(const char *s, size_t len, size_t pos, size_t *seq){
  uint8_t b0;
  uint32_t cp;

  *seq = 1U;
  if(pos >= len){
    return 0U;
  }
  b0 = (uint8_t)s[pos];
  if(b0 < 0x80U){
    return (uint32_t)b0;
  }
  if((b0 & 0xE0U) == 0xC0U){
    if((pos + 1U) >= len){
      return 0U;
    }
    cp = (uint32_t)(b0 & 0x1FU) << 6;
    cp |= (uint32_t)((uint8_t)s[pos + 1U] & 0x3FU);
    *seq = 2U;
    return cp;
  }
  if((b0 & 0xF0U) == 0xE0U){
    if((pos + 2U) >= len){
      return 0U;
    }
    cp = (uint32_t)(b0 & 0x0FU) << 12;
    cp |= (uint32_t)((uint8_t)s[pos + 1U] & 0x3FU) << 6;
    cp |= (uint32_t)((uint8_t)s[pos + 2U] & 0x3FU);
    *seq = 3U;
    return cp;
  }
  if((b0 & 0xF8U) == 0xF0U){
    if((pos + 3U) >= len){
      return 0U;
    }
    cp = (uint32_t)(b0 & 0x07U) << 18;
    cp |= (uint32_t)((uint8_t)s[pos + 1U] & 0x3FU) << 12;
    cp |= (uint32_t)((uint8_t)s[pos + 2U] & 0x3FU) << 6;
    cp |= (uint32_t)((uint8_t)s[pos + 3U] & 0x3FU);
    *seq = 4U;
    return cp;
  }
  return 0U; // 孤立续字节等非法序列
}

size_t cliUtf8SeqLen(uint8_t lead){
  if(lead < 0x80U){
    return 1U;
  }
  if((lead & 0xE0U) == 0xC0U){
    return 2U;
  }
  if((lead & 0xF0U) == 0xE0U){
    return 3U;
  }
  if((lead & 0xF8U) == 0xF0U){
    return 4U;
  }
  return 0U;
}

size_t cliUtf8Prev(const char *s, size_t pos){
  size_t i = pos;

  while((i > 0U) && (((uint8_t)s[i - 1U] & 0xC0U) == 0x80U)){
    i--;
  }
  if(i == 0U){
    return 0U;
  }
  return i - 1U;
}

size_t cliUtf8Next(const char *s, size_t len, size_t pos){
  size_t n;

  if(pos >= len){
    return len;
  }
  n = cliUtf8SeqLen((uint8_t)s[pos]);
  if((n == 0U) || ((pos + n) > len)){
    n = 1U;
  }
  return pos + n;
}

uint16_t cliUtf8WidthAt(const char *s, size_t len, size_t pos){
  uint32_t cp;
  size_t seq;

  cp = cliUtf8DecodeAt(s, len, pos, &seq);
  if((cp == 0U) || (cp < 0x20U) || (cp == 0x7FU)){
    return 0U;
  }
  // CJK / 全角 / emoji: 终端按双列显示
  if((cp >= 0x1100U) &&
     ((cp <= 0x115FU) ||
      (cp == 0x2329U) || (cp == 0x232AU) ||
      ((cp >= 0x2E80U) && (cp <= 0xA4CFU)) ||
      ((cp >= 0xAC00U) && (cp <= 0xD7A3U)) ||
      ((cp >= 0xF900U) && (cp <= 0xFAFFU)) ||
      ((cp >= 0xFE10U) && (cp <= 0xFE19U)) ||
      ((cp >= 0xFE30U) && (cp <= 0xFE6FU)) ||
      ((cp >= 0xFF00U) && (cp <= 0xFF60U)) ||
      ((cp >= 0xFFE0U) && (cp <= 0xFFE6U)) ||
      ((cp >= 0x1F300U) && (cp <= 0x1FAFFU)) ||
      (cp >= 0x20000U))){
    return 2U;
  }
  return 1U;
}

uint16_t cliUtf8Cols(const char *s, size_t len, size_t from, size_t to){
  uint16_t cols = 0U;
  size_t i = from;

  if(to > len){
    to = len;
  }
  while(i < to){
    cols += cliUtf8WidthAt(s, len, i);
    i = cliUtf8Next(s, len, i);
  }
  return cols;
}
