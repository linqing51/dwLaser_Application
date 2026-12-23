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

## 待上板验证（需构造文件 / 需踩脚踏）

- [ ] 截断镜像：`ld_mcu.bin` 截到 ~200KB（保留合法头 8 字节）走 `U01` → 期望 `'8'` 停机，且 APP 区未被擦除（断电重启能正常进 APP）。
- [ ] 0 字节 / 8 字节以下 `ld_mcu.bin` → 期望 `'8'`。
- [ ] 头 8 字节被破坏（如首字改成 `0x12345678`）→ 期望 `'8'`。
- [ ] `las.cfg=U02` 而 U 盘无 `/private` → 期望 `'2'`，屏幕文件系统**不得**被格式化。
- [ ] 正常 `U01` 全流程（沿用《待办-20261221Bootloader修复BOOT-06上板验收.md》项 4 判据：升级成功 + 写后 CRC 自洽 + U 盘不得再出现 `old_mcu.bin` + 配置区不动 + 病历只在成功路径清）。
- [ ] 近满镜像回归（983037/983038/983039B，BOOT-07 遗留项）。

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

## P2 / P3 剩余（未做，按优先级排队）

| 编号 | 状态 | 问题 | 结论 |
|---|---|---|---|
| P2-4 | 保留 | `U04`（`/leprom.bin`）整片回写 EPROM，含 CONFIG 区序列号/功率标定 | **所有者裁决：按设计保留**（工程维护命令可绕过安全锁） |
| P2-5 | 保留 | 擦除前失败（`'1'` 缺 `ld_mcu.bin`、`'8'` 尺寸/向量表非法）走停机摩斯 | **所有者裁决：按设计保留**（不正确的升级一律停机报码死等） |
| P2-6 | **已修** | `getOriginAppCrc()` 原用固定宏、擦除/查空用芯片实测值，小容量器件会越界读 | 见「P2 裁决与整改」：`appImageSpan()` 统一四处口径 |
| P2-7 | 保留 | LCD 侧 CRC 是「逐文件 CRC 相加」（`crcUdisk += ...`） | **所有者裁决：按设计保留**（现有判据已足够） |
| P3-8 | 低 | MCU 升级 `clearEprom(CLEAR_EPROM_ALL)` 顺带清掉 LCD CRC 记录 → 之后每次 U02/U03 都要重刷屏 | 确认是否接受 |
| P3-9 | 低 | `UPDATE_BOTH_APP` 中 LCD 被判跳过时直接 `RUN_APP`，与单 MCU 路径「成功即 RESET」不一致 | 统一为 RESET |
| P3-10 | 低 | IDLE 里 `SET_FAN0_TIM_PWM(30)` 在本板是 `__nop()`（`BoardConfig.h:283`），实际 `SET_FAN0_ON` 把脚拉高=全速，日志却写 30%；另有重复行 `OUTPUT->AIM_PWM`（`:219`/`:224`）、"Applicent" 拼写 | 修日志/注释 |
| P3-11 | 低 | `getNewLcdAppCrc` 把全局 `LastPGAddress` 当已读字节计数用（`:1150`） | 改局部变量 |
| P3-12 | 低 | `f_close`/`f_closedir` 返回值未判（`/seprom.bin` 可能静默截断） | 判返回值 |
| P3-13 | 低 | G5 ESTOP 临时旁路（`:407`/`:423`）靠注释「勿发布」，会编进发布件 | 改由显式 `-DBOOT_ALLOW_ESTOP_BYPASS` 控制 |
| P3-14 | 低 | `char fileName[256]` + `sprintf("%s/%s")` 递归，深目录+LFN 可超界 | 加长度检查 |

## 未决（需所有者拍板）

- 是否出 `boot/v2.5.1` 发布（本改动 + BOOT-07 CRC 域修复都未进过发布件），或在 `release/boot/v2.5/manifest.md` 标注已知缺陷。
- 本改动是否按 AI_RULES 第 25 章送三方会诊（2026-12-23 的移除改动同样尚未送会诊）。
- `MCU_Bootloader/targetBoard_G5_TRI_A1_20260915/MDK-ARM/*.uvprojx` 的 Keil XML 重排改动仍游离在工作树（另一会话遗留，未纳入提交）。
