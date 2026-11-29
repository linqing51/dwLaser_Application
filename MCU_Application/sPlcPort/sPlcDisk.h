// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcDisk.h - 与板级无关的 U 盘 DOS 风格命令注册入口
#ifndef __SPLC_DISK_H__
#define __SPLC_DISK_H__
#ifdef __cplusplus
extern "C" {
#endif

// 注册 dir/cd/pwd/type/copy/del/ren/mkdir/rmdir/disk 命令
void CliDiskInit(void);

#ifdef __cplusplus
}
#endif
#endif // __SPLC_DISK_H__
