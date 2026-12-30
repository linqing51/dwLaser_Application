// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcBus.c - 轻型 MCU 总线/外设注册表实现(静态存储, 无动态分配)
#include "sPlcBus.h"
#include "sPlcWatchdog.h"
#if !defined(CONFIG_BOOTLOADER_BUILD)
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#endif

static sPlcBus_t s_busPool[SPLC_BUS_MAX];
static sPlcDev_t s_devPool[SPLC_DEV_MAX];
static uint8_t s_busTableReady = 0U;

static void prv_nameCopy(char *dst, const char *src){
  uint32_t i = 0U;
  if(dst == NULL){
    return;
  }
  if(src == NULL){
    dst[0] = '\0';
    return;
  }
  while((src[i] != '\0') && (i < (SPLC_BUS_NAME_MAX - 1U))){
    dst[i] = src[i];
    i++;
  }
  dst[i] = '\0';
}

#if !defined(CONFIG_BOOTLOADER_BUILD)
// 中断上下文或调度器尚未运行时不能阻塞取锁(与 sPlcI2cMux 旧口径一致)
static uint8_t prv_canBlock(void){
  if(__get_IPSR() != 0U){
    return 0U;
  }
  if(xTaskGetSchedulerState() != taskSCHEDULER_RUNNING){
    return 0U;
  }
  return 1U;
}
#endif

void sPlcBusInit(void){
  uint8_t i;
  if(s_busTableReady != 0U){
    return; // 静态注册表只允许初始化一次; 重复调用不破坏已注册总线/设备
  }
  for(i = 0U; i < SPLC_BUS_MAX; i++){
    s_busPool[i].used = 0U;
  }
  for(i = 0U; i < SPLC_DEV_MAX; i++){
    s_devPool[i].used = 0U;
  }
  s_busTableReady = 1U;
}

sPlcBus_t *sPlcBusRegister(const char *name, sPlcBusType_t type, const void *ops, void *ctx){
  uint8_t i;
  sPlcBus_t *bus = NULL;

  if((name == NULL) || (name[0] == '\0')){
    return NULL;
  }
  for(i = 0U; i < SPLC_BUS_MAX; i++){
    if(s_busPool[i].used == 0U){
      bus = &s_busPool[i];
      break;
    }
  }
  if(bus == NULL){
    return NULL;
  }
  prv_nameCopy(bus->nameBuf, name);
  bus->name = bus->nameBuf;
  bus->type = type;
  bus->backend = SPLC_BUS_BACKEND_UNKNOWN;
  bus->ops = ops;
  bus->ctx = ctx;
  bus->parent = NULL;
  bus->parentAddr = 0U;
  bus->parentChannel = 0U;
  bus->lock = NULL;
#if !defined(CONFIG_BOOTLOADER_BUILD)
  bus->lock = (void *)xSemaphoreCreateRecursiveMutex();
#endif
  bus->used = 1U;
  return bus;
}

sPlcBus_t *sPlcBusRegisterSegment(const char *name, sPlcBus_t *parent, uint16_t parentAddr, uint8_t parentChannel){
  uint8_t i;
  sPlcBus_t *bus = NULL;

  if((name == NULL) || (name[0] == '\0') || (parent == NULL) || (parent->used == 0U)){
    return NULL;
  }
  for(i = 0U; i < SPLC_BUS_MAX; i++){
    if(s_busPool[i].used == 0U){
      bus = &s_busPool[i];
      break;
    }
  }
  if(bus == NULL){
    return NULL;
  }
  prv_nameCopy(bus->nameBuf, name);
  bus->name = bus->nameBuf;
  bus->type = parent->type;
  bus->backend = parent->backend;
  bus->ops = parent->ops;
  bus->ctx = parent->ctx;
  bus->lock = NULL;          // 段总线不单独建锁, 统一锁根总线
  bus->parent = parent;
  bus->parentAddr = parentAddr;
  bus->parentChannel = parentChannel;
  bus->used = 1U;
  return bus;
}

sPlcBus_t *sPlcBusFind(const char *name){
  uint8_t i;
  if(name == NULL){
    return NULL;
  }
  for(i = 0U; i < SPLC_BUS_MAX; i++){
    if((s_busPool[i].used != 0U) && (strcmp(s_busPool[i].name, name) == 0)){
      return &s_busPool[i];
    }
  }
  return NULL;
}

sPlcBus_t *sPlcBusFindSegment(sPlcBus_t *parent, uint8_t channel){
  uint8_t i;
  if(parent == NULL){
    return NULL;
  }
  for(i = 0U; i < SPLC_BUS_MAX; i++){
    if((s_busPool[i].used != 0U) && (s_busPool[i].parent == parent) &&
       (s_busPool[i].parentChannel == channel)){
      return &s_busPool[i];
    }
  }
  return NULL;
}

sPlcBus_t *sPlcBusRoot(sPlcBus_t *bus){
  sPlcBus_t *p = bus;
  while((p != NULL) && (p->parent != NULL)){
    p = p->parent;
  }
  return p;
}

uint8_t sPlcBusCount(void){
  uint8_t i, n = 0U;
  for(i = 0U; i < SPLC_BUS_MAX; i++){
    if(s_busPool[i].used != 0U){
      n++;
    }
  }
  return n;
}

sPlcBus_t *sPlcBusAt(uint8_t index){
  if(index >= SPLC_BUS_MAX){
    return NULL;
  }
  return (s_busPool[index].used != 0U) ? &s_busPool[index] : NULL;
}

sPlcDev_t *sPlcDevRegister(const char *name, sPlcBus_t *bus, uint16_t addr, const void *drv, void *priv){
  uint8_t i;
  sPlcDev_t *dev = NULL;

  if((name == NULL) || (name[0] == '\0') || (bus == NULL) || (bus->used == 0U)){
    return NULL;
  }
  // 同名设备重复注册: 覆盖更新(便于板级重初始化)
  for(i = 0U; i < SPLC_DEV_MAX; i++){
    if((s_devPool[i].used != 0U) && (strcmp(s_devPool[i].name, name) == 0)){
      dev = &s_devPool[i];
      break;
    }
  }
  if(dev == NULL){
    for(i = 0U; i < SPLC_DEV_MAX; i++){
      if(s_devPool[i].used == 0U){
        dev = &s_devPool[i];
        break;
      }
    }
  }
  if(dev == NULL){
    return NULL;
  }
  prv_nameCopy(dev->nameBuf, name);
  dev->name = dev->nameBuf;
  dev->bus = bus;
  dev->addr = addr;
  dev->drv = drv;
  dev->priv = priv;
  dev->used = 1U;
  return dev;
}

sPlcDev_t *sPlcDevFind(const char *name){
  uint8_t i;
  if(name == NULL){
    return NULL;
  }
  for(i = 0U; i < SPLC_DEV_MAX; i++){
    if((s_devPool[i].used != 0U) && (strcmp(s_devPool[i].name, name) == 0)){
      return &s_devPool[i];
    }
  }
  return NULL;
}

sPlcDev_t *sPlcDevFindByBus(sPlcBus_t *bus, uint16_t addr){
  uint8_t i;
  if(bus == NULL){
    return NULL;
  }
  for(i = 0U; i < SPLC_DEV_MAX; i++){
    if((s_devPool[i].used != 0U) && (s_devPool[i].bus == bus) && (s_devPool[i].addr == addr)){
      return &s_devPool[i];
    }
  }
  return NULL;
}

uint8_t sPlcDevCount(void){
  uint8_t i, n = 0U;
  for(i = 0U; i < SPLC_DEV_MAX; i++){
    if(s_devPool[i].used != 0U){
      n++;
    }
  }
  return n;
}

sPlcDev_t *sPlcDevAt(uint8_t index){
  if(index >= SPLC_DEV_MAX){
    return NULL;
  }
  return (s_devPool[index].used != 0U) ? &s_devPool[index] : NULL;
}

// 默认弱实现: 未接入支持地址探测的总线适配器时返回 UNSUPPORTED
__weak sPlcBusStatus_t sPlcBusProbe(sPlcBus_t *bus, uint16_t addr8){
  (void)addr8;
  if(bus == NULL){
    return SPLC_BUS_PARAM;
  }
  return SPLC_BUS_UNSUPPORTED;
}

sPlcBusStatus_t sPlcBusLock(sPlcBus_t *bus, uint32_t timeoutMs, uint8_t *pLocked){
#if !defined(CONFIG_BOOTLOADER_BUILD)
  sPlcBus_t *root;
#endif
  if(pLocked != NULL){
    *pLocked = 0U;
  }
  if(bus == NULL){
    return SPLC_BUS_PARAM;
  }
#if !defined(CONFIG_BOOTLOADER_BUILD)
  root = sPlcBusRoot(bus);
  if((root->lock != NULL) && (prv_canBlock() != 0U)){
    TickType_t ticks = (timeoutMs == 0U) ? 0U : pdMS_TO_TICKS(timeoutMs);
    if(xSemaphoreTakeRecursive((SemaphoreHandle_t)root->lock, ticks) == pdTRUE){
      if(pLocked != NULL){
        *pLocked = 1U;
      }
    }
    else{
      return SPLC_BUS_BUSY;
    }
  }
#else
  (void)timeoutMs;
#endif
  return SPLC_BUS_OK;
}

void sPlcBusUnlock(sPlcBus_t *bus, uint8_t locked){
#if !defined(CONFIG_BOOTLOADER_BUILD)
  sPlcBus_t *root;
  if((bus == NULL) || (locked == 0U)){
    return;
  }
  root = sPlcBusRoot(bus);
  if(root->lock != NULL){
    (void)xSemaphoreGiveRecursive((SemaphoreHandle_t)root->lock);
  }
#else
  (void)bus;
  (void)locked;
#endif
}
