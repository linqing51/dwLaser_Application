// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcMcp3424.h - MCP3422/3/4 18-bit Delta-Sigma ADC 公共驱动
//
// 器件挂在 sPlcBus I2C 总线/设备表下; 驱动只做寄存器协议(单次转换启动/轮询读取),
// 不阻塞扫描循环, 由调用方在独立任务中按 sPlcMcp3424ConversionMs() 节奏轮询。
// 地址口径: 构造入参为 7bit 地址(0x68..0x6F), 内部左移一位存 8bit HAL 口径。
#ifndef SPLC_MCP3424_H
#define SPLC_MCP3424_H

#ifdef __cplusplus
extern "C" {
#endif

#include "sPlcBus.h"

typedef enum {
  SPLC_MCP3424_CH1 = 0U,
  SPLC_MCP3424_CH2 = 1U,
  SPLC_MCP3424_CH3 = 2U,
  SPLC_MCP3424_CH4 = 3U
} sPlcMcp3424Channel_t;

// S1/S0: 00=240SPS/12bit, 01=60SPS/14bit, 10=15SPS/16bit, 11=3.75SPS/18bit
typedef enum {
  SPLC_MCP3424_RATE_240SPS = 0U,
  SPLC_MCP3424_RATE_60SPS  = 1U,
  SPLC_MCP3424_RATE_15SPS  = 2U,
  SPLC_MCP3424_RATE_3P75SPS = 3U
} sPlcMcp3424Rate_t;

// G1/G0: 00=x1, 01=x2, 10=x4, 11=x8
typedef enum {
  SPLC_MCP3424_PGA_1 = 0U,
  SPLC_MCP3424_PGA_2 = 1U,
  SPLC_MCP3424_PGA_4 = 2U,
  SPLC_MCP3424_PGA_8 = 3U
} sPlcMcp3424Pga_t;

typedef struct {
  sPlcBus_t *bus;       // 挂载总线(可为 MUX 下游段)
  uint16_t addr8;       // 8bit I2C 地址(已左移一位)
  uint8_t lastConfig;   // 最近一次写入的配置字节(诊断用)
} sPlcMcp3424_t;

// 绑定总线与地址(仅填结构, 不访问硬件); 返回 OK 或 PARAM/NOTFOUND
sPlcBusStatus_t sPlcMcp3424Init(sPlcMcp3424_t *dev, const char *busName, uint16_t addr7);
// 主动探测器件是否在总线上应答
sPlcBusStatus_t sPlcMcp3424Probe(const sPlcMcp3424_t *dev);
// 写配置启动一次 One-Shot 转换(RDY=1, O/C=0)
sPlcBusStatus_t sPlcMcp3424StartOneShot(sPlcMcp3424_t *dev,
                                        sPlcMcp3424Channel_t ch,
                                        sPlcMcp3424Rate_t rate,
                                        sPlcMcp3424Pga_t pga);
// 读取 18bit 转换结果与 RDY; *ready=0 表示转换尚未完成(此时 *code 不更新)
// 仅对 18bit 模式读出 3 字节数据; 其他速率下调用方应按对应字节数读取
sPlcBusStatus_t sPlcMcp3424Read18Bit(sPlcMcp3424_t *dev, int32_t *code, uint8_t *ready);
// 返回当前速率下单次转换的典型等待时间(ms)
uint16_t sPlcMcp3424ConversionMs(sPlcMcp3424Rate_t rate);

#ifdef __cplusplus
}
#endif
#endif // SPLC_MCP3424_H
