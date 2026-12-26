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
// 仅在 CONFIG_FAN_TIM_PROGRAMMATIC=1(板级给出 PWM 引脚/复用)时接管定时器;
// 否则沿用板级 CubeMX 已初始化的 htim, 本文件退化为空实现(见文件尾 #else 分支)。
#if CONFIG_FAN_TIM_PROGRAMMATIC
TIM_HandleTypeDef sPlcFanTimHandle;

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

  if(sPlcTimClockEnable(CONFIG_FAN0_TIM) == 0U){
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

  // DEF-PID-016(2026-12-26): PWM 输出通道在这里显式使能。
  // FG 捕获的 HAL_TIM_IC_Start_IT 已把 htim->State 置 BUSY, 业务侧再调 HAL_TIM_PWM_Start
  // 会被状态机挡回 HAL_ERROR(返回值被宏丢弃), CC2E 永不置位, PWM 引脚恒为无效电平,
  // 4 线风扇 PWM 恒低即满速。故不走 HAL, 直接用 CMSIS 开通道并回读自检。
  TIM_CCxChannelCmd(CONFIG_FAN0_TIM, CONFIG_FAN0_PWM_CHANNEL, TIM_CCx_ENABLE);
  __HAL_TIM_ENABLE(htim);
  if((CONFIG_FAN0_TIM->CCER & (TIM_CCER_CC1E << ((uint32_t)CONFIG_FAN0_PWM_CHANNEL & 0x1FU))) == 0UL){
    printf("WARN %s:%d fan pwm channel enable failed\n", __FILE__, __LINE__);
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

#else// !CONFIG_FAN_TIM_PROGRAMMATIC
// 板级已由 CubeMX 初始化定时器(时基/通道/引脚), 本模块不接管;
// 占空比由板级 SET_FAN0_TIM_PWM 直接写 CCR, 故这里不再倒手换算。
TIM_HandleTypeDef sPlcFanTimHandle;
uint8_t sPlcFanTimInit(void){ return 1U; }//无需程序化配置, 视为成功
void sPlcFanSetDutyPercent(uint32_t percent){ (void)percent; }
uint32_t sPlcFanPwmFreqHz(void){ return 0UL; }//时基由 CubeMX 决定, 本模块不回读猜测
uint32_t sPlcFanPwmPeriodUs(void){ return 0UL; }
uint32_t sPlcFanPwmDutyPercent(void){ return 0UL; }
#endif
