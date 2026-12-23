# 待办 — BOOT-06 修复的上板验收（登记 2026-12-21）

> 背景：BOOT-06（APP 升级先擦后写、失败无回退）已按所有者 2026-12-21 15:36 口径在 `MCU_Bootloader/Bootloader/bootLoader.c` 实现「备份→读回校验→擦写→写后校验→失败回滚并校验」护栏，主力板 G5 boot 全量构建 0E/0W（见《全量代码与工具审计报告_20261221.md》§十二）。**2026-12-21 16:40–22:22 已在 G5 真机完成 T1 正常升级、T4 写后失败→回滚→停机→复位恢复两项验收，均 PASS；过程中上板暴露并修复了备份区间口径缺陷（v9）；详见主报告 §12.2。**其余项仍未做，本待办继续跟踪。

## 2026-12-23 所有者定案：移除 boot 侧"升级前备份 + 失败回滚"

> 所有者口径（2026-12-23）：**移除** bootloader 里"APP 升级前把原固件备份到 U 盘、失败用备份回滚"这套功能。理由：① boot 区只有 64KB，已无空间；② 升级失败可由"重新从 U 盘升级写入"兜底，不会变砖。
>
> 落地（`MCU_Bootloader/Bootloader/bootLoader.c`）：删除 `backupMcuAppFlash` / `writeFlashAppFromUdisk` / `rollbackMcuApp` / `appUpgradeGuard` 四个函数与 `FIL AppBakFile`、`SAVE_APP_FILENAME`（G5 `AppConfig.h`）；`updateMcuApp()` 去掉 `backupCrc` 入参，两个调用点（`BT_STATE_UPDATE_MCU_APP`、`BT_STATE_UPDATE_BOTH_APP`）直接"擦写 → `getOriginAppCrc()` 写后校验"；`'N'/'O'/'P'` 三个故障码**码值保留不复用**（现场对照表已发布），当前固件不再产生。
>
> 同次修正（原 BOOT-07 回归）：`getNewMcuAppCrc`/`updateMcuApp` 的 CRC 只累加实读字节并新增 `realTotal`，尾部 0xFF 补齐仅供整字写 Flash、不进 CRC 域；CRC 域与尺寸门统一为 `APP_IMAGE_SPAN = [START,END) = 983039B`（原 `f_size > getAppFlashSize()` 会把 983040B 镜像放行、写到芯片外）。理由见 `out/boot06_build/r3_findings.md` "三(详)"节。
>
> "不会变砖"的代码依据：`BT_STATE_UPDATE_MCU_BOT` 只有定义、无实现分支；`FLASH_If_EraseApplication()` 自 `APPLICATION_FLASH_START_ADDRESS` 起擦，**boot 区不在任何擦除路径内**；失败后断电重启即回到 3 秒脚踏窗口，踩住脚踏 + U 盘 `las.cfg=U01` 即可重刷。**恢复 SOP 必须写进发布说明与维修手册：上电 3 秒内踩住脚踏。**

## 验收项（主力板 G5_TRI_A1_20260915，boot 工程烧录后经 U 盘演练）

- [x] 正常升级（2026-12-21 16:57 实测 PASS）：放新的 `ld_mcu.bin` 经 U01 触发升级 → 备份+读回校验→擦写→写后校验一致→写 `crcEpromMcu/crcEpromLcd`→自动重启进入新 APP；`old_mcu.bin` 留存于 U 盘且长度恒为 **983,039B（END−START，与 CRC 口径一致；原登记的 64KiB/0x10000 为早期口径笔误，G5 APP 区实为 0x08010000–0x080FFFFF）**。证据链见主报告 §12.2（`out/boot06_build/boot_*.log`）。**注：该项的"备份+读回校验"半段随 2026-12-23 定案作废，须按下方新判据复测。**
- [ ] ~~升级中断拔盘（擦写中途）：再上电用留存 `old_mcu.bin` 走 U04 人工恢复~~ —— **作废**（备份已移除）。替代判据：擦写中途拔盘/断电 → 原故障码停机（红 LED 摩斯码）、不重启进半写 APP → 断电重启、窗口内踩住脚踏重刷同一镜像 → 升级成功、复位进 APP。boot 区完好可自证（引导口版本串照常打印）。
- [x] 写后校验失败→回滚（2026-12-21 22:06 实测 PASS，经 v14-test 临时注错钩子触发，钩子已移除、正式树重建与已验证 v13 字节尺寸一致并已烧录）：观察到先回滚（13.7s，回滚全区间校验通过，无 `'P'`）、再以 `'B'`（BT_FAIL_CHECKSUM_MCU_APP_FLASH）停机、不重启不写 EPROM；复位后旧 APP 正常启动到 `CLI ready`，FLASH 已回到原固件成立。注：纯「内容 CRC 不匹配镜像」本身不会触发写后失败（`updateMcuApp` 按读入文件内容自算 CRC，写后自洽，bootLoader.c:1122），故用钩子走真实回滚链路；钩子证据见 §12.2。**该项随 2026-12-23 定案作废（回滚路径已不存在）。**
- [ ] ~~备份不可写场景（U 盘写保护/满）：报 `'N'`~~ —— **作废**（不再有备份写动作）。替代观察点：U 盘写保护/满 对升级路径**不应再有影响**（升级只读 U 盘、写 FLASH），可作为回归项确认。
- [ ] ~~回滚文件不可用（拔盘后进入回滚路径）：报 `'O'`~~ —— **作废**（回滚路径已不存在）。
- [ ] 边界：升级前后设备配置区不被触碰（0.8/14.7 口径）；病历清除仍只在升级成功路径发生（14.1）。**补充判据：升级后 U 盘不得再出现 `old_mcu.bin`（备份功能已移除）。**
- [ ] 上板新发现待处置（见 §12.2）：G5 ESTOP/脚踩未配置——**已登记《待办-20261221G5急停脚踩ESTOP配置.md》，所有者 2026-12-21 22:38 指示由其手动处理**（含临时旁路分支 `bootLoader.c:414-422` 的去留选项 A/B）；`bootLoader.c:1386` `printf("%c",0xEF)` 显示乱码（基线既有，修否待定）；U 盘当前 `ld_mcu.bin` 为 T4 坏镜像，好镜像在 `out/boot06_build/ld_mcu_good_backup.bin`，是否还原待定。
- [ ] 上板新发现待处置（见 §12.2）：G5 ESTOP/脚踩未配置——**已登记《待办-20261221G5急停脚踩ESTOP配置.md》，所有者 2026-12-21 22:38 指示由其手动处理**（含临时旁路分支 `bootLoader.c:414-422` 的去留选项 A/B）；`bootLoader.c:1386` `printf("%c",0xEF)` 显示乱码（基线既有，修否待定）；U 盘当前 `ld_mcu.bin` 为 T4 坏镜像，好镜像在 `out/boot06_build/ld_mcu_good_backup.bin`，是否还原待定。
- [ ] 三台 RASPI boot（M450/6M3S/G9）当前为 BOOT-04 基线欠账（include/宏缺失）编译不过；其修复后须重跑 G5 同组用例中的可适配子集。

## 提交与复核状态

- **2026-12-23 变更已提交并推送**：`f7ce1d8b refactor(boot): 移除APP升级前备份/失败回滚(所有者2026-12-23定案)` → `master` 已推远端（`5bc7850a..f7ce1d8b`）。改动 3 文件（`bootLoader.c` / G5 `AppConfig.h` / 本文档），+67/−188。
- **2026-12-23 构建与上板证据**：AC5 完整 Rebuild `Code=50444 RO=2660 RW=276 ZI=45364`，**0 Error / 0 Warning**（较 `boot/v2.5` 的 `Code=51376` 减 932B）；`bootload.bin` 65536B，尾 4 字节仍 `A0 10 32 35`，`0x0800FE00` 版本串 `811-g5bc7850a-dirty` 完好。SWD 烧录 `-c port=SWD mode=UR -d <hex> -Rst` → `Erasing internal memory sectors [0 3]` → `File download complete`（未带 `-e all`，APP 区未动）。回读 `0x0800FFFC = 353210A0`、`0x0800FE00 = 2D313138`、`0x08010000 = 2001A978`。引导口实测：`Version->2.5` / `GitVersion->811-g5bc7850a-dirty` / `Build->Dec 23 2026:10:02:40` → 脚踏窗口超时 → `Jump Address:0x8010415` → APP 起；APP 侧 `FW APP crc=0CCF3FE3`（与烧录前一致，APP 未受影响）、`FW BOOT ver=2.5 crc=383AA4A4`、`EPROM ID STATUS=OK CRC=OK`。机检 `tools/audit_rules.ps1` 18 项 0 违规。
- 三方模型会诊（0.9/第 25 章）已执行三轮（针对 2026-12-21 的 BOOT-06 护栏实现）：三模型对 B6-01..B6-06 verdict 全部 PASS、无实质分歧；脚本按矩阵机判存在「漏条/签名」型误判，已按 0.9④ 登记为会诊未决，交所有者按 0.3 关闭确认（记录见主报告 §12.1）。**2026-12-23 的移除改动尚未送会诊（属删除既有特性，非新增序言性逻辑；如需按 0.9 复核请指示）。**
- 待所有者：~~① 会诊未决关闭确认~~（**已闭案**：所有者 2026-12-21 22:30 确认关闭，见主报告 §12.1「结案」条）；~~② `Optim 1→2` 口径追认~~（**已追认**：所有者 2026-12-21 22:32「Optim 2 可以」，见主报告 §12）；③ G5 ESTOP——**已转《待办-20261221G5急停脚踩ESTOP配置.md》，所有者手动处理**；④ 按路径提交/推送授权；⑤ U 盘坏镜像是否还原。

## 关联

- 主报告 §5.1.1（问题详细描述）、§5.1.2 与《待办-20261221Bootloader审计BOOT-02-03-04.md》（BOOT-02/03/04 修复待办，含 BOOT-04 include 欠账）。
- 构建证据：`out/boot06_build/`（v1–v8 与 RASPI 归因日志，不入库）。
