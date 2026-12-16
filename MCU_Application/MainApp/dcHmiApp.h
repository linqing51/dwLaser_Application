// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#ifndef __DCHMIAPP_H__
#define __DCHMIAPP_H__
// ***************************************************************************
#include "sPlc.h"
// ***************************************************************************
#include "dcHmiApp.h"
#include "preScheme.h"
#include "dcHmiLanguage.h"
#include "dcHmiNotifyButton.h"
#include "dcHmiNotifyProgress.h"
#include "dcHmiNotifyReadRTC.h"
#include "dcHmiNotifyText.h"
#include "tempCtrLoop.h"
// ***************************************************************************
#include "hmiLib.h"
#include "dcHmiRes.h"
#include "MainAppLib.h"
#include "treatmentHmi.h"//病历HMI入口(列表/编辑/核对/U盘页), 声明已从本文件迁移至此
#ifdef __cplusplus
extern "C" {
#endif

// ***************************************************************************
#define LANGUAGE_CODE_EN                   01
#define LANGUAGE_CODE_GB                   02
// ***************************************************************************
#define FSMSTEP_HIBERNATE                  0 //休眠->软关机
#define FSMSTEP_IDLE                       1 //待机
#define FSMSTEP_POWERUP                    10 //上电
//HMI初始操作
#define FSMSTEP_RESTORE_HMI                100 //HMI 恢复储存数据
#define FSMSTEP_CHECK_FAIL_DISPLAY         200 //失败自检
//密码输入状态
#define FSMSTEP_WAIT_ENTER_PASSCODE        300
#define FSMSTEP_PASSCODE_INPUT             301 //密码输入状态
#define FSMSTEP_PASSCODE_NEW0              302 //密码更改状态第一次输入
#define FSMSTEP_PASSCODE_NEW1              303 //密码更改状态第二次输入
#define FSMSTEP_TIME_INPUT                 304 //RTC电池掉电后的时间设置状态(先于密码输入)
#define FSMSTEP_TIME_INPUT_DONE            305 //时间保存成功提示停留状态(满CONFIG_TIME_INPUT_OK_HOLD_MS后回密码流程)
//STNADBY状态
#define FSMSTEP_STANDBY                    400 //等待状态
#define FSMSTEP_READY_LOAD_PARA            401 //载入参数
#define FSMSTEP_READY_LOAD_DONE            402 //载入参数完毕
#define FSMSTEP_LASER_WAIT_TRIGGER         403 //激光触发
#define FSMSTEP_LASER_EMITING              404 //激光发射中
#define FSMSTEP_READY_ERROR                405 //脚踏踩下错误

//储存病例
#define FSMSTEP_LIST_TREATMENT             450 //显示编辑导入导出EPROM储存的病历
#define FSMSTEP_EDIT_TREATMENT             460 //编辑选择的病历
//选项状态
#define FSMSTEP_OPTION                     500 //选项菜单
#define FSMSTEP_INFORMATION                600
#define FSMSTEP_SCHEME                     700 //方案菜单第页

#define FSMSTEP_DIAGNOSIS                  800 //诊断菜单
#define FSMSTEP_DIAGNOSIS_RAW              801 //诊断菜单-RAW数据
#define FSMSTEP_RENAME                     900
//关机状态
#define FSMSTEP_POWEROFF_CONFIRM           1000
//功率校准状态
#define FSMSTEP_CORRECTION                 1100 //功率校正
// ***************************************************************************
#define HMI_FLASH_DATA_VERSION             0XAABB0000
#define HMI_FLASH_DATA_ADDR                0X00000000
// ***************************************************************************
extern uint8_t hmiCmdBuffer[CMD_MAX_SIZE];//串口屏指令缓存(定义在 dcHmiApp.c, dcHmiProcessMessage.c 使用)
// ***************************************************************************
void dcHmiLoop(void);//HMI轮训程序
void dcHmiLoopInit(void);
void updateReadyDisplay(void);//刷新 READY 页显示
void updateDiagnosis(void);//刷新诊断页
void updateDiagnosisInfoRaw(void);//刷新诊断-RAW值
void updateDiagnosisCali(void);//刷新诊断-校准页静态信息
void hmiButtonRelease(uint16_t page, uint16_t ctrl);//自锁按钮复位为弹起(立即写0 + 200ms节拍重发, 防屏幕抬手锁存覆盖)
void updateDebugInfo(void);//刷新调试栏信息(Standby/Ready/List 共用同一调试串)
void timeInputRefreshPageDisplay(void);//时间设置页冷加载重发(五个字段显示值 + 五选一锁存)
void timeInputHandleKey(uint16_t control_id, uint8_t state);//RTC时间设置页按键处理(仅按下)
void timeInputRequestPage(void);//请求进入RTC时间设置页(仅开机密码阶段生效, CLI time_input 使用)
uint8_t timeInputRequestApply(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute);//提交时间值(0已排队/2忙)
int8_t timeInputApplyStatus(void);//回读提交结果(-1等待, 0非法, 1成功, 2早于构建时刻, 0x7F页面不在)
void statusLoop(void);
uint8_t statusSafeCheckDisabledCount(void);//当前处于"屏蔽"状态的安全检查项数量(0=全部生效)
bool statusFootswitchSrcLost(void);//在用脚踏源(有线插头/无线适配器)当前是否被拔出
void tempControlLoop(void);//温度风扇控制循环
void updateStandbyDisplay(void);
void standbyTouchEnable(int8_t enable);
void updatePowerDisplay(void);
void updatePosWidthDisplay(void);
void updateNegWidthDisplay(void );
void updateTimesDisplay(void);
void updateGroupOffDisplay(void);
void updateOptionDisplay(void);
void updateInformationDisplay(void);
void updateAcousticDisplay(void);
uint8_t isLegalUsbDev(USBH_HandleTypeDef *phost);
void wfswLoop(USBH_HandleTypeDef *phost);
// ***************************************************************************
void loadSelectScheme(int16_t classify, int16_t index);
void updateSchemeDetail(int16_t classify, int16_t index);
void unselectSchemeAll(void);
void seletcSchemeNum(int16_t classify, int16_t index);
void unselectSchemeNum(int16_t index);
// ***************************************************************************
void clearReleaseTimeEnergy(void);
void updateReleaseTimeEnergy(void);
// 病历HMI相关声明(列表/编辑/核对/U盘页/按键锁)已迁移至 treatmentHmi.h, 经上方#include统一引入
void updateSchemeInfo(int16_t classify, int16_t cn);
void updateWarnMsgDisplay(uint8_t id);
void returnStandbyDisplay(void);
void standbyKeyValue(uint8_t value);//设置Standby键值
void standbyKeyTouchEnable(int8_t enable);//Standby key触摸
// ***************************************************************************
void updateExtralDisplay(void);//更新额外显示
void standbyDebugInfoVisiable(int8_t enable);
void emulatorFswApplyMode(void);//按工程模式设置仿真脚踏可见性/使能(正常模式隐藏禁用并清零)
void optionKeyEnable(uint8_t enable);
// ***************************************************************************
extern void PmuPowerUp(void);//开机函数
extern void PmuPowerDown(void);//关机函数

#ifdef __cplusplus
}
#endif
#endif






