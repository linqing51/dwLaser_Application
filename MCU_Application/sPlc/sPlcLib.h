// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#ifndef __SPLCLIB_H__
#define __SPLCLIB_H__
// ***************************************************************************
#include "compiler.h"
// ***************************************************************************
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(SPLC_COMPILER_ARMCC)
#include <INTRINS.H>
#endif
#include <ctype.h>
#include <limits.h>
#include <math.h>
#include "crc16.h"
// 原厂家头 "delay.h" 已不存在: 软件延时的唯一实现是 lib/libcpu.c 的
// softDelayMs/softDelayUs(AI_RULES 第 22 章), 不再保留按型号标定的空循环延时。
#include "endian.h"
#include "stdbool.h"
#include "stdint.h"
// ***************************************************************************
#ifdef __cplusplus
extern "C" {
#endif
// ***************************************************************************




// ***************************************************************************
#ifdef __cplusplus
}
#endif

#endif

