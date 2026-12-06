// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcCli.h - 与板级无关的产品级 CLI 命令注册入口
#ifndef __SPLC_CLI_H__
#define __SPLC_CLI_H__
#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>//size_t
#include <stdint.h>//uint32_t
#include "FreeRTOS.h"//BaseType_t
#include "FreeRTOS_CLI.h"

// 注册产品级通用命令(EPROM/RTC/BKRAM)与 U 盘磁盘命令
void CliProductInit(void);

// ============================================================================
// system_info 文本拼接工具: 供板级 CliSystemInfoExtra 追加硬件信息行
// 输出受 FreeRTOS CLI 1024B 缓冲限制, 调用方统一用 xUsed 串联, 不自行 sprintf
// ============================================================================
// 按格式化串追加一行, 返回新的已用长度(溢出时截断, 不越界)
size_t CliSysInfoAppend(char *pcWriteBuffer, size_t xWriteBufferLen,
                        size_t xUsed, const char *pcFormat, ...);

// 追加单个定时器信息行: 名称/运行状态/用途/时钟/PSC/ARR/CNT/换算频率
size_t CliSysInfoAppendTim(char *pcWriteBuffer, size_t xWriteBufferLen,
                           size_t xUsed, const char *pcName, const char *pcRole,
                           void *pTim, uint32_t psc, uint32_t arr,
                           uint32_t timClkHz);

// EPROM 设备 ID 核对结果转文本(OK/READ_ERR/UNKNOWN/SIZE_MISMATCH)
const char *CliSysInfoEpromIdText(int status);

// cal 家族转发: 把重排后的 "fan_cal ..." 命令行交给 fan_cal 的解析入口
BaseType_t sPlcCliFanCalForward(char *pcWriteBuffer, size_t xWriteBufferLen,
                                const char *pcCommandString);

#ifdef __cplusplus
}
#endif
#endif // __SPLC_CLI_H__
