//----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
//----------------------------------------------------------------------------
// sPlcI2cMux.c - PCA9546 I2C 多路复用器通用端口层实现(板级无关)
// 2026-12-28 总线抽象改造: 不再直接调用 HAL_I2C_*，全部经 sPlcI2cBus 公共层:
//   - 根总线: sPlcBusFind(CONFIG_I2CMUX_BUS_NAME), 由板级注册(如 "i2c2");
//   - 单通道收发(CH0~CH3): 走 sPlcBusFindSegment() 找到的 MUX 下游段总线
//     ("i2c2.mux0.ch0"~"ch3"), 段总线自动完成"选通通道+收发"原子事务并持根锁;
//   - 任意多通道掩码/未注册段时的兼容路径: 先写 MUX 通道寄存器, 再对根总线收发。
// 原有对外 API 与 HAL_StatusTypeDef 返回值保持不变。
#include "sPlcI2cMux.h"
#include "sPlcI2cBus.h"

static HAL_StatusTypeDef prv_mapBusStatus(sPlcBusStatus_t st){
  switch(st){
    case SPLC_BUS_OK:      return HAL_OK;
    case SPLC_BUS_BUSY:    return HAL_BUSY;
    case SPLC_BUS_TIMEOUT: return HAL_TIMEOUT;
    default:               return HAL_ERROR;
  }
}

static sPlcBus_t *prv_rootBus(void){
  return sPlcBusFind(CONFIG_I2CMUX_BUS_NAME);
}

// 直接写 PCA9546 控制寄存器(经根 I2C 总线实例, 自身为一次原子写事务)
static HAL_StatusTypeDef prv_select_locked(sPlcI2cMuxChannel_t channel){
  sPlcBus_t *bus = prv_rootBus();
  uint8_t ctrl = (uint8_t)channel;
  sPlcBusStatus_t st;

  if((channel & 0xF0U) != 0U){// 仅低 4 位有效
    return HAL_ERROR;
  }
  if(bus == NULL){
    return HAL_ERROR;
  }
  st = sPlcI2cWrite(bus, CONFIG_I2CMUX_DEV_ADDR, &ctrl, 1U);
  return prv_mapBusStatus(st);
}

// 单通道(CH0~CH3)对应的下游段总线; 非单通道掩码返回 NULL
static sPlcBus_t *prv_channel_segment(sPlcI2cMuxChannel_t channel){
  sPlcBus_t *root = prv_rootBus();
  if(root == NULL){
    return NULL;
  }
  if((channel != SPLC_I2CMUX_CH0) && (channel != SPLC_I2CMUX_CH1) &&
     (channel != SPLC_I2CMUX_CH2) && (channel != SPLC_I2CMUX_CH3)){
    return NULL;
  }
  return sPlcBusFindSegment(root, (uint8_t)channel);
}

HAL_StatusTypeDef sPlcI2cMuxInit(void){
  // 硬件复位: 低电平保持 10ms, 释放后等 5ms 稳定(复位时序为初始化一次性操作, 用忙等)
  SET_I2CMUX_RESET(GPIO_PIN_RESET);
  softDelayMs(10);
  SET_I2CMUX_RESET(GPIO_PIN_SET);
  softDelayMs(5);

  return sPlcI2cMuxSelectChannel(SPLC_I2CMUX_CH_NONE);
}

HAL_StatusTypeDef sPlcI2cMuxSelectChannel(sPlcI2cMuxChannel_t channel){
  return prv_select_locked(channel);
}

HAL_StatusTypeDef sPlcI2cMuxReadChannel(sPlcI2cMuxChannel_t *pChannel){
  sPlcBus_t *bus = prv_rootBus();
  uint8_t val = 0U;
  sPlcBusStatus_t st;

  if((pChannel == NULL) || (bus == NULL)){
    return HAL_ERROR;
  }
  st = sPlcI2cRead(bus, CONFIG_I2CMUX_DEV_ADDR, &val, 1U);
  if(st == SPLC_BUS_OK){
    *pChannel = (sPlcI2cMuxChannel_t)val;
  }
  return prv_mapBusStatus(st);
}

// 兼容多通道掩码/未注册段: 先选通, 再在根总线上收发
static HAL_StatusTypeDef prv_root_tx(sPlcI2cMuxChannel_t channel, uint8_t devAddr,
                                     const uint8_t *data, uint16_t len){
  sPlcBus_t *bus = prv_rootBus();
  if(bus == NULL){
    return HAL_ERROR;
  }
  if(prv_select_locked(channel) != HAL_OK){
    return HAL_ERROR;
  }
  return prv_mapBusStatus(sPlcI2cWrite(bus, devAddr, data, len));
}

static HAL_StatusTypeDef prv_root_rx(sPlcI2cMuxChannel_t channel, uint8_t devAddr,
                                     uint8_t *buf, uint16_t len){
  sPlcBus_t *bus = prv_rootBus();
  if(bus == NULL){
    return HAL_ERROR;
  }
  if(prv_select_locked(channel) != HAL_OK){
    return HAL_ERROR;
  }
  return prv_mapBusStatus(sPlcI2cRead(bus, devAddr, buf, len));
}

HAL_StatusTypeDef sPlcI2cMuxTx(uint8_t devAddr, sPlcI2cMuxChannel_t channel,
                               const uint8_t *data, uint16_t len){
  sPlcBus_t *seg;
  if((data == NULL) || (len == 0U)){
    return HAL_ERROR;
  }
  seg = prv_channel_segment(channel);
  if(seg != NULL){
    return prv_mapBusStatus(sPlcI2cWrite(seg, devAddr, data, len));
  }
  return prv_root_tx(channel, devAddr, data, len);
}

HAL_StatusTypeDef sPlcI2cMuxRx(uint8_t devAddr, sPlcI2cMuxChannel_t channel,
                               uint8_t *buf, uint16_t len){
  sPlcBus_t *seg;
  if((buf == NULL) || (len == 0U)){
    return HAL_ERROR;
  }
  seg = prv_channel_segment(channel);
  if(seg != NULL){
    return prv_mapBusStatus(sPlcI2cRead(seg, devAddr, buf, len));
  }
  return prv_root_rx(channel, devAddr, buf, len);
}

HAL_StatusTypeDef sPlcI2cMuxMemTx(uint8_t devAddr, sPlcI2cMuxChannel_t channel,
                                  uint8_t memAddr, const uint8_t *data, uint16_t len){
  sPlcBus_t *seg;
  if((data == NULL) || (len == 0U)){
    return HAL_ERROR;
  }
  seg = prv_channel_segment(channel);
  if(seg != NULL){
    return prv_mapBusStatus(sPlcI2cMemWrite(seg, devAddr, memAddr, data, len));
  }
  if(prv_select_locked(channel) != HAL_OK){
    return HAL_ERROR;
  }
  return prv_mapBusStatus(sPlcI2cMemWrite(prv_rootBus(), devAddr, memAddr, data, len));
}

HAL_StatusTypeDef sPlcI2cMuxMemRx(uint8_t devAddr, sPlcI2cMuxChannel_t channel,
                                  uint8_t memAddr, uint8_t *buf, uint16_t len){
  sPlcBus_t *seg;
  if((buf == NULL) || (len == 0U)){
    return HAL_ERROR;
  }
  seg = prv_channel_segment(channel);
  if(seg != NULL){
    return prv_mapBusStatus(sPlcI2cMemRead(seg, devAddr, memAddr, buf, len));
  }
  if(prv_select_locked(channel) != HAL_OK){
    return HAL_ERROR;
  }
  return prv_mapBusStatus(sPlcI2cMemRead(prv_rootBus(), devAddr, memAddr, buf, len));
}
