// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#ifndef __HMILIB_H__
#define __HMILIB_H__
// ***************************************************************************
#ifdef __cplusplus
extern "C" {
#endif
// ***************************************************************************
#include "sPlc.h"
#include "hmiCmdQueue.h"
#include "hmiDriver.h"
#include "hmiCmdProcess.h"
// ***************************************************************************
extern void hmiUartSendChar(uint8_t t);
extern void hmiUartInit(void);
extern void hmiUartErrorReset(void);
extern void hmiRequestReset(void);//只置位复位请求, 由主循环串行发送
extern void hmiProcessResetRequest(void);//主循环消费复位请求
extern uint32_t hmiUartGetTxDropCount(void);//发送环形缓冲满丢弃计数
extern uint32_t hmiUartGetTxErrorCount(void);//GDDC发送DMA错误计数
extern void hmiUartClearTxStats(void);//清零上述发送统计
extern uint32_t hmiUartGetBaud(void);//当前生效的HMI串口波特率
extern uint32_t hmiUartStoredBaud(void);//上电将采用的波特率(DM存值优先, 非法回落板级默认)
extern uint8_t hmiUartSetBaud(uint32_t baud);//运行期设置并落盘: 0成功 1参数非法 2重配失败已回滚
// ***************************************************************************
#ifdef __cplusplus
}
#endif
#endif





