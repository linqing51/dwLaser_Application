// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "dcHmiLanguage.h"
// ***************************************************************************
const char *errorCodeToString[ERR_MAX_COUNT] = {
  [ERR_NO_ERROR]                          = "",
  [ERR_INTERLOCK_UNPLUG]                  = "E01: Door interlock disconnected",
  [ERR_FOOTSWITCH_UNPLUG]                 = "E02: Footswitch not connected",
  [ERR_ESTOP_PRESS]                       = "E03: ESTOP Press",
  [ERR_FIBER_UNPLUG]                      = "E04: No fiber connected",
  [ERR_OUT_ENERGY]                        = "E05: Energy out of tolerance",
  [ERR_LASER_EMIT]                        = "E06: Laser is firing",
  [ERR_WAIT_TRIGGER]                      = "E07: Wait Laser Trigger",
  [ERR_FIBER_MISSMATE]                    = "E08: Fiber not mate",
  [ERR_LASER_PARAM]                       = "E09: Laser parameter invalid",
  [ERR_LASER_A_DIODE_TEMP_HIGH]           = "E10: Laser Diode A high temperature",
  [ERR_LASER_B_DIODE_TEMP_HIGH]           = "E11: Laser Diode B high temperature",
  [ERR_LASER_A_DIODE_TEMP_LOW]            = "E12: Laser Diode A low temperature",
  [ERR_LASER_B_DIODE_TEMP_LOW]            = "E13: Laser Diode B low temperature",
  [ERR_LASER_A_COUPLER_TEMP_HIGH]         = "E14: Laser Couple A high temperature",
  [ERR_LASER_B_COUPLER_TEMP_HIGH]         = "E15: Laser Coupler B high temperature",
  [ERR_LASER_A_COUPLER_TEMP_LOW]          = "E16: Laser Coupler A low temperature",
  [ERR_LASER_B_COUPLER_TEMP_LOW]          = "E17: Laser Coupler B low temperature",
  [ERR_LASER_A_CRYST0_TEMP_HIGH]          = "E18: Laser Crystal A0 high temperature",
  [ERR_LASER_A_CRYST1_TEMP_HIGH]          = "E17: Laser Crystal A1 high temperature",
  [ERR_LASER_B_CRYST0_TEMP_HIGH]          = "E18: Laser Crystal B0 high temperature",
  [ERR_LASER_B_CRYST1_TEMP_HIGH]          = "E19: Laser Crystal B1 high temperature",
  [ERR_LASER_A_CRYST0_TEMP_LOW]           = "E20: Laser Crystal A0 low temperature",
  [ERR_LASER_A_CRYST1_TEMP_LOW]           = "E21: Laser Crystal A1 low temperature",
  [ERR_LASER_B_CRYST0_TEMP_LOW]           = "E22: Laser Crystal B0 low temperature",
  [ERR_LASER_B_CRYST1_TEMP_LOW]           = "E23: Laser Crystal B1 low temperature",
  [ERR_HT0_TEMP_HIGH]                     = "E24: Heat sink 0 high temperature",
  [ERR_HT1_TEMP_HIGH]                     = "E25: Heat sink 1 high temperature",
  [ERR_HT2_TEMP_HIGH]                     = "E26: Heat sink 2 high temperature",
  [ERR_HT3_TEMP_HIGH]                     = "E27: Heat sink 3 high temperature",
  [ERR_HWATER_TEMP_HIGH]                  = "E28: Hot water high temperature",
  [ERR_HWATER_TEMP_LOW]                   = "E29: Hot water low temperature",
  [ERR_CWATER_TEMP_HIGH]                  = "E30: Cool water high temperature",
  [ERR_CWATER_TEMP_LOW]                   = "E31: Cool water low temperature",
  [ERR_AMBIENT0_TEMP_HIGH]                = "E32: Ambient 0 high temperature",
  [ERR_AMBIENT0_TEMP_LOW]                 = "E33: Ambient 0 low temperature",
  [ERR_AMBIENT1_TEMP_HIGH]                = "E34: Ambient 1 high temperature",
  [ERR_AMBIENT1_TEMP_LOW]                 = "E35: Ambient 1 low temperature",
  [ERR_AMBIENT2_TEMP_HIGH]                = "E36: Ambient 2 high temperature",
  [ERR_AMBIENT2_TEMP_LOW]                 = "E37: Ambient 2 low temperature",
  [ERR_AMBIENT3_TEMP_HIGH]                = "E38: Ambient 3 high temperature",
  [ERR_AMBIENT3_TEMP_LOW]                 = "E39: Ambient 3 low temperature",
  [ERR_HDC1080_TEMP_HIGH]                 = "E40: Board sensor high temperature",
  [ERR_HDC1080_TEMP_LOW]                  = "E41: Board sensor low temperature",
  [ERR_HDC1080_HUMIDITY_HIGH]             = "E42: Board humidity high",
  [ERR_HDC1080_HUMIDITY_LOW]              = "E43: Board humidity low",
  [ERR_DHT11_TEMP_HIGH]                   = "E44: DHT11 high temperature",
  [ERR_DHT11_TEMP_LOW]                    = "E45: DHT11 low temperature",
  [ERR_DHT11_HUMIDITY_HIGH]               = "E46: DHT11 humidity high",
  [ERR_DHT11_HUMIDITY_LOW]                = "E47: DHT11 humidity low",
  [ERR_MCU_TEMP_HIGH]                     = "E48: MCU high temperature",
  [ERR_MCU_TEMP_LOW]                      = "E49: MCU low temperature",
  [ERR_MBAT_TEMP_HIGH]                    = "E50: Battery high temperature",
  [ERR_MBAT_TEMP_LOW]                     = "E51: Battery low temperature",
  [ERR_DIODE_CH0_OVCP]                    = "E52: Laser current exceeds set value",
  [ERR_DIODE_CH1_OVCP]                    = "E53: Laser current exceeds set value",
  [ERR_DIODE_CH2_OVCP]                    = "E54: Laser CH2 current exceeds set value",
  [ERR_DIODE_CH3_OVCP]                    = "E55: Laser CH3 current exceeds set value",
  [ERR_DIODE_CH4_OVCP]                    = "E56: Laser CH4 current exceeds set value",
  [ERR_DIODE_CH5_OVCP]                    = "E57: Laser CH5 current exceeds set value",
  [ERR_DIODE_CH6_OVCP]                    = "E58: Laser CH6 current exceeds set value",
  [ERR_DIODE_CH7_OVCP]                    = "E59: Laser CH7 current exceeds set value",
  [ERR_HWATER_FLOW_LOW]                   = "E60: Water Flow Low",
  [ERR_CWATER_FLOW_LOW]                   = "E61: Cool water flow low",
  [ERR_SAFE_CHECK_DISABLED]               = "E62: Safety check disabled",
  [ERR_WIRELESS_ADAPTER_INVALID]          = "E63: Wireless adapter invalid",
  [ERR_FOOTSWITCH_PRESSED]                = "E64: Release footswitch first",
  [ERR_FOOTSWITCH_SRC_LOST]               = "E65: Footswitch unplugged",
  [ERR_RTC_CLOCK_DEGRADED]                = "E66: RTC clock degraded",
  [ERR_CAN_DEV_OFFLINE]                   = "E70: Peripheral offline",
  [ERR_CAN_DEV_INCOMPAT]                  = "E71: Peripheral incompatible",
  [ERR_CAN_DEV_POWER]                     = "E73: Peripheral power over limit",
  [ERR_CAN_DEV_CAP_MISSING]               = "E78: Peripheral capability missing",
  [ERR_CAN_DEV_TEMP_INVALID]               = "E75: Peripheral temperature invalid",
  [ERR_CAN_DEV_PULLER_FAULT]              = "E74: Peripheral puller fault"
};

const INFO_MSG_T info_msg = {
  .SN                 = "SN: ",
  .HW_VER               = "HW:"HW_VERSION"",
  .SW_VER               = "App:"SW_VERSION"",
  .MANUFACTURE_DATE         = "MANUFACTURE DATE: ",

#if defined(APP_CONFIG_WAVE_1470_635)
#if defined(MODLE_M1470_640_10_30_05_D200_22_G9_PK)
  .TYPE                = "TYPE: PVGLS 1470/30",
  .LASER_POWER             = "LASER_POWER: 30W+0.5W",
  .WAVELENGTH             = "WAVE LENGTH: 1470nm+635nm"
#endif
#if defined(MODLE_M1470_640_10_15_02_D200_22_G5W_PK) || defined(MODLE_JL_FC_1470_15W_200_22_1S)
  .TYPE                = "TYPE: PVGLS 1470/15",
  .LASER_POWER             = "LASER_POWER: 15W+0.5W",
  .WAVELENGTH             = "WAVE LENGTH: 1470nm+635nm"
#endif
#endif

#if defined(MODEL_PVGLS_7W_1940_A0)
  .TYPE                = "TYPE: PVGLS 1940/7",
  .LASER_POWER             = "LASER_POWER: 7W",
  .WAVELENGTH             = "WAVE LENGTH: 1940nm"
#endif

#if defined(MODEL_PVGLS_10W_1940_A1)
  .TYPE                = "TYPE: PVGLS 1940/10",
  .LASER_POWER             = "LASER_POWER: 10W",
  .WAVELENGTH             = "WAVE LENGTH: 1940nm"
#endif

#if defined(MODEL_PVGLS_TRI_A0)
  .TYPE                = "TYPE: PVGLS - TRI",
  .LASER_POWER            = "LASER_POWER: 15w+15w+0.5w",
  .WAVELENGTH             = "WAVE LENGTH: 1470nm+980nm+635nm"
#endif

#if defined(LDR2P1_G5_A1_20250731_TRIP)
  .TYPE                = "TYPE: PVGLS - TRI",
  .LASER_POWER             = "LASER_POWER: 15w+15w+0.5w",
  .WAVELENGTH             = "WAVE LENGTH: 1470nm+980nm+635nm"
#endif

#if defined(MODLE_JL_FC_980_1470_30W_200_22_1B)
  .TYPE                = "TYPE: PVGLS 1470+980/15",
  .LASER_POWER             = "LASER_POWER: 15w+15w+0.5w",
  .WAVELENGTH             = "WAVE LENGTH: 1470nm+980nm+635nm"
#endif

#if defined(LDR2P1_G5_A1_20250910_TRIP)
  .TYPE                = "TYPE: PVGLS - TRI",
  .LASER_POWER             = "LASER_POWER: 15w+30w+0.5w",
  .WAVELENGTH             = "WAVE LENGTH: 1470nm+980nm+635nm"
#endif

#if defined(LYPE_MCU_1V0_20260106)
  .TYPE                = "TYPE: PVGLS - DUAL",
  .LASER_POWER             = "LASER_POWER: 200w+50w+5mw",
  .WAVELENGTH             = "WAVE LENGTH: 450nm+980nm+635nm"
#endif

#if defined(APP_CONFIG_WAVE_1940_1470_635)
  .TYPE                = "TYPE: PVGLS - TRI",
  .LASER_POWER             = "LASER_POWER: 15w+7w+0.5w",
  .WAVELENGTH             = "WAVE LENGTH: 1940nm+1470nm+635nm"

#endif

};

// ***************************************************************************
const char *getErrorString(MSG_ID_T err_code){//根据错误码获取错误提示字符串
  // 越界保护
  if (err_code >= ERR_MAX_COUNT) {
      return "Unknown error code";
  }
  return errorCodeToString[err_code];
}




