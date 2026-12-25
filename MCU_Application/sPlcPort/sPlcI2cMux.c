//----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
//----------------------------------------------------------------------------
// sPlcI2cMux.c - PCA9546 I2C 多路复用器通用端口层实现(板级无关)
// 总线句柄经 CONFIG_I2CMUX_BUS 宏、复位脚经 SET_I2CMUX_RESET 宏由板级提供;
// 多任务共用一路硬件 I2C 时, 由本模块互斥锁串行化"选通通道 + 收发"整段事务。
#include "sPlcI2cMux.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

static SemaphoreHandle_t s_muxMutex = NULL;
static sPlcI2cMuxChannel_t s_lastChannel = SPLC_I2CMUX_CH_NONE;

// 是否可阻塞取锁: 中断上下文或调度器尚未运行时不可阻塞, 降级为直连访问
static BaseType_t prv_can_block(void){
  if(__get_IPSR() != 0U){
    return pdFALSE;
  }
  if(xTaskGetSchedulerState() != taskSCHEDULER_RUNNING){
    return pdFALSE;
  }
  return pdTRUE;
}

// 已持锁/无需加锁时的通道选通; 成功才刷新缓存通道
static HAL_StatusTypeDef prv_select_locked(sPlcI2cMuxChannel_t channel){
  uint8_t ctrl = (uint8_t)channel;
  HAL_StatusTypeDef st;

  if((channel & 0xF0U) != 0U){// 仅低 4 位有效
    return HAL_ERROR;
  }
  st = HAL_I2C_Master_Transmit(&CONFIG_I2CMUX_BUS, CONFIG_I2CMUX_DEV_ADDR, &ctrl, 1,
                                CONFIG_I2CMUX_XFER_TIMEOUT_MS);
  if(st == HAL_OK){
    s_lastChannel = channel;
  }
  return st;
}

HAL_StatusTypeDef sPlcI2cMuxInit(void){
  if(s_muxMutex == NULL){
    s_muxMutex = xSemaphoreCreateMutex();
  }

  // 硬件复位: 低电平保持 10ms, 释放后等 5ms 稳定(复位时序为初始化一次性操作, 用忙等)
  SET_I2CMUX_RESET(GPIO_PIN_RESET);
  softDelayMs(10);
  SET_I2CMUX_RESET(GPIO_PIN_SET);
  softDelayMs(5);

  s_lastChannel = SPLC_I2CMUX_CH_NONE;
  return sPlcI2cMuxSelectChannel(SPLC_I2CMUX_CH_NONE);
}

HAL_StatusTypeDef sPlcI2cMuxSelectChannel(sPlcI2cMuxChannel_t channel){
  HAL_StatusTypeDef st = HAL_ERROR;

  if((s_muxMutex != NULL) && prv_can_block()){
    if(xSemaphoreTake(s_muxMutex, pdMS_TO_TICKS(CONFIG_I2CMUX_LOCK_TIMEOUT_MS)) == pdTRUE){
      st = prv_select_locked(channel);
      (void)xSemaphoreGive(s_muxMutex);
    }
    else{
      st = HAL_BUSY;// 取锁超时: 不直连, 避免与其他任务撕裂总线
    }
  }
  else{
    st = prv_select_locked(channel);
  }
  return st;
}

HAL_StatusTypeDef sPlcI2cMuxReadChannel(sPlcI2cMuxChannel_t *pChannel){
  HAL_StatusTypeDef st = HAL_ERROR;
  uint8_t val = 0;

  if(pChannel == NULL){
    return HAL_ERROR;
  }
  if((s_muxMutex != NULL) && prv_can_block()){
    if(xSemaphoreTake(s_muxMutex, pdMS_TO_TICKS(CONFIG_I2CMUX_LOCK_TIMEOUT_MS)) == pdTRUE){
      st = HAL_I2C_Master_Receive(&CONFIG_I2CMUX_BUS, CONFIG_I2CMUX_DEV_ADDR, &val, 1,
                                  CONFIG_I2CMUX_XFER_TIMEOUT_MS);
      (void)xSemaphoreGive(s_muxMutex);
    }
    else{
      st = HAL_BUSY;
    }
  }
  else{
    st = HAL_I2C_Master_Receive(&CONFIG_I2CMUX_BUS, CONFIG_I2CMUX_DEV_ADDR, &val, 1,
                                CONFIG_I2CMUX_XFER_TIMEOUT_MS);
  }
  if(st == HAL_OK){
    *pChannel = (sPlcI2cMuxChannel_t)val;
  }
  return st;
}

// 取锁后确保 mux 已选通目标通道(与缓存一致则不重复写)
static HAL_StatusTypeDef prv_ensure_channel_locked(sPlcI2cMuxChannel_t channel){
  if(channel == s_lastChannel){
    return HAL_OK;
  }
  return prv_select_locked(channel);
}

HAL_StatusTypeDef sPlcI2cMuxTx(uint8_t devAddr, sPlcI2cMuxChannel_t channel,
                               const uint8_t *data, uint16_t len){
  HAL_StatusTypeDef st = HAL_ERROR;

  if((data == NULL) || (len == 0U)){
    return HAL_ERROR;
  }
  if((s_muxMutex != NULL) && prv_can_block()){
    if(xSemaphoreTake(s_muxMutex, pdMS_TO_TICKS(CONFIG_I2CMUX_LOCK_TIMEOUT_MS)) == pdTRUE){
      if(prv_ensure_channel_locked(channel) == HAL_OK){
        st = HAL_I2C_Master_Transmit(&CONFIG_I2CMUX_BUS, devAddr, (uint8_t *)data, len,
                                    CONFIG_I2CMUX_XFER_TIMEOUT_MS);
      }
      (void)xSemaphoreGive(s_muxMutex);
    }
    else{
      st = HAL_BUSY;
    }
  }
  else{
    if(prv_ensure_channel_locked(channel) == HAL_OK){
      st = HAL_I2C_Master_Transmit(&CONFIG_I2CMUX_BUS, devAddr, (uint8_t *)data, len,
                                  CONFIG_I2CMUX_XFER_TIMEOUT_MS);
    }
  }
  return st;
}

HAL_StatusTypeDef sPlcI2cMuxRx(uint8_t devAddr, sPlcI2cMuxChannel_t channel,
                               uint8_t *buf, uint16_t len){
  HAL_StatusTypeDef st = HAL_ERROR;

  if((buf == NULL) || (len == 0U)){
    return HAL_ERROR;
  }
  if((s_muxMutex != NULL) && prv_can_block()){
    if(xSemaphoreTake(s_muxMutex, pdMS_TO_TICKS(CONFIG_I2CMUX_LOCK_TIMEOUT_MS)) == pdTRUE){
      if(prv_ensure_channel_locked(channel) == HAL_OK){
        st = HAL_I2C_Master_Receive(&CONFIG_I2CMUX_BUS, devAddr, buf, len,
                                    CONFIG_I2CMUX_XFER_TIMEOUT_MS);
      }
      (void)xSemaphoreGive(s_muxMutex);
    }
    else{
      st = HAL_BUSY;
    }
  }
  else{
    if(prv_ensure_channel_locked(channel) == HAL_OK){
      st = HAL_I2C_Master_Receive(&CONFIG_I2CMUX_BUS, devAddr, buf, len,
                                  CONFIG_I2CMUX_XFER_TIMEOUT_MS);
    }
  }
  return st;
}

HAL_StatusTypeDef sPlcI2cMuxMemTx(uint8_t devAddr, sPlcI2cMuxChannel_t channel,
                                  uint8_t memAddr, const uint8_t *data, uint16_t len){
  HAL_StatusTypeDef st = HAL_ERROR;

  if((data == NULL) || (len == 0U)){
    return HAL_ERROR;
  }
  if((s_muxMutex != NULL) && prv_can_block()){
    if(xSemaphoreTake(s_muxMutex, pdMS_TO_TICKS(CONFIG_I2CMUX_LOCK_TIMEOUT_MS)) == pdTRUE){
      if(prv_ensure_channel_locked(channel) == HAL_OK){
        st = HAL_I2C_Mem_Write(&CONFIG_I2CMUX_BUS, devAddr, memAddr, I2C_MEMADD_SIZE_8BIT,
                               (uint8_t *)data, len, CONFIG_I2CMUX_XFER_TIMEOUT_MS);
      }
      (void)xSemaphoreGive(s_muxMutex);
    }
    else{
      st = HAL_BUSY;
    }
  }
  else{
    if(prv_ensure_channel_locked(channel) == HAL_OK){
      st = HAL_I2C_Mem_Write(&CONFIG_I2CMUX_BUS, devAddr, memAddr, I2C_MEMADD_SIZE_8BIT,
                             (uint8_t *)data, len, CONFIG_I2CMUX_XFER_TIMEOUT_MS);
    }
  }
  return st;
}

HAL_StatusTypeDef sPlcI2cMuxMemRx(uint8_t devAddr, sPlcI2cMuxChannel_t channel,
                                  uint8_t memAddr, uint8_t *buf, uint16_t len){
  HAL_StatusTypeDef st = HAL_ERROR;

  if((buf == NULL) || (len == 0U)){
    return HAL_ERROR;
  }
  if((s_muxMutex != NULL) && prv_can_block()){
    if(xSemaphoreTake(s_muxMutex, pdMS_TO_TICKS(CONFIG_I2CMUX_LOCK_TIMEOUT_MS)) == pdTRUE){
      if(prv_ensure_channel_locked(channel) == HAL_OK){
        st = HAL_I2C_Mem_Read(&CONFIG_I2CMUX_BUS, devAddr, memAddr, I2C_MEMADD_SIZE_8BIT,
                              buf, len, CONFIG_I2CMUX_XFER_TIMEOUT_MS);
      }
      (void)xSemaphoreGive(s_muxMutex);
    }
    else{
      st = HAL_BUSY;
    }
  }
  else{
    if(prv_ensure_channel_locked(channel) == HAL_OK){
      st = HAL_I2C_Mem_Read(&CONFIG_I2CMUX_BUS, devAddr, memAddr, I2C_MEMADD_SIZE_8BIT,
                            buf, len, CONFIG_I2CMUX_XFER_TIMEOUT_MS);
    }
  }
  return st;
}
