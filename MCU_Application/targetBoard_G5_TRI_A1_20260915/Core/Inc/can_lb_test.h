// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程自编源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
//
// can_lb_test.h - CAN2 板内自环(Loopback) bring-up 测试(阶段 0, 临时诊断代码)
//
// 背景: 真实外设尚未设计完成, 先在 G5 主板上用 bxCAN Loopback 模式做
//       板内自发自收, 验证 MCU 侧 CAN 控制器/位定时/寄存器路径/扩展帧格式
//       可用。本阶段不接外部总线、不需要第二个节点, 示波器/逻辑分析仪用不上。
//
// 口径: 位定时按协议定稿 500 kbps (Prescaler=6 / BS1=11 / BS2=2 / SJW=1,
//       APB1=42 MHz, 采样点 85.7%)。测试逻辑与正式 sPLC/业务逻辑完全隔离,
//       仅经 CLI 命令 `can_lb` 按需触发; 属临时诊断代码, 用完即删(见
//       AI_RULES §6.5/§6.6), 未经所有者授权不得转为长期正式能力。
//
#ifndef __CAN_LB_TEST_H__
#define __CAN_LB_TEST_H__

#ifdef __cplusplus
extern "C" {
#endif

// 编译开关: 1=编入自环测试(阶段 0); 0=整模块编译为空, 不占用代码/数据
#ifndef CAN_LB_TEST_ENABLE
#define CAN_LB_TEST_ENABLE            1
#endif

#include <stdint.h>

#if CAN_LB_TEST_ENABLE

// 自环测试结果报告(只读, 供 CLI 回读与调试器观察)
typedef struct
{
  uint32_t frames_expected;   // 计划发送帧数
  uint32_t tx_ok;              // 成功送入发送邮箱帧数
  uint32_t rx_ok;              // FIFO0 收到并通过比对帧数
  uint32_t id_mismatch;        // 收到帧 ID/IDE 与预期不符次数
  uint32_t data_mismatch;      // 收到帧数据/DLC 与预期不符次数
  uint32_t tx_fail;            // 发送邮箱申请失败次数
  uint32_t rx_timeout;         // 等待接收超时次数
  uint32_t err_ewg;            // 错误警告(EWG)标志, 0=无
  uint32_t err_busoff;         // 总线关闭(BOFF)标志, 0=无
  uint32_t last_ext_id;        // 最近一帧收到的扩展 ID
  uint8_t  last_dlc;           // 最近一帧收到的 DLC
  uint8_t  pass;               // 1=全部帧收发且比对通过、无错误/总线关闭
} can_lb_report_t;

// 执行一次板内自环测试(同步, 完成后结果写入内部报告)
void CanLbTest_Run(void);

// 取最近一次测试报告指针(只读)
const can_lb_report_t *CanLbTest_GetReport(void);

// 向 CLI 注册 `can_lb` 命令(仅板型初始化阶段调用一次)
void CanLbTest_RegisterCli(void);

#endif /* CAN_LB_TEST_ENABLE */

#ifdef __cplusplus
}
#endif

#endif /* __CAN_LB_TEST_H__ */
