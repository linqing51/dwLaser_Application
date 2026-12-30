// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcI2cBus.h - I2C 总线适配器层(硬件 I2C / GPIO 位 bang / MUX 下游段)
//
// 用法:
//   板级初始化(sPlcPortInit)阶段注册总线实例与设备挂载:
//     sPlcI2cHwAdd("i2c2", &hi2c2, 100U);
//     sPlcI2cSoftAdd("i2c_soft0", &softCtx);
//     sPlcI2cSegmentAdd("i2c2.mux0.ch1", sPlcBusFind("i2c2"), 0x70U << 1, 0x02U);
//     sPlcDevRegister("hdc1080", sPlcBusFind("i2c_soft0"), 0x40U << 1, NULL, NULL);
//   驱动侧只关心总线与设备:
//     sPlcDev_t *dev = sPlcDevFind("hdc1080");
//     sPlcI2cWrite(dev->bus, (uint8_t)dev->addr, buf, len);
// 地址口径与 HAL 一致: addr8 为 7bit 地址左移 1 位(如 0x40 << 1)。
#ifndef SPLC_I2C_BUS_H
#define SPLC_I2C_BUS_H

#ifdef __cplusplus
extern "C" {
#endif

#include "sPlcBus.h"

// 适配器操作表: 各适配器实现本类型事务原语(内部不加锁, 锁由公共层持有)
typedef struct {
  sPlcBusStatus_t (*write)(void *ctx, uint8_t addr8, const uint8_t *data, uint16_t len, uint32_t timeoutMs);
  sPlcBusStatus_t (*read)(void *ctx, uint8_t addr8, uint8_t *buf, uint16_t len, uint32_t timeoutMs);
  sPlcBusStatus_t (*memWrite)(void *ctx, uint8_t addr8, uint8_t memAddr, const uint8_t *data, uint16_t len, uint32_t timeoutMs);
  sPlcBusStatus_t (*memRead)(void *ctx, uint8_t addr8, uint8_t memAddr, uint8_t *buf, uint16_t len, uint32_t timeoutMs);
  sPlcBusStatus_t (*probe)(void *ctx, uint8_t addr8, uint32_t timeoutMs);
} sPlcI2cOps_t;

// 软件模拟 I2C 上下文: 引脚读写与延时由板级提供, 适配器只负责时序与 ACK 判定
typedef struct {
  void (*setScl)(uint8_t level);  // level: 0=低, 1=高(开漏需由板级确保释放时为高)
  void (*setSda)(uint8_t level);
  uint8_t (*getSda)(void);        // 返回 1=高, 0=低
  uint16_t delayUs;               // 每个半周期延时(沿用 HDC1080_SOFTI2C_DELAY=10)
} sPlcI2cSoftCtx_t;

sPlcBus_t *sPlcI2cHwAdd(const char *name, I2C_HandleTypeDef *hi2c, uint32_t timeoutMs);
sPlcBus_t *sPlcI2cSoftAdd(const char *name, const sPlcI2cSoftCtx_t *soft);
sPlcBus_t *sPlcI2cSegmentAdd(const char *name, sPlcBus_t *parent, uint8_t muxAddr8, uint8_t channelMask);

// 公共事务接口: 自动取根总线递归锁; 段总线(MUX)自动选通通道后收发
// 返回统一状态码; 参数非法返回 SPLC_BUS_PARAM, 从机无应答返回 SPLC_BUS_NACK
sPlcBusStatus_t sPlcI2cWrite(sPlcBus_t *bus, uint8_t addr8, const uint8_t *data, uint16_t len);
sPlcBusStatus_t sPlcI2cRead(sPlcBus_t *bus, uint8_t addr8, uint8_t *buf, uint16_t len);
sPlcBusStatus_t sPlcI2cMemWrite(sPlcBus_t *bus, uint8_t addr8, uint8_t memAddr, const uint8_t *data, uint16_t len);
sPlcBusStatus_t sPlcI2cMemRead(sPlcBus_t *bus, uint8_t addr8, uint8_t memAddr, uint8_t *buf, uint16_t len);

#ifdef __cplusplus
}
#endif
#endif // SPLC_I2C_BUS_H
