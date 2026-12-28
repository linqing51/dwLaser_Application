// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#ifndef __DCHMILANGUAGE_H__
#define __DCHMILANGUAGE_H__
#include "sPlc.h"
// ***************************************************************************
#ifdef __cplusplus
extern "C" {
#endif
// ***************************************************************************
typedef enum{
  ERR_NO_ERROR = 0,
  ERR_INTERLOCK_UNPLUG,
  ERR_FOOTSWITCH_UNPLUG,
  ERR_ESTOP_PRESS,
  ERR_FIBER_UNPLUG,
  ERR_OUT_ENERGY,
  ERR_LASER_EMIT,
  ERR_WAIT_TRIGGER,
  ERR_FIBER_MISSMATE,
  ERR_LASER_A_DIODE_TEMP_HIGH,
  ERR_LASER_B_DIODE_TEMP_HIGH,
  ERR_LASER_A_DIODE_TEMP_LOW,
  ERR_LASER_B_DIODE_TEMP_LOW,
  ERR_LASER_A_COUPLER_TEMP_HIGH,
  ERR_LASER_B_COUPLER_TEMP_HIGH,
  ERR_LASER_A_COUPLER_TEMP_LOW,
  ERR_LASER_B_COUPLER_TEMP_LOW,
  ERR_LASER_A_CRYST0_TEMP_HIGH,
  ERR_LASER_A_CRYST1_TEMP_HIGH,
  ERR_LASER_B_CRYST0_TEMP_HIGH,
  ERR_LASER_B_CRYST1_TEMP_HIGH,
  ERR_LASER_A_CRYST0_TEMP_LOW,
  ERR_LASER_A_CRYST1_TEMP_LOW,
  ERR_LASER_B_CRYST0_TEMP_LOW,
  ERR_LASER_B_CRYST1_TEMP_LOW,
  ERR_HT0_TEMP_HIGH,
  ERR_HT1_TEMP_HIGH,
  ERR_HT2_TEMP_HIGH,
  ERR_HT3_TEMP_HIGH,
  ERR_HWATER_TEMP_HIGH,
  ERR_HWATER_TEMP_LOW,
  ERR_CWATER_TEMP_HIGH,
  ERR_CWATER_TEMP_LOW,
  ERR_AMBIENT0_TEMP_HIGH,
  ERR_AMBIENT0_TEMP_LOW,
  ERR_AMBIENT1_TEMP_HIGH,
  ERR_AMBIENT1_TEMP_LOW,
  ERR_AMBIENT2_TEMP_HIGH,
  ERR_AMBIENT2_TEMP_LOW,
  ERR_AMBIENT3_TEMP_HIGH,
  ERR_AMBIENT3_TEMP_LOW,
  ERR_HDC1080_TEMP_HIGH,
  ERR_HDC1080_TEMP_LOW,
  ERR_HDC1080_HUMIDITY_HIGH,
  ERR_HDC1080_HUMIDITY_LOW,
  ERR_DHT11_TEMP_HIGH,
  ERR_DHT11_TEMP_LOW,
  ERR_DHT11_HUMIDITY_HIGH,
  ERR_DHT11_HUMIDITY_LOW,
  ERR_MCU_TEMP_HIGH,
  ERR_MCU_TEMP_LOW,
  ERR_MBAT_TEMP_HIGH,
  ERR_MBAT_TEMP_LOW,
  ERR_DIODE_CH0_OVCP,
  ERR_DIODE_CH1_OVCP,
  ERR_DIODE_CH2_OVCP,
  ERR_DIODE_CH3_OVCP,
  ERR_DIODE_CH4_OVCP,
  ERR_DIODE_CH5_OVCP,
  ERR_DIODE_CH6_OVCP,
  ERR_DIODE_CH7_OVCP,
  ERR_HWATER_FLOW_LOW,
  ERR_CWATER_FLOW_LOW,
  ERR_LASER_PARAM,//激光脉宽/周期/模式参数非法(拒绝进入READY)
  ERR_SAFE_CHECK_DISABLED,//安全屏蔽未恢复(拒绝进入READY)
  ERR_WIRELESS_ADAPTER_INVALID,//无线脚踏模式适配器不在线(按故障报警)
  ERR_FOOTSWITCH_PRESSED,//按READY时脚踏已踩着: 必须先松开(AI_RULES 10.6)
  ERR_FOOTSWITCH_SRC_LOST,//在用脚踏源被拔出(有线插头/无线适配器): 立即退出READY并报警(DEF-SW-010)
  ERR_RTC_CLOCK_DEGRADED,//RTC 时基降级(走 LSI)或已停走: 不拦治疗, 但必须让现场看到(DEF-RTC-001)
  ERR_CAN_DEV_OFFLINE,//CAN 外设离线(心跳超时): 绑定过的外设掉线(E70)
  ERR_CAN_DEV_INCOMPAT,//CAN 外设不兼容: 类/版本不符或描述符读不出来(E71)
  ERR_CAN_DEV_POWER,//CAN 外设功耗超限: 超出主机供电配额被拒使能(E73)
  ERR_CAN_DEV_CAP_MISSING,//CAN 外设能力缺失: 不满足本机声明的能力需求(E78)
  ERR_CAN_DEV_TEMP_INVALID,//CAN 测温无效: 测温手柄 600 ms 超时/数据不可信(E75)
  ERR_CAN_DEV_PULLER_FAULT,//CAN 抽拉机构故障: 抽拉 50 ms 超时或堵转(E74)
  ERR_MAX_COUNT// 错误总数
}MSG_ID_T;

typedef struct{
  const char *TYPE;
  const char *SN;
  const char *WAVELENGTH;
  const char *LASER_POWER;
  const char *SW_VER;
  const char *HW_VER;
  const char *MANUFACTURE_DATE;
}INFO_MSG_T;
// ***************************************************************************
extern const INFO_MSG_T info_msg;
const char *getErrorString(MSG_ID_T err_code);
// ***************************************************************************
#ifdef __cplusplus
}
#endif
#endif




