//----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
//----------------------------------------------------------------------------
#include "sPlcFanTim.h"
#include "sPlcTimBase.h"

// 风扇 PWM 与 FG 测速共用同一个 TIM: CHx 输出 PWM, CHy 做上升沿输入捕获计数。
// 4 线风扇的 PWM 输入按 Intel 4-Wire Fan 规范取 25kHz(40us), 允许 21-28kHz;
// 低频 PWM 会出现可闻噪声与调速非线性, 不能按 2/3 线风扇思路降到百 Hz 级。
// 定时器、通道、引脚、中断向量全部由 BoardConfig.h 的 CONFIG_FAN0_* 宏决定。
TIM_HandleTypeDef sPlcFanTimHandle;

// 使能该 TIM 的时钟; 支持通用定时器, 未覆盖的实例返回 0 由调用方告警
static uint8_t prvFanTimClockEnable(TIM_TypeDef *instance){
  if(instance == TIM1){ __HAL_RCC_TIM1_CLK_ENABLE(); return 1U; }
  if(instance == TIM2){ __HAL_RCC_TIM2_CLK_ENABLE(); return 1U; }
  if(instance == TIM3){ __HAL_RCC_TIM3_CLK_ENABLE(); return 1U; }
  if(instance == TIM4){ __HAL_RCC_TIM4_CLK_ENABLE(); return 1U; }
  if(instance == TIM5){ __HAL_RCC_TIM5_CLK_ENABLE(); return 1U; }
#ifndef SPLC_STM32F1
  if(instance == TIM8){ __HAL_RCC_TIM8_CLK_ENABLE(); return 1U; }
  if(instance == TIM9){ __HAL_RCC_TIM9_CLK_ENABLE(); return 1U; }
  if(instance == TIM10){ __HAL_RCC_TIM10_CLK_ENABLE(); return 1U; }
  if(instance == TIM11){ __HAL_RCC_TIM11_CLK_ENABLE(); return 1U; }
#endif
  (void)instance;
  return 0U;
}

// 配置 PWM 引脚与 FG 引脚: AF 复用、推挽输出(FG 为输入方向, 但 AF 模式下由外设接管)
static void prvFanTimGpioInit(void){
  GPIO_InitTypeDef gpio;

  CONFIG_FAN0_GPIO_CLK_ENABLE();
  gpio.Pin = CONFIG_FAN0_PWM_PIN;
  gpio.Mode = GPIO_MODE_AF_PP;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;//25kHz 下慢摆率足够, 且有利于 EMI
  gpio.Alternate = CONFIG_FAN0_PWM_AF;
  HAL_GPIO_Init(CONFIG_FAN0_PWM_PORT, &gpio);

  gpio.Pin = CONFIG_FAN0_FG_PIN;
  gpio.Mode = GPIO_MODE_AF_PP;
  gpio.Pull = CONFIG_FAN0_FG_PULL;//FG 为风扇开集输出: 无外部上拉时必须用内部上拉
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  gpio.Alternate = CONFIG_FAN0_FG_AF;
  HAL_GPIO_Init(CONFIG_FAN0_FG_PORT, &gpio);
}

uint8_t sPlcFanTimInit(void){
  TIM_HandleTypeDef *htim = &sPlcFanTimHandle;
  TIM_OC_InitTypeDef oc = {0};
  TIM_IC_InitTypeDef ic = {0};
  IRQn_Type irq;

  if(prvFanTimClockEnable(CONFIG_FAN0_TIM) == 0U){
    printf("WARN %s:%d fan tim clock not supported\n", __FILE__, __LINE__);
    return 0U;
  }

  htim->Instance = CONFIG_FAN0_TIM;
  htim->Init.Prescaler = 0U;
  htim->Init.CounterMode = TIM_COUNTERMODE_UP;
  htim->Init.Period = 0xFFFFU;
  htim->Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim->Init.RepetitionCounter = 0U;
  htim->Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
  if(HAL_TIM_Base_Init(htim) != HAL_OK){
    printf("WARN %s:%d fan tim base init failed\n", __FILE__, __LINE__);
    return 0U;
  }
  if(HAL_TIM_PWM_Init(htim) != HAL_OK){
    printf("WARN %s:%d fan tim pwm init failed\n", __FILE__, __LINE__);
    return 0U;
  }
  if(HAL_TIM_IC_Init(htim) != HAL_OK){
    printf("WARN %s:%d fan tim ic init failed\n", __FILE__, __LINE__);
    return 0U;
  }
  // 周期在程序里反算: PSC/ARR 由该 TIM 的实际输入时钟决定, 不沿用 CubeMX 的值
  if(sPlcTimSetPeriodUs(htim, CONFIG_FAN0_PWM_PERIOD_US) == 0U){
    printf("WARN %s:%d fan tim period %luus unreachable\n",
           __FILE__, __LINE__, (unsigned long)CONFIG_FAN0_PWM_PERIOD_US);
    return 0U;
  }

  oc.OCMode = TIM_OCMODE_PWM1;
  oc.Pulse = 0U;//上电先 0% 占空比, 由业务侧按温度曲线再开
  oc.OCPolarity = TIM_OCPOLARITY_HIGH;
  oc.OCFastMode = TIM_OCFAST_DISABLE;
  if(HAL_TIM_PWM_ConfigChannel(htim, &oc, CONFIG_FAN0_PWM_CHANNEL) != HAL_OK){
    printf("WARN %s:%d fan pwm channel cfg failed\n", __FILE__, __LINE__);
    return 0U;
  }
  // 占空比走影子寄存器: 运行中改 CCR 不会产生半周期窄脉冲
  __HAL_TIM_ENABLE_OCxPRELOAD(htim, CONFIG_FAN0_PWM_CHANNEL);

  ic.ICPolarity = TIM_INPUTCHANNELPOLARITY_RISING;//FG 上升沿计数
  ic.ICSelection = TIM_ICSELECTION_DIRECTTI;
  ic.ICPrescaler = TIM_ICPSC_DIV1;//每个脉冲都算, 不丢沿
  ic.ICFilter = 0U;//风扇 FG 是干净的数字信号, 不加滤波以保留沿数
  if(HAL_TIM_IC_ConfigChannel(htim, &ic, CONFIG_FAN0_FG_CHANNEL) != HAL_OK){
    printf("WARN %s:%d fan fg channel cfg failed\n", __FILE__, __LINE__);
    return 0U;
  }

  prvFanTimGpioInit();

  // 中断号按实例反查: 换 TIM 不需要再改 NVIC 配置
  irq = sPlcTimIrqN(CONFIG_FAN0_TIM);
  if((int32_t)irq < 0){
    printf("WARN %s:%d fan tim irq unknown\n", __FILE__, __LINE__);
    return 0U;
  }
  HAL_NVIC_SetPriority(irq, CONFIG_IRQ_PRIO_FAN_TIM, 0U);
  HAL_NVIC_EnableIRQ(irq);

  if(HAL_TIM_IC_Start_IT(htim, CONFIG_FAN0_FG_CHANNEL) != HAL_OK){
    printf("WARN %s:%d fan fg capture start failed\n", __FILE__, __LINE__);
    return 0U;
  }
  return 1U;
}

// 中断向量入口: 名字由 BoardConfig.h 的 CONFIG_FAN0_TIM_ISR 决定(如 TIM3_IRQHandler)
void CONFIG_FAN0_TIM_ISR(void){
  HAL_TIM_IRQHandler(&CONFIG_FAN0_TIM_HANDLE);
}

void sPlcFanSetDutyPercent(uint32_t percent){
  uint32_t arr = CONFIG_FAN0_TIM_HANDLE.Instance->ARR + 1U;

  if(percent > 100U){
    percent = 100U;
  }
  // CCR = (ARR+1) x percent / 100, 加 50 做四舍五入; percent=100 时 CCR=ARR+1 即常亮
  __HAL_TIM_SET_COMPARE(&CONFIG_FAN0_TIM_HANDLE, CONFIG_FAN0_PWM_CHANNEL,
                        (uint32_t)((((uint64_t)arr * (uint64_t)percent) + 50ULL) / 100ULL));
}

uint32_t sPlcFanPwmFreqHz(void){
  uint32_t clkHz = sPlcTimClockHz(CONFIG_FAN0_TIM);
  uint64_t total = ((uint64_t)CONFIG_FAN0_TIM_HANDLE.Instance->PSC + 1ULL) *
                   ((uint64_t)CONFIG_FAN0_TIM_HANDLE.Instance->ARR + 1ULL);

  if((clkHz == 0UL) || (total == 0ULL)){
    return 0UL;
  }
  return (uint32_t)((uint64_t)clkHz / total);
}

uint32_t sPlcFanPwmPeriodUs(void){
  return sPlcTimGetPeriodUs(&CONFIG_FAN0_TIM_HANDLE);
}

uint32_t sPlcFanPwmDutyPercent(void){
  uint32_t arr = CONFIG_FAN0_TIM_HANDLE.Instance->ARR + 1U;
  uint32_t ccr = __HAL_TIM_GET_COMPARE(&CONFIG_FAN0_TIM_HANDLE, CONFIG_FAN0_PWM_CHANNEL);

  if(arr == 0U){
    return 0UL;
  }
  if(ccr >= arr){
    return 100UL;
  }
  return (uint32_t)(((uint64_t)ccr * 100ULL) / (uint64_t)arr);
}
