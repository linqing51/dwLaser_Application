// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcI2cBus.c - I2C 总线适配器实现(硬件 I2C / GPIO 位 bang / MUX 下游段)
#include "sPlcI2cBus.h"

#define SPLC_I2C_HW_MAX        4U     // 硬件 I2C 适配器上限
#define SPLC_I2C_SOFT_MAX      4U     // 软件 I2C 适配器上限
#define SPLC_I2C_LOCK_TIMEOUT  200U   // 普通事务取根总线锁超时 ms
#define SPLC_I2C_SOFT_ACK_LOOP 200000U // 软 I2C 等 ACK 最大轮询次数(沿用旧 hdc1080 驱动)
#define SPLC_I2C_SOFT_PROBE_ACK_LOOP 2000U // 地址扫描专用 ACK 轮询上限(缩短无器件地址耗时)

//***************************************************************************
// 硬件 I2C 适配器(HAL)
//***************************************************************************
typedef struct {
  I2C_HandleTypeDef *hi2c;
  uint32_t timeoutMs;
} sPlcI2cHwCtx_t;

static sPlcI2cHwCtx_t s_hwCtxPool[SPLC_I2C_HW_MAX];

static sPlcBusStatus_t prv_mapHalStatus(HAL_StatusTypeDef st){
  switch(st){
    case HAL_OK:      return SPLC_BUS_OK;
    case HAL_BUSY:    return SPLC_BUS_BUSY;
    case HAL_TIMEOUT: return SPLC_BUS_TIMEOUT;
    default:          return SPLC_BUS_NACK;// HAL_ERROR 多为地址/数据无应答
  }
}

static uint32_t prv_timeout(const sPlcI2cHwCtx_t *ctx, uint32_t timeoutMs){
  return (timeoutMs == 0U) ? ctx->timeoutMs : timeoutMs;
}

static sPlcBusStatus_t prv_hwWrite(void *vctx, uint8_t addr8, const uint8_t *data, uint16_t len, uint32_t timeoutMs){
  sPlcI2cHwCtx_t *ctx = (sPlcI2cHwCtx_t *)vctx;
  if((ctx == NULL) || (ctx->hi2c == NULL)){
    return SPLC_BUS_PARAM;
  }
  return prv_mapHalStatus(HAL_I2C_Master_Transmit(ctx->hi2c, addr8, (uint8_t *)data, len, prv_timeout(ctx, timeoutMs)));
}

static sPlcBusStatus_t prv_hwRead(void *vctx, uint8_t addr8, uint8_t *buf, uint16_t len, uint32_t timeoutMs){
  sPlcI2cHwCtx_t *ctx = (sPlcI2cHwCtx_t *)vctx;
  if((ctx == NULL) || (ctx->hi2c == NULL)){
    return SPLC_BUS_PARAM;
  }
  return prv_mapHalStatus(HAL_I2C_Master_Receive(ctx->hi2c, addr8, buf, len, prv_timeout(ctx, timeoutMs)));
}

static sPlcBusStatus_t prv_hwMemWrite(void *vctx, uint8_t addr8, uint8_t memAddr, const uint8_t *data, uint16_t len, uint32_t timeoutMs){
  sPlcI2cHwCtx_t *ctx = (sPlcI2cHwCtx_t *)vctx;
  if((ctx == NULL) || (ctx->hi2c == NULL)){
    return SPLC_BUS_PARAM;
  }
  return prv_mapHalStatus(HAL_I2C_Mem_Write(ctx->hi2c, addr8, memAddr, I2C_MEMADD_SIZE_8BIT,
                                            (uint8_t *)data, len, prv_timeout(ctx, timeoutMs)));
}

static sPlcBusStatus_t prv_hwMemRead(void *vctx, uint8_t addr8, uint8_t memAddr, uint8_t *buf, uint16_t len, uint32_t timeoutMs){
  sPlcI2cHwCtx_t *ctx = (sPlcI2cHwCtx_t *)vctx;
  if((ctx == NULL) || (ctx->hi2c == NULL)){
    return SPLC_BUS_PARAM;
  }
  return prv_mapHalStatus(HAL_I2C_Mem_Read(ctx->hi2c, addr8, memAddr, I2C_MEMADD_SIZE_8BIT,
                                           buf, len, prv_timeout(ctx, timeoutMs)));
}

static sPlcBusStatus_t prv_hwProbe(void *vctx, uint8_t addr8, uint32_t timeoutMs){
  sPlcI2cHwCtx_t *ctx = (sPlcI2cHwCtx_t *)vctx;
  if((ctx == NULL) || (ctx->hi2c == NULL)){
    return SPLC_BUS_PARAM;
  }
  return prv_mapHalStatus(HAL_I2C_IsDeviceReady(ctx->hi2c, addr8, 1U, prv_timeout(ctx, timeoutMs)));
}

static const sPlcI2cOps_t s_hwOps = {
  .write = prv_hwWrite,
  .read = prv_hwRead,
  .memWrite = prv_hwMemWrite,
  .memRead = prv_hwMemRead,
  .probe = prv_hwProbe
};

//***************************************************************************
// 软件模拟 I2C 适配器(原 hdc1080.c 内联位 bang 上收为公共适配器)
//***************************************************************************
static sPlcI2cSoftCtx_t s_softCtxPool[SPLC_I2C_SOFT_MAX];

static void prv_softDelay(const sPlcI2cSoftCtx_t *ctx){
  softDelayUs(ctx->delayUs);
}

static void prv_softStart(const sPlcI2cSoftCtx_t *ctx){
  // SDA 下降沿产生 START(SCL 高期间)
  ctx->setSda(1U);
  ctx->setScl(1U);
  prv_softDelay(ctx);
  ctx->setSda(0U);
  prv_softDelay(ctx);
  ctx->setScl(0U);
  prv_softDelay(ctx);
}

static void prv_softStop(const sPlcI2cSoftCtx_t *ctx){
  // SDA 上升沿产生 STOP(SCL 高期间)
  ctx->setSda(0U);
  ctx->setScl(1U);
  prv_softDelay(ctx);
  ctx->setSda(1U);
  prv_softDelay(ctx);
}

// 发送 1 字节并等待从机 ACK; ackMax 为 ACK 轮询上限, 成功返回 OK
static sPlcBusStatus_t prv_softWriteByteLimit(const sPlcI2cSoftCtx_t *ctx, uint8_t data, uint32_t ackMax){
  uint8_t i;
  uint32_t timeout = 0U;

  for(i = 0U; i < 8U; i++){
    ctx->setSda(((data & 0x80U) != 0U) ? 1U : 0U);
    prv_softDelay(ctx);
    ctx->setScl(1U);
    prv_softDelay(ctx);
    ctx->setScl(0U);
    prv_softDelay(ctx);
    data = (uint8_t)(data << 1);
  }
  // 释放 SDA, 在第 9 个时钟采样 ACK(低有效)
  ctx->setSda(1U);
  prv_softDelay(ctx);
  ctx->setScl(1U);
  prv_softDelay(ctx);
  while(ctx->getSda() != 0U){
    timeout++;
    if(timeout > ackMax){
      ctx->setScl(0U);
      prv_softDelay(ctx);
      return SPLC_BUS_NACK;
    }
  }
  ctx->setScl(0U);
  prv_softDelay(ctx);
  return SPLC_BUS_OK;
}

static sPlcBusStatus_t prv_softWriteByte(const sPlcI2cSoftCtx_t *ctx, uint8_t data){
  return prv_softWriteByteLimit(ctx, data, SPLC_I2C_SOFT_ACK_LOOP);
}

// 读 1 字节; ack=1 发送 ACK(继续读), ack=0 发送 NACK(最后一个字节)
static uint8_t prv_softReadByte(const sPlcI2cSoftCtx_t *ctx, uint8_t ack){
  uint8_t i, data = 0U;

  for(i = 0U; i < 8U; i++){
    ctx->setScl(1U);
    prv_softDelay(ctx);
    data = (uint8_t)((data << 1) | ((ctx->getSda() != 0U) ? 1U : 0U));
    ctx->setScl(0U);
    prv_softDelay(ctx);
  }
  ctx->setSda((ack != 0U) ? 0U : 1U);
  prv_softDelay(ctx);
  ctx->setScl(1U);
  prv_softDelay(ctx);
  ctx->setScl(0U);
  prv_softDelay(ctx);
  ctx->setSda(1U);
  prv_softDelay(ctx);
  return data;
}

static sPlcBusStatus_t prv_softWrite(void *vctx, uint8_t addr8, const uint8_t *data, uint16_t len, uint32_t timeoutMs){
  const sPlcI2cSoftCtx_t *ctx = (const sPlcI2cSoftCtx_t *)vctx;
  uint16_t i;
  sPlcBusStatus_t st;
  (void)timeoutMs;

  if((ctx == NULL) || (ctx->setScl == NULL) || (ctx->setSda == NULL) || (ctx->getSda == NULL)){
    return SPLC_BUS_PARAM;
  }
  prv_softStart(ctx);
  st = prv_softWriteByte(ctx, (uint8_t)(addr8 & 0xFEU));
  if(st != SPLC_BUS_OK){
    prv_softStop(ctx);
    return st;
  }
  for(i = 0U; i < len; i++){
    st = prv_softWriteByte(ctx, data[i]);
    if(st != SPLC_BUS_OK){
      prv_softStop(ctx);
      return st;
    }
  }
  prv_softStop(ctx);
  return SPLC_BUS_OK;
}

static sPlcBusStatus_t prv_softRead(void *vctx, uint8_t addr8, uint8_t *buf, uint16_t len, uint32_t timeoutMs){
  const sPlcI2cSoftCtx_t *ctx = (const sPlcI2cSoftCtx_t *)vctx;
  uint16_t i;
  sPlcBusStatus_t st;
  (void)timeoutMs;

  if((ctx == NULL) || (ctx->setScl == NULL) || (ctx->setSda == NULL) || (ctx->getSda == NULL)){
    return SPLC_BUS_PARAM;
  }
  prv_softStart(ctx);
  st = prv_softWriteByte(ctx, (uint8_t)(addr8 | 0x01U));
  if(st != SPLC_BUS_OK){
    prv_softStop(ctx);
    return st;
  }
  for(i = 0U; i < len; i++){
    buf[i] = prv_softReadByte(ctx, (i < (len - 1U)) ? 1U : 0U);
  }
  prv_softStop(ctx);
  return SPLC_BUS_OK;
}

static sPlcBusStatus_t prv_softMemWrite(void *vctx, uint8_t addr8, uint8_t memAddr, const uint8_t *data, uint16_t len, uint32_t timeoutMs){
  const sPlcI2cSoftCtx_t *ctx = (const sPlcI2cSoftCtx_t *)vctx;
  uint16_t i;
  sPlcBusStatus_t st;
  (void)timeoutMs;

  if((ctx == NULL) || (ctx->setScl == NULL) || (ctx->setSda == NULL) || (ctx->getSda == NULL)){
    return SPLC_BUS_PARAM;
  }
  prv_softStart(ctx);
  st = prv_softWriteByte(ctx, (uint8_t)(addr8 & 0xFEU));
  if(st == SPLC_BUS_OK){
    st = prv_softWriteByte(ctx, memAddr);
  }
  for(i = 0U; (i < len) && (st == SPLC_BUS_OK); i++){
    st = prv_softWriteByte(ctx, data[i]);
  }
  prv_softStop(ctx);
  return st;
}

static sPlcBusStatus_t prv_softMemRead(void *vctx, uint8_t addr8, uint8_t memAddr, uint8_t *buf, uint16_t len, uint32_t timeoutMs){
  const sPlcI2cSoftCtx_t *ctx = (const sPlcI2cSoftCtx_t *)vctx;
  uint16_t i;
  sPlcBusStatus_t st;
  (void)timeoutMs;

  if((ctx == NULL) || (ctx->setScl == NULL) || (ctx->setSda == NULL) || (ctx->getSda == NULL)){
    return SPLC_BUS_PARAM;
  }
  prv_softStart(ctx);
  st = prv_softWriteByte(ctx, (uint8_t)(addr8 & 0xFEU));
  if(st == SPLC_BUS_OK){
    st = prv_softWriteByte(ctx, memAddr);
  }
  if(st == SPLC_BUS_OK){
    // 重复起始(Repeated START)后读
    ctx->setSda(1U);
    prv_softDelay(ctx);
    ctx->setScl(1U);
    prv_softDelay(ctx);
    ctx->setSda(0U);
    prv_softDelay(ctx);
    ctx->setScl(0U);
    prv_softDelay(ctx);
    st = prv_softWriteByte(ctx, (uint8_t)(addr8 | 0x01U));
  }
  if(st == SPLC_BUS_OK){
    for(i = 0U; i < len; i++){
      buf[i] = prv_softReadByte(ctx, (i < (len - 1U)) ? 1U : 0U);
    }
  }
  prv_softStop(ctx);
  return st;
}

static sPlcBusStatus_t prv_softProbe(void *vctx, uint8_t addr8, uint32_t timeoutMs){
  const sPlcI2cSoftCtx_t *ctx = (const sPlcI2cSoftCtx_t *)vctx;
  sPlcBusStatus_t st;
  (void)timeoutMs;

  if((ctx == NULL) || (ctx->setScl == NULL) || (ctx->setSda == NULL) || (ctx->getSda == NULL)){
    return SPLC_BUS_PARAM;
  }
  prv_softStart(ctx);
  st = prv_softWriteByteLimit(ctx, (uint8_t)(addr8 & 0xFEU), SPLC_I2C_SOFT_PROBE_ACK_LOOP);
  prv_softStop(ctx);
  return st;
}

static const sPlcI2cOps_t s_softOps = {
  .write = prv_softWrite,
  .read = prv_softRead,
  .memWrite = prv_softMemWrite,
  .memRead = prv_softMemRead,
  .probe = prv_softProbe
};

//***************************************************************************
// 注册接口
//***************************************************************************
sPlcBus_t *sPlcI2cHwAdd(const char *name, I2C_HandleTypeDef *hi2c, uint32_t timeoutMs){
  uint8_t i;
  sPlcBus_t *bus;
  if((name == NULL) || (hi2c == NULL)){
    return NULL;
  }
  for(i = 0U; i < SPLC_I2C_HW_MAX; i++){
    if(s_hwCtxPool[i].hi2c == NULL){
      s_hwCtxPool[i].hi2c = hi2c;
      s_hwCtxPool[i].timeoutMs = (timeoutMs == 0U) ? SPLC_BUS_DEFAULT_TIMEOUT : timeoutMs;
      bus = sPlcBusRegister(name, SPLC_BUS_TYPE_I2C, &s_hwOps, &s_hwCtxPool[i]);
      if(bus != NULL){
        bus->backend = SPLC_BUS_BACKEND_HW;
      }
      return bus;
    }
  }
  return NULL;
}

sPlcBus_t *sPlcI2cSoftAdd(const char *name, const sPlcI2cSoftCtx_t *soft){
  uint8_t i;
  sPlcBus_t *bus;
  if((name == NULL) || (soft == NULL)){
    return NULL;
  }
  for(i = 0U; i < SPLC_I2C_SOFT_MAX; i++){
    if(s_softCtxPool[i].setScl == NULL){
      s_softCtxPool[i] = *soft;
      bus = sPlcBusRegister(name, SPLC_BUS_TYPE_I2C, &s_softOps, &s_softCtxPool[i]);
      if(bus != NULL){
        bus->backend = SPLC_BUS_BACKEND_SOFT;
      }
      return bus;
    }
  }
  return NULL;
}

sPlcBus_t *sPlcI2cSegmentAdd(const char *name, sPlcBus_t *parent, uint8_t muxAddr8, uint8_t channelMask){
  if((parent == NULL) || (parent->type != SPLC_BUS_TYPE_I2C)){
    return NULL;
  }
  return sPlcBusRegisterSegment(name, parent, muxAddr8, channelMask);
}

//***************************************************************************
// 公共收发(取根锁 + 段总线自动选通 MUX)
//***************************************************************************
static sPlcBusStatus_t prv_selectSegment(sPlcBus_t *bus, uint32_t timeoutMs);

static sPlcBusStatus_t prv_rawWrite(sPlcBus_t *bus, uint8_t addr8, const uint8_t *data, uint16_t len, uint32_t timeoutMs){
  const sPlcI2cOps_t *ops;
  if((bus == NULL) || (bus->ops == NULL)){
    return SPLC_BUS_PARAM;
  }
  if(bus->parent != NULL){
    sPlcBusStatus_t st = prv_selectSegment(bus, timeoutMs);
    if(st != SPLC_BUS_OK){
      return st;
    }
    return prv_rawWrite(bus->parent, addr8, data, len, timeoutMs);
  }
  ops = (const sPlcI2cOps_t *)bus->ops;
  if((ops->write == NULL) || (data == NULL) || (len == 0U)){
    return SPLC_BUS_PARAM;
  }
  return ops->write(bus->ctx, addr8, data, len, timeoutMs);
}

static sPlcBusStatus_t prv_rawRead(sPlcBus_t *bus, uint8_t addr8, uint8_t *buf, uint16_t len, uint32_t timeoutMs){
  const sPlcI2cOps_t *ops;
  if((bus == NULL) || (bus->ops == NULL)){
    return SPLC_BUS_PARAM;
  }
  if(bus->parent != NULL){
    sPlcBusStatus_t st = prv_selectSegment(bus, timeoutMs);
    if(st != SPLC_BUS_OK){
      return st;
    }
    return prv_rawRead(bus->parent, addr8, buf, len, timeoutMs);
  }
  ops = (const sPlcI2cOps_t *)bus->ops;
  if((ops->read == NULL) || (buf == NULL) || (len == 0U)){
    return SPLC_BUS_PARAM;
  }
  return ops->read(bus->ctx, addr8, buf, len, timeoutMs);
}

static sPlcBusStatus_t prv_rawMemWrite(sPlcBus_t *bus, uint8_t addr8, uint8_t memAddr, const uint8_t *data, uint16_t len, uint32_t timeoutMs){
  const sPlcI2cOps_t *ops;
  if((bus == NULL) || (bus->ops == NULL)){
    return SPLC_BUS_PARAM;
  }
  if(bus->parent != NULL){
    sPlcBusStatus_t st = prv_selectSegment(bus, timeoutMs);
    if(st != SPLC_BUS_OK){
      return st;
    }
    return prv_rawMemWrite(bus->parent, addr8, memAddr, data, len, timeoutMs);
  }
  ops = (const sPlcI2cOps_t *)bus->ops;
  if((ops->memWrite == NULL) || (data == NULL) || (len == 0U)){
    return SPLC_BUS_PARAM;
  }
  return ops->memWrite(bus->ctx, addr8, memAddr, data, len, timeoutMs);
}

static sPlcBusStatus_t prv_rawMemRead(sPlcBus_t *bus, uint8_t addr8, uint8_t memAddr, uint8_t *buf, uint16_t len, uint32_t timeoutMs){
  const sPlcI2cOps_t *ops;
  if((bus == NULL) || (bus->ops == NULL)){
    return SPLC_BUS_PARAM;
  }
  if(bus->parent != NULL){
    sPlcBusStatus_t st = prv_selectSegment(bus, timeoutMs);
    if(st != SPLC_BUS_OK){
      return st;
    }
    return prv_rawMemRead(bus->parent, addr8, memAddr, buf, len, timeoutMs);
  }
  ops = (const sPlcI2cOps_t *)bus->ops;
  if((ops->memRead == NULL) || (buf == NULL) || (len == 0U)){
    return SPLC_BUS_PARAM;
  }
  return ops->memRead(bus->ctx, addr8, memAddr, buf, len, timeoutMs);
}

// 选通本段对应的 MUX 通道: 向父总线上的 MUX 芯片写 1 字节通道掩码。
// 父总线若本身也是 MUX 段, prv_rawWrite 会先把父链逐级选通再写本段 MUX(支持嵌套)。
static sPlcBusStatus_t prv_selectSegment(sPlcBus_t *bus, uint32_t timeoutMs){
  uint8_t ctrl;
  if((bus == NULL) || (bus->parent == NULL)){
    return SPLC_BUS_PARAM;
  }
  ctrl = bus->parentChannel;
  return prv_rawWrite(bus->parent, (uint8_t)bus->parentAddr, &ctrl, 1U, timeoutMs);
}

sPlcBusStatus_t sPlcI2cWrite(sPlcBus_t *bus, uint8_t addr8, const uint8_t *data, uint16_t len){
  sPlcBusStatus_t st;
  uint8_t locked = 0U;
  if((bus == NULL) || (bus->type != SPLC_BUS_TYPE_I2C) || (data == NULL) || (len == 0U)){
    return SPLC_BUS_PARAM;
  }
  st = sPlcBusLock(bus, SPLC_I2C_LOCK_TIMEOUT, &locked);
  if(st != SPLC_BUS_OK){
    return st;
  }
  st = prv_rawWrite(bus, addr8, data, len, 0U);
  sPlcBusUnlock(bus, locked);
  return st;
}

sPlcBusStatus_t sPlcI2cRead(sPlcBus_t *bus, uint8_t addr8, uint8_t *buf, uint16_t len){
  sPlcBusStatus_t st;
  uint8_t locked = 0U;
  if((bus == NULL) || (bus->type != SPLC_BUS_TYPE_I2C) || (buf == NULL) || (len == 0U)){
    return SPLC_BUS_PARAM;
  }
  st = sPlcBusLock(bus, SPLC_I2C_LOCK_TIMEOUT, &locked);
  if(st != SPLC_BUS_OK){
    return st;
  }
  st = prv_rawRead(bus, addr8, buf, len, 0U);
  sPlcBusUnlock(bus, locked);
  return st;
}

sPlcBusStatus_t sPlcI2cMemWrite(sPlcBus_t *bus, uint8_t addr8, uint8_t memAddr, const uint8_t *data, uint16_t len){
  sPlcBusStatus_t st;
  uint8_t locked = 0U;
  if((bus == NULL) || (bus->type != SPLC_BUS_TYPE_I2C) || (data == NULL) || (len == 0U)){
    return SPLC_BUS_PARAM;
  }
  st = sPlcBusLock(bus, SPLC_I2C_LOCK_TIMEOUT, &locked);
  if(st != SPLC_BUS_OK){
    return st;
  }
  st = prv_rawMemWrite(bus, addr8, memAddr, data, len, 0U);
  sPlcBusUnlock(bus, locked);
  return st;
}

sPlcBusStatus_t sPlcI2cMemRead(sPlcBus_t *bus, uint8_t addr8, uint8_t memAddr, uint8_t *buf, uint16_t len){
  sPlcBusStatus_t st;
  uint8_t locked = 0U;
  if((bus == NULL) || (bus->type != SPLC_BUS_TYPE_I2C) || (buf == NULL) || (len == 0U)){
    return SPLC_BUS_PARAM;
  }
  st = sPlcBusLock(bus, SPLC_I2C_LOCK_TIMEOUT, &locked);
  if(st != SPLC_BUS_OK){
    return st;
  }
  st = prv_rawMemRead(bus, addr8, memAddr, buf, len, 0U);
  sPlcBusUnlock(bus, locked);
  return st;
}

// 主动探测(强符号, 覆盖 sPlcBus.c 弱默认实现): 取根锁 + 段总线自动选通 MUX 后调用适配器 probe
static sPlcBusStatus_t prv_rawProbe(sPlcBus_t *bus, uint8_t addr8, uint32_t timeoutMs){
  const sPlcI2cOps_t *ops;
  if((bus == NULL) || (bus->ops == NULL)){
    return SPLC_BUS_PARAM;
  }
  if(bus->parent != NULL){
    sPlcBusStatus_t st = prv_selectSegment(bus, timeoutMs);
    if(st != SPLC_BUS_OK){
      return st;
    }
    return prv_rawProbe(bus->parent, addr8, timeoutMs);
  }
  ops = (const sPlcI2cOps_t *)bus->ops;
  if(ops->probe == NULL){
    return SPLC_BUS_UNSUPPORTED;
  }
  return ops->probe(bus->ctx, addr8, timeoutMs);
}

sPlcBusStatus_t sPlcBusProbe(sPlcBus_t *bus, uint16_t addr8){
  sPlcBusStatus_t st;
  uint8_t locked = 0U;
  if((bus == NULL) || (bus->type != SPLC_BUS_TYPE_I2C) || (addr8 > 0xFEU)){
    return SPLC_BUS_PARAM;
  }
  st = sPlcBusLock(bus, SPLC_I2C_LOCK_TIMEOUT, &locked);
  if(st != SPLC_BUS_OK){
    return st;
  }
  st = prv_rawProbe(bus, (uint8_t)(addr8 & 0xFEU), 0U);
  sPlcBusUnlock(bus, locked);
  return st;
}
