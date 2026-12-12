// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "sPlc.h"
#include "sPlcEprom.h"
#include "sPlcWatchdog.h"//长批量访问的进度补喂
#if !defined(CONFIG_BOOTLOADER_BUILD)
#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#endif
// ***************************************************************************
#if defined(CONFIG_EPROM_SPI)
// EPROM 独占访问锁: 所有数据读写入口都取同一把递归互斥量。
// 自检程序整段持锁, sPLC/病历/其他任务在自检与清空完成前全部阻塞, 不会穿插读写。
// Bootloader 无 RTOS, 该构建下锁为空实现。
#if !defined(CONFIG_BOOTLOADER_BUILD)
static SemaphoreHandle_t s_epromMutex = NULL;

// 等锁切片(ms): 自检/整片擦除会长时间持锁, 主业务任务不能在最外面整段阻塞,
// 否则 release 版开着看门狗时会被复位(8s 窗口远小于整片 512KB 遍历耗时)。
// 因此分片等待, 每个切片超时补喂一次看门狗, 直到拿到锁为止。
#define EPROM_LOCK_WAIT_SLICE_MS             50U

void epromLock(void){
  if(s_epromMutex != NULL){
    while(xSemaphoreTakeRecursive(s_epromMutex, pdMS_TO_TICKS(EPROM_LOCK_WAIT_SLICE_MS)) != pdTRUE){
      sPlcWatchdogFeed();//等锁期间本任务不推进主循环, 在此补喂(看门狗未启动时为空操作)
    }
  }
}

void epromUnlock(void){
  if(s_epromMutex != NULL){
    (void)xSemaphoreGiveRecursive(s_epromMutex);
  }
}
#else
void epromLock(void){
}

void epromUnlock(void){
}
#endif

// 长批量访问的进度点: 自检/整片清空要遍历整个 EPROM(512KB, 数十万次单字节访问),
// release 版默认开着 8s 看门狗, 主业务任务长时间得不到调度就会被复位。
// 这里按"访问次数"记账, 每 1024 次访问喂一次狗: 只有真正有进展才喂,
// 单次访问内部若卡死(SPI 拿不到数据)则不再喂, 看门狗仍能正常复位。
#if !defined(CONFIG_BOOTLOADER_BUILD)
static uint32_t s_epromAccessCnt = 0UL;

static void prvEpromAccessProgress(void){
  s_epromAccessCnt++;
  if((s_epromAccessCnt & 0x3FFUL) == 0UL){
    sPlcWatchdogFeed();//看门狗未启动时为空操作
  }
}
#else
#define prvEpromAccessProgress()   do{}while(0)
#endif

typedef enum {
  WREN    = 0x06,   // 写使能
  WRDI    = 0x04,   // 写禁止
  RDSR    = 0x05,   // 读状态寄存器
  WRSR    = 0x01,   // 写状态寄存器
  READ    = 0x03,   // 读数据
  WRITE   = 0x02,   // 写数据
  FSTRD   = 0x0B,   // 快速读
  RDID    = 0x9F,   // 读设备ID
  SLEEP   = 0xB9    // 进入睡眠
}EPROM_CMD_T;

#define CONFIG_EPROM_MANUFACTURER_ID         0x04//富士通/FRAM厂商码(JEP106)
static epromIdStatus_t epromIdStatus = EPROM_ID_OK;//开机设备ID核对结果

//按RDID密度码解码容量(字节): 富士通MB85RS系列密度字段在Product ID第1字节(id[2])低5位,
//容量字节=2^(密度码+10); 密度码3=64Kbit(8KB) ... 7=1Mbit(128KB), 厂商不符或不支持返回0
uint32_t epromDecodeCapacity(const uint8_t id[4]){
  uint8_t density;
  if(id == NULL){
    return 0UL;
  }
  if(id[0] != CONFIG_EPROM_MANUFACTURER_ID){
    return 0UL;
  }
  density = id[2] & 0x1FU;
  //密度码有效区间: 3->8KB(2^13) ... 7->128KB(2^17), 保证移位不溢出uint32
  if((density < 3U) || (density > 7U)){
    return 0UL;
  }
  return (1UL << (density + 10));
}

epromIdStatus_t epromGetIdStatus(void){
  return epromIdStatus;
}

//读取RDID并核对: 厂商/密度码可识别且解码容量==CONFIG_EPROM_SIZE才置OK, 否则记录对应错误
epromIdStatus_t epromVerifyDeviceId(void){
  uint8_t id[4];
  uint32_t decoded;
  if(epromReadDeviceId(id) != HAL_OK){
    epromIdStatus = EPROM_ID_ERR_READ;
    printf("EPROM ID READ FAIL\n");
    return epromIdStatus;
  }
  printf("EPROM ID:%02X%02X%02X%02X\n", id[0], id[1], id[2], id[3]);
  decoded = epromDecodeCapacity(id);
  if(decoded == 0UL){
    epromIdStatus = EPROM_ID_ERR_UNKNOWN;
    printf("EPROM ID:UNKNOWN/UNSUPPORTED DEVICE\n");
    return epromIdStatus;
  }
  if(decoded != (uint32_t)CONFIG_EPROM_SIZE){
    epromIdStatus = EPROM_ID_ERR_MISMATCH;
    printf("EPROM ID MISMATCH: decoded=%lu configured=%lu\n",
      (unsigned long)decoded, (unsigned long)CONFIG_EPROM_SIZE);
    return epromIdStatus;
  }
  epromIdStatus = EPROM_ID_OK;
  printf("EPROM ID VERIFY OK:%lu bytes\n", (unsigned long)decoded);
  return epromIdStatus;
}

void epromInit(void){
  uint8_t wtmp, rtmp;
#if !defined(CONFIG_BOOTLOADER_BUILD)
  if(s_epromMutex == NULL){
    s_epromMutex = xSemaphoreCreateRecursiveMutex();//调度器已启动, 所有任务共用同一把EPROM锁
  }
#endif
  EPROM_SPI_NSS_DESEL;
  epromVerifyDeviceId();//读取并核对设备ID(同时打印), 结果经epromGetIdStatus可查
  // 关闭硬件块保护: 病历记录从区块高端向下增长, 历史遗留 BP1=1 会保护高1/2阵列(0x8000-0xFFFF),
  // 记录写入被 FRAM 静默拒绝(SPI 仍返回成功), 重启后 Recovery 扫描为空、列表空白。
  // 越界防护由软件 InRegion/FreeBytesPR 保证, 无需硬件块保护, 状态寄存器清0(WPEN/BP1/BP0全0)
  wtmp = 0;
  epromReadStatusReg(&rtmp);
  printf("OLD STATUS REGISTER:%02X\n", rtmp);
  epromWriteEnable(true);
  epromWriteStatusReg(&wtmp);
  epromReadStatusReg(&rtmp);
  printf("NEW STATUS REGISTER:%02X\n", rtmp);
  EPROM_SPI_NSS_DESEL;
}

SPLC_FORCE_INLINE HAL_StatusTypeDef epromReadStatusReg(uint8_t *status){//读状态寄存器
  HAL_StatusTypeDef ret;
  uint8_t cmd = RDSR;
  EPROM_SPI_NSS_SEL;
  __ASM volatile ("NOP");
  ret = HAL_SPI_Transmit(&CONFIG_EPROM_BUS_HANDLE, &cmd, 1, CONFIG_EPROM_TIMEOUT);
  ret = HAL_SPI_Receive(&CONFIG_EPROM_BUS_HANDLE, status, 1, CONFIG_EPROM_TIMEOUT);
  __ASM volatile ("NOP");
  EPROM_SPI_NSS_DESEL;
  __ASM volatile ("NOP");
  return ret;
}

SPLC_FORCE_INLINE HAL_StatusTypeDef epromWriteStatusReg(uint8_t *status){//写状态寄存器
  HAL_StatusTypeDef ret;
  uint8_t cmd = WRSR;
  EPROM_SPI_NSS_SEL;
  __ASM volatile ("NOP");
  ret = HAL_SPI_Transmit(&CONFIG_EPROM_BUS_HANDLE, &cmd, 1, CONFIG_EPROM_TIMEOUT);
  ret = HAL_SPI_Transmit(&CONFIG_EPROM_BUS_HANDLE, status, 1, CONFIG_EPROM_TIMEOUT);
  __ASM volatile ("NOP");
  EPROM_SPI_NSS_DESEL;
  __ASM volatile ("NOP");
  return ret;
}

SPLC_FORCE_INLINE HAL_StatusTypeDef epromReadDeviceId(uint8_t *id){//读设备ID（4字节：厂商ID+续码+产品ID1+产品ID2）
  HAL_StatusTypeDef ret;
  uint8_t cmd = RDID;
  EPROM_SPI_NSS_SEL;
  __ASM volatile ("NOP");
  ret = HAL_SPI_Transmit(&CONFIG_EPROM_BUS_HANDLE, &cmd, 1, CONFIG_EPROM_TIMEOUT);
  ret = HAL_SPI_Receive(&CONFIG_EPROM_BUS_HANDLE, id, 4, CONFIG_EPROM_TIMEOUT);
  __ASM volatile ("NOP");
  EPROM_SPI_NSS_DESEL;
  __ASM volatile ("NOP");
  return ret;
}

SPLC_FORCE_INLINE HAL_StatusTypeDef epromWriteEnable(bool en){//写使能（所有写操作前必须调用）
  HAL_StatusTypeDef ret;
  uint8_t cmd;
  EPROM_SPI_NSS_SEL;
  __ASM volatile ("NOP");
  if(en){
    cmd = WREN;
  }
  else{
    cmd = WRDI;
  }
  ret = HAL_SPI_Transmit(&CONFIG_EPROM_BUS_HANDLE, &cmd, 1, CONFIG_EPROM_TIMEOUT); // 发送写使能指令
  __ASM volatile ("NOP");
  EPROM_SPI_NSS_DESEL;
  __ASM volatile ("NOP");
  return ret;
}

SPLC_FORCE_INLINE HAL_StatusTypeDef epromReadByte(uint32_t addr, uint8_t *rdat){//读1字节 addr: 24位地址（MB85RS2MTA 只用低18位） rdat: 输出1字节
  HAL_StatusTypeDef ret;
  uint8_t tempBuf[8], rxBuf[8];//命令+地址+数据一次收发: 必须容纳txLen(3或4)+1字节, 原[4]在24bit地址(txLen=4)时rxBuf[4]越界
  uint16_t txLen;
  prvEpromAccessProgress();//每1024次访问补喂一次看门狗(自检/整片清空的长遍历不会饿死)
  epromLock();
  EPROM_SPI_NSS_SEL;
  __ASM volatile ("NOP");
  if(CONFIG_EPROM_SIZE > 0x10000){
    tempBuf[0] = READ;
    tempBuf[1] = (addr >> 16) & 0xFF;
    tempBuf[2] = (addr >> 8)  & 0xFF;
    tempBuf[3] =  addr        & 0xFF;
    txLen = 4;
  }
  else{
    tempBuf[0] = READ;
    tempBuf[1] = (addr >> 8)  & 0xFF;
    tempBuf[2] =  addr        & 0xFF;
    tempBuf[3] = 0xFF;//占位
    txLen = 3;
  }
  //注意: MB85RS FRAM读时序为"命令+地址移入完成后输出数据":
  //512TPN(16bit地址,txLen=3)数据自第4传输字节起, 2MTA(24bit地址,txLen=4)数据自第5传输字节起,
  //故统一从rxBuf[txLen]取数
  ret = HAL_SPI_TransmitReceive(&CONFIG_EPROM_BUS_HANDLE, tempBuf, rxBuf, (uint16_t)(txLen + 1), CONFIG_EPROM_TIMEOUT);
  *rdat = rxBuf[txLen];
  EPROM_SPI_NSS_DESEL;
  epromUnlock();
  return ret;
}

SPLC_FORCE_INLINE HAL_StatusTypeDef epromWriteByte(uint32_t addr, uint8_t *wdat){//写1字节addr: 24位地址wdat: 输入1字节
  HAL_StatusTypeDef ret;
  uint8_t tempBuf[5];//命令+地址+数据一次发送(减少HAL调用)
  prvEpromAccessProgress();//每1024次访问补喂一次看门狗
  epromLock();
  epromWriteEnable(true);
  EPROM_SPI_NSS_SEL;
  if(CONFIG_EPROM_SIZE > 0x10000){
    tempBuf[0] = WRITE;
    tempBuf[1] = (addr >> 16) & 0xFF;
    tempBuf[2] = (addr >> 8)  & 0xFF;
    tempBuf[3] =  addr        & 0xFF;
    tempBuf[4] = *wdat;
    ret = HAL_SPI_Transmit(&CONFIG_EPROM_BUS_HANDLE, tempBuf, 5, CONFIG_EPROM_TIMEOUT);
  }
  else{
    tempBuf[0] = WRITE;
    tempBuf[1] = (addr >> 8)  & 0xFF;
    tempBuf[2] =  addr        & 0xFF;
    tempBuf[3] = *wdat;
    ret = HAL_SPI_Transmit(&CONFIG_EPROM_BUS_HANDLE, tempBuf, 4, CONFIG_EPROM_TIMEOUT);
  }
  EPROM_SPI_NSS_DESEL;
  epromUnlock();
  return ret;
}

SPLC_FORCE_INLINE HAL_StatusTypeDef epromRead(uint32_t addr, uint8_t *pBuf, uint16_t len){//批量读addr: 起始地址pBuf: 输出缓冲区len: 字节数
  HAL_StatusTypeDef ret;
  uint8_t tempBuf[8], rxBuf[8];//小批量(≤4B)命令+地址+数据合并收发缓冲: 必须容纳txLen(3或4)+len(≤4),
                               //原tempBuf[4]在txLen=3/len=4时memset(&tempBuf[3],0xFF,4)会越界3字节,
                               //-Otime内联后正好踩进本函数的保存寄存器区, 导致调用者指针被改坏
  uint16_t txLen;
  epromLock();
  EPROM_SPI_NSS_SEL;
  if(CONFIG_EPROM_SIZE > 0x10000){
    tempBuf[0] = READ;
    tempBuf[1] = (addr >> 16) & 0xFF;
    tempBuf[2] = (addr >> 8)  & 0xFF;
    tempBuf[3] =  addr        & 0xFF;
    txLen = 4;
  }
  else{
    tempBuf[0] = READ;
    tempBuf[1] = (addr >> 8)  & 0xFF;
    tempBuf[2] =  addr        & 0xFF;
    txLen = 3;
  }
  if(len <= 4){//小批量: 命令+地址与数据一次TransmitReceive完成
    //注意: MB85RS FRAM读时序为"命令+地址移入完成后输出数据":
    //512TPN(16bit地址,txLen=3)数据自第4传输字节起, 2MTA(24bit地址,txLen=4)数据自第5传输字节起,
    //故统一从rxBuf[txLen]取数
    memset(&tempBuf[txLen], 0xFF, len);
    ret = HAL_SPI_TransmitReceive(&CONFIG_EPROM_BUS_HANDLE, tempBuf, rxBuf, (uint16_t)(txLen + len), CONFIG_EPROM_TIMEOUT);
    memcpy(pBuf, &rxBuf[txLen], len);
  }
  else{//大批量: 命令/地址与数据分两次(传输大头在数据,合并需大缓冲无收益)
    ret = HAL_SPI_Transmit(&CONFIG_EPROM_BUS_HANDLE, tempBuf, txLen, CONFIG_EPROM_TIMEOUT);
    ret = HAL_SPI_Receive(&CONFIG_EPROM_BUS_HANDLE, pBuf, len, 100);
  }
  EPROM_SPI_NSS_DESEL;
  epromUnlock();
  return ret;
}

SPLC_FORCE_INLINE HAL_StatusTypeDef epromWrite(uint32_t addr, uint8_t *pBuf, uint16_t len){//批量写
  HAL_StatusTypeDef ret;
  uint8_t tempBuf[8];//小批量(≤4B)命令+地址+数据合并缓冲
  uint16_t txLen;
  epromLock();
  epromWriteEnable(true);
  EPROM_SPI_NSS_SEL;
  if(CONFIG_EPROM_SIZE > 0x10000){
    tempBuf[0] = WRITE;
    tempBuf[1] = (addr >> 16) & 0xFF;
    tempBuf[2] = (addr >> 8)  & 0xFF;
    tempBuf[3] =  addr        & 0xFF;
    txLen = 4;
  }
  else{
    tempBuf[0] = WRITE;
    tempBuf[1] = (addr >> 8)  & 0xFF;
    tempBuf[2] =  addr        & 0xFF;
    txLen = 3;
  }
  if(len <= 4){//小批量: 命令+地址+数据一次Transmit完成
    memcpy(&tempBuf[txLen], pBuf, len);
    ret = HAL_SPI_Transmit(&CONFIG_EPROM_BUS_HANDLE, tempBuf, (uint16_t)(txLen + len), CONFIG_EPROM_TIMEOUT);
  }
  else{//大批量: 命令/地址与数据分两次(传输大头在数据,合并需大缓冲无收益)
    ret = HAL_SPI_Transmit(&CONFIG_EPROM_BUS_HANDLE, tempBuf, txLen, CONFIG_EPROM_TIMEOUT);
    ret = HAL_SPI_Transmit(&CONFIG_EPROM_BUS_HANDLE, (uint8_t*)pBuf, len, CONFIG_EPROM_TIMEOUT);
  }
  EPROM_SPI_NSS_DESEL;
  epromUnlock();
  return ret;
}

SPLC_FORCE_INLINE HAL_StatusTypeDef epromReadHword(uint32_t addr, uint16_t *rdat){//16位读/写
  return epromRead(addr, (uint8_t*)rdat, 2);
}

SPLC_FORCE_INLINE HAL_StatusTypeDef epromWriteHword(uint32_t addr, uint16_t *wdat){
  return epromWrite(addr, (uint8_t*)wdat, 2);
}

SPLC_FORCE_INLINE HAL_StatusTypeDef epromReadDword(uint32_t addr, uint32_t *rdat){//32位读/写
  return epromRead(addr, (uint8_t*)rdat, 4);
}

SPLC_FORCE_INLINE HAL_StatusTypeDef epromWriteDword(uint32_t addr, uint32_t *wdat){
  return epromWrite(addr, (uint8_t*)wdat, 4);
}



#endif









