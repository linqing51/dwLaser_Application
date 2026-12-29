// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcSpiBus.h - SPI 总线适配器层(硬件 SPI / GPIO 位 bang, 片选由总线实例管理)
//
// 轻量约定: 一个总线实例 = 一个"SPI 控制器 + 一路片选(CS)"域, 实例名即挂载点名。
// 共享同一控制器的多个从机(不同 CS)后续可注册为多个实例或扩展 CS 回调;
// 当前覆盖 M450 的软件 SPI(DAC8568)并为硬件 SPI(EPROM 等)预留统一入口。
// 驱动侧通过 sPlcDevFind("dac8568")->bus 取实例, 调 sPlcSpiTransaction 完成一次
// "CS 有效 + 全双工收发 + CS 释放"的原子事务, 不再各自实现 SCLK/CS 时序。
#ifndef SPLC_SPI_BUS_H
#define SPLC_SPI_BUS_H

#ifdef __cplusplus
extern "C" {
#endif

#include "sPlcBus.h"

typedef struct {
  sPlcBusStatus_t (*xfer)(void *ctx, const uint8_t *tx, uint8_t *rx, uint16_t len, uint32_t timeoutMs);
  void (*setCs)(void *ctx, uint8_t asserted); // 1=片选有效, 0=释放(内部不加锁)
} sPlcSpiOps_t;

// 软件模拟 SPI 上下文: 引脚由板级提供; idleHigh=1 时 SCLK 空闲高(DAC8568 位 bang 口径)
typedef struct {
  void (*setSck)(uint8_t level);
  void (*setMosi)(uint8_t level);
  void (*setCs)(uint8_t asserted);
  uint16_t delayUs;
  uint8_t idleHigh;
} sPlcSpiSoftCtx_t;

sPlcBus_t *sPlcSpiSoftAdd(const char *name, const sPlcSpiSoftCtx_t *soft);
sPlcBus_t *sPlcSpiHwAdd(const char *name, SPI_HandleTypeDef *hspi, void (*setCs)(uint8_t asserted), uint32_t timeoutMs);

// 原子 SPI 事务: 自动取根总线锁, 片选拉有效 -> 全双工收发 len 字节 -> 片选释放
// tx 非空时发送 tx; rx 非空时接收写入 rx; 调用方传空表示忽略对应方向
sPlcBusStatus_t sPlcSpiTransaction(sPlcBus_t *bus, const uint8_t *tx, uint8_t *rx, uint16_t len);

// 两段式 SPI 事务: 同一次片选内依次执行 phase1/phase2, 任一阶段长度可为 0;
// 每阶段 tx/rx 至少一个非空即可(全双工/只发/只收)。用于 EPROM 等"命令+地址 -> 数据"外设。
sPlcBusStatus_t sPlcSpiTransaction2(sPlcBus_t *bus,
                                    const uint8_t *tx1, uint8_t *rx1, uint16_t len1,
                                    const uint8_t *tx2, uint8_t *rx2, uint16_t len2);

#ifdef __cplusplus
}
#endif
#endif // SPLC_SPI_BUS_H
