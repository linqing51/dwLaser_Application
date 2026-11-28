// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// bootTerm.c - bootloader 裸机调试终端板级移植实现
// 职责: 调试串口(CONFIG_DEBUG_UART = huart3)底层有界轮询写入
// bootloader 无 FreeRTOS, 不使用互斥量; 本文件是唯一与硬件耦合的终端输出模块
#include "term.h"
#include "main.h"
#include "BoardConfig.h"

// 串口发送阻塞(丢弃字符)计数, 供现场调试观察; 零初始化归入 ZI, 不占 Flash
volatile uint32_t termUartStall;

// 板级初始化: 裸机无需创建互斥量, 保留空实现以匹配 term 抽象接口
void term_port_init(void){
}

// 板级底层写: 有界轮询 TXE 后直接写 DR, 不依赖 HAL 阻塞与 uwTick
static void prv_raw_write(const uint8_t *buf, size_t len){
  size_t i;

  for(i = 0; i < len; i++){
    uint32_t wait;
    for(wait = 0; wait < TERM_TXE_TIMEOUT; wait++){
      if(__HAL_UART_GET_FLAG(&CONFIG_DEBUG_UART, UART_FLAG_TXE) != RESET){
        break;
      }
    }
    if(wait >= TERM_TXE_TIMEOUT){
      // 串口卡死: 丢弃该字符, 不永久阻塞
      termUartStall++;
      continue;
    }
    CONFIG_DEBUG_UART.Instance->DR = buf[i];
  }
}

void term_port_write(const char *buf, size_t len){
  if((buf == NULL) || (len == 0)){
    return;
  }
  // 裸机单执行流, 无需加锁, 直接轮询输出
  prv_raw_write((const uint8_t *)buf, len);
}
