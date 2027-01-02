# AI 速查卡（事实索引，不是规则）

> 用途：把每次开工都要重新 grep 一遍的项目事实集中在一页，避免反复探索浪费往返。
> 定位：**这里只是事实与指针**；任何行为约束以 `AI_RULES.md` 为唯一权威，冲突时以 `AI_RULES.md` 为准。
> 维护：本文件每条事实都必须在改动后同步回写，并更新“核对日期”。发现过期立即修正，不要让这里变成第二个过期规格。
> 核对日期：2026-12-31（本轮：boot 侧 `targetBoard_M450_RASPI_1V0` 于 2026-12-31 自旧名 `targetBoard_M450_RASPI_20260106` 改名，按所有者裁决，boot 侧随 app 侧一起暂时停止维护；AI_RULES 13.1 维护集合移除 boot 1V0、状态表更新为 app+boot 两侧，AGENTS.md/速查卡/缺陷台账同步修订；此前 2026-12-28：所有者通知 bootloader 侧收口：删除已停更的旧 bootloader 工程（1569 文件）、boot M450 2V0 目录改名为 `targetBoard_M450_RASPI_2V0` 并入库纳入维护集合；同日前序：删除废弃/停更目录（`f3aed75a`，1556 文件）并清理在用规则/入口/速查卡/审计口径：9.1 只留两屏幕工程目录、13.1 状态表移除已删行，残留目录已彻底移除，机检复跑通过；此前同日：M450 app 目录改名收口为 `targetBoard_M450_RASPI_1V0`/`targetBoard_M450_RASPI_2V0` 并新增 `targetBoard_M450_RASPI_3V0` 占位；AI_RULES 13.1 增维护状态表：EC_Application 永久停更并废弃、vTFT_Bootload 永久停更未废弃、G5_A0/G5_A1/G5_TRI_A1（app+boot）与 G9_A1/G9_TRI_A1_RASPI/M12_A1（app+boot，与 EC 废弃 M12 区分）暂时停止维护；此前 2026-12-21：复核修正 F-01/F-02 文本，并按授权修正 AI_RULES 0.9 的 F-03；此前 2026-12-20：清退 BOM 历史欠账，6.1 原 ① 命名分叉（boot SURGI、HMI 635 页名）收口，25.8 拆分 `/health` 与 `/v1/models` 双超时口径，`-CheckRefs` 支持显式历史引用；此前同日：废弃 HMI 的 63 张 RGB565 PNG 待办并停用 `tools/hmi565_dither.py`；`tools/hmi565/Hmi565.cs` 与原理图 `SCH_Schematic_2026-12-13.pdf` 已随 `a3d9da83` 入库；质量门 6.1 编号引用改由 `tools/rules_index.ps1 -CheckRefs` 校验；此前 §8 工具参数中性化：检索入口 `Grep -n`+`head_limit` 改为 `grep`+`read` offset/limit，适配工作方 AI 切换，规则实质未变；此前 2026-12-13：增补 `tools/hmi565_dither.py` HMI 图片 RGB565 抖动工具入口；开机 RTC 掉电时间设置页 `6` 的交互事实、RASPI 系列纳入维护序列、第四轮复核修复）

## 1. 仓库与构建

| 项 | 值 |
| --- | --- |
| 主线 | `master`（`run_treatment` 已冻结，tag `frozen/run_treatment`） |
| 维护集合（第13章 13.1） | 主力板 `MCU_Application/targetBoard_G5_TRI_A1_20260915`；RASPI 系列 app：`targetBoard_M450_RASPI_2V0`（原 `targetBoard_M450_RASPI_2V0_20260703`）、`targetBoard_M450_RASPI_3V0`（仅 CubeMX 配置/原理图占位，无源码工程）、`targetBoard_G5_TRI_A1_RASPI`、`targetBoard_FreeRTOS_6M3S_RASPI_A1_20260519`；bootloader：`MCU_Bootloader/targetBoard_M450_RASPI_2V0`（2026-12-28 改名入库；2026-12-29 补齐 CubeMX 裁剪源码工程并接入 bootLoader/共享驱动，编译通过待上板验证）、`.../targetBoard_6M3S_RASPI_A1_20260519`；板级层：`sPlcPort/M450_RASPI_2V0`、`sPlcPort/CORE_6M3S_JL_FC_1470_1940`、`config/LYPE_2V0_M450`、`config/6M3S_JL_FC` |
| 维护状态表（13.1，AI 无需扫描/不修改/不删文件） | `EC_Application/`（永久停更并废弃，含 `EC_Application/targetBoard_M12_A1`）、`vTFT_Bootload/`（永久停更未废弃）、`targetBoard_G5_A0`/`targetBoard_G5_A1`/`targetBoard_G5_TRI_A1`（app+boot 两侧）、`targetBoard_M450_RASPI_1V0`（app+boot 两侧，boot 侧于 2026-12-31 自旧名改名）、`targetBoard_G9_A1`/`targetBoard_G9_TRI_A1_RASPI`/`targetBoard_M12_A1`（app+boot 两侧，与 EC 下废弃的 M12 区分）＝暂时停止维护；主力板仍为 `targetBoard_G5_TRI_A1_20260915` |
| 工程文件 | `MCU_Application/targetBoard_G5_TRI_A1_20260915/MDK-ARM/targetBoard_G5_TRI_A1_20260915.uvprojx` |
| Keil | 开工前实时探测（注册表 Keil MDK `Path` → 安装根下逐目录找 `UV4.exe`，见 `AI_RULES` 第16章），仓库内不记录本机路径 |
| 构建日志 | 同目录 `build_logs/`，每次构建一个新文件 |
| 版本头 | `MCU_Application/config/version_generated.h`（git-ignored，Before Build 由 `python ..\..\config\gen_version.py --target app` 生成；完整形态以 AI_RULES 第 19 章第 7 条为唯一源） |
| 基线（仅主力板 G5，2026-12-03 时点参考基线，非判据，以最新 Keil 日志与 .map 实测为准） | 0 Error / 2 Warning（`usbh_cdc.c` #225-D 固定基线），`Code=324612 / RO=206796 / RW=1804 / ZI=122244` |
| 端口 | G5：调试 USART3 115200 8N1；HMI USART1，波特率运行期可配；调试器 ST-LINK。M450 系列主机侧：触摸屏接口接 COM1、调试串口接 COM2（M450 2V0 固件侧 DEBUG=UART5/huart5、GDDC=USART3/huart3）；调试器 CMSIS-DAP（非 ST-LINK，工具须按 board 选择调试器） |

构建命令（必须带 `-WorkingDirectory`，否则报 C3904U）：

```powershell
# 迭代：只编改动文件（秒级）
tools\build.ps1 -Mode Inc
# 交付：全量 Rebuild + 出 hex + 尺寸
tools\build.ps1 -Mode Full
# 构建+烧录+复位（按板选择调试器：G5 走 ST-LINK，M450 2V0 走 CMSIS-DAP + OpenOCD）
tools\deploy.ps1 -Mode Full -Board g5
tools\deploy.ps1 -Mode Full -Board m450_2v0 -Target app
tools\deploy.ps1 -Mode Full -Board m450_2v0 -Target boot
# 编码与风格机检（0 违规才算过门，项数与结果以 tools/audit_rules.ps1 当次输出为准）
tools\audit_rules.ps1 -ShowPass
# RTOS 栈/堆守卫（CubeMX 重新生成后先跑；build.ps1 已自动执行 -Fix）
tools\rtos_guard.ps1
```

## 2. HMI 页面 ID（`MainApp/dcHmiRes.h`）

`0` START｜`6` TIME_INPUT｜`7` PASSCODE｜`9`~`13` STANDBY（按激光配置，TRI_1470_980_635 = `12`）｜`14` LIST_PATIENT｜`15` DELETE_PATIENT｜`16` LIST_RECORD｜`17` DELETE_RECORD｜`18` EDIT_PATIENT｜`19` REGISTER_PATIENT｜`20` OPERATOR_USB｜`21` USB_SAVE｜`22` USB_LOAD｜`23` REVIEW_TREATMENT_NEW｜`24` REVIEW_TREATMENT_USER｜`25` DISCARD_TREATMENT｜`26` READY｜`27` OPTION｜`28`~`30` SCHEME_*｜`31` INFORMATION｜`32`~`34` DIAGNOSIS_*｜`35` RENAME｜`36` RESTORE｜`37` WEAR_SAFETY｜`38` POWEROFF_CONFIRM｜`39` POPUP_RECORD_SAVE

- 当前页存在 `NVRAM0[EM_DC_PAGE]`；判断“现在在哪一页”读它，别自己维护状态变量。
- 开机入口：备份域（RTC 电池）掉电由 `RtcBackupLostAtBoot()` 判定——掉电先到 `6` 输入年月日时分（不早于固件构建时刻 `RtcGetBuildDateTime`），保存成功显示 `TIME SET OK` 停留 1 秒后回 `7` 密码流程；未掉电直接 `7`（`FSMSTEP_WAIT_ENTER_PASSCODE` → `FSMSTEP_TIME_INPUT`/`FSMSTEP_TIME_INPUT_DONE` / `FSMSTEP_PASSCODE_INPUT`）。
- 核对页双页模型：`23` 未选患者（本页建患者并存记录）、`24` 已选患者（只读展示，记录归其名下）。

## 3. 关键控件 ID

- 时间设置页 `6`：`13` `GDDC_PAGE_TIME_INPUT_KEY_SEL_YEAR`｜`14` `GDDC_PAGE_TIME_INPUT_KEY_SEL_MONTH`｜`15` `GDDC_PAGE_TIME_INPUT_KEY_SEL_DYA`｜`16` `GDDC_PAGE_TIME_INPUT_KEY_SEL_HOUR`｜`17` `GDDC_PAGE_TIME_INPUT_KEY_MINUTE`｜`18` `GDDC_PAGE_TIME_INPUT_KEY_OK`｜`1`~`9` `GDDC_PAGE_TIME_INPUT_KEY_NUM_1`~`NUM_9`、`10` `GDDC_PAGE_TIME_INPUT_KEY_NUM_0`｜`11` `GDDC_PAGE_TIME_INPUT_KEY_CLEAR`｜`12` `GDDC_PAGE_TIME_INPUT_KEY_DELETE`｜`20`~`24` `GDDC_PAGE_TIME_INPUT_TEXT_YEAR`/`TEXT_MONTH`/`TEXT_DAY`/`TEXT_HOUR`/`TEXT_MINUTE`｜`25` `GDDC_PAGE_TIME_INPUT_TEXT_SUMMART`（结果显示：成功 `TIME SET OK` 停留 `CONFIG_TIME_INPUT_OK_HOLD_MS`=1000 ms 后回密码页，失败显示原因并留在本页）
- 列表页 `14`：`1`~`5` 姓名｜`6`~`10` 编号｜`11`~`15` 记录数｜`16` 搜索｜`17` 页号｜`20`~`24` 选择患者｜`25`~`29` 删除｜`31`~`35` 编辑记录｜`36` 上页｜`37` 下页｜`38` 关闭｜`39` 新建｜`40` USB｜`50` 容量进度条（0–100）｜`99` 调试
- 核对页 `23`：`1` 编号｜`2` 姓名｜`3` 年龄｜`4` 日期｜`5` 能量｜`6` 输出时长｜`7` 功率｜`8` 方案｜`10` MSG｜`20` 保存｜`21` 放弃｜`22` 选择治疗｜`23` 男｜`24` 女
- 核对页 `24`：`1` 姓名｜`2` 编号-年龄-性别｜`3` 日期｜`4` 能量｜`5` 输出时长｜`6` 功率｜`7` 方案｜`8` MSG｜`20` 保存｜`21` 放弃｜`22` 选择治疗｜`23` 管理病历
- 待机页 `9`：`46` KEY_ENTER_TREATMENT（常驻进入治疗，底层）｜`47` KEY_HIGHLIGHT_TREATMENT（**button 最上层引导键，点击后本次运行禁用并隐藏，开机/复位重新显示**）｜`39` TEXT_PATIENT_NAME（未选显示 `no patient selected`）

## 4. 病历数据模型

- 单一区块 `CONFIG_EPROM_TREATMENT_SIZE`（G5 浮动占满 EPROM 剩余空间）：患者表自低端向上、记录表自高端向下，`treatmentGetFreeBytes()` 返回两者之间的空隙。
- 行状态机 `magic`：`0xFF` BLANK｜`0x33` PENDING｜`0x5A` COMMIT｜`0xA5` TOMB；断电由 magic 判定半行，保证原子提交。
- 限制：编号 `1..32767`（`PATIENT_ID_LIMIT`）｜年龄 `1..150`（`PATIENT_AGE_LIMIT`）｜姓名 ≤18 字符（`CONFIG_TREATMENT_NAME_LEN 18` / `TREATMENT_NAME_SIZE 19`）。
- 编号策略：最小空缺优先复用，无空缺才取最大 +1；`DM_TREATMENT_NEXT_ID` 只是高水位，补空缺不拉低。
- 无实际激光输出不建记录；姓名/年龄/性别在 NEW 页三项必填，性别仅男/女两键互斥；**每患者记录数上限已取消**。
- 升级即清空：固件 CRC 变化（首烧/升级/CRC 失败恢复）清空病历是预期设计，不做旧数据迁移。
- 记录时间戳 = 退出 READY 回待机那一刻的 RTC（不是停光瞬时）。

错误码（`treatmentEpromErr_t`）：`OK`｜`PARAM`｜`FULL`｜`EMPTY`｜`IO`｜`PATIENT_NOT_FOUND`｜`PATIENT_FULL`｜`POWER_LOW`（PVD 欠压拒绝开启写事务）。

## 5. DM 保持区（`config/G5_TRI_A1_20260915/sPlcConfig.h`，`DM_START = 32`）

| 字地址 | 宏 | 含义 |
| --- | --- | --- |
| 43 | `DM_TREATMENT_NUM` | EPROM 已存记录数 |
| 44/45 | `DM_TREATMENT_FW_CRC_L/H` | 上次运行固件 CRC（变化即清病历） |
| 46 | `DM_TREATMENT_PATIENT_NUM` | 患者数 |
| 47 | `DM_TREATMENT_NEXT_ID` | 患者编号高水位 |
| 48 | `DM_HMI_BAUD_100` | HMI 波特率/100，0 = 用板级默认 |
| 49 | `DM_WATCHDOG_ENABLE` | 独立看门狗上电使能，0 = 不启动 / 1 = 启动（固件不自动开启，仅经诊断页按键 `GDDC_PAGE_DIAGNOSIS_KEY_WATCHDOG` 写入，无有效值时不启动） |

MR 保持线圈（位地址，`MR_START = 0`，随 EPROM 掉电保持）：`10` `MR_FOOSWITCH_HAND_SWITCH`（脚踏）｜`11` `MR_BEEP_TONE`（蜂鸣器模式）｜`12` `MR_FOOTSWITCH_WIRELESS`（脚踏来源，0 = 有线(默认) / 1 = 无线）

EM 非保持数据寄存器（字地址，`EM_START = 128`，不写 EPROM、开机清零）：`198` `EM_ENTER_TREATMENT_HINT_HIDDEN`（进入治疗引导本次运行已隐藏，1 = 隐藏；CLI 读其 bit0 `reg_bit 3168`，复位/掉电后回 0 = 按键重新显示）

> 控件 47 恢复显示：B1 03 en=1 与 SetScreen 切页在 HMI 不复位时均无效（2026-12-06 实测），只有 HMI 软复位有效。开机 FSM 在 `FSMSTEP_RESTORE_HMI` 用 R 位 `R_DCHMI_RESET_REQ`（位 80）记账，只发一次 `resetGddcHmi`（EE 07 35 5A 53 A5），握手等待 HMI 重启后再 `restoreHmiProceed` 下发页面。

## 6. CLI（`sPlcPort/sPlcCli.c` 等）

- 分域：`sPlcCli.c` 产品命令 23 条（新增 `time_input`：开机密码阶段强制进入 RTC 时间设置页 6，`time_input set <yyyy> <mm> <dd> <hh> <mi>` 在页内按 `OK` 路径提交并回读结果（`OK`/`earlier than build time`/`invalid date/time`）；含 `rec_*` 8、`reg_*` 6、`hmi_baud`、`watchdog`、`eprom_*`/`rtc_*`/`bkram_clear`），`sPlcMon.c` 监控命令 5 条（`mon`/`pwr`/`pid`/`tec`/`cal`，`cal` 为 fan/therm/pwr/factory 家族入口）**+ CLI 公共核心**（字符队列、调试串口 ISR、通用命令 `reset_mcu`/`reset_hmi`/`hmi_txstat`/`delay_test`/`boot_update`、`CliSysInfoAppend*` 拼接工具）｜`sPlcDisk.c` 磁盘命令｜`sPlcCliPort.c` 硬件命令（`led_ctrl`/`dac_set`/`fan_info`/`irq_info`、`CliSystemInfoExtra`，全部过 `sPlcBoardCap.h` 能力开关；`wfsw [status]`/`wfsw vbus <0|1>`/`wfsw sniff [sec]`/`wfsw probe [n]` 无线脚踏 HS 口快照、VBUS 电平反证、全端点嗅探、HID 控制口探针（`SET_IDLE`/`SET_PROTOCOL`/`GET_REPORT`），受 `CONFIG_WFSWITCH_EXPERIMENTAL` 门控）｜`cmd_fun.c` 通用。板型目录：主力板 G5 板级层仅 `sPlcAdc.c`/`sPlcDac.c`（DAC 绑句柄/通道/位宽，按板一份，不当公共文件）；维护集合其他板为按板一套端口驱动层（`chip*` 等，见 AI_RULES 第 17 章第 2 条；命名归一登记待办）。
- 破坏性写命令必须过 `treatmentHmiDebugWriteBlock()` 门控（治疗/核对/删除确认/USB 导入导出期间拒绝）。
- 引导区维护统一在 `sPlcPort/sPlcBoot.c`（`sPlcBootValidateImage/BackupCurrent/ProgramImage`），CLI `boot_update` 与诊断页共用；写模式过 `treatmentHmiBootUpdateBlock()`（待机/选项/诊断页 + 无导出 + 工程模式）。
- 独立看门狗统一在 `sPlcPort/sPlcWatchdog.c`（寄存器级 IWDG，不经 CubeMX）；固件任何构建类型都不自动开启，唯一开关入口是诊断页状态保持型按键 `GDDC_PAGE_DIAGNOSIS_KEY_WATCHDOG`（317，写 DM 并落盘，重启后生效）；CLI 仅只读 `watchdog [status]`；喂狗点 = `mainAppTask` 主循环 + 长操作分块补喂。
- 调试命令文档：`MCU_Application/Doc/CLI调试命令_病历寄存器与HMI串口.md`。
- 定时器时基：激光 `CONFIG_LASER_TIM = TIM7`、sPLC `CONFIG_SPLC_TIM = TIM14`；周期宏 `CONFIG_LASER_TIM_PERIOD_US` / `CONFIG_SPLC_TIM_PERIOD_US` 在 `BoardConfig.h`（各 1000us）。PSC/ARR 由 `sPlcPort/sPlcTimBase.c` 在 `sPlcLaserTimInit` / `sPlcScanTimInit` 里按实际时钟反算（84MHz 下 PSC=1、ARR=41999，旧 CubeMX 值 84/1000 实为 987Hz），CubeMX 参数只作初值。
- 定时器核对：`system_info` 的 `CLK` / `TIM` / `T-BASE` 行（`T-BASE` 应为 `LASER=1000us SPLC=1000us`）、第 2 段中断表与 `irq_info`（两者同一份 `prvIrqInfoDump()`，含 `en=` NVIC 使能位）；换 TIM 只改 `BoardConfig.h` 对应实例/向量名宏 + 该 TIM 的向量由对应模块用 `CONFIG_*_TIM_ISR` 宏定义。
- 软件定时器语义：PS 时基位是 `FLIP` 翻转位，`LDP` 上升沿 = 标称周期的 **2 倍**（PS10MS=20ms、PS100MS=200ms、PS1MIN=2min），标称周期要写 `LDP||LDN`；激光 `EM_LASER_TRIG_TIME` 按 **20ms/计数**，秒 = `/50`（禁改 /100）；`T10MS` 误差 −10…+1ms、`T100MS` −100…+1ms（最坏早 100ms、最坏晚约 1ms）；`TD_1MS` 只有计数无 `T1MS()` 输出。细则见 `AI_RULES.md` 第 21 章。
- 软件延时只有一套：`lib/libcpu.c` 的 `softDelayUs()/softDelayMs()`（DWT CYCCNT + `SystemCoreClock`，无 DWT 自动降级）；任务里让出 CPU 用 `vTaskDelay(pdMS_TO_TICKS(ms))`；禁止 `HAL_Delay()`、禁止空循环。`delay_test`（无参跑基线，`delay_test 500 10` 跑自定义组合，输出含 `tick=`/`req=` 交叉验证）；≥1ms 档实测 ≤0.2%，<1ms 会因预抢占偏长，不得用短延时做时序判据。细则见 `AI_RULES.md` 第 22 章。
- 激光 1ms 脉冲时基：`sPlcPort/sPlcLaserTim.c` 的 `sPlcLaserTimInit()` 程序化配置（自开时钟 + 自设 1ms + 自使能 NVIC，`main.c` 在调度前调用，`MX_TIM7_Init()` 已停用，向量 `TIM7_IRQHandler` 由该模块定义）；`sPlcLaserInit()` 已删除。上板核对看 `system_info` 的 `TLAS` 行与 `T-BASE LASER=1000us`。
- sPLC 1ms 扫描时基：`sPlcPort/sPlcScanTim.c` 的 `sPlcScanTimInit()` 同口径（`main.c` 调度前调用；`MX_TIM14_Init()` 已停用；向量 `TIM8_TRG_COM_TIM14_IRQHandler` 由该模块定义），`sPlcTimerInit()` 只负责起表与节拍复位。TIM7/TIM14/TIM3 三个业务定时器都不在 CubeMX 里配置。
- 风扇 PWM/FG：`sPlcPort/sPlcFanTim.c` 程序化配置（不调 `MX_TIM3_Init`），周期 `CONFIG_FAN0_PWM_PERIOD_US=40`（25kHz，4 线风扇规范 21–28kHz），占空比用 `sPlcFanSetDutyPercent()` 百分比换算 CCR；换 TIM 改 `BoardConfig` 的实例/向量名/通道/引脚宏，`fan_info` 回读 `PWM: freq=25000Hz period=40us duty=x%`。转速范围由 `cal fan run confirm` 实测标定（先 0% 停稳 8s，再 10%/step、2500ms 稳定 + 1200ms 新鲜测速窗口；`getFanRpm()` 是上一窗口累计值，扫描禁用；0% 必须 `SET_FAN0_TIM_PWM(0)`+`SET_FAN0_ON`，`HAL_TIM_PWM_Stop` 会让 4 线风扇满速；结果写 EPROM `deviceConfig` 的 `fan0*` 字段并刷新 CRC，闭环按 `DEVICE_CFG_FAN_CAL_MAGIC` 判有效性，未标定回退 `CONFIG_FAN0_RPM_MIN/MAX`）；`cal fan` 只读、`cal fan run|clear confirm` 为写命令且过 `treatmentHmiDebugWriteBlock()` 门控。细则见 `AI_RULES.md` 第 20 章第 10 条。
- 激光热管理风扇联动（`CONFIG_THERM_CTL_ENABLE 1`，`MainApp/tempCtrLoop.c`）：FAN0 占空比 = 散热器曲线前馈 + 管芯超温助推 + TEC 强度助推 + 慢速降噪修整，目标是"最低噪音下把管芯稳在 `laserDiodeA_Temp`"；参数在 `config/<板>/AppConfig.h` 的 `CONFIG_THERM_*`，标定值在 EPROM `deviceConfig.therm*`（`DEVICE_CFG_THERM_CAL_MAGIC`）；占空比下限 = `thermMinDuty` 与 `AutoFan0.min_speed`（cal fan 结果）取大，永不低于堵转区；FAN1–7 与旧闭环不受影响，`CONFIG_THERM_CTL_ENABLE=0` 完整回退。开激光只能人工 `cal therm laser <dac> <sec> CONFIRM`（固件任何自动流程都不得开光，硬上限 120s/`CONFIG_THERM_CAL_LASER_DAC_MAX`，250ms 独立复查超时/超温/故障/联锁即关光，Ctrl-C 立即关光）；`cal therm run confirm` 是无激光基线、`clear confirm` 清标定、`abort` 立即关光。细则见 `AI_RULES.md` 第 24 章。
- Tab 补全表容量 `CONFIG_CLI_CMD_TABLE_SIZE = 64`（`CliConfig.h`）。
- 长命令中断：`cli_console.h` 的 `CliAbortCheck()`/`CliKeyPoll()`/`CliAbortClear()`；Ctrl+C/X/Z 置标志，长循环每轮必须查一次才可被打断，写 Flash/EPROM 路径不给取消点。
- 常驻监控 `mon [100..5000ms]`（`sPlcPort/sPlcMon.c`，btop 式定点重绘 + 温控专段；任务表两条同名 `USBH_Queue` 由板级 `usbHostTaskTag()` 按 TCB 标成 `USBH_HS`/`USBH_FS`（`CONFIG_BOARD_HAS_USB_HOST` 守公共区，`USBH_PROCESS_STACK_SIZE` 1024 字节））、在线调参 `pid target|gain|weight|reset|log`（只改 RAM，改增益带 `CONFIRM`）、指令自测 `splc_test [group]|all CONFIRM|timer CONFIRM`（`sPlc/sPlcInstrTest.c`，TMP 暂存只用 `TMP_START+16..47`, 位指令线圈 `(TMP+47)*16`）。
- 温控是 **NN-PID**（`lib/nn_pid.c`，`CONFIG_USING_NN_PID 1`）。**所有温控/PID 参数都在板级**：`config/<board>/BoardConfig.h` 的"板级温控/PID 参数表"（`CONFIG_TEMP_CTL_*`＝环路与范围，在 BoardConfig.h；`CONFIG_THERM_*`＝热管理/校准预置，在 AppConfig.h。G5 现值：HW_DAC=1、OUT_MAX=2375（范围码 2375，ARR=4095，占空比≈58%；BoardConfig.h `CONFIG_TEC_DAC_LIMIT_CODE`，R73 3.3k/R10 1k/R6 1.5k，10V→1.5V，以 BoardConfig.h 为准）、PERIOD=250ms、设定 5.0~60.0℃、K=20/1000、eta=1/1/1、deadband=200/1000、预测 2.0s），契约与自检在 `MainApp/tempCtlParam.h`；公共代码 `tempCtrLoop.c`/`sPlcMon.c` 只引用 `CONFIG_TEMP_CTL_*`，**不许出现 4095、250、5.0~60.0 等板级数字**；旧板未声明 `CONFIG_TEMP_CTL_TUNED` 时走 `tempCtlParam.h` 的兼容默认。执行链路：PID×`OUT_MAX` → `SPREG_DAC_8` → `UPDAC8()` 写 TIM9 CH2（41kHz/12bit）→ GP8101C-SH → 0~10V → TEC；**不使用软件 PWM**，`Y_TEC` 只是通断状态位。温控节拍必须 `LDP||LDN` 才是真实 250ms；反馈用 `T+τ·dT/dt` 预测（`CONFIG_TEMP_CTL_PREDICT_S10`），实测把 1.5K 阶跃过冲从 1.8℃ 降到 0.1~0.3℃。台架定标 `tec out <0..OUT_MAX> <sec> CONFIRM`。细则见 `AI_RULES.md` 第 23 章，问题台账见 `MCU_Application/Doc/软件缺陷列表.md`。

## 7. 风格与禁令条款指针

> 本节只列事实与条款指针；行为约束以 `AI_RULES.md` 为唯一权威。

- 源码编码/对齐：源码 UTF-8 带 BOM、不使用 Tab、注释只用 `//`；文档（`.md`）UTF-8 无 BOM + CRLF（归档/报告类除外）；条款指针 `AI_RULES` 第 4、5 章。
- 显示文本：HMI 上屏文字为 ASCII 英文，非 ASCII 符号先转换；条款指针 `AI_RULES` 第 1 章。
- 按键属性：大彩屏幕工程按键 `button_type`/`button_style` 只读，不对齐规格反改屏工程；三页性别两键目标 `button_style = 2`（2026-12-08 所有者确认，承认屏工程现状）；`button_type` 数值语义与 `style = 1`（32 处）/`style = 3`（1 处）语义待所有者确认；条款指针 `AI_RULES` 第 9 章。
- 虚拟屏验证：HMI 行为由所有者上板验证，不用虚拟桌面跑大彩虚拟屏（专用 MCP/Skill 除外）；条款指针 `AI_RULES` 第 8 章。
- 导出病历到 U 盘后保留机内病历；条款指针 `AI_RULES` 第 17 章第 5 条与 `MCU_Application/Doc/病历列表页UI规格.md` 第八节。
- 构建/机检口径（现行）：构建默认只对主力板 G5 生效，`tools/build.ps1:26-30` 写死 G5 工程（`-Project` 可指定他板，但缺按板日志目录/`rtos_guard` 联动，他板完整 Rebuild 按第 16 章第 10 条直调 UV4）；全项机检扫描根为 `MainApp`、`sPlc`、`sPlcPort`（含板级层）、`config/G5_TRI_A1_20260915`、`config/LYPE_2V0_M450`、`config/6M3S_JL_FC`；`lib/`、`dcHmi/`、config 根 `myConfig.h` 不在全项机检内。**历史快照（2026-12-08/11，不作为当前验收依据）**：M450_RASPI_2V0_20260703 的 18 条失效引用、16 个板级 `.c`、12 个 GBK 文件转码等推进，AC5 完整 Rebuild 276 Error / 46 Warning 无 hex，M450 层机检 1222→1537→0 违规，以及三工程 HEAD 构建对照，均见《工程质量门 6.1 历史取证》与《软件缺陷列表》；历史计数不得当作现行结果。**当前验收**：构建以各板当次 AC5 日志（含 0 Error 与 hex 生成）为准，机检以当次 `tools/audit_rules.ps1 -ShowPass` 输出和退出码为准；现行欠账见《工程质量门检查清单》第 6.1 节。

## 8. AI 工作方式（效率约定，质量优先）

1. 定位先 `grep`（结果默认带行号）设精确 pattern，命中后用 `read` 带 offset/limit 只读约 40 行窗口；不整文件读大文件（`dcHmiApp.c` 250 KB、`sPlcCli.c` 1100+ 行）。
2. 互不依赖的查询合并到一轮并行发出；不要一次一个来回。
3. 开工前一次性列出待定口径（可选项），不要做到结尾才逐条问。
4. 迭代用 `build.ps1 -Mode Inc`，交付前一次 `-Mode Full`；编译是唯一可信的自检，不靠肉眼回读自己刚写的文件。
5. 不复述方案再动手：改 → 编译 → 给数字与证据。
6. 结束给“改了什么 / 数字 / 待你上板确认什么”，三句话内说清。

## 9. 并行分工协议（花钱换速度的边界）

原则：**并行只对“互不写同一文件”的独立子任务有效**；单文件手术（如规格重写、单个 .c 重构）硬拆只会引入合并冲突与重复 re-grounding，反而更慢。

1. 切分按**文件写权**，不按步骤：同一文件同一时刻只能有一个写者。
2. 只在满足全部条件时拆并行：子任务彼此不触碰同一文件、单项预计 >10 分钟、子任务自带定位信息（目标 + 必读文件绝对路径 + 验收判据 + 禁止触碰路径）。
3. 最适合并行的活：只读审计、跨文件清点、检索汇总、文档一致性核对。最不适合：同一工程目录内的编译（UV4 共用中间目录会互踩）、同一规格文件的连续修改。
4. 合并由主 Agent 收口：逐项自己跑编译与质量门，**不采信子任务自述“已通过”**。
5. 任务级新会话：新任务与当前任务无共享文件/状态时另起会话；同一任务的多轮追问留在原会话，避免重新建立上下文。

## 10. 相关真源（按需读，别全读）

| 文件 | 管什么 |
| --- | --- |
| `AI_RULES.md` | 全部硬性规则（唯一权威）；只留现行规则与历史坐标，过程叙事已外迁 |
| `AI_RULES历史叙述归档.md` | AI_RULES 里 4 处废止/时点叙述的逐字原文（H1–H4）+ 现行落点；审计规则时不必读 |
| `MCU_Application/Doc/病历列表页UI规格.md` | 病历 HMI 交互单一事实源（全硬件板通用）；正文即全部现行规则，变更日志已外迁 |
| `MCU_Application/Doc/病历规格变更日志归档.md` | 原 79 条变更日志逐字归档 + 落点索引（79 条 → 现行章节，含 16 条已废止），改规格后须在此追加条目 |
| `MCU_Application/Doc/工程质量门检查清单.md` | 构建/内存/FRAM/HMI/证据/提交各质量门 |
| `MCU_Application/Doc/CLI调试命令_病历寄存器与HMI串口.md` | CLI 调试命令用法与地址模型 |
| `MCU_Application/Doc/软件缺陷列表.md` | 已知缺陷台账（DEF-SPLC-* / DEF-PID-*），带状态与落点 |
| `MCU_Application/Doc/sPLC指令集与基恩士KV-Nano差距分析.md` | 指令集对照：P0 20 条 + P1 10 条已实施（语义/钳位/错误计数/Q12 约定），"明确不做"边界 |
| `MCU_Application/targetBoard_G5_TRI_A1_20260915/MDK-ARM/活跃工程说明.md` | 活跃工程结构与构建口径 |

工具：`tools/ctx.ps1`（一条命令汇总仓库状态/关键宏/页面/命令/最近构建）、`tools/build.ps1`（增量或全量构建，自动重试 C3904U，构建前自动跑 `rtos_guard -Fix`）、`tools/rtos_guard.ps1`（RTOS 栈/堆交付值复核与恢复，事实源 `sPlcPort/sPlcRtosGuard.h`）、`tools/audit_rules.ps1`（受检自编源码机检，需 PowerShell 7；项数与结果以当次运行输出为准，见质量门 6.1）、`tools/rules_index.ps1`（规则索引/切片；`-CheckRefs` 生成并校验质量门 6.1 编号引用索引，见 AI_RULES 第 26 章）、`tools/hmi565_dither.py`（2026-12-20 起停用留档：完全放弃由 AI 处理 PNG，HMI 图片处理改由人工用 Photoshop 完成，不再作为正式推荐工具，也不用于打包、目检或提交）、`tools/ai_review.ps1`（本地模型交叉复核入口，见第 25 章）、`tools/audit_consensus.ps1`（可选三方会诊辅助工具，不强制，见 0.9）。
