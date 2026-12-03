//----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
//----------------------------------------------------------------------------
#include "sPlcScanTim.h"
#include "sPlcTimBase.h"

// sPLC 扫描时基: 1ms 更新中断驱动板级 sPlcTimer.c 的节拍派生与 TD 寄存器计数。
// 时钟、时基、NVIC 全部在本模块配置, 与激光(sPlcLaserTim.c)/风扇(sPlcFanTim.c)同口径,
// 不依赖 CubeMX 生成的 MX_TIM14_Init()/HAL_TIM_Base_MspInit()。
TIM_HandleTypeDef sPlcScanTimHandle;

uint8_t sPlcScanTimInit(void){
  TIM_HandleTypeDef *htim = &sPlcScanTimHandle;
  IRQn_Type irq;

  // 必须先开时钟: 后面的 TIM_Base_SetConfig 要读写该 TIM 的寄存器
  if(sPlcTimClockEnable(CONFIG_SPLC_TIM) == 0U){
    printf("WARN %s:%d splc tim clock not supported\n", __FILE__, __LINE__);
    return 0U;
  }

  htim->Instance = CONFIG_SPLC_TIM;
  htim->Init.Prescaler = 0U;
  htim->Init.CounterMode = TIM_COUNTERMODE_UP;
  htim->Init.Period = 0xFFFFU;//占位值: 紧接着由实际输入时钟反算覆盖
  htim->Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim->Init.RepetitionCounter = 0U;
  htim->Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;//ARR 走影子寄存器, 改周期不出半周期
  if(HAL_TIM_Base_Init(htim) != HAL_OK){
    printf("WARN %s:%d splc tim base init failed\n", __FILE__, __LINE__);
    return 0U;
  }
  // 周期在程序里反算: PSC/ARR 由该 TIM 的实际输入时钟决定, 不沿用 CubeMX 的值
  if(sPlcTimSetPeriodUs(htim, CONFIG_SPLC_TIM_PERIOD_US) == 0U){
    printf("WARN %s:%d splc tim period %luus unreachable\n",
           __FILE__, __LINE__, (unsigned long)CONFIG_SPLC_TIM_PERIOD_US);
    return 0U;
  }

  // 中断号按实例反查: 换 TIM 不需要再改 NVIC 配置
  irq = sPlcTimIrqN(CONFIG_SPLC_TIM);
  if((int32_t)irq < 0){
    printf("WARN %s:%d splc tim irq unknown\n", __FILE__, __LINE__);
    return 0U;
  }
  HAL_NVIC_SetPriority(irq, CONFIG_IRQ_PRIO_SPLC_TIM, 0U);
  HAL_NVIC_EnableIRQ(irq);
  return 1U;
}

// 中断向量入口: 名字由 BoardConfig.h 的 CONFIG_SPLC_TIM_ISR 决定。
// 注意 F4 上 TIM14 与 TIM8 的 TRG/COM 共用该向量: 目前 TIM8(蜂鸣器 PWM)不使能
// 任何中断, 所以只分发 TIM14; 若将来 TIM8 要用 TRG/COM 中断, 需在此追加分发。
void CONFIG_SPLC_TIM_ISR(void){
  HAL_TIM_IRQHandler(&CONFIG_SPLC_TIM_HANDLE);
}
