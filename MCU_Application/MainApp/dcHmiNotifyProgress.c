// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "dcHmiNotifyProgress.h"
// ***************************************************************************
void NotifyProgress(uint16_t screen_id, uint16_t control_id, uint32_t value){
  float fpwr;
  switch(screen_id){
    case GDDC_PAGE_STANDBY:{
      switch(control_id){
        case GDDC_PAGE_STANDBY_PROGRESS_SET_POWER_SEL:{
          if(value > 100){
            value = 100;
          }
          if(value <= 1){
            value = 1;
          }
          if(NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH0){
            fpwr = (float)value / 100 * CONFIG_MAX_LASER_POWER_CH0;
            if(fpwr < CONFIG_MIN_LASER_POWER_CH0){
              fpwr = CONFIG_MIN_LASER_POWER_CH0;
            }
            if(fpwr > CONFIG_MAX_LASER_POWER_CH0){
              fpwr = CONFIG_MAX_LASER_POWER_CH0;
            }
            NVRAM0[EM_LASER_POWER_CH0] = (int16_t)fpwr;
          }
          if((((CONFIG_LASER_CH_MASK) & 0x02U) != 0U) && (NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH1)){
            fpwr = (float)value / 100 * CONFIG_MAX_LASER_POWER_CH1;
            if(fpwr < CONFIG_MIN_LASER_POWER_CH1){
              fpwr = CONFIG_MIN_LASER_POWER_CH1;
            }
            if(fpwr > CONFIG_MAX_LASER_POWER_CH1){
              fpwr = CONFIG_MAX_LASER_POWER_CH1;
            }
            NVRAM0[EM_LASER_POWER_CH1] = (int16_t)fpwr;
          }
          if(NVRAM0[EM_LASER_CHANNEL_SELECT] == LASER_CHANNEL_CH2){//635
            fpwr = (float)value / 100 * CONFIG_MAX_LASER_POWER_CH2;
            if(fpwr < CONFIG_MIN_LASER_POWER_CH2){
              fpwr = CONFIG_MIN_LASER_POWER_CH2;
            }
            if(fpwr > CONFIG_MAX_LASER_POWER_CH2){
              fpwr = CONFIG_MAX_LASER_POWER_CH2;
            }
            NVRAM0[EM_LASER_POWER_CH2] = (int16_t)fpwr;
          }
          NVRAM0[EM_LASER_POWER_TOTAL] = NVRAM0[EM_LASER_POWER_CH0] + NVRAM0[EM_LASER_POWER_CH1] + NVRAM0[EM_LASER_POWER_CH2];
          updateStandbyDisplay();
          break;
        }
        case GDDC_PAGE_STANDBY_PROGRESS_SET_POWER_CH0:{
          if(value > 100){
            value = 100;
          }
          if(value <= 0){
            value = 1;
          }
          fpwr = (float)value / 100 * CONFIG_MAX_LASER_POWER_CH0 * 10.0F;
          NVRAM0[EM_LASER_AVERAGE_POWER_CH0] = (int16_t)fpwr;
          NVRAM0[EM_LASER_POWER_TOTAL] = NVRAM0[EM_LASER_POWER_CH0] + NVRAM0[EM_LASER_POWER_CH1] + NVRAM0[EM_LASER_POWER_CH2];
          updateStandbyDisplay();
          break;
        }
        case GDDC_PAGE_STANDBY_PROGRESS_SET_POWER_CH1:{
          if(value > 100){
            value = 100;
          }
          if(value <= 0){
            value = 1;
          }
          fpwr = (float)value / 100 * CONFIG_MAX_LASER_POWER_CH1 * 10.0F;
          NVRAM0[EM_LASER_AVERAGE_POWER_CH1] = (int16_t)fpwr;
          NVRAM0[EM_LASER_POWER_TOTAL] = NVRAM0[EM_LASER_POWER_CH0] + NVRAM0[EM_LASER_POWER_CH1] + NVRAM0[EM_LASER_POWER_CH2];
          updateStandbyDisplay();
          break;
        }
        case GDDC_PAGE_STANDBY_PROGRESS_SET_POWER_CH2:{
          if(value > 100){
            value = 100;
          }
          fpwr = (float)value / 100 * CONFIG_MAX_LASER_POWER_CH2 * 10.0F;
          NVRAM0[EM_LASER_AVERAGE_POWER_CH2] = (int16_t)fpwr;
          NVRAM0[EM_LASER_POWER_TOTAL] = NVRAM0[EM_LASER_POWER_CH0] + NVRAM0[EM_LASER_POWER_CH1] + NVRAM0[EM_LASER_POWER_CH2];
          updateStandbyDisplay();
          break;
        }
        case GDDC_PAGE_STANDBY_PROGRESS_SET_POWER_AIM:{
          if(value > CONFIG_MAX_LASER_POWER_RAIM){
            value = CONFIG_MAX_LASER_POWER_RAIM;
          }
          NVRAM0[DM_RAIM_BRG] = (int16_t)value;
          updateStandbyDisplay();
          break;
        }
        default:break;
      }
      break;
    }
    case GDDC_PAGE_OPTION:{
      switch(control_id){
        case GDDC_PAGE_OPTION_PROGRESS_BEEP_VOLUME:{
          if(value > CONFIG_BEEM_MAX_VOLUME){
            value = CONFIG_BEEM_MAX_VOLUME;
          }
          NVRAM0[DM_BEEM_VOLUME] = (int16_t)value;
          NVRAM0[SPREG_BEEM_VOLUME] = NVRAM0[DM_BEEM_VOLUME];
          SetTextInt32(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_TEXT_BEEP_VOLUME , NVRAM0[DM_BEEM_VOLUME], 1, 0);
          break;
        }
        case GDDC_PAGE_OPTION_PROGRESS_LCD_BRG:{
          if(value < CONFIG_LCD_MIN_DC){
            value = CONFIG_LCD_MIN_DC;
          }
          if(value > CONFIG_LCD_MAX_DC){
            value = CONFIG_LCD_MAX_DC;
          }
          NVRAM0[DM_LCD_BRG] = (int16_t)value;
          SetTextInt32(GDDC_PAGE_OPTION, GDDC_PAGE_OPTION_TEXT_LCD_BRG , NVRAM0[DM_LCD_BRG], 1, 0);
          SetBackLight(getLcdDuty(NVRAM0[DM_LCD_BRG]));
          break;
        }
        default:break;
      }
      break;
    }
  }
}




