# SPI 与 I2C 总线驱动开发规范

> 版本：v1.0（2026-12-29）
> 适用范围：`MCU_Application/sPlcPort` 公共总线层，以及所有通过 `sPlcBus` 接入 I2C / SPI 的板级外设驱动（当前已落地 M450；G5、6M3S 后续按本规范迁移）。
> 权威实现：`sPlcBus.h/.c`、`sPlcI2cBus.h/.c`、`sPlcSpiBus.h/.c`；本规范与源码不一致时以源码为准，并应同步修订本文档。

## 1. 设计模型与分层

采用**轻型 MCU 模型**（非 Linux 驱动模型）：全部静态存储、无 `malloc`、无运行时设备树；注册在板级初始化阶段一次完成，应用和驱动通过名字查找总线与设备。

分三层，禁止跨层：

| 层级 | 位置 | 职责 | 禁止事项 |
|---|---|---|---|
| 板级挂载层 | 各板 `sPlcPort.c`、`BoardConfig.h` | 提供 HAL 句柄、引脚读写/延时回调、片选回调；注册总线实例并挂载设备 | 不实现器件协议 |
| 总线适配层 | `sPlcBus.c`、`sPlcI2cBus.c`、`sPlcSpiBus.c` | 注册表、总线/设备查找、根总线递归锁、I2C/SPI 事务、MUX 段选通、HAL/位操作时序与状态码翻译 | 不包含具体器件寄存器语义 |
| 器件驱动层 | `hdc1080.c`、`dac8568.c`、`sPlcEprom_SPI.c` 等 | 只处理器件协议：命令字、寄存器、帧格式、数据换算、重试策略 | **禁止直接调用 `HAL_I2C_*` / `HAL_SPI_*`**；禁止在驱动内内联 bit-bang 时序；禁止直接拉片选 |

核心原则：

1. **一个外设一份协议代码**：换硬件 I2C / 软件 I2C / MUX 下游通道，只改板级挂载表，不改器件驱动。
2. **总线资源统一由公共层管理**：锁、片选、MUX 选通、HAL 状态翻译都在总线层完成。
3. **接口兼容优先**：已有驱动的对外函数签名不擅自改变；迁移总线时保持原返回语义（必要时在驱动内部做状态码映射）。

## 2. 公共核心 `sPlcBus`

### 2.1 容量与限制

| 宏 | 值 | 说明 |
|---|---:|---|
| `SPLC_BUS_MAX` | 12 | 总线实例上限（含 MUX 段） |
| `SPLC_DEV_MAX` | 16 | 设备挂载上限 |
| `SPLC_BUS_NAME_MAX` | 24 | 名称缓冲长度（含结尾 `'\0'`） |
| `SPLC_BUS_DEFAULT_TIMEOUT` | 100 ms | 适配器默认单次事务超时 |

另：I2C 硬件/软件适配器各最多 4 个（`SPLC_I2C_HW_MAX` / `SPLC_I2C_SOFT_MAX`）；SPI 硬件/软件适配器各最多 4 个（`SPLC_SPI_HW_MAX` / `SPLC_SPI_SOFT_MAX`）。

### 2.2 核心接口

| 接口 | 作用 | 使用要点 |
|---|---|---|
| `sPlcBusInit()` | 初始化静态注册表 | **幂等**，只允许首次调用清表；重复调用不会破坏已注册总线/设备。板级初始化调用一次即可，驱动内不要指望靠它重置 |
| `sPlcBusRegister(name, type, ops, ctx)` | 注册根总线 | 通常由 `sPlcI2cHwAdd`/`sPlcI2cSoftAdd`/`sPlcSpiHwAdd`/`sPlcSpiSoftAdd` 间接调用 |
| `sPlcBusFind(name)` | 按名字查找总线 | 找不到返回 `NULL`，调用方必须判空 |
| `sPlcBusFindSegment(parent, channel)` | 按父总线与通道查找 MUX 段 | 用于按通道反查段总线实例 |
| `sPlcBusRoot(bus)` | 返回根总线（无 parent 的实例） | 锁挂在根总线上，段总线共用根锁 |
| `sPlcDevRegister(name, bus, addr, drv, priv)` | 注册/更新设备挂载 | 同名设备重复注册为覆盖更新；`addr` 口径见各总线章节；`drv`/`priv` 为预留字段，当前可传 `NULL` |
| `sPlcDevFind(name)` | 按名字查找设备 | 驱动侧获取 `dev->bus` 与 `dev->addr` 的标准入口 |
| `sPlcDevFindByBus(bus, addr)` | 按总线与地址查设备 | 多个设备共用总线时可用于反查 |
| `sPlcBusLock/Unlock` | 取/释放根总线递归锁 | 公共事务接口内部已自动加锁，器件驱动通常不需要直接调用 |

### 2.3 统一状态码 `sPlcBusStatus_t`

| 枚举 | 含义 |
|---|---|
| `SPLC_BUS_OK` | 成功 |
| `SPLC_BUS_ERR` | 通用错误 |
| `SPLC_BUS_BUSY` | 总线忙/取锁超时 |
| `SPLC_BUS_TIMEOUT` | 硬件或等待超时 |
| `SPLC_BUS_NACK` | 从机无应答 |
| `SPLC_BUS_PARAM` | 参数非法（空指针、长度 0、总线类型不匹配等） |
| `SPLC_BUS_NOTFOUND` | 未找到总线/设备 |
| `SPLC_BUS_UNSUPPORTED` | 当前适配器不支持该操作 |

适配器负责把 HAL / 软件时序结果翻译成上述状态码；器件驱动不再各自返回 `HAL_StatusTypeDef` 作为新增接口的首选返回类型（既有接口为兼容保留的除外，见 5.4）。

### 2.4 锁与并发

- 每根**根总线**一把递归互斥量，由 `sPlcBusRegister` 创建；MUX 段总线不单独建锁，统一锁根总线。
- 普通任务上下文：公共事务接口自动取根锁并在事务结束释放。
- 中断上下文或调度器尚未运行时：`sPlcBusLock` 直接返回 `OK` 且 `locked=0`，不阻塞加锁——此时**不具备互斥保护**，因此**禁止在 ISR 中发起总线事务**；如确有需要，必须由业务层保证串行或改为任务通知。
- 一次公共事务 = 一次原子操作。需要“多笔事务连续不被其他任务穿插”时，由器件驱动在更高层使用自己的锁（参考 `sPlcEprom_SPI.c` 的 `epromLock()`），不要依赖多次调用公共事务之间自动保持锁。

## 3. I2C 适配层 `sPlcI2cBus`

### 3.1 适配器类型与能力

| 类型 | 注册接口 | 说明 |
|---|---|---|
| 硬件 I2C | `sPlcI2cHwAdd(name, &hi2c, timeoutMs)` | 基于 HAL `HAL_I2C_Master_Transmit/Receive/Mem_Write/Mem_Read`；`timeoutMs=0` 取 `SPLC_BUS_DEFAULT_TIMEOUT` |
| 软件模拟 I2C | `sPlcI2cSoftAdd(name, &softCtx)` | 公共层实现 START/STOP/字节收发/ACK；板级只提供 `setScl`、`setSda`、`getSda`、`delayUs` |
| MUX 下游段 | `sPlcI2cSegmentAdd(name, parent, muxAddr8, channelMask)` | 挂在父 I2C 总线上，事务时自动向 MUX 写通道掩码；支持嵌套段 |

地址口径与 HAL 一致：`addr8 = 7bit 地址 << 1`（例如 `0x40U << 1`）。设备挂载时 `sPlcDevRegister(..., addr, ...)` 的 `addr` 同样传 8bit 地址，驱动中从 `dev->addr` 取值。

当前实现限制：

- `sPlcI2cMemWrite/MemRead` 的 `memAddr` 固定为 **8bit 寄存器地址**（HAL 使用 `I2C_MEMADD_SIZE_8BIT`）；需要 16bit 寄存器地址或多字节命令的器件，使用 `sPlcI2cWrite` + `sPlcI2cRead` 组合，或在总线层新增公共合并事务接口（不得在器件驱动内绕过总线层直接调 HAL）。
- 除 `sPlcI2cMemRead` 内部为“写寄存器地址 + Repeated START + 读”外，公共层不提供通用的“任意写命令 + Repeated START + 读”单事务接口；若某器件要求两阶段必须原子持锁，应在 `sPlcI2cBus` 增加公共组合接口并同步更新本规范。
- 软件 I2C 的 `delayUs` 为每个半周期延时，板级需按器件速率与上拉条件配置；开漏总线释放时 `setScl(1)/setSda(1)` 必须体现为释放（高阻/高电平），不能强推挽拉高。

### 3.2 公共事务接口

| 接口 | 语义 | 返回 |
|---|---|---|
| `sPlcI2cWrite(bus, addr8, data, len)` | 主发：START + 地址W + 数据 + STOP | `SPLC_BUS_*`；从机无应答 `SPLC_BUS_NACK` |
| `sPlcI2cRead(bus, addr8, buf, len)` | 主收：START + 地址R + 读数据（末字节 NACK）+ STOP | 同上 |
| `sPlcI2cMemWrite(bus, addr8, memAddr, data, len)` | 写 8bit 寄存器地址后写数据 | 同上 |
| `sPlcI2cMemRead(bus, addr8, memAddr, buf, len)` | 写 8bit 寄存器地址 + Repeated START + 读数据 | 同上 |

共同行为：入口校验总线类型与空指针；自动取根总线递归锁；若 `bus` 为 MUX 段，先向父链逐级选通通道再执行实际收发；失败路径也会释放锁（软件 I2C 出错会补 STOP）。

### 3.3 MUX 使用约定

- 新器件接入 MUX 下游时，在板级注册段总线后，将设备的 `sPlcDevRegister` 的 `bus` 指向该段（如 `sPlcBusFind("i2c2.mux0.ch1")`），之后直接调用 `sPlcI2cWrite/Read/MemWrite/MemRead(dev->bus, ...)`，通道选通由总线层自动完成。
- 兼容层 `sPlcI2cMuxTx/Rx` 仍存在（PCA9546 原有接口），新代码优先使用段总线 + 公共事务接口。
- 段总线的 `parentChannel` 是写入 MUX 的通道掩码（PCA9546 单通道为 `0x01/0x02/0x04/0x08`）；名称建议 `父总线名.mux编号.ch通道号`。

## 4. SPI 适配层 `sPlcSpiBus`

### 4.1 适配器类型与能力

| 类型 | 注册接口 | 说明 |
|---|---|---|
| 硬件 SPI | `sPlcSpiHwAdd(name, &hspi, setCs, timeoutMs)` | 基于 HAL `HAL_SPI_TransmitReceive/Transmit/Receive`；`setCs` 为片选回调（`asserted=1` 拉有效，`0` 释放，可为 `NULL` 交由外部/硬件 NSS 控制）；`timeoutMs=0` 取默认 100ms |
| 软件模拟 SPI | `sPlcSpiSoftAdd(name, &softCtx)` | 板级提供 `setSck`、`setMosi`、`setCs`、`delayUs`、`idleHigh`；`idleHigh=1` 时空闲高并在下降沿采样（DAC8568 口径），`0` 时空闲低并在上升沿采样 |

轻量约定：**一个 SPI 总线实例 = 一个 SPI 控制器 + 一路片选（CS）域**，实例名即挂载点名。同一控制器下不同 CS 的从机分别注册实例（或后续扩展片选管理），驱动按设备名取自己的实例。

当前软件 SPI 限制：`sPlcSpiSoftCtx_t` 只有 SCK/MOSI/CS 输出回调，**没有 MISO 输入采样回调**，仅适用于只写型器件（如 DAC8568 的帧写入）；需要回读数据的 SPI 器件必须使用硬件 SPI 适配器。

### 4.2 公共事务接口

| 接口 | 语义 | 约束 |
|---|---|---|
| `sPlcSpiTransaction(bus, tx, rx, len)` | 自动取根锁 → `setCs(1)` → 单段全双工/只发/只收 `len` 字节 → `setCs(0)` → 解锁 | `len>0`；`tx`/`rx` 至少一个非空；两者均非空为全双工 |
| `sPlcSpiTransaction2(bus, tx1, rx1, len1, tx2, rx2, len2)` | 同一次片选内依次执行两段事务，任一阶段长度可为 0 | `len1`/`len2` 至少一个大于 0；每个非零阶段其 `tx`/`rx` 至少一个非空；两段之间**不释放 CS** |

要点：

- 片选完全由总线层控制：调用方不要手动拉 CS，也不要把 CS 宏操作写进器件驱动。
- 两段事务用于“命令/地址 → 数据”类器件（如 SPI Flash/FRAM 读数、写使能+写状态等），避免在命令与数据之间释放片选。
- 单次调用期间持根总线锁；SPI 当前无 MUX 段，`root` 即本实例。
- 软件 SPI 的 `xfer` 只写时 `tx=NULL` 不会发生（至少一侧非空）；只读型硬件 SPI 可传 `tx=NULL, rx=buf`。

## 5. 器件驱动编写规范

### 5.1 文件与依赖

- 新源文件使用 **UTF-8 带 BOM** 保存，保留文件头编码约定注释，行尾 CRLF，文件末尾换行（遵守 `AI_RULES.md` 第 4 章及审计脚本要求）。
- 驱动 `.c` 只包含：`sPlc.h`、自身头文件、对应总线头文件（`sPlcI2cBus.h` 或 `sPlcSpiBus.h`）；不得包含 `stm32f4xx_hal.h` 来直接调总线外设 HAL。
- 器件专用控制脚（如 DAC8568 的 CLR/SYNC 之外的专用脚）如必须由板级操作，统一放板级宏或板级回调中，不在公共协议代码里散落引脚宏。

### 5.2 设备获取与绑定

标准模式：板级初始化完成总线与设备注册，驱动通过设备名取挂载信息：

```c
static sPlcDev_t *prv_xxxDev(void){
  return sPlcDevFind("xxx");   /* 与板级 sPlcDevRegister 的名字一致 */
}

int xxx_read(...){
  sPlcDev_t *dev = prv_xxxDev();
  if((dev == NULL) || (dev->bus == NULL)){
    return -1;                 /* 或映射为 SPLC_BUS_NOTFOUND / 驱动错误码 */
  }
  /* 用 dev->bus 与 dev->addr 调公共总线接口 */
}
```

约定：

- 驱动内不写死总线名字（如不要硬编码 `"i2c2"` / `"spi_soft0"`）；板级替换硬件/软件总线不需要改驱动。
- 每次调用 `sPlcDevFind` 或首次惰性缓存均可，但缓存前要处理“注册前被调用”的情况（参考 `sPlcEprom_SPI.c` 的 `prv_epromBusBind()` 惰性注册兜底）；一般常规外设推荐每次 `sPlcDevFind`（静态表扫描成本很低）。
- 独立运行于 bootloader 等没有板级挂载初始化的场景，可在驱动内做幂等惰性注册：先 `sPlcBusFind`，未找到再 `sPlcSpiHwAdd/sPlcI2c...Add`，然后 `sPlcDevRegister`；不要重复调用 `sPlcBusInit()` 试图清空重建。

### 5.3 I2C 器件调用范式

```c
#include "sPlcI2cBus.h"

/* 写单字节寄存器 */
uint8_t reg = 0x02U;
uint8_t val = 0x10U;
if(sPlcI2cWrite(dev->bus, (uint8_t)dev->addr, &reg, 1U) != SPLC_BUS_OK){ return ERR; }
if(sPlcI2cWrite(dev->bus, (uint8_t)dev->addr, &val, 1U) != SPLC_BUS_OK){ return ERR; }

/* 8bit 寄存器读（内部为 Repeated START） */
uint8_t buf[4];
if(sPlcI2cMemRead(dev->bus, (uint8_t)dev->addr, 0x00U, buf, 4U) != SPLC_BUS_OK){ return ERR; }

/* 先写命令字节再读（两笔独立事务，各自加锁；若需原子两阶段见 3.1 扩展说明） */
uint8_t cmd = 0x01U;
if(sPlcI2cWrite(dev->bus, (uint8_t)dev->addr, &cmd, 1U) != SPLC_BUS_OK){ return ERR; }
if(sPlcI2cRead(dev->bus, (uint8_t)dev->addr, buf, 2U) != SPLC_BUS_OK){ return ERR; }
```

参考实现：`hdc1080.c`（软件 I2C，设备名 `hdc1080`，地址 `HDC1080_ADDR` 即 8bit 口径）、`sPlcI2cMux.c`（硬件 I2C + PCA9546 段）。

### 5.4 SPI 器件调用范式

```c
#include "sPlcSpiBus.h"

/* 只写型器件（如 DAC8568 帧）：软件/硬件 SPI 均可 */
uint8_t tx[4] = { ... };
if(sPlcSpiTransaction(dev->bus, tx, NULL, 4U) != SPLC_BUS_OK){ return ERR; }

/* 命令 + 地址 -> 接收数据：一次片选内两段事务（如 EPROM 读） */
uint8_t cmdAddr[4] = { 0x03U, 0x00U, 0x00U, 0x00U };
uint8_t rx[16];
if(sPlcSpiTransaction2(dev->bus, cmdAddr, NULL, 4U, NULL, rx, 16U) != SPLC_BUS_OK){ return ERR; }

/* 全双工单段 */
uint8_t tx2[2] = { 0xAAU, 0x55U };
uint8_t rx2[2];
if(sPlcSpiTransaction(dev->bus, tx2, rx2, 2U) != SPLC_BUS_OK){ return ERR; }
```

参考实现：`dac8568.c`（软件 SPI、`idleHigh=1`、只写帧）、`sPlcEprom_SPI.c`（硬件 SPI、两段事务、`sPlcSpiHwAdd("eprom", &CONFIG_EPROM_BUS_HANDLE, prv_epromCs, CONFIG_EPROM_TIMEOUT)`）。

### 5.5 返回状态与错误处理

- 新增驱动的公共接口优先返回 `sPlcBusStatus_t`；若器件协议需要区分“器件未初始化/数据无效”，可在器件头文件定义补充错误码，但总线错误应保留可判定性。
- 既有对外接口必须保持签名与语义：例如 `hdc1080_init()` 仍用 `0/1`、`sPlcEprom_SPI.c` 对外仍用 `HAL_StatusTypeDef`，在驱动内部把 `SPLC_BUS_*` 映射回原类型（`SPLC_BUS_OK→HAL_OK`、`BUSY→HAL_BUSY`、`TIMEOUT→HAL_TIMEOUT`、其余→`HAL_ERROR`）。
- 重试策略由器件驱动决定（例如 HDC1080 连续失败计数后重初始化），总线层不做自动重试；驱动重试时注意整机实时性，不要把长重试放在扫描任务里。
- 长批量访问（整片擦写/自检等）必须在有进展的循环点补喂看门狗（参考 `sPlcEprom_SPI.c` 的 `prvEpromAccessProgress()`），不得在无进展的忙等中喂狗。

### 5.6 枚举/绑定与初始化顺序

- 板级 `sPlcPortInit` 内建议顺序：`sPlcBusInit()` → 注册根总线（硬件/软件）→ 注册 MUX 段 → `sPlcDevRegister` 挂载设备 → 再调用依赖总线的外设初始化（如 MUX 通道初始化）。
- 所有 `sPlcI2cHwAdd`/`sPlcI2cSoftAdd`/`sPlcSpiHwAdd`/`sPlcSpiSoftAdd`/`sPlcI2cSegmentAdd`/`sPlcDevRegister` 返回值都要检查；返回 `NULL` 表示表满或参数非法，不能默默继续（当前旧代码有 `(void)` 调用，新增代码必须显式处理）。
- MUX 未选通前，下游设备不应发起访问；如使用段总线，公共层会在每次访问前自动选通对应通道。

## 6. 板级注册范式（M450 现有示例）

```c
#include "sPlcBus.h"
#include "sPlcI2cBus.h"
#include "sPlcSpiBus.h"

static const sPlcI2cSoftCtx_t s_hdcI2cSoftCtx = {
  .setScl = prv_hdcScl, .setSda = prv_hdcSda, .getSda = prv_hdcSdaRead,
  .delayUs = HDC1080_SOFTI2C_DELAY
};
static const sPlcSpiSoftCtx_t s_dacSpiSoftCtx = {
  .setSck = prv_dacSck, .setMosi = prv_dacMosi, .setCs = prv_dacCs,
  .delayUs = 1U, .idleHigh = 1U
};

static void prv_m450BusInit(void){
  sPlcBus_t *i2cHw;
  uint8_t i;
  sPlcBusInit();
  i2cHw = sPlcI2cHwAdd("i2c2", &CONFIG_MBI2C_BUS, CONFIG_I2CMUX_XFER_TIMEOUT_MS);
  for(i = 0U; (i < 4U) && (i2cHw != NULL); i++){
    (void)sPlcI2cSegmentAdd(s_muxSegName[i], i2cHw, (uint8_t)CONFIG_I2CMUX_DEV_ADDR, s_muxSegMask[i]);
  }
  (void)sPlcI2cSoftAdd("i2c_soft0", &s_hdcI2cSoftCtx);
  (void)sPlcDevRegister("hdc1080", sPlcBusFind("i2c_soft0"), (uint16_t)HDC1080_ADDR, NULL, NULL);
  (void)sPlcSpiSoftAdd("spi_soft0", &s_dacSpiSoftCtx);
  (void)sPlcDevRegister("dac8568", sPlcBusFind("spi_soft0"), 0U, NULL, NULL);
}
```

命名约定：

- 总线实例：硬件 `i2cN` / `spiN`（如 `i2c2`、`hspi3` 对应实例名 `eprom` 等语义名亦可，驱动靠设备名绑定），软件 `i2c_softN` / `spi_softN`，MUX 段 `父总线名.mux编号.ch通道号`（如 `i2c2.mux0.ch1`）。
- 设备名使用小写器件型号（如 `hdc1080`、`dac8568`、`eprom`），与 `sPlcDevFind` 调用保持一致。
- SPI 设备挂载的 `addr` 当前约定为 `0`（片选由总线实例的 `setCs` 负责）；I2C 设备 `addr` 必须是 8bit 地址（7bit 左移 1 位）。

## 7. 新增/迁移器件接入检查清单

1. 确认器件总线类型、7bit 地址（I2C）或 CS/时序（SPI）、寄存器地址宽度、是否需要 MISO 回读、是否挂 MUX 下游。
2. 板级 `BoardConfig.h` 准备 HAL 句柄/超时/片选宏；软件总线准备引脚回调与 `delayUs`；MUX 下游准备段名与通道掩码。
3. 在板级 `sPlcPort.c` 的 BusInit 中注册总线（根→段）并 `sPlcDevRegister` 设备；检查返回值。
4. 驱动 `.c` 中只通过 `sPlcDevFind` 获取设备，调用 `sPlcI2c*` / `sPlcSpi*` 公共接口；不直接调 HAL、不手拉 CS、不写死总线名。
5. 对不支持的事务形态（16bit 寄存器地址、任意命令+读原子事务、SPI 软件回读等），优先扩展 `sPlcI2cBus`/`sPlcSpiBus` 公共接口并同步更新本规范，不在单个器件驱动里绕过公共层。
6. 将新增/修改的源文件加入对应维护工程的 `uvprojx`（注意各板 include 路径相对关系不同）；bootloader 工程需评估 64KB 容量，暂不能纳入总线层的按 `CONFIG_EPROM_BOOT_DIRECT` 方式单独豁免并登记。
7. 编译对应维护工程取得 0 Error；运行 `tools/audit_rules.ps1 -ShowPass` 与 `tools/rules_index.ps1 -CheckRefs`；最后按 `AI_RULES.md` 记录台账/提交推送。

## 8. 禁止事项清单

- 在器件驱动 `.c` 中直接写 `HAL_I2C_*` / `HAL_SPI_*` 或自行实现 START/STOP/SCK 时序（除总线适配器本身）。
- 在驱动中直接操作 `EPROM_SPI_NSS_SEL` 这类片选宏；片选必须通过总线实例 `setCs` 回调。
- 在 ISR 中调用可能阻塞的总线接口；在中断中 `sPlcBusLock` 会退化为无锁直连，可能破坏总线事务原子性。
- 调用 `sPlcBusInit()` 期望清空重建注册表；后续重复调用是空操作，重新注册应使用 `sPlcDevRegister` 覆盖同名设备或按板级初始化流程重新上电。
- 新代码用动态内存或按板级拷贝一份总线时序；总线层全部静态存储，容量上限见 2.1。
- 无进展忙等喂狗或长时间独占总线锁而不让出调度（长操作按 EPROM 的分片/进度补喂模式处理）。

## 9. 后续演进

- CAN 为第三种总线类型（`sPlcBusType_t` 预留 `SPLC_BUS_TYPE_CAN` 位），本期只规范 I2C/SPI；CAN 改造待 I2C/SPI 效果确认后按同模型接入。
- 现有迁移范围：M450（HDC1080 软件 I2C、PCA9546 MUX、DAC8568 软件 SPI、EPROM 硬件 SPI）已落地；G5 APP/boot 接入了 SPI EPROM；6M3S APP/boot 因既有配置缺宏/64KB 溢出暂未全量切换。后续迁移按本规范逐器件替换，不改变既有对外接口。