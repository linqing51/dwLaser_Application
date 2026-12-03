//----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
//----------------------------------------------------------------------------
#include "sPlcTimBase.h"

// 定时器时基运行时自配置: 周期只在程序里算, CubeMX 生成的 PSC/ARR 只作初值。
// 关键点: PSC 寄存器是"分频系数 - 1"(写 84 等于 85 分频), CubeMX 里常见的
// PSC=84/ARR=1000 在 84MHz 下实际是 84e6/(85*1001) = 987.2Hz(1.013ms),
// 所以必须按"总计数 = 时钟/周期"反算, 不能照抄分频值。

// 打开该 TIM 的 RCC 时钟: 程序化配置的所有业务定时器(激光/风扇/…)共用此入口,
// 使它们不再依赖 CubeMX 的 HAL_TIM_Base_MspInit(); 未覆盖的实例返回 0 由调用方告警
uint8_t sPlcTimClockEnable(TIM_TypeDef *instance){
  if(instance == TIM1){ __HAL_RCC_TIM1_CLK_ENABLE(); return 1U; }
  if(instance == TIM2){ __HAL_RCC_TIM2_CLK_ENABLE(); return 1U; }
  if(instance == TIM3){ __HAL_RCC_TIM3_CLK_ENABLE(); return 1U; }
  if(instance == TIM4){ __HAL_RCC_TIM4_CLK_ENABLE(); return 1U; }
  if(instance == TIM5){ __HAL_RCC_TIM5_CLK_ENABLE(); return 1U; }
  if(instance == TIM6){ __HAL_RCC_TIM6_CLK_ENABLE(); return 1U; }
  if(instance == TIM7){ __HAL_RCC_TIM7_CLK_ENABLE(); return 1U; }
#ifndef SPLC_STM32F1
  if(instance == TIM8){ __HAL_RCC_TIM8_CLK_ENABLE(); return 1U; }
  if(instance == TIM9){ __HAL_RCC_TIM9_CLK_ENABLE(); return 1U; }
  if(instance == TIM10){ __HAL_RCC_TIM10_CLK_ENABLE(); return 1U; }
  if(instance == TIM11){ __HAL_RCC_TIM11_CLK_ENABLE(); return 1U; }
  if(instance == TIM12){ __HAL_RCC_TIM12_CLK_ENABLE(); return 1U; }
  if(instance == TIM13){ __HAL_RCC_TIM13_CLK_ENABLE(); return 1U; }
  if(instance == TIM14){ __HAL_RCC_TIM14_CLK_ENABLE(); return 1U; }
#endif
  (void)instance;
  return 0U;
}

// 该 TIM 是否挂在 APB2 上(F1/F4 同族规则): 其余一律按 APB1
static uint8_t prvTimOnApb2(TIM_TypeDef *instance){
  if((instance == TIM1) || (instance == TIM8)){
    return 1U;
  }
#ifndef SPLC_STM32F1
  if((instance == TIM9) || (instance == TIM10) || (instance == TIM11)){
    return 1U;
  }
#endif
  return 0U;
}

// APB 分频值译码(PPRE 位域: 4=/2 5=/4 6=/8 7=/16, 其余=1)
static uint32_t prvTimApbDiv(uint32_t ppreShift){
  uint32_t ppre = (RCC->CFGR >> ppreShift) & 0x7UL;

  switch(ppre){
    case 4UL: return 2UL;
    case 5UL: return 4UL;
    case 6UL: return 8UL;
    case 7UL: return 16UL;
    default:  return 1UL;
  }
}

// 计数器位宽上限: TIM2/TIM5 为 32bit, 其余 16bit(F1 全 16bit)
static uint8_t prvTimIs32Bit(TIM_TypeDef *instance){
#if defined(SPLC_STM32F1)
  (void)instance;
  return 0U;
#else
  if((instance == TIM2) || (instance == TIM5)){
    return 1U;
  }
  (void)instance;
  return 0U;
#endif
}

uint32_t sPlcTimClockHz(TIM_TypeDef *instance){
  uint32_t apbDiv;
  uint32_t pclk;

  if(instance == NULL){
    return 0UL;
  }
  if(prvTimOnApb2(instance) != 0U){
    apbDiv = prvTimApbDiv(RCC_CFGR_PPRE2_Pos);
    pclk = HAL_RCC_GetPCLK2Freq();
  }
  else{
    apbDiv = prvTimApbDiv(RCC_CFGR_PPRE1_Pos);
    pclk = HAL_RCC_GetPCLK1Freq();
  }
  // F1/F4: APB 分频为 1 时 TIMxCLK = PCLK, 否则 TIMxCLK = PCLK x2
  return (apbDiv == 1UL) ? pclk : (pclk * 2UL);
}

uint8_t sPlcTimSetPeriodUs(TIM_HandleTypeDef *htim, uint32_t periodUs){
  uint64_t prod;
  uint64_t total;
  uint64_t arr1 = 0ULL;
  uint64_t arrLimit;
  uint32_t clkHz;
  uint32_t div;
  uint8_t found = 0U;

  if((htim == NULL) || (periodUs == 0UL)){
    return 0U;
  }
  clkHz = sPlcTimClockHz(htim->Instance);
  if(clkHz == 0UL){
    return 0U;
  }
  // 一个周期需要的计数个数 = 时钟 x 周期(us) / 1e6, 必须整除, 否则不落寄存器
  prod = (uint64_t)clkHz * (uint64_t)periodUs;
  if((prod % 1000000ULL) != 0ULL){
    return 0U;
  }
  total = prod / 1000000ULL;
  if(total < 2ULL){
    return 0U;
  }
  arrLimit = (prvTimIs32Bit(htim->Instance) != 0U) ? 0x100000000ULL : 0x10000ULL;
  // 取最小的分频系数(最高计数分辨率), 使 ARR 落在该 TIM 的位宽内
  for(div = 1UL; div <= 65536UL; div++){
    if((total % (uint64_t)div) != 0ULL){
      continue;
    }
    arr1 = total / (uint64_t)div;
    if((arr1 >= 2ULL) && (arr1 <= arrLimit)){
      found = 1U;
      break;
    }
  }
  if(found == 0U){
    return 0U;
  }
  __HAL_TIM_DISABLE(htim);// 只在计数停止时改 PSC/ARR
  htim->Instance->PSC = div - 1UL;
  htim->Instance->ARR = (uint32_t)(arr1 - 1ULL);
  htim->Instance->EGR = TIM_EGR_UG;// 立即把新分频/重装值载入影子寄存器
  htim->Instance->SR = 0UL;        // 清掉 UG 产生的更新标志, 避免立刻进中断
  htim->Instance->CNT = 0UL;
  htim->Init.Prescaler = div - 1UL;// 让 system_info 等读 Init 的地方显示真实值
  htim->Init.Period = (uint32_t)(arr1 - 1ULL);
  return 1U;
}

uint32_t sPlcTimGetPeriodUs(const TIM_HandleTypeDef *htim){
  uint64_t total;
  uint32_t clkHz;

  if(htim == NULL){
    return 0UL;
  }
  clkHz = sPlcTimClockHz(htim->Instance);
  if(clkHz == 0UL){
    return 0UL;
  }
  total = ((uint64_t)(htim->Instance->PSC & 0xFFFFUL) + 1ULL) *
          ((uint64_t)(htim->Instance->ARR) + 1ULL);
  return (uint32_t)((total * 1000000ULL) / (uint64_t)clkHz);
}

IRQn_Type sPlcTimIrqN(TIM_TypeDef *instance){
#if defined(SPLC_STM32F1)
  if(instance == TIM1){ return TIM1_UP_IRQn; }
  if(instance == TIM2){ return TIM2_IRQn; }
  if(instance == TIM3){ return TIM3_IRQn; }
  if(instance == TIM4){ return TIM4_IRQn; }
  if(instance == TIM5){ return TIM5_IRQn; }
  if(instance == TIM6){ return TIM6_IRQn; }
  if(instance == TIM7){ return TIM7_IRQn; }
  if(instance == TIM8){ return TIM8_UP_IRQn; }
#else
  if(instance == TIM1){ return TIM1_UP_TIM10_IRQn; }
  if(instance == TIM2){ return TIM2_IRQn; }
  if(instance == TIM3){ return TIM3_IRQn; }
  if(instance == TIM4){ return TIM4_IRQn; }
  if(instance == TIM5){ return TIM5_IRQn; }
  if(instance == TIM6){ return TIM6_DAC_IRQn; }
  if(instance == TIM7){ return TIM7_IRQn; }
  if(instance == TIM8){ return TIM8_UP_TIM13_IRQn; }
  if(instance == TIM9){ return TIM1_BRK_TIM9_IRQn; }
  if(instance == TIM10){ return TIM1_UP_TIM10_IRQn; }
  if(instance == TIM11){ return TIM1_TRG_COM_TIM11_IRQn; }
  if(instance == TIM12){ return TIM8_BRK_TIM12_IRQn; }
  if(instance == TIM13){ return TIM8_UP_TIM13_IRQn; }
  if(instance == TIM14){ return TIM8_TRG_COM_TIM14_IRQn; }
#endif
  (void)instance;
  return (IRQn_Type)(-1);// 未知实例: 调用方必须判负后跳过 NVIC 配置
}
