// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#ifndef __PCA9546_H__
#define __PCA9546_H__
// --------------------------------------------------------------------------
#ifdef __cplusplus
extern "C" {
#endif
// --------------------------------------------------------------------------
#include "sPlc.h"
// --------------------------------------------------------------------------
// PCA9546 I2C 设备地址（A0/A1/A2接地，7位地址0x70，HAL库左移1位）
#define PCA9546_DEV_ADDR        0x70 << 1 // 最终通信地址：0xE0
typedef enum{// PCA9546通道枚举
  PCA9546_CHANNEL_0 = 0x01,
  PCA9546_CHANNEL_1 = 0x02,
  PCA9546_CHANNEL_2 = 0x04,
  PCA9546_CHANNEL_3 = 0x08,
  PCA9546_CHANNEL_ALL = 0x0F,
  PCA9546_CHANNEL_NONE = 0x00
} PCA9546_ChannelTypeDef;
// --------------------------------------------------------------------------
HAL_StatusTypeDef pca9546_Init(void);// 整体初始化（含复位）
void pca9546_HardwareReset(void);         // 硬件复位（无返回值, 与 pca9546.c 实现一致）
HAL_StatusTypeDef pca9546_SelectChannel(PCA9546_ChannelTypeDef channel); // 选择通道
HAL_StatusTypeDef pca9546_ReadChannel(PCA9546_ChannelTypeDef *pChannel);  // 读取通道状态
// --------------------------------------------------------------------------
#ifdef __cplusplus
}
#endif
#endif // __PCA9546_H

