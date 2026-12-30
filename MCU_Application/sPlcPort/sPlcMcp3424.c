// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
#include "sPlcMcp3424.h"
#include "sPlcI2cBus.h"

static uint8_t prv_configByte(sPlcMcp3424Channel_t ch,
                              sPlcMcp3424Rate_t rate,
                              sPlcMcp3424Pga_t pga,
                              uint8_t oneShot){
  uint8_t cfg = 0U;

  cfg |= (uint8_t)((((uint8_t)ch) & 0x03U) << 5);
  cfg |= (uint8_t)((((uint8_t)rate) & 0x03U) << 3);
  cfg |= (uint8_t)((((uint8_t)pga) & 0x03U) << 1);
  cfg |= oneShot ? 0x80U : 0x01U; // One-Shot: RDY=1,O/C=0; Continuous: O/C=1
  return cfg;
}

sPlcBusStatus_t sPlcMcp3424Init(sPlcMcp3424_t *dev, const char *busName, uint16_t addr7){
  sPlcBus_t *bus;

  if((dev == NULL) || (busName == NULL) || (addr7 > 0x7FU)){
    return SPLC_BUS_PARAM;
  }
  bus = sPlcBusFind(busName);
  if(bus == NULL){
    return SPLC_BUS_NOTFOUND;
  }
  if(bus->type != SPLC_BUS_TYPE_I2C){
    return SPLC_BUS_PARAM;
  }
  dev->bus = bus;
  dev->addr8 = (uint16_t)(addr7 << 1);
  dev->lastConfig = 0U;
  return SPLC_BUS_OK;
}

sPlcBusStatus_t sPlcMcp3424Probe(const sPlcMcp3424_t *dev){
  if((dev == NULL) || (dev->bus == NULL)){
    return SPLC_BUS_PARAM;
  }
  return sPlcBusProbe(dev->bus, dev->addr8);
}

sPlcBusStatus_t sPlcMcp3424StartOneShot(sPlcMcp3424_t *dev,
                                        sPlcMcp3424Channel_t ch,
                                        sPlcMcp3424Rate_t rate,
                                        sPlcMcp3424Pga_t pga){
  uint8_t cfg;
  sPlcBusStatus_t st;

  if((dev == NULL) || (dev->bus == NULL)){
    return SPLC_BUS_PARAM;
  }
  cfg = prv_configByte(ch, rate, pga, 1U);
  st = sPlcI2cWrite(dev->bus, (uint8_t)dev->addr8, &cfg, 1U);
  if(st == SPLC_BUS_OK){
    dev->lastConfig = cfg;
  }
  return st;
}

sPlcBusStatus_t sPlcMcp3424Read18Bit(sPlcMcp3424_t *dev, int32_t *code, uint8_t *ready){
  uint8_t buf[4];
  uint32_t raw;
  sPlcBusStatus_t st;

  if((dev == NULL) || (dev->bus == NULL) || (code == NULL) || (ready == NULL)){
    return SPLC_BUS_PARAM;
  }
  // 18bit: 3 字节数据(24bit 符号扩展对齐) + 1 字节配置(bit7=RDY)
  st = sPlcI2cRead(dev->bus, (uint8_t)dev->addr8, buf, 4U);
  if(st != SPLC_BUS_OK){
    *ready = 0U;
    return st;
  }
  *ready = ((buf[3] & 0x80U) == 0U) ? 1U : 0U;
  if(*ready == 0U){
    return SPLC_BUS_OK;
  }
  raw = ((uint32_t)buf[0] << 16) | ((uint32_t)buf[1] << 8) | (uint32_t)buf[2];
  if((raw & 0x800000UL) != 0UL){
    raw |= 0xFF000000UL;
  }
  *code = (int32_t)raw;
  return SPLC_BUS_OK;
}

uint16_t sPlcMcp3424ConversionMs(sPlcMcp3424Rate_t rate){
  switch(rate){
    case SPLC_MCP3424_RATE_240SPS:  return 5U;
    case SPLC_MCP3424_RATE_60SPS:   return 20U;
    case SPLC_MCP3424_RATE_15SPS:   return 75U;
    case SPLC_MCP3424_RATE_3P75SPS: return 280U;
    default:                        return 280U;
  }
}
