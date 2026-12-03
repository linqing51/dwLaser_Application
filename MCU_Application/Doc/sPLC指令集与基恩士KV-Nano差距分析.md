# 软 sPLC 指令集与基恩士 KV Nano 差距分析

- 对象：本仓库软 sPLC（`MCU_Application/sPlc/sPlcFun.c` + `sPlc.h`，71 条指令）
- 对照：基恩士 KV Nano 系列（KV-N 系列小型 PLC，`KV-8000/7000/5000/3000/1000/KV Nano 系列 指令参考手册 通用指令篇`）
- 目的：给出"该补哪些指令、按什么顺序补、哪些不该补"的结论，不在本文内实施

---

## 0. 结论先说

**必须先看清一个前提**：本 sPLC 不是"字节码解释器 + 梯形图程序区"，而是**一组以 C 函数形式提供的指令库**——`OUT(adr)`、`ADD16(a,b,d)` 由业务 C 代码直接调用，顺序、条件、循环由 C 语言本身表达（`sPlcProcessStart/ProcessEnd` 只负责时基位、输入刷新、输出刷新、NVRAM 同步）。因此 KV Nano 的"程序控制类"指令（CJ/JMP/FOR/CALL）在本工程里由 C 承担，**照搬没有意义**。

真正值得补的，是那些**能把现场手写 C 代码收编成受控指令**的部分，判定标准只有三条：

1. 现在必须手写、且手写容易出错（溢出、除零、符号）；
2. 补上后能复用、能被 `splc_test` 自动验证；
3. 不引入新的硬件依赖，纯运算，代码量与 RAM 增量可控。

按这三条筛完，**5 组 P0（20 条指令）已于 2026-12-03 补齐并上板自测**；4 条 P1 按需暂不做，其余明确不做。

---

## 1. 本 sPLC 现有能力（按类）

| 类别 | 已有指令 |
|---|---|
| 位/线圈 | `OUT` `SSET` `RRES` `FLIP` `LD` `LDB` `LDP` `LDN` `ORG` `REBOOT` |
| 计时 | `T10MS` `T100MS`（16 位定时器，时基位 `PS*` 由扫描计数生成） |
| 16 位运算 | `ADD16` `ADDS16` `SUB16` `SUBS16` `MULT16` `MULTS16` `ADD1` `ADDS1` `DEC1` `DECS1` `ABS16` `LIMS16` `SWAP` |
| 32 位运算 | `ADD32` `ADDS32` `ADDS32D` `SUB32` `MULT32` `ABS32` `ADL1` `ADLS1` `DEL1` `DELS1` `MOVD` `CLRD` |
| 传送/块 | `MOV` `MOVD` `CLR` `BCPY`（块复制） |
| 数组统计 | `SUM16` `UMAX16` `UMIN16` `SMAX16` `SMIN16` |
| NTC 换算 | `TNTUC` `TNTLC` `TENV`（内部用浮点） |
| 存储 | `NVSAVE` `NVFSAVE` `NVLOAD` `FDSAV` `FDSAV_ONE` `FDLAD` `FDLAD_ONE` |
| 硬件直通 | `UPDAC0..17` `CLDAC` `IMDIO` `PRTM` `LINKS` `LINKM` `STLAR` `EDLAR` |

**缺失的整类**：除法/取模、比较、计数器、移位/循环、BCD/BIN 转换、浮点与定标、间接寻址、块填充、位逻辑运算（AND/OR/XOR/NOT 字级）。

---

## 2. KV Nano 的指令体系（对照物）

KV Nano 按官方手册分八大类，关键项如下（只列与本工程有交集的部分）：

| 类别 | KV Nano 代表指令 | 说明 |
|---|---|---|
| 基本指令 | `LD` `LDI` `AND` `ANI` `OR` `ORI` `OUT` `SET` `RST` `PLS` `PLF` | 触点/线圈，等价本工程的 `LD/OUT/SSET/RRES/FLIP` |
| 应用指令 | `MOV` `DMOV` `BMOV` `FMOV` `XCH` `INC` `DEC` `CMP` `PUSH` `POP` | 传送、交换、比较 |
| 运算指令 | `ADD` `SUB` `MUL` `DIV`（16/32 位、有无符号、`P` 脉冲型）、`CAL+` `CAL-` `CAL*` `CAL/`、`CAL&` `CAL\|` `CAL^` `CAL~` `CAL<<` `CAL>>` | 四则与字级位运算；`MOD` 只在 KV 脚本里，梯形图用 `DIV` 取余 |
| 数据转换 | `BCD` `BIN` `FLT` `INT` `ASCI` `HEX` | 码制与浮点/整型互换 |
| 移位 | `SFR` `SFL` `ROR` `ROL` `WSFR` `WSFL` `SFTR` | 位/字移位、循环、移位寄存器 |
| 定时计数 | `TMR`(100 ms) `TMH`(10 ms) `TMS`(1 ms) `CNT` `CTH` | 32 位递减定时器 + 计数器 + 高速计数 |
| 程序控制 | `CJ` `JMP` `LBL` `CALL` `SRET` `FOR` `NEXT` `MC` `MCR` `END` `STOP` | 跳转、子程序、循环、主控 |
| 特殊功能 | `PID` `PWM` `PLS` `SPD` `RTC` `MODBUS`、字符串（`LEN` `CAT` `MID`）、KV 脚本 | 定位、通信、结构化脚本（支持 `IF/FOR/WHILE` 与 `.F/.DF` 浮点） |

---

## 3. 差距与判定

| # | 能力 | KV Nano | 本 sPLC | 现场实际影响 | 判定 |
|---|---|---|---|---|---|
| 1 | 除法 / 取模 | `DIV` / `CAL/` | **无** | 标定换算、百分比、均值滤波只能手写 `a*b/c`，`int16` 中间结果极易溢出（`ADDS32` 的 bug 就是同类问题）；除零无保护 | **P0 补** |
| 2 | 比较 | `CMP`、`LD=`/`AND>` 等触点比较 | **无** | 手写 `if(a > b)` 散落各处，阈值判断无法在指令层复用/自测 | **P0 补**（结果入寄存器 + 条件选择，不做触点比较） |
| 3 | 计数器 | `CNT` / `CTH` | **无** | 次数统计、脉冲计数必须自带 `prev` 变量 + `if` 三行样板，易漏边沿 | **P0 补** |
| 4 | 移位 / 循环 | `SFR` `SFL` `ROR` `ROL` `WSFR` `WSFL` | **无** | 位串解析、渐变表推进只能手写移位 | **P0 补**（16 位即可） |
| 5 | 字级位逻辑 | `CAL&` `CAL\|` `CAL^` `CAL~` | **无**（只有 `SWAP`） | 状态字按位拆装要手写 `&`/`\|`，可读性差 | **P0 补**（4 条，成本极低） |
| 6 | 块搬移 / 填充 | `BMOV` `FMOV` | 仅 `BCPY`（复制） | 数组清零/填表要循环 | P1，按需 |
| 7 | 间接寻址 | `@` + 索引寄存器 `Z` | **无** | 多通道（8 路风扇/4 路温度）只能靠宏或手写分支，配方切换无法表驱动 | P1，先评估是否真的需要表驱动 |
| 8 | 浮点/定标 | `FLT` `INT`、`.F/.DF` | 仅 `TNTUC/TNTLC/TENV` 内部用 float | 定点 Q 格式换算靠人脑 | P1，先立 Q 格式约定再补指令 |
| 9 | 32 位定时器 | `TMR` 32 位递减 | 16 位（100 ms 基最长 6553.5 s） | 医疗设备最长流程远小于 1.8 h，**够用** | 不做 |
| 10 | 程序控制 | `CJ` `JMP` `FOR` `CALL` | 由 C 承担 | 引入反而制造第二个控制流 | **不做** |
| 11 | 定位 / 脉冲 / 高速计数 | `PLS` `PWM` `SPD` | 无（激光时基另有专用 TIM） | 本机无运动轴 | **不做** |
| 12 | 通信 / 字符串 / KV 脚本 | `MODBUS` `LEN/CAT/MID`、脚本 | 无（HMI 走自有协议） | 与产品形态不符 | **不做** |

---

## 4. 建议补齐清单（按优先级）

### P0 — 已实施（2026-12-03，20 条，`splc_test` 覆盖）

实施落点与原型均在 `sPlc/sPlcFun.c` / `sPlc/sPlc.h`；板级寄存器扩展在 `config/<板>/sPlcConfig.h`。
上板自测：`splc_test` 113 pass / 0 fail（新增 `divmod/cmp/sel/shift/wtlogic/cnt` 六组）。

| 指令 | 语义 | 关键约束 |
|---|---|---|
| `DIV16` `DIVS16` `DIV32` `DIVS32` | `D = Sa / Sb`，16/32 位、无/有符号 | 除零：结果置 0 并累加 `SPREG_MATH_ERR`；`INT16_MIN / -1`、`INT32_MIN / -1` 饱和到最大值并计数 |
| `MOD16` `MODS16` | `D = Sa % Sb` | 同上；负数取余按 C 语义（向零截断），`INT16_MIN % -1` 结果为 0 |
| `CMP16` `CMP32` `CMPU16` | `D = (Sa > Sb) ? 1 : (Sa < Sb) ? -1 : 0` | 三态结果可直接喂 `MOV`/`LIMS16`/`SEL16`；`CMPU16` 为无符号版，`CMP32` 结果写单个 16 位字 |
| `SEL16` | `D = (Sel != 0) ? St : Sf` | 条件选择，替代 `if` 赋值三行样板；支持 `D` 与 `St` 同址 |
| `CNT16` | `CNT16(idx, start, preset)`：`start` 上升沿计数，到预置值置完成位 | 8 组，每组 2 字（当前值/预置值）+ 1 字完成位（`CNT_START` 区，**非保持、不进 EPROM**）；上升沿借 `NVRAM1` 上次镜像（复用 `LDP`），无需梯形图自带 `prev`；`start=0` 复位，`preset=0` 视为未配置 |
| `SHL16` `SHR16` `SAR16` `ROL16` `ROR16` | 逻辑左/右移、算术右移、16 位循环 | 移位数取自寄存器 `Sn`，0..15 超范围钳位（不做"移位量取模"这种隐式行为）；`SAR16` 用取反-右移-取反实现，不依赖编译器对负数右移的实现 |
| `WAND16` `WOR16` `WXOR16` `WNOT16` | 字级位逻辑 | 纯函数，成本最低，可与上面同批 |

> 计数器区最终放在 `TMP_END` 之后（`CNT_START = TMP_END + 1`，17 字），不动任何既有区段的偏移，`CONFIG_NVRAM_SIZE` 随之 +17 字；因为只持久化 MR/DM，计数器天然是"掉电清零"，与 KV Nano `CNT` 的非保持语义一致。
> 运算错误计数占 `SPREG_START + 114`（`SPREG_MATH_ERR`），只增不清，需要归零时由上位写 0，不复用任何既有槽位。

### P1 — 有明确场景再做

1. **`BMOV` / `FMOV`**：`BCPY` 已能覆盖大部分复制场景，只有"整段填常数"（`FMOV`）确实缺；优先级低。
2. **索引间接寻址**：若后续要按通道号循环处理 8 路风扇/4 路温度/多配方，`@IX` 比手写 switch 更安全；否则不做。
3. **`FLT16` / `INT16`（Q 格式定标）**：先定 Q 格式（如 Q12）与舍入规则，再补指令，否则又是一堆各自为政的换算。
4. **32 位定时器**：现 16 位够用，不做。

### 明确不做

`CJ/JMP/FOR/CALL/MC/MCR`、`PLS/PWM/SPD`、`MODBUS/字符串/KV 脚本`、`BCD/BIN`（本机无 BCD 器件与协议）、双精度浮点。

理由：这些能力要么已由 C 或专用外设承担，要么与产品形态无关；补进来只会增加一层"看起来像 PLC"的冗余抽象，与第 14 项机检（公共区跨板可用）和 Flash 预算都要付代价。

---

## 5. 落点与约定（已按此实施）

- 实现位置：`sPlc/sPlcFun.c`（与现有 `ADD16`/`MULT16` 同风格），原型进 `sPlc/sPlc.h`；板级寄存器扩展在 `config/<板>/sPlcConfig.h`。
- 参数顺序沿用现有约定：`(Sa, Sb, D)`；单操作数用 `(Sa, D)`；移位类为 `(Sa, Sn, D)`（`Sn` 是存移位量的寄存器地址）；自测用例加进 `sPlc/sPlcInstrTest.c` 的 `divmod/cmp/sel/shift/wtlogic/cnt` 六组，覆盖 0、±1、极值、除零、饱和与钳位边界。
- 饱和/非饱和成对提供（`DIV` 与 `DIVS` 只差符号与溢出处理，不另设名字体系）。
- 错误标志：`SPREG_MATH_ERR`（`SPREG_START + 114`）记录"除零/溢出"次数，供 `reg_get`/`splc_test` 观察；**未复用任何已有槽位**。
- 实测预算：Code +7160 B、ZI +68 B（计数器区 17 字 × 2 阵列），扫描耗时无可见变化（`mon` 的 `SPLC avg` 仍 153 µs、`load 15%`）。

---

## 6. 与缺陷台账的关系

本分析原为补齐建议；P0 已于 2026-12-03 实施，条目登记为缺陷台账 `DEF-SPLC-005`，`splc_test` 已同步加用例。`DEF-SPLC-001`（`SWAP` 语义）与 `DEF-SPLC-003`（`sPlcTest.c` 死代码）仍按 `MCU_Application/Doc/软件缺陷列表.md` 跟踪，本轮未动。
