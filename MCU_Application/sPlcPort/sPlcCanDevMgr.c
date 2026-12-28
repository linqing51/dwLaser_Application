// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcCanDevMgr.c - CAN 外设设备管理器(P1: 枚举九步全流程 + 在线监管 + 安全帧校验)
//
// 依据与边界见 sPlcCanDevMgr.h 头部注释。实现口径:
//   ① 枚举串行: 广播 ReportUID → 20 ms 窗口收集 7 B 应答 → 按 UID32 升序占用 0x01..0x03
//      → 逐台 Write 0x000A(带 UID, 5 B 应用层) → ReadDesc 分块读描述符(48 B/块, 3 次重试)
//      → 身份/版本/能力交叉校验 → §4.3 功耗逐台裁决 → SetRate → Enable(0x1000=1);
//   ② 心跳只认 NMT 帧(节点→广播), 300 ms 未更新即判离线并保留绑定与计数(E70 出口);
//      心跳"使能成功后才起跳"是协议硬约束, 本模块在 Enable 前也不判离线(枚举期自带豁免);
//   ③ SAFE 帧按 §8.1 校验: CRC8(SAE J1850, 覆盖 body+alive) + alive 前进 1 或 2(允许丢 1 帧),
//      连续跳变判不可信; 各 Profile 的 body 按 class 解; 超时按 §8.2 分类门限判"周期数据不可信";
//   ④ 能力/功耗/描述符只给"判定与计数出口", 不写报警码: E70/E71/E73/E74/E75/E78 是否上 HMI 由 MainApp 决定;
//   ⑤ 管理器自带 5 ms 轮询任务(栈 384 字), 不占 mainAppTask 时间片、不改现有任务表。
#include "sPlcCanDevMgr.h"

#if CONFIG_BOARD_HAS_CAN

#include "sPlcCanBus.h"
#include "sPlc.h"              // deviceConfig_t 大小 + EPROM 读写/CRC32(配置区小节用)
#include "cli_console.h"
#include "treatmentHmi.h"      // treatmentHmiDebugWriteBlock(): 写配置区命令的固件门控
#include "FreeRTOS.h"
#include "task.h"
#include "FreeRTOS_CLI.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

// ---- 协议常量(§7.6 / §7.1 / §7.2) ----
#define SPLC_CANDEV_DESC_REPORT_UID   0x01u   // DESC 子码: 上报 UID
#define SPLC_CANDEV_PRI_DESC          4u      // 默认优先级(§5.2 DESC=4)
#define SPLC_CANDEV_UID_REPORT_LEN    7u      // T2: UID32(4)+Class(2)+ProfileMajor(1)
#define SPLC_CANDEV_NODE_ASSIGN_MS    40u     // 单台分配节点超时
#define SPLC_CANDEV_TX_TIMEOUT_MS     20u     // 单帧等发送邮箱上限(与 sPlcCanBus 内部值一致)
#define SPLC_CANDEV_RESP_TIMEOUT_MS   50u     // 单次 SVC 等应答上限(与 sPlcCanBus 内部值一致)
#define SPLC_CANDEV_DESC_TIMEOUT_MS   100u    // ReadDesc 单块(含 ISO-TP 分段拼装)
#define SPLC_CANDEV_ENABLE_TIMEOUT_MS 60u     // Enable 写超时
#define SPLC_CANDEV_RATE_MS           5u      // §7.3 抽拉/未知类 200 Hz(5 ms)
#define SPLC_CANDEV_RATE_TEMP_MS      100u    // §7.3 测温 100 ms(10 Hz; 2026-12-28 所有者裁决: 温度非瞬态量, 100 ms 足够)
#define SPLC_CANDEV_RATE_FOCUS_MS     10u     // §7.3 聚焦头 100 Hz 保底刷新(10 ms)

// 描述符 TLV TAG(§7.2)
#define SPLC_CANDEV_TLV_MODEL         0x02u
#define SPLC_CANDEV_TLV_DISPLAY_NAME  0x03u
#define SPLC_CANDEV_TLV_CLASS_VER     0x05u   // ClassCode(u16) + ProfileVer(u16)
#define SPLC_CANDEV_TLV_CAPABILITY    0x06u   // u32
#define SPLC_CANDEV_TLV_POWER         0x30u   // 8 B: 稳态/峰值/峰值时长/冲击/来源

static sPlcCanDev_t s_dev[SPLC_CANDEV_MAX];
static uint32_t s_pollSeq;                  // 已处理到的接收序号(心跳监管游标)
static uint8_t  s_taskStarted;
static uint8_t  s_scanning;                 // 1=枚举进行中(任务侧跳过超时判定)
// 枚举请求/完成握手: 枚举**只在管理器任务上下文执行**。
// 原因(2026-12-26 真机实测): 从 cliTask 直接跑枚举, 收集窗口里的 vTaskDelay(1) 因优先级低
// 被拉长到上百 ms, 该跨度内 SAFE 洪水(3 台 ≈1.5 k 帧/s)足以把 UID 应答挤出接收环,
// 表现为"开机自动枚举正常, 之后每次 can_dev scan 都 bound=0"。改成任务代跑 + CLI 等结果。
static volatile uint8_t s_scanReq;          // CLI 置 1 请求枚举
static volatile uint8_t s_scanDone;         // 任务置 1 表示本轮结束
static volatile uint8_t s_scanResult;       // 本轮绑定台数
static TaskHandle_t s_taskHandle;
static uint8_t  s_desc[SPLC_CANDEV_DESC_MAX];   // 枚举期描述符缓存(逐台复用)
static sPlcCanDevBind_t s_bind;             // CAN_BIND 掉电绑定表(EPROM 镜像)
static uint8_t  s_bindValid;
static uint32_t s_syncCnt;                  // 已发出的 SYNC 帧数(§7.3.1)
static TickType_t s_syncTickPrev;           // 上一帧 SYNC 的 tick(测实际周期)
static uint32_t s_syncGapSum;
static uint32_t s_syncGapMax;
static uint32_t s_syncGapN;
static uint8_t  s_alarm;                    // 已发布的 HMI 报警码(SPLC_CANDEV_ALARM_*)
#if CONFIG_CAN_DEV_ALARM_ENABLE
static uint8_t  s_alarmRaw;                 // 原始判定(去抖前)
static uint32_t s_alarmTick;                // 原始判定最近一次变化的时刻
#endif
static uint32_t s_requireMask;              // 上层声明的能力需求位(0=不声明)

// CAN_BIND 小节地址: 配置区起点 + deviceConfig_t 长度(不覆盖 deviceConfig, CFG CRC 口径不变)
#define SPLC_CANDEV_BIND_ADDR  (CONFIG_EPROM_CONFIG_START + (uint32_t)sizeof(deviceConfig_t))

// 编译期守卫: 绑定小节必须整体落在配置区(512 B)内; 槽数派生自外设上限, MAX 一大就会在这里炸,
// 逼人先裁决"扩配置区(动 LAYOUT_VER + 迁移)"还是改方案, 而不是静默越界写穿到 LOGINFO 区
typedef char sPlcCanDevBindFitsConfigRegion[
  ((sizeof(deviceConfig_t) + SPLC_CANDEV_BIND_BYTES) <= CONFIG_EPROM_FOOTER_CONFIG_BYTES) ? 1 : -1];
// 槽与整表字节数固定(CRC 按字计算 + 落盘布局依赖)
typedef char sPlcCanDevBindSlotMustBe16[(sizeof(sPlcCanDevBindSlot_t) == 16u) ? 1 : -1];
typedef char sPlcCanDevBindSizeMustMatch[(sizeof(sPlcCanDevBind_t) == SPLC_CANDEV_BIND_BYTES) ? 1 : -1];
typedef char sPlcCanDevBindBytesMustBeWordMultiple[((SPLC_CANDEV_BIND_BYTES % 4u) == 0u) ? 1 : -1];

// ---- 小工具 ----
static uint32_t prvNow(void){
  return (uint32_t)HAL_GetTick();
}

static uint32_t prvRd32(const uint8_t *p){
  return ((uint32_t)p[0]) | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t prvRd16(const uint8_t *p){
  return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static int32_t prvRdI32(const uint8_t *p){
  return (int32_t)prvRd32(p);
}

static int16_t prvRdI16(const uint8_t *p){
  return (int16_t)prvRd16(p);
}

// §8.2 分类 stale 门限(ms, 安全动作门限): 测温 600 / 抽拉 50 / 聚焦 50 / 未知 60
static uint16_t prvSafeStaleMs(uint16_t class_code){
  switch(class_code){
    case 0x0101u: return SPLC_CANDEV_SAFE_TEMP_STALE_MS;
    case 0x0201u: return SPLC_CANDEV_SAFE_PULLER_MS;
    case 0x0301u: return SPLC_CANDEV_SAFE_FOCUS_MS;
    default:      return SPLC_CANDEV_SAFE_TIMEOUT_MS;
  }
}

// §8.2 告警档只属测温 0x0101(300 ms 黄警); 非测温类 safe_warn 恒为 0, 不再设兜底门限
// (避免 uint32 age 超过 0xFFFF 后误置 warn)。

// CRC8 SAE J1850: poly=0x1D, init=0xFF, xorout=0xFF(与 tools/can_twin/canproto/crc.py 一致)
static uint8_t prvCrc8(const uint8_t *p, uint16_t n){
  uint8_t crc = 0xFFu;
  uint16_t i;
  uint8_t b;

  for(i = 0u; i < n; i ++){
    crc = (uint8_t)(crc ^ p[i]);
    for(b = 0u; b < 8u; b ++){
      crc = ((crc & 0x80u) != 0u) ? (uint8_t)((uint8_t)(crc << 1) ^ 0x1Du) : (uint8_t)(crc << 1);
    }
  }
  return (uint8_t)(crc ^ 0xFFu);
}

static sPlcCanDev_t *prvSlotOfNode(uint8_t node){
  uint8_t i;

  for(i = 0u; i < SPLC_CANDEV_MAX; i ++){
    if((s_dev[i].state != SPLC_CANDEV_ST_EMPTY) && (s_dev[i].node == node)){
      return &s_dev[i];
    }
  }
  return 0;
}

// 按 class 解 SAFE 帧 body(§7.3)
static void prvSafeDecode(sPlcCanDev_t *d, const uint8_t *body, uint8_t n){
  switch(d->class_code){
    case 0x0101u:                              // 测温手柄: temp_mC(i32) + quality(u8) + rsv
      if(n >= 5u){
        d->value_i32 = prvRdI32(body);
        d->quality = body[4];
      }
      break;
    case 0x0201u:                              // 抽拉: pos_um(i32) + speed_um_s(i16)
      if(n >= 6u){
        d->value_i32 = prvRdI32(body);
        d->value_i16 = prvRdI16(&body[4]);
      }
      break;
    case 0x0301u:                              // 聚焦头: 按键位图(u8) + 功率请求(u8) + rsv
      if(n >= 2u){
        d->keys = body[0];
        d->req_power = body[1];
      }
      break;
    default:
      break;
  }
}

// 处理一帧收到的东西(心跳 / SVC 应答 / SAFE)
static void prvHandleFrame(sPlcCanDev_t *dev, const sPlcCanFrame_t *f, uint32_t type){
  if(type == SPLC_CAN_TYPE_NMT){
    // §7.8 T4 心跳: DevState | ErrLo | ErrHi | alive(不带 CRC8)
    dev->last_seen = f->tick;
    dev->hb_count ++;
    if(f->dlc >= 4u){
      dev->dev_state = f->data[0];
      dev->err_lo = f->data[1];
      dev->err_hi = f->data[2];
      dev->alive = (uint8_t)(f->data[3] & 0x0Fu);
    }
    if((dev->state == SPLC_CANDEV_ST_OFFLINE) && (dev->enabled != 0u)){
      dev->state = SPLC_CANDEV_ST_ONLINE;      // 热插: 心跳恢复即回到在线
    }
  }
  else if(type == SPLC_CAN_TYPE_SAFE){
    uint8_t n = f->dlc;
    uint8_t body_n;

    dev->last_seen = f->tick;
    dev->safe_tick = f->tick;
    dev->safe_cnt ++;
    if(n < 2u){                                // body 至少 0 B, 还要 alive + CRC
      dev->safe_bad ++;
      dev->safe_ok = 0u;
      dev->safe_good = 0u;
      return;
    }
    body_n = (uint8_t)(n - 2u);
    if(prvCrc8(f->data, (uint16_t)(n - 1u)) != f->data[n - 1u]){
      dev->safe_bad ++;
      dev->safe_ok = 0u;                       // CRC 错: 本帧丢弃
      dev->safe_good = 0u;
      return;
    }
    {
      uint8_t alive = (uint8_t)(f->data[n - 2u] & 0x0Fu);
      uint8_t high = (uint8_t)(f->data[n - 2u] & 0xF0u);

      if(high != 0u){                          // §7.8 T1: 高 4 位必须为 0
        dev->safe_bad ++;
        dev->safe_ok = 0u;
        dev->safe_good = 0u;
        return;
      }
      if((dev->safe_ok != 0u) || (dev->safe_cnt > 1u)){
        uint8_t step = (uint8_t)((alive + 16u - dev->safe_alive) & 0x0Fu);
        if((step != 1u) && (step != 2u)){
          dev->safe_bad ++;
          dev->safe_ok = 0u;                   // 连续 2 帧跳变 → 数据不可信
          dev->safe_alive = alive;
          dev->safe_good = 0u;
          return;
        }
      }
      dev->safe_alive = alive;
      if(dev->safe_latch != 0u){
        // §8.2 已锁存(测温>30ms/抽拉>50ms): 只解码刷新显示值, safe_ok 保持 0,
        // warn/good 不动, 绝不自动恢复; 恢复须操作者确认(重新枚举/使能)。
        prvSafeDecode(dev, f->data, body_n);
        return;
      }
      dev->safe_ok = 1u;
      if(dev->safe_warn != 0u){
        // 告警档: 连续 GOOD_FRAMES 帧有效才清 warn; 中间坏帧已在上面分支清 good
        dev->safe_good ++;
        if(dev->safe_good >= SPLC_CANDEV_SAFE_GOOD_FRAMES){
          dev->safe_warn = 0u;
          dev->safe_good = 0u;
        }
      }
      else{
        dev->safe_good = 0u;
      }
      prvSafeDecode(dev, f->data, body_n);
    }
  }
  else if(type == SPLC_CAN_TYPE_SVC){
    dev->last_seen = f->tick;                  // 应答也是"活着"的证据
  }
}

// 统计某一节点在 [from,to) 序号区间内是否有帧(用于"应答即活"与冲突检测)
void sPlcCanDevMgrPoll(void){
  uint32_t total = sPlcCanBusRxSeq();
  uint32_t seq = s_pollSeq;
  sPlcCanFrame_t f;
  uint8_t i;

  while(seq < total){
    if(sPlcCanBusFrameGet(seq, &f) == 0u){
      seq = (total > 16u) ? (total - 16u) : 0u;   // 序号已过期, 从环内最老可用位置续
      if((int32_t)(total - seq) <= 0){
        seq = total;
      }
      continue;
    }
    seq ++;

    {
      uint32_t type = (f.id >> 21) & 0x1Fu;
      uint8_t  src = (uint8_t)((f.id >> 5) & 0xFFu);
      sPlcCanDev_t *dev = prvSlotOfNode(src);

      if(dev == 0){
        continue;                                  // 未绑定节点的帧(枚举/陌生节点)此处不管
      }
      prvHandleFrame(dev, &f, type);
    }
  }
  s_pollSeq = seq;

  if(s_scanning != 0u){
    return;
  }
  for(i = 0u; i < SPLC_CANDEV_MAX; i ++){
    if(s_dev[i].state == SPLC_CANDEV_ST_ONLINE){
      if((prvNow() - s_dev[i].last_seen) > SPLC_CANDEV_HB_TIMEOUT_MS){
        s_dev[i].state = SPLC_CANDEV_ST_OFFLINE;
        s_dev[i].drop_count ++;
      }
    }
    if(s_dev[i].enabled != 0u){
      uint32_t age = prvNow() - s_dev[i].safe_tick;
      uint8_t  isTemp   = (s_dev[i].class_code == 0x0101u);
      uint8_t  isPuller = (s_dev[i].class_code == 0x0201u);

      // §8.2 告警档: 仅测温 300 ms 黄警; warn 只能由连续 5 帧有效帧清, age 回落不清;
      // 非测温类 safe_warn 恒为 0(不设兜底门限)。
      if(isTemp != 0u){
        if(age > SPLC_CANDEV_SAFE_WARN_MS){
          s_dev[i].safe_warn = 1u;
          s_dev[i].safe_good = 0u;
        }
      }
      else{
        s_dev[i].safe_warn = 0u;
      }
      if(age > prvSafeStaleMs(s_dev[i].class_code)){
        s_dev[i].safe_ok = 0u;                   // 周期数据超时: 该路数据不可信
        if((isTemp != 0u) || (isPuller != 0u)){
          // §8.2 测温>600ms/抽拉>50ms: 锁存, 需操作者确认(重枚举/重新使能)才恢复
          s_dev[i].safe_latch = 1u;
          s_dev[i].safe_good = 0u;
        }
        // 聚焦 0x0301 与未知类不锁存: 超时后有效帧可自动恢复
      }
    }
  }
}

// ---- 枚举 ----
typedef struct
{
  uint32_t uid;
  uint16_t class_code;
  uint8_t  profile_major;
  uint8_t  pref_node;      // CAN_BIND 表里的固定节点号(0=表里没有)
  uint8_t  used;
} sPlcCanDevCand_t;

static uint8_t prvCollectUid(uint32_t windowMs, sPlcCanDevCand_t *cand){
  uint32_t seq = sPlcCanBusRxSeq();
  uint32_t total;
  uint32_t t0 = prvNow();
  sPlcCanFrame_t f;
  uint8_t n = 0u;

  for(;;){
    total = sPlcCanBusRxSeq();
    while(seq < total){
      if(sPlcCanBusFrameGet(seq, &f) == 0u){
        seq = (total > 16u) ? (total - 16u) : 0u;
        continue;
      }
      seq ++;
      {
        uint32_t type = (f.id >> 21) & 0x1Fu;
        uint8_t  src = (uint8_t)((f.id >> 5) & 0xFFu);
        if((type != SPLC_CAN_TYPE_DESC) || (src != SPLC_CAN_NODE_UNCONFIG)){
          continue;
        }
        if((f.dlc >= 8u) && ((f.data[0] & 0xF0u) == 0u)){
          uint8_t m = (uint8_t)(f.data[0] & 0x0Fu);
          if((m == SPLC_CANDEV_UID_REPORT_LEN) && (n < SPLC_CANDEV_MAX)){
            uint8_t dup = 0u;
            uint8_t k;
            for(k = 0u; k < n; k ++){
              if(cand[k].uid == prvRd32(&f.data[1])){
                dup = 1u;
              }
            }
            if(dup == 0u){
              cand[n].uid = prvRd32(&f.data[1]);
              cand[n].class_code = prvRd16(&f.data[5]);
              cand[n].profile_major = f.data[7];
              cand[n].used = 1u;
              n ++;
            }
          }
        }
      }
    }
    if((prvNow() - t0) >= windowMs){
      break;
    }
    // 这里**不能** sleep: 3 台外设全使能后总线约 1.5 k 帧/s, 20 ms 窗口内 ≈30~200 帧,
    // 而接收环只有 SPLC_CAN_HIST_DEPTH(64) 帧。实测 vTaskDelay(1) 在本任务被上级抢占后
    // 单轮可拉到 ~7 ms, 20 轮 = 140 ms → 窗口内帧数远超环深 → UID 应答被挤掉,
    // 表现为"开机自动枚举正常、之后 can_dev scan 永远 bound=0"(2026-12-26)。
    // 纯忙读能跟住中断入环速度, 20 ms 的 CPU 占用对罕见操作可接受。
  }
  return n;
}

// 排序键: 先"表里已登记的节点号(升序)", 再"未登记设备按 UID 升序"
static uint8_t prvCandLess(const sPlcCanDevCand_t *a, const sPlcCanDevCand_t *b){
  uint8_t ka = (a->pref_node != 0u) ? 0u : 1u;
  uint8_t kb = (b->pref_node != 0u) ? 0u : 1u;

  if(ka != kb){
    return (ka < kb) ? 1u : 0u;
  }
  if(ka == 0u){
    return (a->pref_node < b->pref_node) ? 1u : 0u;
  }
  return (a->uid < b->uid) ? 1u : 0u;
}

static void prvSortCand(sPlcCanDevCand_t *cand, uint8_t n){
  uint8_t i;
  uint8_t j;

  for(i = 1u; i < n; i ++){
    sPlcCanDevCand_t key = cand[i];
    j = i;
    while((j > 0u) && (prvCandLess(&key, &cand[j - 1u]) != 0u)){
      cand[j] = cand[j - 1u];
      j --;
    }
    cand[j] = key;
  }
}

// 读一个对象, 收回应用层应答(含服务头)。resp 至少 16 B。
static uint8_t prvReadObj(uint8_t node, uint16_t index, uint8_t *resp, uint16_t *respLen,
                          uint32_t *elapsedMs){
  uint32_t t0 = prvNow();
  uint8_t rc;

  rc = sPlcCanBusTpRequest(node, SPLC_CAN_SVC_READ, index, 0u, 0, 0u,
                           resp, 16u, respLen, SPLC_CANDEV_RESP_TIMEOUT_MS);
  if(elapsedMs != 0){
    *elapsedMs = prvNow() - t0;
  }
  if((rc != SPLC_CAN_OK) || (*respLen < 2u)){   // 否定应答 2 B, 肯定应答 1 B + 数据
    return 0u;
  }
  if(*respLen == 2u){                           // 否定: 第二字节是 NRC(肯定应答也带 bit7, 只能靠长度区分)
    return 0u;
  }
  return 1u;
}

// 写一个对象, 1=收到肯定应答
static uint8_t prvWriteObj(uint8_t node, uint16_t index, const uint8_t *data, uint16_t len,
                           uint32_t timeoutMs){
  uint8_t resp[8];
  uint16_t respLen = 0u;
  uint8_t rc;

  rc = sPlcCanBusTpRequest(node, SPLC_CAN_SVC_WRITE, index, 0u, data, len,
                           resp, (uint16_t)sizeof(resp), &respLen, timeoutMs);
  if((rc != SPLC_CAN_OK) || (respLen < 1u)){
    return 0u;
  }
  return (respLen == 2u) ? 0u : 1u;             // 否定应答固定 2 B(肯定只有 1 B)
}

// ⑤ 读描述符: 按 §7.8 T3 请求 offset(u16 LE)+len(u16 LE), 应答 total(u16 LE)+chunk。
// 成功返回描述符实际长度; 0=失败(超时/长度不一致/超缓存上限)。
static uint8_t prvDescRead(uint8_t node, uint32_t *lenOut){
  uint32_t offset = 0u;
  uint32_t total = 0u;
  uint8_t  first = 1u;
  uint8_t  buf[4];
  uint8_t  resp[SPLC_CANDEV_DESC_CHUNK + 8u];
  uint16_t respLen;
  uint8_t  rc;

  for(;;){
    uint32_t want = SPLC_CANDEV_DESC_CHUNK;
    uint16_t chunk;

    if(first == 0u){
      if(offset >= total){
        break;
      }
      if((total - offset) < want){
        want = total - offset;
      }
    }
    buf[0] = (uint8_t)(offset & 0xFFu);
    buf[1] = (uint8_t)((offset >> 8) & 0xFFu);
    buf[2] = (uint8_t)(want & 0xFFu);
    buf[3] = (uint8_t)((want >> 8) & 0xFFu);
    respLen = 0u;
    rc = sPlcCanBusTpRequest(node, SPLC_CAN_SVC_READ_DESC, 0u, 0u, buf, 4u,
                             resp, (uint16_t)sizeof(resp), &respLen, SPLC_CANDEV_DESC_TIMEOUT_MS);
    if((rc != SPLC_CAN_OK) || (respLen < 3u)){
      return 0u;                                 // 否定应答只有 2 B
    }
    {
      uint16_t chunkTotal = prvRd16(&resp[1]);
      chunk = (uint16_t)(respLen - 3u);

      if(chunkTotal == 0u){
        return 0u;
      }
      if(first != 0u){
        total = chunkTotal;
        first = 0u;
        if(total > SPLC_CANDEV_DESC_MAX){
          return 0u;                             // 超本机缓存上限, 按"读不到"处理
        }
      }
      else if(chunkTotal != total){
        return 0u;                               // 块间总长不一致 = 描述符损坏
      }
      if(chunk == 0u){
        return 0u;
      }
      if((offset + chunk) > total){
        return 0u;
      }
      memcpy(&s_desc[offset], &resp[3], (size_t)chunk);
      offset += chunk;
    }
  }
  *lenOut = total;
  return 1u;
}

// 解析描述符 TLV(§7.2), 只取本机用得到的 TAG。
// 返回 1=结构完整(含 0x05 Class/Ver), 0=结构损坏(越界/无 0x05)
static uint8_t prvDescParse(sPlcCanDev_t *d, const uint8_t *buf, uint32_t len){
  uint32_t i = 0u;
  uint8_t  has_class = 0u;

  d->power_known = 0u;
  d->power_src = SPLC_CANDEV_PWR_BUS;
  d->steady_ma = 0u;
  d->peak_ma = 0u;

  while((i + 2u) <= len){
    uint8_t tag = buf[i];
    uint8_t tl = buf[i + 1u];
    const uint8_t *v = &buf[i + 2u];

    if((i + 2u + (uint32_t)tl) > len){
      return 0u;
    }
    switch(tag){
      case SPLC_CANDEV_TLV_CLASS_VER:
        if(tl >= 4u){
          d->class_code = prvRd16(v);
          d->profile_major = v[3];               // ProfileVer 高字节 = 主版本
          has_class = 1u;
        }
        break;
      case SPLC_CANDEV_TLV_CAPABILITY:
        if(tl >= 4u){
          d->capability = prvRd32(v);
        }
        break;
      case SPLC_CANDEV_TLV_POWER:
        if(tl >= 8u){
          d->steady_ma = prvRd16(v);
          d->peak_ma = prvRd16(&v[2]);
          d->power_src = (uint8_t)(v[7] >> 6);   // 00 总线 / 01 自带 / 10 混合
          d->power_known = 1u;
        }
        break;
      case SPLC_CANDEV_TLV_MODEL:
      case SPLC_CANDEV_TLV_DISPLAY_NAME:
      default:                                   // 其它 TAG 一律忽略(§7.2)
        break;
    }
    i += (uint32_t)(2u + tl);
  }
  return has_class;
}

// §4.3 功耗配额: 已使能且走总线/混合供电设备的稳态之和
static uint32_t prvBusSteadyMa(void){
  uint8_t i;
  uint32_t sum = 0u;

  for(i = 0u; i < SPLC_CANDEV_MAX; i ++){
    if((s_dev[i].enabled != 0u) && (s_dev[i].power_src != SPLC_CANDEV_PWR_SELF)){
      sum += s_dev[i].steady_ma;
    }
  }
  return sum;
}

// §4.3 逐台裁决: 自带供电不占总线配额; 总线/混合按"其余稳态 + 本机峰值 ≤ 1.2 A"
static uint8_t prvPowerAdmit(const sPlcCanDev_t *d){
  if(d->power_known == 0u){
    return 1u;                                  // 未申报功耗: 无法裁决, 放行但记 power_known=0
  }
  if(d->power_src == SPLC_CANDEV_PWR_SELF){
    return 1u;
  }
  if((prvBusSteadyMa() + (uint32_t)d->peak_ma) <= SPLC_CANDEV_POWER_LIMIT_MA){
    return 1u;
  }
  return 0u;                                    // 超限: 只拒该台(E73 出口)
}

// 查 CAN_BIND 表里该 UID 固定占用的节点号(0=表里没有/表无效)
static uint8_t prvSavedNode(uint32_t uid){
  uint8_t i;

  if(s_bindValid == 0u){
    return 0u;
  }
  for(i = 0u; (i < SPLC_CANDEV_BIND_SLOTS) && (i < s_bind.cnt); i ++){
    if((s_bind.slot[i].uid == uid) && (s_bind.slot[i].node >= 1u) &&
       (s_bind.slot[i].node <= SPLC_CANDEV_MAX)){
      return s_bind.slot[i].node;
    }
  }
  return 0u;
}

uint8_t sPlcCanDevMgrScan(uint32_t windowMs){
  sPlcCanDevCand_t cand[SPLC_CANDEV_MAX];
  sPlcCanDev_t backup[SPLC_CANDEV_MAX];      // 扫前快照: 本轮 0 台应答时原样恢复
  uint8_t n;
  uint8_t bound = 0u;
  uint8_t i;
  uint8_t cmd[2];
  uint8_t usedMask = 0u;

  memset(cand, 0, sizeof(cand));
  memcpy(backup, s_dev, sizeof(s_dev));
  memset(s_dev, 0, sizeof(s_dev));
  s_pollSeq = sPlcCanBusRxSeq();
  s_scanning = 1u;

  // ② 广播 DESC/ReportUID(SF 单帧: PCI=0x01 + 子码)
  cmd[0] = 0x01u;
  cmd[1] = SPLC_CANDEV_DESC_REPORT_UID;
  (void)sPlcCanBusSend(SPLC_CANDEV_PRI_DESC, SPLC_CAN_TYPE_DESC, SPLC_CAN_NODE_BROADCAST,
                       SPLC_CAN_NODE_HOST, 0u, cmd, 2u, SPLC_CANDEV_TX_TIMEOUT_MS);
  if(windowMs == 0u){
    windowMs = SPLC_CANDEV_ENUM_WINDOW_MS;
  }
  n = prvCollectUid(windowMs, cand);
  if(n == 0u){
    // 一个都没应答: 保留扫前状态, 不清空已在线设备。
    // 理由(2026-12-26 实测): 重新枚举时总线已被 SAFE 帧占满, 清扫可能只收到 0 台,
    // 若直接把 s_dev 清空, 用户敲一次 scan 就把整条总线"扫没了"(且 s_dev 空 → E70 也不报)。
    // 设备真掉线由心跳超时(300 ms)负责判离线, 不依赖 scan。
    memcpy(s_dev, backup, sizeof(s_dev));
    s_scanning = 0u;
    s_pollSeq = sPlcCanBusRxSeq();
    return 0u;
  }
  for(i = 0u; i < n; i ++){
    cand[i].pref_node = prvSavedNode(cand[i].uid);   // §7.7: 老设备先占回原节点号
  }
  prvSortCand(cand, n);

  for(i = 0u; i < n; i ++){
    uint8_t node = 0u;
    uint8_t probe;
    uint8_t payload[5];
    uint8_t resp[16];
    uint16_t respLen = 0u;
    uint8_t rc;
    uint32_t descLen = 0u;
    uint32_t ms = 0u;
    uint8_t try;
    uint8_t got = 0u;
    sPlcCanDev_t *d = &s_dev[bound];

    // 节点号: 优先用绑定表里的固定号, 被占用/没有记录就取最小空闲号
    if((cand[i].pref_node != 0u) && ((usedMask & (uint8_t)(1u << cand[i].pref_node)) == 0u)){
      node = cand[i].pref_node;
    }
    else{
      for(probe = 1u; probe <= SPLC_CANDEV_MAX; probe ++){
        if((usedMask & (uint8_t)(1u << probe)) == 0u){
          node = probe;
          break;
        }
      }
    }
    if(node == 0u){
      continue;                                  // 节点号用满(不应发生: 候选数 ≤ 3)
    }
    usedMask = (uint8_t)(usedMask | (uint8_t)(1u << node));

    // ④ 分配节点号: 载荷必须带 UID32, 否则所有未配置设备都会接受同一节点号。
    //    协议 §7.6 口径: 广播 ReportUID 会让已配置设备退回未配置地址 0xFE, 所以这里仍用
    //    dst=0xFE 逐台分配; "重新枚举必然失败"的坑在设备侧(收到广播 ReportUID 必须复位 node),
    //    不在主机侧, 详见 §4.1.6 实测记录。
    payload[0] = node;
    payload[1] = (uint8_t)(cand[i].uid & 0xFFu);
    payload[2] = (uint8_t)((cand[i].uid >> 8) & 0xFFu);
    payload[3] = (uint8_t)((cand[i].uid >> 16) & 0xFFu);
    payload[4] = (uint8_t)((cand[i].uid >> 24) & 0xFFu);
    rc = sPlcCanBusTpRequest(SPLC_CAN_NODE_UNCONFIG, SPLC_CAN_SVC_WRITE, SPLC_CAN_OD_NODE_ID, 0u,
                             payload, 5u, resp, (uint16_t)sizeof(resp), &respLen,
                             SPLC_CANDEV_NODE_ASSIGN_MS);
    if(rc != SPLC_CAN_OK){
      continue;                                  // 无应答: 不占槽(自动重试属后续项)
    }

    d->node = node;
    d->uid = cand[i].uid;
    d->profile_major = cand[i].profile_major;
    d->class_code = cand[i].class_code;

    // ⑤ 读描述符(最多 3 次; 长度不一致/超时都算一次失败)
    for(try = 0u; try < SPLC_CANDEV_DESC_TRY; try ++){
      if(prvDescRead(node, &descLen) != 0u){
        got = 1u;
        break;
      }
    }
    if(got == 0u){
      d->state = SPLC_CANDEV_ST_DESC_BAD;        // E71 出口
      bound ++;
      continue;
    }
    d->desc_len = descLen;
    if(prvDescParse(d, s_desc, descLen) == 0u){
      d->state = SPLC_CANDEV_ST_DESC_BAD;
      bound ++;
      continue;
    }

    // ⑥ 交叉校验: 描述符与 ReportUID 应答、对象字典三者必须一致
    if((d->class_code != cand[i].class_code) || (d->profile_major != cand[i].profile_major)){
      d->state = SPLC_CANDEV_ST_INCOMPAT;
      bound ++;
      continue;
    }
    // 已知三类 Profile 主版本硬门禁(§7.3 版本规则): 主版本不同 = 不兼容; 未知类按描述符/应答一致放行
    if(((d->class_code == 0x0101u) || (d->class_code == 0x0201u) ||
        (d->class_code == 0x0301u)) && (d->profile_major != 1u)){
      d->state = SPLC_CANDEV_ST_INCOMPAT;
      bound ++;
      continue;
    }
    // ⑥a 身份复核: 0x0001 UID(u64 8 B, 应答 9 B), 低 32 位必须等于 ReportUID 的 UID32
    respLen = 0u;
    if((prvReadObj(node, SPLC_CAN_OD_UID, resp, &respLen, &ms) == 0u) || (respLen != 9u)){
      d->state = SPLC_CANDEV_ST_INCOMPAT;
      bound ++;
      continue;
    }
    if(prvRd32(&resp[1]) != d->uid){
      d->state = SPLC_CANDEV_ST_INCOMPAT;
      bound ++;
      continue;
    }
    // ⑥b 类码复核: 0x0006 ClassCode(u16, 应答 3 B)
    respLen = 0u;
    if((prvReadObj(node, SPLC_CAN_OD_CLASS, resp, &respLen, &ms) == 0u) || (respLen != 3u)){
      d->state = SPLC_CANDEV_ST_INCOMPAT;
      bound ++;
      continue;
    }
    if(prvRd16(&resp[1]) != d->class_code){
      d->state = SPLC_CANDEV_ST_INCOMPAT;
      bound ++;
      continue;
    }
    // ⑥c ProfileVer 复核: 0x0007(u16, 应答 3 B), 高字节主版本必须一致
    respLen = 0u;
    if((prvReadObj(node, SPLC_CAN_OD_PROFILE_VER, resp, &respLen, &ms) == 0u) || (respLen != 3u)){
      d->state = SPLC_CANDEV_ST_INCOMPAT;
      bound ++;
      continue;
    }
    if(resp[2] != d->profile_major){
      d->state = SPLC_CANDEV_ST_INCOMPAT;
      bound ++;
      continue;
    }
    respLen = 0u;
    if((prvReadObj(node, SPLC_CAN_OD_CAPABILITY, resp, &respLen, &ms) == 0u) || (respLen != 5u)){
      d->state = SPLC_CANDEV_ST_INCOMPAT;
      bound ++;
      continue;
    }
    if(prvRd32(&resp[1]) != d->capability){
      d->state = SPLC_CANDEV_ST_INCOMPAT;        // 描述符与对象字典能力位打架
      bound ++;
      continue;
    }
    d->resp_ms = ms;

    // ⑥ 功耗配额(逐台, 只拒该台)
    if(prvPowerAdmit(d) == 0u){
      d->state = SPLC_CANDEV_ST_POWER;
      bound ++;
      continue;
    }

    // ⑦ SetRate(§7.4 服务码 0x06): 测温 100 ms(10 Hz), 抽拉 5 ms, 聚焦头 10 ms(100 Hz 保底)。
    //    外设可回 NRC 0x01/0x02 表示用默认周期, 不算失败。
    {
      uint16_t rateMs = SPLC_CANDEV_RATE_MS;
      if(d->class_code == 0x0101u){
        rateMs = SPLC_CANDEV_RATE_TEMP_MS;
      }
      else if(d->class_code == 0x0301u){
        rateMs = SPLC_CANDEV_RATE_FOCUS_MS;
      }
      uint8_t rate[2];
      uint8_t respSet[8];
      uint16_t setLen = 0u;

      rate[0] = (uint8_t)(rateMs & 0xFFu);
      rate[1] = (uint8_t)((rateMs >> 8) & 0xFFu);
      (void)sPlcCanBusTpRequest(node, SPLC_CAN_SVC_SET_RATE, 0x0000u, 0u, rate, 2u,
                                 respSet, (uint16_t)sizeof(respSet), &setLen,
                                 SPLC_CANDEV_RESP_TIMEOUT_MS);
    }

    // ⑧ 使能: Write 0x1000 = 1, 成功后外设才起心跳(协议硬约束 3)
    {
      uint8_t en = 1u;
      if(prvWriteObj(node, SPLC_CAN_OD_ENABLE, &en, 1u, SPLC_CANDEV_ENABLE_TIMEOUT_MS) == 0u){
        d->state = SPLC_CANDEV_ST_NO_ENABLE;
        bound ++;
        continue;
      }
    }

    d->enabled = 1u;
    d->safe_ok = 0u;
    d->safe_tick = prvNow();                     // 给首帧留一个门限周期
    d->last_seen = prvNow();
    d->state = SPLC_CANDEV_ST_ONLINE;
    bound ++;
  }

  // 枚举收尾对齐时基: 设备在枚举中途就逐个使能, 之后还要继续枚举后面的设备(约 100 ms+),
  // 而扫描期间 Poll 不判超时; 若沿用"使能时刻"当 safe_tick, 扫描结束后首轮 Poll 会算出
  // age > 门限(测温 600 ms / 抽拉 50 ms) → 误置 safe_latch, 一上电就自报 E75/E74。
  // 扫描结束统一把在线设备的心跳/SAFE 时基重置为此刻。
  {
    uint32_t now = prvNow();

    for(i = 0u; i < SPLC_CANDEV_MAX; i ++){
      if(s_dev[i].state == SPLC_CANDEV_ST_ONLINE){
        s_dev[i].safe_tick = now;
        s_dev[i].last_seen = now;
      }
    }
  }
  s_pollSeq = sPlcCanBusRxSeq();
  s_scanning = 0u;
  return bound;
}

const sPlcCanDev_t *sPlcCanDevMgrDev(uint8_t idx){
  if(idx >= SPLC_CANDEV_MAX){
    return 0;
  }
  return &s_dev[idx];
}

uint8_t sPlcCanDevMgrOnlineCount(void){
  uint8_t i;
  uint8_t n = 0u;

  for(i = 0u; i < SPLC_CANDEV_MAX; i ++){
    if(s_dev[i].state == SPLC_CANDEV_ST_ONLINE){
      n ++;
    }
  }
  return n;
}

uint8_t sPlcCanDevMgrBoundCount(void){
  uint8_t i;
  uint8_t n = 0u;

  for(i = 0u; i < SPLC_CANDEV_MAX; i ++){
    if(s_dev[i].state != SPLC_CANDEV_ST_EMPTY){
      n ++;
    }
  }
  return n;
}

uint32_t sPlcCanDevMgrCapMask(void){
  uint8_t i;
  uint32_t mask = 0u;

  for(i = 0u; i < SPLC_CANDEV_MAX; i ++){
    if(s_dev[i].state == SPLC_CANDEV_ST_ONLINE){
      mask |= s_dev[i].capability;
    }
  }
  return mask;
}

uint8_t sPlcCanDevMgrRequire(uint32_t mask){
  return ((sPlcCanDevMgrCapMask() & mask) == mask) ? 1u : 0u;
}

uint8_t sPlcCanDevMgrSafeAllOk(void){
  uint8_t i;

  for(i = 0u; i < SPLC_CANDEV_MAX; i ++){
    if((s_dev[i].enabled != 0u) && (s_dev[i].state == SPLC_CANDEV_ST_ONLINE) &&
       (s_dev[i].safe_ok == 0u)){
      return 0u;
    }
  }
  return 1u;
}

uint16_t sPlcCanDevMgrSafeTimeoutMs(uint16_t class_code){
  return prvSafeStaleMs(class_code);
}

uint8_t sPlcCanDevMgrClassSafeOk(uint16_t class_code){
  uint8_t i;

  for(i = 0u; i < SPLC_CANDEV_MAX; i ++){
    sPlcCanDev_t *d = &s_dev[i];

    if((d->enabled == 0u) || (d->state != SPLC_CANDEV_ST_ONLINE) || (d->class_code != class_code)){
      continue;
    }
    if(d->safe_ok == 0u){
      return 0u;
    }
  }
  return 1u;                                  // 该类无已使能在线设备: 不算故障
}

uint8_t sPlcCanDevMgrTempWarn(void){
  uint8_t i;

  for(i = 0u; i < SPLC_CANDEV_MAX; i ++){
    sPlcCanDev_t *d = &s_dev[i];

    if((d->enabled != 0u) && (d->state == SPLC_CANDEV_ST_ONLINE) &&
       (d->class_code == 0x0101u) && (d->safe_warn != 0u)){
      return 1u;
    }
  }
  return 0u;
}

uint8_t sPlcCanDevMgrSafeLatched(uint16_t class_code){
  uint8_t i;

  for(i = 0u; i < SPLC_CANDEV_MAX; i ++){
    sPlcCanDev_t *d = &s_dev[i];

    if((d->class_code == class_code) && (d->safe_latch != 0u)){
      return 1u;
    }
  }
  return 0u;
}

// ---- CAN_BIND 掉电绑定表(§7.7: 绑定关系存主机配置区, 管理员/工程模式才可改) ----
uint8_t sPlcCanDevMgrBindLoad(void){
  uint32_t crc;

  memset(&s_bind, 0, sizeof(s_bind));
  s_bindValid = 0u;
  if(epromRead(SPLC_CANDEV_BIND_ADDR, (uint8_t *)&s_bind, (uint16_t)sizeof(s_bind)) != HAL_OK){
    return 0u;
  }
  crc = sPlcCrc32Calc((uint32_t *)&s_bind, (sizeof(s_bind) - 4u) / 4u);
  if((s_bind.magic != SPLC_CANDEV_BIND_MAGIC) || (s_bind.ver != SPLC_CANDEV_BIND_VER) ||
     (s_bind.cnt > SPLC_CANDEV_BIND_SLOTS) || (s_bind.crc != crc)){
    memset(&s_bind, 0, sizeof(s_bind));      // 无表/坏表: 一律按"没有绑定关系"处理, 不阻塞启动
    return 0u;
  }
  s_bindValid = 1u;
  return 1u;
}

uint8_t sPlcCanDevMgrBindSave(void){
  uint8_t i;
  uint8_t n = 0u;

  memset(&s_bind, 0, sizeof(s_bind));
  s_bind.magic = SPLC_CANDEV_BIND_MAGIC;
  s_bind.ver = SPLC_CANDEV_BIND_VER;
  for(i = 0u; i < SPLC_CANDEV_MAX; i ++){
    const sPlcCanDev_t *d = &s_dev[i];

    if((d->state == SPLC_CANDEV_ST_EMPTY) || (d->state == SPLC_CANDEV_ST_DESC_BAD)){
      continue;                              // 读不到描述符的不入表(下次当新设备)
    }
    s_bind.slot[n].uid = d->uid;
    s_bind.slot[n].class_code = d->class_code;
    s_bind.slot[n].profile_major = d->profile_major;
    s_bind.slot[n].node = d->node;
    s_bind.slot[n].steady_ma = d->steady_ma;
    s_bind.slot[n].peak_ma = d->peak_ma;
    s_bind.slot[n].power_src = d->power_src;
    s_bind.slot[n].flags = (d->enabled != 0u) ? 0x01u : 0x00u;
    n ++;
  }
  s_bind.cnt = n;
  s_bind.crc = sPlcCrc32Calc((uint32_t *)&s_bind, (sizeof(s_bind) - 4u) / 4u);
  if(epromWrite(SPLC_CANDEV_BIND_ADDR, (uint8_t *)&s_bind, (uint16_t)sizeof(s_bind)) != HAL_OK){
    s_bindValid = 0u;
    return 0u;
  }
  s_bindValid = 1u;
  return 1u;
}

uint8_t sPlcCanDevMgrBindClear(void){
  memset(&s_bind, 0, sizeof(s_bind));
  s_bind.crc = sPlcCrc32Calc((uint32_t *)&s_bind, (sizeof(s_bind) - 4u) / 4u);
  s_bindValid = 0u;
  return (epromWrite(SPLC_CANDEV_BIND_ADDR, (uint8_t *)&s_bind,
                     (uint16_t)sizeof(s_bind)) == HAL_OK) ? 1u : 0u;
}

const sPlcCanDevBind_t *sPlcCanDevMgrBindTable(void){
  return &s_bind;
}

uint8_t sPlcCanDevMgrBindValid(void){
  return s_bindValid;
}

// ---- 运行参数下发(§7.6 ⑦ / §7.8 T5): 按 class 定向, i32 参数必然走 ISO-TP 两帧 ----
// §7.8 T5 参数范围: 温度 20000..90000(0.001 ℃), 位置 0..40000(µm), 功率 0..100(%)
static uint8_t prvParamInRange(uint8_t kind, int32_t value){
  switch(kind){
    case SPLC_CANDEV_PARAM_TEMP:
      return ((value >= 20000) && (value <= 90000)) ? 1u : 0u;
    case SPLC_CANDEV_PARAM_POS:
      return ((value >= 0) && (value <= 40000)) ? 1u : 0u;
    case SPLC_CANDEV_PARAM_POWER:
      return ((value >= 0) && (value <= 100)) ? 1u : 0u;
    default:
      return 0u;
  }
}

uint8_t sPlcCanDevMgrParamSet(uint8_t kind, int32_t value){
  uint8_t i;
  uint8_t n = 0u;
  uint8_t buf[4];

  if(prvParamInRange(kind, value) == 0u){
    return 0u;                                // 越界: 前置拦截, 不发总线
  }
  for(i = 0u; i < SPLC_CANDEV_MAX; i ++){
    sPlcCanDev_t *d = &s_dev[i];
    uint16_t idx;
    uint16_t len;

    if((d->state != SPLC_CANDEV_ST_ONLINE) || (d->enabled == 0u)){
      continue;                              // 只有已使能的在线设备接受参数
    }
    switch(kind){
      case SPLC_CANDEV_PARAM_TEMP:
        if(d->class_code != 0x0101u){
          continue;
        }
        idx = 0x2002u;
        len = 4u;
        break;
      case SPLC_CANDEV_PARAM_POS:
        if(d->class_code != 0x0201u){
          continue;
        }
        idx = 0x2001u;
        len = 4u;
        break;
      case SPLC_CANDEV_PARAM_POWER:
        if(d->class_code != 0x0301u){
          continue;
        }
        idx = 0x2003u;
        len = 1u;
        break;
      default:
        return 0u;
    }
    buf[0] = (uint8_t)((uint32_t)value & 0xFFu);
    buf[1] = (uint8_t)(((uint32_t)value >> 8) & 0xFFu);
    buf[2] = (uint8_t)(((uint32_t)value >> 16) & 0xFFu);
    buf[3] = (uint8_t)(((uint32_t)value >> 24) & 0xFFu);
    if(prvWriteObj(d->node, idx, buf, len, SPLC_CANDEV_RESP_TIMEOUT_MS) != 0u){
      n ++;
    }
  }
  return n;
}

// ---- 周期调度(§7.3.1): 主机每 5 ms 广播 SYNC, 载荷 = seq(u8), 定稿见 §7.8 T6 ----
uint32_t sPlcCanDevMgrSyncCount(void){
  return s_syncCnt;
}

static void prvSyncTick(void){
  uint8_t seq;
  TickType_t now;

  if(sPlcCanDevMgrOnlineCount() == 0u){
    return;                                  // 无在线外设不发: 基础机形态不占带宽
  }
  seq = (uint8_t)(s_syncCnt & 0xFFu);
  if(sPlcCanBusSend(1u, SPLC_CAN_TYPE_SYNC, SPLC_CAN_NODE_BROADCAST, SPLC_CAN_NODE_HOST, 0u,
                    &seq, 1u, 5u) == SPLC_CAN_OK){
    now = xTaskGetTickCount();
    if(s_syncCnt > 0u){
      TickType_t gap = now - s_syncTickPrev;

      // 断档(离线/枚举/长时间不发)不参与统计, 否则峰值会被"停机 35 s"这种间隔污染
      if((uint32_t)gap <= (uint32_t)pdMS_TO_TICKS(100u)){
        s_syncGapSum += (uint32_t)gap;
        s_syncGapN ++;
        if((uint32_t)gap > s_syncGapMax){
          s_syncGapMax = (uint32_t)gap;
        }
      }
    }
    s_syncTickPrev = now;
    s_syncCnt ++;
  }
}

// 实测 SYNC 周期(ms): 返回最近一次发送间隔的累计均值, 供 CLI 判断相序是否达标(label 5 ms)
void sPlcCanDevMgrSyncPeriodGet(uint32_t *avgMs, uint32_t *maxMs, uint32_t *n){
  if(avgMs != 0){
    *avgMs = (s_syncGapN == 0u) ? 0u : (s_syncGapSum / s_syncGapN);
  }
  if(maxMs != 0){
    *maxMs = s_syncGapMax;
  }
  if(n != 0){
    *n = s_syncGapN;
  }
}

// ---- HMI 报警码判定出口(§8.4) ----
// 优先级: E70(离线) > E75(测温无效) > E74(抽拉故障) > E71(不兼容) > E78(缺能力) > E73(功耗)。
// 去抖: 原始码变化即重新计时, 同一码连续稳定 HOLD_MS 才对外发布, 免得枚举/插拔瞬间刷屏。
uint8_t sPlcCanDevMgrAlarm(void){
#if CONFIG_CAN_DEV_ALARM_ENABLE
  return s_alarm;
#else
  return SPLC_CANDEV_ALARM_NONE;                // 报警功能临时屏蔽(外设未就绪): 对外恒无报警
#endif
}

void sPlcCanDevMgrSetRequireMask(uint32_t mask){
  s_requireMask = mask;
}

uint32_t sPlcCanDevMgrRequireMask(void){
  return s_requireMask;
}

#if CONFIG_CAN_DEV_ALARM_ENABLE
static uint8_t prvAlarmRaw(void){
  uint8_t i;
  uint8_t offline = 0u;
  uint8_t incompat = 0u;
  uint8_t power = 0u;
  uint8_t tempInvalid = 0u;
  uint8_t pullerFault = 0u;

  for(i = 0u; i < SPLC_CANDEV_MAX; i ++){
    sPlcCanDev_t *d = &s_dev[i];

    switch(d->state){
      case SPLC_CANDEV_ST_OFFLINE:
        offline = 1u;
        break;
      case SPLC_CANDEV_ST_INCOMPAT:
      case SPLC_CANDEV_ST_DESC_BAD:   // 描述符读不出来 = 认不出这台设备, 与"不兼容"同码
        incompat = 1u;
        break;
      case SPLC_CANDEV_ST_POWER:
      case SPLC_CANDEV_ST_NO_ENABLE:
        power = 1u;
        break;
      default:
        break;
    }
    // §8.4 E75/E74: 已使能且在线的测温/抽拉, safe_ok==0 即对应故障(原始判定, 去抖在外层);
    // 测温黄警(safe_warn!=0, 超 300 ms 未刷新但未到 600 ms 锁存)同样报 E75 并拦 READY(2026-12-28 裁决)
    if((d->enabled != 0u) && (d->state == SPLC_CANDEV_ST_ONLINE) &&
       ((d->safe_ok == 0u) || ((d->class_code == 0x0101u) && (d->safe_warn != 0u)))){
      if(d->class_code == 0x0101u){
        tempInvalid = 1u;
      }
      else if(d->class_code == 0x0201u){
        pullerFault = 1u;
      }
    }
  }
  if(offline != 0u){
    return SPLC_CANDEV_ALARM_OFFLINE;
  }
  if(tempInvalid != 0u){
    return SPLC_CANDEV_ALARM_TEMP_INVALID;
  }
  if(pullerFault != 0u){
    return SPLC_CANDEV_ALARM_PULLER_FAULT;
  }
  if(incompat != 0u){
    return SPLC_CANDEV_ALARM_INCOMPAT;
  }
  if((s_requireMask != 0u) && (sPlcCanDevMgrRequire(s_requireMask) == 0u)){
    return SPLC_CANDEV_ALARM_CAP;
  }
  if(power != 0u){
    return SPLC_CANDEV_ALARM_POWER;
  }
  return SPLC_CANDEV_ALARM_NONE;
}

static void prvAlarmUpdate(void){
  uint32_t now = prvNow();
  uint8_t raw = prvAlarmRaw();

  if(raw != s_alarmRaw){
    s_alarmRaw = raw;
    s_alarmTick = now;
    return;
  }
  if((s_alarm != raw) && ((now - s_alarmTick) >= SPLC_CANDEV_ALARM_HOLD_MS)){
    s_alarm = raw;
  }
}
#else
static void prvAlarmUpdate(void){
  // 报警功能临时屏蔽(外设未就绪): 不计算/不发布 E7x; 原始检测与 can_dev safe 诊断照常更新
  s_alarm = SPLC_CANDEV_ALARM_NONE;
}
#endif

// 设备页一行文本(ASCII, 供 HMI 设备页直接 SetTextValue)
uint16_t sPlcCanDevMgrPageText(uint8_t idx, char *buf, uint16_t len){
  const sPlcCanDev_t *d;
  int n;

  if((idx >= SPLC_CANDEV_MAX) || (buf == 0) || (len < 8u)){
    return 0u;
  }
  d = &s_dev[idx];
  if(d->state == SPLC_CANDEV_ST_EMPTY){
    return 0u;
  }
  switch(d->state){
    case SPLC_CANDEV_ST_ONLINE:
      if(d->class_code == 0x0101u){
        n = snprintf(buf, len, "N%u %ld.%03ldC q%u",
                     (unsigned)d->node, (long)(d->value_i32 / 1000),
                     (long)((d->value_i32 >= 0) ? (d->value_i32 % 1000) : ((-d->value_i32) % 1000)),
                     (unsigned)d->quality);
      }
      else if(d->class_code == 0x0201u){
        n = snprintf(buf, len, "N%u POS %ldum v%d", (unsigned)d->node,
                     (long)d->value_i32, (int)d->value_i16);
      }
      else if(d->class_code == 0x0301u){
        n = snprintf(buf, len, "N%u PWR %u%% K%02X", (unsigned)d->node,
                     (unsigned)d->req_power, (unsigned)d->keys);
      }
      else{
        n = snprintf(buf, len, "N%u CLASS %04lX", (unsigned)d->node,
                     (unsigned long)d->class_code);
      }
      break;
    case SPLC_CANDEV_ST_OFFLINE:
      n = snprintf(buf, len, "N%u OFFLINE", (unsigned)d->node);
      break;
    case SPLC_CANDEV_ST_INCOMPAT:
      n = snprintf(buf, len, "N%u INCOMPAT", (unsigned)d->node);
      break;
    case SPLC_CANDEV_ST_DESC_BAD:
      n = snprintf(buf, len, "N%u DESCBAD", (unsigned)d->node);
      break;
    case SPLC_CANDEV_ST_POWER:
      n = snprintf(buf, len, "N%u POWER>%umA", (unsigned)d->node, (unsigned)SPLC_CANDEV_POWER_LIMIT_MA);
      break;
    case SPLC_CANDEV_ST_NO_ENABLE:
      n = snprintf(buf, len, "N%u NOENABLE", (unsigned)d->node);
      break;
    default:
      n = snprintf(buf, len, "N%u ?", (unsigned)d->node);
      break;
  }
  if(n <= 0){
    return 0u;
  }
  return (uint16_t)(((uint16_t)n >= len) ? (uint16_t)(len - 1u) : (uint16_t)n);
}

// ---- 管理器任务 ----
static void prvDevMgrTask(void *argument);

static uint8_t prvStartTask(void){
  if(s_taskStarted != 0u){
    return 1u;
  }
  if(xTaskCreate(prvDevMgrTask, "canDevMgr", 384u, 0, (UBaseType_t)(tskIDLE_PRIORITY + 2u), &s_taskHandle) != pdPASS){
    return 0u;
  }
  s_taskStarted = 1u;
  return 1u;
}

static void prvDevMgrTask(void *argument){
  TickType_t last;

  (void)argument;
  vTaskDelay(pdMS_TO_TICKS(200u));      // 让总线对端先上电稳定, 再做首次自动枚举
  (void)sPlcCanDevMgrScan(SPLC_CANDEV_ENUM_WINDOW_MS);
  last = xTaskGetTickCount();
  for(;;){
    if(s_scanReq != 0u){
      s_scanReq = 0u;
      s_scanResult = sPlcCanDevMgrScan(SPLC_CANDEV_ENUM_WINDOW_MS);
      s_scanDone = 1u;                 // 握手完成: CLI 侧据此返回
      last = xTaskGetTickCount();
    }
    if(s_scanning == 0u){
      prvSyncTick();                  // §7.3.1: 5 ms SYNC 相序基准(枚举期让路)
    }
    sPlcCanDevMgrPoll();
    prvAlarmUpdate();                   // 报警码去抖(§8.3): 稳定 600 ms 才对外发布
    // 绝对节拍而不是相对延时: 相对延时会把 Poll 耗时与抢占抖动叠加进周期, 相序会持续跑偏
    vTaskDelayUntil(&last, pdMS_TO_TICKS(SPLC_CANDEV_PERIOD_MS));
  }
}

uint8_t sPlcCanDevMgrInit(void){
  memset(s_dev, 0, sizeof(s_dev));
  (void)sPlcCanDevMgrBindLoad();       // §7.7: 上电先把掉电绑定表读进 RAM(只读, 不自动写)
  s_pollSeq = sPlcCanBusRxSeq();
  if(xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED){
    return 1u;                          // 调度器未起: 由 RegisterCommands(任务上下文)补建任务
  }
  return prvStartTask();
}

// ---- CLI: can_dev list|scan|cap|safe ----
static size_t prvAppend(char *buf, size_t max, size_t used, const char *fmt, ...){
  va_list ap;
  int n;

  if(used >= max){
    return used;
  }
  va_start(ap, fmt);
  n = vsnprintf(&buf[used], max - used, fmt, ap);
  va_end(ap);
  if(n < 0){
    return used;
  }
  used += (size_t)n;
  if(used > max){
    used = max;
  }
  return used;
}

static const char *prvStateName(uint8_t state){
  switch(state){
    case SPLC_CANDEV_ST_ONLINE:    return "online";
    case SPLC_CANDEV_ST_OFFLINE:   return "offline";
    case SPLC_CANDEV_ST_INCOMPAT:  return "incompat";
    case SPLC_CANDEV_ST_DESC_BAD:  return "descbad";
    case SPLC_CANDEV_ST_POWER:     return "power";
    case SPLC_CANDEV_ST_NO_ENABLE: return "noenable";
    default:                       return "empty";
  }
}

static BaseType_t prvCmdList(char *pcWriteBuffer, size_t xWriteBufferLen){
  size_t used = 0u;
  uint8_t i;
  uint32_t perAvg = 0u;
  uint32_t perMax = 0u;
  uint32_t perN = 0u;

  sPlcCanDevMgrSyncPeriodGet(&perAvg, &perMax, &perN);
  used = prvAppend(pcWriteBuffer, xWriteBufferLen, used,
                   "can_dev: bound=%u online=%u cap=0x%08lX safe=%s bind=%u/%u "
                   "alarm=%u need=0x%08lX sync=%lu(avg/max=%lu/%lums n=%lu)\r\n",
                   (unsigned)sPlcCanDevMgrBoundCount(), (unsigned)sPlcCanDevMgrOnlineCount(),
                   (unsigned long)sPlcCanDevMgrCapMask(),
                   (sPlcCanDevMgrSafeAllOk() != 0u) ? "ok" : "STALE",
                   (unsigned)sPlcCanDevMgrBindValid(),
                   (sPlcCanDevMgrBindValid() != 0u) ? (unsigned)s_bind.cnt : 0u,
                   (unsigned)s_alarm, (unsigned long)s_requireMask,
                   (unsigned long)sPlcCanDevMgrSyncCount(),
                   (unsigned long)perAvg, (unsigned long)perMax, (unsigned long)perN);
  used = prvAppend(pcWriteBuffer, xWriteBufferLen, used,
                   " idx node state    uid       class  cap        en mA(ss/pk) safe(ok/bad) hb drop\r\n");
  for(i = 0u; i < SPLC_CANDEV_MAX; i ++){
    const sPlcCanDev_t *d = &s_dev[i];
    if(d->state == SPLC_CANDEV_ST_EMPTY){
      continue;
    }
    used = prvAppend(pcWriteBuffer, xWriteBufferLen, used,
                     " %u   %02X  %-8s %08lX  0x%04lX 0x%08lX %2u %4u/%-4u  %u/%-3lu      %4lu %4lu\r\n",
                     (unsigned)i, (unsigned)d->node, prvStateName(d->state),
                     (unsigned long)d->uid, (unsigned long)d->class_code,
                     (unsigned long)d->capability, (unsigned)d->enabled,
                     (unsigned)d->steady_ma, (unsigned)d->peak_ma,
                     (unsigned)d->safe_ok, (unsigned long)d->safe_bad,
                     (unsigned long)d->hb_count, (unsigned long)d->drop_count);
  }
  return pdFALSE;
}

static BaseType_t prvCmdSafe(char *pcWriteBuffer, size_t xWriteBufferLen){
  size_t used = 0u;
  uint8_t i;

  used = prvAppend(pcWriteBuffer, xWriteBufferLen, used,
                   "can_dev safe: all_ok=%u temp_warn=%u timeout: temp=%ums(warn=%ums) "
                   "puller=%ums focus=%ums other=%ums\r\n",
                   (unsigned)sPlcCanDevMgrSafeAllOk(), (unsigned)sPlcCanDevMgrTempWarn(),
                   (unsigned)sPlcCanDevMgrSafeTimeoutMs(0x0101u), (unsigned)SPLC_CANDEV_SAFE_WARN_MS,
                   (unsigned)sPlcCanDevMgrSafeTimeoutMs(0x0201u),
                   (unsigned)sPlcCanDevMgrSafeTimeoutMs(0x0301u),
                   (unsigned)SPLC_CANDEV_SAFE_TIMEOUT_MS);
  for(i = 0u; i < SPLC_CANDEV_MAX; i ++){
    const sPlcCanDev_t *d = &s_dev[i];
    if(d->state == SPLC_CANDEV_ST_EMPTY){
      continue;
    }
    used = prvAppend(pcWriteBuffer, xWriteBufferLen, used,
                     " node=%02X ok=%u warn=%u latch=%u to=%ums alive=%2u cnt=%lu bad=%lu age=%lums "
                     "val=%ld/%d key=%02X\r\n",
                     (unsigned)d->node, (unsigned)d->safe_ok, (unsigned)d->safe_warn,
                     (unsigned)d->safe_latch,
                     (unsigned)sPlcCanDevMgrSafeTimeoutMs(d->class_code),
                     (unsigned)d->safe_alive,
                     (unsigned long)d->safe_cnt, (unsigned long)d->safe_bad,
                     (unsigned long)((d->safe_cnt == 0u) ? 0u : (prvNow() - d->safe_tick)),
                     (long)d->value_i32, (int)d->value_i16, (unsigned)d->keys);
  }
  return pdFALSE;
}

static BaseType_t prvCmdCap(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString){
  const char *pcMask;
  BaseType_t xMaskLen = 0;
  uint32_t mask = 0u;
  uint8_t i;

  pcMask = FreeRTOS_CLIGetParameter(pcCommandString, 2, &xMaskLen);
  if(pcMask == 0){
    snprintf(pcWriteBuffer, xWriteBufferLen, "can_dev cap <mask_hex>  (1=ok, 0=missing capability E78)\r\n");
    return pdFALSE;
  }
  mask = 0u;
  for(i = 0u; i < (uint8_t)xMaskLen; i ++){
    uint8_t c = (uint8_t)pcMask[i];
    uint8_t v;
    if((c >= '0') && (c <= '9')){
      v = (uint8_t)(c - '0');
    }
    else if((c >= 'a') && (c <= 'f')){
      v = (uint8_t)(c - 'a' + 10u);
    }
    else if((c >= 'A') && (c <= 'F')){
      v = (uint8_t)(c - 'A' + 10u);
    }
    else if((c == 'x') || (c == 'X')){
      continue;
    }
    else{
      snprintf(pcWriteBuffer, xWriteBufferLen, "can_dev cap: bad hex\r\n");
      return pdFALSE;
    }
    mask = (uint32_t)((mask << 4) | v);
  }
  snprintf(pcWriteBuffer, xWriteBufferLen,
           "can_dev cap mask=0x%08lX online_cap=0x%08lX => %s\r\n",
           (unsigned long)mask, (unsigned long)sPlcCanDevMgrCapMask(),
           (sPlcCanDevMgrRequire(mask) != 0u) ? "OK" : "MISSING(E78)");
  return pdFALSE;
}

static BaseType_t prvCmdScan(char *pcWriteBuffer, size_t xWriteBufferLen){
  uint32_t t0 = prvNow();
  uint8_t n;

  if((s_taskStarted == 0u) || (xTaskGetCurrentTaskHandle() == s_taskHandle)){
    n = sPlcCanDevMgrScan(SPLC_CANDEV_ENUM_WINDOW_MS);   // 无任务/本任务: 直接跑
  }
  else{
    // 交给管理器任务(+2 优先级)代跑: 收集窗口不会被低优先级延迟拉长(见 s_scanReq 注释)
    s_scanDone = 0u;
    s_scanResult = 0u;
    s_scanReq = 1u;
    while(s_scanDone == 0u){
      if((prvNow() - t0) >= 3000u){
        break;                                            // 任务未响应: 不阻塞串口
      }
      vTaskDelay(pdMS_TO_TICKS(5u));
    }
    n = s_scanResult;
  }

  snprintf(pcWriteBuffer, xWriteBufferLen,
           "can_dev scan: bound=%u online=%u safe=%u took=%lums%s\r\n",
           (unsigned)n, (unsigned)sPlcCanDevMgrOnlineCount(),
           (unsigned)sPlcCanDevMgrSafeAllOk(), (unsigned long)(prvNow() - t0),
           (n == 0u) ? " (no reply, previous state kept)" : "");
  return pdFALSE;
}

// can_dev rate [ms]: 总线帧率与负载率实测(固件侧计数, 不依赖 PC 侧工具)
//   rx_ext = CAN2 收到的全部扩展帧(本协议每帧都是扩展帧), 增量/时长即总线帧率;
//   负载率按单帧位长折算: 29 位 ID + 8 B 数据标称 130 bit, 位填充最坏 +15% ≈ 150 bit。
//   两档都打出来, 验收指标(§13 P1: 200 Hz 下 ≤30%)以 worst 档为准。
static BaseType_t prvCmdRate(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString){
  const char *pcMs;
  BaseType_t xMsLen = 0;
  uint32_t ms = 1000u;
  uint32_t rx0, tx0, rx1, tx1, el, drx, dtx;

  pcMs = FreeRTOS_CLIGetParameter(pcCommandString, 2, &xMsLen);
  if((pcMs != 0) && (xMsLen > 0)){
    uint32_t v = 0u;
    BaseType_t k;
    for(k = 0; k < xMsLen; k ++){
      if((pcMs[k] < '0') || (pcMs[k] > '9')){
        snprintf(pcWriteBuffer, xWriteBufferLen, "can_dev rate: bad ms\r\n");
        return pdFALSE;
      }
      v = (v * 10u) + (uint32_t)(pcMs[k] - '0');
    }
    if(v >= 50u && v <= 10000u){
      ms = v;
    }
  }
  rx0 = sPlcCanBusStatGet()->rx_ext;
  tx0 = sPlcCanBusStatGet()->tx_ok;
  el = prvNow();
  vTaskDelay(pdMS_TO_TICKS(ms));
  rx1 = sPlcCanBusStatGet()->rx_ext;
  tx1 = sPlcCanBusStatGet()->tx_ok;
  el = prvNow() - el;
  if(el == 0u){
    el = 1u;
  }
  drx = rx1 - rx0;
  dtx = tx1 - tx0;
  // 百分比(一位小数) = drx*位长/(el*500000)*100*10 = drx*位长*2/el... 取整口径见下
  snprintf(pcWriteBuffer, xWriteBufferLen,
           "can_dev rate: %lums rx=%lu tx=%lu fps=%lu load=%lu.%lu%% (worst@150b %lu.%lu%%) 500k\r\n",
           (unsigned long)el, (unsigned long)drx, (unsigned long)dtx,
           (unsigned long)((drx * 1000u) / el),
           (unsigned long)((drx * 26u) / el), (unsigned long)(((drx * 260u) / el) % 10u),
           (unsigned long)((drx * 30u) / el), (unsigned long)(((drx * 300u) / el) % 10u));
  return pdFALSE;
}


//   1) 过 treatmentHmiDebugWriteBlock()(与 eprom_clear dev_cfg 同一门控)
//   2) 枚举过程本身只读表、绝不自动写(否则插拔一次就改配置区, 违反 AI_RULES 0.8)
static BaseType_t prvCmdBind(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString){
  const sPlcCanDevBind_t *b = sPlcCanDevMgrBindTable();
  const char *pcAct;
  BaseType_t xActLen = 0;
  size_t used = 0u;
  uint8_t i;

  pcAct = FreeRTOS_CLIGetParameter(pcCommandString, 2, &xActLen);
  if(pcAct != 0){
    uint8_t isSave = (strncmp(pcAct, "save", (size_t)xActLen) == 0) ? 1u : 0u;
    uint8_t isClear = (strncmp(pcAct, "clear", (size_t)xActLen) == 0) ? 1u : 0u;

    if((isSave != 0u) || (isClear != 0u)){
      uint8_t why = treatmentHmiDebugWriteBlock();
      uint8_t ok;

      if(why != 0u){
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "can_dev bind: refused, treatment/verify flow in progress\r\n");
        return pdFALSE;
      }
      if(isClear != 0u){
        const char *pcConf;
        BaseType_t xConfLen = 0;

        pcConf = FreeRTOS_CLIGetParameter(pcCommandString, 3, &xConfLen);
        if((pcConf == 0) || (strncmp(pcConf, "confirm", (size_t)xConfLen) != 0)){
          snprintf(pcWriteBuffer, xWriteBufferLen,
                   "can_dev bind clear: writes the whole bind region; add trailing 'confirm'\r\n");
          return pdFALSE;
        }
        ok = sPlcCanDevMgrBindClear();
      }
      else{
        ok = sPlcCanDevMgrBindSave();
      }
      snprintf(pcWriteBuffer, xWriteBufferLen,
               "can_dev bind %s: %s (valid=%u cnt=%u)\r\n",
               (isClear != 0u) ? "clear" : "save", (ok != 0u) ? "ok" : "EPROM write failed",
               (unsigned)sPlcCanDevMgrBindValid(),
               (unsigned)((sPlcCanDevMgrBindValid() != 0u) ? b->cnt : 0u));
      return pdFALSE;
    }
  }

  used = prvAppend(pcWriteBuffer, xWriteBufferLen, used,
                   "can_dev bind: valid=%u slots=%u/%u ver=%u magic=0x%08lX\r\n",
                   (unsigned)sPlcCanDevMgrBindValid(), (unsigned)b->cnt,
                   (unsigned)SPLC_CANDEV_BIND_SLOTS, (unsigned)b->ver,
                   (unsigned long)b->magic);
  for(i = 0u; i < SPLC_CANDEV_BIND_SLOTS; i ++){
    if(i >= b->cnt){
      break;
    }
    used = prvAppend(pcWriteBuffer, xWriteBufferLen, used,
                     " slot%u node=%02X uid=%08lX class=0x%04lX prof=%u mA=%u/%u src=%u en=%u\r\n",
                     (unsigned)i, (unsigned)b->slot[i].node, (unsigned long)b->slot[i].uid,
                     (unsigned long)b->slot[i].class_code, (unsigned)b->slot[i].profile_major,
                     (unsigned)b->slot[i].steady_ma, (unsigned)b->slot[i].peak_ma,
                     (unsigned)b->slot[i].power_src, (unsigned)(b->slot[i].flags & 0x01u));
  }
  return pdFALSE;
}

// can_dev param <temp|pos|power> <value>: 目标参数下发(§7.6 ⑦ / §7.8 T5)
static BaseType_t prvCmdParam(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString){
  const char *pcWhat;
  const char *pcVal;
  BaseType_t xWhatLen = 0;
  BaseType_t xValLen = 0;
  uint8_t kind;
  int32_t value = 0;
  uint8_t i;
  uint8_t sent = 0u;

  pcWhat = FreeRTOS_CLIGetParameter(pcCommandString, 2, &xWhatLen);
  pcVal = FreeRTOS_CLIGetParameter(pcCommandString, 3, &xValLen);
  if((pcWhat == 0) || (pcVal == 0)){
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "can_dev param <temp|pos|power> <value>  (temp: 0.001C, pos: um, power: %%)\r\n");
    return pdFALSE;
  }
  if(strncmp(pcWhat, "temp", (size_t)xWhatLen) == 0){
    kind = SPLC_CANDEV_PARAM_TEMP;
  }
  else if(strncmp(pcWhat, "pos", (size_t)xWhatLen) == 0){
    kind = SPLC_CANDEV_PARAM_POS;
  }
  else if(strncmp(pcWhat, "power", (size_t)xWhatLen) == 0){
    kind = SPLC_CANDEV_PARAM_POWER;
  }
  else{
    snprintf(pcWriteBuffer, xWriteBufferLen, "can_dev param: unknown target\r\n");
    return pdFALSE;
  }
  for(i = 0u; i < (uint8_t)xValLen; i ++){
    char c = pcVal[i];
    if((c < '0') || (c > '9')){
      snprintf(pcWriteBuffer, xWriteBufferLen, "can_dev param: bad value\r\n");
      return pdFALSE;
    }
    value = (int32_t)((value * 10) + (int32_t)(c - '0'));
  }
  if(prvParamInRange(kind, value) == 0u){
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "can_dev param: out of range (temp 20000..90000, pos 0..40000, power 0..100)\r\n");
    return pdFALSE;
  }
  sent = sPlcCanDevMgrParamSet(kind, value);
  snprintf(pcWriteBuffer, xWriteBufferLen,
           "can_dev param %s=%ld: acked=%u (online=%u)\r\n",
           (kind == SPLC_CANDEV_PARAM_TEMP) ? "temp" :
           ((kind == SPLC_CANDEV_PARAM_POS) ? "pos" : "power"),
           (long)value, (unsigned)sent, (unsigned)sPlcCanDevMgrOnlineCount());
  return pdFALSE;
}

// can_dev need [mask_hex]: 声明本机需要的能力位(E78 判定前提); 不带参数即查看
static BaseType_t prvCmdNeed(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString){
  const char *pcMask;
  BaseType_t xMaskLen = 0;
  uint32_t mask = 0u;
  uint8_t i;

  pcMask = FreeRTOS_CLIGetParameter(pcCommandString, 2, &xMaskLen);
  if(pcMask == 0){
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "can_dev need=0x%08lX cap=0x%08lX => %s (mask omitted = read only)\r\n",
             (unsigned long)sPlcCanDevMgrRequireMask(), (unsigned long)sPlcCanDevMgrCapMask(),
             (sPlcCanDevMgrRequire(sPlcCanDevMgrRequireMask()) != 0u) ? "OK" : "MISSING(E78)");
    return pdFALSE;
  }
  for(i = 0u; i < (uint8_t)xMaskLen; i ++){
    uint8_t c = (uint8_t)pcMask[i];
    uint8_t v;

    if((c >= '0') && (c <= '9')){
      v = (uint8_t)(c - '0');
    }
    else if((c >= 'a') && (c <= 'f')){
      v = (uint8_t)(c - 'a' + 10u);
    }
    else if((c >= 'A') && (c <= 'F')){
      v = (uint8_t)(c - 'A' + 10u);
    }
    else if((c == 'x') || (c == 'X')){
      continue;
    }
    else{
      snprintf(pcWriteBuffer, xWriteBufferLen, "can_dev need: bad hex\r\n");
      return pdFALSE;
    }
    mask = (uint32_t)((mask << 4) | v);
  }
  sPlcCanDevMgrSetRequireMask(mask);
#if CONFIG_CAN_DEV_ALARM_ENABLE
  snprintf(pcWriteBuffer, xWriteBufferLen, "can_dev need=0x%08lX (E78 gate armed)\r\n",
           (unsigned long)mask);
#else
  snprintf(pcWriteBuffer, xWriteBufferLen, "can_dev need=0x%08lX (E78 alarm masked)\r\n",
           (unsigned long)mask);
#endif
  return pdFALSE;
}

// can_dev page: 打印 HMI 设备页三行文本(页面/控件由 VisualTFT 工程侧建, 见协议 §7.9)
static BaseType_t prvCmdPage(char *pcWriteBuffer, size_t xWriteBufferLen){
  size_t used = 0u;
  uint8_t i;

  for(i = 0u; i < SPLC_CANDEV_MAX; i ++){
    char line[32];
    uint16_t n = sPlcCanDevMgrPageText(i, line, (uint16_t)sizeof(line));

    if(n == 0u){
      continue;
    }
    used = prvAppend(pcWriteBuffer, xWriteBufferLen, used, " line%u: %s\r\n", (unsigned)i, line);
  }
  if(used == 0u){
    used = prvAppend(pcWriteBuffer, xWriteBufferLen, used, "can_dev page: no device\r\n");
  }
  return pdFALSE;
}

static BaseType_t prvCanDevCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString){
  const char *pcSub;
  BaseType_t xSubLen = 0;

  pcSub = FreeRTOS_CLIGetParameter(pcCommandString, 1, &xSubLen);
  if(pcSub == 0){
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "can_dev <list|scan|cap|safe|bind|param|need|page|rate>: device manager (9-step enum/bind/heartbeat/safe)\r\n");
    return pdFALSE;
  }
  if(strncmp(pcSub, "list", (size_t)xSubLen) == 0){
    return prvCmdList(pcWriteBuffer, xWriteBufferLen);
  }
  if(strncmp(pcSub, "scan", (size_t)xSubLen) == 0){
    return prvCmdScan(pcWriteBuffer, xWriteBufferLen);
  }
  if(strncmp(pcSub, "cap", (size_t)xSubLen) == 0){
    return prvCmdCap(pcWriteBuffer, xWriteBufferLen, pcCommandString);
  }
  if(strncmp(pcSub, "safe", (size_t)xSubLen) == 0){
    return prvCmdSafe(pcWriteBuffer, xWriteBufferLen);
  }
  if(strncmp(pcSub, "bind", (size_t)xSubLen) == 0){
    return prvCmdBind(pcWriteBuffer, xWriteBufferLen, pcCommandString);
  }
  if(strncmp(pcSub, "param", (size_t)xSubLen) == 0){
    return prvCmdParam(pcWriteBuffer, xWriteBufferLen, pcCommandString);
  }
  if(strncmp(pcSub, "need", (size_t)xSubLen) == 0){
    return prvCmdNeed(pcWriteBuffer, xWriteBufferLen, pcCommandString);
  }
  if(strncmp(pcSub, "page", (size_t)xSubLen) == 0){
    return prvCmdPage(pcWriteBuffer, xWriteBufferLen);
  }
  if(strncmp(pcSub, "rate", (size_t)xSubLen) == 0){
    return prvCmdRate(pcWriteBuffer, xWriteBufferLen, pcCommandString);
  }
  snprintf(pcWriteBuffer, xWriteBufferLen, "can_dev: unknown subcommand\r\n");
  return pdFALSE;
}

static const CLI_Command_Definition_t s_canDevCmd = {
  "can_dev",
  "\r\ncan_dev <list|scan|cap|safe|bind|param|need|page|rate>:\r\n"
  " list            device table (node/uid/class/cap/enable/power/safe/hb/offline)\r\n"
  " scan            run full enumeration (ReportUID -> 0x000A -> ReadDesc -> power -> enable)\r\n"
  " cap <mask_hex>  capability gate check (1=ok, 0=E78 missing)\r\n"
  " safe            SAFE frame health (alive/CRC/timeout) per device\r\n"
  " bind            show the power-loss bind table (valid/cnt/slots)\r\n"
  " bind save       store the current table to config region (gated; admin/engineering)\r\n"
  " bind clear confirm  wipe the bind table (gated; needs trailing 'confirm')\r\n"
  " param <temp|pos|power> <value>  write 0x2002/0x2001/0x2003 to the matching class\r\n"
  " need [mask_hex] declare the capability mask this machine needs (E78 gate)\r\n"
  " page            device-page text lines the HMI page will mirror\r\n"
  " rate [ms]       measure bus frame rate and load (nominal 130b / worst 150b per frame)\r\n",
  prvCanDevCommand,
  -1
};

void sPlcCanDevMgrRegisterCommands(void){
  (void)prvStartTask();              // 本函数在任务上下文(CLI 初始化)调用, 在此补建管理器任务
  CliRegisterCommand(&s_canDevCmd);
}

#else

void sPlcCanDevMgrPoll(void){
}

uint8_t sPlcCanDevMgrInit(void){
  return 0u;
}

void sPlcCanDevMgrRegisterCommands(void){
}

#endif // CONFIG_BOARD_HAS_CAN
