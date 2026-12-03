#ifndef __CLI_PORT_H__
#define __CLI_PORT_H__
#ifdef __cplusplus
extern "C" {
#endif
// CLI 板级移植抽象接口(本头文件 board 无关, 实现由各板 sPlcPort 目录提供)
// 初始化板级移植: 创建中断->任务字符队列、注册板级命令、挂起调试串口首次中断接收
void CliPortInit(void);

// 任务上下文: 永久阻塞等待, 返回一个接收到的字符
char CliPortGetChar(void);

// 调试串口 HAL 回调入口(在 hmiUserUart.c 中按 UART 实例分发调用)
void CliPortRxFromISR(void);    // 接收完成: 字符入队并重启中断接收
void CliPortErrorFromISR(void); // 出错: 重启中断接收, 防止 RxState 卡在 BUSY

// 板级命令注册(由公共 CliPortInit 调用): 各板只提供直接操作本板外设的命令表
void CliPortRegisterBoardCommands(void);

#ifdef __cplusplus
}
#endif
#endif // __CLI_PORT_H__
