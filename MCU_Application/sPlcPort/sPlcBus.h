// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcBus.h - 轻型 MCU 总线/外设统一抽象核心(非 Linux 驱动模型)
//
// 目标: 把"总线实例 + 挂载点(设备)"做成静态表驱动的公共层, 应用/驱动按名字查找总线或设备,
//       不再每写一个外设就复制一遍总线时序。特性刻意保持精简:
//   1) 全部静态存储, 不使用 malloc; 注册在 sPlcPorInit 阶段一次完成;
//   2) 总线实例支持父子关系: MUX 下游段(I2C)通过 parent/parentAddr/parentChannel 挂在
//      父总线实例上, 收发时由总线层自动选通并持父总线锁, 保证"选通道+收发"原子;
//   3) 每根根总线一把递归互斥锁(FreeRTOS 可调度上下文才真正加锁, 中断/调度前降级直连);
//   4) 总线类型相关的收发原语放在 sPlcI2cBus.h / sPlcSpiBus.h, 本文件只统一
//      实例/设备注册、查找、锁与统一状态码; 后续 CAN 作为第三种总线类型接入即可。
#ifndef SPLC_BUS_H
#define SPLC_BUS_H

#ifdef __cplusplus
extern "C" {
#endif

#include "sPlc.h"

#define SPLC_BUS_MAX            12U   // 总线实例上限(含 MUX 段)
#define SPLC_DEV_MAX            16U   // 设备挂载上限
#define SPLC_BUS_NAME_MAX       24U   // 名称缓冲(含 '\0')
#define SPLC_BUS_DEFAULT_TIMEOUT 100U // 默认单次事务超时 ms(适配器可覆盖)

typedef enum {
  SPLC_BUS_TYPE_NONE = 0U,
  SPLC_BUS_TYPE_I2C  = 1U,
  SPLC_BUS_TYPE_SPI  = 2U
  // 后续: SPLC_BUS_TYPE_CAN = 3U
} sPlcBusType_t;

// 适配器后端类别: 仅用于拓扑诊断显示, 不参与事务分发
typedef enum {
  SPLC_BUS_BACKEND_UNKNOWN = 0U,
  SPLC_BUS_BACKEND_HW      = 1U,
  SPLC_BUS_BACKEND_SOFT    = 2U
} sPlcBusBackend_t;

// 统一状态码: 适配器负责把 HAL/位 bang 结果翻译到此枚举
typedef enum {
  SPLC_BUS_OK = 0U,
  SPLC_BUS_ERR = 1U,          // 通用错误
  SPLC_BUS_BUSY = 2U,         // 总线忙/取锁超时
  SPLC_BUS_TIMEOUT = 3U,      // 硬件/等待超时
  SPLC_BUS_NACK = 4U,         // 从机无应答
  SPLC_BUS_PARAM = 5U,        // 参数非法
  SPLC_BUS_NOTFOUND = 6U,     // 未找到总线/设备
  SPLC_BUS_UNSUPPORTED = 7U   // 当前适配器不支持该操作
} sPlcBusStatus_t;

typedef struct sPlcBus sPlcBus_t;

struct sPlcBus {
  const char *name;          // 实例名, 如 "i2c2"、"i2c_soft0"、"spi_soft0"、"i2c2.mux0.ch1"
  sPlcBusType_t type;
  sPlcBusBackend_t backend;  // 适配器后端: HW / SOFT / UNKNOWN
  const void *ops;           // 适配器操作表(sPlcI2cOps_t / sPlcSpiOps_t ...)
  void *ctx;                 // 适配器上下文
  void *lock;                // 根总线递归互斥量(bit-bang/hw 共用)
  sPlcBus_t *parent;         // MUX 段: 父总线实例; 根总线为 NULL
  uint16_t parentAddr;       // MUX 段: MUX 芯片在父总线上的 8bit 地址
  uint8_t parentChannel;     // MUX 段: 选通掩码(如 PCA9546 CHx)
  uint8_t used;              // 1=已注册
  char nameBuf[SPLC_BUS_NAME_MAX];
};

// 设备挂载节点(静态表, 应用/驱动通过 sPlcDevFind("hdc1080") 之类查找)
typedef struct sPlcDev {
  const char *name;
  sPlcBus_t *bus;            // 挂载的总线实例(可指向 MUX 段)
  uint16_t addr;             // I2C: 8bit 地址(已左移 1 位, 与 HAL 同口径); SPI: 片选编号等
  const void *drv;           // 预留: 设备驱动描述符
  void *priv;                // 预留: 设备私有上下文
  uint8_t used;
  char nameBuf[SPLC_BUS_NAME_MAX];
} sPlcDev_t;

void sPlcBusInit(void);                                                            // 复位注册表(上电初始化调用一次)
sPlcBus_t *sPlcBusRegister(const char *name, sPlcBusType_t type, const void *ops, void *ctx);
sPlcBus_t *sPlcBusRegisterSegment(const char *name, sPlcBus_t *parent, uint16_t parentAddr, uint8_t parentChannel);
sPlcBus_t *sPlcBusFind(const char *name);
sPlcBus_t *sPlcBusFindSegment(sPlcBus_t *parent, uint8_t channel);                 // 在父总线下游按通道找 MUX 段
sPlcBus_t *sPlcBusRoot(sPlcBus_t *bus);                                            // 返回根总线(无 parent 的实例)
uint8_t sPlcBusCount(void);
sPlcBus_t *sPlcBusAt(uint8_t index);
sPlcDev_t *sPlcDevRegister(const char *name, sPlcBus_t *bus, uint16_t addr, const void *drv, void *priv);
sPlcDev_t *sPlcDevFind(const char *name);
sPlcDev_t *sPlcDevFindByBus(sPlcBus_t *bus, uint16_t addr);
uint8_t sPlcDevCount(void);
sPlcDev_t *sPlcDevAt(uint8_t index);
// 主动探测一个挂载点地址(I2C: 7bit 地址左移 1 位; 默认弱实现返回 UNSUPPORTED)
sPlcBusStatus_t sPlcBusProbe(sPlcBus_t *bus, uint16_t addr8);
// 取根总线递归锁: 可调度上下文才真正取锁; 调度前/中断中直接返回 OK 且 *pLocked=0.
sPlcBusStatus_t sPlcBusLock(sPlcBus_t *bus, uint32_t timeoutMs, uint8_t *pLocked);
void sPlcBusUnlock(sPlcBus_t *bus, uint8_t locked);

#ifdef __cplusplus
}
#endif
#endif // SPLC_BUS_H
