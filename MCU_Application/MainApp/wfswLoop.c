// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "dcHmiApp.h"
#include "usbh_hid.h"
#include "FreeRTOS.h"//vTaskDelay
#include "task.h"//pdMS_TO_TICKS

// ----------------------------------------------------------------------------
// 试验性功能: USB无线脚踏适配器自定义HID类
// 说明: 该适配器(VID/PID=CONFIG_FSWITCH_USB_VID/CONFIG_FSWITCH_USB_PID)是
//       boot keyboard, 但不响应HID SET_PROTOCOL请求。ST官方HID类在SET_PROTOCOL
//       失败时会中止枚举, 因此这里在USER CODE区运行时替换HID类回调,
//       不修改ST库源文件。
//       适配器按下时上报HID键盘用法C(0x06), 兼容旧适配器的数字1(0x1E)。
// ----------------------------------------------------------------------------
#if defined(CONFIG_WFSWITCH_EXPERIMENTAL) && (CONFIG_WFSWITCH_EXPERIMENTAL == 1)
// 无线脚踏出光安全红线(AI_RULES 0.7): 必须连续监测 `C` 用法报文, 超过 500ms 无报文即停光。
// idle 周期必须远小于该判据(40ms << 500ms), 否则长按会被判成失联。
#ifndef CONFIG_WFSWITCH_IDLE_DURATION
#define CONFIG_WFSWITCH_IDLE_DURATION 10
#endif
#ifndef CONFIG_WFSWITCH_LINK_TIMEOUT_MS
#define CONFIG_WFSWITCH_LINK_TIMEOUT_MS 500
#endif
enum{
  USBH_WFSW_REPORT_SIZE = 8,
  USBH_WFSW_POLL_MIN_MS = 1
};

typedef enum{
  USBH_WFSW_STATE_INIT = 0,
  USBH_WFSW_STATE_GET_DATA,
  USBH_WFSW_STATE_POLL,
}USBH_WFSW_StateTypeDef;

typedef struct{
  uint8_t inPipe;
  uint8_t inEp;
  uint8_t state;
  volatile uint8_t active;
  volatile uint8_t pressed;
  uint8_t pipeAllocated;
  uint16_t length;
  uint16_t poll;
  uint32_t timer;
  uint32_t lastRx;
  uint8_t report[USBH_WFSW_REPORT_SIZE];
}USBH_WFSW_HandleTypeDef;

static USBH_StatusTypeDef USBH_WFSW_Init(USBH_HandleTypeDef *phost);
static USBH_StatusTypeDef USBH_WFSW_DeInit(USBH_HandleTypeDef *phost);
static USBH_StatusTypeDef USBH_WFSW_Requests(USBH_HandleTypeDef *phost);
static USBH_StatusTypeDef USBH_WFSW_BgndProcess(USBH_HandleTypeDef *phost);
static USBH_StatusTypeDef USBH_WFSW_SOFProcess(USBH_HandleTypeDef *phost);

// 在MX_USB_HOST_Init()的USER CODE区调用: 运行时替换HID类回调, 不修改ST库源文件
void USBH_WfswInstall(void){
  HID_Class.Name = "WFSW";
  HID_Class.Init = USBH_WFSW_Init;
  HID_Class.DeInit = USBH_WFSW_DeInit;
  HID_Class.Requests = USBH_WFSW_Requests;
  HID_Class.BgndProcess = USBH_WFSW_BgndProcess;
  HID_Class.SOFProcess = USBH_WFSW_SOFProcess;
  HID_Class.pData = NULL;
}

static USBH_WFSW_HandleTypeDef s_wfswHandle;

// ---- 踩键测试统计(CLI wfsw 输出) ----
// 目的: 判定链路连续性与按压沿报文内容; 全部为只读统计, 不改变按压语义
static volatile uint32_t s_wfswRxCnt;      // 收到非空报文次数
static volatile uint32_t s_wfswPressCnt;   // 按下沿次数
static volatile uint32_t s_wfswReleaseCnt; // 松开沿次数
static volatile uint32_t s_wfswTimeoutCut; // 因链路超时被强制清 press 的次数
static volatile uint32_t s_wfswHoldMs;     // 最近一次按住时长(ms)
static volatile uint32_t s_wfswMaxHoldMs;  // 最长按住时长(ms)
static volatile uint32_t s_wfswPressTick;  // 最近一次按下时刻(HAL_GetTick)
static volatile uint32_t s_wfswEdgeTick;   // 最近一次沿/超时时刻(HAL_GetTick)
static volatile uint32_t s_wfswGapMs;      // 最近一次报文间隔(ms)
static volatile uint32_t s_wfswMaxGapMs;   // 历史最大报文间隔(ms): 用于核对 0.5s 连续监测判据
static volatile uint32_t s_wfswLinkLostCnt;// 链路超时次数(超过 CONFIG_WFSWITCH_LINK_TIMEOUT_MS 无报文)
static volatile uint8_t s_wfswLinkLostReq;// 1=本拍刚判失联, 由 wfswLoop(界面任务上下文)取走并立即停光
static volatile uint8_t s_wfswLinkLostLatch;// 1=失联过程中的去重锁存(报文恢复后清零)
static volatile uint8_t s_wfswTrace = 1U;  // 沿打印开关(wfsw trace <0|1>)
static volatile uint8_t s_wfswEdgeRep[USBH_WFSW_REPORT_SIZE]; // 最近一次沿的原始报文
static volatile uint8_t s_wfswIdleState;   // SET_IDLE 0=未发, 1=发送中, 2=完成(每次重新枚举清零)
static volatile uint8_t s_wfswIdleRes;     // SET_IDLE 结果 1=OK, 2=FAIL
static volatile uint8_t s_wfswPaused;      // CLI wfsw pause: 1=暂停类取数, 让 wfsw sniff 独占端点
static volatile uint32_t s_wfswMonUntil;   // CLI wfsw mon: 逐包打印截止 tick, 0=关闭

// ---- 控制口保活(GET_REPORT) ----
// 实测(SET_IDLE res=1 但按住 511ms 被判失联, GET_REPORT 恒返回全 0): 本适配器无心跳通道,
// 控制口保活不可用, 不实现; 详见 USBH_WFSW_BgndProcess 上方取证注释与待办文档。

// HID 控制通道探针状态(定义放在 BgndProcess 之前以便提前引用)
static volatile uint8_t s_wfswProbeState;   // 0=空闲, 1=SET_IDLE, 2=SET_PROTOCOL, 3=GET_REPORT
static volatile uint8_t s_wfswProbeRepeat;  // 剩余取样轮数(每轮 4 个接口各取一次)
static volatile uint8_t s_wfswProbeItf;     // 当前取样接口
static uint32_t s_wfswProbeDoneTick;
static volatile uint8_t s_wfswProbeRes[3];  // 三步结果(1=OK, 2=FAIL)
static volatile uint8_t s_wfswProbeData[USBH_WFSW_REPORT_SIZE];
static volatile uint32_t s_wfswProbeTick;
static void USBH_WFSW_ProbeStep(USBH_HandleTypeDef *phost);

// 中断管道投递/完成计数(确认主机是否真的在轮询; 全 0 说明主机侧没在发 IN)
static volatile uint32_t s_wfswSubCnt;
static volatile uint32_t s_wfswSubOkCnt;
static volatile uint8_t s_wfswSubRet;
static volatile uint32_t s_wfswDoneCnt;
static volatile uint32_t s_wfswStallCnt;
static volatile uint8_t s_wfswUrbState;
static volatile uint32_t s_wfswChena;
static volatile uint8_t s_wfswStuck;       // 连续"提交后通道仍未挂起"的次数
static volatile uint32_t s_wfswRebuildCnt; // 管道重建次数
static uint32_t s_wfswRebuildTick;         // 上次重建时刻(限速, 避免刷屏)
static void USBH_WFSW_RebuildPipe(USBH_HandleTypeDef *phost);

// 最近一次HS口HID类初始化结果(CLI wfsw 诊断用):
// 0=未尝试, 1=非HS口, 2=VID/PID不在白名单, 3=未找到HID接口, 4=选择接口失败,
// 5=无中断IN端点, 6=分配管道失败, 7=打开管道失败, 8=初始化成功
static volatile uint8_t s_wfswInitCode = 0U;

static USBH_WFSW_HandleTypeDef *USBH_WFSW_GetHandle(USBH_HandleTypeDef *phost){
  if((phost == NULL) || (phost->pActiveClass != &HID_Class) ||
     (phost->pActiveClass->pData == NULL)){
    return NULL;
  }
  return (USBH_WFSW_HandleTypeDef *)phost->pActiveClass->pData;
}

static uint8_t USBH_WFSW_IsActive(USBH_HandleTypeDef *phost){
  USBH_WFSW_HandleTypeDef *handle = USBH_WFSW_GetHandle(phost);
  if(handle == NULL){
    return 0;
  }
  return handle->active;
}

static uint8_t USBH_WFSW_IsPressed(USBH_HandleTypeDef *phost){
  USBH_WFSW_HandleTypeDef *handle = USBH_WFSW_GetHandle(phost);
  if(handle == NULL){
    return 0;
  }
  return handle->pressed;
}

static USBH_StatusTypeDef USBH_WFSW_Init(USBH_HandleTypeDef *phost){
  USBH_WFSW_HandleTypeDef *handle = &s_wfswHandle;
  USBH_InterfaceDescTypeDef *interfaceDesc;
  uint8_t interface;
  uint8_t endpoint;
  uint8_t maxEndpoint;
  uint8_t found = 0;
  uint16_t mps;

  if((phost == NULL) || (phost->pActiveClass == NULL)){
    return USBH_FAIL;
  }
  s_wfswInitCode = 0U;
  if(phost->id != HOST_HS){//无线脚踏只允许接HS口
    s_wfswInitCode = 1U;
    return USBH_FAIL;
  }
  if(isLegalUsbDev(phost) == 0){
    s_wfswInitCode = 2U;
    return USBH_FAIL;
  }

  interface = USBH_FindInterface(phost, 0x03U, 0xFFU, 0xFFU);
  if((interface == 0xFFU) || (interface >= USBH_MAX_NUM_INTERFACES)){
    s_wfswInitCode = 3U;
    return USBH_FAIL;
  }
  if(USBH_SelectInterface(phost, interface) != USBH_OK){
    s_wfswInitCode = 4U;
    return USBH_FAIL;
  }

  USBH_memset(handle, 0, sizeof(USBH_WFSW_HandleTypeDef));
  handle->inPipe = 0xFFU;
  phost->pActiveClass->pData = handle;

  interfaceDesc = &phost->device.CfgDesc.Itf_Desc[interface];
  maxEndpoint = interfaceDesc->bNumEndpoints;
  if(maxEndpoint > USBH_MAX_NUM_ENDPOINTS){
    maxEndpoint = USBH_MAX_NUM_ENDPOINTS;
  }

  for(endpoint = 0U; endpoint < maxEndpoint; endpoint++){
    if((interfaceDesc->Ep_Desc[endpoint].bEndpointAddress & 0x80U) == 0U){
      continue;
    }

    handle->inEp = interfaceDesc->Ep_Desc[endpoint].bEndpointAddress;
    handle->length = interfaceDesc->Ep_Desc[endpoint].wMaxPacketSize;
    if(handle->length > USBH_WFSW_REPORT_SIZE){
      handle->length = USBH_WFSW_REPORT_SIZE;
    }
    handle->poll = interfaceDesc->Ep_Desc[endpoint].bInterval;
    if(handle->poll < USBH_WFSW_POLL_MIN_MS){
      handle->poll = USBH_WFSW_POLL_MIN_MS;
    }

    mps = interfaceDesc->Ep_Desc[endpoint].wMaxPacketSize;
    handle->inPipe = USBH_AllocPipe(phost, handle->inEp);
    if(handle->inPipe == 0xFFU){
      s_wfswInitCode = 6U;
      phost->pActiveClass->pData = NULL;
      return USBH_FAIL;
    }
    if(USBH_OpenPipe(phost, handle->inPipe, handle->inEp, phost->device.address,
                     phost->device.speed, USB_EP_TYPE_INTR, mps) != USBH_OK){
      (void)USBH_FreePipe(phost, handle->inPipe);
      handle->inPipe = 0xFFU;
      s_wfswInitCode = 7U;
      phost->pActiveClass->pData = NULL;
      return USBH_FAIL;
    }
    (void)USBH_LL_SetToggle(phost, handle->inPipe, 0U);
    handle->pipeAllocated = 1U;
    found = 1U;
    break;
  }

  if(found == 0U){
    s_wfswInitCode = 5U;
    phost->pActiveClass->pData = NULL;
    return USBH_FAIL;
  }

  handle->state = USBH_WFSW_STATE_INIT;
  handle->active = 1U;
  handle->pressed = 0U;
  handle->timer = phost->Timer;
  handle->lastRx = phost->Timer;
  s_wfswIdleState = 0U;//重新枚举: idle 设置随适配器掉电丢失, 必须重发
  s_wfswIdleRes = 0U;
  s_wfswInitCode = 8U;
  return USBH_OK;
}

static USBH_StatusTypeDef USBH_WFSW_DeInit(USBH_HandleTypeDef *phost){
  USBH_WFSW_HandleTypeDef *handle;

  if(phost == NULL){
    return USBH_OK;
  }
  handle = USBH_WFSW_GetHandle(phost);
  if(handle != NULL){
    handle->active = 0U;
    handle->pressed = 0U;
    if(handle->pipeAllocated != 0U){
      (void)USBH_FreePipe(phost, handle->inPipe);
      handle->pipeAllocated = 0U;
      handle->inPipe = 0xFFU;
    }
  }
  if(phost->pActiveClass != NULL){
    phost->pActiveClass->pData = NULL;
  }
  return USBH_OK;
}

// 设置 HID 的 idle 周期: 适配器按住时只在状态变化时上报, 若不设 idle, 长按期间无报文,
// 只能靠掉线超时判松开(实测按住 1s 就被判成松开)。设 idle=CONFIG_WFSWITCH_IDLE_DURATION(×4ms)
// 后适配器会定时重发当前报文, 既可判"还按着", 也能在射频失联时靠超时安全松开。
// 状态定义在文件上方, 每次重新枚举必须清零重发, 否则适配器掉电重插后 idle 设置丢失且不会补发(实测)。
static USBH_StatusTypeDef USBH_WFSW_Requests(USBH_HandleTypeDef *phost){
  USBH_WFSW_HandleTypeDef *handle = USBH_WFSW_GetHandle(phost);
  USBH_StatusTypeDef st = USBH_BUSY;

  if(handle == NULL){
    return USBH_FAIL;
  }
  handle->active = 1U;
  handle->pressed = 0U;
  handle->state = USBH_WFSW_STATE_INIT;
  handle->timer = phost->Timer;
  handle->lastRx = phost->Timer;

  if(s_wfswIdleState == 0U){
    s_wfswIdleState = 1U;
    return USBH_BUSY;
  }
  if(s_wfswIdleState == 1U){
    phost->Control.setup.b.bmRequestType = 0x21U;// host->device, class, interface
    phost->Control.setup.b.bRequest = 0x0AU;    // SET_IDLE
    phost->Control.setup.b.wValue.w = (uint16_t)(CONFIG_WFSWITCH_IDLE_DURATION << 8);// 高字节=周期(×4ms)
    phost->Control.setup.b.wIndex.w = 0x0000U;
    phost->Control.setup.b.wLength.w = 0U;
    st = USBH_CtlReq(phost, NULL, 0U);
    if(st == USBH_BUSY){
      return USBH_BUSY;
    }
    s_wfswIdleRes = (st == USBH_OK) ? 1U : 2U;
    s_wfswIdleState = 2U;
    printf("@WFSW set_idle dur=%u res=%u\r\n", (unsigned int)CONFIG_WFSWITCH_IDLE_DURATION,
           (unsigned int)s_wfswIdleRes);
  }

  if(phost->pUser != NULL){
    phost->pUser(phost, HOST_USER_CLASS_ACTIVE);
  }
  return USBH_OK;
}

static void USBH_WFSW_ParseReport(USBH_HandleTypeDef *phost, USBH_WFSW_HandleTypeDef *handle,
                                  uint16_t length){
  uint16_t index;
  uint8_t pressed = 0U;
  uint8_t wasPressed;
  uint32_t now;

  for(index = 2U; (index < length) && (index < USBH_WFSW_REPORT_SIZE); index++){
    if((handle->report[index] == CONFIG_WFSWITCH_KEY_USAGE_C) ||
       (handle->report[index] == CONFIG_WFSWITCH_KEY_USAGE_1)){
      pressed = 1U;
      break;
    }
  }
  s_wfswRxCnt++;
  if(s_wfswMonUntil != 0U){//逐包取证: 生产取数路径上每个报文的到达时刻与原始字节,
    uint32_t monNow = HAL_GetTick();//用于判定"按住期间适配器是否自行重发"(只发沿则每次按压仅 2 包)
    if((int32_t)(s_wfswMonUntil - monNow) > 0){
      char hex[(USBH_WFSW_REPORT_SIZE * 3U) + 1U];
      char *ph = hex;
      uint8_t k;
      for(k = 0U; k < USBH_WFSW_REPORT_SIZE; k++){
        (void)snprintf(ph, 4U, "%02X ", (unsigned int)handle->report[k]);
        ph += 3;
      }
      printf("@MON t=%lu %s\r\n", (unsigned long)monNow, hex);
    }
    else{
      s_wfswMonUntil = 0U;
    }
  }
  wasPressed = handle->pressed;
  handle->pressed = pressed;
  handle->lastRx = phost->Timer;

  if(pressed != wasPressed){//按压沿: 记录时长与原始报文, 便于事后核对适配器上报内容
    now = HAL_GetTick();
    (void)memcpy((void *)s_wfswEdgeRep, handle->report, USBH_WFSW_REPORT_SIZE);
    s_wfswEdgeTick = now;
    if(pressed != 0U){
      s_wfswPressCnt++;
      s_wfswPressTick = now;
    }
    else{
      s_wfswReleaseCnt++;
      s_wfswHoldMs = now - s_wfswPressTick;
      if(s_wfswHoldMs > s_wfswMaxHoldMs){
        s_wfswMaxHoldMs = s_wfswHoldMs;
      }
    }
    if(s_wfswTrace != 0U){
      printf("@WFSW %s t=%lu hold=%lu rep=%02X%02X%02X%02X%02X\r\n",
             (pressed != 0U) ? "press" : "release",
             (unsigned long)now, (unsigned long)s_wfswHoldMs,
             (unsigned int)handle->report[0], (unsigned int)handle->report[1],
             (unsigned int)handle->report[2], (unsigned int)handle->report[3],
             (unsigned int)handle->report[4]);
    }
  }
}

// 控制口 GET_REPORT 保活: 实测本适配器不可用, 故不启用(AI_RULES 0.7 第 5 条的兜底路径)。
// 取证(2026-12-13): SET_IDLE 返回 res=1(ACK)但按住期间不重发; 控制口 GET_REPORT
// 1009 次取样(4 接口 x 2 report id, 含两次 15s 长按期间)全部返回 00 00 00 00 00 00 00 00,
// 即该报表不反映射频侧按键。若拿它当心跳, 会在 100ms 后把长按误判成松开(实测 hold=110ms)。
// 因此本适配器只有"按下/松开"两条边沿报文, 无任何可用心跳通道; 长按策略见待办文档。
static USBH_StatusTypeDef USBH_WFSW_BgndProcess(USBH_HandleTypeDef *phost){
  USBH_WFSW_HandleTypeDef *handle = USBH_WFSW_GetHandle(phost);
  uint16_t xferSize;

  // HID 控制口探针(CLI wfsw probe 触发, 不改变正常轮询)
  if(s_wfswProbeState != 0U){
    USBH_WFSW_ProbeStep(phost);
  }
  else if((s_wfswProbeRepeat != 0U) && ((HAL_GetTick() - s_wfswProbeDoneTick) >= 300U)){
    s_wfswProbeRepeat--;
    s_wfswProbeState = 1U;
  }
  if((handle == NULL) || (handle->active == 0U)){
    return USBH_OK;
  }
  if(s_wfswPaused != 0U){//诊断: 类取数暂停, 端点交由 wfsw sniff 独占(排除本类抢包)
    return USBH_OK;
  }

  if(handle->state == USBH_WFSW_STATE_INIT){
    handle->state = USBH_WFSW_STATE_GET_DATA;
  }

  if(handle->state == USBH_WFSW_STATE_GET_DATA){
    uint8_t openRet;
    handle->timer = phost->Timer;
    openRet = (uint8_t)USBH_InterruptReceiveData(phost, handle->report, (uint8_t)handle->length, handle->inPipe);
    s_wfswSubCnt++;
    s_wfswSubRet = openRet;
    if(openRet == (uint8_t)USBH_OK){
      s_wfswSubOkCnt++;
    }
    s_wfswChena = *(volatile uint32_t *)(USB_OTG_HS_PERIPH_BASE + 0x500U +
                                         ((uint32_t)handle->inPipe * 0x20U)) & 1U;
    if(s_wfswChena == 0U){//提交后通道没挂上: HAL 认为通道忙(BUSY), 连续多次则重建管道
      if(s_wfswStuck < 0xFFU){
        s_wfswStuck++;
      }
      if(s_wfswStuck >= 20U){
        s_wfswStuck = 0U;
        USBH_WFSW_RebuildPipe(phost);
        return USBH_OK;
      }
    }
    else{
      s_wfswStuck = 0U;
    }
    handle->state = USBH_WFSW_STATE_POLL;
  }
  else if(handle->state == USBH_WFSW_STATE_POLL){
    s_wfswUrbState = (uint8_t)USBH_LL_GetURBState(phost, handle->inPipe);
    if(USBH_LL_GetURBState(phost, handle->inPipe) == USBH_URB_DONE){
      xferSize = (uint16_t)USBH_LL_GetLastXferSize(phost, handle->inPipe);
      s_wfswDoneCnt++;
      if(xferSize > 0U){
        USBH_WFSW_ParseReport(phost, handle, xferSize);
      }
    }
    else if(USBH_LL_GetURBState(phost, handle->inPipe) == USBH_URB_STALL){
      s_wfswStallCnt++;
      (void)USBH_LL_SetToggle(phost, handle->inPipe, 0U);
      handle->state = USBH_WFSW_STATE_GET_DATA;
    }
  }

  // 连续监测(AI_RULES 0.7): 超过 CONFIG_WFSWITCH_LINK_TIMEOUT_MS 未收到报文即判链路失效。
  // 失效当拍: 清 press 并置停光请求, 由 wfswLoop(界面任务上下文)立即 EDLAR, 不等页面扫描。
  {
    uint32_t gap = (uint32_t)(phost->Timer - handle->lastRx);
    if(gap > s_wfswMaxGapMs){
      s_wfswMaxGapMs = gap;
    }
    if(gap >= CONFIG_WFSWITCH_LINK_TIMEOUT_MS){
      uint32_t now = HAL_GetTick();
      if(s_wfswLinkLostLatch == 0U){// 每个失联过程只计一次, 避免连续采样重复计数
        s_wfswLinkLostLatch = 1U;
        s_wfswLinkLostCnt++;
        s_wfswLinkLostReq = 1U;// 交给 wfswLoop 立即停光
        printf("@WFSW link-lost gap=%lu pressed=%u\r\n", (unsigned long)gap, (unsigned int)handle->pressed);
      }
      if(handle->pressed != 0U){
        handle->pressed = 0U;
        s_wfswTimeoutCut++;
        s_wfswEdgeTick = now;
        s_wfswHoldMs = now - s_wfswPressTick;
        if(s_wfswHoldMs > s_wfswMaxHoldMs){
          s_wfswMaxHoldMs = s_wfswHoldMs;
        }
        if(s_wfswTrace != 0U){
          printf("@WFSW link-lost-cut t=%lu hold=%lu\r\n", (unsigned long)now, (unsigned long)s_wfswHoldMs);
        }
      }
    }
    else{
      s_wfswLinkLostLatch = 0U;// 报文恢复: 允许下一次失联重新计数
    }
    s_wfswGapMs = gap;
  }
  return USBH_OK;
}

// 重建中断管道: HAL 的通道状态机在"提交返回 BUSY 但通道未挂起"时会永久卡死,
// 只有重新 Close/Init 通道(HAL_HCD_HC_Init 会把通道状态复位)才能恢复
static void USBH_WFSW_RebuildPipe(USBH_HandleTypeDef *phost){
  USBH_WFSW_HandleTypeDef *handle = USBH_WFSW_GetHandle(phost);

  if(handle == NULL){
    return;
  }
  // 限速: 5s 最多重建一次; 前 3 次打印, 之后静默(避免串口刷屏)
  if(s_wfswRebuildCnt != 0U && ((HAL_GetTick() - s_wfswRebuildTick) < 5000U)){
    return;
  }
  s_wfswRebuildTick = HAL_GetTick();
  s_wfswRebuildCnt++;
  if(handle->pipeAllocated != 0U){
    (void)USBH_FreePipe(phost, handle->inPipe);
    handle->pipeAllocated = 0U;
    handle->inPipe = 0xFFU;
  }
  handle->inPipe = USBH_AllocPipe(phost, handle->inEp);
  if(handle->inPipe == 0xFFU){
    printf("@WFSW rebuild fail(alloc)\r\n");
    return;
  }
  if(USBH_OpenPipe(phost, handle->inPipe, handle->inEp, phost->device.address,
                   phost->device.speed, USB_EP_TYPE_INTR,
                   handle->length) != USBH_OK){
    printf("@WFSW rebuild fail(open)\r\n");
    (void)USBH_FreePipe(phost, handle->inPipe);
    handle->inPipe = 0xFFU;
    return;
  }
  (void)USBH_LL_SetToggle(phost, handle->inPipe, 0U);
  handle->pipeAllocated = 1U;
  handle->state = USBH_WFSW_STATE_GET_DATA;
  if(s_wfswRebuildCnt <= 3U){
    printf("@WFSW pipe rebuilt n=%lu pipe=%u ep=0x%02X len=%u\r\n",
           (unsigned long)s_wfswRebuildCnt, (unsigned int)handle->inPipe,
           (unsigned int)handle->inEp, (unsigned int)handle->length);
  }
}

static USBH_StatusTypeDef USBH_WFSW_SOFProcess(USBH_HandleTypeDef *phost){
  USBH_WFSW_HandleTypeDef *handle = USBH_WFSW_GetHandle(phost);

  if((handle == NULL) || (handle->active == 0U) || (s_wfswPaused != 0U)){
    return USBH_OK;
  }
  if((handle->state == USBH_WFSW_STATE_POLL) &&
     ((phost->Timer - handle->timer) >= handle->poll)){
    handle->state = USBH_WFSW_STATE_GET_DATA;
    USBH_OS_PutMessage(phost, USBH_URB_EVENT, 0U, 0U);
  }
  return USBH_OK;
}

// 诊断快照追加一行(超出CLI输出缓冲即停止追加, 不截断内容)
static size_t USBH_WFSW_DiagAppend(char *pcWriteBuffer, size_t xWriteBufferLen, size_t used,
                                   const char *pcLine){
  size_t lineLen = strlen(pcLine);

  if((used + lineLen) >= xWriteBufferLen){
    return used;
  }
  (void)memcpy(pcWriteBuffer + used, pcLine, lineLen + 1U);
  return used + lineLen;
}

// CLI wfsw vbus <0|1>: 直接驱动HS口VBUS使能脚(PB2=USB_HS_PSON), 用于确认板级有效电平
// (主机库启动时调 USBH_LL_DriverVBUS(TRUE) 已写过一次, 本命令用于现场反证电平方向)
void wfswVbusSet(uint8_t level){
  HAL_GPIO_WritePin(GPIOB, GPIO_PIN_2, (level != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

// CLI wfsw trace <0|1>: 开关按压沿的串口打印(默认开, 踩键测试用)
void wfswTraceSet(uint8_t on){
  s_wfswTrace = (on != 0U) ? 1U : 0U;
}

// 诊断用: 暂停/恢复类取数。暂停后 0x81 的 IN 管道不再由本类提交,
// 由 wfswSniff 独占端点取包, 用于判定"适配器按住期间是否自行重发报文"
// (不暂停时两者抢同一条管道, sniff 的包数会被类取数吃掉, 不能作为证据)。
void wfswPauseSet(uint8_t on){
  s_wfswPaused = (on != 0U) ? 1U : 0U;
}

// 诊断用: 在生产取数路径上逐包打印(截止 tick), 用于核对适配器在按住期间是否重发报文。
void wfswMonSet(uint16_t seconds){
  s_wfswMonUntil = (seconds == 0U) ? 0U : (HAL_GetTick() + ((uint32_t)seconds * 1000U));
}

// ---- HID 控制通道探针 ----
// 用途: 中断端点全程无报文时, 区分"主机没在轮询"与"适配器不主动上报":
//       依次发 SET_IDLE(0) / SET_PROTOCOL(boot) / GET_REPORT, 并打印结果与数据。
//       在 USB 主机任务(BgndProcess)里跑状态机, CLI 只置请求位。
void wfswProbeRequest(uint8_t repeat){
  if(s_wfswProbeState != 0U){
    printf("@PROBE busy\r\n");
    return;
  }
  s_wfswProbeRepeat = repeat;
  s_wfswProbeItf = 0U;
  s_wfswProbeState = 1U;
  printf("@PROBE start n=%u (each sample: itf0..itf3, report id 0)\r\n", (unsigned int)repeat);
}

static void USBH_WFSW_ProbeStep(USBH_HandleTypeDef *phost){
  USBH_StatusTypeDef st = USBH_BUSY;
  uint8_t i;

  switch(s_wfswProbeState){
  case 1U:
    phost->Control.setup.b.bmRequestType = 0x21U;// host->device, class, interface
    phost->Control.setup.b.bRequest = 0x0AU;    // SET_IDLE
    phost->Control.setup.b.wValue.w = 0x0000U;  // duration=0(不自动重发)
    phost->Control.setup.b.wIndex.w = 0x0000U;
    phost->Control.setup.b.wLength.w = 0U;
    st = USBH_CtlReq(phost, NULL, 0U);
    if(st != USBH_BUSY){
      s_wfswProbeRes[0] = (st == USBH_OK) ? 1U : 2U;
      s_wfswProbeState = 2U;
    }
    break;
  case 2U:
    phost->Control.setup.b.bmRequestType = 0x21U;
    phost->Control.setup.b.bRequest = 0x0BU;    // SET_PROTOCOL
    phost->Control.setup.b.wValue.w = 0x0000U;  // 0=boot
    phost->Control.setup.b.wIndex.w = 0x0000U;
    phost->Control.setup.b.wLength.w = 0U;
    st = USBH_CtlReq(phost, NULL, 0U);
    if(st != USBH_BUSY){
      s_wfswProbeRes[1] = (st == USBH_OK) ? 1U : 2U;
      s_wfswProbeState = 3U;
    }
    break;
  case 3U: {
    uint8_t itf = (uint8_t)(s_wfswProbeItf & 3U);
    uint8_t rid = (uint8_t)((s_wfswProbeItf >> 2) & 1U);
    phost->Control.setup.b.bmRequestType = 0xA1U;// device->host, class, interface
    phost->Control.setup.b.bRequest = 0x01U;    // GET_REPORT
    phost->Control.setup.b.wValue.w = (rid != 0U) ? 0x0100U : 0x0000U;
    phost->Control.setup.b.wIndex.w = (uint16_t)itf;
    phost->Control.setup.b.wLength.w = USBH_WFSW_REPORT_SIZE;
    st = USBH_CtlReq(phost, (uint8_t *)s_wfswProbeData, USBH_WFSW_REPORT_SIZE);
    if(st != USBH_BUSY){
      s_wfswProbeRes[2] = (st == USBH_OK) ? 1U : 2U;
      s_wfswProbeTick = HAL_GetTick();
      printf("@PROBE itf=%u rid=%u res=%u/%u/%u d=", (unsigned int)itf, (unsigned int)rid,
             (unsigned int)s_wfswProbeRes[0], (unsigned int)s_wfswProbeRes[1],
             (unsigned int)s_wfswProbeRes[2]);
      for(i = 0U; i < USBH_WFSW_REPORT_SIZE; i++){
        printf("%02X", (unsigned int)s_wfswProbeData[i]);
      }
      printf("\r\n");
      s_wfswProbeItf++;
      if(s_wfswProbeItf >= 8U){//一轮取样完(4 个接口 × 2 个 report id)
        s_wfswProbeItf = 0U;
        s_wfswProbeState = 0U;
        s_wfswProbeDoneTick = HAL_GetTick();
      }
    }
    break;
  }
  default:
    s_wfswProbeState = 0U;
    break;
  }
}

// CLI wfsw sniff [sec]: 对设备所有 IN 端点并行开管道收包(默认 10s)
// 用途: 适配器是 4 个 HID 接口的复合设备, 脚踏不一定在接口0(EP 0x81)上报;
//       本命令逐端点打印实际收到的报文, 定位真正的上报端点(只读, 用完即释放管道)
enum{ USBH_WFSW_SNIFF_MAX = 6 };
static uint8_t s_sniffBuf[USBH_WFSW_SNIFF_MAX][USBH_WFSW_REPORT_SIZE];

void wfswSniff(uint16_t seconds){
  USBH_HandleTypeDef *phost = &APP_CONFIG_WFSW_PORT;
  uint8_t pipes[USBH_WFSW_SNIFF_MAX];
  uint8_t eps[USBH_WFSW_SNIFF_MAX];
  uint16_t lens[USBH_WFSW_SNIFF_MAX];
  uint8_t submitted[USBH_WFSW_SNIFF_MAX];
  uint16_t cnt[USBH_WFSW_SNIFF_MAX];
  uint8_t n = 0U;
  uint8_t i;
  uint8_t itf;
  uint8_t epi;
  uint8_t numItf;
  uint16_t xfer;
  uint32_t t0;

  if(seconds == 0U){
    seconds = 10U;
  }
  if(phost->device.is_connected == 0U){
    printf("@SNIFF no device\r\n");
    return;
  }
  numItf = phost->device.CfgDesc.bNumInterfaces;
  if(numItf > USBH_MAX_NUM_INTERFACES){
    numItf = USBH_MAX_NUM_INTERFACES;
  }

  for(itf = 0U; (itf < numItf) && (n < USBH_WFSW_SNIFF_MAX); itf++){
    USBH_InterfaceDescTypeDef *pif = &phost->device.CfgDesc.Itf_Desc[itf];
    uint8_t neps = pif->bNumEndpoints;
    if(neps > USBH_MAX_NUM_ENDPOINTS){
      neps = USBH_MAX_NUM_ENDPOINTS;
    }
    for(epi = 0U; (epi < neps) && (n < USBH_WFSW_SNIFF_MAX); epi++){
      uint8_t ep = pif->Ep_Desc[epi].bEndpointAddress;
      uint16_t mps = pif->Ep_Desc[epi].wMaxPacketSize;
      uint8_t pipe;

      if((ep & 0x80U) == 0U){
        continue;
      }
      pipe = USBH_AllocPipe(phost, ep);
      if(pipe == 0xFFU){
        continue;
      }
      if(USBH_OpenPipe(phost, pipe, ep, phost->device.address, phost->device.speed,
                       USB_EP_TYPE_INTR, mps) != USBH_OK){
        (void)USBH_FreePipe(phost, pipe);
        continue;
      }
      (void)USBH_LL_SetToggle(phost, pipe, 0U);
      pipes[n] = pipe;
      eps[n] = ep;
      lens[n] = (mps > USBH_WFSW_REPORT_SIZE) ? (uint16_t)USBH_WFSW_REPORT_SIZE : mps;
      submitted[n] = 0U;
      cnt[n] = 0U;
      n++;
    }
  }

  printf("@SNIFF begin ep=%u sec=%u\r\n", (unsigned int)n, (unsigned int)seconds);
  t0 = HAL_GetTick();
  while((HAL_GetTick() - t0) < ((uint32_t)seconds * 1000U)){
    for(i = 0U; i < n; i++){
      if(submitted[i] == 0U){
        (void)USBH_InterruptReceiveData(phost, s_sniffBuf[i], (uint8_t)lens[i], pipes[i]);
        submitted[i] = 1U;
      }
      else if(USBH_LL_GetURBState(phost, pipes[i]) == USBH_URB_DONE){
        xfer = (uint16_t)USBH_LL_GetLastXferSize(phost, pipes[i]);
        cnt[i]++;
        printf("@SNIFF t=%lu ep=0x%02X len=%u d=%02X%02X%02X%02X%02X%02X%02X%02X\r\n",
               (unsigned long)(HAL_GetTick() - t0), (unsigned int)eps[i], (unsigned int)xfer,
               (unsigned int)s_sniffBuf[i][0], (unsigned int)s_sniffBuf[i][1],
               (unsigned int)s_sniffBuf[i][2], (unsigned int)s_sniffBuf[i][3],
               (unsigned int)s_sniffBuf[i][4], (unsigned int)s_sniffBuf[i][5],
               (unsigned int)s_sniffBuf[i][6], (unsigned int)s_sniffBuf[i][7]);
        submitted[i] = 0U;
      }
      else if(USBH_LL_GetURBState(phost, pipes[i]) == USBH_URB_STALL){
        (void)USBH_LL_SetToggle(phost, pipes[i], 0U);
        submitted[i] = 0U;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(2));//cliTask 上下文让出 CPU, 控制嗅探轮询节奏(AI_RULES 22.4)
  }
  for(i = 0U; i < n; i++){
    printf("@SNIFF end ep=0x%02X pkts=%u\r\n", (unsigned int)eps[i], (unsigned int)cnt[i]);
    (void)USBH_FreePipe(phost, pipes[i]);
  }
}

// CLI wfsw: 打印HS口主机状态、设备/接口/端点描述符、初始化结果码与按键状态,
// 用于适配器枚举失败时定位失败环节(只读, 不改任何业务状态)
void wfswDiagPrint(char *pcWriteBuffer, size_t xWriteBufferLen){
  USBH_HandleTypeDef *phost;
  USBH_WFSW_HandleTypeDef *handle;
  USBH_InterfaceDescTypeDef *pif;
  char line[160];
  size_t used = 0U;
  uint8_t numItf;
  uint8_t neps;
  uint8_t i;
  uint8_t j;

  if((pcWriteBuffer == NULL) || (xWriteBufferLen == 0U)){
    return;
  }
  pcWriteBuffer[0] = 0;
  phost = &APP_CONFIG_WFSW_PORT;
  handle = USBH_WFSW_GetHandle(phost);
  numItf = phost->device.CfgDesc.bNumInterfaces;
  if(numItf > USBH_MAX_NUM_INTERFACES){
    numItf = USBH_MAX_NUM_INTERFACES;
  }

  snprintf(line, sizeof(line), "@DIAG wfsw.begin\r\n");
  used = USBH_WFSW_DiagAppend(pcWriteBuffer, xWriteBufferLen, used, line);
  snprintf(line, sizeof(line),
           "@DIAG wfsw.host id=%u state=%u conn=%u disc=%u speed=%u addr=%u itf=%u\r\n",
           (unsigned int)phost->id, (unsigned int)phost->gState,
           (unsigned int)phost->device.is_connected, (unsigned int)phost->device.is_disconnected,
           (unsigned int)phost->device.speed, (unsigned int)phost->device.address,
           (unsigned int)numItf);
  used = USBH_WFSW_DiagAppend(pcWriteBuffer, xWriteBufferLen, used, line);
  snprintf(line, sizeof(line), "@DIAG wfsw.dev vid=0x%04X pid=0x%04X bcd=0x%04X cls=%u cfg=%u\r\n",
           (unsigned int)phost->device.DevDesc.idVendor,
           (unsigned int)phost->device.DevDesc.idProduct,
           (unsigned int)phost->device.DevDesc.bcdDevice,
           (unsigned int)phost->device.DevDesc.bDeviceClass,
           (unsigned int)phost->device.DevDesc.bNumConfigurations);
  used = USBH_WFSW_DiagAppend(pcWriteBuffer, xWriteBufferLen, used, line);
  snprintf(line, sizeof(line), "@DIAG wfsw.init code=%u\r\n", (unsigned int)s_wfswInitCode);
  used = USBH_WFSW_DiagAppend(pcWriteBuffer, xWriteBufferLen, used, line);
  if(handle != NULL){
    snprintf(line, sizeof(line), "@DIAG wfsw.link active=%u pipe=%u ep=0x%02X poll=%u age=%lu\r\n",
             (unsigned int)handle->active, (unsigned int)handle->inPipe,
             (unsigned int)handle->inEp, (unsigned int)handle->poll,
             (unsigned long)(phost->Timer - handle->lastRx));
    used = USBH_WFSW_DiagAppend(pcWriteBuffer, xWriteBufferLen, used, line);
    snprintf(line, sizeof(line),
             "@DIAG wfsw.report %02X %02X %02X %02X %02X %02X %02X %02X\r\n",
             (unsigned int)handle->report[0], (unsigned int)handle->report[1],
             (unsigned int)handle->report[2], (unsigned int)handle->report[3],
             (unsigned int)handle->report[4], (unsigned int)handle->report[5],
             (unsigned int)handle->report[6], (unsigned int)handle->report[7]);
    used = USBH_WFSW_DiagAppend(pcWriteBuffer, xWriteBufferLen, used, line);
  }
  snprintf(line, sizeof(line), "@DIAG wfsw.flag plug=%d press=%d rfsw_plug=%d rfsw_press=%d\r\n",
           (int)LD(SPCOIL_WFSWITCH_PLUG), (int)LD(SPCOIL_WFSWITCH_NO),
           (int)LD(R_FOOTSWITCH_PLUG), (int)LD(R_FOOTSWITCH_PRESS));
  used = USBH_WFSW_DiagAppend(pcWriteBuffer, xWriteBufferLen, used, line);
  snprintf(line, sizeof(line),
           "@DIAG wfsw.stat rx=%lu press=%lu release=%lu cut=%lu hold=%lu max=%lu trace=%u pause=%u\r\n",
           (unsigned long)s_wfswRxCnt, (unsigned long)s_wfswPressCnt,
           (unsigned long)s_wfswReleaseCnt, (unsigned long)s_wfswTimeoutCut,
           (unsigned long)s_wfswHoldMs, (unsigned long)s_wfswMaxHoldMs,
           (unsigned int)s_wfswTrace, (unsigned int)s_wfswPaused);
  used = USBH_WFSW_DiagAppend(pcWriteBuffer, xWriteBufferLen, used, line);
  snprintf(line, sizeof(line),
           "@DIAG wfsw.linkmon gap=%lu maxgap=%lu lost=%lu timeout=%u\r\n",
           (unsigned long)s_wfswGapMs, (unsigned long)s_wfswMaxGapMs,
           (unsigned long)s_wfswLinkLostCnt, (unsigned int)CONFIG_WFSWITCH_LINK_TIMEOUT_MS);
  used = USBH_WFSW_DiagAppend(pcWriteBuffer, xWriteBufferLen, used, line);
  snprintf(line, sizeof(line), "@DIAG wfsw.edge t=%lu rep=%02X%02X%02X%02X%02X\r\n",
           (unsigned long)s_wfswEdgeTick,
           (unsigned int)s_wfswEdgeRep[0], (unsigned int)s_wfswEdgeRep[1],
           (unsigned int)s_wfswEdgeRep[2], (unsigned int)s_wfswEdgeRep[3],
           (unsigned int)s_wfswEdgeRep[4]);
  used = USBH_WFSW_DiagAppend(pcWriteBuffer, xWriteBufferLen, used, line);
  // 主机通道寄存器(全局基址+0x500, 每通道 0x20): CHENA=1 表示 IN 传输已挂上(主机在轮询)
  {
    uint32_t ch = ((handle != NULL) && (handle->inPipe < 16U)) ? (uint32_t)handle->inPipe : 0xFFFFFFFFU;
    uint32_t hcchar = 0UL;
    uint32_t hctsiz = 0UL;
    if(ch < 16U){
      hcchar = *(volatile uint32_t *)(USB_OTG_HS_PERIPH_BASE + 0x500U + (ch * 0x20U));
      hctsiz = *(volatile uint32_t *)(USB_OTG_HS_PERIPH_BASE + 0x508U + (ch * 0x20U));
    }
    snprintf(line, sizeof(line), "@DIAG wfsw.hc ch=%u hcchar=0x%08lX hctsiz=0x%08lX\r\n",
             (unsigned int)((ch < 16U) ? ch : 0xFFU), (unsigned long)hcchar, (unsigned long)hctsiz);
    used = USBH_WFSW_DiagAppend(pcWriteBuffer, xWriteBufferLen, used, line);
  }
  snprintf(line, sizeof(line), "@DIAG wfsw.probe state=%u itf=%u res=%u/%u/%u rep=%02X%02X%02X%02X\r\n",
           (unsigned int)s_wfswProbeState, (unsigned int)s_wfswProbeItf,
           (unsigned int)s_wfswProbeRes[0],
           (unsigned int)s_wfswProbeRes[1], (unsigned int)s_wfswProbeRes[2],
           (unsigned int)s_wfswProbeData[0], (unsigned int)s_wfswProbeData[1],
           (unsigned int)s_wfswProbeData[2], (unsigned int)s_wfswProbeData[3]);
  used = USBH_WFSW_DiagAppend(pcWriteBuffer, xWriteBufferLen, used, line);
  snprintf(line, sizeof(line),
           "@DIAG wfsw.poll sub=%lu ok=%lu ret=%u done=%lu stall=%lu urb=%u chena=%lu rb=%lu\r\n",
           (unsigned long)s_wfswSubCnt, (unsigned long)s_wfswSubOkCnt,
           (unsigned int)s_wfswSubRet, (unsigned long)s_wfswDoneCnt,
           (unsigned long)s_wfswStallCnt, (unsigned int)s_wfswUrbState,
           (unsigned long)s_wfswChena, (unsigned long)s_wfswRebuildCnt);
  used = USBH_WFSW_DiagAppend(pcWriteBuffer, xWriteBufferLen, used, line);
  snprintf(line, sizeof(line),
           "@DIAG wfsw.keep idle=%u/%u (GET_REPORT keepalive disabled: payload always 0)\r\n",
           (unsigned int)s_wfswIdleState, (unsigned int)s_wfswIdleRes);
  used = USBH_WFSW_DiagAppend(pcWriteBuffer, xWriteBufferLen, used, line);
  // 寄存器级取证: HPRT.PCDET(bit1)/PCST(bit0) 直接反映端口上是否有设备电气连接,
  // 与主机软件的枚举状态无关; PB2/PB9 是 HS/FS 的 VBUS 电荷泵使能脚(PB2 低有效)
  // HPRT 在主机寄存器区(全局基址 + 0x440), CMSIS 的 GlobalTypeDef 不覆盖该偏移
  snprintf(line, sizeof(line),
           "@DIAG wfsw.reg hs_hprt=0x%08lX hs_gusbcfg=0x%08lX hs_gccfg=0x%08lX\r\n",
           (unsigned long)(*(volatile uint32_t *)(USB_OTG_HS_PERIPH_BASE + 0x440U)),
           (unsigned long)USB_OTG_HS->GUSBCFG, (unsigned long)USB_OTG_HS->GCCFG);
  used = USBH_WFSW_DiagAppend(pcWriteBuffer, xWriteBufferLen, used, line);
  snprintf(line, sizeof(line),
           "@DIAG wfsw.reg fs_hprt=0x%08lX fs_gccfg=0x%08lX pb2=%lu pb9=%lu\r\n",
           (unsigned long)(*(volatile uint32_t *)(USB_OTG_FS_PERIPH_BASE + 0x440U)),
           (unsigned long)USB_OTG_FS->GCCFG,
           (unsigned long)((GPIOB->ODR & GPIO_PIN_2) != 0U),
           (unsigned long)((GPIOB->ODR & GPIO_PIN_9) != 0U));
  used = USBH_WFSW_DiagAppend(pcWriteBuffer, xWriteBufferLen, used, line);
  for(i = 0U; i < numItf; i++){
    pif = &phost->device.CfgDesc.Itf_Desc[i];
    snprintf(line, sizeof(line),
             "@DIAG wfsw.itf i=%u num=%u cls=0x%02X sub=0x%02X proto=0x%02X neps=%u\r\n",
             (unsigned int)i, (unsigned int)pif->bInterfaceNumber,
             (unsigned int)pif->bInterfaceClass, (unsigned int)pif->bInterfaceSubClass,
             (unsigned int)pif->bInterfaceProtocol, (unsigned int)pif->bNumEndpoints);
    used = USBH_WFSW_DiagAppend(pcWriteBuffer, xWriteBufferLen, used, line);
    neps = pif->bNumEndpoints;
    if(neps > USBH_MAX_NUM_ENDPOINTS){
      neps = USBH_MAX_NUM_ENDPOINTS;
    }
    for(j = 0U; j < neps; j++){
      snprintf(line, sizeof(line),
               "@DIAG wfsw.ep i=%u j=%u addr=0x%02X attr=0x%02X mps=%u int=%u\r\n",
               (unsigned int)i, (unsigned int)j,
               (unsigned int)pif->Ep_Desc[j].bEndpointAddress,
               (unsigned int)pif->Ep_Desc[j].bmAttributes,
               (unsigned int)pif->Ep_Desc[j].wMaxPacketSize,
               (unsigned int)pif->Ep_Desc[j].bInterval);
      used = USBH_WFSW_DiagAppend(pcWriteBuffer, xWriteBufferLen, used, line);
    }
  }
  snprintf(line, sizeof(line), "@DIAG wfsw.end\r\n");
  used = USBH_WFSW_DiagAppend(pcWriteBuffer, xWriteBufferLen, used, line);
  (void)used;
}
#endif

#if defined(CONFIG_WFSWITCH_EXPERIMENTAL) && (CONFIG_WFSWITCH_EXPERIMENTAL == 1)
void wfswLoop(USBH_HandleTypeDef *phost){//无线脚踏轮询
  uint8_t active;
  uint8_t pressed;
#if CONFIG_DEBUG_WSW == 1
  uint8_t wasPressed;
#endif

  active = USBH_WFSW_IsActive(phost);
  pressed = USBH_WFSW_IsPressed(phost);

  // 出光安全红线(AI_RULES 0.7): 无线脚踏控制出光时, 超过 CONFIG_WFSWITCH_LINK_TIMEOUT_MS(0.5s)
  // 未收到报文即立即停光, 不等页面状态机扫描; 恢复后必须重新踩下才允许再次出光(press 已清 0)。
  if(s_wfswLinkLostReq != 0U){
    s_wfswLinkLostReq = 0U;
    //0.5s 停光只对"无线脚踏是当前出光许可来源"生效(AI_RULES 0.7): 有线模式/工程模式仿真/屏蔽脚踏检测下,
    //适配器插着但射频丢失不得误切有线脚踏正在维持的出光; 无线链路监测本身仍全程进行。
    if((LD(MR_FOOTSWITCH_WIRELESS) != 0) && (LD(R_ENGINEER_MODE) == 0) && (LD(R_DISABLE_FOOTSWITCH_CHECK) == 0)
      && (sPlcLaserIsEmitting() != 0U)){
      EDLAR();
      printf("@WFSW link-lost immediate laser off\r\n");
    }
  }

  if(active != 0U){
    if(LD(SPCOIL_WFSWITCH_PLUG) == 0U){
      SSET(SPCOIL_WFSWITCH_PLUG);
#if CONFIG_DEBUG_WSW == 1
      printf("%s,%d,%s:wireless footswich plug......\n",__FILE__, __LINE__, __func__);
#endif
    }

#if CONFIG_DEBUG_WSW == 1
    wasPressed = LD(SPCOIL_WFSWITCH_NO);
#endif
    if(pressed != 0U){
      SSET(SPCOIL_WFSWITCH_NO);
    }
    else{
      RRES(SPCOIL_WFSWITCH_NO);
    }
#if CONFIG_DEBUG_WSW == 1
    if(pressed != wasPressed){
      if(pressed != 0U){
        printf("%s,%d,%s:wireless footswich press......\n",__FILE__, __LINE__, __func__);
      }
      else{
        printf("%s,%d,%s:wireless footswich release......\n",__FILE__, __LINE__, __func__);
      }
    }
#endif
  }
  else if(LD(SPCOIL_WFSWITCH_PLUG) != 0U){
    RRES(SPCOIL_WFSWITCH_PLUG);
    RRES(SPCOIL_WFSWITCH_NO);
#if CONFIG_DEBUG_WSW == 1
    printf("%s,%d,%s:wireless footswich unplug......\n",__FILE__, __LINE__, __func__);
#endif
  }
}
#else
extern ApplicationTypeDef Appli_state;

void wfswLoop(USBH_HandleTypeDef *phost){//无线脚踏轮询
  HID_KEYBD_Info_TypeDef *k_pinfo;
  char c;
  if(Appli_state == APPLICATION_READY){//判断适配器是否插入
    if(isLegalUsbDev(phost)){
      if(LDB(SPCOIL_WFSWITCH_PLUG)){
        printf("%s,%d,%s:wireless footswich plug......\n",__FILE__, __LINE__, __func__);
        SSET(SPCOIL_WFSWITCH_PLUG);
      }
      k_pinfo = USBH_HID_GetKeybdInfo(phost);
      if(k_pinfo != NULL){
        c = USBH_HID_GetASCIICode(k_pinfo);
        if(c == '1'){//凯昆脚踏默认为数字1
          printf("%s,%d,%s:wireless footswich press......\n",__FILE__, __LINE__, __func__);
          SSET(SPCOIL_WFSWITCH_NO);
        }
        if(c == 0x0){
          printf("%s,%d,%s:wireless footswich release......\n",__FILE__, __LINE__, __func__);
          RRES(SPCOIL_WFSWITCH_NO);
        }
      }
    }
    else{
#if CONFIG_DEBUG_WSW == 1
      printf("%s,%d,%s:inlega footswitch usb device......!\n",__FILE__, __LINE__, __func__);
#endif
    }
  }
  else{
    if(LD(SPCOIL_WFSWITCH_PLUG)){
      RRES(SPCOIL_WFSWITCH_PLUG);
      RRES(SPCOIL_WFSWITCH_NO);
      printf("%s,%d,%s:wireless footswich unplug......\n",__FILE__, __LINE__, __func__);
    }
  }
}
#endif
