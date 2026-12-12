// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "dcHmiNotifyText.h"
#include "tempCtlParam.h"//板级温控参数表: HMI 可设温度范围随板走(15.0~40.0℃ 等)
// !
// \brief  文本控件通知
// \details  当文本通过键盘更新(或调用GetControlValue)时，执行此函数
// \details  文本控件的内容以字符串形式下发到MCU，如果文本控件内容是浮点值，
// \details  则需要在此函数中将下发字符串重新转回浮点值。
// \param screen_id 画面ID
// \param control_id 控件ID
// \param str 文本控件内容
//
void NotifyText(uint16_t screen_id, uint16_t control_id, uint8_t *str){
  //文本控件回写分派
  uint16_t tmp;int32_t sValue;float fValue;
  switch(screen_id){
    case GDDC_PAGE_POPUP_RENAME:{
      switch(control_id){
        case GDDC_PAGE_RENAME_TEXT_NEWNAME:{
          //防御: 只有自定义方案名可写 FDRAM1, 内置方案分类下忽略改名回写(避免改写自定义方案N)
          if(NVRAM0[EM_SCHEME_CLASSIFY_TMP] != SCHEME_CUSTIOM){
            SSET(R_RENAME_TEXTDISPLAY_READ_DONE);
            break;
          }
          tmp = NVRAM0[EM_SCHEME_NUM_TMP];
          if(strlen((const char*)str) <= CONFIG_SCHEME_NAME_SIZE){
            strcpy((char*)&FDRAM1[tmp * 64 + FD_LASER_SCHEME_NAME], (char*)str);
            SetTextValue(GDDC_PAGE_SCHEME_DETAIL, (GDDC_PAGE_SCHEME_DETAIL_TEXT_SCHEME_0 + tmp), str);
            updateSchemeDetail(NVRAM0[EM_SCHEME_CLASSIFY_TMP], NVRAM0[EM_SCHEME_NUM_TMP]);
            SSET(R_RENAME_TEXTDISPLAY_READ_DONE);
          }
          break;
        }
        default:break;
      }
      break;
    }
    case GDDC_PAGE_DIAGNOSIS:{
      switch(control_id){
        case GDDC_PAGE_DIAGNOSIS_TEXT_SN:{
          strncpy(deviceConfig.serialNumber, (const char*)str, sizeof(deviceConfig.serialNumber));
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_YEAR:{
          sscanf((const char*)str, "%d", &sValue);
          if(sValue < 2022){
            sValue = 2022;
          }
          if(sValue > 2099){
            sValue = 2099;
          }
          deviceConfig.mfg_year = sValue;
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_MONTH:{
          sscanf((const char*)str, "%d", &sValue);
          if(sValue > 12){
            sValue = 12;
          }
          if(sValue < 1){
            sValue = 1;
          }
          deviceConfig.mfg_month = sValue;
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_DAY:{
        sscanf((const char*)str, "%d", &sValue);
          if(sValue > 31){
            sValue = 31;
          }
          if(sValue < 1){
            sValue = 1;
          }
          deviceConfig.mfg_day = sValue;
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_RED_LED_DC:{
          sscanf((const char*)str, "%d", &sValue);
          if(sValue > 100){
            sValue = 100;
          }
          if(sValue < 1){
            sValue = 1;
          }
          deviceConfig.redLedDc = sValue;
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_GREEN_LED_DC:{
          sscanf((const char*)str, "%d", &sValue);
          if(sValue > 100){
            sValue = 100;
          }
          if(sValue < 1){
            sValue = 1;
          }
          deviceConfig.greenLedDc = sValue;
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_BLUE_LED_DC:{
          sscanf((const char*)str, "%d", &sValue);
          if(sValue > 100){
            sValue = 100;
          }
          if(sValue < 1){
            sValue = 1;
          }
          deviceConfig.blueLedDc = sValue;
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_SET_AIM_GAIN:{
          sscanf((const char*)str, "%d", &sValue);
          if(sValue > 100){
            sValue = 100;
          }
          if(sValue < 1){
            sValue = 1;
          }
          deviceConfig.redAimGain = sValue;
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_FIBER_DETECT:{
          sscanf((const char*)str, "%d", &sValue);
          if(sValue > CONFIG_FIBER_DETECT_MAX){
            sValue = CONFIG_FIBER_DETECT_MAX;
          }
          if(sValue < 1){
            sValue = 1;
          }
          deviceConfig.fiberDetect = sValue;
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_DIODE_A_TEMP:{
          sscanf((const char*)str, "%d", &sValue);
          if(sValue > CONFIG_TEMP_CTL_HMI_SET_MAX10){
            sValue = CONFIG_TEMP_CTL_HMI_SET_MAX10;
          }
          if(sValue < CONFIG_TEMP_CTL_HMI_SET_MIN10){
            sValue = CONFIG_TEMP_CTL_HMI_SET_MIN10;
          }
          deviceConfig.laserDiodeA_Temp = sValue;
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_DIODE_B_TEMP:{
          sscanf((const char*)str, "%d", &sValue);
          if(sValue > CONFIG_TEMP_CTL_HMI_SET_MAX10){
            sValue = CONFIG_TEMP_CTL_HMI_SET_MAX10;
          }
          if(sValue < CONFIG_TEMP_CTL_HMI_SET_MIN10){
            sValue = CONFIG_TEMP_CTL_HMI_SET_MIN10;
          }
          deviceConfig.laserDiodeB_Temp = sValue;
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_RTC_YEAR:{
          sscanf((const char*)str, "%d", &sValue);
          RtcSetYear(sValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_RTC_MONTH:{
          sscanf((const char*)str, "%d", &sValue);
          RtcSetMonth(sValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_RTC_DAY:{
          sscanf((const char*)str, "%d", &sValue);
          RtcSetDate(sValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_RTC_HOURS:{
          sscanf((const char*)str, "%d", &sValue);
          RtcSetHours(sValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_RTC_MINUTES:{
          sscanf((const char*)str, "%d", &sValue);
          RtcSetMinutes(sValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_RTC_SECONDS:{
          sscanf((const char*)str, "%d", &sValue);
          RtcSetSeconds(sValue);
          break;
        }
        default:break;
      }
      break;
    }
    case GDDC_PAGE_DIAGNOSIS_CALI:{
      switch(control_id){
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH0:{//CH0 校准电流输入
          sscanf((const char*)str, "%d", &sValue);
          NVRAM0[EM_CALI_CUR_SET_CH0] = (int16_t)(sValue);
          printf("%s,%d,%s:set ch0 cur:%03d!\n",__FILE__, __LINE__, __func__, NVRAM0[EM_CALI_CUR_SET_CH0]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH1:{//CH1 校准电流输入
          sscanf((const char*)str, "%d", &sValue);
          NVRAM0[EM_CALI_CUR_SET_CH1] = (int16_t)(sValue);
          printf("%s,%d,%s:set ch1 cur:%03d!\n",__FILE__, __LINE__, __func__, NVRAM0[EM_CALI_CUR_SET_CH1]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH2:{//CH2 校准电流输入
          sscanf((const char*)str, "%d", &sValue);
          NVRAM0[EM_CALI_CUR_SET_CH2] = (int16_t)(sValue);
          printf("%s,%d,%s:set ch2 cur:%03d!\n",__FILE__, __LINE__, __func__, NVRAM0[EM_CALI_CUR_SET_CH2]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH3:{//CH3 校准电流输入
          sscanf((const char*)str, "%d", &sValue);
          NVRAM0[EM_CALI_CUR_SET_CH3] = (int16_t)(sValue);
          printf("%s,%d,%s:set ch3 cur:%03d!\n",__FILE__, __LINE__, __func__, NVRAM0[EM_CALI_CUR_SET_CH3]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH4:{//CH4 校准电流输入
          sscanf((const char*)str, "%d", &sValue);
          NVRAM0[EM_CALI_CUR_SET_CH4] = (int16_t)(sValue);
          printf("%s,%d,%s:set ch4 cur:%03d!\n",__FILE__, __LINE__, __func__, NVRAM0[EM_CALI_CUR_SET_CH4]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH5:{//CH5 校准电流输入
          sscanf((const char*)str, "%d", &sValue);
          NVRAM0[EM_CALI_CUR_SET_CH5] = (int16_t)(sValue);
          printf("%s,%d,%s:set ch5 cur:%03d!\n",__FILE__, __LINE__, __func__, NVRAM0[EM_CALI_CUR_SET_CH5]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH6:{//CH6 校准电流输入
          sscanf((const char*)str, "%d", &sValue);
          NVRAM0[EM_CALI_CUR_SET_CH6] = (int16_t)(sValue);
          printf("%s,%d,%s:set ch6 cur:%03d!\n",__FILE__, __LINE__, __func__, NVRAM0[EM_CALI_CUR_SET_CH6]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH7:{//CH7 校准电流输入
          sscanf((const char*)str, "%d", &sValue);
          NVRAM0[EM_CALI_CUR_SET_CH7] = (int16_t)(sValue);
          printf("%s,%d,%s:set ch7 cur:%03d!\n",__FILE__, __LINE__, __func__, NVRAM0[EM_CALI_CUR_SET_CH7]);
          break;
        }
        //CH0 校准数据输入
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P5:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[0] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[0]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[0]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P10:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[1] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[1]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[1]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P15:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[2] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[2]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[2]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P20:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[3] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[3]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[3]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P25:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[4] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[4]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[4]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P30:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[5] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[5]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[5]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P35:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[6] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[6]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[6]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P40:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[7] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[7]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[7]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P45:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[8] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[8]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[8]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P50:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[9] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[9]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[9]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P55:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[10] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[10]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[10]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P60:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[11] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[11]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[11]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P65:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[12] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[12]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[12]);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P70:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[13] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[13]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[13]);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P75:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[14] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[14]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[14]);
          break;
        }

        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P80:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[15] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[15]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[15]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P85:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[16] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[16]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[16]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P90:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[17] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[17]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[17]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P95:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[18] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[18]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[18]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P100:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr0[19] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[19]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr0[19]);
          break;
        }
        //CH1 校准数据输入
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P5:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[0] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[0]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[0]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P10:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[1] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[1]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[1]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P15:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[2] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[2]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[2]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P20:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[3] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[3]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[3]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P25:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[4] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[4]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[4]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P30:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[5] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[5]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[5]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P35:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[6] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[6]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[6]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P40:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[7] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[7]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[7]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P45:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[8] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[8]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[8]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P50:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[9] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[9]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[9]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P55:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[10] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[10]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[10]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P60:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[11] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[11]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[11]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P65:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[12] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[12]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[12]);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P70:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[13] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[13]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[13]);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P75:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[14] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[14]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[14]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P80:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[15] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[15]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[15]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P85:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[16] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[16]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[16]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P90:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[17] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[17]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[17]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P95:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[18] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[18]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[18]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P100:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr1[19] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[19]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr1[19]);
          break;
        }
        //CH2 校准数据
          case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P5:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[0] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[0]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[0]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P10:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[1] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[1]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[1]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P15:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[2] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[2]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[2]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P20:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[3] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[3]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[3]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P25:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[4] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[4]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[4]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P30:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[5] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[5]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[5]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P35:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[6] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[6]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[6]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P40:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[7] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[7]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[7]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P45:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[8] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[8]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[8]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P50:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[9] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[9]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[9]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P55:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[10] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[10]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[10]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P60:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[11] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[11]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[11]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P65:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[12] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[12]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[12]);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P70:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[13] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[13]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[13]);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P75:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[14] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[14]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[14]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P80:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[15] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[15]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[15]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P85:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[16] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[16]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[16]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P90:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[17] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[17]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[17]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P95:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[18] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[18]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[18]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P100:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr2[19] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[19]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr2[19]);
          break;
        }
        //CH3 校准数据
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P5:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[0] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch0 calibration power table[0]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[0]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P10:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[1] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch1 calibration power table[1]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[1]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P15:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[2] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch2 calibration power table[2]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[2]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P20:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[3] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch3 calibration power table[3]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[3]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P25:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[4] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[4]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[4]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P30:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[5] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[5]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[5]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P35:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[6] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[6]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[6]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P40:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[7] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[7]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[7]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P45:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[8] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch3 calibration power table[8]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[8]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P50:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[9] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch3 calibration power table[9]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[9]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P55:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[10] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch3 calibration power table[10]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[10]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P60:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[11] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch3 calibration power table[11]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[11]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P65:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[12] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch3 calibration power table[12]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[12]);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P70:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[13] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch3 calibration power table[13]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[13]);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P75:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[14] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch3 calibration power table[14]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[14]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P80:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[15] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch3 calibration power table[15]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[15]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P85:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[16] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch3 calibration power table[16]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[16]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P90:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[17] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch3 calibration power table[17]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[17]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P95:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[18] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch3 calibration power table[18]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[18]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P100:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr3[19] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch3 calibration power table[19]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr3[19]);
          break;
        }
        //CH4 校准数据
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P5:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[0] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[0]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[0]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P10:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[1] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[1]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[1]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P15:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[2] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[2]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[2]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P20:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[3] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[3]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[3]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P25:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[4] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[4]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[4]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P30:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[5] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[5]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[5]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P35:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[6] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[6]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[6]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P40:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[7] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[7]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[7]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P45:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[8] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[8]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[8]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P50:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[9] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[9]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[9]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P55:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[10] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[10]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[10]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P60:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[11] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[11]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[11]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P65:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[12] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[12]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[12]);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P70:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[13] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[13]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[13]);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P75:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[14] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[14]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[14]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P80:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[15] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[15]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[15]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P85:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[16] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[16]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[16]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P90:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[17] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[17]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[17]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P95:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[18] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[18]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[18]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P100:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr4[19] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch4 calibration power table[19]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr4[19]);
          break;
        }
        //CH5 校准数据
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P5:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[0] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[0]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[0]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P10:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[1] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[1]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[1]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P15:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[2] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[2]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[2]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P20:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[3] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[3]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[3]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P25:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[4] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[4]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[4]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P30:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[5] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[5]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[5]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P35:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[6] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[6]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[6]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P40:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[7] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[7]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[7]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P45:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[8] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[8]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[8]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P50:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[9] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[9]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[9]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P55:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[10] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[10]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[10]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P60:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[11] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[11]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[11]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P65:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[12] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[12]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[12]);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P70:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[13] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[13]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[13]);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P75:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[14] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[14]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[14]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P80:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[15] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[15]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[15]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P85:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[16] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[16]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[16]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P90:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[17] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[17]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[17]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P95:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[18] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[18]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[18]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P100:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr5[19] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch5 calibration power table[19]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr5[19]);
          break;
        }
        //CH6 校准数据
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P5:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[0] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[0]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[0]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P10:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[1] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[1]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[1]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P15:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[2] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[2]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[2]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P20:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[3] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[3]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[3]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P25:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[4] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[4]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[4]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P30:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[5] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[5]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[5]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P35:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[6] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[6]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[6]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P40:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[7] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[7]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[7]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P45:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[8] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[8]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[8]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P50:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[9] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[9]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[9]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P55:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[10] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[10]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[10]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P60:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[11] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[11]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[11]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P65:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[12] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[12]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[12]);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P70:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[13] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[13]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[13]);

        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P75:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[14] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[14]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[14]);

          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P80:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[15] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[15]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[15]);

          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P85:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[16] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[16]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[16]);

          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P90:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[17] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[17]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[17]);

          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P95:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[18] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[18]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[18]);

          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P100:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr6[19] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch6 calibration power table[19]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr6[19]);
          break;
        }
        //CH7 校准数据
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P5:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[0] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[0]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[0]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P10:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[1] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[1]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[1]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P15:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[2] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[2]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[2]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P20:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[3] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[3]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[3]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P25:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[4] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[4]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[4]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P30:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[5] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[5]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[5]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P35:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[6] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[6]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[6]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P40:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[7] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[7]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[7]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P45:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[8] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[8]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[8]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P50:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[9] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[9]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[9]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P55:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[10] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[10]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[10]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P60:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[11] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[11]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[11]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P65:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[12] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[12]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[12]);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P70:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[13] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[13]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[13]);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P75:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[14] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[14]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[14]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P80:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[15] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[15]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[15]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P85:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[16] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[16]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[16]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P90:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[17] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[17]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[17]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P95:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[18] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[18]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[18]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P100:{
          sscanf((const char*)str, "%f", &fValue);
          deviceConfig.calibrationPwr7[19] = (uint16_t)(fValue * 10.0F);
          printf("%s,%d,%s:set ch7 calibration power table[19]:%d!\n",__FILE__, __LINE__, __func__, deviceConfig.calibrationPwr7[19]);
          break;
        }
        default:break;
      }
      break;
    }


    case GDDC_PAGE_LIST_PATIENT:{//显示病历列表
      switch(control_id){
        case GDDC_PAGE_LIST_PATIENT_TEXT_SEARCH_NAME:{//查找字母输入: 实时过滤下方NAME_0-9患者姓名
          listTreatmentSetFindText((const char*)str);
          break;
        }
        default:break;
      }
      break;
    }

    case GDDC_PAGE_REVIEW_TREATMENT_NEW:
    case GDDC_PAGE_EDIT_PATIENT:
    case GDDC_PAGE_REGISTER_PATIENT:{//核对NEW页/编辑页/注册页控件编号一致(NAME=2,AGE=3), 共用文本录入处理
      switch(control_id){
        case GDDC_PAGE_EDIT_PATIENT_TEXT_NAME:{//患者姓名录入(三页NAME编号均为2: GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_NAME/GDDC_PAGE_EDIT_PATIENT_TEXT_NAME/GDDC_PAGE_REGISTER_PATIENT_TEXT_NAME)
          if(str != NULL){
            strncpy(treatmentLog.name, (const char*)str, sizeof(treatmentLog.name) - 1);
            treatmentLog.name[sizeof(treatmentLog.name) - 1] = '\0';//截断保护
          }
          break;
        }
        case GDDC_PAGE_EDIT_PATIENT_TEXT_AGE:{//患者年龄录入(三页AGE编号均为3: GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_AGE/GDDC_PAGE_EDIT_PATIENT_TEXT_AGE/GDDC_PAGE_REGISTER_PATIENT_TEXT_AGE)
          if(str != NULL){
            int value = 0;
            if(sscanf((const char*)str, "%d", &value) == 1){
              if(value < 0){
                value = 0;
              }
              if(value > 255){
                value = 255;
              }
              treatmentLog.age = (uint8_t)value;
            }
          }
          break;
        }
        default:break;
      }
      break;
    }
    default:break;
  }
}






