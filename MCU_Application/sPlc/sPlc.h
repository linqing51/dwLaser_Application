// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------

#ifndef __SPLC_H__
#define __SPLC_H__
// ***************************************************************************
#include "compiler.h"
// ***************************************************************************
//stm32
// 自动识别 MCU 系列: 依据 Keil 工程全局芯片宏(STM32F103xE/STM32F407xx 等)。
 // 命中 F1 系列任一型号时包含 F1 HAL, 否则默认 F4, 现有 F4 工程无需改动。
#if defined(STM32F100x4) || defined(STM32F100x6) || defined(STM32F100x8)  || \
    defined(STM32F100xB) || defined(STM32F100xC) || defined(STM32F100xD)  || \
    defined(STM32F100xE) || defined(STM32F101x6) || defined(STM32F101xB)  || \
    defined(STM32F101x8) || defined(STM32F101xC) || defined(STM32F101xD)  || \
    defined(STM32F101xE) || defined(STM32F101xG) || defined(STM32F102x6)  || \
    defined(STM32F102xB) || defined(STM32F102x8) || defined(STM32F103x5)  || \
    defined(STM32F103x6) || defined(STM32F103x8) || defined(STM32F103xB)  || \
    defined(STM32F103xC) || defined(STM32F103xD) || defined(STM32F103xE)  || \
    defined(STM32F103xG) || defined(STM32F105xC) || defined(STM32F107xC)
  #include "stm32f1xx_hal.h"
  #include "stm32f1xx_hal_tim.h"
  #define SPLC_STM32F1                       1 // F1 系列统一标识, 供 GPIO 等差异条件编译
#else
  #include "stm32f4xx_hal.h"
  #include "stm32f4xx_hal_tim.h"
#endif
// ***************************************************************************
//cdev
#include "math.h"
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <limits.h>
#include "stdbool.h"
#include "stdint.h"
#include "string.h"
// ***************************************************************************
//lib
#include "..\config\myConfig.h"
// 通道存在性位图兜底(见 AI_RULES.md 13.1 与 Doc/G5配置与双固件方案.md):
// 老板(非 G5)未显式声明时, 按"该通道上限 > 0 即存在"推导, 与引入位图之前的行为逐字等价。
// 兜底只保证其它板零改动编过, 不作为语义依据; 新板/新型号必须在板级 AppConfig.h 显式定义。
#ifndef CONFIG_LASER_CH_MASK
#define CONFIG_LASER_CH_MASK                 ((uint16_t)( \
        (((CONFIG_MAX_LASER_POWER_CH0) > 0) ? 0x01U : 0x00U) | \
        (((CONFIG_MAX_LASER_POWER_CH1) > 0) ? 0x02U : 0x00U) | \
        (((CONFIG_MAX_LASER_POWER_CH2) > 0) ? 0x04U : 0x00U) | \
        (((CONFIG_MAX_LASER_POWER_CH3) > 0) ? 0x08U : 0x00U) | \
        (((CONFIG_MAX_LASER_POWER_CH4) > 0) ? 0x10U : 0x00U) | \
        (((CONFIG_MAX_LASER_POWER_CH5) > 0) ? 0x20U : 0x00U) | \
        (((CONFIG_MAX_LASER_POWER_CH6) > 0) ? 0x40U : 0x00U) | \
        (((CONFIG_MAX_LASER_POWER_CH7) > 0) ? 0x80U : 0x00U)))
#endif
#ifndef CONFIG_VARIANT_NAME
#define CONFIG_VARIANT_NAME                             "default"
#endif
#include "sPlcEprom.h"
#include "libcrc.h"
#include "libdbg.h"
#include "libcpu.h"
#include "flash_if.h"
#include "minicsv.h"
#include "treatment.h"
// ***************************************************************************
#include "classic_pid.h"
// ***************************************************************************
//usb
#include "usbh_msc.h"
#include "usb_host.h"
#include "usbh_core.h"
// ***************************************************************************
//fatfs
#include "ff.h"
#include "ff_gen_drv.h"
#include "flash_if.h"
// ***************************************************************************
#ifdef __cplusplus
extern "C" {
#endif
// ***************************************************************************
#define BEEM_MODE_0                          0x10 //连续模式
#define BEEM_MODE_1                          0x11 //声光同步
#define BEEM_MODE_2                          0x12 //激光发射固定间隔
#define BEEM_MODE_3                          0x13 //异常报警
#define BEEM_MODE_4                          0x14 //激光发射固定间隔+提示音
#define BEEM_MODE_5                          0x15
// ***************************************************************************
#define LASER_MODE_CW                        0x01 //连续模式
#define LASER_MODE_MP                        0x02 //多脉冲模式
#define DEVICE_CFG_FAN_CAL_MAGIC             0xFA5CU //风扇0转速标定有效标志, 未标定时保持 0
#define DEVICE_CFG_THERM_CAL_MAGIC           0x7EA5U //激光热管理标定有效标志(最低噪音占空比等), 未标定为 0
#define DEVICE_CFG_THERM_PID_MAGIC           0x7EA6U //激光温控 NN-PID 自动整定有效标志, 未整定为 0
// ***************************************************************************


typedef struct{
  uint16_t calibrationPwr0[20];//通道0功率校正表
  uint16_t calibrationPwr1[20];//通道1功率校正表
  uint16_t calibrationPwr2[20];//通道2功率校正表
  uint16_t calibrationPwr3[20];//通道3功率校正表
  uint16_t calibrationPwr4[20];//通道4功率校正表
  uint16_t calibrationPwr5[20];//通道5功率校正表
  uint16_t calibrationPwr6[20];//通道6功率校正表
  uint16_t calibrationPwr7[20];//通道7功率校正表
  char serialNumber[16];//序列号
  int16_t mfg_year;//生产年
  int16_t mfg_month;//生产月
  int16_t mfg_day;//生产日
  int8_t redLedDc;//红灯亮度
  int8_t greenLedDc;//绿灯亮度
  int8_t blueLedDc;//蓝灯亮度
  int8_t redAimGain;//红指示光增益
  int8_t redAimOffset;//红指示光偏移
  int8_t redLaserDecay;//红激光衰减系数
  int8_t greenAimGain;//绿指示光增益
  int8_t greenAimOffset;//绿指示光偏移
  int16_t greenLaserDecay;//绿激光衰减系数
  int16_t fiberDetect;//光纤探测阈值
  int16_t laserDiodeA_Temp;//激光器A设置温度
  int16_t laserDiodeB_Temp;//激光器B设置温度
  char normalOpenInterLock;
  uint16_t fan0CalMagic;//风扇0转速标定有效标志: 等于 DEVICE_CFG_FAN_CAL_MAGIC 才使用
  uint8_t fan0StartDuty;//实测最小可靠启动占空比(%, fan_cal 扫描得到)
  uint8_t fan0MinRunDuty;//闭环占空比下限(%) = 启动占空比 + 裕量
  uint16_t fan0RpmStart;//fan0MinRunDuty 对应的实测转速(RPM)
  uint16_t fan0RpmMax;//100% 占空比对应的实测转速(RPM)
  uint16_t thermCalMagic;//激光热管理标定有效标志: 等于 DEVICE_CFG_THERM_CAL_MAGIC 才使用
  uint8_t thermMinDuty;//标定得到的最低噪音占空比(%, 在该激光功率下仍能稳住管芯温度)
  uint8_t thermCalTecPct;//标定稳态时的 TEC 制冷强度(%, 0..100)
  uint16_t thermCalLaserDac;//标定用的激光电流 DAC 代码
  int16_t thermCalDiodeTempK10;//标定稳态的管芯温度(0.1℃)
  uint16_t thermCalFlags;//标定位图: bit0=激光模式标定, bit1=NN-PID 自动整定
  uint16_t thermPidMagic;//NN-PID 整定有效标志: 等于 DEVICE_CFG_THERM_PID_MAGIC 才使用
  uint16_t thermPidKMilli;//整定后的神经元增益 K(千分之一)
  uint16_t thermPidEta1Milli;//整定后的 e->u 学习率 eta1(千分之一)
  uint16_t thermPidEta2Milli;//整定后的 de->u 学习率 eta2(千分之一)
  uint16_t thermPidEta3Milli;//整定后的 Σe->u 学习率 eta3(千分之一)
  uint16_t thermPidDeadbandMilli;//整定后的学习死区(千分之一 K)
  uint16_t thermReserved0;//对齐预留(保持配置区 CRC 覆盖 4 字节整倍数)
}deviceConfig_t;

typedef struct{
  uint32_t powerUpCycle;//开机次数
  uint32_t runTime;//运行累计时间 单位分钟
  int16_t laserMaxPhotoDiode;//激光器最大功率
  int16_t mucMaxTemper;//处理器最高温度
}deviceLogInfo_t;

// ***************************************************************************
extern deviceConfig_t deviceConfig;
extern deviceLogInfo_t deviceLogInfo;
extern uint32_t UniqueId[3];//处理器序列号
// ***************************************************************************
extern int16_t NVRAM0[CONFIG_NVRAM_SIZE];//掉电保持寄存器 当前 包含存档寄存器
extern int16_t NVRAM1[CONFIG_NVRAM_SIZE];//掉电保持寄存器 上一次
extern int16_t FDRAM0[CONFIG_FDRAM_SIZE], FDRAM1[CONFIG_FDRAM_SIZE];//存档寄存器
extern int16_t BKRAM0[CONFIG_BKRAM_SIZE], BKRAM1[CONFIG_BKRAM_SIZE];//真掉电存储寄存器(BKSRAM起始/中间各2K字节)
extern uint16_t TimerCounter_10mS;//10毫秒
extern uint16_t TimerCounter_100mS;//100毫秒
extern uint16_t TimerCounter_200mS;//200毫秒
extern uint16_t TimerCounter_250mS;//250毫秒
extern uint16_t TimerCounter_500mS;//500毫秒
extern uint16_t TimerCounter_1000mS;//1秒
extern uint16_t TimerCounter_60000mS;//1分钟
extern uint8_t TD_10MS_SP;
extern uint8_t TD_100MS_SP;
extern uint8_t TD_200MS_SP;
extern uint8_t TD_250MS_SP;
extern uint8_t TD_500MS_SP;
extern uint8_t TD_1000MS_SP;
extern uint8_t TD_60000MS_SP;
extern uint32_t sPlcTick;
extern uint32_t BootloadCrc, ApplicationCrc;
// ***************************************************************************
extern int8_t LaserTimer_Mode;
extern int16_t LaserTimer_TCounter;
extern int16_t LaserTimer_TMate;
extern int16_t LaserTimer_TOvertime;
extern int16_t LaserTimer_PCounter;
extern int16_t LaserTimer_PMate;
extern int16_t LaserTimer_POvertime;
extern int16_t LaserTimer_ReleaseTime;
extern int16_t LaserTimer_ReleaseCounter;
extern int8_t LaserFlag_Emiting;//激光发射中标志
// ***************************************************************************
extern void sPlcInit(void);//软逻辑初始化
extern void sPlcProcessStart(void);//sPLC轮询起始
extern void sPlcProcessEnd(void);//sPLC轮询结束
// ***************************************************************************
// 扫描周期统计: 由 sPlcProcessStart/End 自动更新, 只读, 供 mon 显示
typedef struct{
  uint32_t scanLastUs;//最近一次扫描耗时(us), 含 dcHmiLoop 等主循环内全部业务
  uint32_t scanMinUs;//最小值(自上次清零起)
  uint32_t scanMaxUs;//最大值
  uint32_t scanAvgUs;//指数平均(新值权重 1/8)
  uint32_t periodLastUs;//相邻两次扫描起始的间隔(us), 名义 1000us(vTaskDelay(1))
  uint32_t periodMinUs;
  uint32_t periodMaxUs;
  uint32_t periodAvgUs;
  uint32_t overrunCount;//扫描耗时 > 1000us 的次数
  uint32_t scanTotal;//累计扫描次数
  uint8_t  valid;//1=DWT 可用, 统计有效; 0=该内核无 CYCCNT
}sPlcScanStat_t;
extern const sPlcScanStat_t *sPlcScanStatGet(void);//取统计快照(只读指针)
extern void sPlcScanStatClear(void);//清零最小/最大/均值/超时计数(累计扫描次数保留)
extern void sPlcPortProcess(void);//sPLC平台程序
extern void sPlcAssertCoilAddress(uint16_t adr);
extern void sPlcAssertRegisterAddress(uint16_t adr);
// ***************************************************************************
extern void sPlcIsrDisable(void);
extern void sPlcIsrEnable(void);
extern void sPlcSpeakerFreq(int16_t freq);//设置喇叭频率
extern void sPlcSpeakerVolume(int16_t volume);//设置喇叭音量
extern void sPlcSpeakerEnable(void);//打开喇叭数据流
extern void sPlcSpeakerDisable(void);//关闭喇叭数据流
extern void sPlcSpeakerInit(void);//喇叭初始化
extern void sPlcNvramUpdate(void);//更新NVRAM->EPROM
extern void sPlcNvramLoad(void);
extern void sPlcNvramSave(void);
extern uint32_t sPlcCrc32Calc(uint32_t *pBuffer, uint32_t BufferLength);//EPROM CRC32计算(纯软件实现, 不碰CRC外设: CRC硬件模块已移除, 无hcrc参数; 可重入, 可多任务并发)
extern uint8_t sPlcNvramClear(void);//清除NVRAM数据, 返回1=成功
extern void sPlcFdramLoad(void);
extern void sPlcFdramSave(void);
extern uint8_t sPlcFdramClear(void);
#ifdef CONFIG_BKRAM_SIZE
extern void sPlcBkramLoad(void);//从EPROM中载入BK(映射BKSRAM)
extern void sPlcBkramSave(void);//BKSRAM->EPROM 强制保存
extern void sPlcBkramClear(void);//清除BK数据(含EPROM BK区)
#endif
extern uint8_t sPlcDeviceConfigClear(void);
extern void sPlcDeviceLogClear(void);
extern void mucReboot(void);//软件复位
extern void resetInit(void);
extern void SystemClock_Reset(void);//复位系统时钟
extern void setRedLaserPwm(int16_t pwm);//设置红激光占空比
extern void setGreenLaserPwm(int16_t pwm);//设置绿激光占空比
extern void setPower_635(int16_t pwr);//设置红激光功率
extern void morseCodeDiag(uint8_t diag);//诊断码
extern void saveDeviceConfig(void);//将配置写入EPROM
extern void loadDeviceConfig(void);//从EPROM载入配置文件
extern void saveCalibrationTable(uint8_t channel);//储存选定通道的功率校准表
extern uint32_t getOriginBootloadCrc(void);//计算MCU Bootload CRC32
extern uint32_t getOriginAppCrc(void);//计算MCU App CRC32
extern uint8_t updateBootloadReq(void);//更新BOOTLOAD请求
extern void confirmBootloadUpdate(void);//执行Bootload更新
extern void exitBootloadUpdate(void);//退出Bootload更新
// ***************************************************************************
extern void RtcInitTimeDefault(void);
extern void RtcCheckAndInit(void);//RTC掉电检测与防锁死初始化(含BKSRAM使能)
extern void RtcGetNowTime(uint8_t *year,uint8_t *mon,uint8_t *day, uint8_t *hour,uint8_t *min,uint8_t *sec);
extern void RtcSetTime(uint8_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t min, uint8_t sec);
extern void RtcGetDateTime(uint16_t *year, uint8_t *mon, uint8_t *day, uint8_t *hour, uint8_t *min, uint8_t *sec);//获取当前时间 常规自然输入(year完整4位数)
extern uint8_t RtcSetDateTime(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t min, uint8_t sec);//设置当前时间 常规自然输入,成功返回1
extern void RtcSetYear(uint8_t tmp);
extern void RtcSetMonth(uint8_t tmp);
extern void RtcSetDate(uint8_t tmp);
extern void RtcSetHours(uint8_t tmp);
extern void RtcSetMinutes(uint8_t tmp);
extern void RtcSetSeconds(uint8_t tmp);
// RTC 时钟源兜底(2026-12-25): LSE(32.768kHz)起不来时降级 LSI, 整机照常启动治疗
extern uint8_t RtcClockRememberedLsi(void);//备份域是否记住"上一轮 LSE 起不来"(有电池时有效)
extern void RtcClockMarkLseOk(void);//LSE 起振成功: 清降级记忆, 回到 32768Hz
extern void RtcClockMarkLseFailed(void);//LSE 起振失败: 本次降级 LSI 并写入备份域记忆
extern void RtcClockPersistState(void);//换源会复位备份域, 把当前降级记忆补写回去
extern void RtcClockForgetLseFailure(void);//清除"LSE 坏"记忆(换晶振后, 下次上电重试 LSE)
extern void RtcClockForceReselect(void);//强制下次上电完整重初始化 RTC(清魔法字+降级记忆, 时间回构建时刻)
extern void RtcClockAdoptSource(uint8_t isLsi);//已在走时: 按硬件实际源同步状态, 不动 BDCR
extern uint8_t RtcClockDegraded(void);//1=RTC 走 LSI 或已停走(待机页提示 E66)
extern void RtcClockSetHwReady(uint8_t ok);//RTC 外设是否真的能走时(0=时间功能失效)
extern uint8_t RtcClockHwReady(void);
extern uint8_t RtcClockIsLsi(void);//1=RTC 走 LSI, 0=走 LSE
extern const char *RtcClockSourceName(void);//"LSE"/"LSI"/"STOP"
extern void RtcMarkBackupLostAtBoot(void);//标记本次上电检测到RTC电池掉电
extern uint8_t RtcBackupLostAtBoot(void);//查询本次上电是否RTC电池掉电(1=掉电, 0=未掉电)
extern void RtcGetBuildDateTime(uint16_t *year, uint8_t *month, uint8_t *day, uint8_t *hour, uint8_t *minute);//取固件构建时刻
extern uint8_t RtcSetUserDateTime(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute);//用户输入时间: 1成功, 2早于固件构建时刻, 0日期/时间非法或写入失败
// ***************************************************************************
extern void REBOOT(void) ;//复位
extern void ORG(uint16_t A) ;//程序起点(母线标记, 无内部状态)
//位指令
extern void OUT(uint16_t A) ;//线圈输出(能流为真时置位)
extern void SSET(uint16_t A);//线圈置位
extern void RRES(uint16_t A);//线圈复位
extern void FLIP(uint16_t A) ;//翻转
extern uint8_t LD(uint16_t A) ;//载入
extern uint8_t LDB(uint16_t A) ;//方向载入
extern uint8_t LDP(uint16_t A) ;//脉冲上升沿
extern uint8_t LDN(uint16_t A) ;//脉冲下降沿
//计时器指令
extern void T10MS(uint8_t A, uint8_t start, uint16_t value) ;//10mS计时器启动
extern void T100MS(uint8_t A, uint8_t start, uint16_t value) ;//100mS计时器启动
//运算指令
extern void CLR(uint16_t A) ;//寄存器清零
extern void CLRD(uint16_t A) ;//32位寄存器清零
extern void MOV(uint16_t dist, uint16_t src) ;//16位寄存器传输
extern void MOVD(uint16_t dist, uint16_t src) ;//32位寄存器传输
extern void SWAP(uint16_t dist, uint16_t src) ;//交换A的高低字节
extern void ABS16(uint16_t dist, uint16_t src) ;//16位数球绝对值
extern void ABS32(uint16_t dist, uint16_t src) ;//32位数求绝对值
extern void SMIN16(uint16_t index, uint16_t length, uint16_t min) ;//16位有符号数组找最小值
extern void SMAX16(uint16_t index, uint16_t length, uint16_t max) ;//16位有符号数组找最大值
extern void UMIN16(uint16_t index, uint16_t length, uint16_t min) ;//16位无符号数组找最小值
extern void UMAX16(uint16_t index, uint16_t length, uint16_t max) ;//16位无符号数组找最大值
extern void SUM16(uint16_t index, uint16_t length, uint16_t sum) ;//16BIT数求和->32BIT
extern void MULT32(uint16_t Sa, uint16_t Sb, uint16_t D) ;//16*16->32非饱和乘法 D = Sa * Sb
extern void MULTS16(uint16_t Sa, uint16_t Sb, uint16_t D) ;//16*16->16饱和乘法 D = Sa * Sb
extern void MULT16(uint16_t Sa, uint16_t Sb, uint16_t D) ;//16*16->16非饱和乘法 D = Sa * Sb
extern void SUB32(uint16_t Sa, uint16_t Sb, uint16_t D) ;//32位非饱和减法 D = Sa - Sb
extern void SUBS16(uint16_t Sa, uint16_t Sb, uint16_t D) ;//16位饱和减法 D = Sa - Sb
extern void SUB16(uint16_t Sa, uint16_t Sb, uint16_t D) ;//16位非饱和减法 D = Sa - Sb
extern void ADD32(uint16_t Sa, uint16_t Sb, uint16_t D) ;//32位非饱加法 D = Sa + Sb
extern void ADDS32(uint16_t Sa, uint16_t Sb, uint16_t D) ;//32位饱和加法 D = Sa + Sb
extern void ADDS32D(uint16_t Sa, uint16_t Sb, uint16_t D) ;//32位饱和加法 D(32) = Sa(32) + Sb(16)
extern void ADDS16(uint16_t Sa, uint16_t Sb, uint16_t D) ;//16位饱和加法 D = Sa + Sb
extern void ADD16(uint16_t Sa, uint16_t Sb, uint16_t D) ;//16位非饱和加法 D = Sa + Sb
extern void ADD1(uint16_t Sa) ;//16位非饱和自加
extern void ADDS1(uint16_t Sa) ;//16位饱和自加
extern void DEC1(uint16_t Sa) ;//16位非饱和自减
extern void DECS1(uint16_t Sa) ;//16位饱和自减
extern void ADL1(uint16_t Sa) ;//32位非饱和自加
extern void ADLS1(uint16_t Sa) ;//32位饱和自加
extern void DEL1(uint16_t Sa) ;//32位非饱和自减
extern void DELS1(uint16_t Sa) ;//32位饱和自减
extern void TNTLC(uint16_t dist, uint16_t src, float ntc_rs, float ntc_b);//CODE转换为环境温度 下电阻
extern void TNTUC(uint16_t dist, uint16_t src, float ntc_rs, float ntc_b);//CODE转换为环境温度 上电阻
extern void TENV(uint16_t dist, uint16_t src);//CODE转换为NTC测量温度温度
extern void BCPY(uint16_t dist, uint16_t src, uint16_t length);//块复制
extern void LIMS16(uint16_t src, uint16_t min, uint16_t max);//有符号16位数限制幅度指令
extern void DIV16(uint16_t Sa, uint16_t Sb, uint16_t D);//16位无符号除法 D = Sa / Sb
extern void DIVS16(uint16_t Sa, uint16_t Sb, uint16_t D);//16位有符号除法 D = Sa / Sb
extern void DIV32(uint16_t Sa, uint16_t Sb, uint16_t D);//32位无符号除法 D = Sa / Sb
extern void DIVS32(uint16_t Sa, uint16_t Sb, uint16_t D);//32位有符号除法 D = Sa / Sb
extern void MOD16(uint16_t Sa, uint16_t Sb, uint16_t D);//16位无符号取余 D = Sa % Sb
extern void MODS16(uint16_t Sa, uint16_t Sb, uint16_t D);//16位有符号取余(C语义, 结果符号随被除数)
extern void CMP16(uint16_t Sa, uint16_t Sb, uint16_t D);//16位有符号比较 D = 1/0/-1
extern void CMPU16(uint16_t Sa, uint16_t Sb, uint16_t D);//16位无符号比较 D = 1/0/-1
extern void CMP32(uint16_t Sa, uint16_t Sb, uint16_t D);//32位有符号比较 D = 1/0/-1(结果写16位)
extern void SEL16(uint16_t Sel, uint16_t St, uint16_t Sf, uint16_t D);//条件选择 D = (Sel!=0)?St:Sf
extern void CNT16(uint8_t idx, uint16_t start, uint16_t preset);//上升沿计数器(0..CONFIG_CNT_COUNT-1)
extern void SHL16(uint16_t Sa, uint16_t Sn, uint16_t D);//逻辑左移, Sn=移位量(0..15)
extern void SHR16(uint16_t Sa, uint16_t Sn, uint16_t D);//逻辑右移, 高位补0
extern void SAR16(uint16_t Sa, uint16_t Sn, uint16_t D);//算术右移, 高位补符号位
extern void ROL16(uint16_t Sa, uint16_t Sn, uint16_t D);//16位循环左移
extern void ROR16(uint16_t Sa, uint16_t Sn, uint16_t D);//16位循环右移
extern void WAND16(uint16_t Sa, uint16_t Sb, uint16_t D);//字级按位与
extern void WOR16(uint16_t Sa, uint16_t Sb, uint16_t D);//字级按位或
extern void WXOR16(uint16_t Sa, uint16_t Sb, uint16_t D);//字级按位异或
extern void WNOT16(uint16_t Sa, uint16_t D);//字级按位取反
extern void BMOV(uint16_t dist, uint16_t src, uint16_t length);//块搬移(不支持重叠, 重叠用 BCPY)
extern void FMOV(uint16_t dist, uint16_t src, uint16_t length);//块填充: 用 src 的值填 length 个字
extern void LDIND(uint16_t dist, uint16_t ptr);//间接读 D = NVRAM[ NVRAM[ptr] ]
extern void STIND(uint16_t ptr, uint16_t src);//间接写 NVRAM[ NVRAM[ptr] ] = src
extern void LDIDX(uint16_t dist, uint16_t base, uint16_t idx);//基址+索引读 D = NVRAM[ base + NVRAM[idx] ]
extern void STIDX(uint16_t base, uint16_t idx, uint16_t src);//基址+索引写 NVRAM[ base + NVRAM[idx] ] = src
extern void TOQ12(uint16_t dist, uint16_t src);//整数 -> Q12(×4096), 溢出饱和
extern void FROMQ12(uint16_t dist, uint16_t src);//Q12 -> 整数(四舍五入, 半数远离0)
extern void Q12MUL(uint16_t Sa, uint16_t Sb, uint16_t D);//Q12 × Q12 -> Q12, 32位中间量+四舍五入+饱和
extern void Q12DIV(uint16_t Sa, uint16_t Sb, uint16_t D);//Q12 / Q12 -> Q12, 除零置0并计数
extern void UPDAC0(void);//立即更新LASER DAC0
extern void UPDAC1(void);//立即更新LASER DAC1
extern void UPDAC2(void);//立即更新LASER DAC2
extern void UPDAC3(void);//立即更新LASER DAC3
extern void UPDAC4(void);//立即更新LASER DAC4
extern void UPDAC5(void);//立即更新LASER DAC5
extern void UPDAC6(void);//立即更新LASER DAC6
extern void UPDAC7(void);//立即更新LASER DAC7
extern void UPDAC8(void);//立即更新TEC DAC8
extern void UPDAC9(void);//立即更新TEC DAC9
extern void UPDAC10(void);//立即更新TEC DAC10
extern void UPDAC11(void);//立即更新TEC DAC11
extern void UPDAC12(void);//立即更新TEC DAC12
extern void UPDAC13(void);//立即更新TEC DAC13
extern void UPDAC14(void);//立即更新TEC DAC14
extern void UPDAC15(void);//立即更新TEC DAC15
extern void UPDAC16(void);//立即更新650 DAC16
extern void UPDAC17(void);//立即更行532 DAC17
extern void CLDAC(void);//立即清空全部DAC
extern void IMDIO(void) ;//立即更新IO点状态含输入输出
extern void NVSAVE(void);//强制立即更新NVRAM
extern void NVFSAVE(void);//NVRAM全部写入EPROM
extern void NVLOAD(void);
extern void FDSAV(void);
extern void FDLAD(void);
extern void FDSAV_ONE(int16_t cn);
extern void FDLAD_ONE(int16_t cn);
extern void PRTM(uint16_t adr, uint8_t len);
extern void LINKS(void);//从机接收
extern void LINKM(void);//主机发送
extern void EDLAR(void);//停止发射脉冲
extern void STLAR(void);//开始发射脉冲
extern uint8_t sPlcLaserIsEmitting(void);//1=激光时基在跑(CR1.CEN=1, 可能正在出光)
extern uint8_t sPlcLaserParamCheck(int8_t mode, int16_t poswidth, int16_t negwidth);//0=参数合法(1模式非法/2正脉宽越界/3负脉宽越界/4周期<=脉宽/5周期超限)
extern void sPlcLaserMonReset(void);//清监测锁存与基线(进入READY时调用)
extern uint8_t sPlcLaserMonLoop(void);//出光期输出窗口监测(宏关闭时空实现); 返回1=本轮刚判定停光
extern uint8_t sPlcLaserMonStopReq(void);//1=监测已判定停光(锁存到下次READY清除)
extern uint8_t sPlcLaserMonErrCode(void);//停光原因(ERR_* 枚举数值, 0=无)
extern uint8_t sPlcLaserMonWarn(void);//1=输出超差警示中(仅警示, 未停光)
extern void sPlcDacSetLaserLimit(uint8_t ch, uint16_t code);//设置通道DAC硬上限码(UPDACn写口钳制)
extern uint16_t sPlcLaserDacClamp(uint8_t ch, uint16_t code);//按通道硬上限钳制DAC码(UPDACn 调用)
extern void sPlcTimerInit(void);//硬件sTimer计时器初始化
extern void sPlcPortInit(void);//sPlcPort端口驱动初始化(ADC/IO/DAC)
extern void sPlcInputRefresh(void);//读取X口输入
extern void sPlcAdcProcessBuffer(void);//ADC 更新NVRAM
extern void sPlcInputInit(void);//IO输入滤波器初始化
extern void sPlcOutputInit(void);//IO输出初始化
extern void sPlcAdcInit(void);//ADC模块初始化
extern void sPlcDacInit(void);//DAC初始化
extern void sPlcOutputRefresh(void);//更新Y口输出
// ***************************************************************************
// 风扇通道契约(公共): 类型/通道数/能力判定集中在本处, 各板 config/*/sPlcConfig.h 不再重复定义枚举。
#define FAN_CH_COUNT                         8U //风扇通道上限: 枚举 FAN_CH0..FAN_CH7
typedef enum{//风扇通道(公共契约)
  FAN_CH0 = 0, FAN_CH1, FAN_CH2, FAN_CH3, FAN_CH4, FAN_CH5, FAN_CH6, FAN_CH7
}FAN_CHANNLE_ENMU;
// 板级未给 FG 每转脉冲数 => 该板不做转速测量(为 0 时 getFanRpm 恒 0, 闭环自动回退开环)
#ifndef CONFIG_FAN0_FG_PULSES_PER_REV
#define CONFIG_FAN0_FG_PULSES_PER_REV        0
#endif
// 定时器由谁配置: 板级给出 PWM 引脚/复用宏 => 由 sPlcFanTim.c 程序化配置(不依赖 CubeMX);
// 未给出 => 沿用板级 CubeMX 已初始化的 htim, 本模块只做占空比写入(存在即用, 不存在即空实现)。
#ifndef CONFIG_FAN_TIM_PROGRAMMATIC
# if defined(CONFIG_FAN0_PWM_PORT) && defined(CONFIG_FAN0_PWM_PIN) && defined(CONFIG_FAN0_PWM_AF)
#  define CONFIG_FAN_TIM_PROGRAMMATIC        1
# else
#  define CONFIG_FAN_TIM_PROGRAMMATIC        0
# endif
#endif
extern void setFanSpeed(FAN_CHANNLE_ENMU ch, int16_t speed);//设置风扇转速
extern int16_t getFanSpeed(FAN_CHANNLE_ENMU ch);//读取风扇当前输出占空比(0-100)
extern void fanTachInit(void);//启动风扇 FG 转速脉冲捕获(试验性闭环用)
extern void fanTachSample(void);//按时间窗口统计 FG 脉冲并更新转速
extern uint16_t getFanRpm(FAN_CHANNLE_ENMU ch);//读取风扇实测转速(RPM)
extern void sPlcFanCalBusySet(uint8_t busy);//fan_cal 扫描期间置 1: 温控环暂停改写风扇占空比
extern uint8_t sPlcFanCalBusyGet(void);//读取扫描忙标志(0=正常闭环控制)
extern void sPlcFanCalSetDuty(uint32_t percent);//fan_cal 扫描专用: 直接设定 FAN0 占空比(%)
extern uint16_t sPlcFanTachRpmWindow(uint32_t windowMs);//fan_cal 专用新鲜测速窗口(ms): 只统计窗口内新增 FG 脉冲
extern void sPlcFlowSensorInit(void);
extern void sPlcFlowSensorCaptureCallback(void);//TIM 输入捕获中断回调, 每脉冲一次
extern void sPlcFlowSensorCalcPeriod(uint32_t sample_ms);//按采样周期换算流量与累计体积
extern float sPlcFlowSensorGetFlowRate(void);//读取瞬时流量 L/min
extern float sPlcFlowSensorGetVolume(void);//读取累计体积 L
extern uint8_t hdc1080_init(void);//初始化HDC1080
extern void hdc1080_read(int16_t *temp, int16_t *humi);//读取温湿度数据
// ***************************************************************************
#ifdef __cplusplus
}
#endif
#endif
