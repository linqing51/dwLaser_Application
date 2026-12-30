// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcCanBus.c - CAN 外设总线主机侧最小服务层(协议 v0.1 阶段 1 对打落点)
//
// 分工与边界见 sPlcCanBus.h 头部注释; 这里只强调三条实现口径:
//   ① 位定时不在这里配: 500 kbps 定稿值在板级 can.c 的 MX_CAN2_Init() 内, 本模块只做
//      过滤器/启动/中断/收发, 避免出现"两份位定时各说各话";
//   ② 过滤器 bank 必须来自板级宏: F4 双 CAN 的 bank 0-13 归 CAN1、14-27 归 CAN2,
//      用错 bank 的表现是"能发不能收"(§4.1.1 阶段 0 实测坑);
//   ③ 无 ACK 时不要留下"陈旧帧": 发送等邮箱超时会主动 AbortTxRequest, 否则 AutoRetransmission
//      会把失败帧一直挂在邮箱里, 等对端上线后突然补发一串过期请求。
#include "sPlcCanBus.h"
#include "sPlcBus.h"

#if CONFIG_BOARD_HAS_CAN

#include "can.h"            // CONFIG_BOARD_CAN_HANDLE 的声明(extern CAN_HandleTypeDef)
#include "FreeRTOS.h"
#include "task.h"
#include "cli_console.h"    // CliAbortCheck: 长命令协作式中断
#include "FreeRTOS_CLI.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

// 接收历史环深度(2 的幂)。原为 16: 3 台外设全使能后 SAFE 帧 200 Hz×3 + 心跳 ≈ 630 帧/s,
// 16 帧只覆盖 ~25 ms, 而枚举窗口是 20 ms —— 重新枚举时 UID 上报帧会被 SAFE 洪水挤出环,
// 表现为"开机首次枚举正常、之后 CLI can_dev scan 永远 bound=0"(2026-12-26 真机实测)。
// 64 帧 ≈ 100 ms 覆盖, 对慢读者留 4× 余量; 代价 48×20 B = 960 B RAM。
#define SPLC_CAN_HIST_DEPTH       64u                 // 接收历史环深度(2 的幂)
#define SPLC_CAN_HIST_MASK        (SPLC_CAN_HIST_DEPTH - 1u)
#define SPLC_CAN_TX_TIMEOUT_MS    20u                 // 单帧等发送邮箱上限
#define SPLC_CAN_RESP_TIMEOUT_MS  50u                 // 单次 SVC 等应答上限
#define SPLC_CAN_TP_APP_MAX       64u                 // ISO-TP 单条应用层报文上限(分段)(§6 ≤4095, 本阶段够用)
#define SPLC_CAN_TP_BS            8u                  // 本机作为接收方回给对端的块大小(帧数)
#define SPLC_CAN_TP_STMIN_MS      0u                  // 本机要求的最小帧间隔(ms)
#define SPLC_CAN_PING_MAX         200u                // ping 次数上限(防止一条命令占住控制台太久)

static CAN_HandleTypeDef *s_canHandle;                 // 板级 CAN 句柄(init 时绑定)
static sPlcCanBusStat_t s_stat;                        // 统计快照
static sPlcCanFrame_t s_hist[SPLC_CAN_HIST_DEPTH];     // 接收历史(中断写, 任务读)
static volatile uint32_t s_rxSeq;                      // 已收扩展帧总数(中断自增)
static uint8_t s_inited;

// ---------------------------------------------------------------------------
// 内部工具
// ---------------------------------------------------------------------------

// 组 29 位扩展 ID(§5.1): PRI(3)|TYPE(5)|DST(8)|SRC(8)|SUB(5)
static uint32_t prvBuildId(uint8_t pri, uint8_t type, uint8_t dst, uint8_t src, uint8_t sub){
  return (((uint32_t)pri & 0x07u) << 26) |
         (((uint32_t)type & 0x1Fu) << 21) |
         (((uint32_t)dst & 0xFFu) << 13) |
         (((uint32_t)src & 0xFFu) << 5) |
         ((uint32_t)sub & 0x1Fu);
}

static const char *prvTypeName(uint8_t type){
  switch(type){
    case SPLC_CAN_TYPE_NMT:   return "NMT";
    case SPLC_CAN_TYPE_SAFE:  return "SAFE";
    case SPLC_CAN_TYPE_PDATA: return "PDATA";
    case SPLC_CAN_TYPE_EVENT: return "EVENT";
    case SPLC_CAN_TYPE_SVC:   return "SVC";
    case SPLC_CAN_TYPE_DESC:  return "DESC";
    case SPLC_CAN_TYPE_FILE:  return "FILE";
    case SPLC_CAN_TYPE_SYNC:  return "SYNC";
    case SPLC_CAN_TYPE_DIAG:  return "DIAG";
    default:                  return "RSV";
  }
}

// DWT 周期计数 -> 微秒(168 MHz 下 32 位约 25.6 s 回绕, 单帧往返远小于此)
static uint32_t prvCyclesToUs(uint32_t cycles){
  uint32_t hclk = SystemCoreClock;

  if(hclk == 0u){
    hclk = 1u;
  }
  return (uint32_t)(((uint64_t)cycles * 1000000ULL) / (uint64_t)hclk);
}

// 历史环写入: 先把帧内容写全, 再推进序号, 读者按"序号可见"判定
static void prvHistPush(uint32_t id, uint8_t dlc, const uint8_t *data){
  uint32_t slot = s_rxSeq & SPLC_CAN_HIST_MASK;
  sPlcCanFrame_t *dst = &s_hist[slot];
  uint8_t i;

  dst->id = id;
  dst->dlc = dlc;
  for(i = 0u; i < 8u; i ++){
    dst->data[i] = (i < dlc) ? data[i] : 0u;
  }
  dst->tick = HAL_GetTick();
  s_rxSeq ++;
}

// ---------------------------------------------------------------------------
// 初始化 / 中断
// ---------------------------------------------------------------------------

uint8_t sPlcCanBusInit(void){
  CAN_FilterTypeDef filter;
  uint8_t rc;

  if(s_inited != 0u){
    return 1u;
  }

  sPlcBusInit();//先置注册表就绪, 防止后续 epromInit 的首次 sPlcBusInit 把已注册的 can2 清掉
  s_canHandle = &CONFIG_BOARD_CAN_HANDLE;
  memset(&s_stat, 0, sizeof(s_stat));
  memset(s_hist, 0, sizeof(s_hist));
  s_rxSeq = 0u;
  s_stat.filter_bank = (uint8_t)CONFIG_BOARD_CAN_FILTER_BANK;

  // 过滤器: 32 位掩码模式, ID/掩码全 0 = 全部接收, 挂 FIFO0(对打/抓包阶段够用)
  memset(&filter, 0, sizeof(filter));
  filter.FilterBank = CONFIG_BOARD_CAN_FILTER_BANK;
  filter.FilterMode = CAN_FILTERMODE_IDMASK;
  filter.FilterScale = CAN_FILTERSCALE_32BIT;
  filter.FilterIdHigh = 0u;
  filter.FilterIdLow = 0u;
  filter.FilterMaskIdHigh = 0u;
  filter.FilterMaskIdLow = 0u;
  filter.FilterFIFOAssignment = CAN_FILTER_FIFO0;
  filter.FilterActivation = CAN_FILTER_ENABLE;
  filter.SlaveStartFilterBank = CONFIG_BOARD_CAN_FILTER_BANK;

  rc = HAL_CAN_ConfigFilter(s_canHandle, &filter);
  if(rc != HAL_OK){
    s_stat.init_err = 1u;
    return 0u;
  }

  rc = HAL_CAN_Start(s_canHandle);
  if(rc != HAL_OK){
    s_stat.init_err = 2u;
    return 0u;
  }
  s_stat.started = 1u;

  rc = HAL_CAN_ActivateNotification(s_canHandle, CAN_IT_RX_FIFO0_MSG_PENDING);
  if(rc != HAL_OK){
    s_stat.init_err = 3u;
    return 0u;
  }

  HAL_NVIC_SetPriority(CONFIG_BOARD_CAN_IRQn, CONFIG_BOARD_CAN_IRQ_PRIO, 0);
  HAL_NVIC_EnableIRQ(CONFIG_BOARD_CAN_IRQn);

  // DWT 周期计数: 仅用于 CLIENT 侧统计往返延迟, 不影响控制逻辑
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

  s_stat.inited = 1u;
  s_inited = 1u;
  // 注册到公共总线拓扑表: G5 等含 sPlcBus 的工程在 bus_list/bus_tree 可见 can2
  {
    sPlcBus_t *bus = sPlcBusRegister("can2", SPLC_BUS_TYPE_CAN, NULL, NULL);
    if(bus != NULL){
      bus->backend = SPLC_BUS_BACKEND_HW;
    }
  }
  return 1u;
}

// FIFO0 收帧回调: 由 HAL_CAN_IRQHandler(见 stm32f4xx_it.c 的 CAN2_RX0_IRQHandler) 调用
void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *pCanHandle){
  CAN_RxHeaderTypeDef rxHdr;
  uint8_t data[8];

  if(pCanHandle != s_canHandle){
    return;
  }
  s_stat.rx_irq ++;
  while(HAL_CAN_GetRxFifoFillLevel(s_canHandle, CAN_RX_FIFO0) > 0u){
    if(HAL_CAN_GetRxMessage(s_canHandle, CAN_RX_FIFO0, &rxHdr, data) != HAL_OK){
      break;
    }
    if(rxHdr.IDE != CAN_ID_EXT){
      s_stat.rx_std ++;    // 本协议不用标准帧, 只计数不保存
      continue;
    }
    if(s_stat.rx_ext >= SPLC_CAN_HIST_DEPTH){
      s_stat.rx_covered ++;   // 本次写入会覆盖环里最旧的一帧, 计入已覆盖
    }
    prvHistPush(rxHdr.ExtId, (uint8_t)rxHdr.DLC, data);
    s_stat.rx_ext ++;
  }
}

// ---------------------------------------------------------------------------
// 发送 / 问答
// ---------------------------------------------------------------------------

uint8_t sPlcCanBusSend(uint8_t pri, uint8_t type, uint8_t dst, uint8_t src,
                       uint8_t sub, const uint8_t *data, uint8_t len, uint32_t timeoutMs){
  CAN_TxHeaderTypeDef txHdr;
  uint32_t mailbox = 0u;
  uint32_t t0;

  if((s_inited == 0u) || (len > 8u) || (pri > 7u) || (type > 0x1Fu) || (sub > 0x1Fu) ||
     ((data == 0) && (len != 0u))){
    return SPLC_CAN_ERR_PARAM;
  }

  memset(&txHdr, 0, sizeof(txHdr));
  txHdr.StdId = 0u;
  txHdr.ExtId = prvBuildId(pri, type, dst, src, sub);
  txHdr.IDE = CAN_ID_EXT;
  txHdr.RTR = CAN_RTR_DATA;
  txHdr.DLC = len;
  txHdr.TransmitGlobalTime = DISABLE;

  t0 = HAL_GetTick();
  for(;;){
    if(HAL_CAN_AddTxMessage(s_canHandle, &txHdr, (uint8_t *)data, &mailbox) == HAL_OK){
      s_stat.tx_ok ++;
      return SPLC_CAN_OK;
    }
    if((HAL_GetTick() - t0) >= timeoutMs){
      // 无空闲邮箱(常见于总线无 ACK 时帧被一直重传): 撤掉挂起的发送请求, 不留陈旧帧
      (void)HAL_CAN_AbortTxRequest(s_canHandle,
                                   CAN_TX_MAILBOX0 | CAN_TX_MAILBOX1 | CAN_TX_MAILBOX2);
      s_stat.tx_fail ++;
      return SPLC_CAN_ERR_TX;
    }
    vTaskDelay(pdMS_TO_TICKS(1u));
  }
}

uint8_t sPlcCanBusSvcRequest(uint8_t dst, uint8_t cur, uint16_t index, uint8_t sub,
                             const uint8_t *data, uint8_t len,
                             uint8_t *resp, uint8_t respMax, uint8_t *respLen,
                             uint32_t timeoutMs){
  uint8_t frame[8];
  uint8_t n;
  uint32_t seq0;
  uint32_t t0;
  sPlcCanFrame_t f;

  if(respLen != 0){
    *respLen = 0u;
  }
  if((s_inited == 0u) || (resp == 0) || (respMax == 0u) || (len > 3u)){
    return SPLC_CAN_ERR_PARAM;
  }

  // ISO-TP 单帧: PCI=0x0L + 应用层载荷(CUR|IDX_HI|IDX_LO|SUBIDX|DATA)
  n = (uint8_t)(4u + len);
  frame[0] = n;                       // PCI: 单帧, 长度 n
  frame[1] = cur;
  frame[2] = (uint8_t)((index >> 8) & 0xFFu);   // §7.4: 索引大端(IDX_HI 先)
  frame[3] = (uint8_t)(index & 0xFFu);
  frame[4] = sub;
  if(len != 0u){
    memcpy(&frame[5], data, len);
  }

  seq0 = s_rxSeq;
  if(sPlcCanBusSend(SPLC_CAN_PRI_SVC, SPLC_CAN_TYPE_SVC, dst, SPLC_CAN_NODE_HOST, 0u,
                    frame, (uint8_t)(n + 1u), SPLC_CAN_TX_TIMEOUT_MS) != SPLC_CAN_OK){
    return SPLC_CAN_ERR_TX;
  }

  if(timeoutMs == 0u){
    timeoutMs = SPLC_CAN_RESP_TIMEOUT_MS;
  }
  t0 = HAL_GetTick();
  for(;;){
    while(seq0 < s_rxSeq){
      if(sPlcCanBusFrameGet(seq0, &f) != 0u){
        uint32_t idType = (f.id >> 21) & 0x1Fu;
        uint32_t idDst = (f.id >> 13) & 0xFFu;
        uint32_t idSrc = (f.id >> 5) & 0xFFu;
        if((idType == SPLC_CAN_TYPE_SVC) && (idSrc == dst) &&
           ((idDst == SPLC_CAN_NODE_HOST) || (idDst == SPLC_CAN_NODE_BROADCAST))){
          if((f.dlc >= 2u) && ((f.data[0] >> 4) == 0u)){
            uint8_t m = (uint8_t)(f.data[0] & 0x0Fu);
            uint8_t i;
            if((m >= 1u) && ((uint32_t)m + 1u <= (uint32_t)f.dlc)){
              if(f.data[1] != (uint8_t)(cur | 0x80u)){
                seq0 ++;
                continue;              // 不是本次请求的应答(可能是别的会话), 跳过
              }
              if(respMax < m){
                return SPLC_CAN_ERR_LENGTH;
              }
              for(i = 0u; i < m; i ++){
                resp[i] = f.data[1u + i];
              }
              if(respLen != 0){
                *respLen = m;
              }
              if((m == 2u) && ((resp[0] & 0x80u) != 0u) && (resp[1] != 0u)){
                return SPLC_CAN_ERR_NEGATIVE;   // 否定应答: 第 2 字节为 NRC
              }
              return SPLC_CAN_OK;
            }
          }
        }
        seq0 ++;
      }
      else{
        seq0 = s_rxSeq - SPLC_CAN_HIST_DEPTH;   // 序号已过期, 跳到环内最老可用位置
        if((int32_t)(s_rxSeq - seq0) <= 0){
          seq0 = s_rxSeq;
        }
      }
    }
    if((HAL_GetTick() - t0) >= timeoutMs){
      return SPLC_CAN_ERR_TIMEOUT;
    }
    vTaskDelay(pdMS_TO_TICKS(1u));
  }
}

// ---------------------------------------------------------------------------
// ISO-TP 分段收发(§6 子集: SF/FF/CF/FC, BS/STmin 由对端 FC 决定, 单条 ≤64 B 应用层)
// 上层一次只有一个未完成会话(主机串行问答), 故接收拼装用一个静态上下文即可。
// ---------------------------------------------------------------------------
typedef struct
{
  uint8_t  active;                       // 1=正在拼装一条 FF/CF 报文
  uint8_t  src;                          // 拼装来源节点
  uint8_t  sn;                           // 下一个期望的 CF 序号(0..15)
  uint16_t total;                        // FF 声明的总长度
  uint16_t got;                          // 已拼装字节数
  uint8_t  buf[SPLC_CAN_TP_APP_MAX];
} sPlcCanTpRx_t;

static sPlcCanTpRx_t s_tpRx;

static uint8_t prvTpSendTo(uint8_t dst, const uint8_t *data, uint8_t len){
  return sPlcCanBusSend(SPLC_CAN_PRI_SVC, SPLC_CAN_TYPE_SVC, dst, SPLC_CAN_NODE_HOST, 0u,
                        data, len, SPLC_CAN_TX_TIMEOUT_MS);
}

// 把一条完整应用层应答(含 CUR|0x80)从拼装缓冲拷出并判定肯定/否定
static uint8_t prvTpDeliver(uint8_t cur, const uint8_t *msg, uint16_t len,
                            uint8_t *resp, uint16_t respMax, uint16_t *respLen){
  uint16_t i;

  if((len < 1u) || (msg[0] != (uint8_t)(cur | 0x80u))){
    return SPLC_CAN_ERR_MISMATCH;
  }
  if(respMax < len){
    return SPLC_CAN_ERR_LENGTH;
  }
  for(i = 0u; i < len; i ++){
    resp[i] = msg[i];
  }
  if(respLen != 0){
    *respLen = len;
  }
  if((len == 2u) && ((msg[0] & 0x80u) != 0u) && (msg[1] != 0u)){
    return SPLC_CAN_ERR_NEGATIVE;
  }
  return SPLC_CAN_OK;
}

uint8_t sPlcCanBusTpRequest(uint8_t dst, uint8_t cur, uint16_t index, uint8_t sub,
                            const uint8_t *data, uint16_t len,
                            uint8_t *resp, uint16_t respMax, uint16_t *respLen,
                            uint32_t timeoutMs){
  uint8_t  app[SPLC_CAN_TP_APP_MAX];
  uint8_t  frame[8];
  uint16_t n;
  uint16_t off;
  uint16_t i;
  uint8_t  sn;
  uint8_t  txDone;
  uint8_t  fcSeen;
  uint8_t  bsSize;
  uint8_t  bsLeft;
  uint8_t  stmin;
  uint32_t seq0;
  uint32_t t0;
  sPlcCanFrame_t f;

  if((data == 0) && (len != 0u)){
    return SPLC_CAN_ERR_PARAM;
  }
  n = (uint16_t)(4u + len);
  if(n > SPLC_CAN_TP_APP_MAX){
    return SPLC_CAN_ERR_LENGTH;
  }
  app[0] = cur;                        // §7.4 请求头 CUR 不带 0x80(只有应答带)
  app[1] = (uint8_t)((index >> 8) & 0xFFu);
  app[2] = (uint8_t)(index & 0xFFu);
  app[3] = sub;
  if(len != 0u){
    memcpy(&app[4], data, len);
  }

  seq0 = s_rxSeq;
  s_tpRx.active = 0u;
  bsSize = SPLC_CAN_TP_BS;
  bsLeft = SPLC_CAN_TP_BS;
  stmin = SPLC_CAN_TP_STMIN_MS;
  sn = 1u;

  if(n <= 7u){
    frame[0] = (uint8_t)n;
    memcpy(&frame[1], app, n);
    if(prvTpSendTo(dst, frame, (uint8_t)(n + 1u)) != SPLC_CAN_OK){
      return SPLC_CAN_ERR_TX;
    }
    off = n;
    txDone = 1u;
    fcSeen = 1u;
  }
  else{
    frame[0] = (uint8_t)(0x10u | ((n >> 8) & 0x0Fu));
    frame[1] = (uint8_t)(n & 0xFFu);
    memcpy(&frame[2], app, 6u);
    if(prvTpSendTo(dst, frame, 8u) != SPLC_CAN_OK){
      return SPLC_CAN_ERR_TX;
    }
    off = 6u;
    txDone = 0u;
    fcSeen = 0u;              // 等对端流控帧
  }

  if(timeoutMs == 0u){
    timeoutMs = SPLC_CAN_RESP_TIMEOUT_MS;
  }
  t0 = HAL_GetTick();
  for(;;){
    while(seq0 < s_rxSeq){
      if(sPlcCanBusFrameGet(seq0, &f) == 0u){
        seq0 = s_rxSeq - SPLC_CAN_HIST_DEPTH;   // 序号已过期, 跳到环内最老可用位置
        if((int32_t)(s_rxSeq - seq0) <= 0){
          seq0 = s_rxSeq;
        }
        continue;
      }
      seq0 ++;

      {
        uint32_t idType = (f.id >> 21) & 0x1Fu;
        uint32_t idSrc = (f.id >> 5) & 0xFFu;
        uint32_t idDst = (f.id >> 13) & 0xFFu;
        uint8_t  pci;

        if((idType != SPLC_CAN_TYPE_SVC) || (idSrc != dst) || (f.dlc < 1u)){
          continue;
        }
        if((idDst != SPLC_CAN_NODE_HOST) && (idDst != SPLC_CAN_NODE_BROADCAST)){
          continue;
        }
        pci = (uint8_t)(f.data[0] >> 4);

        if(pci == 3u){                     // 流控帧 FC
          if((f.dlc >= 3u) && (txDone == 0u)){
            uint8_t flow = (uint8_t)(f.data[0] & 0x0Fu);
            if(flow == 0u){                // CTS
              bsSize = f.data[1];
              bsLeft = (bsSize == 0u) ? 0u : bsSize;
              stmin  = (uint8_t)(f.data[2] & 0x7Fu);
              fcSeen = 1u;
            }
            else if(flow == 1u){           // WAIT: 延长等待
              t0 = HAL_GetTick();
            }
            else{                          // OVFLW
              return SPLC_CAN_ERR_OVERRUN;
            }
          }
          continue;
        }

        if(txDone == 0u){
          continue;                        // 发送未完成, 期间不理会其它帧
        }

        if(pci == 0u){                     // SF
          uint8_t m = (uint8_t)(f.data[0] & 0x0Fu);
          if((m >= 1u) && ((uint32_t)m + 1u <= (uint32_t)f.dlc) &&
             (f.data[1] == (uint8_t)(cur | 0x80u))){
            return prvTpDeliver(cur, &f.data[1], m, resp, respMax, respLen);
          }
          continue;
        }

        if(pci == 1u){                     // FF: 开始拼装
          uint16_t total;
          if(f.dlc < 8u){
            continue;
          }
          total = (uint16_t)(((uint16_t)(f.data[0] & 0x0Fu) << 8) | f.data[1]);
          if((total < 8u) || (total > SPLC_CAN_TP_APP_MAX)){
            continue;
          }
          s_tpRx.active = 1u;
          s_tpRx.src = (uint8_t)idSrc;
          s_tpRx.total = total;
          s_tpRx.got = 6u;
          s_tpRx.sn = 1u;
          memcpy(s_tpRx.buf, &f.data[2], 6u);
          // 回流控 CTS: BS/STmin 用本机固定值
          frame[0] = 0x30u;
          frame[1] = SPLC_CAN_TP_BS;
          frame[2] = SPLC_CAN_TP_STMIN_MS;
          (void)prvTpSendTo(dst, frame, 3u);
          continue;
        }

        if((pci == 2u) && (s_tpRx.active != 0u) && (s_tpRx.src == (uint8_t)idSrc)){
          if((uint8_t)(f.data[0] & 0x0Fu) == s_tpRx.sn){   // CF 序号连续
            uint16_t room = (uint16_t)(s_tpRx.total - s_tpRx.got);
            uint16_t cnt = (room < 7u) ? room : 7u;
            if((uint32_t)(cnt + 1u) > (uint32_t)f.dlc){
              s_tpRx.active = 0u;
              continue;
            }
            memcpy(&s_tpRx.buf[s_tpRx.got], &f.data[1], cnt);
            s_tpRx.got = (uint16_t)(s_tpRx.got + cnt);
            s_tpRx.sn = (uint8_t)((s_tpRx.sn + 1u) & 0x0Fu);
            if(s_tpRx.got >= s_tpRx.total){
              uint16_t total = s_tpRx.total;
              s_tpRx.active = 0u;
              return prvTpDeliver(cur, s_tpRx.buf, total, resp, respMax, respLen);
            }
          }
          else{
            s_tpRx.active = 0u;            // 序号错: 丢弃本次拼装
          }
          continue;
        }
      }
    }

    // ---- 帧已排空: 推进发送 ----
    if((txDone == 0u) && (fcSeen != 0u)){
      uint16_t cnt = (uint16_t)(n - off);
      if(cnt > 7u){
        cnt = 7u;
      }
      frame[0] = (uint8_t)(0x20u | (sn & 0x0Fu));
      for(i = 0u; i < cnt; i ++){
        frame[1u + i] = app[off + i];
      }
      if(prvTpSendTo(dst, frame, (uint8_t)(cnt + 1u)) != SPLC_CAN_OK){
        return SPLC_CAN_ERR_TX;
      }
      off = (uint16_t)(off + cnt);
      sn = (uint8_t)((sn + 1u) & 0x0Fu);
      if(off >= n){
        txDone = 1u;
      }
      else if(bsSize != 0u){
        if(bsLeft != 0u){
          bsLeft --;
        }
        if(bsLeft == 0u){
          fcSeen = 0u;                     // 已用完本块, 等下一帧 FC
          t0 = HAL_GetTick();
        }
      }
      if(stmin != 0u){
        vTaskDelay(pdMS_TO_TICKS(stmin));
      }
      continue;
    }

    if((HAL_GetTick() - t0) >= timeoutMs){
      return SPLC_CAN_ERR_TIMEOUT;
    }
    vTaskDelay(pdMS_TO_TICKS(1u));
  }
}

const sPlcCanBusStat_t *sPlcCanBusStatGet(void){
  uint8_t prev_busoff = s_stat.bus_off;

  if(s_canHandle != 0){
    s_stat.last_esr = s_canHandle->Instance->ESR;
    s_stat.tec = (uint16_t)((s_stat.last_esr >> 16) & 0xFFu);
    s_stat.rec = (uint16_t)((s_stat.last_esr >> 24) & 0xFFu);
    s_stat.bus_off = ((s_stat.last_esr & CAN_ESR_BOFF) != 0u) ? 1u : 0u;
    s_stat.err_warning = ((s_stat.last_esr & CAN_ESR_EWGF) != 0u) ? 1u : 0u;
    if((prev_busoff == 0u) && (s_stat.bus_off != 0u)){
      s_stat.busoff_seen = 1u;
    }
  }
  return &s_stat;
}

uint32_t sPlcCanBusRxSeq(void){
  return s_rxSeq;
}

uint8_t sPlcCanBusFrameGet(uint32_t seq, sPlcCanFrame_t *out){
  uint32_t total = s_rxSeq;

  if(out == 0){
    return 0u;
  }
  if(seq >= total){
    return 0u;
  }
  if((total - seq) > SPLC_CAN_HIST_DEPTH){
    return 0u;                 // 已被新帧覆盖
  }
  *out = s_hist[seq & SPLC_CAN_HIST_MASK];
  return 1u;
}

// ---------------------------------------------------------------------------
// CLI: can_bus <stat|mon|ping|read|send>
// ---------------------------------------------------------------------------

static size_t prvAppend(char *pcBuf, size_t xCap, size_t used, const char *pcFmt, ...){
  va_list ap;
  int n;

  if((pcBuf == 0) || (used + 1u >= xCap)){
    return used;
  }
  va_start(ap, pcFmt);
  n = vsnprintf(pcBuf + used, xCap - used, pcFmt, ap);
  va_end(ap);
  if(n <= 0){
    return used;
  }
  used += (size_t)n;
  if(used >= xCap){
    used = xCap - 1u;
  }
  return used;
}

static uint8_t prvParseU32(const char *pcTxt, BaseType_t xLen, uint8_t base, uint32_t *out){
  uint32_t v = 0u;
  BaseType_t i;

  if((pcTxt == 0) || (out == 0) || (xLen <= 0)){
    return 0u;
  }
  for(i = 0; i < xLen; i ++){
    char ch = pcTxt[i];
    uint8_t d;
    if((ch >= '0') && (ch <= '9')){
      d = (uint8_t)(ch - '0');
    }
    else if((base == 16u) && (ch >= 'a') && (ch <= 'f')){
      d = (uint8_t)(ch - 'a' + 10);
    }
    else if((base == 16u) && (ch >= 'A') && (ch <= 'F')){
      d = (uint8_t)(ch - 'A' + 10);
    }
    else{
      return 0u;
    }
    v = (v * base) + d;
  }
  *out = v;
  return 1u;
}

static uint8_t prvParseHexBytes(const char *pcTxt, BaseType_t xLen, uint8_t *out, uint8_t *outLen){
  BaseType_t i;
  uint8_t n = 0u;

  if((pcTxt == 0) || (out == 0) || (outLen == 0) || (xLen <= 0) || ((xLen % 2) != 0)){
    return 0u;
  }
  if(xLen > 16){
    return 0u;
  }
  for(i = 0; i < xLen; i += 2){
    uint32_t hi;
    uint32_t lo;
    if((prvParseU32(&pcTxt[i], 1, 16u, &hi) == 0u) || (prvParseU32(&pcTxt[i + 1], 1, 16u, &lo) == 0u)){
      return 0u;
    }
    out[n ++] = (uint8_t)((hi << 4) | lo);
  }
  *outLen = n;
  return 1u;
}

static BaseType_t prvCmdStat(char *pcWriteBuffer, size_t xWriteBufferLen){
  const sPlcCanBusStat_t *st = sPlcCanBusStatGet();
  size_t used = 0u;

  used = prvAppend(pcWriteBuffer, xWriteBufferLen, used,
                   "can_bus stat: init=%u start=%u err=%u bank=%u\r\n",
                   (unsigned)st->inited, (unsigned)st->started,
                   (unsigned)st->init_err, (unsigned)st->filter_bank);
  used = prvAppend(pcWriteBuffer, xWriteBufferLen, used,
                   "  tx_ok=%lu tx_fail=%lu rx_ext=%lu rx_std=%lu irq=%lu evict=%lu\r\n",
                   (unsigned long)st->tx_ok, (unsigned long)st->tx_fail,
                   (unsigned long)st->rx_ext, (unsigned long)st->rx_std,
                   (unsigned long)st->rx_irq, (unsigned long)st->rx_covered);
  used = prvAppend(pcWriteBuffer, xWriteBufferLen, used,
                   "  tec=%u rec=%u busoff=%u ewg=%u seen=%u esr=0x%08lX\r\n",
                   (unsigned)st->tec, (unsigned)st->rec, (unsigned)st->bus_off,
                   (unsigned)st->err_warning, (unsigned)st->busoff_seen,
                   (unsigned long)st->last_esr);
  return pdFALSE;
}

static BaseType_t prvCmdMon(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString){
  const char *pcArg;
  BaseType_t xArgLen = 0;
  uint32_t want = 8u;
  uint32_t seq;
  uint32_t total = sPlcCanBusRxSeq();
  size_t used = 0u;

  pcArg = FreeRTOS_CLIGetParameter(pcCommandString, 2, &xArgLen);
  if(pcArg != 0){
    if((prvParseU32(pcArg, xArgLen, 10u, &want) == 0u) || (want == 0u)){
      snprintf(pcWriteBuffer, xWriteBufferLen, "can_bus mon [n]: n must be 1..%u\r\n",
               (unsigned)SPLC_CAN_HIST_DEPTH);
      return pdFALSE;
    }
  }
  if(want > SPLC_CAN_HIST_DEPTH){
    want = SPLC_CAN_HIST_DEPTH;
  }
  used = prvAppend(pcWriteBuffer, xWriteBufferLen, used, "can_bus mon: rx_total=%lu last %lu\r\n",
                   (unsigned long)total, (unsigned long)want);
  seq = (total > want) ? (total - want) : 0u;
  while(seq < total){
    sPlcCanFrame_t f;
    if(sPlcCanBusFrameGet(seq, &f) != 0u){
      used = prvAppend(pcWriteBuffer, xWriteBufferLen, used,
                       "  #%lu t=%lums id=0x%08lX %s P%u 0x%02lX->0x%02lX.%lu [%02X %02X %02X %02X %02X %02X %02X %02X]\r\n",
                       (unsigned long)seq, (unsigned long)f.tick, (unsigned long)f.id,
                       prvTypeName((uint8_t)((f.id >> 21) & 0x1Fu)),
                       (unsigned)((f.id >> 26) & 0x07u),
                       (unsigned long)((f.id >> 5) & 0xFFu),
                       (unsigned long)((f.id >> 13) & 0xFFu),
                       (unsigned long)(f.id & 0x1Fu),
                       f.data[0], f.data[1], f.data[2], f.data[3],
                       f.data[4], f.data[5], f.data[6], f.data[7]);
    }
    seq ++;
  }
  return pdFALSE;
}

static BaseType_t prvCmdPing(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString){
  const char *pcDst;
  const char *pcCnt;
  BaseType_t xDstLen = 0;
  BaseType_t xCntLen = 0;
  uint32_t dst = 0u;
  uint32_t count = 10u;
  uint32_t i;
  uint32_t ok = 0u;
  uint32_t neg = 0u;
  uint32_t tmo = 0u;
  uint32_t mis = 0u;
  uint32_t classCode = 0u;
  uint32_t lastUs = 0u;
  uint32_t minUs = 0xFFFFFFFFu;
  uint32_t maxUs = 0u;
  uint64_t sumUs = 0u;
  size_t used = 0u;

  pcDst = FreeRTOS_CLIGetParameter(pcCommandString, 2, &xDstLen);
  if((pcDst == 0) || (prvParseU32(pcDst, xDstLen, 10u, &dst) == 0u) || (dst > 0xFFu)){
    snprintf(pcWriteBuffer, xWriteBufferLen, "can_bus ping <dst 0..255> [count 1..%u]\r\n",
             (unsigned)SPLC_CAN_PING_MAX);
    return pdFALSE;
  }
  pcCnt = FreeRTOS_CLIGetParameter(pcCommandString, 3, &xCntLen);
  if(pcCnt != 0){
    if(prvParseU32(pcCnt, xCntLen, 10u, &count) == 0u){
      snprintf(pcWriteBuffer, xWriteBufferLen, "can_bus ping: bad count\r\n");
      return pdFALSE;
    }
  }
  if((count == 0u) || (count > SPLC_CAN_PING_MAX)){
    snprintf(pcWriteBuffer, xWriteBufferLen, "can_bus ping: count must be 1..%u\r\n",
             (unsigned)SPLC_CAN_PING_MAX);
    return pdFALSE;
  }
  if(s_inited == 0u){
    snprintf(pcWriteBuffer, xWriteBufferLen, "can_bus ping: bus not initialized\r\n");
    return pdFALSE;
  }

  for(i = 0u; i < count; i ++){
    uint8_t resp[8];
    uint8_t respLen = 0u;
    uint8_t rc;
    uint32_t cyc0;

    if(CliAbortCheck() != 0u){
      used = prvAppend(pcWriteBuffer, xWriteBufferLen, used, "  aborted at %lu\r\n",
                       (unsigned long)i);
      break;
    }
    cyc0 = DWT->CYCCNT;
    // SVC Read 0x0006 ClassCode(u16): 单帧 4 B 请求 -> 3 B 应答, 是最短的端到端往返
    rc = sPlcCanBusSvcRequest((uint8_t)dst, SPLC_CAN_SVC_READ, SPLC_CAN_OD_CLASS, 0u,
                              0, 0u, resp, 8u, &respLen, SPLC_CAN_RESP_TIMEOUT_MS);
    lastUs = prvCyclesToUs(DWT->CYCCNT - cyc0);
    if(rc == SPLC_CAN_OK){
      if((respLen == 3u) && (resp[0] == (SPLC_CAN_SVC_READ | 0x80u))){
        ok ++;
        classCode = (uint32_t)resp[1] | ((uint32_t)resp[2] << 8);
        sumUs += lastUs;
        if(lastUs < minUs){ minUs = lastUs; }
        if(lastUs > maxUs){ maxUs = lastUs; }
      }
      else{
        mis ++;
      }
    }
    else if(rc == SPLC_CAN_ERR_NEGATIVE){
      neg ++;
    }
    else if(rc == SPLC_CAN_ERR_TIMEOUT){
      tmo ++;
    }
    else{
      mis ++;
    }
  }

  used = prvAppend(pcWriteBuffer, xWriteBufferLen, used,
                   "can_bus ping dst=%lu count=%lu ok=%lu neg=%lu tmo=%lu mis=%lu\r\n",
                   (unsigned long)dst, (unsigned long)count, (unsigned long)ok,
                   (unsigned long)neg, (unsigned long)tmo, (unsigned long)mis);
  used = prvAppend(pcWriteBuffer, xWriteBufferLen, used,
                   "  class=0x%04lX (Read 0x0006) last=%luus min=%luus avg=%luus max=%luus\r\n",
                   (unsigned long)classCode, (unsigned long)lastUs,
                   (unsigned long)((ok != 0u) ? minUs : 0u),
                   (unsigned long)((ok != 0u) ? (uint32_t)(sumUs / ok) : 0u),
                   (unsigned long)maxUs);
  return pdFALSE;
}

static BaseType_t prvCmdRead(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString){
  const char *pcDst;
  const char *pcIdx;
  const char *pcSub;
  BaseType_t xDstLen = 0;
  BaseType_t xIdxLen = 0;
  BaseType_t xSubLen = 0;
  uint32_t dst = 0u;
  uint32_t idx = 0u;
  uint32_t sub = 0u;
  uint8_t resp[8];
  uint8_t respLen = 0u;
  uint8_t rc;
  size_t used = 0u;
  uint8_t i;

  pcDst = FreeRTOS_CLIGetParameter(pcCommandString, 2, &xDstLen);
  pcIdx = FreeRTOS_CLIGetParameter(pcCommandString, 3, &xIdxLen);
  if((pcDst == 0) || (pcIdx == 0) ||
     (prvParseU32(pcDst, xDstLen, 10u, &dst) == 0u) || (dst > 0xFFu) ||
     (prvParseU32(pcIdx, xIdxLen, 16u, &idx) == 0u) || (idx > 0xFFFFu)){
    snprintf(pcWriteBuffer, xWriteBufferLen, "can_bus read <dst> <index_hex> [sub]\r\n");
    return pdFALSE;
  }
  pcSub = FreeRTOS_CLIGetParameter(pcCommandString, 4, &xSubLen);
  if(pcSub != 0){
    if((prvParseU32(pcSub, xSubLen, 10u, &sub) == 0u) || (sub > 0xFFu)){
      snprintf(pcWriteBuffer, xWriteBufferLen, "can_bus read: bad sub\r\n");
      return pdFALSE;
    }
  }

  rc = sPlcCanBusSvcRequest((uint8_t)dst, SPLC_CAN_SVC_READ, (uint16_t)idx, (uint8_t)sub,
                            0, 0u, resp, 8u, &respLen, SPLC_CAN_RESP_TIMEOUT_MS);
  used = prvAppend(pcWriteBuffer, xWriteBufferLen, used,
                   "can_bus read dst=%lu idx=0x%04lX sub=%lu rc=%u len=%u\r\n",
                   (unsigned long)dst, (unsigned long)idx, (unsigned long)sub,
                   (unsigned)rc, (unsigned)respLen);
  if(respLen != 0u){
    used = prvAppend(pcWriteBuffer, xWriteBufferLen, used, "  data:");
    for(i = 0u; i < respLen; i ++){
      used = prvAppend(pcWriteBuffer, xWriteBufferLen, used, " %02X", resp[i]);
    }
    used = prvAppend(pcWriteBuffer, xWriteBufferLen, used, "\r\n");
  }
  return pdFALSE;
}

static BaseType_t prvCmdSend(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString){
  const char *pcParam[6];
  BaseType_t xParamLen[6];
  uint32_t v[5];
  uint32_t i;
  uint8_t data[8];
  uint8_t dataLen = 0u;
  uint8_t rc;

  for(i = 0u; i < 6u; i ++){
    pcParam[i] = FreeRTOS_CLIGetParameter(pcCommandString, (UBaseType_t)(i + 2u), &xParamLen[i]);
    if(pcParam[i] == 0){
      snprintf(pcWriteBuffer, xWriteBufferLen,
               "can_bus send <pri> <type> <dst> <src> <sub> <hexbytes:0..8 B>\r\n");
      return pdFALSE;
    }
  }
  for(i = 0u; i < 5u; i ++){
    uint8_t base = (i == 1u) ? 16u : 10u;
    if(prvParseU32(pcParam[i], xParamLen[i], base, &v[i]) == 0u){
      snprintf(pcWriteBuffer, xWriteBufferLen, "can_bus send: bad argument #%lu\r\n",
               (unsigned long)(i + 1u));
      return pdFALSE;
    }
  }
  if((v[0] > 7u) || (v[1] > 0x1Fu) || (v[2] > 0xFFu) || (v[3] > 0xFFu) || (v[4] > 0x1Fu)){
    snprintf(pcWriteBuffer, xWriteBufferLen, "can_bus send: field out of range\r\n");
    return pdFALSE;
  }
  if(prvParseHexBytes(pcParam[5], xParamLen[5], data, &dataLen) == 0u){
    snprintf(pcWriteBuffer, xWriteBufferLen, "can_bus send: hex payload must be even length, <=8 B\r\n");
    return pdFALSE;
  }

  rc = sPlcCanBusSend((uint8_t)v[0], (uint8_t)v[1], (uint8_t)v[2], (uint8_t)v[3], (uint8_t)v[4],
                      data, dataLen, SPLC_CAN_TX_TIMEOUT_MS);
  snprintf(pcWriteBuffer, xWriteBufferLen,
           "can_bus send id=0x%08lX len=%u rc=%u %s\r\n",
           (unsigned long)prvBuildId((uint8_t)v[0], (uint8_t)v[1], (uint8_t)v[2],
                                     (uint8_t)v[3], (uint8_t)v[4]),
           (unsigned)dataLen, (unsigned)rc,
           (rc == SPLC_CAN_OK) ? "queued" : "failed");
  return pdFALSE;
}

static BaseType_t prvCanBusCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString){
  const char *pcSub;
  BaseType_t xSubLen = 0;

  pcSub = FreeRTOS_CLIGetParameter(pcCommandString, 1, &xSubLen);
  if(pcSub == 0){
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "can_bus <stat|mon|ping|read|send>: CAN2 host-side bus debug (500k, ext id)\r\n");
    return pdFALSE;
  }
  if(strncmp(pcSub, "stat", (size_t)xSubLen) == 0){
    return prvCmdStat(pcWriteBuffer, xWriteBufferLen);
  }
  if(strncmp(pcSub, "mon", (size_t)xSubLen) == 0){
    return prvCmdMon(pcWriteBuffer, xWriteBufferLen, pcCommandString);
  }
  if(strncmp(pcSub, "ping", (size_t)xSubLen) == 0){
    return prvCmdPing(pcWriteBuffer, xWriteBufferLen, pcCommandString);
  }
  if(strncmp(pcSub, "read", (size_t)xSubLen) == 0){
    return prvCmdRead(pcWriteBuffer, xWriteBufferLen, pcCommandString);
  }
  if(strncmp(pcSub, "send", (size_t)xSubLen) == 0){
    return prvCmdSend(pcWriteBuffer, xWriteBufferLen, pcCommandString);
  }
  snprintf(pcWriteBuffer, xWriteBufferLen, "can_bus: unknown subcommand\r\n");
  return pdFALSE;
}

static const CLI_Command_Definition_t s_canBusCmd = {
  "can_bus",
  "\r\ncan_bus <stat|mon|ping|read|send>:\r\n"
  " stat            bus counters (tx/rx, TEC/REC, bus-off, filter bank)\r\n"
  " mon [n]         last n received extended frames (default 8, max 16)\r\n"
  " ping <dst> [n]  SVC Read 0x0006 round-trip, n times (default 10)\r\n"
  " read <dst> <idx_hex> [sub]  SVC Read one object\r\n"
  " send <pri> <type> <dst> <src> <sub> <hex>  raw extended frame\r\n",
  prvCanBusCommand,
  -1
};

void sPlcCanBusRegisterCommands(void){
  CliRegisterCommand(&s_canBusCmd);
}

#endif // CONFIG_BOARD_HAS_CAN
