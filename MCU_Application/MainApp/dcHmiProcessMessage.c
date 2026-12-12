//----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
//----------------------------------------------------------------------------
#include "dcHmiProcessMessage.h"
#include "dcHmiNotifyScreen.h"
#include "dcHmiNotifySlider.h"
#include "dcHmiNotifyMeter.h"
#include "dcHmiNotifyMenu.h"
#include "dcHmiNotifySelector.h"
#include "dcHmiNotifyTimer.h"
#include "dcHmiNotifyReadFlash.h"
#include "dcHmiNotifyWriteFlash.h"
#include "dcHmiNotifyButton.h"
#include "dcHmiNotifyText.h"
#include "dcHmiNotifyProgress.h"
#include "dcHmiNotifyReadRTC.h"
// ***************************************************************************
//消息处理流程
//msg 待处理消息
//size 消息长度
void ProcessMessage( PCTRL_MSG msg, uint16_t size ){
  uint8_t cmd_type = msg->cmd_type;                                                     //指令类型
  uint8_t ctrl_msg = msg->ctrl_msg;                                                     //消息的类型
  uint8_t control_type = msg->control_type;                                             //控件类型
  uint16_t screen_id = PTR2U16(&msg->screen_id);                                        //画面ID
  uint16_t control_id = PTR2U16(&msg->control_id);                                      //控件ID
  uint32_t value = PTR2U32(msg->param);                                                 //数值
  switch(cmd_type){
    case NOTIFY_TOUCH_PRESS:{//触摸屏按下(瞬变按钮由控件通知驱动, 无需处理)
      break;
    }
    case NOTIFY_TOUCH_RELEASE:{//触摸屏松开(瞬变按钮由控件通知驱动, 无需处理)
      break;
    }
    case NOTIFY_WRITE_FLASH_OK:{//写FLASH成功
      NotifyWriteFlash(1);
      break;
    }
    case NOTIFY_WRITE_FLASH_FAILD:{//写FLASH失败
      NotifyWriteFlash(0);
      break;
    }
    case NOTIFY_READ_FLASH_OK:{//读取FLASH成功
      NotifyReadFlash(1, hmiCmdBuffer + 2, size - 6);//去除帧头帧尾
      break;
    }
    case NOTIFY_READ_FLASH_FAILD:{//读取FLASH失败
      NotifyReadFlash(0,0,0);
      break;
    }
    case NOTIFY_READ_RTC:{//读取RTC时间
      NotifyReadRTC(hmiCmdBuffer[2], hmiCmdBuffer[3], hmiCmdBuffer[4], hmiCmdBuffer[5], hmiCmdBuffer[6], hmiCmdBuffer[7], hmiCmdBuffer[8]);
      break;
    }
    case NOTIFY_CONTROL:{
      if(ctrl_msg==MSG_GET_CURRENT_SCREEN){//画面ID变化通知
        NotifyScreen(screen_id);//画面切换调动的函数
      }
      else{
        switch(control_type){
          case kCtrlButton:{//按钮控件
            NotifyButton(screen_id,control_id,msg->param[1]);
            break;
          }
          case kCtrlText:{//文本控件
            NotifyText(screen_id,control_id,msg->param);
            break;
          }
          case kCtrlProgress:{//进度条控件
            NotifyProgress(screen_id,control_id,value);
            break;
          }
          case kCtrlSlider:{//滑动条控件
            NotifySlider(screen_id,control_id,value);
            break;
          }
          case kCtrlMeter:{//仪表控件
            NotifyMeter(screen_id,control_id,value);
            break;
          }
          case kCtrlMenu:{//菜单控件
            NotifyMenu(screen_id,control_id,msg->param[0],msg->param[1]);
            break;
          }
          case kCtrlSelector:{//选择控件
            NotifySelector(screen_id,control_id,msg->param[0]);
            break;
          }
          case kCtrlRTC:{//倒计时控件
            NotifyTimer(screen_id,control_id);
            break;
          }
          default:{
            break;
          }
        }
      }
      break;
    }
    case NOTIFY_HandShake:
    //握手通知(EE 55): 开机阶段的握手应答在 hmiPowerupHandshake() 内消费;
    //此处兜底处理握手窗口外(门控已打开)收到的应答
#if CONFIG_HMI_POWERUP_HANDSHAKE
    printf("%s,%d,%s:hmi handshake notify received......\n",__FILE__, __LINE__, __func__);
#endif
    break;
    default:
    break;
  }
}
