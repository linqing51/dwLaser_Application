// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "sPlc.h"
#include "sPlcEprom.h"
#include <stdio.h>
// ***************************************************************************
// 分块填充 [start,end]: 以固定值逐块写; 写失败经调试串口报警, 返回 0
static uint8_t FillRange(uint32_t start, uint32_t end, uint8_t value,
                         const char *tag, const char *stage){
  uint8_t buf[64];
  uint32_t a = start;
  if(end < start){ return 0U; }
  memset(buf, value, sizeof(buf));
  while(a <= end){
    uint32_t remain = end - a + 1UL;
    uint16_t chunk = (remain > sizeof(buf)) ? (uint16_t)sizeof(buf) : (uint16_t)remain;
    if(epromWrite(a, buf, chunk) != HAL_OK){
      printf("\r\n[EPROM ALARM] clearEprom(%s) %s write FAIL @0x%08lX\r\n",
             tag, stage, (unsigned long)a);
      return 0U;
    }
    a += chunk;
  }
  return 1U;
}

// 回读校验 [start,end] 全为 0x00; 读失败或任一字节不符即报警, 返回 0
static uint8_t VerifyRangeZero(uint32_t start, uint32_t end, const char *tag){
  uint8_t rb[64];
  uint32_t a = start;
  if(end < start){ return 0U; }
  while(a <= end){
    uint32_t remain = end - a + 1UL;
    uint16_t chunk = (remain > sizeof(rb)) ? (uint16_t)sizeof(rb) : (uint16_t)remain;
    if(epromRead(a, rb, chunk) != HAL_OK){
      printf("\r\n[EPROM ALARM] clearEprom(%s) readback FAIL @0x%08lX\r\n",
             tag, (unsigned long)a);
      return 0U;
    }
    for(uint16_t k = 0U; k < chunk; k++){
      if(rb[k] != 0x00U){
        printf("\r\n[EPROM ALARM] clearEprom(%s) verify FAIL @0x%08lX got=0x%02X\r\n",
               tag, (unsigned long)(a + k), rb[k]);
        return 0U;
      }
    }
    a += chunk;
  }
  return 1U;
}

// 验证式清除: 先 0xFF 全填充 -> 再 0x00 全填充 -> 回读确认全 0;
// 任一环节失败均通过调试串口报警。最终态为 0x00, 与历史清除结果一致。
static uint8_t VerifiedClear(uint32_t start, uint32_t end, const char *tag){
  if(end < start){ return 0U; }
  if(FillRange(start, end, 0xFFU, tag, "0xFF") == 0U){ return 0U; }
  if(FillRange(start, end, 0x00U, tag, "0x00") == 0U){ return 0U; }
  return VerifyRangeZero(start, end, tag);
}

uint8_t clearEprom(clarmEpromCmd_t cmd){//清除EPROM内容(验证式: 0xFF->0x00->回读, 失败串口报警); 返回1=全部成功, 0=有失败段
  uint8_t ok = 1U;
  switch(cmd){
    case CLEAR_EPROM_ALL:{//整片清除, 但设备配置区(CONFIG..CONFIG_END)与其 CRC 必须保留(AI_RULES 0.8)
      uint32_t cfgCrcStart = CONFIG_EPROM_CFG_CRC;
      uint32_t cfgEnd = CONFIG_EPROM_CONFIG_END;
      if(cfgCrcStart > 0UL){
        ok &= VerifiedClear(0UL, cfgCrcStart - 1UL, "ALL");
      }
      ok &= VerifiedClear(cfgEnd + 1UL, (uint32_t)CONFIG_EPROM_SIZE - 1UL, "ALL");
      epromGeometrySeal();//整片清除会抹掉尾部几何签名, 立即按当前实测容量/布局版本重写
      printf("\r\n[EPROM] clear ALL done (CONFIG+CFG_CRC preserved: serial/calibration kept)\r\n");
      break;
    }
    case CLEAR_EPROM_SESSION:{//清除会话/病历区, 但保留两条固件簿记 CRC(McuFw/LcdFw) —— 固件升级路径专用
      //语义 = CLEAR_EPROM_ALL 减去 [MCU_FW_CRC, LCD_FW_CRC+3] 这两个 dword, 其余完全一致。
      //理由: 只升 MCU 时屏固件没变, 把 LCD FW CRC 清成 0 会让下次 U02/U03 误判"屏固件变了"而无谓重刷一遍屏
      //(约 60s+, 且半刷中断有变砖风险); 该条记录记的是上次刷屏的真实 CRC, 应保留而不是改写成"未知"。
      //注意: 人工维护入口(C1 整片清除 / 诊断页 CLEAR_EPROM)仍走 CLEAR_EPROM_ALL, 语义不变。
      uint32_t mcuCrc = (uint32_t)CONFIG_EPROM_MCU_FW_CRC;
      uint32_t lcdCrc = (uint32_t)CONFIG_EPROM_LCD_FW_CRC;
      uint32_t cfgCrcStart = CONFIG_EPROM_CFG_CRC;
      uint32_t cfgEnd = CONFIG_EPROM_CONFIG_END;
      uint32_t cfgSizeMax = (uint32_t)CONFIG_EPROM_SIZE - 1UL;
      if(mcuCrc > 0UL){
        ok &= VerifiedClear(0UL, mcuCrc - 1UL, "SESSION");
      }
      if(lcdCrc >= (mcuCrc + 5UL)){//两条记录不连续时的中间空洞(正常布局为空, 不做时直接跳过)
        ok &= VerifiedClear(mcuCrc + 4UL, lcdCrc - 1UL, "SESSION");
      }
      if(cfgCrcStart >= (lcdCrc + 5UL)){
        ok &= VerifiedClear(lcdCrc + 4UL, cfgCrcStart - 1UL, "SESSION");
      }
      if((cfgEnd + 1UL) <= cfgSizeMax){
        ok &= VerifiedClear(cfgEnd + 1UL, cfgSizeMax, "SESSION");
      }
      epromGeometrySeal();//尾部几何签名被抹掉, 按当前实测容量/布局版本重写
      printf("\r\n[EPROM] clear SESSION done (MCU/LCD FW CRC kept, CONFIG kept)\r\n");
      break;
    }
    case CLEAR_EPROM_NVRAM:{
      ok &= VerifiedClear(CONFIG_EPROM_MR_START, CONFIG_EPROM_MR_END, "MR");
      ok &= VerifiedClear(CONFIG_EPROM_DM_START, CONFIG_EPROM_DM_END, "DM");
      ok &= VerifiedClear(CONFIG_EPROM_MR_CRC, CONFIG_EPROM_MR_CRC + 3UL, "MR_CRC");
      ok &= VerifiedClear(CONFIG_EPROM_DM_CRC, CONFIG_EPROM_DM_CRC + 3UL, "DM_CRC");
      break;
    }
    case CLEAR_EPROM_FDRAM:{
      ok &= VerifiedClear(CONFIG_EPROM_FD_START, CONFIG_EPROM_FD_END, "FD");
      ok &= VerifiedClear(CONFIG_EPROM_FD_CRC, CONFIG_EPROM_FD_CRC + 3UL, "FD_CRC");
      break;
    }
#ifdef CONFIG_EPROM_BK_START
    case CLEAR_EPROM_BKRAM:{
      ok &= VerifiedClear(CONFIG_EPROM_BK_START, CONFIG_EPROM_BK_END, "BK");
      ok &= VerifiedClear(CONFIG_EPROM_BK_CRC, CONFIG_EPROM_BK_CRC + 3UL, "BK_CRC");
      break;
    }
#endif
    case CLEAR_EPROM_MCU_FIRMWARE_CRC:{
      ok &= VerifiedClear(CONFIG_EPROM_MCU_FW_CRC, CONFIG_EPROM_MCU_FW_CRC + 3UL, "MCU_FW_CRC");
      break;
    }
    case CLEAR_EPROM_LCD_FIRMWARE_CRC:{
      ok &= VerifiedClear(CONFIG_EPROM_LCD_FW_CRC, CONFIG_EPROM_LCD_FW_CRC + 3UL, "LCD_FW_CRC");
      break;
    }
    case CLEAR_EPROM_DEVICE_CONFIG:{//设备配置区: 仅人工维护入口显式确认后清除(序列号/功率校准/标定, AI_RULES 0.8.3)
#if defined(CONFIG_BOOTLOADER_BUILD)
      // bootloader 不链接 sPlc.c(deviceConfig 无定义): 仅打印 CONFIG 地址区间, 不访问 APP 侧设备配置
      printf("\r\n[EPROM] maintenance clear: CONFIG [0x%08lX..0x%08lX] + CFG_CRC\r\n",
             (unsigned long)CONFIG_EPROM_CONFIG_START, (unsigned long)CONFIG_EPROM_CONFIG_END);
#else
      printf("\r\n[EPROM] maintenance clear: CONFIG [0x%08lX..0x%08lX] + CFG_CRC, serial='%s'\r\n",
             (unsigned long)CONFIG_EPROM_CONFIG_START, (unsigned long)CONFIG_EPROM_CONFIG_END,
             deviceConfig.serialNumber);
#endif
      ok &= VerifiedClear(CONFIG_EPROM_CONFIG_START, CONFIG_EPROM_CONFIG_END, "DEV_CFG");
      ok &= VerifiedClear(CONFIG_EPROM_CFG_CRC, CONFIG_EPROM_CFG_CRC + 3UL, "CFG_CRC");
      if(ok != 0U){
        printf("[EPROM] CONFIG/CFG_CRC cleared by explicit maintenance confirmation\r\n");
      }
      else{
        printf("[EPROM ALARM] CONFIG/CFG_CRC clear FAILED, re-run or use SWD\r\n");
      }
      break;
    }
    case CLEAR_EPROM_LOG_INFO:{
      ok &= VerifiedClear(CONFIG_EPROM_LOGINFO_START, CONFIG_EPROM_LOGINFO_END, "LOG_INFO");
      break;
    }
#ifdef CONFIG_EPROM_TREATMENT_START
    case CLEAR_EPROM_TREATMENT:{//清除病历/治疗记录数据区与CRC
      ok &= VerifiedClear(CONFIG_EPROM_TREATMENT_START, CONFIG_EPROM_TREATMENT_END, "TREATMENT");
      ok &= VerifiedClear(CONFIG_EPROM_TREATMENT_CRC, CONFIG_EPROM_TREATMENT_CRC + 3UL, "TREATMENT_CRC");
      break;
    }
#endif
    default:break;
  }
  return ok;
}

uint8_t checkBlank(uint32_t adr, uint32_t size){//MCU Flash 查空
  uint8_t val;
  uint32_t i;
  for(i = 0;i < size;i ++){
    val = *(__IO uint8_t*)(adr + i);
    if(val != 0xFF){
      return false;
    }
  }
  return true;
}
