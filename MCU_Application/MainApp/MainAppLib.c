// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "MainAppLib.h"
// **************************************************************************
void addAcousticTime(void){//增加提示时间 +STEP
  NVRAM0[EM_ACOUSTIC_TIME] += NVRAM0[EM_ACOUSTIC_TIME_STEP];
  LIMS16(EM_ACOUSTIC_TIME, EM_ACOUSTIC_TIME_MIN, EM_ACOUSTIC_TIME_MAX);
  NVRAM0[EM_ACOUSTIC_ENERGY] += NVRAM0[EM_ACOUSTIC_ENERGY_STEP];
  LIMS16(EM_ACOUSTIC_ENERGY, EM_ACOUSTIC_ENERGY_MIN, EM_ACOUSTIC_ENERGY_MAX);
}
void decAcousticTime(void){//减小提示时间 -STEP
  NVRAM0[EM_ACOUSTIC_TIME] -= NVRAM0[EM_ACOUSTIC_TIME_STEP];
  LIMS16(EM_ACOUSTIC_TIME, EM_ACOUSTIC_TIME_MIN, EM_ACOUSTIC_TIME_MAX);
  NVRAM0[EM_ACOUSTIC_ENERGY] -= NVRAM0[EM_ACOUSTIC_ENERGY_STEP];
  LIMS16(EM_ACOUSTIC_ENERGY, EM_ACOUSTIC_ENERGY_MIN, EM_ACOUSTIC_ENERGY_MAX);
}
void addAcousticEnergy(void){//增加提示能量 +STEP
  NVRAM0[EM_ACOUSTIC_TIME] += NVRAM0[EM_ACOUSTIC_TIME_STEP];
  LIMS16(EM_ACOUSTIC_TIME, EM_ACOUSTIC_TIME_MIN, EM_ACOUSTIC_TIME_MAX);
  NVRAM0[EM_ACOUSTIC_ENERGY] += NVRAM0[EM_ACOUSTIC_ENERGY_STEP];
  LIMS16(EM_ACOUSTIC_ENERGY, EM_ACOUSTIC_ENERGY_MIN, EM_ACOUSTIC_ENERGY_MAX);
}
void decAcousticEnergy(void){//减小提示能量 -STEP
  NVRAM0[EM_ACOUSTIC_TIME] -= NVRAM0[EM_ACOUSTIC_TIME_STEP];
  LIMS16(EM_ACOUSTIC_TIME, EM_ACOUSTIC_TIME_MIN, EM_ACOUSTIC_TIME_MAX);
  NVRAM0[EM_ACOUSTIC_ENERGY] -= NVRAM0[EM_ACOUSTIC_ENERGY_STEP];
  LIMS16(EM_ACOUSTIC_ENERGY, EM_ACOUSTIC_ENERGY_MIN, EM_ACOUSTIC_ENERGY_MAX);
}

int16_t keyRuleAdd(int16_t ps, int16_t max){//增加
  if(ps >= 1 && ps < 10){
    ps += 1;
  }
  else if(ps >= 10 && ps < 100){
    ps += 10;
  }
  else if(ps >= 100 && ps < 1000){
    ps += 50;
  }
  else if(ps >= 1000 && ps < 32000){
    ps += 1000;
  }
  if(ps >= max){
    ps = max;
  }
  return ps;
}
int16_t keyRuleDec(int16_t ps, int16_t min){//减少
  if(ps > 1 && ps <= 10){
    ps -= 1;
  }
  else if(ps > 10 && ps <= 100){
    ps -= 10;
  }
  else if(ps > 100 && ps <= 1000){
    ps -= 50;
  }
  else if(ps > 1000 && ps <= 32000){
    ps -= 1000;
  }
  if(ps <= min){
    ps = min;
  }
  return ps;
}

void restoreDefault(void){//恢复默认值
#if (CONFIG_DEBUG_NVRAM == 1)
  printf("%s,%d,%s:[DIAG]restoreDefault enter\n",__FILE__, __LINE__, __func__);
#endif
  //清除早期自测/旧布局遗留数据(如0x55填充), 保证恢复写回干净默认值
  memset((uint8_t*)(NVRAM0 + MR_START), 0x0, (CONFIG_MR_SIZE * 2));
  memset((uint8_t*)(NVRAM0 + DM_START), 0x0, (CONFIG_DM_SIZE * 2));
  RRES(MR_FOOSWITCH_HAND_SWITCH);
  RRES(MR_BEEP_TONE);
  RRES(MR_FOOTSWITCH_WIRELESS);//恢复默认: 脚踏来源回到有线
  RRES(R_FOOTSWITCH_PLUG);
  RRES(R_FOOTSWITCH_PRESS);
  RRES(R_HMI_FOOTSWITCH_PRESS);
  RRES(R_EMULATOR_FSW_PRESS);
  RRES(R_FAULT);
  RRES(R_TEMP_FAULT);
  RRES(R_FLOW_FAULT);
  RRES(R_HUMIDITY_FALUT);
  RRES(R_DISABLE_ESTOP_CHECK);
  RRES(R_DISABLE_TEMPERATURE_CHECK);
  RRES(R_DISABLE_FLOW_CHECK);
  RRES(R_DISABLE_HUMIDITY_CHECK);
  RRES(R_DISABLE_FOOTSWITCH_CHECK);
  RRES(R_DISABLE_RFID_CHECK);
  RRES(R_DISABLE_FIBER_PROBE_CHECK);
  RRES(R_DISABLE_AUTO_FAN);
  RRES(R_DISABLE_INTERLOCK_CHECK);

  NVRAM0[DM_BEEM_VOLUME] = CONFIG_BEEM_MAX_VOLUME / 2;
  aimLaserSetLevel(CONFIG_AIM_BRG_MAX);
  NVRAM0[DM_GAIM_BRG] = CONFIG_MAX_LASER_POWER_GAIM;
  NVRAM0[DM_LCD_BRG] = CONFIG_LCD_MAX_DC;
#if defined(APP_CONFIG_WAVE_1470_635) || defined(APP_CONFIG_WAVE_1470_980_635)
  NVRAM0[DM_SCHEME_CLASSIFY] = SCHEME_PHLEBOLOGY;
  NVRAM0[DM_SCHEME_INDEX] = 0;
#endif
#if defined(APP_CONFIG_WAVE_1940_635)
  NVRAM0[DM_SCHEME_CLASSIFY] = SCHEME_CUSTIOM;
  NVRAM0[DM_SCHEME_INDEX] = 0;
#endif

#if defined(APP_CONFIG_WAVE_450_980)
  NVRAM0[DM_SCHEME_CLASSIFY] = SCHEME_CUSTIOM;
  NVRAM0[DM_SCHEME_INDEX] = 0;
#endif

#if defined(APP_CONFIG_WAVE_1940_1470_635)
  NVRAM0[DM_SCHEME_CLASSIFY] = SCHEME_PHLEBOLOGY;
  NVRAM0[DM_SCHEME_INDEX] = 0;
#endif
  FDSAV();//FDRAM全量写回EPROM
  NVFSAVE();//强制NVRAM全量重写EPROM(覆盖损坏字节, 保证下次上电CRC通过)
#if (CONFIG_DEBUG_NVRAM == 1)
  printf("%s,%d,%s:[DIAG]restoreDefault exit (FDSAV+NVFSAVE done)\n",__FILE__, __LINE__, __func__);
#endif
}

static int16_t prvAimLaserLevelClamp(int16_t level){
  if(level < CONFIG_AIM_BRG_MIN){
    level = CONFIG_AIM_BRG_MIN;
  }
  if(level > CONFIG_AIM_BRG_MAX){
    level = CONFIG_AIM_BRG_MAX;
  }
  return level;
}

void aimLaserSetLevel(int16_t level){//公共瞄准亮度逻辑档: 统一存DM_RAIM_BRG, 物理红/绿由板级能力分流
  NVRAM0[DM_RAIM_BRG] = prvAimLaserLevelClamp(level);
}

int8_t aimLaserGetGain(void){
#if (CONFIG_AIM_LASER_GREEN == 1)
  return deviceConfig.greenAimGain;
#else
  return deviceConfig.redAimGain;
#endif
}

void aimLaserSetGain(int16_t gain){
  if(gain < 0){
    gain = 0;
  }
  if(gain > 127){
    gain = 127;
  }
#if (CONFIG_AIM_LASER_GREEN == 1)
  deviceConfig.greenAimGain = (int8_t)gain;
#else
  deviceConfig.redAimGain = (int8_t)gain;
#endif
}

void aimLaserApply(void){
  int16_t level = NVRAM0[DM_RAIM_BRG];
  int16_t code;
  if(level < 0){
    level = 0;
  }
  if(level > CONFIG_AIM_BRG_MAX){
    level = CONFIG_AIM_BRG_MAX;
  }
#if (CONFIG_AIM_LASER_GREEN == 1)
  code = (int16_t)(level * deviceConfig.greenAimGain + deviceConfig.greenAimOffset);
  if(code < 0){
    code = 0;
  }
#if defined(CONFIG_DAC_MAXBIT_CH17)
  if(code > CONFIG_DAC_MAXBIT_CH17){
    code = CONFIG_DAC_MAXBIT_CH17;
  }
#endif
  NVRAM0[SPREG_DAC_17] = code;
  UPDAC17();
#else
  code = (int16_t)(level * deviceConfig.redAimGain + deviceConfig.redAimOffset);
  if(code < 0){
    code = 0;
  }
#if defined(CONFIG_DAC_MAXBIT_CH16)
  if(code > CONFIG_DAC_MAXBIT_CH16){
    code = CONFIG_DAC_MAXBIT_CH16;
  }
#endif
  NVRAM0[SPREG_DAC_16] = code;
  UPDAC16();
#endif
}

void aimLaserOff(void){
  NVRAM0[SPREG_DAC_16] = 0;
  NVRAM0[SPREG_DAC_17] = 0;
  UPDAC16();
  UPDAC17();
  SET_RAIM_SHDN_OFF;
  SET_GAIM_SHDN_OFF;
}

uint8_t getLcdDuty(int16_t LcdBrg){//屏幕亮度值转换为占空比
  uint16_t temp;
  LcdBrg = 100 - LcdBrg;
  if(LcdBrg <= 0)
    LcdBrg = 0;
  if(LcdBrg >= 80)
    LcdBrg = 80;
  temp = LcdBrg * 255;
  temp = temp / 100;
  return (uint8_t)(temp);
}

void updateCustomScheme(uint8_t index){//EM->FD
  uint8_t *psrc, *pdist;
  pdist = (uint8_t*)&FDRAM0[index * (FD_SCHEME_END_0 - FD_SCHEME_START_0 + 1)];
  psrc = (uint8_t*)&NVRAM0[EM_LASER_SCHEME_NAME];
  memcpy(pdist, psrc, ((FD_SCHEME_END_0 - FD_SCHEME_START_0 + 1) * 2));
}

// ---------------------------------------------------------------------------
// 功率标定表反查(第 24 章第 12 条)
// 表 calibrationPwrN[20]: 下标 i 对应"设定 DAC 比例 5(i+1)%"处实测的功率(0.1 W)。
// 反查 = 给目标功率求 DAC 比例: 段内用单调三次 Hermite(PCHIP), 首段(0..5%)保持线性
// (0 W 对应 0% 是假设不是实测, 不用三次外推), 表外一律夹到端点, 表无效一律返回 0 码。
// 全程 float: F405 只有单精度 FPU, double 会退化成软件浮点。
// ---------------------------------------------------------------------------
#define PWR_CAL_POINTS                        (20U)
#define PWR_CAL_STEP_X                        (0.05F) //相邻标定点的 DAC 比例步长(5%)
// 未标定兜底(默认关): 表无效时按"功率/pmax 线性"输出。只有台架临时验证才允许打开,
// 打开的机器等于放弃功率标定, 不得用于治疗。板级可在 AppConfig.h 覆盖本宏。
#ifndef CONFIG_PWR_CAL_FALLBACK_LINEAR
#define CONFIG_PWR_CAL_FALLBACK_LINEAR        0
#endif

// 取某逻辑通道的标定表与量程; 非法通道返回 NULL
// 注意: CONFIG_DAC_MAXBIT_CHn = 0xFFFF 在板级配置里表示"该通道没有物理 DAC"(见 BoardConfig 注释),
// 这种通道一律返回 NULL, 免得拿 65535 当满量程算出越界码值。
static const uint16_t *prv_pwrCalGet(uint8_t ch, deviceConfig_t *pcfg,
                                     int16_t *pmin, int16_t *pmax, uint16_t *pdacMax){
  switch(ch){
#define PWR_CAL_CASE(n)                                                    \
    case LASER_DAC_CHANNEL_CH##n:{                                         \
      *pmin = (int16_t)CONFIG_MIN_LASER_POWER_CH##n;                       \
      *pmax = (int16_t)CONFIG_MAX_LASER_POWER_CH##n;                       \
      *pdacMax = (uint16_t)CONFIG_DAC_MAXBIT_CH##n;                        \
      if(*pdacMax == 0xFFFFU){ return NULL; }                              \
      return pcfg->calibrationPwr##n;                                      \
    }
    PWR_CAL_CASE(0)
    PWR_CAL_CASE(1)
    PWR_CAL_CASE(2)
    PWR_CAL_CASE(3)
    PWR_CAL_CASE(4)
    PWR_CAL_CASE(5)
    PWR_CAL_CASE(6)
    PWR_CAL_CASE(7)
#undef PWR_CAL_CASE
    default:{
      return NULL;
    }
  }
}

// 表能否反查: 首点必须非 0(全 0 / 递增占位表都是未标定), 且严格递增(否则反查不唯一或除零)
static uint8_t prv_pwrCalCheck(const uint16_t *pCal){
  uint32_t i;

  if(pCal == NULL){
    return 0U;
  }
  if(pCal[0] == 0U){
    return 0U;
  }
  for(i = 1U; i < PWR_CAL_POINTS; i++){
    if(pCal[i] <= pCal[i - 1U]){
      return 0U;
    }
  }
  return 1U;
}

// 段 k 的功率跨度(调用前已校验严格递增, 恒 > 0)
static float prv_pwrCalDy(const uint16_t *pCal, uint8_t k){
  return (float)(pCal[k + 1U] - pCal[k]);
}

// 节点 k 处的 dx/dy: 内部用加权调和平均, 端点用三点公式并限幅。
// 这是 PCHIP(Fritsch-Carlson) 的斜率选取, 保证反查曲线单调、不过冲。
static float prv_pwrCalSlope(const uint16_t *pCal, uint8_t k){
  float hPrev, hCur, dCur, m;

  if(k == 0U){
    hCur = prv_pwrCalDy(pCal, 0U);
    hPrev = prv_pwrCalDy(pCal, 1U);//这里借用为 hNext
    dCur = PWR_CAL_STEP_X / hCur;
    m = (((2.0F * hCur) + hPrev) * dCur - (hCur * (PWR_CAL_STEP_X / hPrev))) / (hCur + hPrev);
    if((m * dCur) <= 0.0F){
      return 0.0F;
    }
    if(m > (3.0F * dCur)){
      return 3.0F * dCur;
    }
    return m;
  }
  if(k >= (PWR_CAL_POINTS - 1U)){
    hCur = prv_pwrCalDy(pCal, (uint8_t)(PWR_CAL_POINTS - 2U));
    hPrev = prv_pwrCalDy(pCal, (uint8_t)(PWR_CAL_POINTS - 3U));
    dCur = PWR_CAL_STEP_X / hCur;
    m = (((2.0F * hCur) + hPrev) * dCur - (hCur * (PWR_CAL_STEP_X / hPrev))) / (hCur + hPrev);
    if(m <= 0.0F){
      return 0.0F;
    }
    if(m > (3.0F * dCur)){
      return 3.0F * dCur;
    }
    return m;
  }
  hPrev = prv_pwrCalDy(pCal, (uint8_t)(k - 1U));
  hCur = prv_pwrCalDy(pCal, k);
  {
    float dPrev = PWR_CAL_STEP_X / hPrev;
    float w1 = (2.0F * hCur) + hPrev;
    float w2 = hCur + (2.0F * hPrev);

    dCur = PWR_CAL_STEP_X / hCur;
    if((dPrev * dCur) <= 0.0F){
      return 0.0F;
    }
    return (w1 + w2) / ((w1 / dPrev) + (w2 / dCur));
  }
}

// 目标功率(0.1 W) -> DAC 比例 0..1; 调用方保证 0 < power < pCal[19](末点=满码对应功率)
static float prv_pwrCalRatio(const uint16_t *pCal, float power){
  uint8_t k;
  float y0 = (float)pCal[0];

  if(power <= 0.0F){
    return 0.0F;
  }
  if(power <= y0){//首段: 0 W..首点 线性
    return (power / y0) * PWR_CAL_STEP_X;
  }
  for(k = 0U; k < (PWR_CAL_POINTS - 1U); k++){
    float ya = (float)pCal[k];
    float yb = (float)pCal[k + 1U];

    if(power <= yb){
      float h = yb - ya;
      float s = (power - ya) / h;
      float s2 = s * s;
      float s3 = s2 * s;
      float h00 = ((2.0F * s3) - (3.0F * s2)) + 1.0F;
      float h10 = (s3 - (2.0F * s2)) + s;
      float h01 = (-2.0F * s3) + (3.0F * s2);
      float h11 = s3 - s2;
      float xa = PWR_CAL_STEP_X * (float)(k + 1U);
      float xb = xa + PWR_CAL_STEP_X;
      float x = (h00 * xa) + (h10 * h * prv_pwrCalSlope(pCal, k)) + (h01 * xb) +
                (h11 * h * prv_pwrCalSlope(pCal, (uint8_t)(k + 1U)));

      if(x < xa){//理论上不会发生, 兜底防浮点误差越段
        x = xa;
      }
      if(x > xb){
        x = xb;
      }
      return x;
    }
  }
  return 1.0F;//到表顶
}

// 下列三个对外接口的 ch 均为"逻辑通道号 0..7"; 内部转成 LASER_DAC_CHANNEL_CHn 位掩码
// (fitLaserToCode 的 ch 沿用它原有的位掩码语义, 调用点 dcHmiApp.c 传 LASER_DAC_CHANNEL_CH0 等)
// 整表状态 + 首个坏点(0 起): 0=INVALID 1=VALID。pBad 可为 NULL。
// 与 prv_pwrCalCheck 同口径(首点非 0 + 严格递增), 额外给出出错点号供日志/拒绝提示用。
uint8_t pwrCalTableCheck(const uint16_t *pCal, uint8_t *pBad){
  uint8_t i;

  if(pBad != NULL){
    *pBad = 0U;
  }
  if(pCal == NULL){
    return 0U;
  }
  if(pCal[0] == 0U){
    return 0U;
  }
  for(i = 1U; i < PWR_CAL_POINTS; i++){
    if(pCal[i] <= pCal[i - 1U]){
      if(pBad != NULL){
        *pBad = i;
      }
      return 0U;
    }
  }
  return 1U;
}

// 逐点写功率表防呆(HMI 校准页手填与 CLI 共用): 只允许写入后整表仍严格递增。
//   0=已写入 1=破坏单调(未写入, 原值保留) 2=参数非法(未写入)
//   未填点(0) 视为空位不参与约束; 但前一点必须已填, 不允许跳着填。
uint8_t pwrCalPointSet(uint16_t *pCal, uint8_t idx, uint16_t p10){
  if((pCal == NULL) || (idx >= PWR_CAL_POINTS) || (p10 == 0U) ||
     (p10 > (uint16_t)CONFIG_PWR_CAL_PMAX_10)){
    return 2U;
  }
  if(idx > 0U){
    if(pCal[idx - 1U] == 0U){
      return 2U;//前点未填: 拒绝跳填, 否则表里会留洞
    }
    if(p10 <= pCal[idx - 1U]){
      return 1U;
    }
  }
  if((((uint8_t)(idx + 1U)) < PWR_CAL_POINTS) && (pCal[idx + 1U] != 0U) &&
     (p10 >= pCal[idx + 1U])){
    return 1U;
  }
  pCal[idx] = p10;
  return 0U;
}

uint8_t pwrCalTableValid(uint8_t ch){
  int16_t pmin = 0;
  int16_t pmax = 0;
  uint16_t dacMax = 0U;
  const uint16_t *pCal;

  if(ch > 7U){
    return 0U;
  }
  if(((CONFIG_LASER_CH_MASK >> ch) & 0x01U) == 0U){
    return 0U;//本固件变体不含该通道(单路配置的 CH1): 对外一律报 INVALID, 与"表未标定"同一条封锁路径
  }
  pCal = prv_pwrCalGet((uint8_t)(1U << ch), &deviceConfig, &pmin, &pmax, &dacMax);
  (void)pmin;
  (void)pmax;
  (void)dacMax;
  return prv_pwrCalCheck(pCal);
}

uint16_t fitLaserToCode(uint8_t ch, int16_t power, deviceConfig_t *pcfg, bool caliEna){//功率(0.1W)->DAC 码
  const uint16_t *pCal;
  int16_t pmax = 0;
  int16_t pmin = 0;
  uint16_t dacMax = 0U;
  float ratio;
  uint32_t out;

  if(pcfg == NULL){
    pcfg = &deviceConfig;
  }
  if((ch == 0U) || (((uint16_t)CONFIG_LASER_CH_MASK & (uint16_t)ch) == 0U)){
    // ch 是位掩码(LASER_CHANNEL_CHn = 1 << n); 位图里没有的通道(单路配置的 CH1)一律不给码,
    // 不管驱动级是否关断, 也不管表是否标定过。
    return 0U;
  }
  pCal = prv_pwrCalGet(ch, pcfg, &pmin, &pmax, &dacMax);
  (void)pmin;//量程只供 pwr 诊断显示, 不参与反查/限幅(限幅属上层)
  // pmax 用于下面的表-量程一致性核对(表末点必须覆盖声明上限)
  if((pCal == NULL) || (dacMax == 0U)){
    return 0U;//非法通道: 不输出, 不拿未初始化量程去驱动激光
  }
  if(caliEna){
    if(prv_pwrCalCheck(pCal) == 0U){
#if (CONFIG_PWR_CAL_FALLBACK_LINEAR != 0)
      // 未标定兜底: 只在台架临时验证时打开, 按 pmax 线性, 不得用于治疗
      float fpower = (float)power;

      if(power > pmax){
        fpower = (float)pmax;
      }
      if(power < 0){
        fpower = 0.0F;
      }
      ratio = (pmax > 0) ? (fpower / (float)pmax) : 0.0F;
#else
      return 0U;//表未标定/不单调: 拒绝输出(比猜一个码值安全)
#endif
    }
    else if(pCal[PWR_CAL_POINTS - 1U] < (uint16_t)pmax){
      // 表末点(满码实测功率)低于本通道声明上限 CONFIG_MAX_LASER_POWER_CHn:
      // 声明上限之上没有实测点, 按下面的分支会一路给满码, 等价于"设 20 W 实际出满码"的超量输出。
      // 这种表视为未标定: 拒绝输出, 原因由 loadDeviceConfig() 的自检打印。
      return 0U;
    }
    else if((float)power >= (float)pCal[PWR_CAL_POINTS - 1U]){
      // 表末点 = 该通道满码(DAC 100%)对应的实测功率; 到达或超过它只能给满码(物理上限)
      ratio = 1.0F;
    }
    else{
      // 这里只做"功率 -> DAC 码"的映射, 不做功率限幅:
      // 量程上下限(CONFIG_MAX/MIN_LASER_POWER_CHn)属于上层约束(HMI 设定范围、方案参数校验),
      // 不参与反查。表本身覆盖 0 .. 满码, 中间按 PCHIP 单调插值。
      ratio = prv_pwrCalRatio(pCal, (float)power);
    }
  }
  else{//校准页"设定电流": 入参 0..100 为百分比, 与功率表无关
    float fpower = (float)power;

    if(fpower > 100.0F){
      fpower = 100.0F;
    }
    if(fpower < 0.0F){
      fpower = 0.0F;
    }
    ratio = fpower / 100.0F;
  }
  out = (uint32_t)((ratio * (float)dacMax) + 0.5F);//四舍五入到 1 LSB
  if(out > (uint32_t)dacMax){
    out = (uint32_t)dacMax;
  }
  return (uint16_t)out;
}

uint16_t pwrCalLookup(uint8_t ch, int16_t power){
  if(ch > 7U){
    return 0U;
  }
  return fitLaserToCode((uint8_t)(1U << ch), power, &deviceConfig, true);
}

void pwrCalDump(uint8_t ch){//CLI pwr: 标定表 + 代表点反查, 全整数打印(第 18 章禁 %f)
  int16_t pmin = 0;
  int16_t pmax = 0;
  uint16_t dacMax = 0U;
  const uint16_t *pCal;
  const int16_t probe[] = {1, 5, 10, 20, 50, 80, 100, 125, 150, 169};
  uint32_t i;

  if(ch > 7U){
    printf("pwr: ch must be 0..7\r\n");
    return;
  }
  pCal = prv_pwrCalGet((uint8_t)(1U << ch), &deviceConfig, &pmin, &pmax, &dacMax);
  if(pCal == NULL){
    printf("pwr: channel %u not present\r\n", (unsigned)ch);
    return;
  }
  printf("pwr: CH%u table %s, range %d.%d..%d.%dW, dacMax %u\r\n", (unsigned)ch,
         (prv_pwrCalCheck(pCal) != 0U) ? "VALID" : "INVALID (not calibrated / not monotonic)",
         pmin / 10, (pmin < 0) ? ((-pmin) % 10) : (pmin % 10),
         pmax / 10, (pmax < 0) ? ((-pmax) % 10) : (pmax % 10), (unsigned)dacMax);
  printf("     points 1..20 = DAC 5..100%%, last point = full code %u (0.1W)\r\n",
         (unsigned)pCal[PWR_CAL_POINTS - 1U]);
  for(i = 0U; i < PWR_CAL_POINTS; i++){
    if((i % 4U) == 0U){
      printf("  %3u%%", (unsigned)(5U * (i + 1U)));
    }
    printf(" %4d.%dW", (int)(pCal[i] / 10U), (int)(pCal[i] % 10U));
    if(((i % 4U) == 3U) || (i == (PWR_CAL_POINTS - 1U))){
      printf("\r\n");
    }
  }
  for(i = 0U; i < (sizeof(probe) / sizeof(probe[0])); i++){
    int16_t p = probe[i];
    uint16_t code;
    uint32_t x10;

    if(p > (int16_t)pCal[PWR_CAL_POINTS - 1U]){
      p = (int16_t)pCal[PWR_CAL_POINTS - 1U];//上限按表末点(=满码对应功率), 不是 CONFIG_MAX
    }
    if(p < 0){
      p = 0;
    }
    code = pwrCalLookup(ch, p);
    x10 = (dacMax == 0U) ? 0U : (((uint32_t)code * 1000U) / (uint32_t)dacMax);
    printf("  %d.%dW -> %4u (%u.%u%%)\r\n", p / 10, p % 10,
           (unsigned)code, (unsigned)(x10 / 10U), (unsigned)(x10 % 10U));
  }
}

uint8_t saveSchemeToUdisk(void){//将FDRAM写入USB DISK
  //返回 1:写入成功 0:写入失败
// FRESULT retUsbH;
// FATFS USBH_fatfs;
// FIL saveFile;//FATFS File Object 下载完成信息
// FILINFO FileInfo;//FATFS 文件信息
// char fileName[64];
// retUsbH = f_mount(&USBH_fatfs, FATFS_ROOT, 0);
// if(retUsbH != FR_OK){//挂载U盘失败
//  printf("Bootloader:Mount Fatfs errror:%d!\n", retUsbH);
//  return false
// }
// else{//挂载U盘成功
//  printf("Bootloader:Mount Fatfs sucess!\n");
// }
// sprintf(fileName, "/las.cfg");
// retUsbH = f_open(&saveFile, CFG_FIRMWARE_FILENAME, FA_CREATE_ALWAYS | FA_READ | FA_WRITE);//读取完成信息文件
// if(retUsbH != FR_OK){//读取失败跳过固件更新直接运行程序
//  printf("BootLoader:Open %s fail,ECODE=0x%02XH\n", CFG_FIRMWARE_FILENAME, retUsbH);
// }
// else{//读取成功检查文件内容
//  f_lseek(&CfgFile, 0);//读取指针移动到开头
//  if(f_write(&CfgFile, fileBuff, 3, (void *)&bwByte) != FR_OK){
//    bootLoadFailHandler(BT_FAIL_WRITE_CFG);
//   }
//   f_close(&CfgFile);
// }
  return 0;
}
uint8_t loadSchemeFromUdisk(void){//从USB DISK载入FDRAM
  //返回 1:写入成功 0:写入失败
  return 0;
}








