//----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
//----------------------------------------------------------------------------
#include "dcHmiApp.h"
#include "fatfs.h"//全局 USBHFatFS 与统一挂载入口
#include "sPlcUsbLock.h"//升级流程与 CLI 磁盘命令/病历导出共享的 USB 业务锁
#include "treatment.h"
#include "treatmentHmi.h"//病历HMI交互(列表/编辑/核对/U盘页), 实现已平移至treatmentHmi.c
#include "version_generated.h"//构建时自动生成的Git版本信息(commit/分支/提交数/dirty), 该文件不入库
#include "sPlcBoot.h"//bootloader 校验/备份/擦写公共核心(与 CLI boot_update 共用)
#include "sPlcWatchdog.h"//诊断页看门狗上电使能键回显
#include "dcHmiProcessMessage.h"//指令分派入口(实现已拆分至该文件)
#include "sPlcCanDevMgr.h"//CAN 外设报警码判定出口(E70/E71/E73/E78, 判定与去抖在设备管理器)
#include "tempCtlParam.h"//板级温控参数表: TEC 强度百分比分母 CONFIG_TEMP_CTL_OUT_MAX 随板走
// ***************************************************************************
uint8_t hmiCmdBuffer[CMD_MAX_SIZE];//指令缓存
static int8_t standbyKeyTouchEnableStatus = -1;
uint16_t hmiCmdSize;//已缓冲的指令数
static MSG_ID_T MsgId;//当前显示的信息ID
uint8_t CcmRamBuf[BOOTLOAD_BUF_SIZE] SPLC_PLACE_AT(10000000);//Bootload 升级块缓冲 8KB（CCM 头部）CCMDATARAM_BASE=0x10000000
// CCM RAM(0x10000000) 不支持 DMA 访问。当前 FATFS 底层为 USB Host MSC，usbh_conf.c 中
// dma_enable=DISABLE（CPU 轮询搬运），本缓冲经 f_read 读取安全；若未来启用 USB/SDIO DMA，
// 禁止将本缓冲直接用作 DMA 目标，需先经 SRAM 中转。
// CCM 剩余空间(0x10002000 起)当前未由 scatter 文件分配(本分支 .sct 无 RW_CCM 区)，
// 如需在 CCM 放置普通变量需先在 MDK 目标选项中补充 RW_CCM 执行区；
// ADC DMA 采样缓冲(adcDmaBuffer0/1)已标注 dma_ram 区强制留在 SRAM。
uint32_t newBootloadCrc32;
// 关机确认弹窗前所在页面(取消时回到该页); 弹窗进入时快照, 见 powerManagementLoop
uint16_t gddcPoweroffPrevPage = GDDC_PAGE_STANDBY;
// 创建风扇控制器实例
FanController FanTec;
// ***************************************************************************
FRESULT retUsbH;
extern ApplicationTypeDef Appli_state;
static uint16_t legalUsbDev[5] = {0x16C0, 0, 0, 0, 0};
static uint16_t legalUsbPid[5] = {0x05E2, 0, 0, 0, 0};
// ***************************************************************************
void saveConfigToDisk(void){//将配置储存到U盘

}
void loadConfigFromDisk(void){//从U盘载入配置

}
void saveSchemeToDisk(void){//将方案储存到U盘

}
void loadSchemeFromDisk(void){//从U盘载入方案

}
// 诊断页 Bootloader 更新: 复用 CLI 的 sPlcBoot 核心(校验/备份/擦写/回读CRC),
// HMI 流程保持不变: REQ -> 校验镜像并备份当前引导区 -> 上屏 "Confirm..." + YES/NO -> YES 执行 -> 成功重启。
// 与 CLI 的差异只在交互: 诊断页用 YES/NO 人工确认, 且失败时先尝试用 /bootload.bak 自动回滚。
//升级流程早退收口: 先上屏提示, 再按持有状态释放 USB 业务锁(审计 BA-01)
static uint8_t prvBootUpdateAbort(char *pcMsg, uint8_t ucLocked){
  SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, (uint8_t*)pcMsg);
  if(ucLocked != 0U){
    sPlcUsbLockGive();
  }
  return false;
}

uint8_t updateBootloadReq(void){//更新BOOTLOAD请求 1:可以更新  0：不能更新
  char pcError[96];
  uint32_t ulImageCrc = 0U;
  uint32_t ulCurrentCrc;
  uint8_t ucBlock;
  uint8_t ucLocked = 0U;

  //写门控: 仅待机/选项/诊断页、无治疗与无U盘导出、且工程模式
  ucBlock = treatmentHmiBootUpdateBlock();
  if(ucBlock != 0U){
    printf("BootLoader:refused by write gate(%u),exit update!\n", (unsigned int)ucBlock);
    SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO,
                 (uint8_t*)((ucBlock == 3U) ? "Engineer mode required,exit update!" :
                            (ucBlock == 2U) ? "USB busy,exit update!" :
                                              "Only in standby,exit update!"));
    return false;
  }
  //17.5: 与 CLI 磁盘命令/病历导出同一把 USB 业务锁。门控只是时刻快照, 不取锁则下面 2 s 延时
  //窗口内 CLI 仍可合法挂载/写盘, 与本流程 Remount 并发操作同一 USBHFatFS(FatFs 非可重入)。
  if(sPlcUsbLockTake(0U) == 0U){
    printf("BootLoader:refused by usb lock,exit update!\n");
    return prvBootUpdateAbort("USB busy,exit update!", 0U);
  }
  ucLocked = 1U;
  //锁内重查门控: 取锁前的判定在等待期间可能已失效(TOCTOU)
  if(treatmentHmiBootUpdateBlock() != 0U){
    printf("BootLoader:refused by write gate on lock,exit update!\n");
    return prvBootUpdateAbort("USB busy,exit update!", ucLocked);
  }
  //警告信息
  SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, (uint8_t*)("Please Standby,Do Not Power Off!!"));
#if defined(LDR2P1_G5_A1_20250731_DUAL) || defined(LDR2P1_G5_A1_20250731_TRIP)
  SET_USB_FS_SEL_LEGACY_ON;
  SET_USB_FS_PSON_LEGACY_ON;
  SET_USB_HS_PSON_LEGACY_OFF;
#endif
#if defined (LDR2P1_G5_A1_20250910_DUAL) || defined(LDR2P1_G5_A1_20250910_TRIP)
  SET_USBA0_SEL_OFF;
  SET_USBA1_SEL_ON;//切换为外部USB
  SET_USBA0_PSON_ON;
  SET_USBA1_PSON_OFF;
#endif
  printf("Bootloader:switch ext usb,power off int usb power\n");
  vTaskDelay(pdMS_TO_TICKS(2000));
  //挂载USB DISK FAT文件系统
  retUsbH = USBH_FatFsRemount();
  if(retUsbH != FR_OK){//挂载U盘失败
    printf("Bootloader:Mount Fatfs errror:%d!\n", retUsbH);
    return prvBootUpdateAbort("Mount usb disk errror,exit update!", ucLocked);
  }
  vTaskDelay(pdMS_TO_TICKS(6000));
  //镜像校验: 长度/向量表/厂商码/版本字符/整片CRC, 与 CLI boot_update 同一套判定
  if(sPlcBootValidateImage(BOOTLOAD_FILENAME, 1U, CcmRamBuf, (uint32_t)sizeof(CcmRamBuf),
                           &ulImageCrc, NULL, NULL, pcError, sizeof(pcError)) == 0U){
    printf("BootLoader:image rejected(%s),exit update!\n", pcError);
    return prvBootUpdateAbort("Image rejected,exit update!", ucLocked);
  }
  newBootloadCrc32 = ulImageCrc;
  //与当前的固件进行对比并给出提示
  ulCurrentCrc = sPlcBootCurrentCrc();
  BootloadCrc = ulCurrentCrc;
  if(ulCurrentCrc == ulImageCrc){
    printf("BootLoader:old crc%08X: and new crc:%08X is same,skip update!\n",
           (unsigned int)ulCurrentCrc, (unsigned int)ulImageCrc);
    SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, (uint8_t*)"File is same,skip update...");
    vTaskDelay(pdMS_TO_TICKS(800));
    return prvBootUpdateAbort("File is same,skip update...", ucLocked);
  }
  //擦写前先备份当前引导区到 /bootload.bak: 备份失败绝不擦除
  SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, (uint8_t*)("Backup current bootload..."));
  if(sPlcBootBackupCurrent(ulCurrentCrc, CcmRamBuf, (uint32_t)sizeof(CcmRamBuf),
                           pcError, sizeof(pcError)) == 0U){
    printf("BootLoader:backup failed(%s),exit update!\n", pcError);
    return prvBootUpdateAbort("Backup old boot fail,exit update!", ucLocked);
  }
  printf("BootLoader:old crc%08X: and new crc:%08X is not same,need confirm update!\n",
         (unsigned int)ulCurrentCrc, (unsigned int)ulImageCrc);
  SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, (uint8_t*)"Confirm update...YES OR NO!!!");

  SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES, true);
  SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_NO, true);

  SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES, true);
  SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_NO, true);

  vTaskDelay(pdMS_TO_TICKS(800));
  sPlcUsbLockGive();//确认页等待 YES/NO 期间不持锁, 避免 CLI 被长时间回 USB busy
  return true;
}

void confirmBootloadUpdate(void){//执行Bootload更新: 擦写+回读CRC 由 sPlcBoot 完成, 失败按 /bootload.bak 回滚
  char pcError[96];
  uint8_t ucFlashTouched = 0U;

  //17.5: 擦写段独占 U 盘卷。先取锁再 Remount, 拔盘回调与 CLI 磁盘命令都不能插进来(审计 BA-01)
  if(sPlcUsbLockTake(0U) == 0U){
    printf("BootLoader:refused by usb lock on confirm!\n");
    SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, (uint8_t*)("USB busy,exit update!"));
    return;
  }
  (void)USBH_FatFsRemount();
  //诊断页在按钮回调里已有写门控, 这里再判一次: 防止按键停留期间 U 盘被其他流程占用
  if(treatmentHmiBootUpdateBlock() != 0U){
    printf("BootLoader:refused by write gate on confirm!\n");
    SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, (uint8_t*)("Write gate refused,exit update!"));
    sPlcUsbLockGive();
    return;
  }
  SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, (uint8_t*)("Start update new bootload..."));
  printf("BootLoader:Start update new bootload...\n");
  if(sPlcBootProgramImage(BOOTLOAD_FILENAME, newBootloadCrc32, CcmRamBuf,
                          (uint32_t)sizeof(CcmRamBuf), &ucFlashTouched,
                          pcError, sizeof(pcError)) == 0U){
    printf("BootLoader:update failed(%s),touched=%u\n", pcError, (unsigned int)ucFlashTouched);
    if(ucFlashTouched != 0U){
      //引导区已被擦写: 用擦写前的备份回滚, 回滚失败才提示断电风险
      if(sPlcBootProgramImage(CONFIG_BOOTLOAD_BACKUP_FILENAME, BootloadCrc, CcmRamBuf,
                              (uint32_t)sizeof(CcmRamBuf), &ucFlashTouched,
                              pcError, sizeof(pcError)) != 0U){
        printf("BootLoader:old bootload restored from backup\n");
        SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, (uint8_t*)("Update failed, old boot restored!"));
        sPlcUsbLockGive();
        return;//回滚成功也不要重启, 留给现场重试
      }
      printf("BootLoader:CRITICAL rollback failed(%s), do NOT power off!\n", pcError);
      SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, (uint8_t*)("CRITICAL: keep power, use SWD!"));
      sPlcUsbLockGive();
      return;
    }
    SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, (uint8_t*)("Update failed, nothing changed!"));
    sPlcUsbLockGive();
    return;
  }
  printf("BootLoader:Checksum bootload pass,flash crc:%08X, file crc:%08X\n",
         (unsigned int)sPlcBootCurrentCrc(), (unsigned int)newBootloadCrc32);
  BootloadCrc = newBootloadCrc32;
  SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, (uint8_t*)("Checksum bootload pass,power cycle the system"));
  softDelayMs(1000);
  sPlcUsbLockGive();//重启前主动放锁, 不必等复位
  REBOOT();
  while(1);
}

void exitBootloadUpdate(void){//退出Bootload更新(镜像文件由 sPlcBoot 打开并关闭, 此处不再持有文件句柄)
  vTaskDelay(pdMS_TO_TICKS(300));
  //切换回内部USB
#if defined(LDR2P1_G5_A1_20250731_DUAL) || defined(LDR2P1_G5_A1_20250731_TRIP)
  SET_USB_FS_SEL_LEGACY_OFF;
  SET_USB_FS_PSON_LEGACY_ON;
  SET_USB_HS_PSON_LEGACY_OFF;
#endif

#if defined (LDR2P1_G5_A1_20250910_DUAL) || defined(LDR2P1_G5_A1_20250910_TRIP)
  SET_USBA0_SEL_OFF;
  SET_USBA1_SEL_ON;//切换为内部USB
  SET_USBA0_PSON_ON;//打开内部USB供电
#endif
  SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, (uint8_t*)(""));
  SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES, false);
  SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_NO, false);
  SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES, false);
  SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_NO, false);
  SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_REQ, true);
}

void optionKeyEnable(uint8_t enable){//选项界面按键锁定
  SetControlEnable(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_BEEP_VOLUME_ADD, enable);
  softDelayMs(1);
  SetControlEnable(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_BEEP_VOLUME_INC, enable);
  softDelayMs(1);
  SetControlEnable(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_LCD_BRG_ADD, enable);
  softDelayMs(1);
  SetControlEnable(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_LCD_BRG_INC, enable);
  softDelayMs(1);
  SetControlEnable(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_ENTER_OK, enable);
  softDelayMs(1);
  SetControlEnable(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_ENTER_INFORMATION, enable);
  softDelayMs(1);
  SetControlEnable(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_HAND_SWITCH_ON, enable);
  softDelayMs(1);
  SetControlEnable(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_ENTER_ENGINEER, enable);
  softDelayMs(1);
  SetControlEnable(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_PROGRESS_BEEP_VOLUME, enable);
  softDelayMs(1);
  SetControlEnable(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_PROGRESS_LCD_BRG, enable);
  softDelayMs(1);
  SetControlEnable(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_RESTORE, enable);
}
void standbyDebugInfoVisiable(int8_t enable){//Standby调试信息可见
  SetControlVisiable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_DEBUG, enable);
  SetControlVisiable(GDDC_PAGE_READY, GDDC_PAGE_READY_TEXT_DEBUG, enable);
  SetControlVisiable(GDDC_PAGE_LIST_PATIENT, GDDC_PAGE_LIST_PATIENT_TEXT_DEBUG, enable);
  //患者注册/编辑页不再设置调试文本控件, 无需切换可见性
}

// ---- 校准页功率表分帧填充 ---------------------------------------------------
// 8 通道 × 20 点共 160 条 SetTextValue, 一次发出约 2.2KB, 超过 HMI TX 环形缓冲(2048B);
// 背压等待超时(100ms)后剩余字节全部丢弃, 排在最后的 SetScreen(34) 一起丢掉, 屏幕停在
// 诊断页而状态机已进 FSMSTEP_CORRECTION, 表现为"点校准没反应、OK 也退不出去"
// (实测 TX_DROP=1145)。改为每个 200ms 节拍填一个通道(20 条 ≈ 260B), 约 1.6s 填满。
static uint8_t s_caliTableCursor = 8U;//8 = 已填完
//进 READY 的脚踏判据(AI_RULES 10.6): 按 READY 键那一刻若脚踏已处踩下态(无线锁存按住 / 有线一直踩着),
//必须先松开一次, 再用一次新的踩下进 READY; 防止待机期锁存的 press 让页面自动切换、并立刻起光
static uint8_t s_readyPressArmRelease = 0U;
static uint8_t s_readyRefuseHoldTicks = 0U;//拒绝进 READY 的提示保持节拍(200ms 一拍, 5 拍≈1s)
//保持期内要保住的那条报警号: 各拒绝分支各写自己的码, 禁止在保持块里硬写某一个码,
//否则 E62(屏蔽未恢复)/参数校验失败会被 E64 文案覆盖(实测屏幕只显示 E64, 真实原因看不到)
static MSG_ID_T s_readyRefuseHoldMsg = ERR_NO_ERROR;
//诊断页 CLEAR_EPROM 二次确认等待态(AI_RULES 0.8.3): 1 = 已上屏确认提示, 等 YES/NO
static uint8_t s_clearEpromWaiting = 0U;

static const uint16_t *prv_caliTable(uint8_t ch);
static void prv_caliTableFillCh(uint8_t ch);

// 校准页 8 个 SAVE 键的"自锁复位"补丁已于 2026-12-24 整体删除: 屏工程按键已由所有者改为瞬变(button_style=0),
// 屏幕在手指弹起时自行复位, 固件若继续写0, 手指按住期间会与屏幕互相顶值(写0->屏幕顶回1->再发按下),
// 表现为一次按键连续多次写功率表(上板实测 1 次按键触发 5 次 EPROM 写)。瞬变键的复位责任只归屏幕。
void updateDiagnosisCaliInfo(void){//更新功率校准动态信息
  char dispBuf[CONFIG_DCHMI_DISKBUF_SIZE];
  if(s_caliTableCursor < 8U){//功率表逐通道填充, 每节拍 20 条, 避免单次刷新冲垮 HMI TX 缓冲
    prv_caliTableFillCh(s_caliTableCursor);
    s_caliTableCursor++;
  }
  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "%4.1fC", (NVRAM0[EM_LASER_A_DIODE_TEMP] / 10.0F));
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_DIODE_TEMP, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "%4.1fC", (NVRAM0[EM_HWATER_TEMP] / 10.0F));
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_HWATER_TEMP, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "%4.1fC", (NVRAM0[EM_CWATER_TEMP] / 10.0F));
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CWATER_TEMP, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  //TEC 强度百分比口径必须与 laserThermalTick() 的 tecPct 一致(相对 CONFIG_TEMP_CTL_OUT_MAX,
  //即 LT3763 允许的有效量程), 不能用 12 位满码 CONFIG_DAC_MAXBIT_CH8 作分母:
  //那样饱和时只显示约 58%, 现场会误判"TEC 还很轻", 而风扇助推其实已吃满。
  sprintf(dispBuf, "%5.1f%%", ((float)NVRAM0[EM_TPID0_OUT] * 100.0F / (float)CONFIG_TEMP_CTL_OUT_MAX));
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_PID0, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "%5.1f%%", ((float)NVRAM0[EM_TPID1_OUT] * 100.0F / CONFIG_DAC_MAXBIT_CH9));
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_PID1, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "%04d", NVRAM0[EM_HT0_TEMP]);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_HT0, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "%04d", NVRAM0[EM_HT1_TEMP]);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_HT1, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "%5.1fA", NVRAM0[EM_LD_CH0_CURRENT] / 10.0F);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CDISP_CH0, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "%5.1fA", NVRAM0[EM_LD_CH1_CURRENT] / 10.0F);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CDISP_CH1, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "%5.1fA", NVRAM0[EM_LD_CH2_CURRENT] / 10.0F);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CDISP_CH2, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "%5.1fA", NVRAM0[EM_LD_CH3_CURRENT] / 10.0F);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CDISP_CH3, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "%5.1fA", NVRAM0[EM_LD_CH4_CURRENT] / 10.0F);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CDISP_CH4, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "%5.1fA", NVRAM0[EM_LD_CH5_CURRENT] / 10.0F);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CDISP_CH5, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "%5.1fA", NVRAM0[EM_LD_CH6_CURRENT] / 10.0F);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CDISP_CH6, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "%5.1fA", NVRAM0[EM_LD_CH7_CURRENT] / 10.0F);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CDISP_CH7, (uint8_t*)dispBuf);

}

void updateDebugInfo(void){//更新调试栏信息(Standby/Ready/List共用同一调试串)
  char dispBuf[CONFIG_DCHMI_DISKBUF_SIZE];
  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "LT:%05d,HT:%05d,MT:%05d,FPD:%05d,LPD:%05d,TEC:%05d,TR:%05d,FAN0:%04d", \
  NVRAM0[EM_LASER_A_DIODE_TEMP], NVRAM0[EM_HT0_TEMP], NVRAM0[EM_MCU_TEMP], NVRAM0[SPREG_ADC_54], NVRAM0[SPREG_ADC_55], NVRAM0[SPREG_DAC_8], NVRAM0[DM_TREATMENT_NUM], NVRAM0[EM_FAN0_GET_SPEED]);
  switch(NVRAM0[EM_DC_PAGE]){
    case GDDC_PAGE_STANDBY:{
      SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_DEBUG, (uint8_t*)dispBuf);
      break;
    }
    case GDDC_PAGE_READY:{
      SetTextValue(GDDC_PAGE_READY, GDDC_PAGE_READY_TEXT_DEBUG, (uint8_t*)dispBuf);
      break;
    }
    case GDDC_PAGE_LIST_PATIENT:{
      SetTextValue(GDDC_PAGE_LIST_PATIENT, GDDC_PAGE_LIST_PATIENT_TEXT_DEBUG, (uint8_t*)dispBuf);
      break;
    }
    //患者注册/编辑页无调试文本控件, 不在此更新
    default:break;
  }
#if defined(LYPE_MCU_1V0_20260106)
  sprintf(dispBuf, "LT:%05d,WHT:%05d,WCT%05d,AT%05d,MT:%05d,FPD:%05d,LPD:%05d,PID:%05d,FAN0:%04d", \
  NVRAM0[EM_LASER_A_DIODE_TEMP], NVRAM0[EM_HWATER_TEMP], NVRAM0[EM_CWATER_TEMP], NVRAM0[EM_HDC1080_TEMP], NVRAM0[EM_MCU_TEMP], \
  NVRAM0[EM_LASER_FPD], NVRAM0[EM_LASER_LPD], NVRAM0[EM_TPID0_OUT], NVRAM0[EM_FAN0_GET_SPEED]);
  switch(NVRAM0[EM_DC_PAGE]){
    case GDDC_PAGE_STANDBY:{
      SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_DEBUG, (uint8_t*)dispBuf);
      break;
    }
    case GDDC_PAGE_READY:{
      SetTextValue(GDDC_PAGE_READY, GDDC_PAGE_READY_TEXT_DEBUG, (uint8_t*)dispBuf);
      break;
    }
    default:break;
  }
#endif
}
// ---- 校准页功率表分帧填充(实现) ---------------------------------------------
static const uint16_t *prv_caliTable(uint8_t ch){
  switch(ch){
    case 0: return deviceConfig.calibrationPwr0;
    case 1: return deviceConfig.calibrationPwr1;
    case 2: return deviceConfig.calibrationPwr2;
    case 3: return deviceConfig.calibrationPwr3;
    case 4: return deviceConfig.calibrationPwr4;
    case 5: return deviceConfig.calibrationPwr5;
    case 6: return deviceConfig.calibrationPwr6;
    case 7: return deviceConfig.calibrationPwr7;
    default: return NULL;
  }
}

static void prv_caliTableFillCh(uint8_t ch){
  const uint16_t *tbl = prv_caliTable(ch);
  char dispBuf[CONFIG_DCHMI_DISKBUF_SIZE];
  uint8_t i;

  if(tbl == NULL){
    return;
  }
  for(i = 0U; i < 20U; i++){
    memset(dispBuf, 0x0, sizeof(dispBuf));
    sprintf(dispBuf, "%4.1f", tbl[i] / 10.0F);
    SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI,
                 (uint16_t)(GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P5 + ((uint16_t)ch * 20U) + i),
                 (uint8_t *)dispBuf);
  }
}

void updateDiagnosisCali(void){//跟新诊断-校准页面静态信息
  char dispBuf[CONFIG_DCHMI_DISKBUF_SIZE];

  s_caliTableCursor = 0U;//功率表交由 updateDiagnosisCaliInfo 按节拍分帧填充

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "000");
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH0, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "000");
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH1, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "000");
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH2, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "000");
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH3, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "000");
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH4, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "000");
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH5, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "000");
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH6, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "000");
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH7, (uint8_t*)dispBuf);

  SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_SAVE_CH0, false);
  SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_SAVE_CH1, false);
  SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_SAVE_CH2, false);
  SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_SAVE_CH3, false);
  SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_SAVE_CH4, false);
  SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_SAVE_CH5, false);
  SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_SAVE_CH6, false);
  SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_SAVE_CH7, false);
}

void updateDiagnosis(void){//更新诊断信信息
  //uint8_t i;
  //char dispBuf[CONFIG_DCHMI_DISKBUF_SIZE];
  //从NVRAM中更新文本框
  SetTextInt32(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_YEAR , deviceConfig.mfg_year, 1, 0);
  SetTextInt32(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_MONTH , deviceConfig.mfg_month, 1, 0);
  SetTextInt32(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_DAY , deviceConfig.mfg_day, 1, 0);
  SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_SN, (uint8_t*)deviceConfig.serialNumber);

  SetTextInt32(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_RED_LED_DC , deviceConfig.redLedDc, 1, 0);
  SetTextInt32(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_GREEN_LED_DC , deviceConfig.greenLedDc, 1, 0);
  SetTextInt32(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_BLUE_LED_DC , deviceConfig.blueLedDc, 1, 0);

  SetTextInt32(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_SET_AIM_GAIN, deviceConfig.redAimGain, 1, 0);
  SetTextInt32(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIBER_DETECT, deviceConfig.fiberDetect, 1, 0);

  SetTextInt32(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_DIODE_A_TEMP, deviceConfig.laserDiodeA_Temp, 1, 0);
  SetTextInt32(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_DIODE_B_TEMP, deviceConfig.laserDiodeB_Temp, 1, 0);

  SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_REQ, true);
  SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_REQ, false);

  s_clearEpromWaiting = 0U;//进页复位 CLEAR_EPROM 确认等待态, 防止上次残留

  SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES, false);
  SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_NO, false);
  SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES, false);
  SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_NO, false);

  SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, false);
  SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, (uint8_t*)"");

  if(deviceConfig.normalOpenInterLock == 0){
    SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_OPEN_ILOCK, true);
  }
  else{
    SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_OPEN_ILOCK, false);
  }
  //清空上次运行残留的自动填充结果(GDDC_PAGE_DIAGNOSIS_TEXT_INFO4): 该控件仅AUTOFILL结束时一次性写入,
  //不随updateDiagnosisInfo周期刷新, 故进入本页时主动复位, 避免显示上一次程序的FILL结果
  SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_INFO4, (uint8_t*)"");
  //看门狗上电使能键(317)回显: 按当前 DM 区配置显示"下次上电是否启动", 配置只在重启后生效
  {
    uint8_t wdgBootEn = sPlcWatchdogGetEnableCfg();
    SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_WATCHDOG, true);
    SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_WATCHDOG, (wdgBootEn != 0U) ? true : false);
    SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_INFO4,
                 (uint8_t*)((wdgBootEn != 0U) ? "Watchdog boot ON" : "Watchdog boot OFF"));
  }
  //显式使能 OK 键: 该键在 CLEAR/SAVE/CRC/Bootload 等流程会被临时禁用, 此处不依赖屏幕默认态,
  //防止异常中断/复位后控件停在禁用态, 导致进入诊断页无法退出
  SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_ENTER_OK, true);
}
void updateDiagnosisInfoRaw(void){//更新诊断信息-RAW值
  char dispBuf[CONFIG_DCHMI_DISKBUF_SIZE];
  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "A00-A15:%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d", \
  NVRAM0[SPREG_ADC_0], NVRAM0[SPREG_ADC_1], NVRAM0[SPREG_ADC_2], NVRAM0[SPREG_ADC_3], \
  NVRAM0[SPREG_ADC_4], NVRAM0[SPREG_ADC_5], NVRAM0[SPREG_ADC_6], NVRAM0[SPREG_ADC_7], \
  NVRAM0[SPREG_ADC_8], NVRAM0[SPREG_ADC_9], NVRAM0[SPREG_ADC_10], NVRAM0[SPREG_ADC_11], \
  NVRAM0[SPREG_ADC_12], NVRAM0[SPREG_ADC_13], NVRAM0[SPREG_ADC_14], NVRAM0[SPREG_ADC_15]);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_RAW, GDDC_PAGE_DIAGNOSIS_RAW_TEXT_INFO0, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "A16-A31:%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d", \
  NVRAM0[SPREG_ADC_16], NVRAM0[SPREG_ADC_17], NVRAM0[SPREG_ADC_18], NVRAM0[SPREG_ADC_19], \
  NVRAM0[SPREG_ADC_20], NVRAM0[SPREG_ADC_21], NVRAM0[SPREG_ADC_22], NVRAM0[SPREG_ADC_23], \
  NVRAM0[SPREG_ADC_24], NVRAM0[SPREG_ADC_25], NVRAM0[SPREG_ADC_26], NVRAM0[SPREG_ADC_27], \
  NVRAM0[SPREG_ADC_28], NVRAM0[SPREG_ADC_29], NVRAM0[SPREG_ADC_30], NVRAM0[SPREG_ADC_31]);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_RAW, GDDC_PAGE_DIAGNOSIS_RAW_TEXT_INFO1, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "A32-A47:%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d", \
  NVRAM0[SPREG_ADC_32], NVRAM0[SPREG_ADC_33], NVRAM0[SPREG_ADC_34], NVRAM0[SPREG_ADC_35], \
  NVRAM0[SPREG_ADC_36], NVRAM0[SPREG_ADC_37], NVRAM0[SPREG_ADC_38], NVRAM0[SPREG_ADC_39], \
  NVRAM0[SPREG_ADC_40], NVRAM0[SPREG_ADC_41], NVRAM0[SPREG_ADC_42], NVRAM0[SPREG_ADC_43], \
  NVRAM0[SPREG_ADC_44], NVRAM0[SPREG_ADC_45], NVRAM0[SPREG_ADC_46], NVRAM0[SPREG_ADC_47]);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_RAW, GDDC_PAGE_DIAGNOSIS_RAW_TEXT_INFO2, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "A48-A55:%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d", \
  NVRAM0[SPREG_ADC_48], NVRAM0[SPREG_ADC_49], NVRAM0[SPREG_ADC_50], NVRAM0[SPREG_ADC_51], \
  NVRAM0[SPREG_ADC_52], NVRAM0[SPREG_ADC_53], NVRAM0[SPREG_ADC_54], NVRAM0[SPREG_ADC_55]);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_RAW, GDDC_PAGE_DIAGNOSIS_RAW_TEXT_INFO3, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "A56-A63:%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d", \
  NVRAM0[SPREG_ADC_56], NVRAM0[SPREG_ADC_57], NVRAM0[SPREG_ADC_58], NVRAM0[SPREG_ADC_59], \
  NVRAM0[SPREG_ADC_60], 0, 0, 0);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_RAW, GDDC_PAGE_DIAGNOSIS_RAW_TEXT_INFO4, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "D0-17:%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d,%05d", \
  NVRAM0[SPREG_DAC_0], NVRAM0[SPREG_DAC_1], NVRAM0[SPREG_DAC_2], NVRAM0[SPREG_DAC_3], \
  NVRAM0[SPREG_DAC_4], NVRAM0[SPREG_DAC_5], NVRAM0[SPREG_DAC_6], NVRAM0[SPREG_DAC_7], \
  NVRAM0[SPREG_DAC_8], NVRAM0[SPREG_DAC_9], NVRAM0[SPREG_DAC_10], NVRAM0[SPREG_DAC_11], \
  NVRAM0[SPREG_DAC_12], NVRAM0[SPREG_DAC_13], NVRAM0[SPREG_DAC_14], NVRAM0[SPREG_DAC_15], \
  NVRAM0[SPREG_DAC_16], NVRAM0[SPREG_DAC_17]);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_RAW, GDDC_PAGE_DIAGNOSIS_RAW_TEXT_INFO5, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "X0-31:%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d", \
  LD(X_START * 16 +  0), LD(X_START * 16 +  1), LD(X_START * 16 +  2) ,LD(X_START * 16 +  3), \
  LD(X_START * 16 +  4), LD(X_START * 16 +  5), LD(X_START * 16 +  6) ,LD(X_START * 16 +  7), \
  LD(X_START * 16 +  8), LD(X_START * 16 +  9), LD(X_START * 16 + 10) ,LD(X_START * 16 + 11), \
  LD(X_START * 16 + 12), LD(X_START * 16 + 13), LD(X_START * 16 + 14) ,LD(X_START * 16 + 15), \
  LD(X_START * 16 + 16), LD(X_START * 16 + 17), LD(X_START * 16 + 18) ,LD(X_START * 16 + 19), \
  LD(X_START * 16 + 20), LD(X_START * 16 + 21), LD(X_START * 16 + 22) ,LD(X_START * 16 + 23), \
  LD(X_START * 16 + 24), LD(X_START * 16 + 25), LD(X_START * 16 + 26) ,LD(X_START * 16 + 27), \
  LD(X_START * 16 + 28), LD(X_START * 16 + 29), LD(X_START * 16 + 30) ,LD(X_START * 16 + 31));
  SetTextValue(GDDC_PAGE_DIAGNOSIS_RAW, GDDC_PAGE_DIAGNOSIS_RAW_TEXT_INFO6, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "Y0-31:%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d,%1d", \
  LD(Y_START * 16 +  0), LD(Y_START * 16 +  1), LD(Y_START * 16 +  2) ,LD(Y_START * 16 +  3), \
  LD(Y_START * 16 +  4), LD(Y_START * 16 +  5), LD(Y_START * 16 +  6) ,LD(Y_START * 16 +  7), \
  LD(Y_START * 16 +  8), LD(Y_START * 16 +  9), LD(Y_START * 16 + 10) ,LD(Y_START * 16 + 11), \
  LD(Y_START * 16 + 12), LD(Y_START * 16 + 13), LD(Y_START * 16 + 14) ,LD(Y_START * 16 + 15), \
  LD(Y_START * 16 + 16), LD(Y_START * 16 + 17), LD(Y_START * 16 + 18) ,LD(Y_START * 16 + 19), \
  LD(Y_START * 16 + 20), LD(Y_START * 16 + 21), LD(Y_START * 16 + 22) ,LD(Y_START * 16 + 23), \
  LD(Y_START * 16 + 24), LD(Y_START * 16 + 25), LD(Y_START * 16 + 26) ,LD(Y_START * 16 + 27), \
  LD(Y_START * 16 + 28), LD(Y_START * 16 + 29), LD(Y_START * 16 + 30) ,LD(Y_START * 16 + 31));
  SetTextValue(GDDC_PAGE_DIAGNOSIS_RAW, GDDC_PAGE_DIAGNOSIS_RAW_TEXT_INFO7, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "DIODE-AT:%05d,COUPLE-AT:%05d,CRYSTAL-AT0:%05d,CRYSTAL-AT01:%05d", \
  NVRAM0[EM_LASER_A_DIODE_TEMP], NVRAM0[EM_LASER_A_COUPLER_TEMP], NVRAM0[EM_LASER_A_CRYST0_TEMP], NVRAM0[EM_LASER_A_CRYST1_TEMP]);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_RAW, GDDC_PAGE_DIAGNOSIS_RAW_TEXT_INFO8, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "DIODE-BT:%05d,COUPLE-BT:%05d,CRYSTAL-BT0:%05d,CRYSTAL-BT01:%05d", \
  NVRAM0[EM_LASER_B_DIODE_TEMP], NVRAM0[EM_LASER_B_COUPLER_TEMP], NVRAM0[EM_LASER_B_CRYST0_TEMP], NVRAM0[EM_LASER_B_CRYST1_TEMP]);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_RAW, GDDC_PAGE_DIAGNOSIS_RAW_TEXT_INFO9, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "HT0:%05d,HT1:%05d,HT2:%05d,HT3:%05d,WHT:%05d,WCT:%05d", \
  NVRAM0[EM_HT0_TEMP], NVRAM0[EM_HT1_TEMP], NVRAM0[EM_HT2_TEMP], NVRAM0[EM_HT3_TEMP], NVRAM0[EM_HWATER_TEMP], NVRAM0[EM_CWATER_TEMP]);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_RAW, GDDC_PAGE_DIAGNOSIS_RAW_TEXT_INFO10, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "AT0:%05d,AT1:%05d,TMCU:%05d,VBAT:%05d,SET DIODE-AT:%05d,SET DIODE_BT:%05d,TEC0:%05d,TEC1:%05d", \
  NVRAM0[EM_AMBIENT0_TEMP], NVRAM0[EM_AMBIENT1_TEMP], NVRAM0[EM_MCU_TEMP], NVRAM0[EM_MBAT_TEMP], deviceConfig.laserDiodeA_Temp, deviceConfig.laserDiodeB_Temp,NVRAM0[EM_TPID0_OUT], NVRAM0[EM_TPID1_OUT]);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_RAW, GDDC_PAGE_DIAGNOSIS_RAW_TEXT_INFO11, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "FAN0-3 GET:%05d,%05d,%05d,%05d,FAN0-3 SET:%05d,%05d,%05d,%05d", \
  NVRAM0[EM_FAN0_GET_SPEED], NVRAM0[EM_FAN1_GET_SPEED], NVRAM0[EM_FAN2_GET_SPEED], NVRAM0[EM_FAN3_GET_SPEED], \
  NVRAM0[EM_FAN0_SET_SPEED], NVRAM0[EM_FAN1_SET_SPEED], NVRAM0[EM_FAN2_SET_SPEED], NVRAM0[EM_FAN3_SET_SPEED]);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_RAW, GDDC_PAGE_DIAGNOSIS_RAW_TEXT_INFO12, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "FAN4-7 GET:%05d,%05d,%05d,%05d,FAN4-7 SET:%05d,%05d,%05d,%05d", \
  NVRAM0[EM_FAN4_GET_SPEED], NVRAM0[EM_FAN5_GET_SPEED], NVRAM0[EM_FAN6_GET_SPEED], NVRAM0[EM_FAN7_GET_SPEED], \
  NVRAM0[EM_FAN4_SET_SPEED], NVRAM0[EM_FAN5_SET_SPEED], NVRAM0[EM_FAN6_SET_SPEED], NVRAM0[EM_FAN7_SET_SPEED]);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_RAW, GDDC_PAGE_DIAGNOSIS_RAW_TEXT_INFO13, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "HDC1080 TEMP:%05d, HDC1080 HUMIDITY:%05d", NVRAM0[EM_HDC1080_TEMP], NVRAM0[EM_HDC1080_HUMIDITY]);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_RAW, GDDC_PAGE_DIAGNOSIS_RAW_TEXT_INFO14, (uint8_t*)dispBuf);
}

void updateDiagnosisInfo(void){//更新诊断信息
  char dispBuf[CONFIG_DCHMI_DISKBUF_SIZE];
  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "FSNC:%1d,FSNO:%1d,ESTOP:%d,ILOCK:%1d,FB:%1d,FPD:%05d,LPD:%05d,RESET:%1d", \
  LD(X_FOOTSWITCH_NC), LD(X_FOOTSWITCH_NO), LD(X_ESTOP_NC), LD(X_INTERLOCK_NC), LD(X_FIBER_PROBE),NVRAM0[SPREG_ADC_47],NVRAM0[SPREG_ADC_48],LD(Y_ESTOP_RESET));
  SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_INFO0, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "LDT:%05d,COT:%05d,CRYT0:%05d,CRYT1:%05d,HT0:%05d,HT1:%05d,HT2:%05d,HT3:%05d", \
  NVRAM0[EM_LASER_A_DIODE_TEMP], NVRAM0[EM_LASER_A_COUPLER_TEMP], NVRAM0[EM_LASER_A_CRYST0_TEMP], NVRAM0[EM_LASER_A_CRYST1_TEMP], \
  NVRAM0[EM_HT0_TEMP], NVRAM0[EM_HT1_TEMP], NVRAM0[EM_HT2_TEMP], NVRAM0[EM_HT3_TEMP]);
  SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_INFO1, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "WHOTT:%05d,WCOLT:%05d,MCUT:%05d,BATT:%05d", \
  NVRAM0[EM_HWATER_TEMP], NVRAM0[EM_CWATER_TEMP], NVRAM0[EM_MCU_TEMP], NVRAM0[EM_MBAT_TEMP]);
  SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_INFO2, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "FAN:%05d,WFSW NC:%1d,WFSW NO:%1d", \
  NVRAM0[EM_FAN0_GET_SPEED], LD(SPCOIL_WFSWITCH_PLUG), LD(SPCOIL_WFSWITCH_NO));
  SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_INFO3, (uint8_t*)dispBuf);

  //刷新RTC
  SetTextInt32(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_RTC_YEAR, (NVRAM0[EM_RTC_YEAR] + 2000), 0, 4);
  SetTextInt32(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_RTC_MONTH, NVRAM0[EM_RTC_MONTH], 0, 2);
  SetTextInt32(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_RTC_DAY, NVRAM0[EM_RTC_DAY], 0, 2);
  SetTextInt32(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_RTC_HOURS, NVRAM0[EM_RTC_HOURS], 0, 2);
  SetTextInt32(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_RTC_MINUTES, NVRAM0[EM_RTC_MINUTES], 0, 2);
  SetTextInt32(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_RTC_SECONDS, NVRAM0[EM_RTC_SECONDS], 0, 2);
}

void updateSchemeDetail(int16_t classify, int16_t index){//更新选项界面方案名称
  char dispBuf[CONFIG_DCHMI_DISKBUF_SIZE];
  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  //uint8_t index;
  //index = NVRAM0[EM_SCHEME_NUM_TMP];
  switch(classify){
#if defined(APP_CONFIG_WAVE_1470_635) || defined(APP_CONFIG_WAVE_1470_980_635) || defined(APP_CONFIG_WAVE_1940_1470_635)
    case SCHEME_PHLEBOLOGY:{
      SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_CLASSIFY, "- Phlebology");
      if(strlen((char*)sPhlebology[0].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sPhlebology[0].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sPhlebology[1].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sPhlebology[1].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sPhlebology[2].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sPhlebology[2].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, (uint8_t*)dispBuf);
      }
      //方案3-15禁止选择
      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_0, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_1, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_2, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_3, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_4, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_5, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_6, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_7, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_8, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_9, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_10, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_11, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_12, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_13, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_14, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_15, false);
      BatchEnd();

      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, false);
      BatchEnd();

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE, false);
      SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE,false);

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE, false);
      SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE,false);

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_RENAME, false);//禁止修改名称
      break;
    }
    case SCHEME_PROCTOLOGY:{
      SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_CLASSIFY, "- Proctology");
      if(strlen((char*)sProctology[0].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sProctology[0].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sProctology[1].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sProctology[1].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sProctology[2].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sProctology[2].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sProctology[3].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sProctology[3].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sProctology[4].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sProctology[4].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sProctology[5].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sProctology[5].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, (uint8_t*)dispBuf);
      }
      //方案6-15禁止选择
      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_0, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_1, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_2, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_3, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_4, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_5, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_6, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_7, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_8, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_9, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_10, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_11, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_12, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_13, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_14, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_15, false);
      BatchEnd();

      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, false);
      BatchEnd();

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE, false);
      SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE,false);

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE, false);
      SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE,false);

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_RENAME, false);
      break;
    }
    case SCHEME_GYNECOLOGY:{
      SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_CLASSIFY, "- Gynecology");
      if(index < 16){//方案0-15
        if(strlen((char*)sGynecology[0].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[0].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[1].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[1].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[2].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[2].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[3].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[3].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[4].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[4].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[5].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[5].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[6].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[6].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[7].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[7].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[8].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[8].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[9].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[9].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[10].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[10].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[11].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[11].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[12].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[12].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[13].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[13].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[14].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[14].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[15].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[15].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, (uint8_t*)dispBuf);
        }
        BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_0, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_1, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_2, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_3, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_4, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_5, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_6, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_7, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_8, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_9, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_10, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_11, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_12, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_13, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_14, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_15, true);
        BatchEnd();

        BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, true);
        BatchEnd();

        SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE, false);
        SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE,false);

        SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE, true);
        SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE,true);
      }
      else{
        if(strlen((char*)sGynecology[16].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[16].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[17].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[17].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[18].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[18].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[19].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[19].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[20].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[20].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[21].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[21].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sGynecology[22].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sGynecology[22].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, (uint8_t*)dispBuf);
        }

        //方案5-15禁止选择
        BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_0, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_1, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_2, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_3, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_4, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_5, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_6, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_7, false);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_8, false);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_9, false);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_10, false);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_11, false);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_12, false);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_13, false);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_14, false);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_15, false);
        BatchEnd();

        BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, false);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, false);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, false);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, false);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, false);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, false);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, false);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, false);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, false);
        BatchEnd();

        SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE, true);
        SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE,true);

        SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE, false);
        SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE,false);
      }
      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_RENAME, false);
      break;
    }
    case SCHEME_ENT:{
      SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_CLASSIFY, "- ENT");
      if(strlen((char*)sENT[0].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sENT[0].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sENT[1].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sENT[1].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sENT[2].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sENT[2].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sENT[3].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sENT[3].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sENT[4].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sENT[4].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sENT[5].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sENT[5].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sENT[6].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sENT[6].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sENT[7].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sENT[7].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sENT[8].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sENT[8].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sENT[9].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sENT[9].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sENT[10].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sENT[10].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sENT[11].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sENT[11].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sENT[12].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sENT[12].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sENT[13].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sENT[13].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sENT[14].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sENT[14].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sENT[15].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sENT[15].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, (uint8_t*)dispBuf);
      }
      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_0, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_1, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_2, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_3, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_4, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_5, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_6, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_7, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_8, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_9, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_10, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_11, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_12, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_13, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_14, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_15, true);
      BatchEnd();

      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, true);
      BatchEnd();

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE, false);
      SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE,false);

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE, false);
      SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE,false);

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_RENAME, false);
      break;
    }
#endif
    case SCHEME_NEUROSURGERY:{
      SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_CLASSIFY, "- Neurosurgery");
#if defined(APP_CONFIG_WAVE_1470_980_635)
      if(strlen((char*)sNeurosurgery[0].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sNeurosurgery[0].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sNeurosurgery[1].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sNeurosurgery[1].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sNeurosurgery[2].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sNeurosurgery[2].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sNeurosurgery[3].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sNeurosurgery[3].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sNeurosurgery[4].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sNeurosurgery[4].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, (uint8_t*)dispBuf);
      }
      //方案4-15禁止选择
      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_0, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_1, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_2, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_3, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_4, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_5, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_6, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_7, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_8, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_9, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_10, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_11, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_12, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_13, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_14, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_15, false);
      BatchEnd();

      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, false);
      BatchEnd();
#endif
#if defined(APP_CONFIG_WAVE_1470_635) || defined(APP_CONFIG_WAVE_1940_1470_635)
      if(strlen((char*)sNeurosurgery[0].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sNeurosurgery[0].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sNeurosurgery[1].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sNeurosurgery[1].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sNeurosurgery[2].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sNeurosurgery[2].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, (uint8_t*)dispBuf);
      }
      //方案4-15禁止选择
      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_0, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_1, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_2, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_3, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_4, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_5, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_6, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_7, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_8, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_9, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_10, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_11, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_12, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_13, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_14, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_15, false);
      BatchEnd();

      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, false);
      BatchEnd();
#endif
      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE, false);
      SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE,false);

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE, false);
      SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE,false);

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_RENAME, false);
      break;
    }
    case SCHEME_DERMATOLOGY:{
      SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_CLASSIFY, "- Dermatology");
      if(strlen((char*)sDermatology[0].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sDermatology[0].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sDermatology[1].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sDermatology[1].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sDermatology[2].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sDermatology[2].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sDermatology[3].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sDermatology[3].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sDermatology[4].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sDermatology[4].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sDermatology[5].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sDermatology[5].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sDermatology[6].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sDermatology[6].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sDermatology[7].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sDermatology[7].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sDermatology[8].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sDermatology[8].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, (uint8_t*)dispBuf);
      }
      //方案8-15禁止选择
      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_0, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_1, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_2, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_3, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_4, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_5, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_6, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_7, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_8, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_9, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_10, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_11, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_12, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_13, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_14, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_15, false);
      BatchEnd();

      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, false);
      BatchEnd();

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE, false);
      SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE,false);

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE, false);
      SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE,false);

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_RENAME, false);
      break;
    }
    case SCHEME_LIPOSUCTION:{
      SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_CLASSIFY, "- Liposuction");
      if(strlen((char*)sLiposuction[0].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sLiposuction[0].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sLiposuction[1].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sLiposuction[1].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sLiposuction[2].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sLiposuction[2].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sLiposuction[3].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sLiposuction[3].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sLiposuction[4].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sLiposuction[4].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sLiposuction[5].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sLiposuction[5].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sLiposuction[6].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sLiposuction[6].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, (uint8_t*)dispBuf);
      }
      //方案7-15禁止选择
      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_0, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_1, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_2, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_3, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_4, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_5, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_6, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_7, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_8, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_9, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_10, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_11, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_12, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_13, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_14, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_15, false);
      BatchEnd();

      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, false);
      BatchEnd();

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE, false);
      SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE,false);

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE, false);
      SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE,false);

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_RENAME, false);
      break;
    }
    case SCHEME_DENTISTRY:{
      SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_CLASSIFY, "- Dentistry");
      if(index < 16){//方案0-15
        if(strlen((char*)sDentistry[0].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[0].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[1].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[1].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[2].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[2].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[3].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[3].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[4].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[4].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[5].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[5].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[6].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[6].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[7].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[7].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[8].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[8].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[9].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[9].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[10].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[10].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[11].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[11].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[12].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[12].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[13].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[13].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[14].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[14].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[15].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[15].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, (uint8_t*)dispBuf);
        }
        //方案0-15禁止选择
        BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_0, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_1, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_2, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_3, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_4, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_5, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_6, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_7, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_8, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_9, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_10, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_11, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_12, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_13, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_14, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_15, true);
        BatchEnd();

        BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, true);
        BatchEnd();

        SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE, false);
        SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE,false);

        SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE, true);
        SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE,true);

        SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_RENAME, false);
      }
      else{
        if(strlen((char*)sDentistry[16].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[16].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[17].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[17].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[18].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[18].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[19].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[19].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[20].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[20].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[21].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[21].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, (uint8_t*)dispBuf);
        }
        if(strlen((char*)sDentistry[22].name) <= CONFIG_SCHEME_NAME_SIZE){
          strcpy(dispBuf, (char*)(sDentistry[22].name));
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, (uint8_t*)dispBuf);
        }
        //方案0-15禁止选择
        BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_0, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_1, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_2, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_3, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_4, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_5, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_6, true);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_7, false);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_8, false);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_9, false);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_10, false);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_11, false);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_12, false);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_13, false);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_14, false);
        BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_15, false);
        BatchEnd();
        BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, true);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, false);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, false);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, false);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, false);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, false);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, false);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, false);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, false);
        BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, false);
        BatchEnd();
        SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE, true);
        SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE,true);

        SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE, false);
        SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE,false);

        SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_RENAME, false);
      }
      break;
    }
    case SCHMEM_THERAPY:{
      SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_CLASSIFY, "- Therapy");
#if defined(APP_CONFIG_WAVE_1470_980_635)
      if(strlen((char*)sTherapy[0].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sTherapy[0].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sTherapy[1].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sTherapy[1].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sTherapy[2].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sTherapy[2].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sTherapy[3].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sTherapy[3].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sTherapy[4].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sTherapy[4].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sTherapy[5].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sTherapy[5].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sTherapy[6].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sTherapy[6].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sTherapy[7].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sTherapy[7].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, (uint8_t*)dispBuf);
      }
      //方案8-15禁止选择
      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_0, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_1, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_2, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_3, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_4, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_5, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_6, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_7, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_8, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_9, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_10, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_11, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_12, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_13, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_14, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_15, false);
      BatchEnd();

      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, false);
      BatchEnd();
#endif
#if defined(APP_CONFIG_WAVE_1470_635) || defined(APP_CONFIG_WAVE_1940_1470_635)
      if(strlen((char*)sTherapy[0].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sTherapy[0].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sTherapy[1].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sTherapy[1].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sTherapy[2].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sTherapy[2].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, (uint8_t*)dispBuf);
      }
      //方案8-15禁止选择
      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_0, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_1, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_2, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_3, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_4, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_5, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_6, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_7, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_8, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_9, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_10, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_11, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_12, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_13, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_14, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_15, false);
      BatchEnd();

      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, false);
      BatchEnd();
#endif
      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE, false);
      SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE,false);

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE, false);
      SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE,false);

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_RENAME, false);
      break;
    }
    case SCHEME_ENDOLIFT:{
#if defined(APP_CONFIG_WAVE_1470_635) || defined(APP_CONFIG_WAVE_1940_1470_635)
      SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_CLASSIFY, "- Endolift");
      if(strlen((char*)sEndolift[0].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sEndolift[0].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sEndolift[1].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sEndolift[1].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sEndolift[2].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sEndolift[2].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sEndolift[3].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sEndolift[3].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sEndolift[4].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sEndolift[4].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sEndolift[5].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sEndolift[5].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sEndolift[6].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sEndolift[6].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sEndolift[7].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sEndolift[7].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sEndolift[8].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sEndolift[8].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sEndolift[9].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sEndolift[9].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, (uint8_t*)dispBuf);
      }
      if(strlen((char*)sEndolift[10].name) <= CONFIG_SCHEME_NAME_SIZE){
        strcpy(dispBuf, (char*)(sEndolift[10].name));
        SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, (uint8_t*)dispBuf);
      }
      //方案8-15禁止选择
      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_0, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_1, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_2, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_3, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_4, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_5, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_6, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_7, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_8, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_9, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_10, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_11, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_12, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_13, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_14, false);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_15, false);
      BatchEnd();

      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, false);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, false);
      BatchEnd();

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE, false);
      SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE,false);

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE, false);
      SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE,false);

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_RENAME, false);
#endif
      break;

    }
    case SCHEME_CUSTIOM:{
#if defined(APP_CONFIG_WAVE_1470_980_635)
      SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_CLASSIFY, "- Custom");
#endif

#if defined(APP_CONFIG_WAVE_1470_635) || defined(APP_CONFIG_WAVE_1940_1470_635)
      SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_CLASSIFY, "- Custom");
#endif
      if(index < 16){
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_0])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_0], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_1])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_1], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_2])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_2], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_3])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_3], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_4])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_4], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_5])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_5], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_6])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_6], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_7])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_7], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_8])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_8], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_9])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_9], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_10])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_10], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_11])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_11], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_12])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_12], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_13])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_13], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_14])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_14], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_15])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_15], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, (uint8_t*)dispBuf);
        }
        SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE, false);
        SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE,false);

        SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE, true);
        SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE,true);
      }
      else{
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_16])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_16], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_17])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_17], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_18])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_18], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_19])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_19], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_20])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_20], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_21])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_21], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_22])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_22], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_23])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_23], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_24])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_24], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_25])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_25], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_26])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_26], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_27])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_27], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_28])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_28], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_29])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_29], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_30])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_30], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, (uint8_t*)dispBuf);
        }
        if(strlen((char*)(&FDRAM1[FD_SCHEME_START_31])) <= CONFIG_SCHEME_NAME_SIZE){
          memcpy(dispBuf, (char*)&FDRAM1[FD_SCHEME_START_31], CONFIG_SCHEME_NAME_SIZE);
          SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, (uint8_t*)dispBuf);
        }
        SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE, true);
        SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_LAST_PAGE,true);

        SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE, false);
        SetControlVisiable(GDDC_PAGE_SCHEME_DETAIL,GDDC_PAGE_SCHEME_DETAIL_KEY_NEXT_PAGE,false);
      }
      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_0, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_1, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_2, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_3, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_4, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_5, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_6, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_7, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_8, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_9, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_10, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_11, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_12, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_13, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_14, true);
      BatchSetEnable(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_15, true);
      BatchEnd();

      BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_1, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_2, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_3, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_4, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_5, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_6, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_7, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_8, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_9, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_10, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_11, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_12, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_13, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_14, true);
      BatchSetVisible(GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_15, true);
      BatchEnd();

      SetControlEnable(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_KEY_RENAME, true);
      break;
    }
    default:{break;}
  }
  unselectSchemeAll();
  SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_DETAIL0, (uint8_t*)"");
  SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_DETAIL1, (uint8_t*)"");
}

void updateInformationDisplay(void){//更新信息界面显示
  char dispBuf[CONFIG_DCHMI_DISKBUF_SIZE];
  char *pMain, *pMonir;
  SetTextValue(GDDC_PAGE_INFORMATION, GDDC_PAGE_INFORMATION_TEXT_TYPE, (uint8_t*)info_msg.TYPE);

  memset(dispBuf, 0x0,sizeof(dispBuf));
  sprintf(dispBuf, "SN: %s", (uint8_t*)deviceConfig.serialNumber);
  SetTextValue(GDDC_PAGE_INFORMATION, GDDC_PAGE_INFORMATION_TEXT_SN, (uint8_t*)dispBuf);
  SetTextValue(GDDC_PAGE_INFORMATION, GDDC_PAGE_INFORMATION_TEXT_LASER_WAVELENGTH, (uint8_t*)info_msg.WAVELENGTH);
  SetTextValue(GDDC_PAGE_INFORMATION, GDDC_PAGE_INFORMATION_TEXT_MAX_LASER_POWER, (uint8_t*)info_msg.LASER_POWER);

  memset(dispBuf, 0x0,sizeof(dispBuf));
  sprintf(dispBuf, "%s", (char*)HW_VERSION);
  SetTextValue(GDDC_PAGE_INFORMATION, GDDC_PAGE_INFORMATION_TEXT_HARDWARE_VERSION, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0,sizeof(dispBuf));
  pMain = (char*)(BOOTLOAD_MAIN_ADDRESS);
  pMonir = (char*)(BOOTLOAD_MINOR_ADDRESS);
  if((*pMain >='0' && *pMain <= '9') && (*pMonir >= '0' && *pMonir <= '9')){
    sprintf(dispBuf, "%s %s  Bootload Ver: %c.%c", (char*)SW_VERSION, (char*)FW_VERSION_GIT, *pMain, *pMonir);
    SetTextValue(GDDC_PAGE_INFORMATION, GDDC_PAGE_INFORMATION_TEXT_SOFTWARE_VERSION, (uint8_t*)dispBuf);
  }
  else{
    sprintf(dispBuf, "%s %s; No Bootload!!!", (char*)SW_VERSION, (char*)FW_VERSION_GIT);
    SetTextValue(GDDC_PAGE_INFORMATION, GDDC_PAGE_INFORMATION_TEXT_SOFTWARE_VERSION, (uint8_t*)dispBuf);
  }

  memset(dispBuf, 0x0,sizeof(dispBuf));
  sprintf(dispBuf, "MANUFACTURE DATE: %4d-%2d-%2d", deviceConfig.mfg_year, deviceConfig.mfg_month, deviceConfig.mfg_day);
  SetTextValue(GDDC_PAGE_INFORMATION, GDDC_PAGE_INFORMATION_TEXT_MANUFACTURE_DATE, (uint8_t*)dispBuf);

  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "UUID: %08X%08X%08X", UniqueId[0], UniqueId[1], UniqueId[2]);
  SetTextValue(GDDC_PAGE_INFORMATION, GDDC_PAGE_INFORMATION_TEXT_UUID, (uint8_t*)dispBuf);
}
void returnStandbyDisplay(void){//统一返回STANDBY页面:状态机切回待机并刷新待机页显示
  NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_STANDBY;
  NVRAM0[EM_DC_PAGE] = GDDC_PAGE_STANDBY;//显式指定待机页,不依赖寄存器可能已被覆盖的旧值
  updateStandbyDisplay();//先刷新目标页面控件(指令带screen id,可预刷新后台页面)
  SetScreen(NVRAM0[EM_DC_PAGE]);//再切换页面,切换时控件已是最新内容,避免上一页控件残留
}
void clearReleaseTimeEnergy(void){//清除发射时间与能量显示
  CLRD(EM_LASER_RELEASE_TIME);
  CLRD(EM_LASER_TRIG_TIME);
  CLRD(EM_LASER_RELEASE_ENERGY);
  updateReleaseTimeEnergy();
}
void updateReleaseTimeEnergy(void){//刷新发射时间能量
  uint8_t minute;
  uint8_t seconds;
  int32_t temp0, temp1, temp2, temp3, temp4, temp5;
  char dispBuf1[CONFIG_DCHMI_DISKBUF_SIZE];
  int32_t *p;
  memset(dispBuf1, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  temp0 = *((int32_t*)&NVRAM0[EM_LASER_TRIG_TIME]);//激光打开时间计数(20ms/计数)
  temp0 = temp0 / 50;//折算秒: 20ms x N / 1000 = N/50(见AI_RULES第21章, 禁改/100)
  minute = temp0 / 60;
  seconds = temp0 % 60;
  sprintf(dispBuf1, "%3d:%02d", minute, seconds);//00:00

  SetTextValue(GDDC_PAGE_READY, GDDC_PAGE_READY_TEXT_TREATMENT_TIME, (uint8_t*)dispBuf1);
  treatmentLog.releaseTime = temp0;//发射时间 单位秒
  if(NVRAM0[EM_LASER_PULSE_MODE] == LASER_MODE_CW){//连续模式能量计算
    temp2 = temp0 * NVRAM0[EM_LASER_POWER_TOTAL];//计算发射能量
  }
  if(NVRAM0[EM_LASER_PULSE_MODE] == LASER_MODE_MP){//脉冲模式能量计算
    if(NVRAM0[EM_LASER_POSWIDTH] < 1000 || NVRAM0[EM_LASER_NEGWIDTH] < 1000){//采用计算法
      temp3 = NVRAM0[EM_LASER_POSWIDTH];
      temp4 = NVRAM0[EM_LASER_NEGWIDTH];
      temp2 = temp0 * NVRAM0[EM_LASER_POWER_TOTAL] * temp3 / (temp3 + temp4);
    }
    else{//只计算正脉宽能量
      temp3 = NVRAM0[EM_LASER_POSWIDTH];temp3 = temp3 / 1000;
      temp4 = NVRAM0[EM_LASER_NEGWIDTH];temp4 = temp4 / 1000;

      temp1 = temp0 / (temp3 + temp4);
      temp5 = temp0 % (temp3 + temp4);
      temp2 = temp1 * NVRAM0[EM_LASER_POWER_TOTAL] * temp3;
      if(temp5 <= temp3){
        temp2 += temp5 * NVRAM0[EM_LASER_POWER_TOTAL];
      }
      else{
        temp2 += temp3 * NVRAM0[EM_LASER_POWER_TOTAL];
      }
    }
  }
  if(temp2 < 0){
    temp2 = 0;
  }
  if(temp2 >= INT32_MAX){
    temp2 = INT32_MAX;
  }
  p = (int32_t*)(&NVRAM0[EM_LASER_RELEASE_ENERGY]);
  *p = temp2;
  sprintf(dispBuf1, "%11.1f J", ((float)temp2 / 10));//00:00
  SetTextValue(GDDC_PAGE_READY, GDDC_PAGE_READY_TEXT_ENERGY, (uint8_t*)dispBuf1);
  treatmentLog.releaseEnergy = temp2;//已发射能量(0.1J, decijoule; 与EM_LASER_RELEASE_ENERGY同源, 显示时除以10保留1位小数)
}
// CAN 外设报警(§8.3/§8.4) → 主报警条码。判定/去抖在 sPlcCanDevMgr, 这里只做码映射, 主报警优先级:
//   E70 离线 > E75 测温无效 > E74 抽拉故障 > E71 不兼容 > E78 能力缺失 > E73 功耗超限
// 未开 CAN 的板子恒返回 ERR_NO_ERROR(编译期剪掉, 不占 ROM)。
static MSG_ID_T canDevAlarmMsg(void){
#if CONFIG_BOARD_HAS_CAN
  switch(sPlcCanDevMgrAlarm()){
    case SPLC_CANDEV_ALARM_OFFLINE:
      return ERR_CAN_DEV_OFFLINE;
    case SPLC_CANDEV_ALARM_TEMP_INVALID:
      return ERR_CAN_DEV_TEMP_INVALID;
    case SPLC_CANDEV_ALARM_PULLER_FAULT:
      return ERR_CAN_DEV_PULLER_FAULT;
    case SPLC_CANDEV_ALARM_INCOMPAT:
      return ERR_CAN_DEV_INCOMPAT;
    case SPLC_CANDEV_ALARM_CAP:
      return ERR_CAN_DEV_CAP_MISSING;
    case SPLC_CANDEV_ALARM_POWER:
      return ERR_CAN_DEV_POWER;
    default:
      return ERR_NO_ERROR;
  }
#else
  return ERR_NO_ERROR;
#endif
}

void updateWarnMsgDisplay(MSG_ID_T id){//更新警号显示框
  const char *msg;
// switch(NVRAM0[DM_LANGUAGE]){
//  case LANGUAGE_CODE_EN:{
//   break;
//  }
//  case LANGUAGE_CODE_GB:{
//   break;
//  }
//  default:{
//   break;
//  }
// }
  if((MsgId != id) || (NVRAM0[EM_DC_PAGE] != NVRAM1[EM_DC_PAGE])){
    msg = getErrorString(id);
    SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_WARN, (uint8_t*)msg);
    MsgId = id;
  }
}

void updateSchemeInfo(int16_t classify, int16_t index){//更新SCHEME 详细参数
  char dispBuf1[CONFIG_DCHMI_DISKBUF_SIZE], dispBuf2[CONFIG_DCHMI_DISKBUF_SIZE];
  int16_t mode, select;
  int16_t power_ch0, power_ch1, power_ch2, posWidth, negWidth;
  memset(dispBuf1, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  memset(dispBuf2, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  switch(classify){
#if defined(APP_CONFIG_WAVE_1470_635) || defined(APP_CONFIG_WAVE_1470_980_635) || defined(APP_CONFIG_WAVE_1940_1470_635)
    case SCHEME_PHLEBOLOGY:{
      if(index > (CONFIG_PHLEBOLOGY_SIZE - 1)){
        index = (CONFIG_PHLEBOLOGY_SIZE - 1);
      }
      select = sPhlebology[index].channel;
      power_ch0 = sPhlebology[index].power_ch0;
      power_ch1 = sPhlebology[index].power_ch1;
      power_ch2 = sPhlebology[index].power_ch2;
      posWidth = sPhlebology[index].poswidth;
      negWidth = sPhlebology[index].negwidth;
      mode = sPhlebology[index].pulse_mode;
      break;
    }
    case SCHEME_PROCTOLOGY:{
      if(index > (CONFIG_PROCTOLOGY_SIZE - 1)){
        index = (CONFIG_PROCTOLOGY_SIZE - 1);
      }
      select = sProctology[index].channel;
      power_ch0 = sProctology[index].power_ch0;
      power_ch1 = sProctology[index].power_ch1;
      power_ch2 = sProctology[index].power_ch2;
      posWidth = sProctology[index].poswidth;
      negWidth = sProctology[index].negwidth;
      mode = sProctology[index].pulse_mode;
      break;
    }
    case SCHEME_GYNECOLOGY:{
      if(index > (CONFIG_GYNECOLOGY_SIZE - 1)){
        index = (CONFIG_GYNECOLOGY_SIZE - 1);
      }
      select = sGynecology[index].channel;
      power_ch0 = sGynecology[index].power_ch0;
      power_ch1 = sGynecology[index].power_ch1;
      power_ch2 = sGynecology[index].power_ch2;
      posWidth = sGynecology[index].poswidth;
      negWidth = sGynecology[index].negwidth;
      mode = sGynecology[index].pulse_mode;
      break;
    }
    case SCHEME_ENT:{
      if(index > (CONFIG_ENT_SIZE - 1)){
        index = (CONFIG_ENT_SIZE - 1);
      }
      select = sENT[index].channel;
      power_ch0 = sENT[index].power_ch0;
      power_ch1 = sENT[index].power_ch1;
      power_ch2 = sENT[index].power_ch2;
      posWidth = sENT[index].poswidth;
      negWidth = sENT[index].negwidth;
      mode = sENT[index].pulse_mode;
      break;
    }
    case SCHEME_NEUROSURGERY:{
      if(index > (CONFIG_NEUROSURGERY_SIZE - 1)){
        index = (CONFIG_NEUROSURGERY_SIZE - 1);
      }
      select = sNeurosurgery[index].channel;
      power_ch0 = sNeurosurgery[index].power_ch0;
      power_ch1 = sNeurosurgery[index].power_ch1;
      power_ch2 = sNeurosurgery[index].power_ch2;
      posWidth = sNeurosurgery[index].poswidth;
      negWidth = sNeurosurgery[index].negwidth;
      mode = sNeurosurgery[index].pulse_mode;
      break;
    }
    case SCHEME_DERMATOLOGY:{
      if(index > (CONFIG_DERMATOLOGY_SIZE - 1)){
        index = (CONFIG_DERMATOLOGY_SIZE - 1);
      }
      select = sDermatology[index].channel;
      power_ch0 = sDermatology[index].power_ch0;
      power_ch1 = sDermatology[index].power_ch1;
      power_ch2 = sDermatology[index].power_ch2;
      posWidth = sDermatology[index].poswidth;
      negWidth = sDermatology[index].negwidth;
      mode = sDermatology[index].pulse_mode;
      break;
    }
    case SCHEME_LIPOSUCTION:{
      if(index > (CONFIG_LIPOSUCTION_SIZE - 1)){
        index = (CONFIG_LIPOSUCTION_SIZE - 1);
      }
      select = sLiposuction[index].channel;
      power_ch0 = sLiposuction[index].power_ch0;
      power_ch1 = sLiposuction[index].power_ch1;
      power_ch2 = sLiposuction[index].power_ch2;
      posWidth = sLiposuction[index].poswidth;
      negWidth = sLiposuction[index].negwidth;
      mode = sLiposuction[index].pulse_mode;
      break;
    }
    case SCHEME_DENTISTRY:{
      if(index > (CONFIG_DENTISTRY_SIZE - 1)){
        index = (CONFIG_DENTISTRY_SIZE - 1);
      }
      select = sDentistry[index].channel;
      power_ch0 = sDentistry[index].power_ch0;
      power_ch1 = sDentistry[index].power_ch1;
      power_ch2 = sDentistry[index].power_ch2;
      posWidth = sDentistry[index].poswidth;
      negWidth = sDentistry[index].negwidth;
      mode = sDentistry[index].pulse_mode;
      break;
    }
    case SCHMEM_THERAPY:{
      if(index > (CONFIG_THERAPY_SIZE - 1)){
        index = (CONFIG_THERAPY_SIZE - 1);
      }
      select = sTherapy[index].channel;
      power_ch0 = sTherapy[index].power_ch0;
      power_ch1 = sTherapy[index].power_ch1;
      power_ch2 = sTherapy[index].power_ch2;
      posWidth = sTherapy[index].poswidth;
      negWidth = sTherapy[index].negwidth;
      mode = sTherapy[index].pulse_mode;
      break;
    }
    // 1470+980+635 预设方案集没有 Endolift 类目(sEndolift 未在该方案集文件里定义): 与方案详情页同条件排除
#if defined(APP_CONFIG_WAVE_1470_635) || defined(APP_CONFIG_WAVE_1940_1470_635)
    case SCHEME_ENDOLIFT:{
      if(index > (CONFIG_ENDOLIFT_SIZE - 1)){
        index = (CONFIG_ENDOLIFT_SIZE - 1);
      }
      select = sEndolift[index].channel;
      power_ch0 = sEndolift[index].power_ch0;
      power_ch1 = sEndolift[index].power_ch1;
      power_ch2 = sEndolift[index].power_ch2;
      posWidth = sEndolift[index].poswidth;
      negWidth = sEndolift[index].negwidth;
      mode = sEndolift[index].pulse_mode;
      break;
    }
#endif
#endif
    case SCHEME_CUSTIOM:{
      if(index < 0)
        index = 0;
      if(index > CONFIG_HMI_SCHEME_NUM)
        index = CONFIG_HMI_SCHEME_NUM;
      select = FDRAM1[index * 64 + FD_LASER_CHANNEL_SELECT];
      power_ch0 = FDRAM1[index * 64 + FD_LASER_POWER_CH0];
      power_ch1 = FDRAM1[index * 64 + FD_LASER_POWER_CH1];
      power_ch2 = FDRAM1[index * 64 + FD_LASER_POWER_CH2];
      posWidth = FDRAM1[index * 64 + FD_LASER_POSWIDTH];
      negWidth = FDRAM1[index * 64 + FD_LASER_NEGWIDTH];
      mode = FDRAM1[index * 64 + FD_LASER_PULSE_MODE];
      break;
    }
    default:break;
  }
  switch(select){
    case LASER_CHANNEL_CH0:{
#if defined(APP_CONFIG_WAVE_1470_635) || defined(APP_CONFIG_WAVE_1470_980_635)
      sprintf(dispBuf1, "1470nm: %3.1fW", ((float)power_ch0 / 10.0F));
#endif

#if defined(APP_CONFIG_WAVE_1940_635)
      sprintf(dispBuf1, "1940nm: %3.1fW", ((float)power_ch0 / 10.0F));
#endif

#if defined(APP_CONFIG_WAVE_450_980)
      sprintf(dispBuf1, "450nm: %3.1fW", ((float)power_ch0 / 10.0F));
#endif
#if defined(APP_CONFIG_WAVE_1940_1470_635)
      sprintf(dispBuf1, "1940nm: %3.1fW", ((float)power_ch0 / 10.0F));
#endif

      if(mode == LASER_MODE_CW){
        sprintf(dispBuf2, "Mode: CW");
      }
      if(mode == LASER_MODE_MP){
        sprintf(dispBuf2, "Mode: Pulse, On: %dmS, Off: %dmS", posWidth, negWidth);
      }
      break;
    }
    case LASER_CHANNEL_CH1:{
#if defined(APP_CONFIG_WAVE_1940_1470_635)
      sprintf(dispBuf1, "1470nm: %3.1fW", ((float)power_ch1 / 10.0F));
#else
      sprintf(dispBuf1, "980nm: %3.1fW", ((float)power_ch1 / 10.0F));
#endif
      if(mode == LASER_MODE_CW){
        sprintf(dispBuf2, "Mode: CW");
      }
      if(mode == LASER_MODE_MP){
        sprintf(dispBuf2, "Mode: Pulse, On: %dmS, Off: %dmS", posWidth, negWidth);
      }
      break;
    }
    case    LASER_CHANNEL_CH2:{
      sprintf(dispBuf1, "635nm: %3.1fW", ((float)power_ch2 / 10.0F));
      if(mode == LASER_MODE_CW){
        sprintf(dispBuf2, "Mode: CW");
      }
      if(mode == LASER_MODE_MP){
        sprintf(dispBuf2, "Mode: Pulse, On: %dmS, Off: %dmS", posWidth, negWidth);
      }
      break;
    }
    default:break;
  }
  SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_DETAIL0, (uint8_t*)dispBuf1);
  SetTextValue(GDDC_PAGE_SCHEME_DETAIL, GDDC_PAGE_SCHEME_DETAIL_TEXT_DETAIL1, (uint8_t*)dispBuf2);
}

void unselectSchemeNum(int16_t index){//反选方案条
  if(index >= 16){
    index = index - 16;
  }
  SetButtonValue(GDDC_PAGE_SCHEME_DETAIL, (GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_0 + index), 0x0);
}
void seletcSchemeNum(int16_t classify, int16_t index){//选中方案条
  if(index >= 16){
    SetButtonValue(GDDC_PAGE_SCHEME_DETAIL, (GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_0 + index - 16), 0x1);
  }
  else{
    SetButtonValue(GDDC_PAGE_SCHEME_DETAIL, (GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_0 + index), 0x1);
  }
  updateSchemeInfo(classify, index);
}
void unselectSchemeAll(void){//反选第一页全部方案条
  BatchBegin(GDDC_PAGE_SCHEME_DETAIL);
  BatchSetButtonValue(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_0, 0x0);
  BatchSetButtonValue(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_1, 0x0);
  BatchSetButtonValue(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_2, 0x0);
  BatchSetButtonValue(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_3, 0x0);
  BatchSetButtonValue(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_4, 0x0);
  BatchSetButtonValue(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_5, 0x0);
  BatchSetButtonValue(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_6, 0x0);
  BatchSetButtonValue(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_7, 0x0);
  BatchSetButtonValue(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_8, 0x0);
  BatchSetButtonValue(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_9, 0x0);
  BatchSetButtonValue(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_10, 0x0);
  BatchSetButtonValue(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_11, 0x0);
  BatchSetButtonValue(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_12, 0x0);
  BatchSetButtonValue(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_13, 0x0);
  BatchSetButtonValue(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_14, 0x0);
  BatchSetButtonValue(GDDC_PAGE_SCHEME_DETAIL_KEY_SELECT_15, 0x0);
  BatchEnd();
}
void readyPageTouchEnable(int8_t enable){//Ready page->adjust key touch
  SetControlEnable(GDDC_PAGE_READY, GDDC_PAGE_READY_KEY_ACOUSTIC_ENERGY_ADD, enable);
  SetControlEnable(GDDC_PAGE_READY, GDDC_PAGE_READY_KEY_ACOUSTIC_ENERGY_INC, enable);
  SetControlEnable(GDDC_PAGE_READY, GDDC_PAGE_READY_KEY_ACOUSTIC_TIME_ADD, enable);
  SetControlEnable(GDDC_PAGE_READY, GDDC_PAGE_READY_KEY_ACOUSTIC_TIME_INC, enable);
}
void readyAcousticKeyHandler(void){//READY页提示音四键事件处理(长按自加/自减+显示刷新)
  if(LDP(R_READY_KEY_ACOUSTIC_ENERGY_ADD_DOWN)){
    addAcousticEnergy();
    updateAcousticDisplay();
  }
  if(LD(R_READY_KEY_ACOUSTIC_ENERGY_ADD_DOWN)){
    T10MS(T10MS_ACOUSTIC_ENERGY_ADD_KEYDOWN_DELAY, true, CONFIG_KEY_REPEAT_DELAY_TIME);
    if(LD(T_10MS_START * 16 + T10MS_ACOUSTIC_ENERGY_ADD_KEYDOWN_DELAY)){
      if(LDP(SPCOIL_PS100MS) || LDN(SPCOIL_PS100MS)){
        addAcousticEnergy();
        if(NVRAM0[EM_ACOUSTIC_ENERGY] >= NVRAM0[EM_ACOUSTIC_ENERGY_MAX]){//达到最大值后停止自加
          NVRAM0[EM_ACOUSTIC_ENERGY] = NVRAM0[EM_ACOUSTIC_ENERGY_MAX];
          RRES(R_READY_KEY_ACOUSTIC_ENERGY_ADD_DOWN);
          T10MS(T10MS_ACOUSTIC_ENERGY_ADD_KEYDOWN_DELAY, false, CONFIG_KEY_REPEAT_DELAY_TIME);
        }
        updateAcousticDisplay();
      }
    }
  }
  if(LD(R_READY_KEY_ACOUSTIC_ENERGY_ADD_UP)){
    RRES(R_READY_KEY_ACOUSTIC_ENERGY_ADD_DOWN);
    T10MS(T10MS_ACOUSTIC_ENERGY_ADD_KEYDOWN_DELAY, false, CONFIG_KEY_REPEAT_DELAY_TIME);
    RRES(R_READY_KEY_ACOUSTIC_ENERGY_ADD_UP);
  }
  if(LDP(R_READY_KEY_ACOUSTIC_ENERGY_DEC_DOWN)){
    decAcousticEnergy();
    updateAcousticDisplay();
  }
  if(LD(R_READY_KEY_ACOUSTIC_ENERGY_DEC_DOWN)){
    T10MS(T10MS_ACOUSTIC_ENERGY_DEC_KEYDOWN_DELAY, true, CONFIG_KEY_REPEAT_DELAY_TIME);
    if(LD(T_10MS_START * 16 + T10MS_ACOUSTIC_ENERGY_DEC_KEYDOWN_DELAY)){
      if(LDP(SPCOIL_PS100MS) || LDN(SPCOIL_PS100MS)){
        decAcousticEnergy();
        if(NVRAM0[EM_ACOUSTIC_ENERGY] <= NVRAM0[EM_ACOUSTIC_ENERGY_MIN]){//达到最大值后停止自加
          NVRAM0[EM_ACOUSTIC_ENERGY] = NVRAM0[EM_ACOUSTIC_ENERGY_MIN];
          RRES(R_READY_KEY_ACOUSTIC_ENERGY_DEC_DOWN);
          T10MS(T10MS_ACOUSTIC_ENERGY_DEC_KEYDOWN_DELAY, false, CONFIG_KEY_REPEAT_DELAY_TIME);
        }
        updateAcousticDisplay();
      }
    }
  }
  if(LD(R_READY_KEY_ACOUSTIC_ENERGY_DEC_UP)){
    RRES(R_READY_KEY_ACOUSTIC_ENERGY_DEC_DOWN);
    T10MS(T10MS_ACOUSTIC_ENERGY_DEC_KEYDOWN_DELAY, false, CONFIG_KEY_REPEAT_DELAY_TIME);
    RRES(R_READY_KEY_ACOUSTIC_ENERGY_DEC_UP);
  }
  if(LDP(R_READY_KEY_ACOUSTIC_TIME_ADD_DOWN)){
    addAcousticTime();
    updateAcousticDisplay();
  }
  if(LD(R_READY_KEY_ACOUSTIC_TIME_ADD_DOWN)){
    T10MS(T10MS_ACOUSTIC_TIME_ADD_KEYDOWN_DELAY, true, CONFIG_KEY_REPEAT_DELAY_TIME);
    if(LD(T_10MS_START * 16 + T10MS_ACOUSTIC_TIME_ADD_KEYDOWN_DELAY)){
      if(LDP(SPCOIL_PS100MS) || LDN(SPCOIL_PS100MS)){
        addAcousticTime();
        if(NVRAM0[EM_ACOUSTIC_TIME] >= NVRAM0[EM_ACOUSTIC_TIME_MAX]){//达到最大值后停止自加
          NVRAM0[EM_ACOUSTIC_TIME] = NVRAM0[EM_ACOUSTIC_TIME_MAX];
          RRES(R_READY_KEY_ACOUSTIC_TIME_ADD_DOWN);
          T10MS(T10MS_ACOUSTIC_TIME_ADD_KEYDOWN_DELAY, false, CONFIG_KEY_REPEAT_DELAY_TIME);
        }
        updateAcousticDisplay();
      }
    }
  }
  if(LD(R_READY_KEY_ACOUSTIC_TIME_ADD_UP)){
    RRES(R_READY_KEY_ACOUSTIC_TIME_ADD_DOWN);
    T10MS(T10MS_ACOUSTIC_TIME_ADD_KEYDOWN_DELAY, false, CONFIG_KEY_REPEAT_DELAY_TIME);
    RRES(R_READY_KEY_ACOUSTIC_TIME_ADD_UP);
  }
  if(LDP(R_READY_KEY_ACOUSTIC_TIME_DEC_DOWN)){
    decAcousticTime();
    updateAcousticDisplay();
  }
  if(LD(R_READY_KEY_ACOUSTIC_TIME_DEC_DOWN)){
    T10MS(T10MS_ACOUSTIC_TIME_DEC_KEYDOWN_DELAY, true, CONFIG_KEY_REPEAT_DELAY_TIME);
    if(LD(T_10MS_START * 16 + T10MS_ACOUSTIC_TIME_DEC_KEYDOWN_DELAY)){
      if(LDP(SPCOIL_PS100MS) || LDN(SPCOIL_PS100MS)){
        decAcousticTime();
        if(NVRAM0[EM_ACOUSTIC_TIME] <= NVRAM0[EM_ACOUSTIC_TIME_MIN]){//达到最大值后停止自加
          NVRAM0[EM_ACOUSTIC_TIME] = NVRAM0[EM_ACOUSTIC_TIME_MIN];
          RRES(R_READY_KEY_ACOUSTIC_TIME_DEC_DOWN);
          T10MS(T10MS_ACOUSTIC_TIME_DEC_KEYDOWN_DELAY, false, CONFIG_KEY_REPEAT_DELAY_TIME);
        }
        updateAcousticDisplay();
      }
    }
  }
  if(LD(R_READY_KEY_ACOUSTIC_TIME_DEC_UP)){
    RRES(R_READY_KEY_ACOUSTIC_TIME_DEC_DOWN);
    T10MS(T10MS_ACOUSTIC_TIME_DEC_KEYDOWN_DELAY, false, CONFIG_KEY_REPEAT_DELAY_TIME);
    RRES(R_READY_KEY_ACOUSTIC_TIME_DEC_UP);
  }
}
void emulatorFswApplyMode(void){//工程模式: 仿真脚踏可见并使能; 正常模式: 隐藏并禁用
  uint8_t engineer = LD(R_ENGINEER_MODE);
  SetControlVisiable(GDDC_PAGE_READY, GDDC_PAGE_READY_KEY_EMULATOR_FSW, engineer);
  SetControlEnable(GDDC_PAGE_READY, GDDC_PAGE_READY_KEY_EMULATOR_FSW, engineer);
  if(engineer == 0U){
    RRES(R_EMULATOR_FSW_PRESS);//离开工程模式: 确保仿真状态清零, 物理脚踏链路恢复
  }
}
void readyKeyTouchEnable(int8_t enable){
  SetControlEnable(GDDC_PAGE_READY, GDDC_PAGE_STANDBY_KEY_STANDBY, enable);
}
void readyKeyValue(int8_t value){
  SetButtonValue(GDDC_PAGE_READY, GDDC_PAGE_STANDBY_KEY_STANDBY, value);
}
void standbyKeyTouchEnable(int8_t enable){//Standby key触摸
  if(enable != standbyKeyTouchEnableStatus){
    SetControlEnable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_STANDBY, enable);
    standbyKeyTouchEnableStatus = enable;
  }
}
void standbyKeyValue(uint8_t value){//设置Standby键值
  SetButtonValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_STANDBY, value);
}
void updateExtralDisplay(void){//更新额外显示
  char dispBuf[CONFIG_DCHMI_DISKBUF_SIZE];
  float freq, averagePower, dutyCycle, totalPower;
  if(NVRAM0[EM_LASER_PULSE_MODE] == LASER_MODE_CW){
    dutyCycle = 1;
    memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
    sprintf(dispBuf, "N/A");
    SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_FREQUENCY, (uint8_t*)dispBuf);
    SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_DUTYCYCLE, (uint8_t*)dispBuf);
    averagePower = (float)(NVRAM0[EM_LASER_POWER_TOTAL]) / 10.0F;
  }
  if(NVRAM0[EM_LASER_PULSE_MODE] == LASER_MODE_MP){
    memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
    freq = 1000.0F / (float)(NVRAM0[EM_LASER_POSWIDTH] + NVRAM0[EM_LASER_NEGWIDTH]);
    sprintf(dispBuf, "%5.2f Hz", freq);
    SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_FREQUENCY, (uint8_t*)dispBuf);

    dutyCycle = (float)NVRAM0[EM_LASER_POSWIDTH] / (float)(NVRAM0[EM_LASER_POSWIDTH] + NVRAM0[EM_LASER_NEGWIDTH]);
    sprintf(dispBuf, "%4.1f %%", dutyCycle * 100.0F);
    SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_DUTYCYCLE, (uint8_t*)dispBuf);
    averagePower = dutyCycle * (float)(NVRAM0[EM_LASER_POWER_TOTAL]) / 10.0F;
  }
  //平均功率显示
  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  switch(NVRAM0[EM_LASER_CHANNEL_SELECT]){
    case LASER_CHANNEL_CH0:{
      averagePower = dutyCycle * (float)(NVRAM0[EM_LASER_POWER_CH0]) / 10.0F;
      break;
    }
    case LASER_CHANNEL_CH1:{
      averagePower = dutyCycle * (float)(NVRAM0[EM_LASER_POWER_CH1]) / 10.0F;
      break;
    }
    case LASER_CHANNEL_CH2:{
      averagePower = dutyCycle * (float)(NVRAM0[EM_LASER_POWER_CH2]) / 10.0F;
      break;
    }
    default:{
      averagePower = dutyCycle * ((float)(NVRAM0[EM_LASER_POWER_CH0]) + (float)NVRAM0[EM_LASER_POWER_CH1] + (float)NVRAM0[EM_LASER_POWER_CH2]) / 10.0F;
      break;
    }
  }
  sprintf(dispBuf, "%3.1f W", averagePower);
  SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_AVERAGE_POWER, (uint8_t*)dispBuf);
  //总功率显示
  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  totalPower = (float)NVRAM0[EM_LASER_POWER_TOTAL] / 10.0F;
  sprintf(dispBuf, "%3.1f W", totalPower);
  SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_TOTAL_POWER, (uint8_t*)dispBuf);
}

void updatePosWidthDisplay(void){//更新正脉宽显示
  char dispBuf[CONFIG_DCHMI_DISKBUF_SIZE];
  if(NVRAM0[EM_LASER_POSWIDTH] < 1000){
    sprintf(dispBuf, "%d ms", NVRAM0[EM_LASER_POSWIDTH]);
  }
  else{
    sprintf(dispBuf, "%d S", (NVRAM0[EM_LASER_POSWIDTH] / 1000));
  }
  SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_POSWIDTH, (uint8_t*)dispBuf);
}
void updateNegWidthDisplay(void){//更新负脉宽显示
  char dispBuf[CONFIG_DCHMI_DISKBUF_SIZE];
  if(NVRAM0[EM_LASER_NEGWIDTH] < 1000){
    sprintf(dispBuf, "%d ms", NVRAM0[EM_LASER_NEGWIDTH]);
  }
  else{
    sprintf(dispBuf, "%d S", (NVRAM0[EM_LASER_NEGWIDTH] / 1000));
  }
  SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_NEGWIDTH, (uint8_t*)dispBuf);
}

// 待机页PATIENT_NAME访问器listTreatmentWriteStandbyPatientName已随病历HMI迁移, 经treatmentHmi.h声明

void updateStandbyDisplay(void){//更新方案显示
  char dispBuf[CONFIG_DCHMI_DISKBUF_SIZE];
  float barValue;
  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  switch(NVRAM0[EM_LASER_CHANNEL_SELECT]){
    case LASER_CHANNEL_CH0:{
      NVRAM0[EM_LASER_POWER_TOTAL] = NVRAM0[EM_LASER_POWER_CH0];
      break;
    }
    case LASER_CHANNEL_CH1:{
      NVRAM0[EM_LASER_POWER_TOTAL] = NVRAM0[EM_LASER_POWER_CH1];
      break;
    }
    case LASER_CHANNEL_CH2:{
      NVRAM0[EM_LASER_POWER_TOTAL] = NVRAM0[EM_LASER_POWER_CH2];
      break;
    }
    default:break;
  }
  if(NVRAM0[EM_LASER_PULSE_MODE] == LASER_MODE_CW){
    SetButtonValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_MODE_CW, true);
    SetButtonValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_MODE_MP, false);

    SetControlVisiable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_POSWIDTH_ADD, false);
    SetControlVisiable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_POSWIDTH_INC, false);
    SetControlVisiable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_NEGWIDTH_ADD, false);
    SetControlVisiable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_NEGWIDTH_INC, false);

    SetControlVisiable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_POSWIDTH, false);
    SetControlVisiable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_NEGWIDTH, false);

    SetControlVisiable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_ICON_MPKEY, false);

    SetControlEnable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_POSWIDTH_ADD, false);
    SetControlEnable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_POSWIDTH_INC, false);
    SetControlEnable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_NEGWIDTH_ADD, false);
    SetControlEnable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_NEGWIDTH_INC, false);

    sprintf(dispBuf, "N/A");
    SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_FREQUENCY, (uint8_t*)dispBuf);
    SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_DUTYCYCLE, (uint8_t*)dispBuf);
  }
  if(NVRAM0[EM_LASER_PULSE_MODE] == LASER_MODE_MP){
    SetButtonValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_MODE_CW, false);
    SetButtonValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_MODE_MP, true);

    SetControlVisiable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_POSWIDTH_ADD, true);
    SetControlVisiable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_POSWIDTH_INC, true);
    SetControlVisiable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_NEGWIDTH_ADD, true);
    SetControlVisiable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_NEGWIDTH_INC, true);

    SetControlVisiable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_POSWIDTH, true);
    SetControlVisiable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_NEGWIDTH, true);

    SetControlVisiable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_ICON_MPKEY, true);

    SetControlEnable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_POSWIDTH_ADD, true);
    SetControlEnable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_POSWIDTH_INC, true);
    SetControlEnable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_NEGWIDTH_ADD, true);
    SetControlEnable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_NEGWIDTH_INC, true);
    updatePosWidthDisplay();
    updateNegWidthDisplay();
  }

  SetProgressValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_PROGRESS_SET_POWER_AIM, NVRAM0[DM_RAIM_BRG]);
  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  if(NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH0){
    sprintf(dispBuf, "%3.1f W\n", ((float)(NVRAM0[EM_LASER_POWER_CH0]) / 10));
    SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_SET_POWER_SEL, (uint8_t*)dispBuf);
    barValue = NVRAM0[EM_LASER_POWER_CH0] * 100.0F / CONFIG_MAX_LASER_POWER_CH0;
    if(barValue <= 2){
      barValue = 2;
    }
    SetProgressValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_PROGRESS_SET_POWER_SEL, (uint32_t)barValue);
    SetButtonValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_SELECT_CH0, true);
    SetButtonValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_SELECT_CH1, false);
    SetButtonValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_SELECT_CH2, false);
  }
#if ((CONFIG_MAX_LASER_POWER_CH1) > 0)//单路配置 CH1 上限为 0: 整段按编译期剔除, 免得 0 做除数
  if(NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH1){
    sprintf(dispBuf, "%3.1f W\n", ((float)(NVRAM0[EM_LASER_POWER_CH1]) / 10));
    SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_SET_POWER_SEL, (uint8_t*)dispBuf);
    barValue = NVRAM0[EM_LASER_POWER_CH1] * 100.0F / CONFIG_MAX_LASER_POWER_CH1;
    if(barValue <= 2){
      barValue = 2;
    }
    SetProgressValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_PROGRESS_SET_POWER_SEL, (uint32_t)barValue);
    SetButtonValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_SELECT_CH0, false);
    SetButtonValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_SELECT_CH1, true);
    SetButtonValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_SELECT_CH2, false);
  }
#endif
  if(NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH2){//635
    sprintf(dispBuf, "%3.1f W\n", ((float)(NVRAM0[EM_LASER_POWER_CH2]) / 10));
    SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_SET_POWER_SEL, (uint8_t*)dispBuf);
    barValue = NVRAM0[EM_LASER_POWER_CH2] * 100.0F / CONFIG_MAX_LASER_POWER_CH2;
    if(barValue <= 2){
      barValue = 2;
    }
    SetProgressValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_PROGRESS_SET_POWER_SEL, (uint32_t)barValue);
    SetButtonValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_SELECT_CH0, false);
    SetButtonValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_SELECT_CH1, false);
    SetButtonValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_SELECT_CH2, true);
  }
  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "%d%%\n", NVRAM0[DM_RAIM_BRG] * 10);
  SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_SET_POWER_AIM, (uint8_t*)dispBuf);
  SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_NAME, (uint8_t*)&NVRAM0[EM_LASER_SCHEME_NAME]);
  listTreatmentWriteStandbyPatientName();//待机页PATIENT_NAME: 经访问器下发当前选中患者名(未选择则显示 no patient selected)
  //引导高亮按键(控件47): 本次运行未点击(EM=0)则显示并使能, 已点击(EM=1)则隐藏并禁用; EM掉电不保持, 每次开机/复位重新显示
  uint8_t hintHidden = (NVRAM0[EM_ENTER_TREATMENT_HINT_HIDDEN] != 0U) ? 1U : 0U;
  SetControlVisiable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_HIGHLIGHT_TREATMENT, hintHidden ? false : true);
  SetControlEnable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_HIGHLIGHT_TREATMENT, hintHidden ? false : true);
  updateExtralDisplay();
}

void updateOptionDisplay(void){//更新选项显示
  if(LD(MR_FOOSWITCH_HAND_SWITCH)){
    SetButtonValue(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_HAND_SWITCH_ON, 0x01);
  }
  else{
    SetButtonValue(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_HAND_SWITCH_ON, 0x00);
  }
  //蜂鸣器声光同步(MR_BEEP_TONE): 屏工程 OPTION 页没有 id=1 控件, 原 SetButtonValue(27,1,...)
  //每次刷新都在向不存在的控件发指令(白占 HMI TX 带宽, 实屏无任何反馈)。保留按键分支与位定义,
  //待屏工程补上该控件后再恢复同步; 当前不做下发, 见 2026-12-12 HMI 控件实测报告。
#if 0
  if(LD(MR_BEEP_TONE)){
    SetButtonValue(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_TONE, 0x01);
  }
  else{
    SetButtonValue(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_TONE, 0x00);
  }
#endif
  //脚踏来源: 两键均为按下置位型(button_style=2), 由软件按选中项置位、并把另一键弹起
  if(LD(MR_FOOTSWITCH_WIRELESS)){
    SetButtonValue(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_FSW_WIRED, 0x00);
    SetButtonValue(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_FSW_WIRELESS, 0x01);
  }
  else{
    SetButtonValue(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_FSW_WIRELESS, 0x00);
    SetButtonValue(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_FSW_WIRED, 0x01);
  }
  BatchBegin(GDDC_PAGE_OPTION);
  BatchSetProgressValue(GDDC_PAGE_OPTION_PROGRESS_BEEP_VOLUME, NVRAM0[DM_BEEM_VOLUME]);//更新BEEM音量进度条
  BatchSetProgressValue(GDDC_PAGE_OPTION_PROGRESS_LCD_BRG, NVRAM0[DM_LCD_BRG]);//更新LCD亮度
  BatchEnd();
  SetTextInt32(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_TEXT_BEEP_VOLUME ,NVRAM0[DM_BEEM_VOLUME], 1, 0);
  SetTextInt32(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_TEXT_LCD_BRG ,NVRAM0[DM_LCD_BRG], 1, 0);
}

void updateReadyDisplay(void){//更新READY显示
  float displayPower;
  char dispBuf[CONFIG_DCHMI_DISKBUF_SIZE];
  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  switch(NVRAM0[EM_LASER_CHANNEL_SELECT]){
    case LASER_CHANNEL_CH0:{
      displayPower = (float)NVRAM0[EM_LASER_POWER_CH0] / 10.0F;
#if defined(APP_CONFIG_WAVE_1470_635) || defined(APP_CONFIG_WAVE_1470_980_635)
      sprintf(dispBuf, "1470nm");
      treatmentLog.laserWave = WAVE_1470;
#endif
#if defined(APP_CONFIG_WAVE_1940_635) || defined(APP_CONFIG_WAVE_1940_1470_635)
      sprintf(dispBuf, "1940nm");
      treatmentLog.laserWave = WAVE_1940;
#endif
#if defined(APP_CONFIG_WAVE_450_980)
      sprintf(dispBuf, "450nm");
      treatmentLog.laserWave = WAVE_450;
#endif
      SetTextValue(GDDC_PAGE_READY, GDDC_PAGE_READY_TEXT_SHOW_WAVE, (uint8_t*)dispBuf);
      break;
    }
    case LASER_CHANNEL_CH1:{
      displayPower = (float)NVRAM0[EM_LASER_POWER_CH1] / 10.0F;
#if defined(APP_CONFIG_WAVE_1940_1470_635)
      sprintf(dispBuf, "1470nm");
      treatmentLog.laserWave = WAVE_1470;
#else
      sprintf(dispBuf, "980nm");
      treatmentLog.laserWave = WAVE_980;
#endif
      SetTextValue(GDDC_PAGE_READY, GDDC_PAGE_READY_TEXT_SHOW_WAVE, (uint8_t*)dispBuf);
      break;
    }
    case LASER_CHANNEL_CH2:{
      displayPower = (float)NVRAM0[EM_LASER_POWER_CH2] / 10.0F;
      sprintf(dispBuf, "635nm");
      treatmentLog.laserWave = WAVE_635;
      SetTextValue(GDDC_PAGE_READY, GDDC_PAGE_READY_TEXT_SHOW_WAVE, (uint8_t*)dispBuf);
      break;
    }
    default:{
      sprintf(dispBuf, "1470+980nm");
      treatmentLog.laserWave = WAVE_1470_980;
      SetTextValue(GDDC_PAGE_READY, GDDC_PAGE_READY_TEXT_SHOW_WAVE, (uint8_t*)dispBuf);
      displayPower = ((float)NVRAM0[EM_LASER_POWER_CH0] + (float)NVRAM0[EM_LASER_POWER_CH1] + (float)NVRAM0[EM_LASER_POWER_CH2])/ 10.0F;
      break;
    }
  }
  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  sprintf(dispBuf, "%3.1f W\n", displayPower);
  treatmentLog.laserPower = (int16_t)(displayPower + 0.5F);//复制实际功率(四舍五入为整数W)
  treatmentLog.protocol = eCustiom;//默认自定义; 预设分类按 SCHEME_* 显式映射
  switch(NVRAM0[DM_SCHEME_CLASSIFY]){
    case SCHEME_PHLEBOLOGY:   treatmentLog.protocol = ePhlebology;   break;
    case SCHEME_PROCTOLOGY:   treatmentLog.protocol = eProctology;   break;
    case SCHEME_GYNECOLOGY:   treatmentLog.protocol = eGynecology;   break;
    case SCHEME_ENT:          treatmentLog.protocol = eENT;          break;
    case SCHEME_NEUROSURGERY: treatmentLog.protocol = eNeurosurgery; break;
    case SCHEME_DERMATOLOGY:  treatmentLog.protocol = eDermatology;  break;
    case SCHEME_LIPOSUCTION:  treatmentLog.protocol = eLiposuction;  break;
    case SCHEME_DENTISTRY:    treatmentLog.protocol = eDentistry;    break;
    case SCHMEM_THERAPY:      treatmentLog.protocol = eTherapy;      break;
    case SCHEME_ENDOLIFT:     treatmentLog.protocol = eEndolift;     break;
    default:                                                         break;
  }
  //脉冲参数快照来源: 发射模式/方案编号/正负脉宽随治疗记录落盘(停光快照会保留这些值)
  treatmentLog.pulseMode = (uint8_t)NVRAM0[EM_LASER_PULSE_MODE];
  treatmentLog.schemeIndex = (uint8_t)NVRAM0[DM_SCHEME_INDEX];
  treatmentLog.posWidth = (uint16_t)NVRAM0[EM_LASER_POSWIDTH];
  treatmentLog.negWidth = (uint16_t)NVRAM0[EM_LASER_NEGWIDTH];
  SetTextValue(GDDC_PAGE_READY, GDDC_PAGE_READY_TEXT_POWER_TOTAL, (uint8_t*)dispBuf);
  SetTextValue(GDDC_PAGE_READY, GDDC_PAGE_READY_TEXT_NAME, (uint8_t*)&NVRAM0[EM_LASER_SCHEME_NAME]);
  clearReleaseTimeEnergy();
  updateReleaseTimeEnergy();
  updateAcousticDisplay();
  emulatorFswApplyMode();//每次进入READY页: 按当前工程/正常模式刷新仿真脚踏可见性与使能
}

void updateAcousticDisplay(void){//更新提示音设置
  char dispBuf[CONFIG_DCHMI_DISKBUF_SIZE];
  float ftmp;
  int16_t cycle = 0;
  if(NVRAM0[EM_LASER_PULSE_MODE] ==LASER_MODE_CW){//CW
    memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
    sprintf(dispBuf, "");
    SetTextValue(GDDC_PAGE_READY, GDDC_PAGE_READY_TEXT_ACOUSTIC_CYCLE, (uint8_t*)dispBuf);

    memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
    sprintf(dispBuf, "%d S", NVRAM0[EM_ACOUSTIC_TIME]);
    SetTextValue(GDDC_PAGE_READY, GDDC_PAGE_READY_TEXT_ACOUSTIC_TIME, (uint8_t*)dispBuf);
  }
  if(LD(R_ACOUSTIC_ENABLE)){
    cycle = NVRAM0[EM_ACOUSTIC_TIME] / NVRAM0[EM_ACOUSTIC_TIME_STEP];
    memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
    sprintf(dispBuf, "%d Cycle", cycle);
    SetTextValue(GDDC_PAGE_READY, GDDC_PAGE_READY_TEXT_ACOUSTIC_CYCLE, (uint8_t*)dispBuf);

    memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
    sprintf(dispBuf, "%d S", NVRAM0[EM_ACOUSTIC_TIME]);
    SetTextValue(GDDC_PAGE_READY, GDDC_PAGE_READY_TEXT_ACOUSTIC_TIME, (uint8_t*)dispBuf);
  }
  else{
    memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
    sprintf(dispBuf, "");
    SetTextValue(GDDC_PAGE_READY, GDDC_PAGE_READY_TEXT_ACOUSTIC_CYCLE, (uint8_t*)dispBuf);
    memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
    sprintf(dispBuf, "N/A");
    SetTextValue(GDDC_PAGE_READY, GDDC_PAGE_READY_TEXT_ACOUSTIC_TIME, (uint8_t*)dispBuf);
  }
  memset(dispBuf, 0x0, CONFIG_DCHMI_DISKBUF_SIZE);
  ftmp = ((float)(NVRAM0[EM_ACOUSTIC_ENERGY])) / 10.0F;
  if(LD(R_ACOUSTIC_ENABLE)){
    sprintf(dispBuf, "%4.1fJ", ftmp);
  }
  else{
    sprintf(dispBuf, "N/A");
  }
  SetTextValue(GDDC_PAGE_READY, GDDC_PAGE_READY_TEXT_ACOUSTIC_ENERGY, (uint8_t*)dispBuf);
  //调试信息
  printf("%s,%d,%s:acoustic time = %d\n", __FILE__, __LINE__, __func__, NVRAM0[EM_ACOUSTIC_TIME]);
  printf("%s,%d,%s:acoustic energy = %d\n", __FILE__, __LINE__, __func__, NVRAM0[EM_ACOUSTIC_ENERGY]);
  printf("%s,%d,%s:acoustic cycle = %d\n", __FILE__, __LINE__, __func__, cycle);
}

void dcHmiLoopInit(void){//初始化模块
  //PID参数初始化
  loadDeviceConfig();//载入硬件配置
  if(LD(SPCOIL_DM_CRC_FAIL) || (LD(SPCOIL_MR_CRC_FAIL))){//DM或MR校验失败恢复默认设置
#if (CONFIG_DEBUG_NVRAM == 1)
    printf("%s,%d,%s:[DIAG]NVRAM CRC FAIL -> restoreDefault() (dm=%d mr=%d)\n",__FILE__, __LINE__, __func__, LD(SPCOIL_DM_CRC_FAIL), LD(SPCOIL_MR_CRC_FAIL));
#endif
    restoreDefault();//需要添加内容
    RRES(SPCOIL_DM_CRC_FAIL);
    RRES(SPCOIL_MR_CRC_FAIL);
#if (CONFIG_DEBUG_NVRAM == 1)
    printf("%s,%d,%s:[DIAG]restoreDefault done, mark cleared (dm=%d mr=%d)\n",__FILE__, __LINE__, __func__, LD(SPCOIL_DM_CRC_FAIL), LD(SPCOIL_MR_CRC_FAIL));
#endif
  }
  if(LD(SPCOIL_FD_CRC_FAIL)){//FD校验失败恢复默认方案
#if (CONFIG_DEBUG_NVRAM == 1)
    printf("%s,%d,%s:[DIAG]FD CRC FAIL -> restoreScheme(1)\n",__FILE__, __LINE__, __func__);
#endif
    restoreScheme(1);//恢复默认方案
    RRES(SPCOIL_FD_CRC_FAIL);
#if (CONFIG_DEBUG_NVRAM == 1)
    printf("%s,%d,%s:[DIAG]restoreScheme done, mark cleared (fd=%d)\n",__FILE__, __LINE__, __func__, LD(SPCOIL_FD_CRC_FAIL));
#endif
  }
  if(LD(SPCOIL_BK_CRC_FAIL)){//BK校验失败: 重置BKSRAM默认值并写回EPROM(自愈, 保证下次上电CRC通过)
#if (CONFIG_DEBUG_NVRAM == 1)
    printf("%s,%d,%s:[DIAG]BK CRC FAIL -> BKSRAM clear + BkramSave + BkramLoad\n",__FILE__, __LINE__, __func__);
#endif
    memset((uint8_t*)CONFIG_BKSRAM_BASE_ADDR, 0x0, (CONFIG_BKRAM_SIZE * 4));//BKSRAM清默认值
    sPlcBkramSave();//默认值写回EPROM(含CRC)
    sPlcBkramLoad();//重校验(成功自动清除BK失败标记)
#if (CONFIG_DEBUG_NVRAM == 1)
    printf("%s,%d,%s:[DIAG]BK self-heal done (bk=%d)\n",__FILE__, __LINE__, __func__, LD(SPCOIL_BK_CRC_FAIL));
#endif
  }
  //固件变化判断: 计算当前固件CRC32与上次保存值比较, 不一致(首次烧录/固件升级)则清除会话数据
  //口径(AI_RULES 0.8/14.7, 2026-12-13 所有者定案): 升级不保留病历/NVRAM/FD/BK/日志, 但设备配置区
  //(CONFIG + CFG CRC: 已销售产品序列号、功率校准、风扇与热管理标定)绝不允许重写、改动、清空。
  //SWD 烧录路径不经过 bootloader, 故此处必须在 APP 侧兜住; 清除范围与诊断页 CLEAR_EPROM、
  //CLI `eprom_clear all` 完全一致(三者都保留设备配置区), 避免多处口径分叉。
  uint32_t curFwCrc = treatmentEpromCalcFwCrc();
  uint32_t savedFwCrc = (uint32_t)(uint16_t)NVRAM0[DM_TREATMENT_FW_CRC_L]
                     | ((uint32_t)(uint16_t)NVRAM0[DM_TREATMENT_FW_CRC_H] << 16);
  if(curFwCrc != savedFwCrc){
    {
      //清除会话数据(约 176KB SPI 流量): 与诊断页清除同样只用 BASEPRI 压 prio>=5
      uint32_t irqState = sPlcIrqLockLow();
      sPlcNvramClear();//MR+DM+EM/RAM: 密码/音量/亮度/语言/脚踏来源/方案选择
      sPlcFdramClear();//FD: 自定义方案
      sPlcBkramClear();//BK: 掉电保持区与硬件 BKSRAM
      sPlcDeviceLogClear();//设备日志
      (void)treatmentEpromClear();//病历/治疗记录
      //注意: 不得再调用 sPlcDeviceConfigClear()。CONFIG/CFG_CRC 保存序列号与标定, 无可再生数据。
      sPlcIrqUnlockLow(irqState);
    }
    loadDeviceConfig();//配置区保留时按原值装载; 仅空片(首次生产)才按 BoardCalib.h 播种默认值
    restoreDefault();//MR/DM 默认值 + FDSAV + NVFSAVE(含两区 CRC)
    restoreScheme(1);//自定义方案回 "Custom N" 默认并写回 FD
    NVRAM0[DM_TREATMENT_FW_CRC_L] = (int16_t)(curFwCrc & 0xFFFFu);
    NVRAM0[DM_TREATMENT_FW_CRC_H] = (int16_t)((curFwCrc >> 16) & 0xFFFFu);
    NVSAVE();
    printf("[EPROM] firmware changed -> session data cleared, device config preserved (crc=%08lX)\n",
           (unsigned long)curFwCrc);
  }
  //校准病历数量:扫描EPROM治疗记录区块得到实际有效病历数,写入DM_TREATMENT_NUM。
  //固件变化时已在上一步清空,扫描结果为0; 其余情况NVRAM与实际不一致时,以此处扫描结果为准完成自愈
  NVRAM0[DM_TREATMENT_NUM] = (int16_t)treatmentEpromGetCount();
  //开机输出一次结构化诊断快照(@DIAG), 主机侧 host_diag 自动读取/解析, 形成诊断闭环
  treatmentDumpDiagnostics();
  if(deviceConfig.greenLedDc <= 0 || (deviceConfig.greenLedDc > CONFIG_GREEN_LED_MAX_DC)){
    SET_GREEN_LED_DC(10);
  }
  else{
    SET_GREEN_LED_DC(deviceConfig.greenLedDc);
  }
  if(deviceConfig.redLedDc <= 0 || (deviceConfig.redLedDc > CONFIG_RED_LED_MAX_DC)){
    SET_RED_LED_DC(10);
  }
  else{
    SET_RED_LED_DC(deviceConfig.redLedDc);
  }
  if(deviceConfig.blueLedDc <= 0 || (deviceConfig.blueLedDc > CONFIG_BLUE_LED_MAX_DC)){
    SET_BLUE_LED_DC(10);
  }
  else{
    SET_BLUE_LED_DC(deviceConfig.blueLedDc);
  }
  standbyKeyTouchEnableStatus = -1;
  setRedLaserPwm(0);
  hmiUartInit();
  restoreScheme(0);//不恢复自定义方案
  loadSelectScheme(NVRAM0[DM_SCHEME_CLASSIFY], NVRAM0[DM_SCHEME_INDEX]);
  //NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_HIBERNATE;
  NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_IDLE;
  //检查VOLUME储存值是否合规
  NVRAM0[TMP_REG_0] = 0;
  NVRAM0[TMP_REG_1] = CONFIG_BEEM_MAX_VOLUME;
  LIMS16(DM_BEEM_VOLUME, TMP_REG_0, TMP_REG_1);

  NVRAM0[TMP_REG_0] = 0;
  NVRAM0[TMP_REG_1] = CONFIG_MAX_LASER_POWER_RAIM;
  LIMS16(DM_RAIM_BRG, TMP_REG_0, TMP_REG_1);

  NVRAM0[TMP_REG_0] = CONFIG_LCD_MIN_DC;
  NVRAM0[TMP_REG_1] = CONFIG_LCD_MAX_DC;
  LIMS16(DM_LCD_BRG, TMP_REG_0, TMP_REG_1);

  NVRAM0[EM_FAN0_SET_SPEED] = 0;
  NVRAM0[EM_FAN0_GET_SPEED] = 0;
  SSET(R_RFID_PASS);
  //屏蔽报警
  RRES(R_LASER_A_DIODE_TEMP_HIGH);
  RRES(R_LASER_A_DIODE_TEMP_LOW);
  RRES(R_LASER_B_DIODE_TEMP_HIGH);
  RRES(R_LASER_B_DIODE_TEMP_LOW);

  RRES(R_LASER_A_COUPLER_TEMP_HIGH);
  RRES(R_LASER_A_COUPLER_TEMP_LOW);
  RRES(R_LASER_B_COUPLER_TEMP_HIGH);
  RRES(R_LASER_B_COUPLER_TEMP_LOW);

  RRES(R_LASER_A_CRYST0_TEMP_HIGH);
  RRES(R_LASER_A_CRYST0_TEMP_LOW);
  RRES(R_LASER_A_CRYST1_TEMP_HIGH);
  RRES(R_LASER_A_CRYST1_TEMP_LOW);

  RRES(R_LASER_B_CRYST0_TEMP_HIGH);
  RRES(R_LASER_B_CRYST0_TEMP_LOW);
  RRES(R_LASER_B_CRYST1_TEMP_HIGH);
  RRES(R_LASER_B_CRYST1_TEMP_LOW);

  RRES(R_HT0_TEMP_HIGH);
  RRES(R_HT1_TEMP_HIGH);
  RRES(R_HT2_TEMP_HIGH);
  RRES(R_HT3_TEMP_HIGH);

  RRES(R_HWATER_TEMP_HIGH);
  RRES(R_HWATER_TEMP_LOW);
  RRES(R_CWATER_TEMP_HIGH);
  RRES(R_CWATER_TEMP_LOW);
  RRES(R_AMBIENT0_TEMP_HIGH);
  RRES(R_AMBIENT0_TEMP_LOW);
  RRES(R_AMBIENT1_TEMP_HIGH);
  RRES(R_AMBIENT1_TEMP_LOW);
  RRES(R_AMBIENT2_TEMP_HIGH);
  RRES(R_AMBIENT2_TEMP_LOW);
  RRES(R_AMBIENT3_TEMP_HIGH);
  RRES(R_AMBIENT3_TEMP_LOW);
  RRES(R_HDC1080_TEMP_HIGH);
  RRES(R_HDC1080_TEMP_LOW);
  RRES(R_HDC1080_HUMIDITY_HIGH);
  RRES(R_HDC1080_HUMIDITY_LOW);
  RRES(R_DHT11_TEMP_HIGH);
  RRES(R_DHT11_TEMP_LOW);
  RRES(R_DHT11_HUMIDITY_HIGH);
  RRES(R_DHT11_HUMIDITY_LOW);
  RRES(R_MCU_TEMP_HIGH);
  RRES(R_MCU_TEMP_LOW);
  RRES(R_MBAT_TEMP_HIGH);
  RRES(R_MBAT_TEMP_LOW);
  RRES(R_HWATER_FLOW_LOW);
  RRES(R_CWATER_FLOW_LOW);

  RRES(R_FAULT);

  SSET(Y_GREEN_LED);//打开绿灯
  RRES(Y_RED_LED);
  RRES(Y_YELLOW_LED);
  //脚踏插入
  //SSET(R_FOOTSWITCH_PLUG);
  RRES(SPCOIL_BEEM_ENABLE);//关闭蜂鸣器
  SET_SPK_TIM_ON;
  SET_BEEM_LED_OFF;

#if defined(LDR2P1_G5_A1_20250731_DUAL) || defined(LDR2P1_G5_A1_20250731_TRIP)
  SET_USB_FS_SEL_LEGACY_OFF;//切换为MCU USB
  SET_USB_FS_PSON_LEGACY_ON;//切换为内部USB
  SET_USB_HS_PSON_LEGACY_OFF;//打开内部USB供电
#endif
#if defined (LDR2P1_G5_A1_20250910_DUAL) || defined(LDR2P1_G5_A1_20250910_TRIP)
  SET_USBA0_SEL_OFF;
  SET_USBA1_SEL_ON;
  SET_USBA0_PSON_ON;
#endif
  //开机安全: 仿真脚踏状态清零, 不允许掉电保持"踩下"残留(可见性在进入READY页时由emulatorFswApplyMode按模式设置)
  RRES(R_EMULATOR_FSW_PRESS);
}

static void speakerLoop(void){//蜂鸣器轮询
  int8_t laserStatus;
  int32_t temp0;
  if(LD(SPCOIL_BEEM_ENABLE)){
    sPlcSpeakerVolume(NVRAM0[SPREG_BEEM_VOLUME]);
    switch(NVRAM0[SPREG_BEEM_MODE]){//模式
      case BEEM_MODE_0:{
        if(LDB(SPCOIL_BEEM_BUSY)){
          sPlcSpeakerEnable();//启动音频
          SSET(SPCOIL_BEEM_BUSY);//启动蜂鸣器
        }
        break;
      }
      case BEEM_MODE_1:{//模式1 声光同步
        laserStatus = (GET_LASER_CH0 || GET_LASER_CH1);
        if(laserStatus){//LT3763 PWM ON
          if(LDB(SPCOIL_BEEM_BUSY)){//如果PWM无输出-> 有输出
            sPlcSpeakerEnable();//启动音频
            SSET(SPCOIL_BEEM_BUSY);//启动蜂鸣器
          }
        }
        else{
          if(LD(SPCOIL_BEEM_BUSY)){
            sPlcSpeakerDisable();//启动音频
            RRES(SPCOIL_BEEM_BUSY);//关闭蜂鸣器
          }
        }
        NVRAM0[SPREG_BEEM_COUNTER] = -1;
        break;
      }
      case BEEM_MODE_2:{//模式2 长间隔 激光发射音
        if(NVRAM0[SPREG_BEEM_COUNTER] >= 0 && NVRAM0[SPREG_BEEM_COUNTER] < 50){//1
          sPlcSpeakerEnable();//启动音频
          SSET(SPCOIL_BEEM_BUSY);//启动蜂鸣器
        }
        else if(NVRAM0[SPREG_BEEM_COUNTER] >= 50 && NVRAM0[SPREG_BEEM_COUNTER] < 100){//0
          sPlcSpeakerDisable();//停止音频
          RRES(SPCOIL_BEEM_BUSY);//关闭蜂鸣器
        }
        else if(NVRAM0[SPREG_BEEM_COUNTER] >= 100){
          NVRAM0[SPREG_BEEM_COUNTER] = -1;
        }
        break;
      }
      case BEEM_MODE_3:{//模式3 滴滴两下一停 报警音
        if(NVRAM0[SPREG_BEEM_COUNTER] >= 0 && NVRAM0[SPREG_BEEM_COUNTER] < 15){//1
          sPlcSpeakerEnable();//启动音频
          SSET(SPCOIL_BEEM_BUSY);//启动蜂鸣器
        }
        else if(NVRAM0[SPREG_BEEM_COUNTER] >= 15 && NVRAM0[SPREG_BEEM_COUNTER] < 30){//0
          sPlcSpeakerDisable();//关闭音频
          RRES(SPCOIL_BEEM_BUSY);//关闭蜂鸣器
        }
        else if(NVRAM0[SPREG_BEEM_COUNTER] >= 30 && NVRAM0[SPREG_BEEM_COUNTER] < 45){//1
          sPlcSpeakerEnable();//启动音频
          SSET(SPCOIL_BEEM_BUSY);//启动蜂鸣器
        }
        else if(NVRAM0[SPREG_BEEM_COUNTER] >= 45 && NVRAM0[SPREG_BEEM_COUNTER] < 60){//0
          sPlcSpeakerDisable();//关闭音频
          RRES(SPCOIL_BEEM_BUSY);//关闭蜂鸣器
        }
        else if(NVRAM0[SPREG_BEEM_COUNTER] >= 200){//停1秒
          NVRAM0[SPREG_BEEM_COUNTER] = -1;
        }
        break;
      }
      case BEEM_MODE_4:{//模式4 长间隔+提示音 激光发射音
        if(NVRAM0[SPREG_BEEM_COUNTER] >= 0 && NVRAM0[SPREG_BEEM_COUNTER] < 50){//1
          sPlcSpeakerEnable();//启动音频
          SSET(SPCOIL_BEEM_BUSY);//启动蜂鸣器
        }
        else if(NVRAM0[SPREG_BEEM_COUNTER] >= 50 && NVRAM0[SPREG_BEEM_COUNTER] < 100){//0
          sPlcSpeakerDisable();//停止音频
          RRES(SPCOIL_BEEM_BUSY);//关闭蜂鸣器
        }
        else if(NVRAM0[SPREG_BEEM_COUNTER] >= 100){
          //判断是否启动提示音
          temp0 = (*((int32_t*)&NVRAM0[EM_LASER_TRIG_TIME]) + 25) / 50;
          //temp0 = temp0 / 60;
          if((temp0 % NVRAM0[EM_ACOUSTIC_TIME]) == 0){
            sPlcSpeakerVolume(NVRAM0[DM_BEEM_VOLUME] + 30);
            NVRAM0[SPREG_BEEM_FREQ] = CONFIG_ACOUSITC_SPK_FREQ;
            sPlcSpeakerFreq(NVRAM0[SPREG_BEEM_FREQ]);
          }
          else{
            sPlcSpeakerVolume(NVRAM0[DM_BEEM_VOLUME]);
            NVRAM0[SPREG_BEEM_FREQ] = CONFIG_DEFAULT_SPK_FREQ;
            sPlcSpeakerFreq(NVRAM0[SPREG_BEEM_FREQ]);
          }
          NVRAM0[SPREG_BEEM_COUNTER] = -1;
        }
        break;
      }
      case BEEM_MODE_5:{
        if(NVRAM0[EM_LASER_RELEASE_ENERGY] < 2500){//<250J
          if(NVRAM0[SPREG_BEEM_COUNTER] >= 0 && NVRAM0[SPREG_BEEM_COUNTER] < 50){//1
            sPlcSpeakerEnable();//启动音频
            SSET(SPCOIL_BEEM_BUSY);//启动蜂鸣器
          }
          else if(NVRAM0[SPREG_BEEM_COUNTER] >= 50 && NVRAM0[SPREG_BEEM_COUNTER] < 100){//0
            sPlcSpeakerDisable();//停止音频
            RRES(SPCOIL_BEEM_BUSY);//关闭蜂鸣器
          }
          else if(NVRAM0[SPREG_BEEM_COUNTER] >= 100){
            NVRAM0[SPREG_BEEM_COUNTER] = -1;
          }
        }
        else if(NVRAM0[EM_LASER_RELEASE_ENERGY] >= 2500 && NVRAM0[EM_LASER_RELEASE_ENERGY] < 5000){//250-500J
          if(NVRAM0[SPREG_BEEM_COUNTER] >= 0 && NVRAM0[SPREG_BEEM_COUNTER] < 15){//1
            sPlcSpeakerEnable();//启动音频
            SSET(SPCOIL_BEEM_BUSY);//启动蜂鸣器
          }
          else if(NVRAM0[SPREG_BEEM_COUNTER] >= 15 && NVRAM0[SPREG_BEEM_COUNTER] < 25){//0
            sPlcSpeakerDisable();//关闭音频
            RRES(SPCOIL_BEEM_BUSY);//关闭蜂鸣器
          }
          else if(NVRAM0[SPREG_BEEM_COUNTER] >= 25 && NVRAM0[SPREG_BEEM_COUNTER] < 50){//1
            sPlcSpeakerEnable();//启动音频
            SSET(SPCOIL_BEEM_BUSY);//启动蜂鸣器
          }
          else if(NVRAM0[SPREG_BEEM_COUNTER] >= 50 && NVRAM0[SPREG_BEEM_COUNTER] < 100){//0
            sPlcSpeakerDisable();//关闭音频
            RRES(SPCOIL_BEEM_BUSY);//关闭蜂鸣器
          }
          else if(NVRAM0[SPREG_BEEM_COUNTER] >= 100){
            NVRAM0[SPREG_BEEM_COUNTER] = -1;
          }
        }
        else if(NVRAM0[EM_LASER_RELEASE_ENERGY] > 5000){
          if(NVRAM0[SPREG_BEEM_COUNTER] >= 0 && NVRAM0[SPREG_BEEM_COUNTER] < 14){//1
            sPlcSpeakerEnable();//启动音频
            SSET(SPCOIL_BEEM_BUSY);//启动蜂鸣器
          }
          else if(NVRAM0[SPREG_BEEM_COUNTER] >= 14 && NVRAM0[SPREG_BEEM_COUNTER] < 26){//0
            sPlcSpeakerDisable();//关闭音频
            RRES(SPCOIL_BEEM_BUSY);//关闭蜂鸣器
          }
          else if(NVRAM0[SPREG_BEEM_COUNTER] >= 26 && NVRAM0[SPREG_BEEM_COUNTER] < 40){//1
            sPlcSpeakerEnable();//启动音频
            SSET(SPCOIL_BEEM_BUSY);//启动蜂鸣器
          }
          else if(NVRAM0[SPREG_BEEM_COUNTER] >= 40 && NVRAM0[SPREG_BEEM_COUNTER] < 52){//0
            sPlcSpeakerDisable();//关闭音频
            RRES(SPCOIL_BEEM_BUSY);//关闭蜂鸣器
          }
          else if(NVRAM0[SPREG_BEEM_COUNTER] >= 52 && NVRAM0[SPREG_BEEM_COUNTER] < 66){//1
            sPlcSpeakerEnable();//启动音频
            SSET(SPCOIL_BEEM_BUSY);//启动蜂鸣器
          }
          else if(NVRAM0[SPREG_BEEM_COUNTER] >= 66 && NVRAM0[SPREG_BEEM_COUNTER] < 160){//0
            sPlcSpeakerDisable();//关闭音频
            RRES(SPCOIL_BEEM_BUSY);//关闭蜂鸣器
          }
          else if(NVRAM0[SPREG_BEEM_COUNTER] >= 160){//停1秒
            NVRAM0[SPREG_BEEM_COUNTER] = -1;
          }
        }
        break;
      }
      default:break;
    }
  }
  else{
    sPlcSpeakerDisable();//关闭音频
    RRES(SPCOIL_BEEM_BUSY);//关闭蜂鸣器
    NVRAM0[SPREG_BEEM_COUNTER]  = 0;
  }
}

//停止提示音/蜂鸣器(单一入口): 只清软件总开关SPCOIL_BEEM_ENABLE,
//硬件关断由speakerLoop的else分支在下一拍统一完成
//(sPlcSpeakerDisable + RRES(SPCOIL_BEEM_BUSY) + BEEM_COUNTER置0)
//凡是"激光已停"的退出路径都必须调用: BEEM_MODE_2/4/5的节奏只认本开关、不看激光状态,
//漏清就会表现为"功率表确认已停光, 但发射提示音持续不停"(缺陷DEF-HMI-001)
static void prvSpeakerStop(void){
  if(LD(SPCOIL_BEEM_ENABLE)){
    RRES(SPCOIL_BEEM_ENABLE);
    printf("%s,%d,%s:speaker stop, mode=%d counter=%d\n", __FILE__, __LINE__, __func__,
           (int)NVRAM0[SPREG_BEEM_MODE], (int)NVRAM0[SPREG_BEEM_COUNTER]);
  }
}

uint8_t isLegalUsbDev(USBH_HandleTypeDef *phost){//判断是否是允许的无线脚踏适配器
  uint8_t i;
  for(i = 0;i < 5;i ++){
    if((phost->device.DevDesc.idVendor == legalUsbDev[i]) && phost->device.DevDesc.idProduct == legalUsbPid[i]){
      return true;
    }
  }
  return false;
}

static void gddcHmiLoop(void){//大彩触摸屏轮询程序
  if(LD(R_DCHMI_RESET_DONE) && LD(R_DCHMI_RESTORE_DONE)){//HMI复位完成后处理串口指令
    hmiCmdSize = queue_find_cmd(hmiCmdBuffer, CMD_MAX_SIZE);//从缓冲区中获取一条指令
    if(hmiCmdSize > 0){//接收到指令及判断是否为开机提示
      ProcessMessage((PCTRL_MSG)hmiCmdBuffer, hmiCmdSize);//指令处理
    }
  }
}

#if CONFIG_HMI_POWERUP_HANDSHAKE
//开机真握手(依据大彩串口屏指令集, 主机发握手命令, 设备回 0x55 表示握手成功)
//进入 FSMSTEP_RESTORE_HMI 后启动100ms定时器, 立即发一次握手命令,
//之后每 CONFIG_HMI_HANDSHAKE_RETRY_TICKS 个100ms重发一次;
//从接收队列逐帧解析, 收到握手成功帧立即返回成功;
//超过 CONFIG_HMI_HANDSHAKE_TIMEOUT_TICKS 仍无应答则返回超时(调用方兜底放行, 避免屏异常时卡死开机)。
//参数 done: 0=握手尚未结束(继续等待); 1=已结束(返回值1=成功, 0=超时)
//说明: 握手窗口内队列中的其他帧(触摸/页面通知等开机噪声)直接清空, 避免过期事件在门控打开后误触发。
static uint8_t hmiPowerupHandshake(uint8_t *done){
  static uint8_t hsStarted = 0;
  static int16_t lastSendTick = 0;
  int16_t curTick;
  uint8_t hsOk = 0;
  *done = 0;
  if(!hsStarted){
    SetHandShake();
    lastSendTick = 0;
    hsStarted = 1;
    printf("%s,%d,%s:hmi handshake start......\n",__FILE__, __LINE__, __func__);
  }
  //每轮都以 start=true 调用 T100MS: 保持定时器使能, 并按当前计数器刷新"到点"线圈。
  //注意: T100MS 不会清零计数器, 而"到点"标志只在 T100MS 内部更新, 若只在启动时调一次,
  //即使计数器到点, LD(...) 读到的超时标志也永远不会置位(超时失效)。
  T100MS(T100MS_HMI_POWERUP_DELAY, true, CONFIG_HMI_HANDSHAKE_TIMEOUT_TICKS);
  curTick = NVRAM0[TD_100MS_START + T100MS_HMI_POWERUP_DELAY];
  //按100ms计数间隔重发握手命令
  if((curTick - lastSendTick) >= CONFIG_HMI_HANDSHAKE_RETRY_TICKS){
    SetHandShake();
    lastSendTick = curTick;
  }
  //握手应答是无帧尾短帧, queue_find_cmd 只认帧尾会漏判, 改用专用扫描函数识别
  if(queue_detect_handshake()){
    hsOk = 1;
  }
  if(hsOk){
    T100MS(T100MS_HMI_POWERUP_DELAY, false, CONFIG_HMI_HANDSHAKE_TIMEOUT_TICKS);
    queue_reset();//清掉握手窗口内其余开机噪声帧
    hsStarted = 0;
    *done = 1;
    printf("%s,%d,%s:hmi handshake ok at tick %d......\n",__FILE__, __LINE__, __func__, curTick);
    return 1;
  }
  //超时判定: T100MS 到点置位
  if(LD(T_100MS_START * 16 + T100MS_HMI_POWERUP_DELAY)){
    T100MS(T100MS_HMI_POWERUP_DELAY, false, CONFIG_HMI_HANDSHAKE_TIMEOUT_TICKS);
    queue_reset();
    hsStarted = 0;
    *done = 1;
    printf("%s,%d,%s:hmi handshake timeout after %d ticks!!!!\n",__FILE__, __LINE__, __func__, CONFIG_HMI_HANDSHAKE_TIMEOUT_TICKS);
    return 0;
  }
  return 0;
}
#endif

//HMI等待结束后(盲等到点或握手成功)的公共初始化: 标志记账+FLASH恢复+批量控件状态+背光+切开机页
static void restoreHmiProceed(void){
  RRES(R_DCHMI_RESET_DOING);
  SSET(R_DCHMI_RESET_DONE);
  //HMI从内置FLASH中恢复设置
  SSET(R_DCHMI_RESTORE_DOING);
  FlashRestoreControl(HMI_FLASH_DATA_VERSION, HMI_FLASH_DATA_ADDR);
  RRES(R_DCHMI_RESTORE_DOING);
  SSET(R_DCHMI_RESTORE_DONE);
  //设置HMI页面
  NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_WAIT_ENTER_PASSCODE;
  MsgId = ERR_NO_ERROR;//当前显示的信息ID

  SetButtonValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_STANDBY, false);
  SetControlEnable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_STANDBY, true);

  SetButtonValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_SCHEME_SAVE, false);
  SetControlEnable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_SCHEME_SAVE, true);

  SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_WARN, " ");//清空警报信息栏

  SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_DISABLE_RFID, false);
  SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_DISABLE_FIBER_PROBE, false);
  SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_DISABLE_AUTO_FAN, false);
  SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_CLEAR_EPROM, false);
  SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_DISABLE_FOOTSWITCH, false);
  SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_DISABLE_TEMPERATURE, false);
  SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_DISABLE_ESTOP, false);
  SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_DISABLE_INTERLOCK, false);
  SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_DISABLE_FLOW, false);
  SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_DISABLE_HUMIDITY, false);

  SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, (uint8_t*)(""));

  SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_ENTER_OK, false);
  SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_ENTER_OK, true);

  SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_REQ, false);
  SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES, false);
  SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_NO, false);

  SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_REQ, true);
  SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES, false);
  SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_NO, false);

  SetBackLight(getLcdDuty(NVRAM0[DM_LCD_BRG]));
  NVRAM0[EM_DC_PAGE] = GDDC_PAGE_POWERUP;
  SetScreen(NVRAM0[EM_DC_PAGE]);
  //打开蜂鸣器
  NVRAM0[SPREG_BEEM_MODE] = BEEM_MODE_0;
  NVRAM0[SPREG_BEEM_VOLUME] = NVRAM0[DM_BEEM_VOLUME];
}

static void powerManagementLoop(void){//电源管理轮询程序
  if(NVRAM0[EM_HMI_OPERA_STEP] != FSMSTEP_HIBERNATE){
    if(LDN(X_PWR_INT)){//PMU单元软关机信号
      //关闭激光器
      EDLAR();//停止发射
      NVRAM0[SPREG_DAC_0] = 0;NVRAM0[SPREG_DAC_1] = 0;NVRAM0[SPREG_DAC_2] = 0;NVRAM0[SPREG_DAC_3] = 0;
      NVRAM0[SPREG_DAC_4] = 0;NVRAM0[SPREG_DAC_5] = 0;NVRAM0[SPREG_DAC_6] = 0;NVRAM0[SPREG_DAC_7] = 0;
      UPDAC0();UPDAC1();UPDAC2();UPDAC3();UPDAC4();UPDAC5();UPDAC6();UPDAC7();
      NVRAM0[SPREG_DAC_16] = 0;NVRAM0[SPREG_DAC_17] = 0;
      UPDAC16();UPDAC17();
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_POWEROFF_CONFIRM;//进入关机确认状态
      gddcPoweroffPrevPage = NVRAM0[EM_DC_PAGE];//快照原页, 供弹窗 CANCEL 返回
      NVRAM0[EM_DC_PAGE] = GDDC_PAGE_POPUP_POWEROFF_CONFIRM;
      SetScreen(NVRAM0[EM_DC_PAGE]);
    }
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_HIBERNATE){
    if(LD(X_PWR_KEY)){
      PmuPowerUp();
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_IDLE;
    }
  }
}

// ***************************************************************************
// RTC电池掉电后的开机时间设置页 GDDC_PAGE_TIME_INPUT(页面6)
// 流程: 开机检测到备份域掉电 -> 先输入年月日时分(不早于固件构建时刻) -> 保存后回密码输入流程
// 交互: 五个SEL键选择输入字段; 数字键在选中字段内左移追加(首键替换预置值);
//       CLEAR清空选中字段, DELETE退掉选中字段最后一位; OK校验并写入RTC
enum{
  TIME_INPUT_FIELD_YEAR = 0,//年
  TIME_INPUT_FIELD_MONTH,//月
  TIME_INPUT_FIELD_DAY,//日
  TIME_INPUT_FIELD_HOUR,//时
  TIME_INPUT_FIELD_MINUTE,//分
  TIME_INPUT_FIELD_COUNT//字段数
};
//各字段显示位数(年4位, 其余2位)
static const uint8_t timeInputFieldLength[TIME_INPUT_FIELD_COUNT] = {4U, 2U, 2U, 2U, 2U};
static uint16_t timeInputValue[TIME_INPUT_FIELD_COUNT];//各字段当前值
static uint8_t timeInputDigitCount[TIME_INPUT_FIELD_COUNT];//各字段本次已输入位数(0=沿用预置值)
static uint8_t timeInputSelectedField = (uint8_t)TIME_INPUT_FIELD_YEAR;//当前选中字段
static uint8_t timeInputRangeError = 0U;//本次输入是否正处于"越界"提示状态
static uint32_t timeInputOkTick;//保存成功"操作正常"提示的起显时刻(HAL_GetTick毫秒)
static volatile uint8_t timeInputPageRequest = 0U;//外部(CLI time_input)进入时间设置页的请求, 由主循环消费
static volatile uint8_t timeInputApplyPending = 0U;//外部(CLI time_input set)提交数值的请求
static volatile int8_t timeInputApplyResult = -1;//提交结果: -1等待, 0非法, 1成功, 2早于构建时刻, 0x7F页面不在
static uint16_t timeInputApplyValue[TIME_INPUT_FIELD_COUNT];//外部提交的年月日时分

void timeInputRequestPage(void){//请求进入时间设置页: 仅置位, 由dcHmiLoop在开机密码阶段消费
  timeInputPageRequest = 1U;
}

uint8_t timeInputRequestApply(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute){
  if(timeInputApplyPending != 0U){//上一条提交尚未被主循环处理
    return 2U;
  }
  timeInputApplyValue[TIME_INPUT_FIELD_YEAR] = year;
  timeInputApplyValue[TIME_INPUT_FIELD_MONTH] = (uint16_t)month;
  timeInputApplyValue[TIME_INPUT_FIELD_DAY] = (uint16_t)day;
  timeInputApplyValue[TIME_INPUT_FIELD_HOUR] = (uint16_t)hour;
  timeInputApplyValue[TIME_INPUT_FIELD_MINUTE] = (uint16_t)minute;
  timeInputApplyResult = -1;
  timeInputApplyPending = 1U;
  return 0U;
}

int8_t timeInputApplyStatus(void){//最近一次外部提交的结果(-1表示主循环尚未处理)
  return timeInputApplyResult;
}

static void updateTimeInputDisplay(void){//刷新五个显示框(补零显示)
  SetTextInt32(GDDC_PAGE_TIME_INPUT, GDDC_PAGE_TIME_INPUT_TEXT_YEAR, (uint32_t)timeInputValue[TIME_INPUT_FIELD_YEAR], 0U, 4U);
  SetTextInt32(GDDC_PAGE_TIME_INPUT, GDDC_PAGE_TIME_INPUT_TEXT_MONTH, (uint32_t)timeInputValue[TIME_INPUT_FIELD_MONTH], 0U, 2U);
  SetTextInt32(GDDC_PAGE_TIME_INPUT, GDDC_PAGE_TIME_INPUT_TEXT_DAY, (uint32_t)timeInputValue[TIME_INPUT_FIELD_DAY], 0U, 2U);
  SetTextInt32(GDDC_PAGE_TIME_INPUT, GDDC_PAGE_TIME_INPUT_TEXT_HOUR, (uint32_t)timeInputValue[TIME_INPUT_FIELD_HOUR], 0U, 2U);
  SetTextInt32(GDDC_PAGE_TIME_INPUT, GDDC_PAGE_TIME_INPUT_TEXT_MINUTE, (uint32_t)timeInputValue[TIME_INPUT_FIELD_MINUTE], 0U, 2U);
}

static uint8_t timeInputDaysInMonth(uint16_t year, uint8_t month){//当月天数: 月非法时按31天, 供编辑期临时使用
  static const uint8_t monthDays[12] = {31U,28U,31U,30U,31U,30U,31U,31U,30U,31U,30U,31U};

  if((month < 1U) || (month > 12U)){
    return 31U;
  }
  if(month == 2U){
    if(((year % 4U) == 0U && (year % 100U) != 0U) || ((year % 400U) == 0U)){
      return 29U;
    }
    return 28U;
  }
  return monthDays[month - 1U];
}

static uint16_t timeInputFieldMinimum(uint8_t field){//与RtcSetUserDateTime()的实际校验范围一致
  switch(field){
    case TIME_INPUT_FIELD_YEAR:  return 2000U;
    case TIME_INPUT_FIELD_MONTH: return 1U;
    case TIME_INPUT_FIELD_DAY:   return 1U;
    case TIME_INPUT_FIELD_HOUR:  return 0U;
    case TIME_INPUT_FIELD_MINUTE:return 0U;
    default:                     return 0U;
  }
}

static uint16_t timeInputFieldMaximum(uint8_t field){//与RtcSetUserDateTime()的实际校验范围一致
  switch(field){
    case TIME_INPUT_FIELD_YEAR:  return 2099U;
    case TIME_INPUT_FIELD_MONTH: return 12U;
    case TIME_INPUT_FIELD_DAY:   return (uint16_t)timeInputDaysInMonth(timeInputValue[TIME_INPUT_FIELD_YEAR],
                                                                      (uint8_t)timeInputValue[TIME_INPUT_FIELD_MONTH]);
    case TIME_INPUT_FIELD_HOUR:  return 23U;
    case TIME_INPUT_FIELD_MINUTE:return 59U;
    default:                     return 0U;
  }
}

static uint8_t timeInputCandidateInRange(uint8_t field, uint32_t candidate, uint8_t digits){//按剩余位数判断该前缀能否落到有效范围内
  uint8_t remain;
  uint32_t scale = 1U;
  uint32_t lower, upper;
  uint16_t minValue, maxValue;

  if((field >= (uint8_t)TIME_INPUT_FIELD_COUNT) || (digits > timeInputFieldLength[field])){
    return 0U;
  }
  remain = (uint8_t)(timeInputFieldLength[field] - digits);
  while(remain > 0U){
    scale *= 10U;
    remain--;
  }
  minValue = timeInputFieldMinimum(field);
  maxValue = timeInputFieldMaximum(field);
  lower = candidate * scale;
  upper = lower + scale - 1U;
  if(upper < (uint32_t)minValue){//该前缀的整个取值区间都小于下限
    return 0U;
  }
  if(lower > (uint32_t)maxValue){//该前缀的整个取值区间都大于上限
    return 0U;
  }
  return 1U;
}

static void timeInputClearRangeError(void){//下一次有效操作时清掉"OUT OF RANGE"提示
  if(timeInputRangeError != 0U){
    timeInputRangeError = 0U;
    SetTextValue(GDDC_PAGE_TIME_INPUT, GDDC_PAGE_TIME_INPUT_TEXT_SUMMART, " ");
  }
}

static void timeInputShowRangeError(uint8_t field, uint8_t digit, uint8_t digits){//越界按键不改变显示值, 只提示
  timeInputRangeError = 1U;
  SetTextValue(GDDC_PAGE_TIME_INPUT, GDDC_PAGE_TIME_INPUT_TEXT_SUMMART, "OUT OF RANGE");
  printf("%s,%d,%s:time input out of range, field=%u digit=%u digits=%u max=%u\n",
         __FILE__, __LINE__, __func__,
         (unsigned)field, (unsigned)digit, (unsigned)digits,
         (unsigned)timeInputFieldMaximum(field));
}

static void timeInputClampDayToMonth(void){//改年/月后把日收敛到当月实际最大天数
  uint8_t maxDay = (uint8_t)timeInputFieldMaximum((uint8_t)TIME_INPUT_FIELD_DAY);

  if(timeInputValue[TIME_INPUT_FIELD_DAY] > (uint16_t)maxDay){
    timeInputValue[TIME_INPUT_FIELD_DAY] = (uint16_t)maxDay;
    timeInputDigitCount[TIME_INPUT_FIELD_DAY] = 0U;
    printf("%s,%d,%s:day clamped to %u for %04u-%02u\n",
           __FILE__, __LINE__, __func__, (unsigned)maxDay,
           (unsigned)timeInputValue[TIME_INPUT_FIELD_YEAR],
           (unsigned)timeInputValue[TIME_INPUT_FIELD_MONTH]);
  }
}

static const uint16_t timeInputSelectorKey[TIME_INPUT_FIELD_COUNT] = {//五个输入框选择键, 下标与TIME_INPUT_FIELD_*一一对应
  GDDC_PAGE_TIME_INPUT_KEY_SEL_YEAR,
  GDDC_PAGE_TIME_INPUT_KEY_SEL_MONTH,
  GDDC_PAGE_TIME_INPUT_KEY_SEL_DYA,
  GDDC_PAGE_TIME_INPUT_KEY_SEL_HOUR,
  GDDC_PAGE_TIME_INPUT_KEY_SEL_MINUTE
};

static void timeInputApplySelectorVisual(uint8_t selectedField){//五选一锁存: 选中键置按下, 其余键全部弹起
  uint8_t i;
  if(selectedField >= (uint8_t)TIME_INPUT_FIELD_COUNT){
    return;
  }
  for(i = 0U; i < (uint8_t)TIME_INPUT_FIELD_COUNT; i++){
    SetButtonValue(GDDC_PAGE_TIME_INPUT, timeInputSelectorKey[i],
                   (i == selectedField) ? 1U : 0U);
  }
}

void timeInputRefreshPageDisplay(void){//时间设置页冷加载重发: 五个字段显示值 + 五选一锁存状态
  //文件内 static 状态不外露, 由本函数统一重发, 供 dcHmiNotifyScreen.c 的画面切换回调调用
  updateTimeInputDisplay();
  timeInputApplySelectorVisual(timeInputSelectedField);
}
static void timeInputEnter(void){//进入时间设置页: 以固件构建时刻为预置值
  uint16_t buildYear;
  uint8_t buildMonth, buildDay, buildHour, buildMinute;
  uint8_t i;

  RtcGetBuildDateTime(&buildYear, &buildMonth, &buildDay, &buildHour, &buildMinute);
  timeInputValue[TIME_INPUT_FIELD_YEAR] = buildYear;
  timeInputValue[TIME_INPUT_FIELD_MONTH] = buildMonth;
  timeInputValue[TIME_INPUT_FIELD_DAY] = buildDay;
  timeInputValue[TIME_INPUT_FIELD_HOUR] = buildHour;
  timeInputValue[TIME_INPUT_FIELD_MINUTE] = buildMinute;
  for(i = 0U; i < (uint8_t)TIME_INPUT_FIELD_COUNT; i++){
    timeInputDigitCount[i] = 0U;
  }
  timeInputRangeError = 0U;
  timeInputSelectedField = (uint8_t)TIME_INPUT_FIELD_YEAR;//进入页面默认锁存"年"
  NVRAM0[EM_DC_PAGE] = GDDC_PAGE_TIME_INPUT;
  updateTimeInputDisplay();//先下发一次, 冷加载窗口的丢帧由NotifyScreen补发
  SetTextValue(GDDC_PAGE_TIME_INPUT, GDDC_PAGE_TIME_INPUT_TEXT_SUMMART, " ");//清空上次的操作结果(与全工程清文本同用单空格)
  //冻结切页, 解冻前把五个选择键收敛为"年按下、其余弹起", 防止屏幕加载时按默认状态全部弹起
  SetScreenUpdateEnable(0U);
  SetScreen(NVRAM0[EM_DC_PAGE]);
  timeInputApplySelectorVisual(timeInputSelectedField);
  SetScreenUpdateEnable(1U);
}

static void timeInputSelectField(uint8_t field){//选择输入字段: 只切换目标, 选择键保持五选一锁存
  if(field >= (uint8_t)TIME_INPUT_FIELD_COUNT){
    return;
  }
  timeInputClearRangeError();//切换字段即结束上一条越界提示
  if(field == timeInputSelectedField){//重复按已锁存键: 保持按下, 不清除该字段已输入的数字
    timeInputApplySelectorVisual(field);
    return;
  }
  timeInputSelectedField = field;
  timeInputDigitCount[field] = 0U;//切到新字段: 本次输入位数归零, 首键替换预置值
  timeInputApplySelectorVisual(field);
}

static void timeInputAppendDigit(uint8_t digit){//数字键: 选中字段内左移追加一位, 追加前先按实际范围校验
  uint8_t field = timeInputSelectedField;
  uint8_t count = timeInputDigitCount[field];
  uint32_t candidate;

  if(digit > 9U){
    return;
  }
  if(count >= timeInputFieldLength[field]){//该字段已满位, 忽略后续数字
    return;
  }
  if(count == 0U){//本次选字段后第一键: 替换预置值
    candidate = (uint32_t)digit;
  }
  else{
    candidate = ((uint32_t)timeInputValue[field] * 10U) + (uint32_t)digit;
  }
  if(timeInputCandidateInRange(field, candidate, (uint8_t)(count + 1U)) == 0U){//越界键不写入, 显示值保持原样
    timeInputShowRangeError(field, digit, (uint8_t)(count + 1U));
    return;
  }
  timeInputClearRangeError();
  timeInputValue[field] = (uint16_t)candidate;
  timeInputDigitCount[field] = (uint8_t)(count + 1U);
  if((field == (uint8_t)TIME_INPUT_FIELD_YEAR) || (field == (uint8_t)TIME_INPUT_FIELD_MONTH)){
    timeInputClampDayToMonth();//年/月变化后日不能停在当月不存在的日期
  }
  updateTimeInputDisplay();
}

static void timeInputDeleteDigit(void){//DELETE: 退掉选中字段最后一位
  uint8_t field = timeInputSelectedField;
  uint8_t count = timeInputDigitCount[field];

  timeInputClearRangeError();
  if(count == 0U){//尚未输入过, 保持预置值
    return;
  }
  count = (uint8_t)(count - 1U);
  timeInputDigitCount[field] = count;
  if(count == 0U){
    timeInputValue[field] = 0U;
  }
  else{
    timeInputValue[field] = (uint16_t)(timeInputValue[field] / 10U);
  }
  updateTimeInputDisplay();
}

static void timeInputClearField(void){//CLEAR: 清空选中字段
  uint8_t field = timeInputSelectedField;

  timeInputClearRangeError();
  timeInputValue[field] = 0U;
  timeInputDigitCount[field] = 0U;
  updateTimeInputDisplay();
}

static void timeInputConfirm(void){//OK: 校验后写RTC; 结果写入结果显示框, 成功后停留1秒再回密码流程
  uint16_t year = timeInputValue[TIME_INPUT_FIELD_YEAR];
  uint8_t month = (uint8_t)timeInputValue[TIME_INPUT_FIELD_MONTH];
  uint8_t day = (uint8_t)timeInputValue[TIME_INPUT_FIELD_DAY];
  uint8_t hour = (uint8_t)timeInputValue[TIME_INPUT_FIELD_HOUR];
  uint8_t minute = (uint8_t)timeInputValue[TIME_INPUT_FIELD_MINUTE];
  uint8_t result;

  result = RtcSetUserDateTime(year, month, day, hour, minute);
  timeInputApplyResult = (int8_t)result;//供CLI time_input set回读本次校验结果
  if(result == 2U){//早于固件构建时刻: 界面提示并留在本页
    SetTextValue(GDDC_PAGE_TIME_INPUT, GDDC_PAGE_TIME_INPUT_TEXT_SUMMART, "EARLIER THAN BUILD TIME");
    printf("%s,%d,%s:time input rejected, %04u-%02u-%02u %02u:%02u earlier than build time\n",
           __FILE__, __LINE__, __func__,
           (unsigned)year, (unsigned)month, (unsigned)day, (unsigned)hour, (unsigned)minute);
    return;
  }
  if(result == 0U){//日期不存在/时>23/分>59或RTC写入失败: 界面提示并留在本页
    SetTextValue(GDDC_PAGE_TIME_INPUT, GDDC_PAGE_TIME_INPUT_TEXT_SUMMART, "INVALID DATE/TIME");
    printf("%s,%d,%s:time input rejected, %04u-%02u-%02u %02u:%02u invalid date/time\n",
           __FILE__, __LINE__, __func__,
           (unsigned)year, (unsigned)month, (unsigned)day, (unsigned)hour, (unsigned)minute);
    return;
  }
  //保存成功: 显示"操作正常"并停留CONFIG_TIME_INPUT_OK_HOLD_MS, 由主循环切回密码流程
  SetTextValue(GDDC_PAGE_TIME_INPUT, GDDC_PAGE_TIME_INPUT_TEXT_SUMMART, "TIME SET OK");
  timeInputOkTick = HAL_GetTick();
  //清空密码输入缓存, 回到原有密码输入流程
  NVRAM0[EM_DC_NEW_PASSCODE0] = 0;
  NVRAM0[EM_DC_NEW_PASSCODE1] = 0;
  NVRAM0[EM_DC_NEW_PASSCODE2] = 0;
  NVRAM0[EM_DC_NEW_PASSCODE3] = 0;
  NVRAM0[EM_DC_PASSCODE_INDEX] = 0;
  NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_TIME_INPUT_DONE;
  printf("%s,%d,%s:time set to %04u-%02u-%02u %02u:%02u, hold result then back to passcode input\n",
         __FILE__, __LINE__, __func__,
         (unsigned)year, (unsigned)month, (unsigned)day, (unsigned)hour, (unsigned)minute);
}

static void timeInputApplyPendingLoop(void){//消费CLI提交的数值: 仅在本页可交互时按OK路径校验, 结果供CLI回读
  uint8_t i;
  uint16_t step;

  if(timeInputApplyPending == 0U){
    return;
  }
  timeInputApplyPending = 0U;
  step = NVRAM0[EM_HMI_OPERA_STEP];
  if((step != FSMSTEP_TIME_INPUT) || (NVRAM0[EM_DC_PAGE] != GDDC_PAGE_TIME_INPUT)){
    timeInputApplyResult = (int8_t)0x7F;//页面不在, CLI按"无响应"处理
    return;
  }
  for(i = 0U; i < (uint8_t)TIME_INPUT_FIELD_COUNT; i++){
    timeInputValue[i] = timeInputApplyValue[i];
    timeInputDigitCount[i] = timeInputFieldLength[i];//视为已按满位数输入, 与屏幕显示一致
  }
  updateTimeInputDisplay();
  timeInputConfirm();//校验/写RTC/结果提示/状态切换与OK键完全同一路径
}

void timeInputHandleKey(uint16_t control_id, uint8_t state){//时间设置页按键处理: 只处理按下(state=1)
  if(NVRAM0[EM_DC_PAGE] != GDDC_PAGE_TIME_INPUT){
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] != FSMSTEP_TIME_INPUT){//结果提示停留期间(FSMSTEP_TIME_INPUT_DONE)屏蔽按键
    return;
  }
  if(state == 0U){
    //自锁选择键再次按下会发state=0; 已锁存字段必须保持按下, 不能允许被点成弹起
    if(control_id == timeInputSelectorKey[timeInputSelectedField]){
      SetButtonValue(GDDC_PAGE_TIME_INPUT, control_id, 1U);
    }
    return;
  }
  if((control_id >= (uint16_t)GDDC_PAGE_TIME_INPUT_KEY_NUM_1) &&
     (control_id <= (uint16_t)GDDC_PAGE_TIME_INPUT_KEY_NUM_9)){//数字键1-9与控件ID同号
    timeInputAppendDigit((uint8_t)control_id);
    return;
  }
  switch(control_id){
    case GDDC_PAGE_TIME_INPUT_KEY_NUM_0:{//数字键0
      timeInputAppendDigit(0U);
      break;
    }
    case GDDC_PAGE_TIME_INPUT_KEY_CLEAR:{//清空当前输入框
      timeInputClearField();
      break;
    }
    case GDDC_PAGE_TIME_INPUT_KEY_DELETE:{//退掉当前位数值
      timeInputDeleteDigit();
      break;
    }
    case GDDC_PAGE_TIME_INPUT_KEY_SEL_YEAR:{//选择年
      timeInputSelectField((uint8_t)TIME_INPUT_FIELD_YEAR);
      break;
    }
    case GDDC_PAGE_TIME_INPUT_KEY_SEL_MONTH:{//选择月
      timeInputSelectField((uint8_t)TIME_INPUT_FIELD_MONTH);
      break;
    }
    case GDDC_PAGE_TIME_INPUT_KEY_SEL_DYA:{//选择日
      timeInputSelectField((uint8_t)TIME_INPUT_FIELD_DAY);
      break;
    }
    case GDDC_PAGE_TIME_INPUT_KEY_SEL_HOUR:{//选择时
      timeInputSelectField((uint8_t)TIME_INPUT_FIELD_HOUR);
      break;
    }
    case GDDC_PAGE_TIME_INPUT_KEY_SEL_MINUTE:{//选择分
      timeInputSelectField((uint8_t)TIME_INPUT_FIELD_MINUTE);
      break;
    }
    case GDDC_PAGE_TIME_INPUT_KEY_OK:{//确认并写入RTC
      timeInputConfirm();
      break;
    }
    default:break;
  }
}

static void timeInputRequestLoop(void){//消费时间设置页请求: 仅开机密码阶段放行, 其他状态忽略
  uint16_t step;

  if(timeInputPageRequest != 0U){
    timeInputPageRequest = 0U;
    step = NVRAM0[EM_HMI_OPERA_STEP];
    if((step == FSMSTEP_WAIT_ENTER_PASSCODE) || (step == FSMSTEP_PASSCODE_INPUT)){
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_TIME_INPUT;
      timeInputEnter();
    }
  }
  timeInputApplyPendingLoop();//处理CLI提交的数值(若本拍已切页则同拍生效)
}

void dcHmiLoop(void){//HMI轮训程序
  uint8_t tmp8;
  MSG_ID_T tmpMsg;
  hmiProcessResetRequest();//CLI投递的HMI复位请求, 由主循环统一串行发送
  timeInputRequestLoop();//CLI投递的时间设置页请求: 仅开机密码阶段切页, 不打断治疗流程
  powerManagementLoop();
#if defined(CONFIG_WFSWITCH_EXPERIMENTAL) && (CONFIG_WFSWITCH_EXPERIMENTAL == 1)
  wfswLoop(&APP_CONFIG_WFSW_PORT);//试验性USB无线脚踏
#endif
  speakerLoop();
  statusLoop();
  tempControlLoop();
  gddcHmiLoop();
  listTreatmentUsbLoop();//U盘提示页面轮询(非阻塞)
  listTreatmentSavePopupLoop();//病历储存提示页(38)轮询(非阻塞), 满1秒执行被延后的页面导航
  listTreatmentVerifyResendLoop();//核对页进入后延迟重发按键基线(防画面加载把切页帧覆盖成按下态)
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_HIBERNATE){//休眠软关机
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_IDLE){//待机
    NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_POWERUP;
    return;
  }
  //状态机
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_POWERUP){//上电步骤
    RRES(SPCOIL_BEEM_ENABLE);//关闭蜂鸣器
    tempControlInit();
    sPlcSpeakerEnable();
    NVRAM0[DM_DC_OLD_PASSCODE2] = 0;
    NVRAM0[DM_DC_OLD_PASSCODE3] = 0;
    NVRAM0[EM_DC_NEW_PASSCODE2] = 0;
    NVRAM0[EM_DC_NEW_PASSCODE3] = 0;
    //检查储存密码是否合规
    NVRAM0[TMP_REG_0 + 0] = NVRAM0[DM_DC_OLD_PASSCODE0] & 0x00FF;
    NVRAM0[TMP_REG_1 + 1] = (NVRAM0[DM_DC_OLD_PASSCODE0] >> 8) & 0x00FF;
    NVRAM0[TMP_REG_2 + 2] = NVRAM0[DM_DC_OLD_PASSCODE1] & 0x00FF;
    NVRAM0[TMP_REG_3 + 3] = (NVRAM0[DM_DC_OLD_PASSCODE1] >> 8) & 0x00FF;
    if((NVRAM0[TMP_REG_0 + 0] < '0') || (NVRAM0[TMP_REG_0 + 0] > '9') ||
       (NVRAM0[TMP_REG_1 + 1] < '0') || (NVRAM0[TMP_REG_1 + 1] > '9') ||
       (NVRAM0[TMP_REG_2 + 2] < '0') || (NVRAM0[TMP_REG_2 + 2] > '9') ||
       (NVRAM0[TMP_REG_3 + 3] < '0') || (NVRAM0[TMP_REG_3 + 3] > '9')){
      NVRAM0[DM_DC_OLD_PASSCODE0] = CONFIG_HMI_DEFAULT_PASSWORD0;
      NVRAM0[DM_DC_OLD_PASSCODE1] = CONFIG_HMI_DEFAULT_PASSWORD1;
      NVRAM0[DM_DC_OLD_PASSCODE2] = CONFIG_HMI_DEFAULT_PASSWORD2;
      NVRAM0[DM_DC_OLD_PASSCODE3] = CONFIG_HMI_DEFAULT_PASSWORD3;
    }
    SSET(R_DCHMI_RESET_DOING);
    RRES(R_DCHMI_RESET_REQ);//清"本次开机已发HMI软复位"标志, 进入RESTORE_HMI后重新发
    hmiCmdSize = 0;
    queue_reset();//清空HMI指令接收缓冲区
    NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_RESTORE_HMI;
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_RESTORE_HMI){//等待HMI复位
    if(LD(R_DCHMI_RESET_REQ) == 0U){//本次开机先主动软复位HMI, 让控件47等运行时状态恢复工程默认(仅复位MCU、HMI不复位时尤其必要)
      resetGddcHmi();//EE 07 35 5A 53 A5: HMI重启
      queue_reset();//清掉HMI重启前的残留帧
      SSET(R_DCHMI_RESET_REQ);//标记已发, 下一轮起进入握手/等待
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_RESTORE_HMI;
      return;
    }
#if CONFIG_HMI_POWERUP_HANDSHAKE
    uint8_t hsDone = 0;
    uint8_t hsOk = hmiPowerupHandshake(&hsDone);
    if(!hsDone){//握手尚未结束, 保持当前状态继续等待
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_RESTORE_HMI;
      return;
    }
    if(!hsOk){//超时兜底: 打印警告后继续, 避免屏异常时开机流程卡死
      printf("%s,%d,%s:hmi handshake timeout, proceed anyway!!!!\n",__FILE__, __LINE__, __func__);
    }
    restoreHmiProceed();
#else
    T100MS(T100MS_HMI_POWERUP_DELAY, true, CONFIG_WAIT_HMI_DELAY_TIME);
    if(LD(T_100MS_START * 16 + T100MS_HMI_POWERUP_DELAY)){
      printf("%s,%d,%s:hmi delay done......\n",__FILE__, __LINE__, __func__);
      T100MS(T100MS_HMI_POWERUP_DELAY, false, CONFIG_WAIT_HMI_DELAY_TIME);
      restoreHmiProceed();
    }
    else{
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_RESTORE_HMI;
    }
#endif
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_CHECK_FAIL_DISPLAY){//自检错误显示
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_WAIT_ENTER_PASSCODE){//等待开机密码输入
    T100MS(T100MS_ENTER_PASSCODE_DELAY, true, CONFIG_WAIT_PASSWORD_DELAY_TIME);
    if(LD(T_100MS_START * 16 + T100MS_ENTER_PASSCODE_DELAY)){
      RRES(SPCOIL_BEEM_ENABLE);//关闭蜂鸣器
      T100MS(T100MS_ENTER_PASSCODE_DELAY, false, CONFIG_WAIT_PASSWORD_DELAY_TIME);
      if(RtcBackupLostAtBoot() != 0U){//RTC电池掉电: 先进入时间设置页, 保存后自动回密码流程
        NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_TIME_INPUT;
        timeInputEnter();
      }
      else{//未掉电: 保持原流程直接进入密码输入
        NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_PASSCODE_INPUT;
        NVRAM0[EM_DC_PAGE] = GDDC_PAGE_PASSCODE;
        SetScreen(NVRAM0[EM_DC_PAGE]);
      }
    }
    else{
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_WAIT_ENTER_PASSCODE;
    }
    return;
  }

  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_PASSCODE_INPUT){//输入开机密码
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_TIME_INPUT){//时间设置页等待按键(保存成功由按键处理切到提示停留)
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_TIME_INPUT_DONE){//保存成功提示停留: 满1秒后回密码输入流程
    if((HAL_GetTick() - timeInputOkTick) >= (uint32_t)CONFIG_TIME_INPUT_OK_HOLD_MS){
      if(NVRAM0[EM_DC_PAGE] == GDDC_PAGE_TIME_INPUT){//期间页面未被软关机确认等切走才执行导航
        NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_PASSCODE_INPUT;
        NVRAM0[EM_DC_PAGE] = GDDC_PAGE_PASSCODE;
        SetScreen(NVRAM0[EM_DC_PAGE]);
      }
    }
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_PASSCODE_NEW0){//等待输入新密码
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_STANDBY){//待机状态机
    SET_LASER_CH7_OFF;
    if(LD(R_ENGINEER_MODE)){//工程模式显示调试信息
      if(LDP(SPCOIL_PS1000MS)){
        updateDebugInfo();
      }
    }
    if(LDP(R_STANDBY_KEY_POSWIDTH_ADD_DOWN)){
      NVRAM0[EM_LASER_POSWIDTH] = keyRuleAdd(NVRAM0[EM_LASER_POSWIDTH], CONFIG_MAX_LASER_POSWIDTH);
      updatePosWidthDisplay();
    }
    if(LD(R_STANDBY_KEY_POSWIDTH_ADD_DOWN)){//正脉宽加按键
      T10MS(T10MS_POSWIDTH_ADD_KEYDOWN_DELAY, true, CONFIG_KEY_REPEAT_DELAY_TIME);
      if(LD(T_10MS_START * 16 + T10MS_POSWIDTH_ADD_KEYDOWN_DELAY)){
        if(LDP(SPCOIL_PS100MS) || LDN(SPCOIL_PS100MS)){
          NVRAM0[EM_LASER_POSWIDTH] = keyRuleAdd(NVRAM0[EM_LASER_POSWIDTH], CONFIG_MAX_LASER_POSWIDTH);
          updatePosWidthDisplay();
          if(NVRAM0[EM_LASER_POSWIDTH] >= CONFIG_MAX_LASER_POSWIDTH){//达到最大值后停止自加
            RRES(R_STANDBY_KEY_POSWIDTH_ADD_DOWN);
            T10MS(T10MS_POSWIDTH_ADD_KEYDOWN_DELAY, false, CONFIG_KEY_REPEAT_DELAY_TIME);
          }
        }
      }
    }
    if(LD(R_STANDBY_KEY_POSWIDTH_ADD_UP)){
      RRES(R_STANDBY_KEY_POSWIDTH_ADD_DOWN);
      T10MS(T10MS_POSWIDTH_ADD_KEYDOWN_DELAY, false, CONFIG_KEY_REPEAT_DELAY_TIME);
      updateExtralDisplay();
      RRES(R_STANDBY_KEY_POSWIDTH_ADD_UP);
    }
    if(LDP(R_STANDBY_KEY_POSWIDTH_DEC_DOWN)){
      NVRAM0[EM_LASER_POSWIDTH] = keyRuleDec(NVRAM0[EM_LASER_POSWIDTH], CONFIG_MIN_LASER_POSWIDTH);
      updatePosWidthDisplay();
    }
    if(LD(R_STANDBY_KEY_POSWIDTH_DEC_DOWN)){//正脉宽减按键
      T10MS(T10MS_POSWIDTH_DEC_KEYDOWN_DELAY, true, CONFIG_KEY_REPEAT_DELAY_TIME);
      if(LD(T_10MS_START * 16 + T10MS_POSWIDTH_DEC_KEYDOWN_DELAY)){
        if(LDP(SPCOIL_PS100MS) || LDN(SPCOIL_PS100MS)){
          NVRAM0[EM_LASER_POSWIDTH] = keyRuleDec(NVRAM0[EM_LASER_POSWIDTH], CONFIG_MIN_LASER_POSWIDTH);
          updatePosWidthDisplay();
          if(NVRAM0[EM_LASER_POSWIDTH] <= CONFIG_MIN_LASER_POSWIDTH){//达到最小值后停止自减
            RRES(R_STANDBY_KEY_POSWIDTH_DEC_DOWN);
            T10MS(T10MS_POSWIDTH_DEC_KEYDOWN_DELAY, false, CONFIG_KEY_REPEAT_DELAY_TIME);
          }
        }
      }
    }
    if(LD(R_STANDBY_KEY_POSWIDTH_DEC_UP)){
      RRES(R_STANDBY_KEY_POSWIDTH_DEC_DOWN);
      T10MS(T10MS_POSWIDTH_DEC_KEYDOWN_DELAY, false, CONFIG_KEY_REPEAT_DELAY_TIME);
      updateExtralDisplay();
      RRES(R_STANDBY_KEY_POSWIDTH_DEC_UP);
    }
    if(LDP(R_STANDBY_KEY_NEGWIDTH_ADD_DOWN)){
      NVRAM0[EM_LASER_NEGWIDTH] = keyRuleAdd(NVRAM0[EM_LASER_NEGWIDTH], CONFIG_MAX_LASER_NEGWIDTH);
      updateNegWidthDisplay();
    }
    if(LD(R_STANDBY_KEY_NEGWIDTH_ADD_DOWN)){//负脉宽加按键
      T10MS(T10MS_NEGWIDTH_ADD_KEYDOWN_DELAY, true, CONFIG_KEY_REPEAT_DELAY_TIME);
      if(LD(T_10MS_START * 16 + T10MS_NEGWIDTH_ADD_KEYDOWN_DELAY)){
        if(LDP(SPCOIL_PS100MS) || LDN(SPCOIL_PS100MS)){
          NVRAM0[EM_LASER_NEGWIDTH] = keyRuleAdd(NVRAM0[EM_LASER_NEGWIDTH], CONFIG_MAX_LASER_NEGWIDTH);
          updateNegWidthDisplay();
          if(NVRAM0[EM_LASER_NEGWIDTH] >= CONFIG_MAX_LASER_NEGWIDTH){//达到最大值后停止自加
            RRES(R_STANDBY_KEY_NEGWIDTH_ADD_DOWN);
            T10MS(T10MS_NEGWIDTH_ADD_KEYDOWN_DELAY, false, CONFIG_KEY_REPEAT_DELAY_TIME);
          }
        }
      }
    }
    if(LD(R_STANDBY_KEY_NEGWIDTH_ADD_UP)){
      RRES(R_STANDBY_KEY_NEGWIDTH_ADD_DOWN);
      T10MS(T10MS_NEGWIDTH_ADD_KEYDOWN_DELAY, false, CONFIG_KEY_REPEAT_DELAY_TIME);
      updateExtralDisplay();
      RRES(R_STANDBY_KEY_NEGWIDTH_ADD_UP);
    }
    if(LDP(R_STANDBY_KEY_NEGWIDTH_DEC_DOWN)){
      NVRAM0[EM_LASER_NEGWIDTH] = keyRuleDec(NVRAM0[EM_LASER_NEGWIDTH], CONFIG_MIN_LASER_NEGWIDTH);
      updateNegWidthDisplay();
    }
    if(LD(R_STANDBY_KEY_NEGWIDTH_DEC_DOWN)){//负脉宽减按键
      T10MS(T10MS_NEGWIDTH_DEC_KEYDOWN_DELAY, true, CONFIG_KEY_REPEAT_DELAY_TIME);
      if(LD(T_10MS_START * 16 + T10MS_NEGWIDTH_DEC_KEYDOWN_DELAY)){
        if(LDP(SPCOIL_PS100MS) || LDN(SPCOIL_PS100MS)){
          NVRAM0[EM_LASER_NEGWIDTH] = keyRuleDec(NVRAM0[EM_LASER_NEGWIDTH], CONFIG_MIN_LASER_NEGWIDTH);
          updateNegWidthDisplay();
          if(NVRAM0[EM_LASER_NEGWIDTH] <= CONFIG_MIN_LASER_NEGWIDTH){//达到最小值后停止自减
            RRES(R_STANDBY_KEY_NEGWIDTH_DEC_DOWN);
            T10MS(T10MS_NEGWIDTH_DEC_KEYDOWN_DELAY, false, CONFIG_KEY_REPEAT_DELAY_TIME);
          }
          updateNegWidthDisplay();
        }
      }
    }
    if(LD(R_STANDBY_KEY_NEGWIDTH_DEC_UP)){
      RRES(R_STANDBY_KEY_NEGWIDTH_DEC_DOWN);
      T10MS(T10MS_NEGWIDTH_DEC_KEYDOWN_DELAY, false, CONFIG_KEY_REPEAT_DELAY_TIME);
      updateExtralDisplay();
      RRES(R_STANDBY_KEY_NEGWIDTH_DEC_UP);
    }

    if(LDP(SPCOIL_PS200MS)){
      if(LD(R_FAULT)){
        if(LD(R_TEMP_FAULT)){
          if(LD(R_LASER_A_DIODE_TEMP_HIGH)){//激光器高温保护
            updateWarnMsgDisplay(ERR_LASER_A_DIODE_TEMP_HIGH);
          }
          else if(LD(R_LASER_A_DIODE_TEMP_LOW)){
            updateWarnMsgDisplay(ERR_LASER_A_DIODE_TEMP_LOW);
          }
          else if(LD(R_LASER_B_DIODE_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_LASER_B_DIODE_TEMP_HIGH);
          }
          else if(LD(R_LASER_B_DIODE_TEMP_LOW)){
            updateWarnMsgDisplay(ERR_LASER_B_DIODE_TEMP_LOW);
          }
          else if(LD(R_LASER_A_COUPLER_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_LASER_A_COUPLER_TEMP_HIGH);
          }
          else if(LD(R_LASER_B_COUPLER_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_LASER_B_COUPLER_TEMP_HIGH);
          }
          else if(LD(R_LASER_A_COUPLER_TEMP_LOW)){
            updateWarnMsgDisplay(ERR_LASER_A_COUPLER_TEMP_LOW);
          }
          else if(LD(R_LASER_B_COUPLER_TEMP_LOW)){
            updateWarnMsgDisplay(ERR_LASER_B_COUPLER_TEMP_LOW);
          }
          else if(LD(R_LASER_A_CRYST0_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_LASER_A_CRYST0_TEMP_HIGH);
          }
          else if(LD(R_LASER_A_CRYST0_TEMP_LOW)){
            updateWarnMsgDisplay(ERR_LASER_A_CRYST0_TEMP_LOW);
          }
          else if(LD(R_LASER_A_CRYST1_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_LASER_A_CRYST1_TEMP_HIGH);
          }
          else if(LD(R_LASER_A_CRYST1_TEMP_LOW)){
            updateWarnMsgDisplay(ERR_LASER_A_CRYST1_TEMP_LOW);
          }
          else if(LD(R_LASER_B_CRYST0_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_LASER_B_CRYST0_TEMP_HIGH);
          }
          else if(LD(R_LASER_B_CRYST0_TEMP_LOW)){
            updateWarnMsgDisplay(ERR_LASER_B_CRYST0_TEMP_LOW);
          }
          else if(LD(R_LASER_B_CRYST1_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_LASER_B_CRYST1_TEMP_HIGH);
          }
          else if(LD(R_LASER_B_CRYST1_TEMP_LOW)){
            updateWarnMsgDisplay(ERR_LASER_B_CRYST1_TEMP_LOW);
          }
          else if(LD(R_HT0_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_HT0_TEMP_HIGH);
          }
          else if(LD(R_HT1_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_HT1_TEMP_HIGH);
          }
          else if(LD(R_HT2_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_HT2_TEMP_HIGH);
          }
          else if(LD(R_HT3_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_HT3_TEMP_HIGH);
          }
          else if(LD(R_HWATER_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_HWATER_TEMP_HIGH);
          }
          else if(LD(R_HWATER_TEMP_LOW)){
            updateWarnMsgDisplay(ERR_HWATER_TEMP_LOW);
          }
          else if(LD(R_CWATER_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_CWATER_TEMP_HIGH);
          }
          else if(LD(R_CWATER_TEMP_LOW)){
            updateWarnMsgDisplay(ERR_CWATER_TEMP_LOW);
          }
          else if(LD(R_AMBIENT0_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_AMBIENT0_TEMP_HIGH);
          }
          else if(LD(R_AMBIENT0_TEMP_LOW)){
            updateWarnMsgDisplay(ERR_AMBIENT0_TEMP_LOW);
          }
          else if(LD(R_AMBIENT1_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_AMBIENT1_TEMP_HIGH);
          }
          else if(LD(R_AMBIENT1_TEMP_LOW)){
            updateWarnMsgDisplay(ERR_AMBIENT1_TEMP_LOW);
          }
          else if(LD(R_AMBIENT2_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_AMBIENT2_TEMP_HIGH);
          }
          else if(LD(R_AMBIENT2_TEMP_LOW)){
            updateWarnMsgDisplay(ERR_AMBIENT2_TEMP_LOW);
          }
          else if(LD(R_AMBIENT3_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_AMBIENT3_TEMP_HIGH);
          }
          else if(LD(R_AMBIENT3_TEMP_LOW)){
            updateWarnMsgDisplay(ERR_AMBIENT3_TEMP_LOW);
          }
          else if(LD(R_HDC1080_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_HDC1080_TEMP_HIGH);
          }
          else if(LD(R_HDC1080_TEMP_LOW)){
            updateWarnMsgDisplay(ERR_HDC1080_TEMP_LOW);
          }
          else if(LD(R_DHT11_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_DHT11_TEMP_HIGH);
          }
          else if(LD(R_DHT11_TEMP_LOW)){
            updateWarnMsgDisplay(ERR_DHT11_TEMP_HIGH);
          }
          else if(LD(R_MCU_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_MCU_TEMP_HIGH);
          }
          else if(LD(R_MCU_TEMP_LOW)){
            updateWarnMsgDisplay(ERR_MCU_TEMP_LOW);
          }
          else if(LD(R_MBAT_TEMP_HIGH)){
            updateWarnMsgDisplay(ERR_MBAT_TEMP_HIGH);
          }
          else if(LD(R_MBAT_TEMP_LOW)){
            updateWarnMsgDisplay(ERR_MBAT_TEMP_LOW);
          }
          else if(LD(R_HWATER_FLOW_LOW)){
            updateWarnMsgDisplay(ERR_HWATER_FLOW_LOW);
          }
          else if(LD(R_CWATER_FLOW_LOW)){
            updateWarnMsgDisplay(ERR_CWATER_FLOW_LOW);
          }
        }
        else if(LD(R_FLOW_FAULT)){
          if(LD(R_HWATER_FLOW_LOW)){
            updateWarnMsgDisplay(ERR_HWATER_FLOW_LOW);
          }
          else if(LD(R_CWATER_FLOW_LOW)){
            updateWarnMsgDisplay(ERR_CWATER_FLOW_LOW);
          }
        }
        else if(LD(R_HUMIDITY_FALUT)){
          if(LD(R_DHT11_HUMIDITY_HIGH)){
            updateWarnMsgDisplay(ERR_DHT11_TEMP_HIGH);
          }
          else if(LD(R_DHT11_HUMIDITY_LOW)){
            updateWarnMsgDisplay(ERR_DHT11_TEMP_LOW);
          }
          else if(LD(R_HDC1080_HUMIDITY_HIGH)){
            updateWarnMsgDisplay(ERR_HDC1080_HUMIDITY_HIGH);
          }
          else if(LD(R_HDC1080_HUMIDITY_LOW)){
            updateWarnMsgDisplay(ERR_HDC1080_HUMIDITY_LOW);
          }
        }
        else if(LD(R_ESTOP)){//急停按下
          updateWarnMsgDisplay(ERR_ESTOP_PRESS);
        }
        else if(LD(R_INTERLOCK)){//安全连锁拔出
          updateWarnMsgDisplay(ERR_INTERLOCK_UNPLUG);
        }
        else if(LDB(R_FIBER_PROBE)){//光纤拔出
          updateWarnMsgDisplay(ERR_FIBER_UNPLUG);
        }
        else if(LD(R_WIRELESS_ADAPTER_FAULT)){//无线脚踏模式: 无线适配器不在线
          updateWarnMsgDisplay(ERR_WIRELESS_ADAPTER_INVALID);
        }
        else if(statusFootswitchSrcLost()){//在用脚踏源被拔出(有线插头/无线适配器, DEF-SW-010)
          updateWarnMsgDisplay(ERR_FOOTSWITCH_SRC_LOST);
        }
        else if(LDB(R_FOOTSWITCH_PLUG)){//脚踏拔出
          updateWarnMsgDisplay(ERR_FOOTSWITCH_UNPLUG);
        }
        else if(LDB(R_RFID_PASS)){//光纤ID不匹配
          updateWarnMsgDisplay(ERR_FIBER_MISSMATE);
        }
        else{
          MSG_ID_T canMsg = canDevAlarmMsg();//CAN 外设报警: 硬件故障位都不亮时也要报(E70/E75/E74/E71/E78/E73)
          if(canMsg != ERR_NO_ERROR){
            updateWarnMsgDisplay(canMsg);
          }
        }
        standbyKeyTouchEnable(false);//禁止Standby触摸
        NVRAM0[SPREG_BEEM_MODE] = BEEM_MODE_3;//设置喇叭声音模式
        NVRAM0[SPREG_BEEM_VOLUME] = NVRAM0[DM_BEEM_VOLUME];
        SSET(SPCOIL_BEEM_ENABLE);//启动喇叭
      }
      else{//无故障显示
        if(s_readyRefuseHoldTicks == 0U){//E64 提示保持期内不覆盖(AI_RULES 10.6)
          MSG_ID_T canMsg = canDevAlarmMsg();//CAN 外设报警不属于 R_FAULT, 掉线/不兼容也要常驻提示
          RRES(SPCOIL_BEEM_ENABLE);
          updateWarnMsgDisplay((canMsg != ERR_NO_ERROR) ? canMsg : ERR_NO_ERROR);
          standbyKeyTouchEnable(true);
        }
      }
    }
    if((s_readyRefuseHoldTicks == 0U) && LDB(R_FAULT) && LDP(SPCOIL_PS100MS)){//无故障显示
      MSG_ID_T canHold = canDevAlarmMsg();
      RRES(SPCOIL_BEEM_ENABLE);
      if(canHold != ERR_NO_ERROR){//CAN 外设报警优先于 E66 常驻提示(不改动其它码的既有刷新口径)
        updateWarnMsgDisplay(canHold);
      }
      else{
        //RTC 时基降级(LSI)或已停走不拦治疗, 但要在待机页常驻提示 E66, 否则被"无故障"文案冲掉(DEF-RTC-001)
        updateWarnMsgDisplay((RtcClockDegraded() != 0U) ? ERR_RTC_CLOCK_DEGRADED : ERR_NO_ERROR);
      }
      standbyKeyTouchEnable(true);
    }
    if(s_readyRefuseHoldTicks != 0U){//拒绝提示保持约 1 s, 每拍重发布局避免被无故障刷新冲掉
      if(LDP(SPCOIL_PS100MS)){
        s_readyRefuseHoldTicks--;
      }
      updateWarnMsgDisplay(s_readyRefuseHoldMsg);//保的是触发拒绝的那条码, 不许硬写 E64
    }
    if(LD(R_STANDBY_KEY_ENTER_OPTION_DOWN)){//点击OPTION
      RRES(SPCOIL_BEEM_ENABLE);//关闭蜂鸣器
      if(LD(R_ENGINEER_MODE)){
        SetControlVisiable(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_ENTER_ENGINEER, true);//显示控件
        SetControlEnable(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_ENTER_ENGINEER ,true);//使能控件
      }
      else{
        SetControlVisiable(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_ENTER_ENGINEER, false);//显示控件
        SetControlEnable(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_KEY_ENTER_ENGINEER ,false);//使能控件
      }
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_OPTION;
      updateOptionDisplay();
      NVRAM0[EM_DC_PAGE] = GDDC_PAGE_OPTION;
      SetScreen(NVRAM0[EM_DC_PAGE]);
      RRES(R_STANDBY_KEY_ENTER_OPTION_DOWN);
    }else
    if(LD(R_STANDBY_KEY_STNADBY_DOWN) && LD(X_ESTOP_NC)){//点击READY 且急停未按下
      //脚踏已踩着(无线脚踏锁存按住/有线脚踏一直踩着)时直接拒绝: 必须先松开再踩, 三源行为一致(AI_RULES 10.6)
      if(LD(R_FOOTSWITCH_PRESS)){
        printf("%s,%d,%s:ready refused, footswitch already pressed\n", __FILE__, __LINE__, __func__);
        updateWarnMsgDisplay(ERR_FOOTSWITCH_PRESSED);
        s_readyRefuseHoldMsg = ERR_FOOTSWITCH_PRESSED;//保持期内保的是本码
        s_readyRefuseHoldTicks = 5U;//提示保持约 1 s, 否则下一拍无故障刷新会把它冲掉
        RRES(R_STANDBY_KEY_STNADBY_DOWN);
        return;
      }
      //在用脚踏源被拔出(有线插头/无线适配器)时拒绝进入 READY: 即使另一路仍在线也不放宽(AI_RULES 10.4, DEF-SW-010)
      if(statusFootswitchSrcLost()){
        printf("%s,%d,%s:ready refused, footswitch source unplugged\n", __FILE__, __LINE__, __func__);
        updateWarnMsgDisplay(ERR_FOOTSWITCH_SRC_LOST);
        s_readyRefuseHoldMsg = ERR_FOOTSWITCH_SRC_LOST;//保持期内保的是本码(否则下一拍就被冲掉)
        s_readyRefuseHoldTicks = 5U;
        RRES(R_STANDBY_KEY_STNADBY_DOWN);
        return;
      }
      //进入READY前硬断言: 诊断页的安全屏蔽必须全部关闭(不允许带着屏蔽进入临床出光)
      if(statusSafeCheckDisabledCount() != 0U){
        printf("%s,%d,%s:ready refused, safety check disabled cnt=%u\n", __FILE__, __LINE__, __func__,
               (unsigned)statusSafeCheckDisabledCount());
        updateWarnMsgDisplay(ERR_SAFE_CHECK_DISABLED);
        s_readyRefuseHoldMsg = ERR_SAFE_CHECK_DISABLED;//保持期内保的是本码(禁止被 E64 文案覆盖)
        s_readyRefuseHoldTicks = 5U;//提示保持约 1 s, 否则下一拍无故障刷新会把它冲掉
        RRES(R_STANDBY_KEY_STNADBY_DOWN);//消费按键: 不消费则按住期间每拍重复拒绝并刷屏(实测 100Hz/879 行)
        return;
      }
      //脉宽/周期/模式合法性校验(GB 9706.222-2022 201.13.1.101 c 关断失效):
      //不合法直接拒绝进入READY, 不装订定时器, 也不改状态机(停在待机页并给错误码)
      tmp8 = sPlcLaserParamCheck((int8_t)NVRAM0[EM_LASER_PULSE_MODE],
                                 NVRAM0[EM_LASER_POSWIDTH], NVRAM0[EM_LASER_NEGWIDTH]);
      if(tmp8 != 0U){
        printf("%s,%d,%s:param check fail code=%u mode=%d pos=%d neg=%d\n", __FILE__, __LINE__, __func__,
               (unsigned)tmp8, (int)NVRAM0[EM_LASER_PULSE_MODE],
               (int)NVRAM0[EM_LASER_POSWIDTH], (int)NVRAM0[EM_LASER_NEGWIDTH]);
        updateWarnMsgDisplay(ERR_LASER_PARAM);
        s_readyRefuseHoldMsg = ERR_LASER_PARAM;//保持期内保的是本码(禁止被 E64 文案覆盖)
        s_readyRefuseHoldTicks = 5U;//提示保持约 1 s, 与其它拒绝分支一致
        RRES(R_STANDBY_KEY_STNADBY_DOWN);//消费按键: 不消费则按住期间每拍重复拒绝并刷屏
        return;
      }
      //CAN 外设报警(§8.3/§8.4): 绑定过的外设离线/测温无效/抽拉故障/不兼容/缺能力/功耗超限时拒绝进入 READY。
      //判定已按 600 ms 去抖, 这里不再二次计时; 与其它拒绝分支一样消费按键, 避免按住刷屏。
      tmpMsg = canDevAlarmMsg();
      if(tmpMsg != ERR_NO_ERROR){
        printf("%s,%d,%s:ready refused, can_dev alarm msg=%u\n", __FILE__, __LINE__, __func__,
               (unsigned)tmpMsg);
        updateWarnMsgDisplay(tmpMsg);
        s_readyRefuseHoldMsg = tmpMsg;//保持期内保的是本码(禁止被 E64 文案覆盖)
        s_readyRefuseHoldTicks = 5U;
        RRES(R_STANDBY_KEY_STNADBY_DOWN);
        return;
      }
      //通道DAC硬上限: 按当前标定表把上限收紧到"本通道最大额定功率"对应的码(UPDAC0/1 写口钳制)
      sPlcDacSetLaserLimit(0U, fitLaserToCode(LASER_CHANNEL_CH0, CONFIG_MAX_LASER_POWER_CH0, &deviceConfig, true));
      // 单路配置不含 CH1: 硬上限直接 0(不看表), 与 CONFIG_LASER_CH_MASK bit1=0 一致
      sPlcDacSetLaserLimit(1U, ((((CONFIG_LASER_CH_MASK) & 0x02U) != 0U)
                               ? fitLaserToCode(LASER_CHANNEL_CH1, CONFIG_MAX_LASER_POWER_CH1, &deviceConfig, true)
                               : 0U));
      sPlcLaserMonReset();//清上一轮输出监测的锁存与基线(宏关闭时为空)
      SET_SAFE_RESET_ON;//复位急停
      CLRD(EM_LASER_RELEASE_TIME);
      CLRD(EM_LASER_TRIG_TIME);
      LaserTimer_Mode = (int8_t)NVRAM0[EM_LASER_PULSE_MODE];
      printf("%s,%d,%s:set laser mode=%d\n",__FILE__, __LINE__, __func__, LaserTimer_Mode);
      LaserTimer_TMate     = NVRAM0[EM_LASER_POSWIDTH];
      LaserTimer_TOvertime   = NVRAM0[EM_LASER_POSWIDTH] + NVRAM0[EM_LASER_NEGWIDTH];
      printf("%s,%d,%s:set LaserTimer_TMate=%d\n", __FILE__, __LINE__, __func__, LaserTimer_TMate);
      printf("%s,%d,%s:set LaserTimer_TOvertime=%d\n", __FILE__, __LINE__, __func__, LaserTimer_TOvertime);
      //ACOUSTIC 初始化
      if(NVRAM0[EM_LASER_PULSE_MODE] == LASER_MODE_CW){
        //能量大于设置功率的两倍
        if(NVRAM0[DM_SCHEME_CLASSIFY] == SCHEME_PROCTOLOGY){
          if((NVRAM0[DM_SCHEME_INDEX] == 0) ||
             (NVRAM0[DM_SCHEME_INDEX] == 1) ||
             (NVRAM0[DM_SCHEME_INDEX] == 2)){
            RRES(R_ACOUSTIC_ENABLE);
          }
          else{
            SSET(R_ACOUSTIC_ENABLE);
          }
        }
        else{
          SSET(R_ACOUSTIC_ENABLE);
        }
        NVRAM0[EM_ACOUSTIC_TIME_STEP] = 1;//CW模式每次加减量1秒
        //NVRAM0[EM_ACOUSTIC_ENERGY_STEP] = NVRAM0[EM_LASER_POWER_TOTAL] / 10;//CW模式每次加减量
        NVRAM0[EM_ACOUSTIC_ENERGY_STEP] = NVRAM0[EM_LASER_POWER_TOTAL];//CW模式每次加减量
        NVRAM0[EM_ACOUSTIC_TIME] = 1;//初始为1秒
        NVRAM0[EM_ACOUSTIC_ENERGY] = NVRAM0[EM_ACOUSTIC_TIME] * NVRAM0[EM_LASER_POWER_TOTAL];
        NVRAM0[EM_ACOUSTIC_TIME_MIN] = 1;//最小1秒
        NVRAM0[EM_ACOUSTIC_TIME_MAX] = NVRAM0[EM_ACOUSTIC_TIME_STEP] * 50;//最大100秒
        NVRAM0[EM_ACOUSTIC_ENERGY_MIN] = NVRAM0[EM_ACOUSTIC_TIME_MIN] * NVRAM0[EM_LASER_POWER_TOTAL];
        NVRAM0[EM_ACOUSTIC_ENERGY_MAX] = NVRAM0[EM_LASER_POWER_TOTAL] * NVRAM0[EM_ACOUSTIC_TIME_MAX];
      }
      if(NVRAM0[EM_LASER_PULSE_MODE] == LASER_MODE_MP){
        //脉冲大于1秒启用提示音
        if((NVRAM0[EM_LASER_POSWIDTH] >= 1000) && (NVRAM0[EM_LASER_NEGWIDTH] >= 1000)){//周期大于2000mS
          SSET(R_ACOUSTIC_ENABLE);
          NVRAM0[EM_ACOUSTIC_TIME_STEP] = (NVRAM0[EM_LASER_POSWIDTH] / 1000) + (NVRAM0[EM_LASER_NEGWIDTH] / 1000);
          NVRAM0[EM_ACOUSTIC_TIME] = NVRAM0[EM_ACOUSTIC_TIME_STEP];

          NVRAM0[EM_ACOUSTIC_ENERGY_STEP] = (NVRAM0[EM_LASER_POSWIDTH] /1000) * NVRAM0[EM_LASER_POWER_TOTAL];
          NVRAM0[EM_ACOUSTIC_ENERGY] = NVRAM0[EM_ACOUSTIC_ENERGY_STEP];

          NVRAM0[EM_ACOUSTIC_TIME_MIN] = NVRAM0[EM_ACOUSTIC_TIME_STEP];
          NVRAM0[EM_ACOUSTIC_TIME_MAX] = NVRAM0[EM_ACOUSTIC_TIME_MIN] * 10;//最大100周期
          NVRAM0[EM_ACOUSTIC_ENERGY_MIN] = NVRAM0[EM_ACOUSTIC_ENERGY_STEP];
          NVRAM0[EM_ACOUSTIC_ENERGY_MAX] = NVRAM0[EM_LASER_POWER_TOTAL] * NVRAM0[EM_ACOUSTIC_TIME_MAX];
        }
        else{
          RRES(R_ACOUSTIC_ENABLE);
        }
      }
      //调试信息
      if(LD(R_ACOUSTIC_ENABLE)){
        printf("%s,%d,%s:acoustic enable!\n", __FILE__, __LINE__, __func__);
      }
      else{
        printf("%s,%d,%s:acoustic disable!\n", __FILE__, __LINE__, __func__);
      }
      printf("%s,%d,%s:acoustic time step = %d\n", __FILE__, __LINE__, __func__, NVRAM0[EM_ACOUSTIC_TIME_STEP]);
      printf("%s,%d,%s:acoustic time min = %d\n", __FILE__, __LINE__, __func__, NVRAM0[EM_ACOUSTIC_TIME_MIN]);
      printf("%s,%d,%s:acoustic time max = %d\n", __FILE__, __LINE__, __func__, NVRAM0[EM_ACOUSTIC_TIME_MAX]);

      printf("%s,%d,%s:acoustic energy step = %d\n", __FILE__, __LINE__, __func__, NVRAM0[EM_ACOUSTIC_ENERGY_STEP]);
      printf("%s,%d,%s:acoustic energy min = %d\n", __FILE__, __LINE__, __func__, NVRAM0[EM_ACOUSTIC_ENERGY_MIN]);
      printf("%s,%d,%s:acoustic energy max = %d\n", __FILE__, __LINE__, __func__, NVRAM0[EM_ACOUSTIC_ENERGY_MAX]);

      //校正输出功率

#if defined(APP_CONFIG_WAVE_1470_635)
      if(NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH0){
        NVRAM0[SPREG_DAC_0] = fitLaserToCode(LASER_CHANNEL_CH0, NVRAM0[EM_LASER_POWER_CH0], &deviceConfig, true);
        UPDAC0();
        NVRAM0[SPREG_DAC_1] = 0;
        UPDAC1();
      }
      if(NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH1){
        NVRAM0[SPREG_DAC_0] = 0;
        UPDAC0();
        NVRAM0[SPREG_DAC_1] = fitLaserToCode(LASER_CHANNEL_CH1, NVRAM0[EM_LASER_POWER_CH1], &deviceConfig, true);
        UPDAC1();
      }
      if(NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH2){
        NVRAM0[SPREG_DAC_0] = 0;UPDAC0();
        NVRAM0[SPREG_DAC_1] = 0;UPDAC1();
      }
      NVRAM0[SPREG_DAC_16] = (NVRAM0[DM_RAIM_BRG] * deviceConfig.redAimGain) + deviceConfig.redAimOffset;
      UPDAC16();//打开红光
#endif

#if defined(APP_CONFIG_WAVE_1940_1470_635)
      if(NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH0){
        NVRAM0[SPREG_DAC_0] = fitLaserToCode(LASER_CHANNEL_CH0, NVRAM0[EM_LASER_POWER_CH0], &deviceConfig, true);
        UPDAC0();
        NVRAM0[SPREG_DAC_1] = 0;
        UPDAC1();
      }
      if(NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH1){
        NVRAM0[SPREG_DAC_0] = 0;
        UPDAC0();
        NVRAM0[SPREG_DAC_1] = fitLaserToCode(LASER_CHANNEL_CH1, NVRAM0[EM_LASER_POWER_CH1], &deviceConfig, true);
        UPDAC1();
      }
      if(NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH2){
        NVRAM0[SPREG_DAC_0] = 0;UPDAC0();
        NVRAM0[SPREG_DAC_1] = 0;UPDAC1();
      }
      NVRAM0[SPREG_DAC_16] = (NVRAM0[DM_RAIM_BRG] * deviceConfig.redAimGain) + deviceConfig.redAimOffset;
      UPDAC16();//打开红光
#endif

      printf("%s,%d,%s:SPREG_DAC_0=0x%04X\n", __FILE__, __LINE__, __func__, NVRAM0[SPREG_DAC_0]);
      printf("%s,%d,%s:SPREG_DAC_1=0x%04X\n", __FILE__, __LINE__, __func__, NVRAM0[SPREG_DAC_1]);
      printf("%s,%d,%s:SPREG_DAC_2=0x%04X\n", __FILE__, __LINE__, __func__, NVRAM0[SPREG_DAC_2]);
      printf("%s,%d,%s:SPREG_DAC_3=0x%04X\n", __FILE__, __LINE__, __func__, NVRAM0[SPREG_DAC_3]);
      printf("%s,%d,%s:SPREG_DAC_4=0x%04X\n", __FILE__, __LINE__, __func__, NVRAM0[SPREG_DAC_4]);
      printf("%s,%d,%s:SPREG_DAC_5=0x%04X\n", __FILE__, __LINE__, __func__, NVRAM0[SPREG_DAC_5]);
      printf("%s,%d,%s:SPREG_DAC_6=0x%04X\n", __FILE__, __LINE__, __func__, NVRAM0[SPREG_DAC_6]);
      printf("%s,%d,%s:SPREG_DAC_7=0x%04X\n", __FILE__, __LINE__, __func__, NVRAM0[SPREG_DAC_7]);
      printf("%s,%d,%s:SPREG_DAC_16=0x%04X\n", __FILE__, __LINE__, __func__, NVRAM0[SPREG_DAC_16]);
      printf("%s,%d,%s:SPREG_DAC_17=0x%04X\n", __FILE__, __LINE__, __func__, NVRAM0[SPREG_DAC_17]);
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_READY_LOAD_PARA;
      //进入本步时若脚踏已踩着(无线锁存按住最典型), 必须先松开才允许用它切到 READY(AI_RULES 10.6)
      s_readyPressArmRelease = (LD(R_FOOTSWITCH_PRESS) != 0U) ? 1U : 0U;
      RRES(R_STANDBY_KEY_STNADBY_DOWN);
      standbyKeyValue(0);
      //先刷新READY页控件(指令带screen id,可预刷新后台页面)
      NVRAM0[EM_DC_PAGE] = GDDC_PAGE_READY;//指定目标页面
      //冻结画面: 屏幕保持STANDBY, 使预刷新与SetScreen切页的整屏重绘过程不可见, 消除进入READY的闪烁
      SetScreenUpdateEnable(0U);
      readyPageTouchEnable(0);
      readyKeyValue(1);
      updateReadyDisplay();
      SetScreen(NVRAM0[EM_DC_PAGE]);//再切换页面,避免上一页控件残留
      //解冻: 一次性重绘完整READY页(背景图+已预填控件), 无中间清屏/逐元素绘制, 故不闪
      SetScreenUpdateEnable(1U);
      SET_SAFE_RESET_OFF;//复位急停
    }
    if(LD(R_STANDBY_KEY_SCHEME_NEXT_DOWN)){
      goNextScheme();
      loadSelectScheme(NVRAM0[DM_SCHEME_CLASSIFY], NVRAM0[DM_SCHEME_INDEX]);//切换方案
      updateStandbyDisplay();
      RRES(R_STANDBY_KEY_SCHEME_NEXT_DOWN);
    }
    if(LD(R_STANDBY_KEY_SCHEME_LAST_DOWN)){
      goLastScheme();
      loadSelectScheme(NVRAM0[DM_SCHEME_CLASSIFY], NVRAM0[DM_SCHEME_INDEX]);
      updateStandbyDisplay();
      RRES(R_STANDBY_KEY_SCHEME_LAST_DOWN);
    }
    if(LD(R_STANDBY_KEY_ENTER_LIST_TREATMENT_DOWN)){
      //切换到GDDC_PAGE_LIST_PATIENT页面: 患者按EPROM储存顺序排列, 每页5人(NAME/ID/RECORD_COUNT_0-4)
      //KEY_PAGE_UP/KEY_PAGE_DOWN为整页翻页: 按一次向前/向后翻5个患者, 到第一页/最后一页时不再移动
      //KEY_SELECT_PATIENT_0-4选择当前页对应位置的患者; SEARCH_NAME输入字母时按姓名前缀实时过滤
      //PAGE_NUM显示当前页/总页数, CAPACITY显示全局去重患者数与记录数

      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_LIST_TREATMENT;
      NVRAM0[EM_DC_PAGE] = GDDC_PAGE_LIST_PATIENT;
      //先重建患者视图并显示第一页, 再切页避免上一页控件残留
      enterListTreatmentPage();
      SetScreen(NVRAM0[EM_DC_PAGE]);//再切换页面,避免上一页控件残留
      //清除进入标志,避免返回待机状态后标志残留导致再次自动进入本页
      RRES(R_STANDBY_KEY_ENTER_LIST_TREATMENT_DOWN);
    }
    return;
  }
  // CAN 外设报警(E70/E71/E73/E74/E75/E78; 测温黄警 safe_warn 也报 E75)在 READY 流程任意阶段出现:
  // 强制停光并退回待机; 报警消失后不自动恢复出光/不回 READY, 必须操作者重新按 READY 进入(2026-12-28 裁决)
  if((NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_READY_LOAD_PARA) ||
     (NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_READY_LOAD_DONE) ||
     (NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_LASER_WAIT_TRIGGER) ||
     (NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_LASER_EMITING)){
    tmpMsg = canDevAlarmMsg();
    if(tmpMsg != ERR_NO_ERROR){
      printf("%s,%d,%s:can_dev alarm forced stop, step=%d msg=%u\n", __FILE__, __LINE__, __func__,
             (int)NVRAM0[EM_HMI_OPERA_STEP], (unsigned)tmpMsg);
      EDLAR();//停止发射
      prvSpeakerStop();//停提示音: 光停与音停必须同拍
      NVRAM0[SPREG_DAC_0] = 0;NVRAM0[SPREG_DAC_1] = 0;NVRAM0[SPREG_DAC_2] = 0;NVRAM0[SPREG_DAC_3] = 0;
      NVRAM0[SPREG_DAC_4] = 0;NVRAM0[SPREG_DAC_5] = 0;NVRAM0[SPREG_DAC_6] = 0;NVRAM0[SPREG_DAC_7] = 0;
      UPDAC0();UPDAC1();UPDAC2();UPDAC3();UPDAC4();UPDAC5();UPDAC6();UPDAC7();
      NVRAM0[SPREG_DAC_16] = 0;UPDAC16();//关闭红激光
      NVRAM0[SPREG_DAC_17] = 0;UPDAC17();//关闭绿激光
      T100MS(T100MS_READY_BEEM_DELAY, false, 3);//停止2秒计时器
      returnStandbyDisplay();//统一返回待机页面(报警消失后不回 READY、不自动恢复出光)
      standbyKeyValue(0);
      updateWarnMsgDisplay(ERR_NO_ERROR);//SetScreen 重绘会把报警栏恢复默认空串, 先清缓存再强制重发本码
      updateWarnMsgDisplay(tmpMsg);
      return;
    }
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_READY_LOAD_PARA){//等待蜂鸣器
    //进入READY即按声学使能状态放开提示音键, 无需先踩脚踏发射激光(回归 7bf6d620)
    if(LD(R_ACOUSTIC_ENABLE)){
      readyPageTouchEnable(1);
    }
    else{
      readyPageTouchEnable(0);
    }
    NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_READY_LOAD_DONE;
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_READY_LOAD_DONE){//2秒内脚踏无法使用
    if(LD(R_ENGINEER_MODE)){//工程模式显示调试信息(本步需驻留到脚踏动作,必须周期刷新)
      if(LDP(SPCOIL_PS1000MS)){
        updateDebugInfo();
      }
    }
    T100MS(T100MS_READY_BEEM_DELAY, true, CONFIG_STANDBY_BEEM_DELAY_TIME);//启动计时器延时2000mS 打开计时器
    if(LD(R_FOOTSWITCH_PRESS) == 0U){
      s_readyPressArmRelease = 0U;//脚踏已松开, 允许后续踩下进 READY(AI_RULES 10.6)
    }
    if((s_readyPressArmRelease == 0U) && LD(T_100MS_START * 16 + T100MS_READY_BEEM_DELAY) && LDB(R_FOOTSWITCH_PRESS)){
      T100MS(T100MS_READY_BEEM_DELAY, false, 3);
      readyPageTouchEnable(1);
      NVRAM0[EM_DC_PAGE] = GDDC_PAGE_READY;//指定目标页面
      //先刷新READY页控件使能状态(指令带screen id,可预刷新)
      if(LD(R_ACOUSTIC_ENABLE)){
        SetControlEnable(GDDC_PAGE_READY, GDDC_PAGE_READY_KEY_ACOUSTIC_ENERGY_ADD, true);
        SetControlEnable(GDDC_PAGE_READY, GDDC_PAGE_READY_KEY_ACOUSTIC_ENERGY_INC, true);
        SetControlEnable(GDDC_PAGE_READY, GDDC_PAGE_READY_KEY_ACOUSTIC_TIME_ADD, true);
        SetControlEnable(GDDC_PAGE_READY, GDDC_PAGE_READY_KEY_ACOUSTIC_TIME_INC, true);
      }
      else{
        SetControlEnable(GDDC_PAGE_READY, GDDC_PAGE_READY_KEY_ACOUSTIC_ENERGY_ADD, false);
        SetControlEnable(GDDC_PAGE_READY, GDDC_PAGE_READY_KEY_ACOUSTIC_ENERGY_INC, false);
        SetControlEnable(GDDC_PAGE_READY, GDDC_PAGE_READY_KEY_ACOUSTIC_TIME_ADD, false);
        SetControlEnable(GDDC_PAGE_READY, GDDC_PAGE_READY_KEY_ACOUSTIC_TIME_INC, false);
      }
      SetScreen(NVRAM0[EM_DC_PAGE]);//控件刷新后再切页,避免控件残留
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_LASER_WAIT_TRIGGER;
      //切页时若脚踏已踩着, 同样要求先松开再踩才允许触发(DEF-SW-010, 与 AI_RULES 10.6 同一口径)
      s_readyPressArmRelease = (LD(R_FOOTSWITCH_PRESS) != 0U) ? 1U : 0U;
    }
    else{
      if(LD(R_STANDBY_KEY_STNADBY_UP)){//REDAY 弹起
        RRES(SPCOIL_BEEM_ENABLE);//关闭蜂鸣器
        T100MS(T100MS_READY_BEEM_DELAY, false, 3);
        NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_LASER_WAIT_TRIGGER;
      }
      else{
        if(LDP(R_FOOTSWITCH_PRESS)){
          NVRAM0[SPREG_BEEM_MODE] = BEEM_MODE_3;
          NVRAM0[SPREG_BEEM_VOLUME] = NVRAM0[DM_BEEM_VOLUME];
          SSET(SPCOIL_BEEM_ENABLE);
          printf("%s,%d,%s:set Beem mode:%d\n", __FILE__, __LINE__, __func__, NVRAM0[SPREG_BEEM_MODE]);
          printf("%s,%d,%s:set Beem freq:%d\n", __FILE__, __LINE__, __func__, NVRAM0[SPREG_BEEM_FREQ]);
          printf("%s,%d,%s:set Beem on\n", __FILE__, __LINE__, __func__);
          if(NVRAM0[EM_DC_PAGE] != GDDC_PAGE_POPUP_WEAR_SAFETY){
            NVRAM0[EM_DC_PAGE] = GDDC_PAGE_POPUP_WEAR_SAFETY;//切换待机页面
            SetScreen(NVRAM0[EM_DC_PAGE]);
          }
        }
        if(LDN(R_FOOTSWITCH_PRESS)){
          RRES(SPCOIL_BEEM_ENABLE);
          if(NVRAM0[EM_DC_PAGE] != GDDC_PAGE_READY){
            NVRAM0[EM_DC_PAGE] = GDDC_PAGE_READY;//切换待机页面
            SetScreen(NVRAM0[EM_DC_PAGE]);
          }
        }
        readyAcousticKeyHandler();//等待踩脚踏期间也允许调节提示音间隔
        NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_READY_LOAD_DONE;
      }
    }
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_LASER_WAIT_TRIGGER){//等待触发激光
    if(LD(R_ENGINEER_MODE)){//工程模式显示调试信息
      if(LDP(SPCOIL_PS1000MS)){
        updateDebugInfo();
      }
    }
    readyAcousticKeyHandler();
    if(LD(R_STANDBY_KEY_STNADBY_UP) || LD(R_FAULT)){//回到等待状态
      EDLAR();//停止发射
      prvSpeakerStop();//停提示音: 光停与音停必须同拍(含弹核对页的早退分支)
      NVRAM0[SPREG_DAC_0] = 0;NVRAM0[SPREG_DAC_1] = 0;NVRAM0[SPREG_DAC_2] = 0;NVRAM0[SPREG_DAC_3] = 0;
      NVRAM0[SPREG_DAC_4] = 0;NVRAM0[SPREG_DAC_5] = 0;NVRAM0[SPREG_DAC_6] = 0;NVRAM0[SPREG_DAC_7] = 0;
      UPDAC0();UPDAC1();UPDAC2();UPDAC3();
      UPDAC4();UPDAC5();UPDAC6();UPDAC7();
      NVRAM0[SPREG_DAC_16] = 0;UPDAC16();//关闭红激光
      NVRAM0[SPREG_DAC_17] = 0;UPDAC17();//关闭绿激光
      T100MS(T100MS_READY_BEEM_DELAY, false, 3);//停止2秒计时器
      //正常点READY键退出: 整个ready有发射则弹一次核对页(累计值), 不再回待机; 故障/无发射走原回待机
      if(LD(R_STANDBY_KEY_STNADBY_UP) && (listTreatmentExitReadyVerify() != 0U)){
        RRES(R_STANDBY_KEY_STNADBY_UP);
        return;
      }
      returnStandbyDisplay();//统一返回待机页面:状态机+页面+SetScreen+刷新(治疗未完成: 保留选中患者, 规格5.4第4条)
      standbyKeyValue(false);
      if(LD(R_STANDBY_KEY_STNADBY_UP)){
        RRES(R_STANDBY_KEY_STNADBY_UP);
      }
      updateWarnMsgDisplay(ERR_NO_ERROR);//显示警告信息
      return;
    }
    if(LD(R_FOOTSWITCH_PRESS) == 0U){//脚踏已松开: 撤销"需先松开"限制, 允许后续一次新的踩下触发
      s_readyPressArmRelease = 0U;
    }
    if(LD(MR_FOOSWITCH_HAND_SWITCH)){//上升沿触发
      if((s_readyPressArmRelease == 0U) && LDP(R_FOOTSWITCH_PRESS)){//发射激光
        sPlcSpeakerVolume(NVRAM0[DM_BEEM_VOLUME]);
        NVRAM0[SPREG_BEEM_FREQ] = CONFIG_DEFAULT_SPK_FREQ;
        sPlcSpeakerFreq(NVRAM0[SPREG_BEEM_FREQ]);
        readyPageTouchEnable(0);
        NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_LASER_EMITING;
        STLAR();
        SSET(SPCOIL_BEEM_ENABLE);//启动喇叭
      }
    }
    else{//电平触发(踩下沿起光, 松开沿停光; 不允许"电平恒为 1"直接起光, DEF-SW-010)
      if((s_readyPressArmRelease == 0U) && LDP(R_FOOTSWITCH_PRESS)){//发射激光
        sPlcSpeakerVolume(NVRAM0[DM_BEEM_VOLUME]);
        NVRAM0[SPREG_BEEM_FREQ] = CONFIG_DEFAULT_SPK_FREQ;
        sPlcSpeakerFreq(NVRAM0[SPREG_BEEM_FREQ]);
        readyPageTouchEnable(0);
        NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_LASER_EMITING;
        STLAR();
        SSET(SPCOIL_BEEM_ENABLE);//启动喇叭
      }
    }
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_LASER_EMITING){//发激光中READY页面
    if(LDP(SPCOIL_PS10MS)){
      ADLS1(EM_LASER_TRIG_TIME);
    }
    if(LDP(SPCOIL_PS10MS) && LD(R_LASER_FALG_EMITING)){
      ADLS1(EM_LASER_RELEASE_TIME);
    }
    if(LDP(SPCOIL_PS100MS)){//每200mS刷新累计时间和能量(PS100MS为翻转位, LDP上升沿为200mS)
      updateReleaseTimeEnergy();//更新累计发射时间和能量
    }
    sPlcLaserMonLoop();//出光期输出窗口监测(GB 9706.222-2022 201.12.4.2; 宏关闭时为空实现)
    if(LD(R_ENGINEER_MODE)){//工程模式显示调试信息
      if(LDP(SPCOIL_PS1000MS)){
        updateDebugInfo();
      }
    }
    if(LDB(X_ESTOP_NC) || LD(R_STANDBY_KEY_STNADBY_UP) || LD(R_FAULT) ||
       (sPlcLaserMonStopReq() != 0U)){//回到等待状态(含输出监测判停)
      tmp8 = sPlcLaserMonStopReq();//1=本次退出由输出监测触发
      EDLAR();//停止发射
      prvSpeakerStop();//停提示音: 光停与音停必须同拍(含弹核对页的早退分支)
      NVRAM0[SPREG_DAC_0] = 0;NVRAM0[SPREG_DAC_1] = 0;NVRAM0[SPREG_DAC_2] = 0;NVRAM0[SPREG_DAC_3] = 0;
      NVRAM0[SPREG_DAC_4] = 0;NVRAM0[SPREG_DAC_5] = 0;NVRAM0[SPREG_DAC_6] = 0;NVRAM0[SPREG_DAC_7] = 0;
      UPDAC0();UPDAC1();UPDAC2();UPDAC3();UPDAC4();UPDAC5();UPDAC6();UPDAC7();
      NVRAM0[SPREG_DAC_16] = 0;NVRAM0[SPREG_DAC_17] = 0;
      UPDAC16();UPDAC17();
      //正常点READY键退出: 整个ready有发射则弹一次核对页(累计值); 急停/故障不弹, 直接回待机
      if(LD(R_STANDBY_KEY_STNADBY_UP) && (listTreatmentExitReadyVerify() != 0U)){
        RRES(R_STANDBY_KEY_STNADBY_UP);
        return;
      }
      returnStandbyDisplay();//统一返回待机页面:状态机+页面+SetScreen+刷新(急性停/故障退出: 保留选中患者, 规格5.4第4条)
      standbyKeyValue(0);
      if(LD(R_STANDBY_KEY_STNADBY_UP)){
        RRES(R_STANDBY_KEY_STNADBY_UP);
      }
      //输出监测判停时给出具体原因: 1=点亮但无光(按断纤报) 2=输出超差
      if(tmp8 != 0U){
        updateWarnMsgDisplay((sPlcLaserMonErrCode() == 1U) ? ERR_FIBER_UNPLUG : ERR_OUT_ENERGY);
      }
      else{
        updateWarnMsgDisplay(ERR_NO_ERROR);//显示警告信息
      }
      return;
    }
    else if(LD(MR_FOOSWITCH_HAND_SWITCH)){//上升沿触发
      if(LDP(R_FOOTSWITCH_PRESS)){//关闭激光
        EDLAR();
        RRES(SPCOIL_BEEM_ENABLE);//关闭蜂鸣器
        NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_LASER_WAIT_TRIGGER;
        readyPageTouchEnable(1);
        printf("%s,%d,%s:hand switch mode,footswitch press,stop Laser emit req!!!\n", __FILE__, __LINE__, __func__);
      }
    }
    else{
      if(LDB(R_FOOTSWITCH_PRESS)){//关闭激光
        EDLAR();
        RRES(SPCOIL_BEEM_ENABLE);//关闭蜂鸣器
        NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_LASER_WAIT_TRIGGER;
        readyPageTouchEnable(1);
        printf("%s,%d,%s:foot switch mode,footswitch unpress,stop Laser emit req!!!\n", __FILE__, __LINE__, __func__);
      }
    }
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_READY_ERROR){//Ready检测到脚踏踩下
    if(LDB(R_FOOTSWITCH_PRESS)){//检测到脚踏状态恢复正常
      RRES(SPCOIL_BEEM_ENABLE);//关闭蜂鸣器
      standbyKeyValue(false);
      standbyKeyTouchEnable(true);
      updateWarnMsgDisplay(ERR_NO_ERROR);
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_STANDBY;
    }
    else{
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_READY_ERROR;
    }
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_OPTION){//选项界面
    if(LD(R_OPTION_KEY_BEEM_VOLUME_ADD_DOWN)){
      if(NVRAM0[DM_BEEM_VOLUME] < CONFIG_BEEM_MAX_VOLUME){
        NVRAM0[DM_BEEM_VOLUME] += 1;
        NVRAM0[SPREG_BEEM_VOLUME] = NVRAM0[DM_BEEM_VOLUME];
        SetTextInt32(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_TEXT_BEEP_VOLUME , NVRAM0[DM_BEEM_VOLUME], 1, 0);
        SetProgressValue(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_PROGRESS_BEEP_VOLUME, NVRAM0[DM_BEEM_VOLUME]);//更新进度条
      }
      RRES(R_OPTION_KEY_BEEM_VOLUME_ADD_DOWN);
    }
    if(LD(R_OPTION_KEY_BEEM_VOLUME_DEC_DOWN)){
      if(NVRAM0[DM_BEEM_VOLUME] > 0){
        NVRAM0[DM_BEEM_VOLUME] -= 1;
        NVRAM0[SPREG_BEEM_VOLUME] = NVRAM0[DM_BEEM_VOLUME];
        SetTextInt32(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_TEXT_BEEP_VOLUME , NVRAM0[DM_BEEM_VOLUME], 1, 0);
        SetProgressValue(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_PROGRESS_BEEP_VOLUME, NVRAM0[DM_BEEM_VOLUME]);//更新进度条
      }
      RRES(R_OPTION_KEY_BEEM_VOLUME_DEC_DOWN);
    }
    if(LD(R_OPTION_KEY_LCD_BRG_ADD_DOWN)){
      if(NVRAM0[DM_LCD_BRG] < CONFIG_LCD_MAX_DC){
        NVRAM0[DM_LCD_BRG] += 1;
        SetTextInt32(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_TEXT_LCD_BRG , NVRAM0[DM_LCD_BRG], 1, 0);
        SetProgressValue(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_PROGRESS_LCD_BRG, NVRAM0[DM_LCD_BRG]);
        SetBackLight(getLcdDuty(NVRAM0[DM_LCD_BRG]));
      }
      RRES(R_OPTION_KEY_LCD_BRG_ADD_DOWN);
    }
    if(LD(R_OPTION_KEY_LCD_BRG_DEC_DOWN)){
      if(NVRAM0[DM_LCD_BRG] > CONFIG_LCD_MIN_DC){
        NVRAM0[DM_LCD_BRG] -= 1;
        SetTextInt32(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_TEXT_LCD_BRG , NVRAM0[DM_LCD_BRG], 1, 0);
        SetProgressValue(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_PROGRESS_LCD_BRG, NVRAM0[DM_LCD_BRG]);
        SetBackLight(getLcdDuty(NVRAM0[DM_LCD_BRG]));
      }
      RRES(R_OPTION_KEY_LCD_BRG_DEC_DOWN);
    }
    if(LD(R_OPTION_KEY_ENTER_INFORMATION_DOWN)){
      updateInformationDisplay();
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_INFORMATION;
      NVRAM0[EM_DC_PAGE] = GDDC_PAGE_INFORMATION;
      SetScreen(NVRAM0[EM_DC_PAGE]);
      RRES(R_OPTION_KEY_ENTER_INFORMATION_DOWN);
    }
    if(LD(R_OPTION_KEY_ENTER_DIAGNOSIS_DOWN)){//进入诊断状态: 仅工程模式(开机管理员密码)可进
      //屏上已把该键在非工程模式下隐藏, 这里再做 MCU 侧二次校验(AI_RULES 0.8.3):
      //不依赖"屏幕藏按钮", 防止冷加载异常或按键值残留绕过密码门禁
      if(LD(R_ENGINEER_MODE)){
        NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_DIAGNOSIS;
        NVRAM0[EM_DC_PAGE] = GDDC_PAGE_DIAGNOSIS;
        updateDiagnosis();//先刷新诊断页控件(指令带screen id,可预刷新)
        SetScreen(NVRAM0[EM_DC_PAGE]);//再切页,避免控件残留
      }
      else{
        printf("%s,%d,%s:diagnosis refused, engineer mode required\n",__FILE__, __LINE__, __func__);
      }
      RRES(R_OPTION_KEY_ENTER_DIAGNOSIS_DOWN);
    }
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_INFORMATION){//信息界面
    if(LD(R_INFORMATION_KEY_OK_DOWN)){
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_OPTION;
      NVRAM0[EM_DC_PAGE] = GDDC_PAGE_OPTION;
      updateOptionDisplay();
      SetScreen(NVRAM0[EM_DC_PAGE]);
      RRES(R_INFORMATION_KEY_OK_DOWN);
    }
    if(LDP(SPCOIL_PS500MS)){//刷新RTC 显示
      uint16_t year = 0;
      uint8_t month = 0, day = 0, hour = 0, minute = 0, second = 0;
      char dispBuf[64];

      RtcGetDateTime(&year, &month, &day, &hour, &minute, &second);//获取完整年份(4位)
      memset(dispBuf, 0x0, sizeof(dispBuf));
      sprintf(dispBuf, "%04u/%02u/%02u-%02u/%02u/%02u",
              (unsigned int)year, (unsigned int)month, (unsigned int)day,
              (unsigned int)hour, (unsigned int)minute, (unsigned int)second);//YYYY/MM/DD-H/M/S
      //2026-12-12 修正: 原实现写 GDDC_PAGE_READY/TEXT_ACOUSTIC_TIME(信息页永不刷新, 且把待机提示音时间刷成RTC串)
      SetTextValue(GDDC_PAGE_INFORMATION, GDDC_PAGE_INFORMATION_TEXT_RTC, (uint8_t*)dispBuf);
    }
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_SCHEME){//方案界面第一页
    RRES(SPCOIL_BEEM_ENABLE);//关闭蜂鸣器
    if(LD(R_SCHEME_KEY_SCHEME_SELECT_0_DOWN)){
      unselectSchemeNum(NVRAM0[EM_SCHEME_NUM_TMP]);
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 0 && NVRAM0[EM_SCHEME_NUM_TMP] < 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 0;
      }
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 16 && NVRAM0[EM_SCHEME_NUM_TMP] >= 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 16;
      }
      updateSchemeInfo(NVRAM0[EM_SCHEME_CLASSIFY_TMP], NVRAM0[EM_SCHEME_NUM_TMP]);
      RRES(R_SCHEME_KEY_SCHEME_SELECT_0_DOWN);
    }

    if(LD(R_SCHEME_KEY_SCHEME_SELECT_1_DOWN)){
      unselectSchemeNum(NVRAM0[EM_SCHEME_NUM_TMP]);
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 1 && NVRAM0[EM_SCHEME_NUM_TMP] < 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 1;
      }
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 17 && NVRAM0[EM_SCHEME_NUM_TMP] >= 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 17;
      }
      updateSchemeInfo(NVRAM0[EM_SCHEME_CLASSIFY_TMP], NVRAM0[EM_SCHEME_NUM_TMP]);
      RRES(R_SCHEME_KEY_SCHEME_SELECT_1_DOWN);
    }

    if(LD(R_SCHEME_KEY_SCHEME_SELECT_2_DOWN)){
      unselectSchemeNum(NVRAM0[EM_SCHEME_NUM_TMP]);
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 2 && NVRAM0[EM_SCHEME_NUM_TMP] < 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 2;
      }
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 18 && NVRAM0[EM_SCHEME_NUM_TMP] >= 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 18;
      }
      updateSchemeInfo(NVRAM0[EM_SCHEME_CLASSIFY_TMP], NVRAM0[EM_SCHEME_NUM_TMP]);
      RRES(R_SCHEME_KEY_SCHEME_SELECT_2_DOWN);
    }

    if(LD(R_SCHEME_KEY_SCHEME_SELECT_3_DOWN)){
      unselectSchemeNum(NVRAM0[EM_SCHEME_NUM_TMP]);
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 3 && NVRAM0[EM_SCHEME_NUM_TMP] < 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 3;
      }
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 19 && NVRAM0[EM_SCHEME_NUM_TMP] >= 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 19;
      }
      updateSchemeInfo(NVRAM0[EM_SCHEME_CLASSIFY_TMP], NVRAM0[EM_SCHEME_NUM_TMP]);
      RRES(R_SCHEME_KEY_SCHEME_SELECT_3_DOWN);
    }

    if(LD(R_SCHEME_KEY_SCHEME_SELECT_4_DOWN)){
      unselectSchemeNum(NVRAM0[EM_SCHEME_NUM_TMP]);
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 4 && NVRAM0[EM_SCHEME_NUM_TMP] < 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 4;
      }
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 20 && NVRAM0[EM_SCHEME_NUM_TMP] >= 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 20;
      }
      updateSchemeInfo(NVRAM0[EM_SCHEME_CLASSIFY_TMP], NVRAM0[EM_SCHEME_NUM_TMP]);
      RRES(R_SCHEME_KEY_SCHEME_SELECT_4_DOWN);
    }

    if(LD(R_SCHEME_KEY_SCHEME_SELECT_5_DOWN)){
      unselectSchemeNum(NVRAM0[EM_SCHEME_NUM_TMP]);
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 5 && NVRAM0[EM_SCHEME_NUM_TMP] < 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 5;
      }
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 21 && NVRAM0[EM_SCHEME_NUM_TMP] >= 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 21;
      }
      updateSchemeInfo(NVRAM0[EM_SCHEME_CLASSIFY_TMP], NVRAM0[EM_SCHEME_NUM_TMP]);
      RRES(R_SCHEME_KEY_SCHEME_SELECT_5_DOWN);
    }

    if(LD(R_SCHEME_KEY_SCHEME_SELECT_6_DOWN)){
      unselectSchemeNum(NVRAM0[EM_SCHEME_NUM_TMP]);
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 6 && NVRAM0[EM_SCHEME_NUM_TMP] < 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 6;
      }
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 22 && NVRAM0[EM_SCHEME_NUM_TMP] >= 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 22;
      }
      updateSchemeInfo(NVRAM0[EM_SCHEME_CLASSIFY_TMP], NVRAM0[EM_SCHEME_NUM_TMP]);
      RRES(R_SCHEME_KEY_SCHEME_SELECT_6_DOWN);
    }

    if(LD(R_SCHEME_KEY_SCHEME_SELECT_7_DOWN)){
      unselectSchemeNum(NVRAM0[EM_SCHEME_NUM_TMP]);
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 7 && NVRAM0[EM_SCHEME_NUM_TMP] < 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 7;
      }
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 23 && NVRAM0[EM_SCHEME_NUM_TMP] >= 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 23;
      }
      updateSchemeInfo(NVRAM0[EM_SCHEME_CLASSIFY_TMP], NVRAM0[EM_SCHEME_NUM_TMP]);
      RRES(R_SCHEME_KEY_SCHEME_SELECT_7_DOWN);
    }

    if(LD(R_SCHEME_KEY_SCHEME_SELECT_8_DOWN)){
      unselectSchemeNum(NVRAM0[EM_SCHEME_NUM_TMP]);
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 8 && NVRAM0[EM_SCHEME_NUM_TMP] < 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 8;
      }
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 24 && NVRAM0[EM_SCHEME_NUM_TMP] >= 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 24;
      }
      updateSchemeInfo(NVRAM0[EM_SCHEME_CLASSIFY_TMP], NVRAM0[EM_SCHEME_NUM_TMP]);
      RRES(R_SCHEME_KEY_SCHEME_SELECT_8_DOWN);
    }

    if(LD(R_SCHEME_KEY_SCHEME_SELECT_9_DOWN)){
      unselectSchemeNum(NVRAM0[EM_SCHEME_NUM_TMP]);
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 9 && NVRAM0[EM_SCHEME_NUM_TMP] < 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 9;
      }
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 25 && NVRAM0[EM_SCHEME_NUM_TMP] >= 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 25;
      }
      updateSchemeInfo(NVRAM0[EM_SCHEME_CLASSIFY_TMP], NVRAM0[EM_SCHEME_NUM_TMP]);
      RRES(R_SCHEME_KEY_SCHEME_SELECT_9_DOWN);
    }
    if(LD(R_SCHEME_KEY_SCHEME_SELECT_10_DOWN)){
      unselectSchemeNum(NVRAM0[EM_SCHEME_NUM_TMP]);
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 10 && NVRAM0[EM_SCHEME_NUM_TMP] < 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 10;

      }
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 26 && NVRAM0[EM_SCHEME_NUM_TMP] >= 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 26;
      }
      updateSchemeInfo(NVRAM0[EM_SCHEME_CLASSIFY_TMP], NVRAM0[EM_SCHEME_NUM_TMP]);
      RRES(R_SCHEME_KEY_SCHEME_SELECT_10_DOWN);
    }

    if(LD(R_SCHEME_KEY_SCHEME_SELECT_11_DOWN)){
      unselectSchemeNum(NVRAM0[EM_SCHEME_NUM_TMP]);
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 11  && NVRAM0[EM_SCHEME_NUM_TMP] < 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 11;
      }
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 27 && NVRAM0[EM_SCHEME_NUM_TMP] >= 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 27;
      }
      updateSchemeInfo(NVRAM0[EM_SCHEME_CLASSIFY_TMP], NVRAM0[EM_SCHEME_NUM_TMP]);
      RRES(R_SCHEME_KEY_SCHEME_SELECT_11_DOWN);
    }

    if(LD(R_SCHEME_KEY_SCHEME_SELECT_12_DOWN)){
      unselectSchemeNum(NVRAM0[EM_SCHEME_NUM_TMP]);
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 12 && NVRAM0[EM_SCHEME_NUM_TMP] < 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 12;
      }
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 28 && NVRAM0[EM_SCHEME_NUM_TMP] >= 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 28;
      }
      updateSchemeInfo(NVRAM0[EM_SCHEME_CLASSIFY_TMP], NVRAM0[EM_SCHEME_NUM_TMP]);
      RRES(R_SCHEME_KEY_SCHEME_SELECT_12_DOWN);
    }

    if(LD(R_SCHEME_KEY_SCHEME_SELECT_13_DOWN)){
      unselectSchemeNum(NVRAM0[EM_SCHEME_NUM_TMP]);
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 13 && NVRAM0[EM_SCHEME_NUM_TMP] < 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 13;
      }
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 29 && NVRAM0[EM_SCHEME_NUM_TMP] >= 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 29;
      }
      updateSchemeInfo(NVRAM0[EM_SCHEME_CLASSIFY_TMP], NVRAM0[EM_SCHEME_NUM_TMP]);
      RRES(R_SCHEME_KEY_SCHEME_SELECT_13_DOWN);
    }

    if(LD(R_SCHEME_KEY_SCHEME_SELECT_14_DOWN)){
      unselectSchemeNum(NVRAM0[EM_SCHEME_NUM_TMP]);
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 14 && NVRAM0[EM_SCHEME_NUM_TMP] < 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 14;
      }
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 30 && NVRAM0[EM_SCHEME_NUM_TMP] >= 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 30;
      }
      updateSchemeInfo(NVRAM0[EM_SCHEME_CLASSIFY_TMP], NVRAM0[EM_SCHEME_NUM_TMP]);
      RRES(R_SCHEME_KEY_SCHEME_SELECT_14_DOWN);
    }

    if(LD(R_SCHEME_KEY_SCHEME_SELECT_15_DOWN)){
      unselectSchemeNum(NVRAM0[EM_SCHEME_NUM_TMP]);
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 15 && NVRAM0[EM_SCHEME_NUM_TMP] < 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 15;
      }
      if(NVRAM0[EM_SCHEME_NUM_TMP] != 31 && NVRAM0[EM_SCHEME_NUM_TMP] >= 16){
        NVRAM0[EM_SCHEME_NUM_TMP] = 31;
      }
      updateSchemeInfo(NVRAM0[EM_SCHEME_CLASSIFY_TMP], NVRAM0[EM_SCHEME_NUM_TMP]);
      RRES(R_SCHEME_KEY_SCHEME_SELECT_15_DOWN);
    }
    if(LD(R_SCHEME_KEY_RENAME_DOWN)){//改名
      //仅自定义方案可改名: 内置临床方案名(Phlebology/Proctology...)为常量表, 改名链路只会写 FDRAM1[EM_SCHEME_NUM_TMP],
      //在内置分类下按改名会静默改写"自定义方案N"的名称并显示无关名字(2026-12-12 上板实测: Proctology 页预填出 "Custom 1")
      if(NVRAM0[EM_SCHEME_CLASSIFY_TMP] == SCHEME_CUSTIOM){
        NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_RENAME;
        NVRAM0[EM_DC_PAGE] = GDDC_PAGE_POPUP_RENAME;
        //将EM_SCHEME_NUM_TMP指向的名称更新RENAME输入框
        SetTextValue(GDDC_PAGE_POPUP_RENAME, GDDC_PAGE_RENAME_TEXT_NEWNAME, (uint8_t*)(FDRAM1 + (NVRAM0[EM_SCHEME_NUM_TMP] * 64)));
        SetScreen(NVRAM0[EM_DC_PAGE]);
      }
      RRES(R_SCHEME_KEY_RENAME_DOWN);
    }
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_RENAME){//方案改名
    if(LD(R_RENAME_TEXTDISPLAY_READ_DONE)){//更名完毕
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_SCHEME;
      NVRAM0[EM_DC_PAGE] = GDDC_PAGE_SCHEME_DETAIL;
      SetScreen(NVRAM0[EM_DC_PAGE]);
      RRES(R_RENAME_TEXTDISPLAY_READ_DONE);
    }
    else if(LD(R_RENAME_KEY_EXIT_DOWN)){
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_SCHEME;
      NVRAM0[EM_DC_PAGE] = GDDC_PAGE_SCHEME_DETAIL;
      SetScreen(NVRAM0[EM_DC_PAGE]);
      RRES(R_RENAME_KEY_EXIT_DOWN);
    }
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_DIAGNOSIS){//诊断界面
    if(LD(R_DIAGNOSIS_OK_DOWN)){//返回Option
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_OPTION;
      NVRAM0[EM_DC_PAGE] = GDDC_PAGE_OPTION;
      updateOptionDisplay();
      SetScreen(NVRAM0[EM_DC_PAGE]);
      RRES(R_DIAGNOSIS_OK_DOWN);
    }
    if(LD(R_DIAGNOSIS_GOTO_RAW_DOWN)){//进入RAW数据显示
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_DIAGNOSIS_RAW;
      NVRAM0[EM_DC_PAGE] = GDDC_PAGE_DIAGNOSIS_RAW;
      SetScreen(NVRAM0[EM_DC_PAGE]);
      RRES(R_DIAGNOSIS_GOTO_RAW_DOWN);
    }
    else if(LD(R_CLEAR_EPROM)){//清EPROM请求: 先上屏二次确认, YES 才执行(AI_RULES 0.8.3)
      char infoBuf[96];
      uint16_t patCnt = treatmentEpromGetPatientCount();
      uint16_t recCnt = (NVRAM0[DM_TREATMENT_NUM] < 0) ? 0U : (uint16_t)NVRAM0[DM_TREATMENT_NUM];
      SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_ENTER_OK, false);
      SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_REQ, false);
      SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, true);
      //条数是唯一能让操作者确认"清的就是这台机器这份数据"的信息, 与导出/导入确认页同口径
      sprintf(infoBuf, "Erase ALL: %u patients, %u records, serial & cal? YES/NO",
              (unsigned)patCnt, (unsigned)recCnt);
      SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, (uint8_t*)infoBuf);
      SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES, true);
      SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_NO, true);
      SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES, true);
      SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_NO, true);
      s_clearEpromWaiting = 1U;
      printf("%s,%d,%s:erase ALL requested, %u patients/%u records, waiting YES/NO confirm (serial='%s')\n",
             __FILE__, __LINE__, __func__, (unsigned)patCnt, (unsigned)recCnt, deviceConfig.serialNumber);
      RRES(R_CLEAR_EPROM);
    }
    else if(LD(R_SAVE_EPROM)){//储存配制到EPROM
      SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_ENTER_OK, false);
      {
        // NVRAM 1712B + FDRAM 4096B + 配置 512B 全量回写: 实测合计 14.8ms(nvram 0.18/fdram 3.2/cfg 11.4),
        // 15ms 的 PRIMASK 会丢 15 个 tick 并停掉 HMI 接收, 故仍用 BASEPRI 只压 prio>=5
        uint32_t irqState = sPlcIrqLockLow();
        sPlcNvramSave();//更新NVRAM
        sPlcFdramSave();//更新FDRAM
        saveDeviceConfig();//更新配制
        sPlcIrqUnlockLow(irqState);
      }
      resetGddcHmi();
      softDelayMs(1000);
      REBOOT();
    }
    else if(LD(R_CLEAR_CRC)){//清除固件CRC
      tmp8 = 0;
      {
        // 只有 8 字节 CRC 回写(实测 <0.1ms), 关中断覆盖整段
        uint32_t irqState = sPlcIrqLockAll();
        epromWriteByte((CONFIG_EPROM_LCD_FW_CRC + 0), &tmp8);
        epromWriteByte((CONFIG_EPROM_LCD_FW_CRC + 1), &tmp8);
        epromWriteByte((CONFIG_EPROM_LCD_FW_CRC + 2), &tmp8);
        epromWriteByte((CONFIG_EPROM_LCD_FW_CRC + 3), &tmp8);

        epromWriteByte((CONFIG_EPROM_MCU_FW_CRC + 0), &tmp8);
        epromWriteByte((CONFIG_EPROM_MCU_FW_CRC + 1), &tmp8);
        epromWriteByte((CONFIG_EPROM_MCU_FW_CRC + 2), &tmp8);
        epromWriteByte((CONFIG_EPROM_MCU_FW_CRC + 3), &tmp8);
        sPlcIrqUnlockAll(irqState);
      }
      resetGddcHmi();
      softDelayMs(1000);//复位屏幕后等 1 秒再重启(单次 1s, 不是 4s)
      REBOOT();
    }
    else if(LD(R_UPDATE_BOOTLOAD_REQ)){//更新Boot load请求
      SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, true);
      SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_ENTER_OK, false);
      SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_REQ, false);
      if(updateBootloadReq()){
        SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES, true);
        SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_NO, true);
        SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES, true);
        SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_NO, true);
      }
      else{
        SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES, false);
        SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_NO, false);
        SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES, false);
        SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_NO, false);

        SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_ENTER_OK, true);

        SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_REQ, false);
        SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_REQ, true);
      }
      RRES(R_UPDATE_BOOTLOAD_REQ);
    }
    else if(LD(R_UPDATE_BOOTLOAD_YES)){//执行Bootload更新 / 清EPROM确认
      SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES, false);
      SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_NO, false);
      if(s_clearEpromWaiting != 0U){//CLEAR_EPROM 的 YES: 执行整清并重启(AI_RULES 0.8.3)
        uint8_t nvOk, fdOk, cfgOk;
        treatmentEpromErr_t recErr;
        s_clearEpromWaiting = 0U;
        printf("%s,%d,%s:erase ALL confirmed by YES (serial='%s')\n",
               __FILE__, __LINE__, __func__, deviceConfig.serialNumber);
        SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO,
                     (uint8_t*)("Erasing, do not power off..."));
        {
          // 会话数据验证式清除(0xFF->0x00->回读)+ 配置区 + 病历区, 实测约 50ms:
          // 只能用 BASEPRI 屏蔽 prio>=5(HMI/USB/CLI), 保住 prio0 激光时基、prio1 sPLC 与 PVD 欠压门控
          uint32_t irqState = sPlcIrqLockLow();
          nvOk = sPlcNvramClear();//清空NVRAM
          fdOk = sPlcFdramClear();//清空FDRAM
          cfgOk = sPlcDeviceConfigClear();//清空config(序列号/功率表/标定, 人工维护口显式确认后放行)
          recErr = treatmentEpromClear();//清空病历治疗区块(逐槽写0xFF,并置DM_TREATMENT_NUM=0)
          sPlcIrqUnlockLow(irqState);
        }
        if((nvOk == 0U) || (fdOk == 0U) || (cfgOk == 0U) || (recErr != TREATMENT_EPROM_OK)){
          //失败不得重启: 重启会让操作者以为已经清完。停在确认页, YES=重试, NO=退出(AI_RULES 0.8.3 "失败必须报警")
          char failBuf[96];
          s_clearEpromWaiting = 1U;//保持等待态, 让 YES 走重试分支而不是 Bootload 更新
          printf("%s,%d,%s:erase FAILED (nv=%u fd=%u cfg=%u rec=%u), NOT rebooting\n",
                 __FILE__, __LINE__, __func__, (unsigned)nvOk, (unsigned)fdOk,
                 (unsigned)cfgOk, (unsigned)recErr);
          sprintf(failBuf, "Erase FAILED (nv=%u fd=%u cfg=%u rec=%u) YES=retry NO=quit",
                  (unsigned)nvOk, (unsigned)fdOk, (unsigned)cfgOk, (unsigned)recErr);
          SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, (uint8_t*)failBuf);
          SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES, true);
          SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_NO, true);
          RRES(R_UPDATE_BOOTLOAD_YES);//清掉按键锁存, 避免每拍重试
        }
        else{
          resetGddcHmi();
          softDelayMs(1000);
          REBOOT();
        }
      }
      else{
        confirmBootloadUpdate();
      }
    }
    else if(LD(R_UPDATE_BOOTLOAD_NO)){//取消: CLEAR_EPROM 确认 / 错误Bootload更新序列
      SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES, false);
      SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_NO, false);
      if(s_clearEpromWaiting != 0U){//CLEAR_EPROM 的 NO: 只撤确认提示, 不动 EPROM
        s_clearEpromWaiting = 0U;
        printf("%s,%d,%s:erase ALL cancelled by NO\n",__FILE__, __LINE__, __func__);
        SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES, false);
        SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_NO, false);
        SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, false);
        SetTextValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO, (uint8_t*)"");
        SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_REQ, false);
        SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_REQ, true);
        SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_ENTER_OK, true);
        RRES(R_UPDATE_BOOTLOAD_NO);
      }
      else{
        exitBootloadUpdate();

        SetButtonValue(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_REQ, false);
        SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_REQ, true);

        SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES, false);
        SetControlVisiable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_NO, false);
        SetControlEnable(GDDC_PAGE_DIAGNOSIS, GDDC_PAGE_DIAGNOSIS_KEY_ENTER_OK, true);
        RRES(R_UPDATE_BOOTLOAD_NO);
      }
    }
    else if(LDP(R_DIAGNOSIS_GOTO_CORRECTION_DOWN)){//进入校正页面
      SET_SAFE_RESET_ON;
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_CORRECTION;
      NVRAM0[EM_DC_PAGE] = GDDC_PAGE_DIAGNOSIS_CALI;
      SetControlEnable(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH0, true);
      SetControlEnable(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH1, true);
      SetControlEnable(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH2, true);
      SetControlEnable(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH3, true);
      SetControlEnable(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH4, true);
      SetControlEnable(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH5, true);
      SetControlEnable(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH6, true);
      SetControlEnable(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH7, true);

      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH0, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH1, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH2, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH3, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH4, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH5, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH6, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH7, false);

      SetTextInt32( GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH0, 0, 0, 3);
      SetTextInt32( GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH1, 0, 0, 3);
      SetTextInt32( GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH2, 0, 0, 3);
      SetTextInt32( GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH3, 0, 0, 3);
      SetTextInt32( GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH4, 0, 0, 3);
      SetTextInt32( GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH5, 0, 0, 3);
      SetTextInt32( GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH6, 0, 0, 3);
      SetTextInt32( GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH7, 0, 0, 3);

      SET_LASER_CH0_OFF;SET_LASER_CH1_OFF;SET_LASER_CH2_OFF;SET_LASER_CH3_OFF;
      SET_LASER_CH4_OFF;SET_LASER_CH5_OFF;SET_LASER_CH6_OFF;SET_LASER_CH7_OFF;
      NVRAM0[EM_CALI_CUR_SET_CH0] = 0;NVRAM0[EM_CALI_CUR_SET_CH1] = 0;NVRAM0[EM_CALI_CUR_SET_CH2] = 0;NVRAM0[EM_CALI_CUR_SET_CH3] = 0;
      NVRAM0[EM_CALI_CUR_SET_CH4] = 0;NVRAM0[EM_CALI_CUR_SET_CH5] = 0;NVRAM0[EM_CALI_CUR_SET_CH6] = 0;NVRAM0[EM_CALI_CUR_SET_CH7] = 0;
      NVRAM0[SPREG_DAC_0] = 0;NVRAM0[SPREG_DAC_1] = 0;NVRAM0[SPREG_DAC_2] = 0;NVRAM0[SPREG_DAC_3] = 0;
      NVRAM0[SPREG_DAC_4] = 0;NVRAM0[SPREG_DAC_5] = 0;NVRAM0[SPREG_DAC_6] = 0;NVRAM0[SPREG_DAC_7] = 0;
      UPDAC0();UPDAC1();UPDAC2();UPDAC3();UPDAC4();UPDAC5();UPDAC6();UPDAC7();

      SET_RAIM_SHDN_ON;
      NVRAM0[SPREG_DAC_16] = (NVRAM0[DM_RAIM_BRG] * deviceConfig.redAimGain) + deviceConfig.redAimOffset;
      UPDAC16();

      SetScreen(NVRAM0[EM_DC_PAGE]);//先切页: SetScreen 排在任何批量刷新之前, 不会被 TX 背压挤掉
      updateDiagnosisCali();//再补本页静态控件(功率表由 200ms 节拍分帧填充)
      //刷新页面数据
      RRES(R_DIAGNOSIS_GOTO_CORRECTION_DOWN);
    }
    else if(LDP(SPCOIL_PS200MS)){
      updateDiagnosisInfo();
    }
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_DIAGNOSIS_RAW){//进入原始参数显示页面
    if(LD(R_DIAGNOSIS_RAW_RETURN_DOWN)){//返回DIAGNOSIS页面
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_DIAGNOSIS;
      NVRAM0[EM_DC_PAGE] = GDDC_PAGE_DIAGNOSIS;
      SetScreen(NVRAM0[EM_DC_PAGE]);
      RRES(R_DIAGNOSIS_RAW_RETURN_DOWN);
    }
    else if(LDP(SPCOIL_PS200MS)){
      updateDiagnosisInfoRaw();
    }
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_CORRECTION){//8通道功率校准
    // 诊断页 OK 键一并接受: 若 SetScreen(34) 因链路问题未能生效, 屏幕仍停在诊断页,
    // 用户按 OK 也必须能退出去, 不能把界面锁死在本状态。
    if(LD(R_DIAGNOSIS_CORRECTION_RETURN_DOWN) || LD(R_DIAGNOSIS_OK_DOWN)){//返回DIAGNOSIS页面
      SET_SAFE_RESET_OFF;
      SET_LASER_CH0_OFF;SET_LASER_CH1_OFF;SET_LASER_CH2_OFF;SET_LASER_CH3_OFF;
      SET_LASER_CH4_OFF;SET_LASER_CH5_OFF;SET_LASER_CH6_OFF;SET_LASER_CH7_OFF;
      NVRAM0[SPREG_DAC_0] = 0;NVRAM0[SPREG_DAC_1] = 0;NVRAM0[SPREG_DAC_2] = 0;NVRAM0[SPREG_DAC_3] = 0;//关闭激光
      NVRAM0[SPREG_DAC_4] = 0;NVRAM0[SPREG_DAC_5] = 0;NVRAM0[SPREG_DAC_6] = 0;NVRAM0[SPREG_DAC_7] = 0;
      UPDAC0();UPDAC1();UPDAC2();UPDAC3();
      UPDAC4();UPDAC5();UPDAC6();UPDAC7();
      NVRAM0[SPREG_DAC_16] = 0;NVRAM0[SPREG_DAC_17] = 0;
      UPDAC16();UPDAC17();
      SET_RAIM_SHDN_OFF;
      SET_GAIM_SHDN_OFF;
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH0, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH1, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH2, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH3, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH4, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH5, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH6, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH7, false);
      RRES(R_LASER_FALG_EMITING);
      NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_DIAGNOSIS;
      NVRAM0[EM_DC_PAGE] = GDDC_PAGE_DIAGNOSIS;
      SetScreen(NVRAM0[EM_DC_PAGE]);
      RRES(R_DIAGNOSIS_CORRECTION_RETURN_DOWN);
      RRES(R_DIAGNOSIS_OK_DOWN);
      return;
    }
    if(GET_LASER_CH0 || GET_LASER_CH1 || GET_LASER_CH2 || GET_LASER_CH3 || GET_LASER_CH4 || GET_LASER_CH5 || GET_LASER_CH6 || GET_LASER_CH7){
      SSET(R_LASER_FALG_EMITING);
    }
    else{
      RRES(R_LASER_FALG_EMITING);
    }
    if(LD(R_TEMP_FAULT) || LD(R_HUMIDITY_FALUT) || LD(R_FLOW_FAULT)){
      SET_LASER_CH0_OFF;
      SET_LASER_CH1_OFF;
      SET_LASER_CH2_OFF;
      SET_LASER_CH3_OFF;
      SET_LASER_CH4_OFF;
      SET_LASER_CH5_OFF;
      SET_LASER_CH6_OFF;
      SET_LASER_CH7_OFF;
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH0, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH1, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH2, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH3, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH4, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH5, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH6, false);
      SetButtonValue(GDDC_PAGE_DIAGNOSIS_CALI, GDDC_PAGE_DIAGNOSIS_CALI_KEY_LAS_PWM_CH7, false);
      SET_RAIM_SHDN_OFF;
      SET_GAIM_SHDN_OFF;
    }
    if(LDP(SPCOIL_PS200MS)){
      updateDiagnosisCaliInfo();
    }
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_POWEROFF_CONFIRM){//关机确认
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_LIST_TREATMENT){//显示编辑导入导出EPROM储存的病历
    if(LD(R_ENGINEER_MODE)){//工程模式显示调试信息
      if(LDP(SPCOIL_PS1000MS)){
        updateDebugInfo();
      }
    }
    return;
  }
  if(NVRAM0[EM_HMI_OPERA_STEP] == FSMSTEP_EDIT_TREATMENT){//编辑选择的病历
    if(LD(R_ENGINEER_MODE)){//工程模式显示调试信息
      if(LDP(SPCOIL_PS1000MS)){
        updateDebugInfo();
      }
    }
    return;
  }

// ***************************************************************************
}


// !
// \brief  string 转 int
// \param char *str  数字字符串
//
int str2int(const char *str){
  int temp = 0;
  const char *ptr = str;                                                            //记录字符串

  if(*str == '-' || *str == '+') { //判断第一个字符是否是正负
    str++;                                                                        //偏移一位
  }
  while(*str != 0) {
    if ((*str < '0') || (*str > '9')) { //检测是否为数字字符
      break;
    }
    temp = temp * 10 + (*str - '0');                                              //转换
    str++;                                                                        //偏移一位
  }
  if (*ptr == '-') { //如果为负数就取反
    temp = -temp;
  }

  return temp;
}
