// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcSpiBus.c - SPI 总线适配器实现(软件位 bang / 硬件 HAL SPI)
#include "sPlcSpiBus.h"

#define SPLC_SPI_SOFT_MAX      4U    // 软件 SPI 实例上限
#define SPLC_SPI_HW_MAX        4U    // 硬件 SPI 实例上限
#define SPLC_SPI_LOCK_TIMEOUT  200U  // 事务取根总线锁超时 ms

//***************************************************************************
// 软件模拟 SPI
//***************************************************************************
static sPlcSpiSoftCtx_t s_spiSoftPool[SPLC_SPI_SOFT_MAX];

static sPlcBusStatus_t prv_softSpiXfer(void *vctx, const uint8_t *tx, uint8_t *rx, uint16_t len, uint32_t timeoutMs){
  const sPlcSpiSoftCtx_t *ctx = (const sPlcSpiSoftCtx_t *)vctx;
  uint16_t i;
  uint8_t bit;
  (void)timeoutMs;

  if((ctx == NULL) || (ctx->setSck == NULL) || (ctx->setMosi == NULL)){
    return SPLC_BUS_PARAM;
  }
  for(i = 0U; i < len; i++){
    uint8_t out = (tx != NULL) ? tx[i] : 0xFFU; // 只读时 MOSI 维持高
    uint8_t in = 0U;
    for(bit = 0U; bit < 8U; bit++){
      ctx->setMosi(((out & 0x80U) != 0U) ? 1U : 0U);
      softDelayUs(ctx->delayUs);
      if(ctx->idleHigh != 0U){
        // 空闲高: 下降沿采样(DAC8568 位 bang 原口径)
        ctx->setSck(0U);
        softDelayUs(ctx->delayUs);
        in = (uint8_t)(in << 1);
        ctx->setSck(1U);
      }
      else{
        // 空闲低: 上升沿采样
        ctx->setSck(1U);
        softDelayUs(ctx->delayUs);
        in = (uint8_t)(in << 1);
        ctx->setSck(0U);
      }
      out = (uint8_t)(out << 1);
      softDelayUs(ctx->delayUs);
    }
    if(rx != NULL){
      rx[i] = in;
    }
  }
  return SPLC_BUS_OK;
}

static void prv_softSpiSetCs(void *vctx, uint8_t asserted){
  const sPlcSpiSoftCtx_t *ctx = (const sPlcSpiSoftCtx_t *)vctx;
  if((ctx != NULL) && (ctx->setCs != NULL)){
    ctx->setCs(asserted);
  }
}

static const sPlcSpiOps_t s_spiSoftOps = {
  .xfer = prv_softSpiXfer,
  .setCs = prv_softSpiSetCs
};

//***************************************************************************
// 硬件 SPI(HAL)
//***************************************************************************
typedef struct {
  SPI_HandleTypeDef *hspi;
  void (*setCs)(uint8_t asserted);
  uint32_t timeoutMs;
} sPlcSpiHwCtx_t;

static sPlcSpiHwCtx_t s_spiHwPool[SPLC_SPI_HW_MAX];

static sPlcBusStatus_t prv_mapSpiHalStatus(HAL_StatusTypeDef st){
  switch(st){
    case HAL_OK:      return SPLC_BUS_OK;
    case HAL_BUSY:    return SPLC_BUS_BUSY;
    case HAL_TIMEOUT: return SPLC_BUS_TIMEOUT;
    default:          return SPLC_BUS_ERR;
  }
}

static sPlcBusStatus_t prv_hwSpiXfer(void *vctx, const uint8_t *tx, uint8_t *rx, uint16_t len, uint32_t timeoutMs){
  sPlcSpiHwCtx_t *ctx = (sPlcSpiHwCtx_t *)vctx;
  uint32_t to;
  HAL_StatusTypeDef st;

  if((ctx == NULL) || (ctx->hspi == NULL)){
    return SPLC_BUS_PARAM;
  }
  if(len == 0U){
    return SPLC_BUS_OK;
  }
  to = (timeoutMs == 0U) ? ctx->timeoutMs : timeoutMs;
  if((tx != NULL) && (rx != NULL)){
    st = HAL_SPI_TransmitReceive(ctx->hspi, (uint8_t *)tx, rx, len, to);
  }
  else if(tx != NULL){
    st = HAL_SPI_Transmit(ctx->hspi, (uint8_t *)tx, len, to);
  }
  else if(rx != NULL){
    st = HAL_SPI_Receive(ctx->hspi, rx, len, to);
  }
  else{
    return SPLC_BUS_PARAM;
  }
  return prv_mapSpiHalStatus(st);
}

static void prv_hwSpiSetCs(void *vctx, uint8_t asserted){
  sPlcSpiHwCtx_t *ctx = (sPlcSpiHwCtx_t *)vctx;
  if((ctx != NULL) && (ctx->setCs != NULL)){
    ctx->setCs(asserted);
  }
}

static const sPlcSpiOps_t s_spiHwOps = {
  .xfer = prv_hwSpiXfer,
  .setCs = prv_hwSpiSetCs
};

//***************************************************************************
// 注册与事务
//***************************************************************************
sPlcBus_t *sPlcSpiSoftAdd(const char *name, const sPlcSpiSoftCtx_t *soft){
  uint8_t i;
  sPlcBus_t *bus;
  if((name == NULL) || (soft == NULL)){
    return NULL;
  }
  for(i = 0U; i < SPLC_SPI_SOFT_MAX; i++){
    if(s_spiSoftPool[i].setSck == NULL){
      s_spiSoftPool[i] = *soft;
      bus = sPlcBusRegister(name, SPLC_BUS_TYPE_SPI, &s_spiSoftOps, &s_spiSoftPool[i]);
      if(bus != NULL){
        bus->backend = SPLC_BUS_BACKEND_SOFT;
      }
      return bus;
    }
  }
  return NULL;
}

sPlcBus_t *sPlcSpiHwAdd(const char *name, SPI_HandleTypeDef *hspi, void (*setCs)(uint8_t asserted), uint32_t timeoutMs){
  uint8_t i;
  sPlcBus_t *bus;
  if((name == NULL) || (hspi == NULL)){
    return NULL;
  }
  for(i = 0U; i < SPLC_SPI_HW_MAX; i++){
    if(s_spiHwPool[i].hspi == NULL){
      s_spiHwPool[i].hspi = hspi;
      s_spiHwPool[i].setCs = setCs;
      s_spiHwPool[i].timeoutMs = (timeoutMs == 0U) ? SPLC_BUS_DEFAULT_TIMEOUT : timeoutMs;
      bus = sPlcBusRegister(name, SPLC_BUS_TYPE_SPI, &s_spiHwOps, &s_spiHwPool[i]);
      if(bus != NULL){
        bus->backend = SPLC_BUS_BACKEND_HW;
      }
      return bus;
    }
  }
  return NULL;
}

sPlcBusStatus_t sPlcSpiTransaction(sPlcBus_t *bus, const uint8_t *tx, uint8_t *rx, uint16_t len){
  return sPlcSpiTransaction2(bus, tx, rx, len, NULL, NULL, 0U);
}

sPlcBusStatus_t sPlcSpiTransaction2(sPlcBus_t *bus,
                                    const uint8_t *tx1, uint8_t *rx1, uint16_t len1,
                                    const uint8_t *tx2, uint8_t *rx2, uint16_t len2){
  const sPlcSpiOps_t *ops;
  sPlcBusStatus_t st = SPLC_BUS_OK;
  uint8_t locked = 0U;
  sPlcBus_t *root;

  if((bus == NULL) || (bus->type != SPLC_BUS_TYPE_SPI) || (bus->ops == NULL) ||
     ((len1 == 0U) && (len2 == 0U)) ||
     ((len1 > 0U) && (tx1 == NULL) && (rx1 == NULL)) ||
     ((len2 > 0U) && (tx2 == NULL) && (rx2 == NULL))){
    return SPLC_BUS_PARAM;
  }
  ops = (const sPlcSpiOps_t *)bus->ops;
  if(ops->xfer == NULL){
    return SPLC_BUS_UNSUPPORTED;
  }
  st = sPlcBusLock(bus, SPLC_SPI_LOCK_TIMEOUT, &locked);
  if(st != SPLC_BUS_OK){
    return st;
  }
  root = sPlcBusRoot(bus); // SPI 当前无 MUX 段, root 即本实例
  if(ops->setCs != NULL){
    ops->setCs(root->ctx, 1U);
  }
  if(len1 > 0U){
    st = ops->xfer(root->ctx, tx1, rx1, len1, 0U);
  }
  if((st == SPLC_BUS_OK) && (len2 > 0U)){
    st = ops->xfer(root->ctx, tx2, rx2, len2, 0U);
  }
  if(ops->setCs != NULL){
    ops->setCs(root->ctx, 0U);
  }
  sPlcBusUnlock(bus, locked);
  return st;
}
