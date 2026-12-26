// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "dcHmiApp.h"
#include "tempCtrLoop.h"
#include "tempCtlParam.h"//板级温控/PID 参数表(数值在 config/<板>/BoardConfig.h)
// ---- 热管理风扇预置自检(AppConfig.h 的 CONFIG_THERM_*): 启用热联动时必须给全 ----
#if (CONFIG_THERM_CTL_ENABLE == 1)
#ifndef CONFIG_THERM_IDLE_MAX_DUTY
#error "therm table: CONFIG_THERM_IDLE_MAX_DUTY missing (standby fan duty cap)"
#endif
#if (CONFIG_THERM_IDLE_MAX_DUTY > CONFIG_THERM_MAX_DUTY)
#error "therm table: CONFIG_THERM_IDLE_MAX_DUTY must not exceed CONFIG_THERM_MAX_DUTY"
#endif
#if (CONFIG_THERM_IDLE_MAX_DUTY < CONFIG_THERM_MIN_DUTY)
#error "therm table: CONFIG_THERM_IDLE_MAX_DUTY must not go below CONFIG_THERM_MIN_DUTY"
#endif
#ifndef CONFIG_THERM_FAN0_RPM_TRACK
#error "therm table: CONFIG_THERM_FAN0_RPM_TRACK missing (level->rpm tracking switch)"
#endif
#ifndef CONFIG_THERM_RPM_STEP_DUTY
#error "therm table: CONFIG_THERM_RPM_STEP_DUTY missing (rpm track step in %)"
#endif
#if (CONFIG_THERM_RPM_STEP_DUTY < 1) || (CONFIG_THERM_RPM_STEP_DUTY > 10)
#error "therm table: CONFIG_THERM_RPM_STEP_DUTY must be 1..10"
#endif
#ifndef CONFIG_THERM_RPM_DEADBAND
#error "therm table: CONFIG_THERM_RPM_DEADBAND missing (rpm deadband)"
#endif
#endif
// ***************************************************************************
#if (CONFIG_USING_CLASSIC_PID == 1)
PID_Controller_t ClassicPid_A;//恒温控制器
#endif

#if (CONFIG_USING_FUZZY_PID == 1)
FuzzyPID_HandleTypeDef FuzzyPid_A;
#endif

#if (CONFIG_USING_SMART_PID == 1)
SmartPID_Controller SmartPid_A;
#endif

#if (CONFIG_USING_NN_PID == 1)
NNPid_t NNPid_A;
#endif

FanController AutoFan0, AutoFan1, AutoFan2, AutoFan3, AutoFan4, AutoFan5, AutoFan6, AutoFan7;// 创建风扇控制器实例
int16_t LaserTecOut0;
#if (CONFIG_TEMP_CTL_HW_DAC == 0)
int16_t LaserTecOutCounter0;//仅软件 PWM 路径使用(旧板)
#endif
volatile int16_t s_tempTargetOverride = TEMP_TARGET_OVERRIDE_NONE;//CLI 调参覆盖设定值(默认不覆盖)
volatile int16_t s_tecOutOverride = TEC_OUT_OVERRIDE_NONE;//CLI 台架测试: 固定 TEC 电流设定(默认不覆盖)
#if CONFIG_FAN_CLOSED_LOOP && !CONFIG_THERM_CTL_ENABLE
static uint32_t s_fanTachLastPulseTick = 0;//最近一次收到风扇 FG 脉冲的时刻
#endif
#if CONFIG_FAN_CLOSED_LOOP
// fan_cal 标定结果接入: EPROM 有效则用实测"启动占空比 + RPM 上下限", 否则回退编译期宏。
// 曲线要求的占空比 >= min_speed 时, 目标转速在 [rpm_start, rpm_max] 上线性插值;
// min_speed 取实测启动占空比 + 裕量, 保证闭环一旦要求转动就不会落在堵转区。
void fanCalApply(void){
  uint8_t  minDuty = 10U;
  uint16_t rpmMin = CONFIG_FAN0_RPM_MIN;
  uint16_t rpmMax = CONFIG_FAN0_RPM_MAX;

  if((deviceConfig.fan0CalMagic == DEVICE_CFG_FAN_CAL_MAGIC) &&
     (deviceConfig.fan0MinRunDuty > 0U) &&
     (deviceConfig.fan0MinRunDuty <= 100U) &&
     (deviceConfig.fan0RpmStart > 0U) &&
     (deviceConfig.fan0RpmMax > deviceConfig.fan0RpmStart)){
    minDuty = deviceConfig.fan0MinRunDuty;
    rpmMin = deviceConfig.fan0RpmStart;
    rpmMax = deviceConfig.fan0RpmMax;
  }
  AutoFan0.min_speed = minDuty;
  AutoFan0.current_speed = minDuty;//上电/标定后从下限起步, 由温度曲线与 PI 再抬升
  AutoFan0.target_speed = minDuty;
  FanController_ConfigFeedback(&AutoFan0, rpmMin, rpmMax, CONFIG_FAN0_PI_KP, CONFIG_FAN0_PI_KI);
}
#endif
// ***************************************************************************
#if CONFIG_THERM_CTL_ENABLE
// ============================================================================
// 激光热管理(最低噪音 + 管芯恒温), therm_cal 标定
//   与"仅散热器曲线 + 转速 PI"的差别:
//     1) 散热器曲线 fan_curve_0 只作前馈底座;
//     2) 管芯温度高于设定 +CONFIG_THERM_DIODE_TOL_K10 时, 按每 K 增益加占空比;
//     3) TEC 制冷强度高于 CONFIG_THERM_TEC_START_PCT 时按比例加占空比
//        (TEC 越吃力说明热负荷越大, 风扇必须先加, 否则 TEC 饱和后管芯温度必飘);
//     4) 慢速修整: 管芯持续低于设定就每 2s 降 1%, 持续高于就每 2s 加 2%,
//        在"刚好稳住"的最小占空比附近收敛 = 最低噪音;
//   出光安全: therm_cal 打开的激光由本模块独立复查(超时/管芯接近高温极限/故障/联锁)
//             立即关断, 不依赖 CLI 是否还在跑; 固件任何自动流程都不会调用开光。
// ============================================================================
static uint16_t s_thermDuty = 0U;//当前输出占空比(%), 由转速环决定
static uint16_t s_thermLevel = 0U;//当前目标档位(0..100), 曲线+助推+修整给出的"转速档"
static uint32_t s_thermNoPulseFrom = 0U;//无 FG 脉冲起算时刻(0=当前有脉冲)
static uint8_t  s_thermRpmFallback = 0U;//1=测速失效, 已回退"档位直出占空比"
static int16_t  s_thermTrim = 0;//慢速降噪修整量(%)
static float32_t s_thermHsFilt = 0.0f;//散热器温度滤波(℃)
static float32_t s_thermDiodeFilt = 0.0f;//管芯温度滤波(℃)
static uint8_t  s_thermFiltInit = 0U;
static uint32_t s_thermTrimTick = 0U;
static uint8_t  s_thermCalBusy = 0U;//1=therm_cal 独占 FAN0
static uint8_t  s_thermLaserOn = 0U;//1=台架出光中(只允许 therm_cal / pwr_cal 置位)
static uint32_t s_thermLaserDeadline = 0U;
static uint16_t s_thermLaserDac = 0U;
static uint8_t  s_thermLaserCh = 0U;//本次台架出光的通道(0/1), 关光时按记录清对应 DAC
static volatile uint8_t s_estopIsrHit = 0U;//1=急停 EXTI 已硬关光, 待主循环清 DAC 并留日志

// 满码守卫: 功率标定第 20 点(100%)的基准码 = CONFIG_PWR_CAL_DAC_MAX(见 sPlcMon.c prvPwrCalCode),
// 必须等于 12 bit 满码, 否则"100% 点"永远走不到满量程, 功率表末点与物理上限错位。
// 台架出光上限按用途传入, 两者不串用: therm_cal 用 CONFIG_THERM_CAL_LASER_DAC_MAX(低功率热标定),
// pwr_cal 用 CONFIG_PWR_CAL_DAC_MAX(满码, 全部 20 点都要能走到)。
#if (CONFIG_PWR_CAL_DAC_MAX != 4095)
#error "CONFIG_PWR_CAL_DAC_MAX must be 4095 (12-bit DAC full scale) for power calibration"
#endif
#if (CONFIG_THERM_CAL_LASER_DAC_MAX > CONFIG_PWR_CAL_DAC_MAX)
#error "CONFIG_THERM_CAL_LASER_DAC_MAX must not exceed CONFIG_PWR_CAL_DAC_MAX"
#endif

// 台架出光唯一实现: 调用者只能经 laserThermalLaserOn / laserBenchLaserOn 进入,
// 两者共用同一个出光状态、同一套 250ms 独立复查与关断路径, 差别只在 DAC 上限的用途。
// 返回 0=成功 1=已在出光 2=时长非法 3=参数/DAC 非法 4=治疗出光在跑 5=急停/故障/联锁
static uint8_t prvBenchLaserOn(uint8_t lasCh, uint16_t dacCode, uint16_t dacMax,
                               uint32_t holdMs, uint32_t maxHoldMs){
  if(s_thermLaserOn != 0U){
    return 1U;//已在出光
  }
  if((holdMs == 0U) || (holdMs > maxHoldMs) ||
     (maxHoldMs > ((uint32_t)CONFIG_PWR_CAL_LASER_MAX_SEC * 1000U))){
    return 2U;//时长非法/超该用途的硬上限
  }
  if((lasCh > 1U) || (dacMax == 0U) || (dacMax > (uint16_t)CONFIG_PWR_CAL_DAC_MAX)){
    return 3U;//通道或上限本身非法
  }
  if(dacCode > dacMax){
    return 3U;//电流设定超本次用途的上限
  }
  if(sPlcLaserIsEmitting() != 0U){
    return 4U;//治疗出光流程在跑, 禁止台架叠加
  }
  if(LD(R_ESTOP) || LD(R_TEMP_FAULT) || LD(R_INTERLOCK)){
    return 5U;//急停按下/温度故障/安全联锁已断
  }
  if(NVRAM0[EM_LASER_A_DIODE_TEMP] >=
     (int16_t)(CONFIG_LASER_A_DIODE_TEMP_HIGH - CONFIG_THERM_LASER_SAFE_MARGIN_K10)){
    return 5U;//管芯已接近高温极限
  }
  if(lasCh == 0U){
    NVRAM0[SPREG_DAC_0] = (int16_t)(dacCode & 0x0FFFU);
    UPDAC0();
    SET_LASER_CH0_ON;
  }
  else{
    NVRAM0[SPREG_DAC_1] = (int16_t)(dacCode & 0x0FFFU);
    UPDAC1();
    SET_LASER_CH1_ON;
  }
  s_thermLaserDac = (uint16_t)(dacCode & 0x0FFFU);
  s_thermLaserCh = lasCh;
  s_thermLaserDeadline = HAL_GetTick() + holdMs;
  s_thermLaserOn = 1U;
  printf("%s,%d,%s:bench laser ON ch=%u dac=%u hold=%lu ms\n", __FILE__, __LINE__, __func__,
         (unsigned)s_thermLaserCh, (unsigned)s_thermLaserDac, (unsigned long)holdMs);
  return 0U;
}

static uint16_t prvThermCurveDuty(float32_t hs){//散热器曲线前馈(与 FanController 同一张 fan_curve_0)
  uint16_t i;
  float32_t span;
  float32_t ratio;

  if((uint16_t)CONFIG_FAN_CURVE_POINTS < 2U){
    return (uint16_t)CONFIG_THERM_MIN_DUTY;
  }
  if(hs <= fan_curve_0[0].temperature){
    return (uint16_t)fan_curve_0[0].speed;
  }
  if(hs >= fan_curve_0[(uint16_t)CONFIG_FAN_CURVE_POINTS - 1U].temperature){
    return (uint16_t)fan_curve_0[(uint16_t)CONFIG_FAN_CURVE_POINTS - 1U].speed;
  }
  for(i = 0U; (uint16_t)(i + 1U) < (uint16_t)CONFIG_FAN_CURVE_POINTS; i++){
    if((hs >= fan_curve_0[i].temperature) && (hs <= fan_curve_0[i + 1U].temperature)){
      span = fan_curve_0[i + 1U].temperature - fan_curve_0[i].temperature;
      if(span <= 0.0f){
        return (uint16_t)fan_curve_0[i].speed;
      }
      ratio = (hs - fan_curve_0[i].temperature) / span;
      return (uint16_t)((float32_t)fan_curve_0[i].speed +
                        ratio * ((float32_t)fan_curve_0[i + 1U].speed -
                                 (float32_t)fan_curve_0[i].speed));
    }
  }
  return (uint16_t)CONFIG_THERM_MIN_DUTY;
}

uint16_t laserThermalMinDuty(void){//最低噪音占空比: EPROM 标定值与 fan_cal 下限取大
  uint16_t floorDuty = (uint16_t)CONFIG_THERM_MIN_DUTY;

  if((deviceConfig.thermCalMagic == DEVICE_CFG_THERM_CAL_MAGIC) &&
     (deviceConfig.thermMinDuty > 0U) && (deviceConfig.thermMinDuty <= 100U)){
    floorDuty = (uint16_t)deviceConfig.thermMinDuty;
  }
  if((uint16_t)AutoFan0.min_speed > floorDuty){
    floorDuty = (uint16_t)AutoFan0.min_speed;
  }
  if(floorDuty > (uint16_t)CONFIG_THERM_MAX_DUTY){
    floorDuty = (uint16_t)CONFIG_THERM_MAX_DUTY;
  }
  if(floorDuty > 100U){
    floorDuty = 100U;
  }
  return floorDuty;
}

#if (CONFIG_THERM_FAN0_RPM_TRACK == 1)
// ----------------------------------------------------------------------------
// DEF-PID-016: 档位(0..100) -> 目标 RPM -> 转速环 PI -> 实际占空比
//   本板实物风扇的"占空比-转速"不是线性: 实测 <=15% 恒定 1440rpm, 20% 直接跳到 4080rpm
//   (接近 CONFIG_FAN0_RPM_MAX). a0b3 把曲线/助推给出的档位当占空比直出, 待机档位=曲线首点
//   20% 就落到满速区, 与客户"升级后待机风扇一直最高转速"完全吻合。
//   这里复用 a0b2 的语义: 档位只代表目标转速, 具体占空比由测速闭环落到硬件。
//   测速失效(长时间无 FG 脉冲)时回退"档位直出", 散热优先。
static uint16_t prvThermLevelToRpm(uint16_t level){//档位映射为目标转速(与 FanController_RunFeedback 同一口径)
  uint16_t minS = (uint16_t)AutoFan0.min_speed;
  uint16_t maxS = (uint16_t)AutoFan0.max_speed;
  uint16_t rpmMin = (uint16_t)AutoFan0.rpm_min;
  uint16_t rpmMax = (uint16_t)AutoFan0.rpm_max;

  if(level == 0U){
    return 0U;
  }
  if(maxS <= minS){
    return rpmMax;
  }
  if(level <= minS){
    return rpmMin;
  }
  if(level >= maxS){
    return rpmMax;
  }
  return (uint16_t)((uint32_t)rpmMin +
                    ((uint32_t)(rpmMax - rpmMin) * (uint32_t)(level - minS)) /
                    (uint32_t)(maxS - minS));
}

static void prvThermFan0Track(uint16_t level){//把档位落到真实占空比(每 250ms 一次)
  uint16_t targetRpm;
  uint16_t actualRpm;
  uint16_t step = (uint16_t)CONFIG_THERM_RPM_STEP_DUTY;
  uint16_t deadband = (uint16_t)CONFIG_THERM_RPM_DEADBAND;
  uint32_t now = HAL_GetTick();

  if(level >= (uint16_t)CONFIG_THERM_MAX_DUTY){//档位到上限: 直接满速, 避免标定偏差限制散热能力
    s_thermDuty = (uint16_t)CONFIG_THERM_MAX_DUTY;
    s_thermNoPulseFrom = 0U;
    return;
  }
  if(s_thermRpmFallback != 0U){//测速已判失效: 档位直出, 不再调节
    s_thermDuty = level;
    return;
  }

  targetRpm = prvThermLevelToRpm(level);
  actualRpm = getFanRpm(FAN_CH0);

  if(actualRpm == 0U){//无 FG 脉冲: 先按档位逐步抬升尝试起转, 超时才判测速失效
    if(s_thermNoPulseFrom == 0U){
      s_thermNoPulseFrom = now;
    }
    if((now - s_thermNoPulseFrom) >= (uint32_t)CONFIG_FAN0_TACH_TIMEOUT_MS){
      s_thermRpmFallback = 1U;
      s_thermDuty = level;
      printf("WARN %s:%d fan0 tach lost after %lu ms => open-loop level=%u%%\n",
             __FILE__, __LINE__, (unsigned long)CONFIG_FAN0_TACH_TIMEOUT_MS, (unsigned)level);
      return;
    }
    if(s_thermDuty < level){
      s_thermDuty = (uint16_t)(s_thermDuty + step);
      if(s_thermDuty > level){
        s_thermDuty = level;
      }
    }
    return;
  }
  s_thermNoPulseFrom = 0U;

  if((actualRpm + deadband) < targetRpm){//欠速: 加占空比
    s_thermDuty = (uint16_t)(s_thermDuty + step);
  }
  else if(actualRpm > (targetRpm + deadband)){//超速: 减占空比(已到 0 就保持, 由最低转速托底)
    if(s_thermDuty > step){
      s_thermDuty = (uint16_t)(s_thermDuty - step);
    }
    else{
      s_thermDuty = 0U;
    }
  }
  if(s_thermDuty > (uint16_t)CONFIG_THERM_MAX_DUTY){
    s_thermDuty = (uint16_t)CONFIG_THERM_MAX_DUTY;
  }
}
#endif

void laserThermalInit(void){
  GPIO_InitTypeDef gpio;

  s_thermDuty = laserThermalMinDuty();
  s_thermLevel = s_thermDuty;//上电档位=最低噪音档, 真实占空比由转速环从当前值收敛
  s_thermNoPulseFrom = 0U;
  s_thermRpmFallback = 0U;
  s_thermTrim = 0;
  s_thermHsFilt = 0.0f;
  s_thermDiodeFilt = 0.0f;
  s_thermFiltInit = 0U;
  s_thermTrimTick = HAL_GetTick();
  s_thermCalBusy = 0U;
  laserThermalLaserOff();//安全优先: 上电不保留任何台架出光状态
  // 急停 PB1 -> EXTI1 上升沿: 正常态短接 GND(低电平), 悬空/按下被上拉为高电平。
  // 打开内部上拉, 保证"急停线断了"也能确定性进入急停态(G5 无独立于软件的急停回路)。
  gpio.Pin = ESTOP_NC_Pin;
  gpio.Mode = GPIO_MODE_IT_RISING;
  gpio.Pull = GPIO_PULLUP;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(ESTOP_NC_GPIO_Port, &gpio);
  HAL_NVIC_SetPriority(EXTI1_IRQn, 0U, 0U);//最高优先级, ISR 只做寄存器级关断不调 RTOS API
  HAL_NVIC_EnableIRQ(EXTI1_IRQn);
  NVRAM0[EM_FAN0_SET_SPEED] = (int16_t)s_thermDuty;
  printf("%s,%d,%s:therm min duty=%u%% (magic=%s)\n", __FILE__, __LINE__, __func__,
         (unsigned)s_thermDuty,
         (deviceConfig.thermCalMagic == DEVICE_CFG_THERM_CAL_MAGIC) ? "calibrated" : "preset");
}

uint8_t laserThermalLaserOn(uint16_t dacCode, uint32_t holdMs){
  return prvBenchLaserOn(0U, dacCode, (uint16_t)CONFIG_THERM_CAL_LASER_DAC_MAX,
                         holdMs, (uint32_t)CONFIG_THERM_CAL_LASER_MAX_SEC * 1000U);
}

// 功率标定(pwr_cal)专用: 与 therm_cal 共用同一个出光状态与 250ms 独立复查,
// 唯一差别是 DAC 上限与出光时限按用途传入(功率标定要走到满码, 且整轮一次开光跑完再关)。
uint8_t laserBenchLaserOn(uint8_t lasCh, uint16_t dacCode, uint16_t dacMax, uint32_t holdMs){
  return prvBenchLaserOn(lasCh, dacCode, dacMax, holdMs,
                         (uint32_t)CONFIG_PWR_CAL_LASER_MAX_SEC * 1000U);
}

// 出光中直接改码(不关光): 功率标定逐点升码用。只在标的出光态有效, 上限仍受 DAC 硬上限约束。
uint8_t laserBenchLaserSetDac(uint16_t dacCode){
  if(s_thermLaserOn == 0U){
    return 1U;//未出光
  }
  if((dacCode == 0U) || (dacCode > (uint16_t)CONFIG_PWR_CAL_DAC_MAX)){
    return 3U;
  }
  if(s_thermLaserCh == 0U){
    NVRAM0[SPREG_DAC_0] = (int16_t)(dacCode & 0x0FFFU);
    UPDAC0();
  }
  else{
    NVRAM0[SPREG_DAC_1] = (int16_t)(dacCode & 0x0FFFU);
    UPDAC1();
  }
  s_thermLaserDac = (uint16_t)(dacCode & 0x0FFFU);
  printf("%s,%d,%s:bench laser code=%u\n", __FILE__, __LINE__, __func__, (unsigned)s_thermLaserDac);
  return 0U;
}

uint8_t laserBenchLaserCh(void){
  return s_thermLaserCh;
}

void laserThermalLaserOff(void){
  uint8_t wasOn = s_thermLaserOn;

  SET_LASER_CH0_OFF;
  SET_LASER_CH1_OFF;
  NVRAM0[SPREG_DAC_0] = 0;
  UPDAC0();
  NVRAM0[SPREG_DAC_1] = 0;
  UPDAC1();
  s_thermLaserOn = 0U;
  s_thermLaserDeadline = 0U;
  s_thermLaserDac = 0U;
  s_thermLaserCh = 0U;
  if(wasOn != 0U){
    printf("%s,%d,%s:therm cal laser OFF\n", __FILE__, __LINE__, __func__);
  }
}

uint8_t laserThermalLaserIsOn(void){
  return s_thermLaserOn;
}

// 急停硬实时兜底: G5 板**没有**独立于软件的急停回路, 急停信号只经 MCU。
// PB1 正常态是短接到 GND(低电平), 悬空/按下时被上拉到高电平 -> 上升沿进 EXTI1。
// ISR 只做寄存器级关断(清 LD0/LD1 使能), 不调 HAL 阻塞函数/printf; DAC 清零与日志留给主循环。
void EXTI1_IRQHandler(void){
  if(__HAL_GPIO_EXTI_GET_IT(ESTOP_NC_Pin) != 0x00U){
    __HAL_GPIO_EXTI_CLEAR_IT(ESTOP_NC_Pin);
    SET_LASER_CH0_OFF;
    SET_LASER_CH1_OFF;
    s_thermLaserOn = 0U;
    s_estopIsrHit = 1U;
  }
}

// 主循环把 ISR 的硬关中断补成完整关光(清 DAC + 关 GPIO), 并留一条日志
static void prvEstopIsrService(void){
  if(s_estopIsrHit == 0U){
    return;
  }
  s_estopIsrHit = 0U;
  laserThermalLaserOff();
  printf("%s,%d,%s:laser hard-off by estop EXTI (PB1 high)\n", __FILE__, __LINE__, __func__);
}

uint32_t laserThermalLaserRemainMs(void){
  int32_t left;

  if(s_thermLaserOn == 0U){
    return 0U;
  }
  left = (int32_t)(s_thermLaserDeadline - HAL_GetTick());
  return (left > 0) ? (uint32_t)left : 0U;
}

static void prvThermLaserSafety(void){//出光安全复查(250ms, 与 CLI 解耦)
  prvEstopIsrService();//急停 EXTI 已在 ISR 里硬关光, 这里补清 DAC 并留日志
  if(s_thermLaserOn == 0U){
    return;
  }
  if((int32_t)(HAL_GetTick() - s_thermLaserDeadline) >= 0){
    laserThermalLaserOff();
    printf("%s,%d,%s:therm cal laser auto-off (time up)\n", __FILE__, __LINE__, __func__);
    return;
  }
  if(LD(R_ESTOP)){
    laserThermalLaserOff();
    printf("%s,%d,%s:therm cal laser auto-off (estop pressed)\n", __FILE__, __LINE__, __func__);
    return;
  }
  if(LD(R_TEMP_FAULT) || LD(R_INTERLOCK)){
    laserThermalLaserOff();
    printf("%s,%d,%s:therm cal laser auto-off (fault/interlock)\n", __FILE__, __LINE__, __func__);
    return;
  }
  if(NVRAM0[EM_LASER_A_DIODE_TEMP] >=
     (int16_t)(CONFIG_LASER_A_DIODE_TEMP_HIGH - CONFIG_THERM_LASER_SAFE_MARGIN_K10)){
    laserThermalLaserOff();
    printf("%s,%d,%s:therm cal laser auto-off (diode near high limit)\n",
           __FILE__, __LINE__, __func__);
  }
}

void laserThermalCalSetBusy(uint8_t busy){
  s_thermCalBusy = (busy != 0U) ? 1U : 0U;
  sPlcFanCalBusySet(s_thermCalBusy);//温控环的 setFanSpeed 同步忽略 FAN0 写入
}

uint8_t laserThermalCalBusy(void){
  return s_thermCalBusy;
}

void laserThermalCalSetDuty(uint16_t duty){
  if(duty > 100U){
    duty = 100U;
  }
  sPlcFanCalSetDuty((uint32_t)duty);
  s_thermDuty = duty;
  NVRAM0[EM_FAN0_SET_SPEED] = (int16_t)duty;
}

uint16_t laserThermalGetDuty(void){
  return s_thermDuty;
}

uint16_t laserThermalGetLevel(void){
  return s_thermLevel;
}

#if CONFIG_USING_NN_PID == 1
// NN-PID 参数读写(千分之一单位): 只给 therm_cal tune / pid 命令与开机应用使用
void laserThermalPidGet(uint16_t *kMilli, uint16_t *eta1Milli, uint16_t *eta2Milli,
                        uint16_t *eta3Milli, uint16_t *deadbandMilli){
  if(kMilli != NULL){ *kMilli = (uint16_t)(NNPid_A.k_neuron * 1000.0F + 0.5F); }
  if(eta1Milli != NULL){ *eta1Milli = (uint16_t)(NNPid_A.eta1 * 1000.0F + 0.5F); }
  if(eta2Milli != NULL){ *eta2Milli = (uint16_t)(NNPid_A.eta2 * 1000.0F + 0.5F); }
  if(eta3Milli != NULL){ *eta3Milli = (uint16_t)(NNPid_A.eta3 * 1000.0F + 0.5F); }
  if(deadbandMilli != NULL){ *deadbandMilli = (uint16_t)(NNPid_A.learn_deadband * 1000.0F + 0.5F); }
}

void laserThermalPidSet(uint16_t kMilli, uint16_t eta1Milli, uint16_t eta2Milli,
                        uint16_t eta3Milli, uint16_t deadbandMilli){
  NNPid_A.k_neuron       = (float)kMilli / 1000.0F;
  NNPid_A.eta1           = (float)eta1Milli / 1000.0F;
  NNPid_A.eta2           = (float)eta2Milli / 1000.0F;
  NNPid_A.eta3           = (float)eta3Milli / 1000.0F;
  NNPid_A.learn_deadband = (float)deadbandMilli / 1000.0F;
}
#endif

void laserThermalTick(void){//250ms: 出光安全复查 + 控制律
  uint16_t floorDuty;
  uint16_t baseDuty;
  uint16_t assistDiode = 0U;
  uint16_t assistTec = 0U;
  uint16_t demand;
  uint16_t maxDuty;
  uint16_t tecOut;
  uint16_t tecPct;
  int16_t  err010;
  int32_t  wantDuty;
  float32_t alpha;

  prvThermLaserSafety();
  if(s_thermCalBusy != 0U){
    return;//标定期间由 CLI 独占 FAN0
  }
  if(LD(R_TEMP_FAULT)){
    s_thermLevel = 100U;
    s_thermDuty = 100U;
    s_thermNoPulseFrom = 0U;
    NVRAM0[EM_FAN0_SET_SPEED] = 100;
    return;
  }

  alpha = (float32_t)CONFIG_THERM_TEMP_ALPHA / 10.0f;
  if(s_thermFiltInit == 0U){
    s_thermHsFilt = (float32_t)NVRAM0[EM_HT0_TEMP] / 10.0f;
    s_thermDiodeFilt = (float32_t)NVRAM0[EM_LASER_A_DIODE_TEMP] / 10.0f;
    s_thermFiltInit = 1U;
  }
  else{
    s_thermHsFilt = s_thermHsFilt * (1.0f - alpha) +
                    ((float32_t)NVRAM0[EM_HT0_TEMP] / 10.0f) * alpha;
    s_thermDiodeFilt = s_thermDiodeFilt * (1.0f - alpha) +
                       ((float32_t)NVRAM0[EM_LASER_A_DIODE_TEMP] / 10.0f) * alpha;
  }

  floorDuty = laserThermalMinDuty();
  baseDuty = prvThermCurveDuty(s_thermHsFilt);

  // 出光/待机两级上限: 未出光时只允许到 CONFIG_THERM_IDLE_MAX_DUTY, 出光才放开到 MAX。
  // 语义是"档位上限"(目标转速), 不是真实占空比 —— 真实占空比由 prvThermFan0Track() 落到硬件。
  // 例外: 上面的 R_TEMP_FAULT 分支仍直接给 100%, 那是过温保护, 不受本上限约束。
  if(sPlcLaserIsEmitting() != 0U){
    maxDuty = (uint16_t)CONFIG_THERM_MAX_DUTY;
  }
  else{
    maxDuty = (uint16_t)CONFIG_THERM_IDLE_MAX_DUTY;
  }
  if(maxDuty > (uint16_t)CONFIG_THERM_MAX_DUTY){
    maxDuty = (uint16_t)CONFIG_THERM_MAX_DUTY;
  }
  if(maxDuty < floorDuty){//待机上限不得低于最低噪音下限, 否则会把风扇压进堵转/启停区
    maxDuty = floorDuty;
  }

  // 管芯超温助推: 误差按 0.1K 计, 增益按每 K 的占空比
  err010 = (int16_t)(NVRAM0[EM_LASER_A_DIODE_TEMP] - deviceConfig.laserDiodeA_Temp);
  if(err010 > (int16_t)CONFIG_THERM_DIODE_TOL_K10){
    assistDiode = (uint16_t)(((int32_t)(err010 - (int16_t)CONFIG_THERM_DIODE_TOL_K10) *
                              (int32_t)CONFIG_THERM_DIODE_GAIN) / 10);
    if(assistDiode > (uint16_t)CONFIG_THERM_DIODE_ASSIST_MAX){
      assistDiode = (uint16_t)CONFIG_THERM_DIODE_ASSIST_MAX;
    }
  }

  // TEC 制冷强度助推: 强度越高说明热负荷越大
  tecOut = (uint16_t)NVRAM0[EM_TPID0_OUT];
  if(tecOut > (uint16_t)CONFIG_TEMP_CTL_OUT_MAX){
    tecOut = (uint16_t)CONFIG_TEMP_CTL_OUT_MAX;
  }
  tecPct = (uint16_t)(((uint32_t)tecOut * 100U + (uint32_t)(CONFIG_TEMP_CTL_OUT_MAX / 2)) /
                      (uint32_t)CONFIG_TEMP_CTL_OUT_MAX);
  if(tecPct > (uint16_t)CONFIG_THERM_TEC_START_PCT){
    assistTec = (uint16_t)(((tecPct - (uint16_t)CONFIG_THERM_TEC_START_PCT) *
                            (uint16_t)CONFIG_THERM_TEC_GAIN) / 100U);
    if(assistTec > (uint16_t)CONFIG_THERM_TEC_ASSIST_MAX){
      assistTec = (uint16_t)CONFIG_THERM_TEC_ASSIST_MAX;
    }
  }

  demand = (uint16_t)(baseDuty + assistDiode + assistTec);
  if(demand < floorDuty){
    demand = floorDuty;
  }
  if(demand > maxDuty){
    demand = maxDuty;
  }

  // 慢速降噪修整: 只在死区外动, 降比升慢, 避免风扇来回摆
  if((HAL_GetTick() - s_thermTrimTick) >= (uint32_t)CONFIG_THERM_TRIM_PERIOD_MS){
    s_thermTrimTick = HAL_GetTick();
    if(err010 > (int16_t)CONFIG_THERM_HOLD_K10){
      s_thermTrim += (int16_t)CONFIG_THERM_TRIM_UP;
    }
    else if(err010 < -(int16_t)CONFIG_THERM_HOLD_K10){
      s_thermTrim -= (int16_t)CONFIG_THERM_TRIM_DOWN;
    }
    if(s_thermTrim > (int16_t)CONFIG_THERM_TRIM_MAX){
      s_thermTrim = (int16_t)CONFIG_THERM_TRIM_MAX;
    }
    if(s_thermTrim < (int16_t)CONFIG_THERM_TRIM_MIN){
      s_thermTrim = (int16_t)CONFIG_THERM_TRIM_MIN;
    }
  }

  wantDuty = (int32_t)demand + (int32_t)s_thermTrim;
  // 单拍限步: 升 5%/拍、降 5%/拍, 防止助推项跳变直接拉爆噪音(限的是"档位", 不是真实占空比)
  if(wantDuty > ((int32_t)s_thermLevel + 5)){
    wantDuty = (int32_t)s_thermLevel + 5;
  }
  if(wantDuty < ((int32_t)s_thermLevel - 5)){
    wantDuty = (int32_t)s_thermLevel - 5;
  }
  if(wantDuty < (int32_t)floorDuty){
    wantDuty = (int32_t)floorDuty;
  }
  if(wantDuty > (int32_t)maxDuty){
    wantDuty = (int32_t)maxDuty;
  }
  if(wantDuty < 0){
    wantDuty = 0;
  }
  s_thermLevel = (uint16_t)wantDuty;
#if (CONFIG_THERM_FAN0_RPM_TRACK == 1)
  // DEF-PID-016: 档位只代表目标转速, 真实占空比由转速环落到硬件(本板 15%->20% 有陡跳变)
  prvThermFan0Track(s_thermLevel);
#else
  s_thermDuty = s_thermLevel;
#endif
  NVRAM0[EM_FAN0_SET_SPEED] = (int16_t)s_thermDuty;
}
#endif
// ***************************************************************************
void tempControlInit(void){
  fanTachInit();
#if CONFIG_FAN_CLOSED_LOOP && !CONFIG_THERM_CTL_ENABLE
  s_fanTachLastPulseTick = HAL_GetTick();
#endif
#if (CONFIG_USING_CLASSIC_PID == 1)
  //Kp/Ki/Kd 与输出量程、控制周期全部取自板级温控表
  PID_Init(&ClassicPid_A, CONFIG_TEMP_CTL_CLASSIC_KP, CONFIG_TEMP_CTL_CLASSIC_KI,
           CONFIG_TEMP_CTL_CLASSIC_KD, CONFIG_TEMP_CTL_PERIOD_MS, CONFIG_TEMP_CTL_OUT_MAX);
#endif

#if CONFIG_USING_FUZZY_PID == 1
  FuzzyPID_Init(&FuzzyPid_A,
                  2.2f, 0.1f, 0.1f,  // 基础 Kp, Ki, Kd
                  0, CONFIG_TEMP_CTL_OUT_MAX,            // 输出限幅(计数)
                  500.0f,             // 积分限幅
                  1000,                // 控制周期 200ms
                  1,                 // 误差范围 ±10℃
                  1);                // 误差变化率范围 ±1℃/s
#endif

#if CONFIG_USING_SMART_PID == 1
 SmartPID_Init(&SmartPid_A, (float_t)deviceConfig.laserDiodeA_Temp / 10.0F);

#endif
#if CONFIG_USING_NN_PID == 1
  NNPid_Init(&NNPid_A, (float_t)deviceConfig.laserDiodeA_Temp / 10.0F);
  //板级整定覆盖: lib/nn_pid.c 的默认值是跨项目通用值, 本板必须用参数表里的实测标定值
  NNPid_A.k_neuron          = (float)CONFIG_TEMP_CTL_K_MILLI / 1000.0F;
  NNPid_A.eta1              = (float)CONFIG_TEMP_CTL_ETA1_MILLI / 1000.0F;
  NNPid_A.eta2              = (float)CONFIG_TEMP_CTL_ETA2_MILLI / 1000.0F;
  NNPid_A.eta3              = (float)CONFIG_TEMP_CTL_ETA3_MILLI / 1000.0F;
  NNPid_A.learn_deadband    = (float)CONFIG_TEMP_CTL_DEADBAND_MILLI / 1000.0F;
  // EPROM 自动整定值优先(therm_cal tune 落盘): magic 有效且数值在合理区间才覆盖板级默认
  if((deviceConfig.thermPidMagic == (uint16_t)DEVICE_CFG_THERM_PID_MAGIC) &&
     (deviceConfig.thermPidKMilli >= (uint16_t)CONFIG_THERM_CAL_TUNE_K_MIN) &&
     (deviceConfig.thermPidKMilli <= (uint16_t)CONFIG_THERM_CAL_TUNE_K_MAX) &&
     (deviceConfig.thermPidEta1Milli >= 1U) && (deviceConfig.thermPidEta2Milli >= 1U) &&
     (deviceConfig.thermPidEta3Milli >= 1U) &&
     (deviceConfig.thermPidDeadbandMilli >= 50U) && (deviceConfig.thermPidDeadbandMilli <= 400U)){
    NNPid_A.k_neuron       = (float)deviceConfig.thermPidKMilli / 1000.0F;
    NNPid_A.eta1           = (float)deviceConfig.thermPidEta1Milli / 1000.0F;
    NNPid_A.eta2           = (float)deviceConfig.thermPidEta2Milli / 1000.0F;
    NNPid_A.eta3           = (float)deviceConfig.thermPidEta3Milli / 1000.0F;
    NNPid_A.learn_deadband = (float)deviceConfig.thermPidDeadbandMilli / 1000.0F;
  }
#endif
  FanController_Init(&AutoFan0, fan_curve_0, CONFIG_FAN_CURVE_POINTS, 3, 0.3f, 10, 100);//初始化风扇控制器（核心算法与硬件接口绑定）
  FanController_Init(&AutoFan1, fan_curve_1, CONFIG_FAN_CURVE_POINTS, 3, 0.3f, 10, 100);//初始化风扇控制器（核心算法与硬件接口绑定）
  FanController_Init(&AutoFan2, fan_curve_2, CONFIG_FAN_CURVE_POINTS, 3, 0.3f, 10, 100);//初始化风扇控制器（核心算法与硬件接口绑定）
  FanController_Init(&AutoFan3, fan_curve_3, CONFIG_FAN_CURVE_POINTS, 3, 0.3f, 10, 100);//初始化风扇控制器（核心算法与硬件接口绑定）
  FanController_Init(&AutoFan4, fan_curve_4, CONFIG_FAN_CURVE_POINTS, 3, 0.3f, 10, 100);//初始化风扇控制器（核心算法与硬件接口绑定）
  FanController_Init(&AutoFan5, fan_curve_5, CONFIG_FAN_CURVE_POINTS, 3, 0.3f, 10, 100);//初始化风扇控制器（核心算法与硬件接口绑定）
  FanController_Init(&AutoFan6, fan_curve_6, CONFIG_FAN_CURVE_POINTS, 3, 0.3f, 10, 100);//初始化风扇控制器（核心算法与硬件接口绑定）
  FanController_Init(&AutoFan7, fan_curve_7, CONFIG_FAN_CURVE_POINTS, 3, 0.3f, 10, 100);//初始化风扇控制器（核心算法与硬件接口绑定）

#if CONFIG_FAN_CLOSED_LOOP
  //试验性闭环: 仅 FAN0 有 FG 测速, 其余通道保持开环。
  //标定值取自 EPROM(fan_cal run 写入); 未标定时内部回退 CONFIG_FAN0_RPM_MIN/MAX。
  fanCalApply();
#endif
#if CONFIG_THERM_CTL_ENABLE
  laserThermalInit();//激光热管理: 起步于最低噪音占空比, 并确保台架出光处于关断
#endif
}

#if (CONFIG_TEMP_CTL_PREDICT_S10 > 0)
// 斜率预测反馈: 返回 T + τ·dT/dt, 用 2s 量级超前量抵消二极管—TEC 的热滞后。
// 斜率按控制周期差分后做一阶滤波, 抑制 0.1℃ 量化噪声被放大。
static float32_t prv_predictTemp(float32_t tNow){
  static float32_t s_prevTemp = 0.0f;
  static float32_t s_rate = 0.0f;
  static uint8_t s_first = 1;
  float32_t rate;

  if(s_first != 0U){
    s_prevTemp = tNow;
    s_first = 0U;
  }
  rate = (tNow - s_prevTemp) * (1000.0f / (float32_t)CONFIG_TEMP_CTL_PERIOD_MS);//按板级节拍换算成 K/s
  s_rate = 0.5f * s_rate + 0.5f * rate;
  s_prevTemp = tNow;
  return tNow + (((float32_t)CONFIG_TEMP_CTL_PREDICT_S10 / 10.0f) * s_rate);
}
#endif

void tempControlLoop(void){//温度风扇控制循环
  //温控执行 激光等待发射及错误状态启动温控
#if (CONFIG_TEMP_CTL_HW_DAC == 1)
  if(LDP(SPCOIL_PS250MS) || LDN(SPCOIL_PS250MS)){//PS 位是 FLIP 位, LDP/LDN 都要判才是真实 250ms 节拍(原仅 LDP 实为 500ms)
#else
  if(LDP(SPCOIL_PS250MS)){//软件 PWM 旧板沿用原 500ms 实际节拍, 不改其行为
#endif
    fanTachSample();
    NVRAM0[EM_FAN0_GET_SPEED] = (int16_t)getFanRpm(FAN_CH0);//同步诊断页实际转速
#if CONFIG_THERM_CTL_ENABLE
    //激光热管理接管 FAN0 占空比: 先做出光安全复查, 再按"散热器前馈+管芯助推+TEC 助推+降噪修整"
    //算出占空比写入 EM_FAN0_SET_SPEED(R_TEMP_FAULT 分支在此直接给 100%)
    laserThermalTick();
#endif
    if(LD(R_TEMP_FAULT)){//温度异常无条件打开风扇
        NVRAM0[EM_FAN0_SET_SPEED] = 100;
    }
    else{
      AutoFan0.current_temp = ((float32_t)NVRAM0[EM_HT0_TEMP] / 10.0F);//关联温度
      AutoFan1.current_temp = ((float32_t)NVRAM0[EM_HT1_TEMP] / 10.0F);//关联温度
      AutoFan2.current_temp = ((float32_t)NVRAM0[EM_HT2_TEMP] / 10.0F);//关联温度
      AutoFan3.current_temp = ((float32_t)NVRAM0[EM_HT3_TEMP] / 10.0F);//关联温度
      AutoFan4.current_temp = ((float32_t)NVRAM0[EM_HT1_TEMP] / 10.0F);//关联温度
      AutoFan5.current_temp = ((float32_t)NVRAM0[EM_AMBIENT0_TEMP] / 10.0F);//关联温度->环境进风温度
      AutoFan6.current_temp = ((float32_t)NVRAM0[EM_HWATER_TEMP] / 10.0F);//关联温度->热水温度
      AutoFan7.current_temp = ((float32_t)NVRAM0[EM_HDC1080_TEMP] / 10.0F);//关联温度->板载传感器温度

#if CONFIG_THERM_CTL_ENABLE
      //FAN0 占空比已由 laserThermalTick() 决定, 此处不跑散热器曲线与转速闭环
#else
#if CONFIG_FAN_CLOSED_LOOP
      uint16_t fanRpm0 = (uint16_t)NVRAM0[EM_FAN0_GET_SPEED];
      uint8_t fanTachValid = 1;
      uint32_t nowTick = HAL_GetTick();
      if(fanRpm0 > 0){
        s_fanTachLastPulseTick = nowTick;
      }
      else if((AutoFan0.target_speed > AutoFan0.min_speed) &&
              ((nowTick - s_fanTachLastPulseTick) > CONFIG_FAN0_TACH_TIMEOUT_MS)){
        fanTachValid = 0;//长时间无 FG 脉冲, 回退开环
      }
      FanController_RunFeedback(&AutoFan0, fanRpm0, fanTachValid);// 更新风扇闭环控制
#else
      FanController_Run(&AutoFan0);// 更新风扇控制
#endif
#endif
      FanController_Run(&AutoFan1);// 更新风扇控制
      FanController_Run(&AutoFan2);// 更新风扇控制
      FanController_Run(&AutoFan3);// 更新风扇控制
      FanController_Run(&AutoFan4);// 更新风扇控制
      FanController_Run(&AutoFan5);// 更新风扇控制
      FanController_Run(&AutoFan6);// 更新风扇控制
      FanController_Run(&AutoFan7);// 更新风扇控制

#if !CONFIG_THERM_CTL_ENABLE
      NVRAM0[EM_FAN0_SET_SPEED] = AutoFan0.current_speed;
#endif
      NVRAM0[EM_FAN1_SET_SPEED] = AutoFan1.current_speed;
      NVRAM0[EM_FAN2_SET_SPEED] = AutoFan2.current_speed;
      NVRAM0[EM_FAN3_SET_SPEED] = AutoFan3.current_speed;
      NVRAM0[EM_FAN4_SET_SPEED] = AutoFan4.current_speed;
      NVRAM0[EM_FAN5_SET_SPEED] = AutoFan5.current_speed;
      NVRAM0[EM_FAN6_SET_SPEED] = AutoFan6.current_speed;
      NVRAM0[EM_FAN7_SET_SPEED] = AutoFan7.current_speed;
    }
    setFanSpeed(FAN_CH0, NVRAM0[EM_FAN0_SET_SPEED]);
    setFanSpeed(FAN_CH1, NVRAM0[EM_FAN1_SET_SPEED]);
    setFanSpeed(FAN_CH2, NVRAM0[EM_FAN2_SET_SPEED]);
    setFanSpeed(FAN_CH3, NVRAM0[EM_FAN3_SET_SPEED]);
    setFanSpeed(FAN_CH4, NVRAM0[EM_FAN4_SET_SPEED]);
    setFanSpeed(FAN_CH5, NVRAM0[EM_FAN5_SET_SPEED]);
    setFanSpeed(FAN_CH6, NVRAM0[EM_FAN6_SET_SPEED]);
    setFanSpeed(FAN_CH7, NVRAM0[EM_FAN7_SET_SPEED]);

    // 目标温度(0.1℃): 默认取 EPROM 配置, CLI 调参时可用运行期覆盖值
    int16_t tgt010 = (s_tempTargetOverride == TEMP_TARGET_OVERRIDE_NONE)
                     ? (int16_t)deviceConfig.laserDiodeA_Temp : s_tempTargetOverride;

    // 反馈量: 原始温度, 或按斜率外推的预测温度(抵消二极管—TEC 的热滞后, 提前收手)
    // 被控对象实测在 4.9% 电流下仍有约 0.5K/s 降温速率, 滞后约 1.5~2s, 仅靠误差过零
    // 才收手必然反向过冲; 预测量 = T + τ·dT/dt, τ 取板级 CONFIG_TEMP_CTL_PREDICT_S10/10 秒。
    float32_t tempFb;
#if (CONFIG_TEMP_CTL_PREDICT_S10 > 0)
    tempFb = prv_predictTemp((float32_t)NVRAM0[EM_LASER_A_DIODE_TEMP] / 10.0f);
#else
    tempFb = (float32_t)NVRAM0[EM_LASER_A_DIODE_TEMP] / 10.0f;
#endif

#if CONFIG_USING_CLASSIC_PID == 1
    ClassicPid_A.setpoint = tgt010;
    LaserTecOut0 = PID_Compute(&ClassicPid_A, NVRAM0[EM_LASER_A_DIODE_TEMP]);
#endif

#if CONFIG_USING_FUZZY_PID == 1
    FuzzyPID_SetSetpoint(&FuzzyPid_A, tgt010); // 设定目标温度
    LaserTecOut0 = FuzzyPID_Compute(&FuzzyPid_A, NVRAM0[EM_LASER_A_DIODE_TEMP]);
#endif

#if CONFIG_USING_SMART_PID == 1
    //辨识未完成期间，保持小功率输出或零输出，等待辨识结束
    float32_t ftmp0 = 0.0f;//辨识/计算输出, 只在启用 SMART PID 时存在(避免未初始化读取)
    if(!SmartPID_Identify(&SmartPid_A, (float32_t)NVRAM0[EM_LASER_A_DIODE_TEMP] / 10.0F, &ftmp0)){
    }
    else{//辨识完成或跳过辨识后，执行常规PID闭环控制
      ftmp0 = SmartPID_Compute(&SmartPid_A, (float32_t)NVRAM0[EM_LASER_A_DIODE_TEMP]);
    }
    LaserTecOut0 =(int16_t)(ftmp0 * (float32_t)CONFIG_TEMP_CTL_OUT_MAX);
#endif
#if CONFIG_USING_NN_PID == 1
    NNPid_SetTarget(&NNPid_A, (float_t)tgt010 / 10.0F);
    LaserTecOut0 = (int16_t)(NNPid_Compute(&NNPid_A, tempFb) * (float32_t)CONFIG_TEMP_CTL_OUT_MAX);
#endif
#if (CONFIG_TEMP_CTL_HW_DAC == 1)
    //TEC 制冷电流由 DAC8 直接给定: TIM9 CH2 硬件 PWM -> GP8101C-SH -> 0~10V 模拟电压 -> TEC 驱动
    //(GP8101C: 0~100% 占空比线性转 0~10.05V, 输入 50Hz~50kHz, 12 位设定下占空比误差 <0.2%)
    //本板不使用软件 PWM: 旧实现把 out/20 后交给 10ms 计数器在 Y_TEC 上做占空比调制, 而本板
    //Y_TEC 的门控宏是空宏, 该调制对硬件无效, 只会把 12 位电流设定压成约 25 档, 已删除。
    if(LaserTecOut0 < CONFIG_TEMP_CTL_OUT_MIN){
      LaserTecOut0 = CONFIG_TEMP_CTL_OUT_MIN;
    }
    else if(LaserTecOut0 > CONFIG_TEMP_CTL_OUT_MAX){
      LaserTecOut0 = CONFIG_TEMP_CTL_OUT_MAX;
    }
    if(s_tecOutOverride >= 0){//CLI 台架测试: 固定电流, 覆盖闭环输出
      LaserTecOut0 = s_tecOutOverride;
      if(LaserTecOut0 > CONFIG_TEMP_CTL_OUT_MAX){//台架覆盖值同样受占空比上限约束, 防误设超量程
        LaserTecOut0 = CONFIG_TEMP_CTL_OUT_MAX;
      }
    }
    NVRAM0[EM_TPID0_OUT] = LaserTecOut0;
    NVRAM0[SPREG_DAC_8] = LaserTecOut0;
    NVRAM0[SPREG_DAC_9] = LaserTecOut0;
    if(LaserTecOut0 == 0){
      SET_TEC_CH0_OFF;
      SET_TEC_CH1_OFF;
      SET_TEC_CH2_OFF;
      SET_TEC_CH3_OFF;
      SET_TEC_CH4_OFF;
      SET_TEC_CH5_OFF;
      SET_TEC_CH6_OFF;
      SET_TEC_CH7_OFF;
      RRES(Y_TEC);//Y_TEC 仅作 TEC 通断状态位(供 HMI/监控显示), 不参与电流调制
    }
    else{
      SET_TEC_CH0_ON;
      SET_TEC_CH1_ON;
      SET_TEC_CH2_ON;
      SET_TEC_CH3_ON;
      SET_TEC_CH4_ON;
      SET_TEC_CH5_ON;
      SET_TEC_CH6_ON;
      SET_TEC_CH7_ON;
      SSET(Y_TEC);
    }
    UPDAC8();
    UPDAC9();
#else
    //软件 PWM 旧板(6M3S_JL_FC / LYPE_2V0_M450)沿用原门控路径,
    //本文件的改动不影响其执行器行为。
    NVRAM0[EM_TPID0_OUT] = LaserTecOut0;
    NVRAM0[SPREG_DAC_8] = LaserTecOut0;
    NVRAM0[SPREG_DAC_9] = LaserTecOut0;
    if(LaserTecOut0 <= 0 ){
      SET_TEC_CH0_OFF;
      SET_TEC_CH1_OFF;
      SET_TEC_CH2_OFF;
      SET_TEC_CH3_OFF;
      SET_TEC_CH4_OFF;
      SET_TEC_CH5_OFF;
      SET_TEC_CH6_OFF;
      SET_TEC_CH7_OFF;
    }
    else{
      SET_TEC_CH0_ON;
      SET_TEC_CH1_ON;
      SET_TEC_CH2_ON;
      SET_TEC_CH3_ON;
      SET_TEC_CH4_ON;
      SET_TEC_CH5_ON;
      SET_TEC_CH6_ON;
      SET_TEC_CH7_ON;
    }
    UPDAC8();UPDAC9();
    LaserTecOut0 = LaserTecOut0 / 20;
    LaserTecOutCounter0 = 0;
#endif
  }
#if (CONFIG_TEMP_CTL_HW_DAC == 0)
  if(LaserTecOutCounter0 == 0){
    SSET(Y_TEC);
  }
  if(LDP(SPCOIL_PS10MS)){
    if(LaserTecOutCounter0 >= LaserTecOut0){
      RRES(Y_TEC);
    }
    LaserTecOutCounter0 ++;
  }
#endif
}








