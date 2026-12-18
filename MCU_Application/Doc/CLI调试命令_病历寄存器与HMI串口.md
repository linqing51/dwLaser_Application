# CLI 调试命令：病历区、sPLC 寄存器与 HMI 串口（G5_TRI_A1_20260915）

> 适用范围：`AI_RULES.md` 第 13 章 13.1 维护集合内的工程（现为主力板 `MCU_Application/targetBoard_G5_TRI_A1_20260915` 与 RASPI 系列）；文中地址与命令行为以主力板 G5 实测为准，其他板按各自 `sPlcConfig.h`/`BoardConfig.h` 对照。
> 实现位置：`MCU_Application/sPlcPort/sPlcCli.c`（产品级命令，经 `CliProductInit` 注册）。
> 调试串口：USART3，固定 115200 8N1，VT100 终端；命令名支持 Tab 补全（`CliConfig.h` 补全表已由 32 提升到 64）。
> 与 HMI 串口（USART1）相互独立：因此即使把 HMI 波特率设错、屏幕链路失联，仍可从调试串口用 `hmi_baud default confirm` 改回。

## 1. 命令总览

| 命令 | 参数 | 性质 | 用途 |
| --- | --- | --- | --- |
| `rec_stat` | 无 | 只读 | 患者数/记录数、区块范围与字节、空闲与已用百分比、DM 计数、行尺寸 |
| `rec_list` | `[start] [count]` | 只读 | 按表内索引列患者（默认 0 10，单次 count ≤ 32） |
| `rec_pat` | `<id>` | 只读 | 单个患者资料 + 其全部治疗记录（最多显示 20 条） |
| `rec_show` | `<index>` | 只读 | 单条治疗记录全字段解码 |
| `rec_check` | 无 | 只读 | 一致性扫描：行数 vs DM 计数、行有效性（PASS/FAIL） |
| `rec_del_pat` | `<id> confirm` | **破坏性写** | 删除患者并级联删除其全部记录 |
| `rec_del_rec` | `<index> confirm` | **破坏性写** | 按索引删除单条记录（墓碑 + 安全压缩） |
| `rec_demo` | `<recMin> <recMax> confirm` | **破坏性写** | 追加虚拟病历直到写满，用于容量/压力验证 |
| `reg_map` | 无 | 只读 | sPLC 字寄存器分区表（起止字地址与字数） |
| `reg_get` | `<word_addr>` | 只读 | 读 1 个字寄存器（十进制 + 十六进制 + 分区名） |
| `reg_dump` | `<start> [count]` | 只读 | 连续字寄存器十六进制转储（默认 16 字，单次 ≤ 64 字，每行 8 字） |
| `reg_set` | `<word_addr> <value> confirm` | **写** | 写 1 个字寄存器（value 支持 `0x` 前缀） |
| `reg_bit` | `<bit_addr>` | 只读 | 读 1 个线圈位 |
| `reg_bit_set` | `<bit_addr> <0\|1\|t> confirm` | **写** | 线圈位复位 / 置位 / 翻转 |
| `hmi_baud` | `[<rate>\|default] confirm` | 只读 / **写** | 查看或运行期修改 HMI 串口（USART1）波特率并落盘 NVRAM |
| `watchdog` | `[status]` | 只读 | 查看独立看门狗（IWDG）状态；使能开关仅经诊断页按键 `GDDC_PAGE_DIAGNOSIS_KEY_WATCHDOG` 写入 |
| `delay_test` | `[<us> <loops>]` | 只读 | 用 DWT CYCCNT 实测 `softDelayUs/softDelayMs` 的 nominal/measured/相对误差；带参跑自定义组合，另给 `tick=`（HAL 毫秒交叉验证）与 `req=`（请求周期数） |
| `cal therm` | 见第 8 节 | 只读 / **开激光写** | 激光热管理标定：`run confirm` 无激光基线、`laser <dac> <sec> CONFIRM` 人工开光扫描、`tune <dac> <sec> CONFIRM` 一次同时整定最低噪音风扇档与 NN-PID（开两次光，硬上限 120s/次）、`clear confirm` 清标定、`abort` 立即关光 |

所有写类命令都要求末位参数严格等于 `confirm`（不接受前缀缩写），缺少该令牌时只提示用法、不执行任何写入。

**`help` 输出的字段分色**：`help` 打印全部命令帮助串时按字段着色，便于把命令名和后面的说明一眼分开——命令名（首行第一个词）绿色 `ESC[32m`、同一行的参数摘要（含冒号）黄色 `ESC[33m`、说明正文白色 `ESC[37m`；块与块之间保留原来的空行，复位码落在说明行尾而不占独立一行。

- 实现位置 `MCU_Application/lib/cli/cli_console.c` 的 `prv_helpWriteColored()`（只对 `help` 这一条命令生效），按帮助串既有格式（`"\r\n<cmd> [参数]:\r\n <说明>"`）解析，官方 `lib/cli/FreeRTOS_CLI.c` 保持原样。
- 其它命令自身的用法提示（如 `mon` 无参数时打印的用法）仍是单色，不在此路径。
- 主机端必须是 VT100/ANSI 兼容终端（PuTTY、Tera Term、MobaXterm 等）；若工具把 `ESC[32m` 显示成可见字符，属终端不兼容，不是固件问题。
- `config/G5_TRI_A1_20260915/TermConfig.h` 里 `TERM_VT100_ENABLE` 或 `TERM_COLOR_ENABLE` 置 0 时，颜色宏为空串，帮助输出自动退化为纯文本（格式与内容不变）。

## 2. sPLC 寄存器模型

- `NVRAM0[]` 为 16 位字阵列，`CONFIG_NVRAM_SIZE` 为总字数；字地址按 `MR → DM → R → EM → T → T_ENA → TD → X → Y → SPREG → SPCOIL → TMP` 连续排布，分区边界由 `config/G5_TRI_A1_20260915/sPlcConfig.h` 的 `*_START/*_END` 定义。
- 保持语义：`MR`（保持线圈）、`DM`（保持数据寄存器）随掉电保存；`R/EM/T/TD/X/Y/SPREG/SPCOIL/TMP` 为运行区。
- 位地址 = 字地址 × 16 + 位号，读写走 `LD / SSET / RRES / FLIP`，与梯形图指令语义一致。
- 病历计数镜像在 DM：`DM_TREATMENT_NUM`（记录数）、`DM_TREATMENT_PATIENT_NUM`（患者数）、`DM_TREATMENT_NEXT_ID`（编号高水位），`rec_stat` / `rec_check` 会与实时表计数对照。

常用地址（G5 板，字地址）：

| 符号 | 地址 | 说明 |
| --- | --- | --- |
| `DM_START` | 32 | DM 起始 |
| `DM_TREATMENT_NUM` | 43 | EPROM 已存治疗记录总数 |
| `DM_TREATMENT_PATIENT_NUM` | 46 | EPROM 已存患者数 |
| `DM_TREATMENT_NEXT_ID` | 47 | 患者编号高水位 |
| `DM_HMI_BAUD_100` | 48 | HMI 串口波特率 / 100（1152 = 115200，0 = 用板级默认） |
| `R_START` | 96 | 非保持线圈起始（位地址 1536 起） |

## 3. 病历区命令用法

### 3.1 概览

```
rec_stat
```

输出字段含义：

- `block`：病历区块在 EPROM 的起止地址与总字节 `CONFIG_EPROM_TREATMENT_SIZE`；
- `tables`：`treatmentGetPatientCount()` / `treatmentGetRecordCount()` 实时值；
- `DM`：开机扫描重建后落在 DM 的计数镜像，用于发现“表已变、DM 未同步”；
- `space`：`treatmentGetFreeBytes()`（两表之间空隙）与已用百分比，与列表页容量进度条同一口径；
- `limits`：全记录时的条数上限、患者物理槽上限、PVD 写入门控状态；
- `rows`：患者行 24B、记录行 28B。

### 3.2 浏览

```
rec_list            // 前 10 位患者
rec_list 20 30      // 从索引 20 起列 30 位
rec_pat 2           // AR 0002 资料 + 全部记录
rec_show 5          // 索引 5 的记录全字段
```

`rec_pat` 输出示例：

```
PATIENT idx=0 AR 0002 F age=45 name=Ankita records=3
  #   0 rtc=2026-12-02 21:03:11 power=34W E=167.9J T=10s pulse=MP
```

`rec_show` 额外解码 `wave`（波长）、`protocol`（协议）、`pulse`（CW/MP）、`schemeIndex`、`posWidth/negWidth`、`magic`（COMMIT/PENDING/TOMB/BLANK）与 `recSeq`。

### 3.3 一致性检查

```
rec_check
```

逐行扫描患者表与记录表，检查：

- 扫描行数是否等于 API 计数、是否等于 DM 镜像；
- 患者行：id 非 0 且 ≤ 32767、性别为 1/2、年龄 ≤ 150、姓名含结束符；
- 记录行：状态机为 `COMMIT`、外键非 0/0xFFFF、波长 1..9、协议 0..9。

任一项不满足输出 `RESULT : FAIL`，并在前两行给出 `bad=` 计数。该命令纯只读，可用于产线抽检与故障取证。

### 3.4 写操作

```
rec_del_pat 12 confirm     // 删除 AR 0012 及其全部记录
rec_del_rec 3 confirm      // 删除索引 3 的记录
rec_demo 5 20 confirm      // 每位患者 5..20 条，追加直到写满
```

- `rec_demo` 等价于诊断页“虚拟病历填充”，但由 CLI 触发、不清空既有数据；写满后返回新增患者数、记录数与该时刻空闲字节。
- 删除立即落盘（墓碑 + 压缩），不可撤销；删除患者会级联删除记录。
- **固件门控（不只靠本约束）**：所有写类命令执行前统一调用 `treatmentHmiDebugWriteBlock()`，由固件判定当前是否允许写：

| 当前状态 | 结果 |
| --- | --- |
| 待机页、病历列表/记录/编辑页、方案/选项/信息/诊断页等 | 放行 |
| READY（可出光）、核对页 `VERIFY_TREATMENT_NEW/USER`、放弃页、删除确认页 | 拒绝，提示 `treatment/verify flow in progress` |
| USB 操作页或导入导出流程在途 | 拒绝，提示 `USB import/export in progress` |

- 被拒绝时会打印 `page=<当前页ID>`，改回待机页即可重试；`eprom_clear`、`eprom_test`、`bkram_clear`、`reg_set`、`reg_bit_set`、`hmi_baud` 同样受此门控。

## 4. 寄存器命令用法

```
reg_map                 // 分区表
reg_get 43              // 读 DM_TREATMENT_NUM
reg_dump 32 16          // 从 DM_START 起看 16 个字
reg_set 43 0 confirm    // 写 DM_TREATMENT_NUM(仅调试, 不同步表结构)
reg_bit 1536            // 读 R_START 第 0 位
reg_bit_set 1536 1 confirm
```

注意事项：

- `reg_set` 只改 RAM 中的 `NVRAM0`，保持区（MR/DM）由 sPLC 既有保存机制在后续周期写回 EPROM；不要用它修改与表结构强相关的计数（`DM_TREATMENT_*`），否则会与真实表计数不一致（`rec_check` 会报 FAIL）。
- `reg_bit_set` 可直接改变输出/使能类线圈，属高风险操作，务必确认位地址含义后再执行。
- 位地址越界、字地址越界都会被拒绝并提示合法范围。

## 5. HMI 串口波特率命令

```
hmi_baud                        // 查看 current / stored / default 与允许范围
hmi_baud 921600 confirm         // 改到 921600(立即重配 USART1 并写 NVRAM)
hmi_baud default confirm        // 回到板级默认 CONFIG_GDDC_UART_BAUDRATE(115200)
```

规则：

- 允许范围 `CONFIG_GDDC_UART_BAUDRATE_MIN`(9600) ~ `CONFIG_GDDC_UART_BAUDRATE_MAX`(3000000)，且必须是 100 的整数倍（存储单位 100baud，保证落盘回读完全一致）。
- 运行值存 DM 区 `DM_HMI_BAUD_100`（`DM_START + 16`，即字地址 48，单位 100baud，1152 = 115200）；写命令成功后立即整片落盘并更新 CRC，下次上电即按新值初始化，无需改 `usart.c` 或重新编译。
- 值为 0、越界或 EPROM CRC 校验失败时，上电回落板级默认值，不会出现"设错后再也起不来"的状态。
- **触摸屏侧串口参数必须同步改成同一波特率**，否则 HMI 链路中断；屏幕侧改完再执行本命令，或先执行本命令再改屏幕，二者之间会短暂失联。
- 重配失败（`HAL_UART_Init` 返回错误）会自动回滚到改前值并返回失败提示，不会把链路留在无效状态。
- 重配会先排空发送缓冲再切换（最多等 `CONFIG_GDDC_UART_TX_WAIT_MS`），超时未发完的残留数据被丢弃，屏幕侧可能收到一帧不完整命令，属正常代价；不要在治疗过程中改。
- 调试串口是独立 USART3，不受影响，可随时用 `hmi_baud default confirm` 救回。

## 6. bootloader 维护命令

```
boot_update status              // 当前引导区 CRC/版本/构建号 + 备份文件状态
boot_update backup              // 把当前引导区备份到 U 盘 /bootload.bak 并回读校验
boot_update update CONFIRM      // 写入 U 盘 /bootload.bin(必须 64KB), 写后回读整片 CRC
boot_update restore CONFIRM     // 用 /bootload.bak 回滚引导区
```

规则：

- `status` 只读不受门控；`backup/update/restore` 三种写模式统一调用 `treatmentHmiBootUpdateBlock()`：必须同时满足“当前页 ∈ {5 个待机页, 选项页, 诊断三屏}”“无治疗/记录流程在途”“无 USB 导入导出”“已进入工程模式”，否则打印 `refused (...)` 且不发生任何擦写。
- 校验四道且缺一不可：文件长度必须等于 `BOOTLOADER_FLASH_SIZE`、向量表（栈顶在 SRAM/CCM 且 8 字节对齐、复位向量落在引导区且为奇地址）、底部厂商码与版本字符、整片 CRC。
- 擦写前必须先 `backup` 成功；`update/restore` 会内部先备份当前引导区，备份失败即中止，不会出现“擦了一半没有退路”。
- 写入完成后以 Flash 实际内容复核整片 CRC；失败时 `update` 自动用 `/bootload.bak` 回滚，回滚失败会打印 `CRITICAL ... use SWD`。
- 成功后**不会自动重启**，须执行 `reset_mcu` 让新引导区生效。
- 与诊断页 `KEY_UPDATE_BOOTLOAD_REQ/YES/NO` 共用同一实现 `sPlcPort/sPlcBoot.c`（`sPlcBootValidateImage / sPlcBootBackupCurrent / sPlcBootProgramImage`），不允许各自维护擦写循环；诊断页流程仍是 REQ → 人工 YES/NO。

## 7. 独立看门狗命令

```
watchdog                        // 等同 watchdog status
watchdog status                 // 只读：cfg / running / timeout / pr / reload / feeds / lastreset
```

规则：

- **CLI 只读**：固件（release 与 dev）不自动开启看门狗（所有者 2026-12-18 裁决），使能开关的**唯一**写入口是诊断页状态保持型按键 `GDDC_PAGE_DIAGNOSIS_KEY_WATCHDOG`（控件 ID 317，管理员密码进入）：按下置 1、弹起置 0，均落盘，**重启后生效**。原 `watchdog on|off confirm` 写命令已移除，传入其他参数回 `read-only` 提示。
- 实现为寄存器级自管理（`sPlcPort/sPlcWatchdog.c` 直接写 `IWDG->KR/PR/RLR/SR`），**不依赖** STM32CubeMX 的 `.ioc`/`MX_IWDG_Init`，也没有打开 `HAL_IWDG_MODULE_ENABLED`；重新生成 CubeMX 代码不会丢掉看门狗。
- 使能开关存 DM 区 `DM_WATCHDOG_ENABLE`（`DM_START + 17`，即字地址 49；0=下次上电不启动，1=启动），固件无默认开启来源（`CONFIG_WATCHDOG_DEFAULT_ENABLE` 已删除），无有效值时不启动。
- 窗口 = `CONFIG_WATCHDOG_PRESCALER`(/64) + `CONFIG_WATCHDOG_RELOAD`(4000)，标称 `4000*64/32000 = 8.0s`；`timeout` 字段由寄存器回读换算，不是写死的常量。
- 喂狗点只有 `mainAppTask` 主循环每轮一次；引导区擦除按扇区、镜像校验/备份/写入按块在循环内补喂（`flash_if.c` 的 `FLASH_If_EraseHook` + `sPlcBoot.c` 各分块点），因此 boot 更新这类长操作不会误触发复位。
- `lastreset` 为 `IWDG` 表示上次复位由看门狗触发（上电最早时刻捕获 `RCC_FLAG_IWDGRST` 后清标志）；`other` 表示普通上电/引脚复位等。
- 本命令不再有写子命令；诊断页按键写入时不受 `treatmentHmiDebugWriteBlock()` 门控（诊断页按第 17 章第 7 条必须放行），配置只在重启后生效。
- **IWDG 一旦启动只能靠复位停止**：按键弹起（置 0）只是把“下次上电是否启动”置 0，本次运行仍继续计数并从当前窗口开始要求喂狗。

## 8. 编译与验证

- AC5 完整 Rebuild：0 Error、2 Warning（`usbh_cdc.c` #225-D 固定基线，自编代码零警告）。
- 本次新增后尺寸：Code=295524、RO=203384、RW=1736、ZI=127860（激光 1ms 时基落到 `sPlcPortInit`、`softDelayUs` 改 Q16 换算缓存、`delay_test` 支持带参）。日志：`targetBoard_G5_TRI_A1_20260915/MDK-ARM/build_logs/build_full_20261203_102719.log`。
- 编译级验证完成；命令实际收发、输出可读性、写操作副作用须由所有者在实机 CLI 上确认。
- 软件延时自证（`delay_test`，板级命令）：
  - 输出首行 `DELAY TEST hclk=..Hz dwt=ON`；`dwt=OFF(approx)` 说明该内核无 CYCCNT（M0/M0+）或调试单元不可用，此时只走“宁可略长”的降级循环，不得宣称微秒精度。
  - 三行测量：`softDelayUs(100)x50`、`softDelayUs(1000)x5`、`softDelayMs(10)x2`，格式 `nominal=..us measured=..us err=+/−x.xx% tick=..ms req=..cyc`；`tick` 是 HAL 毫秒计数的交叉验证，`req` 是本次请求的目标周期数（`us × HCLK / 1e6`）。
  - 带参：`delay_test 500 10` 只跑一组（`us` 能被 1000 整除时自动走 `softDelayMs`），可现场区分“每次固定开销”与“斜率误差”。
  - 实测边界（本机 168MHz + 1kHz 高优先级负载）：≥1ms 档 ≤0.2%；100µs 档约 +11% 且 `req=16800cyc` 精确，说明换算无误、偏长来自预抢占开销。**不得用 <1ms 的软延时做时序判据。**
  - 总阻塞约 30ms（带参时随 `us×loops`），是诊断命令，不参与治疗时序。
- 定时器时基核对（`system_info` / `irq_info`，板级命令，源码在 `sPlcPort/G5_TRI_A1_20260915/sPlcCliPort.c`）：
  - `system_info` 共三段输出（`cmd_fun.c` 分三次调用 `CliSystemInfoExtra`）：第 0 段通用信息 + MCU/FW/EPROM，第 1 段 `CLK`/`TIM`/`T-BASE`/`DAC`/`ADC`/`RTC`/`HMI`，**第 2 段为中断表**（与 `irq_info` 同一份输出）。
  - `system_info` 第 1 段内容：`CLK HCLK=..M PCLK1=..M PCLK2=..M`（总线时钟现场换算）、`TIM` 表的 `TLAS`（激光时基）与 `TSPL`（sPLC 时基）行（时钟/PSC/ARR/CNT/频率均按实际时钟算，实例取自 `BoardConfig.h`）、末尾 `T-BASE LASER=1000us(target 1000) SPLC=1000us(target 1000)`；`T-BASE` 应与 target 完全一致，不一致说明该 TIM 输入时钟无法整除 1ms（会同时打印 `WARN ... period ... failed` 上电日志）。
  - `irq_info` 与 `system_info` 第 2 段为 `名称 irq=中断号 prio=优先级 en=NVIC使能` 四段式，两处由同一个 `prvIrqInfoDump()` 拼接，不允许各写一套；`LASER TIM` / `SPLC TIM` 两行的中断号由 `sPlcTimIrqN()` 按实例反查，自动跟随换 TIM；`en` 直接读 `NVIC->ISER`，用于区分“中断已配置但未使能”。
  - 84MHz（APB1=42MHz、定时器时钟 ×2）下运行时算出的值是 PSC=1、ARR=41999（42MHz/(2×42000)=1000Hz）；CubeMX 原来的 PSC=84/ARR=1000 实为 84e6/(85×1001)=987.2Hz，是本次修正前的 1.3% 慢速来源。
- 风扇 PWM 核对（`fan_info`，板级命令）：
  - 新增第二行 `PWM: freq=..Hz period=..us duty=..%`，频率/周期由寄存器回读、按实际时钟换算；4 线风扇应为 25kHz（`CONFIG_FAN0_PWM_PERIOD_US=40`，84MHz 下 PSC=0/ARR=3359）。
  - 时基、PWM 通道、FG 捕获通道、引脚与 NVIC 全部由 `sPlcPort/sPlcFanTim.c` 在 `fanTachInit()` 里配置，`main.c` 已不再调用 `MX_TIM3_Init()`；占空比改为百分比换算 CCR，换 TIM/换 ARR 不影响 0–100 标度。
- **校准命令统一收口**：命令面只有 `cal` 家族（`cal fan` / `cal therm` / `cal pwr` / `cal factory`）。旧独立命令 `fan_cal` / `therm_cal` / `pwr_cal` 已从命令表删除（敲旧名报 `Command not recognised`）；`cal` 的旧直通写法 `cal CONFIRM` / `cal print` / `cal clear CONFIRM` / `cal abort` / `cal <dac> <sec> CONFIRM` 也已移除（报 `cal: unknown sub-command, one of fan|therm|pwr|factory`），等价入口一律写 `cal factory ...`。`cal` 无参仍打印家族帮助，`cal factory` 无参打印出厂宏块。
- 风扇转速范围自动标定（`cal fan`，产品命令，`sPlcPort/sPlcCli.c`）：
  - `cal fan`（只读）：打印 EPROM 标定有效标志、启动占空比、闭环下限占空比、两档实测 RPM 与当前 RPM/占空比；未标定时提示闭环回退 `CONFIG_FAN0_RPM_MIN/MAX`。
  - `cal fan run confirm`：先设 0% 并等 `CONFIG_FAN0_CAL_STOP_MS`(8000ms) 停稳（风扇惯性滑行可达数秒，读到 RPM < `CONFIG_FAN0_CAL_RPM_START` 才继续，最多再等 5×2s），再从 `CONFIG_FAN0_CAL_DUTY_STEP`(10%) 扫到 100%；每档等 `CONFIG_FAN0_CAL_STEP_MS`(2500ms) 后用 `sPlcFanTachRpmWindow()` 的 `CONFIG_FAN0_CAL_WINDOW_MS`(1200ms) **新鲜窗口**测速（只统计本档设定后新增的 FG 脉冲，不能用 `getFanRpm()` 的上一窗口累计值，否则读到上一档拖尾）。首个 RPM ≥ 200 的档为启动占空比，加 `CONFIG_FAN0_CAL_DUTY_MARGIN`(5%) 为闭环下限（该档从停转重新起转复测，读不到转速时每次再加 5% 重试），100% 实测为 `rpm_max`；结果写 EPROM 配置区 `deviceConfig.fan0*` 并刷新 CRC，随后立即重配闭环。全程约 55s，扫描期间 `sPlcFanCalBusySet(1)`，温控环只采样测速、不改写 FAN0 占空比。
  - **0% 档必须用 CCR=0 且保持通道开启**（`SET_FAN0_TIM_PWM(0)` + `SET_FAN0_ON`）。实测 `HAL_TIM_PWM_Stop` 后引脚回无效电平，4 线风扇 PWM 输入被拉高 → 风扇满速（0% 档读到 4110 RPM），既测不出停转也不满足“0% = 停”。上板实测曲线（G5 样机）：0%→0、10%→1325、20%→1475、30%→1925、40%→2325、50%→2700、60%→3075、70%→3375、80%→3725、90%→4025、100%→4125，两次复跑一致（CRC 相同）。
  - `cal fan clear confirm`：清标定标志并落盘，闭环回退编译期宏。
  - 两条写模式都要求 `confirm` 并过 `treatmentHmiDebugWriteBlock()` 门控。`deviceConfig_t` 增字段会改变配置区 CRC 口径，按“升级后全片 EPROM 清除、不做 CRC 向后兼容”的政策处理（升级机台须先 `eprom_clear dev_cfg` 或 `eprom_clear all` 再重新录入 SN/校准表）。
- 激光热管理标定（`cal therm`，温控台架命令，`sPlcPort/sPlcMon.c`；控制律在 `MainApp/tempCtrLoop.c`，参数 `CONFIG_THERM_*`）。现场分级测试步骤、判定与记录表见 `MCU_Application/Doc/激光热管理风扇测试手册.md`：
  - 目的：找出“风扇最低噪音占空比 + 管芯仍稳在设定温度”的工作点。热管理占空比 = 散热器曲线前馈 + 管芯超温助推 + TEC 强度助推 + 慢速降噪修整；下限取 `deviceConfig.thermMinDuty`（标定有效时）与 `AutoFan0.min_speed`（cal fan 结果）的较大值，永不低于堵转区。
  - `cal therm`（只读）：打印散热器/管芯/设定温度、TEC 强度、当前占空比、最低噪音下限、EPROM 标定（`magic`/`minDuty`/`calDac`/`calTec`/`flags`）、出光状态与剩余 ms、当前页与写门控值。
  - `cal therm run confirm`：**无激光**基线。100% 与最低噪音档各停 `2×CONFIG_THERM_CAL_DWELL_MS`(16s)，打印两档温升与 TEC 强度，只观察不写 EPROM；结束后风扇交回控制律。
  - `cal therm laser <dac 0..CONFIG_THERM_CAL_LASER_DAC_MAX> <sec 10..CONFIG_THERM_CAL_LASER_MAX_SEC> CONFIRM`：人工开光扫描分支。前置条件全满足才开光（`prvThermCalPrecheck()`，与 `tune` 共用）：`treatmentHmiDebugWriteBlock()==0`、页面在 0..12 或信息页 30 及诊断三屏 31..33（13..29 治疗流程页与弹窗拒绝）、`R_INTERLOCK` 未断开、`R_TEMP_FAULT` 未置位、`sPlcLaserIsEmitting()==0`、管芯未接近 `CONFIG_LASER_A_DIODE_TEMP_HIGH`。开光后先把风扇拉满 `CONFIG_THERM_CAL_DUTY_START`(100%) 稳定 `CONFIG_THERM_CAL_SETTLE_MS`(25s)，再从 100% 按 `CONFIG_THERM_CAL_DUTY_STEP`(10%) 下扫到 `CONFIG_THERM_CAL_DUTY_MIN`(20%)，每档 `CONFIG_THERM_CAL_DWELL_MS`(8s)，打印 CSV `duty,diode,tec_pct,hs,cur,lpd,remain_ms`（`cur`=LD0 驱动电流 ISMON/SPREG_ADC_0，`lpd`=LAS_LPD/SPREG_ADC_55，均为 12 bit 原始码；扫描结束按 `emission ok` / `WARNING no drive current` / `WARNING current flows but no LPD light` 自检是否真出光）；剩余出光时间不足 `DWELL+4s` 提前收尾。判据 = 管芯 ≤ 设定 + `CONFIG_THERM_DIODE_TOL_K10`(0.8K) 且 TEC ≤ `CONFIG_THERM_CAL_TEC_LIMIT_PCT`(85%)，在多个候选里取**满足判据的最小占空比**，写 EPROM `deviceConfig.therm*`（`thermCalMagic=0x7EA5`、`thermMinDuty`、`thermCalTecPct`、`thermCalLaserDac`、`thermCalDiodeTempK10`、`thermCalFlags` bit0=激光模式）并刷新 CRC。
  - `cal therm tune <dac 1..CONFIG_THERM_CAL_LASER_DAC_MAX> <sec 40..CONFIG_THERM_CAL_LASER_MAX_SEC> CONFIRM`：**一次同时整定风扇最低噪音档与温控 NN-PID**，需人工执行，开两次光、全程约 3~4 min。A 段与 `laser` 同一套阶梯扫描，但选档判据多一条 `tec_pct ≤ CONFIG_THERM_CAL_TEC_TARGET_PCT`(50%)，保证降噪后 TEC 仍留一半余量（找不到则退回"只看管芯"的旧判据并打印 warning）。B 段在选定档第二次开光（hold 由 `TUNE_HOLD_MS`+3×`TUNE_STEP_MS`+8s 预算）：先保持 15s 记管芯均值与 `ripple`，再把设定值在 RAM 里下切 0.5K 观察 `t90` 与过冲；`ripple>0.2K` 不动 K，过冲≥0.3K 收 `CONFIG_THERM_CAL_TUNE_K_DN_PCT`(80%)、18s 未到 90% 放 `K_UP_PCT`(120%)，K 限幅 `K_MIN..K_MAX`(10..60 千分之一)，eta 按同比例缩放；只要 K 有改动就复测同一阶跃（`score x vs y`），变差立即回滚。收尾把 `minDuty/calTec/calDac/calDiode` 与 `thermPidK/Eta1..3/Deadband`（`DEVICE_CFG_THERM_PID_MAGIC=0x7EA6`）一起落 EPROM、`thermCalFlags` 置 `0x0003`。开机时 `laserThermalInit()` 在 magic 有效且各值落在合理区间时才用 EPROM 值覆盖 `CONFIG_TEMP_CTL_*`。整定值读取/写入接口为 `laserThermalPidGet/Set`（单位千分之一）。
  - **安全（强制，不得放宽）**：固件任何自动流程都不开激光；出光时长与 DAC 有编译期硬上限（默认 120s / 1500，与 AI_RULES 第 23 章台架 ≤120s 一致）；`prvThermLaserSafety()` 每 250ms 独立复查，到期 / 温度故障 / 联锁断开 / 管芯距高温极限不足 `CONFIG_THERM_LASER_SAFE_MARGIN_K10`(1.0K) 立即关光，**与 CLI 是否还在跑无关**；Ctrl-C/X/Z 立即关光；扫描结束、拒绝、异常一律先关光；`laserThermalInit()` 上电即关光并清 DAC0。
  - `cal therm clear confirm`：清标定并落盘，回退 `CONFIG_THERM_MIN_DUTY` 预设值，同时清 PID 整定 magic（`thermPid*` 回 `CONFIG_TEMP_CTL_*` 板级默认，并即时用 `laserThermalPidSet` 恢复 RAM）；`cal therm abort`：无需 confirm，立即关光并把风扇拉到 100%，供现场紧急收手。
  - 标定期间 `laserThermalCalSetBusy(1)`（内部同时置 `sPlcFanCalBusySet(1)`），温控环暂停改写 FAN0，结束复位并停在 `laserThermalMinDuty()`。
- 一键出厂标定（`cal factory`，产品命令，`sPlcPort/sPlcMon.c` + 风扇测量在 `sPlcPort/sPlcCli.c`，只跑一条命令出成品参数）：
  - `cal factory`（只读，无参）：打印风扇标定一行 + `BoardCalib.h` 是否已烘焙 + 当前 EPROM 标定的 `BOARD_CAL_*` 宏块 + 用法。
  - `cal factory CONFIRM`：等价于"`cal fan run` + `cal therm tune`"串起来，默认 `dac=CONFIG_CAL_DEFAULT_DAC`(1500)、`sec=CONFIG_CAL_DEFAULT_SEC`(110)；`cal factory <dac 1..1500> <sec 40..120> CONFIRM` 可自定义。第 1 段扫风扇（不开光，约 60s），第 2 段两次开光整热管理与 NN-PID（约 3~4min），**两段都成功才写一次 EPROM**（单次 `saveDeviceConfig()` 与 CRC，掉电不会只落一半），随后打印 `BoardCalib.h` 宏块。
  - 失败/中断语义：风扇段失败 → 不开光、EPROM 不变；热段失败或被 Ctrl-C → EPROM 不变；跑之前就拒掉 `tec out` / `pid target` 覆盖态（跑到最后才说"不落盘"没意义）。开光安全与 `cal therm` 完全一致（`prvThermCalPrecheck()` + 250ms 独立复查 + 120s 硬上限）。
  - `cal factory print`：只重打宏块，不碰 EPROM；`cal factory clear CONFIRM`：一次清风扇与热管理/PID 两块标定并落盘（回退板级预设）；`cal factory abort`：立即关光、风扇交回控制环，无需 confirm。
  - **把参数变成"这批设备的出厂默认"**：宏块落到 `MCU_Application/config/G5_TRI_A1_20260915/BoardCalib.h`（`tools/bake_cal.ps1` 可从串口日志自动生成，带 BOM 与文件头注释），重编后 `sPlcDeviceCfg.c` 在 EPROM 配置 CRC 失效（空片 / `eprom_clear dev_cfg` / 整片清除）时用这批值播种 `deviceConfig` 并置 `fan0CalMagic`/`thermCalMagic`/`thermPidMagic`，于是**新板烧完上电即已标定，不必逐台再跑 `cal factory CONFIRM`**。逐台 EPROM 标定仍优先；`cal factory clear` 之后回到板级预设（不是回到出厂标定值）。

## 9. 变更记录

| 日期 | 内容 |
| --- | --- |
| 2026-12-05 | 新增 `cal` 一键出厂标定：风扇扫描 + 热管理/PID 整定两段测量合并、全部成功才单次写 EPROM（`sPlcCal.h` 引入 `fanCalRes_t`/`thermCalRes_t`，`prvFanCalRun` 拆成 `prvFanCalMeasure`+`sPlcFanCalCommit`，`prvThermCalTune` 增加 `out` 参数），跑完打印 `BOARD_CAL_*` 宏块；新增 `config/G5_TRI_A1_20260915/BoardCalib.h` 与 `tools/bake_cal.ps1`，空片/整片清除时按出厂标定播种 EPROM。台架 `cal factory CONFIRM` 实跑通过：`fan 10/15% 1350/4175`、`therm minDuty=20% dac=1500 K=20 flags=0x0003`，`eprom_clear dev_cfg` + 重启后 `cal` 仍报 `valid=1`（播种生效） |
| 2026-12-06 | `cal` 家族收口：新增 `cal fan` / `cal therm` / `cal pwr` / `cal factory` 二级子命令入口，随后删除旧独立命令 `fan_cal` / `therm_cal` / `pwr_cal` 与 `cal` 旧直通写法（`cal CONFIRM` 等），命令面唯一；`cal` 无参打家族帮助，`cal factory` 无参打宏块。`cal pwr` 向导保持"无输入超时 + 整轮一次开光 + 红字警告 + 急停 EXTI1 硬关断" |
| 2026-12-06 | `mon` 电流段新增 TEC 电流安培值（`TEC_I` 由原始码改为 mA 折算，三路 Rsense 均 3mΩ）；新增 `tec cal <step 50..OUT_MAX> <settle_ms 500..5000> CONFIRM`：自动阶梯扫描 DAC8 0..`CONFIG_TEC_DAC_LIMIT_CODE`（G5=2375），用板载 LT3763 ISMON（`SPREG_ADC_16`/ADC_IN6）折算电流，打印 CSV `code,ismon,ma` 并自动判定首段斜率/线性末端（饱和码），判定口径"增量跌到首段一半即饱和"；全程 TEC 制冷，需人在机旁 |
| 2026-12-05 | `cal therm tune`：新增一键整定，一次同时定"最低噪音风扇档"与温控 NN-PID。A 段复用阶梯扫描并加 `CONFIG_THERM_CAL_TEC_TARGET_PCT`(50%) 的 TEC 余量判据；B 段第二次开光做 hold + 设定值 −0.5K 阶跃，按 `t90`/过冲缩放 K（eta 同比例），改 K 后复测同一阶跃，变差回滚；结果落 EPROM 新字段 `thermPidMagic/Eta1..3/K/Deadband`（`deviceConfig_t` 380→392，`DEVICE_CFG_THERM_PID_MAGIC=0x7EA6`，`thermCalFlags` bit1=PID 已验证），`laserThermalInit()` 开机按 magic 应用，`cal therm clear confirm` 一并清；新增 `laserThermalPidGet/Set` 与 `prvThermCalPrecheck()`（`laser`/`tune` 共用开光前置检查）。台架实跑 `tune 1500 110`：A 段 best=20%，B 段 `t90=3s`/过冲 0.1K → K 保持 20；另做 K=30 落盘+`reset_mcu` 复核，确认开机读的是 EPROM 值 |
| 2026-12-05 | `cal therm` 台架首标后参数收紧：扫描下限 `CONFIG_THERM_CAL_DUTY_MIN` 30→20（与 `cal fan` 闭环下限对齐），单次扫描点数上限 8→12（够 100→20 九档）；实测落盘 `minDuty=20% calDac=1500 calTec=3%` |
| 2026-12-05 | `help` 输出配色定案：命令名绿色 `ESC[32m`、参数摘要黄色 `ESC[33m`、说明正文白色 `ESC[37m`，复位码放在说明行尾（`cli_console.c` 的 `prv_helpWriteColored()`，官方 `FreeRTOS_CLI.c` 不动）；以空格开头的续块也统一白色，避免长帮助串跨 `TERM_PRINTF_BUF_SIZE`(256) 截断后掉色；DUMB 模式自动退化为纯文本 |
| 2026-12-04 | `help` 输出字段分色（初版）：命令名青色、参数摘要黄色、说明默认色（同日按上一条定案调整为绿/白） |
| 2026-12-02 | 新增 `rec_*` 8 条病历区调试命令、`reg_*` 6 条 sPLC 寄存器调试命令；CLI Tab 补全表容量 32→64 |
| 2026-12-02 | 新增 `hmi_baud`：HMI 串口（USART1）波特率运行期可配并落盘 `DM_HMI_BAUD_100`，不再由 CubeMX 生成的 `usart.c` 固定值锁死 |
| 2026-12-02 | 全部写类命令加固件门控 `treatmentHmiDebugWriteBlock()`：治疗/核对/删除确认流程与 USB 导入导出期间拒绝执行，仅待机与管理页放行 |
| 2026-12-02 | boot 维护逻辑上移为 `sPlcPort/sPlcBoot.c` 公共核心，CLI 与诊断页共用；`boot_update` 三种写模式纳入 `treatmentHmiBootUpdateBlock()` 门控（含工程模式）；诊断页擦写前增加 `/bootload.bak` 备份与失败自动回滚 |
| 2026-12-03 | 新增 `watchdog` 命令：寄存器级 IWDG（`sPlcPort/sPlcWatchdog.c`，不依赖 CubeMX 的 `MX_IWDG_Init`），使能开关落 DM `DM_WATCHDOG_ENABLE`，喂狗点为主循环 + 长操作分块补喂（`FLASH_If_EraseHook`、boot 分块点） |
| 2026-12-03 | 激光 ISR 起停加固：`STLAR()`/`EDLAR()` 清 UIF + NVIC 挂起位（`prvLaserTimerClearPending()`），ISR 首行判 `TIM_CR1.CEN`，CW 计数加 `INT16_MAX` 限幅——修掉“首个脉冲短 1mS”与“停表后迟到中断重新点火” |
| 2026-12-05 | `system_info` 由两段扩到三段，第 2 段输出中断表（名称/中断号/优先级/NVIC 使能位）；IRQ 表抽成 `prvIrqInfoDump()`，`irq_info` 命令与 `system_info` 第 2 段共用同一份拼接，避免两处漂移；`prvIrqInfoAppend` 增 `en` 列（直读 `NVIC->ISER`，区分“已配置未使能”）。实测 9 行：`LASER TIM irq=55 prio=0 en=1` … `OTG_HS USB irq=77 prio=6 en=1` |
| 2026-12-03 | 两个 1ms 时基改为运行时自配置：新增 `sPlcPort/sPlcTimBase.c`（`sPlcTimClockHz` / `sPlcTimSetPeriodUs` / `sPlcTimGetPeriodUs` / `sPlcTimIrqN`），周期宏 `CONFIG_LASER_TIM_PERIOD_US`、`CONFIG_SPLC_TIM_PERIOD_US`（各 1000us）落 `BoardConfig.h`；`sPlcTimerIsr` 派生节拍改为“先自增再 `>=` 周期清零”（原 `> N` 写法使 10ms 实为约 12ms），`TD_100MS` 遍历修正为闭区间；`sPlcMisc.c` 与 `sPlcCliPort.c` 去掉 `TIM7_IRQn` / `TIM8_TRG_COM_TIM14_IRQn` 硬编码；`system_info` 增 `CLK`/`T-BASE` 行，`irq_info` 增中断号列 |
| 2026-12-03 | 软件延时统一：`lib/libcpu.c` 的 `softDelayUs/softDelayMs` 成为唯一忙等延时实现（DWT CYCCNT + `SystemCoreClock`，带可用性探测、32 位回绕分块、无 DWT 降级）；`libdbg.c` 摩尔斯码改走 `softDelayMs`，`sPlcLib.h` 去掉不存在的 `delay.h`，`delayMs()` 改 `pdMS_TO_TICKS` 由注释明确“任务级让出”；新增 `delay_test` 命令实测偏差 |
| 2026-12-03 | 风扇 PWM 定标 25kHz 并改为程序化配置：新增 `sPlcPort/sPlcFanTim.c` 与 `sPlcFanTim.h`（`sPlcFanTimInit` 配时基/PWM/FG 捕获/引脚/NVIC，`sPlcFanSetDutyPercent` 按百分比换算 CCR，另有频率/周期/占空比回读），周期宏 `CONFIG_FAN0_PWM_PERIOD_US=40`；`BoardConfig.h` 的实例/向量名/通道/引脚全部宏化，`main.c` 停用 `MX_TIM3_Init()`；`fan_info` 增 `PWM: freq/period/duty` 行 |
| 2026-12-04 | 新增 `cal fan`：0..100% 扫描 FAN0 占空比、按 FG 实测 RPM 求启动占空比/满速 RPM，写入 EPROM 配置区 `deviceConfig.fan0*` 并刷新 CRC；闭环启动时用标定值（`DEVICE_CFG_FAN_CAL_MAGIC` 有效）重配 `min_speed` 与 `[rpm_start, rpm_max]` 映射，未标定回退 `CONFIG_FAN0_RPM_MIN/MAX`；扫描期间新增 `sPlcFanCalBusySet/Get` 与 `sPlcFanCalSetDuty`，温控环暂停改写 FAN0 占空比；`sPlcCli.c` 增 `tempCtrLoop.h` 依赖 |
| 2026-12-04 | `cal fan` 上板首版数据全错（0% 读到 2220~4080 RPM、10% 读数高于 20%/30%），改三处后收敛：①新增 `sPlcFanTachRpmWindow()` 新鲜测速窗口（只统计本窗口新增 FG 脉冲），不再用 `getFanRpm()` 的上一 500ms 累计值；②每档前后加 0% 停稳并确认停转（`CONFIG_FAN0_CAL_STOP_MS=8000`，风扇滑行数秒）；③0% 及生产路径 `setFanSpeed()` 的 0% 分支改用 `SET_FAN0_TIM_PWM(0)`+`SET_FAN0_ON`，不再 `SET_FAN0_OFF`——实测 `HAL_TIM_PWM_Stop` 后引脚回无效电平使 4 线风扇满速（0% 档读到 4110 RPM）。验收：`valid=1` 重启后保持，`start=10% run=15% rpm_start=1450 rpm_max=4125`，两次复跑 CRC 相同（0xD5CEAE90） |
| 2026-12-04 | 新增 `cal therm` 与激光热管理风扇联动：FAN0 由"只看散热器曲线"改为"散热器前馈 + 管芯超温助推 + TEC 强度助推 + 慢速降噪修整"，参数 `CONFIG_THERM_*`（`AppConfig.h`），标定值落 EPROM `deviceConfig.therm*`（`DEVICE_CFG_THERM_CAL_MAGIC=0x7EA5`，结构体 sizeof 368→380，`sPlcDeviceCfg.c` 增 4 字节对齐编译期守卫）；`cal therm laser` 是固件唯一开光入口（人工 CONFIRM + 页面白名单 + 联锁/故障/治疗出光检查 + 120s/1500 DAC 硬上限），出光安全由 `prvThermLaserSafety()` 每 250ms 独立复查，Ctrl-C 立即关光；`CONFIG_THERM_CTL_ENABLE=0` 完整回退原曲线+转速闭环。本轮只完成软件与构建，未烧板、未开光，等现场授权后标定 |
| 2026-12-03 | 上板实测发现激光时基仍是 CubeMX 的 987.2Hz（1.0129mS）：`sPlcLaserInit()` 全工程无人调用，运行时设周期的那段是死代码。改为在 `sPlcPortInit()`（板级 `sPlcMisc.c`）里设激光时基，实测 `TLAS P1 A41999 / T-BASE LASER=1000us` |
| 2026-12-03 | `softDelayUs` 换算改 Q16 定点缓存（原每次都做 64 位除法）；`delay_test` 支持 `[us] [loops]` 带参、输出加 `tick=`（HAL 毫秒交叉验证）与 `req=`（请求周期数）；实测 ≥1ms 档 ≤0.2%，100us 档因预抢占偏长（`req` 仍精确），规则里据此禁止用 <1ms 软延时做时序判据 |
| 2026-12-03 | 激光时基收口为模块自持：新增 `sPlcPort/sPlcLaserTim.c` 与 `sPlcLaserTim.h`（`sPlcLaserTimInit` 自开时钟 + 自设 1ms + 自使能 NVIC，`TIM7_IRQHandler` 由该模块用 `CONFIG_LASER_TIM_ISR` 定义），`sPlcTimBase` 增共用 `sPlcTimClockEnable()`；`main.c` 停用 `MX_TIM7_Init()` 并在调度前调用 `sPlcLaserTimInit()`，`stm32f4xx_it.c` 删除生成的 `TIM7_IRQHandler`，`sPlcLaserInit()`（死代码）删除，`sPlcPortInit()` 与 `sPlcIrqPriorityInit()` 里的激光时基/优先级重复配置一并去掉 |
| 2026-12-03 | sPLC 扫描时基同样收口：新增 `sPlcPort/sPlcScanTim.c` 与 `sPlcScanTim.h`（`sPlcScanTimInit` 自开时钟 + 自设 1ms + 自使能 NVIC，向量 `TIM8_TRG_COM_TIM14_IRQHandler` 由该模块定义），`sPlcTimerInit()` 只保留起表与节拍复位，`main.c` 停用 `MX_TIM14_Init()`，`stm32f4xx_it.c` 删除该向量；随 `.ioc` 撤销 TIM7 后，`htim7`/`MX_TIM7_Init` 已随生成消失。实测 `TSPL ON SPLC 84M P1 A41999 1k`、`T-BASE SPLC=1000us`、`SPLC TIM irq=45 prio=1` |
| 2026-12-03 | 再撤 `.ioc` 的 TIM14 与 TIM3 并重新生成：`tim.c/tim.h` 不再有 `MX_TIM3_Init`/`MX_TIM14_Init`/`htim3`/`htim14`，SPLC/风扇时基完全由 `sPlcScanTim.c`/`sPlcFanTim.c` 运行时配置；`stm32f4xx_it.c` 仍会生成 `TIM8_TRG_COM_TIM14_IRQHandler`（`.ioc` 残留 `NVIC.TIM8_TRG_COM_TIM14_IRQn=true`），已再次删除定义；`gpio.c` 会接管 PB4/PB5 的 AF2（`S_TIM3_CH1/CH2` 信号残留），由 `sPlcFanTimInit()` 幂等覆盖。实测 `T3 ON FAN/FG 84M P0 A3359 25k`、`fan_info PWM 25000Hz`、`TSPL`/`TLAS` 均 1k |
| 2026-12-03 | 中断屏蔽粒度收口：`lib/libcpu.c` 新增 `sPlcIrqLockAll/UnlockAll`（PRIMASK）与 `sPlcIrqLockLow/UnlockLow`（BASEPRI=5）；HMI 串口环形缓冲 4 处与诊断页 3 处"清/存 EPROM、清 CRC"从 `__set_PRIMASK(0)`（实为开中断）改为成对临界区，实测 nvram 0.18ms / fdram 3.2ms / 配置 11.4ms / 诊断页整片清除约 50ms，>2ms 的两段只能用 LockLow，保住 prio0 激光 tick；boot 更新门控新增 `sPlcLaserIsEmitting()`（`TIMx->CR1.CEN`）硬拦截 |
