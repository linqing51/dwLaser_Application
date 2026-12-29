// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#ifndef __BOARDCONFIG_H__
#define __BOARDCONFIG_H__
// --------------------------------------------------------------------------
// 备份域 SRAM 起始地址(掉电保持区)
// 来源: 2026-12-11 与 G5_TRI_A1_20260915/BoardConfig.h 同名定义对齐;
//       STM32F407/F405 片内 BKPSRAM 4KB 均位于 0x40024000
#define CONFIG_BKSRAM_BASE_ADDR              (0x40024000UL)
// --------------------------------------------------------------------------
// 板级能力开关必须在任何可能包含 sPlcBoardCap.h 的头之前给出:
// sPlcBoardCap.h 的兜底是 #ifndef(CONFIG_BOARD_HAS_TEC_DAC8 默认 1), 若本板先被它
// 兜底再在本文件后段重定义, 编译器只会报 #47-D 并以本文件值为准(能编但语义含糊)。
// 本板 TEC 设定电压走 STM32 片内 DAC PA4/PA5(CH1/CH2), 方向/使能由 TEC0~7_PWM GPIO 给出;
// 不含 G5 的 "TIM9 CH2 PWM -> GP8101C 转 0-10V" 逻辑 DAC8 链路(本板 TIM9 是喇叭 SPK PWM,
// 见 CONFIG_SPK_HANDLE), 故显式置 0。
#define CONFIG_BOARD_HAS_TEC_DAC8            0
// --------------------------------------------------------------------------
#ifdef __cplusplus
extern "C" {
#endif
// --------------------------------------------------------------------------
#include "main.h"
#include "usbh_core.h"
// --------------------------------------------------------------------------
extern UART_HandleTypeDef huart1;//RASPI
extern UART_HandleTypeDef huart3;//DC HMI
extern UART_HandleTypeDef huart5;//DEBUG
extern SPI_HandleTypeDef hspi3;
extern I2C_HandleTypeDef hi2c3;//IBUS I2C
extern I2C_HandleTypeDef hi2c2;//DAC5578 I2C

extern TIM_HandleTypeDef htim5;//GAIM TIM
extern TIM_HandleTypeDef htim8;//FAN TIM
extern TIM_HandleTypeDef sPlcLaserTimHandle;//LASER TIM(时基由 sPlcLaserTim.c 程序化配置)
extern TIM_HandleTypeDef htim9;//SKP TIM
extern TIM_HandleTypeDef htim10;//SPI2 TIM
extern TIM_HandleTypeDef htim12;//RAIM  TIM
extern TIM_HandleTypeDef sPlcScanTimHandle;//SPLC TIM(时基由 sPlcScanTim.c 程序化配置)
#ifndef CONFIG_BOOTLOADER_BUILD
//2026-12-29 M450 boot CubeMX模板已裁剪ADC外设(无ADC初始化/无HAL_ADC_MODULE_ENABLED),
//boot不采集模拟量, 仅APP使用这组ADC/DMA句柄; boot构建不声明以免ADC_HandleTypeDef未定义.
extern ADC_HandleTypeDef hadc1;
extern ADC_HandleTypeDef hadc3;
extern DMA_HandleTypeDef hdma_adc1;
extern DMA_HandleTypeDef hdma_adc3;
#endif
extern RNG_HandleTypeDef hrng;
extern DAC_HandleTypeDef hdac;
extern USBH_HandleTypeDef hUsbHostFS;//UDISK WFS

// --------------------------------------------------------------------------
//引脚功能定义(引脚名映射CubeMX生成的main.h;本机未装通道用__nop占位)
// --------------------------------------------------------------------------
//输入
#define GET_ESTOP_NC                         HAL_GPIO_ReadPin(ESTOP_NC_GPIO_Port, ESTOP_NC_Pin) //PD0 急停常闭
#define GET_INTERLOCK_NC                     HAL_GPIO_ReadPin(INTERLOCK_NC_GPIO_Port, INTERLOCK_NC_Pin) //PH15 安全连锁
#define GET_FSWITCH_NO                       HAL_GPIO_ReadPin(FS_NO_GPIO_Port, FS_NO_Pin) //PG5 脚踏常开
#define GET_FSWITCH_NC                       HAL_GPIO_ReadPin(FS_NC_GPIO_Port, FS_NC_Pin) //PG6 脚踏常闭
#define CONFIG_HAS_PWR_INT                   1 //本板接入LTC2955软关机中断输入(PE2)
#define GET_PWR_INT                          HAL_GPIO_ReadPin(POWER_INT_GPIO_Port, POWER_INT_Pin) //PE2 LTC2955软关机中断
// --------------------------------------------------------------------------
//指示灯(低电平点亮): RED=PI11 GREEN=STA0(PE4) BLUE=PF0 PWR=STA1(PE5) ERR=STA2(PI8) TICK=STA3(PC13)
#define SET_RED_LED_ON                       HAL_GPIO_WritePin(RED_LED_GPIO_Port, RED_LED_Pin, GPIO_PIN_RESET)
#define SET_RED_LED_OFF                      HAL_GPIO_WritePin(RED_LED_GPIO_Port, RED_LED_Pin, GPIO_PIN_SET)
#define SET_RED_LED_DC(b)                      __nop()
#define SET_GREEN_LED_ON                     HAL_GPIO_WritePin(STA0_LED_GPIO_Port, STA0_LED_Pin, GPIO_PIN_RESET)
#define SET_GREEN_LED_OFF                    HAL_GPIO_WritePin(STA0_LED_GPIO_Port, STA0_LED_Pin, GPIO_PIN_SET)
#define SET_GREEN_LED_DC(b)                    __nop()
#define SET_BLUE_LED_ON                      HAL_GPIO_WritePin(BLUE_LED_GPIO_Port, BLUE_LED_Pin, GPIO_PIN_RESET)
#define SET_BLUE_LED_OFF                     HAL_GPIO_WritePin(BLUE_LED_GPIO_Port, BLUE_LED_Pin, GPIO_PIN_SET)
#define SET_BLUE_LED_DC(b)                      __nop()
//本板无独立黄灯: 黄线圈经蓝色 LED 混色(沿用原板级 chipIoOut 映射), 公共 sPlcIoOut 黄/蓝两路都落同一引脚
#define SET_YELLOW_LED_ON                     SET_BLUE_LED_ON
#define SET_YELLOW_LED_OFF                    SET_BLUE_LED_OFF
#define SET_YELLOW_LED_DC(b)                    __nop()
#define SET_TICK_LED_ON                      HAL_GPIO_WritePin(STA3_LED_GPIO_Port, STA3_LED_Pin, GPIO_PIN_RESET)
#define SET_TICK_LED_OFF                     HAL_GPIO_WritePin(STA3_LED_GPIO_Port, STA3_LED_Pin, GPIO_PIN_SET)
#define SET_ERR_LED_ON                       HAL_GPIO_WritePin(STA2_LED_GPIO_Port, STA2_LED_Pin, GPIO_PIN_RESET)
#define SET_ERR_LED_OFF                      HAL_GPIO_WritePin(STA2_LED_GPIO_Port, STA2_LED_Pin, GPIO_PIN_SET)
#define SET_PWR_LED_ON                       HAL_GPIO_WritePin(STA1_LED_GPIO_Port, STA1_LED_Pin, GPIO_PIN_RESET)
#define SET_PWR_LED_OFF                      HAL_GPIO_WritePin(STA1_LED_GPIO_Port, STA1_LED_Pin, GPIO_PIN_SET)
#define FLIP_TICK_LED                        HAL_GPIO_TogglePin(STA3_LED_GPIO_Port, STA3_LED_Pin)
//蜂鸣器/提示音使能(与SPK_EN同一引脚PC14,高电平使能)
#define SET_BEEM_LED_ON                      HAL_GPIO_WritePin(SPK_EN_GPIO_Port, SPK_EN_Pin, GPIO_PIN_SET)
#define SET_BEEM_LED_OFF                     HAL_GPIO_WritePin(SPK_EN_GPIO_Port, SPK_EN_Pin, GPIO_PIN_RESET)
// --------------------------------------------------------------------------
//喇叭音频功放与PWM(htim9 CH2 -> PE6),功放使能低有效
#define SET_SPK_AP_ON                        HAL_GPIO_WritePin(SPK_EN_GPIO_Port, SPK_EN_Pin, GPIO_PIN_RESET)
#define SET_SPK_AP_OFF                       HAL_GPIO_WritePin(SPK_EN_GPIO_Port, SPK_EN_Pin, GPIO_PIN_SET)
#define SET_SPK_TIM_ON                       HAL_TIM_OC_Start(&CONFIG_SPK_HANDLE, CONFIG_SPK_PWM_CHANNEL)
#define SET_SPK_TIM_OFF                      HAL_TIM_OC_Stop(&CONFIG_SPK_HANDLE, CONFIG_SPK_PWM_CHANNEL)
//MCP41010数字电位器(音量) 模拟SPI
#define SET_MCP41010_CS(b)                      HAL_GPIO_WritePin(MCP41010_CS_GPIO_Port, MCP41010_CS_Pin, b)
#define SET_MCP41010_SDI(b)                    HAL_GPIO_WritePin(MCP41010_SDI_GPIO_Port, MCP41010_SDI_Pin, b)
#define SET_MCP41010_SCK(b)                    HAL_GPIO_WritePin(MCP41010_SCK_GPIO_Port, MCP41010_SCK_Pin, b)
// --------------------------------------------------------------------------
//激光通道使能(实际装配CH0=LAS0 PE14,CH1=LAS1 PE13,高有效;CH2=635经DAC16;其余通道未装)
#define SET_LASER_CH0_ON                     HAL_GPIO_WritePin(LAS0_PWM_GPIO_Port, LAS0_PWM_Pin, GPIO_PIN_SET)
#define SET_LASER_CH0_OFF                    HAL_GPIO_WritePin(LAS0_PWM_GPIO_Port, LAS0_PWM_Pin, GPIO_PIN_RESET)
#define SET_LASER_CH1_ON                     HAL_GPIO_WritePin(LAS1_PWM_GPIO_Port, LAS1_PWM_Pin, GPIO_PIN_SET)
#define SET_LASER_CH1_OFF                    HAL_GPIO_WritePin(LAS1_PWM_GPIO_Port, LAS1_PWM_Pin, GPIO_PIN_RESET)
#define SET_LASER_CH2_ON                     __nop()
#define SET_LASER_CH2_OFF                    __nop()
#define SET_LASER_CH3_ON                     __nop()
#define SET_LASER_CH3_OFF                    __nop()
#define SET_LASER_CH4_ON                     __nop()
#define SET_LASER_CH4_OFF                    __nop()
#define SET_LASER_CH5_ON                     __nop()
#define SET_LASER_CH5_OFF                    __nop()
#define SET_LASER_CH6_ON                     __nop()
#define SET_LASER_CH6_OFF                    __nop()
#define SET_LASER_CH7_ON                     __nop()
#define SET_LASER_CH7_OFF                    __nop()
#define GET_LASER_CH0                        HAL_GPIO_ReadPin(LAS0_PWM_GPIO_Port, LAS0_PWM_Pin)
#define GET_LASER_CH1                        HAL_GPIO_ReadPin(LAS1_PWM_GPIO_Port, LAS1_PWM_Pin)
#define GET_LASER_CH2                        0
#define GET_LASER_CH3                        0
#define GET_LASER_CH4                        0
#define GET_LASER_CH5                        0
#define GET_LASER_CH6                        0
#define GET_LASER_CH7                        0
// --------------------------------------------------------------------------
//TEC使能(CH0=PB11 CH1=PB10 CH2=PH7 CH3=PH6 CH4=PH9 CH5=PH8 CH6=PH11 CH7=PH10,高有效)
#define SET_TEC_CH0_ON                       HAL_GPIO_WritePin(TEC0_PWM_GPIO_Port, TEC0_PWM_Pin, GPIO_PIN_SET)
#define SET_TEC_CH0_OFF                      HAL_GPIO_WritePin(TEC0_PWM_GPIO_Port, TEC0_PWM_Pin, GPIO_PIN_RESET)
#define SET_TEC_CH1_ON                       HAL_GPIO_WritePin(TEC1_PWM_GPIO_Port, TEC1_PWM_Pin, GPIO_PIN_SET)
#define SET_TEC_CH1_OFF                      HAL_GPIO_WritePin(TEC1_PWM_GPIO_Port, TEC1_PWM_Pin, GPIO_PIN_RESET)
#define SET_TEC_CH2_ON                       HAL_GPIO_WritePin(TEC2_PWM_GPIO_Port, TEC2_PWM_Pin, GPIO_PIN_SET)
#define SET_TEC_CH2_OFF                      HAL_GPIO_WritePin(TEC2_PWM_GPIO_Port, TEC2_PWM_Pin, GPIO_PIN_RESET)
#define SET_TEC_CH3_ON                       HAL_GPIO_WritePin(TEC3_PWM_GPIO_Port, TEC3_PWM_Pin, GPIO_PIN_SET)
#define SET_TEC_CH3_OFF                      HAL_GPIO_WritePin(TEC3_PWM_GPIO_Port, TEC3_PWM_Pin, GPIO_PIN_RESET)
#define SET_TEC_CH4_ON                       HAL_GPIO_WritePin(TEC4_PWM_GPIO_Port, TEC4_PWM_Pin, GPIO_PIN_SET)
#define SET_TEC_CH4_OFF                      HAL_GPIO_WritePin(TEC4_PWM_GPIO_Port, TEC4_PWM_Pin, GPIO_PIN_RESET)
#define SET_TEC_CH5_ON                       HAL_GPIO_WritePin(TEC5_PWM_GPIO_Port, TEC5_PWM_Pin, GPIO_PIN_SET)
#define SET_TEC_CH5_OFF                      HAL_GPIO_WritePin(TEC5_PWM_GPIO_Port, TEC5_PWM_Pin, GPIO_PIN_RESET)
#define SET_TEC_CH6_ON                       HAL_GPIO_WritePin(TEC6_PWM_GPIO_Port, TEC6_PWM_Pin, GPIO_PIN_SET)
#define SET_TEC_CH6_OFF                      HAL_GPIO_WritePin(TEC6_PWM_GPIO_Port, TEC6_PWM_Pin, GPIO_PIN_RESET)
#define SET_TEC_CH7_ON                       HAL_GPIO_WritePin(TEC7_PWM_GPIO_Port, TEC7_PWM_Pin, GPIO_PIN_SET)
#define SET_TEC_CH7_OFF                      HAL_GPIO_WritePin(TEC7_PWM_GPIO_Port, TEC7_PWM_Pin, GPIO_PIN_RESET)
//TEC功率级闸门(本机无独立闸门引脚)
#define SET_TEC_GATE_CH0_ON                  __nop()
#define SET_TEC_GATE_CH0_OFF                 __nop()
#define SET_TEC_GATE_CH1_ON                  __nop()
#define SET_TEC_GATE_CH1_OFF                 __nop()
// --------------------------------------------------------------------------
//风扇0 PWM htim8 CH3 -> PI7
#define SET_FAN0_ON                          HAL_TIM_PWM_Start(&CONFIG_FAN0_TIM_HANDLE, CONFIG_FAN0_PWM_CHANNEL)
#define SET_FAN0_OFF                         HAL_TIM_PWM_Stop(&CONFIG_FAN0_TIM_HANDLE, CONFIG_FAN0_PWM_CHANNEL)
#define SET_FAN0_TIM_PWM(b)                    __HAL_TIM_SET_COMPARE(&CONFIG_FAN0_TIM_HANDLE, CONFIG_FAN0_PWM_CHANNEL, b)
#define SET_FAN1_ON                          __nop()
#define SET_FAN1_OFF                         __nop()
#define SET_FAN1_TIM_PWM(b)                  __nop()
#define SET_FAN2_ON                          __nop()
#define SET_FAN2_OFF                         __nop()
#define SET_FAN2_TIM_PWM(b)                  __nop()
// --------------------------------------------------------------------------
//红色指示光635: 本机无独立PWM调光引脚(亮度经DAC16),定时器占位
#define SET_RAIM_TIM_ON                      __nop()
#define SET_RAIM_TIM_OFF                     __nop()
#define SET_RAIM_TIM_PWM(b)                    __nop()
#define SET_RAIM_SHDN(b)                      __nop()
#define SET_RAIM_SHDN_ON                     __nop()
#define SET_RAIM_SHDN_OFF                    __nop()
#define GET_RAIM_SHDN                        0
//绿色指示光532: htim5 CH3 -> PH12,关断脚GAIM_SHDN PB14
#define SET_GAIM_TIM_ON                      HAL_TIM_PWM_Start(&htim5, TIM_CHANNEL_3)
#define SET_GAIM_TIM_OFF                     HAL_TIM_PWM_Stop(&htim5, TIM_CHANNEL_3)
#define SET_GAIM_TIM_PWM(b)                    __HAL_TIM_SET_COMPARE(&htim5, TIM_CHANNEL_3, b)
#define SET_GAIM_SHDN(b)                      HAL_GPIO_WritePin(GAIM_SHDN_GPIO_Port, GAIM_SHDN_Pin, b)
#define SET_GAIM_SHDN_ON                     HAL_GPIO_WritePin(GAIM_SHDN_GPIO_Port, GAIM_SHDN_Pin, GPIO_PIN_SET)
#define SET_GAIM_SHDN_OFF                    HAL_GPIO_WritePin(GAIM_SHDN_GPIO_Port, GAIM_SHDN_Pin, GPIO_PIN_RESET)
#define GET_GAIM_SHDN                        HAL_GPIO_ReadPin(GAIM_SHDN_GPIO_Port, GAIM_SHDN_Pin)
// --------------------------------------------------------------------------
//DAC8568 软件SPI(SYNC=PF13 SCK=PF14 DOUT=PF15 CLR=PG0)
#define SET_DAC8568_SYNC(b)                    HAL_GPIO_WritePin(DAC8568_NSS_GPIO_Port, DAC8568_NSS_Pin, b)
#define SET_DAC8568_SCK(b)                      HAL_GPIO_WritePin(DAC8568_SCK_GPIO_Port, DAC8568_SCK_Pin, b)
#define SET_DAC8568_DOUT(b)                    HAL_GPIO_WritePin(DAC8568_DOUT_GPIO_Port, DAC8568_DOUT_Pin, b)
#define SET_DAC8568_CLR(b)                      HAL_GPIO_WritePin(DAC8568_CLEAR_GPIO_Port, DAC8568_CLEAR_Pin, b)
// --------------------------------------------------------------------------
//FRAM SPI 片选 PA15
#define EPROM_SPI_NSS(b)                      HAL_GPIO_WritePin(EPROM_NSS_GPIO_Port, EPROM_NSS_Pin, b)
#define EPROM_SPI_NSS_DESEL                  HAL_GPIO_WritePin(EPROM_NSS_GPIO_Port, EPROM_NSS_Pin, GPIO_PIN_SET)
#define EPROM_SPI_NSS_SEL                    HAL_GPIO_WritePin(EPROM_NSS_GPIO_Port, EPROM_NSS_Pin, GPIO_PIN_RESET)
// --------------------------------------------------------------------------
//HDC1080 软件I2C(SDA=PG14 SCL=PG15, 见 main.h; SDA 为开漏, 依赖板上上拉)
#define SET_HDC1080_SCL(b)                      HAL_GPIO_WritePin(HDC1080_SCL_GPIO_Port, HDC1080_SCL_Pin, b)
#define SET_HDC1080_SDA(b)                      HAL_GPIO_WritePin(HDC1080_SDA_GPIO_Port, HDC1080_SDA_Pin, b)
#define GET_HDC1080_SDA                      HAL_GPIO_ReadPin(HDC1080_SDA_GPIO_Port, HDC1080_SDA_Pin)
// --------------------------------------------------------------------------
//PCA9546 I2C MUX 硬件复位(低电平复位, 释放=高; 复位脚 PD13, 见 main.h)
#define SET_I2CMUX_RESET(b)                  HAL_GPIO_WritePin(PCA9546_RESET_GPIO_Port, PCA9546_RESET_Pin, b)
// --------------------------------------------------------------------------
//安全锁接触 PH14
#define SET_SAFE_RESET(b)                      HAL_GPIO_WritePin(SAFE_RESET_GPIO_Port, SAFE_RESET_Pin, b)
#define SET_SAFE_RESET_ON                    HAL_GPIO_WritePin(SAFE_RESET_GPIO_Port, SAFE_RESET_Pin, GPIO_PIN_SET)
#define SET_SAFE_RESET_OFF                   HAL_GPIO_WritePin(SAFE_RESET_GPIO_Port, SAFE_RESET_Pin, GPIO_PIN_RESET)
// --------------------------------------------------------------------------
//LTC2955电源管理: KILL脚PE1,拉低关机
#define SET_PWR_KILL_ON                      HAL_GPIO_WritePin(POWER_KILL_GPIO_Port, POWER_KILL_Pin, GPIO_PIN_RESET)//执行软关机
#define SET_PWR_KILL_POWER_ON                HAL_GPIO_WritePin(POWER_KILL_GPIO_Port, POWER_KILL_Pin, GPIO_PIN_RESET)
#define SET_PWR_KILL_POWER_OFF               HAL_GPIO_WritePin(POWER_KILL_GPIO_Port, POWER_KILL_Pin, GPIO_PIN_SET)
#define GET_PWR_KILL                         HAL_GPIO_ReadPin(POWER_KILL_GPIO_Port, POWER_KILL_Pin)
#define FLIP_PWR_KILL                        HAL_GPIO_TogglePin(POWER_KILL_GPIO_Port, POWER_KILL_Pin)
// --------------------------------------------------------------------------
#define CONFIG_LASER_TIM_HANDLE              sPlcLaserTimHandle
#define CONFIG_LASER_TIM                     TIM7
#define CONFIG_LASER_TIM_IRQn                TIM7_IRQn //参考值; NVIC 由 sPlcTimIrqN() 反查
#define CONFIG_LASER_TIM_ISR                  TIM7_IRQHandler //该 TIM 的向量入口名, 由 sPlcLaserTim.c 定义

#define CONFIG_SPLC_TIM_HANDLE               sPlcScanTimHandle
#define CONFIG_SPLC_TIM                      TIM14
#define CONFIG_SPLC_TIM_IRQn                 TIM8_TRG_COM_TIM14_IRQn //参考值; NVIC 由 sPlcTimIrqN() 反查
#define CONFIG_SPLC_TIM_ISR                  TIM8_TRG_COM_TIM14_IRQHandler //向量入口名, 由 sPlcScanTim.c 定义

//定时器周期(微秒): 由 sPlcPort/sPlcTimBase.c 在运行时按实际 TIM 输入时钟反算 PSC/ARR,
//CubeMX 里 tim.c 的 Prescaler/Period 只作初值, 换 TIM 或改主频都不需要改这里以外的代码
#define CONFIG_LASER_TIM_PERIOD_US               1000 //激光器脉冲时基 1mS
#define CONFIG_SPLC_TIM_PERIOD_US                1000 //SPLC 扫描时基 1mS

//中断优先级: 数值越小越高; 激光 TIM7 只做 GPIO/DAC 更新, 不调用 FreeRTOS,
//放到 0 保证脉冲宽度不受内核临界区影响; SPLC 同样不调用 FreeRTOS。
#define CONFIG_IRQ_PRIO_LASER_TIM                0
#define CONFIG_IRQ_PRIO_SPLC_TIM                 1

#define CONFIG_SPK_HANDLE                    htim9 //SPK 计时器定义
#define CONFIG_SPK_TIM                       TIM9
#define CONFIG_SPK_PWM_CHANNEL               TIM_CHANNEL_2

// 蜂鸣器定时器底层硬件资源(板级差异集中在此, 供 sPlcSpeaker.c 完整初始化)
#define CONFIG_SPK_TIM_CLK_ENABLE()              __HAL_RCC_TIM9_CLK_ENABLE()
#define CONFIG_SPK_GPIO_CLK_ENABLE()            __HAL_RCC_GPIOE_CLK_ENABLE()
#ifndef SPLC_STM32F1
#define CONFIG_SPK_GPIO_AF                   GPIO_AF3_TIM9 // F4 复用编号; F1 固定复用无此项
#endif

#define CONFIG_FAN0_TIM_HANDLE               htim8
#define CONFIG_FAN0_TIM                      TIM8
#define CONFIG_FAN0_PWM_CHANNEL              TIM_CHANNEL_3
#define CONFIG_FAN0_FG_CHANNEL
#define CONFIG_FAN0_FG_PULSES_PER_REV        0 //本板无 FG 测速接线(上方 FG 通道为空): 0 = 不做转速测量, 闭环回退开环

#define CONFIG_FAN1_TIM_HANDLE               htim8
#define CONFIG_FAN1_TIM                      TIM8
#define CONFIG_FAN1_PWM_CHANNEL              TIM_CHANNEL_2
#define CONFIG_FAN1_FG_CHANNEL

#define CONFIG_FAN2_TIM_HANDLE               htim8
#define CONFIG_FAN2_TIM                      TIM8
#define CONFIG_FAN2_PWM_CHANNEL              TIM_CHANNEL_1
#define CONFIG_FAN2_FG_CHANNEL

#define CONFIG_SPI2_TIM                      TIM10

#define CONFIG_EPROM_BUS_HANDLE              hspi3 //SPLC NVRAM接口定义
#define CONFIG_EPROM_BUS                     SPI3

#define CONFIG_DEBUG_UART                    huart5 //调试串口
#define CONFIG_DEBUG_UART_IRQn               UART5_IRQn //调试串口NVIC中断号
#define CONFIG_CLI_RX_QUEUE_LEN              64 //CLI 中断->任务字符队列深度
#define CONFIG_GDDC_UART                     huart3 //GDDC串口
#define CONFIG_GDDC_UART_INSTANCE            USART3 //GDDC串口中断
#define CONFIG_GDDC_UART_IRQn                USART3_IRQn //GDDC串口NVIC中断号

#define CONFIG_MBI2C_BUS                     hi2c2 //主板I2C总线
#define CONFIG_I2CMUX_BUS                    CONFIG_MBI2C_BUS //I2C MUX(PCA9546)/DAC5578 复用主板I2C总线

#define CONFIG_PMU_LTC2955                   1 //电源管理使用LTC2955(使能sPlcPMU_LTC2955)
#define CONFIG_EPROM_SPI                     1
#define CONFIG_FM25W256G_SIZE                32768 //32K FRAM(FM25W256-GTR): 256Kbit, 15-bit地址, 无RDID/设备ID寄存器
#define CONFIG_EPROM_SIZE                    CONFIG_FM25W256G_SIZE //固定容量板: 编译期容量(器件无设备ID, 上电不做RDID实测)
#define  CONFIG_AT24C64_SIZE                 8192
#define  CONFIG_AT24C128_SIZE                16384
#define  CONFIG_AT24C256_SIZE                32768 //32K*8
#define CONFIG_MB85RS2MAT_SIZE               0x40000 //256K
#define CONFIG_EPROM_WRITE_ADDR              0xA0 //
#define CONFIG_EPROM_READ_ADDR               0xA1 //
#define CONFIG_EPROM_TIMEOUT                 1000 //EPROM读写超时
#define CONFIG_EPROM_PAGE_SIZE               0x08 //EPROM 页大小
#define CONFIG_EPROM_WRITE_DELAY             0 //写入等待时间mS

// --------------------------------------------------------------------------
// EPROM 布局尺寸(与 G5 公共布局引擎口径一致; 本板为固定容量, 容量=CONFIG_EPROM_SIZE)
// 头部: MR(2B/字) + DM(2B/字) + FD(2B/字) + BK(4B/字, 片内 BKPSRAM 的 EPROM 兜底镜像)
// 尾部: LOGINFO(64B) + CONFIG(512B) + CRC组(9×4B) + GEO签名(4B)
#define CONFIG_EPROM_LAYOUT_VER              1U //布局版本: 头部/尾部尺寸或CRC排布变更必须+1
#define CONFIG_EPROM_STATIC_MAX_SIZE         CONFIG_EPROM_SIZE //静态数组定尺上界(固定容量板=自身编译期容量)
#define CONFIG_EPROM_HEAD_BYTES              ((CONFIG_MR_SIZE * 2L) + (CONFIG_DM_SIZE * 2L) + (CONFIG_FDRAM_SIZE * 2L) + (CONFIG_BKRAM_SIZE * 4L))
#define CONFIG_EPROM_FOOTER_LOGINFO_BYTES    64L
#define CONFIG_EPROM_FOOTER_CONFIG_BYTES     512L
#define CONFIG_EPROM_FOOTER_CRC_BYTES        (9L * 4L)
#define CONFIG_EPROM_FOOTER_GEO_BYTES        4L
#define CONFIG_EPROM_FOOTER_BYTES            (CONFIG_EPROM_FOOTER_LOGINFO_BYTES + CONFIG_EPROM_FOOTER_CONFIG_BYTES + \
                                                CONFIG_EPROM_FOOTER_CRC_BYTES + CONFIG_EPROM_FOOTER_GEO_BYTES)
#define CONFIG_EPROM_MIN_TREATMENT_BYTES     1024L //最小病历区: 低于此值判定容量不足
#if ((CONFIG_EPROM_HEAD_BYTES + CONFIG_EPROM_FOOTER_BYTES + CONFIG_EPROM_MIN_TREATMENT_BYTES) > CONFIG_EPROM_SIZE)
  #error "EPROM capacity insufficient: head + footer + min treatment exceeds CONFIG_EPROM_SIZE"
#endif

#define CONFIG_ADC1_CHANNEL                  16 //ADC1采集通道
#define CONFIG_ADC3_CHANNEL                  3 //ADC3采集通道
#define CONFIG_ADC_CHANNEL                   (CONFIG_ADC1_CHANNEL) //共享代码ADC采集通道数(主ADC1)
#define ADC_FILTER_ALPHA                     0.25f //0.1f：滤波极强，超平滑 0.25f：平衡响应与滤波（推荐） 0.5f：响应快，滤波弱
#define CONFIG_ADC_AVERAGE_NUM               16 //ADC平均值次数
#define CONFIG_VREF_CAL                      *(__IO uint16_t *)(0x1FFF7A2A) //校正电压源
#define CONFIG_ADC1_DMA_BUFFER_SIZE          (CONFIG_ADC1_CHANNEL * CONFIG_ADC_AVERAGE_NUM) //ADC DMA采集缓冲
#define CONFIG_ADC3_DMA_BUFFER_SIZE          (CONFIG_ADC3_CHANNEL * CONFIG_ADC_AVERAGE_NUM) //ADC DMA采集缓冲

#define CONFIG_VREF_ADC                      SPREG_ADC_59
#define CONFIG_MCU_VREF                      3300.0F
#define CONFIG_ADC_AVG_SLOPE                 2.5F
#define CONFIG_ADC_V25                       760.0F //0.76V@25D

//光纤探测阈值上限 = 12 位 ADC 满量程(SPREG_ADC_54), 板级常量不进公共代码
#define CONFIG_FIBER_DETECT_MAX                  4095

#define CONFIG_DIODE_NTC_RS                  3300L //激光器热敏电阻分压电阻值
#define CONFIG_HT0_NTC_RS                    4700L //散热器0热敏电阻分压电阻值
#define CONFIG_HT1_NTC_RS                    4700L //散热器1热敏电阻分压电阻值
#define CONFIG_HT2_NTC_RS                    4700L //散热器2热敏电阻分压电阻值
#define CONFIG_HT3_NTC_RS                    4700L //散热器3热敏电阻分压电阻值
#define CONFIG_WATER_HOT_NTC_RS              11000L //热水端热敏电阻分压电阻值
#define CONFIG_WATER_COOL_NTC_RS             11000L //冷水端热敏电阻分压电阻值
#define CONFIG_AMBIENT_NTC_RS                10000L //环境热敏电阻分压电阻值
#define CONFIG_MBAT_NTC_RS                   10000L //环境热敏电阻分压电阻值

#define CONFIG_DIODE_NTC_B                   3477.0F //激光器热敏电阻B值
#define CONFIG_HT0_NTC_B                     3477.0F //散热器0热敏电阻B值
#define CONFIG_HT1_NTC_B                     3477.0F //散热器1热敏电阻B值
#define CONFIG_HT2_NTC_B                     3477.0F //散热器2热敏电阻B值
#define CONFIG_HT3_NTC_B                     3477.0F //散热器3热敏电阻B值
#define CONFIG_MBAT_NTC_B                    3477.0F //散热器3热敏电阻B值

#define CONFIG_WATER_HOT_NTC_B               3900.0F //热水端热敏电阻B值
#define CONFIG_WATER_COOL_NTC_B              3900.0F //冷水端热敏电阻B值
#define CONFIG_AMBIENT_NTC_B                 3477.0F //环境热敏电阻B值

#define CONFIG_NTC_R25                       10000.0F //25摄氏度时电阻
#define CONFIG_NTC_VREF                      3300L //
#define CONFIG_FIBER_PD_THRESHOLD            350 //光纤插入时ADC阈值
// --------------------------------------------------------------------------
// 板级能力开关见文件头(必须在 sPlcBoardCap.h 之前给出, 避免 #47-D 重定义)。
// 本板 TEC 用片内 DAC PA4/PA5, 逻辑 DAC8(TIM9->GP8101C)置 0。
// --------------------------------------------------------------------------
//配置TEC温控(共享tempCtrLoop参数)
#define CONFIG_TEC_HT_FF_GAIN                20.0f //散热器温度前馈增益
#define CONFIG_TEC_SLEW_STEP                 200 //输出变化率限幅: 每500ms控制周期最多变化计数(0~4095)
#define CONFIG_TEC_TEMP_FILTER_ALPHA         0.5f //反馈温度一阶滤波系数(0~1), 抑制NTC噪声放大

#define HDC1080_SOFTI2C_DELAY                10 //HDC1080 I2C读写频率
// 板载 HDC1080 环境温湿度采样: 独立低优先级任务周期读取, 写 EM_HDC1080_TEMP/HUMIDITY(0.1 标度)
#define CONFIG_HDC1080_ENABLE                 1
#define CONFIG_HDC1080_BOOT_DELAY_MS          3000 //上电后等 I2C 上拉/传感器稳定再首采
#define CONFIG_HDC1080_PERIOD_MS              2000 //采样周期(HDC1080 无最小刷新限制, 环境量 2s 足够)

//液冷流量计脉冲系数: 每升对应脉冲数(传感器型号/实测待定, 暂沿用 596.0f 占位; 配套公共 sPlcFlowSensor.c)
#define CONFIG_FLOW_PULSE_PER_LITER           596.0f

// --------------------------------------------------------------------------
#define CONFIG_DAC_MAXBIT_CH0                0xFFFF //12BIT STM32
#define CONFIG_DAC_MAXBIT_CH1                0xFFFF //12BIT STM32
#define CONFIG_DAC_MAXBIT_CH2                0xFFFF //12BIT DAC8569
#define CONFIG_DAC_MAXBIT_CH3                0xFFFF //12BIT DAC8568
#define CONFIG_DAC_MAXBIT_CH4                0xFFFF //12BIT DAC8568
#define CONFIG_DAC_MAXBIT_CH5                0xFFFF //12BIT DAC8568
#define CONFIG_DAC_MAXBIT_CH6                0xFFFF //12BIT DAC8568
#define CONFIG_DAC_MAXBIT_CH7                0xFFFF //12BIT DAC

#define CONFIG_DAC_MAXBIT_CH8                0xFFF //12BIT STM32
#define CONFIG_DAC_MAXBIT_CH9                0xFFF //12BIT STM32
#define CONFIG_DAC_MAXBIT_CH10               0xFFFF //NULL
#define CONFIG_DAC_MAXBIT_CH11               0xFFFF //NULL
#define CONFIG_DAC_MAXBIT_CH12               0xFFFF //NULL
#define CONFIG_DAC_MAXBIT_CH13               0xFFFF //NULL
#define CONFIG_DAC_MAXBIT_CH14               0xFFFF //NULL
#define CONFIG_DAC_MAXBIT_CH15               0xFFFF //NULL

#define CONFIG_DAC_MAXBIT_CH16               5000 //RED
#define CONFIG_DAC_MAXBIT_CH17               5000 //GREEN

// --------------------------------------------------------------------------
// 运行期布局宏别名(实现见 sPlcPort/sPlcEprom_SPI.c): 与 G5 用法一致, 求值在调用点,
// 地址随固定容量 CONFIG_EPROM_SIZE 推算。头部 MR/DM/FD/BK 自 0 起, 病历区紧跟 BK 末址,
// 末端止于几何签名之前; 尾部 CONFIG/LOGINFO/CRC/GEO 自容量高端倒推。
#define CONFIG_EPROM_MR_START                (epromLayoutGet()->mrStart)
#define CONFIG_EPROM_MR_END                  (epromLayoutGet()->mrEnd)
#define CONFIG_EPROM_DM_START                (epromLayoutGet()->dmStart)
#define CONFIG_EPROM_DM_END                  (epromLayoutGet()->dmEnd)
#define CONFIG_EPROM_FD_START                (epromLayoutGet()->fdStart)
#define CONFIG_EPROM_FD_END                  (epromLayoutGet()->fdEnd)
#define CONFIG_EPROM_BK_START                (epromLayoutGet()->bkStart)
#define CONFIG_EPROM_BK_END                  (epromLayoutGet()->bkEnd)

//CRC校验区块: 锚定在尾部(几何签名之上), 自低向高依次排布, 各占4字节
#define CONFIG_EPROM_MR_CRC                  (epromLayoutGet()->crcMr) //4B MR NVRAM CRC32 硬件计算
#define CONFIG_EPROM_DM_CRC                  (epromLayoutGet()->crcDm) //4B DM NVRAM CRC32 硬件计算
#define CONFIG_EPROM_FD_CRC                  (epromLayoutGet()->crcFd) //4B FD NVRAM CRC32 硬件计算
#define CONFIG_EPROM_BK_CRC                  (epromLayoutGet()->crcBk) //4B BK NVRAM CRC32 硬件计算
#define CONFIG_EPROM_MCU_FW_CRC              (epromLayoutGet()->crcMcuFw) //4B MCU固件CRC32值 软件计算
#define CONFIG_EPROM_LCD_FW_CRC              (epromLayoutGet()->crcLcdFw) //4B LCD固件CRC32值 软件计算
#define CONFIG_EPROM_TREATMENT_CRC           (epromLayoutGet()->crcTreatment) //4B treatment CRC32值 硬件计算
#define CONFIG_EPROM_CFG_CRC                 (epromLayoutGet()->crcCfg) //4B deviceConfig CRC32值 硬件计算
#define CONFIG_EPROM_LOG_CRC                 (epromLayoutGet()->crcLog) //4B logInfo CRC32值 硬件计算
#define CONFIG_EPROM_GEO_SIG                 (epromLayoutGet()->geoSig) //4B 几何签名(非CRC)

//病历(治疗记录)区块: 起始紧跟BK数据区, 末端止于几何签名之前; 自动占满头部与尾部之间的全部剩余空间
#define CONFIG_EPROM_TREATMENT_START         (epromLayoutGet()->treatmentStart)
#define CONFIG_EPROM_TREATMENT_END           (epromLayoutGet()->treatmentEnd)
#define CONFIG_EPROM_TREATMENT_SIZE          (epromLayoutGet()->treatmentSize) //治疗记录区块字节数(浮动)

#define CONFIG_EPROM_CONFIG_START             (epromLayoutGet()->configStart)
#define CONFIG_EPROM_CONFIG_END               (epromLayoutGet()->configEnd)
#define CONFIG_EPROM_LOGINFO_START           (epromLayoutGet()->logInfoStart)
#define CONFIG_EPROM_LOGINFO_END             (epromLayoutGet()->logInfoEnd)
// -------------------------------------------------------------------------
#ifdef __cplusplus
}
#endif
#endif

