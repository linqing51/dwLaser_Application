# 发布清单：boot/v2.5

> 依据 `AI_RULES.md` 第 19 章（19.1 分离发布、19.3 发布门禁、19.4 构建顺序、19.6 版本容量、19.9 发布证据归档落点）编写。
> 本清单为**发布时归档**（非事后补录）：tag、完整 Rebuild、上板烧录与读回版本均为当次实测。
> 目标板：`MCU_Bootloader/targetBoard_G5_TRI_A1_20260915`（STM32F405RGT6，板型宏 `G5_TRI_A1_20260915`）。

## 1. 版本与 tag（均已核实）

| 字段 | 值 |
|---|---|
| tag | `boot/v2.5`（annotated） |
| tag 对象 | `fe94041a66ba863682461905e5bb58cfe855aa66` |
| 指向提交 | `e3079b2d0c8bab1e118b4b8b8b96d54278acf9cc` |
| tag 名称 | `Bootloader release 2.5` |
| 打标时间 | 2026-12-22 20:21:47 +08:00 |
| 提交时间 | 2026-12-22 17:58:57 +08:00 |
| 提交标题 | docs(can): v0.1.13 P0 收尾口径同步,未改协议定案 |
| 目标 | boot |
| 版本号 | 2.5（主 2 / 次 5，各占单字节，符合 19.6 容量约束） |
| 版本源 | `BootLoadMainVer`/`BootLoadMinorVer` 引用 `FW_RELEASE_BOOT_MAJOR`/`FW_RELEASE_BOOT_MINOR`（19.2），源码未手工写版本字符 |
| 发布性质 | 正式发布（2026-12-22 所有者指示「生成 targetBoard_G5_TRI_A1_20260915 的 bootloader 发布版本 2.5」） |
| 相对上一发布 | 自 `boot/v2.4`（`c8c14194`）起 351 个提交；本次只发布 Bootloader，APP 不重打 tag |

## 2. 构建证据（当次实测）

| 字段 | 值 |
|---|---|
| hex 文件名 / 大小 / SHA256 | `targetBoard_G5_TRI_A1_20260915.hex` / 152857 字节 / `FB7EE9146921C6C9211A1FEC9403983E6D236CBA36A041E7D2A33DF9D2AC2263` |
| map 文件名 / 大小 / SHA256 | `targetBoard_G5_TRI_A1_20260915.map` / 418996 字节 / `533F671BF712172340E333C31ACF57BF7FEEB9C686BCFDAA895D9E1644228300` |
| axf 文件名 / 大小 / SHA256 | `targetBoard_G5_TRI_A1_20260915.axf` / 1305388 字节 / `9541F3E7D001E00D7036A46C54268A403DA3215F00AA4D9A214DC3F2C974C1DB` |
| 裸镜像 bootload.bin / 大小 / SHA256 | `bootload.bin`（AfterMake `convert.bat` → `fromelf --bincombined`）/ 65536 字节 / `61CBEDE8106F810379FD4D09AC1FB9F4EDB7C0A72E4CCB605D494EFA71887880` |
| 构建日志文件名 / 大小 / SHA256 | `build_full_20261222_202157.log` / 2586 字节 / `858744740CA458CEDB965A41BDCAA2732307903DF6B6BC3CDF96B53601935E77` |
| 构建参数 | `$env:FW_RELEASE_BUILD='1'` + `tools/build.ps1 -Mode Full -Project <boot 工程 .uvprojx>` → `UV4.exe -r <uvprojx> -j0 -o <log>`（工作目录 `MDK-ARM`） |
| gen_version 行 | `gen_version: target=boot app=dev app_tag=none app_exact=0 boot=2.5 boot_tag=boot/v2.5 boot_exact=1 dirty=0`；`gen_version: RELEASE CHECK PASSED target=boot tag=boot/v2.5 ver=2.5` |
| Program Size | `Code=51376 RO-data=2660 RW-data=276 ZI-data=45924`（AC5 完整 Rebuild，0 Error，0 Warning） |
| 编译器版本 | `ARM Compiler 5.06 update 7 (build 960)`（MDK Plus 5.43，`C:\Keil_v5\ARM\ARMCC\bin`） |
| 变体标识 | `MODLE_JL_FC_1470_15W_200_22_1S [variant=1470-15W mask=0x05]` |
| 分区与容量核对 | `.sct`：`LR_IROM1 0x08000000 +0xFE00`、`LR_GITVER 0x0800FE00 +0x100`、`LR_VER 0x0800FFFC +4`；镜像结束于 `0x0800FFFF`，Boot 区共 64 KB，代码段 54036 B（Code+RO）占用 65024 B 中的 83%，未越界 |
| 证据存放位置 | 本机构建输出（仓库内，被 `.gitignore` 忽略、不入库）：`MCU_Bootloader/targetBoard_G5_TRI_A1_20260915/MDK-ARM/targetBoard_G5_TRI_A1_20260915/{hex,map,axf}`、同目录 `bootload.bin`、`MCU_Application/targetBoard_G5_TRI_A1_20260915/MDK-ARM/build_logs/build_full_20261222_202157.log` |

## 3. 镜像尾字节与固定地址（构建产物 → 烧录 → 回读三段一致）

| 地址 | 含义 | 期望（构建产物） | 板上回读 |
|---|---|---|---|
| `0x0800FFFC` | 激光器型号识别码 `CONFIG_LASER_VENDOR_CODE` | `A0`（单路 0xA0，与 `MODLE_JL_FC_1470_15W_200_22_1S` 一致） | `0xA0` |
| `0x0800FFFD` | 主板识别码 `BoardVendor` | `10` | `0x10` |
| `0x0800FFFE` | 主版本 `BootLoadMainVer` | `32`（`'2'`） | `0x32` |
| `0x0800FFFF` | 次版本 `BootLoadMinorVer` | `35`（`'5'`） | `0x35` |
| `0x0800FE00` | Git 版本串 `BootLoadGitVer` | `810-ge3079b2d` | `810-ge3079b2d` |

- hex 尾记录原文：`:04FFFC00A0103235EA`（即 `A0 10 32 35`）；`bootload.bin` 长 65536 B，尾 4 字节 `A0 10 32 35`。
- 板上回读：`STM32_Programmer_CLI -c port=SWD mode=UR -r32 0x0800FFFC 1` → `0x0800FFFC : 353210A0`（小端 `A0 10 32 35`）；`-r32 0x0800FE00 3` → `2D303138` 起即 `810-…`。

## 4. 烧录与上板确认

- 烧录：`STM32_Programmer_CLI -c port=SWD mode=UR -d <boot hex> -Rst`（ST-LINK-V3SET，SN `0051003E3038510934333935`）→ `Erasing internal memory sectors [0 3]` → `File download complete` → `MCU Reset`。**未带 `-e all`**：只写 `0x08000000–0x0800FFFF`（sector 0–3），APP 区 `0x08010000` 起（sector 4 起）未改动。
- 引导口实测（复位后串口 115200 8N1）：`Bootloader:Version->2.5`、`Bootloader:GitVersion->810-ge3079b2d`、`Bootloader:Board Vendor:0x10, Laser Vendor:0xA0`、`Bootloader:Build->Dec 22 2026:20:22:09`、`Bootloader:Bootload Start :0x08000000,End:0x0800FFFF,Size:0x00010000` → 脚踏窗口超时后 `GOTO RUN APP` → `Jump Address:0x8010415`。
- APP 侧读回：`system_info` 输出 `FW BOOT ver=2.5 git=810-ge3079b2d crc=EA248018`；同次开机 `EPROM ID=047F2603 ... CRC=OK`，设备配置区与病历区未被升级路径清除（符合 0.8 与 14.7）。
- 现场佐证：本次烧录后板上 APP 仍是既有 `dev` 构建（`FW APP ver=dev git=808-gdae07b15-dirty`），说明只换了引导区，未连带改写 APP。

## 5. 已知偏差与待办

| 项 | 说明 |
|---|---|
| 构建日志落点 | `tools/build.ps1` 固定把日志写到主力板 **APP** 工程的 `MDK-ARM/build_logs/`，用 `-Project` 构建 bootloader 时日志未落到 boot 工程自己的 `build_logs/`，与 16.10「日志统一写入各工程」有偏差；建议后续给 `build.ps1` 增加按 `-Project` 推导日志目录（本次未改脚本，避免发布提交夹带构建链改动） |
| 版本字节容量 | 19.6：主/次各 1 字节，`2.10` 之前必须先改固定元数据布局；升 3.0 前需复查 `BOOTLOAD_MAIN_ADDRESS` 布局 |
| APP 配套 | 本次为空载（无最低 Boot 版本要求），APP 不需随之升级；后续 APP 若要求 `boot ≥ 2.5`，须在 `sPlcInit()` 回读校验并在发布记录声明 |
| tag 推送 | tag 已本地创建，按 19.5 未推送远端，推送与否由所有者决定 |

## 6. 归档记录

| 日期 | 动作 | 说明 |
|---|---|---|
| 2026-12-22 | 建立清单 | 发布时归档：提交 `e3079b2d` 上打 `boot/v2.5` → 发布模式完整 Rebuild（0 Error/0 Warning，`boot_exact=1 dirty=0`）→ 烧录 boot 区 → 板上与 APP 侧双向读回 `ver=2.5` |
