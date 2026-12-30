// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#ifndef __APPCONFIG_H__
#define __APPCONFIG_H__
#ifdef __cplusplus
extern "C" {
#endif
//通用配置信息
// --------------------------------------------------------------------------
#define CONFIG_CUSTIOM_SIZE                        32 //自定义方案数
#define CONFIG_HMI_SCHEME_NUM                      32 //每页分类方案数
#define CONFIG_SCHEME_NAME_SIZE                    ((EM_LASER_CHANNEL_SELECT - EM_LASER_SCHEME_NAME -1) * 2) //
#define CONFIG_DCHMI_DISKBUF_SIZE                  256 //显示缓冲区大小
#define CONFIG_USING_DEFAULT_SCHEME                1 //是能预设模式
#define CONFIG_MAX_SCHEME_NAME_SIZE                40 //方案名称长度
// --------------------------------------------------------------------------
#define CONFIG_MORSECODE_SPACE_TIME                3000 //莫尔斯电码空时间
#define CONFIG_MORSECODE_LONG_TIME                 900 //莫尔斯电码长时间
#define CONFIG_MORSECODE_SHORT_TIME                300 //莫尔斯电码短时间
// --------------------------------------------------------------------------
#define CONFIG_GDDC_UART_BAUDRATE                  115200 //LCD通信波特率(仅作上电默认/兜底, 运行值存DM_HMI_BAUD_100)
#define CONFIG_GDDC_UART_BAUDRATE_MIN               9600UL //允许设置的最小波特率
#define CONFIG_GDDC_UART_BAUDRATE_MAX               3000000UL //允许设置的最大波特率(USART3 APB1 42MHz 16倍过采样上限, 保守防呆值)
// --------------------------------------------------------------------------
//定义逻辑激光通道使能编码
#define LASER_CHANNEL_CH0                          (1 << 0) //1470/1940/450
#define LASER_CHANNEL_CH1                          (1 << 1) //980/
#define LASER_CHANNEL_CH2                          (1 << 2) //
#define LASER_CHANNEL_CH3                          (1 << 3) //
#define LASER_CHANNEL_CH4                          (1 << 4) //
#define LASER_CHANNEL_CH5                          (1 << 5)
#define LASER_CHANNEL_CH6                          (1 << 6)
#define LASER_CHANNEL_CH7                          (1 << 7)
// --------------------------------------------------------------------------
//定义物理激光DAC通道编码
#define LASER_DAC_CHANNEL_CH0                      (1 << 0)
#define LASER_DAC_CHANNEL_CH1                      (1 << 1)
#define LASER_DAC_CHANNEL_CH2                      (1 << 2)
#define LASER_DAC_CHANNEL_CH3                      (1 << 3)
#define LASER_DAC_CHANNEL_CH4                      (1 << 4)
#define LASER_DAC_CHANNEL_CH5                      (1 << 5)
#define LASER_DAC_CHANNEL_CH6                      (1 << 6)
#define LASER_DAC_CHANNEL_CH7                      (1 << 7)
#define LASER_CHANNEL_RAIM                         (1 << 8) //红激光指示光635
// --------------------------------------------------------------------------
//预设方案编码
#define SCHEME_PHLEBOLOGY                          0x0001
#define SCHEME_PROCTOLOGY                          0x0002
#define SCHEME_GYNECOLOGY                          0x0003
#define SCHEME_ENT                                 0x0004
#define SCHEME_NEUROSURGERY                        0x0005
#define SCHEME_DERMATOLOGY                         0x0006
#define SCHEME_LIPOSUCTION                         0x0007
#define SCHEME_DENTISTRY                           0x0008
#define SCHMEM_THERAPY                             0x0009
#define SCHEME_ENDOLIFT                            0x000A
#define SCHEME_CUSTIOM                             0x0000
// --------------------------------------------------------------------------
//BOOTLOAD配置
//2026-12-23 版本块改为与主力板 G5 同一口径: 原为 MAIN/MINOR 各 1B @0x0800FE00/01, 次版本宏名
//拼成 BOOTLAOD_MINOR_ADDRESS 且缺 LASER/BOARD/GIT 三项, 共享的 bootLoader.c 与 APP 侧 sPlc.c /
//sPlcBoot.c / sPlcCli.c / sPlcCliPort.c 全部编译不过(BOOT-04 板级宏欠账)。
//布局(boot 区 64KB): Git 版本串 @0x0800FE00(48B); 尾 4B = 激光器型号码/主板码/主版本/次版本。
//★布局与旧固件不同, 换版后 boot 与 APP 必须成对烧写(APP 从同一组宏读版本与型号码)。
#define BOOTLOAD_LASER_VENDOR                   0x0800FFFC //激光器型号识别码(镜像尾字节)
#define BOOTLOAD_BOARD_VENDOR                   0x0800FFFD //主板识别码
#define BOOTLOAD_MAIN_ADDRESS                   0x0800FFFE //主版本标识地址
#define BOOTLOAD_MINOR_ADDRESS                  0x0800FFFF //次版本标识地址
#define BOOTLOAD_GIT_VERSION_ADDRESS            0x0800FE00 //Bootloader Git版本字符串地址
#define BOOTLOAD_GIT_VERSION_SIZE               48 //Git版本字符串预留字节
#define STM32_UNIQUE_ID_SIZE                       12 //MCU序列号  8*12=96Bit
#define DEVID_H                                      '1'//设备ID
#define DEVID_L                                      'C'//设备ID
#define BUFFER_SIZE                                ((uint16_t)512*32) //512的整数倍
#define BOOTLOAD_BUF_SIZE                          ((uint16_t)512*16) //Bootload 块缓冲 8KB（512的整数倍，FATFS扇区对齐）
#define CONFIG_JUMP_DELAY                          5000 //检测U盘时间
#define FATFS_ROOT                                   "0:"
#define BOOTLOAD_FILENAME                            "/bootload.bin"//引导固件
#define CONFIG_BOOTLOAD_BACKUP_FILENAME                 "/bootload.bak"//Bootload更新前备份当前引导固件(占位; 2026-12-23 定案已移除备份回滚机制)
#define LOG_FIRMWARE_FILENAME                        "/log.txt"//操作记录文件
#define CFG_FIRMWARE_FILENAME                        "/las.cfg"//操作配置文件
#define LMCU_FIRMWARE_FILENAME                       "/ld_mcu.bin"//更新MCU固件地址
#define LLCD_FIRMWARE_FILENAME                       "/ld_lcd.pkg"//更新LCD固件地址
#define SAVE_EPROM_FILENAME                          "/seprom.bin"//EPROM->UDISK 储存名称
#define LOAD_EPROM_FILENAME                          "/leprom.bin"//UDISK->EPROM 恢复名称
#define TREATMENTLOG_FILENAME                        "/treatment_v1.csv"//治疗记录导出文件名
// --------------------------------------------------------------------------
//配置密码
#define CONFIG_HMI_ADMIN_PASSWORD0                 0x3532 //管理员密码
#define CONFIG_HMI_ADMIN_PASSWORD1                 0x3038 //管理员密码
#define CONFIG_HMI_ADMIN_PASSWORD2                 0x3030 //管理员密码
#define CONFIG_HMI_ADMIN_PASSWORD3                 0x3030 //管理员密码
#define CONFIG_HMI_DEFAULT_PASSWORD0               0x3030 //默认密码
#define CONFIG_HMI_DEFAULT_PASSWORD1               0x3030 //默认密码
#define CONFIG_HMI_DEFAULT_PASSWORD2               0x3030 //默认密码
#define CONFIG_HMI_DEFAULT_PASSWORD3               0x3030 //默认密码
// --------------------------------------------------------------------------
//版本配置
#undef SW_VERSION
#define SW_VERSION                                   "5.0a0b0"
#define HW_VERSION                                   "CORE_M450_RASPI_2V0_450_980"
//配置波长
#define APP_CONFIG_WAVE_450_980//APP为双波长 450+980
//配置激光器型号
#define MODLE_M450_980_200_60_D275_22_VI1_GP//450nm+980nm+635nm

// PVD 欠压检测中断优先级(病历写入门控使用, 见 treatment.c)
#define CONFIG_PVD_IRQ_PREEMPT_PRIORITY                 3U
#define CONFIG_PVD_IRQ_SUB_PRIORITY                     0U

// 患者列表 RAM 内排序: 命中患者数不超过该值时, 批量读患者表后在 RAM 内排序(排序过程零 FRAM 回读);
// 超过则回退到 FRAM 堆排序。这是 RAM 策略阈值而非业务上限, 不限制写入, 超限仍正确工作
#define CONFIG_LIST_TREATMENT_RAM_KEYS                  256
// 患者表批量读: 单次 FRAM 事务(地址自增)连续读取的患者行数, 患者行 24B 在低端连续致密存储
#define CONFIG_LIST_TREATMENT_PATIENT_CHUNK_ROWS        16
// --------------------------------------------------------------------------
//配置无线脚踏USB接口
#define APP_CONFIG_WFSW_PORT                         hUsbHostFS
#define CONFIG_FSWITCH_USB_VID                     0x16C0
#define CONFIG_FSWITCH_USB_PID                     0x05E2
// --------------------------------------------------------------------------
//设置页面配置
#define GDDC_PAGE_POWERUP                            GDDC_PAGE_POWERUP_DUAL_450_980
#define GDDC_PAGE_STANDBY                            GDDC_PAGE_STANDBY_DUAL_450_980
//待机页(页面11)屏工程实际控件编号: 患者姓名=3, 脉冲模式背景图=4
#define GDDC_PAGE_STANDBY_TEXT_PATIENT_NAME        3
#define GDDC_PAGE_STANDBY_ICON_MPKEY               4
// --------------------------------------------------------------------------
//配置蜂鸣器
#define CONFIG_MAX_SPK_FREQ                        4500L //喇叭最高频率
#define CONFIG_MIN_SPL_FREQ                        500 //喇叭最低频率
#define CONFIG_DEFAULT_SPK_FREQ                    1100 //蜂鸣器默认频率
#define CONFIG_ACOUSITC_SPK_FREQ                   1400 //蜂鸣器变声频率
// --------------------------------------------------------------------------
#define CONFIG_WAIT_HMI_DELAY_TIME                 20
#define CONFIG_WAIT_PASSWORD_DELAY_TIME            90
#define CONFIG_KEY_REPEAT_DELAY_TIME               80
#define CONFIG_STANDBY_BEEM_DELAY_TIME             20
#define CONFIG_WFSWITCH_LINK_TIMEOUT_MS            500 //无线脚踏链路超时(0.5s 无报文即停光, 见 AI_RULES 0.7)

//进度条到100%后在确认页停留时长(毫秒), 满后才切回操作页(导入/导出通用)
#define CONFIG_USB_DONE_HOLD_MS                         1000
//病历储存弹出提示页显示时长(毫秒): 写盘成功后先显示姓名+编号, 满此时长再执行原导航
#define CONFIG_SAVE_POPUP_HOLD_MS                       1000
//RTC时间设置页保存成功的"操作正常"提示停留时长(毫秒), 满后才回密码页
#define CONFIG_TIME_INPUT_OK_HOLD_MS                    1000
// --------------------------------------------------------------------------
//配置环境信息
#define CONFIG_USING_CLASSIC_PID                   1
#define CONFIG_USING_FUZZY_PID                     0
#define CONFIG_USING_SMART_PID                     0

#define CONFIG_LASER_A_DIODE_SET_TEMP              120 //激光器温度设定
#define CONFIG_LASER_B_DIODE_SET_TEMP              230 //激光器温度设定

#define CONFIG_LASER_A_DIODE_TEMP_HIGH             400 //激光器高温极限 46.0C
#define CONFIG_LASER_A_DIODE_TEMP_LOW              -100 //激光器低温极限 -25.0C
#define CONFIG_LASER_A_COUPLER_TEMP_HIGH           600 //耦合器高温报警
#define CONFIG_LASER_A_COUPLER_TEMP_LOW            0 //耦合器低温报警
#define CONFIG_LASER_A_CRYST0_TEMP_HIGH            0
#define CONFIG_LASER_A_CRYST0_TEMP_LOW             0
#define CONFIG_LASER_A_CRYST1_TEMP_HIGH            0
#define CONFIG_LASER_A_CRYST1_TEMP_LOW             0

#define CONFIG_LASER_B_DIODE_TEMP_HIGH             450 //激光器高温极限 46.0C
#define CONFIG_LASER_B_DIODE_TEMP_LOW              0 //激光器低温极限 -25.0C
#define CONFIG_LASER_B_COUPLER_TEMP_HIGH           600 //耦合器高温报警
#define CONFIG_LASER_B_COUPLER_TEMP_LOW            0 //耦合器低温报警
#define CONFIG_LASER_B_CRYST0_TEMP_HIGH            0
#define CONFIG_LASER_B_CRYST0_TEMP_LOW             0
#define CONFIG_LASER_B_CRYST1_TEMP_HIGH            0
#define CONFIG_LASER_B_CRYST1_TEMP_LOW             0

#define CONFIG_HT0_TEMP_HIGH                       750 //散热器0高温报警
#define CONFIG_HT1_TEMP_HIGH                       600 //散热器1高温报警
#define CONFIG_HT2_TEMP_HIGH                       600 //散热器2高温报警
#define CONFIG_HT3_TEMP_HIGH                       600 //散热器3高温报警

#define CONFIG_HWATER_TEMP_HIGH                    2000 //热水端高温报警温度
#define CONFIG_HWATER_TEMP_LOW                     -2000 //热水端低温报警温度
#define CONFIG_CWATER_TEMP_HIGH                    2000 //冷水端高温报警温度
#define CONFIG_CWATER_TEMP_LOW                     -2000 //冷水管低温报警温度
#define CONFIG_AMBIENT0_TEMP_HIGH                  2000 //环境0高温报警
#define CONFIG_AMBIENT0_TEMP_LOW                   -2000 //环境0低温报警
#define CONFIG_AMBIENT1_TEMP_HIGH                  2000 //环境1高温报警
#define CONFIG_AMBIENT1_TEMP_LOW                   -2000 //环境1低温报警
#define CONFIG_AMBIENT2_TEMP_HIGH                  2000 //环境2高温报警
#define CONFIG_AMBIENT2_TEMP_LOW                   -2000 //环境2低温报警
#define CONFIG_AMBIENT3_TEMP_HIGH                  2000 //环境3高温报警
#define CONFIG_AMBIENT3_TEMP_LOW                   -2000 //环境3低温报警

#define CONFIG_HDC1080_HUMIDITY_HIGH               9999
#define CONFIG_HDC1080_HUMIDITY_HIGH               9999
#define CONFIG_HDC1080_HUMIDITY_LOW                -9999
#define CONFIG_HDC1080_HUMIDITY_LOW                -9999

#define CONFIG_HDC1080_TEMP_HIGH                   9999
#define CONFIG_HDC1080_TEMP_LOW                    -9999

#define CONFIG_DHT11_HUMIDITY_HIGH                 9999
#define CONFIG_DHT11_HUMIDITY_LOW                  -9999

#define CONFIG_DHT11_TEMP_HIGH                     9999
#define CONFIG_DHT11_TEMP_LOW                      -9999

#define CONFIG_MCU_TEMP_HIGH                       650 //处理器高温标志
#define CONFIG_MCU_TEMP_LOW                        -200 //处理器低温标志
#define CONFIG_MBAT_TEMP_HIGH                      550 //主电池高温标志
#define CONFIG_MBAT_TEMP_LOW                       -100 //主电池低温标志

#define CONFIG_FAN_CURVE_POINTS                    10 //定义温度-转速曲线

// 通道存在性位图(见 AI_RULES.md 13.1): 本板“通道↔波长”归属尚未经硬件核实(型号名写 450+980+635,
// 注释写 CH0=1470/CH1=1940, 两者矛盾, 待所有者裁定)。此处按现有 CONFIG_MAX_LASER_POWER_CHn > 0
// 的事实推导为 0x07, 行为与引入位图之前逐字等价; 裁定后必须改为经核实的显式值。
#define CONFIG_LASER_CH_MASK                       0x07U
//配置激光参数
#define CONFIG_MAX_LASER_POWER_CH0                 70 //通道1470最大激光功率
#define CONFIG_MAX_LASER_POWER_CH1                 150 //通道1940最大激光功率
#define CONFIG_MAX_LASER_POWER_CH2                 5 //通道2最大激光功率
#define CONFIG_MAX_LASER_POWER_CH3                 0 //通道3最大激光功率
#define CONFIG_MAX_LASER_POWER_CH4                 0 //通道4最大激光功率
#define CONFIG_MAX_LASER_POWER_CH5                 0 //通道5最大激光功率
#define CONFIG_MAX_LASER_POWER_CH6                 0 //通道6最大激光功率
#define CONFIG_MAX_LASER_POWER_CH7                 0 //通道7最大激光功率

#define CONFIG_MIN_LASER_POWER_CH0                 1 //通道1470最小激光功率
#define CONFIG_MIN_LASER_POWER_CH1                 1 //通道1940最小激光功率
#define CONFIG_MIN_LASER_POWER_CH2                 1 //通道2最小激光功率
#define CONFIG_MIN_LASER_POWER_CH3                 1 //通道3最小激光功率
#define CONFIG_MIN_LASER_POWER_CH4                 1 //通道4最小激光功率
#define CONFIG_MIN_LASER_POWER_CH5                 1 //通道5最小激光功率
#define CONFIG_MIN_LASER_POWER_CH6                 1 //通道6最小激光功率
#define CONFIG_MIN_LASER_POWER_CH7                 1 //通道7最小激光功率

#define CONFIG_MAX_LASER_POWER_GAIM                10 //绿指示激光最大功率档
#define CONFIG_MAX_LASER_POWER_RAIM                0 //红指示光本板无物理通道

#define CONFIG_MIN_LASER_POWER_RAIM                0 //指示激光最小功率
#define CONFIG_MIN_LASER_POWER_GAIM                0 //指示激光最小功率
#define CONFIG_AIM_LASER_GREEN                     1 //指示光物理通道: 0=红RAIM(DAC16), 1=绿GAIM(DAC17)
#define CONFIG_AIM_BRG_MAX                         CONFIG_MAX_LASER_POWER_GAIM //公共瞄准亮度上限(逻辑档)
#define CONFIG_AIM_BRG_MIN                         CONFIG_MIN_LASER_POWER_GAIM //公共瞄准亮度下限(逻辑档)

#define CONFIG_LASER_RAIM_OFFSET                   200
#define CONFIG_LASER_GAIM_OFFSET                   200
#define CONFIG_LASER_RAIM_DEFAULT_GAIN             100
#define CONFIG_LASER_GAIM_DEFAULT_GAIN             100
//指示光增益系数(诊断页可再标定, 初值参照 G5 板级常量)
#define CONFIG_LASER_RAIM_GAIN                      10
#define CONFIG_LASER_GAIM_GAIN                      10

#define CONFIG_MAX_LASER_POSWIDTH                  16000
#define CONFIG_MIN_LASER_POSWIDTH                  1
#define CONFIG_MAX_LASER_NEGWIDTH                  16000
#define CONFIG_MIN_LASER_NEGWIDTH                  1
#define CONFIG_MAX_LASER_TIMES                     10 //最大可计数脉冲数
#define CONFIG_MIN_LASER_TIMES                     1 //最小可计数脉冲数
#define CONFIG_MAX_LASER_GROUP_OFF                 1000
#define CONFIG_MIN_LASER_GROUP_OFF                 10
#define CONFIG_MAX_LASER_ENERGY_INTERVAL           200
#define CONFIG_MIN_LASER_ENERGY_INTERVAL           30
#define CONFIG_STEP_LASER_ENERGY_INTERVAL          10
#define CONFIG_BEEM_ENERGY_INTERVAL_TIME           1000 //变音持续时间

//实测功率上限(0.1W): 只作标定输入防呆, 不作功率限幅(限幅由标定表与通道上限决定)
#define CONFIG_PWR_CAL_PMAX_10                      3000
//诊断页"安全屏蔽"不再有任何时长配置: 工程模式下九项屏蔽一律不设时限(AI_RULES 10.8, 2026-12-24 定案),
//非工程模式发现屏蔽立即全清, 进 READY 前九项任一为 1 直接拒绝(E62)。原 CONFIG_SERVICE_DISABLE_TIMEOUT_MIN 已删除, 勿再引入。

//定义指示灯亮度
#define CONFIG_BLUE_LED_MAX_DC                     100
#define CONFIG_BLUE_LED_DEFAULT_DC                 25
#define CONFIG_RED_LED_MAX_DC                      100
#define CONFIG_RED_LED_DEFAULT_DC                  25
#define CONFIG_GREEN_LED_MAX_DC                    100
#define CONFIG_GREEN_LED_DEFAULT_DC                25

//定义蜂鸣器音量/频率
#define CONFIG_BEEM_MAX_VOLUME                     100 //蜂鸣器最大音量
#define CONFIG_BEEM_MAX_LIMIT                      0.7F //
#define CONFIG_BEEM_MAX_FREQ                       4500L //喇叭最高频率
#define CONFIG_BEEM_MIN_FREQ                       500 //喇叭最低频率

//定义屏幕亮度
#define CONFIG_LCD_MAX_DC                          100 //屏幕亮度最大值
#define CONFIG_LCD_MIN_DC                          1 //屏幕亮度最小值

//定义风扇转速
#define CONFIG_FAN_MAX_DC                          100
#define CONFIG_FAN_MIN_DC                          0

// --------------------------------------------------------------------------
//独立看门狗(IWDG, 寄存器级实现见 sPlcPort/sPlcWatchdog.c, 不经 CubeMX 配置)
//是否启用只由 DM 区 DM_WATCHDOG_ENABLE 决定: 固件任何构建类型都不自动开启(无板级默认开启来源),
//开关入口仅诊断页按键 GDDC_PAGE_DIAGNOSIS_KEY_WATCHDOG
//IWDG_PR 编码: 0=/4 1=/8 2=/16 3=/32 4=/64 5=/128 6=/256
#define CONFIG_WATCHDOG_PRESCALER                       4
//重装值(12bit): 与分频共同决定窗口。PR=4(/64) + RLR=4000 => 4000*64/32000 = 8.0s(标称)
//窗口必须覆盖"主循环单轮最长耗时", 擦除/写入等长操作按分块点补喂, 不得靠加大本值掩盖
#define CONFIG_WATCHDOG_RELOAD                          4000
// --------------------------------------------------------------------------
// 病历领域参数: 患者姓名最大字符数(不含结束符)
// 来源: 2026-12-11 与 G5_TRI_A1_20260915/AppConfig.h 同名定义对齐(值 18)。
//       MainApp/treatment.h 的 name[] 用 TREATMENT_NAME_SIZE=(本值+1), 改此值即改变
//       EPROM 患者行尺寸(存量病历随固件 CRC 清空)
#define CONFIG_TREATMENT_NAME_LEN                  18
// --------------------------------------------------------------------------
#ifdef __cplusplus
}
#endif
#endif

