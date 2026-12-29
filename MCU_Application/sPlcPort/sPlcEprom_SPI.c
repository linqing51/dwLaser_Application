// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "sPlc.h"
#include "sPlcEprom.h"
#include "sPlcWatchdog.h"//长批量访问的进度补喂
#include <string.h>
// 总线抽象开关: APP 与 G5 bootloader 默认走 sPlcBus/sPlcSpiBus;
// 6M3S bootloader 64KB 已超限, 工程定义 CONFIG_EPROM_BOOT_DIRECT 暂时保留直连 HAL 路径。
#if !defined(CONFIG_BOOTLOADER_BUILD) || !defined(CONFIG_EPROM_BOOT_DIRECT)
#include "sPlcBus.h"
#include "sPlcSpiBus.h"
#define EPROM_SPI_USE_BUS       1
#endif
#if !defined(CONFIG_BOOTLOADER_BUILD)
#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#endif
// ***************************************************************************
#if defined(CONFIG_EPROM_SPI)
// ---------------------------------------------------------------------------
// EPROM 底层 SPI 事务封装:
//   总线模式: 经 sPlcSpiTransaction2 一次片选完成 "命令/地址 -> 数据" 两段传输;
//   直连模式(仅 6M3S bootloader 临时豁免): 保持原 HAL_SPI_* + NSS 宏实现。
// ---------------------------------------------------------------------------
#if defined(EPROM_SPI_USE_BUS)
static sPlcBus_t *s_epromBus = NULL;

static void prv_epromCs(uint8_t asserted){
  if(asserted != 0U){
    EPROM_SPI_NSS_SEL;
  }
  else{
    EPROM_SPI_NSS_DESEL;
  }
  __ASM volatile ("NOP");
}

static void prv_epromBusBind(void){
  if(s_epromBus == NULL){
    sPlcBusInit();//幂等: 只清一次表, 不影响驱动更早/更晚注册的其他总线
    s_epromBus = sPlcBusFind("eprom");
    if(s_epromBus == NULL){
      s_epromBus = sPlcSpiHwAdd("eprom", &CONFIG_EPROM_BUS_HANDLE, prv_epromCs, CONFIG_EPROM_TIMEOUT);
    }
  }
  if(s_epromBus != NULL){
    (void)sPlcDevRegister("eprom", s_epromBus, 0U, NULL, NULL);
  }
}

static HAL_StatusTypeDef prv_epromMapStatus(sPlcBusStatus_t st){
  switch(st){
    case SPLC_BUS_OK:      return HAL_OK;
    case SPLC_BUS_BUSY:    return HAL_BUSY;
    case SPLC_BUS_TIMEOUT: return HAL_TIMEOUT;
    default:               return HAL_ERROR;
  }
}

static HAL_StatusTypeDef prv_epromXfer(const uint8_t *tx1, uint8_t *rx1, uint16_t len1,
                                       const uint8_t *tx2, uint8_t *rx2, uint16_t len2){
  if(s_epromBus == NULL){
    prv_epromBusBind();
  }
  if(s_epromBus == NULL){
    return HAL_ERROR;
  }
  return prv_epromMapStatus(sPlcSpiTransaction2(s_epromBus, tx1, rx1, len1, tx2, rx2, len2));
}
#else
static HAL_StatusTypeDef prv_epromDirectPhase(const uint8_t *tx, uint8_t *rx, uint16_t len){
  if(len == 0U){
    return HAL_OK;
  }
  if((tx != NULL) && (rx != NULL)){
    return HAL_SPI_TransmitReceive(&CONFIG_EPROM_BUS_HANDLE, (uint8_t*)tx, rx, len, CONFIG_EPROM_TIMEOUT);
  }
  if(tx != NULL){
    return HAL_SPI_Transmit(&CONFIG_EPROM_BUS_HANDLE, (uint8_t*)tx, len, CONFIG_EPROM_TIMEOUT);
  }
  if(rx != NULL){
    return HAL_SPI_Receive(&CONFIG_EPROM_BUS_HANDLE, rx, len, CONFIG_EPROM_TIMEOUT);
  }
  return HAL_ERROR;
}

static HAL_StatusTypeDef prv_epromXfer(const uint8_t *tx1, uint8_t *rx1, uint16_t len1,
                                       const uint8_t *tx2, uint8_t *rx2, uint16_t len2){
  HAL_StatusTypeDef ret;
  EPROM_SPI_NSS_SEL;
  __ASM volatile ("NOP");
  ret = prv_epromDirectPhase(tx1, rx1, len1);
  if((ret == HAL_OK) && (len2 > 0U)){
    ret = prv_epromDirectPhase(tx2, rx2, len2);
  }
  __ASM volatile ("NOP");
  EPROM_SPI_NSS_DESEL;
  __ASM volatile ("NOP");
  return ret;
}
#endif

// EPROM 独占访问锁: 所有数据读写入口都取同一把递归互斥量。
// 自检程序整段持锁, sPLC/病历/其他任务在自检与清空完成前全部阻塞, 不会穿插读写。
// Bootloader 无 RTOS, 该构建下锁为空实现。
#if !defined(CONFIG_BOOTLOADER_BUILD)
static SemaphoreHandle_t s_epromMutex = NULL;

// 等锁切片(ms): 自检/整片擦除会长时间持锁, 主业务任务不能在最外面整段阻塞,
// 否则 release 版开着看门狗时会被复位(8s 窗口远小于整片 512KB 遍历耗时)。
// 因此分片等待, 每个切片超时补喂一次看门狗, 直到拿到锁为止。
#define EPROM_LOCK_WAIT_SLICE_MS            50U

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

#define CONFIG_EPROM_MANUFACTURER_ID        0x04 //富士通/FRAM厂商码(JEP106)
static epromIdStatus_t epromIdStatus = EPROM_ID_OK;//开机设备ID核对结果

// 配置基准容量: 自动容量板取名义容量(RDID 失败回退值), 固定容量板即编译期容量
#if defined(CONFIG_EPROM_AUTO_SIZE)
  #define EPROM_CFG_BASE_SIZE               ((uint32_t)CONFIG_EPROM_NOMINAL_SIZE)
#else
  #define EPROM_CFG_BASE_SIZE               ((uint32_t)CONFIG_EPROM_SIZE)
#endif

// bootloader 分区仅 64KB: 容量检测的诊断字符串在 bootloader 构建中全部剥离(判据与状态码不变)
#if defined(CONFIG_BOOTLOADER_BUILD)
  #define EPROM_ID_LOG(...)                    do{}while(0)
#else
  #define EPROM_ID_LOG(...)                    printf(__VA_ARGS__)
#endif

//============================================================================
// 运行期容量与布局(自动容量板上电实测重建; 固定板按编译期 CONFIG_EPROM_SIZE 推算)
//   容量决定: ① SPI 地址宽度(16/24bit); ② 尾部锚定的 CRC/配置/签名地址;
//   ③ 中间病历区大小。头部(MR/DM/FD/BK)尺寸固定, 与容量无关。
//============================================================================
static epromLayout_t s_epromLayout;
static uint8_t s_epromLayoutReady = 0U;

static void prvEpromBuildLayout(uint32_t capacity){
  epromLayout_t *L = &s_epromLayout;
  uint32_t a;
  memset(L, 0, sizeof(*L));
  L->capacity = capacity;
  // 头部: 自 0 起, 尺寸与容量无关
  a = 0UL;
  L->mrStart = a;
  L->mrEnd   = a + (CONFIG_MR_SIZE * 2L) - 1L;
  a = L->mrEnd + 1L;
  L->dmStart = a;
  L->dmEnd   = a + (CONFIG_DM_SIZE * 2L) - 1L;
  a = L->dmEnd + 1L;
  L->fdStart = a;
  L->fdEnd   = a + (CONFIG_FDRAM_SIZE * 2L) - 1L;
  a = L->fdEnd + 1L;
  L->bkStart = a;
  L->bkEnd   = a + (CONFIG_BKRAM_SIZE * 4L) - 1L;
  // 尾部: 自 SIZE-1 倒推, 总长固定; 由低到高 = 几何签名 / CRC组 / 配置区 / 记录信息区
  L->logInfoEnd   = capacity - 1UL;
  L->logInfoStart = capacity - CONFIG_EPROM_FOOTER_LOGINFO_BYTES;
  L->logInfoSize  = CONFIG_EPROM_FOOTER_LOGINFO_BYTES;
  L->configEnd    = L->logInfoStart - 1UL;
  L->configStart  = capacity - CONFIG_EPROM_FOOTER_LOGINFO_BYTES - CONFIG_EPROM_FOOTER_CONFIG_BYTES;
  L->configSize   = CONFIG_EPROM_FOOTER_CONFIG_BYTES;
  L->geoSig       = capacity - CONFIG_EPROM_FOOTER_BYTES;
  // CRC 组: 紧接几何签名之上, 自低向高, 结束于配置区下一字节
  L->crcMr        = L->geoSig + CONFIG_EPROM_FOOTER_GEO_BYTES;
  L->crcDm        = L->crcMr + 4L;
  L->crcFd        = L->crcDm + 4L;
  L->crcBk        = L->crcFd + 4L;
  L->crcMcuFw     = L->crcBk + 4L;
  L->crcLcdFw     = L->crcMcuFw + 4L;
  L->crcTreatment = L->crcLcdFw + 4L;
  L->crcCfg       = L->crcTreatment + 4L;
  L->crcLog       = L->crcCfg + 4L;
  // 病历区: 头部之后到几何签名之前(容量不足时退化为 0, 写入由 InRegion/FreeBytesPR 拒绝)
  L->treatmentStart = L->bkEnd + 1UL;
  L->treatmentEnd   = L->geoSig - 1UL;
  L->treatmentSize  = (L->treatmentEnd >= L->treatmentStart) ? (L->treatmentEnd - L->treatmentStart + 1UL) : 0UL;
}

const epromLayout_t *epromLayoutGet(void){
  if(s_epromLayoutReady == 0U){//检测前的早访问: 先按配置基准容量推算, 检测完成后重建
    prvEpromBuildLayout(EPROM_CFG_BASE_SIZE);
    s_epromLayoutReady = 1U;
  }
  return &s_epromLayout;
}

uint32_t epromCapacity(void){
  return epromLayoutGet()->capacity;
}

// SPI 地址宽度: 64KB 片用 16bit 地址, >64KB 用 24bit 地址(按实测容量判定, 不按编译期配置)
static uint8_t prvEpromUse24BitAddr(void){
  return (epromCapacity() > 0x10000UL) ? 1U : 0U;
}

#if !defined(CONFIG_BOOTLOADER_BUILD)
// 容量码(几何签名用): 2^(码+10) = 容量字节, 64KB->6, 128KB->7, 256KB->8
static uint8_t prvEpromCapCode(uint32_t capacity){
  uint8_t c = 0U;
  while((capacity > 1024UL) && (c < 31U)){ capacity >>= 1; c++; }
  return c;
}

static void prvEpromGeoExpected(uint8_t out[4]){
  out[0] = 0x5AU;                                        //magic
  out[1] = prvEpromCapCode(epromCapacity());             //容量码
  out[2] = (uint8_t)CONFIG_EPROM_LAYOUT_VER;             //布局版本
  out[3] = (uint8_t)~(uint8_t)(out[0] + out[1] + out[2]);//校验
}
#endif

// bootloader 分区只有 64KB, 几何签名的诊断字符串全部剥离; 签名本体由 APP 开机补写
#if defined(CONFIG_BOOTLOADER_BUILD)
  #define EPROM_GEO_LOG(...)   do{}while(0)
#else
  #define EPROM_GEO_LOG(...)   printf(__VA_ARGS__)
#endif

void epromGeometrySeal(void){
#if defined(CONFIG_BOOTLOADER_BUILD)
  //bootloader 不维护几何签名(APP 开机负责), 仅保证整片清除后可链接
#else
  uint8_t sig[4];
  prvEpromGeoExpected(sig);
  (void)epromWrite(CONFIG_EPROM_GEO_SIG, sig, 4U);
#endif
}

// 开机几何校验: 签名缺失(新片/刚整片清除)只补写; 签名有效但与当前几何不符(换更大容量片或布局版本变化)
// 说明旧病历坐标已失效, 按"不留旧数据"清空病历区后重写签名。
static void prvEpromGeoSync(void){
#if defined(CONFIG_BOOTLOADER_BUILD)
  //bootloader 不做几何同步
#else
  uint8_t oldSig[4], expSig[4];
  uint8_t clearOld = 0U;
  prvEpromGeoExpected(expSig);
  if(epromRead(CONFIG_EPROM_GEO_SIG, oldSig, 4U) != HAL_OK){
    EPROM_GEO_LOG("EPROM GEO READ FAIL\n");
    return;
  }
  if(memcmp(oldSig, expSig, 4U) == 0){
    return;
  }
  if((oldSig[0] == 0x5AU) && ((oldSig[1] != expSig[1]) || (oldSig[2] != expSig[2]))){
    clearOld = 1U;
  }
  EPROM_GEO_LOG("EPROM GEO %s: old=%02X%02X%02X%02X exp=%02X%02X%02X%02X\n",
         (clearOld != 0U) ? "CHANGED" : "NEW",
         oldSig[0], oldSig[1], oldSig[2], oldSig[3],
         expSig[0], expSig[1], expSig[2], expSig[3]);
  if(clearOld != 0U){
    clearEprom(CLEAR_EPROM_TREATMENT);//几何变了, 旧坐标病历不可读, 清空病历区(含CRC)
  }
  epromGeometrySeal();
#endif
}

//按RDID密度码解码容量(字节): 富士通MB85RS系列 Product ID 第1字节(id[2]) 低5位为密度码,
//容量字节=2^(密度码+10)。三型手册均已核对(ID[2]含专有位, 必须只取低5位):
//  MB85RS512T  DS  -> 0x26, 密度 6 -> 64KB   (512Kbit)
//  MB85RS1MT   DS501-00022 -> 0x27, 密度 7 -> 128KB (1Mbit)
//  MB85RS2MTA  DS501-00032 -> 0x48, 密度 8 -> 256KB (2Mbit)
//厂商码不符或密度码超出支持区间返回0
uint32_t epromDecodeCapacity(const uint8_t id[4]){
  uint8_t density;
  if(id == NULL){
    return 0UL;
  }
  if(id[0] != CONFIG_EPROM_MANUFACTURER_ID){
    return 0UL;
  }
  density = id[2] & 0x1FU;
  //密度码有效区间: 3->1KB ... 8->256KB, 保证移位不溢出uint32
  if((density < 3U) || (density > 8U)){
    return 0UL;
  }
  return (1UL << (density + 10U));
}

epromIdStatus_t epromGetIdStatus(void){
  return epromIdStatus;
}

//读取RDID并判定容量策略: 自动容量板以实测容量为准(不一致/读取失败只报警不阻塞);
//固定容量板所用器件若无 RDID/设备ID 寄存器(如 FM25W256), 不发 RDID, 直接采信编译期容量
epromIdStatus_t epromVerifyDeviceId(void){
#if defined(CONFIG_EPROM_AUTO_SIZE)
  uint8_t id[4];
  uint32_t decoded;
  if(epromReadDeviceId(id) != HAL_OK){
    epromIdStatus = EPROM_ID_ERR_READ;
    EPROM_ID_LOG("EPROM ID READ FAIL: fallback capacity=%lu\n", (unsigned long)EPROM_CFG_BASE_SIZE);
    return epromIdStatus;
  }
  EPROM_ID_LOG("EPROM ID:%02X%02X%02X%02X\n", id[0], id[1], id[2], id[3]);
  decoded = epromDecodeCapacity(id);
  if(decoded == 0UL){
    epromIdStatus = EPROM_ID_ERR_UNKNOWN;
    EPROM_ID_LOG("EPROM ID:UNKNOWN/UNSUPPORTED DEVICE: fallback capacity=%lu\n",
           (unsigned long)EPROM_CFG_BASE_SIZE);
    return epromIdStatus;
  }
  if(decoded > (uint32_t)CONFIG_EPROM_HW_MAX_SIZE){//超出本构建静态缓冲上限, 按基准容量安全降级
    epromIdStatus = EPROM_ID_ERR_UNKNOWN;
    EPROM_ID_LOG("EPROM ID:SIZE %lu EXCEEDS MAX %lu: fallback capacity=%lu\n",
           (unsigned long)decoded, (unsigned long)CONFIG_EPROM_HW_MAX_SIZE,
           (unsigned long)EPROM_CFG_BASE_SIZE);
    return epromIdStatus;
  }
  prvEpromBuildLayout(decoded);//实测优先: 立即以其为准重建布局(同时决定地址宽度)
  s_epromLayoutReady = 1U;
  if(decoded < (uint32_t)CONFIG_EPROM_MIN_SIZE){
    epromIdStatus = EPROM_ID_ERR_INSUFFICIENT;
    EPROM_ID_LOG("EPROM ID:INSUFFICIENT: decoded=%lu min=%lu (treatment disabled)\n",
           (unsigned long)decoded, (unsigned long)CONFIG_EPROM_MIN_SIZE);
    return epromIdStatus;
  }
  if(decoded != (uint32_t)EPROM_CFG_BASE_SIZE){
    epromIdStatus = EPROM_ID_OK_DIFFERS;
    EPROM_ID_LOG("EPROM CAPACITY ADOPTED: decoded=%lu configured=%lu treatment=%lu\n",
           (unsigned long)decoded, (unsigned long)EPROM_CFG_BASE_SIZE,
           (unsigned long)CONFIG_EPROM_TREATMENT_SIZE);
    return epromIdStatus;
  }
  epromIdStatus = EPROM_ID_OK;
  EPROM_ID_LOG("EPROM ID VERIFY OK:%lu bytes, treatment=%lu\n",
         (unsigned long)decoded, (unsigned long)CONFIG_EPROM_TREATMENT_SIZE);
  return epromIdStatus;
#else
  //固定容量板: 器件无 RDID, 不做读取/解码比对; 布局按编译期容量(epromLayoutGet 早访问兜底)
  epromIdStatus = EPROM_ID_OK;
  EPROM_ID_LOG("EPROM FIXED CAPACITY: %lu bytes (no device ID register)\n",
         (unsigned long)EPROM_CFG_BASE_SIZE);
  return epromIdStatus;
#endif
}

void epromInit(void){
  uint8_t wtmp, rtmp;
#if !defined(CONFIG_BOOTLOADER_BUILD)
  if(s_epromMutex == NULL){
    s_epromMutex = xSemaphoreCreateRecursiveMutex();//调度器已启动, 所有任务共用同一把EPROM锁
  }
#endif
#if defined(EPROM_SPI_USE_BUS)
  prv_epromBusBind();//注册 "eprom" 硬件 SPI 总线/设备(幂等, 供首次 eprom 访问使用)
#endif
  EPROM_SPI_NSS_DESEL;
  epromVerifyDeviceId();//RDID 实测容量(自动容量板实测优先, 同时重建运行期布局), 结果经epromGetIdStatus可查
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
  prvEpromGeoSync();//尾部几何签名: 缺失补写; 几何变化则清旧病历坐标后重写
  EPROM_SPI_NSS_DESEL;
}

SPLC_FORCE_INLINE HAL_StatusTypeDef epromReadStatusReg(uint8_t *status){//读状态寄存器
  uint8_t cmd = RDSR;
  return prv_epromXfer(&cmd, NULL, 1U, NULL, status, 1U);
}

SPLC_FORCE_INLINE HAL_StatusTypeDef epromWriteStatusReg(uint8_t *status){//写状态寄存器
  uint8_t cmd = WRSR;
  return prv_epromXfer(&cmd, NULL, 1U, status, NULL, 1U);
}

SPLC_FORCE_INLINE HAL_StatusTypeDef epromReadDeviceId(uint8_t *id){//读设备ID（4字节：厂商ID+续码+产品ID1+产品ID2）
  uint8_t cmd = RDID;
  return prv_epromXfer(&cmd, NULL, 1U, NULL, id, 4U);
}

SPLC_FORCE_INLINE HAL_StatusTypeDef epromWriteEnable(bool en){//写使能（所有写操作前必须调用）
  uint8_t cmd;
  cmd = en ? (uint8_t)WREN : (uint8_t)WRDI;
  return prv_epromXfer(&cmd, NULL, 1U, NULL, NULL, 0U);
}

SPLC_FORCE_INLINE HAL_StatusTypeDef epromReadByte(uint32_t addr, uint8_t *rdat){//读1字节 addr: 24位地址（MB85RS2MTA 只用低18位） rdat: 输出1字节
  HAL_StatusTypeDef ret;
  uint8_t tempBuf[8], rxBuf[8];//命令+地址+数据一次收发: 必须容纳txLen(3或4)+1字节, 原[4]在24bit地址(txLen=4)时rxBuf[4]越界
  uint16_t txLen;
  prvEpromAccessProgress();//每1024次访问补喂一次看门狗(自检/整片清空的长遍历不会饿死)
  epromLock();
  if(prvEpromUse24BitAddr() != 0U){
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
  ret = prv_epromXfer(tempBuf, rxBuf, (uint16_t)(txLen + 1U), NULL, NULL, 0U);
  if(ret == HAL_OK){
    *rdat = rxBuf[txLen];
  }
  epromUnlock();
  return ret;
}

SPLC_FORCE_INLINE HAL_StatusTypeDef epromWriteByte(uint32_t addr, uint8_t *wdat){//写1字节addr: 24位地址wdat: 输入1字节
  HAL_StatusTypeDef ret;
  uint8_t tempBuf[5];//命令+地址+数据一次发送(减少HAL调用)
  prvEpromAccessProgress();//每1024次访问补喂一次看门狗
  epromLock();
  ret = epromWriteEnable(true);
  if(ret == HAL_OK){
    if(prvEpromUse24BitAddr() != 0U){
      tempBuf[0] = WRITE;
      tempBuf[1] = (addr >> 16) & 0xFF;
      tempBuf[2] = (addr >> 8)  & 0xFF;
      tempBuf[3] =  addr        & 0xFF;
      tempBuf[4] = *wdat;
      ret = prv_epromXfer(tempBuf, NULL, 5U, NULL, NULL, 0U);
    }
    else{
      tempBuf[0] = WRITE;
      tempBuf[1] = (addr >> 8)  & 0xFF;
      tempBuf[2] =  addr        & 0xFF;
      tempBuf[3] = *wdat;
      ret = prv_epromXfer(tempBuf, NULL, 4U, NULL, NULL, 0U);
    }
  }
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
  if(prvEpromUse24BitAddr() != 0U){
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
    ret = prv_epromXfer(tempBuf, rxBuf, (uint16_t)(txLen + len), NULL, NULL, 0U);
    if(ret == HAL_OK){
      memcpy(pBuf, &rxBuf[txLen], len);
    }
  }
  else{//大批量: 同一次片选内先发命令+地址, 再连续接收数据
    ret = prv_epromXfer(tempBuf, NULL, txLen, NULL, pBuf, len);
  }
  epromUnlock();
  return ret;
}

SPLC_FORCE_INLINE HAL_StatusTypeDef epromWrite(uint32_t addr, uint8_t *pBuf, uint16_t len){//批量写
  HAL_StatusTypeDef ret;
  uint8_t tempBuf[8];//小批量(≤4B)命令+地址+数据合并缓冲
  uint16_t txLen;
  epromLock();
  ret = epromWriteEnable(true);
  if(ret == HAL_OK){
    if(prvEpromUse24BitAddr() != 0U){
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
      ret = prv_epromXfer(tempBuf, NULL, (uint16_t)(txLen + len), NULL, NULL, 0U);
    }
    else{//大批量: 同一次片选内先发命令+地址, 再连续发送数据
      ret = prv_epromXfer(tempBuf, NULL, txLen, pBuf, NULL, len);
    }
  }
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
