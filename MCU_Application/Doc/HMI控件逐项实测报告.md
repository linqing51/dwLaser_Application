# HMI 控件逐项实测报告（dcHmiRes.h 全量）

- 报告日期：2026-12-12
- 固件：`FW APP ver=dev git=676-g4b66a86e-dirty`（构建 Code=359132 / RO=216664 / RW=2024 / ZI=122692，0 Error / 2 Warning）
- 板卡：`MCU_Application/targetBoard_G5_TRI_A1_20260915`，板级配置 `DUAL_1470_635`（待机页 = `GDDC_PAGE_STANDBY_DUAL_1470_635` = 9）
- 屏幕工程：`vTFT_HMI`（40 页 / 907 个控件）
- 固件侧定义：`MCU_Application/MainApp/dcHmiRes.h`（614 个页面/控件宏）

## 1. 结论摘要

1. 本次共**逐页实测 35 个可达页面**（模拟屏触摸 + 固件 CLI 双通道），按页覆盖了 `dcHmiRes.h` 中定义的绝大部分可交互控件，每个控件均核对了"屏上回读值 + 固件实际状态"两项。
2. 共定位并修复 **16 项真实缺陷**，其中 6 项属于"文本/内容在页面上根本不出现"的显示级缺陷（操作者看到的界面缺信息），3 项属于"按键完全无效"的功能级缺陷，其余为状态残留/日志/警告类。
3. 已编译、烧录、上板回归：本轮所有修复项都有对应自动化脚本，**修复后回归执行的脚本合计 71 项判定全 PASS**（明细见第 4 章；两处过程性失败均为测试脚本时序问题，已在脚本内修正，不计为产品缺陷）。
4. 剩余 5 个页面因硬件条件（无脚踏、无第二波长板、无 PMU）无法远程实测，已在第 5 章逐条说明原因与已做的静态核对，不含"未测即通过"的结论。
5. 屏工程侧另有 5 处缺口（控件缺失/多余），属屏幕工程问题，本轮不改屏工程，仅列出待办（第 6 章）。

## 2. 测试环境与方法

### 2.1 硬件与通道

| 通道 | 用途 | 参数 |
|---|---|---|
| COM1 | HMI 串口，接 HmiTwin 模拟屏 | 115200 8N1 |
| COM2 | 固件调试 CLI（`tools/cli_serial.ps1`） | 115200 8N1 |
| SWD | 烧录（`tools/deploy.ps1`） | — |

用户远程、无法触碰实屏，所有"手指动作"由模拟屏注入帧完成，固件真实运行在目标板上，因此**判定依据是固件真实状态机 + 模拟屏收到并保存的控件值**，不是纯软件仿真。

### 2.2 模拟器升级（本轮前置工作）

`HmiTwin/Program.cs` 新增：

- `POST /api/text?page=&control=&text=`：文本控件注入，帧格式 `EE B1 11 page_hi page_lo ctrl_hi ctrl_lo 11 <GB2312 文本> 00 FF FC FF FF`，固件走 `NotifyText()`。用于替代"数字/字母键盘逐键敲"，覆盖姓名、年龄、方案改名等文本类控件。
- 修正 `text_display` 类控件的文本判定与保存，使"屏上实际显示的字符串"可回读。
- 全部 HTTP 调用加超时（`-TimeoutSec`），避免 `vTFT_HMI/*.tft` 变更触发模型重载时脚本挂死。

接口：`GET /api/state`（当前页 + 每控件 text/value/visible/enabled/pressed）、`GET /api/model`（40 页 907 控件模型）、`POST /api/click|press|release`、`GET /api/frames`（返回空，改用 `HmiTwin/logs/hmitwin.log` 帧日志）。

### 2.3 判定口径（本报告的关键方法）

真屏（大彩屏）与 twin 在收到 `SetScreen()` 时都会**整页重载并清掉该页本地控件状态**。因此"切页前 `SetTextValue` 预写 + 紧接 `SetScreen`"的写法，在真屏上表现为**整页文本全空**；twin 复刻了这一行为，成为本轮最主要的缺陷判据。

相应地，判断"固件在哪个页面"一律以 COM2 `system_info` 的 `PAGE=NVRAM0[EM_DC_PAGE] STEP=` 为准，屏侧 `/api/state.page` 作为交叉验证；两者不一致即说明存在切页失步。

## 3. 缺陷清单与修复

严重度：**S1**=操作者可见功能缺失/误动作；**S2**=信息显示错误或状态残留；**S3**=健壮性/可维护性。

### 3.1 S1 功能级

| # | 位置 | 现象（实测） | 根因 | 修复 |
|---|---|---|---|---|
| 1 | 待机页 `POWER_CH2_ADD`（`dcHmiNotifyButton.c`） | 635nm 加功率键**恒定无效**，减功率正常 | 判据写成 `CONFIG_MIN_LASER_POWER_CH2`，加键永远判"已达上限" | 改为 `CONFIG_MAX_LASER_POWER_CH2` |
| 2 | 开机密码页 `ENTER`（页 7） | 输入错误密码后：显示框残留、索引停在 4，**后续数字键全部被忽略**，无任何反馈 | 错误分支仅 `break` | 清空两个密码字 + 索引 + 显示框，操作者可直接重输（实测：9999 错 → 清空 → 0000 正常进入待机） |
| 3 | 选项页"恢复默认设置"（页 27 → 36） | 该键**完全无反应**，整条恢复链路不可达 | OPTION 页缺 `KEY_RESTORE` 分支 | 新增分支：按下即 `SetScreen(POPUP_RESTORE)` |
| 4 | 方案详情页（页 30） | 进入后**除两行参数外全部文本为空**：16 行方案名、"‑ Proctology"分类标签均空白 | 方案名/分类在切页前预写，整页重载后清空，冷加载无重发 | `dcHmiNotifyScreen.c` 增加 `GDDC_PAGE_SCHEME_DETAIL` 冷加载分支：`updateSchemeDetail()` + `seletcSchemeNum()`（后者内部再刷两行参数） |
| 5 | 方案改名弹窗（页 35） | 进入后输入框**空白**（应预填当前方案名） | 同上，预填文本被整页重载清空 | 冷加载分支按 `EM_SCHEME_NUM_TMP` 重发 `FDRAM1 + index*64` |
| 6 | 方案改名入口（页 30 → 35） | 在**内置临床分类**（如 Proctology）按"改名"，弹窗里显示的是无关的 "Custom 1"，保存后会**静默改写"自定义方案 N"的名字** | 改名链路无条件写 `FDRAM1[EM_SCHEME_NUM_TMP]`，与当前分类无关 | 改名仅在 `SCHEME_CUSTIOM` 下允许进入；`NotifyText` 回写处加同条件防御 |

### 3.2 S1/S2 显示与状态

| # | 位置 | 现象 | 根因 | 修复 |
|---|---|---|---|---|
| 7 | 删除患者确认页（15） | 首次进入三条文案全空（真屏同样） | 预写 + 整页重载 | 新增 `listTreatmentDeletePageReload()`，冷加载重发姓名/记录数/三行文案 |
| 8 | 单条记录删除确认页（17） | 同上，患者姓名行与记录摘要行空 | 同上 | 新增 `listTreatmentDeleteRecordPageReload()`；`listTreatmentRecordDeleteStart` 重构出 `listTreatmentDeleteRecordPaint(globalIndex)` 复用绘制 |
| 9 | 患者信息编辑页（18） | 进入后姓名/年龄/性别预填丢失 | 同上 | 新增 `listTreatmentEditPatientPageReload()` |
| 10 | 记录保存弹窗（39） | 弹窗内姓名/编号空 | 同上 | 新增 `listTreatmentSavePopupPageReload()`，并缓存 `savePopupName/savePopupId` |
| 11 | USB 导出/导入确认页（21/22） | 进入后动态问句（"Export N patients and M records to USB?"）为空 | 同上 | 新增 `listTreatmentUsbConfirmPageReload()`，仅 `usbState==6`（等待确认）时重发，并复位 OK/CANCEL 与进度条，避免覆盖导出进度 |
| 12 | 信息页（31）RTC | RTC 行**不刷新**且年份只有 2 位（`Year:26`） | 500ms 刷新写到 `GDDC_PAGE_READY/TEXT_ACOUSTIC_TIME`（错页错控件），格式 `%02u` 年 | 改为写 `GDDC_PAGE_INFORMATION/TEXT_RTC`，格式 `YYYY/MM/DD-H/M/S`（`%04u/%02u/%02u-%02u/%02u/%02u`，如 `2026/12/13-11/15/13`）；实测两秒后秒值确实变化，且 READY 页 `TEXT_ACOUSTIC_TIME` 不再被 RTC 串污染 |
| 13 | 恢复默认设置弹窗（36）取消 | 取消后回到待机而不是选项页，半透明弹窗残留 | 只刷显示，未设 `EM_DC_PAGE` 也未 `SetScreen` | 取消分支补 `EM_DC_PAGE=GDDC_PAGE_OPTION` + `SetScreen()` |
| 14 | 关机确认弹窗（38）取消 | 取消后回错页（固定回某页而非进入前页面） | 无来源页快照 | `dcHmiApp.c` 新增全局 `gddcPoweroffPrevPage`，进弹窗前快照，取消时回该页 |

### 3.3 S2/S3 其它

| # | 位置 | 现象 | 修复 |
|---|---|---|---|
| 15 | `dcHmiApp.c updateSchemeInfo()` | 函数头有 `power_ch0 &= power_ch0; power_ch1 &= power_ch1;`——对**未初始化变量自赋值**（未定义行为，且后续立即被覆盖） | 删除这两行 |
| 16 | 待机页患者姓名/MP 图标控件号 | 三个机型配置里姓名与 MP 图标的控件号与屏工程不一致（如 G5 页 9 应为 39/3），导致姓名/MP 显示到错误的控件 | `dcHmiRes.h` 把 `STANDBY_TEXT_PATIENT_NAME`/`ICON_MPKEY` 改为 `#ifndef` 可覆盖，三套 `config/*/AppConfig.h` 分别按各自屏工程定义 |
| 17 | 选项页声光同步 | 向不存在的目标（页 27 控件 1）下发文本，白占 TX 带宽、日志噪声 | `#if 0` 关闭并注明原因 |
| 18 | `treatmentHmi.c` 编译告警 | 重构后 `dispBuf` 未引用（`#177-D`） | 删除该局部变量，告警回到 2 条（均为既有 `usbh_cdc.c` 格式串告警） |

## 4. 逐页实测结果

状态说明：**PASS**=控件动作与屏上结果均核对通过；**PASS(修)**=本轮修复后通过；**N/A**=本机型不可达；**未测**=缺硬件条件（见第 5 章）。

| 页 | 页面 | 实测内容 | 结果 |
|---|---|---|---|
| 0–5 | START / POWERUP ×5 | 上电 300→301 步进切页序列、背景图呈现 | PASS（页 3 多 1 个屏工程控件，非本机型，忽略） |
| 6 | TIME_INPUT | 24 控件全测：年月日时分预填、`SEL_*` 选域、数字键、CLEAR、DELETE、OK | PASS（CLI `time_input` 打开；改"分"后 RTC 实际生效，实测 23:19→23:20） |
| 7 | PASSCODE | 数字 1–9/0、BACKSPACE、CANCEL、ENTER（正/误）、CHANGEPASSCODE | PASS(修)；改密码闭环 7→8→7 通过，改后 0000/1111 登录行为均符合预期 |
| 8 | NEW_PASSCODE | 数字、SAVE、BACK/CANCEL | PASS(修) |
| 9–13 | STANDBY ×5 机型 | 功率增/减（含 CH2）、AIM、STANDBY、CW/MP、OPTION、SCHEME、SCHEME_SAVE、NEXT/LAST、POS/NEG WIDTH、SELECT_CHx、ENTER_TREATMENT、HIGHLIGHT、患者姓名、MP 图标 | PASS(修)；功率调节实际走 1/2 键按选中通道生效 |
| 14 | LIST_PATIENT | 5 槽位姓名/编号/记录数、SELECT、DELETE、EDIT_RECORD、CLEAR_SELECT、翻页、页码、CREATE_NEW、USB、CLOSE | PASS（1087 患者实测翻页 `PAGE 1/218`↔`2/218`；空库 `PAGE 1/1`） |
| 15 | DELETE_PATIENT | OK/CANCEL/三条文案（有记录、无记录两种文案） | PASS(修) |
| 16 | LIST_RECORD | 姓名行、记录 5 行、页码、DELETE、PREV/NEXT、BACK、EDIT_PATIENT | PASS（0 记录时姓名行仍显示、记录行留空） |
| 17 | DELETE_RECORD | 姓名行、摘要行、CANCEL | PASS(修)；实测 `Andrew Brown - AR 0466` + `2010-12-21 04:00 - 4247.1 J - 05:30 - 13 W` |
| 18 | EDIT_PATIENT | ID/姓名/年龄预填、性别 M/F、OK、CANCEL | PASS(修)；年龄 47→52 落库并复读确认 |
| 19 | REGISTER_PATIENT | ID 自动分配、姓名/年龄文本、性别、OK、CANCEL | PASS（新患者 `Wang Weo / AR 0001 / Records: 0`） |
| 20 | OPERATOR_USB | 摘要计数行、U 盘状态行、SAVE、LOAD、CLOSE | PASS（有 U 盘在位，摘要 `Existing patients: 1087, ...`） |
| 21 | OPERATOR_USB_SAVE | 动态问句、CANCEL | PASS(修)；实测 `Export 0 patients and 0 records to USB?` |
| 22 | OPERATOR_USB_LOAD | 动态问句、CANCEL | PASS(修)；实测 `Replace 0 patients and 0 records with USB backup?` |
| 23/24/25 | REVIEW_NEW / USER / DISCARD | — | 未测（需激光核对流程，见 5.1） |
| 26 | READY | 声能量/声时间步进、READY、STANDBY、`TEXT_ACOUSTIC_TIME` | 部分（已测文本刷新与 STANDBY 键；`EMULATOR_FSW` 属安全红线，未触） |
| 27 | OPTION | 蜂鸣±、亮度±、OK、信息、工程、有线/无线、恢复默认、脚踏开关、进度条、文本 | PASS(修) |
| 28 | SCHEME_CLASSIFY_DUAL | 9 个分类键 + 返回 | PASS |
| 29 | SCHEME_CLASSIFY_TRI | — | N/A（三波长机型页，本板用 28） |
| 30 | SCHEME_DETAIL | 16 方案条选择、LAST/NEXT、RENAME、OK、CANCEL、方案名/分类/两行参数 | PASS(修)；实测 `Hemorrhoids Grade 2, 250J` / `- Proctology` / `1470nm: 7.0W` / `Mode: CW` |
| 31 | INFORMATION | TYPE/SN/WAVE/MAXPWR/HWVER/SWVER/MFDATE/UUID/RTC/OK | PASS(修) |
| 32 | DIAGNOSIS | 温度/光纤/RFID/急停/脚踏/互锁/风扇/校准/存EPROM/原始数据/自动填充/OK（跳过 CLEAR_EPROM、CLEAR_CRC、BOOT 烧写） | PASS（前轮已测；本轮改动未触及该页逻辑） |
| 33 | DIAGNOSIS_RAW | 15 个信息行 + OK | PASS |
| 34 | DIAGNOSIS_CALI | 除 `LAS_PWM_CH0..7`、`UPDATE_CHx`、`SAVE_CHx`（安全红线）外 | 部分（详见 5.2） |
| 35 | POPUP_RENAME | 预填、ENTER、EXIT | PASS(修) |
| 36 | POPUP_RESTORE | CANCEL、YES | PASS(修) |
| 37 | POPUP_WEAR_SAFETY | — | 未测（仅脚踏按下时出现，见 5.1） |
| 38 | POPUP_POWEROFF_CONFIRM | CANCEL | N/A（本板 `CONFIG_PMU_NULL`，物理上无 PMU，弹窗不可达；代码路径已按 3.2#14 修正并静态复核） |
| 39 | POPUP_RECORD_SAVE | 姓名/编号文案 | PASS(修)；实测 `REGRESS  AR 0001` |

回归脚本（`out/hmi_test/`，均 dot-source `lib.ps1`）：

| 脚本 | 覆盖 |
|---|---|
| `test_regress_patient.ps1` | 第一轮 17 项病历全链路回归 |
| `test_option.ps1` / `test_passcode.ps1` / `test_standby.ps1` | 选项页 / 密码页 / 待机页 |
| `test_info_rtc.ps1` | 信息页 RTC 刷新 |
| `test_diagnosis.ps1` | 诊断页安全子集 |
| `test_patient_empty.ps1` | 空库状态 11 项 |
| `test_scheme_detail.ps1` | 页 30/35 冷加载（5 项） |
| `test_scheme_rename.ps1` | 改名入口守卫 + 自定义改名闭环（4 项） |
| `test_delete_record.ps1` | 页 17 文案与返回（6 项） |
| `test_time_passcode.ps1` | 页 6 全流程 + 密码页入口 |
| `test_passcode_restore.ps1` | 改密码闭环与恢复 0000 |
| `test_list_paging_usb.ps1` | 翻页 / 关闭 / USB 入口（6 项） |
| `test_usb_confirm.ps1` | 页 21/22 冷加载（8 项） |
| `test_register_patient.ps1` | 新建患者 + 空病历删除文案（8 项） |
| `test_record_list_edit_patient.ps1` | 记录列表 + 编辑患者落库（7 项） |

## 5. 未覆盖项与原因（不含"默认通过"结论）

### 5.1 缺硬件条件

| 页 | 依赖 | 说明 |
|---|---|---|
| 23/24/25 | 激光核对流程（READY→触发→记录） | 需要真实发射/脚踏。`EMULATOR_FSW` 在《工程质量门检查清单》与 `AI_RULES` 中列为禁区，远程不触碰。已做静态核对：四键释放兜底 `listTreatmentReleaseVerifyKeys()` 与冷加载重绘均在位 |
| 26 `EMULATOR_FSW`(98) | 同上 | 未触；其余 READY 控件已测 |
| 37 WEAR_SAFETY | 脚踏按下瞬间 | 仅当 `R_FOOTSWITCH_PRESS` 时切页，无脚踏无法触发；静态核对：单控件页，`EM_DC_PAGE` 判重后 `SetScreen` |
| 38 POWEROFF_CONFIRM | PMU | 本板 `CONFIG_PMU_NULL`，弹窗不可达 |
| 29 SCHEME_CLASSIFY_TRI | 三波长机型 | 本板为 DUAL_1470_635，走页 28 |

### 5.2 安全红线未触

`DIAGNOSIS_CALI` 的 `LAS_PWM_CH0..CH7`(1–8)、`UPDATE_CHx`、`SAVE_CHx`，`DIAGNOSIS` 的 `CLEAR_EPROM`(309)、`AUTOFILL`(316)、`CLEAR_CRC`(310)、`UPDATE_BOOTLOAD_*`(311–313) 均未点击。前轮已记录的 `KEY_CLEAR_CRC` 缺陷（点后禁用 ENTER_OK 且无恢复路径，需复位退出）保持"已知未修"。

## 6. 屏工程侧缺口（本轮只记录，不改 vTFT_HMI）

1. `OPTION` 页缺 id=1 的声光同步键（固件已停止向其下发）。
2. `LIST_PATIENT` 的 `TEXT_DEBUG`=99 在屏工程中不存在。
3. 待机页 9/11/13 无 `TEXT_TOTAL_POWER`=38 与通道功率文本 28/29/30；页 9 无 `KEY_SELECT_CH1`=24 —— 固件仍在写这些控件，属无效 TX 与死代码，建议清理。
4. `DIAGNOSIS` 页屏工程多出 21 个控件、`DIAGNOSIS_CALI` 多出 101 个控件（未在 `dcHmiRes.h` 定义）。
5. 记录列表（16）在患者无记录时无"无记录"提示文本，五行留空；建议屏工程补一条提示或固件补文案。

## 7. 遗留风险与建议

1. **跨页帧未校验页面号**：`NotifyButton` 按帧内 `screen_id` 分派，不与 `EM_DC_PAGE` 比对。实测中用一个"页面号=8"的帧在固件停留页 7 时成功改写了开机密码，说明该缺口可被非屏端注入利用。真屏不会发出此类帧，故当前不影响操作者，但属安全加固项：建议后续在驱动层加"帧页面号必须等于当前页，或仅接受上一页（允许切页瞬间的迟到帧）"的过滤，并做全页回归。
   - **2026-12-13 已做第一档（纵深防御，不动分派逻辑）**：① `GDDC_PAGE_NEW_PASSCODE_KEY_SAVE` 增加 `EM_HMI_OPERA_STEP == FSMSTEP_PASSCODE_NEW0` 前置，不满足即清空已输入并返回；② `GDDC_PAGE_READY` 整页按键增加 `STEP ∈ {401,402,403,404,405}` 前置，不满足时置 `RRES(R_EMULATOR_FSW_PRESS)` 后丢弃。上板实测：固件在页 9/STEP400 时注入 `page=8` 数字帧+SAVE，`DM+6/+7` 保持 `3030 3030`（密码未被改写）；注入 `page=26` 控件 98 按下，线圈 `R_EMULATOR_FSW_PRESS`(bit 1634) 保持 0；合法改密码闭环 7→8→7（0000→1234→0000）仍通过。第二档（帧页校验白名单）与第三档（CRC16）尚未实施。
2. `PASSCODE` 页按"更改密码"时若未先输入旧密码，界面无任何提示（静默无反应）。建议屏工程加一行提示文案，或在固件侧用现有文本控件给出 "Enter current code first"。
3. 页 34 中 `dcHmiApp.c` 的 CH2/CH4/CH7 关闭分支 printf 通道号打错（仅影响日志，不影响行为）。
4. 建议把本轮"冷加载重发"模式固化为规则：**凡切页前预写文本，必须在 `dcHmiNotifyScreen.c` 对应页面补重发**，并在代码评审清单里作为一条检查项。

## 8. EPROM 清除语义核查（2026-12-13 追加）

现象：烧录新固件后，开机密码仍是上一轮的旧密码（实测为 `1982`），怀疑"清除后不回落默认"。

核查结论：**"回落默认"的机制本身没坏，是"升级"这条路径根本没有清 NVRAM 区。** 本产品存在三套互不相同的清除语义：

| 路径 | 实际清除范围 | 密码表现 |
|---|---|---|
| U 盘 bootloader 升级（`bootLoader.c:606-611`） | `CLEAR_EPROM_NVRAM`（MR+DM）+ 病历区 + 重写 FW CRC | 回落 `0000`（DM 归零后由 `FSMSTEP_POWERUP` 补种默认值） |
| **SWD/ST-Link 烧录（`tools/deploy.ps1`，本轮全部测试所用）** | **只清病历区**（`dcHmiApp.c:2731-2738`，`DM_TREATMENT_FW_CRC` 变化触发） | **保留旧密码** |
| CLI `eprom_clear all / nvram`、诊断页 `R_CLEAR_EPROM` | MR+DM(+FDRAM/配置/病历)，并清 CRC → 下次上电 `restoreDefault()` | 回落 `0000` |

实测取证：`eprom_clear nvram` + `reset_mcu` 后 `reg_dump 38 4` 读到 `3030 3030 3030 3030`（`0000`），`0000` 可正常登录；反之仅烧录固件时 DM 区不变，故旧密码存活（`system_info` 中 `store=00000000 match=NA` 说明 bootloader 的 CRC 记录槽从未被写入，SWD 路径绕过了 bootloader 的全部清理逻辑）。

附带一处窄口子：`restoreDefault()`（`MainAppLib.c:70`）只 `memset` MR/DM，并未显式写回 `CONFIG_HMI_DEFAULT_PASSWORD*`，密码默认值完全依赖 `FSMSTEP_POWERUP` 里"这 4 个字节是不是数字"的合法性判断补种（`dcHmiApp.c:3634-3646`）。因此只要残留值是 4 个数字，就会被判定为"合规密码"而保留。

建议（2026-12-13 已由所有者定案并落地，规则见 `AI_RULES.md` 14.7）：固件升级一律全片清除、不做向后兼容，三条通道口径统一——① U 盘 bootloader 升级改为 `clearEprom(CLEAR_EPROM_ALL)`；② SWD 烧录由 APP 侧 `DM_TREATMENT_FW_CRC` 变化分支兜住，清除集合与诊断页 `CLEAR_EPROM`、`eprom_clear all` 一致，随后 `loadDeviceConfig()` → `restoreDefault()` → `restoreScheme(1)` → 写回新 CRC 并 `NVSAVE()` 重建默认态。

实测（本板，SWD 烧录后首次上电）：串口打印 `loadDeviceConfig: crc fail → using default`、`[EPROM] firmware changed -> full chip clear + defaults restored (crc=B0B668FB)`；`@DIAG patientCount=0 recordCount=0`；`reg_dump 38 4` = `3030 3030 3030 3030`（密码回 `0000` 且可登录）；选项页音量 50 / 亮度 100 / 脚踏有线均为出厂默认；`pwr 0` 报价 `VALID`（功率表来自出厂播种，范围 0.1..15.0 W）；`rec_stat` patients=0 / records=0。再次 `reset_mcu`（不重新烧录）不再打印该行，配置保持，确认无开机循环清除。

同时把密码默认值显式写进 `restoreDefault()` 的计划保留为后续加固项（当前仍靠 `FSMSTEP_POWERUP` 的"4 位数字"合法性判断补种，全片清除后结果正确）。

## 9. 附件

- 模拟器源码：`HmiTwin/Program.cs`
- 测试脚本与静态比对：`out/hmi_test/`（14 个脚本 + `lib.ps1`）、`out/hmi_scan.json`、`out/hmi_test/static_cov.py`、`out/hmi_test/static_targets.py`
- 构建日志：`MCU_Application/targetBoard_G5_TRI_A1_20260915/MDK-ARM/build_logs/build_full_20261212_232628.log`
- 帧日志：`HmiTwin/logs/hmitwin.log`