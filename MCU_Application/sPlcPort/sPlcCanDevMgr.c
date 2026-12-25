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
//      → 类/版本/能力交叉校验 → §4.3 功耗逐台裁决 → SetRate → Enable(0x1000=1);
//   ② 心跳只认 NMT 帧(节点→广播), 300 ms 未更新即判离线并保留绑定与计数(E70 出口);
//      心跳"使能成功后才起跳"是协议硬约束, 本模块在 Enable 前也不判离线(枚举期自带豁免);
//   ③ SAFE 帧按 §8.1 校验: CRC8(SAE J1850, 覆盖 body+alive) + alive 前进 1 或 2(允许丢 1 帧),
//      连续跳变判不可信; 各 Profile 的 body 按 class 解; 超时 60 ms 判"周期数据不可信";
//   ④ 能力/功耗/描述符只给"判定与计数出口", 不写报警码: E70/E71/E73/E78 是否上 HMI 由 MainApp 决定;
//   ⑤ 管理器自带 5 ms 轮询任务(栈 384 字), 不占 mainAppTask 时间片、不改现有任务表。
#include "sPlcCanDevMgr.h"

#if CONFIG_BOARD_HAS_CAN

#include "sPlcCanBus.h"
#include "cli_console.h"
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
#define SPLC_CANDEV_RATE_MS           5u      // 上报周期 200 Hz(§7.3 Profile 周期)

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
static uint8_t  s_desc[SPLC_CANDEV_DESC_MAX];   // 枚举期描述符缓存(逐台复用)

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
      return;
    }
    body_n = (uint8_t)(n - 2u);
    if(prvCrc8(f->data, (uint16_t)(n - 1u)) != f->data[n - 1u]){
      dev->safe_bad ++;
      dev->safe_ok = 0u;                       // CRC 错: 本帧丢弃
      return;
    }
    {
      uint8_t alive = (uint8_t)(f->data[n - 2u] & 0x0Fu);
      uint8_t high = (uint8_t)(f->data[n - 2u] & 0xF0u);

      if(high != 0u){                          // §7.8 T1: 高 4 位必须为 0
        dev->safe_bad ++;
        dev->safe_ok = 0u;
        return;
      }
      if((dev->safe_ok != 0u) || (dev->safe_cnt > 1u)){
        uint8_t step = (uint8_t)((alive + 16u - dev->safe_alive) & 0x0Fu);
        if((step != 1u) && (step != 2u)){
          dev->safe_bad ++;
          dev->safe_ok = 0u;                   // 连续 2 帧跳变 → 数据不可信
          dev->safe_alive = alive;
          return;
        }
      }
      dev->safe_alive = alive;
      dev->safe_ok = 1u;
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
      if((prvNow() - s_dev[i].safe_tick) > SPLC_CANDEV_SAFE_TIMEOUT_MS){
        s_dev[i].safe_ok = 0u;                   // 周期数据超时: 该路数据不可信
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
    vTaskDelay(pdMS_TO_TICKS(1u));
  }
  return n;
}

// 按 UID 升序插入排序(台数 ≤ 3, 简单稳定即可)
static void prvSortCand(sPlcCanDevCand_t *cand, uint8_t n){
  uint8_t i;
  uint8_t j;

  for(i = 1u; i < n; i ++){
    sPlcCanDevCand_t key = cand[i];
    j = i;
    while((j > 0u) && (cand[j - 1u].uid > key.uid)){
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

uint8_t sPlcCanDevMgrScan(uint32_t windowMs){
  sPlcCanDevCand_t cand[SPLC_CANDEV_MAX];
  uint8_t n;
  uint8_t bound = 0u;
  uint8_t i;
  uint8_t cmd[2];

  memset(cand, 0, sizeof(cand));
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
  prvSortCand(cand, n);

  for(i = 0u; i < n; i ++){
    uint8_t node = (uint8_t)(0x01u + i);
    uint8_t payload[5];
    uint8_t resp[16];
    uint16_t respLen = 0u;
    uint8_t rc;
    uint32_t descLen = 0u;
    uint32_t ms = 0u;
    uint8_t try;
    uint8_t got = 0u;
    sPlcCanDev_t *d = &s_dev[bound];

    // ④ 分配节点号: 载荷必须带 UID32, 否则所有未配置设备都会接受同一节点号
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

    // ⑦ 下发参数: SetRate(周期 5 ms)。外设可回 NRC 0x01/0x02 表示用默认周期, 不算失败。
    {
      uint8_t rate[2];
      rate[0] = (uint8_t)(SPLC_CANDEV_RATE_MS & 0xFFu);
      rate[1] = (uint8_t)((SPLC_CANDEV_RATE_MS >> 8) & 0xFFu);
      (void)prvWriteObj(node, 0x0000u, rate, 2u, SPLC_CANDEV_RESP_TIMEOUT_MS);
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

// ---- 管理器任务 ----
static void prvDevMgrTask(void *argument);

static uint8_t prvStartTask(void){
  if(s_taskStarted != 0u){
    return 1u;
  }
  if(xTaskCreate(prvDevMgrTask, "canDevMgr", 384u, 0, (UBaseType_t)(tskIDLE_PRIORITY + 2u), 0) != pdPASS){
    return 0u;
  }
  s_taskStarted = 1u;
  return 1u;
}

static void prvDevMgrTask(void *argument){
  (void)argument;
  vTaskDelay(pdMS_TO_TICKS(200u));      // 让总线对端先上电稳定, 再做首次自动枚举
  (void)sPlcCanDevMgrScan(SPLC_CANDEV_ENUM_WINDOW_MS);
  for(;;){
    sPlcCanDevMgrPoll();
    vTaskDelay(pdMS_TO_TICKS(SPLC_CANDEV_PERIOD_MS));
  }
}

uint8_t sPlcCanDevMgrInit(void){
  memset(s_dev, 0, sizeof(s_dev));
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

  used = prvAppend(pcWriteBuffer, xWriteBufferLen, used,
                   "can_dev: bound=%u online=%u cap=0x%08lX safe=%s\r\n",
                   (unsigned)sPlcCanDevMgrBoundCount(), (unsigned)sPlcCanDevMgrOnlineCount(),
                   (unsigned long)sPlcCanDevMgrCapMask(),
                   (sPlcCanDevMgrSafeAllOk() != 0u) ? "ok" : "STALE");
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
                   "can_dev safe: all_ok=%u timeout=%ums\r\n",
                   (unsigned)sPlcCanDevMgrSafeAllOk(), (unsigned)SPLC_CANDEV_SAFE_TIMEOUT_MS);
  for(i = 0u; i < SPLC_CANDEV_MAX; i ++){
    const sPlcCanDev_t *d = &s_dev[i];
    if(d->state == SPLC_CANDEV_ST_EMPTY){
      continue;
    }
    used = prvAppend(pcWriteBuffer, xWriteBufferLen, used,
                     " node=%02X ok=%u alive=%2u cnt=%lu bad=%lu age=%lums val=%ld/%d key=%02X\r\n",
                     (unsigned)d->node, (unsigned)d->safe_ok, (unsigned)d->safe_alive,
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
  uint8_t n = sPlcCanDevMgrScan(SPLC_CANDEV_ENUM_WINDOW_MS);

  snprintf(pcWriteBuffer, xWriteBufferLen,
           "can_dev scan: bound=%u online=%u safe=%u took=%lums\r\n",
           (unsigned)n, (unsigned)sPlcCanDevMgrOnlineCount(),
           (unsigned)sPlcCanDevMgrSafeAllOk(), (unsigned long)(prvNow() - t0));
  return pdFALSE;
}

static BaseType_t prvCanDevCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString){
  const char *pcSub;
  BaseType_t xSubLen = 0;

  pcSub = FreeRTOS_CLIGetParameter(pcCommandString, 1, &xSubLen);
  if(pcSub == 0){
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "can_dev <list|scan|cap|safe>: device manager (9-step enum/bind/heartbeat/safe)\r\n");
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
  snprintf(pcWriteBuffer, xWriteBufferLen, "can_dev: unknown subcommand\r\n");
  return pdFALSE;
}

static const CLI_Command_Definition_t s_canDevCmd = {
  "can_dev",
  "\r\ncan_dev <list|scan|cap|safe>:\r\n"
  " list            device table (node/uid/class/cap/enable/power/safe/hb/offline)\r\n"
  " scan            run full enumeration (ReportUID -> 0x000A -> ReadDesc -> power -> enable)\r\n"
  " cap <mask_hex>  capability gate check (1=ok, 0=E78 missing)\r\n"
  " safe            SAFE frame health (alive/CRC/timeout) per device\r\n",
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
