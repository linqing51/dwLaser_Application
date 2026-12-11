// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------

#include "sPlc.h"
// --------------------------------------------------------------------------
void chipOutputInit(void){//IO输出初始化
  NVRAM0[Y_START] = 0x0;
  SET_TEC_CH0_OFF;
  SET_TEC_CH1_OFF;
  SET_TEC_CH2_OFF;
  SET_TEC_CH3_OFF;
  SET_TEC_CH4_OFF;
  SET_TEC_CH5_OFF;
  SET_TEC_CH6_OFF;
  SET_TEC_CH7_OFF;
  SET_TEC_GATE_CH0_OFF;
  SET_TEC_GATE_CH1_OFF;
  SET_RED_LED_OFF;
  SET_GREEN_LED_OFF;
  SET_BLUE_LED_OFF;
  SET_TICK_LED_OFF;
  SET_ERR_LED_OFF;
  printf("%s,%d,%s:output init......\n",__FILE__, __LINE__, __func__);
}

void chipOutputRefresh(void){//设置输出IO
  //YOUT0 绿灯
  if(LDP(Y_GREEN_LED)){
    SET_GREEN_LED_ON;
  }
  if(LDN(Y_GREEN_LED)){
    SET_GREEN_LED_OFF;
  }
  //YOUT1 红灯
  if(LDP(Y_RED_LED)){
    SET_RED_LED_ON;
  }
  if(LDN(Y_RED_LED)){
    SET_RED_LED_OFF;
  }

  //YOUT2 黄灯
  if(LDP(Y_YELLOW_LED)){
    //绿色+蓝色模拟黄色
    SET_BLUE_LED_ON;
  }
  if(LDN(Y_YELLOW_LED)){
    SET_BLUE_LED_OFF;
  }

  //YOUT3 TICK LED
  if(LDP(Y_TICK_LED)){
    SET_TICK_LED_ON;
  }
  if(LDN(Y_TICK_LED)){
    SET_TICK_LED_OFF;
  }

  //YOUT4 ERR LED
  if(LDP(Y_ERR_LED)){
    SET_ERR_LED_ON;
  }
  if(LDN(Y_ERR_LED)){
    SET_ERR_LED_OFF;
  }

  //YOUT5 BEEM LED
  if(LDP(Y_BEEM_LED)){
  }
  if(LDN(Y_BEEM_LED)){
  }
  //YOUT6 TEC
  if(LDP(Y_TEC)){
    SET_TEC_GATE_CH0_ON;
  }
  if(LDN(Y_TEC)){
    SET_TEC_GATE_CH0_OFF;
  }
  //YOUT7 POWER LED
  if(LDP(Y_PWR_LED)){
    SET_PWR_LED_ON;
  }
  if(LDN(Y_PWR_LED)){
    SET_PWR_LED_OFF;
  }
  //YOUT8 RESET ESTOP
  if(LDP(Y_ESTOP_RESET)){
    SET_SAFE_RESET_ON;
  }
  else{
    SET_SAFE_RESET_OFF;
  }
}

