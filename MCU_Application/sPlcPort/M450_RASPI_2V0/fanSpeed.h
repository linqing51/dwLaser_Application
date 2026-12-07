#ifndef __FANSPEED_H__
#define __FANSPEED_H__
#ifdef __cplusplus
extern "C" {
#endif
/*****************************************************************************/	
#include "sPlc.h"
/*****************************************************************************/
typedef enum{
	FAN_CH0 = 0,
	FAN_CH1 = 1,
	FAN_CH2 = 2, 
	FAN_CH3 = 3,
	FAN_CH4 = 4,
	FAN_CH5 = 5,
	FAN_CH6 = 6,
	FAN_CH7 = 7,
}FAN_CHANNLE_ENMU;
/*****************************************************************************/
void setFanSpeed(FAN_CHANNLE_ENMU ch, int16_t speed);//设置风扇转速
/*****************************************************************************/
#ifdef __cplusplus
}
#endif
#endif
