// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcCanBus.h - CAN 外设总线主机侧最小服务层(协议 v0.1 阶段 1 对打落点)
//
// 依据: MCU_Application/Doc/CAN外设总线协议设计方案_v0.1.md
//   §4.1   位定时 500 kbps(Prescaler=6 / BS1=11TQ / BS2=2TQ / SJW=1TQ, APB1=42 MHz,
//          采样点 85.7%) —— 位定时在板级 Core/Src/can.c 的 MX_CAN2_Init() 内定稿,
//          本模块只做过滤器/启动/中断/收发, 不重复配置位定时;
//   §5.1   29 位 ID: PRI(3) | TYPE(5) | DST(8) | SRC(8) | SUB(5);
//   §7.4   SVC 单帧请求 `CUR|IDX_HI|IDX_LO|SUBIDX|DATA(<=3 B)`, 应答 `CUR|0x80 ...`;
//   §6     ISO-TP 子集: 单帧 SF 走 sPlcCanBusSvcRequest(); FF/CF/FC 分段走 sPlcCanBusTpRequest()
//          (BS/STmin 由对端 FC 决定, 单条应用层 ≤64 B; 更大载荷属外设 Bootloader/OTA 阶段);
//   §4.1.1 阶段 0(bxCAN 板内自环)已通过; 本模块是阶段 1(真总线 USB-CAN 对打)与 P1 后半段
//          (枚举/绑定/心跳)的主机侧底座, 设备管理器见 sPlcCanDevMgr.c。
//
// 本阶段刻意做小的边界(不做的事写清楚, 免得被当成"已经做完了"):
//   - 只做"能收发、能计数、能按 SVC 问答(含分段)": 描述符 TLV/功耗配额/周期调度(§7.3.1)/
//     OTA(§9) 均不在本文件内;
//   - 过滤器只开一组且掩码全 0(接受全部帧)供对打/抓包; 按 §5.4 的过滤器预算分组是后续项;
//   - 接收只在 CAN2_RX0 中断里搬进历史环, 中断内不做任何 FreeRTOS 调用;
//   - 发送/问答只能在任务上下文调用(内部用 vTaskDelay 让出 CPU 等邮箱/等应答)。
//
// 过滤器 bank 归属(F4 双 CAN 共 28 组, CAN2SB=14 拆分后 bank 0-13 归 CAN1、14-27 归 CAN2)
// 是阶段 0 踩出来的坑(§4.1.1); 本模块一律用板级宏 CONFIG_BOARD_CAN_FILTER_BANK, 不写死。
#ifndef __SPLC_CAN_BUS_H__
#define __SPLC_CAN_BUS_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "myConfig.h"     // 板级配置(必须在 sPlcBoardCap.h 之前, 见 sPlcBoardCap.h 注释)
#include "sPlcBoardCap.h" // CONFIG_BOARD_HAS_CAN 能力开关

#if CONFIG_BOARD_HAS_CAN

#include <stdint.h>

// ---- 报文类型(§5.2) ----
#define SPLC_CAN_TYPE_NMT        0x00u
#define SPLC_CAN_TYPE_SAFE       0x01u
#define SPLC_CAN_TYPE_PDATA      0x02u
#define SPLC_CAN_TYPE_EVENT      0x03u
#define SPLC_CAN_TYPE_SVC        0x04u
#define SPLC_CAN_TYPE_DESC       0x05u
#define SPLC_CAN_TYPE_FILE       0x06u
#define SPLC_CAN_TYPE_SYNC       0x07u
#define SPLC_CAN_TYPE_DIAG       0x08u

// ---- 节点号(§5.1) ----
#define SPLC_CAN_NODE_HOST       0x00u
#define SPLC_CAN_NODE_BROADCAST  0xFFu
#define SPLC_CAN_NODE_UNCONFIG   0xFEu

// ---- 默认优先级(§5.2) ----
#define SPLC_CAN_PRI_SVC         4u

// ---- SVC 服务码与否定应答码(§7.4) ----
#define SPLC_CAN_SVC_READ        0x01u
#define SPLC_CAN_SVC_WRITE       0x02u
#define SPLC_CAN_SVC_READ_DESC   0x04u
#define SPLC_CAN_SVC_SET_RATE    0x06u
#define SPLC_CAN_SVC_GET_STATUS  0x07u

#define SPLC_CAN_NRC_UNSUPPORTED 0x01u
#define SPLC_CAN_NRC_NO_OBJECT   0x02u
#define SPLC_CAN_NRC_RANGE       0x04u
#define SPLC_CAN_NRC_LENGTH      0x06u

// ---- 强制对象中的对打常用项(§7.1) ----
#define SPLC_CAN_OD_UID          0x0001u
#define SPLC_CAN_OD_CLASS        0x0006u
#define SPLC_CAN_OD_PROFILE_VER  0x0007u
#define SPLC_CAN_OD_CAPABILITY   0x0008u
#define SPLC_CAN_OD_NODE_ID      0x000Au
#define SPLC_CAN_OD_ENABLE       0x1000u  // u8: 1=使能(使能成功后才允许外设起心跳, §7.6 ⑧)

// ---- 返回码(0=成功) ----
#define SPLC_CAN_OK              0u
#define SPLC_CAN_ERR_TX          1u  // 发送邮箱长期无空闲(总线无 ACK 时会这样)
#define SPLC_CAN_ERR_TIMEOUT     2u  // 等应答超时
#define SPLC_CAN_ERR_LENGTH      3u  // 载荷超单帧上限(4 B SVC 头 + 3 B 数据)
#define SPLC_CAN_ERR_PARAM       4u  // 参数越界 / 模块未初始化
#define SPLC_CAN_ERR_NEGATIVE    5u  // 对端回否定应答(详见应答第 2 字节 NRC)
#define SPLC_CAN_ERR_MISMATCH    6u  // 应答与请求不匹配
#define SPLC_CAN_ERR_OVERRUN     7u  // 对端流控回 OVFLW(其缓冲不足)

// 收到的单帧快照(扩展帧)
typedef struct
{
  uint32_t id;      // 29 位扩展 ID 原值
  uint32_t tick;    // 接收时刻 HAL_GetTick()
  uint8_t  dlc;
  uint8_t  data[8];
} sPlcCanFrame_t;

// 总线统计(只读快照)
typedef struct
{
  uint8_t  inited;        // 1=模块已初始化
  uint8_t  started;       // 1=控制器已 Start
  uint8_t  init_err;      // 初始化/启动失败步号(0=无)
  uint8_t  filter_bank;   // 实际使用的过滤器 bank
  uint8_t  bus_off;       // 1=当前处于 Bus-Off
  uint8_t  err_warning;   // 1=错误计数已达警告线(EWG)
  uint8_t  busoff_seen;   // 1=本次上电后观测到过 Bus-Off
  uint8_t  rsv;
  uint32_t tx_ok;         // 成功提交发送邮箱的帧数
  uint32_t tx_fail;       // 等不到空闲邮箱而放弃的帧数
  uint32_t rx_ext;        // 已收扩展帧(入历史环)
  uint32_t rx_std;        // 已收标准帧(丢弃, 仅计数)
  uint32_t rx_irq;        // CAN2_RX0 中断次数
  uint32_t rx_covered;    // 已滚出历史环的帧数(环只留最近 16 帧, 非"总线丢帧")
  uint16_t tec;           // ESR.TEC(发送错误计数, 8 位低段)
  uint16_t rec;           // ESR.REC(接收错误计数, 8 位低段)
  uint32_t last_esr;      // 最近一次读到的 ESR
} sPlcCanBusStat_t;

// 初始化: 配过滤器(bank=板级宏)/启动控制器/开 FIFO0 中断/使能 NVIC。
// 返回 1=成功, 0=失败(失败步号见统计 init_err)。须在 MX_CAN2_Init() 之后、调度器启动前后均可。
uint8_t sPlcCanBusInit(void);

// 发送一帧扩展帧(任务上下文)。timeoutMs 内等不到空闲邮箱则返回 SPLC_CAN_ERR_TX。
uint8_t sPlcCanBusSend(uint8_t pri, uint8_t type, uint8_t dst, uint8_t src,
                       uint8_t sub, const uint8_t *data, uint8_t len, uint32_t timeoutMs);

// SVC 单帧请求/应答(任务上下文): 组帧 `0x0L|CUR|IDX_HI|IDX_LO|SUBIDX|DATA`, 等对端同 dst 的应答。
// resp 收完整应用层应答(含 CUR|0x80, 不含 PCI 字节), respLen 回长度; timeoutMs 为等应答上限。
uint8_t sPlcCanBusSvcRequest(uint8_t dst, uint8_t cur, uint16_t index, uint8_t sub,
                             const uint8_t *data, uint8_t len,
                             uint8_t *resp, uint8_t respMax, uint8_t *respLen,
                             uint32_t timeoutMs);

// SVC 分段请求/应答(任务上下文, §6 ISO-TP 子集): 应用层长度 4+len ≤ 7 B 走 SF,
// 否则 FF + 等对端 FC + CF, 应答侧自动拼装 FF/CF。单条应用层上限 64 B(SPLC_CAN_TP_APP_MAX)。
// resp 收完整应用层应答(含 CUR|0x80, 不含 PCI 字节), respLen 回长度。
uint8_t sPlcCanBusTpRequest(uint8_t dst, uint8_t cur, uint16_t index, uint8_t sub,
                            const uint8_t *data, uint16_t len,
                            uint8_t *resp, uint16_t respMax, uint16_t *respLen,
                            uint32_t timeoutMs);

// 统计快照(顺便刷新 ESR 派生的错误计数, 只读寄存器, 不改业务状态)
const sPlcCanBusStat_t *sPlcCanBusStatGet(void);

// 已接收扩展帧总数(单调递增, 供历史环定位)
uint32_t sPlcCanBusRxSeq(void);

// 按序号取历史帧: 1=取到, 0=序号过期(已被覆盖)或越界
uint8_t sPlcCanBusFrameGet(uint32_t seq, sPlcCanFrame_t *out);

// 注册 `can_bus` CLI 命令(stat/mon/ping/read/send), 由板级 CliPortInit 调用
void sPlcCanBusRegisterCommands(void);

#endif // CONFIG_BOARD_HAS_CAN

#ifdef __cplusplus
}
#endif
#endif // __SPLC_CAN_BUS_H__
