// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#ifndef __TREATMENTCSV_H__
#define __TREATMENTCSV_H__
// ***************************************************************************
#ifdef __cplusplus
extern "C" {
#endif
// ***************************************************************************
// 病历 CSV/U盘数据层: 只依赖病历领域头(treatment.h)与 FatFs/MiniCSV, 不依赖任何 HMI 头;
// 进度经 treatmentReportProgress 上报, 由 HMI 层注入回调对接屏幕进度条
#include "treatment.h"
#include "minicsv.h"
#include "ff.h"
#include <string.h>
#include <stdio.h>
//***************************************************************************
//治疗记录导出/导入U盘(U盘CSV文件, 文件名由TREATMENTLOG_FILENAME定义)
typedef enum{
  TREATMENT_USB_OK = 0,//成功
  TREATMENT_USB_ERR_EMPTY,//机内无病历可导出
  TREATMENT_USB_ERR_MOUNT,//挂载U盘失败
  TREATMENT_USB_ERR_OPEN,//打开文件失败
  TREATMENT_USB_ERR_IO,//读写文件失败
  TREATMENT_USB_ERR_FORMAT,//文件格式/字段内容非法
  TREATMENT_USB_ERR_WRITE_ABORT//导入写入段中断: 已回滚清空机内病历, 需重新导入
}treatmentUsbErr_t;

treatmentUsbErr_t treatmentLogSaveToUdisk(uint16_t *saved);//把机内全部病历原子写入U盘CSV(临时文件+改名覆盖同名文件)
treatmentUsbErr_t treatmentLogLoadFromUdisk(uint16_t *loaded);//读取U盘CSV并覆盖机内病历(先清空再写入)
uint8_t treatmentLogVerifyUdisk(void);//载入后核对: 重新读U盘CSV并与本机病历逐条逐字段比较(含治疗时刻, 完全相同返回1)
uint8_t treatmentUsbDiskPresent(void);//检查USBFS口U盘(MSC)是否已在位(1=在位, 0=不在位)

// ****************************************************************************
#ifdef __cplusplus
}
#endif
#endif
