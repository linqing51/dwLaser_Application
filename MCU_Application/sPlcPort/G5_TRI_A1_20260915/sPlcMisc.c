// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------

#include "sPlc.h"
#include "sPlcTimBase.h"
#include "usbh_core.h"
// ***************************************************************************
#define OFFSET_OF(type, member)  ((uint32_t)&(((type *)0)->member))
extern deviceConfig_t deviceConfig;
static int16_t FanSpeed[8] = {0, 0, 0, 0, 0, 0, 0, 0};
// ***************************************************************************
// *
 // @brief 通用结构体成员偏移量计算函数
 // @param type_size  结构体总大小（用 sizeof(结构体) 传入）
 // @param member_ptr 结构体成员的地址
 // @return 成员相对于结构体起始地址的偏移量
 //
size_t get_offset(size_t type_size, void *member_ptr) {
    // 利用 0 地址结构体指针计算偏移
    return (size_t)member_ptr;
}




// SPLC 阻塞延时(任务级, 参数单位毫秒): 走 FreeRTOS vTaskDelay 让出 CPU,
// 用 pdMS_TO_TICKS 换算, tick 频率变化后仍按毫秒生效。
// 注意: 这里是"让出型"延时; 需要微秒级/中断上下文的忙等精确延时请调用
// libcpu 的 softDelayMs()/softDelayUs(), 不要自行写空循环(AI_RULES 第 22 章)。
void delayMs(uint32_t delayMs){
  vTaskDelay(pdMS_TO_TICKS(delayMs));
}

// 风扇 FG 转速脉冲捕获(试验性闭环用): TIM3_CH1 每个上升沿计数, 固定窗口换算 RPM
static volatile uint32_t FanPulseTotal = 0;
static uint32_t fanTachLastTick = 0;
static uint32_t fanTachLastPulses = 0;
static uint16_t fanTachRpm = 0;

void fanTachInit(void){//启动 FG 输入捕获与 TIM3 中断
  FanPulseTotal = 0;
  fanTachLastPulses = 0;
  fanTachRpm = 0;
  fanTachLastTick = HAL_GetTick();

  HAL_NVIC_SetPriority(CONFIG_FAN0_TIM_IRQn, 6, 0);
  HAL_NVIC_EnableIRQ(CONFIG_FAN0_TIM_IRQn);
  HAL_TIM_IC_Start_IT(&CONFIG_FAN0_TIM_HANDLE, CONFIG_FAN0_FG_CHANNEL);
}

void fanTachSample(void){//按时间窗口统计 FG 脉冲数并换算转速
  uint32_t now = HAL_GetTick();
  uint32_t elapsed = now - fanTachLastTick;
  uint32_t pulses, delta;
  uint64_t rpm;

  if(elapsed < 500U){//窗口过短则沿用上次结果
    return;
  }

  pulses = FanPulseTotal;
  delta = pulses - fanTachLastPulses;
  fanTachLastPulses = pulses;
  fanTachLastTick = now;

  if(CONFIG_FAN0_FG_PULSES_PER_REV == 0){
    fanTachRpm = 0;
    return;
  }
  rpm = ((uint64_t)delta * 60000ULL) /
        ((uint64_t)elapsed * (uint64_t)CONFIG_FAN0_FG_PULSES_PER_REV);
  if(rpm > 65535ULL){
    rpm = 65535ULL;
  }
  fanTachRpm = (uint16_t)rpm;
}

uint16_t getFanRpm(FAN_CHANNLE_ENMU ch){//读取风扇实测转速(RPM), 由 fanTachSample 周期更新
  if(ch != FAN_CH0){
    return 0;
  }
  return fanTachRpm;
}

int16_t getFanSpeed(FAN_CHANNLE_ENMU ch){//读取风扇当前输出占空比(0-100)
  if(ch > FAN_CH7){
    return 0;
  }
  return FanSpeed[ch];
}

// TIM3 全局中断入口: 仅 CH1 捕获中断使能, 更新中断不使能
void TIM3_IRQHandler(void){
  HAL_TIM_IRQHandler(&CONFIG_FAN0_TIM_HANDLE);
}

// TIM3_CH1 输入捕获回调: FG 每个上升沿累加一次
void HAL_TIM_IC_CaptureCallback(TIM_HandleTypeDef *htim){
  if((htim->Instance == CONFIG_FAN0_TIM) && (htim->Channel == HAL_TIM_ACTIVE_CHANNEL_1)){
    FanPulseTotal++;
  }
}

void setFanSpeed(FAN_CHANNLE_ENMU ch, int16_t speed){//设置风扇转速
    switch(ch){
      case FAN_CH0:{
        if(FanSpeed[0] != speed){
          if(speed > CONFIG_FAN_MAX_DC){
            speed = CONFIG_FAN_MAX_DC;
          }
          if(speed < CONFIG_FAN_MIN_DC){
            speed = CONFIG_FAN_MIN_DC;
          }
          __HAL_TIM_SET_COMPARE(&CONFIG_FAN0_TIM_HANDLE, CONFIG_FAN0_PWM_CHANNEL, speed);
          if(speed != 0){
            HAL_TIM_PWM_Start(&CONFIG_FAN0_TIM_HANDLE, CONFIG_FAN0_PWM_CHANNEL);//打开TIM
          }
          else{
            HAL_TIM_PWM_Stop(&CONFIG_FAN0_TIM_HANDLE, CONFIG_FAN0_PWM_CHANNEL);//关闭TIM
          }
          if(speed <= 0){
            SET_FAN0_OFF;
          }
          else if(speed >0 && speed < 100){
            SET_FAN0_ON;
            SET_FAN0_TIM_PWM(speed);
          }
          else if(speed >= 100){
            SET_FAN0_ON;
            SET_FAN0_TIM_PWM(100);
          }
          FanSpeed[0] = speed;
        }
        break;
      }
      case FAN_CH1:{
        break;
      }
      case FAN_CH2:{
        break;
      }
      case FAN_CH3:{
        break;
      }
      case FAN_CH4:{
        break;
      }
      case FAN_CH5:{
        break;
      }
      case FAN_CH6:{
        break;
      }
      case FAN_CH7:{
        break;
      }
      default:{
        break;
      }
    }
    //printf("%s,%d,%s:set ch:%d fan:%d\n",__FILE__, __LINE__, __func__, ch, speed);
}

void loadDeviceConfig(void){//从EPROM载入配置文件
  uint32_t crc32_eprom_cfg, crc32_cfg, i;
  epromRead(CONFIG_EPROM_CONFIG_START, (uint8_t*)&deviceConfig, sizeof(deviceConfig));//从EPROM载入设备配置
  epromReadDword(CONFIG_EPROM_CFG_CRC, &crc32_eprom_cfg);
  crc32_cfg = sPlcCrc32Calc((uint32_t *)&deviceConfig, (sizeof(deviceConfig) / 4));
  if(crc32_eprom_cfg != crc32_cfg){//校验码错误使用默认配置
    printf("%s,%d,%s:load device config crc fail!!!\n",__FILE__, __LINE__, __func__);
    printf("%s,%d,%s:using default device config!\n",__FILE__, __LINE__, __func__);

#if defined(MODLE_JL_FC_1470_15W_200_22_1S)
    deviceConfig.calibrationPwr0[0] = 1;
    deviceConfig.calibrationPwr0[1] = 8;
    deviceConfig.calibrationPwr0[2] = 18;
    deviceConfig.calibrationPwr0[3] = 28;
    deviceConfig.calibrationPwr0[4] = 37;
    deviceConfig.calibrationPwr0[5] = 47;
    deviceConfig.calibrationPwr0[6] = 57;
    deviceConfig.calibrationPwr0[7] = 67;
    deviceConfig.calibrationPwr0[8] = 76;
    deviceConfig.calibrationPwr0[9] = 86;
    deviceConfig.calibrationPwr0[10] = 96;
    deviceConfig.calibrationPwr0[11] = 105;
    deviceConfig.calibrationPwr0[12] = 114;
    deviceConfig.calibrationPwr0[13] = 123;
    deviceConfig.calibrationPwr0[14] = 132;
    deviceConfig.calibrationPwr0[15] = 141;
    deviceConfig.calibrationPwr0[16] = 151;
    deviceConfig.calibrationPwr0[17] = 160;
    deviceConfig.calibrationPwr0[18] = 167;
    deviceConfig.calibrationPwr0[19] = 169;

    for(i = 0;i <= 19;i ++){//清空其他波长
      deviceConfig.calibrationPwr1[i] = i;
      deviceConfig.calibrationPwr2[i] = i;
      deviceConfig.calibrationPwr3[i] = i;
      deviceConfig.calibrationPwr4[i] = i;
      deviceConfig.calibrationPwr5[i] = i;
      deviceConfig.calibrationPwr6[i] = i;
      deviceConfig.calibrationPwr7[i] = i;
    }
    deviceConfig.redLaserDecay = 63;//0.63
#endif

#if defined(MODLE_M1470_640_10_15_02_D200_22_G5W_PK)//1470 V1
    deviceConfig.calibrationPwr0[0] = 1;
    deviceConfig.calibrationPwr0[1] = 8;
    deviceConfig.calibrationPwr0[2] = 18;
    deviceConfig.calibrationPwr0[3] = 28;
    deviceConfig.calibrationPwr0[4] = 37;
    deviceConfig.calibrationPwr0[5] = 47;
    deviceConfig.calibrationPwr0[6] = 57;
    deviceConfig.calibrationPwr0[7] = 67;
    deviceConfig.calibrationPwr0[8] = 76;
    deviceConfig.calibrationPwr0[9] = 86;
    deviceConfig.calibrationPwr0[10] = 96;
    deviceConfig.calibrationPwr0[11] = 105;
    deviceConfig.calibrationPwr0[12] = 114;
    deviceConfig.calibrationPwr0[13] = 123;
    deviceConfig.calibrationPwr0[14] = 132;
    deviceConfig.calibrationPwr0[15] = 141;
    deviceConfig.calibrationPwr0[16] = 151;
    deviceConfig.calibrationPwr0[17] = 160;
    deviceConfig.calibrationPwr0[18] = 167;
    deviceConfig.calibrationPwr0[19] = 169;

    for(i = 0;i <= 19;i ++){//清空其他波长
      deviceConfig.calibrationPwr1[i] = i;
      deviceConfig.calibrationPwr2[i] = i;
      deviceConfig.calibrationPwr3[i] = i;
      deviceConfig.calibrationPwr4[i] = i;
      deviceConfig.calibrationPwr5[i] = i;
      deviceConfig.calibrationPwr6[i] = i;
      deviceConfig.calibrationPwr7[i] = i;
    }
    deviceConfig.redLaserDecay = 100;
#endif

#if defined(MODLE_M1470_980_640_10_15_35_05_D200_22_G5W_PK) //1470-980 V1
    //1470nm
    deviceConfig.calibrationPwr0[0] = 6;
    deviceConfig.calibrationPwr0[1] = 11;
    deviceConfig.calibrationPwr0[2] = 16;
    deviceConfig.calibrationPwr0[3] = 21;
    deviceConfig.calibrationPwr0[4] = 29;
    deviceConfig.calibrationPwr0[5] = 36;
    deviceConfig.calibrationPwr0[6] = 44;
    deviceConfig.calibrationPwr0[7] = 52;
    deviceConfig.calibrationPwr0[8] = 60;
    deviceConfig.calibrationPwr0[9] = 68;
    deviceConfig.calibrationPwr0[10] = 77;
    deviceConfig.calibrationPwr0[11] = 85;
    deviceConfig.calibrationPwr0[12] = 92;
    deviceConfig.calibrationPwr0[13] = 99;
    deviceConfig.calibrationPwr0[14] = 106;
    deviceConfig.calibrationPwr0[15] = 113;
    deviceConfig.calibrationPwr0[16] = 119;
    deviceConfig.calibrationPwr0[17] = 125;
    deviceConfig.calibrationPwr0[18] = 138;
    deviceConfig.calibrationPwr0[19] = 150;
    //980nm
    deviceConfig.calibrationPwr1[0] = 9;
    deviceConfig.calibrationPwr1[0] = 15;
    deviceConfig.calibrationPwr1[0] = 21;
    deviceConfig.calibrationPwr1[3] = 27;
    deviceConfig.calibrationPwr1[0] = 36;
    deviceConfig.calibrationPwr1[5] = 45;
    deviceConfig.calibrationPwr1[0] = 54;
    deviceConfig.calibrationPwr1[7] = 62;
    deviceConfig.calibrationPwr1[0] = 71;
    deviceConfig.calibrationPwr1[9] = 79;
    deviceConfig.calibrationPwr1[0] = 88;
    deviceConfig.calibrationPwr1[11] = 96;
    deviceConfig.calibrationPwr1[0] = 104;
    deviceConfig.calibrationPwr1[13] = 112;
    deviceConfig.calibrationPwr1[0] = 120;
    deviceConfig.calibrationPwr1[15] = 127;
    deviceConfig.calibrationPwr1[0] = 134;
    deviceConfig.calibrationPwr1[17] = 140;
    deviceConfig.calibrationPwr1[0] = 145;
    deviceConfig.calibrationPwr1[19] = 150;

    for(i = 0;i <= 19;i ++){//清空其他波长
      //deviceConfig.calibrationPwr1[i] = i;
      deviceConfig.calibrationPwr2[i] = i;
      deviceConfig.calibrationPwr3[i] = i;
      deviceConfig.calibrationPwr4[i] = i;
      deviceConfig.calibrationPwr5[i] = i;
      deviceConfig.calibrationPwr6[i] = i;
      deviceConfig.calibrationPwr7[i] = i;
    }
    deviceConfig.redLaserDecay = 100;
#endif

#if defined(MODLE_M1470_980_640_10_15_15_02_D200_22_G5W_PK)//1470-980-650 V2
    //1470
    deviceConfig.calibrationPwr0[0] = 9;
    deviceConfig.calibrationPwr0[1] = 19;
    deviceConfig.calibrationPwr0[2] = 22;
    deviceConfig.calibrationPwr0[3] = 28;
    deviceConfig.calibrationPwr0[4] = 38;
    deviceConfig.calibrationPwr0[5] = 48;
    deviceConfig.calibrationPwr0[6] = 58;
    deviceConfig.calibrationPwr0[7] = 68;
    deviceConfig.calibrationPwr0[8] = 77;
    deviceConfig.calibrationPwr0[9] = 87;
    deviceConfig.calibrationPwr0[10] = 96;
    deviceConfig.calibrationPwr0[11] = 105;
    deviceConfig.calibrationPwr0[12] = 113;
    deviceConfig.calibrationPwr0[13] = 120;
    deviceConfig.calibrationPwr0[14] = 127;
    deviceConfig.calibrationPwr0[15] = 133;
    deviceConfig.calibrationPwr0[16] = 139;
    deviceConfig.calibrationPwr0[17] = 144;
    deviceConfig.calibrationPwr0[18] = 148;
    deviceConfig.calibrationPwr0[19] = 153;
    //980
    deviceConfig.calibrationPwr1[0] = 9;
    deviceConfig.calibrationPwr1[1] = 15;
    deviceConfig.calibrationPwr1[2] = 22;
    deviceConfig.calibrationPwr1[3] = 28;
    deviceConfig.calibrationPwr1[4] = 38;
    deviceConfig.calibrationPwr1[5] = 48;
    deviceConfig.calibrationPwr1[6] = 58;
    deviceConfig.calibrationPwr1[7] = 68;
    deviceConfig.calibrationPwr1[8] = 77;
    deviceConfig.calibrationPwr1[9] = 87;
    deviceConfig.calibrationPwr1[10] =96;
    deviceConfig.calibrationPwr1[11] = 105;
    deviceConfig.calibrationPwr1[12] = 113;
    deviceConfig.calibrationPwr1[13] = 120;
    deviceConfig.calibrationPwr1[14] = 126;
    deviceConfig.calibrationPwr1[15] = 133;
    deviceConfig.calibrationPwr1[16] = 139;
    deviceConfig.calibrationPwr1[17] = 144;
    deviceConfig.calibrationPwr1[18] = 149;
    deviceConfig.calibrationPwr1[19] = 153;

    for(i = 0;i <= 19;i ++){//清空其他波长
      //deviceConfig.calibrationPwr1[i] = i;
      deviceConfig.calibrationPwr2[i] = i;
      deviceConfig.calibrationPwr3[i] = i;
      deviceConfig.calibrationPwr4[i] = i;
      deviceConfig.calibrationPwr5[i] = i;
      deviceConfig.calibrationPwr6[i] = i;
      deviceConfig.calibrationPwr7[i] = i;
    }
    deviceConfig.redLaserDecay = 100;
#endif

#if defined(MODLE_M1470_980_640_10_15_35_05_D200_22_G5W_PK)
    //1470
    deviceConfig.calibrationPwr0[0] = 9;
    deviceConfig.calibrationPwr0[1] = 15;
    deviceConfig.calibrationPwr0[2] = 21;
    deviceConfig.calibrationPwr0[3] = 28;
    deviceConfig.calibrationPwr0[4] = 38;
    deviceConfig.calibrationPwr0[5] = 48;
    deviceConfig.calibrationPwr0[6] = 58;
    deviceConfig.calibrationPwr0[7] = 68;
    deviceConfig.calibrationPwr0[8] = 77;
    deviceConfig.calibrationPwr0[9] = 87;
    deviceConfig.calibrationPwr0[10] = 96;
    deviceConfig.calibrationPwr0[11] = 105;
    deviceConfig.calibrationPwr0[12] = 113;
    deviceConfig.calibrationPwr0[13] = 120;
    deviceConfig.calibrationPwr0[14] = 127;
    deviceConfig.calibrationPwr0[15] = 133;
    deviceConfig.calibrationPwr0[16] = 139;
    deviceConfig.calibrationPwr0[17] = 144;
    deviceConfig.calibrationPwr0[18] = 149;
    deviceConfig.calibrationPwr0[19] = 153;

    //980
    deviceConfig.calibrationPwr1[0] = 9;
    deviceConfig.calibrationPwr1[1] = 15;
    deviceConfig.calibrationPwr1[2] = 22;
    deviceConfig.calibrationPwr1[3] = 28;
    deviceConfig.calibrationPwr1[4] = 38;
    deviceConfig.calibrationPwr1[5] = 48;
    deviceConfig.calibrationPwr1[6] = 58;
    deviceConfig.calibrationPwr1[7] = 68;
    deviceConfig.calibrationPwr1[8] = 77;
    deviceConfig.calibrationPwr1[9] = 87;
    deviceConfig.calibrationPwr1[10] = 96;
    deviceConfig.calibrationPwr1[11] = 105;
    deviceConfig.calibrationPwr1[12] = 113;
    deviceConfig.calibrationPwr1[13] = 120;
    deviceConfig.calibrationPwr1[14] = 126;
    deviceConfig.calibrationPwr1[15] = 133;
    deviceConfig.calibrationPwr1[16] = 138;
    deviceConfig.calibrationPwr1[17] = 144;
    deviceConfig.calibrationPwr1[18] = 149;
    deviceConfig.calibrationPwr1[19] = 153;

    for(i = 0;i <= 19;i ++){//清空其他波长
      //deviceConfig.calibrationPwr1[i] = i;
      deviceConfig.calibrationPwr2[i] = i;
      deviceConfig.calibrationPwr3[i] = i;
      deviceConfig.calibrationPwr4[i] = i;
      deviceConfig.calibrationPwr5[i] = i;
      deviceConfig.calibrationPwr6[i] = i;
      deviceConfig.calibrationPwr7[i] = i;
    }
    deviceConfig.redLaserDecay = 100;
#endif

#if defined(MODLE_M12_1920_10_400S)
    deviceConfig.calibrationPwr0[0] = 6;
    deviceConfig.calibrationPwr0[1] = 11;
    deviceConfig.calibrationPwr0[2] = 16;
    deviceConfig.calibrationPwr0[3] = 20;
    deviceConfig.calibrationPwr0[4] = 26;
    deviceConfig.calibrationPwr0[5] = 32;
    deviceConfig.calibrationPwr0[6] = 39;
    deviceConfig.calibrationPwr0[7] = 45;
    deviceConfig.calibrationPwr0[8] = 51;
    deviceConfig.calibrationPwr0[9] = 56;
    deviceConfig.calibrationPwr0[10] = 61;
    deviceConfig.calibrationPwr0[11] = 66;
    deviceConfig.calibrationPwr0[12] = 69;
    deviceConfig.calibrationPwr0[13] = 72;
    deviceConfig.calibrationPwr0[14] = 76;
    deviceConfig.calibrationPwr0[15] = 81;
    deviceConfig.calibrationPwr0[16] = 84;
    deviceConfig.calibrationPwr0[17] = 87;
    deviceConfig.calibrationPwr0[18] = 94;
    deviceConfig.calibrationPwr0[19] = 100;

    for(i = 0;i <= 19;i ++){//清空其他波长
      deviceConfig.calibrationPwr1[i] = i;
      deviceConfig.calibrationPwr2[i] = i;
      deviceConfig.calibrationPwr3[i] = i;
      deviceConfig.calibrationPwr4[i] = i;
      deviceConfig.calibrationPwr5[i] = i;
      deviceConfig.calibrationPwr6[i] = i;
      deviceConfig.calibrationPwr7[i] = i;
    }
    deviceConfig.redLaserDecay = 100;
#endif

#if defined(MODLE_M1470_640_10_30_05_D200_22_G9_PK)
    //1470-CH0
    deviceConfig.calibrationPwr0[0] = 0;
    deviceConfig.calibrationPwr0[1] = 5;
    deviceConfig.calibrationPwr0[2] = 14;
    deviceConfig.calibrationPwr0[3] = 24;
    deviceConfig.calibrationPwr0[4] = 33;
    deviceConfig.calibrationPwr0[5] = 42;
    deviceConfig.calibrationPwr0[6] = 52;
    deviceConfig.calibrationPwr0[7] = 61;
    deviceConfig.calibrationPwr0[8] = 69;
    deviceConfig.calibrationPwr0[9] = 79;
    deviceConfig.calibrationPwr0[10] = 88;
    deviceConfig.calibrationPwr0[11] = 97;
    deviceConfig.calibrationPwr0[12] = 106;
    deviceConfig.calibrationPwr0[13] = 114;
    deviceConfig.calibrationPwr0[14] = 123;
    deviceConfig.calibrationPwr0[15] = 132;
    deviceConfig.calibrationPwr0[16] = 141;
    deviceConfig.calibrationPwr0[17] = 150;
    deviceConfig.calibrationPwr0[18] = 154;
    deviceConfig.calibrationPwr0[19] = 156;

    //1470-CH1
    deviceConfig.calibrationPwr1[0] = 0;
    deviceConfig.calibrationPwr1[1] = 2;
    deviceConfig.calibrationPwr1[2] = 11;
    deviceConfig.calibrationPwr1[3] = 21;
    deviceConfig.calibrationPwr1[4] = 30;
    deviceConfig.calibrationPwr1[5] = 40;
    deviceConfig.calibrationPwr1[6] = 50;
    deviceConfig.calibrationPwr1[7] = 58;
    deviceConfig.calibrationPwr1[8] = 66;
    deviceConfig.calibrationPwr1[9] = 76;
    deviceConfig.calibrationPwr1[10] = 85;
    deviceConfig.calibrationPwr1[11] = 95;
    deviceConfig.calibrationPwr1[12] = 103;
    deviceConfig.calibrationPwr1[13] = 113;
    deviceConfig.calibrationPwr1[14] = 120;
    deviceConfig.calibrationPwr1[15] = 129;
    deviceConfig.calibrationPwr1[16] = 136;
    deviceConfig.calibrationPwr1[17] = 145;
    deviceConfig.calibrationPwr1[18] = 147;
    deviceConfig.calibrationPwr1[19] = 150;

    for(i = 0;i <= 19;i ++){//清空其他波长
      deviceConfig.calibrationPwr2[i] = i;
      deviceConfig.calibrationPwr3[i] = i;
      deviceConfig.calibrationPwr4[i] = i;
      deviceConfig.calibrationPwr5[i] = i;
      deviceConfig.calibrationPwr6[i] = i;
      deviceConfig.calibrationPwr7[i] = i;
    }
    deviceConfig.redLaserDecay = 100;
#endif

#if defined(MODLE_M450_980_200_60_D275_22_VI1_GP)
    //CH0-1470
    deviceConfig.calibrationPwr0[0] = 25;
    deviceConfig.calibrationPwr0[1] = 50;
    deviceConfig.calibrationPwr0[2] = 75;
    deviceConfig.calibrationPwr0[3] = 100;
    deviceConfig.calibrationPwr0[4] = 125;
    deviceConfig.calibrationPwr0[5] = 150;
    deviceConfig.calibrationPwr0[6] = 175;
    deviceConfig.calibrationPwr0[7] = 200;
    deviceConfig.calibrationPwr0[8] = 225;
    deviceConfig.calibrationPwr0[9] = 250;
    deviceConfig.calibrationPwr0[10] = 275;
    deviceConfig.calibrationPwr0[11] = 300;
    deviceConfig.calibrationPwr0[12] = 325;
    deviceConfig.calibrationPwr0[13] = 350;
    deviceConfig.calibrationPwr0[14] = 375;
    deviceConfig.calibrationPwr0[15] = 400;
    deviceConfig.calibrationPwr0[16] = 425;
    deviceConfig.calibrationPwr0[17] = 450;
    deviceConfig.calibrationPwr0[18] = 470;
    deviceConfig.calibrationPwr0[19] = 500;
    //CH1-1470
    deviceConfig.calibrationPwr1[0] = 25;
    deviceConfig.calibrationPwr1[1] = 50;
    deviceConfig.calibrationPwr1[2] = 75;
    deviceConfig.calibrationPwr1[3] = 100;
    deviceConfig.calibrationPwr1[4] = 125;
    deviceConfig.calibrationPwr1[5] = 150;
    deviceConfig.calibrationPwr1[6] = 175;
    deviceConfig.calibrationPwr1[7] = 200;
    deviceConfig.calibrationPwr1[8] = 225;
    deviceConfig.calibrationPwr1[9] = 250;
    deviceConfig.calibrationPwr1[10] = 275;
    deviceConfig.calibrationPwr1[11] = 300;
    deviceConfig.calibrationPwr1[12] = 325;
    deviceConfig.calibrationPwr1[13] = 350;
    deviceConfig.calibrationPwr1[14] = 375;
    deviceConfig.calibrationPwr1[15] = 400;
    deviceConfig.calibrationPwr1[16] = 425;
    deviceConfig.calibrationPwr1[17] = 450;
    deviceConfig.calibrationPwr1[18] = 470;
    deviceConfig.calibrationPwr1[19] = 500;
    //CH2-1470
    deviceConfig.calibrationPwr2[0] = 25;
    deviceConfig.calibrationPwr2[1] = 50;
    deviceConfig.calibrationPwr2[2] = 75;
    deviceConfig.calibrationPwr2[3] = 100;
    deviceConfig.calibrationPwr2[4] = 125;
    deviceConfig.calibrationPwr2[5] = 150;
    deviceConfig.calibrationPwr2[6] = 175;
    deviceConfig.calibrationPwr2[7] = 200;
    deviceConfig.calibrationPwr2[8] = 225;
    deviceConfig.calibrationPwr2[9] = 250;
    deviceConfig.calibrationPwr2[10] = 275;
    deviceConfig.calibrationPwr2[11] = 300;
    deviceConfig.calibrationPwr2[12] = 325;
    deviceConfig.calibrationPwr2[13] = 350;
    deviceConfig.calibrationPwr2[14] = 375;
    deviceConfig.calibrationPwr2[15] = 400;
    deviceConfig.calibrationPwr2[16] = 425;
    deviceConfig.calibrationPwr2[17] = 450;
    deviceConfig.calibrationPwr2[18] = 470;
    deviceConfig.calibrationPwr2[19] = 500;
    //CH3-1470
    deviceConfig.calibrationPwr3[0] = 25;
    deviceConfig.calibrationPwr3[1] = 50;
    deviceConfig.calibrationPwr3[2] = 75;
    deviceConfig.calibrationPwr3[3] = 100;
    deviceConfig.calibrationPwr3[4] = 125;
    deviceConfig.calibrationPwr3[5] = 150;
    deviceConfig.calibrationPwr3[6] = 175;
    deviceConfig.calibrationPwr3[7] = 200;
    deviceConfig.calibrationPwr3[8] = 225;
    deviceConfig.calibrationPwr3[9] = 250;
    deviceConfig.calibrationPwr3[10] = 275;
    deviceConfig.calibrationPwr3[11] = 300;
    deviceConfig.calibrationPwr3[12] = 325;
    deviceConfig.calibrationPwr3[13] = 350;
    deviceConfig.calibrationPwr3[14] = 375;
    deviceConfig.calibrationPwr3[15] = 400;
    deviceConfig.calibrationPwr3[16] = 425;
    deviceConfig.calibrationPwr3[17] = 450;
    deviceConfig.calibrationPwr3[18] = 470;
    deviceConfig.calibrationPwr3[19] = 500;
    //CH4-980
    deviceConfig.calibrationPwr4[0] = 25;
    deviceConfig.calibrationPwr4[1] = 50;
    deviceConfig.calibrationPwr4[2] = 75;
    deviceConfig.calibrationPwr4[3] = 100;
    deviceConfig.calibrationPwr4[4] = 125;
    deviceConfig.calibrationPwr4[5] = 150;
    deviceConfig.calibrationPwr4[6] = 175;
    deviceConfig.calibrationPwr4[7] = 200;
    deviceConfig.calibrationPwr4[8] = 225;
    deviceConfig.calibrationPwr4[9] = 250;
    deviceConfig.calibrationPwr4[10] = 275;
    deviceConfig.calibrationPwr4[11] = 300;
    deviceConfig.calibrationPwr4[12] = 325;
    deviceConfig.calibrationPwr4[13] = 350;
    deviceConfig.calibrationPwr4[14] = 375;
    deviceConfig.calibrationPwr4[15] = 400;
    deviceConfig.calibrationPwr4[16] = 425;
    deviceConfig.calibrationPwr4[17] = 450;
    deviceConfig.calibrationPwr4[18] = 470;
    deviceConfig.calibrationPwr4[19] = 500;

    for(i = 0;i <= 19;i ++){//清空其他波长
      //deviceConfig.calibrationPwr1[i] = i;
      //deviceConfig.calibrationPwr2[i] = i;
      //deviceConfig.calibrationPwr3[i] = i;
      //deviceConfig.calibrationPwr4[i] = i;
      deviceConfig.calibrationPwr5[i] = i;
      deviceConfig.calibrationPwr6[i] = i;
      deviceConfig.calibrationPwr7[i] = i;
    }
    deviceConfig.redLaserDecay = 100;
#endif

    deviceConfig.fiberDetect = CONFIG_FIBER_PD_THRESHOLD;
    deviceConfig.mfg_year = 2026;
    deviceConfig.mfg_month = 04;
    deviceConfig.mfg_day = 06;

    sprintf(deviceConfig.serialNumber, "XXXX-XXXX");
    deviceConfig.greenLedDc = CONFIG_GREEN_LED_DEFAULT_DC;
    deviceConfig.redLedDc = CONFIG_RED_LED_DEFAULT_DC;
    deviceConfig.blueLedDc = CONFIG_BLUE_LED_DEFAULT_DC;
    deviceConfig.redAimGain = CONFIG_LASER_RAIM_GAIN;
    deviceConfig.redAimOffset = CONFIG_LASER_RAIM_OFFSET;
    deviceConfig.greenAimGain = CONFIG_LASER_GAIM_GAIN;
    deviceConfig.greenAimOffset = CONFIG_LASER_GAIM_OFFSET;
    deviceConfig.fiberDetect = CONFIG_FIBER_PD_THRESHOLD;
#if defined(LYPE_MCU_1V0_20260106)
    deviceConfig.normalOpenInterLock = 0;//默认常开联锁
#else
    deviceConfig.normalOpenInterLock = 1;//默认常开联锁
#endif
    deviceConfig.laserDiodeA_Temp = CONFIG_LASER_A_DIODE_SET_TEMP;
    deviceConfig.laserDiodeB_Temp = CONFIG_LASER_B_DIODE_SET_TEMP;
    saveDeviceConfig();
  }
  else{
    printf("%s,%d,%s:load device config done...\n",__FILE__, __LINE__, __func__);
  }
}
void saveDeviceConfig(void){//将配置写入EPROM
  uint32_t crc32_cfg;
  epromWrite(CONFIG_EPROM_CONFIG_START, (uint8_t*)&deviceConfig, sizeof(deviceConfig));//写入EPROM
  crc32_cfg = sPlcCrc32Calc((uint32_t *)&deviceConfig, (sizeof(deviceConfig) / 4));
  epromWriteDword(CONFIG_EPROM_CFG_CRC, &crc32_cfg);//写入校验值
  printf("%s,%d,%s:save device config to eprom done...(CFG CRC:0x%08X)\n",__FILE__, __LINE__, __func__, crc32_cfg);
}
void saveCalibrationTable(uint8_t channel){//储存选定通道的功率校准表
  uint32_t crc32_cfg;
  uint8_t *memberAddr;//成员地址
  uint8_t *structAddr;//结构体地址
  uint32_t writeSize, epromWriteAddr;
  structAddr = (uint8_t*)&deviceConfig;
  switch(channel){
    case LASER_DAC_CHANNEL_CH0:{
      memberAddr = (uint8_t*)deviceConfig.calibrationPwr0;
      writeSize = sizeof(deviceConfig.calibrationPwr0);
      break;
    }
    case LASER_DAC_CHANNEL_CH1:{
      memberAddr = (uint8_t*)deviceConfig.calibrationPwr1;
      writeSize = sizeof(deviceConfig.calibrationPwr1);
      break;
    }
    case LASER_DAC_CHANNEL_CH2:{
      memberAddr = (uint8_t*)deviceConfig.calibrationPwr2;
      writeSize = sizeof(deviceConfig.calibrationPwr2);
      break;
    }
    case LASER_DAC_CHANNEL_CH3:{
      memberAddr = (uint8_t*)deviceConfig.calibrationPwr3;
      writeSize = sizeof(deviceConfig.calibrationPwr3);
      break;
    }
    case LASER_DAC_CHANNEL_CH4:{
      memberAddr = (uint8_t*)deviceConfig.calibrationPwr4;
      writeSize = sizeof(deviceConfig.calibrationPwr4);
      break;
    }
    case LASER_DAC_CHANNEL_CH5:{
      memberAddr = (uint8_t*)deviceConfig.calibrationPwr5;
      writeSize = sizeof(deviceConfig.calibrationPwr5);
      break;
    }
    case LASER_DAC_CHANNEL_CH6:{
      memberAddr = (uint8_t*)deviceConfig.calibrationPwr6;
      writeSize = sizeof(deviceConfig.calibrationPwr6);
      break;
    }
    case LASER_DAC_CHANNEL_CH7:{
      memberAddr = (uint8_t*)deviceConfig.calibrationPwr7;
      writeSize = sizeof(deviceConfig.calibrationPwr7);
      break;
    }
    default:break;
  }
  epromWriteAddr = CONFIG_EPROM_CONFIG_START + structAddr - memberAddr;//计算EPROM
  epromWrite(epromWriteAddr, memberAddr, writeSize);//写入EPROM
  crc32_cfg = sPlcCrc32Calc((uint32_t *)&deviceConfig, (sizeof(deviceConfig) / 4));
  epromWriteDword(CONFIG_EPROM_CFG_CRC, &crc32_cfg);//写入校验值
  printf("%s,%d,%s:save laser channle:%d calibration table to eprom done...(CRC:0x%08X)\n",__FILE__, __LINE__, __func__, channel,crc32_cfg);
}


// 中断优先级统一收口: CubeMX 各外设初始化都会写默认优先级 5, 这里在进入
// FreeRTOS 调度前统一覆盖。激光 TIM7 置 0, 只做 GPIO/DAC 更新, 不调用
// FreeRTOS API; USART3 CLI 在 ISR 中调用 xQueueSendFromISR, 必须保持 >=5。
// 两个业务定时器的中断号按实例反查(sPlcTimIrqN), 换 TIM 时这里不需要改。
void sPlcIrqPriorityInit(void){
  IRQn_Type xLasTimIrq = sPlcTimIrqN(CONFIG_LASER_TIM);
  IRQn_Type xSplcTimIrq = sPlcTimIrqN(CONFIG_SPLC_TIM);

  if((int32_t)xLasTimIrq >= 0){
    HAL_NVIC_SetPriority(xLasTimIrq, CONFIG_IRQ_PRIO_LASER_TIM, 0);
  }
  if((int32_t)xSplcTimIrq >= 0){
    HAL_NVIC_SetPriority(xSplcTimIrq, CONFIG_IRQ_PRIO_SPLC_TIM, 0);
  }
  HAL_NVIC_SetPriority(ADC_IRQn, CONFIG_IRQ_PRIO_ADC, 0);
  HAL_NVIC_SetPriority(DMA2_Stream0_IRQn, CONFIG_IRQ_PRIO_ADC, 0);
  HAL_NVIC_SetPriority(USART1_IRQn, CONFIG_IRQ_PRIO_UART, 0);
  HAL_NVIC_SetPriority(USART3_IRQn, CONFIG_IRQ_PRIO_UART, 0);
  HAL_NVIC_SetPriority(OTG_FS_IRQn, CONFIG_IRQ_PRIO_USB, 0);
  HAL_NVIC_SetPriority(OTG_HS_IRQn, CONFIG_IRQ_PRIO_USB, 0);
}

void sPlcPortInit(void){//sPlcPort端口驱动初始化(ADC/IO/DAC)
  sPlcInputInit();
  sPlcOutputInit();
  sPlcAdcInit();
  sPlcDacInit();
}
