# 发布清单：app/v4.1a0b3

> 依据 `AI_RULES.md` 第 19 章 19.9（发布证据归档落点）编写。本清单为发布时归档（非事后补录）：tag 与构建证据均为当次实测。

## 1. 版本与 tag（均已核实）

| 字段 | 值 |
|---|---|
| tag | `app/v4.1a0b3`（annotated） |
| tag 对象 | `89321af388ebf817e5a6e183a453768d85db0938` |
| 指向提交 | `6762d0857731f45c775bbff9f5373d8243493e0d` |
| tag 名称 | `APP release 4.1a0b3` |
| 打标时间 | 2026-12-20 13:31:11 +08:00 |
| 提交时间 | 2026-12-20 13:31:04 +08:00 |
| 提交标题 | chore(hmi): 提交工作区剩余改动(诊断页看门狗键/选项页进度条布局/Keil Flash 算法) |
| 目标 | app |
| 发布性质 | 正式发布（2026-12-20 所有者指示「全部提交，并生成发布版本」） |
| 相对上一发布 | 自 `app/v4.1a0b2` 起 286 个提交；Bootloader 本次不重打 tag，沿用 `boot/v2.4` |

## 2. 构建证据（当次实测）

| 字段 | 值 |
|---|---|
| hex 文件名 / 大小 / SHA256 | `MCU_Application.hex` / 1601999 字节 / `C5DF8DE586979B9ACB1AD2728436642967097A3BA45466231B64A5C34DEE9B26` |
| map 文件名 / 大小 / SHA256 | `MCU_Application.map` / 2055771 字节 / `3D1519E5A788E72DF04BF50AC00399C9970223267DED0DE3E4D2613B82B1C2B5` |
| 构建日志文件名 / 大小 / SHA256 | `build_full_20261220_133113.log` / 10078 字节 / `282FB9B6C2A81656FEE5AEEA880CFD8F77AE0F8BA8185A5C9536A25358FEA4C8` |
| 构建参数 | `$env:FW_RELEASE_BUILD='1'` + `tools/deploy.ps1 -Mode Full` → `tools/build.ps1 -Mode Full` → `UV4.exe -r <uvprojx> -j0 -o <log>` |
| gen_version 行 | `gen_version: target=app app=4.1a0b3 app_tag=app/v4.1a0b3 app_exact=1 boot=2.4 boot_tag=boot/v2.4 boot_exact=0 dirty=0`；`gen_version: RELEASE CHECK PASSED target=app tag=app/v4.1a0b3 ver=4.1a0b3` |
| Program Size | `Code=350752 RO-data=218256 RW-data=2040 ZI-data=129716`（AC5 完整 Rebuild，0 Error，2 Warning 均为既有中间件 `usbh_cdc.c:163/208` `#225-D`） |
| 编译器版本 | `ARM Compiler V5.06 update 7 (build 960)`（`C:\Keil_v5\ARM\ARMCC\Bin`） |
| 证据存放位置 | 本机构建输出（仓库内，已按 `.gitignore` 忽略、不入库）：`D:\GitHub\dwLaser_Application\MCU_Application\targetBoard_G5_TRI_A1_20260915\MDK-ARM\targetBoard_G5_TRI_A1_20260915\MCU_Application.hex`、同目录 `MCU_Application.map`、`D:\GitHub\dwLaser_Application\MCU_Application\targetBoard_G5_TRI_A1_20260915\MDK-ARM\build_logs\build_full_20261220_133113.log` |

## 3. 烧录与上板确认

- 烧录：`tools/deploy.ps1 -SkipBuild`（同一 hex）成功：`File download complete` → `MCU Reset` → `deploy: 烧录成功`。首次 `deploy.ps1 -Mode Full` 构建通过但烧录报 `ST-LINK error (DEV_CONNECT_ERR)`，重试烧录成功。
- 串口 `system_info` 实测：`FW APP ver=4.1a0b3 git=749-g6762d085 crc=20B40E41 store=00000000 match=NA rel=1`；`FW BOOT ver=2.4 ...`。

## 4. 归档记录

| 日期 | 动作 | 说明 |
|---|---|---|
| 2026-12-20 | 建立清单 | 发布时归档：tag 已打、完整 Rebuild 已通过、烧录并读回版本确认 |

## 产物补录（2026-12-27）

- 当次发布未把二进制落到 `release/<tag>/`（19.9 于 2026-12-27 才定案要求），原 hex/map 已被后续构建覆盖。本次在 tag 提交 `6762d085` 的独立工作树重做 release 构建补齐：
  - 构建方式：tag 内当时的 `tools/build.ps1 -Mode Full` + `$env:FW_RELEASE_BUILD='1'`，日志 `build_full_20261227_161031.log`；`gen_version: app=4.1a0b3 app_tag=app/v4.1a0b3 app_exact=1 dirty=0`、`RELEASE CHECK PASSED`。
  - `Program Size: Code=350752 RO-data=218256 RW-data=2040 ZI-data=129716` 与第 2 节当次记录**逐项一致**；hex 1601999 B、map 2055771 B 也与当次大小**完全一致**，可作内容一致的强旁证。
  - 现目录产物：`MCU_Application.hex` 1601999 B / `B9BFC74D273B91DE3477…`、`MCU_Application.bin` 569532 B（`fromelf --bin` 生成）/ `59140858144FE2EB3EB5…`、`MCU_Application.axf` 4019292 B / `DB796A20560A774E7D3D…`、`MCU_Application.map` 2055771 B / `8C13D56A1DC12A5160FA…`。
  - 哈希与第 2 节记录（`C5DF8DE5…` / `3D1519E5…`）不同属预期：`FW_BUILD_TIME` 编入镜像。**本目录四件为"重建件"**，第 2 节哈希对应"当次原件"，两者不可互换校验。