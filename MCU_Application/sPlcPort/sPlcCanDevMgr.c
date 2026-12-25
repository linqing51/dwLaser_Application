// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcCanDevMgr.c - CAN 外设设备管理器(P1 后半段: 枚举/绑定/心跳在线监管/能力校验)
//
// 依据与边界见 sPlcCanDevMgr.h 头部注释。实现口径:
//   ① 枚举串行: 广播 ReportUID → 20 ms 窗口收集 7 B 应答 → 按 UID32 升序占用 0x01..0x03
//      → 逐台 Write 0x000A(带 UID, 9 B 应用层, 走 ISO-TP 分段) → 读 Class/Capability 校验;
//   ② 心跳只认 NMT 帧(节点→广播), 300 ms 未更新即判离线并保留绑定与计数(E70 出口);
//   ③ 能力校验只提供"判定", 不写报警码: E78 是否上 HMI 主报警条由 MainApp 决定;
//   ④ 管理器自带 5 ms 轮询任务(栈 384 字), 不占 mainAppTask 时间片、不改现有任务表。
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

// ---- 协议常量(§7.6 / §7.1) ----
#define SPLC_CANDEV_DESC_REPORT_UID  0x01u   // DESC 子码: 上报 UID
#define SPLC_CANDEV_PRI_DESC         4u      // 默认优先级(§5.2 DESC=4)
#define SPLC_CANDEV_OD_NODE_ID       0x000Au // 节点号
#define SPLC_CANDEV_UID_REPORT_LEN   7u      // T2: UID32(4)+Class(2)+ProfileMajor(1)
#define SPLC_CANDEV_NODE_ASSIGN_MS   40u     // 单台分配节点(含分段)超时
#define SPLC_CANDEV_TX_TIMEOUT_MS    20u     // 单帧等发送邮箱上限(与 sPlcCanBus 内部值一致)
#define SPLC_CANDEV_RESP_TIMEOUT_MS  50u     // 单次 SVC 等应答上限(与 sPlcCanBus 内部值一致)

static sPlcCanDev_t s_dev[SPLC_CANDEV_MAX];
static uint32_t s_pollSeq;        // 已处理到的接收序号(心跳监管游标)
static uint8_t  s_taskStarted;
static uint8_t  s_scanning;       // 1=枚举进行中(任务侧跳过超时判定, 避免边扫边判离线)

// ---- 小工具 ----
static uint32_t prvNow(void){
  return (uint32_t)HAL_GetTick();
}

static uint32_t prvRd32(const uint8_t *p){
  return ((uint32_t)p[0]) | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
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
      if(type == SPLC_CAN_TYPE_NMT){
        // §7.8 T4 心跳: DevState | ErrLo | ErrHi | alive
        dev->last_seen = f.tick;
        dev->hb_count ++;
        if(f.dlc >= 4u){
          dev->dev_state = f.data[0];
          dev->err_lo = f.data[1];
          dev->err_hi = f.data[2];
          dev->alive = (uint8_t)(f.data[3] & 0x0Fu);
        }
        if(dev->state == SPLC_CANDEV_ST_OFFLINE){
          dev->state = SPLC_CANDEV_ST_ONLINE;      // 热插: 心跳恢复即回到在线
        }
      }
      else if(type == SPLC_CAN_TYPE_SVC){
        dev->last_seen = f.tick;                   // 应答也是"活着"的证据
      }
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
              cand[n].class_code = (uint16_t)(f.data[5] | ((uint16_t)f.data[6] << 8));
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

// 读一个对象, 收回应用层应答(含 4 B 服务头)。resp 至少 16 B。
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
  return 1u;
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
    uint32_t cap = 0u;
    uint32_t clazz = 0u;
    uint32_t ms = 0u;

    // ④ 分配节点号: 载荷必须带 UID32, 否则所有未配置设备都会接受同一节点号
    payload[0] = node;
    payload[1] = (uint8_t)(cand[i].uid & 0xFFu);
    payload[2] = (uint8_t)((cand[i].uid >> 8) & 0xFFu);
    payload[3] = (uint8_t)((cand[i].uid >> 16) & 0xFFu);
    payload[4] = (uint8_t)((cand[i].uid >> 24) & 0xFFu);
    rc = sPlcCanBusTpRequest(SPLC_CAN_NODE_UNCONFIG, SPLC_CAN_SVC_WRITE, SPLC_CANDEV_OD_NODE_ID, 0u,
                             payload, 5u, resp, (uint16_t)sizeof(resp), &respLen,
                             SPLC_CANDEV_NODE_ASSIGN_MS);
    if(rc != SPLC_CAN_OK){
      continue;                                  // 3 次无应答由上层重扫, 此处只记不绑定
    }

    // ⑤⑥ 读 Class(0x0006, u16=2 B) / Capability(0x0008, u32=4 B) 做校验
    s_dev[bound].node = node;
    s_dev[bound].uid = cand[i].uid;
    s_dev[bound].profile_major = cand[i].profile_major;
    s_dev[bound].class_code = cand[i].class_code;
    {
      uint8_t resp[16];
      uint16_t respLen = 0u;

      // 应答载荷 = CUR|0x80 + 数据(不回声 IDX), 故 Class 应答 3 B、Capability 应答 5 B
      if((prvReadObj(node, SPLC_CAN_OD_CLASS, resp, &respLen, &ms) == 0u) || (respLen != 3u)){
        s_dev[bound].state = SPLC_CANDEV_ST_INCOMPAT;   // E71 出口
        bound ++;
        continue;
      }
      clazz = (uint32_t)(resp[1] | ((uint16_t)resp[2] << 8));

      respLen = 0u;
      if((prvReadObj(node, SPLC_CAN_OD_CAPABILITY, resp, &respLen, &ms) == 0u) || (respLen != 5u)){
        s_dev[bound].state = SPLC_CANDEV_ST_INCOMPAT;
        bound ++;
        continue;
      }
      cap = prvRd32(&resp[1]);
    }
    s_dev[bound].class_code = (uint16_t)clazz;
    s_dev[bound].capability = cap;
    s_dev[bound].state = SPLC_CANDEV_ST_ONLINE;
    s_dev[bound].last_seen = prvNow();
    s_dev[bound].resp_ms = ms;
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

// ---- CLI: can_dev list|scan|cap ----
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

static BaseType_t prvCmdList(char *pcWriteBuffer, size_t xWriteBufferLen){
  size_t used = 0u;
  uint8_t i;

  used = prvAppend(pcWriteBuffer, xWriteBufferLen, used,
                   "can_dev: bound=%u online=%u cap=0x%08lX\r\n",
                   (unsigned)sPlcCanDevMgrBoundCount(), (unsigned)sPlcCanDevMgrOnlineCount(),
                   (unsigned long)sPlcCanDevMgrCapMask());
  used = prvAppend(pcWriteBuffer, xWriteBufferLen, used,
                   " idx node state    uid       class  cap        hb   drop age_ms\r\n");
  for(i = 0u; i < SPLC_CANDEV_MAX; i ++){
    const sPlcCanDev_t *d = &s_dev[i];
    const char *st = "empty";
    if(d->state == SPLC_CANDEV_ST_ONLINE){
      st = "online";
    }
    else if(d->state == SPLC_CANDEV_ST_OFFLINE){
      st = "offline";
    }
    else if(d->state == SPLC_CANDEV_ST_INCOMPAT){
      st = "incompat";
    }
    used = prvAppend(pcWriteBuffer, xWriteBufferLen, used,
                     " %u   %02X  %-8s %08lX  0x%04lX 0x%08lX %4lu %4lu %6lu\r\n",
                     (unsigned)i, (unsigned)d->node, st, (unsigned long)d->uid,
                     (unsigned long)d->class_code, (unsigned long)d->capability,
                     (unsigned long)d->hb_count, (unsigned long)d->drop_count,
                     (unsigned long)((d->state == SPLC_CANDEV_ST_EMPTY) ? 0u :
                                     (prvNow() - d->last_seen)));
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
           "can_dev scan: bound=%u online=%u took=%lums (ReportUID 20ms + assign + read)\r\n",
           (unsigned)n, (unsigned)sPlcCanDevMgrOnlineCount(),
           (unsigned long)(prvNow() - t0));
  return pdFALSE;
}

static BaseType_t prvCanDevCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString){
  const char *pcSub;
  BaseType_t xSubLen = 0;

  pcSub = FreeRTOS_CLIGetParameter(pcCommandString, 1, &xSubLen);
  if(pcSub == 0){
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "can_dev <list|scan|cap>: device manager (enum/bind/heartbeat/capability)\r\n");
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
  snprintf(pcWriteBuffer, xWriteBufferLen, "can_dev: unknown subcommand\r\n");
  return pdFALSE;
}

static const CLI_Command_Definition_t s_canDevCmd = {
  "can_dev",
  "\r\ncan_dev <list|scan|cap>:\r\n"
  " list            device table (node/uid/class/cap/heartbeat/offline count)\r\n"
  " scan            run enumeration (7.6: ReportUID -> assign 0x000A -> read class/cap)\r\n"
  " cap <mask_hex>  capability gate check (1=ok, 0=E78 missing)\r\n",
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

#endif // CONFIG_BOARD_HAS_CAN
