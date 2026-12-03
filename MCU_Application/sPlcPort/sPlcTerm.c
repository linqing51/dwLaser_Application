// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcTerm.c - G5_TRI_A1_20260915 板级终端移植实现
// 职责: 调试串口(CONFIG_DEBUG_UART = huart3)底层有界轮询写入、FreeRTOS 互斥串行化
// 本文件直接依赖 HAL 与板级配置, 是唯一与硬件耦合的终端输出模块
#include "term.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "main.h"
#include "BoardConfig.h"

// 终端输出互斥量(多任务串行化, 防止字符交错)
static SemaphoreHandle_t s_termMutex = NULL;

// 串口发送阻塞(丢弃字符)计数, 供现场调试观察
volatile uint32_t termUartStall = 0;

void term_port_init(void){
  if(s_termMutex == NULL){
    s_termMutex = xSemaphoreCreateMutex();
    configASSERT(s_termMutex);
  }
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

// 是否可阻塞获取互斥量: 中断内或调度器未运行时不可阻塞
static BaseType_t prv_can_block(void){
  if(__get_IPSR() != 0U){
    return pdFALSE;
  }
  if(xTaskGetSchedulerState() != taskSCHEDULER_RUNNING){
    return pdFALSE;
  }
  return pdTRUE;
}

void term_port_write(const char *buf, size_t len){
  if((buf == NULL) || (len == 0)){
    return;
  }
  if((prv_can_block() == pdTRUE) && (s_termMutex != NULL)){
    if(xSemaphoreTake(s_termMutex, pdMS_TO_TICKS(TERM_LOCK_TIMEOUT_MS)) == pdTRUE){
      prv_raw_write((const uint8_t *)buf, len);
      (void)xSemaphoreGive(s_termMutex);
    }
    else{
      // 取锁超时: 降级直接输出, 避免死等
      prv_raw_write((const uint8_t *)buf, len);
    }
  }
  else{
    // 启动前/中断内: 直接输出不阻塞
    prv_raw_write((const uint8_t *)buf, len);
  }
}
