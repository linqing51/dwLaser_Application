// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "hdc1080.h"
#include "sPlcI2cBus.h"
// --------------------------------------------------------------------------
// 总线访问统一走 sPlcI2cBus 公共抽象: 本驱动只保留 HDC1080 器件协议
// (配置寄存器写、触发温湿度转换、20ms 后读取 4 字节并定点换算),
// 原内联软件 I2C 位 bang(start/stop/ack/读写字节)已上收至 sPlcI2cBus.c 的
// 软件 I2C 适配器; 本器件挂载在板级注册的 I2C 总线实例上(如 "i2c_soft0"),
// 由 sPlcDevFind("hdc1080") 取得总线与地址, 换硬件/软件 I2C 只需改板级挂载表。
static sPlcDev_t *prv_hdc1080Dev(void){
  return sPlcDevFind("hdc1080");
}

uint8_t hdc1080_init(void){//初始化HDC1080: 返回 0=成功, 1=芯片未应答
  sPlcDev_t *dev = prv_hdc1080Dev();
  uint8_t buf[3];

  if((dev == NULL) || (dev->bus == NULL)){
    return 1U;
  }
  // 起始 + 设备地址(写) + 配置寄存器地址 + 高字节(0x10: 同时测温度湿度, 14位) + 低字节(0x00)
  buf[0] = HDC1080_CONFIG_REG;
  buf[1] = 0x10U;
  buf[2] = 0x00U;
  if(sPlcI2cWrite(dev->bus, (uint8_t)dev->addr, buf, 3U) != SPLC_BUS_OK){
    return 1U;
  }
  softDelayUs(20);// 等待配置生效
  return 0U;
}

void hdc1080_read(int16_t *temp, int16_t *humi){//公共契约入口: 只在本次有效时更新出参
  (void)hdc1080_readValid(temp, humi);
}

uint8_t hdc1080_readValid(int16_t *temp, int16_t *humi){//读取温湿度数据: 返回 1=本次有效, 0=无应答/数据越界
  sPlcDev_t *dev = prv_hdc1080Dev();
  uint8_t reg;
  uint8_t buf[4];
  uint16_t temp_raw, humi_raw;
  int32_t t10, h10;

  if((temp == NULL) || (humi == NULL) || (dev == NULL) || (dev->bus == NULL)){
    return 0U;
  }
  // 第一阶段: 写温度寄存器地址(触发测量), 随后 STOP 等待转换
  reg = HDC1080_TEMP_REG;
  if(sPlcI2cWrite(dev->bus, (uint8_t)dev->addr, &reg, 1U) != SPLC_BUS_OK){
    return 0U;
  }
  softDelayMs(20);  // 等待测量完成（HDC1080 双通道 14 位转换最大约 13ms）
  // 第二阶段: 重新 START + 读地址, 连续读 4 字节(温度高/低, 湿度高/低)
  if(sPlcI2cRead(dev->bus, (uint8_t)dev->addr, buf, 4U) != SPLC_BUS_OK){
    return 0U;
  }

  // 转换为实际温度和湿度
  temp_raw = ((uint16_t)buf[0] << 8) | buf[1];
  humi_raw = ((uint16_t)buf[2] << 8) | buf[3];

  if((temp_raw == 0xFFFFU) || (humi_raw == 0xFFFFU)){//未应答时总线浮空全 1, 不能当有效温度写进 EM
    return 0U;
  }
  // 全程定点整数运算(0.1℃ / 0.1%RH), 避免在低优先级任务里跑浮点库
  t10 = ((int32_t)temp_raw * 1650) / 65536 - 400;
  h10 = ((int32_t)humi_raw * 1000) / 65536;
  if((t10 < -400) || (t10 > 1250)){//HDC1080 量程 -40.0 ~ +125.0℃
    return 0U;
  }
  if((h10 < 0) || (h10 > 1000)){//0 ~ 100.0%RH
    return 0U;
  }
  *temp = (int16_t)t10;
  *humi = (int16_t)h10;
  return 1U;
}
