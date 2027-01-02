// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存, 以 UTF-8 编码保存并在文件头保留本注释。
// ----------------------------------------------------------------------------
// 病历HMI交互层: 仅声明病历相关页面/弹窗的全部HMI入口, 由treatmentHmi.c实现。
// 本头文件不依赖dcHmiApp.h, 只经sPlc.h取得基础类型; 病历存储见treatment.h,
// 病历U盘CSV数据层见treatmentCsv.h。通知层与主状态机经本头调用病历HMI。
#ifndef __TREATMENTHMI_H__
#define __TREATMENTHMI_H__
#include "sPlc.h"
#ifdef __cplusplus
extern "C" {
#endif

// ***************************************************************************
// 病历列表页(GDDC_PAGE_LIST_PATIENT)
void listTreatmentSetFindText(const char *text);
void enterListTreatmentPage(void);
void updateListTreatmentDisplay(void);
void refreshListTreatmentDisplay(void);
void listTreatmentPageKey(uint8_t dir);
void listTreatmentMoveUp(void);
void listTreatmentMoveDown(void);
void listTreatmentSelect(uint8_t slot);
void listTreatmentDelete(void);
void listTreatmentDeleteStart(uint8_t slot);
void listTreatmentDeleteConfirm(void);
void listTreatmentDeleteCancel(void);
void dcHmiShowTreatmentRecord(uint16_t index, const treatmentLog_t *log);

// ***************************************************************************
// 新建/注册患者(GDDC_PAGE_REGISTER_PATIENT; 编辑页17仅用于更新既有患者, 不再承担新建)
void listTreatmentRegisterNewPatient(void);
void listTreatmentRegisterConfirm(void);
void listTreatmentRegisterCancel(void);
void listTreatmentGenderSelect(uint16_t screenId, uint8_t gender);

// ***************************************************************************
// 核对页GDDC_PAGE_REVIEW_TREATMENT_NEW(22)/_USER(23) + 丢弃页GDDC_PAGE_DISCARD_TREATMENT(24)
// NEW: 未选患者, 本页录入姓名/年龄/性别后建患者并保存记录; USER: 已选患者只读展示并归其名下追加记录
void listTreatmentVerifyAfterLaser(void);
void listTreatmentVerifySaveRecord(void);
void listTreatmentVerifySelect(void);
void listTreatmentVerifySelectCancel(void);
void listTreatmentVerifyDiscard(void);
void listTreatmentVerifyManage(void);
void listTreatmentDiscardReturn(void);
void listTreatmentDiscardCancel(void);
uint8_t listTreatmentExitReadyVerify(void);

// ***************************************************************************
// 病历记录列表(GDDC_PAGE_LIST_RECORD / GDDC_PAGE_DELETE_RECORD)
void listTreatmentRecordEnter(uint8_t slot);
void refreshListRecordDisplay(void);
void listTreatmentRecordPageKey(uint8_t dir);
void listTreatmentRecordPageUp(void);
void listTreatmentRecordPageDown(void);
void listTreatmentRecordClose(void);
void listTreatmentRecordDeleteKey(uint8_t slot);
void listTreatmentRecordDeleteStart(uint8_t slot);
void listTreatmentDeleteRecordConfirm(void);
void listTreatmentDeleteRecordCancel(void);
void listTreatmentRecordEditPatient(void);
void listTreatmentEditPatientConfirm(void);
void listTreatmentEditPatientCancel(void);
uint8_t listTreatmentIsVerifySelectMode(void);

// ***************************************************************************
// U盘导入导出页(GDDC_PAGE_OPERATOR_USB 系列)
void enterOperatorUsbPage(void);
void listTreatmentOperatorUsbBack(void);
void refreshOperatorUsbDisplay(void);
void listTreatmentSaveUsbStart(void);
void listTreatmentUsbConfirmPageReload(void);//USB确认页(21/22)冷加载重发动态问句
void listTreatmentLoadUsbStart(void);
void listTreatmentUsbConfirm(void);
void listTreatmentUsbCancel(void);
void listTreatmentUsbLoop(void);
uint8_t listTreatmentUsbBusy(void);
uint8_t treatmentHmiDebugWriteBlock(void);//CLI 破坏性写门控: 0=允许, 1=治疗/核对流程中, 2=USB导入导出中
uint8_t treatmentHmiBootUpdateBlock(void);//boot更新写门控: 0=允许, 1=页面不允许, 2=USB导入导出中, 3=未进工程模式
uint8_t listTreatmentUsbButtonAllowed(uint16_t screen_id, uint16_t control_id);

// ***************************************************************************
// 病历按键锁定/释放
uint8_t treatmentButtonLockAllowed(uint16_t screen, uint16_t control, uint8_t state);
void treatmentReleaseButton(uint16_t screen, uint16_t control);
void treatmentHmiResetLockIfPageMoved(uint16_t screen_id);

// ***************************************************************************
// 跨文件内部刷新入口: 供dcHmiApp.c的屏幕冷加载回调NotifyScreen与待机页刷新调用
void listTreatmentWriteStandbyPatientName(void);
void listTreatmentRenderRegisterDisplay(void);
void listTreatmentRefreshVerifyDisplay(void);
void listTreatmentReleaseVerifyKeys(void);
void listTreatmentGenderRefresh(uint16_t screenId);
// NEW页(22)四项输入(NAME/AGE/KEY_MALE/KEY_FEMALE)使能: 0=锁定态(患者已落盘), 1=可编辑; 冷加载兜底恢复1
void listTreatmentVerifyEnableNewInputs(uint8_t enable);
void listTreatmentRecordEnumerate(void);
void listTreatmentRecordUpdatePageKeys(void);//记录页翻页键按边界收敛"显示+使能"(首页隐藏PAGE_UP、末页隐藏PAGE_DOWN)
//列表页翻页键按边界收敛"显示+使能": 首页隐藏并禁用KEY_PAGE_UP, 末页隐藏并禁用KEY_PAGE_DOWN; 冷加载与各刷新路径重发
void listTreatmentUpdatePageKeys(void);
//病历储存弹出提示页(GDDC_PAGE_POPUP_RECORD_SAVE, 页面39)非阻塞轮询: 主循环每拍调用, 满1秒后执行被延后的导航
void listTreatmentSavePopupLoop(void);
//冷加载重发(NotifyScreen): 整页重载会冲掉切页前预写的文本, 各页加载完成回调里重发一次
void listTreatmentDeletePageReload(void);//删除患者确认页(15)
void listTreatmentSavePopupPageReload(void);//病历储存弹出页(39)
void listTreatmentEditPatientPageReload(void);//患者信息编辑页(18)
void listTreatmentDeleteRecordPageReload(void);//单条记录删除确认页(17)
//核对页按键基线延迟重发: 进入核对NEW/USER页后 100ms 节拍重发 3 次(三键弹起+性别两键), 防画面加载覆盖切页帧
void listTreatmentVerifyResendLoop(void);
//列表页CREATE_NEW/OPERATOR_USB/CLEAR_SELECT的显示与使能收敛: 核对改选模式(verifySelectMode)下隐藏+禁用, 否则恢复
void listTreatmentApplyListKeyMode(void);
//列表页"取消患者选择"键(控件30): 清空当前已选患者(待机页姓名栏立即显示未选择), 回调随后返回待机页(规格5.11第5条)
void listTreatmentClearSelectKey(void);
//治疗完成清空"当前选中患者"(回待机即未选择任何患者): 共三条路径: 核对页保存成功(5.9弹窗回待机)、放弃记录、列表页“取消患者选择”键(listTreatmentClearSelectKey, 规格5.11第2条)
void listTreatmentClearSelection(void);

#ifdef __cplusplus
}
#endif
#endif
