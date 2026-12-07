/*********************************************************************
* 功能：多通道独立TEC半导体制冷自整定PID控制器
* 输出：0~5V/0~10V模拟量DAC电压输出
* 输入：每路独立 被控温度 + 环境补偿温度
* 特性：多路并行、各自自整定、参数互不影响、免手动调参
*********************************************************************/
#include <stdint.h>
#include <string.h>
#include <math.h>

//==================== 全局系统配置 ====================
#define MAX_TEC_CH_NUM      4U          // 最大支持TEC通道数量，按需修改
#define CTRL_PERIOD_MS      150U        // 统一控制周期
#define ADC_OUT_MAX         4095U       // 12位DAC最大值
#define VOLT_OUT_MAX        5.0f        // 最大输出电压
#define TEC_MIN_OUT         0U
#define TEC_TEMP_HYSTERESIS 0.3f
#define TEC_HEAT_PROTECT    45.0f
#define AUTO_TUNE_OUT_VAL   2500U
#define ENV_COMP_COEFF      0.018f
//======================================================

// 工作模式
typedef enum
{
    TEC_MODE_STOP      = 0,
    TEC_MODE_AUTO_TUNE = 1,
    TEC_MODE_CONST_TEMP= 2
}TecWorkMode;

// 单路TEC PID控制结构体（每一路独立一份）
typedef struct
{
    // 温度设定与采集
    float target_temp;
    float box_temp;
    float env_temp;

    // 模拟量输出
    uint16_t dac_out;
    float volt_out;

    // 自整定生成PID参数（每路独立）
    float Kp;
    float Ki;
    float Kd;

    // 运算缓存
    float err;
    float last_err;
    float integral;
    float diff;
    float pid_out;

    // 自整定状态
    uint8_t tune_finish;
    uint8_t tune_step;
    uint32_t tune_cnt;
    uint32_t osc_start_cnt;
    float osc_amp;
    float osc_period;
    float critical_gain;

    // 运行模式
    TecWorkMode work_mode;
}TecPID_HandleTypeDef;

// 多路TEC控制器数组
static TecPID_HandleTypeDef h_tec_group[MAX_TEC_CH_NUM];

//==================== 硬件抽象层（统一接口，按通道区分）====================
/**
 * @brief 系统毫秒延时
 */
static void TEC_SysDelayMs(uint32_t ms)
{
    // 自行适配平台延时
}

/**
 * @brief 读取指定通道 被控腔体温度
 * @param ch:通道号 0~MAX_TEC_CH_NUM-1
 * @retval 温度℃
 */
static float TEC_GetChBoxTemp(uint8_t ch)
{
    // 按通道分别读取对应传感器
    switch(ch)
    {
        case 0: return 25.0f;
        case 1: return 25.0f;
        case 2: return 25.0f;
        case 3: return 25.0f;
        default:return 25.0f;
    }
}

/**
 * @brief 读取指定通道 环境补偿温度
 */
static float TEC_GetChEnvTemp(uint8_t ch)
{
    switch(ch)
    {
        case 0: return 25.0f;
        case 1: return 25.0f;
        case 2: return 25.0f;
        case 3: return 25.0f;
        default:return 25.0f;
    }
}

/**
 * @brief 指定通道设置模拟量DAC输出
 * @param ch:通道号
 * @param dac_val:0~ADC_OUT_MAX
 */
static void TEC_SetChAnalogOut(uint8_t ch,uint16_t dac_val)
{
    // 多路DAC/多路运放模拟输出底层驱动
    // 例：通道0输出、通道1输出分别写入硬件
}
//========================================================================

/**
 * @brief 初始化所有TEC通道
 */
void TEC_MultiCh_Init(void)
{
    for(uint8_t i=0;i<MAX_TEC_CH_NUM;i++)
    {
        memset(&h_tec_group[i],0,sizeof(TecPID_HandleTypeDef));
        h_tec_group[i].work_mode = TEC_MODE_STOP;
        h_tec_group[i].tune_finish = 0;
        h_tec_group[i].tune_step = 0;
        h_tec_group[i].Kp = 0.0f;
        h_tec_group[i].Ki = 0.0f;
        h_tec_group[i].Kd = 0.0f;
        TEC_SetChAnalogOut(i,0);
    }
}

/**
 * @brief 单独设置某一路目标温度
 * @param ch:通道号
 * @param temp:设定温度
 */
void TEC_SetChTargetTemp(uint8_t ch,float temp)
{
    if(ch >= MAX_TEC_CH_NUM) return;
    if(temp < -20.0f) temp = -20.0f;
    if(temp > 35.0f)  temp = 35.0f;

    h_tec_group[ch].target_temp = temp;
    // 修改温度重新自整定
    if(h_tec_group[ch].tune_finish)
    {
        h_tec_group[ch].tune_finish = 0;
        h_tec_group[ch].work_mode = TEC_MODE_AUTO_TUNE;
    }
}

/**
 * @brief 启动单路TEC控制
 */
void TEC_StartChCtrl(uint8_t ch)
{
    if(ch >= MAX_TEC_CH_NUM) return;
    if(h_tec_group[ch].work_mode == TEC_MODE_STOP)
    {
        h_tec_group[ch].work_mode = TEC_MODE_AUTO_TUNE;
    }
}

/**
 * @brief 停止单路TEC控制
 */
void TEC_StopChCtrl(uint8_t ch)
{
    if(ch >= MAX_TEC_CH_NUM) return;
    h_tec_group[ch].work_mode = TEC_MODE_STOP;
    TEC_SetChAnalogOut(ch,0);
    h_tec_group[ch].dac_out = 0;
}

/**
 * @brief 单路自动自整定逻辑
 */
static void TEC_SingleCh_AutoTune(uint8_t ch)
{
    TecPID_HandleTypeDef *p = &h_tec_group[ch];
    p->box_temp = TEC_GetChBoxTemp(ch);
    p->env_temp = TEC_GetChEnvTemp(ch);
    p->tune_cnt++;

    switch(p->tune_step)
    {
        case 0:
            TEC_SetChAnalogOut(ch,AUTO_TUNE_OUT_VAL);
            if(p->box_temp <= p->target_temp - 1.8f)
            {
                p->tune_step = 1;
                p->osc_start_cnt = p->tune_cnt;
            }
            break;
        case 1:
            TEC_SetChAnalogOut(ch,0);
            if(p->box_temp >= p->target_temp + 1.8f)
            {
                // 计算整定参数
                p->osc_period = (p->tune_cnt - p->osc_start_cnt) * CTRL_PERIOD_MS / 1000.0f;
                p->osc_amp = fabs(p->box_temp - p->target_temp);
                p->critical_gain = (4.0f * AUTO_TUNE_OUT_VAL) / (3.1416f * p->osc_amp);

                // TEC专用整定公式
                p->Kp = 0.55f * p->critical_gain;
                p->Ki = 1.1f * p->critical_gain / p->osc_period;
                p->Kd = 0.07f * p->critical_gain * p->osc_period;

                p->tune_finish = 1;
                p->work_mode = TEC_MODE_CONST_TEMP;
                p->tune_step = 0;
            }
            break;
    }
}

/**
 * @brief 单路TEC PID运算
 */
static void TEC_SingleCh_PID_Calc(uint8_t ch)
{
    TecPID_HandleTypeDef *p = &h_tec_group[ch];
    p->box_temp = TEC_GetChBoxTemp(ch);
    p->env_temp = TEC_GetChEnvTemp(ch);

    // 超温保护
    if(p->box_temp > TEC_HEAT_PROTECT)
    {
        p->dac_out = TEC_MIN_OUT;
        TEC_SetChAnalogOut(ch,p->dac_out);
        p->integral = 0;
        return;
    }

    // 制冷误差
    p->err = p->box_temp - p->target_temp;

    // 回差防抖
    if(fabs(p->err) < TEC_TEMP_HYSTERESIS)
    {
        p->dac_out = TEC_MIN_OUT;
        TEC_SetChAnalogOut(ch,p->dac_out);
        p->integral = 0;
        return;
    }

    // 环境温度补偿
    float env_add = (p->env_temp - 25.0f) * ENV_COMP_COEFF;
    if(env_add < 0) env_add = 0;

    // 微分项
    p->diff = p->err - p->last_err;
    p->integral += p->err;

    // 积分限幅
    if(p->integral > 800.0f)  p->integral = 800.0f;
    if(p->integral < -800.0f) p->integral = -800.0f;

    // PID计算
    p->pid_out = (1.0f + env_add) * p->Kp * p->err
               + p->Ki * p->integral
               + p->Kd * p->diff;

    p->last_err = p->err;

    // 输出限幅映射DAC
    if(p->pid_out < 0)          p->pid_out = 0;
    if(p->pid_out > ADC_OUT_MAX)p->pid_out = ADC_OUT_MAX;

    p->dac_out = (uint16_t)p->pid_out;
    p->volt_out = (float)p->dac_out / ADC_OUT_MAX * VOLT_OUT_MAX;

    TEC_SetChAnalogOut(ch,p->dac_out);
}

/**
 * @brief 多路统一主控任务
 * 固定150ms调用一次，自动轮询所有通道
 */
void TEC_MultiCh_MainTask(void)
{
    for(uint8_t ch=0;ch<MAX_TEC_CH_NUM;ch++)
    {
        switch(h_tec_group[ch].work_mode)
        {
            case TEC_MODE_STOP:
                break;
            case TEC_MODE_AUTO_TUNE:
                TEC_SingleCh_AutoTune(ch);
                break;
            case TEC_MODE_CONST_TEMP:
                TEC_SingleCh_PID_Calc(ch);
                break;
            default:break;
        }
    }
}

/**
 * @brief 获取单路当前参数（调试用）
 */
void TEC_GetChParam(uint8_t ch,float *kp,float *ki,float *kd,float *box_t,float *env_t,uint16_t *dac)
{
    if(ch >= MAX_TEC_CH_NUM) return;
    *kp = h_tec_group[ch].Kp;
    *ki = h_tec_group[ch].Ki;
    *kd = h_tec_group[ch].Kd;
    *box_t = h_tec_group[ch].box_temp;
    *env_t = h_tec_group[ch].env_temp;
    *dac = h_tec_group[ch].dac_out;
}





