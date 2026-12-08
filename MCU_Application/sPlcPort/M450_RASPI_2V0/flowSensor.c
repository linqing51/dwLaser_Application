// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "flowSensor.h"

FlowSensorTypeDef flow_sensor = {0};
static volatile uint32_t pulse_buf = 0;

/**
 * @brief 流量传感器初始化，清零计数
 */
void FlowSensor_Init(void)
{
    flow_sensor.pulse_total = 0;
    flow_sensor.pulse_period = 0;
    flow_sensor.flow_rate = 0.0f;
    flow_sensor.volume_total = 0.0f;
    pulse_buf = 0;
}

/**
 * @brief TIM12 CH2 捕获中断回调，脉冲到来调用
 * @note 在 HAL_TIM_IC_CaptureCallback 里面调用
 */
void FlowSensor_TimCaptureCallback(void)
{
    pulse_buf++;
}

/**
 * @brief 定时采样并计算流量
 * @param sample_ms 采样周期(ms)，示例100ms
 */
void FlowSensor_CalcPeriod(uint32_t sample_ms)
{
    // 关闭中断，拷贝脉冲，防止数据撕裂
    __disable_irq();
    uint32_t tmp_pulse = pulse_buf;
    pulse_buf = 0;
    __enable_irq();

    flow_sensor.pulse_period = tmp_pulse;
    flow_sensor.pulse_total += tmp_pulse;

    // 瞬时流量 L/min
    float pulse_per_min = (float)tmp_pulse * (60000.0f / sample_ms);
    flow_sensor.flow_rate = pulse_per_min / FLOW_PULSE_PER_LITER;

    // 累计体积
    flow_sensor.volume_total = (float)flow_sensor.pulse_total / FLOW_PULSE_PER_LITER;
}













//TIM_HandleTypeDef htim12;

//void MX_TIM12_Init(void)
//{
//  htim12.Instance = TIM12;
//  htim12.Init.Prescaler = 83;        // 84MHz/(83+1)=1MHz定时器计数时钟
//  htim12.Init.CounterMode = TIM_COUNTERMODE_UP;
//  htim12.Init.Period = 0xFFFF;
//  htim12.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
//  if (HAL_TIM_IC_Init(&htim12) != HAL_OK)
//  {
//    Error_Handler();
//  }

//  TIM_IC_InitTypeDef sConfigIC = {0};
//  sConfigIC.ICPolarity = TIM_INPUTCHANNELPOLARITY_RISING;  //上升沿捕获
//  sConfigIC.ICSelection = TIM_ICSELECTION_DIRECTTI;
//  sConfigIC.ICPrescaler = TIM_ICPSC_DIV1;
//  sConfigIC.ICFilter = 0;  // 滤波器0，无滤波；有干扰可设置0~15
//  if (HAL_TIM_IC_ConfigChannel(&htim12, &sConfigIC, TIM_CHANNEL_2) != HAL_OK)
//  {
//    Error_Handler();
//  }
//}















//#include "flow_sensor.h"

//extern TIM_HandleTypeDef htim12;
//extern TIM_HandleTypeDef htim6;

//// TIM6 周期中断回调：100ms触发一次，计算流量
//void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
//{
//    if(htim->Instance == TIM6)
//    {
//        FlowSensor_CalcPeriod(100);
//    }
//}

//int main(void)
//{
//    HAL_Init();
//    SystemClock_Config();
//    MX_GPIO_Init();
//    MX_TIM12_Init();
//    MX_TIM6_Init();

//    FlowSensor_Init();

//    HAL_TIM_IC_Start_IT(&htim12, TIM_CHANNEL_2);  // 启动TIM12 CH2捕获中断
//    HAL_TIM_Base_Start_IT(&htim6);                // 启动TIM6周期中断

//    while (1)
//    {
//        // flow_sensor.flow_rate    瞬时流量 L/min
//        // flow_sensor.volume_total 总流量 L
//        // 可在这里串口打印流量数据
//        HAL_Delay(50);
//    }
//}






















