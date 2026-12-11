// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// 2026-12-11 已退役(不再参与编译): 本文件与公共 sPlcPort/sPlcFanCtrl.c 重复实现
// setFanSpeed, 且其 8 通道分支引用的 SET_FAN3..7_* 宏本板从未定义, 该驱动在本板上
// 从未编译通过。本板风扇统一由公共风扇控制接管(见 sPlc.h 风扇通道契约), 文件仅留档。
// ----------------------------------------------------------------------------

// --------------------------------------------------------------------------
#include "fanSpeed.h"
// --------------------------------------------------------------------------
static int16_t FanSpeed[8] = {0, 0, 0, 0, 0, 0, 0, 0};
// --------------------------------------------------------------------------
void setFanSpeed(FAN_CHANNLE_ENMU ch, int16_t speed){//设置风扇转速
  switch(ch){
  case FAN_CH0:{//关联水温
      if(FanSpeed[0] != speed){
    if(speed > CONFIG_FAN_MAX_DC){
          speed = CONFIG_FAN_MAX_DC;
    }
    if(speed < CONFIG_FAN_MIN_DC){
          speed = CONFIG_FAN_MIN_DC;
    }
    if(speed <= 0){
          SET_FAN0_OFF;
    }
    else if(speed >0 && speed < 100){
          SET_FAN0_ON;
          SET_FAN0_SPEED(speed);
    }
    else if(speed >= 100){
          SET_FAN0_ON;
          SET_FAN0_SPEED(100);
    }
    FanSpeed[0] = speed;
    //printf("%s,%d,%s:set ch:%d fan:%d\n",__FILE__, __LINE__, __func__, ch, speed);
      }
      break;
  }
  case FAN_CH1:{
      if(FanSpeed[1] != speed){
    if(speed > CONFIG_FAN_MAX_DC){
          speed = CONFIG_FAN_MAX_DC;
    }
    if(speed < CONFIG_FAN_MIN_DC){
          speed = CONFIG_FAN_MIN_DC;
    }
    if(speed <= 0){
          SET_FAN1_OFF;
    }
    else if(speed >0 && speed < 100){
          SET_FAN1_ON;
          SET_FAN1_SPEED(speed);
    }
    else if(speed >= 100){
          SET_FAN1_ON;
          SET_FAN1_SPEED(100);
    }
    FanSpeed[1] = speed;
    //printf("%s,%d,%s:set ch:%d fan:%d\n",__FILE__, __LINE__, __func__, ch, speed);
      }
      break;
  }
  case FAN_CH2:{
      if(FanSpeed[2] != speed){
    if(speed > CONFIG_FAN_MAX_DC){
          speed = CONFIG_FAN_MAX_DC;
    }
    if(speed < CONFIG_FAN_MIN_DC){
          speed = CONFIG_FAN_MIN_DC;
    }
    if(speed <= 0){
          SET_FAN2_OFF;
    }
    else if(speed >0 && speed < 100){
          SET_FAN2_ON;
          SET_FAN2_SPEED(speed);
    }
    else if(speed >= 100){
          SET_FAN2_ON;
          SET_FAN2_SPEED(100);
    }
    FanSpeed[2] = speed;
    //printf("%s,%d,%s:set ch:%d fan:%d\n",__FILE__, __LINE__, __func__, ch, speed);
      }
      break;
  }
  case FAN_CH3:{
      if(FanSpeed[3] != speed){
    if(speed > CONFIG_FAN_MAX_DC){
          speed = CONFIG_FAN_MAX_DC;
    }
    if(speed < CONFIG_FAN_MIN_DC){
          speed = CONFIG_FAN_MIN_DC;
    }
    if(speed <= 0){
          SET_FAN3_OFF;
    }
    else if(speed >0 && speed < 100){
          SET_FAN3_ON;
          SET_FAN3_SPEED(speed);
    }
    else if(speed >= 100){
          SET_FAN3_ON;
          SET_FAN3_SPEED(100);
    }
    FanSpeed[3] = speed;
    //printf("%s,%d,%s:set ch:%d fan:%d\n",__FILE__, __LINE__, __func__, ch, speed);
      }
      break;
  }
  case FAN_CH4:{
      if(FanSpeed[4] != speed){
    if(speed > CONFIG_FAN_MAX_DC){
          speed = CONFIG_FAN_MAX_DC;
    }
    if(speed < CONFIG_FAN_MIN_DC){
          speed = CONFIG_FAN_MIN_DC;
    }
    if(speed <= 0){
          SET_FAN4_OFF;
    }
    else if(speed >0 && speed < 100){
          SET_FAN4_ON;
          SET_FAN4_SPEED(speed);
    }
    else if(speed >= 100){
          SET_FAN4_ON;
          SET_FAN4_SPEED(100);
    }
    FanSpeed[4] = speed;
    //printf("%s,%d,%s:set ch:%d fan:%d\n",__FILE__, __LINE__, __func__, ch, speed);
      }
      break;
  }
  case FAN_CH5:{
      if(FanSpeed[5] != speed){
    if(speed > CONFIG_FAN_MAX_DC){
          speed = CONFIG_FAN_MAX_DC;
    }
    if(speed < CONFIG_FAN_MIN_DC){
          speed = CONFIG_FAN_MIN_DC;
    }
    if(speed <= 0){
          SET_FAN5_OFF;
    }
    else if(speed >0 && speed < 100){
          SET_FAN5_ON;
          SET_FAN5_SPEED(speed);
    }
    else if(speed >= 100){
          SET_FAN5_ON;
          SET_FAN5_SPEED(100);
    }
    FanSpeed[5] = speed;
    //printf("%s,%d,%s:set ch:%d fan:%d\n",__FILE__, __LINE__, __func__, ch, speed);
      }
      break;
  }
  case FAN_CH6:{
      if(FanSpeed[6] != speed){
    if(speed > CONFIG_FAN_MAX_DC){
          speed = CONFIG_FAN_MAX_DC;
    }
    if(speed < CONFIG_FAN_MIN_DC){
          speed = CONFIG_FAN_MIN_DC;
    }
    if(speed <= 0){
          SET_FAN6_OFF;
    }
    else if(speed >0 && speed < 100){
          SET_FAN6_ON;
          SET_FAN6_SPEED(speed);
    }
    else if(speed >= 100){
          SET_FAN6_ON;
          SET_FAN6_SPEED(100);
    }
    FanSpeed[6] = speed;
    //printf("%s,%d,%s:set ch:%d fan:%d\n",__FILE__, __LINE__, __func__, ch, speed);
      }
      break;
  }
  case FAN_CH7:{
      if(FanSpeed[7] != speed){
    if(speed > CONFIG_FAN_MAX_DC){
          speed = CONFIG_FAN_MAX_DC;
    }
    if(speed < CONFIG_FAN_MIN_DC){
          speed = CONFIG_FAN_MIN_DC;
    }
    if(speed <= 0){
          SET_FAN7_OFF;
    }
    else if(speed >0 && speed < 100){
          SET_FAN7_ON;
          SET_FAN7_SPEED(speed);
    }
    else if(speed >= 100){
          SET_FAN7_ON;
          SET_FAN7_SPEED(100);
    }
    FanSpeed[7] = speed;
    //printf("%s,%d,%s:set ch:%d fan:%d\n",__FILE__, __LINE__, __func__, ch, speed);
      }
      break;
  }
  default:{
      break;
  }
  }
}

