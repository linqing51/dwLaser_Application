// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程自编源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
//
// can_lb_test.c - CAN2 板内自环(Loopback) bring-up 测试(阶段 0, 临时诊断代码)
//
// 仅在 CAN_LB_TEST_ENABLE=1 时编入; 与正式 sPLC/业务逻辑隔离, 经 CLI `can_lb`
// 按需触发。位定时按协议定稿 500 kbps: APB1=42 MHz, Prescaler=6,
// BS1=11TQ, BS2=2TQ, SJW=1TQ, 采样点 85.7%。详见 can_lb_test.h。
//
#include "can_lb_test.h"

#if CAN_LB_TEST_ENABLE

#include "can.h"          // hcan2 / MX_CAN2_Init
#include "main.h"
#include "cli_console.h"  // CliRegisterCommand / CLI_Command_Definition_t
#include "FreeRTOS_CLI.h"
#include "term.h"         // term_printf
#include <string.h>
#include <stdio.h>

// 计划自环帧数; 单帧等待接收超时(ms)
#define LB_FRAMES              16u
#define LB_RX_TIMEOUT_MS       50u

// 协议 29 位 ID 五段: PRI(3)|TYPE(5)|DST(8)|SRC(8)|SUB(5)
// 测试帧: PRI=3, TYPE=0x01(探测/自环), DST=0x01, SRC=0x00(主机), SUB 随帧号
#define LB_PRI                 3u
#define LB_TYPE                0x01u
#define LB_DST                 0x01u
#define LB_SRC                 0x00u

static can_lb_report_t s_report;

// 由五段拼装 29 位扩展 ID
static uint32_t lb_build_id(uint8_t idx)
{
    return (((uint32_t)LB_PRI  & 0x7u) << 26) |
           (((uint32_t)LB_TYPE & 0x1Fu) << 21) |
           (((uint32_t)LB_DST  & 0xFFu) << 13) |
           (((uint32_t)LB_SRC  & 0xFFu) << 5)  |
           ((uint32_t)(idx & 0x1Fu));
}

// 填充 8 字节确定性负载(帧号参与变化, 便于逐字节比对)
static void lb_fill_payload(uint8_t idx, uint8_t *data)
{
    data[0] = idx;
    data[1] = 0xA5u;
    data[2] = 0x5Au;
    data[3] = (uint8_t)(0x00u ^ idx);
    data[4] = (uint8_t)(0xFFu ^ idx);
    data[5] = (uint8_t)(0x12u + idx);
    data[6] = 0x34u;
    data[7] = 0x77u;
}

void CanLbTest_Run(void)
{
    can_lb_report_t *r = &s_report;
    uint32_t i;

    memset(r, 0, sizeof(*r));
    r->frames_expected = LB_FRAMES;

    // 500 kbps 位定时 + Loopback 板内自环(不驱动外部总线)
    hcan2.Init.Mode              = CAN_MODE_LOOPBACK;
    hcan2.Init.Prescaler         = 6u;
    hcan2.Init.SyncJumpWidth     = CAN_SJW_1TQ;
    hcan2.Init.TimeSeg1          = CAN_BS1_11TQ;
    hcan2.Init.TimeSeg2          = CAN_BS2_2TQ;
    hcan2.Init.TimeTriggeredMode = DISABLE;
    hcan2.Init.AutoBusOff        = ENABLE;
    hcan2.Init.AutoWakeUp        = DISABLE;
    hcan2.Init.AutoRetransmission = ENABLE;
    hcan2.Init.ReceiveFifoLocked = DISABLE;
    hcan2.Init.TransmitFifoPriority = DISABLE;

    if (HAL_CAN_Init(&hcan2) != HAL_OK)
    {
        r->tx_fail = 1u;
        return;
    }

    // 过滤器: 32 位掩码模式, ID 0 / 掩码 0 → 接收全部扩展帧, 挂 FIFO0。
    // F4 双 CAN 共 28 个 bank, CAN2SB=14 拆分: bank 0-13 归 CAN1,
    // bank 14-27 归 CAN2; 故 CAN2 必须使用 bank 14, 用 bank 0 会被 CAN1 占用、
    // CAN2 过滤器保持禁止 → 全部帧被丢弃。
    {
        CAN_FilterTypeDef filter = {0};
        filter.FilterBank           = 14u;
        filter.FilterMode          = CAN_FILTERMODE_IDMASK;
        filter.FilterScale         = CAN_FILTERSCALE_32BIT;
        filter.FilterFIFOAssignment = CAN_FILTER_FIFO0;
        filter.FilterIdHigh        = 0u;
        filter.FilterIdLow         = 0u;
        filter.FilterMaskIdHigh    = 0u;
        filter.FilterMaskIdLow     = 0u;
        filter.FilterActivation    = CAN_FILTER_ENABLE;
        filter.SlaveStartFilterBank = 14u;

        if (HAL_CAN_ConfigFilter(&hcan2, &filter) != HAL_OK)
        {
            r->tx_fail = 1u;
            HAL_CAN_Stop(&hcan2);
            return;
        }
    }

    if (HAL_CAN_Start(&hcan2) != HAL_OK)
    {
        r->tx_fail = 1u;
        HAL_CAN_Stop(&hcan2);
        return;
    }

    for (i = 0u; i < LB_FRAMES; i++)
    {
        CAN_TxHeaderTypeDef txHdr = {0};
        CAN_RxHeaderTypeDef rxHdr = {0};
        uint8_t txData[8];
        uint8_t rxData[8] = {0};
        uint8_t expect[8];
        uint32_t mailbox = 0u;
        uint32_t extId  = lb_build_id((uint8_t)i);
        uint32_t t0;
        uint32_t got = 0u;

        lb_fill_payload((uint8_t)i, txData);

        txHdr.StdId              = 0u;
        txHdr.ExtId              = extId;
        txHdr.IDE                = CAN_ID_EXT;
        txHdr.RTR                = CAN_RTR_DATA;
        txHdr.DLC                = 8u;
        txHdr.TransmitGlobalTime = DISABLE;

        if (HAL_CAN_AddTxMessage(&hcan2, &txHdr, txData, &mailbox) != HAL_OK)
        {
            r->tx_fail++;
            continue;
        }
        r->tx_ok++;

        // 轮询 FIFO0 等待自环回环帧
        t0 = HAL_GetTick();
        while ((HAL_GetTick() - t0) < LB_RX_TIMEOUT_MS)
        {
            if (HAL_CAN_GetRxFifoFillLevel(&hcan2, CAN_RX_FIFO0) > 0u)
            {
                got = 1u;
                break;
            }
        }

        if (got == 0u)
        {
            r->rx_timeout++;
            continue;
        }

        if (HAL_CAN_GetRxMessage(&hcan2, CAN_RX_FIFO0, &rxHdr, rxData) != HAL_OK)
        {
            r->rx_timeout++;
            continue;
        }

        r->last_ext_id = rxHdr.ExtId;
        r->last_dlc    = (uint8_t)rxHdr.DLC;

        if ((rxHdr.IDE != CAN_ID_EXT) || (rxHdr.ExtId != extId) || (rxHdr.DLC != 8u))
        {
            r->id_mismatch++;
            continue;
        }

        lb_fill_payload((uint8_t)i, expect);
        if (memcmp(expect, rxData, 8u) != 0)
        {
            r->data_mismatch++;
            continue;
        }

        r->rx_ok++;
    }

    // 错误状态: EWG(错误警告) / BOFF(总线关闭)
    {
        uint32_t esr = hcan2.Instance->ESR;
        r->err_ewg     = ((esr & CAN_ESR_EWGF) != 0u) ? 1u : 0u;
        r->err_busoff  = ((esr & CAN_ESR_BOFF)  != 0u) ? 1u : 0u;
    }

    HAL_CAN_Stop(&hcan2);

    r->pass = (r->rx_ok == LB_FRAMES) &&
              (r->id_mismatch == 0u) &&
              (r->data_mismatch == 0u) &&
              (r->tx_fail == 0u) &&
              (r->rx_timeout == 0u) &&
              (r->err_busoff == 0u);
}

const can_lb_report_t *CanLbTest_GetReport(void)
{
    return &s_report;
}

// CLI 命令处理: 跑一次自环并回读计数(只读, 无总线副作用)
static BaseType_t prvCanLbCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                  const char *pcCommandString)
{
    const can_lb_report_t *r;

    (void)pcWriteBuffer;
    (void)xWriteBufferLen;
    (void)pcCommandString;

    CanLbTest_Run();
    r = CanLbTest_GetReport();

    term_printf("CAN2 loopback self-test (500k, 16 ext frames):\r\n");
    term_printf("  tx_ok=%lu rx_ok=%lu id_mis=%lu data_mis=%lu tx_fail=%lu rx_timeout=%lu\r\n",
                (unsigned long)r->tx_ok, (unsigned long)r->rx_ok,
                (unsigned long)r->id_mismatch, (unsigned long)r->data_mismatch,
                (unsigned long)r->tx_fail, (unsigned long)r->rx_timeout);
    term_printf("  ewg=%lu busoff=%lu last_id=0x%08lX dlc=%u\r\n",
                (unsigned long)r->err_ewg, (unsigned long)r->err_busoff,
                (unsigned long)r->last_ext_id, (unsigned)r->last_dlc);
    term_printf("  result: %s\r\n", (r->pass != 0u) ? "PASS" : "FAIL");

    return pdFALSE;
}

static const CLI_Command_Definition_t s_canLbCmd =
{
    "can_lb",
    "\r\ncan_lb:\r\n CAN2 loopback self-test (stage 0): 16 extended frames sent internally, ID/DLC/data verified; read-only, no external bus\r\n",
    prvCanLbCommand,
    0
};

void CanLbTest_RegisterCli(void)
{
    CliRegisterCommand(&s_canLbCmd);
}

#endif /* CAN_LB_TEST_ENABLE */
