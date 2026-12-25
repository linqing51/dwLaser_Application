// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcCanDevMgr.h - CAN 外设设备管理器(协议 v0.1 P1: 枚举九步 + 在线监管 + 安全帧校验)
//
// 依据: MCU_Application/Doc/CAN外设总线协议设计方案_v0.1.md
//   §7.6 枚举九步(本文件全流程落地):
//     ② 广播 DESC/ReportUID, 设备按 slot=CRC8(UID32)&0x07 错开应答, 应答单帧 7 B
//        = UID32(4,LE) + ClassCode(2,LE) + ProfileMajor(1);
//     ④ 广播/单播 Write 0x000A, 载荷 = 节点号(1 B) + UID32(4 B)(必须带 UID);
//     ⑤ 读描述符块(ReadDesc 0x04: offset/len → total/chunk, 单块 48 B);
//     ⑥ 版本/能力/功率校验: 与 ReportUID 应答交叉比对 + §4.3 功耗配额逐台裁决;
//     ⑦ 下发参数(SetRate 0x0006);
//     ⑧ 使能(Write 0x1000=1), 使能成功后才允许心跳起跳(§7.6 硬约束 3);
//     ⑨ 周期数据(SAFE 帧 alive/CRC8 校验, §8.1) + 心跳(§8.2 300 ms 超时判离线)。
//   §4.3 功耗配额: 逐台判 "Σ(其他设备稳态) + 本机峰值 ≤ 1200 mA", 只拒绝超限那一台(E73)。
//   §4.2.1 能力按需校验: 缺设备不是故障, 只提供 CapMask/Require 判定(E78 出口)。
//
// 本阶段不做(免得被当成"已经做完了"):
//   - CAN_BIND 掉电绑定段(8 槽×16 B + CRC)、HMI 设备页、周期调度主人侧相序(§7.3.1 SYNC 相位)、
//     外设 Bootloader/OTA(§9)、运行时峰值窗口 0x2005 裁决(300 ms 自动失效的那条);
//   - 报警码不在这里写: E70/E71/E73/E78 只给判定与计数出口, 是否上 HMI 主报警条由 MainApp 决定。
#ifndef __SPLC_CAN_DEV_MGR_H__
#define __SPLC_CAN_DEV_MGR_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "myConfig.h"
#include "sPlcBoardCap.h"

#if CONFIG_BOARD_HAS_CAN

#include <stdint.h>

#define SPLC_CANDEV_MAX            3u    // 外设槽上限(§5.1 节点 0x01..0x03)
#define SPLC_CANDEV_HB_TIMEOUT_MS  300u  // §8.2 心跳 3 帧未到 → 离线
#define SPLC_CANDEV_ENUM_WINDOW_MS 20u   // §7.6 枚举应答窗口
#define SPLC_CANDEV_PERIOD_MS      5u    // 管理器轮询周期(心跳/安全帧超时分辨率)

#define SPLC_CANDEV_DESC_MAX       256u  // 描述符缓存上限(§7.2 允许 1024, 本机三类设备够用)
#define SPLC_CANDEV_DESC_CHUNK     48u   // ReadDesc 单块(应用层应答 3+48=51 B, 走 ISO-TP 分段)
#define SPLC_CANDEV_DESC_TRY       3u    // §7.6: 读不到/长度不一致最多读 3 次
#define SPLC_CANDEV_POWER_LIMIT_MA 1200u // §4.3 协议内设计上限(1.2 A)
#define SPLC_CANDEV_SAFE_TIMEOUT_MS 60u  // §8.2 周期数据门限(测温 30/抽拉 50/聚焦 50, 统一 60)

// 设备状态
#define SPLC_CANDEV_ST_EMPTY       0u    // 槽空闲
#define SPLC_CANDEV_ST_ONLINE      1u    // 已使能且心跳正常
#define SPLC_CANDEV_ST_OFFLINE     2u    // 曾绑定, 心跳超时(保留绑定, 等热插/重扫)
#define SPLC_CANDEV_ST_INCOMPAT    3u    // 类/版本/能力交叉校验不一致(⑥, E71 出口)
#define SPLC_CANDEV_ST_DESC_BAD    4u    // 描述符读 3 次仍失败/长度不一致(E71 出口)
#define SPLC_CANDEV_ST_POWER       5u    // 功耗超限被拒(§4.3, E73 出口)
#define SPLC_CANDEV_ST_NO_ENABLE   6u    // Enable 写入失败/被拒(E70 出口)

// 供电来源(描述符 0x30 bit7-6)
#define SPLC_CANDEV_PWR_BUS        0u
#define SPLC_CANDEV_PWR_SELF       1u
#define SPLC_CANDEV_PWR_MIX        2u

// 设备描述与运行状态快照
typedef struct
{
  uint8_t  state;         // SPLC_CANDEV_ST_*
  uint8_t  node;          // 已分配节点号(1..3), EMPTY 时无效
  uint8_t  dev_state;     // 最近心跳里的 DevState(§7.8 T4 第 1 字节)
  uint8_t  err_lo;        // 最近心跳里的 ErrLo
  uint8_t  err_hi;        // 最近心跳里的 ErrHi
  uint8_t  alive;         // 最近心跳里的 alive 低 4 位
  uint8_t  profile_major;// ReportUID 里的 ProfileMajor
  uint8_t  enabled;       // 1=Enable 已写且收到肯定应答

  uint8_t  power_src;     // SPLC_CANDEV_PWR_*
  uint8_t  power_known;   // 1=描述符带 0x30 功耗项(0=未申报, 不参与配额)
  uint8_t  safe_ok;       // 1=最近 SAFE 帧 CRC+alive 通过且未超时
  uint8_t  safe_alive;    // 最近 SAFE 帧 alive 低 4 位
  uint8_t  quality;       // 0x0101 测温质量位

  uint32_t uid;           // UID32(LE 拼装)
  uint16_t class_code;    // ClassCode(0x0006 / 描述符 0x05)
  uint16_t steady_ma;     // 描述符 0x30 稳态电流
  uint16_t peak_ma;       // 描述符 0x30 峰值电流
  uint32_t capability;    // Capability(0x0008 / 描述符 0x06) 位图
  uint32_t last_seen;     // 最近一次收到其任何帧的 HAL_GetTick()
  uint32_t hb_count;      // 累计收到心跳帧数
  uint32_t drop_count;    // 累计判离线次数(E70 计数出口)
  uint32_t safe_cnt;      // 累计 SAFE 帧数
  uint32_t safe_bad;      // SAFE 帧 CRC/alive 失败次数
  uint32_t safe_tick;     // 最近一帧 SAFE 的时刻
  uint32_t desc_len;      // 描述符实际长度(0=没读到)
  uint32_t resp_ms;       // 最近一次 SVC 读的往返耗时(诊断用)
  int32_t  value_i32;     // 0x0101 温度(0.001 ℃) / 0x0201 位置(µm)
  int16_t  value_i16;     // 0x0201 速度(µm/s)
  uint8_t  keys;          // 0x0301 按键位图
  uint8_t  req_power;     // 0x0301 功率请求(%)
} sPlcCanDev_t;

// 初始化: 清表 + 起管理器任务(5 ms 轮询)。须在 sPlcCanBusInit() 之后调用。
// 返回 1=成功, 0=失败。
uint8_t sPlcCanDevMgrInit(void);

// 执行一次完整枚举(任务上下文, 阻塞 40..200 ms): 九步全流程。返回本次已使能在线的台数。
uint8_t sPlcCanDevMgrScan(uint32_t windowMs);

// 只读快照; idx 0..SPLC_CANDEV_MAX-1
const sPlcCanDev_t *sPlcCanDevMgrDev(uint8_t idx);

// 在线台数 / 已绑定台数(含离线/被拒)
uint8_t sPlcCanDevMgrOnlineCount(void);
uint8_t sPlcCanDevMgrBoundCount(void);

// 在线设备能力位图的并集(§4.2.1)
uint32_t sPlcCanDevMgrCapMask(void);

// E78 判定出口: 1=在线设备能力并集覆盖 mask(该功能可执行), 0=缺能力(只拦该功能)
uint8_t sPlcCanDevMgrRequire(uint32_t mask);

// 安全帧整体健康: 1=所有"已使能且在线"设备的 SAFE 帧都在 SPLC_CANDEV_SAFE_TIMEOUT_MS 内且校验通过。
// 无已使能设备时返回 1(基础机形态不算故障, §4.2.1)。
uint8_t sPlcCanDevMgrSafeAllOk(void);

// 周期处理(管理器任务每 5 ms 调一次; 也可由上层手动驱动)
void sPlcCanDevMgrPoll(void);

// 注册 `can_dev list|scan|cap` CLI 命令
void sPlcCanDevMgrRegisterCommands(void);

#endif // CONFIG_BOARD_HAS_CAN

#ifdef __cplusplus
}
#endif
#endif // __SPLC_CAN_DEV_MGR_H__
