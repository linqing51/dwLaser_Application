// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程自编源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
#include "bootLoader.h"
#include "version_generated.h"//构建前由gen_version.py生成的Git版本信息
#include "usb_host.h"
#include "term.h"
// ----------------------------------------------------------------------------
extern USBH_HandleTypeDef hUsbHostFS;//USB主机句柄(定义于usb_host.c)
extern ApplicationTypeDef Appli_state;//USB应用状态(定义于usb_host.c)
// ----------------------------------------------------------------------------
//SECTOR0->16K:BOOTLOADER
//SECTOR1->16K:BOOTLOADER
//SECTOR2->16K:BOOTLOADER
//SECTOR3->16K:BOOTLOADER
// ----------------------------------------------------------------------------
#pragma import(__use_no_semihosting_swi)
// ----------------------------------------------------------------------------
#define BT_STATE_IDLE                  0 //空闲
#define BT_STATE_LOAD_FWINFO           1 //EPROM载入固件信息
#define BT_STATE_USBHOST_INIT          2 //FATFS 初始化
#define BT_STATE_WAIT_UDISK            3 //等待USB DISK就绪
#define BT_STATE_READ_CFG              4 //读取配置文件
#define BT_STATE_UPDATE_MCU_BOT        5 //更新BOOTLOAD
#define BT_STATE_UPDATE_MCU_APP        6 //更新单片机应用固件
#define BT_STATE_UPDATE_LCD_APP        7 //更新屏幕应用固件
#define BT_STATE_UPDATE_BOTH_APP       8 //更新单片机和屏固件
#define BT_STATE_UPDATE_EPROM          9 //更新UDISK->EPROM
#define BT_STATE_UPDATE_FORCE_BOTH_APP 10 //强制更新
#define BT_STATE_DUMP_EPROM            11 //储存全部EPROM到UDISK
#define BT_STATE_CLEAT_ALL             12 //清除FLASH和EPROM全部
#define BT_STATE_WAIT_FOOT             13 //等待脚踏踩下(3秒窗口)
#define BT_STATE_RESET                 90 //重启
#define BT_STATE_RUN_APP               99 //跳转到APP应用程序

#define BT_FAIL_READ_CFG               '0' //从U盘读取CFG失败
#define BT_FAIL_READ_LMCU_APP          '1' //从U盘读取MCU APP失败
#define BT_FAIL_READ_LCD_APP           '2' //从U盘读取LCD APP失败
#define BT_FAIL_READ_EPROM_BIN         '3' //读取EPROM BIN失败
#define BT_FAIL_WRITE_EPROM_BIN        '4' //向U盘写入EPROM BIN失败
#define BT_FAIL_ERASE_MCU_APP          '5' //擦除FLASH失败
#define BT_FAIL_READ_EPROM             '6' //读取EPROM失败
#define BT_FAIL_WRITE_EPROM            '7' //写入EPROM失败
#define BT_FAIL_LMCU_APP_CHECK         '8' //ld_mcu.bin CRC检查错误
#define BT_FAIL_LMCU_BOT_CHECK         '9' //ld_bot.bin CRC检查错误
#define BT_FAIL_LCD_APP_CHECK          'A' //ld_lcd.bin CRC检查错误
#define BT_FAIL_CHECKSUM_MCU_APP_FLASH 'B' //校验 mcu app 错误
#define BT_FAIL_WRITE_MCU_APP_FLASH    'C' //写mcu app flash错误
#define BT_FAIL_LCD_NOT_RESPOND        'D' //LCD串口通信超时或错误
#define BT_FAIL_LCD_DOWNLOAD           'E' //LCD下载失败
#define BT_FAIL_VECTOR_TABLE_INVALID   'F' //APP 向量表错误
#define BT_FAIL_CHECK_BLANK            'G' //FLASH查空错误
#define BT_FAIL_CLEAR_TREATMENT        'M' //清除病历/治疗记录区失败
#define BT_DONE_CLEAR_ALL              'H' //FLASH和EPROM清除完成
#define BT_DONE_UPDATE_EPROM           'I' //更新EPROM完成
#define BT_DONE_DUMP_EPROM             'J' //下载EPROM完成
#define BT_FAIL_LCD_RESPOND_ERROR      'K' //LCD 响应错误
#define BT_DONE_FIRMWARE_UPDATE        'L' //
// [已废弃·码值保留不复用] 2026-12-23 所有者定案移除"升级前把原固件备份到U盘 + 失败用备份回滚"(见下方 APP_IMAGE_SPAN 注释);
// 现场故障码对照表/摩斯码表已按 N/O/P 发布, 码值保留占位, 当前固件不再产生。
#define BT_FAIL_WRITE_APP_BIN          'N' //[废弃] APP升级前备份到U盘失败
#define BT_FAIL_READ_APP_BIN           'O' //[废弃] 备份读回/回写校验失败
#define BT_FAIL_ROLLBACK_APP_CHECK     'P' //[废弃] 回滚后全区间校验不一致
// ----------------------------------------------------------------------------
// 2026-12-23 所有者定案: 取消 boot 侧"升级前备份原固件 + 失败回滚"。理由: (1) boot 区仅 64KB, 已无空间容纳这套
// 备份/回滚路径; (2) 升级失败不会变砖——APP 区(0x08010000 起)是唯一被擦写的区域, boot 区不在任何擦除路径内
// (BT_STATE_UPDATE_MCU_BOT 只有定义无实现, FLASH_If_EraseApplication 自 APPLICATION_FLASH_START_ADDRESS 起擦),
// 失败后断电重启、3 秒脚踏窗口内踩住脚踏即可从 U 盘重刷兜底。
// APP_IMAGE_SPAN = 分区上界 [START,END) 共 983039B(1MB 器件)。它是 CRC 域与 ld_mcu.bin 允许长度的**编译期上限**
// (尾字节 END 不在任何 CRC 口径内, 维持历史语义; 超长镜像必有字节落在域外 → 必然'B', 故在尺寸门直接拒绝)。
// 2026-12-23 审计 P2-6: 实际生效的域由 appImageSpan() 给出 = min(本宏, 芯片实测容量 - 1),
// 与 FLASH_If_EraseApplication()/checkBlank() 一样按 cpuGetFlashSize() 自动适应不同容量器件;
// 1MB 器件上 appImageSpan() == 本宏 == 983039B(行为与历史完全一致)。
#define APP_IMAGE_SPAN                 (APPLICATION_FLASH_END_ADDRESS - APPLICATION_FLASH_START_ADDRESS)
// ----------------------------------------------------------------------------
#define CONFIG_USB_ENUM_TIMEOUT      10000 //等待USB设备枚举完成超时(ms)
#define CONFIG_USB_MOUNT_RETRY       3 //USB枚举/挂载失败断电重启重试次数
#define CONFIG_FOOT_SWITCH_WINDOW    3000 //启动后等待脚踏踩下的时间窗口(ms)
#define CONFIG_USB_FIRST_MOUNT_DELAY 3000 //VBUS上电到首次f_mount的最短延时(ms), 保证U盘内部控制器自检完成
// ----------------------------------------------------------------------------
#define GDDC_RX_BUF_SIZE 128
#define GDDC_TX_BUF_SIZE (2048 + 4)
#define GDDC_HEX         0
#define GDDC_DEC         1
#define GDDC_CHR         2
#define GDDC_RX_TIMEOUT  0xFFFF
#define GDDC_TX_TIMEOUT  0xFFFF
#define GDDC_RETRY_TIMES 10 //发送重试次数
// ----------------------------------------------------------------------------
uint32_t crcEpromMcu, crcEpromLcd;//EPROM中储存的CRC记录值
uint32_t TmpReadSize = 0x00;
uint32_t RamAddress = 0x00;
static __IO uint32_t LastPGAddress = APPLICATION_FLASH_START_ADDRESS;
uint8_t RAM_Buf[BUFFER_SIZE] = {0x00};//文件读写缓冲
// ----------------------------------------------------------------------------
const char BootLoadMainVer __attribute__((at(BOOTLOAD_MAIN_ADDRESS)))  = FW_RELEASE_BOOT_MAJOR;
const char BootLoadMinorVer __attribute__((at(BOOTLOAD_MINOR_ADDRESS))) = FW_RELEASE_BOOT_MINOR;
const char BootLoadGitVer[BOOTLOAD_GIT_VERSION_SIZE] __attribute__((at(BOOTLOAD_GIT_VERSION_ADDRESS))) = FW_VERSION_GIT;//Git版本: 构建号-g短哈希[-dirty]
const char BoardVendor __attribute__((at(BOOTLOAD_BOARD_VENDOR)))       = 0x10;
// 激光器型号识别码: 单一事实源是板级 MCU_Application/config/<board>/AppConfig.h 的 CONFIG_LASER_VENDOR_CODE
// (随所选 MODLE_* 型号变化, 与 BoardConfig.h 的 LASER_VENDOR_ENUM 同值), 不再在此写死 0xA0。
// 该字节同时是 bootload.bin 的镜像尾字节: APP 侧 sPlcBoot.c 升级时用它做 vendor mismatch 校验。
#ifndef CONFIG_LASER_VENDOR_CODE
#define CONFIG_LASER_VENDOR_CODE                       0xA0U //旧板级配置未提供型号码时的历史缺省值
#endif
const char LaserVendor __attribute__((at(BOOTLOAD_LASER_VENDOR)))       = CONFIG_LASER_VENDOR_CODE;
// ----------------------------------------------------------------------------
uint8_t cmdShakeHandOp[] = {0xEE,0x04,0xFF,0xFC,0xFF,0xFF};
uint8_t cmdShakeHandRespondOp[] = {0xEE,0x55,0xFF,0xFC,0xFF,0xFF};
//复位大彩指令集
uint8_t cmdResetOp[] = {0x61,0x78,0x72,0x63, 0x65,0x6b,0x67,0x64, 0x79,0x68,0x74,0x73, 0x75,0x6e,0x71,0x77, 0x70,0x6a,0x62,0x76, 0x69,0x66,0x6f,0x6d, 0x7a,0x6c};
//格式化文件系统
uint8_t cmdFormatOp[] = {0xee,0xab,0xba,0xaa,0xbb,0x36,0x3f,0xff,0xfc,0xff,0xff};
uint8_t cmdResetHmiOp[] = {0xEE,0x07,0x35,0x5A,0x53,0xA5,0xFF,0xFC,0xFF,0xFF};
uint8_t gddcRxBuf[GDDC_RX_BUF_SIZE];//屏幕串口接收缓冲区
uint8_t gddcTxBuf[GDDC_TX_BUF_SIZE];//屏幕串口发送缓冲区
uint16_t gddcRxIndex, gddcTxIndex;//发送接收指针
// ----------------------------------------------------------------------------
FRESULT retUsbH;
FATFS USBH_fatfs;
FIL LogFile;//FATFS File Object 记录信息
FIL CfgFile;//FATFS File Object 下载完成信息
FIL McuFile;//FATFS File Object 单片机固件
FIL LcdFile;//FATFS File Object 屏幕固件
FIL BotFile;//FATFS File Object BOOTLOAD固件
FIL SepromFile;//FATFS File Object EPROM->UDISK
FIL LepromFile;//FATFS File Object UDISK->EPROM
DIR FileDir;//FATFS 文件目录
FILINFO FileInfo;//FATFS 文件信息
// ----------------------------------------------------------------------------
static uint8_t bootLoadState;
static uint8_t forceUpdateMcu, forceUpdateLcd;
static uint32_t crcFlash, crcUdisk;
static uint8_t usbMountRetry = 0;//USB枚举/挂载失败断电重启重试计数
static uint32_t usbEnumTimeout = 0;//USB枚举等待截止时间(ms)
static uint32_t usbVbusTick = 0;//USB VBUS上电时刻(ms), 用于保证首次f_mount前U盘介质就绪
int32_t releaseTime0, releaseTime1, overTime, releaseCounter;
uint32_t JumpAddress;
pFunction Jump_To_Application;
// ----------------------------------------------------------------------------
void resetInit(void);
static void bootLoadFailHandler(uint8_t ftype);//引导故障程序
static void prepareUpdateLcd(void);//LCD远程升级准备
static uint32_t getOriginAppCrc(void);
static uint32_t getNewMcuAppCrc(void);
static uint32_t getNewLcdAppCrc(char* filePath);//获取文件校验码 CRC32
static uint32_t updateMcuApp(void);//更新MCU APP(擦写 ld_mcu.bin, 返回写入内容CRC)
static uint32_t updateLcdApp(char* filePath);//更新LCD APP
static void DBGU_Printk_num(uint8_t *buffer, uint16_t datanum);
static void dp_display_text_num(uint8_t *text, uint16_t datanum);
static void clearFlash(void);
static uint8_t cmpByte(uint8_t *psrc, uint8_t *pdist, uint16_t len);
static FRESULT crcLcdFile(char* scanPath);
static FRESULT updateLcdFile(char* scanPath);
static uint8_t appImageVectorValid(uint32_t spValue, uint32_t resetVector);//镜像向量表合法性
static uint8_t checkMcuImageHeader(void);//擦除前校验待写镜像的向量表
static uint32_t appImageSpan(void);//APP 镜像/CRC 域长度(按芯片实测容量自动适应)
// ----------------------------------------------------------------------------
static uint8_t cmpByte(uint8_t *psrc, uint8_t *pdist, uint16_t len){
  uint16_t i;
  for(i = 0; i < len; i++){
    if(*(psrc + i) != *(pdist + i)){
      return false;
    }
  }
  return true;
}

static void usbPowerCycle(void){//USB VBUS断电重启,复位U盘主控
  USBH_Stop(&hUsbHostFS);//关闭VBUS并停止USB主机
  softDelayMs(1000);//掉电1秒,让U盘主控彻底复位
  //重置USBH状态机(与DeInitStateMachine关键字段一致)
  hUsbHostFS.gState = HOST_IDLE;
  hUsbHostFS.EnumState = ENUM_IDLE;
  hUsbHostFS.device.is_connected = 0U;
  hUsbHostFS.device.PortEnabled = 0U;
  hUsbHostFS.device.is_disconnected = 0U;
  hUsbHostFS.device.address = USBH_DEVICE_ADDRESS_DEFAULT;
  hUsbHostFS.device.RstCnt = 0U;
  hUsbHostFS.device.EnumCnt = 0U;
  if(hUsbHostFS.pActiveClass != NULL){//释放残留的MSC类实例
    hUsbHostFS.pActiveClass->DeInit(&hUsbHostFS);
    hUsbHostFS.pActiveClass = NULL;
  }
  Appli_state = APPLICATION_IDLE;//应用状态复位
  USBH_Start(&hUsbHostFS);//重新上电并启动USB主机
}

// ----------------------------------------------------------------------------
// 毫秒延时统一使用纯软件忙等 softDelayMs(libcpu.c, 基于 Cortex-M4 DWT 的 CYCCNT 周期计数):
// 不依赖 1ms 时基(TIM6/SysTick), 时基停摆不再导致延时死等; 按 HCLK 周期数判定,
// 精度与中断/Flash等待状态无关, 本文件内不再调用 HAL_Delay。
// ----------------------------------------------------------------------------
static void fanGpioInit(void){//boot 阶段风扇只做 GPIO 电平: 不初始化 TIM3(PWM/FG), 允许完全关闭
#if defined(CONFIG_FAN0_PWM_GPIO_CLK_ENABLE) && defined(CONFIG_FAN0_PWM_PORT) && defined(CONFIG_FAN0_PWM_PIN)
  static uint8_t inited = 0U;
  GPIO_InitTypeDef gpio;
  if(inited != 0U){
    return;
  }
  inited = 1U;
  CONFIG_FAN0_PWM_GPIO_CLK_ENABLE();
  gpio.Pin = CONFIG_FAN0_PWM_PIN;
  gpio.Mode = GPIO_MODE_OUTPUT_PP;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(CONFIG_FAN0_PWM_PORT, &gpio);
#else
  //2026-12-23 板级差异: 只有 G5 板把风扇控制定义成 PWM 引脚宏(CONFIG_FAN0_PWM_PORT/PIN/…_CLK_ENABLE)。
  //M450/6M3S 等板的风扇走定时器通道(SET_FAN0_ON/OFF = HAL_TIM_PWM_*), 没有这三条宏;
  //boot 本就不初始化该定时器, 故此处不做 GPIO 初始化, 后面的 SET_FANx_OFF 对未初始化的通道为空操作。
#endif
}
void bootLoadInit(void){//引导程序初始化
  uint8_t i;
  forceUpdateMcu = 0;
  forceUpdateLcd = 0;
  printf("Bootloader:Eprom Init\n");
  epromInit();
  //listEpromTable();
  //listNvramTable();
  SET_SPK_AP_OFF;//关闭蜂鸣器
  printf("Bootloader:OUTPUT->SKP_EN       = LOW\n");
  //关闭指示激光
  SET_RAIM_TIM_OFF;
  SET_GAIM_TIM_OFF;//关闭指示激光
  printf("Bootloader:OUTPUT->AIM_PWM      = LOW\n");
  fanGpioInit();//风扇走 GPIO 电平, TIM3 不初始化
  SET_FAN0_OFF;//关闭激光器冷却风扇
  SET_FAN1_OFF;//关闭激光器冷却风扇
  SET_FAN2_OFF;//关闭激光器冷却风扇
  //2026-12-23 审计 P3-10: 删除此处重复的 OUTPUT->AIM_PWM 行(上一处已打印, 这里实际动作是关风扇)
  printf("Bootloader:OUTPUT->LAS_FAN      = LOW\n");
  SET_TEC_CH0_OFF;//关闭制冷
  SET_TEC_CH1_OFF;//关闭制冷
  SET_TEC_CH2_OFF;//关闭制冷
  SET_TEC_CH3_OFF;//关闭制冷
  SET_TEC_CH4_OFF;//关闭制冷
  SET_TEC_CH5_OFF;//关闭制冷
  SET_TEC_CH6_OFF;//关闭制冷
  SET_TEC_CH7_OFF;//关闭制冷
  SET_TEC_GATE_CH0_OFF;
  SET_TEC_GATE_CH1_OFF;
  SET_FAN0_OFF;
  SET_FAN1_OFF;
  SET_FAN2_OFF;
  //关闭冷却风扇
  printf("Bootloader:OUTPUT->LAS_TEC      = LOW\n");
  //关闭所有激光
  SET_RED_LED_DC(50);
  SET_GREEN_LED_DC(50);
  SET_BLUE_LED_DC(50);

  SET_LASER_CH0_OFF;
  SET_LASER_CH1_OFF;
  SET_LASER_CH2_OFF;
  SET_LASER_CH3_OFF;
  SET_LASER_CH4_OFF;
  SET_LASER_CH5_OFF;
  SET_LASER_CH6_OFF;
  SET_LASER_CH7_OFF;
  //关闭所有LED
  SET_RED_LED_OFF;
  SET_GREEN_LED_OFF;
  SET_BLUE_LED_OFF;
  SET_TICK_LED_OFF;
  SET_ERR_LED_OFF;
  //R-G-Y流水
  //R
  SET_RED_LED_ON;
  SET_GREEN_LED_OFF;
  SET_BLUE_LED_OFF;
  softDelayMs(500);
  //G
  SET_RED_LED_OFF;
  SET_GREEN_LED_ON;
  SET_BLUE_LED_OFF;
  softDelayMs(500);
  //B
  SET_RED_LED_OFF;
  SET_GREEN_LED_OFF;
  SET_BLUE_LED_ON;
  softDelayMs(500);
  //自检通过标记(修复: 原来最后只留绿灯亮到IDLE才熄灭, 导致"第2格绿"和"结尾绿"肉眼无法区分)
  //改为: 三色全灭后绿短闪3次(100ms亮/100ms灭), 与前面500ms长亮明显不同
  SET_RED_LED_OFF;
  SET_GREEN_LED_OFF;
  SET_BLUE_LED_OFF;
  for(i = 0; i < 3; i++){
    SET_GREEN_LED_ON;
    softDelayMs(100);
    SET_GREEN_LED_OFF;
    softDelayMs(100);
  }
  SET_GREEN_LED_OFF;//保证返回前指示LED全灭, 后续"灯全灭"即代表自检已通过
  releaseTime0 = 0;
  releaseTime1 = 0;
  bootLoadState = BT_STATE_IDLE;
  //显示输入IO状态(极性: ESTOP 按下=HIGH/未按下=LOW; 脚踏 NC 插入=HIGH; 脚踏 NO 踩下=LOW)
  if(GET_ESTOP_NC == GPIO_PIN_SET){//TTL=H
    printf("Bootloader:INPUT->ESTOP_NC      = HIGH(pressed)\n");
  }
  else{//TTL=L
    printf("Bootloader:INPUT->ESTOP_NC      = LOW(released)\n");
  }

  if(GET_FSWITCH_NC == GPIO_PIN_SET){//TTL=H
    printf("Bootloader:INPUT->FSWITCH_NC    = HIGH\n");
  }
  else{//TTL=L
    printf("Bootloader:INPUT->FSWITCH_NC    = LOW\n");
  }
  if(GET_FSWITCH_NO == GPIO_PIN_SET){//TTL=H
    printf("Bootloader:INPUT->FSWITCH_NO    = HIGH\n");
  }
  else{//TTL=L
    printf("Bootloader:INPUT->FSWITCH_NO    = LOW\n");
  }
  if(GET_INTERLOCK_NC == GPIO_PIN_SET){//TTL=H
    printf("Bootloader:INPUT->INTERLOCK     = HIGH\n");
  }
  else{
    printf("Bootloader:INPUT->INTERLOCK     = LOW\n");
  }
  softDelayMs(10);
}
//固件升级时清空病历治疗区块: 分块写0xFF(与APP空槽标记CONFIG_EPROM_TREATMENT_SLOT_EMPTY一致),
//不能用clearEprom(CLEAR_EPROM_TREATMENT), 其写0会被APP扫描误判为有效病历
static HAL_StatusTypeDef clearTreatmentBlock(void){
  static uint8_t ffBlock[256];
  uint32_t addr = CONFIG_EPROM_TREATMENT_START;
  uint32_t remain = CONFIG_EPROM_TREATMENT_SIZE;
  memset(ffBlock, 0xFF, sizeof(ffBlock));
  while(remain > 0){
    uint16_t wrLen = (remain >= sizeof(ffBlock)) ? (uint16_t)sizeof(ffBlock) : (uint16_t)remain;
    if(epromWrite(addr, ffBlock, wrLen) != HAL_OK){
      return HAL_ERROR;
    }
    addr += wrLen;
    remain -= wrLen;
  }
  return HAL_OK;
}
void bootLoadProcess(void){//bootload 执行程序
  HAL_StatusTypeDef ret;
  uint8_t fileBuff[256];
  uint32_t brByte;//实际读取的字节数
  crcFlash = 0;
  crcUdisk = 0;
  switch(bootLoadState){
    case BT_STATE_IDLE:{//开机等待U盘识别
      //关闭激光
      SET_LASER_CH0_OFF;
      SET_LASER_CH1_OFF;
      SET_LASER_CH2_OFF;
      SET_LASER_CH3_OFF;
      SET_LASER_CH4_OFF;
      SET_LASER_CH5_OFF;
      SET_LASER_CH6_OFF;
      SET_LASER_CH7_OFF;
      //关闭TEC
      SET_TEC_CH0_OFF;
      SET_TEC_CH1_OFF;
      SET_TEC_CH2_OFF;
      SET_TEC_CH3_OFF;
      SET_TEC_CH4_OFF;
      SET_TEC_CH5_OFF;
      SET_TEC_CH6_OFF;
      SET_TEC_CH7_OFF;

      SET_GAIM_TIM_OFF;
      SET_RAIM_TIM_OFF;

      //2026-12-23 审计 P3-10: boot 阶段激光器冷却风扇默认全开(FAN0 引脚拉高=全速)。
      //本板 SET_FANx_TIM_PWM 一律为 __nop()(BoardConfig.h:283: boot 不做调速, 风扇走 GPIO 不走 TIM3),
      //原代码在此调 30% 并打印 30% 属误导: 实际一直是全速, 故只保留 ON, 日志按实际写全速。
      SET_FAN0_ON;
      printf("Bootloader:OUTPUT->LAS_FAN(FAN0) = ON(full speed)\n");
      //FAN1/FAN2 在 G5 为 __nop()(单风扇板), 保留调用以维持跨板源码一致
      SET_FAN1_ON;
      SET_FAN2_ON;

      SET_RED_LED_OFF;
      SET_GREEN_LED_OFF;
      SET_BLUE_LED_OFF;

      printf("Bootloader:Start...............\n");
      crcEpromMcu = 0xFFFFFFFF;
      ret = epromReadDword(CONFIG_EPROM_MCU_FW_CRC, &crcEpromMcu);//从EPROM载入设备配置
      if(ret == HAL_OK){
        printf("Bootloader:Read eprom MCU FW CRC32:0x%08X\n", crcEpromMcu);
      }
      else{
        printf("Bootloader:Read eprom MCU FW CRC32 fail!\n");
      }
      crcEpromLcd = 0xFFFFFFFF;
      ret = epromReadDword(CONFIG_EPROM_LCD_FW_CRC, &crcEpromLcd);//从EPROM载入设备配置
      if(ret == HAL_OK){
        printf("Bootloader:Read eprom LCD FW CRC32:0x%08X\n", crcEpromLcd);
      }
      else{
        printf("Bootloader:Read eprom LCD FW CRC32 fail!\n");
      }
      printf("Bootloader:Version->%c.%c\n", BootLoadMainVer, BootLoadMinorVer);
      printf("Bootloader:GitVersion->%s\n", BootLoadGitVer);
      printf("Bootloader:Board Vendor:0x%02X, Laser Vendor:0x%02X\n", BoardVendor, LaserVendor);
      printf("Bootloader:Build->%s:%s\n", __DATE__, __TIME__);
      printf("Bootloader:Bootload Start  :0x%08X,End:0x%08X,Size:0x%08X\n", BOOTLOADER_FLASH_START_ADDRESS, BOOTLOADER_FLASH_END_ADDRESS, BOOTLOADER_FLASH_SIZE);
      printf("Bootloader:Application Start :0x%08X,End:0x%08X,Size:0x%08X\n", APPLICATION_FLASH_START_ADDRESS, APPLICATION_FLASH_END_ADDRESS, APPLICATION_FLASH_SIZE);
      //2026-12-23 审计 P2-6: 打印实际生效的 CRC/写入域(按芯片实测容量自适应), 1MB 器件应为 0x000EFFFF(983039B)
      printf("Bootloader:Chip flash:%uKB,App image span:0x%08X(%u byte)\n", (unsigned int)cpuGetFlashSize(), (unsigned int)appImageSpan(), (unsigned int)appImageSpan());
      //启动后进入3秒脚踏窗口: 窗口内踩下脚踏进入USB更新, 超时未踩跳APP
      bootLoadState = BT_STATE_WAIT_FOOT;
       overTime = HAL_GetTick() + CONFIG_FOOT_SWITCH_WINDOW;
       printf("Bootloader:GOTO WAIT FOOT SWITCH(%d ms)\n", CONFIG_FOOT_SWITCH_WINDOW);
      break;
    }
    case BT_STATE_WAIT_FOOT:{//等待脚踏踩下(3秒窗口)
      //每秒打印剩余时间
      releaseTime0 = (overTime - (int32_t)HAL_GetTick()) / 1000;
      if(releaseTime0 != releaseTime1){
        printf("Bootloader:Wait foot switch:%d Second!\n", releaseTime0);
        releaseTime1 = releaseTime0;
      }
      //【升级入口触发条件·2026-12-23 所有者口径, 全板通用, 无板级旁路】
      //进入 U 盘升级必须两个条件同时成立: ①急停按下(ESTOP IO=1) ②脚踏踩下(FS IO=0)。
      //设计意图: 维护流程要操作者一手按住急停、一手踩脚踏的双动作防误触(boot 阶段本不出光)。
      //极性订正: ESTOP 平时=0(未按下)/按下=1 —— 2026-12-21 曾据"上电日志恒读 LOW"误判为
      //"条件不可达"并加了 G5 板级跳过; 实际是当时只踩了脚踏、没按急停。上电瞬间读 0 即"未按下",
      //属正常态, 不是引脚没配好(见板级 gpio.c 已按输入初始化 PB1)。
      //另保留"脚踏已插入(NC 常闭=1)"作前置: 脚踏线未接/断线时不进流程, 避免悬空误判。
      if((GET_ESTOP_NC == GPIO_PIN_SET) &&    //①急停按下 = 1
         (GET_FSWITCH_NC == GPIO_PIN_SET) &&  //前置: 脚踏已插入(NC 常闭, 插入 = 1)
         (GET_FSWITCH_NO == GPIO_PIN_RESET)){ //②脚踏踩下 = 0
        bootLoadState = BT_STATE_USBHOST_INIT;//进入USB更新APP流程
        printf("Bootloader:ESTOP pressed(%d) + foot switch pressed(%d),GOTO USBHOST INIT\n",
               (int)GET_ESTOP_NC, (int)GET_FSWITCH_NO);
        break;
      }
      if((int32_t)(HAL_GetTick() - overTime) >= 0){//窗口超时未踩
        bootLoadState = BT_STATE_RUN_APP;
        printf("Bootloader:Foot window timeout,GOTO RUN APP\n");
        break;
      }
      break;//继续等待
    }
    case BT_STATE_USBHOST_INIT:{//在USB HOST上挂载FATFS
      if(usbVbusTick == 0){//记录本次VBUS上电时刻(首次进入或断电重启后)
        usbVbusTick = HAL_GetTick();
      }
      if(Appli_state != APPLICATION_READY){//USB设备尚未枚举完成
        if(usbEnumTimeout == 0){//首次进入记录等待截止时间
          usbEnumTimeout = HAL_GetTick() + CONFIG_USB_ENUM_TIMEOUT;
        }
        if((int32_t)(HAL_GetTick() - usbEnumTimeout) >= 0){//枚举超时
          if(usbMountRetry >= CONFIG_USB_MOUNT_RETRY){//重试次数用尽
            printf(TERM_YELLOW_STR "Bootloader:USB enumerate timeout,run app!" TERM_RESET_STR "\n");
            bootLoadState = BT_STATE_RUN_APP;//跳转到APP
          }
          else{//VBUS断电重启,复位U盘后重新枚举
            usbMountRetry++;
            printf(TERM_YELLOW_STR "Bootloader:USB enumerate timeout,power cycle %d/%d!" TERM_RESET_STR "\n", usbMountRetry, CONFIG_USB_MOUNT_RETRY);
            usbPowerCycle();
            usbVbusTick = HAL_GetTick();//U盘重新上电,重新计时
            usbEnumTimeout = HAL_GetTick() + CONFIG_USB_ENUM_TIMEOUT;
          }
        }
        break;//继续等待枚举完成
      }
      usbEnumTimeout = 0;//枚举完成,清除等待标记
      if((int32_t)(HAL_GetTick() - usbVbusTick) < CONFIG_USB_FIRST_MOUNT_DELAY){//U盘介质自检延时
        break;//VBUS上电未满3秒, 等U盘内部闪存控制器自检完成后再首次挂载
      }
      retUsbH = f_mount(&USBH_fatfs, FATFS_ROOT, 0);
      if(retUsbH != FR_OK){//挂载U盘失败
        if(usbMountRetry >= CONFIG_USB_MOUNT_RETRY){//重试次数用尽
          printf("Bootloader:Mount Fatfs errror:%d,run app!\n", retUsbH);
          bootLoadState = BT_STATE_RUN_APP;//跳转到APP
        }
        else{//VBUS断电重启后重试挂载
          usbMountRetry++;
          printf("Bootloader:Mount Fatfs errror:%d,power cycle %d/%d!\n", retUsbH, usbMountRetry, CONFIG_USB_MOUNT_RETRY);
          usbPowerCycle();
          usbVbusTick = HAL_GetTick();//U盘重新上电,重新计时
          usbEnumTimeout = 0;//重新进入枚举等待
        }
      }
      else{//挂载U盘成功
        usbMountRetry = 0;//成功,清零重试计数
        printf(TERM_GREEN_STR "Bootloader:Mount Fatfs sucess!" TERM_RESET_STR "\n");
        bootLoadState = BT_STATE_WAIT_UDISK;
        overTime = HAL_GetTick() + CONFIG_JUMP_DELAY;
      }
      break;
    }
    case BT_STATE_WAIT_UDISK:{//等待USB DISK就绪
      //显示倒计时
      releaseTime0 = (overTime - (int32_t)HAL_GetTick()) / 1000;
      if(releaseTime0 != releaseTime1){
        printf("Bootloader:Wait usb disk init:%d Second!\n", releaseTime0);
        releaseTime1 = releaseTime0;
      }
      if(releaseTime0 <= 1){
        bootLoadState = BT_STATE_READ_CFG;
      }
      break;
    }
    case BT_STATE_READ_CFG:{
      //检查U盘是否存在Flash Down文件
      SET_RED_LED_ON;
      retUsbH = f_open(&CfgFile, CFG_FIRMWARE_FILENAME, FA_OPEN_EXISTING | FA_READ);//读取完成信息文件
      SET_RED_LED_OFF;
      if(retUsbH != FR_OK){//读取失败跳过固件更新直接运行程序
        printf("BootLoader:Open %s fail,ECODE=0x%02XH\n", CFG_FIRMWARE_FILENAME, retUsbH);
        bootLoadState = BT_STATE_RUN_APP;//跳转到更新MCU APP固件
      }
      else{//读取成功检查文件内容
        printf("BootLoader:Open %s sucess,ECODE=0x%02XH\n", CFG_FIRMWARE_FILENAME, retUsbH);
        f_lseek(&CfgFile, 0);//读取指针移动到开头
        SET_RED_LED_ON;
        retUsbH = f_read(&CfgFile, fileBuff, 5, &brByte);
        SET_RED_LED_OFF;
        if((retUsbH != FR_OK) || (brByte < 5)){//读取文件开头4个字节
          bootLoadFailHandler(BT_FAIL_READ_CFG);//读取CFG错误
        }
        if(fileBuff[0] == 'U' && fileBuff[1] == '0' && fileBuff[2] == '1'){//U01 更新 MCU应用
          if(fileBuff[3] == DEVID_L && fileBuff[4] == DEVID_H){//设备匹配
            printf("Bootloader:Start upgrade mcu application!\n");
            bootLoadState = BT_STATE_UPDATE_MCU_APP;
          }
          else{
            bootLoadState = BT_STATE_RUN_APP;
          }
        }
        else if(fileBuff[0] == 'U' && fileBuff[1] == '0' && fileBuff[2] == '2'){//U02 更新 触摸屏
          if(fileBuff[3] == DEVID_L && fileBuff[4] == DEVID_H){//设备匹配
            printf("Bootloader:Start upgrade lcd application!\n");
            bootLoadState = BT_STATE_UPDATE_LCD_APP;
          }
          else{
            bootLoadState = BT_STATE_RUN_APP;
          }
        }
        else if(fileBuff[0] == 'U' && fileBuff[1] == '0' && fileBuff[2] == '3'){//U03 更新 应用&触摸屏
          if(fileBuff[3] == DEVID_L && fileBuff[4] == DEVID_H){//设备匹配
            printf("Bootloader:Start upgrade mcu application & lcd application!\n");
            bootLoadState = BT_STATE_UPDATE_BOTH_APP;
          }
          else{
            printf("Bootloader:Device ID is not mate,run app!\n");
            bootLoadState = BT_STATE_RUN_APP;
          }
        }
        else if(fileBuff[0] == 'U' && fileBuff[1] == '0' && fileBuff[2] == '4'){//U04 更新 EPROM
          if(fileBuff[3] == DEVID_L && fileBuff[4] == DEVID_H){//设备匹配
            printf("Bootloader:Start update eprom!\n");
            bootLoadState = BT_STATE_UPDATE_EPROM;
          }
          else{
            printf("Bootloader:Device ID is not mate,run app!\n");
            bootLoadState = BT_STATE_RUN_APP;
          }
        }
        else if(fileBuff[0] == 'U' && fileBuff[1] == '0' && fileBuff[2] == '5'){//U05 强制更新MCU
          if(fileBuff[3] == DEVID_L && fileBuff[4] == DEVID_H){//设备匹配
            printf("Bootloader:Start force update mcu!\n");
            forceUpdateMcu = 1;
            bootLoadState = BT_STATE_UPDATE_MCU_APP;
          }
          else{
            printf("Bootloader:Device ID is not mate,run app!\n");
            bootLoadState = BT_STATE_RUN_APP;
          }
        }

        else if(fileBuff[0] == 'U' && fileBuff[1] == '0' && fileBuff[2] == '6'){//U06 强制更新LCD
          if(fileBuff[3] == DEVID_L && fileBuff[4] == DEVID_H){//设备匹配
            printf("Bootloader:Start force update lcd!\n");
            forceUpdateLcd = 1;
            bootLoadState = BT_STATE_UPDATE_LCD_APP;
          }
          else{
            printf("Bootloader:Device ID is not mate,run app!\n");
            bootLoadState = BT_STATE_RUN_APP;
          }
        }

        else if(fileBuff[0] == 'U' && fileBuff[1] == '0' && fileBuff[2] == '7'){//U07 强制更新MCU & LCD
          if(fileBuff[3] == DEVID_L && fileBuff[4] == DEVID_H){//设备匹配
            printf("Bootloader:Start force update mcu & lcd!\n");
            forceUpdateMcu = 1;
            forceUpdateLcd = 1;
            bootLoadState = BT_STATE_UPDATE_BOTH_APP;
          }
          else{
            printf("Bootloader:Device ID is not mate,run app!\n");
            bootLoadState = BT_STATE_RUN_APP;
          }
        }
        else if(fileBuff[0] == 'D' && fileBuff[1] == '0' && fileBuff[2] == '1'){//D1 读取EPROM
          if(fileBuff[3] == DEVID_L && fileBuff[4] == DEVID_H){//设备匹配
            printf("Bootloader:Start dump eprom to udisk!\n");
            bootLoadState = BT_STATE_DUMP_EPROM;
          }
          else{
            printf("Bootloader:Device ID is not mate,run app!\n");
            bootLoadState = BT_STATE_RUN_APP;
          }
        }
        else if(fileBuff[0] == 'C' && fileBuff[1] == '0' && fileBuff[2] == '1'){//C1 清除所有
          if(fileBuff[3] == DEVID_L && fileBuff[4] == DEVID_H){//设备匹配
            printf("Bootloader:Start clear flash and eprom!\n");
            bootLoadState = BT_STATE_CLEAT_ALL;
          }
          else{
            printf("Bootloader:Device ID is not mate,run app!\n");
            bootLoadState = BT_STATE_RUN_APP;
          }
        }
        else{//其它无需更新跳转到执行APP
          bootLoadState = BT_STATE_RUN_APP;
        }
        f_close(&CfgFile);
      }
      break;
    }
    case BT_STATE_UPDATE_MCU_APP:{//更新ld_mcu.bin
      crcFlash = getOriginAppCrc();//计算FLASH中APP固件CRC32
      crcUdisk = getNewMcuAppCrc();//计算U盘中MCU APP固件CRC32
      printf("Bootloader:MCU crcFlash:%08XH,crcUdisk:%08XH!\n", crcFlash, crcUdisk);
      if((crcUdisk == crcEpromMcu) && (crcFlash == crcEpromMcu) && (forceUpdateMcu == 0)){//校验码相同跳过更新
        printf("Bootloader:Check mcu app crc same,skip!\n");
        bootLoadState = BT_STATE_RUN_APP;
        break;
      }
      //2026-12-23: 取消升级前备份/失败回滚(见 APP_IMAGE_SPAN 处定案)。失败后 APP 区可能不完整, 断电重启+
      //脚踏窗口内踩住脚踏即可从 U 盘重刷; boot 区不在任何擦除路径内, 不会变砖。
      crcUdisk = updateMcuApp();//擦写新固件, 返回写入内容CRC(内部失败按原故障码停机)
      crcFlash = getOriginAppCrc();//写后整区间校验
      if(crcUdisk != crcFlash){//写入内容与 FLASH 实际内容不一致: 停机, 由人工重刷兜底
        bootLoadFailHandler(BT_FAIL_CHECKSUM_MCU_APP_FLASH);
      }
      crcEpromMcu = crcFlash;//CRC值写入EPROM
      printf(TERM_GREEN_STR "Bootloader:Checksum mcu app sucess." TERM_RESET_STR "\n");
      //口径(AI_RULES 0.8/14.7, 2026-12-13 所有者定案): 升级清除会话数据, 但设备配置区
      //(CONFIG + CFG CRC: 序列号/功率校准/风扇与热管理标定)不得重写、改动、清空。
      //2026-12-23 审计 P3-8: 用 SESSION 而非 ALL —— 只升 MCU 时屏固件没变, 把 LCD FW CRC 清成 0
      //会让下次 U02/U03 误判"屏固件变了"强制重刷一遍屏(60s+, 半刷中断有变砖风险)。
      if(clearEprom(CLEAR_EPROM_SESSION) == 0U){//有失败段: 不得继续报成功并进 RESET(否则下次开机按旧 CRC 判"固件未变")
        bootLoadFailHandler(BT_FAIL_WRITE_EPROM);
      }
      if(clearTreatmentBlock() != HAL_OK){//病历区块二次确认写 0xFF(整片清除后仍校验)
        bootLoadFailHandler(BT_FAIL_CLEAR_TREATMENT);
      }
      if(epromWriteDword(CONFIG_EPROM_MCU_FW_CRC, &crcEpromMcu) != HAL_OK){//CRC 未落盘同样按失败停机
        bootLoadFailHandler(BT_FAIL_WRITE_EPROM);
      }
      printf("Bootloader:Update new crc32 sucess,0x08%XH, session cleared(config kept)\n", crcFlash);
      bootLoadState = BT_STATE_RESET;//更新成功才复位重启
      break;
    }
    case BT_STATE_UPDATE_LCD_APP:{//更新LCD应用程序
      uint32_t crcScan;
      crcUdisk = 0;
      strcpy((char*)fileBuff, "/private");
      //2026-12-23 审计 P1-2: 扫描结果必须核对, 否则 /private 缺失/为空时 crcUdisk 恒为 0,
      //流程会照旧进入 prepareUpdateLcd()(向屏幕发格式化指令)并静默报"升级成功"、把 0 写进 EPROM。
      if((crcLcdFile((char*)fileBuff) != FR_OK) || (crcUdisk == 0U)){
        printf(TERM_YELLOW_STR "Bootloader:Scan /private fail,ECODE=0x%02XH,crcUdisk:0x%08XH\n" TERM_RESET_STR, retUsbH, crcUdisk);
        bootLoadFailHandler(BT_FAIL_READ_LCD_APP);
      }
      crcScan = crcUdisk;//U盘侧文件集合CRC, 上传后再核对一遍
      printf("Bootloader:LCD crcLcd:%08XH,crcUdisk:%08XH!\n", crcEpromLcd, crcUdisk);
      if((crcUdisk == crcEpromLcd) && (forceUpdateLcd == 0)){//校验码相同跳过更新
        printf("Bootloader:Check lcd app crc same,skip!\n");
        bootLoadState = BT_STATE_RUN_APP;
        break;
      }
      prepareUpdateLcd();//LCD远程升级准备

      crcUdisk = 0;
      strcpy((char*)fileBuff, "/private");
      //2026-12-23 审计 P1-2: 上传失败或上传侧CRC与扫描侧不一致 => 不得写CRC报成功
      if((updateLcdFile((char*)fileBuff) != FR_OK) || (crcUdisk == 0U) || (crcUdisk != crcScan)){
        printf(TERM_YELLOW_STR "Bootloader:Upload lcd app fail,ECODE=0x%02XH,crc:%08XH/%08XH\n" TERM_RESET_STR, retUsbH, crcUdisk, crcScan);
        bootLoadFailHandler(BT_FAIL_LCD_DOWNLOAD);
      }

      crcEpromLcd = crcUdisk;//更新EPROM中LCD APP CRC值
      if(clearEprom(CLEAR_EPROM_LCD_FIRMWARE_CRC) == 0U){//清除失败不得继续写 CRC 并报成功
        bootLoadFailHandler(BT_FAIL_WRITE_EPROM);
      }
      if(epromWriteDword(CONFIG_EPROM_LCD_FW_CRC, &crcEpromLcd) != HAL_OK){//CRC 未落盘按失败停机
        bootLoadFailHandler(BT_FAIL_WRITE_EPROM);
      }
      printf("Bootloader:Update lcd app new crc32 sucess,wait 60s lcd upgrade done\n");
      //等待 LCD FLASH写入完成后重启
      //重启HMI
      dp_display_text_num(cmdResetHmiOp, strlen((char*)cmdResetHmiOp));
      softDelayMs(5000);softDelayMs(5000);softDelayMs(5000);softDelayMs(5000);softDelayMs(5000);
      bootLoadState = BT_STATE_RESET;//更新APP
      break;
    }
    case BT_STATE_UPDATE_BOTH_APP:{//更新全部应用程序
      uint32_t crcScan;
      uint8_t mcuWritten = 0U;//2026-12-23 审计 P3-9: 本会话是否真的擦写过 MCU APP
      //2026-12-23 审计 P1-2: MCU 段一旦开始擦写就无法回退, LCD 文件集合必须在动 Flash 之前先扫一遍:
      // /private 缺失或为空时直接停机, 不把机器停在"MCU 已升级、屏幕待升级"的中间态。
      crcUdisk = 0;
      strcpy((char*)fileBuff, "/private");
      if((crcLcdFile((char*)fileBuff) != FR_OK) || (crcUdisk == 0U)){
        printf(TERM_YELLOW_STR "Bootloader:Scan /private fail,ECODE=0x%02XH,crcUdisk:0x%08XH\n" TERM_RESET_STR, retUsbH, crcUdisk);
        bootLoadFailHandler(BT_FAIL_READ_LCD_APP);
      }
      crcScan = crcUdisk;//U盘侧文件集合CRC, 上传后再核对一遍
      //MCU 更新
      crcFlash = getOriginAppCrc();//计算FLASH中APP固件CRC32
      crcUdisk = getNewMcuAppCrc();//计算U盘中MCU APP固件CRC32
      printf("Bootloader:MCU crcFlash:%08XH,crcUdisk:%08XH,crcEprom:%08XH\n", crcFlash, crcUdisk, crcEpromMcu);
      if((crcUdisk == crcEpromMcu) && (crcFlash == crcEpromMcu) && (forceUpdateMcu == 0)){//校验码相同跳过更新
        printf("Bootloader:Check mcu app crc same,skip!\n");
      }
      else{//从U盘更新固件
        //2026-12-23: 取消升级前备份/失败回滚(见 APP_IMAGE_SPAN 处定案), 失败由人工重刷兜底
        crcUdisk = updateMcuApp();
        crcFlash = getOriginAppCrc();//写后整区间校验
        if(crcUdisk != crcFlash){
          bootLoadFailHandler(BT_FAIL_CHECKSUM_MCU_APP_FLASH);
        }
        crcEpromMcu = crcFlash;//CRC值写入EPROM
        mcuWritten = 1U;//本会话已擦写 MCU APP, LCD 段若跳过也不得直接跳 APP
        printf(TERM_GREEN_STR "Bootloader:Check mcu app sucess." TERM_RESET_STR "\n");
        //口径(AI_RULES 0.8/14.7, 2026-12-13 所有者定案): 升级清除会话数据, 但设备配置区
        //(CONFIG + CFG CRC: 序列号/功率校准/风扇与热管理标定)不得重写、改动、清空。
        //2026-12-23 审计 P3-8: 同 U01, 保留 MCU/LCD FW CRC 两条簿记, 只清会话/病历区
        if(clearEprom(CLEAR_EPROM_SESSION) == 0U){//有失败段: 不得继续报成功并进 RESET
          bootLoadFailHandler(BT_FAIL_WRITE_EPROM);
        }
        if(clearTreatmentBlock() != HAL_OK){//病历区块二次确认写 0xFF(整片清除后仍校验)
          bootLoadFailHandler(BT_FAIL_CLEAR_TREATMENT);
        }
        if(epromWriteDword(CONFIG_EPROM_MCU_FW_CRC, &crcEpromMcu) != HAL_OK){//CRC 未落盘按失败停机
          bootLoadFailHandler(BT_FAIL_WRITE_EPROM);
        }
        printf("Bootloader:Update mcu app new crc32 sucess, session cleared(config kept).\n");
      }

      //LCD 更新
      printf("Bootloader:LCD crcLcd:%08XH,crcUdisk:%08XH!\n", crcEpromLcd, crcScan);
      if((crcScan == crcEpromLcd) && (forceUpdateLcd == 0)){//校验码相同跳过更新
        printf("Bootloader:Check lcd app crc same,skip!\n");
        //2026-12-23 审计 P3-9(所有者口径): 只有"本会话什么都没写"的纯跳过才直接进 APP ——
        //客户踩住脚踏忘了松、固件本来就是最新时, 自动跳过并正常起机是期望行为, 不得改成死等。
        //若本会话刚擦写过 MCU APP, 必须 RESET 重跑, 否则新固件会带着 boot 的时钟/USB/串口/风扇状态启动。
        bootLoadState = (mcuWritten != 0U) ? BT_STATE_RESET : BT_STATE_RUN_APP;
        break;
      }
      prepareUpdateLcd();//LCD远程升级准备

      crcUdisk = 0;
      strcpy((char*)fileBuff, "/private");
      //2026-12-23 审计 P1-2: 上传失败或上传侧CRC与扫描侧不一致 => 不得写CRC报成功
      if((updateLcdFile((char*)fileBuff) != FR_OK) || (crcUdisk == 0U) || (crcUdisk != crcScan)){
        printf(TERM_YELLOW_STR "Bootloader:Upload lcd app fail,ECODE=0x%02XH,crc:%08XH/%08XH\n" TERM_RESET_STR, retUsbH, crcUdisk, crcScan);
        bootLoadFailHandler(BT_FAIL_LCD_DOWNLOAD);
      }

      crcEpromLcd = crcUdisk;//更新EPROM中LCD APP CRC值
      if(clearEprom(CLEAR_EPROM_LCD_FIRMWARE_CRC) == 0U){//清除失败不得继续写 CRC 并报成功
        bootLoadFailHandler(BT_FAIL_WRITE_EPROM);
      }
      if(epromWriteDword(CONFIG_EPROM_LCD_FW_CRC, &crcEpromLcd) != HAL_OK){//CRC 未落盘按失败停机
        bootLoadFailHandler(BT_FAIL_WRITE_EPROM);
      }
      printf("Bootloader:Update lcd app new crc32 sucess,wait 60s lcd upgrade done\n");
      //等待 LCD FLASH写入完成后重启
      //重启HMI
      dp_display_text_num(cmdResetHmiOp, strlen((char*)cmdResetHmiOp));
      softDelayMs(5000);softDelayMs(5000);softDelayMs(5000);softDelayMs(5000);
      bootLoadState = BT_STATE_RESET;//更新APP
      break;
    }
    case BT_STATE_UPDATE_EPROM:{//U04 更新EPROM: UDISK(/leprom.bin)->EPROM
      uint32_t epromAddr = 0;
      uint16_t bytesread;//实际读取字节数
      retUsbH = f_open(&LepromFile, LOAD_EPROM_FILENAME, FA_OPEN_EXISTING | FA_READ);
      if(retUsbH != FR_OK){//打开恢复文件失败
        bootLoadFailHandler(BT_FAIL_READ_EPROM_BIN);
      }
      printf("Bootloader:Restore eprom from %s.\n", LOAD_EPROM_FILENAME);
      while(1){
        retUsbH = f_read(&LepromFile, RAM_Buf, BUFFER_SIZE, (void*)&bytesread);
        if(retUsbH != FR_OK){//读取失败
          bootLoadFailHandler(BT_FAIL_READ_EPROM_BIN);
        }
        if(bytesread == 0){//文件读完成
          break;
        }
        if((epromAddr + bytesread) > CONFIG_EPROM_SIZE){//文件超过EPROM容量
          bootLoadFailHandler(BT_FAIL_WRITE_EPROM);
        }
        if(epromWrite(epromAddr, RAM_Buf, bytesread) != HAL_OK){//写入EPROM失败
          bootLoadFailHandler(BT_FAIL_WRITE_EPROM);
        }
        epromAddr += bytesread;
        if(bytesread < BUFFER_SIZE){//最后一块
          break;
        }
      }
      f_close(&LepromFile);
      printf("Bootloader:Restore eprom sucess,size=%lu.\n", (unsigned long)epromAddr);
      bootLoadFailHandler(BT_DONE_UPDATE_EPROM);
      break;
    }
    case BT_STATE_DUMP_EPROM:{//D01 导出EPROM: EPROM->UDISK(/seprom.bin)
      uint32_t epromAddr = 0;
      uint16_t dumpLen;
      retUsbH = f_open(&SepromFile, SAVE_EPROM_FILENAME, FA_CREATE_ALWAYS | FA_WRITE);
      if(retUsbH != FR_OK){//创建导出文件失败
        bootLoadFailHandler(BT_FAIL_WRITE_EPROM_BIN);
      }
      printf("Bootloader:Dump eprom to %s.\n", SAVE_EPROM_FILENAME);
      while(epromAddr < CONFIG_EPROM_SIZE){
        dumpLen = (uint16_t)((CONFIG_EPROM_SIZE - epromAddr) > BUFFER_SIZE ? BUFFER_SIZE : (CONFIG_EPROM_SIZE - epromAddr));
        if(epromRead(epromAddr, RAM_Buf, dumpLen) != HAL_OK){//读取EPROM失败
          bootLoadFailHandler(BT_FAIL_READ_EPROM);
        }
        retUsbH = f_write(&SepromFile, RAM_Buf, dumpLen, (void*)&brByte);
        if((retUsbH != FR_OK) || (brByte != dumpLen)){//写入U盘失败或短写(盘满): 不得当作已导出
          bootLoadFailHandler(BT_FAIL_WRITE_EPROM_BIN);
        }
        epromAddr += dumpLen;
      }
      //2026-12-23 审计 P3-12: f_close 负责把 FAT 缓冲回写, 失败即文件被截断; 不判返回值会照旧打印成功,
      //工程人员拿截断的 /seprom.bin 去恢复另一台机器 = 直接把配置区写坏
      retUsbH = f_close(&SepromFile);
      if(retUsbH != FR_OK){
        printf(TERM_YELLOW_STR "Bootloader:Dump eprom close fail,ECODE=0x%02XH\n" TERM_RESET_STR, retUsbH);
        bootLoadFailHandler(BT_FAIL_WRITE_EPROM_BIN);
      }
      printf("Bootloader:Dump eprom sucess,size=%lu.\n", (unsigned long)epromAddr);
      bootLoadFailHandler(BT_DONE_DUMP_EPROM);
      break;
    }
    case BT_STATE_CLEAT_ALL:{//清除FLASH和EPROM会话数据(设备配置区按 AI_RULES 0.8 保留)
      clearFlash();
      clearEprom(CLEAR_EPROM_ALL);
      bootLoadFailHandler(BT_DONE_CLEAR_ALL);
      break;
    }
    case BT_STATE_RESET:{//复位
      printf("Bootloader:System Reset\n");
      __set_FAULTMASK(1);
      NVIC_SystemReset();//软件复位
      break;
    }
    case BT_STATE_RUN_APP:{//运行应用程序
      uint32_t i;
      HAL_FLASH_Lock();//锁定FLASH
      //检查向量表: 测试用户代码是否从 APPLICATION_FLASH_START_ADDRESS 开始
      if((((*(__IO uint32_t *) APPLICATION_FLASH_START_ADDRESS) & 0xFF000000) == 0x20000000) || (((*(__IO uint32_t *) APPLICATION_FLASH_START_ADDRESS) & 0xFF000000) == 0x10000000)){
        //跳转到用户应用
        printf("Bootloader:Jump application address.\n");
        JumpAddress = *(__IO uint32_t *) (APPLICATION_FLASH_START_ADDRESS + 4);
        //2026-12-23 审计 P1-3: 复位向量必须落在 APP 区内且为 Thumb 地址, 否则跳进去必然挂死(无指示, 只能断电重启)
        if(appImageVectorValid(*(__IO uint32_t *) APPLICATION_FLASH_START_ADDRESS, JumpAddress) == FALSE){
          bootLoadFailHandler(BT_FAIL_VECTOR_TABLE_INVALID);
        }
        printf("Bootloader:Jump Address:0x%X\n", JumpAddress);
        Jump_To_Application = (pFunction) JumpAddress;
        //初始化用户应用栈指针
        printf("Bootloader:Stack Pointer:0x%X\n", *(__IO uint32_t *) APPLICATION_FLASH_START_ADDRESS);
        printf("\n\n\n\r\r\r");
        SET_RED_LED_OFF;
        SET_GREEN_LED_OFF;
        SET_BLUE_LED_OFF;
        //跳转前彻底复位系统状态, 避免bootloader残留影响APP重新配置外设:
        //症状: APP再配置TIM/中断/USB等外设偶发失败.
        //根因: bootloader开过的外设时钟/计数/中断使能/pending/OTG host模式残留.
        __disable_irq();//复位过程不允许中断
        HAL_RCC_DeInit();//复位时钟树到复位默认(HSI), 并关闭所有外设时钟
        HAL_DeInit();//强制复位全部外设(清TIM/SPI/USART/ADC/USB OTG等残留状态)
#if defined(STM32F1xx)
        //F1差异: HAL_DeInit仅复位APB1/APB2外设, 常规F1(F103等)无AHB总线
        //复位位(DMA挂在AHB, 不在复位范围) -> 软件复位清除残留:
        //清全部中断标志(IFCR写1清0) + 关全部通道(CCR清EN与配置),
        //避免APP重新配置DMA时受bootloader残留DMA状态影响
        DMA1->IFCR = 0xFFFFFFFFUL;
        DMA1_Channel1->CCR = 0;
        DMA1_Channel2->CCR = 0;
        DMA1_Channel3->CCR = 0;
        DMA1_Channel4->CCR = 0;
        DMA1_Channel5->CCR = 0;
        DMA1_Channel6->CCR = 0;
        DMA1_Channel7->CCR = 0;
  #if defined(DMA2)
        DMA2->IFCR = 0xFFFFFFFFUL;
        DMA2_Channel1->CCR = 0;
        DMA2_Channel2->CCR = 0;
        DMA2_Channel3->CCR = 0;
        DMA2_Channel4->CCR = 0;
        DMA2_Channel5->CCR = 0;
  #endif
#endif
        SysTick->CTRL = 0;//停SysTick(老HAL的HAL_DeInit不处理)
        SysTick->LOAD = 0;
        SysTick->VAL = 0;
        for(i = 0; i < 8; i++){//全量清空NVIC: 禁用所有IRQ+清所有pending
          NVIC->ICER[i] = 0xFFFFFFFFUL;
          NVIC->ICPR[i] = 0xFFFFFFFFUL;
        }
        __enable_irq();//恢复PRIMASK=0, 让APP从开中断状态启动自行管理
        //MSP切换放到跳转前最后一步(修复: 原来提前到打印Jump地址处,
        //之后的HAL_RCC_DeInit()/HAL_DeInit()/printf()都跑在APP的栈上,
        //APP栈指针一旦异常就会在跳转前跑飞, 且现场表现为"灯已全灭"极难定位)
        __set_MSP(*(__IO uint32_t *) APPLICATION_FLASH_START_ADDRESS);
        Jump_To_Application();
      }
      bootLoadFailHandler(BT_FAIL_VECTOR_TABLE_INVALID);
    }
    default:break;
  }
}

static void bootLoadFailHandler(uint8_t ftype){//引导错误程序
  MX_DriverVbusFS(FALSE);//关闭USB VBUS
  //错误处理统一置红色: 后续 FailHandler 输出均为红色, morseCodeDiag 不返回无需复位
  printf(TERM_RED_STR "Bootloader:SYS_ERR_LED->On!\n");
  SET_RED_LED_ON;
  SET_GREEN_LED_OFF;
  SET_BLUE_LED_OFF;
  switch(ftype){
    case BT_FAIL_READ_CFG:{//从U盘读取CFG失败
      printf("Bootloader:FailHandler,Read config file fail!.\n");
      morseCodeDiag(ftype);
      break;
    }
    case BT_FAIL_READ_LMCU_APP:{//从U盘读取MCU APP失败
      printf("Bootloader:FailHandler,Read mcu firmware fail!.\n");
      morseCodeDiag(ftype);
      break;
    }
    case BT_FAIL_READ_LCD_APP:{//从U盘读取LCD APP失败
      printf("Bootloader:FailHandler,Read lcd firmware fail!.\n");
      morseCodeDiag(ftype);
      break;
    }
    case BT_FAIL_ERASE_MCU_APP:{//擦除MCU APP FLASH区域失败
      printf("Bootloader:FailHandler,Erase mcu application fail\n");
      morseCodeDiag(ftype);
      break;
    }
    case BT_FAIL_READ_EPROM_BIN:{
      printf("Bootloader:FailHandler,Read eprom file fail!\n");
      morseCodeDiag(ftype);
      break;
    }
    case BT_FAIL_WRITE_EPROM_BIN:{
      printf("Bootloader:FailHandler,Write eprom file fail!\n");
      morseCodeDiag(ftype);
      break;
    }
    case BT_FAIL_READ_EPROM:{//读取EPROM失败
      printf("Bootloader:FailHandler,Read eprom fail!\n");
      morseCodeDiag(ftype);
      break;
    }
    case BT_FAIL_WRITE_EPROM:{//写入EPROM失败
      printf("Bootloader:FailHandler,Write eprom fail!\n");
      morseCodeDiag(ftype);
      break;
    }
    case BT_FAIL_LMCU_APP_CHECK:{//lmcu.bin 尺寸/向量表检查错误
      printf("Bootloader:FailHandler,%s size or vector table is invalid!\n", LMCU_FIRMWARE_FILENAME);
      morseCodeDiag(ftype);
      break;
    }
    case BT_FAIL_LMCU_BOT_CHECK:{//ld_bot.bin 检查错误
      printf("Bootloader:FailHandler,%s size is invalid!\n", BOOTLOAD_FILENAME);
      morseCodeDiag(ftype);
      break;
    }
    case BT_FAIL_LCD_APP_CHECK:{//llcd.bin 检查错误
      printf("Bootloader:FailHandler,%s size is invalid!\n", LLCD_FIRMWARE_FILENAME);
      morseCodeDiag(ftype);
      break;
    }
    case BT_FAIL_CHECKSUM_MCU_APP_FLASH:{//校验 lmcu.bin 错误
      printf("Bootloader:FailHandler,Verify %s fail!.\n", LMCU_FIRMWARE_FILENAME);
      morseCodeDiag(ftype);
      break;
    }
    case BT_FAIL_WRITE_MCU_APP_FLASH:{//写mcu app flash错误
      printf("Bootloader:FailHandler,Write %s to flash fail!.\n", LMCU_FIRMWARE_FILENAME);
      morseCodeDiag(ftype);
      break;
    }
    case BT_FAIL_LCD_NOT_RESPOND:{//LCD 串口无响应或错误
      printf("Bootloader:FailHandler,LCD is not responsed!.\n");
      morseCodeDiag(ftype);
      break;
    }
    case BT_FAIL_LCD_DOWNLOAD:{//LCD 命令无响应
      printf("Bootloader:FailHandler,LCD download fail!.\n");
      morseCodeDiag(ftype);
      break;
    }
    case BT_FAIL_LCD_RESPOND_ERROR:{//LCD 响应错误
      printf("Bootloader:FailHandler,LCD respond error!.\n");
      morseCodeDiag(ftype);
      break;
    }
    case BT_FAIL_VECTOR_TABLE_INVALID:{//APP无效向量表
      printf("Bootloader:FailHandler,App vector table invalid.\n");
      morseCodeDiag(ftype);
      break;
    }
    case BT_FAIL_CHECK_BLANK:{//FLASH 查空错误
      printf("Bootloader:FailHandler,Flash is not blank!.\n");
      morseCodeDiag(ftype);
      break;
    }
    case BT_FAIL_CLEAR_TREATMENT:{//清除病历/治疗记录区失败
      printf("Bootloader:FailHandler,Clear treatment records fail!.\n");
      morseCodeDiag(ftype);
      break;
    }
    case BT_DONE_CLEAR_ALL:{
      printf("Bootloader:DoneHandler,Flash and Eprom easer done!.\n");
      morseCodeDiag(ftype);
      break;
    }
    case BT_DONE_UPDATE_EPROM:{
      printf("Bootloader:DoneHandler,Update eprom form udisk done!.\n");
      morseCodeDiag(ftype);
      break;
    }
    case BT_DONE_DUMP_EPROM:{
      printf("Bootloader:DoneHandler,Dump eprom to udisk done!\n");
      morseCodeDiag(ftype);
      break;
    }
    case BT_DONE_FIRMWARE_UPDATE:{
      printf("Bootloader:DoneHandler, Update Firmware done!\n");
      morseCodeDiag(ftype);
      break;
    }
    default:{
      printf("Bootloader:DoneHandler,unknown error!\n");
      break;
    }
  }
}
static uint32_t getAppFlashSize(void){//应用区实际可用容量(按芯片实际Flash容量动态计算)
  //= 芯片Flash末尾 - 应用区起点 + 1; 兼容F1小容量(32K/64K等)与F4全系列,
  //避免按编译期1MB分区宏APPLICATION_FLASH_SIZE在小容量芯片上超界读/写
  return ((uint32_t)cpuGetFlashSize() * 1024UL) - (APPLICATION_FLASH_START_ADDRESS - 0x08000000UL);
}
// 2026-12-23 审计 P2-6: APP 镜像/CRC 域的**唯一口径**。原来 getOriginAppCrc 用编译期宏算 983039B,
// 而擦除(FLASH_If_EraseApplication)与查空(checkBlank)用 getAppFlashSize()(芯片实测): 在 512KB 等小容量
// 器件上 CRC 会读到芯片 Flash 之外 → 硬故障。这里统一成 min(编译期分区上界, 芯片实测容量-1), 三处同源。
// 1MB 器件: getAppFlashSize()=983040 → 983039, 与本宏相等, 行为与历史完全一致。
static uint32_t appImageSpan(void){
  uint32_t spanChip = getAppFlashSize() - 1UL;//[START, 芯片Flash末] 字节数(END 字节仍不在 CRC 域内)
  uint32_t spanPart = (uint32_t)APP_IMAGE_SPAN;//编译期分区上界
  return (spanChip < spanPart) ? spanChip : spanPart;
}
// ----------------------------------------------------------------------------
// 2026-12-23 审计 P1-1: 擦写前的镜像有效性门(向量表)。
// 写后 CRC 只能证明"写进去的和读出来的一致", 无法证明镜像本身完整:
// 截断/损坏的 ld_mcu.bin 会自洽通过校验并被写入, 随后跳进不完整 APP → HardFault 挂死(无任何指示)。
// APP 区头 8 字节必须是合法向量表: SP 指向 SRAM/CCM, 复位向量落在 APP 区内且最低位为 1(Cortex-M Thumb)。
static uint8_t appImageVectorValid(uint32_t spValue, uint32_t resetVector){
  if(((spValue & 0xFF000000UL) != 0x20000000UL) && ((spValue & 0xFF000000UL) != 0x10000000UL)){
    return FALSE;//SP 不在 SRAM(0x2000xxxx)或 CCM(0x1000xxxx)
  }
  if((resetVector & 1UL) == 0UL){
    return FALSE;//复位向量必须是最低位的 Thumb 地址
  }
  if((resetVector < (APPLICATION_FLASH_START_ADDRESS + 8UL)) || (resetVector >= APPLICATION_FLASH_END_ADDRESS)){
    return FALSE;//复位向量必须落在 APP 区 [START+8,END) 内
  }
  return TRUE;
}
static uint8_t checkMcuImageHeader(void){//调用前 McuFile 必须已打开; 读完把读指针复位到 0
  uint32_t header[2];
  uint32_t brHeader = 0;
  if(f_size(&McuFile) < 8UL){//不足一个向量表长度
    return FALSE;
  }
  if(f_lseek(&McuFile, 0) != FR_OK){
    return FALSE;
  }
  if((f_read(&McuFile, header, 8, (void*)&brHeader) != FR_OK) || (brHeader != 8UL)){
    return FALSE;
  }
  if(f_lseek(&McuFile, 0) != FR_OK){//复位读指针, 后续 CRC/写入从头开始
    return FALSE;
  }
  return appImageVectorValid(header[0], header[1]);
}
static void clearFlash(void){//清除MCU FLASH
  HAL_FLASH_Unlock();
  __HAL_FLASH_CLEAR_FLAG(FLASH_IF_ALL_CLEAR_FLAGS);
  if(FLASH_If_EraseApplication() != 0x00){//擦除APP FLASH区域失败
    bootLoadFailHandler(BT_FAIL_ERASE_MCU_APP);
  }
  if(checkBlank(APPLICATION_FLASH_START_ADDRESS, getAppFlashSize()) == false){//擦除后仍有非0xFF字节, 查空失败
    bootLoadFailHandler(BT_FAIL_CHECK_BLANK);
  }
}
static uint32_t getNewMcuAppCrc(void){//获取待更新MCU APP CRC32
  uint32_t crc32;
  uint8_t readflag = TRUE;
  uint16_t bytesread;//实际文件读取字节数
  uint32_t realTotal = 0;//实读字节累计(=文件长度), 尾部 0xFF 填充按它算
  retUsbH = f_open(&McuFile, LMCU_FIRMWARE_FILENAME, FA_OPEN_EXISTING | FA_READ);
  if(retUsbH != FR_OK){//读取失败
    bootLoadFailHandler(BT_FAIL_READ_LMCU_APP);
  }
  if(f_size(&McuFile) > appImageSpan()){//镜像长度超过 CRC 域: 尾部字节落在域外, 写后必然'B', 直接拒绝
    bootLoadFailHandler(BT_FAIL_LMCU_APP_CHECK);
  }
  if(checkMcuImageHeader() == FALSE){//镜像头不是合法向量表(截断/损坏/非APP镜像): 尚未擦写, 直接拒绝
    bootLoadFailHandler(BT_FAIL_LMCU_APP_CHECK);
  }
  crc32 = CRC32_SW_INIT;//纯软件CRC: 初值由本函数自己持有, 不使用任何全局CRC状态
  while(readflag){
    SET_RED_LED_ON;
    //从所选文件读取 BUFFER_SIZE 字节
    retUsbH = f_read(&McuFile, RAM_Buf, BUFFER_SIZE, (void*)&bytesread);
    if(retUsbH != FR_OK){//U盘读取失败, 避免用残留缓冲算CRC/写Flash
      bootLoadFailHandler(BT_FAIL_READ_LMCU_APP);
    }
    SET_RED_LED_OFF;
    //临时变量
    TmpReadSize = bytesread;
    //读取数据小于 BUFFER_SIZE
    if(TmpReadSize < BUFFER_SIZE){
      readflag = FALSE;
    }
    //CRC 只累加实读字节: 域恒为 [START,START+appImageSpan()) 字节, 与 getOriginAppCrc 逐字节一致
    crc32 = crc32SwUpdate(crc32, RAM_Buf, bytesread);//把上一块的结果传进来继续累加
    realTotal += bytesread;
  }
  if(realTotal < appImageSpan()){//未编程区域按 0xFF 参与 CRC, 补齐到固定域尾
    crc32 = crc32SwUpdateFill(crc32, 0xFF, (uint32_t)(appImageSpan() - realTotal));
  }
  f_close(&McuFile);

  return crc32;
}
static uint32_t getNewLcdAppCrc(char* filePath){//获取待更新LCD APP CRC32
  uint32_t crc32;
  uint8_t readflag = TRUE;
  uint16_t bytesread;//实际文件读取字节数
  SET_RED_LED_ON;
  retUsbH = f_open(&LcdFile, filePath, FA_OPEN_EXISTING | FA_READ);
  SET_RED_LED_OFF;
  if(retUsbH != FR_OK){//读取失败
    bootLoadFailHandler(BT_FAIL_READ_LCD_APP);
  }
  f_lseek(&LcdFile, 0);//读取指针移动到开头
  LastPGAddress = APPLICATION_FLASH_START_ADDRESS;//重置写入地址起点，避免残留值污染后续MCU CRC计算
  crc32 = CRC32_SW_INIT;//纯软件CRC: 初值由本函数自己持有
  while(readflag){
    //从所选文件读取 BUFFER_SIZE 字节
    SET_RED_LED_ON;
    retUsbH = f_read(&LcdFile, RAM_Buf, BUFFER_SIZE, (void*)&bytesread);
    if(retUsbH != FR_OK){//U盘读取失败
      bootLoadFailHandler(BT_FAIL_READ_LCD_APP);
    }
    SET_RED_LED_OFF;
    crc32 = crc32SwUpdate(crc32, RAM_Buf, bytesread);//把上一块的结果传进来继续累加
    TmpReadSize = bytesread;
    if(TmpReadSize < BUFFER_SIZE){
      readflag = FALSE;
    }
    LastPGAddress += TmpReadSize;
  }
  f_close(&LcdFile);
  return crc32;
}
static uint32_t updateMcuApp(void){//更新MCU APP(擦写 ld_mcu.bin), 返回写入内容CRC32
  uint32_t crc32;
  uint32_t programcounter = 0x00;
  uint8_t readflag = TRUE;
  uint32_t bytesread;//实际文件读取字节数
  uint32_t realTotal = 0;//实读字节累计(=文件长度), 尾部 0xFF 填充按它算
  retUsbH = f_open(&McuFile, LMCU_FIRMWARE_FILENAME, FA_OPEN_EXISTING | FA_READ);
  if(retUsbH != FR_OK){//读取失败(尚未擦写FLASH, 原APP完好)
    bootLoadFailHandler(BT_FAIL_READ_LMCU_APP);
  }
  printf("Bootloader:Open %s sucess,ECODE=0x%02XH.\n", LMCU_FIRMWARE_FILENAME, retUsbH);
  if(f_size(&McuFile) > appImageSpan()){//镜像长度超过 CRC 域: 尾部字节落在域外, 写后必然'B'; 尚未擦写, 直接拒绝
    bootLoadFailHandler(BT_FAIL_LMCU_APP_CHECK);
  }
  if(checkMcuImageHeader() == FALSE){//镜像头不是合法向量表(截断/损坏/非APP镜像): 尚未擦写, 原APP完好, 直接拒绝
    bootLoadFailHandler(BT_FAIL_LMCU_APP_CHECK);
  }
  HAL_FLASH_Unlock();
  softDelayMs(1000);
  __HAL_FLASH_CLEAR_FLAG(FLASH_IF_ALL_CLEAR_FLAGS);
  if(FLASH_If_EraseApplication() != 0x00){//擦除APP FLASH区域失败(此后 APP 区不完整, 由人工重刷兜底)
    bootLoadFailHandler(BT_FAIL_ERASE_MCU_APP);
  }
  softDelayMs(1000);
  if(checkBlank(APPLICATION_FLASH_START_ADDRESS, getAppFlashSize()) == false){//擦除后仍有非0xFF字节, 查空失败
    bootLoadFailHandler(BT_FAIL_CHECK_BLANK);
  }
  softDelayMs(1000);
  printf("Bootloader:Erase mcu application sucess.\n");
  RamAddress = (uint32_t)&RAM_Buf;//获取RAM缓存区地址
  //擦除地址初始化
  LastPGAddress = APPLICATION_FLASH_START_ADDRESS;
  crc32 = CRC32_SW_INIT;//纯软件CRC: 初值由本函数自己持有
  while(readflag){
    SET_RED_LED_ON;
    //从所选文件读取 BUFFER_SIZE 字节
    retUsbH = f_read(&McuFile, RAM_Buf, BUFFER_SIZE, (void*)&bytesread);
    if(retUsbH != FR_OK){//U盘读取失败, 避免用残留缓冲算CRC/写Flash
      f_close(&McuFile);
      bootLoadFailHandler(BT_FAIL_READ_LMCU_APP);//APP 区已擦除, 由人工重刷兜底
    }
    SET_RED_LED_OFF;
    TmpReadSize = bytesread;
    if(TmpReadSize < BUFFER_SIZE){
      readflag = FALSE;
    }
    //CRC 只累加实读字节: 域恒为 [START,START+appImageSpan()) 字节, 与 getOriginAppCrc 逐字节一致
    crc32 = crc32SwUpdate(crc32, RAM_Buf, bytesread);//把上一块的结果传进来继续累加
    realTotal += bytesread;
    if((TmpReadSize & 3U) != 0U){//末块非 4 字节对齐: 尾部按 0xFF 补齐仅供整字写 Flash, 不进 CRC(补的值本就是 0xFF)
      uint32_t padLen = 4U - (TmpReadSize & 3U);
      memset(&RAM_Buf[TmpReadSize], 0xFF, padLen);
      TmpReadSize += padLen;
    }
    //写Flash
    for(programcounter = 0; programcounter < TmpReadSize; programcounter += 4){
      //向Flash写入一个字
      if(FLASH_If_Write((LastPGAddress + programcounter), *(uint32_t *) (RamAddress + programcounter)) != 0x00){
        f_close(&McuFile);
        bootLoadFailHandler(BT_FAIL_WRITE_MCU_APP_FLASH);//写入FLASH错误: APP 区不完整, 由人工重刷兜底
      }
    }
    //更新最后编程地址
    LastPGAddress += TmpReadSize;
  }
  if(realTotal < appImageSpan()){//未编程区域按 0xFF 参与 CRC, 补齐到固定域尾
    crc32 = crc32SwUpdateFill(crc32, 0xFF, (uint32_t)(appImageSpan() - realTotal));
  }
  HAL_FLASH_Lock();
  softDelayMs(1000);
  printf("Bootloader:Write mcu app finish.\n");
  f_close(&McuFile);
  return crc32;
}
// ----------------------------------------------------------------------------
static void prepareUpdateLcd(void){//LCD远程升级准备
  memset(gddcRxBuf, 0x0, sizeof(gddcRxBuf));
  dp_display_text_num(cmdShakeHandOp, strlen((char*)cmdShakeHandOp));
  HAL_UART_Receive(&CONFIG_GDDC_UART, gddcRxBuf, 6, 1000);//查询串口接收数据 超时1000
  if(cmpByte(gddcRxBuf, cmdShakeHandRespondOp, sizeof(cmdShakeHandRespondOp))){
    printf("Bootloader:DoneHandler,lcd shake hand respond!\n");
  }
  dp_display_text_num(cmdResetOp, strlen((char*)cmdResetOp));//切换成大彩指令集
  softDelayMs(10);
  dp_display_text_num(cmdFormatOp, strlen((char*)cmdFormatOp));//格式化文件系统
  softDelayMs(3000);
}
static uint32_t updateLcdApp(char* filePath){//更新LCD APP单个文件
  UART_HandleTypeDef *puart;
  HAL_StatusTypeDef uRet;
  uint32_t crc32, i;
  uint8_t signName;
  uint8_t cmdResponse[] = {0xEE,0xFB,0x01,0xFF,0xFC,0xFF,0xFF};//屏幕答应
  uint32_t bufIndex;
  uint32_t fileSize;//文件大小
  uint32_t blockSize = 2048;//需要读取的数据包大小
  uint32_t transferByte;//读取字节数
  uint32_t actualByte;//实际读取的字节数
  uint32_t fileIndex;
  uint16_t checkSum;//校验码
  uint8_t lcdRetry;//错误重复次数
  char* fileCmdPath;
  puart = &CONFIG_GDDC_UART;
  retUsbH = f_open(&LcdFile, filePath, FA_OPEN_EXISTING | FA_READ);
  if(retUsbH != FR_OK){//读取失败
    bootLoadFailHandler(BT_FAIL_READ_LCD_APP);
  }
  f_lseek(&LcdFile, 0);//读取指针移动到开头
  printf("Bootloader:Open %s sucess,ECODE=0x%02XH.\n", filePath, retUsbH);
  fileSize = f_size(&LcdFile);
  gddcTxBuf[0] = 0xEE;
  gddcTxBuf[1] = 0xFB;
  //下载包大小
  gddcTxBuf[2] = ((blockSize + 4) >> 8) & 0xFF;
  gddcTxBuf[3] = ((blockSize + 4) >> 0) & 0xFF;
  //波特率不改变
  gddcTxBuf[4] = 0;
  gddcTxBuf[5] = 0;
  //文件大小
  gddcTxBuf[6] = (fileSize >> 24) & 0xff;
  gddcTxBuf[7] = (fileSize >> 16) & 0xff;
  gddcTxBuf[8] = (fileSize >>  8) & 0xff;
  gddcTxBuf[9] = (fileSize) & 0xff;
  //文件名
  gddcTxBuf[10] = 0x33;
  gddcTxBuf[11] = 0x3A;
  //下载命令中的路径从实际路径的第一个'/'开始，忽略'private'
  //例: 实际路径为 private/bin/image.bin
  //命令中的路径为 3:/bin/image.bin
  fileCmdPath = strchr((filePath + 1),'/');
  for(i = 0; i < strlen(fileCmdPath); i++){
    if(fileCmdPath[i] == '/'){
      gddcTxBuf[12 + i] = 0x5C;
    }
    else{
      gddcTxBuf[12 + i] = fileCmdPath[i];
    }
  }
  gddcTxBuf[strlen(fileCmdPath) + 12] = 0xFF;
  gddcTxBuf[strlen(fileCmdPath) + 13] = 0xFC;
  gddcTxBuf[strlen(fileCmdPath) + 14] = 0xFF;
  gddcTxBuf[strlen(fileCmdPath) + 15] = 0xFF;

  //发送下载命令
  printf("Bootloader->updateLcdApp:Send download command.\n");
  lcdRetry = 0;
  do{
    lcdRetry++;
    uRet = HAL_UART_Receive(puart, gddcRxBuf, sizeof(gddcRxBuf), 1);//清空接收缓冲区
    memset(gddcRxBuf, 0x0, sizeof(gddcRxBuf));
    gddcRxIndex = 0;
    dp_display_text_num(gddcTxBuf, (strlen(fileCmdPath) + 16));//计算得到命令长度
    uRet = HAL_UART_Receive(puart, gddcRxBuf, 7, 5000);//串口接收数据 超时5000
    softDelayMs(10);
    if(cmpByte(gddcRxBuf, cmdResponse, 7) == true){
      break;
    }
    else{
      softDelayMs(10);
      if(lcdRetry > GDDC_RETRY_TIMES){//发送次数超时
        bootLoadFailHandler(BT_FAIL_LCD_DOWNLOAD);
      }
    }
  }while(1);
  //一个数据包固定为2052字节
  //格式:SN ~SN DATA CHECKSUM
  //SN为包序号,1字节0~255循环使用
  //~SN为上述序号取反
  //DATA固定为2048字节,不够补0
  //CHECKSUM,2字节,前面2050字节求和后取反
  signName = 0;
  crc32 = CRC32_SW_INIT;//纯软件CRC: 初值由本函数自己持有
  for(fileIndex = 0; fileIndex < fileSize; fileIndex += blockSize){
    memset(gddcTxBuf, 0x0, sizeof(gddcTxBuf));
    gddcTxBuf[0] = signName;
    gddcTxBuf[1] = ~signName;
    transferByte = blockSize;
    if(fileIndex + transferByte > fileSize){//读取2048个字节但不超过文件大小
      transferByte = fileSize - fileIndex;
    }
    SET_RED_LED_ON;
    retUsbH = f_read(&LcdFile, &gddcTxBuf[2], transferByte, &actualByte);
    SET_RED_LED_OFF;
    crc32 = crc32SwUpdate(crc32, &gddcTxBuf[2], actualByte);
    if(retUsbH != FR_OK){
      bootLoadFailHandler(BT_FAIL_READ_LCD_APP);
    }
    if(actualByte != transferByte){//短读: 后续仍按 transferByte 组包会把残留数据发给屏
      bootLoadFailHandler(BT_FAIL_READ_LCD_APP);
    }
    //计算校验和
    checkSum = 0x0;
    bufIndex = 0;
    do{
      checkSum += (uint16_t)gddcTxBuf[bufIndex];
      bufIndex++;
    }while(bufIndex < 2050);
    checkSum = (uint16_t)~(checkSum);//取反填充在包末尾
    gddcTxBuf[2050] = (checkSum >> 8) & 0xFF;
    gddcTxBuf[2051] = (checkSum >> 0) & 0xFF;
    lcdRetry = 0;
    do{
      lcdRetry++;
      //发送数据包，直到成功或次数超过限制
      printf("Bootloader->updateLcdApp:Send file block at 0x%08XH,", fileIndex);
      HAL_UART_Receive(puart, gddcRxBuf, sizeof(gddcRxBuf), 1);//清空接收缓冲区
      memset(gddcRxBuf, 0x0, sizeof(gddcRxBuf));
      dp_display_text_num(gddcTxBuf, (blockSize + 4));//发送数据
      uRet = HAL_UART_Receive(puart, gddcRxBuf, 2, 3000);//查询串口接收数据 超时3000
      if(uRet == HAL_OK){
        if((gddcRxBuf[0] == (uint8_t)(signName + 1)) && (gddcRxBuf[1] == (uint8_t)(~(signName + 1)))){//等待ack: SN 与 ~SN 必须同时匹配
          signName = signName + 1;
          printf("ok!\n");
          break;
        }
      }
      //超时 / 收到但 SN 不匹配: 统一计入重试, 否则同一块会无限重发
      printf("timeout or invalid SN!\n");
      softDelayMs(100);
      if(lcdRetry > GDDC_RETRY_TIMES){//发送次数超时
        bootLoadFailHandler(BT_FAIL_LCD_DOWNLOAD);
      }
    }while(1);
  }
  f_close(&LcdFile);
  return crc32;
}

static uint32_t getOriginAppCrc(void){//计算MCU APP CRC32
  //纯软件CRC: FLASH存储器映射, 直接整段一次算完(不再逐字节软件累加, 也不再依赖CRC外设)
  //2026-12-23 审计 P2-6: 域长走 appImageSpan()(芯片实测容量), 与擦除/查空/尺寸门同源; 1MB 器件仍为 983039B
  return crc32SwBlock((const void*)APPLICATION_FLASH_START_ADDRESS, appImageSpan());
}
// ----------------------------------------------------------------------------
//触摸屏程序
static void DBGU_Printk_num(uint8_t *buffer, uint16_t datanum){
  HAL_UART_Transmit(&CONFIG_GDDC_UART, (const uint8_t*)buffer, datanum, GDDC_TX_TIMEOUT);
}

static void dp_display_text_num(uint8_t *text, uint16_t datanum){
  //用户特定代码
  DBGU_Printk_num(text, datanum);
}

// ----------------------------------------------------------------------------
static FRESULT crcLcdFile(char* scanPath){//扫描文件夹内全部文件并计算CRC值
  DIR memofsrcdir;
  DIR *srcdir;
  FILINFO menoffinfo;
  FILINFO *finfo;
  char fileName[256];
  char *fn;
  int pathLen;//2026-12-23 审计 P3-14: 拼接长度, 用于判超长
  finfo=&menoffinfo;
  srcdir=&memofsrcdir;  //源目录
  retUsbH = f_opendir(srcdir, (const TCHAR*)scanPath);
  while(retUsbH == FR_OK){
    retUsbH = f_readdir(srcdir, finfo);
    if(retUsbH != FR_OK || finfo->fname[0] == 0){//无效文件
      break;
    }
    if(finfo->fname[0] == '.'){
      continue;
    }
    fn = finfo->fname;
    memset(fileName, 0x0, sizeof(fileName));
    //2026-12-23 审计 P3-14: 递归拼接路径, 目录深度 + FATFS 长文件名(单名最长 255) 可超 256 字节缓冲。
    //原 sprintf 静默越界写栈; 改 snprintf 并显式判超长: 截断后的路径会指向另一个文件, 必须失败而不是继续扫。
    pathLen = snprintf(fileName, sizeof(fileName), "%s%c%s", scanPath, '/', fn);
    if((pathLen < 0) || ((uint32_t)pathLen >= (uint32_t)sizeof(fileName))){
      printf(TERM_YELLOW_STR "Bootloader:Path too long(>%u),abort scan\n" TERM_RESET_STR, (unsigned int)(sizeof(fileName) - 1U));
      f_closedir(srcdir);
      retUsbH = FR_INVALID_NAME;
      return retUsbH;
    }
    if(finfo->fattrib & AM_DIR){//文件夹
      retUsbH = crcLcdFile(fileName);
      if(retUsbH != FR_OK){
        return retUsbH;
      }
    }
    else{
      printf("Bootloader:crc Lcd file:%s\n", fileName);
      crcUdisk += getNewLcdAppCrc(fileName);//计算U盘中MCU APP固件CRC32
    }
  }
  f_closedir(srcdir);
  return retUsbH;
}

static FRESULT updateLcdFile(char* scanPath){//扫描文件夹内全部文件并上传
  DIR memofsrcdir;
  DIR *srcdir;
  FILINFO menoffinfo;
  FILINFO *finfo;
  char fileName[256];
  char *fn;
  int pathLen;//2026-12-23 审计 P3-14: 拼接长度, 用于判超长
  finfo=&menoffinfo;
  srcdir=&memofsrcdir;  //源目录
  retUsbH = f_opendir(srcdir, (const TCHAR*)scanPath);
  while(retUsbH == FR_OK){
    retUsbH = f_readdir(srcdir, finfo);
    if(retUsbH != FR_OK || finfo->fname[0] == 0){//无效文件
      break;
    }
    if(finfo->fname[0] == '.'){
      continue;
    }
    fn = finfo->fname;
    memset(fileName, 0x0, sizeof(fileName));
    //2026-12-23 审计 P3-14: 递归拼接路径, 目录深度 + FATFS 长文件名(单名最长 255) 可超 256 字节缓冲。
    //原 sprintf 静默越界写栈; 改 snprintf 并显式判超长: 截断后的路径会指向另一个文件, 必须失败而不是继续扫。
    pathLen = snprintf(fileName, sizeof(fileName), "%s%c%s", scanPath, '/', fn);
    if((pathLen < 0) || ((uint32_t)pathLen >= (uint32_t)sizeof(fileName))){
      printf(TERM_YELLOW_STR "Bootloader:Path too long(>%u),abort scan\n" TERM_RESET_STR, (unsigned int)(sizeof(fileName) - 1U));
      f_closedir(srcdir);
      retUsbH = FR_INVALID_NAME;
      return retUsbH;
    }
    if(finfo->fattrib & AM_DIR){//文件夹
      retUsbH = updateLcdFile(fileName);
      if(retUsbH != FR_OK){
        return retUsbH;
      }
    }
    else{
      printf("Bootloader:crc Lcd file:%s\n", fileName);
      crcUdisk += updateLcdApp(fileName);//计算U盘中MCU APP固件CRC32
    }
  }
  f_closedir(srcdir);
  return retUsbH;
}
