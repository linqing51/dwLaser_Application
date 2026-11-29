// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcUsbLock.h - U 盘业务互斥: 病历导出与 CLI 磁盘命令共享同一把锁
#ifndef __SPLC_USB_LOCK_H__
#define __SPLC_USB_LOCK_H__
#ifdef __cplusplus
extern "C" {
#endif

#include "stdint.h"

// 创建递归业务锁; 由 CLI 端口初始化时调用一次
void sPlcUsbLockInit(void);

// 取业务锁, 返回 1=成功, 0=超时/未初始化; timeoutMs=0 表示不等待
uint8_t sPlcUsbLockTake(uint32_t timeoutMs);

// 释放业务锁
void sPlcUsbLockGive(void);

#ifdef __cplusplus
}
#endif
#endif // __SPLC_USB_LOCK_H__
