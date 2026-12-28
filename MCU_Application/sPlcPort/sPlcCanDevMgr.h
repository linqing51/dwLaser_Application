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
//     ⑥ 身份/版本/能力/功率校验: 0x0001 UID 低 32 位、0x0006 ClassCode、0x0007 ProfileVer
//        与 ReportUID/描述符交叉比对 + 已知三类主版本硬门禁 + §4.3 功耗配额逐台裁决;
//     ⑦ SetRate(服务码 0x06): 测温 100 ms(10 Hz, 2026-12-28 所有者裁决), 抽拉 5 ms, 聚焦头 10 ms(100 Hz 保底刷新);
//     ⑧ 使能(Write 0x1000=1), 使能成功后才允许心跳起跳(§7.6 硬约束 3);
//     ⑨ 周期数据(SAFE 帧 alive/CRC8 校验, §8.1) + 心跳(§8.2 300 ms 超时判离线)。
//   §4.3 功耗配额: 逐台判 "Σ(其他设备稳态) + 本机峰值 ≤ 1200 mA", 只拒绝超限那一台(E73)。
//   §4.2.1 能力按需校验: 缺设备不是故障, 只提供 CapMask/Require 判定(E78 出口)。
//
// P1 收口(2026-12-26)已补: CAN_BIND 掉电绑定表(4 槽×16 B, 配置区 offset 392 起 76 B, 自 CRC)、
//   运行参数值下发(0x2001–0x2003)、周期 SYNC 相序(§7.3.1, 载荷 seq u8 = §7.8 T6)、
//   报警码判定出口(E70/E71/E73/E78 + 600 ms 去抖)与设备页单行文本出口。
// P1 协议符合性收口(2026-12-28)已补:
//   ① SetRate 走 SVC 0x06(原误用 Write 0x02), 周期按 Profile 分档(测温 100 ms, 抽拉 5 ms, 聚焦 10 ms);
//   ② §8.2 分类超时门限: 测温告警 300 ms / 禁止出光 600 ms(原 15/30 ms, 随 100 ms 周期按 3 帧/6 帧等比换算),
//      抽拉/聚焦 50 ms, 未知类兜底 60 ms,
//      测温独立 safe_warn 告警档, 新增 SafeTimeoutMs/ClassSafeOk/TempWarn 判定出口;
//   ③ 枚举 ⑥ 复核 0x0001 UID / 0x0006 ClassCode / 0x0007 ProfileVer, 已知三类主版本必须为 1;
//   ④ §7.8 T5 参数范围前置校验(温度 20000..90000, 位置 0..40000, 功率 0..100), 越界不发送。
// P1 恢复语义收口(2026-12-28 第二轮, 协议 §8.2 恢复列):
//   ① 测温 300 ms 黄警 safe_warn: 连续 5 帧有效 SAFE 才自动恢复(5 帧计数 safe_good, 100 ms 周期下 = 500 ms),
//      age 回落到 300 ms 内不清 warn; 非测温类 safe_warn 恒为 0;
//   ② 测温 >600 ms / 抽拉 >50 ms 超时后置 safe_latch=1: 需操作者确认(重新 scan 枚举/重新使能)
//      才可恢复, 有效帧只刷新显示值, safe_ok 保持 0, 不自动放行; 聚焦 0x0301 与未知类不锁存,
//      超时后可自动恢复; scan/使能重建结构体时 latch/warn/good 随 memset 自然清零。
// 2026-12-28 裁决收口(黄警报警 + 枚举窗口):
//   ① 测温告警档 safe_warn!=0(未到 600 ms 锁存)同样进入 E75 原始码 → 经 600 ms 去抖后报 E75,
//      与锁存态一样拦 READY 进入; 锁存恢复仍只认操作者确认(重新 scan 枚举/重新使能);
//   ② 枚举应答窗口保持 20 ms(2026-12-28 所有者裁决: 窗口本身 20 ms, 不再加 20 ms 余量;
//      曾试 36 ms 已回退); 槽位时延 (1+(CRC8(UID32)&7))×2 ms = 2..16 ms, 设备按此错峰应答.
// 本阶段仍不做: HMI 设备页页面本体(VisualTFT 工程, 见协议 §7.9)、外设 Bootloader/OTA(§9)、
//   运行时峰值窗口 0x2005 裁决、总线健康检查(§8.3, E77)、枚举失败自动重试、TP 分段上限放宽、
//   E78 需求位来源、SPLC_CANDEV_PERIOD_MS 管理器轮询周期改动。
// 报警码: 本模块只给"该报哪条", 文案与是否拦治疗由 MainApp 决定(dcHmiApp 已接入)。
// 2026-12-28 临时屏蔽: 外设未就绪不正式发布 CAN 报警功能, 板级 CONFIG_CAN_DEV_ALARM_ENABLE=0 时
//   不发布报警码、不拦 READY、不置 R_FAULT、不显示 E7x; 检测/超时/锁存/can_dev safe 诊断保留,
//   置 1 即恢复全部报警动作.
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
#define SPLC_CANDEV_ENUM_WINDOW_MS 20u   // §7.6 枚举应答窗口(窗口本身 20 ms, 2026-12-28 所有者裁决不再加余量)
#define SPLC_CANDEV_PERIOD_MS      5u    // 管理器轮询周期(心跳/安全帧超时分辨率)

#define SPLC_CANDEV_DESC_MAX       256u  // 描述符缓存上限(§7.2 允许 1024, 本机三类设备够用)
#define SPLC_CANDEV_DESC_CHUNK     48u   // ReadDesc 单块(应用层应答 3+48=51 B, 走 ISO-TP 分段)
#define SPLC_CANDEV_DESC_TRY       3u    // §7.6: 读不到/长度不一致最多读 3 次
#define SPLC_CANDEV_POWER_LIMIT_MA 1200u // §4.3 协议内设计上限(1.2 A)

// §8.2 周期数据分类超时门限(ms): 测温 300 ms 告警(黄警) / 600 ms 禁止出光(100 ms 周期下 3 帧/6 帧),
// 抽拉/聚焦 50 ms, 未知类兜底 60 ms。心跳 300 ms 门限见 SPLC_CANDEV_HB_TIMEOUT_MS。
#define SPLC_CANDEV_SAFE_WARN_MS        300u // 测温告警档(§8.2 黄警 + 记录, 3 帧)
#define SPLC_CANDEV_SAFE_GOOD_FRAMES    5u    // §8.2 测温黄警连续正常帧达标数(连续 5 帧才恢复)
#define SPLC_CANDEV_SAFE_TEMP_STALE_MS  600u // 测温禁止出光门限(§8.2, 6 帧)
#define SPLC_CANDEV_SAFE_PULLER_MS      50u  // 抽拉机构(§8.2)
#define SPLC_CANDEV_SAFE_FOCUS_MS       50u  // 聚焦头(§8.2, 无事件且无刷新)
#define SPLC_CANDEV_SAFE_TIMEOUT_MS     60u  // 未知类兜底门限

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

// ---- CAN_BIND 掉电绑定表(§7.7) ----
// 位置: EPROM 设备配置区(CONFIG_EPROM_CONFIG_START)内、deviceConfig_t 之后, 独立小节自带 CRC32。
// 刻意**不**改 deviceConfig_t: 那条路径的 CFG CRC 覆盖口径(AI_RULES 0.8)必须保持"升级前后不变"。
//
// 槽数派生规则(协议 §7.7.1): 槽数 = 外设上限 + 1, 不写死数字。
//   +1 是"设备换了新的、旧记录还没过期"时的过渡位; 槽数跟着 SPLC_CANDEV_MAX 自动走,
//   避免以后再出现"协议写 8 槽、实现只有 3 台"这种对不上的情况。
//   当前 MAX=3 → 4 槽 → 76 B(G5 配置区 512-392=120 B 余量内, 余 44 B)。
//   若将来 MAX 提到 6, 槽数会变 7 → 124 B 塞不下, 编译期守卫会直接报错逼人扩配置区
//   (扩配置区 = 改 CONFIG_EPROM_FOOTER_* + CONFIG_EPROM_LAYOUT_VER+1 + 迁移, 属人工裁决)。
#define SPLC_CANDEV_BIND_MAGIC     0x444E4243u  // 'C','B','N','D'(按小端字节序落盘)
#define SPLC_CANDEV_BIND_VER       1u
#define SPLC_CANDEV_BIND_SLOTS     (SPLC_CANDEV_MAX + 1u)
#define SPLC_CANDEV_BIND_BYTES     (8u + (SPLC_CANDEV_BIND_SLOTS * 16u) + 4u)   // MAX=3 时 76 B

typedef struct
{
  uint32_t uid;           // UID32(小端拼装)
  uint16_t class_code;    // ClassCode
  uint8_t  profile_major; // Profile 主版本
  uint8_t  node;          // 固定节点号 1..3
  uint16_t steady_ma;     // 描述符 0x30 稳态电流(冗余存, 便于掉电后仍能复核功耗)
  uint16_t peak_ma;       // 描述符 0x30 峰值电流
  uint8_t  power_src;     // SPLC_CANDEV_PWR_*
  uint8_t  flags;         // bit0=上次使能成功
  uint16_t rsv;
} sPlcCanDevBindSlot_t;   // 16 B

typedef struct
{
  uint32_t magic;
  uint8_t  ver;
  uint8_t  cnt;           // 有效槽数
  uint8_t  rsv[2];
  sPlcCanDevBindSlot_t slot[SPLC_CANDEV_BIND_SLOTS];
  uint32_t crc;           // CRC32 覆盖前 72 B
} sPlcCanDevBind_t;       // 76 B

// ---- 运行参数下发(§7.8 T5) ----
#define SPLC_CANDEV_PARAM_TEMP     0u   // 0x2002 i32(0.001 ℃) → 0x0101 测温手柄
#define SPLC_CANDEV_PARAM_POS      1u   // 0x2001 i32(µm)      → 0x0201 抽拉
#define SPLC_CANDEV_PARAM_POWER    2u   // 0x2003 u8(%)        → 0x0301 聚焦头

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
  uint8_t  safe_ok;       // 1=最近 SAFE 帧 CRC+alive 通过且未超分类 stale 门限
  uint8_t  safe_warn;     // 1=测温手柄超 300 ms 告警档(未到 600 ms 禁止出光门限)
  uint8_t  safe_latch;    // 1=已锁存(§8.2 测温>600ms/抽拉>50ms 超时): 需重新枚举/使能(操作者确认)才恢复
  uint8_t  safe_good;     // 告警档连续正常帧计数(满 5 帧才清 safe_warn); 非 warn 态保持 0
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

// 安全帧整体健康: 1=所有"已使能且在线"设备的 SAFE 帧都在各自分类门限内且校验通过。
// 无已使能设备时返回 1(基础机形态不算故障, §4.2.1)。
uint8_t sPlcCanDevMgrSafeAllOk(void);

// §8.2 某类设备的周期数据 stale 门限(ms): 测温 600 / 抽拉 50 / 聚焦 50 / 未知 60。
uint16_t sPlcCanDevMgrSafeTimeoutMs(uint16_t class_code);

// 某类设备 SAFE 帧是否全部在门限内; 该类无已使能在线设备时返回 1(基础机形态不算故障)。
uint8_t sPlcCanDevMgrClassSafeOk(uint16_t class_code);

// 测温告警档(§8.2 300 ms 黄警): 任一已使能在线测温手柄 safe_warn=1 即返回 1。
uint8_t sPlcCanDevMgrTempWarn(void);

// §8.2 锁存态: 该类(class_code)有任意设备 safe_latch!=0 即返回 1。
// 锁存设备需操作者确认(重新 scan 枚举/重新使能)才可恢复; 重新枚举经 memset 重建结构体清零。
uint8_t sPlcCanDevMgrSafeLatched(uint16_t class_code);

// 周期处理(管理器任务每 5 ms 调一次; 也可由上层手动驱动)
void sPlcCanDevMgrPoll(void);

// ---- CAN_BIND 掉电绑定表 ----
// 上电装载(sPlcCanDevMgrInit 内已自动调一次)。返回 1=表有效(magic/ver/CRC 全对)。
uint8_t sPlcCanDevMgrBindLoad(void);
// 把当前设备表写回配置区(属"管理员/工程模式"写操作, CLI 侧带门控与 confirm)。
uint8_t sPlcCanDevMgrBindSave(void);
// 清空绑定表(写全 0 + CRC, 之后 load 判为无效)。
uint8_t sPlcCanDevMgrBindClear(void);
const sPlcCanDevBind_t *sPlcCanDevMgrBindTable(void);
uint8_t sPlcCanDevMgrBindValid(void);

// ---- 运行参数下发(§7.6 ⑦, 值来源由上层治疗方案给) ----
// 按 class 定向: TEMP→0x0101/0x2002, POS→0x0201/0x2001, POWER→0x0301/0x2003。
// 返回收到肯定应答的台数; 无匹配在线设备返回 0。
uint8_t sPlcCanDevMgrParamSet(uint8_t kind, int32_t value);

// ---- 周期调度(§7.3.1): 主机每 5 ms 广播 SYNC ----
// 载荷定稿 = seq(u8, 0..255 循环), 见协议 §7.8 T6; 无在线设备时不发(基础机形态不占带宽)。
uint32_t sPlcCanDevMgrSyncCount(void);
// 实测 SYNC 发送间隔(ms): 均值/峰值/样本数; 用于判断相序是否贴住 5 ms 目标。
void sPlcCanDevMgrSyncPeriodGet(uint32_t *avgMs, uint32_t *maxMs, uint32_t *n);

// ---- HMI 报警码判定出口(§8.4) ----
// 这里只给"该报哪条", 具体 MSG_ID_T/文案由 MainApp 决定; E77 总线质量属健康检查(未做)。
// 判定优先级(§8.4): E70 离线 > E75 测温无效 > E74 抽拉故障 > E71 不兼容 > E78 缺能力 > E73 功耗;
// 宏编号不代表优先级, 只作通道号。
#define SPLC_CANDEV_ALARM_NONE      0u   // 无
#define SPLC_CANDEV_ALARM_OFFLINE   1u   // → E70 外设离线
#define SPLC_CANDEV_ALARM_INCOMPAT  2u   // → E71 不兼容(类/版本不符或描述符读不出来)
#define SPLC_CANDEV_ALARM_POWER     3u   // → E73 功耗超限(含使能被拒)
#define SPLC_CANDEV_ALARM_CAP       4u   // → E78 能力缺失(需上层先声明需求量)
#define SPLC_CANDEV_ALARM_TEMP_INVALID 5u // → E75 测温无效(测温手柄 safe_ok==0)
#define SPLC_CANDEV_ALARM_PULLER_FAULT 6u // → E74 抽拉故障(抽拉机构 safe_ok==0)
#define SPLC_CANDEV_ALARM_HOLD_MS   600u // 判定去抖: 同一码稳定这么久才上报, 避免重枚举期闪码
uint8_t sPlcCanDevMgrAlarm(void);
// 声明本机需要的总能力位(0=不声明, E78 永不触发); 由方案/机型决定, 默认 0
void sPlcCanDevMgrSetRequireMask(uint32_t mask);
uint32_t sPlcCanDevMgrRequireMask(void);
// 设备页一行文本(idx = 0..MAX-1, 台序同 list); 返回写入字符数, 0=该槽无设备
uint16_t sPlcCanDevMgrPageText(uint8_t idx, char *buf, uint16_t len);

// 注册 `can_dev list|scan|cap|safe|bind|param` CLI 命令
void sPlcCanDevMgrRegisterCommands(void);

#endif // CONFIG_BOARD_HAS_CAN

#ifdef __cplusplus
}
#endif
#endif // __SPLC_CAN_DEV_MGR_H__
