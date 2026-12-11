// ----------------------------------------------------------------------------
// 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
// 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
// 请以 UTF-8 编码保存, 并在文件头保留本注释。
// ----------------------------------------------------------------------------
// sPlcDisk.c - 与板级无关的 U 盘 DOS 风格 CLI 命令
// 提供目录/文件操作: dir cd pwd type copy del ren mkdir rmdir disk
// 介质在位/共享卷挂载由 sPlcDiskPort.c 提供; 病历导出与 CLI 命令经 sPlcUsbLock 互斥
#include "sPlcDisk.h"
#include "sPlcDiskPort.h"
#include "sPlcUsbLock.h"
#include "cli_console.h"
#include "cli_utf8.h"
#include "FreeRTOS_CLI.h"
#include "FreeRTOS.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

#define DISK_PATH_MAX          160U // 解析后绝对路径最大长度
#define DISK_CWD_MAX           128U // 当前目录字符串最大长度
#define DISK_TEXT_CHUNK        700U // type 每次输出字节数
#define DISK_TEXT_LIMIT        (32U * 1024U) // type 单次最大输出, 防止刷屏卡住终端
#define DISK_DIR_CHUNK         900U // dir 每次输出字节上限
#define DISK_DISP_MAX          (DISK_PATH_MAX * 3U) // GBK 路径转 UTF-8 后的显示缓冲

// 当前目录(CLI 自己的 cwd, FatFs 未开相对路径 _FS_RPATH=0)
static char s_diskCwd[DISK_CWD_MAX] = "";
static uint8_t s_diskCwdReady = 0U;

// dir 流式列目录状态(CLI 输出缓冲仅 1024 字节, 条目多时分多次返回)
static struct {
  uint8_t active;
  DIR dir;
  FILINFO fno;
  char path[DISK_PATH_MAX];
  uint16_t files;
  uint16_t dirs;
  uint32_t bytes;
} s_dirState;

// type 流式输出状态
static struct {
  uint8_t active;
  FIL file;
  uint32_t sent;
  uint32_t total;
  char path[DISK_PATH_MAX];
} s_typeState;

static char s_copyBuf[512];

// 拼接一块输出(不超过 CLI 缓冲), 返回写入后的长度
static size_t prvOut(char *pcWriteBuffer, size_t used, size_t limit, const char *fmt, ...){
  va_list args;
  int n;

  if(used >= limit){
    return used;
  }
  va_start(args, fmt);
  n = vsnprintf(pcWriteBuffer + used, limit - used, fmt, args);
  va_end(args);
  if(n < 0){
    return used;
  }
  if((size_t)n >= (limit - used)){
    return limit; // 已填满
  }
  return used + (size_t)n;
}

// UTF-8(终端输入) -> GBK(FatFs OEM 936 路径)
// _LFN_UNICODE=0 + _CODE_PAGE=936 时 FatFs 按 GBK 解析路径, 中文参数必须先转码
static void prvUtf8ToOem(const char *in, char *out, size_t outLen){
  size_t inLen = strlen(in);
  size_t pos = 0U;
  size_t oi = 0U;

  while((pos < inLen) && ((oi + 1U) < outLen)){
    size_t seq = 1U;
    uint32_t cp = cliUtf8DecodeAt(in, inLen, pos, &seq);
    WCHAR oem;

    pos += seq;
    if(cp < 0x80U){
      out[oi++] = (char)cp;
      continue;
    }
    oem = ff_convert((WCHAR)cp, 0U);
    if(oem == 0U){
      out[oi++] = '?';
    }
    else if(oem >= 0x100U){
      if((oi + 2U) >= outLen){
        break;
      }
      out[oi++] = (char)(oem >> 8);
      out[oi++] = (char)(oem & 0xFFU);
    }
    else{
      out[oi++] = (char)oem;
    }
  }
  out[oi] = 0;
}

// GBK(FatFs OEM 936) -> UTF-8(终端显示); 双字节先合成 16 位再查码表
static void prvOemToUtf8(const char *in, char *out, size_t outLen){
  size_t oi = 0U;

  while((*in != 0) && ((oi + 3U) < outLen)){
    uint8_t b = (uint8_t)in[0];
    WCHAR uni;

    if(b < 0x80U){
      out[oi++] = (char)b;
      in++;
      continue;
    }
    if((b >= 0x81U) && (in[1] != 0) &&
       ((uint8_t)in[1] >= 0x40U) && ((uint8_t)in[1] != 0x7FU) && ((uint8_t)in[1] <= 0xFEU)){
      uni = ff_convert((WCHAR)(((WORD)b << 8) | (WORD)(uint8_t)in[1]), 1U);
      in += 2;
    }
    else{
      uni = ff_convert((WCHAR)b, 1U);
      in++;
    }
    if(uni == 0U){
      out[oi++] = '?';
    }
    else if(uni < 0x80U){
      out[oi++] = (char)uni;
    }
    else if(uni < 0x800U){
      out[oi++] = (char)(0xC0U | (uni >> 6));
      out[oi++] = (char)(0x80U | (uni & 0x3FU));
    }
    else{
      out[oi++] = (char)(0xE0U | (uni >> 12));
      out[oi++] = (char)(0x80U | ((uni >> 6) & 0x3FU));
      out[oi++] = (char)(0x80U | (uni & 0x3FU));
    }
  }
  out[oi] = 0;
}

// 路径输出前转成 UTF-8(内部 cwd/路径始终保存 GBK)
static const char *prvDispPath(const char *oem, char *buf, size_t len){
  prvOemToUtf8(oem, buf, len);
  return buf;
}

// 把第 index 个参数复制为 null 结尾字符串, 无参数返回 0
static uint8_t prvGetParam(const char *pcCommandString, unsigned index, char *out, size_t outLen){
  const char *pcParameter;
  BaseType_t xLen;

  pcParameter = FreeRTOS_CLIGetParameter(pcCommandString, index, &xLen);
  if((pcParameter == NULL) || (xLen <= 0)){
    return 0U;
  }
  if((size_t)xLen >= outLen){
    xLen = (BaseType_t)outLen - 1;
  }
  memcpy(out, pcParameter, (size_t)xLen);
  out[xLen] = 0;
  {
    // 终端输入为 UTF-8, FatFs 路径为 GBK: 这里统一转成 OEM, 后续直接拼路径
    char oem[DISK_PATH_MAX];

    prvUtf8ToOem(out, oem, sizeof(oem));
    (void)snprintf(out, outLen, "%s", oem);
  }
  return 1U;
}

// 首次命令时按板级卷根初始化 cwd(根路径由端口提供, 如 "0:")
static void prvDiskEnsureCwd(void){
  if(s_diskCwdReady == 0U){
    snprintf(s_diskCwd, sizeof(s_diskCwd), "%s/", sPlcDiskPortRoot());
    s_diskCwdReady = 1U;
  }
}

// 路径归一化: 支持绝对路径(卷根或 / 开头)、相对路径、. 与 ..
// 输出统一为 "<卷根>/A/B" 形式(根为 "<卷根>/")
static void prvResolvePath(const char *arg, char *out, size_t outLen){
  char raw[DISK_PATH_MAX];
  const char *root = sPlcDiskPortRoot();
  const char *p;
  size_t rootLen = strlen(root);
  size_t n;

  prvDiskEnsureCwd();
  if((arg == NULL) || (arg[0] == 0)){
    snprintf(raw, sizeof(raw), "%s", s_diskCwd);
  }
  else if((arg[0] == '/') || (arg[0] == '\\')){
    snprintf(raw, sizeof(raw), "%s%s", root, arg);
  }
  else if(strncmp(arg, root, rootLen) == 0){
    snprintf(raw, sizeof(raw), "%s", arg);
  }
  else{
    snprintf(raw, sizeof(raw), "%s/%s", s_diskCwd, arg);
  }

  // 卷根之后开始逐段归一化
  n = 0;
  if((rootLen + 1U) >= outLen){
    out[0] = 0;
    return;
  }
  memcpy(out, root, rootLen);
  n = rootLen;
  out[n++] = '/';
  out[n] = 0;
  p = raw;
  if(strncmp(p, root, rootLen) == 0){
    p += rootLen;
  }
  while((*p == '/') || (*p == '\\')){
    p++;
  }
  while((*p != 0) && (n < (outLen - 2U))){
    const char *seg = p;
    size_t segLen;

    while((*p != 0) && (*p != '/') && (*p != '\\')){
      p++;
    }
    segLen = (size_t)(p - seg);
    while((*p == '/') || (*p == '\\')){
      p++;
    }
    if(segLen == 0U){
      continue;
    }
    if((segLen == 1U) && (seg[0] == '.')){
      continue;
    }
    if((segLen == 2U) && (seg[0] == '.') && (seg[1] == '.')){
      // 回退一级: 去掉最后一段(根目录不再回退)
      if(n > (rootLen + 1U)){
        n -= 2U; // 去掉末尾 '/' 与空位
        while((n > rootLen) && (out[n - 1U] != '/')){
          n--;
        }
        out[n] = 0;
      }
      continue;
    }
    memcpy(out + n, seg, segLen);
    n += segLen;
    out[n++] = '/';
    out[n] = 0;
  }
  // 去掉根以外的末尾 '/'
  if((n > (rootLen + 1U)) && (out[n - 1U] == '/')){
    n--;
    out[n] = 0;
  }
}

// 挂载 U 盘(重试策略由板级端口实现); 与病历导出共用同一共享卷
static FRESULT prvDiskMount(void){
  return sPlcDiskPortMount();
}

// 命令结束不卸载共享卷: 挂载状态由 fatfs.c 统一管理, 避免卸载掉其他任务正在使用的卷
static void prvDiskUnmount(void){
  sPlcDiskPortUnmount();
}

// 命令前置检查: U 盘在位并挂载成功; 失败时把原因写进输出缓冲
static uint8_t prvDiskReady(char *pcWriteBuffer, size_t limit){
  FRESULT fr;

  prvDiskEnsureCwd();
  if(sPlcDiskPortPresent() == 0U){
    (void)prvOut(pcWriteBuffer, 0U, limit,
                 "No USB disk detected (insert a FAT-formatted U disk in USBFS port).\r\n");
    return 0U;
  }
  fr = prvDiskMount();
  if(fr != FR_OK){
    (void)prvOut(pcWriteBuffer, 0U, limit, "USB disk mount failed, code=%d\r\n", (int)fr);
    return 0U;
  }
  return 1U;
}

// 目录项显示名: 本工程 FatFs 版本的 f_readdir 把长文件名放在 fno.fname
// (altname 为 8.3 短名), 故直接用 fname
static const char *prvEntryName(const FILINFO *fno){
  return fno->fname;
}

// dir: 列目录(流式, 条目多时分多次输出)
static BaseType_t prvDirCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                const char *pcCommandString){
  size_t used = 0U;
  FRESULT fr;
  char disp[DISK_DISP_MAX];

  if(s_dirState.active == 0U){
    char arg[DISK_PATH_MAX];

    if(s_dirState.path[0] != 0){
      // 上一轮异常结束遗留, 复位
    }
    if(prvGetParam(pcCommandString, 1U, arg, sizeof(arg)) != 0U){
      prvResolvePath(arg, s_dirState.path, sizeof(s_dirState.path));
    }
    else{
      prvResolvePath(NULL, s_dirState.path, sizeof(s_dirState.path));
    }
    if(prvDiskReady(pcWriteBuffer, xWriteBufferLen) == 0U){
      return pdFALSE;
    }
    fr = f_opendir(&s_dirState.dir, (const TCHAR *)s_dirState.path);
    if(fr != FR_OK){
      prvDiskUnmount();
      (void)prvOut(pcWriteBuffer, 0U, xWriteBufferLen,
                   "dir: cannot open '%s', code=%d\r\n",
                   prvDispPath(s_dirState.path, disp, sizeof(disp)), (int)fr);
      return pdFALSE;
    }
    s_dirState.files = 0U;
    s_dirState.dirs = 0U;
    s_dirState.bytes = 0U;
    s_dirState.active = 1U;
    used = prvOut(pcWriteBuffer, used, xWriteBufferLen, "\r\n Directory of %s\r\n\r\n",
                  prvDispPath(s_dirState.path, disp, sizeof(disp)));
  }
  else{
    used = prvOut(pcWriteBuffer, used, xWriteBufferLen, "");
  }

  // 持续输出直到本块接近上限, 余下条目下一次调用继续
  while(used < DISK_DIR_CHUNK){
    const char *name;
    char nameUtf8[DISK_DISP_MAX];

    fr = f_readdir(&s_dirState.dir, &s_dirState.fno);
    if((fr != FR_OK) || (s_dirState.fno.fname[0] == 0)){
      // 目录结束: 汇总后收尾
      (void)f_closedir(&s_dirState.dir);
      prvDiskUnmount();
      s_dirState.active = 0U;
      if(fr != FR_OK){
        used = prvOut(pcWriteBuffer, used, xWriteBufferLen,
                      "dir: read error, code=%d\r\n", (int)fr);
      }
      else{
        used = prvOut(pcWriteBuffer, used, xWriteBufferLen,
                      "\r\n %u item(s): %u file(s), %u dir(s), %lu byte(s)\r\n",
                      (unsigned)(s_dirState.files + s_dirState.dirs),
                      (unsigned)s_dirState.files, (unsigned)s_dirState.dirs,
                      (unsigned long)s_dirState.bytes);
      }
      pcWriteBuffer[used < xWriteBufferLen ? used : (xWriteBufferLen - 1U)] = 0;
      return pdFALSE;
    }
    name = prvEntryName(&s_dirState.fno);
    prvOemToUtf8(name, nameUtf8, sizeof(nameUtf8));
    name = nameUtf8;
    // DOS 风格默认不显示隐藏/系统项(如 System Volume Information)
    if((s_dirState.fno.fattrib & (AM_HID | AM_SYS)) != 0U){
      continue;
    }
    if((s_dirState.fno.fattrib & AM_DIR) != 0U){
      s_dirState.dirs++;
      used = prvOut(pcWriteBuffer, used, xWriteBufferLen,
                    "%04u-%02u-%02u %02u:%02u  <DIR>          %s\r\n",
                    (unsigned)(1980U + (s_dirState.fno.fdate >> 9)),
                    (unsigned)((s_dirState.fno.fdate >> 5) & 15U),
                    (unsigned)(s_dirState.fno.fdate & 31U),
                    (unsigned)(s_dirState.fno.ftime >> 11),
                    (unsigned)((s_dirState.fno.ftime >> 5) & 63U), name);
    }
    else{
      s_dirState.files++;
      s_dirState.bytes += s_dirState.fno.fsize;
      used = prvOut(pcWriteBuffer, used, xWriteBufferLen,
                    "%04u-%02u-%02u %02u:%02u %12lu  %s\r\n",
                    (unsigned)(1980U + (s_dirState.fno.fdate >> 9)),
                    (unsigned)((s_dirState.fno.fdate >> 5) & 15U),
                    (unsigned)(s_dirState.fno.fdate & 31U),
                    (unsigned)(s_dirState.fno.ftime >> 11),
                    (unsigned)((s_dirState.fno.ftime >> 5) & 63U),
                    (unsigned long)s_dirState.fno.fsize, name);
    }
  }
  pcWriteBuffer[used < xWriteBufferLen ? used : (xWriteBufferLen - 1U)] = 0;
  return pdTRUE; // 还有条目, 下次继续
}

// cd: 切换当前目录(仅记录在 CLI 侧, 操作时拼成绝对路径)
static BaseType_t prvCdCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                               const char *pcCommandString){
  char arg[DISK_PATH_MAX];
  char path[DISK_PATH_MAX];
  char disp[DISK_DISP_MAX];
  DIR dir;
  FRESULT fr;

  prvDiskEnsureCwd();
  if(prvGetParam(pcCommandString, 1U, arg, sizeof(arg)) == 0U){
    snprintf(pcWriteBuffer, xWriteBufferLen, "%s\r\n",
             prvDispPath(s_diskCwd, disp, sizeof(disp)));
    return pdFALSE;
  }
  prvResolvePath(arg, path, sizeof(path));
  if(prvDiskReady(pcWriteBuffer, xWriteBufferLen) == 0U){
    return pdFALSE;
  }
  fr = f_opendir(&dir, (const TCHAR *)path);
  if(fr == FR_OK){
    (void)f_closedir(&dir);
    snprintf(s_diskCwd, sizeof(s_diskCwd), "%s", path);
    snprintf(pcWriteBuffer, xWriteBufferLen, "%s\r\n",
             prvDispPath(s_diskCwd, disp, sizeof(disp)));
  }
  else{
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "cd: '%s' not found or not a directory, code=%d\r\n",
             prvDispPath(path, disp, sizeof(disp)), (int)fr);
  }
  prvDiskUnmount();
  return pdFALSE;
}

// pwd: 显示当前目录
static BaseType_t prvPwdCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                const char *pcCommandString){
  char disp[DISK_DISP_MAX];

  (void)pcCommandString;
  prvDiskEnsureCwd();
  snprintf(pcWriteBuffer, xWriteBufferLen, "%s\r\n",
           prvDispPath(s_diskCwd, disp, sizeof(disp)));
  return pdFALSE;
}

// type: 输出文本文件(分块流式, 默认上限 32KB)
static BaseType_t prvTypeCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                 const char *pcCommandString){
  char arg[DISK_PATH_MAX];
  char disp[DISK_DISP_MAX];
  FRESULT fr;
  UINT br = 0U;
  size_t used;

  if(s_typeState.active == 0U){
    if(prvGetParam(pcCommandString, 1U, arg, sizeof(arg)) == 0U){
      snprintf(pcWriteBuffer, xWriteBufferLen, "type: usage: type <file>\r\n");
      return pdFALSE;
    }
    prvResolvePath(arg, s_typeState.path, sizeof(s_typeState.path));
    if(prvDiskReady(pcWriteBuffer, xWriteBufferLen) == 0U){
      return pdFALSE;
    }
    fr = f_open(&s_typeState.file, (const TCHAR *)s_typeState.path, FA_OPEN_EXISTING | FA_READ);
    if(fr != FR_OK){
      prvDiskUnmount();
      snprintf(pcWriteBuffer, xWriteBufferLen,
               "type: cannot open '%s', code=%d\r\n",
               prvDispPath(s_typeState.path, disp, sizeof(disp)), (int)fr);
      return pdFALSE;
    }
    s_typeState.total = (uint32_t)f_size(&s_typeState.file);
    s_typeState.sent = 0U;
    s_typeState.active = 1U;
    snprintf(pcWriteBuffer, xWriteBufferLen, "--- %s (%lu byte) ---\r\n",
             prvDispPath(s_typeState.path, disp, sizeof(disp)),
             (unsigned long)s_typeState.total);
    return pdTRUE;
  }

  // 每次最多输出一个块; 缓冲不足时截断到上限
  used = 0U;
  if(s_typeState.sent < DISK_TEXT_LIMIT){
    fr = f_read(&s_typeState.file, s_copyBuf, DISK_TEXT_CHUNK, &br);
    if(fr != FR_OK){
      (void)f_close(&s_typeState.file);
      prvDiskUnmount();
      s_typeState.active = 0U;
      snprintf(pcWriteBuffer, xWriteBufferLen, "\r\ntype: read error, code=%d\r\n", (int)fr);
      return pdFALSE;
    }
    if(br > 0U){
      s_typeState.sent += br;
      // 控制台按字节输出, 直接拷贝; 超过缓冲则只拷入可容纳部分并保留剩余到下次
      // (CLI 契约要求返回值与缓冲一致, 这里采用整块输出且块大小 < 缓冲, 不截断)
      memcpy(pcWriteBuffer, s_copyBuf, br);
      used = br;
      pcWriteBuffer[used] = 0;
      if((f_eof(&s_typeState.file) != 0) || (s_typeState.sent >= DISK_TEXT_LIMIT)){
        (void)f_close(&s_typeState.file);
        prvDiskUnmount();
        s_typeState.active = 0U;
        if(s_typeState.sent >= DISK_TEXT_LIMIT){
          used = prvOut(pcWriteBuffer, used, xWriteBufferLen,
                        "\r\n--- truncated at %lu byte, file total %lu byte ---\r\n",
                        (unsigned long)s_typeState.sent, (unsigned long)s_typeState.total);
        }
        else{
          used = prvOut(pcWriteBuffer, used, xWriteBufferLen, "\r\n--- EOF ---\r\n");
        }
        return pdFALSE;
      }
      return pdTRUE;
    }
    // 读不到数据但未 EOF: 收尾
    (void)f_close(&s_typeState.file);
    prvDiskUnmount();
    s_typeState.active = 0U;
    snprintf(pcWriteBuffer, xWriteBufferLen, "\r\n--- EOF ---\r\n");
    return pdFALSE;
  }
  return pdFALSE;
}

// copy: 文件复制(整文件二进制复制, 覆盖目标)
static BaseType_t prvCopyCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                 const char *pcCommandString){
  char srcArg[DISK_PATH_MAX];
  char dstArg[DISK_PATH_MAX];
  char srcPath[DISK_PATH_MAX];
  char dstPath[DISK_PATH_MAX];
  char disp[DISK_DISP_MAX];
  FIL fsrc;
  FIL fdst;
  FRESULT fr;
  UINT br = 0U;
  UINT bw = 0U;
  uint32_t total = 0U;
  FRESULT ioErr = FR_OK;

  if((prvGetParam(pcCommandString, 1U, srcArg, sizeof(srcArg)) == 0U) ||
     (prvGetParam(pcCommandString, 2U, dstArg, sizeof(dstArg)) == 0U)){
    snprintf(pcWriteBuffer, xWriteBufferLen, "copy: usage: copy <source> <target>\r\n");
    return pdFALSE;
  }
  prvResolvePath(srcArg, srcPath, sizeof(srcPath));
  prvResolvePath(dstArg, dstPath, sizeof(dstPath));
  if(prvDiskReady(pcWriteBuffer, xWriteBufferLen) == 0U){
    return pdFALSE;
  }
  fr = f_open(&fsrc, (const TCHAR *)srcPath, FA_OPEN_EXISTING | FA_READ);
  if(fr != FR_OK){
    prvDiskUnmount();
    snprintf(pcWriteBuffer, xWriteBufferLen, "copy: cannot open '%s', code=%d\r\n",
             prvDispPath(srcPath, disp, sizeof(disp)), (int)fr);
    return pdFALSE;
  }
  fr = f_open(&fdst, (const TCHAR *)dstPath, FA_CREATE_ALWAYS | FA_WRITE);
  if(fr != FR_OK){
    (void)f_close(&fsrc);
    prvDiskUnmount();
    snprintf(pcWriteBuffer, xWriteBufferLen, "copy: cannot create '%s', code=%d\r\n",
             prvDispPath(dstPath, disp, sizeof(disp)), (int)fr);
    return pdFALSE;
  }
  for(;;){
    fr = f_read(&fsrc, s_copyBuf, sizeof(s_copyBuf), &br);
    if(fr != FR_OK){
      ioErr = fr;
      break;
    }
    if(br == 0U){
      break; // EOF
    }
    fr = f_write(&fdst, s_copyBuf, br, &bw);
    if((fr != FR_OK) || (bw != br)){
      ioErr = (fr != FR_OK) ? fr : FR_DISK_ERR;
      break;
    }
    total += bw;
  }
  (void)f_close(&fdst);
  (void)f_close(&fsrc);
  prvDiskUnmount();
  if(ioErr != FR_OK){
    snprintf(pcWriteBuffer, xWriteBufferLen, "copy: io error, code=%d\r\n", (int)ioErr);
  }
  else{
    snprintf(pcWriteBuffer, xWriteBufferLen, "1 file(s) copied: %lu byte\r\n",
             (unsigned long)total);
  }
  return pdFALSE;
}

// del: 删除文件
static BaseType_t prvDelCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                const char *pcCommandString){
  char arg[DISK_PATH_MAX];
  char path[DISK_PATH_MAX];
  char disp[DISK_DISP_MAX];
  FRESULT fr;

  if(prvGetParam(pcCommandString, 1U, arg, sizeof(arg)) == 0U){
    snprintf(pcWriteBuffer, xWriteBufferLen, "del: usage: del <file>\r\n");
    return pdFALSE;
  }
  prvResolvePath(arg, path, sizeof(path));
  if(prvDiskReady(pcWriteBuffer, xWriteBufferLen) == 0U){
    return pdFALSE;
  }
  fr = f_unlink((const TCHAR *)path);
  prvDiskUnmount();
  if(fr == FR_OK){
    snprintf(pcWriteBuffer, xWriteBufferLen, "Deleted %s\r\n",
             prvDispPath(path, disp, sizeof(disp)));
  }
  else{
    snprintf(pcWriteBuffer, xWriteBufferLen, "del: cannot delete '%s', code=%d\r\n",
             prvDispPath(path, disp, sizeof(disp)), (int)fr);
  }
  return pdFALSE;
}

// ren: 重命名
static BaseType_t prvRenCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                const char *pcCommandString){
  char oldArg[DISK_PATH_MAX];
  char newArg[DISK_PATH_MAX];
  char oldPath[DISK_PATH_MAX];
  char newPath[DISK_PATH_MAX];
  char disp[DISK_DISP_MAX];
  char disp2[DISK_DISP_MAX];
  FRESULT fr;

  if((prvGetParam(pcCommandString, 1U, oldArg, sizeof(oldArg)) == 0U) ||
     (prvGetParam(pcCommandString, 2U, newArg, sizeof(newArg)) == 0U)){
    snprintf(pcWriteBuffer, xWriteBufferLen, "ren: usage: ren <oldname> <newname>\r\n");
    return pdFALSE;
  }
  prvResolvePath(oldArg, oldPath, sizeof(oldPath));
  prvResolvePath(newArg, newPath, sizeof(newPath));
  if(prvDiskReady(pcWriteBuffer, xWriteBufferLen) == 0U){
    return pdFALSE;
  }
  fr = f_rename((const TCHAR *)oldPath, (const TCHAR *)newPath);
  prvDiskUnmount();
  if(fr == FR_OK){
    snprintf(pcWriteBuffer, xWriteBufferLen, "%s -> %s\r\n",
             prvDispPath(oldPath, disp, sizeof(disp)),
             prvDispPath(newPath, disp2, sizeof(disp2)));
  }
  else{
    snprintf(pcWriteBuffer, xWriteBufferLen, "ren: rename failed, code=%d\r\n", (int)fr);
  }
  return pdFALSE;
}

// mkdir: 新建目录
static BaseType_t prvMkdirCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                  const char *pcCommandString){
  char arg[DISK_PATH_MAX];
  char path[DISK_PATH_MAX];
  char disp[DISK_DISP_MAX];
  FRESULT fr;

  if(prvGetParam(pcCommandString, 1U, arg, sizeof(arg)) == 0U){
    snprintf(pcWriteBuffer, xWriteBufferLen, "mkdir: usage: mkdir <directory>\r\n");
    return pdFALSE;
  }
  prvResolvePath(arg, path, sizeof(path));
  if(prvDiskReady(pcWriteBuffer, xWriteBufferLen) == 0U){
    return pdFALSE;
  }
  fr = f_mkdir((const TCHAR *)path);
  prvDiskUnmount();
  if(fr == FR_OK){
    snprintf(pcWriteBuffer, xWriteBufferLen, "Directory created: %s\r\n",
             prvDispPath(path, disp, sizeof(disp)));
  }
  else{
    snprintf(pcWriteBuffer, xWriteBufferLen, "mkdir: failed, code=%d\r\n", (int)fr);
  }
  return pdFALSE;
}

// rmdir: 删除空目录
static BaseType_t prvRmdirCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString){
  char arg[DISK_PATH_MAX];
  char path[DISK_PATH_MAX];
  char disp[DISK_DISP_MAX];
  FRESULT fr;

  if(prvGetParam(pcCommandString, 1U, arg, sizeof(arg)) == 0U){
    snprintf(pcWriteBuffer, xWriteBufferLen, "rmdir: usage: rmdir <directory>\r\n");
    return pdFALSE;
  }
  prvResolvePath(arg, path, sizeof(path));
  if(prvDiskReady(pcWriteBuffer, xWriteBufferLen) == 0U){
    return pdFALSE;
  }
  fr = f_unlink((const TCHAR *)path);
  prvDiskUnmount();
  if(fr == FR_OK){
    snprintf(pcWriteBuffer, xWriteBufferLen, "Directory removed: %s\r\n",
             prvDispPath(path, disp, sizeof(disp)));
  }
  else{
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "rmdir: failed (directory must be empty), code=%d\r\n", (int)fr);
  }
  return pdFALSE;
}

// disk: U 盘容量与剩余空间
static BaseType_t prvDiskCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                 const char *pcCommandString){
  DWORD nclst = 0U;
  FATFS *pfs = NULL;
  FRESULT fr;
  uint32_t totalKb;
  uint32_t freeKb;
  uint32_t usedKb;
  uint8_t fsType = 0U;
  uint16_t csize = 0U;

  (void)pcCommandString;
  if(prvDiskReady(pcWriteBuffer, xWriteBufferLen) == 0U){
    return pdFALSE;
  }
  fr = f_getfree((const TCHAR *)sPlcDiskPortRoot(), &nclst, &pfs);
  if((fr != FR_OK) || (pfs == NULL)){
    prvDiskUnmount();
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "disk: get free space failed, code=%d\r\n", (int)fr);
    return pdFALSE;
  }
  totalKb = (uint32_t)((pfs->n_fatent - 2U) * pfs->csize / 2U);
  freeKb = (uint32_t)(nclst * pfs->csize / 2U);
  usedKb = totalKb - freeKb;
  fsType = pfs->fs_type;   // 卸载后结构会被清, 先取出卷类型/簇大小
  csize = pfs->csize;
  prvDiskUnmount();
  snprintf(pcWriteBuffer, xWriteBufferLen,
           "USB disk: present, FAT%d, cluster=%u KB\r\n"
           "  capacity: %lu KB (%lu MB)\r\n"
           "  used    : %lu KB (%lu MB)\r\n"
           "  free    : %lu KB (%lu MB)\r\n",
           (int)fsType, (unsigned)(csize / 2U),
           (unsigned long)totalKb, (unsigned long)(totalKb / 1024U),
           (unsigned long)usedKb, (unsigned long)(usedKb / 1024U),
           (unsigned long)freeKb, (unsigned long)(freeKb / 1024U));
  return pdFALSE;
}

// 命令业务锁: 导出整段持有同一把锁; 流式命令(dir/type)跨多次回调保持锁
typedef BaseType_t (*DiskCommandFn)(char *pcWriteBuffer, size_t xWriteBufferLen,
                                    const char *pcCommandString);

static uint8_t s_diskLockHeld = 0U;

static BaseType_t prvDiskRunLocked(DiskCommandFn fn, char *pcWriteBuffer,
                                   size_t xWriteBufferLen, const char *pcCommandString,
                                   uint8_t streaming){
  BaseType_t ret;

  if(s_diskLockHeld == 0U){
    if(sPlcUsbLockTake(0U) == 0U){
      snprintf(pcWriteBuffer, xWriteBufferLen,
               "USB busy: patient export in progress, retry later.\r\n");
      return pdFALSE;
    }
    s_diskLockHeld = 1U;
  }
  ret = fn(pcWriteBuffer, xWriteBufferLen, pcCommandString);
  if((ret == pdFALSE) || (streaming == 0U)){
    sPlcUsbLockGive();
    s_diskLockHeld = 0U;
  }
  return ret;
}

static BaseType_t prvDirLocked(char *pcWriteBuffer, size_t xWriteBufferLen,
                               const char *pcCommandString){
  return prvDiskRunLocked(prvDirCommand, pcWriteBuffer, xWriteBufferLen, pcCommandString, 1U);
}

static BaseType_t prvCdLocked(char *pcWriteBuffer, size_t xWriteBufferLen,
                              const char *pcCommandString){
  return prvDiskRunLocked(prvCdCommand, pcWriteBuffer, xWriteBufferLen, pcCommandString, 0U);
}

static BaseType_t prvPwdLocked(char *pcWriteBuffer, size_t xWriteBufferLen,
                               const char *pcCommandString){
  return prvDiskRunLocked(prvPwdCommand, pcWriteBuffer, xWriteBufferLen, pcCommandString, 0U);
}

static BaseType_t prvTypeLocked(char *pcWriteBuffer, size_t xWriteBufferLen,
                                const char *pcCommandString){
  return prvDiskRunLocked(prvTypeCommand, pcWriteBuffer, xWriteBufferLen, pcCommandString, 1U);
}

static BaseType_t prvCopyLocked(char *pcWriteBuffer, size_t xWriteBufferLen,
                                const char *pcCommandString){
  return prvDiskRunLocked(prvCopyCommand, pcWriteBuffer, xWriteBufferLen, pcCommandString, 0U);
}

static BaseType_t prvDelLocked(char *pcWriteBuffer, size_t xWriteBufferLen,
                               const char *pcCommandString){
  return prvDiskRunLocked(prvDelCommand, pcWriteBuffer, xWriteBufferLen, pcCommandString, 0U);
}

static BaseType_t prvRenLocked(char *pcWriteBuffer, size_t xWriteBufferLen,
                               const char *pcCommandString){
  return prvDiskRunLocked(prvRenCommand, pcWriteBuffer, xWriteBufferLen, pcCommandString, 0U);
}

static BaseType_t prvMkdirLocked(char *pcWriteBuffer, size_t xWriteBufferLen,
                                 const char *pcCommandString){
  return prvDiskRunLocked(prvMkdirCommand, pcWriteBuffer, xWriteBufferLen, pcCommandString, 0U);
}

static BaseType_t prvRmdirLocked(char *pcWriteBuffer, size_t xWriteBufferLen,
                                 const char *pcCommandString){
  return prvDiskRunLocked(prvRmdirCommand, pcWriteBuffer, xWriteBufferLen, pcCommandString, 0U);
}

static BaseType_t prvDiskLocked(char *pcWriteBuffer, size_t xWriteBufferLen,
                                const char *pcCommandString){
  return prvDiskRunLocked(prvDiskCommand, pcWriteBuffer, xWriteBufferLen, pcCommandString, 0U);
}

// 命令表
static const CLI_Command_Definition_t s_diskCommands[] = {
  { "dir",   "\r\ndir [path]:\r\n Lists U disk directory entries\r\n", prvDirLocked, -1 },
  { "cd",    "\r\ncd <path>:\r\n Changes current U disk directory (cd .. = parent)\r\n", prvCdLocked, -1 },
  { "pwd",   "\r\npwd:\r\n Shows current U disk directory\r\n", prvPwdLocked, 0 },
  { "type",  "\r\ntype <file>:\r\n Prints a text file from the U disk (max 32 KB)\r\n", prvTypeLocked, 1 },
  { "copy",  "\r\ncopy <source> <target>:\r\n Copies a file on the U disk\r\n", prvCopyLocked, 2 },
  { "del",   "\r\ndel <file>:\r\n Deletes a file on the U disk\r\n", prvDelLocked, 1 },
  { "ren",   "\r\nren <oldname> <newname>:\r\n Renames a file or directory\r\n", prvRenLocked, 2 },
  { "mkdir", "\r\nmkdir <directory>:\r\n Creates a directory on the U disk\r\n", prvMkdirLocked, 1 },
  { "rmdir", "\r\nrmdir <directory>:\r\n Removes an empty directory\r\n", prvRmdirLocked, 1 },
  { "disk",  "\r\ndisk:\r\n Shows U disk capacity and free space\r\n", prvDiskLocked, 0 }
};

// 注册全部 U 盘命令(由产品级 CliProductInit 调用, 命令名参与 Tab 补全)
void CliDiskInit(void){
  size_t cnt = sizeof(s_diskCommands) / sizeof(CLI_Command_Definition_t);
  size_t i;

  for(i = 0; i < cnt; i++){
    CliRegisterCommand(&s_diskCommands[i]);
  }
}
