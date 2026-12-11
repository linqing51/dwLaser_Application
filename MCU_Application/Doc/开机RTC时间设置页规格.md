# 开机 RTC 时间设置页规格（`GDDC_PAGE_TIME_INPUT`）

> 范围：主力板 `G5_TRI_A1_20260915` 开机流程。事实源为代码与本文件；与 `AI_RULES.md` 冲突时以后者为准。

## 1. 触发与判据

- 页面 ID `6`；开机自检通过、等待密码输入延时结束后判定。
- 判据：本次上电 RTC 备份域魔法字丢失（`BKP_DR19` 不等于 `0x52544346`）即视为 RTC 电池掉电，由 `RtcMarkBackupLostAtBoot()` 记账；HMI 用 `RtcBackupLostAtBoot()` 查询。
- 掉电：进入本页输入年月日时分；未掉电：保持原流程直接进入 `GDDC_PAGE_PASSCODE`（`7`）。
- 检测点在板级 `Core/Src/rtc.c` 的 `Check_RTC_BKUP`，位于 `MX_RTC_Init` 写入默认时间之前；备份域未掉电时不改写任何时间。

## 2. 控件（与 `vTFT_HMI/GDDC_PAGE_TIME_INPUT.tft` 一致）

| 控件 | ID | 名称 | 作用 |
| --- | --- | --- | --- |
| 年显示 | 20 | `GDDC_PAGE_TIME_INPUT_TEXT_YEAR` | 4 位补零 |
| 月显示 | 21 | `GDDC_PAGE_TIME_INPUT_TEXT_MONTH` | 2 位补零 |
| 日显示 | 22 | `GDDC_PAGE_TIME_INPUT_TEXT_DAY` | 2 位补零 |
| 时显示 | 23 | `GDDC_PAGE_TIME_INPUT_TEXT_HOUR` | 2 位补零 |
| 分显示 | 24 | `GDDC_PAGE_TIME_INPUT_TEXT_MINUTE` | 2 位补零 |
| 结果显示 | 25 | `GDDC_PAGE_TIME_INPUT_TEXT_SUMMART` | 操作结果提示（白字绿底，居中） |
| 选择年 | 13 | `GDDC_PAGE_TIME_INPUT_KEY_SEL_YEAR` | 选中“年” |
| 选择月 | 14 | `GDDC_PAGE_TIME_INPUT_KEY_SEL_MONTH` | 选中“月” |
| 选择日 | 15 | `GDDC_PAGE_TIME_INPUT_KEY_SEL_DYA` | 选中“日” |
| 选择时 | 16 | `GDDC_PAGE_TIME_INPUT_KEY_SEL_HOUR` | 选中“时” |
| 选择分 | 17 | `GDDC_PAGE_TIME_INPUT_KEY_SEL_MINUTE` | 选中“分” |
| 确认 | 18 | `GDDC_PAGE_TIME_INPUT_KEY_OK` | 校验并写入 RTC |
| 数字 | 1~9、10 | `GDDC_PAGE_TIME_INPUT_KEY_NUM_1`~`NUM_9`、`NUM_0` | 输入数字 |
| 清空 | 11 | `GDDC_PAGE_TIME_INPUT_KEY_CLEAR` | 清空当前选中输入框 |
| 退格 | 12 | `GDDC_PAGE_TIME_INPUT_KEY_DELETE` | 清除当前位数值 |

- 屏幕工程须与固件同版本烧录：`OK=18`、SEL 键 `13`~`17` 为本页新增编号，旧屏幕工程会错位。

## 3. 交互规则

- 进入页面：预置值取固件构建时刻（`RtcGetBuildDateTime()`），当前选中字段为“年”，五个字段“本次已输入位数”清零。
- `SEL`：切换选中字段；该字段保留当前显示值，但本次已输入位数清零，下一次数字键从头输入（首键替换预置值）。
- 数字键：在选中字段内左移追加一位；每次追加前按实际有效范围校验，越界按键被丢弃、显示值保持不变，并在结果框显示 `OUT OF RANGE`，下一次有效操作自动清除该提示。
  - 年 `2000`~`2099`；月 `1`~`12`；日按当前年/月的实际天数（含闰年）；时 `00`~`23`；分 `00`~`59`。
  - 校验的是“该前缀加剩余位数能否落入有效范围”，因此月首位只接受 `0/1`、时首位只接受 `0/1/2`、分首位只接受 `0`~`5`，日首位按当月最大天数限制（如 2 月不接受首位 `3`）。
- 改年或改月后，若已显示的“日”超过当月实际最大天数，自动收敛到当月最后一天（如 31 日改到 2 月变为 28/29 日），保证显示值始终是实际存在的日期。
- 满位（年 4 位、其余 2 位）后忽略后续数字；显示按字段位数补零。
- `CLEAR`：选中字段清零（年显示 `0000`，其余显示 `00`）；`0` 只作为编辑中间值，`OK` 仍按实际范围校验。
- `DELETE`：退掉选中字段最后一位；未输入过时保持预置值不变。
- `OK`：调用 `RtcSetUserDateTime()` 校验并写 RTC（秒固定写 `0`，星期由 `RtcSetDateTime()` 计算），结果写入 `GDDC_PAGE_TIME_INPUT_TEXT_SUMMART`：
  - 成功：显示 `TIME SET OK`，进入 `FSMSTEP_TIME_INPUT_DONE` 停留 `CONFIG_TIME_INPUT_OK_HOLD_MS`（默认 1000 毫秒），满后清空密码输入缓存并切到 `GDDC_PAGE_PASSCODE`，按原密码流程继续。
  - 早于构建时刻：显示 `EARLIER THAN BUILD TIME`，留在本页可重新输入。
  - 日期/时间非法或写入失败：显示 `INVALID DATE/TIME`，留在本页可重新输入。
- 结果提示停留期间（`FSMSTEP_TIME_INPUT_DONE`）屏蔽本页按键；若停留期间页面被软关机确认等流程切走，则不再执行切页。
- 进入页面时清空 `GDDC_PAGE_TIME_INPUT_TEXT_SUMMART`，避免残留上次结果。
- 页面只处理按下（`state=1`），不做长按/连发。

## 4. 校验规则（`RtcSetUserDateTime()`）

- 24 小时制：时 `0`~`23`，分 `0`~`59`。
- 日期必须存在：年 `2000`~`2099`，月 `1`~`12`，日按当月天数（含闰年）。
- 输入时刻不得早于固件构建时刻（按年/月/日/时/分逐级比较，同一分钟允许）。
- 校验失败：留在本页，不改 RTC，结果文字写入 `GDDC_PAGE_TIME_INPUT_TEXT_SUMMART`，同时输出串口日志。

### CLI 强制触发（测试/产线）

- 命令：`time_input`（无参数），实现于 `sPlcPort/sPlcCli.c`，只置位 `timeInputRequestPage()` 请求，由 `dcHmiLoop` 下一拍消费。
- 命令：`time_input set <yyyy> <mm> <dd> <hh> <mi>`（5 个十进制参数），仅当页面已激活（`FSMSTEP_TIME_INPUT`=304 且 `EM_DC_PAGE`=6）时生效；值经 `timeInputRequestApply()` 排队，由主循环填入本页输入缓存、刷新显示并调用与屏幕 `OK` 完全相同的 `timeInputConfirm()`，再回读 `timeInputApplyStatus()` 给 CLI（`1` 成功 / `2` 早于构建时刻 / `0` 非法或写入失败 / 超时无响应）。用于脚本化验证成功、早于构建、非法三类分支；成功同样显示 `TIME SET OK`、停留 1 秒后回密码流程。
- 两条命令均只走页面 `OK` 的既有校验路径，不绕过 `RtcSetUserDateTime()`，不修改 RTC 备份域掉电魔法字。
- 放行条件：仅开机密码阶段（`FSMSTEP_WAIT_ENTER_PASSCODE` = 300 或 `FSMSTEP_PASSCODE_INPUT` = 301）；已在页内返回 `already active`；其他状态（待机、治疗、密码修改、提示停留等）返回 `rejected` 并带当前 `step`，不切页、不打断流程。
- 不修改 RTC 备份域魔法字、不写时间：时间仍由本页 `OK` 校验后经 `RtcSetUserDateTime()` 写入。
- 用途：有电池且持续通电的测试板无法自然出现掉电路径时，复现页面 6 的输入、校验、结果提示与跳转流程。

## 5. 实现位置

- `sPlcPort/sPlcRtc.c`：`RtcMarkBackupLostAtBoot()` / `RtcBackupLostAtBoot()` / `RtcGetBuildDateTime()` / `RtcSetUserDateTime()`；`RtcInitTimeDefault()` 与预置值共用 `prvGetBuildDateTime()`。
- `sPlc/sPlc.h`：上述接口声明。
- `targetBoard_G5_TRI_A1_20260915/Core/Src/rtc.c`：`Check_RTC_BKUP` 内标记掉电。
- `MainApp/dcHmiApp.c`：页面状态、显示、输入、校验、结果提示、切页；`FSMSTEP_WAIT_ENTER_PASSCODE` 分支、`FSMSTEP_TIME_INPUT` 等待分支、`FSMSTEP_TIME_INPUT_DONE` 停留分支；`NotifyScreen` 冷加载补发；`timeInputRequestPage()`（置位请求）、`timeInputRequestApply()`/`timeInputApplyStatus()`（CLI 提交数值与回读结果）与 `timeInputRequestLoop()`（主循环消费）。
- `sPlcPort/sPlcCli.c`：`time_input` 命令（阶段校验与拒绝反馈）及 `set <yyyy> <mm> <dd> <hh> <mi>` 子命令（参数可变，命令表参数数 `-1`）。
- `MainApp/dcHmiNotifyButton.c`：`GDDC_PAGE_TIME_INPUT` 按键分发到 `timeInputHandleKey()`。
- `MainApp/dcHmiApp.h`：`FSMSTEP_TIME_INPUT = 304`、`FSMSTEP_TIME_INPUT_DONE = 305` 与接口声明。
- `config/G5_TRI_A1_20260915/AppConfig.h`：`CONFIG_TIME_INPUT_OK_HOLD_MS`（默认 `1000` 毫秒）。

## 6. 其他维护板现状

- 仅主力板 `G5_TRI_A1_20260915` 的 `rtc.c` 已接入掉电标记；其余维护板未接入，`RtcBackupLostAtBoot()` 恒为 `0`，开机流程保持原样、不进入本页。多板推广时按板补 `Check_RTC_BKUP` 标记即可，HMI 层无需改动。

## 7. 变更记录

- 2026-12-09：新建本页规格并落地固件实现；`Full` 构建 0 error（2 条 USB 基线 warning），行为待上板验证（掉电/未掉电/边界时间/写入后回密码流程）。
- 2026-12-09（追加）：新增结果显示框 `GDDC_PAGE_TIME_INPUT_TEXT_SUMMART`（`25`）——成功显示 `TIME SET OK` 并停留 `CONFIG_TIME_INPUT_OK_HOLD_MS`（1000 毫秒）后回密码页，失败分别显示 `EARLIER THAN BUILD TIME` / `INVALID DATE/TIME`；`RtcSetUserDateTime()` 返回值细化为 `1/2/0`；新增 `FSMSTEP_TIME_INPUT_DONE`。
- 2026-12-09（追加）：新增 CLI `time_input`，在开机密码阶段强制进入本页，供有电池/未掉电的测试板复现页面流程；只置位请求、不改掉电判据、不写 RTC，非密码阶段拒绝执行。
- 2026-12-10（上板验证）：CLI `time_input` 首版把 16 位 FSM 状态读进 `uint8_t`，300/301 比较恒不成立、切页不生效；改为 `uint16_t` 后实测——首条 `request queued`、第二条 `already active (step=304)`、`EM_HMI_OPERA_STEP=304`、`EM_DC_PAGE=6`；复位后回 `301`/`7`。页面内 `OK` 写 RTC 与成功停留 1 秒仍待屏幕按键人工验证。
- 2026-12-10（追加 `set` 子命令并完成三分支实测）：新增 `time_input set <yyyy> <mm> <dd> <hh> <mi>`，与屏幕 `OK` 共用 `timeInputConfirm()`。实测结果：`2026-12-10 16:30` → 串口 `time set to ...`、CLI `OK`、`rtc_get=2026-12-10 16:30:07`，约 1 秒后 `EM_HMI_OPERA_STEP` 自动回 `301`、`EM_DC_PAGE` 回 `7`；`2026-01-01 00:00` → `EARLIER THAN BUILD TIME`，留 `304`/`6`；`2026-13-10 12:00` 与 `2027-02-30 12:00` → `INVALID DATE/TIME`，留 `304`/`6`；失败期间 `rtc_get` 不变。`2026-02-30` 因早于构建时刻先命中 `2` 分支（校验顺序：先比构建时刻，再校验日期合法性）。
- 2026-12-10（追加输入范围实时限制）：五个字段选择键五选一锁存（进入默认“年”、重复按同字段保留已输入数字）；数字键追加前按 `RtcSetUserDateTime()` 的实际范围校验，越界键丢弃并在 `TEXT_SUMMART` 显示 `OUT OF RANGE`；改年/月自动把日收敛到当月实际天数。`Inc` 构建 0 Error/0 Warning，范围限制后待上板按键验证。
