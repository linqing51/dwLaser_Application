// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "dcHmiApp.h"
#include "tempCtrLoop.h"
#include "tempCtlParam.h"//板级温控/PID 参数表(数值在 config/<板>/BoardConfig.h)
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
#if CONFIG_FAN_CLOSED_LOOP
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
void tempControlInit(void){
  fanTachInit();
#if CONFIG_FAN_CLOSED_LOOP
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
  float32_t ftmp0, ftmp1;
  ftmp0 = !ftmp0;
  ftmp1 = !ftmp1;
  //温控执行 激光等待发射及错误状态启动温控
#if (CONFIG_TEMP_CTL_HW_DAC == 1)
  if(LDP(SPCOIL_PS250MS) || LDN(SPCOIL_PS250MS)){//PS 位是 FLIP 位, LDP/LDN 都要判才是真实 250ms 节拍(原仅 LDP 实为 500ms)
#else
  if(LDP(SPCOIL_PS250MS)){//软件 PWM 旧板沿用原 500ms 实际节拍, 不改其行为
#endif
    fanTachSample();
    NVRAM0[EM_FAN0_GET_SPEED] = (int16_t)getFanRpm(FAN_CH0);//同步诊断页实际转速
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
      FanController_Run(&AutoFan1);// 更新风扇控制
      FanController_Run(&AutoFan2);// 更新风扇控制
      FanController_Run(&AutoFan3);// 更新风扇控制
      FanController_Run(&AutoFan4);// 更新风扇控制
      FanController_Run(&AutoFan5);// 更新风扇控制
      FanController_Run(&AutoFan6);// 更新风扇控制
      FanController_Run(&AutoFan7);// 更新风扇控制

      NVRAM0[EM_FAN0_SET_SPEED] = AutoFan0.current_speed;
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








