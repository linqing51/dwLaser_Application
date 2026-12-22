// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "libcpu.h"
// ***************************************************************************
uint32_t UniqueId[3];//处理器序列号
// ***************************************************************************
// 软件延时的唯一实现: softDelayUs / softDelayMs(AI_RULES 第 22 章)。
 // 计时原理: DWT(Data Watchpoint and Trace)的 CYCCNT 对每个 HCLK 周期自增 1,
 // 是内核硬件周期计数, 不依赖 Flash 等待周期、指令流水线、中断开销或编译器
 // 优化等级, 误差为单个周期量级。Cortex-M3/M4/M7 均内置 CYCCNT(CMSIS 头文件
 // 用 DWT_CTRL_CYCCNTENA_Msk 表达), 因此同一份代码在 F1/F4/H7 等系列上行为一致。
 // 时钟来源用 CMSIS 的 SystemCoreClock(HAL 在时钟配置时同步维护, 等于 HCLK),
 // 只有该值为 0 时才退回 HAL_RCC_GetHCLKFreq(), 换系列只需换 HAL 头文件包含,
 // 延时算法本身不含任何系列/型号相关代码。
 // 无 DWT 的内核(Cortex-M0/M0+)自动降级为按 HCLK 折算的 NOP 循环, 只保证
 // 随主频等比缩放且"宁可略长不偏短", 精度为近似值。
#define SOFT_DELAY_CHUNK_CYCLES        0x20000000UL //单次等待上限(2^29 周期), 远小于 CYCCNT 回绕周期
#define SOFT_DELAY_FALLBACK_DIV        4U //降级分支每个循环约 4 个周期

static uint8_t s_dwtState = 0U;//0=未探测 1=可用 2=不可用

// 探测并启动 DWT 周期计数器; 返回 1 表示可用
static uint8_t softDelayDwtInit(void){
#ifdef DWT_CTRL_CYCCNTENA_Msk
  uint32_t c1, c2;
  uint32_t i;

  if(s_dwtState != 0U){
    return (uint8_t)(s_dwtState == 1U);
  }
  s_dwtState = 2U;//先按不可用处理, 下面探测成功再改成可用
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;//使能 DWT/ITM 跟踪
#if (__CORTEX_M == 7)
  DWT->LAR = 0xC5ACCE55UL;//Cortex-M7 需解锁 DWT 访问(其他内核无此寄存器)
#endif
  DWT->CYCCNT = 0U;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;//使能周期计数器
  c1 = DWT->CYCCNT;
  for(i = 0U; i < 32U; i ++){
    __NOP();
  }
  c2 = DWT->CYCCNT;
  if(c2 != c1){//计数器在动, 说明调试单元可用
    s_dwtState = 1U;
  }
  return (uint8_t)(s_dwtState == 1U);
#else
  return 0U;//该内核无 CYCCNT
#endif
}

uint8_t softDelayDwtAvailable(void){//供 CLI 自检判断当前是否走精确分支
  return softDelayDwtInit();
}

// 延时换算缓存: 每微秒周期数用 Q16 定点缓存, 主频不变就不再重算。
// 原实现每次调用都做一次 64 位除法(-O0 下约 1.3us), 100us 级短延时实测偏长 12.7%,
// 改成"主频变化时只算一次除法 + 每次一次 64 位乘法", 短延时误差压到 1% 以内。
static uint32_t s_delayHclk = 0U;
static uint32_t s_delayCycPerUsQ16 = 0U;
volatile uint32_t softDelayLastCycles = 0U;//最近一次 softDelayUs 目标周期数, 供 CLI 自检(Requested)对照实测

void softDelayUs(uint32_t us){
  uint32_t hclk;
  uint64_t cycles;

  if(us == 0U){
    return;
  }
  hclk = SystemCoreClock;//HAL 在时钟配置后同步维护, 等于 HCLK
  if(hclk == 0U){
    hclk = HAL_RCC_GetHCLKFreq();
  }
  if(hclk == 0U){
    hclk = 16000000U;//极小概率的异常值兜底(HSI 16MHz), 保证不死循环
  }
  // 目标周期数 = us*HCLK/1e6; Q16 定点缓存兼容非整数 MHz 主频, 乘法不会溢出到 64 位之外
  if(hclk != s_delayHclk){
    s_delayCycPerUsQ16 = (uint32_t)(((uint64_t)hclk << 16) / 1000000ULL);
    s_delayHclk = hclk;
  }
  cycles = ((uint64_t)us * (uint64_t)s_delayCycPerUsQ16) >> 16;
  softDelayLastCycles = (uint32_t)cycles;
  if(cycles == 0ULL){
    cycles = 1ULL;//极短延时至少等待 1 个周期
  }

  if(softDelayDwtInit() != 0U){
    // 按块等待: 每块都重新取基准, 天然兼容 CYCCNT 的 32 位回绕
    while(cycles > 0ULL){
      uint32_t chunk = (cycles > (uint64_t)SOFT_DELAY_CHUNK_CYCLES) ?
                       SOFT_DELAY_CHUNK_CYCLES : (uint32_t)cycles;
      uint32_t start = DWT->CYCCNT;

      while((uint32_t)(DWT->CYCCNT - start) < chunk){
        __NOP();
      }
      cycles -= (uint64_t)chunk;
    }
  }
  else{
    // 降级: 无 DWT 的内核或调试单元不可用; 循环体约 4 个周期, 取 cycles/4,
    // 因循环开销只多不少, 实际延时不短于请求值(宁可略长, 不可偏短)
    volatile uint32_t n = (uint32_t)(cycles / (uint64_t)SOFT_DELAY_FALLBACK_DIV);

    if(n == 0U){
      n = 1U;
    }
    while(n --){
      __NOP();
    }
  }
}

void softDelayMs(uint32_t ms){
  if(ms == 0U){
    return;
  }
  while(ms > 1000U){//分段避免 ms*1000 溢出(uint32_t 上限约 4294967 ms)
    softDelayUs(1000000U);
    ms -= 1000U;
  }
  softDelayUs(ms * 1000U);
}

void tickCheckTask(void){//TICK 检测程序
  uint32_t tick_begin, tick_end;
  tick_begin = HAL_GetTick();
  FLIP_TICK_LED;
  HAL_Delay(1000);
  tick_end = HAL_GetTick();
  FLIP_TICK_LED;
  // 计算实际间隔
  uint32_t real_ms = tick_end - tick_begin;
  // 串口打印数值
  printf("HAL TICK:%d ms\r\n", real_ms);
}

uint16_t cpuGetFlashSize(void){//获取处理器程序容量
#if defined(STM32F1xx)
  // F1容量寄存器: 互联型F105/F107(DEV_ID=0x411)在0x1FFFF7CC, 其余F1在0x1FFFF7E0
  if((DBGMCU->IDCODE & 0xFFFU) == 0x411U){
    return *(volatile uint16_t*)(0x1FFFF7CC);
  }
  return *(volatile uint16_t*)(0x1FFFF7E0);
#else
  return *(volatile uint16_t*)(0x1FFF7A22);
#endif
}

void readStm32UniqueID(void){//获取处理器唯一序列号
  UniqueId[0] = *(volatile uint32_t*)(0x1FFF7A10);
  UniqueId[1] = *(volatile uint32_t*)(0x1FFF7A14);
  UniqueId[2] = *(volatile uint32_t*)(0x1FFF7A18);
}

void SystemClock_Reset(void){//复位系统时钟
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};
  __HAL_RCC_BACKUPRESET_RELEASE();
  __HAL_RCC_BACKUPRESET_FORCE();
  __HAL_RCC_PLL_DISABLE();
  __HAL_RCC_HSI_DISABLE();
  // * Configure the main internal regulator output voltage
  __HAL_RCC_PWR_CLK_DISABLE();
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);
  // * Initializes the CPU, AHB and APB busses clocks
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_NONE;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK){
    Error_Handler();
  }
  // * Initializes the CPU, AHB and APB busses clocks
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;
  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0) != HAL_OK){
    Error_Handler();
  }
}
void resetInit(void){//复位后初始化
  HAL_DeInit();
  //复位RCC时钟
  SystemClock_Reset();
  //NVIC_SystemReset();
}

uint32_t getOriginBootloadCrc(void){//计算MCU Bootload CRC32
  // 纯软件CRC: FLASH是存储器映射的, 直接整段一次算完(不再逐字节软件累加, 也不再依赖CRC外设)
  return crc32SwBlock((const void*)BOOTLOADER_FLASH_START_ADDRESS, (uint32_t)BOOTLOADER_FLASH_SIZE);//覆盖完整64KB, 含版本/厂商尾字节
}

uint32_t getOriginAppCrc(void){//计算MCU APP CRC32
  // 纯软件CRC: 同上, 整段一次算完
  return crc32SwBlock((const void*)APPLICATION_FLASH_START_ADDRESS, (uint32_t)(APPLICATION_FLASH_END_ADDRESS - APPLICATION_FLASH_START_ADDRESS));
}




//============================================================================
// 中断屏蔽原语(AI_RULES 第 20 章第 13 条)
//  为什么分两种: 1ms 激光时基跑在 prio 0, 任何 __disable_irq()/PRIMASK 段都会把它推迟,
//  脉冲边沿跟着漂; 而业务里要保护的绝大多数是"任务与 HMI/USB 中断共享的数据",
//  只需要屏蔽 prio>=5 即可 —— 用 BASEPRI 就不会误伤激光/sPLC/ADC。
//  SPLC_IRQ_LOW_MASK = configMAX_SYSCALL_INTERRUPT_PRIORITY(5) << (8 - __NVIC_PRIO_BITS(4))
//============================================================================
#define SPLC_IRQ_LOW_MASK              (0x50U)

uint32_t sPlcIrqLockAll(void){//屏蔽全部可屏蔽中断(含 prio0 激光时基), 返回原 PRIMASK
  uint32_t primask = __get_PRIMASK();
  __disable_irq();
  return primask;
}

void sPlcIrqUnlockAll(uint32_t state){//恢复调用前的 PRIMASK(不得直接写0, 会破坏外层嵌套)
  __set_PRIMASK(state);
}

uint32_t sPlcIrqLockLow(void){//只屏蔽 prio>=5(HMI/USB/CLI), prio0..4 照常抢占; 返回原 BASEPRI
  uint32_t basepri = __get_BASEPRI();
  if((basepri == 0U) || (basepri > SPLC_IRQ_LOW_MASK)){
    __set_BASEPRI(SPLC_IRQ_LOW_MASK);
  }
  return basepri;
}

void sPlcIrqUnlockLow(uint32_t state){//恢复调用前的 BASEPRI
  __set_BASEPRI(state);
}
