// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcDiskPort.h - U 盘磁盘命令的板级端口接口
// 板级实现只负责介质在位检测、共享卷挂载/卸载与卷根路径, 不实现命令语义
#ifndef __SPLC_DISK_PORT_H__
#define __SPLC_DISK_PORT_H__
#ifdef __cplusplus
extern "C" {
#endif

#include "ff.h"

// 返回 1=U 盘在位且 MSC 单元就绪, 0=不在位/未就绪
uint8_t sPlcDiskPortPresent(void);

// 挂载共享 U 盘卷(实现内部可重试); 成功返回 FR_OK
FRESULT sPlcDiskPortMount(void);

// 命令结束不卸载共享卷; 板级可留空或做端口侧清理
void sPlcDiskPortUnmount(void);

// 共享卷根路径(如 "0:")
const char *sPlcDiskPortRoot(void);

#ifdef __cplusplus
}
#endif
#endif // __SPLC_DISK_PORT_H__
