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

// 注册产品级通用命令(EPROM/RTC/BKRAM)与 U 盘磁盘命令
void CliProductInit(void);

#ifdef __cplusplus
}
#endif
#endif // __SPLC_CLI_H__
