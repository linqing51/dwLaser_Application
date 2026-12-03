// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
// sPlcMon.h - CLI 监控(mon)与温控调参(pid)命令的注册入口
#ifndef __SPLCMON_H__
#define __SPLCMON_H__
#ifdef __cplusplus
extern "C" {
#endif

// 注册 mon / pid 两条命令(由 CliPortRegisterBoardCommands 调用)
void sPlcMonRegisterCommands(void);

#ifdef __cplusplus
}
#endif
#endif // __SPLCMON_H__
