// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "rtc.h"
#include "stdio.h"
#include "sPlc.h"
#include "..\config\myConfig.h"
#include "sPlcBoardCap.h"//CONFIG_BOARD_RTC_HANDLE: 句柄名不写死
// ***************************************************************************
// 自定义魔术标记值: 用于检测RTC/BKSRAM备份域是否掉电
#define RTC_VALID_FLAG        0x52544346U // "RTCF"
// 选用RTC备份寄存器 19 存储RTC有效标志
#define RTC_FLAG_BKP_REG        RTC_BKP_DR19
// STM32F4的RTC备份寄存器在结构体中为BKP0R~BKP19R独立成员(没有BKPxR数组),
// 按BKP0R基址+4*索引访问(idx取值RTC_BKP_DR0~RTC_BKP_DR19)
#define RTC_BKP_REG(idx)  (*(__IO uint32_t *)((uint32_t)&(RTC->BKP0R) + (((uint32_t)(idx)) << 2)))

// RTC 时钟源兜底(2026-12-25): 32.768kHz 晶振只服务 RTC 走时, 起不来不许把整机拖死。
// 状态: 0=走 LSE(32768Hz, 默认) 1=降级 LSI(约32000Hz: 精度变差但能走时) 2=RTC 无法走时
// 记忆: 备份寄存器 RTC_BKP_DR18 记住"上一轮 LSE 起不来", 有电池时跨上电保持, 避免每次
//       开机都白等 LSE 起振; 无电池时该记忆随备份域丢失, 会重新试一次 LSE(冷启动有机会起振)。
#define RTC_CLK_LSI_FLAG        0x4C534946U // "LSIF"
#define RTC_CLK_LSI_BKP_REG     RTC_BKP_DR18
#define RTC_CLK_SRC_LSE         0U
#define RTC_CLK_SRC_LSI         1U
static uint8_t s_rtcClkSrc   = RTC_CLK_SRC_LSE;
static uint8_t s_rtcClkHwOk  = 1U;//0=RTC 外设配不上/不走时: 时间功能失效, 整机继续

RTC_TimeTypeDef sTime;
RTC_DateTypeDef sDate;
// 备份域掉电标记: 本次上电检测到RTC电池掉电(备份寄存器魔法字丢失)时置1,
// 供开机流程判断是否需要先进入时间设置页GDDC_PAGE_TIME_INPUT; 仅本次运行有效, 不落盘
static uint8_t s_rtcBackupLostAtBoot = 0U;
// ***************************************************************************
//内部工具: 根据公历日期计算星期(蔡勒公式) 返回 1=周一 ... 7=周日
static uint8_t RtcCalcWeekDay(uint16_t year, uint8_t month, uint8_t day){
  uint16_t y;
  uint8_t m, w;
  if(month < 3){
    y = year - 1;
    m = month + 12;
  }
  else{
    y = year;
    m = month;
  }
  w = (uint8_t)((day + 13 * (m + 1) / 5 + y + y / 4 - y / 100 + y / 400) % 7);
  //w: 0=周六,1=周日,2=周一,3=周二,4=周三,5=周四,6=周五
  static const uint8_t wkTab[7] = {7, 1, 2, 3, 4, 5, 6};
  return wkTab[w];
}
// ***************************************************************************
//内部工具: 校验年月日为合法自然日期,返回1合法
static uint8_t RtcCheckDate(uint16_t year, uint8_t month, uint8_t day){
  uint8_t monthDays[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
  if((year < 2000) || (year > 2099)){
    return 0;
  }
  if((month < 1) || (month > 12)){
    return 0;
  }
  if(day < 1){//修复:原逻辑仅检查day是否大于月天数,day=0会漏过校验写入RTC
    return 0;
  }
  //闰年2月
  if(month == 2){
    if(((year % 4 == 0) && (year % 100 != 0)) || (year % 400 == 0)){
      if(day > 29){
        return 0;
      }
      return 1;
    }
  }
  if(day > monthDays[month - 1]){
    return 0;
  }
  return 1;
}
// ***************************************************************************
// 内部工具: 取固件构建时刻(FW_BUILD_*, 由 gen_version.py 每次构建生成)
// 不再使用 STM32CubeMX 在 rtc.c 里写死的固定日期, 也不依赖任何人工维护的常量;
// 构建时刻无效(生成文件缺失/被改坏)时退回固定日期, 保证 RTC 仍能走时。
static void prvGetBuildDateTime(uint16_t *year, uint8_t *month, uint8_t *day,
                                uint8_t *hour, uint8_t *minute, uint8_t *second){
  uint16_t y  = (uint16_t)FW_BUILD_YEAR;
  uint8_t  mo = (uint8_t)FW_BUILD_MONTH;
  uint8_t  d  = (uint8_t)FW_BUILD_DAY;
  uint8_t  h  = (uint8_t)FW_BUILD_HOUR;
  uint8_t  mi = (uint8_t)FW_BUILD_MIN;
  uint8_t  s  = (uint8_t)FW_BUILD_SEC;

  if((RtcCheckDate(y, mo, d) == 0U) || (h > 23U) || (mi > 59U) || (s > 59U)){
    y  = 2026U;
    mo = 4U;
    d  = 23U;
    h  = 12U;
    mi = 0U;
    s  = 0U;
  }
  if(year){ *year = y; }
  if(month){ *month = mo; }
  if(day){ *day = d; }
  if(hour){ *hour = h; }
  if(minute){ *minute = mi; }
  if(second){ *second = s; }
}

// 首次上电/备份域掉电(无电池)的初始时间: 取固件构建时刻
void RtcInitTimeDefault(void){
  uint16_t year;
  uint8_t month, day, hour, min, sec;

  prvGetBuildDateTime(&year, &month, &day, &hour, &min, &sec);
  sTime.Hours           = hour;
  sTime.Minutes         = min;
  sTime.Seconds         = sec;
  sTime.DayLightSaving  = RTC_DAYLIGHTSAVING_NONE;
  sTime.StoreOperation  = RTC_STOREOPERATION_RESET;
  HAL_RTC_SetTime(&CONFIG_BOARD_RTC_HANDLE, &sTime, RTC_FORMAT_BIN);

  sDate.Year        = (uint8_t)(year - 2000U);
  sDate.Month       = month;
  sDate.Date        = day;
  sDate.WeekDay     = RtcCalcWeekDay(year, month, day);
  HAL_RTC_SetDate(&CONFIG_BOARD_RTC_HANDLE, &sDate, RTC_FORMAT_BIN);
#if (CONFIG_DEBUG_RTC == 1)
  printf("%s,%d,%s:default time set to build time %04u-%02u-%02u %02u:%02u:%02u\n",
         __FILE__, __LINE__, __func__,
         (unsigned)year, (unsigned)month, (unsigned)day,
         (unsigned)hour, (unsigned)min, (unsigned)sec);
#endif
}

// 取固件构建时刻(供HMI时间设置页作预置值与合法性下限)
void RtcGetBuildDateTime(uint16_t *year, uint8_t *month, uint8_t *day, uint8_t *hour, uint8_t *minute){
  uint8_t sec;
  prvGetBuildDateTime(year, month, day, hour, minute, &sec);
}

// 备份域掉电标记: 由板级rtc.c在检测到魔法字丢失(MX_RTC_Init)或RtcCheckAndInit时调用
void RtcMarkBackupLostAtBoot(void){
  s_rtcBackupLostAtBoot = 1U;
}

// 本次上电是否检测到RTC电池掉电: 1=掉电(开机需先输入时间) 0=未掉电(直接进入密码流程)
uint8_t RtcBackupLostAtBoot(void){
  return s_rtcBackupLostAtBoot;
}

// 备份域是否记住"上一轮 LSE 起不来": 有电池时跨上电保持, 用于跳过反复的 5s 起振等待
uint8_t RtcClockRememberedLsi(void){
  return (READ_REG(RTC_BKP_REG(RTC_CLK_LSI_BKP_REG)) == RTC_CLK_LSI_FLAG) ? 1U : 0U;
}

// LSE 起振成功: 清降级记忆, 回到 32768Hz
void RtcClockMarkLseOk(void){
  s_rtcClkSrc = RTC_CLK_SRC_LSE;
  __HAL_RCC_PWR_CLK_ENABLE();
  HAL_PWR_EnableBkUpAccess();
  WRITE_REG(RTC_BKP_REG(RTC_CLK_LSI_BKP_REG), 0U);
}

// LSE 起振失败: 本次降级 LSI, 并把"LSE 坏"写进备份域
void RtcClockMarkLseFailed(void){
  s_rtcClkSrc = RTC_CLK_SRC_LSI;
  __HAL_RCC_PWR_CLK_ENABLE();
  HAL_PWR_EnableBkUpAccess();
  WRITE_REG(RTC_BKP_REG(RTC_CLK_LSI_BKP_REG), RTC_CLK_LSI_FLAG);
}

// 换 RTC 时钟源必须复位备份域(BDCR 只能在复位后改), 记忆会被一起清掉: 配好源后补写一次
void RtcClockPersistState(void){
  __HAL_RCC_PWR_CLK_ENABLE();
  HAL_PWR_EnableBkUpAccess();
  WRITE_REG(RTC_BKP_REG(RTC_CLK_LSI_BKP_REG),
            (s_rtcClkSrc == RTC_CLK_SRC_LSI) ? RTC_CLK_LSI_FLAG : 0U);
}

void RtcClockSetHwReady(uint8_t ok){
  s_rtcClkHwOk = (ok != 0U) ? 1U : 0U;
}

uint8_t RtcClockHwReady(void){
  return s_rtcClkHwOk;
}

// 清除"LSE 坏"记忆(现场换过晶振/修好起振后使用): 只清备份域标记, 下次上电重新试 LSE。
// 不在这里热切换时钟源——换源必须复位备份域(RTC 时间会丢), 交给下次上电的初始化流程。
void RtcClockForgetLseFailure(void){
  __HAL_RCC_PWR_CLK_ENABLE();
  HAL_PWR_EnableBkUpAccess();
  WRITE_REG(RTC_BKP_REG(RTC_CLK_LSI_BKP_REG), 0U);
}

// 强制下一次上电做完整 RTC 初始化(清魔法字 + 降级记忆): 给"RTC 已停走但备份域还有魔法字,
// 于是永远不会重新选源"的僵持状态留一条工程出口。代价是时间回到固件构建时刻。
void RtcClockForceReselect(void){
  __HAL_RCC_PWR_CLK_ENABLE();
  HAL_PWR_EnableBkUpAccess();
  WRITE_REG(RTC_BKP_REG(RTC_CLK_LSI_BKP_REG), 0U);
  WRITE_REG(RTC_BKP_REG(RTC_FLAG_BKP_REG), 0U);
}

// 已在走时的机器(魔法字有效): 按硬件实际源同步内存状态, 不写 BDCR。
// 口径: 切源必须复位备份域, 会让秒计数跳变, 所以"已在走时"这一支一个寄存器都不碰。
void RtcClockAdoptSource(uint8_t isLsi){
  s_rtcClkSrc = (isLsi != 0U) ? RTC_CLK_SRC_LSI : RTC_CLK_SRC_LSE;
}

// 时基是否处于降级/不可用: 1=走 LSI 精度变差, 或彻底不走时(现场待机页提示 E66)
uint8_t RtcClockDegraded(void){
  return ((s_rtcClkHwOk == 0U) || (s_rtcClkSrc == RTC_CLK_SRC_LSI)) ? 1U : 0U;
}

uint8_t RtcClockIsLsi(void){
  return (s_rtcClkSrc == RTC_CLK_SRC_LSI) ? 1U : 0U;
}

const char *RtcClockSourceName(void){
  if(s_rtcClkHwOk == 0U){
    return "STOP";
  }
  return (s_rtcClkSrc == RTC_CLK_SRC_LSI) ? "LSI" : "LSE";
}

void RtcCheckAndInit(void){//RTC掉电检测与防锁死初始化
  //1.使能PWR时钟
  __HAL_RCC_PWR_CLK_ENABLE();
  //2.解除备份域写保护(RTC寄存器/备份寄存器/BKSRAM可访问)
  HAL_PWR_EnableBkUpAccess();
  //3.使能BKPSRAM接口时钟(BK 2K区块映射硬件BKSRAM 4K使用)
  __HAL_RCC_BKPSRAM_CLK_ENABLE();
  //4.确保RTC APB接口时钟已使能(兼容在MX_RTC_Init之前调用RtcCheckAndInit的情况)
  __HAL_RCC_RTC_ENABLE();
  //5.掉电检测:备份寄存器魔法字有效 -> RTC已在走时且备份域未掉电,
  //  必须跳过重复初始化,否则会卡在RTC寄存器同步等待导致模块锁死,并清零已有时间
  //  (直接访问RTC备份寄存器,不依赖hrtc句柄,兼容MX_RTC_Init之前调用)
  if(READ_REG(RTC_BKP_REG(RTC_FLAG_BKP_REG)) == RTC_VALID_FLAG){
#if (CONFIG_DEBUG_RTC == 1)
    printf("%s,%d,%s:RTC already initialized, skip init(anti-lock)\n",__FILE__, __LINE__, __func__);
#endif
    return;
  }
  //6.首次上电或电池掉电(备份域被清空):重新初始化RTC并写入有效标志
  //  若RTC句柄尚未初始化(在MX_RTC_Init之前调用),交由后续MX_RTC_Init完成初始化
  RtcMarkBackupLostAtBoot();//备份域已掉电: 通知开机流程先进入时间设置页
  if(CONFIG_BOARD_RTC_HANDLE.Instance == 0){
#if (CONFIG_DEBUG_RTC == 1)
    printf("%s,%d,%s:RTC handle not ready, init deferred to MX_RTC_Init\n",__FILE__, __LINE__, __func__);
#endif
    return;
  }
  RtcInitTimeDefault();
  WRITE_REG(RTC_BKP_REG(RTC_FLAG_BKP_REG), RTC_VALID_FLAG);
#if (CONFIG_DEBUG_RTC == 1)
  printf("%s,%d,%s:RTC first init(default time set)\n",__FILE__, __LINE__, __func__);
#endif
}

void RtcGetNowTime(uint8_t *year,uint8_t *mon,uint8_t *day, uint8_t *hour,uint8_t *min,uint8_t *sec){//获取当前时间可循环调用(兼容接口:year为后两位)
  uint16_t y;
  RtcGetDateTime(&y, mon, day, hour, min, sec);
  if(year){
    *year = (uint8_t)(y - 2000);
  }
}

void RtcGetDateTime(uint16_t *year, uint8_t *mon, uint8_t *day, uint8_t *hour, uint8_t *min, uint8_t *sec){//获取当前时间 常规自然输入(year完整4位数)
  // 规范：必须先读Time，再读Date
  HAL_RTC_GetTime(&CONFIG_BOARD_RTC_HANDLE, &sTime, RTC_FORMAT_BIN);
  HAL_RTC_GetDate(&CONFIG_BOARD_RTC_HANDLE, &sDate, RTC_FORMAT_BIN);
  if(year){ *year = (uint16_t)(sDate.Year + 2000);}
  if(mon){ *mon  = sDate.Month;}
  if(day){ *day  = sDate.Date;}
  if(hour){ *hour = sTime.Hours;}
  if(min){ *min  = sTime.Minutes;}
  if(sec){ *sec  = sTime.Seconds;}
}

// 功能：设置 RTC 日期和时间(常规年月日自然输入)
// 输入：year 完整4位数(如2026)、month 1-12、day 1-31、hour 0-23、min 0-59、sec 0-59
// 返回：1成功, 0参数非法或写入失败
uint8_t RtcSetDateTime(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t min, uint8_t sec){
  //1.常规自然输入范围校验
  if(RtcCheckDate(year, month, day) == 0){
#if (CONFIG_DEBUG_RTC == 1)
    printf("%s,%d,%s:invalid date Y:%d M:%d D:%d\n",__FILE__, __LINE__, __func__, year, month, day);
#endif
    return 0;
  }
  if((hour > 23) || (min > 59) || (sec > 59)){
#if (CONFIG_DEBUG_RTC == 1)
    printf("%s,%d,%s:invalid time H:%d M:%d S:%d\n",__FILE__, __LINE__, __func__, hour, min, sec);
#endif
    return 0;
  }
  //2.解除备份域写保护(RTC写入必须)
  __HAL_RCC_PWR_CLK_ENABLE();
  HAL_PWR_EnableBkUpAccess();
  //3.设置时间(RTC句柄防御:确保已绑定RTC外设)
  if(CONFIG_BOARD_RTC_HANDLE.Instance == 0){
    CONFIG_BOARD_RTC_HANDLE.Instance = RTC;
  }
  sTime.Hours = hour;
  sTime.Minutes = min;
  sTime.Seconds = sec;
  sTime.DayLightSaving = RTC_DAYLIGHTSAVING_NONE;
  sTime.StoreOperation = RTC_STOREOPERATION_RESET;
  if(HAL_RTC_SetTime(&CONFIG_BOARD_RTC_HANDLE, &sTime, RTC_FORMAT_BIN) != HAL_OK){
    return 0;
  }
  //4.设置日期(星期自动计算)
  sDate.Year = (uint8_t)(year - 2000);     // 完整年份转RTC后两位
  sDate.Month = month;
  sDate.Date = day;
  sDate.WeekDay = RtcCalcWeekDay(year, month, day);
  if(HAL_RTC_SetDate(&CONFIG_BOARD_RTC_HANDLE, &sDate, RTC_FORMAT_BIN) != HAL_OK){
    return 0;
  }
  //5.写RTC有效标志,下次上电(备份域未掉电)不再重复初始化
  WRITE_REG(RTC_BKP_REG(RTC_FLAG_BKP_REG), RTC_VALID_FLAG);
#if (CONFIG_DEBUG_RTC == 1)
  printf("%s,%d,%s:Set RTC YYYY-MM-DD:%d-%d-%d,HH-MM-SS:%d-%d-%d\n", __FILE__, __LINE__, __func__, year, month, day, hour, min, sec);
#endif
  return 1;
}

// 内部工具: 判断输入时刻是否早于固件构建时刻(按年/月/日/时/分逐级比较)
static uint8_t prvDateTimeEarlier(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute,
                                  uint16_t buildYear, uint8_t buildMonth, uint8_t buildDay,
                                  uint8_t buildHour, uint8_t buildMinute){
  if(year != buildYear){ return (uint8_t)(year < buildYear); }
  if(month != buildMonth){ return (uint8_t)(month < buildMonth); }
  if(day != buildDay){ return (uint8_t)(day < buildDay); }
  if(hour != buildHour){ return (uint8_t)(hour < buildHour); }
  return (uint8_t)(minute < buildMinute);
}

// 功能: 用户在HMI时间设置页GDDC_PAGE_TIME_INPUT输入的当前时刻(年/月/日/时/分), 秒固定写0
// 返回: 1成功, 2早于固件构建时刻(第14章14.5), 0日期/时间非法或写入失败
uint8_t RtcSetUserDateTime(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute){
  uint16_t buildYear;
  uint8_t buildMonth, buildDay, buildHour, buildMinute, buildSecond;

  prvGetBuildDateTime(&buildYear, &buildMonth, &buildDay, &buildHour, &buildMinute, &buildSecond);
  if(prvDateTimeEarlier(year, month, day, hour, minute,
                        buildYear, buildMonth, buildDay, buildHour, buildMinute) != 0U){
#if (CONFIG_DEBUG_RTC == 1)
    printf("%s,%d,%s:reject time earlier than build time %04u-%02u-%02u %02u:%02u (input %04u-%02u-%02u %02u:%02u)\n",
           __FILE__, __LINE__, __func__,
           (unsigned)buildYear, (unsigned)buildMonth, (unsigned)buildDay, (unsigned)buildHour, (unsigned)buildMinute,
           (unsigned)year, (unsigned)month, (unsigned)day, (unsigned)hour, (unsigned)minute);
#endif
    return 2;
  }
  return RtcSetDateTime(year, month, day, hour, minute, 0);
}

// 功能：设置 RTC 日期和时间(兼容接口:year为后两位)
void RtcSetTime(uint8_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t min, uint8_t sec){
  RtcSetDateTime((uint16_t)year + 2000, month, day, hour, min, sec);
}

void RtcSetYear(uint8_t tmp){
  uint16_t year;
  uint8_t mon, date, hour, min, sec;
  if(tmp >= 99){
#if (CONFIG_DEBUG_RTC == 1)
    printf("%s,%d,%s:year input out of range,clamped to 99\n",__FILE__, __LINE__, __func__);
#endif
    tmp = 99;
  }
  RtcGetDateTime(&year, &mon, &date, &hour, &min, &sec);
  RtcSetDateTime((uint16_t)tmp + 2000, mon, date, hour, min, sec);
}

void RtcSetMonth(uint8_t tmp){
  uint16_t year;
  uint8_t mon, date, hour, min, sec;
  if(tmp >= 12){
#if (CONFIG_DEBUG_RTC == 1)
    printf("%s,%d,%s:month input out of range,clamped to 12\n",__FILE__, __LINE__, __func__);
#endif
    tmp = 12;
  }
  RtcGetDateTime(&year, &mon, &date, &hour, &min, &sec);
  RtcSetDateTime(year, tmp, date, hour, min, sec);
}

void RtcSetDate(uint8_t tmp){
  uint16_t year;
  uint8_t mon, date, hour, min, sec;
  if(tmp >= 31){
#if (CONFIG_DEBUG_RTC == 1)
    printf("%s,%d,%s:date input out of range,clamped to 31(illegal natural date will be rejected)\n",__FILE__, __LINE__, __func__);
#endif
    tmp = 31;
  }
  RtcGetDateTime(&year, &mon, &date, &hour, &min, &sec);
  RtcSetDateTime(year, mon, tmp, hour, min, sec);
}

void RtcSetHours(uint8_t tmp){
  uint16_t year;
  uint8_t mon, date, hour, min, sec;
  if(tmp >= 24){
#if (CONFIG_DEBUG_RTC == 1)
    printf("%s,%d,%s:hour input out of range,clamped to 23\n",__FILE__, __LINE__, __func__);
#endif
    tmp = 23;
  }
  RtcGetDateTime(&year, &mon, &date, &hour, &min, &sec);
  RtcSetDateTime(year, mon, date, tmp, min, sec);
}

void RtcSetMinutes(uint8_t tmp){
  uint16_t year;
  uint8_t mon, date, hour, min, sec;
  if(tmp >= 60){
#if (CONFIG_DEBUG_RTC == 1)
    printf("%s,%d,%s:minute input out of range,clamped to 59\n",__FILE__, __LINE__, __func__);
#endif
    tmp = 59;
  }
  RtcGetDateTime(&year, &mon, &date, &hour, &min, &sec);
  RtcSetDateTime(year, mon, date, hour, tmp, sec);
}

void RtcSetSeconds(uint8_t tmp){
  uint16_t year;
  uint8_t mon, date, hour, min, sec;
  if(tmp >= 60){
#if (CONFIG_DEBUG_RTC == 1)
    printf("%s,%d,%s:second input out of range,clamped to 59\n",__FILE__, __LINE__, __func__);
#endif
    tmp = 59;
  }
  RtcGetDateTime(&year, &mon, &date, &hour, &min, &sec);
  RtcSetDateTime(year, mon, date, hour, min, tmp);
}
