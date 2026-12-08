// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
// chipCompat.c — M450_RASPI_2V0 板级薄适配层（2026-12-08 主线支持推进）
// 作用：公共核心 sPlc.c 与板级 main.c 按根公共端口名调用（sPlcTimerInit/Isr、
//       sPlcInputRefresh、sPlcAdcProcessBuffer、sPlcOutputRefresh、sPlcLaserTimerIsr 等），
//       本板 chip* 层暴露的是 chip* 名；此处仅做同名转发对齐，不改任何业务逻辑。
// 注意：转发只保证编译/链接级名字对齐；chip* 实现与公共契约的行为等价性须所有者上板验证。
#include "sPlc.h"
#include "sPlcPort.h"

void sPlcTimerInit(void){ chipTimerInit(); }
void sPlcTimerEnable(void){ chipTimerEnable(); }
void sPlcTimerDisable(void){ chipTimerDisalbe(); }
void sPlcTimerIsr(void){ chipTimerIsr(); }
void sPlcLaserTimerIsr(void){ chipLaserTimerIsr(); }
void sPlcInputInit(void){ chipInputInit(); }
void sPlcInputRefresh(void){ chipInputRefresh(); }
void sPlcOutputInit(void){ chipOutputInit(); }
void sPlcOutputRefresh(void){ chipOutputRefresh(); }
void sPlcAdcInit(void){ chipAdcInit(); }
void sPlcAdcProcessBuffer(void){ chipAdcProcessBuffer(); }
void sPlcDacInit(void){ chipDacInit(); }
void sPlcLaserInit(void){ chipLaserInit(); }
