# 待办 — Bootloader 审计 P1 整改与 P2/P3 排期（登记 2026-12-23）

> 背景：BOOT-07（CRC 域 / 尺寸门）修复后，2026-12-23 对 `MCU_Bootloader/Bootloader/bootLoader.c` 做逐函数静态审计（配套核查 `flash_if.c`、`sPlcEprom.c`、`stm32f4xx_it.c`、板级 `BoardConfig.h`），共 14 项发现。其中 3 项 P1 当日整改并上板验证，其余按 P2/P3 排队。**所有者同次明确：不启用 IWDG 看门狗，写坏后靠断电重启恢复。**

## P1 整改（已完成，2026-12-23）

| 编号 | 缺陷 | 落地点（改后行号） | 修法 |
|---|---|---|---|
| P1-1 | 待写镜像无有效性门：写后 CRC 只能证明「写进去的和读出来的一致」，截断/损坏的 `ld_mcu.bin` 会自洽通过并被写入 | `:1044` 新增 `appImageVectorValid()`、`:1056` 新增 `checkMcuImageHeader()`；调用点 `getNewMcuAppCrc`（`:1095`）、`updateMcuApp`（`:1169`） | 擦除**前**校验：`f_size>=8`、SP 落在 `0x2000xxxx`/`0x1000xxxx`、复位向量在 `[START+8,END)` 且 bit0=1；不合法 → `'8'`，**不擦除**，原 APP 完好 |
| P1-2 | LCD 路径返回值全被丢弃：U 盘缺 `/private` 时 `crcUdisk` 恒 0，仍会向屏幕发 FORMAT 指令、静默报成功并把 0 写进 EPROM | `BT_STATE_UPDATE_LCD_APP`（`:654`）、`BT_STATE_UPDATE_BOTH_APP`（`:696` 预扫 + `:749` 上传） | 扫描 `crcLcdFile != FR_OK \|\| crcUdisk == 0` → `'2'` 停机；上传 `updateLcdFile != FR_OK \|\| crcUdisk==0 \|\| crcUdisk != crcScan` → `'E'` 停机。U03 把 LCD 预扫**提前到 MCU 段之前**，避免停在「MCU 已升级、屏幕待升级」中间态 |
| P1-3 | 跳转前只校验 SP 最高字节，不校验复位向量；`HardFault_Handler` 是 `while(1)`、boot 无 IWDG → 跳进坏镜像即挂死无指示 | `BT_STATE_RUN_APP`（`:846`） | 读到 `JumpAddress` 后过 `appImageVectorValid()`，不合法 → `'F'` 停机（红 LED 摩斯码），可断电重启重刷 |

故障码 `'8'` 的现场文案同步为 `size or vector table is invalid`。

## 口径变化（现场/维修须知）

1. `las.cfg` 为 `U02/U03` 但 U 盘无 `/private` 或目录为空 → 现在报 `'2'` 停机，**不再格式化屏幕**。
2. `U03` 现在先扫 LCD 文件集合再动 MCU 段：`/private` 有问题时在任何擦写之前就停机。
3. 跳转新增复位向量门：APP 区头 8 字节不是合法向量表 → `'F'`（原来会跳进去挂死）。
4. 看门狗**不启用**（所有者 2026-12-23）：写坏/挂死一律靠断电重启 + 上电 3 秒内踩住脚踏重刷。

## 构建与上板证据（2026-12-23 10:37）

- AC5 完整 Rebuild：`Code=50816 RO-data=2804 RW-data=276 ZI-data=45364`，**0 Error / 0 Warning**（较 2026-12-23 移除备份版 `Code=50444/RO=2660` 增加 372B/144B；占 boot 区 `0xFE00`=65024B 的 82.4%，余量约 11.4KB）。
- SWD 烧录 `-c port=SWD mode=UR -d <hex> -Rst` → `Erasing internal memory sectors [0 3]` → `File download complete`（未带 `-e all`）。
- 回读：`0x0800FFFC = 353210A0`（`A0 10 32 35`）、`0x0800FE00 = "813-g7a5..."`、`0x08010000 = 2001A978`（APP 向量表未动）。
- 引导口实测：`Version->2.5` / `GitVersion->813-g7a5dfa72-dirty` / `Build->Dec 23 2026:10:37:28` → `GOTO WAIT FOOT SWITCH(3000 ms)` → 窗口超时 `GOTO RUN APP` → `Jump Address:0x8010415`、`Stack Pointer:0x2001A978`（**新 P1-3 门对真实 APP 判定通过**）→ APP 起到 `hmi handshake ok`。
- 机检 `tools/audit_rules.ps1`：可机检 18 项 **0 违规**。

## 待上板验证（负向 4 项 + 正向 2 项）

> **「P1 四项逆向验证」含义**：人为主观构造**坏输入**（截断镜像、0 字节、坏头、缺 `/private`），要求新加的守卫**必须拦住并停机报码**，而不是验证"正常升级能过"。正向能过不代表守卫生效——截断镜像如果照样被写进 Flash，正向用例也会显示"成功"。这 4 项就是证明"该拒的都拒了、且拒在擦写之前"。
> 判据共同点：①报指定失败码并停机死等（不自动放行 `RUN_APP`）；②**APP 区未被擦除**（断电重启仍能正常进原 APP）。

- [ ] 逆向 1：`ld_mcu.bin` 截到 ~200KB（保留合法头 8 字节）走 `U01`。**2026-12-23 复核：本条原写「期望 '8'」与实现不符** —— 200000B 未越 `appImageSpan()`、头 8 字节合法，两道守卫（尺寸门 `:1123`/`:1197`、向量表门 `:1126`/`:1200`）均放行，镜像会被写入并报成功，随后跳进不完整 APP。现有守卫只能拦「尺寸越界」「头 8 字节非法」，**无法从镜像本身识别截断**（尾部 0xFF 填充后 CRC 自洽）。上板只取证实际现象，是否加尾校验（要求 U 盘另附长度/CRC 清单）待所有者定。
- [ ] 逆向 2：0 字节 / 8 字节以下 `ld_mcu.bin` → 期望 `'8'`（`checkMcuImageHeader()` 读不满头即判非法，`:1081-1096`）。
- [ ] 逆向 3：头 8 字节被破坏（如首字改成 `0x12345678`）→ 期望 `'8'`（SP 未落 SRAM/CCM 或复位向量不在 APP 区内/bit0=0，`:1069-1099`）。
- [x] 逆向 4：`las.cfg=U02` 而 U 盘无 `/private` → **所有者 2026-12-23 口径：直接报警锁死即为正确行为，不再是缺陷、不再跟踪**。代码现状已如此：`:664-667` 在 `prepareUpdateLcd()`（发格式化指令）**之前**判 `crcLcdFile()!=FR_OK || crcUdisk==0` → 报 `'2'` 停机，屏幕不会被格式化；`U03` 同型处理在 `:707-709`，位置在动 MCU Flash 之前（避免"MCU 已升级、屏幕待升级"的中间态）。
- [ ] 正向 1：正常 `U01` 全流程（沿用《待办-20261221Bootloader修复BOOT-06上板验收.md》项 4 判据：升级成功 + 写后 CRC 自洽 + U 盘不得再出现 `old_mcu.bin` + 配置区不动 + 病历只在成功路径清）。
- [ ] 正向 2：近满镜像回归（983037/983038/983039B，BOOT-07 遗留项）。

## P2 裁决与整改（所有者 2026-12-23 拍板）

- **P2-4 保留原状**：所有者判定「U04 本来就是工程人员使用的维护命令，设计上就可以绕过一切安全锁」→ 整片回写 EPROM（含 CONFIG）是预期能力，加二次确认反而妨碍维护。**撤出缺陷跟踪。**
- **P2-5 保留原状**：所有者判定「不正确的升级都应该进到报码阶段死等」→ 擦除前失败（`'1'`/`'8'`）同样保持停机 + 摩斯码，不自动放行 `RUN_APP`。**撤出缺陷跟踪。**
- **P2-7 保留原状**：所有者判定「现在的方案已经足够」→ LCD 侧继续用逐文件 CRC 求和作为跳过判据，不改整体摘要。**撤出缺陷跟踪。**
- **P2-6 已修复**：新增 `appImageSpan()`（`:1049`）= `min(APP_IMAGE_SPAN 分区上界, getAppFlashSize() - 1)`，并把 `getOriginAppCrc()`（`:1400`）、两处尺寸门（`:1107`/`:1181`）、两处 0xFF 填充（`:1132`/`:1235`）全部改为走它 —— **CRC 域 / 尺寸门 / 擦除域 / 查空域四处同源**，按 `cpuGetFlashSize()` 自动适应不同容量器件。

### P2-6 验证（2026-12-23 11:04）

- AC5 完整 Rebuild：`Code=50936 RO-data=2804 RW-data=276 ZI-data=45364`，**0 Error / 0 Warning**（`Code+RO=53740B`，占 boot 区 65024B 的 82.6%）。
- 新增开机诊断行实测：`Bootloader:Chip flash:1024KB,App image span:0x000EFFFF(983039 byte)` —— 与修复前的固定值 **983039 逐字节相等**，即 1MB 器件上 `crc32SwBlock` 入参长度不变、**CRC 域与历史完全一致**。
- 烧录后引导链正常：`Build->Dec 23 2026:11:04:15` → `GOTO WAIT FOOT SWITCH` → 窗口超时 → `Jump Address:0x8010415` / `Stack Pointer:0x2001A978` → APP 起。
- 机检 `tools/audit_rules.ps1` 18 项 0 违规。
- 不同容量自适应性（算式验证）：512KB 器件 `getAppFlashSize()`=458752 → span=**458751**；2MB 器件仍被分区上界 **983039** 截断，不会写到产品分区之外。

## P2 / P3 处置总表（2026-12-23）

| 编号 | 状态 | 问题 | 结论 |
|---|---|---|---|
| P2-4 | 保留 | `U04`（`/leprom.bin`）整片回写 EPROM，含 CONFIG 区序列号/功率标定 | **所有者裁决：按设计保留**（工程维护命令可绕过安全锁） |
| P2-5 | 保留 | 擦除前失败（`'1'` 缺 `ld_mcu.bin`、`'8'` 尺寸/向量表非法）走停机摩斯 | **所有者裁决：按设计保留**（不正确的升级一律停机报码死等） |
| P2-6 | **已修** | `getOriginAppCrc()` 原用固定宏、擦除/查空用芯片实测值，小容量器件会越界读 | 见「P2 裁决与整改」：`appImageSpan()` 统一四处口径 |
| P2-7 | 保留 | LCD 侧 CRC 是「逐文件 CRC 相加」（`crcUdisk += ...`） | **所有者裁决：按设计保留**（现有判据已足够） |
| P3-8 | **已修** | MCU 升级 `clearEprom(CLEAR_EPROM_ALL)` 顺带清掉 LCD FW CRC 记录 | 新增 `CLEAR_EPROM_SESSION`（= ALL 减去两条 FW CRC），boot 两处升级路径改用它 |
| P3-9 | **已改** | LCD 跳过时直接 `RUN_APP`，与单 MCU 路径不一致 | 条件化：纯跳过→`RUN_APP`（保留"踏住不忘松也能起机"），本会话写过 MCU→`RESET` |
| P3-10 | **已修** | `SET_FANx_TIM_PWM(30)` 在本板是 `__nop()`，实际全速却日志写 30%；重复 `AIM_PWM` 行、"Applicent" 拼写 | 按"boot 阶段风扇全开"改代码与日志 |
| P3-11 | 保留 | `getNewLcdAppCrc` 把全局 `LastPGAddress` 当字节计数（`:1150`/`:1165`） | 仅登记雷点：当前值无人读且 `updateMcuApp` 会重置 |
| P3-12 | **已修** | `/seprom.bin` 导出 `f_write` 短写与 `f_close` 失败都不判，静默截断仍打印成功 | 判短写+返回值，失败报 `'4'` |
| P3-13 | **已修** | G5 ESTOP 临时旁路靠注释「勿发布」，会编进发布件 | **所有者 2026-12-23 定口径后修复**：入口判据 = ①急停按下(IO=1) 且 ②脚踏踩下(IO=0) 同时成立；删 `if(1 &&` 板级旁路与凭证打印，全板统一走真实判据 |
| P3-14 | **已修** | `char fileName[256]` + `sprintf("%s/%s")` 递归可越界写栈 | 改 `snprintf` + 超长判定，失败中止扫描 |
| P3-15 | **非缺陷** | APP 自检 `sPlcEpromSelfTest.c:449` 用 `CLEAR_EPROM_ALL` | **所有者裁决：按设计保留**（自检本就是清空全部 EPROM 内容），不改 |

### P3 处置说明（2026-12-23）

- **P3-8 已修（2026-12-23 所有者判定"是缺陷、要改"）**：触发条件本身很窄——`clearEprom(CLEAR_EPROM_ALL)` 只在 **MCU APP 真正被擦写** 那一次执行（U01 过 CRC 门、U03 的 MCU 段过 CRC 门），U02 与「CRC 相同跳过」都不经它；但一旦发生，LCD FW CRC 被改写成 0（真值丢失），直到下次 LCD 下载才恢复，这期间每次 U02 都强制重刷屏（约 60s+，半刷中断有报废风险）。判定为缺陷的依据是**写入了与实际不符的值**：屏固件没变，记录却变成"未知"。修法：新增 `CLEAR_EPROM_SESSION`（语义 = `ALL` 减去 `[MCU_FW_CRC, LCD_FW_CRC+3]` 两个 dword，其余完全一致），boot 的两处升级路径（`:648`/`:735`）改用它；`C1` 整片清除（`:846`）与诊断页 `CLEAR_EPROM` 仍走 `ALL`，语义不变；APP 自检（`sPlcEpromSelfTest.c:449`）同样继续走 `ALL` —— 所有者 2026-12-23 判定"自检本来就是清空全部 EPROM 内容"，属设计行为，不是缺陷。
- **P3-9 口径**：所有者要求「客户踩住脚踏忘了松、固件本来就是最新 → 自动跳过并正常起机」。故不改成一律 `RESET`，而是加 `mcuWritten` 标志：纯跳过 → `RUN_APP`；本会话真擦写过 MCU → `RESET`（否则新固件带着 boot 的时钟/USB/串口/风扇状态起跑）。
- **P3-10 口径**：所有者定「boot 阶段风扇默认为全开」。删掉三处 `SET_FANx_TIM_PWM(30)`，只留 `SET_FAN0_ON`（引脚高=全速），日志改 `OUTPUT->LAS_FAN(FAN0) = ON(full speed)`。附带：G5 的 `SET_FAN1_*`/`SET_FAN2_*` 全为 `__nop()`（单风扇板）。
- **P3-11 雷点说明**：`LastPGAddress` 是"下一个待编程 FLASH 地址"的全局。`getNewLcdAppCrc`（只算文件 CRC、不写 FLASH）把它当已读字节数累加，写入值无人读取，且 `updateMcuApp` 入口（`:1201`）会重新赋基址，故当前无功能影响。风险在演化：任何在两者之间插入"读 `LastPGAddress` 直接写 FLASH"的代码，都会拿 LCD 文件长度当 MCU 写地址 → 越界或错位写。仅登记，不改。
- **P3-12 修法**：导出段新增 `brByte != dumpLen` 短写判定与 `f_close` 返回值判定，任一失败报 `'4'`（`BT_FAIL_WRITE_EPROM_BIN`），不再打印 `Dump eprom sucess`。

**P3-8 证据（2026-12-23 15:40）**

- boot AC5 完整 Rebuild：`Code=51428 RO-data=2872 RW-data=276 ZI-data=45364`，0 Error / 0 Warning（`Code+RO=54300B`，占 boot 区 83.5%）。
- APP 同步编译校验（`sPlcEprom.c/.h` 为共享文件）：`Code=354940 RO-data=219520 RW-data=2048 ZI-data=129772`，0 Error / 2 Warning（两条均为 `usbh_cdc.c` 厂商中间件既有告警，与本次改动无关）。
- 上板：`GitVersion->819-g1e24f8b8-dirty`、`Build->Dec 23 2026:15:40:47`、`Chip flash:1024KB,App image span:0x000EFFFF`、`Jump Address:0x8010415` → APP 起到 `hmi handshake ok`。
- 待上板实证（需踩脚踏）：先用 `U02`/`U03` 让 EPROM 的 `LCD FW CRC` 写成一个非 0 真值 → 再做一次 `U01`（MCU 实际擦写）→ 判据是 EPROM `LCD FW CRC` **保持不变**（旧版会变 0），且随后 `U02` 应命中 `Check lcd app crc same,skip!`。

### G5 急停旁路：误判订正与修复（2026-12-23 所有者定口径后已改代码）

- **2026-12-21 的误判**：上板踩脚踏进不了 U 盘升级，日志 `INPUT->ESTOP_NC = LOW`，据此判"该脚恒 LOW、条件不可达"，用工程宏 `G5_TRI_A1_20260915` 短路采样（`if(1 && ...)`），仅靠注释「勿发布」约束 —— 而该宏是正常工程宏，**任何发布构建都会带上**，等于发布件不做急停判据。
- **误判的实质**：`GET_ESTOP_NC == GPIO_PIN_SET` 原注释写作"急停OPEN"，被读成"未按下才允许"，而其真实语义是**急停按下 = 1**；上电读 LOW 只表示急停未按下，属正常态。2026-12-21 之所以进不去，是当时只踩了脚踏、没按急停。**"引脚配成 ANALOG/条件不可达"的结论作废**（`.ioc` 为 `PB1 = ESTOP_NC / GPIO_Input`，`gpio.c` 已按输入初始化）。
- **所有者口径（2026-12-23，本待办唯一判据）**：进入升级流程 = **踩下脚踏（脚踏 IO=0）且 急停按下（急停 IO=1）两者同时成立**。设计意图是"一手按急停、一手踩脚踏"的双动作防误触，不是"急停断开才允许"。
- **修复内容**（`MCU_Bootloader/Bootloader/bootLoader.c` `BT_STATE_WAIT_FOOT`）：删除 `#if defined(G5_TRI_A1_20260915)` / `if(1 &&` 板级旁路与 `NOTE G5 test build - ESTOP gate SKIPPED` 打印，全板统一为三判：`ESTOP==SET`（①急停按下）、`FSWITCH_NC==SET`（前置：脚踏已插入）、`FSWITCH_NO==RESET`（②脚踏踩下）；命中日志同帧打印两路实测电平 `ESTOP pressed(%d) + foot switch pressed(%d)`。IDLE 段输入打印补极性注记 `HIGH(pressed)` / `LOW(released)`；板级 `gpio.c` 的旧结论注释同步订正。
- **前置判据保留说明**：`FSWITCH_NC==SET`（脚踏线已插入）只收紧不放宽 —— 线未接/断线时不进流程，避免悬空口误触发；两条件本身按所有者口径不变。
- **现场判别（无需拆机拆线）**：只踩脚踏 → **不再**进入 U 盘升级（旧旁路版会进）；脚踏与急停同时按住 → 进入，日志 `GOTO USBHOST INIT`。

**P3-13 证据（2026-12-23 15:53）**

- boot AC5 完整 Rebuild：`Code=51392 RO-data=2948 RW-data=276 ZI-data=45364`，0 Error / 0 Warning（`Code+RO=54340B`）。
- 上板（未按任何开关）：`INPUT->ESTOP_NC = LOW(released)`、`FSWITCH_NC = HIGH`、`FSWITCH_NO = HIGH` → `Foot window timeout,GOTO RUN APP` → `hmi handshake ok`，正常起机路径与改前完全一致。日志 `out/boot06_build/estop_gate_capture.log`（不入库）。
- 待人手实证（2 项，需现场）：①只踩脚踏 → 应超时进 APP（证明旁路确已去除）；②脚踏 + 急停同按 → 应打印 `GOTO USBHOST INIT`。

## 未决（需所有者拍板）

- 是否出 `boot/v2.5.1` 发布（本改动 + BOOT-07 CRC 域修复都未进过发布件），或在 `release/boot/v2.5/manifest.md` 标注已知缺陷。
- 本改动是否按 AI_RULES 第 25 章送三方会诊（2026-12-23 的移除改动同样尚未送会诊）。
- `MCU_Bootloader/targetBoard_G5_TRI_A1_20260915/MDK-ARM/*.uvprojx` 的 Keil XML 重排改动仍游离在工作树（另一会话遗留，未纳入提交）。

## BOOT-06 项6：三台 RASPI boot 工程欠账修复（2026-12-23，未闭环）

### 已补齐的共用欠账（三台共 9 项）

- **拼写**：`config/LYPE_2V0_M450/BoardConfig.h`、`config/6M3S_JL_FC/BoardConfig.h` 的 `CONFIF_EPROM_TREATMENT_CRC` → `CONFIG_EPROM_TREATMENT_CRC`（共享 `sPlcEprom.c` 才编得过）。
- **构建宏**：两板补 `CONFIG_BOOTLOADER_BUILD`（6M3S 保留原有 `MCU_BOOTLOADER`，其 `BoardConfig.h` 用它裁 extern）。
- **include**：两板补 `lib/term`；6M3S 另补 `config/6M3S_JL_FC`（`sPlcConfig.h` 所在）。
- **TermConfig.h**：两板原本没有（只有 G5 有），新建同内容文件。
- **boot 版本块**：两板 `AppConfig.h` 只有 `BOOTLOAD_MAIN_ADDRESS 0x0800FE00` + 错名 `BOOTLAOD_MINOR_ADDRESS 0x0800FE01`，缺 GIT/BOARD/LASER，改为与 G5 同布局 6 宏（GIT 串 0x0800FE00 占 48B、LASER 0x0800FFFC、BOARD 0x0800FFFD、MAIN 0x0800FFFE、MINOR 0x0800FFFF）。**这是 flash map 变更，boot 与 APP 必须成对烧写**（APP 侧 `sPlc.c`/`sPlcBoot.c`/`sPlcCli.c`/`sPlcCliPort.c`/`dcHmiApp.c` 都引用这些宏）。
- **风扇 GPIO**：`bootLoader.c::fanGpioInit()` 只有 G5 有 `CONFIG_FAN0_PWM_*` 宏，改为 `#if defined(...)` 守卫，其他板空实现（这些板风扇走 TIM 通道，boot 不初始化该定时器）。
- **源文件**：M450 补 `lib/term/term.c`、`Bootloader/bootTerm.c`；6M3S 再补 `lib/libcpu.c`。
- **6M3S main.c**：`bbootLoadProcess()` → `bootLoadProcess()`。

### Keil 工程切显式 sct 的三要素（缺一回退到自动布局）

1. `<umfTarg>0</umfTarg>`（关闭 Target 对话框内存布局，`1` = 用对话框，忽略 sct）；
2. `<ScatterFile>` 指向本板 sct（相对 uvprojx 的 MDK-ARM 目录）；
3. Linker `Misc` 追加 `--remove`（丢未用段；G5 另带 `--diag_suppress 6918`）。

只填 `<ScatterFile>` 而 `umfTarg=1` 时，Keil 照旧按自动布局报 `L6220E LR_IROM1 65812 > 65536`（M450 实测）。

### 逐板结果

- **M450**：`targetBoard_M450_RASPI_20260106.sct` 新建（`LR_IROM1 0x08000000 0xFE00` / `RW_IRAM1 0x20000000 0x1C000` / `LR_GITVER 0x0800FE00 0x100` / `LR_VER 0x0800FFFC 4`），工程切 sct 后 **0 Error / 0 Warning 出 hex**：`Code=60500 RO-data=3960 RW-data=276 ZI-data=46260`（Code+RO=64460B，占 65024B 代码区 99.1%，余量仅 564B）。
- **6M3S**：同口径新建/改写 `dwLaser_Bootloader.sct`（IRAM 0x30000）后仍失败。用临时放宽代码区到 128KB 的构建量得真实镜像 `ER_IROM1 [0x08000000,0x08011974)` = **72052B**，超 boot 区可用 65024B 共 **7028B**（随后 sct 已还原为 0xFE00，未入库放宽版）。另有既有告警：`AppConfig.h:98 SW_VERSION` 与 `myConfig.h:14` 重定义。
- **G9**：`MCU_Application/config` 只有 `6M3S_JL_FC`/`G5_TRI_A1_20260915`/`LYPE_2V0_M450` 三个目录，G9 无 `BoardConfig.h`/`AppConfig.h`/`sPlcConfig.h`；其 boot uvprojx 无 config include、`<OutputDirectory>` 误指 `targetBoard_M450_RASPI_20260106\`、`Define=LDR2P1_RASPI_G9_A1_20250322_DUAL`。属整块板级配置层缺失，不是补 include/宏能解决。

### 需所有者定（两项）

- 6M3S boot 超 7.0KB：**裁功能**（USBH/fatfs/HAL 模块取舍，会动升级能力）还是**改 boot 分区容量**（动 flash map，APP 起点随之后移）？
- G9 是否补整套板级配置（引脚 / EPROM 容量 / 通道 / 型号码），属规格级决定。
### boot 与 APP「成对」核验（2026-12-23，所有者口径：bootload 与 APP 成对生成）

- **版本块配对已通**：M450 / 6M3S 的 `AppConfig.h` 版本块与 G5 同口径（`BOOTLOAD_LASER_VENDOR` 0x0800FFFC / `BOOTLOAD_BOARD_VENDOR` 0x0800FFFD / `BOOTLOAD_MAIN_ADDRESS` 0x0800FFFE / `BOOTLOAD_MINOR_ADDRESS` 0x0800FFFF / `BOOTLOAD_GIT_VERSION_ADDRESS` 0x0800FE00 / `BOOTLOAD_GIT_VERSION_SIZE` 48），APP 侧引用点 `dcHmiApp.c:2077-2078`、`sPlcCli.c:1938-1939`、`sPlcCliPort.c:474-475`、`sPlcBoot.c:67`，boot 侧 `bootLoader.c:98-100`。全仓 `BOOTLAOD_MINOR_ADDRESS` 错名 0 残留，两侧均无 `BOOTLOAD` 相关报错。**M450 boot 0E/0W 出 hex、APP 侧版本块宏全部解析通过**，配对前提成立。
- **APP 工程 include 已按 G5 口径补齐**：两板补 `../../lib/cli`、`../../lib/EasyLogger`、`../../lib/term`、`../../config`；6M3S 另补 `../../config/6M3S_JL_FC`、`../../sPlcPort/CORE_6M3S_JL_FC_1470_1940`。补后原 `elog_ext.h`/`cliPort.h`/`version_generated.h`/`sPlcConfig.h` 找不到的问题消失（错误数上升是因为更多文件编到实错，非引入回归）。
- **APP 侧板级配置层不完整（现行阻塞，32 个未定义标识符）**：这些标识符只在 G5 的 config 里有定义——
  - `AppConfig.h`：`CONFIG_BOOTLOAD_BACKUP_FILENAME`、`CONFIG_PVD_IRQ_PREEMPT_PRIORITY`、`CONFIG_PVD_IRQ_SUB_PRIORITY`、`CONFIG_PWR_CAL_PMAX_10`、`CONFIG_TIME_INPUT_OK_HOLD_MS`（注：此清单原列的 `CONFIG_SERVICE_DISABLE_TIMEOUT_MIN` 已于 2026-12-24 随 AI_RULES 10.8 全面删除，该宏在全部板都不应再存在）
  - `BoardConfig.h`：`CONFIG_EPROM_BK_START`、`CONFIG_EPROM_BK_CRC`、`CONFIG_FIBER_DETECT_MAX`、`CONFIG_SPLC_TIM_PERIOD_US`
  - `CliConfig.h`：`CONFIG_CLI_CMD_TABLE_SIZE`、`CONFIG_CLI_HISTORY_DEPTH`、`configCOMMAND_INT_MAX_OUTPUT_SIZE`
  - `sPlcConfig.h`：`DM_TREATMENT_*`、`R_*`、`SPCOIL_*_CRC_FAIL`、`SPREG_BOARD_VENDOR`、`SPREG_LASER_VENDOR`、`SPCOIL_PS250MS`、`Y_*`、`EM_ENTER_TREATMENT_HINT_HIDDEN`
  - 另有 `LaserFlag_Emiting`：定义在 `sPlcLaser.c`/`chipLaser.c`，`statusLoop.c:793` 使用时缺 extern 声明（RASPI 板端口层缺头声明）。
  **数值不得照抄 G5**：EPROM 布局（M450/6M3S 仍是 32KB 老布局）、功率校准 `PMAX_10`、光纤检测门限 `FIBER_DETECT_MAX`、定时周期与 PVD 优先级均为板级实物参数，需按板给值后补入。
- **待裁决**：APP 侧仍保留「升级前把当前 boot 备份到 U 盘 `/bootload.bak` 并回读校验 + 可从该文件重写 boot」（`sPlcBoot.c:209-254`、`sPlcCli.c:1960-2156`、`dcHmiApp.c:178`）。bootloader 内的备份/回滚已于 2026-12-23 移除（boot 区 64KB 无余量），但 APP 侧这条等价回滚路径仍在——是否保留需所有者明确。
## 上板作业单（2026-12-23 合并）

G5 全部需要人工动手的上板项（入口门、逆向 2/3、逆向 1 取证、正向 U01 五条断言、P3-8、近满 983039/983040、U02 缺 `/private`、诊断页看门狗键）已合并成一份连续作业单，按「轮次」编排、含逐字预期日志与判据：见 `待办-20261223G5上板一次过清单.md`。配套素材在 `out/boot06_build/g5_onboard/`（不入库），EPROM 前后对比用 `diff_eprom.ps1`。