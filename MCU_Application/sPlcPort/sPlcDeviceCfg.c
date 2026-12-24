// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcDeviceCfg.c - 设备配置与功率校准表的 EPROM 存取(板级无关)
// 职责: 上电载入配置与 CRC 校验/缺省填充、写回配置、按通道保存功率校准表; 配置区地址与 CRC 位置来自 CONFIG_EPROM_*
#include "sPlc.h"
#include "usbh_core.h"
#include "MainAppLib.h"//pwrCalTableCheck: 功率表落盘前整表校验
// 出厂标定默认值 BOARD_CAL_*(config/<板>/AppConfig.h 引入 BoardCalib.h);
// 其它板型没有 BoardCalib.h 时不定义 BOARD_CAL_PRESENT, 空片播种逻辑不参与编译。

#define OFFSET_OF(type, member)  ((uint32_t)&(((type *)0)->member))
extern deviceConfig_t deviceConfig;

// 编译期守卫: 配置区 CRC 按 sizeof/4 个字计算, 结构体大小必须是 4 的整倍数,
// 否则末尾不足一个字的字段不会被 CRC 覆盖(改 deviceConfig_t 时若失配, 这里直接编译报错)
typedef char deviceCfgSizeMustBeWordAligned[(sizeof(deviceConfig_t) % 4U == 0U) ? 1 : -1];

// *
 // @brief 通用结构体成员偏移量计算函数
 // @param type_size  结构体总大小（用 sizeof(结构体) 传入）
 // @param member_ptr 结构体成员的地址
 // @return 成员相对于结构体起始地址的偏移量
 //
size_t get_offset(size_t type_size, void *member_ptr) {
    // 利用 0 地址结构体指针计算偏移
    return (size_t)member_ptr;
}

// 本通道声明上限(0.1 W), 用于与功率表末点做一致性核对
static uint16_t prvPwrMaxOf(uint8_t ch){
  switch(ch){
    case 1U: return (uint16_t)CONFIG_MAX_LASER_POWER_CH1;
    case 2U: return (uint16_t)CONFIG_MAX_LASER_POWER_CH2;
    case 3U: return (uint16_t)CONFIG_MAX_LASER_POWER_CH3;
    case 4U: return (uint16_t)CONFIG_MAX_LASER_POWER_CH4;
    case 5U: return (uint16_t)CONFIG_MAX_LASER_POWER_CH5;
    case 6U: return (uint16_t)CONFIG_MAX_LASER_POWER_CH6;
    case 7U: return (uint16_t)CONFIG_MAX_LASER_POWER_CH7;
    default: return (uint16_t)CONFIG_MAX_LASER_POWER_CH0;
  }
}

// 在用通道(有物理 DAC 的通道)功率表自检: 表 INVALID 时 fitLaserToCode() 一律返回 0 码,
// 现场表现是"这台机该通道怎么都不出光", 很容易被当硬件故障排查。
// 表来源优先级: 逐台 EPROM 标定 > 本文件各板 #if 里的出厂默认表 > 占位表 [i]=i(必 INVALID)。
// 功率计暂不支持与电脑通信(只能手工抄录), 功率表无法走 BOARD_CAL_* 烘焙, 故此处只做告警、不改配置。
static void prvPwrTableWarn(uint8_t ch, const uint16_t *pTab, uint16_t dacMaxBit){
  uint8_t bad = 0U;

  if(dacMaxBit == 0xFFFFU){//该通道没有物理 DAC, 表不参与出光, 不必告警
    return;
  }
  if(((CONFIG_LASER_CH_MASK >> ch) & 0x01U) == 0U){//本固件变体不含该通道(单路配置的 CH1)
    printf("%s,%d,%s:CH%u not present in firmware variant %s (CONFIG_LASER_CH_MASK=0x%02X), channel driver kept disabled\n",
           __FILE__, __LINE__, __func__, (unsigned)ch, CONFIG_VARIANT_NAME, (unsigned)CONFIG_LASER_CH_MASK);
    return;
  }
  if(pwrCalTableCheck(pTab, &bad) == 0U){
    printf("%s,%d,%s:CH%u power table NOT calibrated (first bad point %u), laser on this channel blocked; run 'cal pwr ch %u' or fill+SAVE on the HMI calibration page\n",
           __FILE__, __LINE__, __func__, (unsigned)ch, (unsigned)((uint16_t)bad + 1U), (unsigned)ch);
    return;
  }
  {//表能反查, 但末点(满码实测功率)必须覆盖本通道声明上限, 否则上限之上会一路给满码(超量)
    uint16_t pmax = prvPwrMaxOf(ch);
    uint16_t top = pTab[(sizeof(deviceConfig.calibrationPwr0) / sizeof(uint16_t)) - 1U];

    if((pmax != 0U) && (top < pmax)){
      printf("%s,%d,%s:CH%u power table ends at %u.%uW but channel is declared up to %u.%uW, range above %u.%uW is uncalibrated, laser on this channel blocked; run 'cal pwr ch %u'\n",
             __FILE__, __LINE__, __func__, (unsigned)ch,
             (unsigned)(top / 10U), (unsigned)(top % 10U),
             (unsigned)(pmax / 10U), (unsigned)(pmax % 10U),
             (unsigned)(top / 10U), (unsigned)(top % 10U), (unsigned)ch);
    }
  }
}

static void prvPwrTableSelfCheck(void){
  prvPwrTableWarn(0U, deviceConfig.calibrationPwr0, CONFIG_DAC_MAXBIT_CH0);
  prvPwrTableWarn(1U, deviceConfig.calibrationPwr1, CONFIG_DAC_MAXBIT_CH1);
  prvPwrTableWarn(2U, deviceConfig.calibrationPwr2, CONFIG_DAC_MAXBIT_CH2);
  prvPwrTableWarn(3U, deviceConfig.calibrationPwr3, CONFIG_DAC_MAXBIT_CH3);
  prvPwrTableWarn(4U, deviceConfig.calibrationPwr4, CONFIG_DAC_MAXBIT_CH4);
  prvPwrTableWarn(5U, deviceConfig.calibrationPwr5, CONFIG_DAC_MAXBIT_CH5);
  prvPwrTableWarn(6U, deviceConfig.calibrationPwr6, CONFIG_DAC_MAXBIT_CH6);
  prvPwrTableWarn(7U, deviceConfig.calibrationPwr7, CONFIG_DAC_MAXBIT_CH7);
}

void loadDeviceConfig(void){//从EPROM载入配置文件
  uint32_t crc32_eprom_cfg, crc32_cfg, i;
  epromRead(CONFIG_EPROM_CONFIG_START, (uint8_t*)&deviceConfig, sizeof(deviceConfig));//从EPROM载入设备配置
  epromReadDword(CONFIG_EPROM_CFG_CRC, &crc32_eprom_cfg);
  crc32_cfg = sPlcCrc32Calc((uint32_t *)&deviceConfig, (sizeof(deviceConfig) / 4));
  if(crc32_eprom_cfg != crc32_cfg){//校验码错误使用默认配置
    printf("%s,%d,%s:load device config crc fail!!!\n",__FILE__, __LINE__, __func__);
    printf("%s,%d,%s:using default device config!\n",__FILE__, __LINE__, __func__);

#if defined(MODLE_JL_FC_1470_15W_200_22_1S)
    deviceConfig.calibrationPwr0[0] = 1;
    deviceConfig.calibrationPwr0[1] = 8;
    deviceConfig.calibrationPwr0[2] = 18;
    deviceConfig.calibrationPwr0[3] = 28;
    deviceConfig.calibrationPwr0[4] = 37;
    deviceConfig.calibrationPwr0[5] = 47;
    deviceConfig.calibrationPwr0[6] = 57;
    deviceConfig.calibrationPwr0[7] = 67;
    deviceConfig.calibrationPwr0[8] = 76;
    deviceConfig.calibrationPwr0[9] = 86;
    deviceConfig.calibrationPwr0[10] = 96;
    deviceConfig.calibrationPwr0[11] = 105;
    deviceConfig.calibrationPwr0[12] = 114;
    deviceConfig.calibrationPwr0[13] = 123;
    deviceConfig.calibrationPwr0[14] = 132;
    deviceConfig.calibrationPwr0[15] = 141;
    deviceConfig.calibrationPwr0[16] = 151;
    deviceConfig.calibrationPwr0[17] = 160;
    deviceConfig.calibrationPwr0[18] = 167;
    deviceConfig.calibrationPwr0[19] = 169;

    // CH1(980 nm, CONFIG_MAX_LASER_POWER_CH1=300 即 30.0 W): 本板没有出厂实测表, 显式清 0。
    // 2026-12-16 曾按 0xA1 分支(通道1940/15 W)抄过一张末点 15.0 W 的表, 但 980 通道的波长、
    // 管芯、L-I 斜率都不同, 且末点低于声明上限时 15.0..30.0 W 会一路给满码(设 20 W 实际出满码),
    // 属超量输出。故此处不填表: 自检判 INVALID → 该通道封锁, 必须 'cal pwr ch 1' 或用校准页
    // 实测 20 点后 SAVE 才能出光(与 DEF-PWR-003 的"未标定不出光"一致)。
    for(i = 0;i <= 19;i ++){//清空其他波长
      deviceConfig.calibrationPwr1[i] = 0;
      deviceConfig.calibrationPwr2[i] = i;
      deviceConfig.calibrationPwr3[i] = i;
      deviceConfig.calibrationPwr4[i] = i;
      deviceConfig.calibrationPwr5[i] = i;
      deviceConfig.calibrationPwr6[i] = i;
      deviceConfig.calibrationPwr7[i] = i;
    }
    deviceConfig.redLaserDecay = 63;//0.63
#endif

#if defined(MODLE_JL_FC_980_1470_30W_200_22_1B)
    deviceConfig.calibrationPwr0[0] = 1;
    deviceConfig.calibrationPwr0[1] = 8;
    deviceConfig.calibrationPwr0[2] = 18;
    deviceConfig.calibrationPwr0[3] = 28;
    deviceConfig.calibrationPwr0[4] = 37;
    deviceConfig.calibrationPwr0[5] = 47;
    deviceConfig.calibrationPwr0[6] = 57;
    deviceConfig.calibrationPwr0[7] = 67;
    deviceConfig.calibrationPwr0[8] = 76;
    deviceConfig.calibrationPwr0[9] = 86;
    deviceConfig.calibrationPwr0[10] = 96;
    deviceConfig.calibrationPwr0[11] = 105;
    deviceConfig.calibrationPwr0[12] = 114;
    deviceConfig.calibrationPwr0[13] = 123;
    deviceConfig.calibrationPwr0[14] = 132;
    deviceConfig.calibrationPwr0[15] = 141;
    deviceConfig.calibrationPwr0[16] = 151;
    deviceConfig.calibrationPwr0[17] = 160;
    deviceConfig.calibrationPwr0[18] = 167;
    deviceConfig.calibrationPwr0[19] = 169;

    //980
    deviceConfig.calibrationPwr1[0] = 9;
    deviceConfig.calibrationPwr1[1] = 15;
    deviceConfig.calibrationPwr1[2] = 22;
    deviceConfig.calibrationPwr1[3] = 28;
    deviceConfig.calibrationPwr1[4] = 38;
    deviceConfig.calibrationPwr1[5] = 48;
    deviceConfig.calibrationPwr1[6] = 58;
    deviceConfig.calibrationPwr1[7] = 68;
    deviceConfig.calibrationPwr1[8] = 77;
    deviceConfig.calibrationPwr1[9] = 87;
    deviceConfig.calibrationPwr1[10] = 96;
    deviceConfig.calibrationPwr1[11] = 105;
    deviceConfig.calibrationPwr1[12] = 113;
    deviceConfig.calibrationPwr1[13] = 120;
    deviceConfig.calibrationPwr1[14] = 126;
    deviceConfig.calibrationPwr1[15] = 133;
    deviceConfig.calibrationPwr1[16] = 138;
    deviceConfig.calibrationPwr1[17] = 144;
    deviceConfig.calibrationPwr1[18] = 149;
    deviceConfig.calibrationPwr1[19] = 153;

    for(i = 0;i <= 19;i ++){//清空其他波长
      deviceConfig.calibrationPwr2[i] = i;
      deviceConfig.calibrationPwr3[i] = i;
      deviceConfig.calibrationPwr4[i] = i;
      deviceConfig.calibrationPwr5[i] = i;
      deviceConfig.calibrationPwr6[i] = i;
      deviceConfig.calibrationPwr7[i] = i;
    }
    deviceConfig.redLaserDecay = 63;//0.63
#endif

#if defined(MODLE_M1470_640_10_15_02_D200_22_G5W_PK)//1470 V1
    deviceConfig.calibrationPwr0[0] = 1;
    deviceConfig.calibrationPwr0[1] = 8;
    deviceConfig.calibrationPwr0[2] = 18;
    deviceConfig.calibrationPwr0[3] = 28;
    deviceConfig.calibrationPwr0[4] = 37;
    deviceConfig.calibrationPwr0[5] = 47;
    deviceConfig.calibrationPwr0[6] = 57;
    deviceConfig.calibrationPwr0[7] = 67;
    deviceConfig.calibrationPwr0[8] = 76;
    deviceConfig.calibrationPwr0[9] = 86;
    deviceConfig.calibrationPwr0[10] = 96;
    deviceConfig.calibrationPwr0[11] = 105;
    deviceConfig.calibrationPwr0[12] = 114;
    deviceConfig.calibrationPwr0[13] = 123;
    deviceConfig.calibrationPwr0[14] = 132;
    deviceConfig.calibrationPwr0[15] = 141;
    deviceConfig.calibrationPwr0[16] = 151;
    deviceConfig.calibrationPwr0[17] = 160;
    deviceConfig.calibrationPwr0[18] = 167;
    deviceConfig.calibrationPwr0[19] = 169;

    for(i = 0;i <= 19;i ++){//清空其他波长
      deviceConfig.calibrationPwr1[i] = i;
      deviceConfig.calibrationPwr2[i] = i;
      deviceConfig.calibrationPwr3[i] = i;
      deviceConfig.calibrationPwr4[i] = i;
      deviceConfig.calibrationPwr5[i] = i;
      deviceConfig.calibrationPwr6[i] = i;
      deviceConfig.calibrationPwr7[i] = i;
    }
    deviceConfig.redLaserDecay = 100;
#endif

#if defined(MODLE_M1470_980_640_10_15_35_05_D200_22_G5W_PK) //1470-980 V1
    //1470nm
    deviceConfig.calibrationPwr0[0] = 6;
    deviceConfig.calibrationPwr0[1] = 11;
    deviceConfig.calibrationPwr0[2] = 16;
    deviceConfig.calibrationPwr0[3] = 21;
    deviceConfig.calibrationPwr0[4] = 29;
    deviceConfig.calibrationPwr0[5] = 36;
    deviceConfig.calibrationPwr0[6] = 44;
    deviceConfig.calibrationPwr0[7] = 52;
    deviceConfig.calibrationPwr0[8] = 60;
    deviceConfig.calibrationPwr0[9] = 68;
    deviceConfig.calibrationPwr0[10] = 77;
    deviceConfig.calibrationPwr0[11] = 85;
    deviceConfig.calibrationPwr0[12] = 92;
    deviceConfig.calibrationPwr0[13] = 99;
    deviceConfig.calibrationPwr0[14] = 106;
    deviceConfig.calibrationPwr0[15] = 113;
    deviceConfig.calibrationPwr0[16] = 119;
    deviceConfig.calibrationPwr0[17] = 125;
    deviceConfig.calibrationPwr0[18] = 138;
    deviceConfig.calibrationPwr0[19] = 150;
    //980nm(0xA2 变体出厂表, 末点 15.0 W; 若 980 额定改成 30 W 必须用 cal pwr 重测整表)
    deviceConfig.calibrationPwr1[0] = 9;
    deviceConfig.calibrationPwr1[1] = 15;
    deviceConfig.calibrationPwr1[2] = 21;
    deviceConfig.calibrationPwr1[3] = 27;
    deviceConfig.calibrationPwr1[4] = 36;
    deviceConfig.calibrationPwr1[5] = 45;
    deviceConfig.calibrationPwr1[6] = 54;
    deviceConfig.calibrationPwr1[7] = 62;
    deviceConfig.calibrationPwr1[8] = 71;
    deviceConfig.calibrationPwr1[9] = 79;
    deviceConfig.calibrationPwr1[10] = 88;
    deviceConfig.calibrationPwr1[11] = 96;
    deviceConfig.calibrationPwr1[12] = 104;
    deviceConfig.calibrationPwr1[13] = 112;
    deviceConfig.calibrationPwr1[14] = 120;
    deviceConfig.calibrationPwr1[15] = 127;
    deviceConfig.calibrationPwr1[16] = 134;
    deviceConfig.calibrationPwr1[17] = 140;
    deviceConfig.calibrationPwr1[18] = 145;
    deviceConfig.calibrationPwr1[19] = 150;

    for(i = 0;i <= 19;i ++){//清空其他波长
      //deviceConfig.calibrationPwr1[i] = i;
      deviceConfig.calibrationPwr2[i] = i;
      deviceConfig.calibrationPwr3[i] = i;
      deviceConfig.calibrationPwr4[i] = i;
      deviceConfig.calibrationPwr5[i] = i;
      deviceConfig.calibrationPwr6[i] = i;
      deviceConfig.calibrationPwr7[i] = i;
    }
    deviceConfig.redLaserDecay = 100;
#endif

#if defined(MODLE_M1470_980_640_10_15_15_02_D200_22_G5W_PK)//1470-980-650 V2
    //1470
    deviceConfig.calibrationPwr0[0] = 9;
    deviceConfig.calibrationPwr0[1] = 19;
    deviceConfig.calibrationPwr0[2] = 22;
    deviceConfig.calibrationPwr0[3] = 28;
    deviceConfig.calibrationPwr0[4] = 38;
    deviceConfig.calibrationPwr0[5] = 48;
    deviceConfig.calibrationPwr0[6] = 58;
    deviceConfig.calibrationPwr0[7] = 68;
    deviceConfig.calibrationPwr0[8] = 77;
    deviceConfig.calibrationPwr0[9] = 87;
    deviceConfig.calibrationPwr0[10] = 96;
    deviceConfig.calibrationPwr0[11] = 105;
    deviceConfig.calibrationPwr0[12] = 113;
    deviceConfig.calibrationPwr0[13] = 120;
    deviceConfig.calibrationPwr0[14] = 127;
    deviceConfig.calibrationPwr0[15] = 133;
    deviceConfig.calibrationPwr0[16] = 139;
    deviceConfig.calibrationPwr0[17] = 144;
    deviceConfig.calibrationPwr0[18] = 148;
    deviceConfig.calibrationPwr0[19] = 153;
    //980
    deviceConfig.calibrationPwr1[0] = 9;
    deviceConfig.calibrationPwr1[1] = 15;
    deviceConfig.calibrationPwr1[2] = 22;
    deviceConfig.calibrationPwr1[3] = 28;
    deviceConfig.calibrationPwr1[4] = 38;
    deviceConfig.calibrationPwr1[5] = 48;
    deviceConfig.calibrationPwr1[6] = 58;
    deviceConfig.calibrationPwr1[7] = 68;
    deviceConfig.calibrationPwr1[8] = 77;
    deviceConfig.calibrationPwr1[9] = 87;
    deviceConfig.calibrationPwr1[10] =96;
    deviceConfig.calibrationPwr1[11] = 105;
    deviceConfig.calibrationPwr1[12] = 113;
    deviceConfig.calibrationPwr1[13] = 120;
    deviceConfig.calibrationPwr1[14] = 126;
    deviceConfig.calibrationPwr1[15] = 133;
    deviceConfig.calibrationPwr1[16] = 139;
    deviceConfig.calibrationPwr1[17] = 144;
    deviceConfig.calibrationPwr1[18] = 149;
    deviceConfig.calibrationPwr1[19] = 153;

    for(i = 0;i <= 19;i ++){//清空其他波长
      //deviceConfig.calibrationPwr1[i] = i;
      deviceConfig.calibrationPwr2[i] = i;
      deviceConfig.calibrationPwr3[i] = i;
      deviceConfig.calibrationPwr4[i] = i;
      deviceConfig.calibrationPwr5[i] = i;
      deviceConfig.calibrationPwr6[i] = i;
      deviceConfig.calibrationPwr7[i] = i;
    }
    deviceConfig.redLaserDecay = 100;
#endif

#if defined(MODLE_M1470_980_640_10_15_35_05_D200_22_G5W_PK)
    //1470
    deviceConfig.calibrationPwr0[0] = 9;
    deviceConfig.calibrationPwr0[1] = 15;
    deviceConfig.calibrationPwr0[2] = 21;
    deviceConfig.calibrationPwr0[3] = 28;
    deviceConfig.calibrationPwr0[4] = 38;
    deviceConfig.calibrationPwr0[5] = 48;
    deviceConfig.calibrationPwr0[6] = 58;
    deviceConfig.calibrationPwr0[7] = 68;
    deviceConfig.calibrationPwr0[8] = 77;
    deviceConfig.calibrationPwr0[9] = 87;
    deviceConfig.calibrationPwr0[10] = 96;
    deviceConfig.calibrationPwr0[11] = 105;
    deviceConfig.calibrationPwr0[12] = 113;
    deviceConfig.calibrationPwr0[13] = 120;
    deviceConfig.calibrationPwr0[14] = 127;
    deviceConfig.calibrationPwr0[15] = 133;
    deviceConfig.calibrationPwr0[16] = 139;
    deviceConfig.calibrationPwr0[17] = 144;
    deviceConfig.calibrationPwr0[18] = 149;
    deviceConfig.calibrationPwr0[19] = 153;

    //980
    deviceConfig.calibrationPwr1[0] = 9;
    deviceConfig.calibrationPwr1[1] = 15;
    deviceConfig.calibrationPwr1[2] = 22;
    deviceConfig.calibrationPwr1[3] = 28;
    deviceConfig.calibrationPwr1[4] = 38;
    deviceConfig.calibrationPwr1[5] = 48;
    deviceConfig.calibrationPwr1[6] = 58;
    deviceConfig.calibrationPwr1[7] = 68;
    deviceConfig.calibrationPwr1[8] = 77;
    deviceConfig.calibrationPwr1[9] = 87;
    deviceConfig.calibrationPwr1[10] = 96;
    deviceConfig.calibrationPwr1[11] = 105;
    deviceConfig.calibrationPwr1[12] = 113;
    deviceConfig.calibrationPwr1[13] = 120;
    deviceConfig.calibrationPwr1[14] = 126;
    deviceConfig.calibrationPwr1[15] = 133;
    deviceConfig.calibrationPwr1[16] = 138;
    deviceConfig.calibrationPwr1[17] = 144;
    deviceConfig.calibrationPwr1[18] = 149;
    deviceConfig.calibrationPwr1[19] = 153;

    for(i = 0;i <= 19;i ++){//清空其他波长
      //deviceConfig.calibrationPwr1[i] = i;
      deviceConfig.calibrationPwr2[i] = i;
      deviceConfig.calibrationPwr3[i] = i;
      deviceConfig.calibrationPwr4[i] = i;
      deviceConfig.calibrationPwr5[i] = i;
      deviceConfig.calibrationPwr6[i] = i;
      deviceConfig.calibrationPwr7[i] = i;
    }
    deviceConfig.redLaserDecay = 100;
#endif

#if defined(MODLE_M12_1920_10_400S)
    deviceConfig.calibrationPwr0[0] = 6;
    deviceConfig.calibrationPwr0[1] = 11;
    deviceConfig.calibrationPwr0[2] = 16;
    deviceConfig.calibrationPwr0[3] = 20;
    deviceConfig.calibrationPwr0[4] = 26;
    deviceConfig.calibrationPwr0[5] = 32;
    deviceConfig.calibrationPwr0[6] = 39;
    deviceConfig.calibrationPwr0[7] = 45;
    deviceConfig.calibrationPwr0[8] = 51;
    deviceConfig.calibrationPwr0[9] = 56;
    deviceConfig.calibrationPwr0[10] = 61;
    deviceConfig.calibrationPwr0[11] = 66;
    deviceConfig.calibrationPwr0[12] = 69;
    deviceConfig.calibrationPwr0[13] = 72;
    deviceConfig.calibrationPwr0[14] = 76;
    deviceConfig.calibrationPwr0[15] = 81;
    deviceConfig.calibrationPwr0[16] = 84;
    deviceConfig.calibrationPwr0[17] = 87;
    deviceConfig.calibrationPwr0[18] = 94;
    deviceConfig.calibrationPwr0[19] = 100;

    for(i = 0;i <= 19;i ++){//清空其他波长
      deviceConfig.calibrationPwr1[i] = i;
      deviceConfig.calibrationPwr2[i] = i;
      deviceConfig.calibrationPwr3[i] = i;
      deviceConfig.calibrationPwr4[i] = i;
      deviceConfig.calibrationPwr5[i] = i;
      deviceConfig.calibrationPwr6[i] = i;
      deviceConfig.calibrationPwr7[i] = i;
    }
    deviceConfig.redLaserDecay = 100;
#endif

#if defined(MODLE_M1470_640_10_30_05_D200_22_G9_PK)
    //1470-CH0
    deviceConfig.calibrationPwr0[0] = 0;
    deviceConfig.calibrationPwr0[1] = 5;
    deviceConfig.calibrationPwr0[2] = 14;
    deviceConfig.calibrationPwr0[3] = 24;
    deviceConfig.calibrationPwr0[4] = 33;
    deviceConfig.calibrationPwr0[5] = 42;
    deviceConfig.calibrationPwr0[6] = 52;
    deviceConfig.calibrationPwr0[7] = 61;
    deviceConfig.calibrationPwr0[8] = 69;
    deviceConfig.calibrationPwr0[9] = 79;
    deviceConfig.calibrationPwr0[10] = 88;
    deviceConfig.calibrationPwr0[11] = 97;
    deviceConfig.calibrationPwr0[12] = 106;
    deviceConfig.calibrationPwr0[13] = 114;
    deviceConfig.calibrationPwr0[14] = 123;
    deviceConfig.calibrationPwr0[15] = 132;
    deviceConfig.calibrationPwr0[16] = 141;
    deviceConfig.calibrationPwr0[17] = 150;
    deviceConfig.calibrationPwr0[18] = 154;
    deviceConfig.calibrationPwr0[19] = 156;

    //1470-CH1
    deviceConfig.calibrationPwr1[0] = 0;
    deviceConfig.calibrationPwr1[1] = 2;
    deviceConfig.calibrationPwr1[2] = 11;
    deviceConfig.calibrationPwr1[3] = 21;
    deviceConfig.calibrationPwr1[4] = 30;
    deviceConfig.calibrationPwr1[5] = 40;
    deviceConfig.calibrationPwr1[6] = 50;
    deviceConfig.calibrationPwr1[7] = 58;
    deviceConfig.calibrationPwr1[8] = 66;
    deviceConfig.calibrationPwr1[9] = 76;
    deviceConfig.calibrationPwr1[10] = 85;
    deviceConfig.calibrationPwr1[11] = 95;
    deviceConfig.calibrationPwr1[12] = 103;
    deviceConfig.calibrationPwr1[13] = 113;
    deviceConfig.calibrationPwr1[14] = 120;
    deviceConfig.calibrationPwr1[15] = 129;
    deviceConfig.calibrationPwr1[16] = 136;
    deviceConfig.calibrationPwr1[17] = 145;
    deviceConfig.calibrationPwr1[18] = 147;
    deviceConfig.calibrationPwr1[19] = 150;

    for(i = 0;i <= 19;i ++){//清空其他波长
      deviceConfig.calibrationPwr2[i] = i;
      deviceConfig.calibrationPwr3[i] = i;
      deviceConfig.calibrationPwr4[i] = i;
      deviceConfig.calibrationPwr5[i] = i;
      deviceConfig.calibrationPwr6[i] = i;
      deviceConfig.calibrationPwr7[i] = i;
    }
    deviceConfig.redLaserDecay = 100;
#endif

#if defined(MODLE_M450_980_200_60_D275_22_VI1_GP)
    //CH0-1470
    deviceConfig.calibrationPwr0[0] = 25;
    deviceConfig.calibrationPwr0[1] = 50;
    deviceConfig.calibrationPwr0[2] = 75;
    deviceConfig.calibrationPwr0[3] = 100;
    deviceConfig.calibrationPwr0[4] = 125;
    deviceConfig.calibrationPwr0[5] = 150;
    deviceConfig.calibrationPwr0[6] = 175;
    deviceConfig.calibrationPwr0[7] = 200;
    deviceConfig.calibrationPwr0[8] = 225;
    deviceConfig.calibrationPwr0[9] = 250;
    deviceConfig.calibrationPwr0[10] = 275;
    deviceConfig.calibrationPwr0[11] = 300;
    deviceConfig.calibrationPwr0[12] = 325;
    deviceConfig.calibrationPwr0[13] = 350;
    deviceConfig.calibrationPwr0[14] = 375;
    deviceConfig.calibrationPwr0[15] = 400;
    deviceConfig.calibrationPwr0[16] = 425;
    deviceConfig.calibrationPwr0[17] = 450;
    deviceConfig.calibrationPwr0[18] = 470;
    deviceConfig.calibrationPwr0[19] = 500;
    //CH1-1470
    deviceConfig.calibrationPwr1[0] = 25;
    deviceConfig.calibrationPwr1[1] = 50;
    deviceConfig.calibrationPwr1[2] = 75;
    deviceConfig.calibrationPwr1[3] = 100;
    deviceConfig.calibrationPwr1[4] = 125;
    deviceConfig.calibrationPwr1[5] = 150;
    deviceConfig.calibrationPwr1[6] = 175;
    deviceConfig.calibrationPwr1[7] = 200;
    deviceConfig.calibrationPwr1[8] = 225;
    deviceConfig.calibrationPwr1[9] = 250;
    deviceConfig.calibrationPwr1[10] = 275;
    deviceConfig.calibrationPwr1[11] = 300;
    deviceConfig.calibrationPwr1[12] = 325;
    deviceConfig.calibrationPwr1[13] = 350;
    deviceConfig.calibrationPwr1[14] = 375;
    deviceConfig.calibrationPwr1[15] = 400;
    deviceConfig.calibrationPwr1[16] = 425;
    deviceConfig.calibrationPwr1[17] = 450;
    deviceConfig.calibrationPwr1[18] = 470;
    deviceConfig.calibrationPwr1[19] = 500;
    //CH2-1470
    deviceConfig.calibrationPwr2[0] = 25;
    deviceConfig.calibrationPwr2[1] = 50;
    deviceConfig.calibrationPwr2[2] = 75;
    deviceConfig.calibrationPwr2[3] = 100;
    deviceConfig.calibrationPwr2[4] = 125;
    deviceConfig.calibrationPwr2[5] = 150;
    deviceConfig.calibrationPwr2[6] = 175;
    deviceConfig.calibrationPwr2[7] = 200;
    deviceConfig.calibrationPwr2[8] = 225;
    deviceConfig.calibrationPwr2[9] = 250;
    deviceConfig.calibrationPwr2[10] = 275;
    deviceConfig.calibrationPwr2[11] = 300;
    deviceConfig.calibrationPwr2[12] = 325;
    deviceConfig.calibrationPwr2[13] = 350;
    deviceConfig.calibrationPwr2[14] = 375;
    deviceConfig.calibrationPwr2[15] = 400;
    deviceConfig.calibrationPwr2[16] = 425;
    deviceConfig.calibrationPwr2[17] = 450;
    deviceConfig.calibrationPwr2[18] = 470;
    deviceConfig.calibrationPwr2[19] = 500;
    //CH3-1470
    deviceConfig.calibrationPwr3[0] = 25;
    deviceConfig.calibrationPwr3[1] = 50;
    deviceConfig.calibrationPwr3[2] = 75;
    deviceConfig.calibrationPwr3[3] = 100;
    deviceConfig.calibrationPwr3[4] = 125;
    deviceConfig.calibrationPwr3[5] = 150;
    deviceConfig.calibrationPwr3[6] = 175;
    deviceConfig.calibrationPwr3[7] = 200;
    deviceConfig.calibrationPwr3[8] = 225;
    deviceConfig.calibrationPwr3[9] = 250;
    deviceConfig.calibrationPwr3[10] = 275;
    deviceConfig.calibrationPwr3[11] = 300;
    deviceConfig.calibrationPwr3[12] = 325;
    deviceConfig.calibrationPwr3[13] = 350;
    deviceConfig.calibrationPwr3[14] = 375;
    deviceConfig.calibrationPwr3[15] = 400;
    deviceConfig.calibrationPwr3[16] = 425;
    deviceConfig.calibrationPwr3[17] = 450;
    deviceConfig.calibrationPwr3[18] = 470;
    deviceConfig.calibrationPwr3[19] = 500;
    //CH4-980
    deviceConfig.calibrationPwr4[0] = 25;
    deviceConfig.calibrationPwr4[1] = 50;
    deviceConfig.calibrationPwr4[2] = 75;
    deviceConfig.calibrationPwr4[3] = 100;
    deviceConfig.calibrationPwr4[4] = 125;
    deviceConfig.calibrationPwr4[5] = 150;
    deviceConfig.calibrationPwr4[6] = 175;
    deviceConfig.calibrationPwr4[7] = 200;
    deviceConfig.calibrationPwr4[8] = 225;
    deviceConfig.calibrationPwr4[9] = 250;
    deviceConfig.calibrationPwr4[10] = 275;
    deviceConfig.calibrationPwr4[11] = 300;
    deviceConfig.calibrationPwr4[12] = 325;
    deviceConfig.calibrationPwr4[13] = 350;
    deviceConfig.calibrationPwr4[14] = 375;
    deviceConfig.calibrationPwr4[15] = 400;
    deviceConfig.calibrationPwr4[16] = 425;
    deviceConfig.calibrationPwr4[17] = 450;
    deviceConfig.calibrationPwr4[18] = 470;
    deviceConfig.calibrationPwr4[19] = 500;

    for(i = 0;i <= 19;i ++){//清空其他波长
      //deviceConfig.calibrationPwr1[i] = i;
      //deviceConfig.calibrationPwr2[i] = i;
      //deviceConfig.calibrationPwr3[i] = i;
      //deviceConfig.calibrationPwr4[i] = i;
      deviceConfig.calibrationPwr5[i] = i;
      deviceConfig.calibrationPwr6[i] = i;
      deviceConfig.calibrationPwr7[i] = i;
    }
    deviceConfig.redLaserDecay = 100;
#endif

    deviceConfig.fiberDetect = CONFIG_FIBER_PD_THRESHOLD;
    deviceConfig.mfg_year = 2026;
    deviceConfig.mfg_month = 04;
    deviceConfig.mfg_day = 06;

    sprintf(deviceConfig.serialNumber, "XXXX-XXXX");
    deviceConfig.greenLedDc = CONFIG_GREEN_LED_DEFAULT_DC;
    deviceConfig.redLedDc = CONFIG_RED_LED_DEFAULT_DC;
    deviceConfig.blueLedDc = CONFIG_BLUE_LED_DEFAULT_DC;
    deviceConfig.redAimGain = CONFIG_LASER_RAIM_GAIN;
    deviceConfig.redAimOffset = CONFIG_LASER_RAIM_OFFSET;
    deviceConfig.greenAimGain = CONFIG_LASER_GAIM_GAIN;
    deviceConfig.greenAimOffset = CONFIG_LASER_GAIM_OFFSET;
    deviceConfig.fiberDetect = CONFIG_FIBER_PD_THRESHOLD;
#if defined(LYPE_MCU_1V0_20260106)
    deviceConfig.normalOpenInterLock = 0;//默认常开联锁
#else
    deviceConfig.normalOpenInterLock = 1;//默认常开联锁
#endif
    deviceConfig.laserDiodeA_Temp = CONFIG_LASER_A_DIODE_SET_TEMP;
    deviceConfig.laserDiodeB_Temp = CONFIG_LASER_B_DIODE_SET_TEMP;
    // 风扇转速标定: 默认无效, 闭环回退编译期 CONFIG_FAN0_RPM_MIN/MAX; fan_cal run 成功后写入
    deviceConfig.fan0CalMagic = 0U;
    deviceConfig.fan0StartDuty = 0U;
    deviceConfig.fan0MinRunDuty = 0U;
    deviceConfig.fan0RpmStart = 0U;
    deviceConfig.fan0RpmMax = 0U;
    // 激光热管理: 先给预设参数(未标定), therm_cal laser 成功后才写实测值并置 magic
    deviceConfig.thermCalMagic = 0U;
#if CONFIG_THERM_CTL_ENABLE
    deviceConfig.thermMinDuty = CONFIG_THERM_MIN_DUTY;
#else
    deviceConfig.thermMinDuty = 0U;
#endif
    deviceConfig.thermCalTecPct = 0U;
    deviceConfig.thermCalLaserDac = 0U;
    deviceConfig.thermCalDiodeTempK10 = 0;
    deviceConfig.thermCalFlags = 0U;
    // NN-PID 自动整定(therm_cal tune 成功后才置 magic): 未整定时按板级默认值生效
    deviceConfig.thermPidMagic = 0U;
#if CONFIG_USING_NN_PID == 1
    deviceConfig.thermPidKMilli = CONFIG_TEMP_CTL_K_MILLI;
    deviceConfig.thermPidEta1Milli = CONFIG_TEMP_CTL_ETA1_MILLI;
    deviceConfig.thermPidEta2Milli = CONFIG_TEMP_CTL_ETA2_MILLI;
    deviceConfig.thermPidEta3Milli = CONFIG_TEMP_CTL_ETA3_MILLI;
    deviceConfig.thermPidDeadbandMilli = CONFIG_TEMP_CTL_DEADBAND_MILLI;
#else
    deviceConfig.thermPidKMilli = 0U;
    deviceConfig.thermPidEta1Milli = 0U;
    deviceConfig.thermPidEta2Milli = 0U;
    deviceConfig.thermPidEta3Milli = 0U;
    deviceConfig.thermPidDeadbandMilli = 0U;
#endif
    deviceConfig.thermReserved0 = 0U;
#if defined(BOARD_CAL_PRESENT) && (BOARD_CAL_PRESENT == 1)
    // 出厂标定(BoardCalib.h, 由 CLI cal 的宏块烘焙): 空片/整片清除时按此播种并置 magic,
    // 让"烧完即已标定"; 逐台 EPROM 标定仍优先, 现场 cal clear 后回落到下面的板级预设。
    deviceConfig.fan0CalMagic = (BOARD_CAL_FAN_VALID != 0) ? (uint16_t)DEVICE_CFG_FAN_CAL_MAGIC : 0U;
    deviceConfig.fan0StartDuty = (uint8_t)BOARD_CAL_FAN_START;
    deviceConfig.fan0MinRunDuty = (uint8_t)BOARD_CAL_FAN_RUN;
    deviceConfig.fan0RpmStart = (uint16_t)BOARD_CAL_FAN_RPM_START;
    deviceConfig.fan0RpmMax = (uint16_t)BOARD_CAL_FAN_RPM_MAX;
    deviceConfig.thermCalMagic = (BOARD_CAL_THERM_VALID != 0) ? (uint16_t)DEVICE_CFG_THERM_CAL_MAGIC : 0U;
    deviceConfig.thermMinDuty = (uint8_t)BOARD_CAL_THERM_MIN_DUTY;
    deviceConfig.thermCalTecPct = (uint8_t)BOARD_CAL_THERM_TEC_PCT;
    deviceConfig.thermCalLaserDac = (uint16_t)BOARD_CAL_THERM_DAC;
    deviceConfig.thermCalDiodeTempK10 = (int16_t)BOARD_CAL_THERM_DIODE_K10;
    deviceConfig.thermCalFlags = (uint16_t)BOARD_CAL_THERM_FLAGS;
    deviceConfig.thermPidMagic = (BOARD_CAL_PID_VALID != 0) ? (uint16_t)DEVICE_CFG_THERM_PID_MAGIC : 0U;
    deviceConfig.thermPidKMilli = (uint16_t)BOARD_CAL_PID_K;
    deviceConfig.thermPidEta1Milli = (uint16_t)BOARD_CAL_PID_ETA1;
    deviceConfig.thermPidEta2Milli = (uint16_t)BOARD_CAL_PID_ETA2;
    deviceConfig.thermPidEta3Milli = (uint16_t)BOARD_CAL_PID_ETA3;
    deviceConfig.thermPidDeadbandMilli = (uint16_t)BOARD_CAL_PID_DEADBAND;
#endif
    saveDeviceConfig();
  }
  else{
    printf("%s,%d,%s:load device config done...\n",__FILE__, __LINE__, __func__);
  }
  prvPwrTableSelfCheck();//在用通道功率表自检(缺表就明确报出来, 见函数注释)
}
void saveDeviceConfig(void){//将配置写入EPROM
  uint32_t crc32_cfg;
  epromWrite(CONFIG_EPROM_CONFIG_START, (uint8_t*)&deviceConfig, sizeof(deviceConfig));//写入EPROM
  crc32_cfg = sPlcCrc32Calc((uint32_t *)&deviceConfig, (sizeof(deviceConfig) / 4));
  epromWriteDword(CONFIG_EPROM_CFG_CRC, &crc32_cfg);//写入校验值
  printf("%s,%d,%s:save device config to eprom done...(CFG CRC:0x%08X)\n",__FILE__, __LINE__, __func__, crc32_cfg);
}
void saveCalibrationTable(uint8_t channel){//储存选定通道的功率校准表
  uint32_t crc32_cfg;
  uint8_t *memberAddr = NULL;//成员地址
  uint8_t *structAddr;//结构体地址
  uint32_t writeSize = 0U, epromWriteAddr;
  const uint16_t *pTab = NULL;//同通道的表首地址(落盘前校验用)
  uint8_t badIdx = 0U;
  structAddr = (uint8_t*)&deviceConfig;
  switch(channel){
    case LASER_DAC_CHANNEL_CH0:{
      memberAddr = (uint8_t*)deviceConfig.calibrationPwr0;
      writeSize = sizeof(deviceConfig.calibrationPwr0);
      pTab = deviceConfig.calibrationPwr0;
      break;
    }
    case LASER_DAC_CHANNEL_CH1:{
      memberAddr = (uint8_t*)deviceConfig.calibrationPwr1;
      writeSize = sizeof(deviceConfig.calibrationPwr1);
      pTab = deviceConfig.calibrationPwr1;
      break;
    }
    case LASER_DAC_CHANNEL_CH2:{
      memberAddr = (uint8_t*)deviceConfig.calibrationPwr2;
      writeSize = sizeof(deviceConfig.calibrationPwr2);
      pTab = deviceConfig.calibrationPwr2;
      break;
    }
    case LASER_DAC_CHANNEL_CH3:{
      memberAddr = (uint8_t*)deviceConfig.calibrationPwr3;
      writeSize = sizeof(deviceConfig.calibrationPwr3);
      pTab = deviceConfig.calibrationPwr3;
      break;
    }
    case LASER_DAC_CHANNEL_CH4:{
      memberAddr = (uint8_t*)deviceConfig.calibrationPwr4;
      writeSize = sizeof(deviceConfig.calibrationPwr4);
      pTab = deviceConfig.calibrationPwr4;
      break;
    }
    case LASER_DAC_CHANNEL_CH5:{
      memberAddr = (uint8_t*)deviceConfig.calibrationPwr5;
      writeSize = sizeof(deviceConfig.calibrationPwr5);
      pTab = deviceConfig.calibrationPwr5;
      break;
    }
    case LASER_DAC_CHANNEL_CH6:{
      memberAddr = (uint8_t*)deviceConfig.calibrationPwr6;
      writeSize = sizeof(deviceConfig.calibrationPwr6);
      pTab = deviceConfig.calibrationPwr6;
      break;
    }
    case LASER_DAC_CHANNEL_CH7:{
      memberAddr = (uint8_t*)deviceConfig.calibrationPwr7;
      writeSize = sizeof(deviceConfig.calibrationPwr7);
      pTab = deviceConfig.calibrationPwr7;
      break;
    }
    default:break;
  }
  if((memberAddr == NULL) || (pTab == NULL) || (writeSize == 0U)){//非法通道: 不能拿未初始化的指针去写 EPROM
    printf("%s,%d,%s:invalid channel:0x%02X, nothing written\n",__FILE__, __LINE__, __func__, channel);
    return;
  }
  // 落盘前整表校验: 表不严格递增(首点 0 / 有回落点)时拒绝写 EPROM。
  // 原实现直接写, 错值一旦落盘, 该通道反查返回 0 -> 整通道失去出光能力, 现场只能重标定。
  if(pwrCalTableCheck(pTab, &badIdx) == 0U){
    printf("%s,%d,%s:refuse save ch:0x%02X power table invalid at point %u, eprom untouched\n",
           __FILE__, __LINE__, __func__, channel, (unsigned)badIdx);
    return;
  }
  // 偏移必须"成员地址 - 结构体起始地址"; 原实现写反(起始 - 成员)得到负偏移, 表会被写到
  // 配置区之前的错误地址, 而 CFG CRC 仍按内存结构体计算 -> 下次上电 CRC 失败回落默认配置(标定丢失)
  epromWriteAddr = CONFIG_EPROM_CONFIG_START + (uint32_t)(memberAddr - structAddr);//计算EPROM
  epromWrite(epromWriteAddr, memberAddr, writeSize);//写入EPROM
  crc32_cfg = sPlcCrc32Calc((uint32_t *)&deviceConfig, (sizeof(deviceConfig) / 4));
  epromWriteDword(CONFIG_EPROM_CFG_CRC, &crc32_cfg);//写入校验值
  printf("%s,%d,%s:save laser channle:%d calibration table to eprom done @0x%08X (CRC:0x%08X)\n",
         __FILE__, __LINE__, __func__, channel, (unsigned)epromWriteAddr, crc32_cfg);
}
