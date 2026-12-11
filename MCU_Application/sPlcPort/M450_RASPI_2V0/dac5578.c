// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "dac5578.h"
// --------------------------------------------------------------------------
static DAC5578_StatusTypeDef dac5578_I2C_Write(uint8_t *pBuf, uint16_t len){//底层I2C写数据（私有函数）
  HAL_StatusTypeDef hal_sta;
  hal_sta = HAL_I2C_Master_Transmit(&CONFIG_I2CMUX_BUS, DAC5578_WR_ADDR, pBuf, len, DAC5578_I2C_TIMEOUT);
  if(hal_sta == HAL_OK){
    return DAC5578_OK;
  }
  else if(hal_sta == HAL_TIMEOUT){
    return DAC5578_TIMEOUT;
  }
  else{
    return DAC5578_ERROR;
  }
}

static DAC5578_StatusTypeDef dac5578_I2C_Read(uint8_t *pBuf, uint16_t len){
  return DAC5578_ERROR;
}

DAC5578_StatusTypeDef dac5578_Init(void){//DAC5578 初始化
  // 1. I2C设备自检
  if(HAL_I2C_IsDeviceReady(&CONFIG_I2CMUX_BUS, DAC5578_WR_ADDR, 2U, DAC5578_I2C_TIMEOUT) != HAL_OK){
    return DAC5578_ERROR;
  }
  // 2. 软件复位，恢复默认状态
  if(dac5578_SoftReset() != DAC5578_OK){
    return DAC5578_ERROR;
  }
  softDelayMs(2);
  dac5578_SetChannel(DAC5578_CH_A, 0);
  dac5578_SetChannel(DAC5578_CH_B, 0);
  dac5578_SetChannel(DAC5578_CH_C, 0);
  dac5578_SetChannel(DAC5578_CH_D, 0);
  dac5578_SetChannel(DAC5578_CH_E, 0);
  dac5578_SetChannel(DAC5578_CH_F, 0);
  dac5578_SetChannel(DAC5578_CH_G, 0);
  dac5578_SetChannel(DAC5578_CH_H, 0);
  return DAC5578_OK;
}

DAC5578_StatusTypeDef dac5578_SetChannel(DAC5578_ChannelTypeDef ch, uint8_t data){//设置单通道输出
  uint8_t tx_buf[3] = {0U};
  // 非法通道拦截
  if(ch > DAC5578_CH_H){
    return DAC5578_ERROR;
  }
  tx_buf[0] = DAC_CMD_WRITE_IN_UPDATE(ch);
  tx_buf[1] = data;    // DAC5578只用低8bit
  tx_buf[2] = 0x00;
  return dac5578_I2C_Write(tx_buf, 3U);
}

DAC5578_StatusTypeDef dac5578_SoftReset(void){//软件复位
  uint8_t tx_buf[3] = {0U};
  tx_buf[0] = CMD_SOFT_RESET;
  tx_buf[1] = 0x00U;
  tx_buf[2] = 0x00U;
  return dac5578_I2C_Write(tx_buf, 3U);
}

//1开始
//水泵 CH3
//冷水排风扇 CH7 CH8
//前风扇 CH1 CH2

