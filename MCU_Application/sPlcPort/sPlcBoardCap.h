// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcBoardCap.h - 板级能力开关(与板级无关的公共驱动/命令用它判断"这块板有没有这个硬件")
//
// 用途: 公共实现(sPlcCliPort.c 等)不再假定某块外设一定存在, 也不直接写 CubeMX 句柄名。
//       有能力就执行, 没能力就给提示, 不是靠条件编译删掉整段逻辑。
//
// 用法:
//   1) 有对应外设的板型保持默认(1), 不需要在 BoardConfig.h 里写任何东西;
//   2) 没有该硬件的板型, 在自己的 BoardConfig.h 里**先**定义成 0,
//      例如 `#define CONFIG_BOARD_HAS_PHY_DAC 0`, 本文件用 #ifndef 兜底, 不覆盖板级定义;
//   3) 判断优先用"宏是否存在", 只有在板级配置里没有对应宏的外设(DAC/ADC)才用这里的开关。
//
// 已有 presence 宏可直接判断, 不必新增开关:
//   LED      -> SET_BLUE_LED_ON / SET_BLUE_LED_OFF
//   FAN      -> CONFIG_FAN0_TIM / CONFIG_FAN0_TIM_HANDLE
//   RGB      -> CONFIG_RGB_LED_TIM_HANDLE
//   AIM      -> CONFIG_AIM_HANDLE
//   SPK      -> CONFIG_SPK_HANDLE
//   LASER    -> CONFIG_LASER_TIM_HANDLE
//   SPLC     -> CONFIG_SPLC_TIM_HANDLE
#ifndef __SPLC_BOARD_CAP_H__
#define __SPLC_BOARD_CAP_H__
#ifdef __cplusplus
extern "C" {
#endif

// 物理 DAC1/DAC2 直出激光功率(STM32 片内 DAC)
#ifndef CONFIG_BOARD_HAS_PHY_DAC
#define CONFIG_BOARD_HAS_PHY_DAC         1
#endif

// 逻辑 DAC8: TIM9 CH2 PWM 经 GP8101C 转 0-10V(TEC 驱动)
#ifndef CONFIG_BOARD_HAS_TEC_DAC8
#define CONFIG_BOARD_HAS_TEC_DAC8        1
#endif

// ADC1 扫描 + DMA(采样值写入 NVRAM0 的 SPREG_ADC_*)
#ifndef CONFIG_BOARD_HAS_ADC_SCAN
#define CONFIG_BOARD_HAS_ADC_SCAN        1
#endif

// RTC(时钟源可为 LSE/LSI, 由 CubeMX 决定, 这里只判是否挂了 RTC)
#ifndef CONFIG_BOARD_HAS_RTC
#define CONFIG_BOARD_HAS_RTC             1
#endif

// CAN 外设总线(协议 §4/§5): 默认 0 = 本板无 CAN 总线口, 公共区因此不引用 CAN 符号。
// 有 CAN 的板在自己的 BoardConfig.h 里置 1, 并同时给出 CONFIG_BOARD_CAN_HANDLE /
// _FILTER_BANK / _IRQn / _IRQ_PRIO 四个宏(见 G5_TRI_A1_20260915/BoardConfig.h)。
// 注意: 过滤器 bank 归属依赖 CAN2SB 拆分, 只有"CAN2 为第二路"的 F4 双 CAN 才默认 14。
#ifndef CONFIG_BOARD_HAS_CAN
#define CONFIG_BOARD_HAS_CAN             0
#endif

// CAN 外设报警(E70/E71/E73/E74/E75/E78)功能开关(功能开关, 非硬件能力):
// 0=屏蔽(默认; 外设未就绪前不发布报警码/不拦 READY/不置 R_FAULT/不显示 E7x), 1=启用.
// 板级 BoardConfig.h 可覆盖; 仅 CONFIG_BOARD_HAS_CAN=1 时生效, 检测/超时/锁存与 can_dev safe 诊断保留.
#ifndef CONFIG_CAN_DEV_ALARM_ENABLE
#define CONFIG_CAN_DEV_ALARM_ENABLE       0
#endif

// USB Host 双实例(HS + FS): 由板级 BoardConfig.h 定义 CONFIG_BOARD_HAS_USB_HOST=1 使能,
// 使能后该板必须提供板级 usbHostTaskTag()(两个实例在 ST 库里线程名都写死 "USBH_Queue",
// 只有板级知道哪个 TCB 是 HS/FS)。未定义的板按"无 USB Host"处理, 公共区因此不引用 USB 符号。

// ---- 句柄名映射: 公共实现需要引用外设句柄时不得直接写 CubeMX 生成名 ----
// 默认值即 CubeMX 常规命名; 某块板的句柄名不同(如第二个 DAC 实例), 在 BoardConfig.h 覆盖即可。
// 目的: 公共区文件里搜不到裸句柄名(hadc1/hdac/hrtc/htim9), 机检才能机械判定"是否跨板可用"。
#ifndef CONFIG_BOARD_DAC_HANDLE
#define CONFIG_BOARD_DAC_HANDLE            hdac
#endif
#ifndef CONFIG_BOARD_ADC_HANDLE
#define CONFIG_BOARD_ADC_HANDLE            hadc1
#endif
#ifndef CONFIG_BOARD_RTC_HANDLE
#define CONFIG_BOARD_RTC_HANDLE            hrtc
#endif
#ifndef CONFIG_BOARD_TEC_TIM_HANDLE
#define CONFIG_BOARD_TEC_TIM_HANDLE        htim9
#endif

// 供命令实现统一输出"本板无此功能"的提示, 避免各命令各写一套措辞
#define SPLC_CAP_MSG_UNAVAILABLE           "not available on this board\r\n"

#ifdef __cplusplus
}
#endif
#endif // __SPLC_BOARD_CAP_H__
