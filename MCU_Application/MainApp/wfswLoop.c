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
