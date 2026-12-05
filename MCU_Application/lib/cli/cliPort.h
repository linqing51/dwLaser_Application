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

// 任务上下文: 查询是否还有未取走的字符, 返回队列中字符数(0 = 无)
int CliPortRxPending(void);

// 任务上下文: 非阻塞取一个字符, 取到返回 1, 队列空返回 0
// 用途: 长命令(监控/测试)执行期间轮询取消键, 不经控制台主循环也能读到串口输入
int CliPortReadChar(char *pcChar);

// 任务上下文: 丢弃队列中所有待处理字符
// 用途: 长命令退出前清掉退出键与 type-ahead 残留, 避免回到控制台后被当成命令行重放
void CliPortDiscardInput(void);

// 调试串口 HAL 回调入口(在 hmiUserUart.c 中按 UART 实例分发调用)
void CliPortRxFromISR(void);    // 接收完成: 字符入队并重启中断接收
void CliPortErrorFromISR(void); // 出错: 重启中断接收, 防止 RxState 卡在 BUSY

// 板级命令注册(由公共 CliPortInit 调用): 各板只提供直接操作本板外设的命令表
void CliPortRegisterBoardCommands(void);

#ifdef __cplusplus
}
#endif
#endif // __CLI_PORT_H__
