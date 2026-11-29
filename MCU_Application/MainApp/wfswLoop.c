// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "dcHmiApp.h"
#include "usbh_hid.h"

// ----------------------------------------------------------------------------
// 试验性功能: USB无线脚踏适配器自定义HID类
// 说明: 该适配器(VID/PID=CONFIG_FSWITCH_USB_VID/CONFIG_FSWITCH_USB_PID)是
//       boot keyboard, 但不响应HID SET_PROTOCOL请求。ST官方HID类在SET_PROTOCOL
//       失败时会中止枚举, 因此这里在USER CODE区运行时替换HID类回调,
//       不修改ST库源文件。
//       适配器按下时上报HID键盘用法C(0x06), 兼容旧适配器的数字1(0x1E)。
// ----------------------------------------------------------------------------
#if defined(CONFIG_WFSWITCH_EXPERIMENTAL) && (CONFIG_WFSWITCH_EXPERIMENTAL == 1)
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
  if(phost->id != HOST_HS){//无线脚踏只允许接HS口
    return USBH_FAIL;
  }
  if(isLegalUsbDev(phost) == 0){
    return USBH_FAIL;
  }

  interface = USBH_FindInterface(phost, 0x03U, 0xFFU, 0xFFU);
  if((interface == 0xFFU) || (interface >= USBH_MAX_NUM_INTERFACES)){
    return USBH_FAIL;
  }
  if(USBH_SelectInterface(phost, interface) != USBH_OK){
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
      phost->pActiveClass->pData = NULL;
      return USBH_FAIL;
    }
    if(USBH_OpenPipe(phost, handle->inPipe, handle->inEp, phost->device.address,
                     phost->device.speed, USB_EP_TYPE_INTR, mps) != USBH_OK){
      (void)USBH_FreePipe(phost, handle->inPipe);
      handle->inPipe = 0xFFU;
      phost->pActiveClass->pData = NULL;
      return USBH_FAIL;
    }
    (void)USBH_LL_SetToggle(phost, handle->inPipe, 0U);
    handle->pipeAllocated = 1U;
    found = 1U;
    break;
  }

  if(found == 0U){
    phost->pActiveClass->pData = NULL;
    return USBH_FAIL;
  }

  handle->state = USBH_WFSW_STATE_INIT;
  handle->active = 1U;
  handle->pressed = 0U;
  handle->timer = phost->Timer;
  handle->lastRx = phost->Timer;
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

static USBH_StatusTypeDef USBH_WFSW_Requests(USBH_HandleTypeDef *phost){
  USBH_WFSW_HandleTypeDef *handle = USBH_WFSW_GetHandle(phost);

  if(handle == NULL){
    return USBH_FAIL;
  }
  handle->active = 1U;
  handle->pressed = 0U;
  handle->state = USBH_WFSW_STATE_INIT;
  handle->timer = phost->Timer;
  handle->lastRx = phost->Timer;
  if(phost->pUser != NULL){
    phost->pUser(phost, HOST_USER_CLASS_ACTIVE);
  }
  return USBH_OK;
}

static void USBH_WFSW_ParseReport(USBH_HandleTypeDef *phost, USBH_WFSW_HandleTypeDef *handle,
                                  uint16_t length){
  uint16_t index;
  uint8_t pressed = 0U;

  for(index = 2U; (index < length) && (index < USBH_WFSW_REPORT_SIZE); index++){
    if((handle->report[index] == CONFIG_WFSWITCH_KEY_USAGE_C) ||
       (handle->report[index] == CONFIG_WFSWITCH_KEY_USAGE_1)){
      pressed = 1U;
      break;
    }
  }
  handle->pressed = pressed;
  handle->lastRx = phost->Timer;
}

static USBH_StatusTypeDef USBH_WFSW_BgndProcess(USBH_HandleTypeDef *phost){
  USBH_WFSW_HandleTypeDef *handle = USBH_WFSW_GetHandle(phost);
  uint16_t xferSize;

  if((handle == NULL) || (handle->active == 0U)){
    return USBH_OK;
  }

  if(handle->state == USBH_WFSW_STATE_INIT){
    handle->state = USBH_WFSW_STATE_GET_DATA;
  }

  if(handle->state == USBH_WFSW_STATE_GET_DATA){
    handle->timer = phost->Timer;
    (void)USBH_InterruptReceiveData(phost, handle->report, (uint8_t)handle->length, handle->inPipe);
    handle->state = USBH_WFSW_STATE_POLL;
  }
  else if(handle->state == USBH_WFSW_STATE_POLL){
    if(USBH_LL_GetURBState(phost, handle->inPipe) == USBH_URB_DONE){
      xferSize = (uint16_t)USBH_LL_GetLastXferSize(phost, handle->inPipe);
      if(xferSize > 0U){
        USBH_WFSW_ParseReport(phost, handle, xferSize);
      }
    }
    else if(USBH_LL_GetURBState(phost, handle->inPipe) == USBH_URB_STALL){
      (void)USBH_LL_SetToggle(phost, handle->inPipe, 0U);
      handle->state = USBH_WFSW_STATE_GET_DATA;
    }
  }

  if((handle->pressed != 0U) &&
     ((phost->Timer - handle->lastRx) >= (CONFIG_WFSWITCH_DISCONNECT_DELAY_TIME * 100U))){
    handle->pressed = 0U;
  }
  return USBH_OK;
}

static USBH_StatusTypeDef USBH_WFSW_SOFProcess(USBH_HandleTypeDef *phost){
  USBH_WFSW_HandleTypeDef *handle = USBH_WFSW_GetHandle(phost);

  if((handle == NULL) || (handle->active == 0U)){
    return USBH_OK;
  }
  if((handle->state == USBH_WFSW_STATE_POLL) &&
     ((phost->Timer - handle->timer) >= handle->poll)){
    handle->state = USBH_WFSW_STATE_GET_DATA;
    USBH_OS_PutMessage(phost, USBH_URB_EVENT, 0U, 0U);
  }
  return USBH_OK;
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

  if(active != 0U){
    if(LDB(SPCOIL_WFSWITCH_PLUG) == 0U){
      SSET(SPCOIL_WFSWITCH_PLUG);
#if CONFIG_DEBUG_WSW == 1
      printf("%s,%d,%s:wireless footswich plug......\n",__FILE__, __LINE__, __func__);
#endif
    }

#if CONFIG_DEBUG_WSW == 1
    wasPressed = LDB(SPCOIL_WFSWITCH_NO);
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
  else if(LDB(SPCOIL_WFSWITCH_PLUG) != 0U){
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
