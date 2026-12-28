//----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
//----------------------------------------------------------------------------
// sPlcI2cMux.h - PCA9546 I2C 多路复用器通用端口层(板级无关)
// 职责: 把 STM32 片内一路硬件 I2C 经 PCA9546 扩展成 4 路; 通道选通与总线收发
//       在此收口, 挂在各路 I2C 上的慢速外设(环境 ADC/温度/风扇 DAC 等)经本层
//       统一访问。总线句柄/复位脚均由板级 CONFIG_* 宏间接提供, 公共区不写裸句柄。
//
// 板级必须在 BoardConfig.h 提供:
//   CONFIG_I2CMUX_BUS          挂 PCA9546 的 I2C 句柄(如 hi2c2) —— 旧直连口径保留兼容
//   SET_I2CMUX_RESET(b)        复位脚电平设置(低=复位, 高=释放)
// 总线抽象口径(sPlcI2cBus): 本模块优先经 sPlcBusFind(CONFIG_I2CMUX_BUS_NAME) 找到
//   板级注册的硬件 I2C 实例(如 "i2c2")完成选通/收发; 另按 4 个通道注册下游段总线
//   "i2c2.mux0.ch0"~"ch3", 新驱动可直接把设备挂到段总线上自动选通。
// 可覆盖(缺省见下):
//   CONFIG_I2CMUX_DEV_ADDR     PCA9546 8-bit 设备地址(A0/A1/A2 接地默认 0x70<<1)
//   CONFIG_I2CMUX_XFER_TIMEOUT_MS 单次收发超时(ms)
//   CONFIG_I2CMUX_LOCK_TIMEOUT_MS  总线互斥锁获取超时(ms)
//
// 异步化约束(DEF-M450-026, 与 HDC1080 软 I2C 同口径):
//   ① 挂在各路 I2C 上的慢速外设(外部 ADC/温湿度等)循环读写, 必须放在独立低优先级
//      任务里轮询, 结果定点换算后写 EM/NVRAM0; mainAppTask 的 sPLC 扫描循环只读 EM,
//      不得在扫描循环内直接调用本层收发(避免 ACK 等待/转换忙等把扫描周期顶大)。
//   ② 任务内等待芯片转换完成用 vTaskDelay(让出 CPU), 不要用 softDelayMs 忙等;
//      本层互斥锁已串行化"选通通道+收发"整段事务, 多任务可安全共用一路硬件 I2C。
//   ③ 若主业务需按需向某设备下发配置(分辨率/通道等), 用小队列或标志位通知该
//      传感器任务去写, 主扫描仍不直接碰总线。
#ifndef SPLC_I2C_MUX_H
#define SPLC_I2C_MUX_H

#include "sPlc.h"

#ifndef CONFIG_I2CMUX_BUS_NAME
#define CONFIG_I2CMUX_BUS_NAME          "i2c2"
#endif
#ifndef CONFIG_I2CMUX_DEV_ADDR
#define CONFIG_I2CMUX_DEV_ADDR          (0x70U << 1)
#endif
#ifndef CONFIG_I2CMUX_XFER_TIMEOUT_MS
#define CONFIG_I2CMUX_XFER_TIMEOUT_MS   100U
#endif
#ifndef CONFIG_I2CMUX_LOCK_TIMEOUT_MS
#define CONFIG_I2CMUX_LOCK_TIMEOUT_MS    100U
#endif

// PCA9546 通道位掩码(bit0~bit3 对应 CH0~CH3, 可按位或同时选通多路)
typedef enum {
  SPLC_I2CMUX_CH0    = 0x01U,
  SPLC_I2CMUX_CH1    = 0x02U,
  SPLC_I2CMUX_CH2    = 0x04U,
  SPLC_I2CMUX_CH3    = 0x08U,
  SPLC_I2CMUX_CH_ALL = 0x0FU,
  SPLC_I2CMUX_CH_NONE= 0x00U
} sPlcI2cMuxChannel_t;

HAL_StatusTypeDef sPlcI2cMuxInit(void);                                            // 硬件复位 + 关闭全部通道
HAL_StatusTypeDef sPlcI2cMuxSelectChannel(sPlcI2cMuxChannel_t channel);           // 选通指定通道(可按位或)
HAL_StatusTypeDef sPlcI2cMuxReadChannel(sPlcI2cMuxChannel_t *pChannel);           // 回读当前通道掩码

// 通用总线事务: 先确保 mux 选通 channel, 再对挂在该通道上的设备收发。
// devAddr 为 8-bit 地址(已按 HAL 口径左移 1 位); 全程在总线互斥锁内完成, 多任务可安全共用。
HAL_StatusTypeDef sPlcI2cMuxTx(uint8_t devAddr, sPlcI2cMuxChannel_t channel, const uint8_t *data, uint16_t len);
HAL_StatusTypeDef sPlcI2cMuxRx(uint8_t devAddr, sPlcI2cMuxChannel_t channel, uint8_t *buf, uint16_t len);
HAL_StatusTypeDef sPlcI2cMuxMemTx(uint8_t devAddr, sPlcI2cMuxChannel_t channel, uint8_t memAddr, const uint8_t *data, uint16_t len);
HAL_StatusTypeDef sPlcI2cMuxMemRx(uint8_t devAddr, sPlcI2cMuxChannel_t channel, uint8_t memAddr, uint8_t *buf, uint16_t len);

#endif // SPLC_I2C_MUX_H
