// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "pca9546.h"
// --------------------------------------------------------------------------
void PCA9546_HardwareReset(void){//PCA9546硬件复位（低电平复位，延时后释放）
  SET_PCA9546_RESET(GPIO_PIN_RESET);// 拉低复位引脚（触发复位）
  softDelayMs(10);//延时10ms，确保芯片完成复位（根据手册要求）
  SET_PCA9546_RESET(GPIO_PIN_SET);// 释放复位引脚
  softDelayMs(5);  // 延时5ms，等待芯片稳定
}

HAL_StatusTypeDef pca9546_Init(void){//PCA9546整体初始化（先复位引脚初始化→硬件复位→通道复位）
  PCA9546_HardwareReset();//硬件复位芯片
  return pca9546_SelectChannel(PCA9546_CHANNEL_NONE);//复位通道（关闭所有通道）
}

HAL_StatusTypeDef pca9546_SelectChannel(PCA9546_ChannelTypeDef channel){//选择PCA9546的指定通道
  if((channel & 0xF0) != 0){// 检查通道参数合法性（仅低4位有效）
    return HAL_ERROR;
  }
  // I2C写入1字节控制码（A0/A1/A2接地，地址0xE0）
  return HAL_I2C_Master_Transmit(&CONFIG_I2CMUX_BUS, PCA9546_DEV_ADDR, &channel, 1, 100);
}

HAL_StatusTypeDef pca9546_ReadChannel(PCA9546_ChannelTypeDef *pChannel){//读取PCA9546当前选中的通道
  if(pChannel == NULL){
    return HAL_ERROR;
  }
  // I2C读取1字节通道状态
  return HAL_I2C_Master_Receive(&CONFIG_I2CMUX_BUS, PCA9546_DEV_ADDR, pChannel, 1, 100);
}

