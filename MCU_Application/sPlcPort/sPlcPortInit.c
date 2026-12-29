// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcPortInit.c - 端口层初始化与中断优先级收口(板级无关)
// 职责: 任务级毫秒延时、NVIC 优先级统一覆盖、sPlcPort 各驱动(输入/输出/ADC/DAC)初始化; 优先级数值来自 CONFIG_IRQ_PRIO_* 宏
#include "sPlc.h"
#include "FreeRTOS.h"
#include "sPlcRtosGuard.h"//RTOS 栈/堆交付值: CubeMX 重新生成冲掉时在编译期 #error 拦下
#include <stdio.h>

// ---------------------------------------------------------------------------
// 栈溢出钩子(FreeRTOSConfig.h 中 configCHECK_FOR_STACK_OVERFLOW = 2 时由内核调用)
// 触发即表示某任务栈已越界, 现场已发生内存破坏, 不能继续跑:
//   ① 停光(EDLAR)是唯一优先动作, 保证任何情况下激光功率先归零;
//   ② 任务名/次数只写静态变量, 不在钩子里做日志/队列/文件操作(栈已不可信);
//   ③ 打印一行后死等, 由看门狗或人工复位, 不自动恢复。
// 注: 这里的 printf 借用的是已损坏任务的栈, 属"既然已经失败, 尽量留下线索"的最后一招;
//     若把断点挂在下面那行 for(;;) 上, 可用调试器读 g_splcStackOverflowTask 确认肇事任务。
volatile const char *g_splcStackOverflowTask = 0;//调试器可读: 肇事任务名
volatile uint32_t g_splcStackOverflowCount = 0;//调试器可读: 溢出次数

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName){
  (void)xTask;
  g_splcStackOverflowTask = pcTaskName;
  g_splcStackOverflowCount++;
  EDLAR();//安全优先: 停发射脉冲
  printf("\r\n[FATAL] STACK_OVERFLOW task=%s\r\n", (pcTaskName != 0) ? pcTaskName : "?");
  for(;;){
    __NOP();
  }
}



// SPLC 阻塞延时(任务级, 参数单位毫秒): 走 FreeRTOS vTaskDelay 让出 CPU,
// 用 pdMS_TO_TICKS 换算, tick 频率变化后仍按毫秒生效。
// 注意: 这里是"让出型"延时; 需要微秒级/中断上下文的忙等精确延时请调用
// libcpu 的 softDelayMs()/softDelayUs(), 不要自行写空循环(AI_RULES 第 22 章)。
void delayMs(uint32_t delayMs){
  vTaskDelay(pdMS_TO_TICKS(delayMs));
}


// 中断优先级统一收口: CubeMX 各外设初始化都会写默认优先级 5, 这里在进入
// FreeRTOS 调度前统一覆盖。调试串口 CLI 在 ISR 中调用 xQueueSendFromISR, 必须保持 >=5。
// 激光/SPLC 两个业务定时器的优先级由各自模块初始化时自设(sPlcLaserTimInit/sPlcScanTimInit), 这里不重复。
void sPlcIrqPriorityInit(void){
  HAL_NVIC_SetPriority(ADC_IRQn, CONFIG_IRQ_PRIO_ADC, 0);
  HAL_NVIC_SetPriority(DMA2_Stream0_IRQn, CONFIG_IRQ_PRIO_ADC, 0);
  HAL_NVIC_SetPriority(CONFIG_GDDC_UART_IRQn, CONFIG_IRQ_PRIO_UART, 0);
  HAL_NVIC_SetPriority(CONFIG_DEBUG_UART_IRQn, CONFIG_IRQ_PRIO_UART, 0);
  HAL_NVIC_SetPriority(OTG_FS_IRQn, CONFIG_IRQ_PRIO_USB, 0);
  HAL_NVIC_SetPriority(OTG_HS_IRQn, CONFIG_IRQ_PRIO_USB, 0);
}

void sPlcPortInit(void){//sPlcPort端口驱动初始化(ADC/IO/DAC)
  //激光脉冲时基不在这里初始化: 时钟/时基/NVIC 由 sPlcLaserTimInit() 统一负责,
  //在 main.c 进入 FreeRTOS 调度前调用(与风扇定时器同口径)
  sPlcInputInit();
  sPlcOutputInit();
  sPlcAdcInit();
  sPlcDacInit();
}
