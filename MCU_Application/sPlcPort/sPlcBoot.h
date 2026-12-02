//----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
//----------------------------------------------------------------------------
#ifndef SPLC_BOOT_H
#define SPLC_BOOT_H

#include <stddef.h>
#include <stdint.h>

// Bootloader 维护公共核心: HMI 诊断页与 CLI boot_update 共用同一套
// "校验 -> 备份到U盘 -> 擦写 -> 回读CRC -> 失败回滚(由调用者执行)" 实现。
// 职责边界: 只操作引导区与给定镜像文件, 不负责 U 盘挂载、互斥锁、界面与复位。
// 缓冲区: 调用者必须提供一块长度 >= BOOTLOAD_BUF_SIZE 且 4 字节对齐的缓冲
//         (工程内统一使用 CCM 中的 CcmRamBuf), 本模块不再额外占用 RAM。
// 返回值: 1=成功, 0=失败; 失败原因以 ASCII 写入 pcError 供串口/上屏输出。

// 当前引导区整片 CRC(与 BOOTLOADER_FLASH_SIZE 等长)
uint32_t sPlcBootCurrentCrc(void);

// 读取引导区固定地址的 Git 版本字符串; 空/0xFF/不可打印即视为未写入(返回 "unknown")
void sPlcBootReadGitVersion(char *pcGit, size_t xLen);

// 读取并校验一个 64KB bootloader 镜像: 长度、向量表(栈顶/复位向量)、底部厂商码与版本字符、整片 CRC。
// ucCompareVendor=1 时要求镜像底部板卡/激光器识别码与当前引导区一致;
// 恢复备份时传 0, 因为当前引导区可能已被部分擦除, 只能靠 CRC 判定。
uint8_t sPlcBootValidateImage(const char *pcPath, uint8_t ucCompareVendor,
                              uint8_t *pucBuf, uint32_t ulBufSize,
                              uint32_t *pulCrc, uint8_t *pucVerMain,
                              uint8_t *pucVerMinor, char *pcError,
                              size_t xErrorLen);

// 把当前引导区备份到 U 盘 CONFIG_BOOTLOAD_BACKUP_FILENAME 并回读校验;
// 备份失败绝不进入擦写流程(擦写前必须先调用本函数)。
uint8_t sPlcBootBackupCurrent(uint32_t ulExpectedCrc, uint8_t *pucBuf,
                              uint32_t ulBufSize, char *pcError,
                              size_t xErrorLen);

// 擦除并写入一个已校验的 64KB 镜像, 写完后按整片 CRC 复核。
// pucFlashTouched 告知调用者是否已动过引导区, 失败时调用者据此决定是否回滚。
uint8_t sPlcBootProgramImage(const char *pcPath, uint32_t ulExpectedCrc,
                             uint8_t *pucBuf, uint32_t ulBufSize,
                             uint8_t *pucFlashTouched, char *pcError,
                             size_t xErrorLen);

#endif
