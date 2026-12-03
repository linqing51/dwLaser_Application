// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
// sPlcInstrTest.h - sPLC 指令功能测试命令(splc_test)的注册入口
#ifndef __SPLCINSTRTEST_H__
#define __SPLCINSTRTEST_H__
#ifdef __cplusplus
extern "C" {
#endif

// 注册 splc_test 命令(由 CliProductInit 调用)
void sPlcInstrTestRegisterCommands(void);

#ifdef __cplusplus
}
#endif
#endif // __SPLCINSTRTEST_H__
