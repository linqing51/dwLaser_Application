// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "hdc1080.h"
// --------------------------------------------------------------------------
inline static void hdc1080_siic_start(void);// I2C起始信号
inline static void hdc1080_siic_stop(void);// I2C停止信号
inline static void hdc1080_siic_ack(void);// 发送应答信号
inline static uint8_t hdc1080_siic_wait_ack(void);// 等待应答信号
inline static void hdc1080_siic_nack(void);//I2C 不响应
inline static void hdc1080_siic_send_byte(uint8_t data);// 发送一个字节
inline static uint8_t hdc1080_siic_read_byte(uint8_t ack);// 读取一个字节
// --------------------------------------------------------------------------
inline static void hdc1080_siic_start(void){//发送I2C起始信号
  //    _____
  //SDA      \_____________
  //    __________
  //SCL           \________

  //SDA =1
  SET_HDC1080_SDA(GPIO_PIN_SET);
  //SCL =1
  SET_HDC1080_SCL(GPIO_PIN_SET);
  softDelayUs(HDC1080_SOFTI2C_DELAY);
  //SDA = 0
  SET_HDC1080_SDA(GPIO_PIN_RESET);
  softDelayUs(HDC1080_SOFTI2C_DELAY);
  //SCL = 0
  SET_HDC1080_SCL(GPIO_PIN_RESET);
  softDelayUs(HDC1080_SOFTI2C_DELAY);
}

inline static void hdc1080_siic_stop(void){//发送I2C停止信号
  //               _______
  //SDA __________/
  //          ____________
  //SCL _____/

  //SDA = 0
  SET_HDC1080_SDA(GPIO_PIN_RESET);
  //SCL = 1
  SET_HDC1080_SCL(GPIO_PIN_SET);
  softDelayUs(HDC1080_SOFTI2C_DELAY);
  //SDA = 1
  SET_HDC1080_SDA(GPIO_PIN_SET);
  softDelayUs(HDC1080_SOFTI2C_DELAY);
}

inline static uint8_t hdc1080_siic_wait_ack(void){//等待从机应答
  uint32_t timeout = 0;
  SET_HDC1080_SDA(GPIO_PIN_SET);//SDA = 1
  softDelayUs(HDC1080_SOFTI2C_DELAY);
  SET_HDC1080_SCL(GPIO_PIN_SET);//SCL = 1
  softDelayUs(HDC1080_SOFTI2C_DELAY);
  while(GET_HDC1080_SDA){
    timeout++;
    if(timeout > 200000){
      return 0;
    }
  }

  SET_HDC1080_SCL(GPIO_PIN_RESET);//SCL = 0
  softDelayUs(HDC1080_SOFTI2C_DELAY);
  return 1;
}

inline static void hdc1080_siic_ack(void){//发送应答信号
  //           ____
  //SCL ______/    \______
  //    ____         _____
  //SDA     \_______/

  //SDA = 0
  SET_HDC1080_SDA(GPIO_PIN_RESET);
  softDelayUs(HDC1080_SOFTI2C_DELAY);
  //SCL = 1
  SET_HDC1080_SCL(GPIO_PIN_SET);
  softDelayUs(HDC1080_SOFTI2C_DELAY);
  //SCL = 0
  SET_HDC1080_SCL(GPIO_PIN_RESET);
  softDelayUs(HDC1080_SOFTI2C_DELAY);
  //SDA = 1
  SET_HDC1080_SDA(GPIO_PIN_SET);
}

inline void hdc1080_siic_nack(void){//I2C 不响应
  //           ____
  //SCL ______/    \______
  //    __________________
  //SDA

  //SDA = 1
  SET_HDC1080_SDA(GPIO_PIN_SET);
  softDelayUs(HDC1080_SOFTI2C_DELAY);
  //SCL = 1
  SET_HDC1080_SCL(GPIO_PIN_SET);
  softDelayUs(HDC1080_SOFTI2C_DELAY);
  //SCL = 0
  SET_HDC1080_SCL(GPIO_PIN_RESET);
  softDelayUs(HDC1080_SOFTI2C_DELAY);
}

void hdc1080_siic_send_byte(uint8_t data){//发送一个字节
  uint8_t i;
  for(i = 0; i < 8; i++){
    if(data & 0x80){
      //SDA = 1
      SET_HDC1080_SDA(GPIO_PIN_SET);
    }
    else{
      //SDA = 0
      SET_HDC1080_SDA(GPIO_PIN_RESET);
    }
    softDelayUs(HDC1080_SOFTI2C_DELAY);
    //SCL = 1
    SET_HDC1080_SCL(GPIO_PIN_SET);
    softDelayUs(HDC1080_SOFTI2C_DELAY);
    //SCL = 0
    SET_HDC1080_SCL(GPIO_PIN_RESET);
    if(i == 7){
      //SDA
      SET_HDC1080_SDA(GPIO_PIN_SET);
    }
    data <<= 1;
    softDelayUs(HDC1080_SOFTI2C_DELAY);
  }
}

uint8_t hdc1080_siic_read_byte(uint8_t ack){//读取一个字节
  uint8_t i, data = 0;
  for(i = 0; i < 8; i++ ){
    data <<= 1;
    SET_HDC1080_SCL(GPIO_PIN_RESET);  //SCL = 0
    SET_HDC1080_SCL(GPIO_PIN_SET);//SCL = 1
    softDelayUs(HDC1080_SOFTI2C_DELAY);
    if(GET_HDC1080_SDA){
      data++;
    }
    //SCL = 0
    SET_HDC1080_SCL(GPIO_PIN_RESET);
    softDelayUs(HDC1080_SOFTI2C_DELAY);
  }
  return data;
}

uint8_t hdc1080_init(void){//初始化HDC1080: 返回 0=成功, 1=芯片未应答
  uint8_t config = 0x00;
  // 发送起始信号
  hdc1080_siic_start();
  // 发送设备地址+写命令
  hdc1080_siic_send_byte(HDC1080_ADDR);
  if(!hdc1080_siic_wait_ack()){
    hdc1080_siic_stop();
    return 1;
  }
  // 发送配置寄存器地址
  hdc1080_siic_send_byte(HDC1080_CONFIG_REG);
  hdc1080_siic_wait_ack();

  // 配置寄存器高字节（14位分辨率，同时测量温湿度）
  config = 0x10;  // BIT4=1：同时测量温度和湿度
  hdc1080_siic_send_byte(config);
  hdc1080_siic_wait_ack();

  // 配置寄存器低字节
  hdc1080_siic_send_byte(0x00);
  hdc1080_siic_wait_ack();

  // 发送停止信号
  hdc1080_siic_stop();
  softDelayUs(20);// 等待配置生效
  return 0;
}

void hdc1080_read(int16_t *temp, int16_t *humi){//公共契约入口: 只在本次有效时更新出参
  (void)hdc1080_readValid(temp, humi);
}

uint8_t hdc1080_readValid(int16_t *temp, int16_t *humi){//读取温湿度数据: 返回 1=本次有效, 0=无应答/数据越界
  uint8_t buf[4];
  uint16_t temp_raw, humi_raw;
  int32_t t10, h10;

  if((temp == NULL) || (humi == NULL)){
    return 0;
  }
  // 发送起始信号
  hdc1080_siic_start();
  // 发送设备地址+写命令
  hdc1080_siic_send_byte(HDC1080_ADDR);
  if(!hdc1080_siic_wait_ack()){
    hdc1080_siic_stop();
    return 0;
  }
  // 发送温度寄存器地址（触发测量）
  hdc1080_siic_send_byte(HDC1080_TEMP_REG);
  if(!hdc1080_siic_wait_ack()){
    hdc1080_siic_stop();
    return 0;
  }
  // 发送停止信号
  hdc1080_siic_stop();
  softDelayMs(20);  // 等待测量完成（HDC1080 双通道 14 位转换最大约 13ms）
  // 发送起始信号
  hdc1080_siic_start();
  // 发送设备地址+读命令
  hdc1080_siic_send_byte(HDC1080_ADDR | 0x01);
  if(!hdc1080_siic_wait_ack()){
    hdc1080_siic_stop();
    return 0;
  }

  // 读取温度高字节
  buf[0] = hdc1080_siic_read_byte(0);
  hdc1080_siic_ack();
  // 读取温度低字节
  buf[1] = hdc1080_siic_read_byte(0);
  hdc1080_siic_ack();
  // 读取湿度高字节
  buf[2] = hdc1080_siic_read_byte(0);
  hdc1080_siic_ack();
  // 读取湿度低字节
  buf[3] = hdc1080_siic_read_byte(1);
  hdc1080_siic_nack();
  // 发送停止信号
  hdc1080_siic_stop();

  // 转换为实际温度和湿度
  temp_raw = ((uint16_t)buf[0] << 8) | buf[1];
  humi_raw = ((uint16_t)buf[2] << 8) | buf[3];

  if((temp_raw == 0xFFFFU) || (humi_raw == 0xFFFFU)){//未应答时总线浮空全 1, 不能当有效温度写进 EM
    return 0;
  }
  // 全程定点整数运算(0.1℃ / 0.1%RH), 避免在低优先级任务里跑浮点库
  t10 = ((int32_t)temp_raw * 1650) / 65536 - 400;
  h10 = ((int32_t)humi_raw * 1000) / 65536;
  if((t10 < -400) || (t10 > 1250)){//HDC1080 量程 -40.0 ~ +125.0℃
    return 0;
  }
  if((h10 < 0) || (h10 > 1000)){//0 ~ 100.0%RH
    return 0;
  }
  *temp = (int16_t)t10;
  *humi = (int16_t)h10;
  return 1;
}
