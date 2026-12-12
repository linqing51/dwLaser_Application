//----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
//----------------------------------------------------------------------------
#include "sPlcWatchdog.h"
#include "sPlc.h"
#include "elog_ext.h"
#include "version_generated.h"//构建时自动生成的版本信息, 用于判定发布版/开发版

// 独立看门狗(IWDG)寄存器级自管理, 刻意不走 HAL:
// - 不打开 HAL_IWDG_MODULE_ENABLED, 也不依赖 CubeMX 生成 MX_IWDG_Init,
//   这样重新生成 CubeMX 代码(IOC 变更)不会把看门狗能力丢掉或改回固定值;
// - 使能开关存 NVRAM DM 区 DM_WATCHDOG_ENABLE(0=关 1=开), 见 sPlcConfig.h;
// - IWDG 由 LSI 计数, 启动后只能用复位停止: 写 0 只表示"下次上电不启动";
// - 喂狗点固定在 mainAppTask 主循环(每轮一次); 引导区按扇区擦除与分块写入
//   在分块点补喂(FLASH_If_EraseHook / sPlcBoot.c), 不靠加长窗口掩盖长操作;
// - 调试时置 DBGMCU 冻结位, 内核被调试器停机时不计数, 避免打断在线调试。
#define WDG_KR_START         0x0000CCCCUL // 启动 IWDG(同时强制打开 LSI)
#define WDG_KR_UNLOCK        0x00005555UL // 允许写 PR/RLR
#define WDG_KR_FEED          0x0000AAAAUL // 重装计数器

// IWDG_PR 编码对应的分频值(PR=0..6, 7 保留按 256 处理)
static const uint16_t s_wdgDivider[8] = {4U, 8U, 16U, 32U, 64U, 128U, 256U, 256U};

static uint8_t s_wdgRunning = 0U;// 一旦置 1 不会清零: IWDG 启动后无法软件停止
static uint8_t s_wdgLastResetIwdg = 0U;// 本次上电前的复位是否由 IWDG 触发
static volatile uint32_t s_wdgFeedCount = 0UL;// 累计喂狗次数, 仅供状态展示

// 调试冻结: 内核停机时不计数。F1 在 DBGMCU->CR, F4 在 DBGMCU->APB1FZ
static void prvWdgFreezeOnDebug(void){
#if defined(SPLC_STM32F1)
  DBGMCU->CR |= DBGMCU_CR_DBG_IWDG_STOP;
#else
  DBGMCU->APB1FZ |= DBGMCU_APB1_FZ_DBG_IWDG_STOP;
#endif
}

void sPlcWatchdogStart(void){
  if(s_wdgRunning != 0U){
    return;
  }
  IWDG->KR = WDG_KR_START;// 启动(LSI 随之打开), 之后只能复位停止
  IWDG->KR = WDG_KR_UNLOCK;// 解锁 PR/RLR
  IWDG->PR = (uint32_t)CONFIG_WATCHDOG_PRESCALER & 0x7UL;
  IWDG->RLR = (uint32_t)CONFIG_WATCHDOG_RELOAD & 0xFFFUL;
  // 等参数同步完成(LSI 周期级, 微秒量级); 超时也继续, 避免上电卡死在这里
  {
    uint32_t guard = 100000UL;

    while(((IWDG->SR & (IWDG_SR_PVU | IWDG_SR_RVU)) != 0U) && (guard != 0UL)){
      guard--;
    }
  }
  IWDG->KR = WDG_KR_FEED;// 立即重装, 首个窗口从完整时长开始
  s_wdgRunning = 1U;
}

void sPlcWatchdogFeed(void){
  if(s_wdgRunning == 0U){
    return;
  }
  IWDG->KR = WDG_KR_FEED;
  s_wdgFeedCount++;
}

// 默认开关口径(GB 9706.1-2020 14.11 程序失效/自检可查性):
// - 发布版(release)默认开启, 一旦软件跑飞由硬件复位兜底;
// - 开发版(dev)默认关闭, 便于断点/单步与长耗时台架操作, 需要时可经 DM 区打开;
// 发布/开发版判定复用 gen_version.py 生成的 FW_RELEASE_APP_EXACT, 不再新造宏。
static uint8_t prvWdgDefaultEnable(void){
#if defined(FW_RELEASE_APP_EXACT) && (FW_RELEASE_APP_EXACT != 0)
  return 1U;
#else
  return (uint8_t)((CONFIG_WATCHDOG_DEFAULT_ENABLE != 0) ? 1U : 0U);
#endif
}

void sPlcWatchdogInit(void){
  uint8_t en = prvWdgDefaultEnable();

  // 复位原因必须最先读: 后续任何清标志动作都会把它抹掉
  s_wdgLastResetIwdg = (__HAL_RCC_GET_FLAG(RCC_FLAG_IWDGRST) != RESET) ? 1U : 0U;
  __HAL_RCC_CLEAR_RESET_FLAGS();
  prvWdgFreezeOnDebug();
#ifdef DM_WATCHDOG_ENABLE
  if((NVRAM0[DM_WATCHDOG_ENABLE] == 0) || (NVRAM0[DM_WATCHDOG_ENABLE] == 1)){
    en = (uint8_t)NVRAM0[DM_WATCHDOG_ENABLE];
  }
#endif
  if(en != 0U){
    sPlcWatchdogStart();
  }
  LOG_PRINT(ELOG_LVL_INFO, "%s,%d,%s:watchdog cfg=%u running=%u timeout=%lums lastResetIwdg=%u\n",
            __FILE__, __LINE__, __func__, (unsigned)en, (unsigned)s_wdgRunning,
            (unsigned long)sPlcWatchdogTimeoutMs(), (unsigned)s_wdgLastResetIwdg);
}

uint8_t sPlcWatchdogGetEnableCfg(void){
#ifdef DM_WATCHDOG_ENABLE
  if((NVRAM0[DM_WATCHDOG_ENABLE] == 0) || (NVRAM0[DM_WATCHDOG_ENABLE] == 1)){
    return (uint8_t)NVRAM0[DM_WATCHDOG_ENABLE];
  }
#endif
  return prvWdgDefaultEnable();
}

uint8_t sPlcWatchdogSetEnableCfg(uint8_t en){
  if(en > 1U){
    return 1U;
  }
#ifdef DM_WATCHDOG_ENABLE
  NVRAM0[DM_WATCHDOG_ENABLE] = (int16_t)en;
  sPlcNvramSave();// 立即落盘(整片 MR+DM+CRC), 下次上电按新值决定是否启动
#endif
  if(en != 0U){
    sPlcWatchdogStart();// 允许"当轮立即开狗": IWDG 随时可启动
  }
  return 0U;
}

uint8_t sPlcWatchdogIsRunning(void){
  return s_wdgRunning;
}

uint32_t sPlcWatchdogPrescaler(void){
  return (uint32_t)(IWDG->PR & 0x7UL);
}

uint32_t sPlcWatchdogReload(void){
  return (uint32_t)(IWDG->RLR & 0xFFFUL);
}

uint32_t sPlcWatchdogTimeoutMs(void){
  uint32_t divider = (uint32_t)s_wdgDivider[IWDG->PR & 0x7UL];
  uint32_t reload = (uint32_t)(IWDG->RLR & 0xFFFUL);

  // 标称 LSI 32kHz: t = divider * reload / 32000 s, 换 ms 即 /32
  return ((divider * reload) / 32UL);
}

uint32_t sPlcWatchdogFeedCount(void){
  return s_wdgFeedCount;
}

uint8_t sPlcWatchdogLastResetIwdg(void){
  return s_wdgLastResetIwdg;
}
