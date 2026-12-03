//----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
//----------------------------------------------------------------------------
#include "sPlcLaserTim.h"
#include "sPlcTimBase.h"

// 激光脉冲时基: 1ms 更新中断驱动 sPlcLaser.c 的脉宽/周期计数。
// 时钟、时基、NVIC 全部在本模块配置, 与风扇定时器(sPlcFanTim.c)口径一致,
// 不依赖 CubeMX 生成的 MX_TIM7_Init()/HAL_TIM_Base_MspInit()。
TIM_HandleTypeDef sPlcLaserTimHandle;

uint8_t sPlcLaserTimInit(void){
  TIM_HandleTypeDef *htim = &sPlcLaserTimHandle;
  IRQn_Type irq;

  // 必须先开时钟: 后面的 TIM_Base_SetConfig 要读写该 TIM 的寄存器
  if(sPlcTimClockEnable(CONFIG_LASER_TIM) == 0U){
    printf("WARN %s:%d laser tim clock not supported\n", __FILE__, __LINE__);
    return 0U;
  }

  htim->Instance = CONFIG_LASER_TIM;
  htim->Init.Prescaler = 0U;
  htim->Init.CounterMode = TIM_COUNTERMODE_UP;
  htim->Init.Period = 0xFFFFU;//占位值: 紧接着由实际输入时钟反算覆盖
  htim->Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim->Init.RepetitionCounter = 0U;
  htim->Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;//ARR 走影子寄存器, 改周期不出半周期
  if(HAL_TIM_Base_Init(htim) != HAL_OK){
    printf("WARN %s:%d laser tim base init failed\n", __FILE__, __LINE__);
    return 0U;
  }
  // 周期在程序里反算: PSC/ARR 由该 TIM 的实际输入时钟决定, 不沿用 CubeMX 的值
  if(sPlcTimSetPeriodUs(htim, CONFIG_LASER_TIM_PERIOD_US) == 0U){
    printf("WARN %s:%d laser tim period %luus unreachable\n",
           __FILE__, __LINE__, (unsigned long)CONFIG_LASER_TIM_PERIOD_US);
    return 0U;
  }

  // 中断号按实例反查: 换 TIM 不需要再改 NVIC 配置
  irq = sPlcTimIrqN(CONFIG_LASER_TIM);
  if((int32_t)irq < 0){
    printf("WARN %s:%d laser tim irq unknown\n", __FILE__, __LINE__);
    return 0U;
  }
  HAL_NVIC_SetPriority(irq, CONFIG_IRQ_PRIO_LASER_TIM, 0U);
  HAL_NVIC_EnableIRQ(irq);
  return 1U;
}

// 中断向量入口: 名字由 BoardConfig.h 的 CONFIG_LASER_TIM_ISR 决定(如 TIM7_IRQHandler)
void CONFIG_LASER_TIM_ISR(void){
  HAL_TIM_IRQHandler(&CONFIG_LASER_TIM_HANDLE);
}
