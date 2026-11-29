// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
// ***************************************************************************
#include "hmiLib.h"
#include "cliPort.h"
// ***************************************************************************
uint8_t dchmi_rxDat;

#if defined(CONFIG_GDDC_UART_TX_DMA_ENABLE) && (CONFIG_GDDC_UART_TX_DMA_ENABLE)
static uint8_t s_hmiTxBuf[CONFIG_GDDC_UART_TX_BUF_SIZE];
static volatile uint16_t s_hmiTxHead;
static volatile uint16_t s_hmiTxTail;
static volatile uint16_t s_hmiTxCount;
static volatile uint16_t s_hmiTxChunkLen;
static volatile uint8_t s_hmiTxBusy;
static volatile uint8_t s_hmiTxBackpressureFault;
static volatile uint32_t s_hmiTxDropCount;
static volatile uint32_t s_hmiTxErrorCount;
static DMA_HandleTypeDef s_hmiTxDma;
#endif
static volatile uint8_t s_hmiResetPending;
static volatile uint8_t s_hmiUartReady;

#if defined(CONFIG_GDDC_UART_TX_DMA_ENABLE) && (CONFIG_GDDC_UART_TX_DMA_ENABLE)
// 启动下一段连续区间的DMA发送; 调用方已关闭中断或处于主循环单线程上下文
static void prvHmiTxKick(void){
  uint16_t len;

  if((s_hmiTxBusy != 0U) || (s_hmiTxCount == 0U)){
    return;
  }
  if(s_hmiTxHead > s_hmiTxTail){
    len = (uint16_t)(s_hmiTxHead - s_hmiTxTail);
  }
  else{
    len = (uint16_t)(CONFIG_GDDC_UART_TX_BUF_SIZE - s_hmiTxTail);
  }
  s_hmiTxChunkLen = len;
  s_hmiTxBusy = 1U;
  if(HAL_UART_Transmit_DMA(&CONFIG_GDDC_UART, &s_hmiTxBuf[s_hmiTxTail], len) != HAL_OK){
    s_hmiTxBusy = 0U;
    s_hmiTxErrorCount++;
  }
}

// USART1 TX DMA2 Stream7 / Channel4 初始化; 放在自编端口文件, 避免改动CubeMX生成骨架
static void prvHmiTxDmaInit(void){
  __HAL_RCC_DMA2_CLK_ENABLE();

  s_hmiTxDma.Instance = CONFIG_GDDC_UART_TX_DMA_STREAM;
  s_hmiTxDma.Init.Channel = CONFIG_GDDC_UART_TX_DMA_CHANNEL;
  s_hmiTxDma.Init.Direction = DMA_MEMORY_TO_PERIPH;
  s_hmiTxDma.Init.PeriphInc = DMA_PINC_DISABLE;
  s_hmiTxDma.Init.MemInc = DMA_MINC_ENABLE;
  s_hmiTxDma.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
  s_hmiTxDma.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
  s_hmiTxDma.Init.Mode = DMA_NORMAL;
  s_hmiTxDma.Init.Priority = DMA_PRIORITY_MEDIUM;
  s_hmiTxDma.Init.FIFOMode = DMA_FIFOMODE_DISABLE;
  if(HAL_DMA_Init(&s_hmiTxDma) != HAL_OK){
    Error_Handler();
  }
  __HAL_LINKDMA(&CONFIG_GDDC_UART, hdmatx, s_hmiTxDma);
  HAL_NVIC_SetPriority(CONFIG_GDDC_UART_TX_DMA_IRQN, CONFIG_IRQ_PRIO_HMI_TX_DMA, 0);
  HAL_NVIC_EnableIRQ(CONFIG_GDDC_UART_TX_DMA_IRQN);
}
#endif

// ***************************************************************************
void hmiUartInit(void){
#if defined(CONFIG_GDDC_UART_TX_DMA_ENABLE) && (CONFIG_GDDC_UART_TX_DMA_ENABLE)
  prvHmiTxDmaInit();
#endif
  CONFIG_GDDC_UART.Init.BaudRate = CONFIG_GDDC_UART_BAUDRATE;
  CONFIG_GDDC_UART.Init.WordLength = UART_WORDLENGTH_8B;
  CONFIG_GDDC_UART.Init.StopBits = UART_STOPBITS_1;
  CONFIG_GDDC_UART.Init.Parity = UART_PARITY_NONE;
  CONFIG_GDDC_UART.Init.Mode = UART_MODE_TX_RX;
  CONFIG_GDDC_UART.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  CONFIG_GDDC_UART.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&CONFIG_GDDC_UART) != HAL_OK){
    Error_Handler();
  }
  HAL_UART_Receive_IT(&CONFIG_GDDC_UART, &dchmi_rxDat, 1);
  s_hmiUartReady = 1U;
  printf("%s,%d,%s:start hmi uart init......\n",__FILE__, __LINE__, __func__);
}

// P1: CLI只投递复位请求, 不在CLI任务上下文直接拼帧发送
void hmiRequestReset(void){
  s_hmiResetPending = 1U;
}

// 主循环消费复位请求; 与普通HMI帧同生产者上下文, 不会出现半帧交错
void hmiProcessResetRequest(void){
  uint8_t pending = 0U;
  uint32_t primask = __get_PRIMASK();

  __disable_irq();
  if((s_hmiUartReady != 0U) && (s_hmiResetPending != 0U)){
    pending = 1U;
    s_hmiResetPending = 0U;
  }
  __set_PRIMASK(primask);
  if(pending != 0U){
    resetGddcHmi();
  }
}

void hmiUartSendChar(uint8_t sdat){
#if defined(CONFIG_GDDC_UART_TX_DMA_ENABLE) && (CONFIG_GDDC_UART_TX_DMA_ENABLE)
  uint32_t primask = __get_PRIMASK();
  uint16_t waitMs = 0U;

  if(s_hmiUartReady == 0U){
    s_hmiTxDropCount++;
    return;
  }
  //背压超时后进入快速失败: 队列未排空时直接丢弃, 避免HMI异常时每个字节都等100ms。
  //队列与DMA都空闲后自动清除故障标志, 下一次发送恢复正常背压。
  if(s_hmiTxBackpressureFault != 0U){
    if((s_hmiTxCount == 0U) && (s_hmiTxBusy == 0U)){
      s_hmiTxBackpressureFault = 0U;
    }
    else{
      s_hmiTxDropCount++;
      return;
    }
  }
  //发送背压: 环形缓冲满时等待DMA中断排空, 不再静默丢弃HMI命令。
  //方案详情页一次刷新超过旧768B缓冲, 末尾的SetScreen会被丢掉, 表现为按键无响应。
  //等待期间保持调用前的PRIMASK; 超时(默认100ms)才计丢包, 防止HMI异常时死等。
  while(s_hmiTxCount >= CONFIG_GDDC_UART_TX_BUF_SIZE){
    if(waitMs >= CONFIG_GDDC_UART_TX_WAIT_MS){
      s_hmiTxBackpressureFault = 1U;
      s_hmiTxDropCount++;
      return;
    }
    __set_PRIMASK(primask);
    softDelayMs(1U);
    waitMs++;
  }
  __disable_irq();
  if(s_hmiTxCount < CONFIG_GDDC_UART_TX_BUF_SIZE){
    s_hmiTxBuf[s_hmiTxHead] = sdat;
    s_hmiTxHead++;
    if(s_hmiTxHead >= CONFIG_GDDC_UART_TX_BUF_SIZE){
      s_hmiTxHead = 0U;
    }
    s_hmiTxCount++;
  }
  else{
    s_hmiTxDropCount++;
  }
  prvHmiTxKick();
  __set_PRIMASK(primask);
#else
  HAL_StatusTypeDef ret;

  ret = HAL_UART_Transmit(&CONFIG_GDDC_UART, &sdat, 1, 1000);//发送一个字节
  if(ret != HAL_OK){
    printf("%s,%d,%s:hmi uart tx timeout!!!!\n",__FILE__, __LINE__, __func__);
  }
#endif
}

uint32_t hmiUartGetTxDropCount(void){
#if defined(CONFIG_GDDC_UART_TX_DMA_ENABLE) && (CONFIG_GDDC_UART_TX_DMA_ENABLE)
  return s_hmiTxDropCount;
#else
  return 0U;
#endif
}

uint32_t hmiUartGetTxErrorCount(void){
#if defined(CONFIG_GDDC_UART_TX_DMA_ENABLE) && (CONFIG_GDDC_UART_TX_DMA_ENABLE)
  return s_hmiTxErrorCount;
#else
  return 0U;
#endif
}

void hmiUartClearTxStats(void){
#if defined(CONFIG_GDDC_UART_TX_DMA_ENABLE) && (CONFIG_GDDC_UART_TX_DMA_ENABLE)
  uint32_t primask = __get_PRIMASK();

  __disable_irq();
  s_hmiTxDropCount = 0U;
  s_hmiTxErrorCount = 0U;
  __set_PRIMASK(primask);
#endif
}

#if defined(CONFIG_GDDC_UART_TX_DMA_ENABLE) && (CONFIG_GDDC_UART_TX_DMA_ENABLE)
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart){
  if(huart->Instance == CONFIG_GDDC_UART_INSTANCE){
    uint32_t primask = __get_PRIMASK();

    __disable_irq();
    if(s_hmiTxBusy != 0U){
      s_hmiTxTail = (uint16_t)(s_hmiTxTail + s_hmiTxChunkLen);
      if(s_hmiTxTail >= CONFIG_GDDC_UART_TX_BUF_SIZE){
        s_hmiTxTail -= CONFIG_GDDC_UART_TX_BUF_SIZE;
      }
      s_hmiTxCount = (uint16_t)(s_hmiTxCount - s_hmiTxChunkLen);
      s_hmiTxChunkLen = 0U;
      s_hmiTxBusy = 0U;
      prvHmiTxKick();
    }
    __set_PRIMASK(primask);
  }
}

// USART1 TX使用的DMA2 Stream7中断; 不修改CubeMX生成的stm32f4xx_it.c
void DMA2_Stream7_IRQHandler(void){
  HAL_DMA_IRQHandler(&s_hmiTxDma);
}
#endif

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart){
  if(huart->Instance == CONFIG_GDDC_UART_INSTANCE){//触摸屏串口
    queue_push(dchmi_rxDat);
    HAL_UART_Receive_IT(&CONFIG_GDDC_UART, &dchmi_rxDat, 1);
  }
  else if(huart->Instance == CONFIG_DEBUG_UART.Instance){//调试串口(CLI)
    CliPortRxFromISR();
  }
}
void HAL_UART_RxHalfCpltCallback(UART_HandleTypeDef *huart){
  if(huart->Instance == CONFIG_GDDC_UART_INSTANCE){//触摸屏串口
    queue_push(dchmi_rxDat);
    HAL_UART_Receive_IT(&CONFIG_GDDC_UART, &dchmi_rxDat, 1);
  }
}
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart){
  if(huart->Instance == CONFIG_GDDC_UART_INSTANCE){
#if defined(CONFIG_GDDC_UART_TX_DMA_ENABLE) && (CONFIG_GDDC_UART_TX_DMA_ENABLE)
    if((huart->ErrorCode & HAL_UART_ERROR_DMA) != 0U){
      s_hmiTxBusy = 0U;
      s_hmiTxErrorCount++;
    }
#endif
    HAL_UART_Receive_IT(&CONFIG_GDDC_UART, &dchmi_rxDat, 1);
  }
  else if(huart->Instance == CONFIG_DEBUG_UART.Instance){//调试串口(CLI)
    CliPortErrorFromISR();
  }
}
void hmiUartErrorReset(void){
  //检测串口发生错误重新启动接收
  if(CONFIG_GDDC_UART.RxState == HAL_UART_STATE_READY){
    HAL_UART_Receive_IT(&CONFIG_GDDC_UART, &dchmi_rxDat, 1);
  }
}


