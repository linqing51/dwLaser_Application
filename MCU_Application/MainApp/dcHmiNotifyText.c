// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "dcHmiNotifyText.h"
#include "tempCtlParam.h"//板级温控参数表: HMI 可设温度范围随板走(15.0~40.0℃ 等)
// ***************************************************************************
// 校准页功率表(8 通道 x 20 点)逐点写入口。
// 与 cal pwr 向导同一口径: 只允许写入后整表仍严格递增(0<p[0]<p[1]<...<p[19]),
// 超量程/跳填/破坏单调一律拒绝并保留原值 —— 一个错值不能再把整张表写成 INVALID
// (INVALID 表反查直接返回 0, 等于该通道失去出光能力, 且诊断页/落盘都不可恢复)。
static uint16_t *prvHmiPwrTab(uint8_t ch){
  switch(ch){
    case 0U: return deviceConfig.calibrationPwr0;
    case 1U: return deviceConfig.calibrationPwr1;
    case 2U: return deviceConfig.calibrationPwr2;
    case 3U: return deviceConfig.calibrationPwr3;
    case 4U: return deviceConfig.calibrationPwr4;
    case 5U: return deviceConfig.calibrationPwr5;
    case 6U: return deviceConfig.calibrationPwr6;
    case 7U: return deviceConfig.calibrationPwr7;
    default: return NULL;
  }
}

// 把该点当前生效值回写到屏幕输入框: 被拒绝时屏幕必须立刻跳回原值
// (否则屏上仍停在用户刚输入的错误值, 要退出本页再进才被 updateDiagnosisCali 刷回, 2026-12-16 上板)
static void prvHmiPwrPointShow(uint8_t ch, uint8_t idx, uint16_t p10){
  char dispBuf[12];

  memset(dispBuf, 0x0, sizeof(dispBuf));
  sprintf(dispBuf, "%4.1f", p10 / 10.0F);
  SetTextValue(GDDC_PAGE_DIAGNOSIS_CALI,
               (uint16_t)(GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P5 + ((uint16_t)ch * 20U) + (uint16_t)idx),
               (uint8_t *)dispBuf);
}

static void prvHmiPwrPointSet(uint8_t ch, uint8_t idx, float value){
  uint16_t *tab;
  uint16_t p10;
  uint8_t rc;

  tab = prvHmiPwrTab(ch);
  if((tab == NULL) || (idx >= 20U)){
    return;
  }
  if((value < 0.0F) || ((value * 10.0F) > (float)CONFIG_PWR_CAL_PMAX_10)){
    printf("%s,%d,%s:reject ch%u power[%u]=%.1f W (out of 0..%u.%u W), keep %u\n",
           __FILE__, __LINE__, __func__, (unsigned)ch, (unsigned)idx, (double)value,
           (unsigned)(CONFIG_PWR_CAL_PMAX_10 / 10), (unsigned)(CONFIG_PWR_CAL_PMAX_10 % 10),
           (unsigned)tab[idx]);
    prvHmiPwrPointShow(ch, idx, tab[idx]);//屏幕跳回原值
    return;
  }
  p10 = (uint16_t)((value * 10.0F) + 0.5F);
  rc = pwrCalPointSet(tab, idx, p10);
  if(rc != 0U){
    printf("%s,%d,%s:reject ch%u power[%u]=%u.%u W (breaks strict increase, prev=%u next=%u), keep %u\n",
           __FILE__, __LINE__, __func__, (unsigned)ch, (unsigned)idx,
           (unsigned)(p10 / 10U), (unsigned)(p10 % 10U),
           (unsigned)tab[(idx > 0U) ? (idx - 1U) : 0U],
           (unsigned)tab[(idx < 19U) ? (idx + 1U) : 19U], (unsigned)tab[idx]);
    prvHmiPwrPointShow(ch, idx, tab[idx]);//屏幕跳回原值
    return;
  }
  printf("%s,%d,%s:set ch%u calibration power table[%u]=%u.%u W\n",
         __FILE__, __LINE__, __func__, (unsigned)ch, (unsigned)idx,
         (unsigned)(p10 / 10U), (unsigned)(p10 % 10U));
  prvHmiPwrPointShow(ch, idx, tab[idx]);//按落表值规范化显示(如输 2.80 -> 2.8)
}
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
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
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
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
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
        if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
          break;
        }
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
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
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
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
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
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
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
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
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
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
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
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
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
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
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
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          RtcSetYear(sValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_RTC_MONTH:{
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          RtcSetMonth(sValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_RTC_DAY:{
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          RtcSetDate(sValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_RTC_HOURS:{
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          RtcSetHours(sValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_RTC_MINUTES:{
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          RtcSetMinutes(sValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_TEXT_RTC_SECONDS:{
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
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
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          NVRAM0[EM_CALI_CUR_SET_CH0] = (int16_t)(sValue);
          printf("%s,%d,%s:set ch0 cur:%03d!\n",__FILE__, __LINE__, __func__, NVRAM0[EM_CALI_CUR_SET_CH0]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH1:{//CH1 校准电流输入
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          NVRAM0[EM_CALI_CUR_SET_CH1] = (int16_t)(sValue);
          printf("%s,%d,%s:set ch1 cur:%03d!\n",__FILE__, __LINE__, __func__, NVRAM0[EM_CALI_CUR_SET_CH1]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH2:{//CH2 校准电流输入
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          NVRAM0[EM_CALI_CUR_SET_CH2] = (int16_t)(sValue);
          printf("%s,%d,%s:set ch2 cur:%03d!\n",__FILE__, __LINE__, __func__, NVRAM0[EM_CALI_CUR_SET_CH2]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH3:{//CH3 校准电流输入
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          NVRAM0[EM_CALI_CUR_SET_CH3] = (int16_t)(sValue);
          printf("%s,%d,%s:set ch3 cur:%03d!\n",__FILE__, __LINE__, __func__, NVRAM0[EM_CALI_CUR_SET_CH3]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH4:{//CH4 校准电流输入
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          NVRAM0[EM_CALI_CUR_SET_CH4] = (int16_t)(sValue);
          printf("%s,%d,%s:set ch4 cur:%03d!\n",__FILE__, __LINE__, __func__, NVRAM0[EM_CALI_CUR_SET_CH4]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH5:{//CH5 校准电流输入
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          NVRAM0[EM_CALI_CUR_SET_CH5] = (int16_t)(sValue);
          printf("%s,%d,%s:set ch5 cur:%03d!\n",__FILE__, __LINE__, __func__, NVRAM0[EM_CALI_CUR_SET_CH5]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH6:{//CH6 校准电流输入
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          NVRAM0[EM_CALI_CUR_SET_CH6] = (int16_t)(sValue);
          printf("%s,%d,%s:set ch6 cur:%03d!\n",__FILE__, __LINE__, __func__, NVRAM0[EM_CALI_CUR_SET_CH6]);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_CSET_CH7:{//CH7 校准电流输入
          if(sscanf((const char*)str, "%d", &sValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          NVRAM0[EM_CALI_CUR_SET_CH7] = (int16_t)(sValue);
          printf("%s,%d,%s:set ch7 cur:%03d!\n",__FILE__, __LINE__, __func__, NVRAM0[EM_CALI_CUR_SET_CH7]);
          break;
        }
        //CH0 校准数据输入
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P5:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 0U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P10:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 1U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P15:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 2U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P20:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 3U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P25:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 4U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P30:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 5U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P35:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 6U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P40:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 7U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P45:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 8U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P50:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 9U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P55:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 10U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P60:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 11U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P65:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 12U, fValue);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P70:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 13U, fValue);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P75:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 14U, fValue);
          break;
        }

        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P80:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 15U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P85:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 16U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P90:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 17U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P95:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 18U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_0P100:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(0U, 19U, fValue);
          break;
        }
        //CH1 校准数据输入
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P5:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 0U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P10:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 1U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P15:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 2U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P20:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 3U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P25:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 4U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P30:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 5U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P35:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 6U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P40:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 7U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P45:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 8U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P50:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 9U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P55:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 10U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P60:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 11U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P65:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 12U, fValue);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P70:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 13U, fValue);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P75:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 14U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P80:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 15U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P85:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 16U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P90:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 17U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P95:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 18U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_1P100:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(1U, 19U, fValue);
          break;
        }
        //CH2 校准数据
          case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P5:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 0U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P10:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 1U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P15:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 2U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P20:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 3U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P25:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 4U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P30:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 5U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P35:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 6U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P40:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 7U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P45:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 8U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P50:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 9U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P55:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 10U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P60:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 11U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P65:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 12U, fValue);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P70:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 13U, fValue);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P75:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 14U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P80:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 15U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P85:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 16U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P90:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 17U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P95:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 18U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_2P100:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(2U, 19U, fValue);
          break;
        }
        //CH3 校准数据
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P5:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 0U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P10:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 1U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P15:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 2U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P20:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 3U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P25:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 4U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P30:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 5U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P35:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 6U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P40:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 7U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P45:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 8U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P50:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 9U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P55:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 10U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P60:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 11U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P65:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 12U, fValue);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P70:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 13U, fValue);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P75:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 14U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P80:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 15U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P85:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 16U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P90:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 17U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P95:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 18U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_3P100:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(3U, 19U, fValue);
          break;
        }
        //CH4 校准数据
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P5:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 0U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P10:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 1U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P15:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 2U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P20:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 3U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P25:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 4U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P30:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 5U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P35:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 6U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P40:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 7U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P45:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 8U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P50:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 9U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P55:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 10U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P60:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 11U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P65:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 12U, fValue);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P70:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 13U, fValue);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P75:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 14U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P80:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 15U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P85:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 16U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P90:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 17U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P95:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 18U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_4P100:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(4U, 19U, fValue);
          break;
        }
        //CH5 校准数据
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P5:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 0U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P10:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 1U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P15:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 2U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P20:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 3U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P25:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 4U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P30:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 5U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P35:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 6U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P40:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 7U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P45:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 8U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P50:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 9U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P55:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 10U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P60:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 11U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P65:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 12U, fValue);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P70:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 13U, fValue);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P75:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 14U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P80:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 15U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P85:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 16U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P90:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 17U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P95:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 18U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_5P100:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(5U, 19U, fValue);
          break;
        }
        //CH6 校准数据
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P5:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 0U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P10:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 1U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P15:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 2U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P20:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 3U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P25:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 4U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P30:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 5U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P35:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 6U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P40:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 7U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P45:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 8U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P50:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 9U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P55:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 10U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P60:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 11U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P65:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 12U, fValue);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P70:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 13U, fValue);

        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P75:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 14U, fValue);

          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P80:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 15U, fValue);

          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P85:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 16U, fValue);

          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P90:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 17U, fValue);

          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P95:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 18U, fValue);

          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_6P100:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(6U, 19U, fValue);
          break;
        }
        //CH7 校准数据
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P5:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 0U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P10:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 1U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P15:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 2U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P20:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 3U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P25:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 4U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P30:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 5U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P35:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 6U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P40:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 7U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P45:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 8U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P50:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 9U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P55:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 10U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P60:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 11U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P65:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 12U, fValue);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P70:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 13U, fValue);
        break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P75:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 14U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P80:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 15U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P85:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 16U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P90:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 17U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P95:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 18U, fValue);
          break;
        }
        case GDDC_PAGE_DIAGNOSIS_CALI_TEXT_7P100:{
          if(sscanf((const char*)str, "%f", &fValue) != 1){//非法输入: 不写入配置, 停留在本页
            break;
          }
          prvHmiPwrPointSet(7U, 19U, fValue);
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






