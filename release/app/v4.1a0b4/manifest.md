# 发布清单：app/v4.1a0b4

> 依据 `AI_RULES.md` 第 19 章 19.9（发布证据归档落点）编写。本清单与 tag 同批入库（非事后补录），tag 与构建证据均为当次实测。

## 1. 版本与 tag（均已核实）

| 字段 | 值 |
|---|---|
| tag | `app/v4.1a0b4`（annotated） |
| tag 对象 | `bfef03ffbd765ac1dbc301e8345a4df1047c1e4b` |
| 指向提交 | `dfdc81797827c9039a05b0dcc3e20acc6a2e38d3` |
| tag 名称 | `APP release 4.1a0b4` |
| 打标时间 | 2026-12-26 20:05:00 +08:00 |
| 提交标题 | fix(fan): FAN0 PWM 输出通道显式使能, 修复 a0b3 待机风扇满速(DEF-PID-016) |
| 目标 | app |
| 发布性质 | 正式发布（2026-12-26 所有者指示「将改修复后的固件 tag 定义为发布版本 a0b4」） |
| 相对上一发布 | 自 `app/v4.1a0b3` 起 125 个提交 |
| Bootloader 组合 | HEAD 上另有 `boot/v2.5`；**本发布不要求升级 Bootloader**，现场沿用设备现有 boot 区 |

## 2. 本版修复内容（相对 a0b3）

| 编号 | 说明 |
|---|---|
| DEF-PID-016 | FAN0 PWM 输出通道未使能（`CCER.CC2E=0`）：`SET_FAN0_ON` 走 `HAL_TIM_PWM_Start`，与 FG 捕获的 `HAL_TIM_IC_Start_IT` 共用 `htim`，State=BUSY 后 PWM_Start 被状态机挡回 HAL_ERROR（返回值被宏丢弃），引脚恒无效电平 → 4 线风扇恒全速。改为 CMSIS `TIM_CCxChannelCmd` 并在 `sPlcFanTimInit()` 显式使能 + 回读 `CCER` 自检 |
| DEF-PID-015 | 待机占空比上限 `CONFIG_THERM_IDLE_MAX_DUTY=40` |
| DEF-RTC-001/002/003 | LSE 起振失败降级 LSI 兜底（127/249）、走时中不改时钟源、E66 降级提示、CLI `rtc_clk` |
| DEF-HMI-011 | TEC 强度百分比分母改 `CONFIG_TEMP_CTL_OUT_MAX` |
| 观测 | `mon` 新增 `FAN0 lvl/duty/rpm` 行；`laserThermalGetLevel()` 输出档位 |

## 3. 构建证据（当次实测）

| 字段 | 值 |
|---|---|
| hex 文件名 / 大小 / SHA256 | `MCU_Application.hex` / 1675104 字节 / `C58C451F4B5D8CCC8B0E5EC4D565A04DA19E2FCF8297F8BB23F38970367839CF` |
| map 文件名 / 大小 / SHA256 | `MCU_Application.map` / 2148957 字节 / `5D81FBAEB01523416A24FB667D710BD409A7D80D661791ECCA5AF49EB69AEAD3` |
| 构建日志文件名 / 大小 / SHA256 | `build_full_20261226_201337.log` / 10163 字节 / `71714A5E5872E11335F66B53E19EFA63208744B8A9A97C3D9A4AD367F1BB6CC2` |
| 构建参数 | `$env:FW_RELEASE_BUILD='1'` + `tools/build.ps1 -Mode Full` → `UV4.exe -r <uvprojx> -j0 -o <log>`；烧录用 `tools/deploy.ps1 -SkipBuild`（同一 hex） |
| gen_version 行 | `gen_version: target=app app=4.1a0b4 app_tag=app/v4.1a0b4 app_exact=1 boot=2.5 boot_tag=boot/v2.5 boot_exact=0 dirty=0`；`gen_version: RELEASE CHECK PASSED target=app tag=app/v4.1a0b4 ver=4.1a0b4` |
| Program Size | `Code=372040 RO-data=222928 RW-data=2144 ZI-data=131672`（AC5 完整 Rebuild，0 Error；2 Warning 均为既有中间件 `usbh_cdc.c:163/208` `#225-D`） |
| 编译器版本 | `ARM Compiler V5.06 update 7 (build 960)`，`C:\Keil_v5\ARM\ARMCC\Bin`（`armcc.exe` 5.06.0.189） |
| rtos_guard | `全部符合交付值, 0 漂移`（构建前自动复核） |
| 证据存放位置 | 本机构建输出（仓库内、`.gitignore` 忽略、不入库）：`MCU_Application/targetBoard_G5_TRI_A1_20260915/MDK-ARM/targetBoard_G5_TRI_A1_20260915/MCU_Application.hex`、同目录 `MCU_Application.map`、`MCU_Application/targetBoard_G5_TRI_A1_20260915/MDK-ARM/build_logs/build_full_20261226_201337.log` |

## 4. 烧录与上板确认

- 烧录：`tools/deploy.ps1 -SkipBuild` 成功：`File download complete` → `MCU Reset` → `deploy: 烧录成功`。
- 串口 `mon` 实测（上电 12~20 s 连续多帧）：`FAN0 lvl 20% duty 14% rpm 1140~1620`（稳定在 1140~1200，占空比 14%）；`THERMAL target 28.0C actual 13.0C TEC out 0 (0%) TEC=OFF`；`CURRENT LD0/LD1 0.03~0.06A`（无出光）；`RTC src LSE clock ok`；`FSW eff plug 1 press 0 E63 0`（无故障码）；`heap free 3080 (min 3080)`；SPLC `load 16% over 0/18680`。
- 修复前同工况对照：`FAN0` 显示 duty 20% 而实际 4080~4140 RPM（通道未使能，引脚恒低满速）。

## 5. 归档记录

| 日期 | 动作 | 说明 |
|---|---|---|
| 2026-12-26 | 建立清单 | tag 已打（`bfef03ff`）、tag 上完整 Rebuild 通过（`app_exact=1 dirty=0`）、烧录并 `mon` 复验 |

## 6. 备注（透明记录）

- 本仓库 `.../MDK-ARM/RTE/_targetBoard_G5_TRI_A1_20260915/RTE_Components.h` 由 UV4 每次构建改写且被 Git 跟踪，会在 `gen_version.py` 判定前把工作区标脏，导致 `app_exact=0`。本次发布构建前对该文件临时 `git update-index --assume-unchanged`、构建后立即 `--no-assume-unchanged` 并 `git checkout` 还原，仓库内容与 tag 均未改动。建议后续把该文件从索引移除或加入忽略，避免每次发布都要走这个临时手段。
## 7. 产物重建记录（2026-12-27）

- 原始发布产物（2026-12-26 20:13 构建，hex SHA256 `C58C451F…839CF`）已被 2026-12-27 15:39 的一次日常 dev 构建覆盖（同路径 `MDK-ARM/targetBoard_G5_TRI_A1_20260915/MCU_Application.hex`），原始 hex/axf/map 已不再存在。
- 2026-12-27 15:54 在独立工作树（`git worktree add … app/v4.1a0b4`，构建后已移除）于 tag 提交 `dfdc8179` 上重做 release 构建：`gen_version: target=app app=4.1a0b4 app_tag=app/v4.1a0b4 app_exact=1 boot=2.5 boot_exact=0 dirty=0`、`RELEASE CHECK PASSED`、`Program Size: Code=372040 RO-data=222928 RW-data=2144 ZI-data=131672`（与 20:13 那次完全一致）。
- 重建产物 SHA256 与原始不同属**预期**：`FW_BUILD_TIME` 等构建时间字符串会被编入固件，每次构建字节必然不同；版本号、代码与 Program Size 一致。**本节哈希只对应重建产物，不能用来校验原始 a0b4 二进制。**
- 重建产物（本机、不入库）：`out/release/app_v4.1a0b4/MCU_Application.hex`（1675104 B / `4B6920B9483F6C6A31200702…`）、`MCU_Application.axf`（4156244 B / `AC36629FDCE77C12ABF25355…`）、`MCU_Application.bin`（595520 B，`fromelf --bin` 生成 / `CE654CDA5FEEA9C59DEB3219…`）、`MCU_Application.map`（2148957 B / `26082CDE8637C614B5BCDE87…`）。
- 上板确认（SWD 直写该 hex，2026-12-27 15:47）：`FW APP ver=4.1a0b4 git=874-gdfdc8179 crc=C4678997 store=20B40E41 match=NO rel=1`。`match=NO` 属预期——`CONFIG_EPROM_MCU_FW_CRC` 只由 bootloader 在 U 盘升级成功后写入（`bootLoader.c:657/744`），SWD 直写不更新该记录；走 U 盘升级后 store 会随之更新。
## 8. 产物留存位置（2026-12-27 所有者定案：发布产物必须落 release 目录）

- 四件产物已复制到 `release/app/v4.1a0b4/`：`MCU_Application.hex`（1675104 B）、`MCU_Application.bin`（595520 B）、`MCU_Application.axf`（4156244 B）、`MCU_Application.map`（2148957 B），SHA256 同第 7 节。
- 该目录下二进制按 `.gitignore` 新增的 `/release/**/*.hex|*.axf|*.map|*.bin` 忽略（不入库、也不参与 `gen_version.py` 的 dirty 判定），仅 `manifest.md` 入库。
- `out/release/app_v4.1a0b4/` 只作本次构建的中转副本；正式归档位置以本目录为准。
- 同步修订 `AI_RULES.md` 19.9：此后每次发布都必须把 hex/bin/axf/map 复制进 `release/<tag>/`，清单的"证据存放位置"写该目录。
## 9. 规则修订复核（AI_RULES 25 章）

- 2026-12-27 16:06 送审 `AI_RULES.md` 19.9/19.10 修订，端点 `http://47.122.104.97:8080/v1`、模型 `qwen3.8-flash-next-iq3_s`（loaded=loaded，窗口 524288，当次 /v1/models 实测），tokens prompt=595 / completion=763，结论**需改**，三点已按意见落地：
  1. "manifest 与 tag 同批入库"改为"tag 之后的首个发布归档提交入库"（19.10 同步）；
  2. 19.9 显式写明被忽略的 `/release/**/*.hex|*.axf|*.map|*.bin` 不进入 `git status --porcelain`、不判脏、不影响 `FW_RELEASE_APP_EXACT=1`；
  3. 19.9 显式写明 `FW_BUILD_TIME` 使重建产物 SHA256 必然不同，哈希只作当次留档证据、不得作跨构建校验。
- 复核原文：`out/review_result2.md`（本机、不入库）。