//----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
//----------------------------------------------------------------------------
// Bootloader 维护公共核心实现: 由 CLI boot_update 原实现整体上移, 供 HMI 诊断页复用。
// 从 sPlcCliPort.c 迁出, 逻辑与阈值保持不变, 仅把固定缓冲区改为调用者传入。
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include "FreeRTOS.h"
#include "task.h"
#include "myConfig.h"
#include "flash_if.h"
#include "ff.h"
#include "libcrc.h"
#include "sPlcEprom.h"//checkBlank: MCU Flash 查空
#include "sPlcBoot.h"
#include "sPlcWatchdog.h"//长操作分块补喂: 擦除/写入/备份不允许把看门狗窗口当超时用

// flash_if.c 内的 __weak 擦除分块钩子由本文件提供强符号:
// 引导区擦除已改成"一次一个扇区", 每个扇区前喂狗, 单扇区擦除时长(百毫秒级)远小于窗口。
void FLASH_If_EraseHook(void){
  sPlcWatchdogFeed();
}

// 取本次读写使用的块长: 受调用者缓冲大小限制, 且必须为 4 字节的整数倍
static uint32_t prvBootChunkSize(uint32_t ulBufSize){
  uint32_t ulChunk = ulBufSize;

  if(ulChunk > (uint32_t)BOOTLOAD_BUF_SIZE){
    ulChunk = (uint32_t)BOOTLOAD_BUF_SIZE;
  }
  ulChunk &= ~3U;
  return ulChunk;
}

static void prvBootSetError(char *pcError, size_t xErrorLen, const char *pcFormat, ...){
  va_list xArgs;

  if((pcError == NULL) || (xErrorLen == 0U)){
    return;
  }
  va_start(xArgs, pcFormat);
  (void)vsnprintf(pcError, xErrorLen, pcFormat, xArgs);
  va_end(xArgs);
}

static uint8_t prvBootVersionChar(uint8_t ucChar){
  return ((ucChar >= (uint8_t)'0' && ucChar <= (uint8_t)'9') ||
          (ucChar >= (uint8_t)'A' && ucChar <= (uint8_t)'Z')) ? 1U : 0U;
}

uint32_t sPlcBootCurrentCrc(void){
  return crc32SwBlock((const void *)BOOTLOADER_FLASH_START_ADDRESS, BOOTLOADER_FLASH_SIZE);
}

// 读取bootloader固定地址的Git版本字符串; 0/0xFF/非可打印字符即视为未写入
void sPlcBootReadGitVersion(char *pcGit, size_t xLen){
  size_t i;
  uint8_t ucChar;

  if((pcGit == NULL) || (xLen == 0U)){
    return;
  }
  for(i = 0U; i < (xLen - 1U); i++){
    ucChar = *((volatile uint8_t *)(BOOTLOAD_GIT_VERSION_ADDRESS + i));
    if((ucChar == 0U) || (ucChar == 0xFFU) || (ucChar < 0x20U) || (ucChar > 0x7EU)){
      break;
    }
    pcGit[i] = (char)ucChar;
  }
  pcGit[i] = 0;
  if(i == 0U){
    (void)snprintf(pcGit, xLen, "unknown");
  }
}

uint8_t sPlcBootValidateImage(const char *pcPath, uint8_t ucCompareVendor,
                              uint8_t *pucBuf, uint32_t ulBufSize,
                              uint32_t *pulCrc, uint8_t *pucVerMain,
                              uint8_t *pucVerMinor, char *pcError,
                              size_t xErrorLen){
  FIL xFile;
  FRESULT xResult;
  UINT xRead;
  uint32_t ulOffset = 0U;
  uint32_t ulChunk;
  uint32_t ulChunkMax;
  uint32_t ulFileSize;
  uint32_t ulCrc = CRC32_SW_INIT;
  uint32_t ulStack;
  uint32_t ulReset;
  uint8_t ucLaserVendor;
  uint8_t ucBoardVendor;
  uint8_t ucVerMain;
  uint8_t ucVerMinor;

  ulChunkMax = prvBootChunkSize(ulBufSize);
  if((pucBuf == NULL) || (ulChunkMax == 0U)){
    prvBootSetError(pcError, xErrorLen, "bad buffer");
    return 0U;
  }
  xResult = f_open(&xFile, (const TCHAR *)pcPath, FA_OPEN_EXISTING | FA_READ);
  if(xResult != FR_OK){
    prvBootSetError(pcError, xErrorLen, "open failed (%d)", (int)xResult);
    return 0U;
  }
  ulFileSize = (uint32_t)f_size(&xFile);
  if(ulFileSize != BOOTLOADER_FLASH_SIZE){
    prvBootSetError(pcError, xErrorLen, "size %lu, need %lu",
                    (unsigned long)ulFileSize, (unsigned long)BOOTLOADER_FLASH_SIZE);
    (void)f_close(&xFile);
    return 0U;
  }

  while(ulOffset < ulFileSize){
    ulChunk = ulFileSize - ulOffset;
    if(ulChunk > ulChunkMax){
      ulChunk = ulChunkMax;
    }
    xResult = f_read(&xFile, pucBuf, (UINT)ulChunk, &xRead);
    if((xResult != FR_OK) || (xRead != (UINT)ulChunk)){
      prvBootSetError(pcError, xErrorLen, "read failed at %lu (%d)",
                      (unsigned long)ulOffset, (int)xResult);
      (void)f_close(&xFile);
      return 0U;
    }

    if(ulOffset == 0U){
      ulStack = *((uint32_t *)pucBuf);
      ulReset = *((uint32_t *)(pucBuf + 4U));
      if((((ulStack >= 0x20000000U) && (ulStack <= 0x20020000U)) ||
          ((ulStack >= 0x10000000U) && (ulStack <= 0x10010000U))) &&
         ((ulStack & 7U) == 0U)){
        // stack pointer in SRAM/CCM and 8-byte aligned: nothing to do
      }
      else{
        prvBootSetError(pcError, xErrorLen, "bad stack 0x%08lX", (unsigned long)ulStack);
        (void)f_close(&xFile);
        return 0U;
      }
      if(((ulReset & 1U) == 0U) ||
         (ulReset < BOOTLOADER_FLASH_START_ADDRESS) ||
         (ulReset >= (BOOTLOADER_FLASH_START_ADDRESS + BOOTLOADER_FLASH_SIZE))){
        prvBootSetError(pcError, xErrorLen, "bad reset 0x%08lX", (unsigned long)ulReset);
        (void)f_close(&xFile);
        return 0U;
      }
    }

    if((ulOffset + ulChunk) == ulFileSize){
      ucLaserVendor = pucBuf[ulChunk - 4U];
      ucBoardVendor = pucBuf[ulChunk - 3U];
      ucVerMain = pucBuf[ulChunk - 2U];
      ucVerMinor = pucBuf[ulChunk - 1U];
      if(ucCompareVendor != 0U){
        if((ucLaserVendor != *((volatile uint8_t *)BOOTLOAD_LASER_VENDOR)) ||
           (ucBoardVendor != *((volatile uint8_t *)BOOTLOAD_BOARD_VENDOR))){
          prvBootSetError(pcError, xErrorLen, "vendor mismatch %02X/%02X",
                          (unsigned int)ucLaserVendor, (unsigned int)ucBoardVendor);
          (void)f_close(&xFile);
          return 0U;
        }
      }
      if((prvBootVersionChar(ucVerMain) == 0U) ||
         (prvBootVersionChar(ucVerMinor) == 0U)){
        prvBootSetError(pcError, xErrorLen, "bad version %02X/%02X",
                        (unsigned int)ucVerMain, (unsigned int)ucVerMinor);
        (void)f_close(&xFile);
        return 0U;
      }
      if(pucVerMain != NULL){
        *pucVerMain = ucVerMain;
      }
      if(pucVerMinor != NULL){
        *pucVerMinor = ucVerMinor;
      }
    }

    ulCrc = crc32SwUpdate(ulCrc, pucBuf, ulChunk);
    ulOffset += ulChunk;
    sPlcWatchdogFeed();//镜像校验按块读盘, 每块补喂一次
  }

  if(pulCrc != NULL){
    *pulCrc = ulCrc;
  }
  (void)f_close(&xFile);
  return 1U;
}

uint8_t sPlcBootBackupCurrent(uint32_t ulExpectedCrc, uint8_t *pucBuf,
                              uint32_t ulBufSize, char *pcError,
                              size_t xErrorLen){
  FIL xFile;
  FRESULT xResult;
  UINT xWritten;
  uint32_t ulOffset = 0U;
  uint32_t ulChunk;
  uint32_t ulChunkMax;
  uint32_t ulCrc;

  ulChunkMax = prvBootChunkSize(ulBufSize);
  if((pucBuf == NULL) || (ulChunkMax == 0U)){
    prvBootSetError(pcError, xErrorLen, "bad buffer");
    return 0U;
  }
  xResult = f_open(&xFile, (const TCHAR *)CONFIG_BOOTLOAD_BACKUP_FILENAME,
                   FA_CREATE_ALWAYS | FA_WRITE);
  if(xResult != FR_OK){
    prvBootSetError(pcError, xErrorLen, "backup open failed (%d)", (int)xResult);
    return 0U;
  }
  while(ulOffset < BOOTLOADER_FLASH_SIZE){
    ulChunk = BOOTLOADER_FLASH_SIZE - ulOffset;
    if(ulChunk > ulChunkMax){
      ulChunk = ulChunkMax;
    }
    memcpy(pucBuf, (const void *)(BOOTLOADER_FLASH_START_ADDRESS + ulOffset),
           (size_t)ulChunk);
    xResult = f_write(&xFile, pucBuf, (UINT)ulChunk, &xWritten);
    if((xResult != FR_OK) || (xWritten != (UINT)ulChunk)){
      prvBootSetError(pcError, xErrorLen, "backup write failed (%d)", (int)xResult);
      (void)f_close(&xFile);
      (void)f_unlink((const TCHAR *)CONFIG_BOOTLOAD_BACKUP_FILENAME);
      return 0U;
    }
    ulOffset += ulChunk;
    sPlcWatchdogFeed();//U盘写入按块推进, 每块补喂一次
  }
  xResult = f_sync(&xFile);
  if(xResult != FR_OK){
    prvBootSetError(pcError, xErrorLen, "backup sync failed (%d)", (int)xResult);
    (void)f_close(&xFile);
    (void)f_unlink((const TCHAR *)CONFIG_BOOTLOAD_BACKUP_FILENAME);
    return 0U;
  }
  xResult = f_close(&xFile);
  if(xResult != FR_OK){
    prvBootSetError(pcError, xErrorLen, "backup close failed (%d)", (int)xResult);
    (void)f_unlink((const TCHAR *)CONFIG_BOOTLOAD_BACKUP_FILENAME);
    return 0U;
  }

  if(sPlcBootValidateImage(CONFIG_BOOTLOAD_BACKUP_FILENAME, 0U, pucBuf, ulBufSize,
                           &ulCrc, NULL, NULL, pcError, xErrorLen) == 0U){
    (void)f_unlink((const TCHAR *)CONFIG_BOOTLOAD_BACKUP_FILENAME);
    return 0U;
  }
  if(ulCrc != ulExpectedCrc){
    prvBootSetError(pcError, xErrorLen, "backup crc %08lX != %08lX",
                    (unsigned long)ulCrc, (unsigned long)ulExpectedCrc);
    (void)f_unlink((const TCHAR *)CONFIG_BOOTLOAD_BACKUP_FILENAME);
    return 0U;
  }
  return 1U;
}

uint8_t sPlcBootProgramImage(const char *pcPath, uint32_t ulExpectedCrc,
                             uint8_t *pucBuf, uint32_t ulBufSize,
                             uint8_t *pucFlashTouched, char *pcError,
                             size_t xErrorLen){
  FIL xFile;
  FRESULT xResult;
  UINT xRead;
  uint32_t ulOffset = 0U;
  uint32_t ulChunk;
  uint32_t ulChunkMax;
  uint32_t ulCrc = CRC32_SW_INIT;
  uint32_t ulIndex;
  uint32_t ulWord;
  uint32_t ulRemain;
  uint32_t ulPrimask;
  uint32_t ulSysTickCtrl;//编程窗口前的 SysTick->CTRL 原值
  uint8_t ucOk = 1U;
  uint8_t ucEraseOk;

  ulChunkMax = prvBootChunkSize(ulBufSize);
  if((pucBuf == NULL) || (ulChunkMax == 0U) || (pucFlashTouched == NULL)){
    prvBootSetError(pcError, xErrorLen, "bad buffer");
    return 0U;
  }
  *pucFlashTouched = 0U;
  xResult = f_open(&xFile, (const TCHAR *)pcPath, FA_OPEN_EXISTING | FA_READ);
  if(xResult != FR_OK){
    prvBootSetError(pcError, xErrorLen, "open failed (%d)", (int)xResult);
    return 0U;
  }
  if((uint32_t)f_size(&xFile) != BOOTLOADER_FLASH_SIZE){
    prvBootSetError(pcError, xErrorLen, "image size changed");
    (void)f_close(&xFile);
    return 0U;
  }

  HAL_FLASH_Unlock();
  __HAL_FLASH_CLEAR_FLAG(FLASH_IF_ALL_CLEAR_FLAGS);
  *pucFlashTouched = 1U;

  // 擦除期间保持 SysTick 运行, 只挂起任务; FLASH_If_Prepare 的 HAL_GetTick 超时仍有效
  (void)vTaskSuspendAll();
  ucEraseOk = (FLASH_If_EraseBootload() == 0U) ? 1U : 0U;
  if(ucEraseOk != 0U){
    ucEraseOk = (checkBlank(BOOTLOADER_FLASH_START_ADDRESS, BOOTLOADER_FLASH_SIZE) != 0U) ? 1U : 0U;
  }
  (void)xTaskResumeAll();
  if(ucEraseOk == 0U){
    HAL_FLASH_Lock();
    (void)f_close(&xFile);
    prvBootSetError(pcError, xErrorLen, "erase/blank check failed");
    return 0U;
  }

  while(ulOffset < BOOTLOADER_FLASH_SIZE){
    ulChunk = BOOTLOADER_FLASH_SIZE - ulOffset;
    if(ulChunk > ulChunkMax){
      ulChunk = ulChunkMax;
    }
    xResult = f_read(&xFile, pucBuf, (UINT)ulChunk, &xRead);
    if((xResult != FR_OK) || (xRead != (UINT)ulChunk)){
      prvBootSetError(pcError, xErrorLen, "read failed at %lu (%d)",
                      (unsigned long)ulOffset, (int)xResult);
      ucOk = 0U;
      break;
    }

    // 编程窗口内关中断和 SysTick, 避免中断从正在擦写的 Flash 取指
    ulPrimask = __get_PRIMASK();
    ulSysTickCtrl = SysTick->CTRL;//进入前的原值(含 ENABLE/TICKINT/CLKSOURCE), 退出时原样恢复
    (void)vTaskSuspendAll();
    __disable_irq();
    SysTick->CTRL = 0U;
    for(ulIndex = 0U; ulIndex < (uint32_t)xRead; ulIndex += 4U){
      ulWord = 0xFFFFFFFFU;
      ulRemain = (uint32_t)xRead - ulIndex;
      if(ulRemain > 4U){
        ulRemain = 4U;
      }
      memcpy(&ulWord, pucBuf + ulIndex, (size_t)ulRemain);
      if(FLASH_lf_WriteBootload(BOOTLOADER_FLASH_START_ADDRESS + ulOffset + ulIndex,
                                ulWord) != 0U){
        ucOk = 0U;
        prvBootSetError(pcError, xErrorLen, "write failed at %lu",
                        (unsigned long)(ulOffset + ulIndex));
        break;
      }
    }
    SysTick->CTRL = ulSysTickCtrl;//恢复进入前的原值, 不无条件使能(20.13 恢复原值口径)
    __set_PRIMASK(ulPrimask);
    (void)xTaskResumeAll();
    if(ucOk == 0U){
      break;
    }

    ulCrc = crc32SwUpdate(ulCrc, pucBuf, ulChunk);
    ulOffset += ulChunk;
    sPlcWatchdogFeed();//Flash 写入按块推进: 每块补喂一次, 单块(<=8KB)写入时长远小于窗口
    if((ulOffset % (ulChunkMax * 2U)) == 0U){
      printf("boot_update: write %lu%%\r\n",
             (unsigned long)((ulOffset * 100U) / BOOTLOADER_FLASH_SIZE));
    }
  }

  (void)f_close(&xFile);
  HAL_FLASH_Lock();
  if(ucOk == 0U){
    return 0U;
  }

  // 以 Flash 实际内容复核, 而不是相信写入过程
  if(sPlcBootCurrentCrc() != ulExpectedCrc){
    prvBootSetError(pcError, xErrorLen, "verify crc failed (got %08lX want %08lX)",
                    (unsigned long)sPlcBootCurrentCrc(), (unsigned long)ulExpectedCrc);
    return 0U;
  }
  if(ulCrc != ulExpectedCrc){
    prvBootSetError(pcError, xErrorLen, "stream crc mismatch");
    return 0U;
  }
  return 1U;
}
