#include "tpl0501.h"
/*****************************************************************************/
void tpl0501_SPI_Write8(uint8_t dat){
    uint8_t i,j;
    TPL0501_CS_L();
    softDelayUs(1);
		j = 0x80;
    for(i = 0; i < 8; i++)
    {
        if((dat & j) == 0x00)
            TPL0501_DIN_L();
        else
            TPL0501_DIN_H();
        j = j >> 1;
        softDelayUs(1);
        TPL0501_SCK_H();
        // 通信不稳定打开延时：HAL_Delay_us(1);
        softDelayUs(1);
        TPL0501_SCK_L();
    }
    TPL0501_CS_H();
    softDelayUs(10);
}

