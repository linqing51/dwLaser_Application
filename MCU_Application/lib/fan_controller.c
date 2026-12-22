// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "fan_controller.h"
// ***************************************************************************
TempSpeedPoint fan_curve_0[CONFIG_FAN_CURVE_POINTS] = {
  {20.0f, 20},
  {25.0f, 30},
  {30.0f, 35},
  {35.0f, 40},
  {40.0f, 45},
  {45.0f, 60},
  {50.0f, 70},
  {55.0f, 75},
  {60.0f, 85},
  {65.0f, 100}
};

TempSpeedPoint fan_curve_1[CONFIG_FAN_CURVE_POINTS] = {
  {20.0f, 20},
  {25.0f, 30},
  {30.0f, 35},
  {35.0f, 40},
  {40.0f, 45},
  {45.0f, 60},
  {50.0f, 70},
  {55.0f, 75},
  {60.0f, 85},
  {65.0f, 100}
};

TempSpeedPoint fan_curve_2[CONFIG_FAN_CURVE_POINTS] = {
  {20.0f, 20},
  {25.0f, 30},
  {30.0f, 35},
  {35.0f, 40},
  {40.0f, 45},
  {45.0f, 60},
  {50.0f, 70},
  {55.0f, 75},
  {60.0f, 85},
  {65.0f, 100}
};

TempSpeedPoint fan_curve_3[CONFIG_FAN_CURVE_POINTS] = {
  {20.0f, 20},
  {25.0f, 30},
  {30.0f, 35},
  {35.0f, 40},
  {40.0f, 45},
  {45.0f, 60},
  {50.0f, 70},
  {55.0f, 75},
  {60.0f, 85},
  {65.0f, 100}
};

TempSpeedPoint fan_curve_4[CONFIG_FAN_CURVE_POINTS] = {
  {20.0f, 20},
  {25.0f, 30},
  {30.0f, 35},
  {35.0f, 40},
  {40.0f, 45},
  {45.0f, 60},
  {50.0f, 70},
  {55.0f, 75},
  {60.0f, 85},
  {65.0f, 100}
};

TempSpeedPoint fan_curve_5[CONFIG_FAN_CURVE_POINTS] = {
  {20.0f, 20},
  {25.0f, 30},
  {30.0f, 35},
  {35.0f, 40},
  {40.0f, 45},
  {45.0f, 60},
  {50.0f, 70},
  {55.0f, 75},
  {60.0f, 85},
  {65.0f, 100}
};

TempSpeedPoint fan_curve_6[CONFIG_FAN_CURVE_POINTS] = {
  {20.0f, 30},
  {25.0f, 35},
  {30.0f, 40},
  {35.0f, 45},
  {40.0f, 60},
  {45.0f, 80},
  {50.0f, 85},
  {55.0f, 90},
  {60.0f, 95},
  {65.0f, 100}
};

TempSpeedPoint fan_curve_7[CONFIG_FAN_CURVE_POINTS] = {
  {20.0f, 20},
  {25.0f, 30},
  {30.0f, 35},
  {35.0f, 40},
  {40.0f, 45},
  {45.0f, 60},
  {50.0f, 70},
  {55.0f, 75},
  {60.0f, 85},
  {65.0f, 100}
};
// ***************************************************************************
static void calculate_target_speed(FanController* fan){//内部函数：计算目标转速（基于曲线插值）
  if(fan->curve_point_count < 2){
    fan->target_speed = fan->min_speed;
    return;
  }
  float temp = fan->filtered_temp;
  if(temp <= fan->speed_curve[0].temperature){//低于最低温度点
      fan->target_speed = fan->speed_curve[0].speed;
      return;
  }

  if(temp >= fan->speed_curve[fan->curve_point_count - 1].temperature){//高于最高温度点
      fan->target_speed = fan->speed_curve[fan->curve_point_count - 1].speed;
      return;
  }

  for (uint16_t i = 0; i < fan->curve_point_count - 1; i++){//区间插值
    TempSpeedPoint* p1 = &fan->speed_curve[i];
    TempSpeedPoint* p2 = &fan->speed_curve[i + 1];
    if (temp >= p1->temperature && temp <= p2->temperature){
      if(p2->temperature <= p1->temperature){//曲线相邻点同温/倒序: 直接取较高一档, 避免除零得 NaN
        fan->target_speed = (p2->speed > p1->speed) ? p2->speed : p1->speed;
        break;
      }
      float ratio = (temp - p1->temperature) / (p2->temperature - p1->temperature);
      fan->target_speed = (uint8_t)(p1->speed + ratio * (p2->speed - p1->speed));
      break;
    }
  }
  // 限幅
  if(fan->target_speed < fan->min_speed){
    fan->target_speed = fan->min_speed;
  }
  if (fan->target_speed > fan->max_speed){
    fan->target_speed = fan->max_speed;
  }
}

// ***************************************************************************
#if CONFIG_FAN_CLOSED_LOOP
static float fan_clamp_float(float value, float min_value, float max_value){//浮点限幅
  if(value < min_value){
    return min_value;
  }
  if(value > max_value){
    return max_value;
  }
  return value;
}
#endif

static void fan_apply_step_limit(FanController* fan){//按最大步进把输出转速逼近目标转速
  int16_t diff = fan->target_speed - fan->current_speed;
  if(diff > 0){
    fan->current_speed += (diff > fan->max_step) ? fan->max_step : diff;
  }else if(diff < 0){
    diff = -diff;
    fan->current_speed -= (diff > fan->max_step) ? fan->max_step : diff;
  }
  // 限幅
  if(fan->current_speed < fan->min_speed){
    fan->current_speed = fan->min_speed;
  }
  if(fan->current_speed > fan->max_speed){
    fan->current_speed = fan->max_speed;
  }
}

void FanController_Init(FanController* fan, TempSpeedPoint* curve, uint16_t point_count, uint8_t max_step, float temp_filter, uint8_t min_spd, uint8_t max_spd){// 初始化控制器
  // 配置参数
  fan->speed_curve = curve;
  fan->curve_point_count = point_count;
  fan->max_step = (max_step > 0) ? max_step : 1;  // 确保步进至少为1
  fan->temp_smooth_factor = (temp_filter < 0) ? 0 : (temp_filter > 1) ? 1 : temp_filter;
  fan->min_speed = min_spd;
  fan->max_speed = (max_spd > min_spd) ? max_spd : min_spd;  // 确保max ≥ min
  // 状态初始化
  fan->current_temp = 0.0f;
  fan->filtered_temp = 0.0f;
  fan->target_speed = min_spd;
  fan->current_speed = min_spd;
#if CONFIG_FAN_CLOSED_LOOP
  fan->rpm_min = 0;
  fan->rpm_max = 0;
  fan->target_rpm = 0;
  fan->actual_rpm = 0;
  fan->pid_kp = 0.0f;
  fan->pid_ki = 0.0f;
  fan->pid_integral = 0.0f;
  fan->feedback_valid = 0;
#endif
}

void FanController_Run(FanController* fan){// 执行控制逻辑（核心循环）
  // 1. 读取温度
  fan->filtered_temp = fan->filtered_temp * (1.0f - fan->temp_smooth_factor) + fan->current_temp * fan->temp_smooth_factor;// 温度滤波（一阶低通）
  // 2. 计算目标转速
  calculate_target_speed(fan);
  // 3. 平滑调节转速并限幅
  fan_apply_step_limit(fan);
}

#if CONFIG_FAN_CLOSED_LOOP
void FanController_ConfigFeedback(FanController* fan, uint16_t rpm_min, uint16_t rpm_max, float kp, float ki){// 配置转速闭环(试验性)
  fan->rpm_min = rpm_min;
  fan->rpm_max = (rpm_max > rpm_min) ? rpm_max : rpm_min;
  fan->pid_kp = (kp > 0.0f) ? kp : 0.0f;
  fan->pid_ki = (ki > 0.0f) ? ki : 0.0f;
  fan->pid_integral = 0.0f;
  fan->target_rpm = 0;
  fan->actual_rpm = 0;
  fan->feedback_valid = 0;
}

void FanController_RunFeedback(FanController* fan, uint16_t actualRpm, uint8_t tachValid){// 带转速反馈执行闭环(试验性)
  // 1. 温度滤波与温度曲线目标占空比
  fan->filtered_temp = fan->filtered_temp * (1.0f - fan->temp_smooth_factor) + fan->current_temp * fan->temp_smooth_factor;
  calculate_target_speed(fan);
  fan->actual_rpm = actualRpm;

  // 2. 目标占空比按风扇可测转速范围映射为目标 RPM
  //    转速下限对应曲线最小占空比, 上限对应最大占空比
  if(fan->target_speed == 0){
    fan->target_rpm = 0;
  }
  else if(fan->target_speed <= fan->min_speed){
    fan->target_rpm = fan->rpm_min;
  }
  else if(fan->max_speed > fan->min_speed){
    fan->target_rpm = (uint16_t)((uint32_t)fan->rpm_min +
                                ((uint32_t)(fan->rpm_max - fan->rpm_min) *
                                 (uint32_t)(fan->target_speed - fan->min_speed)) /
                                (uint32_t)(fan->max_speed - fan->min_speed));
  }
  else{
    fan->target_rpm = fan->rpm_max;
  }

  // 3. 测速失效或风扇应停转时回退开环, 保持原开环步进方案
  if((tachValid == 0) || (fan->target_speed == 0)){
    fan->feedback_valid = 0;
    fan->pid_integral = 0.0f;
    fan_apply_step_limit(fan);
    return;
  }

  // 4. 目标为最大占空比时直接全速, 避免标定偏差限制最大散热能力
  if(fan->target_speed >= fan->max_speed){
    fan->feedback_valid = 1;
    fan->pid_integral = 0.0f;
    fan->current_speed = fan->max_speed;
    return;
  }

  // 5. 以曲线占空比为前馈, PI 修正转速偏差
  fan->feedback_valid = 1;
  float error = (float)fan->target_rpm - (float)actualRpm;
  if((error < (float)CONFIG_FAN0_RPM_DEADBAND) &&
     (error > -(float)CONFIG_FAN0_RPM_DEADBAND)){
    error = 0.0f;//测速量化误差不参与调节
    fan->pid_integral = 0.0f;//回到曲线前馈, 避免死区内保留旧积分造成静差
  }
  float integral_next = fan->pid_integral + fan->pid_ki * error;
  integral_next = fan_clamp_float(integral_next, -30.0f, 30.0f);

  float output = (float)fan->target_speed + fan->pid_kp * error + integral_next;
  if(output >= 100.0f){
    output = 100.0f;
    if(error > 0.0f){
      integral_next = fan->pid_integral;// 正饱和且仍欠速, 停止积分累积
    }
  }
  else if(output <= 0.0f){
    output = 0.0f;
    if(error < 0.0f){
      integral_next = fan->pid_integral;// 负饱和且仍超速, 停止积分累积
    }
  }
  fan->pid_integral = integral_next;
  output = fan_clamp_float(output, (float)fan->min_speed, (float)fan->max_speed);
  fan->current_speed = (uint8_t)(output + 0.5f);
}
#endif

void FanController_UpdateCurve(FanController* fan, TempSpeedPoint* new_curve, uint16_t new_point_count){// 更新转速曲线
  if(new_curve != NULL && new_point_count >= 2){
    fan->speed_curve = new_curve;
    fan->curve_point_count = new_point_count;
  }
}

void FanController_GetState(FanController* fan, float* temp, uint8_t* speed, uint8_t* target){//获取当前状态
  if(temp != NULL){
    *temp = fan->filtered_temp;
  }
  if(speed != NULL){
    *speed = fan->current_speed;
  }
  if(target != NULL){
    *target = fan->target_speed;
  }
}






