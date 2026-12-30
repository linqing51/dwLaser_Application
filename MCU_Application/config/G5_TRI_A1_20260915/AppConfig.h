// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#ifndef __APPCONFIG_H__
#define __APPCONFIG_H__
// 出厂标定默认值: 由台架 cal CONFIRM 打印的宏块经 tools/bake_cal.ps1 烘焙;
// 未烘焙时文件里 BOARD_CAL_PRESENT=0, 空片播种逻辑不参与编译。
#include "BoardCalib.h"
#ifdef __cplusplus
extern "C" {
#endif
//通用配置信息
// ***************************************************************************
#define CONFIG_CUSTIOM_SIZE                             32 //自定义方案数
#define CONFIG_HMI_SCHEME_NUM                           32 //每页分类方案数
#define CONFIG_SCHEME_NAME_SIZE                         ((EM_LASER_CHANNEL_SELECT - EM_LASER_SCHEME_NAME -1) * 2) //
#define CONFIG_DCHMI_DISKBUF_SIZE                       256 //显示缓冲区大小
#define CONFIG_USING_DEFAULT_SCHEME                     1 //是能预设模式
#define CONFIG_MAX_SCHEME_NAME_SIZE                     40 //方案名称长度
#define CONFIG_FIXSTRING_BUF_SIZE                       64 //固定长度字符穿
// ***************************************************************************
#define CONFIG_GDDC_UART_BAUDRATE                       115200 //LCD通信波特率(仅作上电默认/兜底, 运行值存DM_HMI_BAUD_100)
#define CONFIG_GDDC_UART_BAUDRATE_MIN                   9600UL //允许设置的最小波特率
#define CONFIG_GDDC_UART_BAUDRATE_MAX                   3000000UL //允许设置的最大波特率(USART1 APB2 84MHz 16倍过采样上限5.25M)
// ***************************************************************************
//定义逻辑激光通道使能编码
#define LASER_CHANNEL_CH0                               (1 << 0) //1470/1940/450
#define LASER_CHANNEL_CH1                               (1 << 1) //980/
#define LASER_CHANNEL_CH2                               (1 << 2) //
#define LASER_CHANNEL_CH3                               (1 << 3) //
#define LASER_CHANNEL_CH4                               (1 << 4) //
#define LASER_CHANNEL_CH5                               (1 << 5)
#define LASER_CHANNEL_CH6                               (1 << 6)
#define LASER_CHANNEL_CH7                               (1 << 7)
// ***************************************************************************
// 本分支(BOARD: G5_TRI_A1_20260915)激光通道约束注解:
 // 任意时刻只能在同一时间启用一个激光通道(1470nm / 980nm / 635nm 单选),
 // 不存在多通道同时使用的场景。治疗方案 channel 仅可能为 CH0 / CH1 / CH2 之一,
 // 组合掩码(如 CH0|CH1 / CH0|CH1|CH2)与 RAIM/GAIM 之外的取值均为非法,
 // 恢复/校验逻辑会将非法值重置为单选主通道 CH0。
 // 后续自动化分析或维护请以此为前提, 防止误判(如误认为存在组合通道方案)。
// ***************************************************************************
//定义物理激光DAC通道编码
#define LASER_DAC_CHANNEL_CH0                           (1 << 0)
#define LASER_DAC_CHANNEL_CH1                           (1 << 1)
#define LASER_DAC_CHANNEL_CH2                           (1 << 2)
#define LASER_DAC_CHANNEL_CH3                           (1 << 3)
#define LASER_DAC_CHANNEL_CH4                           (1 << 4)
#define LASER_DAC_CHANNEL_CH5                           (1 << 5)
#define LASER_DAC_CHANNEL_CH6                           (1 << 6)
#define LASER_DAC_CHANNEL_CH7                           (1 << 7)
// ***************************************************************************
//预设方案编码
#define SCHEME_PHLEBOLOGY                               0x0001
#define SCHEME_PROCTOLOGY                               0x0002
#define SCHEME_GYNECOLOGY                               0x0003
#define SCHEME_ENT                                      0x0004
#define SCHEME_NEUROSURGERY                             0x0005
#define SCHEME_DERMATOLOGY                              0x0006
#define SCHEME_LIPOSUCTION                              0x0007
#define SCHEME_DENTISTRY                                0x0008
#define SCHMEM_THERAPY                                  0x0009
#define SCHEME_ENDOLIFT                                 0x000A
#define SCHEME_CUSTIOM                                  0x0000
// ***************************************************************************
//BOOTLOAD配置
#define BOOTLOAD_LASER_VENDOR                           0x0800FFFC //激光器型号识别码
#define BOOTLOAD_BOARD_VENDOR                           0x0800FFFD //主板识别码
#define BOOTLOAD_MAIN_ADDRESS                           0x0800FFFE //主版本标识地址
#define BOOTLOAD_MINOR_ADDRESS                          0x0800FFFF //次版本标识地址
#define BOOTLOAD_GIT_VERSION_ADDRESS                    0x0800FE00 //Bootloader Git版本字符串地址
#define BOOTLOAD_GIT_VERSION_SIZE                       48 //Git版本字符串预留字节
#define STM32_UNIQUE_ID_SIZE                            12 //MCU序列号  8*12=96Bit
#define DEVID_H                                         '1' //设备ID
#define DEVID_L                                         'D' //设备ID
#define BUFFER_SIZE                                     ((uint16_t)512*32) //512的整数倍
#define BOOTLOAD_BUF_SIZE                               ((uint16_t)512*16) //Bootload 块缓冲 8KB（CCM，512的整数倍，FATFS扇区对齐）
#define CONFIG_JUMP_DELAY                               5000 //检测U盘时间
#define FATFS_ROOT                                      "0:"
#define BOOTLOAD_FILENAME                               "/bootload.bin" //引导固件
#define CONFIG_BOOTLOAD_BACKUP_FILENAME                 "/bootload.bak" //Bootload更新前备份当前引导固件
#define LOG_FIRMWARE_FILENAME                           "/log.txt" //操作记录文件
#define CFG_FIRMWARE_FILENAME                           "/las.cfg" //操作配置文件
#define LMCU_FIRMWARE_FILENAME                          "/ld_mcu.bin" //更新MCU固件地址
#define LLCD_FIRMWARE_FILENAME                          "/ld_lcd.pkg" //更新LCD固件地址
#define SAVE_EPROM_FILENAME                             "/seprom.bin" //EPROM->UDISK 储存名称
#define LOAD_EPROM_FILENAME                             "/leprom.bin" //UDISK->EPROM 恢复名称
//BOOT-06的"升级前备份原固件到U盘 + 失败回滚"已于 2026-12-23 由所有者定案移除(boot 区容量不足;
//失败后可断电重启+脚踏窗口内踩脚踏从U盘重刷兜底, boot 区不在任何擦除路径内), 故不再有 SAVE_APP_FILENAME。
#define TREATMENTLOG_FILENAME                           "/treatment_v1.csv"
//进度条到100%后在确认页停留时长(毫秒), 满后才切回操作页(导入/导出通用)
#define CONFIG_USB_DONE_HOLD_MS                         1000
//病历储存弹出提示页(GDDC_PAGE_POPUP_RECORD_SAVE, 39)显示时长(毫秒): 写盘成功后先显示姓名+编号, 满此时长再执行原导航
#define CONFIG_SAVE_POPUP_HOLD_MS                       1000
//RTC时间设置页(GDDC_PAGE_TIME_INPUT, 6)保存成功的"操作正常"提示停留时长(毫秒), 满后才回密码页
#define CONFIG_TIME_INPUT_OK_HOLD_MS                    1000
//病历领域参数: 患者姓名最大字符数(不含结束符), 改此值即改变EPROM患者行尺寸(存量病历随固件CRC清空)
#define CONFIG_TREATMENT_NAME_LEN                       18
//病历demo虚拟数据生成: 诊断打印开关(0=不打印, 1=打印), 由sPlcConfig.h迁移, 保持原生效值1
#define CONFIG_TREATMENT_DEMO_VERBOSE                   1
// ***************************************************************************
//配置密码
#define CONFIG_HMI_ADMIN_PASSWORD0                      0x3532 //管理员密码
#define CONFIG_HMI_ADMIN_PASSWORD1                      0x3038 //管理员密码
#define CONFIG_HMI_ADMIN_PASSWORD2                      0x3030 //管理员密码
#define CONFIG_HMI_ADMIN_PASSWORD3                      0x3030 //管理员密码
#define CONFIG_HMI_DEFAULT_PASSWORD0                    0x3030 //默认密码
#define CONFIG_HMI_DEFAULT_PASSWORD1                    0x3030 //默认密码
#define CONFIG_HMI_DEFAULT_PASSWORD2                    0x3030 //默认密码
#define CONFIG_HMI_DEFAULT_PASSWORD3                    0x3030 //默认密码
// ***************************************************************************
//版本配置
#define HW_VERSION                                      "LDR2P1_G5_A1_20260915_DUAL"
// ***************************************************************************
//定义电源管理
#define CONFIG_PMU_NULL
// ***************************************************************************
// PVD 欠压检测中断优先级(病历写入门控使用, 见 treatment.c)
#define CONFIG_PVD_IRQ_PREEMPT_PRIORITY                 3U
#define CONFIG_PVD_IRQ_SUB_PRIORITY                     0U
// ***************************************************************************
// 患者列表 RAM 内排序: 命中患者数不超过该值时, 批量读患者表后在 RAM 内排序(排序过程零 FRAM 回读);
// 超过则回退到 FRAM 堆排序。这是 RAM 策略阈值而非业务上限, 不限制写入, 超限仍正确工作
#define CONFIG_LIST_TREATMENT_RAM_KEYS                  256
// 患者表批量读: 单次 FRAM 事务(地址自增)连续读取的患者行数, 患者行 24B 在低端连续致密存储
#define CONFIG_LIST_TREATMENT_PATIENT_CHUNK_ROWS        16
// ***************************************************************************
//配置激光器型号
#define MODLE_JL_FC_1470_15W_200_22_1S
//#define MODLE_JL_FC_980_1470_30W_200_22_1B
// ***************************************************************************
//波长配置: 由所选激光器型号决定(纯双固件方案, 见 Doc/G5配置与双固件方案.md 第 9 章)
//  1470 单路    -> APP_CONFIG_WAVE_1470_635      + 双通道待机页(DUAL_1470_635,  屏工程页 1/9)
//  1470+980 双路 -> APP_CONFIG_WAVE_1470_980_635 + 三通道待机页(TRI_1470_980_635, 屏工程页 4/12)
//  必须写在型号宏之后: 本文件按预处理顺序生效, 写在前面会因型号尚未定义而恒取 #else
#if defined(MODLE_JL_FC_980_1470_30W_200_22_1B)
#define APP_CONFIG_WAVE_1470_980_635//APP为三波长 1470+980+635
#define GDDC_PAGE_POWERUP                               GDDC_PAGE_POWERUP_TRI_1470_980_635
#define GDDC_PAGE_STANDBY                               GDDC_PAGE_STANDBY_TRI_1470_980_635
#else
#define APP_CONFIG_WAVE_1470_635//APP为双波长 1470+650
#define GDDC_PAGE_POWERUP                               GDDC_PAGE_POWERUP_DUAL_1470_635
#define GDDC_PAGE_STANDBY                               GDDC_PAGE_STANDBY_DUAL_1470_635
#endif
//待机页实屏控件编号: 两种页型共用一套编号; TRI(1470+980) 页的实际控件号需在屏幕工程上核对
#define GDDC_PAGE_STANDBY_TEXT_PATIENT_NAME             39
#define GDDC_PAGE_STANDBY_ICON_MPKEY                    3
// ***************************************************************************
//配置无线脚踏USB接口
#define APP_CONFIG_WFSW_PORT                            hUsbHostHS
#define CONFIG_FSWITCH_USB_VID                          0x16C0
#define CONFIG_FSWITCH_USB_PID                          0x05E2
//Experimental: USB wireless foot switch custom HID class (ST USB library untouched), 1=enable, 0=disable
#define CONFIG_WFSWITCH_EXPERIMENTAL                    1
#define CONFIG_WFSWITCH_KEY_USAGE_C                     0x06 //HID keyboard usage: C
#define CONFIG_WFSWITCH_KEY_USAGE_1                     0x1E //HID keyboard usage: 1, legacy adapter
// ***************************************************************************
//定义分类方案个数
#define CONFIG_PHLEBOLOGY_SIZE                          3
#define CONFIG_PROCTOLOGY_SIZE                          6
#define CONFIG_GYNECOLOGY_SIZE                          23
#define CONFIG_ENT_SIZE                                 16
#define CONFIG_ENDOLIFT_SIZE                            11
// 神经外科/治疗方案条目数: 1470+980 三通道预设方案集比单路多(CH1=980 条目),
// 取值必须与 config/myConfig.h 同名宏一致: 两处取值不同会 #47 重定义, 且数组长度跨 TU 不一致
#if defined(APP_CONFIG_WAVE_1470_980_635)
#define CONFIG_NEUROSURGERY_SIZE                        5
#else
#define CONFIG_NEUROSURGERY_SIZE                        3
#endif
#define CONFIG_DERMATOLOGY_SIZE                         9
#define CONFIG_LIPOSUCTION_SIZE                         7
#define CONFIG_DENTISTRY_SIZE                           23
#if defined(APP_CONFIG_WAVE_1470_980_635)
#define CONFIG_THERAPY_SIZE                             8
#else
#define CONFIG_THERAPY_SIZE                             3
#endif
// ***************************************************************************
// 配置蜂鸣器
#define CONFIG_MAX_SPK_FREQ                             4500L //喇叭最高频率
#define CONFIG_MIN_SPL_FREQ                             500 //喇叭最低频率
#define CONFIG_DEFAULT_SPK_FREQ                         1100 //蜂鸣器默认频率
#define CONFIG_ACOUSITC_SPK_FREQ                        1400 //蜂鸣器变声频率
// ***************************************************************************
#define CONFIG_WAIT_HMI_DELAY_TIME                      50
#define CONFIG_WAIT_PASSWORD_DELAY_TIME                 90
#define CONFIG_UDISK_PAGE_MIN_DELAY_TIME                10 //U盘提示页面最小显示时间(单位100ms, 10=1秒), 可调
#define CONFIG_KEY_REPEAT_DELAY_TIME                    80
#define CONFIG_STANDBY_BEEM_DELAY_TIME                  20
#define CONFIG_WFSWITCH_LINK_TIMEOUT_MS                 500 //无线脚踏链路超时(0.5s 无报文只累加 gap/lost 诊断计数, 不停光也不清 press, 见 AI_RULES 0.7.3)
// ***************************************************************************
// 开机真握手配置(依据《大彩串口屏指令集V5.1》2.1 握手: 主机发"EE 04", 设备回"EE 55"表示握手成功)
// CONFIG_HMI_POWERUP_HANDSHAKE: 1=启用真握手(周期发握手命令, 收到0x55才继续, 超时按旧逻辑兜底放行);
//                              0=不启用, 沿用固定时间盲等(CONFIG_WAIT_HMI_DELAY_TIME)
#define CONFIG_HMI_POWERUP_HANDSHAKE                    1
#define CONFIG_HMI_HANDSHAKE_RETRY_TICKS                5 //握手命令重发间隔, 单位100ms(5=500ms)
#define CONFIG_HMI_HANDSHAKE_TIMEOUT_TICKS              50 //握手总超时, 单位100ms(50=5.0s); 超时后打印警告并兜底放行, 避免屏异常时卡死开机流程
// ***************************************************************************
//配置环境信息
#define CONFIG_USING_CLASSIC_PID                        0
#define CONFIG_USING_FUZZY_PID                          0
#define CONFIG_USING_SMART_PID                          0
#define CONFIG_USING_NN_PID                             1
#define CONFIG_USING_RLS_PID                            0
#define CONFIG_USING_ADRC_PID                           0
#define CONFIG_USING_MPC_PID                            0
#define CONFIG_USING_IMC_PID                            0
#define CONFIG_USING_ILC_PID                            0

#define CONFIG_LASER_A_DIODE_SET_TEMP                   280 //激光器温度设定
#define CONFIG_LASER_B_DIODE_SET_TEMP                   280 //激光器温度设定

#define CONFIG_LASER_A_DIODE_TEMP_HIGH                  400 //激光器高温极限 46.0C
#define CONFIG_LASER_A_DIODE_TEMP_LOW                   -100 //激光器低温极限 -10.0C
#define CONFIG_LASER_A_COUPLER_TEMP_HIGH                600 //耦合器高温报警
#define CONFIG_LASER_A_COUPLER_TEMP_LOW                 0 //耦合器低温报警
#define CONFIG_LASER_A_CRYST0_TEMP_HIGH                 0
#define CONFIG_LASER_A_CRYST0_TEMP_LOW                  0
#define CONFIG_LASER_A_CRYST1_TEMP_HIGH                 0
#define CONFIG_LASER_A_CRYST1_TEMP_LOW                  0

#define CONFIG_LASER_B_DIODE_TEMP_HIGH                  450 //激光器高温极限 46.0C
#define CONFIG_LASER_B_DIODE_TEMP_LOW                   0 //激光器低温极限 -25.0C
#define CONFIG_LASER_B_COUPLER_TEMP_HIGH                600 //耦合器高温报警
#define CONFIG_LASER_B_COUPLER_TEMP_LOW                 0 //耦合器低温报警
#define CONFIG_LASER_B_CRYST0_TEMP_HIGH                 0
#define CONFIG_LASER_B_CRYST0_TEMP_LOW                  0
#define CONFIG_LASER_B_CRYST1_TEMP_HIGH                 0
#define CONFIG_LASER_B_CRYST1_TEMP_LOW                  0

#define CONFIG_HT0_TEMP_HIGH                            750 //散热器0高温报警
#define CONFIG_HT1_TEMP_HIGH                            600 //散热器1高温报警
#define CONFIG_HT2_TEMP_HIGH                            600 //散热器2高温报警
#define CONFIG_HT3_TEMP_HIGH                            600 //散热器3高温报警

#define CONFIG_HWATER_TEMP_HIGH                         2000 //热水端高温报警温度
#define CONFIG_HWATER_TEMP_LOW                          -2000 //热水端低温报警温度
#define CONFIG_CWATER_TEMP_HIGH                         2000 //冷水端高温报警温度
#define CONFIG_CWATER_TEMP_LOW                          -2000 //冷水管低温报警温度
#define CONFIG_AMBIENT0_TEMP_HIGH                       2000 //环境0高温报警
#define CONFIG_AMBIENT0_TEMP_LOW                        -2000 //环境0低温报警
#define CONFIG_AMBIENT1_TEMP_HIGH                       2000 //环境1高温报警
#define CONFIG_AMBIENT1_TEMP_LOW                        -2000 //环境1低温报警
#define CONFIG_AMBIENT2_TEMP_HIGH                       2000 //环境2高温报警
#define CONFIG_AMBIENT2_TEMP_LOW                        -2000 //环境2低温报警
#define CONFIG_AMBIENT3_TEMP_HIGH                       2000 //环境3高温报警
#define CONFIG_AMBIENT3_TEMP_LOW                        -2000 //环境3低温报警

#define CONFIG_HDC1080_TEMP_HIGH                        650 //板载环境高温报警
#define CONFIG_HDC1080_TEMP_LOW                         0 //板载环境低温报警
#define CONFIG_HDC1080_HUMIDITY_HIGH                    850 //板载环境高湿度报警
#define CONFIG_HDC1080_HUMIDITY_LOW                     0 //板载环境低温报警
#define CONFIG_DHT11_TEMP_HIGH                          500 //远程环境高温报警
#define CONFIG_DHT11_TEMP_LOW                           0 //远程环境低温报警
#define CONFIG_DHT11_HUMIDITY_HIGH                      850 //远程高湿度报警标志
#define CONFIG_DHT11_HUMIDITY_LOW                       0 //远程低湿度报警标志
#define CONFIG_MCU_TEMP_HIGH                            650 //处理器高温标志
#define CONFIG_MCU_TEMP_LOW                             -200 //处理器低温标志
#define CONFIG_MBAT_TEMP_HIGH                           550 //主电池高温标志
#define CONFIG_MBAT_TEMP_LOW                            -100 //主电池低温标志

#define CONFIG_FAN_CURVE_POINTS                         10 //定义温度-转速曲线
// ***************************************************************************
// 通道存在性位图 + 变体名(双固件): 本板元件全部贴装, 差别只是"第二只 980 激光器装不装"。
// CONFIG_LASER_CH_MASK: bit0=CH0(1470) bit1=CH1(980) bit2=CH2(635), 置 1 = 该通道在本配置里存在。
// 全部"通道是否存在"的判断只读本宏, 不得用 CONFIG_MAX_LASER_POWER_CHn != 0 代替(那只能算派生结果)。
// CH3..CH7 无物理 DAC(CONFIG_DAC_MAXBIT_CHn = 0xFFFF), 不参与位图, 其上限宏保持历史值 1。
#if defined(MODLE_JL_FC_1470_15W_200_22_1S)//1470 单路: 只有 1470 + 红指示
#define CONFIG_VARIANT_NAME                             "1470-15W"
#define CONFIG_LASER_VENDOR_CODE                        0xA0U //激光器型号识别码: 烧进 bootloader 的 BOOTLOAD_LASER_VENDOR, 与 BoardConfig.h LASER_VENDOR_ENUM 同值
#define CONFIG_LASER_CH_MASK                            0x05U
#define CONFIG_MAX_LASER_POWER_CH1                      0 //通道980不在本配置(必须为 0, 与 mask bit1=0 对应)
#elif defined(MODLE_JL_FC_980_1470_30W_200_22_1B)//1470+980 双路
#define CONFIG_VARIANT_NAME                             "1470+980"
#define CONFIG_LASER_VENDOR_CODE                        0xA7U //激光器型号识别码: 烧进 bootloader 的 BOOTLOAD_LASER_VENDOR, 与 BoardConfig.h LASER_VENDOR_ENUM 同值
#define CONFIG_LASER_CH_MASK                            0x07U
#define CONFIG_MAX_LASER_POWER_CH1                      150 //通道980最大激光功率 15.0W
#else
#error "no laser model selected: define exactly one MODLE_* in AppConfig.h"
#endif

// ***************************************************************************
//配置激光参数
#define CONFIG_MAX_LASER_POWER_CH0                      150 //通道1470最大激光功率
#define CONFIG_MAX_LASER_POWER_CH2                      5 //通道635最大激光功率
#define CONFIG_MAX_LASER_POWER_CH3                      1 //通道3最大激光功率
#define CONFIG_MAX_LASER_POWER_CH4                      1 //通道4最大激光功率
#define CONFIG_MAX_LASER_POWER_CH5                      1 //通道5最大激光功率
#define CONFIG_MAX_LASER_POWER_CH6                      1 //通道6最大激光功率
#define CONFIG_MAX_LASER_POWER_CH7                      1 //通道7最大激光功率

#define CONFIG_MIN_LASER_POWER_CH0                      1 //通道1470最小激光功率
#define CONFIG_MIN_LASER_POWER_CH1                      1 //通道980最小激光功率
#define CONFIG_MIN_LASER_POWER_CH2                      1 //通道635最小激光功率
#define CONFIG_MIN_LASER_POWER_CH3                      0 //通道3最小激光功率
#define CONFIG_MIN_LASER_POWER_CH4                      0 //通道4最小激光功率
#define CONFIG_MIN_LASER_POWER_CH5                      0 //通道5最小激光功率
#define CONFIG_MIN_LASER_POWER_CH6                      0 //通道6最小激光功率
#define CONFIG_MIN_LASER_POWER_CH7                      0 //通道7最小激光功率

#define CONFIG_MAX_LASER_POWER_GAIM                     0 //绿指示激光最大功率档
#define CONFIG_MAX_LASER_POWER_RAIM                     10 //指示激光最大功率
#define CONFIG_MIN_LASER_POWER_RAIM                     0 //指示激光最小功率
#define CONFIG_MIN_LASER_POWER_GAIM                     0 //指示激光最小功率
#define CONFIG_AIM_LASER_GREEN                          0 //指示光物理通道: 0=红RAIM(DAC16), 1=绿GAIM(DAC17)
#define CONFIG_AIM_BRG_MAX                              CONFIG_MAX_LASER_POWER_RAIM //公共瞄准亮度上限(逻辑档)
#define CONFIG_AIM_BRG_MIN                              CONFIG_MIN_LASER_POWER_RAIM //公共瞄准亮度下限(逻辑档)

#define CONFIG_LASER_RAIM_OFFSET                        20
#define CONFIG_LASER_GAIM_OFFSET                        1
#define CONFIG_LASER_RAIM_GAIN                          10
#define CONFIG_LASER_GAIM_GAIN                          10

#define CONFIG_MAX_LASER_POSWIDTH                       16000
#define CONFIG_MIN_LASER_POSWIDTH                       1
#define CONFIG_MAX_LASER_NEGWIDTH                       16000
#define CONFIG_MIN_LASER_NEGWIDTH                       1
#define CONFIG_MAX_LASER_TIMES                          10 //最大可计数脉冲数
#define CONFIG_MIN_LASER_TIMES                          1 //最小可计数脉冲数
#define CONFIG_MAX_LASER_GROUP_OFF                      1000
#define CONFIG_MIN_LASER_GROUP_OFF                      10
#define CONFIG_MAX_LASER_ENERGY_INTERVAL                200
#define CONFIG_MIN_LASER_ENERGY_INTERVAL                30
#define CONFIG_STEP_LASER_ENERGY_INTERVAL               10
#define CONFIG_BEEM_ENERGY_INTERVAL_TIME                1000 //变音持续时间
// ***************************************************************************
//激光安全加固: 出光期输出窗口监测(对应 GB 9706.222-2022 201.12.4.2 / 201.13.2.101)
//本版默认不启用; 置 1 后由 sPlcPort/sPlcLaser.c 用 LASER_LPD(SPREG_ADC_55) 判定,
//判定门限按整机实测标定后再收紧。关闭时监测代码不参与编译, 无额外开销。
#define CONFIG_LASER_MON_ENABLE                         0 //0=关闭(默认) 1=启用
#define CONFIG_LASER_MON_LPD_MIN                        100 //"有光"判定门限(LPD ADC码 0~4095)
#define CONFIG_LASER_MON_LPD_ABS_MAX                    0 //绝对上限(ADC码), 0=不启用
#define CONFIG_LASER_MON_BASE_MS                        100 //基线建立窗口(会话起始)
#define CONFIG_LASER_MON_NO_LIGHT_MS                    300 //点亮但无光的累计时长门限
#define CONFIG_LASER_MON_WARN_PCT                       20 //超基线警示阈值(%)
#define CONFIG_LASER_MON_STOP_PCT                       50 //超基线停光阈值(%)
#define CONFIG_LASER_MON_OVER_MS                        50 //超差持续时长门限
#define CONFIG_LASER_MON_PERIOD_MS                      10 //采样周期
//通道DAC硬上限默认值(0x0FFF=12位满码): READY 装订时按标定表收紧到最大额定功率对应码
#define CONFIG_LASER_DAC_LIMIT_DEFAULT                  0x0FFF
//诊断页"安全屏蔽"不再有任何时长配置: 工程模式下九项屏蔽一律不设时限(AI_RULES 10.8, 2026-12-24 定案),
//非工程模式发现屏蔽立即全清, 进 READY 前九项任一为 1 直接拒绝(E62)。原 CONFIG_SERVICE_DISABLE_TIMEOUT_MIN 已删除, 勿再引入。
// ***************************************************************************
//定义指示灯亮度
#define CONFIG_BLUE_LED_MAX_DC                          100
#define CONFIG_BLUE_LED_DEFAULT_DC                      50
#define CONFIG_RED_LED_MAX_DC                           100
#define CONFIG_RED_LED_DEFAULT_DC                       50
#define CONFIG_GREEN_LED_MAX_DC                         100
#define CONFIG_GREEN_LED_DEFAULT_DC                     50
// ***************************************************************************
//定义蜂鸣器音量/频率
#define CONFIG_BEEM_MAX_VOLUME                          100 //蜂鸣器最大音量
#define CONFIG_BEEM_MAX_LIMIT                           0.7F //
#define CONFIG_BEEM_MAX_FREQ                            4500L //喇叭最高频率
#define CONFIG_BEEM_MIN_FREQ                            500 //喇叭最低频率
// ***************************************************************************
//定义屏幕亮度
#define CONFIG_LCD_MAX_DC                               100 //屏幕亮度最大值
#define CONFIG_LCD_MIN_DC                               1 //屏幕亮度最小值
// ***************************************************************************
//定义风扇转速
#define CONFIG_FAN_MAX_DC                               100
#define CONFIG_FAN_MIN_DC                               0
// ***************************************************************************
//试验性功能: 风扇 FG 测速闭环(0=关闭, 保持原开环控制; 1=启用 PI 闭环)
//启用前必须按实物风扇铭牌标定 CONFIG_FAN0_RPM_MIN/MAX 与每转脉冲数
#define CONFIG_FAN_CLOSED_LOOP                          1
//风扇 FG 每转脉冲数(4线风扇常见 2, 以实物规格为准)
#define CONFIG_FAN0_FG_PULSES_PER_REV                   2
//风扇可测转速范围(RPM), 用于把温度曲线占空比换算为目标转速
//实测: 10% 占空比约 985 RPM, 100% 占空比约 4110 RPM
#define CONFIG_FAN0_RPM_MIN                             980
#define CONFIG_FAN0_RPM_MAX                             4110
//闭环 PI 参数(单位: 占空比%/RPM 与 %/(RPM*采样))
#define CONFIG_FAN0_PI_KP                               0.02f
#define CONFIG_FAN0_PI_KI                               0.004f
//闭环转速死区(RPM), 避免测速量化误差引起占空比抖动
#define CONFIG_FAN0_RPM_DEADBAND                        50
//闭环时目标转速>0 且连续无 FG 脉冲超过该毫秒数, 判测速失效并回退开环
#define CONFIG_FAN0_TACH_TIMEOUT_MS                     5000
//风扇转速范围自动标定(fan_cal 命令): 扫描步进/每步稳定时间/已转判据/闭环下限裕量
//扫描从 0% 起按 10% 递增到 100%, 每步等转速稳定后读 FG 换算的 RPM, 结果写入 EPROM 配置区
#define CONFIG_FAN0_CAL_DUTY_STEP                       10U //扫描占空比步进(%)
#define CONFIG_FAN0_CAL_STEP_MS                         2500U //每步稳定等待(ms)
#define CONFIG_FAN0_CAL_WINDOW_MS                       1200U //每步新鲜测速窗口(ms): 只统计本档设定后的 FG 脉冲
#define CONFIG_FAN0_CAL_STOP_MS                         8000U //扫描前 0% 停转等待(ms): 风扇惯性滑行可达数秒
#define CONFIG_FAN0_CAL_RPM_START                       200U //判"风扇已转"的最小转速(RPM)
#define CONFIG_FAN0_CAL_DUTY_MARGIN                     5U //闭环占空比下限 = 启动占空比 + 该裕量(%)
// ***************************************************************************
//激光热管理风扇控制(therm_cal 标定): 在"最低噪音"占空比下把激光器管芯温度稳在设定值
//控制律 = 散热器曲线前馈 + 管芯超温助推 + TEC 制冷强度助推 + 慢速降噪修整
//参数先给预设值; therm_cal laser 成功后, EPROM(deviceConfig.therm*)里的实测值优先
#define CONFIG_THERM_CTL_ENABLE                         1 //1=启用热联动(0=回退原温度曲线+转速闭环)
#define CONFIG_THERM_MIN_DUTY                           20 //未标定时的最低噪音占空比(%)
#define CONFIG_THERM_MAX_DUTY                           100 //出光态风扇占空比上限(%)
#define CONFIG_THERM_IDLE_MAX_DUTY                      40 //非出光态(待机/页面操作)占空比上限(%): 防助推+修整把待机风扇顶到满速
//DEF-PID-016 档位->目标转速->PI 落真实占空比: 本板实物风扇 15%->20% 占空比陡跳(<=15%:1440rpm, 20%:4080rpm),
//把曲线/助推给出的"档位百分比"直接当占空比输出, 待机(低温时档位=曲线首点 20%)必然满速。
//1=按档位换目标 RPM 再由转速环落到占空比(推荐, 与 a0b2 闭环语义一致); 0=档位直出(旧行为)
#define CONFIG_THERM_FAN0_RPM_TRACK                     1
#define CONFIG_THERM_RPM_STEP_DUTY                      3 //转速环每 250ms 修正步长(%)
#define CONFIG_THERM_RPM_DEADBAND                       400 //转速死区(RPM): 必须大于"占空比-转速"的台阶(本板 15%->20% 台阶约 2640rpm)
#define CONFIG_THERM_DIODE_TOL_K10                      8 //管芯温度高于设定 +0.8K 才开始助推
#define CONFIG_THERM_DIODE_GAIN                         8 //每超 1K 增加的占空比(%), 按 0.1K 折算
#define CONFIG_THERM_DIODE_ASSIST_MAX                   40 //管芯超温助推上限(%)
#define CONFIG_THERM_TEC_START_PCT                      50 //TEC 制冷强度超过该值(%)才开始助推
#define CONFIG_THERM_TEC_GAIN                           60 //TEC 每 1% 强度折算的占空比(%), 100%->(100-50)*60/100=30%
#define CONFIG_THERM_TEC_ASSIST_MAX                     30 //TEC 强度助推上限(%)
#define CONFIG_THERM_HOLD_K10                           4 //管芯温度在设定 ±0.4K 内不修整(死区)
#define CONFIG_THERM_TRIM_UP                            2 //每个修整周期最多 +2%(降温不足)
#define CONFIG_THERM_TRIM_DOWN                          1 //每个修整周期最多 -1%(降噪, 必须比升慢)
#define CONFIG_THERM_TRIM_PERIOD_MS                     2000 //修整周期(ms)
#define CONFIG_THERM_TRIM_MIN                           (-15) //修整量下限(%)
#define CONFIG_THERM_TRIM_MAX                           25 //修整量上限(%)
#define CONFIG_THERM_TEMP_ALPHA                         3 //散热器/管芯温度一阶滤波(0..10, 3=0.3)
// therm_cal 扫描参数(激光模式全程受 CONFIG_THERM_CAL_LASER_MAX_SEC 硬上限约束)
#define CONFIG_THERM_CAL_DUTY_START                     100 //激光模式起始占空比(%)
#define CONFIG_THERM_CAL_DUTY_STEP                      10 //每档递减(%)
#define CONFIG_THERM_CAL_DUTY_MIN                       20 //扫描到该占空比为止(%), 与 fan_cal 闭环下限(启动+裕量)对齐, 不往堵转区降
#define CONFIG_THERM_CAL_SETTLE_MS                      25000 //开激光后等待热平衡(ms)
#define CONFIG_THERM_CAL_DWELL_MS                       8000 //每档停留(ms)
#define CONFIG_THERM_CAL_TEC_LIMIT_PCT                  85 //TEC 强度超过该值(%)视为制冷接近饱和, 不再降风扇
#define CONFIG_THERM_CAL_LASER_MAX_SEC                  120 //单次出光硬上限(s), 与 AI_RULES 第 23 章台架 ≤120s 一致
#define CONFIG_THERM_CAL_LASER_DAC_MAX                  1500 //激光电流 DAC 代码硬上限(0..4095)
#define CONFIG_THERM_LASER_SAFE_MARGIN_K10              10 //管芯距高温极限不足 1.0K 立即关光
// therm_cal tune 自动整定参数: 一次跑完"选最低噪音占空比 + NN-PID 阶跃整定"
#define CONFIG_THERM_CAL_TEC_TARGET_PCT                 50 //选档判据: TEC 需求不超过该值(%), 给闭环留一半调节余量
#define CONFIG_THERM_CAL_TUNE_HOLD_MS                   15000 //整定前稳态观察窗口(ms), 用来算均值与波动
#define CONFIG_THERM_CAL_TUNE_STEP_K10                  5 //阶跃幅度(0.1K): 目标下切 0.5K
#define CONFIG_THERM_CAL_TUNE_STEP_MS                   18000 //阶跃后观察窗口(ms), 覆盖建立时间与过冲
#define CONFIG_THERM_CAL_TUNE_K_MIN                     10 //整定后 K 下限(千分之一)
#define CONFIG_THERM_CAL_TUNE_K_MAX                     60 //整定后 K 上限(千分之一), 台架验证过的安全上界
#define CONFIG_THERM_CAL_TUNE_K_UP_PCT                  120 //判"响应迟缓"时的放大比例(%)
#define CONFIG_THERM_CAL_TUNE_K_DN_PCT                  80 //判"明显过冲"时的收缩比例(%)
#define CONFIG_THERM_CAL_TUNE_RIPPLE_K10                2 //稳态波动超过 0.2K 视为数据不可信, 不动 K
#define CONFIG_THERM_CAL_TUNE_COOLDOWN_MS               60000 //两段开光之间的冷却等待上限(ms)
// cal: 一键出厂标定(风扇扫描 + 热管理/PID 整定)的默认开光参数; 命令行可覆盖, 硬上限不变
#define CONFIG_CAL_DEFAULT_DAC                          CONFIG_THERM_CAL_LASER_DAC_MAX //默认开光码(1..上限)
#define CONFIG_CAL_DEFAULT_SEC                          110 //默认扫描窗口(s), 40..CONFIG_THERM_CAL_LASER_MAX_SEC
// pwr_cal: 向导式人工功率标定(台架, 必须有人守在机旁). 与 therm_cal 的区别是它要走到满码,
// 因此 DAC 上限独立成组。校准要求"等温度和功率真稳"再读数, 所以输入侧不设超时;
// 整轮是"一次开光 -> 逐点升码 -> 跑完再关光", 只用一条很宽的兜底时限防忘记关光。
#define CONFIG_PWR_CAL_DAC_MAX                          4095 //满码上限(12bit DAC); 不得用 CONFIG_DAC_MAXBIT_CHn=0xFFFF 的通道
#define CONFIG_PWR_CAL_HOLD_MS                          2000 //每点升码后等待出光/功率计稳定(ms)
#define CONFIG_PWR_CAL_LASER_MAX_SEC                    3600 //整轮连续出光兜底上限(s)=60min; 到点前 60s 预告, 到点固件自动关光
#define CONFIG_PWR_CAL_RETRY                            5 //单点输入格式/数值不合格允许重填的次数(同一码上重填, 不重新出光)
#define CONFIG_PWR_CAL_PMIN_10                          1 //实测功率下限(0.1W), 首点必须 >0 才能通过表有效性
#define CONFIG_PWR_CAL_PMAX_10                          3000 //实测功率上限(0.1W)=300.0W, 只作输入防呆, 不作功率限幅
#define CONFIG_PWR_CAL_FAN_DUTY                         100 //标定期风扇占空比(%), 取满速优先保散热
// ***************************************************************************
//独立看门狗(IWDG, 寄存器级实现见 sPlcPort/sPlcWatchdog.c, 不经 CubeMX 配置)
//是否启用只由 DM 区 DM_WATCHDOG_ENABLE 决定: 固件任何构建类型都不自动开启(无板级默认开启来源),
//开关入口仅诊断页按键 GDDC_PAGE_DIAGNOSIS_KEY_WATCHDOG
//IWDG_PR 编码: 0=/4 1=/8 2=/16 3=/32 4=/64 5=/128 6=/256
#define CONFIG_WATCHDOG_PRESCALER                       4
//重装值(12bit): 与分频共同决定窗口。PR=4(/64) + RLR=4000 => 4000*64/32000 = 8.0s(标称)
//窗口必须覆盖"主循环单轮最长耗时", 擦除/写入等长操作按分块点补喂, 不得靠加大本值掩盖
#define CONFIG_WATCHDOG_RELOAD                          4000
// ***************************************************************************
// 编译期自洽: 通道位图 bit 必须与"该通道上限 > 0"一致(只校验有物理 DAC 的 CH0..CH2)。
// bit=1 而上限=0 => 会出光却没有量程; bit=0 而上限>0 => 有量程却被封锁。
typedef char assert_ch0_present_matches_mask[(((CONFIG_LASER_CH_MASK & 0x01U) != 0U) == (CONFIG_MAX_LASER_POWER_CH0 > 0)) ? 1 : -1];
typedef char assert_ch1_present_matches_mask[(((CONFIG_LASER_CH_MASK & 0x02U) != 0U) == (CONFIG_MAX_LASER_POWER_CH1 > 0)) ? 1 : -1];
typedef char assert_ch2_present_matches_mask[(((CONFIG_LASER_CH_MASK & 0x04U) != 0U) == (CONFIG_MAX_LASER_POWER_CH2 > 0)) ? 1 : -1];
// ***************************************************************************
#ifdef __cplusplus
}
#endif

#endif


