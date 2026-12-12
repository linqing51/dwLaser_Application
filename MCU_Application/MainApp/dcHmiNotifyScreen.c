//----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
//----------------------------------------------------------------------------
#include "dcHmiNotifyScreen.h"
#include "dcHmiRes.h"
#include "treatmentHmi.h"//病历 HMI 各页冷加载重发入口
// ***************************************************************************
void NotifyScreen(uint16_t screen_id){
  //页面切换完成通知(屏幕主动上报,MSG_GET_CURRENT_SCREEN): 页面加载完成后重新下发该页全部显示值,
  //修复"SetScreen 后立即大批量刷新"在页面冷加载窗口丢帧导致首次进入个别控件不显示(如待机页650指示功率文本)
  //切页安全解锁: 新页面与在途按键所在页不同(原页面被切走, 其按键无法正常复位), 强制解除互锁防止新页面永久锁死;
  //同一页面的加载通知不解锁, 避免在途动作期间被误放行
  treatmentHmiResetLockIfPageMoved(screen_id);//内部判断在途按键是否随原页面切走, 是则重置互锁
  printf("@HMI notify page=%u\r\n", (unsigned int)screen_id);//画面冷加载回传(用于确认加载时刻晚于切页帧)
  switch(screen_id){
    case GDDC_PAGE_STANDBY_DUAL_1470_635:
    case GDDC_PAGE_STANDBY_DUAL_1940_635:
    case GDDC_PAGE_STANDBY_DUAL_450_980:
    case GDDC_PAGE_STANDBY_TRI_1470_980_635:
    case GDDC_PAGE_STANDBY_TRI_1940_1470_635:{
      updateStandbyDisplay();
      break;
    }
    case GDDC_PAGE_READY:{
      updateReadyDisplay();
      break;
    }
    case GDDC_PAGE_OPTION:{
      updateOptionDisplay();
      break;
    }
    case GDDC_PAGE_INFORMATION:{
      updateInformationDisplay();
      break;
    }
    case GDDC_PAGE_DIAGNOSIS:{
      updateDiagnosis();
      break;
    }
    case GDDC_PAGE_DIAGNOSIS_RAW:{
      updateDiagnosisInfoRaw();
      break;
    }
    case GDDC_PAGE_DIAGNOSIS_CALI:{
      updateDiagnosisCali();
      break;
    }
    case GDDC_PAGE_TIME_INPUT:{
      //冷加载后重发年月日时分显示值 + 五选一锁存状态(年按下, 其余弹起);
      //timeInput 的文件级 static 状态不外露, 统一由 timeInputRefreshPageDisplay() 重发
      timeInputRefreshPageDisplay();
      break;
    }
    case GDDC_PAGE_LIST_PATIENT:{
      listTreatmentApplyListKeyMode();//冷加载后重发CREATE_NEW/OPERATOR_USB显示与使能(核对改选模式下隐藏)
      refreshListTreatmentDisplay();//冷加载后重发5个槽位的文本与三类按键显示/使能(空槽位必须隐藏, 规格第十节)
      listTreatmentUpdatePageKeys();//冷加载后按边界重发翻页键显示/使能(屏工程默认可见, 边界页必须隐藏)
      if(LD(R_ENGINEER_MODE)){//工程模式:页面加载完成立即刷新一次,不等下一个1秒节拍
        updateDebugInfo();
      }
      break;
    }
    case GDDC_PAGE_EDIT_PATIENT:{
      //患者编辑页无调试控件, 页面加载不做调试刷新; 但编号/姓名/年龄/性别两键在切页前预写会被整页重载冲掉,
      //必须在加载完成回调里按当前 treatmentLog 重发(2026-12-12 上板实测: 进入后四栏全空)
      listTreatmentEditPatientPageReload();
      break;
    }
    case GDDC_PAGE_REGISTER_PATIENT:{
      //冷加载完成后重新清空并按当前treatmentLog渲染, 杜绝上一次输入残留(与其他页面冷加载重发一致);
      //SetScreen后立即发会在冷加载窗口丢帧, 故放在本加载完成回调
      listTreatmentRenderRegisterDisplay();
      break;
    }
    case GDDC_PAGE_LIST_RECORD:{
      //先建立"全部按钮未按下"基线(确认页返回/冷加载时清掉DELETE键可能残留的按下态), 再枚举/渲染/恢复使能
      for(uint16_t btn = GDDC_PAGE_LIST_RECORD_KEY_DELETE_0;
          btn <= GDDC_PAGE_LIST_RECORD_KEY_EDIT_PATIENT; btn++){
        SetButtonValue(GDDC_PAGE_LIST_RECORD, btn, 0U);
      }
      //历史治疗记录页冷加载: 重新枚举并下发姓名行/记录槽/页码(空槽隐藏), 并恢复两键使能
      listTreatmentRecordEnumerate();
      refreshListRecordDisplay();
      listTreatmentRecordUpdatePageKeys();
      break;
    }
    case GDDC_PAGE_DELETE_RECORD:{
      //单条删除确认页文案在进入时预写, 整页重载会清掉, 加载完成后再重发(2026-12-12 同 15/17/39 一类问题)
      listTreatmentDeleteRecordPageReload();
      break;
    }
    case GDDC_PAGE_DELETE_PATIENT:{
      //删除患者确认页文案在进入时已预写, 但整页重载会把预写值清掉, 加载完成后再重发一次
      //(2026-12-12 上板实测: 原实现进入该页四行文案全空)
      listTreatmentDeletePageReload();
      break;
    }
    case GDDC_PAGE_POPUP_RECORD_SAVE:{
      //储存提示页"姓名 AR 编号"同理: 切页前预写在整页重载时丢失, 加载完成后重发
      listTreatmentSavePopupPageReload();
      break;
    }
    case GDDC_PAGE_OPERATOR_USB:{
      refreshOperatorUsbDisplay();//页面冷加载完成后再下发一次摘要与U盘状态
      break;
    }
    case GDDC_PAGE_REVIEW_TREATMENT_NEW:{
      //冷加载完成后重新清空并按当前treatmentLog渲染, 保证新患者姓名/年龄/性别空白、不残留旧控件值
      listTreatmentRefreshVerifyDisplay();
      //冷加载可能恢复切页前的按下态, 重发三键弹起兜底, 保证SAVE等键不卡按下
      listTreatmentReleaseVerifyKeys();
      //四项输入使能不再无条件恢复: 由listTreatmentRefreshVerifyDisplay按treatmentLog.id收敛
      //(新进入id==0解锁; 锁定态从放弃页RETURN回来仍锁死, 见规格5.5第5条/5.6第6条)
      break;
    }
    case GDDC_PAGE_REVIEW_TREATMENT_USER:{
      //USER页为只读: 重新渲染姓名/ID-年龄-性别/摘要与MSG
      listTreatmentRefreshVerifyDisplay();
      listTreatmentReleaseVerifyKeys();//四键弹起兜底(SAVE/DISCARD/SELECT/MANAGE)
      break;
    }
    case GDDC_PAGE_SCHEME_DETAIL:{
      //方案详情页(30)的方案名/分类/参数均在切页前预写, 整页重载会清掉, 加载完成后按当前选中方案重发
      //(2026-12-12 上板实测: 原实现进入后本页除 DETAIL0/DETAIL1 外文本全空; 重发须含 updateSchemeDetail 恢复 16 行名称/使能/可见)
      updateSchemeDetail(NVRAM0[EM_SCHEME_CLASSIFY_TMP], NVRAM0[EM_SCHEME_NUM_TMP]);
      seletcSchemeNum(NVRAM0[EM_SCHEME_CLASSIFY_TMP], NVRAM0[EM_SCHEME_NUM_TMP]);
      break;
    }
    case GDDC_PAGE_OPERATOR_USB_SAVE:
    case GDDC_PAGE_OPERATOR_USB_LOAD:{
      //USB确认页(21/22)的动态问句同样在切页前预写, 整页重载后需重发(2026-12-12 上板实测 SUMMARY_0 为空)
      listTreatmentUsbConfirmPageReload();
      break;
    }
    case GDDC_PAGE_POPUP_RENAME:{
      //改名弹窗(35)预填的当前方案名同样会被整页重载清空, 加载完成后按 EM_SCHEME_NUM_TMP 重发
      SetTextValue(GDDC_PAGE_POPUP_RENAME, GDDC_PAGE_RENAME_TEXT_NEWNAME,
                   (uint8_t*)(FDRAM1 + (NVRAM0[EM_SCHEME_NUM_TMP] * 64)));
      break;
    }
    default:break;
  }
}
