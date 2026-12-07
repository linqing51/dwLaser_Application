#include "sPlc.h"
#include "sPlcPort.h"
/*****************************************************************************/
void sPlcPortInit(void){
	chipDacInit();
	chipAdcInit();	
	chipInputInit();
	chipOutputInit();
	chipLaserInit();
	epromInit();
	dac8568_Init();
	pca9546_Init();
	pca9546_SelectChannel(PCA9546_CHANNEL_0);
	dac5578_Init();
	hdc1080_init();

	SET_FAN6_SPEED(10);
	SET_FAN7_SPEED(10);
	
}












