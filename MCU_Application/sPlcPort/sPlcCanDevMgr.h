// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcCanDevMgr.h - CAN 外设设备管理器(协议 v0.1 阶段 P1 后半段: 枚举/绑定/在线监管)
//
// 依据: MCU_Application/Doc/CAN外设总线协议设计方案_v0.1.md
//   §7.6 枚举九步中的 ②④⑤⑥ 步(本阶段落地):
//     ② 广播 DESC/ReportUID, 设备按 slot=CRC8(UID32)&0x07 错开应答, 应答单帧 7 B
//        = UID32(4,LE) + ClassCode(2,LE) + ProfileMajor(1);
//     ④ 广播/单播 Write 0x000A, 载荷 = 节点号(1 B) + UID32(4 B)(必须带 UID);
//     ⑤⑥ 读 Class(0x0006) / Capability(0x0008) 做能力与版本校验。
//   §8.2 心跳 10 Hz, 300 ms(3 帧)未收到即标记离线并保留绑定(热插后由新一次 scan 复用)。
//   §8.4 E70(外设离线) / E71(不兼容) / E78(功能所需能力缺失) 只提供判定出口,
//        是否上 HMI 主报警条由上层(MainApp)决定, 本模块不直接写报警码。
//
// 本阶段不做(免得被当成"已经做完了"):
//   - 描述符 TLV 读取(ReadDesc) 与 CRC 校验、功耗配额、参数下发、Enable 使能、周期调度;
//   - CAN_BIND 掉电绑定段(8 槽×16 B + CRC)、HMI 设备页;
//   - 多主机/多会话并发(主机侧串行问答, 一次一条 SVC 事务)。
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
#define SPLC_CANDEV_PERIOD_MS      5u    // 管理器轮询周期(心跳超时分辨率)

// 设备状态
#define SPLC_CANDEV_ST_EMPTY       0u    // 槽空闲
#define SPLC_CANDEV_ST_ONLINE      1u    // 已绑定且心跳正常
#define SPLC_CANDEV_ST_OFFLINE     2u    // 曾绑定, 心跳超时(保留绑定, 等热插/重扫)
#define SPLC_CANDEV_ST_INCOMPAT    3u    // 已应答但不兼容(读能力失败)

// 设备描述与在线状态快照
typedef struct
{
  uint8_t  state;         // SPLC_CANDEV_ST_*
  uint8_t  node;          // 已分配节点号(1..3), EMPTY 时无效
  uint8_t  dev_state;     // 最近心跳里的 DevState(§7.8 T4 第 1 字节)
  uint8_t  err_lo;        // 最近心跳里的 ErrLo
  uint8_t  err_hi;        // 最近心跳里的 ErrHi
  uint8_t  alive;         // 最近心跳里的 alive 低 4 位
  uint8_t  profile_major;// ReportUID 里的 ProfileMajor
  uint8_t  rsv;
  uint32_t uid;           // UID32(LE 拼装)
  uint16_t class_code;    // ClassCode(0x0006)
  uint16_t rsv2;
  uint32_t capability;    // Capability(0x0008) 位图
  uint32_t last_seen;     // 最近一次收到其任何帧的 HAL_GetTick()
  uint32_t hb_count;      // 累计收到心跳帧数
  uint32_t drop_count;    // 累计判离线次数(E70 计数出口)
  uint32_t resp_ms;       // 最近一次 SVC 读的往返耗时(诊断用)
} sPlcCanDev_t;

// 初始化: 清表 + 起管理器任务(5 ms 轮询心跳超时)。须在 sPlcCanBusInit() 之后调用。
// 返回 1=成功(任务已创建), 0=失败。
uint8_t sPlcCanDevMgrInit(void);

// 执行一次枚举(任务上下文, 阻塞 40..120 ms): 广播 ReportUID → 按 UID 升序分配节点
// → 读 Class/Capability 校验。返回本次绑定成功的台数。
uint8_t sPlcCanDevMgrScan(uint32_t windowMs);

// 只读快照; idx 0..SPLC_CANDEV_MAX-1
const sPlcCanDev_t *sPlcCanDevMgrDev(uint8_t idx);

// 在线台数 / 已绑定台数(含离线)
uint8_t sPlcCanDevMgrOnlineCount(void);
uint8_t sPlcCanDevMgrBoundCount(void);

// 在线设备能力位图的并集(§7.1 Capability)
uint32_t sPlcCanDevMgrCapMask(void);

// E78 判定出口: 1=在线设备能力并集覆盖 mask(功能可执行), 0=缺能力(只拦该功能)
uint8_t sPlcCanDevMgrRequire(uint32_t mask);

// 周期处理(管理器任务每 5 ms 调一次; 也可由上层手动驱动)
void sPlcCanDevMgrPoll(void);

// 注册 `can_dev list|scan|cap` CLI 命令
void sPlcCanDevMgrRegisterCommands(void);

#endif // CONFIG_BOARD_HAS_CAN

#ifdef __cplusplus
}
#endif
#endif // __SPLC_CAN_DEV_MGR_H__
