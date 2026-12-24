// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#ifndef __SPLCEPROM_H__
#define __SPLCEPROM_H__
// 按具体型号宏探测系列(工程编译选项定义), F1/F4 通用, 与flash_if.h同模式
#if defined(STM32F100xB)  || defined(STM32F100xE)  || defined(STM32F101x6) || \
    defined(STM32F101xB)  || defined(STM32F101xE)  || defined(STM32F101xG) || \
    defined(STM32F102x6)  || defined(STM32F102xB)  || defined(STM32F103x6) || \
    defined(STM32F103xB)  || defined(STM32F103xE)  || defined(STM32F103xG) || \
    defined(STM32F105xC)  || defined(STM32F107xC)
  #include "stm32f1xx_hal.h"
#elif defined(STM32F405xx) || defined(STM32F415xx) || defined(STM32F407xx) || defined(STM32F417xx) || \
      defined(STM32F427xx) || defined(STM32F437xx) || defined(STM32F429xx) || defined(STM32F439xx) || \
      defined(STM32F401xC) || defined(STM32F401xE) || defined(STM32F410Tx) || defined(STM32F410Cx) || \
      defined(STM32F410Rx) || defined(STM32F411xE) || defined(STM32F446xx) || defined(STM32F469xx) || \
      defined(STM32F479xx) || defined(STM32F412Cx) || defined(STM32F412Zx) || defined(STM32F412Rx) || \
      defined(STM32F412Vx) || defined(STM32F413xx) || defined(STM32F423xx)
  #include "stm32f4xx_hal.h"
#else
  #error "sPlcEprom.h: only supports STM32F1xx / STM32F4xx!"
#endif
#include "stdbool.h"
#include "libcpu.h"

#ifdef __cplusplus
extern "C" {
#endif
// ***************************************************************************
// 设备配置区(CONFIG + CFG CRC): 固件自发路径(升级/自检/整片清除)一律跳过该区;
// 仅人工维护入口(诊断页 CLEAR_EPROM 二次确认 / CLI eprom_clear dev_cfg confirm)显式清除(AI_RULES 0.8);
// 人工授权 Bootloader U04 整片备份/恢复由 Bootloader 直接回写(0.8.3③), 不经本接口。
// ***************************************************************************
typedef enum {
  CLEAR_EPROM_ALL               = 0x01,
  CLEAR_EPROM_NVRAM              = 0x02,
  CLEAR_EPROM_FDRAM              = 0x03,
  CLEAR_EPROM_MCU_FIRMWARE_CRC        = 0x04,
  CLEAR_EPROM_LCD_FIRMWARE_CRC        = 0x05,
  CLEAR_EPROM_DEVICE_CONFIG          = 0x06,
  CLEAR_EPROM_LOG_INFO            = 0x07,
  CLEAR_EPROM_BKRAM              = 0x08,
  CLEAR_EPROM_TREATMENT           = 0x09,//清除病历/治疗记录区(含CRC)
  CLEAR_EPROM_SESSION             = 0x0A//清除会话/病历区, 但保留 MCU/LCD FW CRC 两条固件簿记(固件升级路径用)
}clarmEpromCmd_t;
// ***************************************************************************
// 开机设备ID(RDID)核对结果: 由epromVerifyDeviceId在epromInit时解码并记录
// 自动容量板(CONFIG_EPROM_AUTO_SIZE)口径: 实测优先, 读不到/不识别时回退基准容量并报警, 不阻塞启动
typedef enum {
  EPROM_ID_OK = 0,            //设备ID与配置容量一致
  EPROM_ID_OK_DIFFERS,         //实测容量与配置不同, 已按实测容量运行(仅报警)
  EPROM_ID_ERR_READ,           //RDID读取失败(SPI通信异常), 已回退配置容量
  EPROM_ID_ERR_UNKNOWN,          //厂商码不识别或密度码不支持, 已回退配置容量
  EPROM_ID_ERR_INSUFFICIENT,     //实测容量小于最小布局要求(病历区退化, 写入被InRegion拒绝)
  EPROM_ID_ERR_MISMATCH          //(旧板语义)解码容量与CONFIG_EPROM_SIZE不一致
}epromIdStatus_t;

// 运行期 EPROM 布局: 头部(MR/DM/FD/BK) + 病历区 + 尾部(配置区/日志区/CRC组/几何签名)。
// 由公共布局引擎按容量推算; 自动容量板上电实测重建, 固定板按编译期 CONFIG_EPROM_SIZE 推算。
typedef struct {
  uint32_t capacity;                                                    //容量(字节)
  uint32_t mrStart, mrEnd, dmStart, dmEnd, fdStart, fdEnd, bkStart, bkEnd;
  uint32_t crcMr, crcDm, crcFd, crcBk, crcMcuFw, crcLcdFw;
  uint32_t crcTreatment, crcCfg, crcLog;
  uint32_t geoSig;                                                      //几何签名 magic/容量码/布局版本/校验
  uint32_t treatmentStart, treatmentEnd, treatmentSize;                 //病历区(浮动)
  uint32_t configStart, configEnd, configSize;                          //设备配置区
  uint32_t logInfoStart, logInfoEnd, logInfoSize;                         //记录信息区
} epromLayout_t;

const epromLayout_t *epromLayoutGet(void);   //取当前运行期布局(未完成检测时按基准容量推算)
uint32_t epromCapacity(void);                //取当前容量(字节)
//***************************************************************************
void epromInit(void);
uint32_t epromDecodeCapacity(const uint8_t id[4]);//按RDID密度码解码容量(字节), 不识别返回0
epromIdStatus_t epromVerifyDeviceId(void);//读取并核对设备ID, 记录/返回核对结果
epromIdStatus_t epromGetIdStatus(void);//获取最近一次开机设备ID核对结果
void epromGeometrySeal(void);//按当前容量/布局版本重写尾部几何签名(非自动容量板为空操作)
HAL_StatusTypeDef epromReadStatusReg(uint8_t *status);
HAL_StatusTypeDef epromWriteStatusReg(uint8_t *status);
HAL_StatusTypeDef epromReadDeviceId(uint8_t *idBuf);
HAL_StatusTypeDef epromWriteEnable(bool en);
HAL_StatusTypeDef epromReadByte(uint32_t addr, uint8_t *dat);
HAL_StatusTypeDef epromWriteByte(uint32_t addr, uint8_t *dat);
HAL_StatusTypeDef epromReadHword(uint32_t addr, uint16_t *dat);
HAL_StatusTypeDef epromWriteHword(uint32_t addr, uint16_t *dat);
HAL_StatusTypeDef epromReadDword(uint32_t addr, uint32_t *dat);
HAL_StatusTypeDef epromWriteDword(uint32_t addr, uint32_t *dat);
HAL_StatusTypeDef epromRead(uint32_t addr, uint8_t *buf, uint16_t len);
HAL_StatusTypeDef epromWrite(uint32_t addr, uint8_t *buf, uint16_t len);
void epromLock(void);//取EPROM独占锁(递归); 自检整段持锁, 其他任务读写全部阻塞
void epromUnlock(void);//释放EPROM独占锁
// ***************************************************************************
uint8_t checkBlank(uint32_t adr, uint32_t size);//MCU Flash 查空
uint8_t clearEprom(clarmEpromCmd_t cmd);//清除EPROM内容, 返回1=全部成功/0=有失败段
uint8_t sPlcEpromTest(uint32_t loops);//EPROM 读写自测试(loops: 性能基准读写次数)

#ifdef __cplusplus
}
#endif

#endif




