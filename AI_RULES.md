 AI_RULES.md — AI 智能体改动本仓库前的强制规则（必读）

> 本文件是所有 AI 智能体（含任何工具、任何新建会话/工作）在本仓库做任何修改、编译、提交之前，必须先完整阅读并严格遵守的规则。
> 本文件是面向 AI 执行的**权威规则主文件**，独立于根目录 AGENTS.md；各工具入口（`.cursorrules` 等）只负责把智能体引导到本文件，规则只在本文件维护一份。
> 最后更新：2026-12-11（第五轮规则一致性审核修复，经所有者授权：机检项计数 14→15 并新增第 9 章第 5 条页号映射判据、扫描自编文件数 128→129、17.4 机检基线数组改为超集表述、两处裸条引用与 0.5 术语条错章引用修正、13.1 与质量门 RASPI 目录大小写对齐实况并关闭 R4-31；同日批次 C：16.6 的 AC5 判据改为只要求 `ARM Compiler 5.06`、不限 update/build 号，新增 19.10 测试 tag 与发布 tag 区分并把 `app/v4.1a0b2`、`boot/v2.4` 认定为已批量部署的正式发布，26.7 补脏工作区审计的报告口径；同轮按所有者定案 (b) 把第 1–10、16–24 章共 19 章的 139 条章内条目全量改为十进制编号 `N.M`，坐标与排序完全保留，第 0 章 0.2 的「第 N 项」引用制式不在本轮范围）。
> 上版更新：2026-12-09（新增第 26 章：规格取用加速与多 Agent 并行，含 `tools/rules_index.ps1` 章节索引/切片生成、覆盖校验与“写者唯一”；同日新增第 25 章本地模型交叉复核）。
> 更早更新：2026-12-08（第 13 章维护集合按所有者定案扩充至 RASPI 系列；同日落地第四轮复核修复：三处死锁、P0 对齐、条款编号化、术语与发布归档口径）。

## 第 0 章 总则

### 0.1 文件定位与适用范围
- 本文件适用整个仓库、全部页面、全部自编代码，含当前及将来新增的内容；不存在页面例外。
- 各页面文档、各工具入口只允许引用本文件，不重复维护局部规则；**例外**：第 14 章明确委托给 `MCU_Application/Doc/病历列表页UI规格.md` 的病历 HMI 交互细节，在该文件内维护，本文件不重复。

### 0.2 最高优先级工作流
1. 动手前先完整读本文件，再读目标目录；不凭任务名自行扩大范围。
2. 最小改动：只改任务要求的内容，不顺手修复无关问题、不重排未改动的代码。
3. 证据为准：编译结果以 Keil 日志为准；无硬件时只能称“编译级验证”，不得声称上板、时序、断电原子性等已验证。
4. 发现与任务无关的问题：只记录、不修复，在报告中标注“非本任务范围”。
5. **任务隔离（控制上下文，省 token）**：相互独立的任务用独立会话或委派子 agent；子 agent 只回传结论与必要坐标，不在单个超长会话里连续堆叠多个任务，避免上下文只增不减导致每轮重读、成本随轮次累积。
6. **工具输出最小化（强制）**：读文件必带 offset/limit 精准定位；Grep 优先 files_with_matches 或精确 pattern；命令只取需要的行（Select-Object -First/-Last、Where-Object 过滤），禁止把完整日志、整页位图、整文件读入上下文；不重复读同一文件、不反复跑 status/diff 做无增量确认。例外：0.2 第 10 项与第 5 章要求的完整通读仅适用于规则/规格 `.md`；源码与构建日志仍按本条精准读取。工具参数名以当前工具等价能力为准，无该参数时以精确模式代替。
7. **合并调用、复用脚本（强制）**：相关操作写进一个脚本一次执行，减少往返；优先复用 `tools` 下脚本——`cli_serial.ps1`（串口 CLI 一行调用）、`deploy.ps1`（构建+SWD 烧录+复位）、`ctx.ps1`（开工现状）、`build.ps1`、`audit_rules.ps1`、`ai_review.ps1`（本地模型交叉复核，见第 25 章）、`rules_index.ps1`（规则索引与切片，见第 26 章），禁止重复粘贴 SerialPort 等样板代码。
8. **批量构建（强制）**：一批改动完成并自检后再构建，调试用 Inc、交付才 Full；烧录一律 `tools/deploy.ps1 -Mode Full`（第 12 章 12.3 ② 要求烧录前全量 Rebuild；脚本默认已为 Full，2026-12-08 所有者确认），`-Mode Inc` 仅用于不烧录的语法/链接验证；长耗时操作后台运行，期间处理不依赖其结果的工作。
9. **高频能力固化（强制）**：常用调试能力固化为正式 CLI/脚本，禁止“临时加命令→测试→删除→再构建”的循环；确需临时命令前，先评估能否复用现有工具，确需保留则直接转为正式命令。
10. **规则与规格文件的读取范围（按任务区分，替代“全量”模糊口径）**：
   - 核心规则清单（即“全部规格文件”的固定所指，共 4 份）：本文件 `AI_RULES.md`、根目录 `AGENTS.md`、`MCU_Application/Doc/病历列表页UI规格.md`、`MCU_Application/Doc/工程质量门检查清单.md`。
   - 普通任务（单次改 bug、单点功能、问某个具体条款）：按本条第 6 项精准读相关文件与目标目录，不要求全量通读核心清单。
   - 下列三类任务必须先完整通读核心清单（逐文件、逐章读到末尾，不得跳读、不得用检索片段或摘要替代）：① 开工/接手新模块或架构级改动；② 规则/规格审计（具体通读顺序与三级证据要求见第 5 章）；③ 所有者明确要求“按规格/规则/规则文件”开展。
   - 以下资料不在必读清单，仅按需检索：历史归档与审核报告、`Doc/器件` 下器件手册、第三方库与 Patient-Info 资料。
   - 协作平台项目规则的读取口径与本条一致：开工/审计/架构级任务先完整通读上述 4 份核心清单，普通任务按需精准读、不要求全量。

### 0.3 规则效力与变更授权（统一元规则）
- 本文件各章规则在其适用范围内强制有效；与任何页面级规格、注释、历史描述或临时指令冲突时，一律以本文件为准。
- 裁决顺序（全文件唯一，2026-12-08 所有者确认）：① 本文件 → ② 0.1 例外委托的规格文件（仅限委托范围）→ ③ 屏幕工程与固件实测值 → ④ 工具/命令输出与构建日志 → ⑤ 注释与历史描述。实测与规则数值冲突时登记为规则待修，按 0.3 申请修订，不得据实测擅改规则。
- 变更授权（强制）：修改或废止任何规则、新增或扩充控件类型词、为任何页面/控件/流程开口子，必须由仓库所有者人工明确授权（在对话中明确确认并同步修改本文件）；任何 AI 不得自行更改、绕过、预留例外或依据推测扩大解释。
- 各章不重复本条的通用变更授权；涉及物理操作、上板、推送、屏幕工程的具体动作授权前提可在章内列出，但须写成「另须按 0.3 取得授权后…」的引用式（2026-12-08 所有者确认口径）。

### 0.4 证据口径（统一）
- 无硬件时，所有结论一律表述为“编译级/软件级验证，待上板确认”，不得声称显示效果、触摸交互、菜单、文本录入、业务时序、断电原子性或上板手感已验证。
- 经 SWD + VCP 的串口实读属于真实硬件通信级证据，可据此判定诊断链路与被读取的状态值；但不等同于业务功能时序、断电原子性或上板手感已验证。

### 0.5 规则文档自身的维护
- 规则文档只保留长期有效的规则与不可变的历史坐标。
- 易变快照（某时点的屏幕工程/数据状态、某次构建的警告数与阻断清单）不写进本文件，分别落到构建日志与规格文档。
- 过程叙事（“何时由谁决定、替代哪条旧授权”）不写进本文件，变更过程以 Git 提交历史为准。
- 不可变历史坐标（已固化的合并/冻结 commit hash、tag）允许保留，作为长期规则的可核验锚点。
- 可判定例外（2026-12-08 所有者确认）：① `CONFIG_*` 当前值与安全红线数值作为固件口径可保留，附「（当前值，以代码为准）」标注；② 带时点与来源标注（测试手册/构建日志）的实测参考表、缺陷列表编号指针（DEF-*）作为规则依据可保留，不作为当前判据；③ 不变历史坐标按上条。过程叙事（「事故后新增」「曾把…」「某次定案取代旧授权」等）仍不写入本文件。
- 条款编号与引用（强制）：章内条目一律编号（十进制，如 12.1），新增条目只追加不插队；跨条引用一律写「第 N 章第 M 条」，不得裸写「第 M 条」。
- 术语约定：全量重编一律写「完整 Rebuild（`tools/build.ps1 -Mode Full`）」，不用「clean Rebuild/干净重编」；写入目标板一律写「烧录」（脚本输出词 Download 仅在引用原文时保留）；「编程」仅用于 Flash 编程窗口（指 `sPlcPort/sPlcBoot.c` 的 PRIMASK 编程窗口，约束见第 20 章第 13 条）。

### 0.6 本地环境与目录级维护标注
- 网络代理（按机器配置，不入库）：需要经代理访问外网时，在本机用 `git config --global http.proxy` / `https.proxy` 自行设置；仓库内不记录代理地址与端口，也不假定其他电脑同样可用。（2026-12-08 所有者确认自根 `AGENTS.md` 收编，入口文件只留指针。）
- 目录级维护标注：各工程目录的 `停止维护说明.md` / `维护状态说明.md` 只是目录级指针，内容逐字引用 13.2（停维护）或 13.1（维护集合），不得新增规则；维护状态唯一事实源是 13.2。每个停维护 `targetBoard_*`（app 与 bootloader）必须各放一份逐字一致的 `停止维护说明.md`，缺失＝质量门第 0 节不通过；维护集合工程与板级层放 `维护状态说明.md`。

# 第一部分：硬约束（代码与显示应当如何）

## 第 1 章 显示文本一律英文、非 ASCII 符号一律转换

- **1.1 适用范围**：整个工程、全部页面的所有文本控件——文本框、标签、按钮文字，以及任何经 `SetTextValue` 或同类接口下发的显示文本。
- **1.2 规则内容**：下发到文本控件的每个字节都必须落在 7 位 ASCII（`0x00–0x7F`）范围内：
   - 中文文案必须翻译为英文；
   - 中文（全角）标点、全角字母/数字、中点、特殊符号等**一切不在 ASCII 编码内的文字符号**，都必须转换或翻译为对应的 ASCII 英文符号后才能下发，严禁原样下发非 ASCII 字节；
   - **注解除外**：源码注释（含其中的中文、中文标点）不受本条限制，仍用中文；注释风格统一只用 `//`、不用 `/* */`（见第 5 章）。
- **1.3 常见中文符号 → ASCII 对照**（未列出的非 ASCII 字符同理，必须逐个转换、替换或删除，不得保留）：
   - `，` → `,`；`。` → `.`；`：` → `:`；`；` → `;`；`！` → `!`；`？` → `?`；`、` → `,`；
   - `（` → `(`；`）` → `)`；`“”` → `"`；`‘’` → `'`；`《》` → `"`；
   - `…` → `...`；`——` → `--`；`·` → `,` 或 `.`；全角空格 → 普通空格；全角字母/数字 → 半角。

## 第 2 章 HMI 控件标识符按控件类型命名

- **2.1 适用范围**：`dcHmiRes.h` 中全部 HMI 控件宏（含当前及将来新增页面、新增控件），以及任何引用这些宏的自编代码。
- **2.2 统一命名形式**：`GDDC_PAGE_<页面名>_<控件类型>_<控件具体名称>`。其中“控件类型”为全大写英文单词，是该控件类型的**唯一权威标识**，必须与屏幕工程中控件的真实类型一一对应：
   - `KEY`：**按钮**控件，如 `GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_SAVE_RECORD`；
   - `TEXT`：**文本输入与显示**控件，如 `GDDC_PAGE_REVIEW_TREATMENT_USER_TEXT_SUMMARY_ENERGY`；
   - `MENU`：**菜单（下拉）**控件，如 `GDDC_PAGE_<页面名>_MENU_<控件名>`（当前无在用菜单控件；将来新增菜单控件仍按此类型词命名，原三页性别菜单的删除缘由见 `AI_RULES历史叙述归档.md` H2）；
   - `ICON`：**图标**控件，如 `GDDC_PAGE_STANDBY_ICON_MPKEY`；
   - `PROGRESS`：**拖动条（滑块）**控件，如 `GDDC_PAGE_STANDBY_PROGRESS_SET_POWER_SEL`。
- **2.3 使用规则**：
   - 新增控件宏必须按真实控件类型选用对应类型词，禁止错用（如把按钮命名成 `TEXT`、把文本控件命名成 `KEY`）；
   - 代码据类型词选择匹配的驱动接口：按钮走按键值/使能/互锁接口（如 `SetButtonValue`、`SetControlEnable`），文本走 `SetTextValue` 类接口，菜单、图标、拖动条各走其对应接口；类型词与所用接口必须一致；
   - 重命名历史标识符时全工程同步替换，禁止新旧命名并存；控件数字 ID 与对外函数签名不因命名调整而改变。

## 第 3 章 页面与控件一律使用完整宏名称指代

- **3.1 适用范围**：全部自编代码注释、规格/设计文档、诊断输出说明，以及与维护者的需求沟通中，凡指代任一 HMI 页面或控件。
- **3.2 规则内容**：提到页面或控件时，必须写出 `dcHmiRes.h` 中定义的**完整宏名**，不得只用数字控件 ID、截断的局部名称或口语简称：
   - 页面：用完整页面宏，如 `GDDC_PAGE_LIST_RECORD`，禁止只写“页面16”“记录页”作为正式指代；
   - 控件：用完整控件宏，如 `GDDC_PAGE_LIST_RECORD_KEY_EDIT_PATIENT`，禁止只写“EDIT_PATIENT”“28 号键”。
- **3.3 必要性**：控件数字 ID 按页面内编号、跨页面重复（如多个页面的 `GDDC_PAGE_*_KEY_OK` / `GDDC_PAGE_*_KEY_CANCEL` 同为 20/21），仅用数字或简称会产生歧义；完整宏名自带页面与控件类型，是唯一无歧义的指代。
- **3.4 使用规则**：
   - 代码中引用控件一律使用宏名（本就禁止裸数字），注释与文档同步使用完整宏名；
   - 首次出现可在完整宏名后用括号补充页面编号或功能说明（如 `GDDC_PAGE_LIST_RECORD`（页面16）），但不得用括号内容替代宏名；
   - 重命名宏时文档与注释全工程同步替换，禁止新旧名称并存。
   - 允许引用 `config/<板>/AppConfig.h` 定义的板级页面别名（如 `GDDC_PAGE_STANDBY`），引用时须注明映射目标（如 `GDDC_PAGE_STANDBY`（G5 映射 `GDDC_PAGE_STANDBY_DUAL_1470_635`））；其余仍须 `dcHmiRes.h` 宏名（2026-12-08 所有者确认）。
   - 范围指代允许两种写法：`NAME_0..NAME_4` 显式区间（两端宏名完整），或「完整前缀＋下划线」族指代（如 `GDDC_PAGE_LIST_PATIENT_TEXT_NAME_` 表示该前缀下全部编号宏）；两者都必须能无歧义解析到 `dcHmiRes.h` 的完整宏名集合，禁止把截断名当作单个宏引用（2026-12-08 所有者确认）。

## 第 4 章 源码编码
- **4.1** 自编源码（`.c`/`.h`，含中文注释与字符串）一律以 **UTF-8** 保存；严禁 GBK、ANSI、Latin-1。
- **4.2** BOM 约定：新建文件用 UTF-8 带 BOM；既有文件保持原 BOM 状态（带 BOM 保持带、无 BOM 保持无），不做批量转换；保存前后核对 BOM 不被编辑器改动。
- **4.3** 例外（2026-12-02 一次性收口）：主力板 G5 自编源码中历史遗留的无 BOM 文件已统一补 BOM（`MainApp/dcHmiNotifyButton.c`、`MainApp/dcHmiRes.h`、`config/G5_TRI_A1_20260915/AppConfig.h`）。**范围限定（2026-12-08 所有者确认）**：「全部带 BOM」仅在机检扫描根（MainApp、sPlc、sPlcPort、config 板级目录）内的主力板 G5 成立；维护集合 RASPI 系列 24 个无 BOM 文件（含 12 个 GBK/ANSI 编码，违反本章「严禁 GBK、ANSI」）与 lib/、dcHmi/、config 根的历史无 BOM 文件，所有者已接受欠账、暂缓收口（见质量门 6.1），不据此批量转换；第三方库与 CubeMX 生成文件保持各自原状，不据此批量编码转换。
- **4.4** 换行符约定：仓库由 `.gitattributes` 统一（全局 `* text=auto`，`.bat`/`.uvprojx`/`.uvoptx`/`.sct` 固定 `eol=crlf`），Windows 检出为 CRLF、Linux/macOS 检出为 LF（上述构建/工程文件在任何系统都保持 CRLF）；编辑器保存必须保持文件原有换行风格与 BOM 状态，不得因换系统或换编辑器产生整文件 diff。
- **4.5** 文档（`.md`）编码约定（2026-12-06 起）：现行规则与工作文档一律 UTF-8 **无 BOM**、CRLF；历史归档与审核报告类文档保持原状、不做批量转换。新增 `.md` 默认按无 BOM、CRLF 保存；编辑时不得改变该文件适用的 BOM/换行约定，避免整文件 diff。
- **4.6** 脚本编码约定（2026-12-08 所有者确认）：含中文的 `tools/*.ps1` 一律 UTF-8 带 BOM，并在文件头声明需 PowerShell 7；`tools/*.py` 一律 UTF-8 带 BOM 并在文件头注明编码约定。既有无 BOM 脚本保持原状、改动时补 BOM（与源码 BOM 约定同口径）。

## 第 5 章 代码风格（用于新增/实际修改部分）
- **5.1** 缩进统一用 2 个空格，**禁止用 Tab 代替空格缩进**：不同编译器、不同系统/编辑器对一个 Tab 折算几个空格并无统一约定（常见 2/4/8 不等），用 Tab 会使同一份代码在不同环境下缩进错位、对齐失效；一律用空格才能保证任何环境显示一致，也避免 Tab/空格混用。注释只用 `//`（不用 `/* */`）；函数与 `if/for/while/switch` 的左大括号同行（K&R）。
- **5.2** 局部变量小驼峰、全局变量大驼峰；新增配置宏用 `CONFIG` 前缀并集中到板级配置，不在 `.c` 内零散 `#define`。
- **5.3 标识符使用正确英文拼写**：新增命名必须使用正确英文拼写，不得沿用错误拼写；重命名历史标识符时全工程同步替换，禁止新旧拼写并存，控件数字 ID 与对外函数签名不变。
- **5.4 常量宏数值纵向对齐**（2026-12-08 所有者确认，取代原「同一连续 `#define` 块、块内最长宏名 +1 空格」口径）：`#define NAME VALUE` 中宏名与数值之间只用空格填充（禁用 Tab），且**至少 8 个空格**；**对齐单位为整个文件**——同一文件内全部带数值的 `#define` 共用同一个数值起始列，该列取本文件参与对齐的最长宏名长度加 8 个空格（最长宏名行恰为 8 空格，其余行更宽），使整文件数值起始列连成一条竖线、可一眼上下比对；**不得按注释块/空行/`#if`/`#endif` 分块各起一列**，跨文件不要求同列。行尾 `//` 注释保留、数值与注释之间留 1 个空格；无数值的宏（include guard、函数式宏、未编号占位等）不参与对齐，也不计入最长宏名统计（如 `#define __DCHMIRES_H__`、`#define FOO(x) ...`）。判定两条：①同文件数值起始列唯一；②任意参与行间隔≥8 空格。本项为人工判定项（机检无宏对齐项），审计时逐文件核对这两条。执行范围：新增与本次实际修改的行必须即时按本口径书写；历史文件（含 2026-11-29 已按旧口径对齐的 18 个文件）在下次全面审计全量对齐时改按本口径重排，本轮不要求立即全量重排。
- **5.5 中文术语统一**：文档与注释中统一使用“患者”（如“患者记录”“患者编号”“患者姓名”），不使用“病人”。
- **5.6** 改动既有文件时，只对实际修改部分应用风格，不重排旧代码、不格式化相邻行，保持 diff 最小。
- **5.7 全面代码审计时强制全量对齐（第 0 章 0.2 第 2、4 项与上一条“不重排旧代码”的明确例外）**：当任务是对工程做全面/全量代码审计（区别于单次增量改 bug）时，必须把全部自编源码逐文件、逐行对齐到本章风格，包括把历史遗留的行首 Tab 转 2 空格、`/* */` 块注释转 `//`、左大括号统一 K&R、清掉行尾空白，**不允许只记录不整改**；整改不得改变任何逻辑、控件数字 ID 与对外函数签名，改完按第 12 章完整 Rebuild 验证无回归。
  - 对齐范围**不含 ST 源码与第三方代码**：`Drivers/`、`Middlewares/`、CMSIS 等第三方库，以及 STM32CubeMX 生成的 Core/Src 骨架文件（含 `USER CODE BEGIN/END` 标记与生成器固有 `/* */`）一律保持原样，仅在审计报告中标注——这些文件改后会在下次 CubeMX 重新生成时被覆盖。
  - 判定口径：以文件来源为准，凡由 ST 工具或第三方提供/生成的排除，团队纯手写的自编文件一律对齐。机检全项扫描根可枚举为：`MainApp`、`sPlc`、`sPlcPort`（递归含板级层）、`config/G5_TRI_A1_20260915`、`config/LYPE_2V0_M450`、`config/6M3S_JL_FC`；`lib/`、`dcHmi/`、config 根（`myConfig.h`）不在机检全项范围（仅 CLI/DELAY 专项会读到），改动时按本章人工判定。
- **5.8 审计执行顺序（先机检与定向检索，再深读命中项，强制）**：全面/全量审计与规则核对按三段推进，不得一上来把全部源文件逐行通读：① 先跑 `tools/audit_rules.ps1` 与 `tools/rtos_guard.ps1`，拿到可机检项的完整结论；② 再按规格条款做定向检索（`Select-String` 检索控件宏/函数名/关键字/宏定义，配合 `git diff` 与 `.map`），列出命中位置与未命中项；③ 只对命中项、以及规格明文要求逐条取证的关键路径（状态机、锁定态、进度边界等）逐函数深读，并记录行号为证据。审计报告须标明每个结论属于“机检通过”“定向检索未命中”还是“逐行复核”三级证据之一；未逐行复核的文件一律仍须完成全量对齐，不得以“机检通过”替代对齐结论；宏对齐（本章「常量宏数值纵向对齐」）为人工判定项。
- **5.9 所有者明确要求“按规则文件审计”时，必须先全读（上述省时口径的强制例外）**：当所有者在对话中明确要求“按规则文件审计”“按规格文件审计”“按 AI_RULES 审计”“核对规则/规格”或同义表述时，**第一步必须是完整通读**：本文件全文、被指定/适用的页面规格文件全文（如 `病历列表页UI规格.md` 全节）、`工程质量门检查清单.md` 全文，逐章读到文件末尾，不得跳读、不得只读章节标题、不得用检索片段或摘要替代通读。通读完成后方可进入“机检 → 定向检索 → 深读命中项”阶段，且通读是这类任务不可省略的前置步骤；报告须写明“已通读上述文件全文”及各自节数/行数范围，作为执行证据。仅当所有者未明确要求按规则文件审计（如单次改 bug、单点核对、问某个具体条款）时，才适用上一条的收窄口径。
- **5.10 审计结论的本地模型交叉复核（强制，2026-12-09 所有者定案）**：上述两类审计（规则文件审核、按规则文件做的全面代码审计）分别在「完整通读与条款逐条核对」与「三段式推进」完成后、报告定稿前，必须按**第 25 章**把待复核材料送本机 Qwen3.8-Flash-Next IQ3_S 复核，并把复核结论与不一致项并入报告；本地模型与本方结论不同的条目，按第 25 章第 5 条用 ≥3 个互不相同的模型升级复核。未做复核的报告按第 25 章第 2 条视为未完成。

# 第二部分：授权与流程（AI 被允许做什么）

## 第 6 章 串口诊断闭环

- **6.1 授权与目标**：允许 AI 通过本机串口直接连接嵌入式设备的 COM 终端、从终端读取诊断信息；并允许 AI 自行**新增、修改诊断输出**，再由主机侧自动读取、解析、判定，按“写诊断 → 读诊断 → 判定 → 改进”循环迭代，形成可复现的设计闭环。
- **6.2 物理连接（当前 G5 工程）**：调试串口为 USART3（PB10/PB11，115200 8N1，`fputc/fgetc` 经 libdbg.c 重定向），经 ST-Link V3 的虚拟串口读取；目标 MCU 经 STM32CubeProgrammer SWD 复位以触发完整开机日志（工具路径见第 16 章）。屏幕通信走 USART1，与调试串口互不干扰。**屏幕侧波特率运行期可配**：上电按 DM 区 `DM_HMI_BAUD_100`（`DM_START+16`，单位 100baud）初始化，CLI `hmi_baud <rate|default> confirm` 可改并立即落盘；`usart.c`/`main.c` 中的 115200 仅作上电初始与兜底值，调整速率一律走该 DM/命令，不得为改速率去改 CubeMX 生成代码；改速率时触摸屏工程参数必须同步。
- **6.3 诊断格式要求**：固件侧诊断统一输出**机器可解析**的结构化行（如 `@DIAG key=value`，用 `BEGIN/END` 界定一次完整快照）；主机侧脚本自动捕获、解析为结构化数据（JSON）并做健康判定。新增诊断项应保持命名稳定、含义明确，便于回归对比。
- **6.4 安全与边界（强制）**：
   - 诊断采集默认**纯只读、无副作用**，不得为采集诊断而改变业务状态或写入病历数据，诊断函数不得在正常写/提交事务上引入额外 FRAM 写入；
   - 诊断相关的自编代码改动仍属本仓库自编源码，**必须按第 12 章完成编译验证并在真实设备上经串口实读验证后，才可声称闭环通过**；
   - 本授权只覆盖“诊断能力本身及其直接发现的问题”，不得借诊断之名擅自修改其他业务逻辑。
- **6.5 临时调试代码用后即弃（强制）**：
   - 为定位某个具体问题，AI 临时加入的串口打印（`printf`/`LOG_PRINT`/`term_printf` 等）、探针变量、临时诊断行、临时宏开关，以及被注释保留的临时代码，统称**临时调试代码**；它与第 6 章第 3 条规定的长期正式诊断（`@DIAG` 结构化行、CLI 命令、正式 EasyLogger 日志）相区别，后者属正式能力、不在移除范围。
   - 问题一旦解决（或本次调试任务结束），AI 必须**主动、完整移除**全部临时调试代码，恢复相关文件到无临时调试残留的状态，不遗留仅用于排查的打印、变量、宏或注释，并按第 12 章重新编译验证，确保不产生无关 diff。
   - 每次软件审计/规则核对必须把本条列为必检项（与本章第 6 条的合并必检形式见本章第 6 条末），逐文件检查临时打印、探针变量、临时宏与注释残留；发现残留即记为审计问题，移除并复检通过后方可闭环。
- **6.6 AI 编写的诊断程序用完即删（强制）**：
   - **范围**：AI 为定位某个具体问题而编写的**整份诊断程序**——主机侧采集/解析/判定脚本（如 `host_diag/` 下的串口监听器、`@DIAG` 解析器、SWD 取证包装脚本、临时对比与统计脚本）、一次性验证小程序、以及为其服务的临时目录与缓存，统称“诊断程序”。它与第 6 章第 3 条的长期正式诊断能力（`@DIAG` 结构化快照、第 17 章 CLI 命令基线、正式 EasyLogger 日志）相区别，后者属正式能力、不在删除范围。正式主机脚本清单（2026-12-08 所有者确认，不受删除义务约束）：`host_diag/capture_boot.py`、`capture_frame.py`、`listen_nav.py`、`read_diag.py`；`tools/pwr_cal_check.py` 转正待所有者确认（登记待办，见质量门 6.1）。清单外新增一律用完即删，转正须按本条授权并同时列入 0.2 第 7 项工具清单与质量门对应节。
   - **用完即删**：问题一旦闭环（或本次调试任务结束），AI 必须**主动删除**本次新建的全部诊断程序及其运行产物（`*.txt`、`*.json`、`__pycache__` 等临时输出），不得“先留着以后可能用”，不得把它们留在工作区或带进提交；删除后按 `MCU_Application/Doc/工程质量门检查清单.md` 第 5 节（证据、提交与交付门）核对 `git status`，确认工作区不含本次诊断遗留物。
   - **转正须授权**：诊断程序确需长期保留为正式能力，必须由仓库所有者**明确授权**后方可入库，并在提交信息中写明用途与复用场景；未经授权一律不新增到仓库。
   - **不追溯**：本条自 2026-11-28 起生效，不追溯删除生效前已入库且被规格变更日志引用的脚本；对这些既有脚本的删除或改动仍按第 15 章提交纪律逐项确认。
   - **与第 6 章第 5 条分工**：第 6 章第 5 条管“改在既有文件里的临时调试代码”，处置方式是**还原**；本条管“AI 新写的整份诊断程序”，处置方式是**删除**。每次软件审计/规则核对必须把“固件临时调试代码是否移除干净”（第 6 章第 5 条）与“AI 诊断程序是否删除干净”（本条）两项同时列为必检项。

## 第 7 章 授权 AI 操作 Keil 进行编译调试

- **7.1 授权内容**：仓库所有者明确授权 AI 自主操作本机 Keil MDK（μVision/UV4）及配套工具链开展编译与调试工作，包括但不限于：
   - 经命令行 `UV4.exe` 对工程进行 Build/Rebuild，读取并分析构建日志与 Program Size；
   - 调用 `armcc`/`armclang`/`fromelf` 等工具完成编译、反汇编、段表/尺寸核对等调试分析；
   - 仅当命令行无法完成（如需改 `<uAC6>` 且脚本不可用）时经 Keil GUI 进行工程选项设置或调试（如复位编译器版本选择、目标选项），并配合 ST-Link 完成烧录、复位与在线调试。
- **7.2 操作边界（强制）**：
   - 编译通过标准以第 12 章为准，结果以 Keil 实际日志为依据，不得虚构；
   - 仅允许操作第 13 章 13.1 维护集合内的工程，不得为修复维护集合外工程而改动其工程/源文件；
   - 验证性、临时的工程选项改动（如编译器切换、`pArmCC` 复位）完成后必须恢复到仓库规定设置，不遗留无关 diff；不擅自调整优化等级、宏定义、链接脚本等改变产物基线的配置；
   - 烧录/复位/在线调试须围绕当前任务目标，遵循第 0 章 0.4 证据口径，不得借调试之名写入或修改业务数据。
- **7.3 工具路径与平台**：本机工具一律按第 16 章**实时探测**后以探测到的全路径调用（工具不在系统 PATH 时尤其如此）；探测不到即报告受阻，不得沿用其他机器上记下的旧路径，也不得把新探到的路径再固化回本文件。Keil 系工具为 Windows 原生，非 Windows 环境按第 16 章第 2 条记为受阻。

## 第 8 章 触摸屏/HMI 验证由所有者上板实测，AI 不做虚拟屏验证

- **8.1 规则定位**：AI 不以虚拟屏方式验证任何触摸屏/HMI 功能，也不启动 DCIOT 模拟器（虚拟串口屏）做点击、截图或触摸模拟（原虚拟屏闭环调试做法已废止，缘由见 `AI_RULES历史叙述归档.md` H1）。
- **8.2 验证责任划分（强制）**：
   - 所有触摸屏/HMI 相关的显示、触摸交互、菜单、文本录入、页面跳转、按键互锁等**实际行为验证，一律由仓库所有者在真实硬件（G5 板 + 真实大彩串口屏）上板测试确认**，不由 AI 代验；
   - AI 对 HMI 部分只负责按规格编写/修改固件、**在所有者逐项授权下**修改 `.tft` 屏幕工程（授权口径见第 9 章），并完成**编译级验证**（固件按第 12 章做 AC5 完整 Rebuild 达 0 Error 并生成 hex）；**当本次任务已获授权改动 `.tft` 时，另须 VisualTFT 工程编译成功**（未改 `.tft` 的任务不受此项约束；编译前按第 9 章取得授权，编译导致的自动写回按第 9 章第 4 条恢复），同时保证代码与规格一致。
- **8.3 证据口径（强制）**：
   - 结论统一按第 0 章 0.4 表述为“编译级/软件级验证，待上板确认”；
   - `.tft` 改动后须在 VisualTFT 重新编译才生效；AI 可执行编译，但不做模拟器交互验证；VisualTFT 可能自动写回 `.tft`，提交前须甄别并恢复无关改动。
   - VisualTFT 为 Windows 原生工具：在非 Windows 环境按第 16 章第 2 条与第 0 章 0.4 记为“受阻”，不得用其他平台或虚拟屏结果冒充编译级证据。

## 第 9 章 未经所有者明确授权，禁止修改 VisualTFT 屏幕工程文件

- **9.1 规则定位**：VisualTFT 屏幕工程（**`vTFT_HMI/`、`vTFT_Bootload/`（bootloader 屏幕工程）、`vTFT_HMI_Demo/`（演示副本，默认只读）**三目录并列，含全部 `.tft` 页面、`.tftprj` 主工程、`.tftres`、`.lua`/`.xml`/`.bin` 及图片、字体等配套资源）是 HMI 交互的权威来源；任何 AI 在没有仓库所有者**针对具体改动的明确授权**前，一律不得对其执行新建、编辑、替换、删除、重命名、保存或任何写操作。屏幕工程页面名须与 `dcHmiRes.h` 页面宏一一对应；无宏页面（如 `GDDC_PAGE_STANDBY_MP`）必须在 `病历列表页UI规格.md` 登记用途，命名分叉的收口方向见质量门 6.1 登记（涉及屏幕工程与 git 路径改名须另行授权）。
- **9.2 授权要求（强制）**：
   - 所有者的授权必须明确到“改哪个文件、改什么内容”；模糊或一次性的默许不构成对其他文件或后续改动的授权；
   - 授权范围之外的文件保持只读，AI 不得借任务之名顺手改动；授权任务结束后，未列入授权的改动一律不得保留。
   - **按键属性不得改（强制）**：无论是否获得改图授权，AI 均不得改动屏幕工程中任何按键的 `button_type` 与 `button_style`；`button_type` 数值语义（当前 0×2 / 1×283 / 2×69）**待所有者确认、只读**，禁止依据手册、类比或推测推断；大彩手册与实机行为存在出入时，以现行屏幕工程配置为准，需要变更按键属性必须由所有者手工在 VisualTFT 中完成。文档凡出现「瞬变/自锁」须注明所指属性（`button_type` 或 `button_style`）。
   - **按键样式 `button_style` 语义以所有者口径为准（强制）**：大彩手册对此存在错误，一律不采信；未获所有者确认前，以下表为唯一依据：
     - `button_style="0"` = 瞬变按钮：按下自动弹起，发出 `state=1` 后即回弹（如工程模式仿真脚踏键）；
     - `button_style="2"` = 操作风格"按下置位"：按下保持置位，须由程序下发清零帧或再次点击才复位（如诊断页 `GDDC_PAGE_DIAGNOSIS_KEY_AUTOFILL`，设计规则为按下置 1、自动填充完成后由程序置 0）；
     - `button_style="1"`（当前 32 处在用：DIAGNOSIS×13、DIAGNOSIS_CALI×8、OPTION×1、五个待机页各×2）与 `button_style="3"`（当前 1 处：`GDDC_PAGE_READY_KEY_READY`）语义**待所有者确认、只读**，禁止依据手册、类比或推测推断（2026-12-08 登记）。
     - 病历三页性别两键目标风格 = `button_style="2"`（按下置位，承认屏工程现状，2026-12-08 所有者确认）；UI 规格与质量门按此口径同步。
   - **`button_style` 同样禁止 AI 修改（强制）**：即便已获改图授权，按键样式一律由所有者在 VisualTFT 中手工设定；AI 只做只读核对，发现疑似不符时报告结论，不得写回 `.tft`。
- **9.3 允许的只读行为**：不改变文件内容的读取、检索、分析，以及在所有者授权下进行的 VisualTFT 编译级验证，不属本条禁止的“修改”；但编译或工具导致的自动写回仍按本章第 4 条处理。
- **9.4 自动写回甄别（强制）**：VisualTFT 打开或编译可能自动写回 `.tft` 等文件；提交前必须逐项甄别，凡属与本次授权无关的自动写回改动一律恢复，不得带入提交（与第 8 章第 3 条一致）。

- **9.5 页号映射机检（强制）**：`MainApp/dcHmiRes.h` 的「HMI页面编号」块内每个 `#define GDDC_PAGE_*` 的数值必须等于该页在 `vTFT_HMI/dwLaser.tftprj` 中的页序（0 基，按工程文件的页面声明顺序）。由 `audit_rules.ps1` 的 `PAGEMAP` 项机械判定（15 项可机检项的第 15 项）：工程中找不到对应页时报“无对应页面”，数值与页序不符时报“页号错位”。报红后一律改固件宏对齐工程页序；确需改工程页序或页面名的，按本章第 2 条另行取得授权。新增页面的落地顺序固定为：授权后在屏幕工程建页并提交 → 更新 `dcHmiRes.h` 宏 → 再改固件引用。已登记的命名分叉（`GDDC_PAGE_POWERUP_DUAL_1940_635` 宏 ↔ `…_636` 页面）只按质量门 6.1 ① 的登记逐条比对，收口方向待另行授权。

## 第 10 章 工程模式软件调试（仿真脚踏）

- **10.1 适用范围与定位**：本条是**软件调试类全局规则**，用途是调试激光发射后的病历记录功能——经屏幕按键远程模拟脚踏、验证发射与病历落盘链路，属病历功能的配套调试手段，在主线范围（第 11 章）内；其规则本身全工程、全部页面有效。
- **10.2 模式判定（密码入口）**：
   - 密码输入阶段输入管理员密码（`2580`，即 `CONFIG_HMI_ADMIN_PASSWORD0`/`CONFIG_HMI_ADMIN_PASSWORD1`）→ 进入工程模式（`SSET(R_ENGINEER_MODE)`），仿真脚踏按键 `GDDC_PAGE_READY_KEY_EMULATOR_FSW` **可见并使能**；
   - 输入普通用户密码（`DM_DC_OLD_PASSCODE0`/`DM_DC_OLD_PASSCODE1`）→ 进入正常使用模式（`RRES(R_ENGINEER_MODE)`），该按键**隐藏并禁用**。
- **10.3 按键形态（瞬态）**：`GDDC_PAGE_READY_KEY_EMULATOR_FSW` 必须配置为**瞬变按钮**（屏幕工程 `button_style = 0`，按下自动弹起），不是自锁型；按下产生 `state = 1` 通知、弹起产生 `state = 0` 通知，固件不得对其下发自锁保持或主动清零帧。
- **10.4 功能（完全模拟脚踏）**：
   - 按键按下（`state = 1`）等价于脚踏踩下，按键弹起（`state = 0`）等价于脚踏松开；
   - 工程模式下仿真脚踏优先于物理/无线脚踏，经 `statusLoop` 注入 `R_FOOTSWITCH_PRESS`（同时置 `R_FOOTSWITCH_PLUG`），下游激光发射/停止逻辑无需改动，与真实脚踏走**同一链路**；
   - 仿真状态由独立继电器 `R_EMULATOR_FSW_PRESS` 承载，与物理/无线脚踏检测解耦，避免被周期扫描覆盖。
- **10.5 安全边界（强制）**：
   - 仿真脚踏**只在工程模式**（`R_ENGINEER_MODE = 1`）生效；正常模式下按键隐藏且禁用，`R_EMULATOR_FSW_PRESS` 必须为 `0`，物理脚踏链路原样恢复；
   - 退出工程模式、恢复默认（`restoreDefault`）、开机初始化时必须清零仿真状态，防止激光被非预期触发；
   - 本条只授权调试入口与仿真链路，不借调试之名改动与调试无关的业务逻辑；激光发射仍受急停、安全连锁、故障等既有安全门约束。

# 第三部分：通用工程纪律（第 11–19 章）

## 第 11 章 分支主线与范围（铁律）
- **11.1** `master` 是唯一开发主线：已将 `run_treatment`（病历/治疗记录 + EPROM 存储，含三层解耦与资源节省优化）通过标准 merge commit `f91a3196`（两个父节点 `b8478dc2` + `ec0f44b0`，保留完整历史）完整合并回 `master`；此后所有新功能、修复与提交一律在 `master` 上进行。
- **11.2** `run_treatment` 自合并点 `ec0f44b0` 起永久冻结，不再接受任何提交；分支保留作历史留存、不删除，其最终状态以冻结 tag 标记（见第 15 章）。
- **11.3** 病历/治疗记录与 EPROM 存储已成为 `master` 主线功能，后续对其维护、扩展直接在 `master` 按本文件规则进行。
- **11.4** 最小改动原则按第 0 章 0.2 执行；不修改其他电路板工程（见第 13 章）。
- **11.5** 历史分支（本地 `Global-ldr4P1-Main-20240308`、`India-*`、`SingleBoard`、`exportLog` 及远端历史分支、`dependabot/*` 等）只读，不删除、不合并；新建分支须所有者明确授权（2026-12-08 所有者确认）。

## 第 12 章 编译验证（AC5 0 Error 出 hex；AC6 为独立迁移待办）
- **12.1** 自编源码（非第三方库、非 HAL/中间件）在 `master` 主线的长期目标是 AC5（armcc）与 AC6（armclang）两个编译器均达到 **0 Error**。
- **12.2** 当前落地标准：**AC5 完整 Rebuild 0 Error 并正常生成 hex**，每次 Rebuild 保存日志作为证据；第三方库不要求零警告，自编代码零警告为验收门（与第 17 章第 6 条、第 18 章第 8 条同口径），警告计数以当次日志为准。
- **12.3** **构建分档（默认省时口径，强制）**：日常迭代只跑 `tools/build.ps1 -Mode Inc`（UV4 `-b` 增量，只重编改动过的源文件与其依赖），用于快速验证语法、链接与内存占用变化；以下情形必须改跑 `-Mode Full`（`-r` 全量 Rebuild）并以该次日志作为证据：① 改动头文件、板级配置宏、工程选项、文件增删、`gen_version.py`/`.sct` 等构建链内容；② 烧录目标板、交付、提测；③ 全面审计或规则核对的收尾验证。发布场景的全量 Rebuild 时点以第 19 章第 4 条为准（先 tag 后构建）。除上述情形外不得每次小改都全量重编——全量 Rebuild 的单次固定开销（约 1–2 分钟）应留给交付门。
- **12.4** 切换编译器：在活跃工程 `targetBoard_G5_TRI_A1_20260915.uvprojx` 中改 `<uAC6>`：`0` 用 AC5、`1` 用 AC6；命令行完整 Rebuild 用 `-r`（`-b` 可能只做增量）。
- **12.5** **AC6 迁移是独立专项，未完成前不阻断日常 AC5 开发**：AC6 当前未达 0 Error，具体阻断点属专项启动时核实的内容（历史记录见 `AI_RULES历史叙述归档.md` H3）；任何 AI 不得在未获所有者明确授权时擅自启动 AC6 迁移、新增 port 或为 armclang 调整工程选项/第三方库。
- **12.6** 第三方库（STM32 HAL、FreeRTOS、FatFs、USB Host、mbedTLS 等）不要求零警告；自编代码对第三方库的调用方式在两个编译器下都可编译，是 `master` 主线双编译目标的一部分。
- **12.7** **软件版本号关联 Git（构建前自动生成，发布版本由 tag 派生）**：Keil 工程在 BeforeMake 构建前钩子自动运行 `MCU_Application/config/gen_version.py`，依据 Git 信息生成 `MCU_Application/config/version_generated.h`（含 `FW_GIT_HASH`、`FW_GIT_BRANCH`、`FW_GIT_BUILD_NO`、`FW_GIT_DIRTY`、`FW_GIT_DESCRIBE`、`FW_VERSION_GIT`、`FW_BUILD_TIME`，以及 `FW_RELEASE_APP_VER/APP_TAG/APP_EXACT`、`FW_RELEASE_BOOT_MAJOR/MINOR/VER/TAG/BOOT_EXACT`）；信息页 `GDDC_PAGE_INFORMATION` 软件版本行只允许引用 `FW_VERSION_GIT`，不得用编译期 `__DATE__`/`__TIME__`（缘由见 `AI_RULES历史叙述归档.md` H4）。APP 与 Bootloader 的发布版本、tag 格式、发布门禁详见第 19 章；手工 `SW_VERSION` 不再是发布版本源。
  - `version_generated.h` 已被 `.gitignore` 忽略，不入库、禁止手工编辑；**脚本每次构建都刷新 `FW_BUILD_TIME` 与 `FW_BUILD_YEAR…SEC`（取当前时间），头文件内容逐次变化，增量构建会重编全部包含该头的源文件**（2026-12-08 所有者确认规则文本按实况；「Inc 沿用上次构建时间」优化登记为待办，涉及构建链改动本轮不做）；无 `.git`、Git 调用失败或浅克隆时一律兜底 `unknown` 且退出码为 0，不阻断构建，所有输出做 ASCII 清洗。
- **12.8** **microlib 精简工程的 printf 级别隔离（强制，容量规则）**：
  - 机制：在使用 microlib（`useUlib=1`）的容量敏感工程里，引用带 size 参数的裸 `snprintf`/`vsnprintf` 时，armlink 在 `--remove`（gc）**之前的符号解析阶段**就会把整套 microlib printf 引擎从精简整数版 `printf8.o` 绑定到含浮点支持的最高级 `printfa.o`，并连带 `dmul/ddiv/dadd` 等 double 运算库；即使该调用点随后被 gc，printf 级别也不会回退，导致 Flash 暴涨（实测单引擎差约 1KB）。注意裸 `sprintf` 在 microlib 中有 printf8 级别的 `__0sprintf$8` 精简实现，引用它不会拉高（bootloader 路径拼接用 sprintf 实测仍保持 printf8）；`vsprintf` 未在本工程实测，使用前须先以 map 验证。
  - 规则：64KB 分区等容量敏感的 microlib 工程（当前为 bootloader），禁止在实际编译的代码路径中直接引用裸 `snprintf`/`vsnprintf`；board 无关终端库需要格式化时用工程级宏（bootloader 为 `TERM_OMIT_LIBC_FORMAT`，仅在该工程 Define 中声明）隔离掉不使用的 `term_printf`，或改用手工整数转字符串（如 `term_u16_to_str`），把 printf 维持在 `printf8`。裸 `sprintf` 可保留，但不得用于需要浮点或宽度裁剪的场景。使用标准 ARM C 库（`useUlib=0`，当前为主应用）不受此限。
  - 验证口径：以完整 Rebuild 的 `.map` 中 microlib 成员为 `mc_w.l(printf8.o)` 为准；一旦出现 `mc_w.l(printfa.o)`、`_fp_digits` 或 double 库成员即判违规，须重新隔离后再构建，不得用增量报错字节估算净增量。

## 第 13 章 维护工程集合与改动范围（铁律）

### 13.1 维护集合（唯一来源，允许修改与编译验证）
- **主力板 G5**：app 工程 `MCU_Application/targetBoard_G5_TRI_A1_20260915/MDK-ARM`（芯片 STM32F405，板型宏 `G5_TRI_A1_20260915`），配套 bootloader 工程 `MCU_Bootloader/targetBoard_G5_TRI_A1_20260915/MDK-ARM`（同一芯片与板型宏），板级配置 `MCU_Application/config/G5_TRI_A1_20260915`。bootloader 仅允许维护其**自编源码与构建链**（`.uvprojx` 钩子、`convert.bat`、`.sct`、板级/CLI 移植），不得改动其第三方库、分区与容量配置（microlib/printf 级别见第 12 章）。
- **RASPI 系列**（2026-12-08 所有者定案：解除“暂停自动维护”，重新纳入维护序列）：名称含 `RASPI` 的全部 `targetBoard_*` 工程（目录名统一为大写 `RASPI`，2026-12-11 按仓库实测核对，R4-31 已关闭），app 与 bootloader 两侧均含——`MCU_Application/targetBoard_M450_RASPI_20260106`、`MCU_Application/targetBoard_M450_RASPI_2V0_20260703`、`MCU_Application/targetBoard_G5_TRI_A1_RASPI`、`MCU_Application/targetBoard_G9_TRI_A1_RASPI`、`MCU_Application/targetBoard_FreeRTOS_6M3S_RASPI_A1_20260519`、`MCU_Bootloader/targetBoard_M450_RASPI_20260106`、`MCU_Bootloader/targetBoard_6M3S_RASPI_A1_20260519`、`MCU_Bootloader/targetBoard_G9_TRI_A1_RASPI`；及其配套板级层 `MCU_Application/sPlcPort/M450_RASPI_2V0`、`MCU_Application/sPlcPort/CORE_6M3S_JL_FC_1470_1940`、`MCU_Application/config/LYPE_2V0_M450`、`MCU_Application/config/6M3S_JL_FC`。该系列各板芯片与板型宏以各自 `.uvprojx`/`.ioc` 实测为准，改前先探测确认。
- **板无关公共层**（对全部维护板共用，属维护范围）：`MCU_Application/{MainApp,sPlc,dcHmi,lib}` 与 `MCU_Application/sPlcPort/` 根目录文件、`MCU_Application/config/myConfig.h`。改动须按第 17 章第 2 条用能力开关与 `CONFIG_*` 宏表达板级差异，不得为单块板把裸句柄写进公共区。

### 13.2 改动范围按“路径层”判定（不再只看工程目录）
- 对 13.1 维护集合内的板，允许改动的五层为：①`MCU_Application/targetBoard_<该板>/`；②`MCU_Bootloader/targetBoard_<该板>/`；③`MCU_Application/sPlcPort/<该板板层>/`；④`MCU_Application/config/<该板板层>/`；⑤13.1 所列板无关公共层。
- 屏幕工程 `vTFT_HMI/`、`vTFT_Bootload/`、`vTFT_HMI_Demo/` 不因本条自动开放，一律按第 9 章逐项授权；第三方库与 CubeMX 生成层按第 5 章排除项保持原样。
- 维护集合之外的全部 `targetBoard_*` 工程（app 与 bootloader 均含）及其专属 `sPlcPort/<板>`、`config/<板>` 一律停止维护：不得改其源文件、工程文件、include 路径、宏定义，也不为“修复其编译错误”而改动；其历史缺陷只登记不整改（第 10 章第 1 条、第 17 章的“必须保留”类条款对停维护板按本条豁免）。
- **术语约定**：本文件其余章节出现的“活跃工程／活跃 app 工程／活跃 bootloader 工程”，一律指 13.1 的**主力板 G5**（`build.ps1` 的默认工程、`rtos_guard.ps1` 的默认板与主力板交付判据只对它生效；`audit_rules.ps1` 全项机检覆盖 MainApp、sPlc、sPlcPort（含板级层）与 config 板级目录（G5/LYPE_2V0_M450/6M3S_JL_FC）共 129 个自编文件，lib/、dcHmi/、config 根不在全项机检内，见第 5 章判定口径）；13.1 内的其他板统称“维护集合内其他板”。
- **维护集合内其他板的验证口径**：改动这些板时，必须按第 12 章对**该板自己的 `.uvprojx`** 做 AC5 完整 Rebuild 并保存日志，不得以主力板 G5 的日志、`.map` 或机检结论代替；这些板当前的构建链与风格欠账登记在 `MCU_Application/Doc/工程质量门检查清单.md` 第 6.1 节，欠账未收口前不得宣称该系列已达质量门。所有者已于 2026-12-08 接受上述欠账、暂缓收口，不阻断主力板 G5 交付；机检整体退出码非 0 属预期（G5 范围必须保持 0 违规）。
- 本条是维护状态的**唯一来源**：各工程目录内的状态说明（`停止维护说明.md`、`维护状态说明.md` 等）只能逐字引用本条，不得另立口径；维护集合的增减属规则变更，按 0.3 由所有者明确授权后修改本条。

## 第 14 章 EPROM / 病历数据铁律
- **14.1** 固件升级不保留任何 EPROM 病历数据：固件 CRC 变化（首次烧录/升级/CRC 失败恢复）时 `treatmentEpromClear()` 清空病历区块是**预期设计、不是缺陷**；不得新增旧格式到新格式的数据迁移。
- **14.2** FRAM 硬件块保护（状态寄存器 BP1/BP0）必须保持关闭（状态寄存器写 `0x00`）；存储越界一律由软件 `InRegion`/`FreeBytesPR` 防护，不依赖硬件块保护。
- **14.3** 患者编号**最小空缺优先回收复用、无空缺才取最大 ID+1**（`treatmentPatientSuggestId` / `FirstFreePatientId`）；`DM_TREATMENT_NEXT_ID` 仅记录高水位，补空缺不拉低它，删除患者留下的编号会被后续新患者优先复用；无实际激光输出不建治疗记录；断电靠 magic 状态机保证原子提交。
- **14.4** 容量受 FRAM 物理大小与编译期静态断言约束，改动容量/字段前必须先核算并由所有者拍板。
- **14.5** **RTC 初始时间取固件构建时刻**：备份域掉电（无电池/首次上电）时由 `RtcInitTimeDefault()` 用 `FW_BUILD_*`（`gen_version.py` 每次构建生成）初始化，`rtc.c` 里 CubeMX 生成的固定日期只作为被立即覆盖的过场；不得把初始时间改回写死常量，也不得依赖 CubeMX 的 RTC 时间设置作为业务时间来源。有效标志（`RTC_BKP_DR19` 魔法字）存在时必须跳过初始化，避免清零既有走时。**唯一允许的写死时刻例外（2026-12-08 所有者确认）**：`sPlcPort/sPlcRtc.c` `RtcInitTimeDefault()` 在 `FW_BUILD_*` 非法时回退 `2026-04-23 12:00:00`（登记见质量门第 3 节）；除此不得写死初始时刻。
- **14.6** **HMI 交互规则单一事实源（全硬件板通用）**：病历按键互锁、notify 层无条件释放（自锁键经 `treatmentReleaseButton`、异步动作键在其完成路径释放）、页面出口、显示格式等交互行为，以 `MCU_Application/Doc/病历列表页UI规格.md` 为唯一权威；该规格不绑定具体板、对全部硬件板统一生效，本文件不重复其细节。

## 第 15 章 接口与 Git 纪律
- **15.1** 不擅自改变对外函数签名；兼容修复优先用同名薄适配并标注影响面。
- **15.2** 优先新增提交，不用 `--amend`、`--no-verify`；不擅自 `reset --hard`、强推；提交信息准确体现本次改动主题。
- **15.3** 不纳入、不修改他人未提交的改动（如 `dcHmiRes.h`）；编译自动产物（`RTE_Components.h`、`.dbgconf` 等）提交前核对并恢复无关改动。
- **15.4** 分支冻结用 annotated tag 标记：`run_treatment` 已在其最终提交 `ec0f44b0` 上打带说明的 annotated tag `frozen/run_treatment` 并推送，标记该分支永久冻结；后续 tag/分支的推送形态按第 19 章第 5 条。

## 第 16 章 工具链：跨机、跨系统实时探测，禁止写死绝对路径

- **16.1 探测优先（强制）**：Git、Python、Keil（UV4/AC5/AC6/`fromelf`）、STM32CubeProgrammer 等工具的安装位置随电脑与操作系统变化，**每次开工先实时探测、探测到才使用**；任何 AI 不得把某台机器、某个操作系统上实测到的绝对路径当作永久事实写进仓库文件、脚本、工程配置或本文档。
- **16.2 跨系统能力矩阵（强制口径）**：本仓库工具链并非全部跨平台，规则按“能力可用则执行、不可用则如实记受阻”处理，不得用另一平台的结果冒充本平台验证：
   - 全平台可用：Git、Python 3.8+、串口（pyserial）、文本与规格类静态检查；
   - Windows 原生：Keil UV4、AC5（armcc）、AC6（armclang）、VisualTFT；Linux/macOS 只能经 Wine 或虚拟机间接运行，**不作为验证证据来源**；
   - 跨平台：STM32CubeProgrammer CLI（Windows/Linux/macOS 官方版），SWD 复位 `-c port=SWD --rst`、烧录 `-c port=SWD -d <hex> --hardRst` 参数在三平台一致；
   - PowerShell 7（`pwsh`）：机检脚本（`tools/audit_rules.ps1` 等）的必需运行时；以 `Get-Command pwsh` 探测，缺失时质量门第 6 节记为受阻，不得以 PowerShell 5.1 的结果替代（2026-12-08 所有者确认）。
   - 本机缺少对应平台的工具时，该项工作记为“受阻”，按第 0 章 0.4 不得声称已完成该级验证（例如非 Windows 环境不得声称完成 AC5 Rebuild 或 VisualTFT 编译）。
- **16.3 仓库内文件一律相对路径（强制）**：
   - 构建链只允许写成“PATH 中的解释器/工具名 + 仓库相对路径”；主力板 G5 app 工程 `.uvprojx` 的 BeforeMake 为 `python ..\..\config\gen_version.py --target app`（完整形态以第 19 章第 7 条为唯一源；UV4 以 `.uvprojx` 所在目录为工作目录执行用户程序，故 `..\..\config\` 指向 `MCU_Application/config/`），AfterMake 为同一目录下的脚本相对路径 `cmd /c convert.bat`；钩子槽位必须与 `RunUserProg1/2` 一致（路径写在同一槽位、该槽位置 1，另一槽位置 0 且名称留空），禁止“名称写在未启用的槽位”造成钩子静默不执行；
   - `.uvprojx`、`.uvoptx`、`.sct`、`.bat` 内一律禁止出现盘符路径或 POSIX 绝对路径；Python 脚本只允许在“跨平台常见安装目录兜底清单”里使用约定安装路径（兜底目录一律以本章第 6 条清单为准，不得另列），且必须排在环境变量与 PATH 之后、不得作为首选，不得写入仓库以外的私有路径（如某人某机的自定义目录）；文档示例中不得出现本机实测路径。
- **16.4 分隔符与拼接**：Keil 工程文件（`.uvprojx`/`.sct`/`.bat`）用 Windows 反斜杠；Python 与脚本一律用 `os.path.join`/`pathlib` 拼接、靠 `shutil.which` 查命令，禁止手写 `\\` 或假定分隔符；文档中的仓库内路径统一用 `/`。例外：引用 `.uvprojx`/`.bat`/`.sct` 内部原文时保留其反斜杠原样。
- **16.5 钩子解释器**：构建钩子只写 `python`（由 PATH 解析），不写解释器绝对路径。`python --version` 必须能打印真实版本号；Windows 下 `WindowsApps` 的 `python.exe`/`python3.exe` 是商店占位程序、不算可用解释器，可用 `py -0p` 定位真实解释器。日志判定见第 16 章第 9 条。
- **16.6 探测方法（按平台选择，会话级执行，结果不写回本文档）**：
   - **Windows（PowerShell 7 或 CMD）**：`Get-Command git, python, py`；`where.exe fromelf armcc armclang`；Keil 安装根取注册表 64 位视图 `HKLM\SOFTWARE\Keil\Products\MDK` 或 32 位视图 `HKLM\SOFTWARE\WOW6432Node\Keil\Products\MDK`（读本机实际存在的那个）的 `/v Path` 与 `/v Version`，Path 形如 `<安装根>\ARM`；也可读 `<安装根>\TOOLS.INI`。AC5 编译器目录**不可假定为固定名**（`ARMCC\bin`、`ARMCC\bin64`、`ARMCC_506\BIN`、`bin`、`bin64` 等各机不同），须在安装根下逐个探测候选，再以 `<候选>\armcc.exe --vsn` 确认。
   - **Linux / macOS**：`command -v git python3 armcc armclang fromelf STM32_Programmer_CLI`；Keil 无原生版本，经 Wine 时安装根在 `~/.wine/drive_c/Keil_v5`（仅可作只读探测，不据此声称已构建）；STM32CubeProgrammer 优先读环境变量 `STM32_PROGRAMMER_CLI`，其次 PATH，再次平台常见目录（Linux `/opt/st/stm32cube/...`、`/usr/local/STMicroelectronics/...`；macOS `/Applications/STMicroelectronics/...`）。
   - 判据统一：`armcc --vsn` 输出含 `ARM Compiler 5.06` 才算可用（2026-12-11 所有者定案：只认编译器主版本，不再限定 update/build 号，各机装到的 5.06.x 一律按可用处理并原样记录实际 `--vsn` 行）；报 `C9555E/Failed to check out a license` 者不算可用，也不得据此判定本机没有 AC5。
- **16.7 主机侧脚本探测顺序（强制）**：`host_diag/*.py` 与各工程 `convert.bat` 统一按“环境变量 → PATH → 本平台常见安装目录”探测外部工具（`STM32_Programmer_CLI`、`fromelf`），探测不到显式报错退出，不得静默沿用失效路径；常见目录清单按平台分支（Windows 默认安装目录、Linux `/opt/st/stm32cube` 与 `/usr/local/STMicroelectronics`、macOS `/Applications/STMicroelectronics` 的 `.app` 内 bin），新增平台时补该分支、不改其他平台分支。`host_diag` 的串口一律由 `serial.tools.list_ports` 自动枚举并优先选 ST-Link VCP（`COMx` / `/dev/ttyACM*` / `/dev/cu.usbmodem*`），`--port` 显式指定时优先生效；复位类脚本把 CubeProgrammer 探测推迟到实际复位时才执行，使 `--no-reset` 在未装 CubeProgrammer 的主机上仍可运行。`gen_version.py` 探测 Git 同序（`FW_GIT_EXE` → PATH → 跨平台常见目录），探测不到时打印 `gen_version: WARN git not found ...` 并兜底 `unknown`，退出码仍为 0、不阻断构建（版本号变 `unknown` 即为探测失败的可见信号）。
- **16.8 串口跨系统命名**：ST-Link V3 虚拟串口在 Windows 为 `COMx`、Linux 为 `/dev/ttyACM*`（或 `/dev/ttyUSB*`）、macOS 为 `/dev/cu.usbmodem*`（或 `/dev/tty.usbmodem*`）；一律由脚本 `--port` 传入或按本系统实测，不固化端口号；Linux 下的串口权限按系统用户组处理，不用 root 跑业务脚本。
- **16.9 钩子生效判据**：主力板 G5 的 app 与 bootloader 工程构建日志都必须出现 `gen_version:` 行（`target=app`/`target=boot`，见第 19 章第 7 条）；bootloader 另判 AfterMake 裸镜像。出现 `CreateProcess failed - 'python'` 或缺少该行，说明解释器探测失效，须先修构建链再讨论编译结果；`version_generated.h` 不入库、禁止手工编辑（见第 12 章第 7 条）。
- **16.10 命令行完整 Rebuild**：唯一入口是 `tools/build.ps1 -Mode Full`（内部按本条参数调 UV4 并把日志写入各工程 `MDK-ARM/build_logs/`）；仅当脚本不可用时才直接调 UV4：用探测到的全路径执行 `UV4.exe -r <工程.uvprojx> -o <日志文件> -j0`，**必须以 `MDK-ARM` 为工作目录**（否则 AC5 报 C3904U），偶发 C3904U 可重试（脚本默认 2 次）。日志统一写入各工程的 `MDK-ARM/build_logs/`（已被 `.gitignore` 忽略，不纳入提交），不得散落在 `MDK-ARM` 根目录。
- **16.11 会话级结果不写回本文档**：当次实测的绝对路径只写进构建日志与交付报告；工具版本、目录结构或操作系统适配发生**长期**变化时，更新本条的探测规则与能力矩阵，不写具体路径。
- **16.12 调试串口物理参数与脚本归属**：ST-Link V3 虚拟串口，115200 8N1；主机侧诊断/捕获脚本统一放 `host_diag/`，其保留与删除按第 6 章第 6 条与第 15 章提交纪律甄别。

## 第 17 章 FreeRTOS CLI 必开与移植恢复（强制）

- **17.1 功能定位**：FreeRTOS+CLI 命令行控制台是本工程**必须启用、不得关闭或裁剪**的基础功能，用于调试、状态查询与维护操作；任何工程、任何板型都必须保留可工作的 CLI 控制台。
- **17.2 目录与改动边界**：
   - 官方源文件 `lib/cli/FreeRTOS_CLI.c`、`lib/cli/FreeRTOS_CLI.h` 保持官方版本原样（**允许随官方版本升级**，升级时须核对为上游原版、不得掺入自研改动），**禁止在官方文件内加入自研 API / 结构**；board 无关的控制台引擎、通用命令与端口接口在 `lib/cli`（`cli_console.c`、`cmd_fun.c`、`cliPort.h`）。
   - 产品级公共命令在 `sPlcPort` 根：`sPlcCli.c`（EPROM/RTC/BKRAM 等产品能力命令与注册入口）、`sPlcDisk.c`（全部磁盘命令语义）、`sPlcUsbLock.c`（导出与磁盘命令业务互斥）；这些文件不得直接依赖具体板级 HAL 或全局外设对象。
   - 板级端口层结构（2026-12-08 所有者确认）：**主力板 G5** `sPlcPort/G5_TRI_A1_20260915/` 只剩两个端口文件：`sPlcAdc.c`（ADC1 句柄强相关）、`sPlcDac.c`（片内 DAC1/DAC2 与 TEC PWM 的句柄/通道/位宽强相关，不同板 DAC 型号与通道映射不同，故按板一份）；**维护集合其他板允许保留「按板一套端口驱动层」结构**（如 RASPI 系列 `sPlcPort/M450_RASPI_2V0/` 的 `chip*` 命名层、`sPlcPort/CORE_6M3S_JL_FC_1470_1940/`），不强收口成两文件；与公共区同名的历史文件（CORE_6M3S 层 `sPlcIoIn.c`/`sPlcIoOut.c`/`sPlcLaser.c`）保持现状，各板工程实际编译哪一份以其 `.uvprojx` 为准，命名归一与同名收口登记待办（见质量门 6.1）；新增板必须按 G5 两文件结构。硬件相关命令 `led_ctrl`/`dac_set`/`fan_info`/`irq_info` 与 `system_info` 硬件信息行已在公共区 `sPlcPort/sPlcCliPort.c`，**必须**用能力开关判定后执行（见下条），不得回沉；字符队列、调试串口 ISR 入口、通用命令（`reset_mcu`/`reset_hmi`/`hmi_txstat`/`delay_test`/`boot_update`）与 `CliSysInfoAppend`/`CliSysInfoAppendTim`/`CliSysInfoEpromIdText` 在 `sPlcPort/sPlcCli.c`；U 盘在位/挂载/卷根端口 `sPlcDiskPort.c` 亦已在公共区。
   - **板级能力开关（强制）**：公共驱动/命令不得假定外设一定存在。优先用 presence 宏判断（`SET_BLUE_LED_ON`→LED、`CONFIG_FAN0_TIM`→风扇、`CONFIG_RGB_LED_TIM_HANDLE`/`CONFIG_AIM_HANDLE`/`CONFIG_SPK_HANDLE`→对应定时器、`CONFIG_LASER_TIM_HANDLE`/`CONFIG_SPLC_TIM_HANDLE`→业务时基）；板级配置里没有对应宏的外设（片内 DAC、TEC DAC8、ADC 扫描、RTC）统一用 `sPlcPort/sPlcBoardCap.h` 的 `CONFIG_BOARD_HAS_*` 开关，默认 1，缺该硬件的板在自己 `BoardConfig.h` 里**先**定义 0（`#ifndef` 兜底，不覆盖板级定义）。没能力时的行为统一为“命令保留 + 回 `SPLC_CAP_MSG_UNAVAILABLE` 提示”，禁止编译期整条删命令、禁止静默失败。
   - **公共区跨板可用（强制）**：`sPlcPort/` 根目录的 `.c/.h` 里**不得出现裸外设句柄名**（`hadc1`/`hdac`/`huart*`/`htim*`/`hrtc`/`hspi*`/`hi2c*`/`hiwdg` 等），一律经 `sPlcBoardCap.h` 的 `CONFIG_BOARD_*_HANDLE`（`DAC`/`ADC`/`RTC`/`TEC_TIM`，默认 CubeMX 常规名，板级可覆盖）或 `CONFIG_*_HANDLE` presence 宏间接引用；公共层需要读板级状态时优先调用模块访问函数（如 HMI 波特率用 `hmiUartGetBaud()`），不得直接读 `huart1.Init.BaudRate`。板级专属外设（片内 DAC、TEC PWM 等）**必须**留在板型目录，搬公共区之前先证明“换一块板不改这个文件也能编能跑”。此条由机检第 14 项“公共区跨板可用”机械判定（唯一例外 `sPlcBoardCap.h` 本身，它就是映射表）。已知残留、暂不处理（2026-12-03 登记）：`sPlcCliPort.c` 里 `dac.h` 的包含门是 `PHY_DAC || TEC_DAC8`，收窄到 `PHY_DAC` 才完全对齐能力，详见 `MCU_Application/Doc/工程质量门检查清单.md` 第 6.1 节；改动公共区时按该节口径复核，不要当成新问题重复登记。
   - 端口驱动按职责分文件、全部板级无关并放在 `sPlcPort/` 根：`sPlcFanCtrl.c`（FG 测速与占空比）、`sPlcDeviceCfg.c`（设备配置与功率校准表 EPROM 存取）、`sPlcPortInit.c`（毫秒延时、NVIC 优先级收口、端口驱动初始化）、`sPlcCliPort.c`（硬件命令 + 硬件信息行）、`sPlcIoIn.c`/`sPlcIoOut.c`/`sPlcLaser.c`/`sPlcTimer.c`/`sPlcTerm.c`/`sPlcDiskPort.c`。新增/搬迁代码先判断能否只用 `CONFIG_*` 宏表达板级差异，能写成公共实现就不许留在板型目录；反之若差异在“外设句柄/通道/位宽”（如 DAC），一律留板型目录。历史公共文件 `sPlcPort/sPlcMisc.c` 仅为冻结板工程保留，**禁止**再用于本板，也不要删除。
   - CLI 全局配置集中在 `config/<board>/CliConfig.h`（当前为 `config/G5_TRI_A1_20260915/CliConfig.h`），经 `FreeRTOSConfig.h` 的 USER CODE 区 `#include` 引入，不得散落在库文件或 `FreeRTOSConfig.h` 内直接定义。
- **17.3 移植恢复（强制）**：移植到其他 board 或 MCU（含新建板级工程、更换芯片/串口/定时器）时，必须恢复**完整且可工作**的 CLI 功能，不得因换平台而丢弃或仅留空壳：
   - 重新实现板级串口接收（中断 + 字符队列）、控制台任务与命令注册，保证 cliTask 能被调度（任务须有 FreeRTOS 阻塞点，避免高优先级任务饥饿）；
   - 恢复运行时间统计时钟与 trace 等条件命令所需的 port 接入；平台不具备 Percepio 时按现状明确提示，不得假装录制；
   - 产品级命令（EPROM 清空、RTC、BKRAM 等）沿用 `sPlcPort/sPlcCli.c`，只按新平台底层接口恢复其调用的产品 API；板级硬件命令（DAC、LED 等）在 `sPlcCliPort.c` 重新对接并挂到 `CliPortRegisterBoardCommands()`，语义保持一致；通用命令默认已在公共层，不必逐板重写。
- **17.4 命令基线**：移植后至少应具备 `help`、`tasklist`、`echo-parameters`、`echo-3-parameters`、`system_info`、`query-heap`、`run-time-stats`、`trace`，以及 `led_ctrl`、`eprom_clear`、`eprom_test`、`dac_set`、`rtc_get`、`rtc_set`、`bkram_clear`、`rtc_reset`、`watchdog` 和磁盘 `dir`、`cd`、`pwd`、`type`、`copy`、`del`、`ren`、`mkdir`、`rmdir`、`disk`。命令基线分两层（2026-12-08 所有者确认）：上列 27 项为移植必备最小集；此外 `delay_test`、`boot_update`、`hmi_baud`、`mon`、`pid`、`tec`、`pwr`、`cal`（含 `fan`/`therm`/`pwr`/`factory` 子命令）、`rec_*`、`reg_*` 属第 6/17/18/22/23/24 章声明的正式能力，移植不得遗漏；验收以 `audit_rules.ps1` CLI 项与 `help` 实际输出为准。机检基线数组（29 条）＝上述 27 项 + `reset_mcu`、`delay_test`，是本条必备最小集的超集，两者须单源同步；新增命令不得减少既有命令。
- **17.5 U 盘并发与介质口径（强制）**：
   - 病历导出整段持有 `sPlcUsbLock`，CLI 磁盘命令每次执行前取同一把锁；流式 `dir`/`type` 跨多次回调保持锁、命令结束释放。禁止导出与磁盘命令同时改写同一卷。
   - 导出前必须校验介质：MSC 单元在位、共享卷挂载成功、剩余空间可容纳全部病历；校验过程按 `病历列表页UI规格.md` 4.5 纳入导出进度条。
   - 导出采用“临时文件写完后改名”的原子提交，失败只清理临时文件，不得把半成品留在正式文件名上；导出不得清空机内病历。下次导出挂载成功后必须先恢复上次断电遗留的 `.bak`（正式文件缺失时），不得让旧数据因断电改名窗口丢失。
   - U 盘拔插/换盘时由 `fatfs.c` 失效挂载缓存，下一次挂载强制重新枚举；任何命令不得因缓存命中而继续使用已拔出的卷。
- **17.6 验证口径**：按第 12 章完成 AC5 完整 Rebuild（0 Error、自编代码零警告、出 hex）；实际收发、热拔插、进度显示与命令副作用按第 0 章 0.4 由所有者上板实测，AI 仅可称编译级验证。
- **17.7 破坏性写命令的固件门控（强制）**：所有会改写病历区、NVRAM 保持区、整片 EPROM 或引导区的 CLI 命令（`rec_del_pat`、`rec_del_rec`、`rec_demo`、`reg_set`、`reg_bit_set`、`hmi_baud`、`watchdog`、`eprom_clear`、`eprom_test`、`bkram_clear`、`cal fan`（`run`/`clear` 写 EPROM 配置区）、`cal therm`（`laser` 分支开激光、`clear` 写 EPROM 配置区）、`cal pwr`（`save` 写 EPROM 配置区）、`cal factory`（`clear` 写 EPROM 配置区，主流程含两次激光）、`boot_update` 的 `backup/update/restore` 三种写模式）执行前**必须**调用固件守卫：病历/寄存器类调用 `treatmentHmiDebugWriteBlock()`，引导区类调用 `treatmentHmiBootUpdateBlock()`。拒绝清单只有两类：①当前页为 READY（可出光）、核对页（`REVIEW_TREATMENT_NEW/USER`）、放弃页（`DISCARD_TREATMENT`）、删除确认页（`DELETE_PATIENT`/`DELETE_RECORD`）；②USB 导入导出流程在途或位于 USB 操作页（`OPERATOR_USB`/`_SAVE`/`_LOAD`）。**诊断三屏（`DIAGNOSIS` 32、`DIAGNOSIS_RAW` 33、`DIAGNOSIS_CALI` 34）必须放行**：它是 boot 更新的 HMI 唯一入口，不得因加严门控使其按键永久失效。病历/寄存器类的放行集合 = 拒绝清单之外的全部页面（待机页、选项页、信息页、方案页、病历列表/记录/编辑页、诊断三屏等；本句仅描述 `treatmentHmiDebugWriteBlock()` 单层判定，开光类命令另受第 24 章第 5 条页面白名单约束，最终放行＝两层交集，纯病历/寄存器写命令只过本层）；引导区类的放行集合更窄，仅待机五页（9–13）、选项页（27）与诊断三屏（32–34），并**追加工程模式要求**（`R_ENGINEER_MODE`），防止现场误触擦除。守卫属产品级能力，按第 17 章第 3 条随移植恢复，不得以“文档已写明”替代固件门控。
- **17.8 引导区维护的单一实现（强制）**：擦除/写入 bootloader 只允许经 `sPlcPort/sPlcBoot.c` 的 `sPlcBootValidateImage / sPlcBootBackupCurrent / sPlcBootProgramImage`，CLI `boot_update` 与诊断页 `updateBootloadReq/confirmBootloadUpdate` 必须共用该实现，禁止再出现第二套擦写循环。固定顺序为“校验镜像 → 备份当前引导区到 U 盘并回读校验 → 擦写 → 回读整片 CRC 复核 → 失败按备份回滚”，备份失败不得进入擦写。诊断页交互流程不得改动：REQ → 人工 YES/NO 确认 → 执行；回滚成功或校验失败一律不得 `REBOOT()`，只有整片 CRC 复核通过才允许重启。诊断三屏（32/33/34）为 boot 更新的 HMI 入口，门控必须对其放行（含工程模式要求），不得以“仅待机页可写”之名把入口收窄到待机页。
- **17.9 独立看门狗（强制）**：
   - **实现位置与不依赖 CubeMX**：IWDG 由 `sPlcPort/sPlcWatchdog.c` 以寄存器级方式自管理（直接写 `IWDG->KR/PR/RLR/SR`），**禁止**依赖 STM32CubeMX 的 `.ioc`/`MX_IWDG_Init`，也**禁止**为此打开 `HAL_IWDG_MODULE_ENABLED`；重新生成 CubeMX 代码不得导致看门狗能力丢失或被改回固定配置。
   - **软件可配置**：是否启用由 DM 区 `DM_WATCHDOG_ENABLE`（`DM_START+17`，0=下次上电不启动 / 1=启动）决定，板级默认值取 `CONFIG_WATCHDOG_DEFAULT_ENABLE`（当前 0，即默认不启动，须 `watchdog on confirm` 显式开启）；窗口由 `CONFIG_WATCHDOG_PRESCALER`/`CONFIG_WATCHDOG_RELOAD` 决定（当前 /64 + 4000 ≈ 8s 标称）。CLI `watchdog status` 只读展示 `cfg/running/timeout/pr/reload/feeds/lastreset`，`watchdog on|off confirm` 写配置并落盘、纳入第 17 章第 7 条写门控。
   - **语义必须写清**：IWDG 启动后只能靠复位停止；“off” 只表示下次上电不启动，本次运行继续计数；`on` 允许当轮立即启动。CLI 输出与文档不得暗示可软件停狗。
   - **喂狗点固定**：仅 `mainAppTask` 主循环每轮喂一次（`MainApp.c`），用于反映主业务是否在推进；**禁止**把喂狗放进独立“健康任务”或空闲钩子来掩盖主循环停摆，**禁止**靠加大窗口掩盖长操作。
   - **长操作必须分块补喂**：引导区擦除按“一次一个擦除单元”推进并在每个单元前调用 `FLASH_If_EraseHook`（`flash_if.c` 提供 `__weak` 空实现，`sPlcBoot.c` 提供强符号喂狗）；镜像校验、备份写盘、Flash 分块写入均在每块补喂。新增任何可能阻塞超过一个窗口的循环，必须同样在循环内补喂。
   - **复位原因可查**：上电最早时刻捕获 `RCC_FLAG_IWDGRST` 并清标志，经 CLI `watchdog status` 的 `lastreset` 呈现；不得在捕获前清 RCC 复位标志。
   - **调试豁免**：允许置 DBGMCU 的 IWDG 冻结位，使内核被调试器停机时不计数。

## 第 18 章 串口调试终端升级为 VT100/ANSI 兼容（强制）

- **18.1 目标与定位**：调试串口终端从纯文本升级为 **VT100/ANSI 兼容终端**，支持彩色字符、光标控制、清屏与定位；FreeRTOS+CLI 的提示符、回显、命令输出与全部日志统一经该终端交互。MCU 侧只负责**生成**标准 ANSI 转义序列，序列解释由主机端终端程序完成，**不在 MCU 内实现带屏幕缓冲的终端模拟器**。
- **18.2 编码合规**：所有转义序列以 ESC（`0x1B`）引导、其余字节为 7 位 ASCII，符合第 1 章，禁止输出非 ASCII 字节。颜色用 SGR（`ESC[...m`）；每次着色后必须用复位序列（`ESC[0m`）恢复默认属性，避免颜色串到后续输出。
- **18.3 开源库选型（强制）**：
   - 彩色日志复用已集成的开源库 **EasyLogger（armink/EasyLogger，MIT）**，使能 `ELOG_COLOR_ENABLE`，按日志级别（assert/error/warn/info/debug/verbose）输出 ANSI 颜色；不改动其官方源码，配置走板级配置。
   - 新增一个**轻量 VT100/ANSI 终端抽象层**（薄封装 SGR 颜色、光标移动、清屏、定位等公共序列，无屏幕缓冲、无动态内存）作为统一终端接口；禁止引入 FabGL、SwiftTerm 等带显示/屏幕缓冲的重型终端库。
- **18.4 目录与改动边界**：
   - 第三方库（EasyLogger、FreeRTOS_CLI）保持官方原样；
   - 终端抽象层的 board 无关部分放 `lib`（终端序列头），板级输出 port 放 `sPlcPort/<board>/`（当前 G5 为 USART3）；
   - 终端与颜色的全局配置集中在 `config/<board>/`（`CliConfig.h` 或专用终端配置头），经 `FreeRTOSConfig.h` USER CODE 区引入，不散落库文件。
- **18.5 统一输出通道**：printf（libdbg.c 的 fputc）、EasyLogger（elog_port_output）与 CLI 输出统一走调试串口 `CONFIG_DEBUG_UART`（当前 USART3）；多任务输出须串行化，避免字符交错；输出实现不得在中断中阻塞。
- **18.6 主机端要求（强制）**：连接工具必须使用支持 VT100/ANSI 的终端（如 PuTTY、Tera Term、MobaXterm、minicom、picocom、VSCode 终端），按 115200 8N1 配置；不支持 ANSI 的工具（如 Arduino Serial Monitor）会显示裸序列，不在兼容范围。
- **18.7 移植恢复（强制）**：移植到其他 board 或 MCU 时，按第 17 章一并恢复 VT100 终端与彩色能力，重新对接串口输出 port 与配置，颜色语义保持一致；仅当容量门（第 12 章）不满足时才允许置 `TERM_VT100_ENABLE=0` 做 DUMB 纯文本降级，默认目标为 VT100 彩色，且降级不得删除 CLI 功能。
- **18.8 验证口径**：按第 12 章 AC5 完整 Rebuild 0 Error、自编代码零警告、出 hex；颜色、光标定位与实际显示属终端视觉行为，按第 0 章 0.4 由所有者在兼容终端上实测，AI 仅可称编译级验证。
- **18.9 长时命令的协作式中断（强制）**：CLI 命令是同步函数，**只能协作式取消**，不做抢占/恢复现场。
   - 统一入口 `cli_console.h` 的 `CliAbortCheck()`/`CliKeyPoll()`/`CliAbortClear()`/`CliAbortRequested()`；轮询取字符走 `cliPort.h` 的 `CliPortRxPending()`/`CliPortReadChar()`（返回 `int`，**禁止用 `BaseType_t` 命名**，避免与 portmacro 的 typedef 冲突）。
   - 语义：`Ctrl+C`(0x03)、`Ctrl+X`(0x18)、`Ctrl+Z`(0x1A) 均置中断标志；长循环每轮必须调 `CliAbortCheck()`，否则中断无效；每条命令执行前 `CliAbortClear()` 复位。
   - **破坏性路径不得设取消点**：写 Flash/EPROM 的命令（`boot_update`、`eprom_*`）中途不可取消，只能在命令边界响应。
- **18.10 常驻监控与指令自测（强制）**：
   - `mon [period_ms]`（100..5000，默认 500）为 btop 式定点重绘监控：行数恒定、逐行清行、不滚屏，`q`/Ctrl-C/X/Z 退出；采集 `uxTaskGetSystemState` 显示任务栈水位（重名任务先由板级 `usbHostTaskTag()` 按 TCB 标成 `USBH_HS`/`USBH_FS`，其余重名条目追加 `#n` 后缀，仅作显示区分），带温控专段（target/actual/err、TEC out 与占比、NN-PID K/w/eta、deadband、各路温度、风扇转速与占空比）与**电流段**（`CURRENT`：LD0/LD1/TEC 驱动电流给出 ISMON 原始码与按 16.667 A/V、3.3 V/4095 折算的安培值——三路检流电阻均为 3 mΩ，2026-12-06 原理图核对；`LPD`/`FPD` 只给原始码，无标定前禁止臆造安培数）。打印浮点一律整数化（`prv_milli`/`prv_fmtTenths`），**禁止 `%f`**。
   - `mon` 必须同时给出 **sPLC 扫描周期**（`SPLC` 段：last/min/max/avg 耗时、扫描间隔、load、超 1 ms 次数）与 **CPU 占用率**（`CPU` 段）。扫描耗时用 DWT `CYCCNT` 在 `sPlcProcessStart/End` 首尾取差值（`sPlc/sPlc.c` 的 `sPlcScanStat*`，前 32 次扫描暖机不计入）；CPU 占用率用 FreeRTOS 运行时间统计（`configGENERATE_RUN_TIME_STATS`，计数源 TIM2 20 kHz）算 `1 - ΔIDLE/ΔTOTAL`。进入 `mon` 时清一次扫描统计窗口，最值只反映本次观察；两段都只读，不得引入写寄存器或新中断。
   - 长命令（`mon`/`pid`/测试类）退出前必须调 `CliPortDiscardInput()` 清空 CLI 接收队列，否则退出键与 type-ahead 残留会被控制台当作命令行重放，回到提示符后凭空报 `Command not recognised`。
   - `pid` 为温控在线调参命令（`target`/`gain`/`weight`/`reset`/`log`），**只改 RAM 不改 EPROM**；改增益类子命令必须带 `CONFIRM`；`pid log <s>` 输出 250 ms CSV 且在每拍调用 `CliAbortCheck()`。
   - `pwr [ch 0..7] [power_0.1W]` 为功率标定只读诊断：无参打印 CH0/CH1/CH2，带 `ch` 打印该通道 20 点表与 8 个代表点反查，带 `power` 打印单点码值（如 `pwr 0 125` = CH0 12.5 W）；只读 RAM，不写 EPROM、不动 DAC，无需 `CONFIRM`；`ch` 为逻辑通道号 0..7，不是位掩码。
   - `cal pwr` 为向导式人工功率标定（会开光 + 写 EPROM，属第 24 章第 13 条授权链）：`ch <0|1>` 选通道并清暂存、`point <1..20> CONFIRM` 测单点、`guide CONFIRM` 一次开光跑完剩余点（从小到大升码，100% 后关光）、`show` 看暂存表与有效性、`save CONFIRM` 才落盘、`abort`/`clear` 关光丢数据；输入功率**不设时间限制**，开光前必须红字警示；急停 `R_ESTOP` 由开光入口与 250 ms 复查共同关断（任一触发即 `laserThermalLaserOff()`）。逐点交互的进度条/步骤名用 `term_color_set`/`term_reset` 着色，禁止写 SGR 字面量，7 位 ASCII。
    - `cal` 为标定家族入口（2026-12-06 增并收紧，二级子命令归口，旧名已移除）：`cal` 无参打印家族帮助；`cal fan ...`/`cal therm ...`/`cal pwr ...`/`cal factory ...` 分别转发给风扇/热管理/功率/一键出厂标定四个原解析器。转发方式是把 `cal <sub> <rest>` 重排成 `<name> <rest>` 再调原解析器（`FreeRTOS_CLIGetParameter` 只跳过第一个词，token 序号因此不变），重排缓冲上限 96 字符，超长直接拒绝不得截断执行。首参不是 `fan`/`therm`/`pwr`/`factory` 时一律报 `cal: unknown sub-command, one of fan|therm|pwr|factory`，**不再**直通；`CONFIRM`/`print`/`clear CONFIRM`/`abort`/`<dac> <sec> CONFIRM` 这些旧直通写法已全部改走 `cal factory`，独立的 `fan_cal`/`therm_cal`/`pwr_cal` 三条命令已从命令表删除（敲旧名报 `Command not recognised`）；`cal pwr point/guide` 与 `cal therm laser/tune` 仍只在人工 `CONFIRM` 后开光，安全门与单独命令完全同一套。
   - `splc_test` 为 sPLC 指令功能自测：暂存区只用 `TMP_START+16 .. TMP_START+47`（`TMP+0..15` 已被 `TNTUC/TNTLC` 内部占用，禁止使用；`CONFIG_TMP_SIZE` 已由 32 扩到 48），位指令线圈用最后 1 字 `(TMP+47)*16` 段与 Y/SPCOIL 隔离；涉及真实 T/TD/ENA 区的 `timer` 组与 `all` 必须 `CONFIRM`，测前存原值、测后恢复；`cnt` 组只动最后一组计数器槽位（`CONFIG_CNT_COUNT-1`）并同样测前存后恢复。已知语义缺陷的用例登记为 XFAIL（计入 skip，不计 fail），不得静默删测。当前组：`move bit incdec arith16 arith32 array conv divmod cmp sel shift wtlogic cnt bmov ind q12 timer all`。
   - **新增指令的三件套（强制）**：新增任何 sPLC 指令必须同时给出 ① `sPlc/sPlcFun.c` 实现（与既有 `ADD16`/`MULT16` 同风格，参数顺序 `(Sa,Sb,D)`、单操作数 `(Sa,D)`）② `sPlc/sPlc.h` 原型与中文语义注释 ③ `sPlc/sPlcInstrTest.c` 对应用例组；缺一项不得提交。
   - **运算类错误与计数器区（强制）**：除法/取模的除零与 `INT_MIN/-1` 溢出，结果置 0 或饱和到最大值并累加 `SPREG_MATH_ERR`（`SPREG_START+114`，不复用既有槽位，只增不清）；`CNT16` 的计数器区在 `CNT_START`（`TMP_END` 之后，非保持、不进 EPROM），完成位用 `CNT_DONE_BIT(i)` 落在 `CNT_START` 的位空间，可直接被 `LD/SSET/RRES` 消费。
   - **间接寻址与 Q12 定标（强制）**：`LDIND/STIND/LDIDX/STIDX` 越界（目标地址 ≥ `CONFIG_NVRAM_SIZE`，或负索引）一律跳过本次读写、保持目标原值并累加 `SPREG_ADDR_ERR`（`SPREG_START+115`），禁止 `while(1)` 停扫描；定点换算唯一口径为 Q12，只准走 `TOQ12/FROMQ12/Q12MUL/Q12DIV`，舍入统一四舍五入（半数远离零），乘除必须用 32/64 位中间量并饱和，禁止手写 `×4096`/`>>12`。
- **18.11 `help` 输出的字段分色（强制）**：`help` 打印全部命令帮助串时，必须用不同颜色区分字段——首行**命令名绿色**（`TERM_COLOR_GREEN`，`ESC[32m`）、同一行**参数摘要（含冒号）黄色**（`TERM_COLOR_YELLOW`，`ESC[33m`）、**说明正文白色**（`TERM_COLOR_WHITE`，`ESC[37m`），每块末尾 `term_reset()` 复位且复位码不得独占一行（先发正文与复位、再发尾部换行），避免满屏单色难以辨认。
   - 以空格开头的块（说明正文，或长帮助串被 `TERM_PRINTF_BUF_SIZE` 截断后的续块）同样按说明正文着白色，防止跨块掉色。
   - 着色只在**自研控制台层** `lib/cli/cli_console.c` 的输出路径实现（按 `"\r\n<cmd> [参数]:\r\n <说明>"` 这一帮助串既有格式解析），**不得**在官方 `lib/cli/FreeRTOS_CLI.c` 内加入着色/自研结构（见第 17 章第 2 条）。
   - 只用 `term.h` 的颜色 API/宏（`term_color_set`/`term_reset`），禁止直接写 `\033[..m` 字面量；DUMB 模式（`TERM_VT100_ENABLE=0` 或 `TERM_COLOR_ENABLE=0`）必须自动退化为无色纯文本，不得报错或输出裸序列。
   - 帮助串本身仍需保持 7 位 ASCII 与现有格式（首行命令名 + 方括号参数 + 冒号，说明行以空格开头），不得为美化而在帮助串里塞入转义序列或非 ASCII 字符。

## 第 19 章 发布版本与 Git Tag（强制）

- **19.1 分离发布原则**：APP 与 Bootloader 独立发布，不再为新发布使用 `APP-..._BOOTLOADER-...` 联合 tag。
   - APP 发布 tag：`app/v<APP_VERSION>`，如 `app/v4.1a0b2`；APP 版本字符串允许字母、数字、点、下划线、连字符。
   - Bootloader 发布 tag：`boot/v<主>.<次>`，如 `boot/v2.4`；主、次各只允许一位数字。
   - APP 与 Bootloader 同时发布时，在同一个提交上分别打两个 tag，并在发布记录中写明组合；禁止把 Bootloader 版本重新写进 APP tag。
   - 历史 `APP-..._BOOTLOADER-...` 联合 tag 只作为历史坐标保留，不作为新发布模板。
   - 首发起点（2026-12-08 所有者确认）：APP 自 `APP-4.1a0b0` 版本序列接续、Bootloader 自 `2.4` 接续；首个 `app/v*`、`boot/v*` 的具体版本号由所有者发布时按本章第 5 条确定，不得复用已存在的同名 tag。
- **19.2 唯一版本源**：
   - `SW_VERSION` 必须引用 `FW_RELEASE_APP_VER`，不得在 `myConfig.h` 或其他源码中手工写发布版本号；未取得精确 `app/v*` tag 时该值为 `dev`。
   - Bootloader 的 `BootLoadMainVer`/`BootLoadMinorVer` 必须引用生成的 `FW_RELEASE_BOOT_MAJOR`/`FW_RELEASE_BOOT_MINOR`，不得手工写字符。
   - `FW_VERSION_GIT`（构建号-g短哈希[-dirty]）只表示构建身份，不能替代发布版本。
- **19.3 发布门禁（强制）**：
   - 发布构建的 HEAD 必须存在且只存在一个目标 tag：APP 匹配 `app/v*`，Bootloader 匹配 `boot/v*`；工作区必须干净。
   - 生成头必须满足 `FW_RELEASE_APP_EXACT=1` 或 `FW_RELEASE_BOOT_EXACT=1`，且 `FW_GIT_DIRTY=0`；版本必须与 tag 名一致。
   - 发布构建必须通过 `python MCU_Application/config/gen_version.py --target app|boot --release` 或设置环境变量 `FW_RELEASE_BUILD=1` 后构建；缺少精确 tag 时脚本退出码为 2，构建不得继续产出发布包。
   - 未打 tag、tag 不在 HEAD、工作区脏或存在多个匹配 tag 的构建只能标为 `dev`，不得作为正式固件发布、不得放入发布目录。
- **19.4 构建顺序（强制）**：先提交代码，再在发布提交上打 annotated tag，然后完整 Rebuild，最后烧录验证并按本章第 9 条归档发布证据。先构建后打 tag 的产物无效，必须重新构建。**补救路径（2026-12-08 所有者确认）**：tag 后构建若不达第 12 章门，不得移动或删除该 tag，须以 `git revert`/修复提交推进 HEAD 并按第 19 章第 5 条提升版本号重新打 tag；失败 tag 在发布记录中标注作废。
- **19.5 Tag 不可变**：发布 tag 不得移动、删除、重打或强推；同一版本 tag 已存在时必须提升版本号，不得用同名 tag 覆盖。本地打 tag 后是否推送由仓库所有者决定，AI 不擅自推送。**历史 tag 只读（2026-12-08 所有者确认）**：现有 39 个历史 tag（含 4 个 `APP-..._BOOTLOADER-...` 联合 tag、`frozen/run_treatment` 与 `3.1a*`、`AK22-*`、`Debug-V*`、`Release-V*`、`APP_5.0*` 等 34 个其他历史坐标）只作历史坐标，不删除、不改名、不合并。
- **19.6 Bootloader 版本容量**：固定地址 `BOOTLOAD_MAIN_ADDRESS`/`BOOTLOAD_MINOR_ADDRESS` 各只有 1 字节，只支持一位主/次版本；`2.10` 这类多位次版本号必须先改固定元数据布局，不能只改 tag。现场设备通常只升级 APP，APP 发布不得无故要求升级 Bootloader；如 APP 有最低 Bootloader 版本要求，应在发布记录中声明并在启动时校验实际读回版本。
- **19.7 构建钩子**：
   - APP：`python ..\..\config\gen_version.py --target app`
   - Bootloader：`python ..\..\..\MCU_Application\config\gen_version.py --target boot`
   - `.uvprojx` 内仍只允许仓库相对路径；构建日志必须出现 `gen_version: target=... app_tag=... app_exact=... boot_tag=... boot_exact=...` 行，便于核对发布身份。
- **19.8 无 Git / 无 tag 兜底**：无 Git、浅克隆或无匹配 tag 时，日常开发构建仍可继续，APP 显示 `dev`、Bootloader 版本沿用最近 `boot/v*` 或默认 `2.4`；但发布门禁必须失败，不得把兜底值当作正式发布版本。
- **19.9 发布证据归档落点（2026-12-08 所有者确认）**：发布证据归档到仓库 `release/<tag>/` 的清单文件（如 `release/app/v4.1a0b1/manifest.md`），记录 hex/map/构建日志的文件名与哈希、构建参数、证据存放位置；hex/map/日志二进制不入库（`.gitignore` 忽略），清单文件随发布提交入库。`release/<tag>/` 只允许清单类文本文件。

# 第四部分：时基、温控与标定（领域规则，第 20–24 章）

- **19.10 测试 tag 与发布 tag 的区分（2026-12-11 所有者确认）**：只有确定要批量部署的版本才允许使用 `app/`、`boot/` 前缀的发布 tag；仅为验证发布机制、构建钩子或归档流程而打的 tag，一律用 `test/` 前缀（如 `test/app/v4.1a0b3`）或加 `-dryrun` 后缀，不进入版本序列、不要求 `release/<tag>/` 清单、不得作为 19.3 发布门禁的依据，也不得据此宣称某版本已发布。**既有两个新格式 tag 经所有者确认为正式发布版本且已批量部署**：`app/v4.1a0b2`（`3c9f1097`）与 `boot/v2.4`（`c8c14194`），按 19.5 不得移动、删除或重打；其 `release/<tag>/manifest.md` 按 19.9 事后补录，补录件须在文件内注明补录日期与“tag 与二进制未改动”，补录前的状态记为“已发布、归档欠账”，不得因缺清单否定其已部署事实。今后凡发布 tag，manifest 必须与 tag 同批入库，不再接受事后补录。

## 第 20 章 定时器时基（强制）

- **20.1 周期只在程序里算**：激光脉冲时基（`CONFIG_LASER_TIM`）与 sPLC 扫描时基（`CONFIG_SPLC_TIM`）的周期必须由程序按该 TIM 的实际输入时钟反算 PSC/ARR，唯一入口是 `MCU_Application/sPlcPort/sPlcTimBase.c` 的 `sPlcTimSetPeriodUs()`；`Core/Src/tim.c` 里 CubeMX 生成的 `Prescaler`/`Period` 只作初值，禁止把周期语义寄托在 `.ioc` 上。
- **20.2 周期值集中声明**：周期只写在板级 `BoardConfig.h` 的 `CONFIG_LASER_TIM_PERIOD_US`（1000）与 `CONFIG_SPLC_TIM_PERIOD_US`（1000），单位微秒；改周期只改这两个宏，不允许在业务代码里另写常数。
- **20.3 时钟自动判定**：TIM 输入时钟一律用 `sPlcTimClockHz()` 计算（按实例判断 APB1/APB2，按 `RCC->CFGR` 的 PPRE 位判定，F1/F4 规则为 APB 分频≠1 时 TIMxCLK=PCLK×2）；禁止在源码中把 84MHz/72MHz 之类的时钟写成常量参与定时计算。
- **20.4 换 TIM 只改宏**：更换定时器实例只允许改 `CONFIG_LASER_TIM(_HANDLE)`、`CONFIG_SPLC_TIM(_HANDLE)` 与中断优先级宏；中断号由 `sPlcTimIrqN()` 按实例反查，NVIC 优先级/使能由程序设置，不得在新位置补硬编码 `TIMx_IRQn`。该 TIM 的中断向量入口必须调用 `HAL_TIM_IRQHandler()`，`HAL_TIM_PeriodElapsedCallback()` 内仍按实例宏分发。
- **20.5 节拍判据写法**：1ms 中断派生的 10/100/200/250/500/1000/60000ms 节拍，必须先自增计数器再与周期做 `>=` 比较并清零；禁止 `if(Counter > N)` 之后再自增（会多跑 1~2 个节拍，10ms 实际约 12ms）。
- **20.6 范围内循环闭区间**：`TD_*_START`/`TD_*_END` 为闭区间（`END = START + SIZE - 1`），遍历必须 `i <= END`；禁止混用 `< END` 造成最后一个寄存器不计数。
- **20.7 可核对**：`system_info` 命令必须能回读实际周期（`T-BASE` 行）与各 TIM 的时钟/PSC/ARR/频率（`CLK`/`TIM` 行），并在第 2 段打印中断表（名称/中断号/优先级/NVIC 使能位）；`irq_info` 必须能回读两个业务定时器的中断号与优先级。**`system_info` 第 2 段与 `irq_info` 必须由同一个拼接函数（`prvIrqInfoDump()`）产出，禁止两处各写一套**，否则改一处必漏一处。上板验收以这两条命令的输出为准，不以代码注释为准。
- **20.8 禁止事项**：不得在定时器 ISR 内做浮点运算、动态内存、阻塞调用或长打印；1ms ISR 的既有寄存器计数循环保持无分支外扩。
- **20.9 激光起振/停表清挂起（强制）**：`STLAR()` 启动前与 `EDLAR()` 停表后都必须清更新标志与 NVIC 挂起位（`prvLaserTimerClearPending()`），激光 ISR 首行必须判 `TIM_CR1.CEN` 已使能后才执行；缺任一处会出现“首个脉冲短 1mS”（起振多进一次中断）与“松开脚踏后迟到中断把激光重新点亮”（CW 模式 `TCounter==0` 重新 `laserStart()`）。CW 模式的 `LaserTimer_TCounter` 自增必须有上限保护，禁止 int16 有符号溢出。
- **20.10 风扇 PWM/测速定时器（强制）**：风扇 PWM 与 FG 测速共用一个 TIM，时基、通道、引脚、NVIC 全部由 `MCU_Application/sPlcPort/sPlcFanTim.c` 在运行时配置，`main.c` 不得调用 `MX_TIM3_Init()`，`.ioc` 里的 PSC/ARR 只作历史初值。PWM 周期只由 `BoardConfig.h` 的 `CONFIG_FAN0_PWM_PERIOD_US` 声明，4 线风扇取 **40us（25kHz，规范 21–28kHz）**，禁止按 2/3 线风扇思路降到百 Hz；占空比一律用百分比 API `sPlcFanSetDutyPercent()`，由它按 `ARR+1` 换算 CCR，禁止把 0–100 直接当 CCR 写（ARR 一变占空比就错）。换 TIM 只改 `CONFIG_FAN0_TIM`、`CONFIG_FAN0_TIM_ISR`（向量入口名）、通道与引脚宏，中断号由 `sPlcTimIrqN()` 反查。**转速闭环范围必须优先用实测标定值**：`cal fan run confirm` 先 0% 停稳（`CONFIG_FAN0_CAL_STOP_MS`，风扇惯性滑行可达数秒，读到 <`CONFIG_FAN0_CAL_RPM_START` 才继续），再从 `CONFIG_FAN0_CAL_DUTY_STEP` 扫描到 100%；每档等 `CONFIG_FAN0_CAL_STEP_MS` 后用 **`sPlcFanTachRpmWindow()` 的新鲜窗口**（`CONFIG_FAN0_CAL_WINDOW_MS`，只统计本档设定后新增的 FG 脉冲）测速，**禁止用 `getFanRpm()`**——它返回上一个 500ms 窗口的累计值，切换占空比后读到的是上一档拖尾，会把 90% 的转速错配到 10% 档。取“首个达到 `CONFIG_FAN0_CAL_RPM_START` 的占空比”为启动点、`+CONFIG_FAN0_CAL_DUTY_MARGIN` 为闭环下限（该档从停转重新起转复测，读不到就每次 +5% 重试）、100% 实测 RPM 为上限，写入 EPROM 配置区 `deviceConfig.fan0*` 并刷新 CRC；闭环按 `DEVICE_CFG_FAN_CAL_MAGIC` 判有效性，未标定才回退 `CONFIG_FAN0_RPM_MIN/MAX`。**0% 档必须用 CCR=0 且保持通道开启（`SET_FAN0_TIM_PWM(0)` + `SET_FAN0_ON`），禁止 `SET_FAN0_OFF`**：实测 `HAL_TIM_PWM_Stop` 后引脚回无效电平，4 线风扇的 PWM 输入被拉到高电平，风扇反而跑满速（0% 档读到 4110 RPM），既测不出停转、也不满足“0% = 停/最低”。扫描期间必须 `sPlcFanCalBusySet(1)` 独占 FAN0（温控环只采样测速、不改占空比），结束必须复位该标志并停在下限；`cal fan` 的 `run`/`clear` 是写命令，须过 `treatmentHmiDebugWriteBlock()` 门控并带 `confirm`。
- **20.11 激光/SPLC 时基自持（强制）**：激光时基 `sPlcPort/sPlcLaserTim.c::sPlcLaserTimInit()`、SPLC 扫描时基 `sPlcPort/sPlcScanTim.c::sPlcScanTimInit()` 都必须在程序里完成“开时钟 + 按实际时钟反算 1ms + 设 NVIC 优先级并使能”，并在 `main.c` 进入 FreeRTOS 调度前调用；`main.c` 不得调用 `MX_TIM7_Init()`/`MX_TIM14_Init()`，`tim.c` 的 TIM7/TIM14 MSP 与 `stm32f4xx_it.c` 的 `TIM7_IRQHandler`/`TIM8_TRG_COM_TIM14_IRQHandler` 不得作为生效路径（向量由模块用 `CONFIG_LASER_TIM_ISR`/`CONFIG_SPLC_TIM_ISR` 宏定义，重复定义会直接编译报错）。TIM7/TIM14/TIM3 三个业务定时器**都不在 CubeMX 里配置**，`.ioc` 里不应再有它们的 IP 条目。时钟使能统一走 `sPlcTimClockEnable()`，禁止在业务模块里另写 `__HAL_RCC_TIMx_CLK_ENABLE()` 分支。`sPlcLaser.c`/`sPlcTimer.c` 只保留起振停表、起停表与节拍派生，禁止再把时基配置放进无调用点的初始化函数（历史上的 `sPlcLaserInit()` 就是因此变成死代码、实测一直是 987Hz）。F4 上 TIM14 与 TIM8 的 TRG/COM 共用向量，当前只分发 TIM14；若将来 TIM8 要用 TRG/COM 中断，必须在 `sPlcScanTim.c` 的向量入口追加分发。
- **20.12 CubeMX 重新生成后的复核（强制）**：每次在 CubeMX 里改动并 GENERATE 之后，必须检查四件事——① `main.c` 里不得出现 `MX_TIM3_Init()`/`MX_TIM7_Init()`/`MX_TIM14_Init()` 调用（出现即注释掉，并确认 USER CODE 2 里 `sPlcLaserTimInit()`/`sPlcScanTimInit()` 仍在）；② `stm32f4xx_it.c` 里不得有 `TIM7_IRQHandler`/`TIM8_TRG_COM_TIM14_IRQHandler` 的函数**定义**（编译期报重复符号即代表重新生成又写回来了，删掉定义，`stm32f4xx_it.h` 的声明可保留）；③ `Core/` 下被重写的文件（`main.c`、`stm32f4xx_it.c`）BOM 必须与 HEAD 一致（这两个带 BOM，`tim.c`/`tim.h`/`stm32f4xx_it.h`/`gpio.c` 不带），且 `FATFS/App`、`USB_HOST/App`、`.uvprojx` 里本仓库的定制（`USBH_WfswInstall()` 单次调用、`fatfs.c` 的 FreeRTOS 头、三个 `sPlc*Tim.c` 的 `<File>` 登记）没有被冲掉——`FATFS/App`、`USB_HOST/App`、`.uvprojx` 一律 `git checkout` 还原后按需重登记；④ 撤销定时器 IP 后，`.ioc` 里仍会残留 `NVIC.TIM8_TRG_COM_TIM14_IRQn=true` 与 `PB4/PB5 = S_TIM3_CH1/CH2` 信号分配，导致 `stm32f4xx_it.c` 反复生成那个向量、`gpio.c` 反复接管风扇两脚——彻底解决要在 CubeMX 里取消该 NVIC 勾选、把 PB4/PB5 解绑；在解绑前 `gpio.c` 的这份 AF 配置可保留（`sPlcFanTimInit()` 会重新按宏配置，属幂等覆盖）。重新生成只允许作为“撤销外设配置”的手段，不允许借机改动 `sPlcPort`/`sPlc`/`MainApp` 下的自编代码。⑤ **RTOS 栈/堆尺寸与栈溢出检测会被 CubeMX 重置**：交付值(`defaultTask` 256 字、`cliTask` 1024 字、`mainAppTask` 6144 字、`configMINIMAL_STACK_SIZE` 256、`configTIMER_TASK_STACK_DEPTH` 256、`configTOTAL_HEAP_SIZE` 38912、`configCHECK_FOR_STACK_OVERFLOW` 2、`USBH_PROCESS_STACK_SIZE` 1024 字节)只写在 `sPlcPort/sPlcRtosGuard.h` 的 `RTOS_GUARD_*` 宏里; `.ioc` 已对齐同一组值, `tools/rtos_guard.ps1 -Fix` 负责把它们落回 `.ioc`/`FreeRTOSConfig.h`/`freertos.c`/`usbh_conf.h`(`build.ps1` 每次构建前自动跑, `-NoGuard` 只用于排障)。一旦生成文件被冲回 CubeMX 默认, `sPlcRtosGuard.h` 的编译期断言会直接打断构建, 不存在"静默缩栈上线"。恢复后仍须重新烧录并 `mon` 复测各任务水位(含 `USBH_HS`/`USBH_FS` 两条)与 `heap free` 最小空闲, 水位不足 2 倍余量的一律先加栈(改 `RTOS_GUARD_*` + `.ioc`)再交付。**发布场景 FIX 处置（2026-12-08 所有者确认）**：`-Fix` 若产生 FIX 行，须先提交该改动（subject 写明 `rtos_guard`）、再打 tag、再构建；tag 后仍出现 FIX 即发布无效，按第 19 章第 4 条补救路径处理。
  ⑥ **栈/堆配置唯一入口（强制）**：改栈/堆只能改 `sPlcPort/sPlcRtosGuard.h` 的 `RTOS_GUARD_*` 宏，再跑 `tools/rtos_guard.ps1 -Fix` 让它落到 `.ioc` 与三个生成文件；**禁止手改** `FreeRTOSConfig.h`/`freertos.c`/`USB_HOST/Target/usbh_conf.h`/`.ioc` 里的同类数值——手改只改生成文件、`.ioc` 不动，下次 GENERATE 必被冲回去，两份口径永久分叉。
- **20.13 关中断的两种粒度（强制）**：`__disable_irq()`/`__set_PRIMASK(1)`（PRIMASK）会把 **prio 0 的 1ms 激光时基**一起冻住，脉冲边沿随之漂移，因此只允许出现在 boot 更新/Flash 编程路径（`sPlcPort/sPlcBoot.c` 的编程窗口），且必须“保存 PRIMASK → 关 → 原序列 → 恢复原值”，禁止直接 `__set_PRIMASK(0)` 收尾（历史上的三处 `__set_PRIMASK(0);//关闭中断` 实际是开中断）。治疗/业务路径一律用 `lib/libcpu.c` 的 `sPlcIrqLockLow()/sPlcIrqUnlockLow()`（BASEPRI = `configMAX_SYSCALL_INTERRUPT_PRIORITY`(5)）：只屏蔽 prio≥5 的 HMI/USB/CLI，prio 0..4（激光/sPLC/ADC）照常抢占，HMI 串口环形缓冲、CLI 统计均走这一对。确需全屏蔽时用 `sPlcIrqLockAll()/sPlcIrqUnlockAll()`，序列时长必须实测（>2ms 的不许用，诊断页整片 FRAM 清除约数十 ms 只能用 LockLow）。任何新增 PRIMASK 段都要在提交说明里写明为什么不能降到 BASEPRI。boot 更新除页面/USB/工程师模式门控外，还必须以 `sPlcLaserIsEmitting()`（`TIMx->CR1.CEN`）为硬拦截条件，不得只信页面状态。**已定案（2026-12-03 所有者确认，不改）**：`sPlcBoot.c` 每块 8 KB 的 PRIMASK 编程窗口（约 33 ms）维持现状，不压缩块大小、不改写为分块松闸；理由是 CEN 硬拦 + 页面/USB/工程师模式三重门控已把"发射中擦写"排除，压窗口只会换来 3 倍更新时间。禁止以"缩短关中断窗口"为由改动该块长度。

## 第 21 章 软件定时器与时基位语义（强制）

- **21.1 PS 时基位是翻转位，不是单拍脉冲**：`SPCOIL_PS10MS`/`PS100MS`/`PS200MS`/`PS250MS`/`PS500MS`/`PS1000MS`/`PS1MINS` 由 `sPlcProcessStart()` 用 `FLIP()` 每 N 毫秒翻转一次（高 N / 低 N）。因此 `LDP()` 的上升沿周期是**标称值的 2 倍**：PS10MS 上升沿 20ms、PS100MS 200ms、PS500MS 1s、PS1000MS 2s、PS1MINS 2min。要按标称周期触发必须写 `LDP(x) || LDN(x)`（或 `LD` 判电平自行计时），只用 `LDP` 就是 2 倍周期。
- **21.2 现存 20ms 站点（有意保留，不得按注释当成 10ms）**：`sPlc.c` 的 SPWM 轮询、`tempCtrLoop.c` 的 TEC 软 PWM 步进、`dcHmiApp.c` 的激光时间累计，三处实际都按 20ms 运行。改动这三处的节拍等于改业务行为（SPWM/TEC 速率、发射时间口径），必须单独立项、同步规格并上板复测，禁止顺手“修正”。
- **21.3 激光时间口径（禁止随手改折算）**：`EM_LASER_TRIG_TIME` / `EM_LASER_RELEASE_TIME` 每 20ms 累加 1，所以秒数 = 计数 / 50（`updateReleaseTimeEnergy()` 与提示音间隔 `(TRIG+25)/50`）。**禁止改成 /100**（那是按 10ms/计数，会把时间翻倍），也禁止只把注释改回“10ms 计数”而不改代码；两处口径必须始终同步。
- **21.4 T10MS / T100MS 的到时误差**：TD 计数器只在 10ms / 100ms 网格点上 +1，而使能时刻相对网格有随机相位，实际到时 = `value × 10ms − φ`（φ ∈ (0,10ms]），再加 ≤1ms 的扫描延迟，故 T10MS 误差约 **−10…+1ms**、T100MS 约 **−100…+1ms**（最坏早 10/100 ms、最坏晚约 1 ms），逐周期不累积（2026-12-08 所有者确认更正，删除「只早不晚」与「+100ms」误写）。需要更准的定时必须新增 1ms 级接口或改判据，**禁止用改 value 的方式补偿**，也不得据此宣称定时器“精确到 1ms”。
- **21.5 TD_1MS 只有计数、没有输出**：1ms 定时器块没有 `T1MS()` API，也没有任何消费者，仅作为寄存器计数存在；需要 1ms 级定时须新增 `T1MS()` 类接口、补 `TD_1MS` 消费者，并按本章第 1、4 条写明到时误差，禁止把 10ms 块的 value 除以 10 冒充 1ms 定时器。
- **21.6 验证口径**：以上语义属于时基“算法层”，`system_info` 只能证明 1ms 硬节拍正确，证明不了 PS 位与折算口径；相关改动必须由所有者按“标称 vs 实测（示波器/屏上计时）”上板确认后才可宣称通过。

## 第 22 章 软件延时统一（强制）

- **22.1 唯一实现**：软件忙等延时的唯一实现是 `MCU_Application/lib/libcpu.c` 的 `softDelayUs()` / `softDelayMs()`。禁止新增 `Delay_ms`、`delay_us` 之类的私有实现，禁止用 `for(...);`、`while(cnt--);` 空循环凑时间，禁止在业务代码里用 `HAL_Delay()`。
- **22.2 跨系列适配（算法不含型号）**：实现只用两样内核通用资源——DWT 的 `CYCCNT`（每个 HCLK 周期 +1）与 CMSIS 的 `SystemCoreClock`（等于 HCLK，退路是 `HAL_RCC_GetHCLKFreq()`）。换 STM32 系列只需在 `libCpu.h` 的系列探测段补一条对应 `stm32xxxx_hal.h` 包含，延时算法本身不需要改；禁止把 84MHz/168MHz 之类的主频写成常量参与延时计算，禁止按固定空循环次数标定。
- **22.3 无 DWT 自动降级**：Cortex-M0/M0+ 或调试单元不可用时自动降级为按 HCLK 折算的 NOP 循环，原则是“宁可略长、不可偏短”，只保证随主频等比缩放；此时禁止宣称微秒级精度，`delay_test` 必须如实打印 `OFF(approx)`。
- **22.4 三类延时分工（禁止混用）**：
   - 忙等精确延时、中断上下文、外设时序（EEPROM 写周期、DMA 排空、HMI 发送背压）→ `softDelayUs()` / `softDelayMs()`；
   - 任务里纯粹要让出 CPU 的毫秒级等待 → `vTaskDelay(pdMS_TO_TICKS(ms))`，禁止直接写裸 tick 数字（tick 频率一变就错）；只表达“至少让出 1 个 tick”的场合才用 `vTaskDelay(1)`；
   - `HAL_Delay()` 只允许出现在 `libcpu.c` 的 `tickCheckTask()` 里作为被测对象（见第 22 章第 1 条），其余由 `DELAY` 机检拦截（见第 22 章第 8 条）。
- **22.5 单位与溢出**：`softDelayUs` 参数单位微秒、`softDelayMs` 单位毫秒，内部用 64 位换算并按块等待（兼容 CYCCNT 32 位回绕与超长延时）；调用方不得自行 `ms * 1000` 再传微秒接口。
- **22.6 自证而非推测**：`delay_test [us] [loops]` 命令必须存在：无参跑 `softDelayUs(100)×50` / `softDelayUs(1000)×5` / `softDelayMs(10)×2` 三组基线，带参只跑一组自定义组合；输出包含 nominal / measured / 相对误差 / `tick=`（HAL 毫秒计数交叉验证）与 `req=`（本次请求的目标周期数，由 `softDelayLastCycles` 给出）。无 DWT 时明示降级，禁止输出伪造的实测值。上板验收以该命令输出为准。
   - 判定口径：`req` 应与 `us × HCLK / 1e6` 完全相等，不等说明换算错；`measured` 与 `tick` 必须互相印证（都偏大 = 真的多花了时间，只有 `measured` 偏大 = 计数器问题）。
   - **已知边界**：本机 168MHz + 1kHz 高优先级 sPLC 负载下，`us ≤ 数百` 的短延时实测会偏长（100us 约 +11%，req 仍精确等于 16800cyc），属预抢占开销而非换算误差；≥1ms 的延时不明显（≤0.2%）。因此**禁止用 <1ms 的 `softDelayUs` 做时序判据**（外设时序一律留 ≥ 数倍裕量或改用硬件定时器/中断计时）。
- **22.7 厂家驱动**：`dcHmi/hmiDriver.c` 的 `DelayMS()` 只是厂家签名兼容的转发壳，内部必须调 `softDelayMs()`；新接入的厂家驱动若自带空循环延时，一律替换为 `softDelay*`，不得保留第二套标定。
- **22.8 机检**：`tools/audit_rules.ps1` 的 `DELAY` 项负责拦截 `HAL_Delay()` 与空循环延时（`for(...);`、`while(cnt--);`）；`while(1);`（故障停机/死等）与比较型 `while(ready == 0);`（外设就绪等待）不属于延时，不在拦截范围。

## 第 23 章 温控 NN-PID 与 TEC 电流链路（强制）

- **23.1 算法事实**：本机温控**不是**经典 PID，`AppConfig.h` 中 `CONFIG_USING_CLASSIC_PID 0` / `FUZZY 0` / `SMART 0` / `NN_PID 1`，`tempCtrLoop.c` 调 `lib/nn_pid.c` 的单神经元自适应 PID。改温控参数前必须先确认这一点，禁止按 Kp/Ki/Kd 的思路解释现场现象。
- **23.2 默认值、板级参数、公共代码三者分离（强制）**：`lib/nn_pid.c` 内的 `k_neuron=0.050`、`eta=4/1/1`、`learn_deadband=0.1℃`、`w_max=1.0` 是**跨项目通用初始值，禁止改动，也禁止任何在用板把它当整定值**。所有温控环路与量程参数（量程、节拍、CLI 台架设定范围 `TARGET_MIN10/MAX10`、HMI 操作员可设范围 `HMI_SET_MIN10/MAX10`、NN 整定、经典 PID 增益、有无硬件 DAC、预测 τ）一律集中在 `config/<板>/BoardConfig.h` 的"板级温控/PID 参数表"（`CONFIG_TEMP_CTL_*`）；**与第 24 章第 4 条的分工（2026-12-08 所有者确认）**：`CONFIG_TEMP_CTL_*`＝公共温控环路与量程（`BoardConfig.h`），`CONFIG_THERM_*`＝热管理风扇/激光标定预置（`AppConfig.h`），两者不得混写，由 `MainApp/tempCtlParam.h` 提供契约与完整性 `#error` 自检；公共代码（`tempCtrLoop.c` / `sPlcMon.c` / `dcHmiNotifyText.c`）只许引用 `CONFIG_TEMP_CTL_*`，**不得再出现 4095、250、5.0~60.0℃、15.0~40.0℃、NN 数值等板级常量**。换板/换 TEC/换传感器必须整组重标定，禁止复制别板数值（缺陷 DEF-PID-007 / DEF-PID-008）。
- **23.3 TEC 电流链路（强制拓扑）**：PID 输出 ×`CONFIG_TEMP_CTL_OUT_MAX` → 钳位 `CONFIG_TEMP_CTL_OUT_MIN..OUT_MAX` → `SPREG_DAC_8/9` → `UPDAC8()` 写 **TIM9 CH2 比较值**（PSC=0/ARR=4095，168MHz 下约 41 kHz、12 位），**并在该函数内按 `CONFIG_TEC_DAC_LIMIT_CODE` 硬钳占空比**（G5 现为 2375/4096；由 R73/R10/R6 分压与 GP8101C 10V、LT3763 CTRL1 1.5V 满量程算出，改板改电阻后自动重算）→ **GP8101C-SH** 把 0~100% 占空比线性转成 0~10V 模拟电压 → TEC 驱动。**禁止再用软件 PWM 调占空比**：本板 `Y_TEC` 的门控宏是空宏，旧实现 `out/20` + 10 ms 计数器的调制对硬件无效，只会把 12 位电流设定压成约 25 档（缺陷 DEF-PID-002）。`Y_TEC` 只作 TEC 通断状态位，供 HMI 与 `mon` 显示。
   - GP8101C 输入频率范围 50Hz~50kHz，41 kHz 在范围内但已接近高频端（手册说明频率高性能略降）；若现场发现低占空比非线性，可把 TIM9 PSC 调大降到 10 kHz 量级再比对，**改动须带实测证据**。
- **23.4 控制节拍（强制）**：`SPCOIL_PS*` 是 FLIP 翻转位，`LDP` 只有上升沿。温控环必须写 `LDP(SPCOIL_PS250MS) || LDN(SPCOIL_PS250MS)` 才是真实 250 ms；只写 `LDP` 实际是 500 ms（缺陷 DEF-PID-001，注释"1秒间隔"是错的）。
- **23.5 反馈预测（强制，抵消热滞后）**：反馈量不是裸温度，而是 `T + τ·dT/dt`，τ 由板级参数表 `CONFIG_TEMP_CTL_PREDICT_S10` 给出（单位 0.1 s，G5 取 20 = 2.0 s；取 0 则该板不预测），斜率按 `1000/CONFIG_TEMP_CTL_PERIOD_MS` 换算成 K/s 后一阶滤波（0.5），抑制 0.1℃ 量化噪声。依据：不加预测时 1.5 K 阶跃反向过冲 1.8℃，加 2 s 预测后 0.1~0.3℃。修改 τ 必须重跑阶跃验证，禁止无证据调大。
- **23.6 本板实测整定值（G5_TRI_A1）**：`K=0.020`、`eta=1/1/1`、`deadband=0.2℃`、`w1=0.5 / w2=w3=0`、预测 2.0 s。1.5 K 单冷降温阶跃实测（2026-12-05 时点实测参考，分母 4095 为当时 ARR 满码、非当前判据；现量程码 2375（ARR=4095，占空比≈58%），以 `BoardConfig.h` 与测试手册为准）：

   | 配置 | 峰值占空比 | 反向超调 | 稳态 |
   |---|---|---|---|
   | K=0.050，无预测，500ms 节拍 | 862/4095 (21%) | 1.9℃ | 23.0±0.1 极限环小脉冲，w1 60 s 内 500→579 |
   | K=0.006，无预测，500ms 节拍 | 239/4095 (5.8%) | 1.5℃ | 23.0，out 0 |
   | K=0.050，无预测，250ms 直驱 DAC | 1436/4095 (35%) | 2.0℃ | 23.0 |
   | K=0.006，无预测，250ms 直驱 DAC | 400/4095 (9.8%) | 1.8℃ | 21.1 附近反复 |
   | **K=0.006，预测 2 s，250ms** | 229/4095 (5.6%) | **0.3℃** | 22.4 稳态 out 43 |
   | **K=0.020，预测 2 s，250ms** | 405/4095 (9.9%) | **0.1℃** | 22.3 稳态 out 43±jitter |
   | K=0.050，预测 2 s，250ms | 613/4095 (15%) | 0.2℃ | 22.1~22.2，稳态脉冲 0..120 |

- **23.7 被控对象实测（必须知道）**：`tec out 200 25 CONFIRM`（DAC 200 码；当时满量程 4095，现满量程 2375，200 约占有效量程 8.4%）使二极管从 24.3℃ 降到 13.6℃，约 **0.54 K/s**。说明执行器增益极大：低占空比即可显著降温，任何大 K 都会把温度打进深度过冷（且单冷无法回加热，只能等自然回温）。因此：**开环台架试验 ≤120 s、目标温度不得低于露点**，禁止为了取数据长时间满幅或大电流运行。
- **23.8 在线调参与台架命令（RAM only）**：`pid target/gain/weight/reset/log` 与 `tec out <0..CONFIG_TEMP_CTL_OUT_MAX> <sec> CONFIRM`、`tec cal <step 50..OUT_MAX> <settle_ms 500..5000> CONFIRM`（范围都由板级参数表给出，不写死数字；`tec cal` 自动阶梯扫描并用板载 LT3763 ISMON 折算 mA，打印 `code,ismon,ma` 与实测饱和码，用于复核 `CONFIG_TEC_DAC_LIMIT_CODE`）都只改运行值、不动 EPROM；`gain`/`weight`/`tec` 必须带 `CONFIRM`；`tec` 结束自动撤销覆盖并把学习状态清零；确认收敛后必须写回第 23 章第 2 条的板级参数表并重新构建。无 TEC 电流 DAC 的板（`CONFIG_TEMP_CTL_HW_DAC == 0`）保留 `tec` 命令但只回提示。
- **23.9 TEC 量程已闭环；高级执行器功能仍未实现**：TEC 控制电压-电流映射已按原理图算清（GP8101C-SH 0~10V → R73 3.3k + R10 1k 串入、R6 1.5k 对地，k=0.2586；满码 CTRL1=2.586V 超 LT3763 1.5V 满量程），软件已在 `UPDAC8()` 按 `CONFIG_TEC_DAC_LIMIT_CODE`（G5=2375）钳制，后段死区与 17A 过流一并消除（DEF-PID-006 已修；硬件量产不改，改板只改电阻/量程宏自动重算）。前馈/速率限幅/反馈滤波三项**仍均未实现**——原占位宏 `CONFIG_TEC_HT_FF_GAIN`/`CONFIG_TEC_SLEW_STEP`/`CONFIG_TEC_TEMP_FILTER_ALPHA` 因零消费已于 2026-12-06 从活跃板删除（DEF-PID-003 已修），禁止在文档里宣称已具备前馈/限幅/滤波。

## 第 24 章 激光热管理风扇联动与 cal therm 台架标定（强制）

- **24.1 目标与位置**：风扇不再"只看散热器温度"，而是在**最低噪音**占空比下把激光管芯温度稳在 `deviceConfig.laserDiodeA_Temp`。控制律与出光安全全部在 `MainApp/tempCtrLoop.c`（`#if CONFIG_THERM_CTL_ENABLE` 段），FAN0 占空比由 `laserThermalTick()` 在温控环 250 ms 节拍内算好后写 `NVRAM0[EM_FAN0_SET_SPEED]`；`CONFIG_THERM_CTL_ENABLE 1` 时 FAN0 **不再**跑 `FanController_Run/RunFeedback`（FAN1–7 不变），置 0 即完整回退"散热器曲线 + 转速 PI"。
- **24.2 控制律（四路叠加，顺序固定）**：`duty = 散热器曲线前馈 + 管芯超温助推 + TEC 强度助推 + 慢速降噪修整`。
   - 前馈：仍用 `fan_curve_0` 线性插值（与 FanController 同一张表，口径不许分叉），输入是 `EM_HT0_TEMP` 的 0.1 K 一阶滤波值（`CONFIG_THERM_TEMP_ALPHA`）。
   - 管芯助推：`err010 = EM_LASER_A_DIODE_TEMP - laserDiodeA_Temp`，仅在 `err010 > CONFIG_THERM_DIODE_TOL_K10` 时按 `CONFIG_THERM_DIODE_GAIN`（每 1 K 多少 %）折算，上限 `CONFIG_THERM_DIODE_ASSIST_MAX`。
   - TEC 助推：`tecPct = EM_TPID0_OUT/OUT_MAX×100`，超过 `CONFIG_THERM_TEC_START_PCT` 后按 `CONFIG_THERM_TEC_GAIN` 折算，上限 `CONFIG_THERM_TEC_ASSIST_MAX`。理由：TEC 越接近饱和，说明热负荷已被制冷吃满，风扇必须先加，否则 TEC 饱和后管芯必飘。
   - 降噪修整：每 `CONFIG_THERM_TRIM_PERIOD_MS` 按 ±`CONFIG_THERM_HOLD_K10` 死区外动一次，升 `CONFIG_THERM_TRIM_UP`、降 `CONFIG_THERM_TRIM_DOWN`（**降必须比升慢**，否则风扇来回摆），钳在 `CONFIG_THERM_TRIM_MIN/MAX`。最终占空比钳在 `[laserThermalMinDuty(), CONFIG_THERM_MAX_DUTY]`，且单拍限步 5%，防止助推项跳变直接拉爆噪音。
- **24.3 最低噪音下限**：`laserThermalMinDuty()` = `deviceConfig.thermMinDuty`（仅 `DEVICE_CFG_THERM_CAL_MAGIC` 有效且 1..100 时使用）与 `AutoFan0.min_speed`（= `cal fan` 的"启动占空比 + 裕量"）取大。含义：**热管理可以更响，但绝不允许把风扇压到 cal fan 认定的堵转/启停区**。
- **24.4 参数与存储分离**：热管理风扇/激光标定预置值在 `config/<板>/AppConfig.h` 的 `CONFIG_THERM_*`（预设值，供无标定/全清后使用；与 `BoardConfig.h` `CONFIG_TEMP_CTL_*` 的分工见第 23 章第 2 条）；实测标定值在 EPROM 配置区 `deviceConfig.therm*`（`thermCalMagic`/`thermMinDuty`/`thermCalTecPct`/`thermCalLaserDac`/`thermCalDiodeTempK10`/`thermCalFlags`）与 `thermPid*`（`thermPidMagic`/`thermPidKMilli`/`thermPidEta1..3Milli`/`thermPidDeadbandMilli`）。`deviceConfig_t` 大小必须是 4 的整倍数（CRC 按 `sizeof/4` 个字计算，`sPlcDeviceCfg.c` 有编译期守卫），新增字段不得破坏该约束。
- **24.5 开激光的授权链（最高优先级，不得为任何便利放宽）**：
   - 固件**任何**自动流程（上电、温控环、HMI、自动标定）都**不得**打开激光；`laserThermalLaserOn()` 只允许 `cal therm laser ... CONFIRM` 与 `cal therm tune ... CONFIRM` 两个分支调用；`laserBenchLaserOn()` 只允许 `cal pwr point/guide ... CONFIRM` 调用（见第 24 章第 13 条）。两者共用同一个出光状态、同一套 `prvThermLaserSafety()` 250 ms 独立复查与关断路径（入口与复查均含急停 `R_ESTOP`），差别只在 DAC 上限按用途传入。
   - `cal therm laser` 必须同时满足：`R_ESTOP` 未按下、`treatmentHmiDebugWriteBlock()==0`、页面不在治疗流程（放行 0..13 与信息页 31 及诊断三屏 32..34，拒绝 14..30 及弹窗）、`R_INTERLOCK` 未断开、`R_TEMP_FAULT` 未置位、`sPlcLaserIsEmitting()==0`、管芯温度未接近高温极限；参数必须人工输入 `CONFIRM`，DAC ≤ `CONFIG_THERM_CAL_LASER_DAC_MAX`，时长 ≤ `CONFIG_THERM_CAL_LASER_MAX_SEC`（默认 120 s，与第 23 章第 7 条台架 ≤120 s 一致）。
   - **多重独立关光**：`prvThermLaserSafety()` 在温控环每 250 ms 复查（到期 / 温度故障 / 联锁断开 / 管芯距 `CONFIG_LASER_A_DIODE_TEMP_HIGH` 不足 `CONFIG_THERM_LASER_SAFE_MARGIN_K10` 立即关光），与 CLI 是否还在跑无关；CLI 每 250 ms 切片轮询 `CliAbortRequested()`，Ctrl-C/X/Z 立即关光；扫描结束、拒绝、异常一律先 `laserThermalLaserOff()` 再退出；`laserThermalInit()` 上电即关光并把 DAC0 清 0。
- **24.6 cal therm 子命令**：`cal therm` 只读状态；`cal therm run confirm` 无激光基线（100% 与最低噪音档各停 `2×CONFIG_THERM_CAL_DWELL_MS`，只打印温升与 TEC，**不写 EPROM**）；`cal therm laser <dac> <sec> CONFIRM` 唯一开光入口（稳定 `CONFIG_THERM_CAL_SETTLE_MS` 后从 `CONFIG_THERM_CAL_DUTY_START` 按 `CONFIG_THERM_CAL_DUTY_STEP` 下扫到 `CONFIG_THERM_CAL_DUTY_MIN`，每档 `CONFIG_THERM_CAL_DWELL_MS`，打印 CSV `duty,diode,tec_pct,hs,remain_ms`，剩余时间不足 `DWELL+4 s` 提前收尾）；判据 = 管芯 ≤ 设定+`DIODE_TOL_K10` 且 `tecPct ≤ CONFIG_THERM_CAL_TEC_LIMIT_PCT`，在多档里取**满足判据的最小占空比**写 EPROM；`cal therm clear confirm` 清标定回预设；`cal therm abort` 不需 confirm，立即关光并把风扇拉到 100%。
   - `cal therm tune <dac 1..DAC_MAX> <sec 40..MAX_SEC> CONFIRM`：一次同时整定"最低噪音风扇档 + 温控 NN-PID"，需人工执行、开两次光（A 段扫描 ≤`sec`，B 段 hold+阶跃约 77 s），两段各自受 120 s 硬上限与 250 ms 独立复查保护。A 段选档判据额外要求 `tecPct ≤ CONFIG_THERM_CAL_TEC_TARGET_PCT`（默认 50%，**降噪不得吃掉 TEC 调节余量**），不满足才退回"只看管芯"的旧判据并打印 warning。B 段按 `t90`/过冲对 K 做 ±20% 缩放（非均匀缩放 eta 会破坏 K/eta 比，禁止），改 K 后必须复测同一阶跃，变差立即回滚。
   - 标定期间必须 `laserThermalCalSetBusy(1)`（内部同时置 `sPlcFanCalBusySet(1)`）让温控环停止改写 FAN0，结束必须复位并停在 `laserThermalMinDuty()`。
- **24.7 人在现场才允许开光（授权口径，2026-12-04 更新）**：`cal therm laser` 的最终决定权在所有者，**任何无人值守/远程场景一律禁止**。
   - 所有者明确授权且人在台架旁（可立即断电、可碰硬件）时，AI 可以经调试串口代为下发含 `CONFIRM` 的 `cal therm laser` 并连续跑多档扫描、按数据迭代标定；该授权仅对当次台架有效，换设备、换光路或重新上电后需重新确认。
   - 授权只解除"必须由人手打 CONFIRM"这一条，其余一律不放宽：DAC/时长硬上限、写门控、页面白名单、联锁/温度故障/治疗出光互斥、`prvThermLaserSafety()` 每 250 ms 独立复查、Ctrl-C 立即关光，全部保持。禁止为自动化去改这些保护。
   - 台架记录必须回写：每次开光扫描的 DAC、sec、各档 `duty/diode/tec/hs` 与选定档，记入 `Doc/激光热管理风扇测试手册.md` 第 8 节记录表，便于复跑比对。
- **24.8 烧录口径（强制，2026-12-04 所有者确认）**：G5 的 APP hex 起始地址是 **0x08010000**，0x08000000–0x0800FFFF 是 Bootloader，其后是 EPROM 区（病历/配置/日志）。
   - 平时升级只写 APP：`STM32_Programmer_CLI -c port=SWD mode=UR sn=<SN> -w <APP.hex> -v -rst`，**禁止**带 `-e all`；`-e all` 会同时擦掉 Bootloader 与 EPROM（表现为烧完串口全静默、机器不启动）。
   - 只有刻意做全片清除（发布前/换板）才允许 `-e all`，且必须紧接着先烧 **Bootloader hex**（`MCU_Bootloader/targetBoard_G5_TRI_A1_20260915/.../targetBoard_G5_TRI_A1_20260915.hex`，基址 0x08000000）再烧 APP，否则机器停在无 boot 状态。
   - 全片清除会连带清空 `cal fan`/`cal therm` 标定与病历区，属预期；必须按"`cal fan` → `cal therm run` → `cal therm laser`"顺序重新标定，并在记录表补记。
- **24.9 NN-PID 整定值的边界（强制）**：`cal therm tune` 的 PID 结果存 EPROM `thermPidMagic/Eta1..3/K/Deadband`（`DEVICE_CFG_THERM_PID_MAGIC=0x7EA6`），`thermCalFlags` bit1 表示"PID 已验证"。
   - 开机 `laserThermalInit()` 只有在 magic 有效**且** K 在 `CONFIG_THERM_CAL_TUNE_K_MIN..K_MAX`、eta ≥1、deadband 在 50..400 mC 时才用 EPROM 覆盖 `CONFIG_TEMP_CTL_*`；任一越界就整组丢弃回板级默认，禁止"部分字段生效"。
   - 单次整定 K 只允许 10..60（千分之一）、幅度 ±20%（由 `K_UP_PCT`/`K_DN_PCT` 决定），且必须经"改后复测同一阶跃不劣于改前"才允许落盘；`ripple > 0.2 K` 视为数据不可信，一律不动 K。
   - 整定对象是**最低噪音工作点**，不是 `fan_curve_0` 前馈表；要动前馈表必须先拿到多个真实功率点的数据（台架 DAC 到顶仅 2~3 K 温升，数据不足时不得拟合）。
   - `cal therm clear confirm` 必须同时清 PID magic 并把 RAM 恢复板级默认；整定结果与 `t90`/过冲/`score` 必须回写测试手册第 8 节。
- **24.10 台架热数据链未闭环（强制口径，2026-12-05）**：在完成"功率↔DAC 码"实测标定之前，**任何**由 `cal therm laser`/`tune` 的 DAC 参数推出的"功率大小"结论均不成立，写入文档时必须显式标注"数据链未验证"（详见测试手册 8A 节）。
    - `laserThermalLaserOn()` 直接写裸 DAC 码（`NVRAM0[SPREG_DAC_0]`），**绕过** `fitLaserToCode()` 的功率标定表；治疗流程走的是校正表插值。两者口径不同，`dac=1500` 只是 1500/4095=36.6% 的**码值**，不等于 36.6% 功率。
    - 全片 EPROM 清除后 `deviceConfig.calibrationPwr0[]` 是默认值，"功率↔码"映射**自身未标定**。
    - **开光必须同时满足两路**（G5 原理图第 2 页）：DAC1 → `LD0_SET` → LT3763 `CTRL1`（幅值，>1.5 V 不再增加），**并且** PC3 `LD0_PWM` → LT3763 `PWM`（pin22，低电平终止开关，datasheet 明确"不用时应接 INTVCC"）。只写 DAC 不出光。`SET_LASER_CH0_ON` 在 G5 就是 `LD0_PWM`；老 M450 板同一角色叫 `LAS0_PWM`，改名不改语义。
    - **出光有回读，可自证**：`SPREG_ADC_0`=LD0 驱动电流（LT3763 `ISMON`，V=20×Vsense，Rsense=3 mΩ，满码 1 V≈16.667 A，与第 18 章第 10 条 16.667 A/V、ADC 3.3 V/4095 同口径）、`SPREG_ADC_55`=`LAS_LPD`（激光功率监测）、`SPREG_ADC_54`=`LAS_FPD`（光纤检测，`sPlcIoIn.c` 用 `deviceConfig.fiberDetect` 判纤）。2026-12-05 实测 `dac=1500` 时 `cur≈368 码≈4.9 A`、`lpd≈498 码≈0.40 V`，证明 DAC+GPIO 两路都生效；`cal therm laser/tune` 的 CSV 已加 `cur,lpd` 两列并打印 `emission ok / WARNING no drive current / WARNING current flows but no LPD light`。
    - **仍然缺**的是"电流↔光功率(W)"与"光功率↔管芯热负荷"两跳（LPD 只有原始码，无 W 标定），所以"台架 TEC 只用到 1~4%、无整定余量"只能表述为**现象**，不得表述为"台架光功率低"这一**物理结论**；真实功率下的最优档必须重标。
    - 台架覆盖态（`tec out` 在跑或 `pid target <x>` 生效）下 `cal therm laser/tune` **允许执行但禁止落 EPROM**（`prvThermCalWritesAllowed()`）：覆盖态稳态不代表真实工况，落盘会把误导出的占空比永久钉死（2026-12-05 曾把 `minDuty` 写进 100%）。
- **24.11 一键出厂标定 `cal factory` 与出厂默认烘焙（强制，2026-12-05）**：量产/台架统一走一条命令 `cal factory CONFIRM`（默认 `dac=CONFIG_CAL_DEFAULT_DAC`=1500、`sec=CONFIG_CAL_DEFAULT_SEC`=110），它 = 风扇扫描（不开光）+ 热管理/PID 整定（两次开光），**两段都成功才写一次 EPROM**。
    - **一次提交**：`cal fan` 与 `cal therm tune` 的测量与落盘必须分离——`sPlcCal.h` 的 `fanCalRes_t`/`thermCalRes_t` 只承载结果，`sPlcFanCalCommit()` 只改内存配置，`cal` 在两段都成功后调一次 `saveDeviceConfig()`。禁止在 `cal` 流程里让各段自行落盘（会出现"风扇标好、热管理还是旧值"的半标定机）。
    - **安全口径不放宽**：`cal factory` 开光走同一个 `prvThermCalPrecheck()`、同样要求人工 `CONFIRM`、同样受 `CONFIG_THERM_CAL_LASER_MAX_SEC`(120 s) 与 DAC 上限、同样被 `prvThermLaserSafety()` 每 250 ms 复查，`cal factory abort` 立即关光。跑之前就要拒掉 `tec out` / `pid target` 覆盖态，不允许"跑完才说没落盘"。
    - **出厂默认固化**：`cal` 必须打印 `BOARD_CAL_*` 宏块；该宏块由 `tools/bake_cal.ps1` 写入 `config/<板>/BoardCalib.h`，重编后 `sPlcDeviceCfg.c` 在配置区 CRC 失效（空片/`eprom_clear dev_cfg`）时按此播种 `deviceConfig` 并置 `fan0CalMagic`/`thermCalMagic`/`thermPidMagic`。`BoardCalib.h` 未烘焙（`BOARD_CAL_PRESENT=0`）时播种逻辑必须完全不参与编译，其它板型没有该文件也不得编译失败。
    - **优先级**：逐台 EPROM 标定 > `BoardCalib.h` 出厂默认 > `CONFIG_*` 板级预设。`cal factory clear CONFIRM` 回到板级预设（不是回到出厂默认），量产机上不要随意 clear；要恢复出厂默认用 `eprom_clear dev_cfg` + 重启（会重播种）。
- **24.12 功率→DAC 反查算法（强制，2026-12-06）**：`fitLaserToCode()` 是治疗链唯一的"目标功率(0.1 W) → DAC 码"入口，反查必须是**标定表内的单调插值**，禁止线性外推与非保形样条。
   - **表语义**：每通道 20 点，第 k 点对应 DAC 满量程的 `5×(k+1) %` 码（第 20 点 = 100% = 满码），值是该码下实测功率（0.1 W）。表只刻画"给这个码出多少功率"，"功率→码"必须由反查插值得到，不得当正向表直接查。
   - **不做功率限幅（重要）**：反查只负责"功率→码"的映射，`CONFIG_MAX/MIN_LASER_POWER_CHn` 属上层约束（HMI 设定范围、方案参数校验），**不得**在校正表或反查里夹。映射边界：`power ≤ 0` → 0 码；`power ≥ pCal[19]` → 满码（表外无数据，物理上限）；两者之间按插值。调用方必须自行保证不传超量程值，方案文件加载缺校验属上层缺陷。
   - **限幅落点**：功率设定值的量程约束必须落在**设定值入口**，不得落在反查——HMI 滑块（`dcHmiNotifyProgress.c`）与方案加载（`preSchemeDual_*.c::loadSelectScheme()` 的 `prv_schemeClampPower()`）各自把 `EM_LASER_POWER_CHn` 夹到 `[CONFIG_MIN..CONFIG_MAX_LASER_POWER_CHn]`；今后新增任何写 `EM_LASER_POWER_CHn` 的入口都必须同样夹，夹完再让数据往下走。
   - **插值口径**：PCHIP（单调三次 Hermite）——节点斜率取相邻割线的加权调和平均，端点用三点公式并按 3 倍割线限幅，`0 W..首点` 段退化为线性，插值结果夹在当前段 `[xa, xb]` 内。**禁止常规三次样条**：默认表末段 `16.7→16.9 W` 斜率骤降会让样条过冲、反查不单调（功率回跳）。
   - **表有效性**：首点必须 >0 且 20 点严格递增，否则判 `INVALID`；`caliEna=true` 时直接返回 0 码、**拒绝出光**（未标定不猜码值）。`CONFIG_PWR_CAL_FALLBACK_LINEAR`（默认 0）只能台架临时打开，按 `power/pmax` 线性近似，打开期间不得用于治疗，必须回写记录。
   - **边界**：`power ≥ pCal[19]` 时 `ratio = 1.0`，不外推；`CONFIG_DAC_MAXBIT_CHn == 0xFFFF`（该板此通道无物理 DAC）一律返回 0，禁止把 65535 当满量程。
   - **首段口径**：`pCal[0]` 对应 5% 满量程，首段分母是半格 `0.05`（`PWR_CAL_STEP_X`），不是 0.1；历史上按 0.1 算使小功率段码值翻倍（0.1 W 给 410 而非 205），已登记 DEF-PWR-001，禁止回退。
   - **定标与开销**：全链 `float`（F405 无 double FPU），结果 `+0.5F` 四舍五入后夹到 `[0, dacMax]`；反查在出光热路径被反复调用，**禁止**在其中打印日志。
   - **诊断只读**：`pwr [ch] [power]`（见第 18 章第 10 条）只读 RAM 里的 `deviceConfig.calibrationPwr*`，不读 EPROM、不写 DAC、不要 `CONFIRM`；INVALID 通道反查全 0 是预期行为，不是故障。
- **24.13 向导式人工功率标定 `cal pwr`（强制，2026-12-06）**：这是把"码→实测功率"录进 20 点表的唯一人工入口，与 `cal therm` 的自动扫描完全分开。
   - **授权链**：只有 `cal pwr point <n> CONFIRM` 与 `cal pwr guide CONFIRM` 会开光，走 `laserBenchLaserOn(ch, code, CONFIG_PWR_CAL_DAC_MAX, holdMs)`；开光前必须过同一个 `prvThermCalPrecheck()`（急停 `R_ESTOP`、写门控、页面白名单、联锁、温度故障、治疗出光互斥）；必须有人守在机旁（同第 24 章第 7 条）。
   - **两种模式（2026-12-06 修订）**：`point` = 只开该单点的光，输入完即关；`guide` = **一次开光跑完整轮**——从当前进度点起，从小到大逐点升码（`laserBenchLaserSetDac()` 不关光改码），跑到 100% 才关光。校准期间激光必须持续有输出，否则温度与功率计读数每点都要重新建立，校准模型不成立。
   - **码基准（不得分叉）**：第 k 点固定取 `CONFIG_PWR_CAL_DAC_MAX × (k+1)/20`，四舍五入（`+0.5F`），20 点覆盖满量程 5%..100%；该公式与 HMI 校准页 `fitLaserToCode(..., caliEna=false)` 的"百分比→满码"分支口径一致，两套表逐点同码，禁止各算一套。
   - **输入不设超时（强制）**：每点升码后等 `CONFIG_PWR_CAL_HOLD_MS`（2 s）建立，然后**一直等到操作者输入**；等待温度/功率真稳可能需要远超 20 s，禁止再加"输入窗口 N 秒后自动关光作废"这类计时。`Enter` 空行 = 主动停止本轮，Ctrl-C/X/Z = 立即停止；停止后一律先 `laserThermalLaserOff()` 再退出，已测点**保留**在 RAM（可再次 `guide` 从下一点续测）。
   - **安全兜底（含急停，强制）**：`prvThermLaserSafety()` 每 250 ms 复查，**急停 `R_ESTOP`**、到期、温度故障、联锁断开、管芯距高温极限不足 1.0 K 一律立即关光（急停单独打印 `auto-off (estop pressed)`；关光后 `laserThermalLaserIsOn()==0` 会让正在等输入的点立刻退出并保留已测值）；开光入口 `prvBenchLaserOn()` 同样先拒 `R_ESTOP`（返回码 5）。`statusLoop` 里 `R_DISABLE_ESTOP_CHECK` 置位是**强制置位 `R_ESTOP`**（等于强制故障停机），不是绕过急停，不得据此认为急停可被关闭。G5 板**没有**独立于软件的急停回路：急停信号只进 MCU `PB1`（正常态短接到 GND、低电平；悬空或按下被上拉为高电平，`Bootloader:INPUT->ESTOP_NC = LOW` 为正常）。因此 `laserThermalInit()` 给 PB1 配 `EXTI1` 上升沿（内部上拉、NVIC 最高优先级），ISR 只做寄存器级关断（清 `LD0/LD1` 使能），DAC 清零与日志由主循环 `prvEstopIsrService()` 补——这条硬实时支路是 G5 急停的唯一非任务级保证，不得删除、不得降优先级。另设整轮总时长兜底 `CONFIG_PWR_CAL_LASER_MAX_SEC`（3600 s，到点前 60 s 黄字预告），它只防"忘记关光"，不得被当作输入超时使用。
   - **出光前的红字警告（强制）**：任何分支打开激光器之前，必须用 `term_color_set(TERM_COLOR_RED)` 打印两行以上激光发射警示（hands/eyes clear of the optical path、码会逐点上升），并 `term_reset()`；不得只在日志里留 `printf` 自证。
   - **输入防呆**：只接受最多 4 位整数 + 可选 1 位小数（0.1 W 分辨率），非法格式在同一码上重填（每点最多 `CONFIG_PWR_CAL_RETRY` 次，不重新出光）；值必须在 `CONFIG_PWR_CAL_PMIN_10..CONFIG_PWR_CAL_PMAX_10`（0.1..300.0 W）内，且**严格大于前一点**（表有效性判据的根，不许"差不多"就录）。该范围只作输入防呆，**不作功率限幅**（限幅落点见第 24 章第 12 条）。任一不合格即停止本轮并关光。
   - **不碰原表**：20 点只写在 RAM 暂存，`save CONFIRM` 之前任何路径都不改 `deviceConfig.calibrationPwr*`；只有 `abort` / `clear` 才丢弃已测暂存。
   - **落盘闸门**：`save CONFIRM` 前必须同时满足——20 点齐全、首点 > 0、20 点严格递增、`treatmentHmiDebugWriteBlock()==0`；缺一条就拒绝并指出违规点号。通过后整表覆盖 + 一次 `saveDeviceConfig()`，随后必须用 `pwrCalDump()` 回读复核 VALID。
   - **通道**：只允许 CH0/CH1 且该板有物理 DAC（`CONFIG_DAC_MAXBIT_CHn != 0xFFFF`）；`cal pwr ch` 切通道即清暂存，禁止跨通道混录。CH2 起无物理 DAC，不得扩展（625/635 走 DAC16 的另一条链路）。
   - **记录**：整轮结果（码、实测功率、停止点、是否落盘）回写 `Doc/激光热管理风扇测试手册.md` 第 8 节记录表；`guide` 是长时高码出光作业，操作者不得离开。**待所有者上板实测后才可写"已验证"**。

# 第五部分：本地 AI 交叉复核（第 25 章）

## 第 25 章 规则审核与全面代码审计的本地模型交叉复核（强制）

- **25.1 适用范围（触发即强制）**：本章只对两类任务强制生效——① **规则文件审核**：对本文件、根 `AGENTS.md`、`MCU_Application/Doc/病历列表页UI规格.md`、`MCU_Application/Doc/工程质量门检查清单.md` 任一份的审核、修订后核对、或多份之间的一致性核对；② **按规则文件做的全面代码审计**（第 5 章「全面代码审计时强制全量对齐」与「所有者明确要求按规则文件审计」两类，触发范围与该两条一致、不另设新触发条件）。普通单点改 bug、问某条款、编译级验证不触发；一旦属上述两类，不得以“模型可能不准”“时间不够”为由跳过。
- **25.2 复核时点与前置**：代码类审计在第 5 章三段式（机检 → 定向检索 → 深读命中项）结束后、报告定稿前执行；**规则文件审核**（不产生代码机检与定向检索）的时点为 0.2 第 10 项要求的完整通读与条款逐条核对完成后、报告定稿前。**未执行或未合并复核结论的报告一律视为未完成**，不得提交，也不得在报告或对话中声称“已按规则审计”；确因 25.10 受阻无法执行时，只能按 25.10 的受阻口径提交受阻报告，不得按“已完成审计”提交；受阻报告的提交须经所有者同意（与 25.10 同一口径）。
- **25.3 送审材料最小集**：① 审计范围与文件清单（含章节/行数范围）；② 每条结论的证据（机检输出摘要、定向检索命中坐标、行号、`git diff --stat`）；③ 结论汇总表（条款 → 符合/不符合/待确认 + 依据）。只发结论不发证据的复核无效——复核方必须能凭材料独立判定，不做推测、不补造证据。
- **25.4 结论归并口径**：本地模型意见按「同意」「不同意（须附证据或条款号）」「无法判定」三类并入报告；「不同意」必须逐条回贴证据核对后再定论，「无法判定」不要求我方先回贴证据，但两者都按 25.5 进入升级复核，不得当作已定论；「无法判定」若源于材料不足，须先补齐 25.3 的证据再复核，不得拿材料缺口直接进入升级复核。裁决顺序仍按 0.3（本文件 > 委托规格 > 实测值 > 工具与构建日志 > 注释），**不得以模型意见替代裁决顺序自行改规则或改代码**。
- **25.5 不一致项升级（强制）**：凡本地模型与本方结论不一致的条目（含「不同意」「无法判定」），豆包须另用**共计至少 3 个互不相同的模型**独立复核同一材料（本机 Qwen 可作其中之一，另需至少 2 个不同模型）；同一模型的重复调用、换温度、换措辞、换会话都不算“不同模型”；「不同模型」以模型 ID 为准（模型 ID 相同、仅端点或参数不同仍算同一模型）。定论口径：3 份独立结论为 3:0 或 2:1 即取多数（**2:1 属多数一致，直接定论**），仅三方各执一词（1:1:1）时登记「规则待议」交所有者按 0.3 裁决；多数与我方原结论相反时以多数为准并记录更正。可用模型总数不足 3 个（即本机之外少于 2 个）时按 25.10 受阻口径登记，不得用同一模型凑数、不得借故跳过升级。3 份结论须原样（含模型标识、端点与调用时间）附入报告。受 25.7 并发上限 2 约束，3 次独立复核按「2+1」分批提交（第 3 个必排队），每批的 `-TimeoutSec` 按 25.7 的并行耗时余量设置。
- **25.6 服务与端点（本机现役，2026-12-09 实测连通）**：双 RX 7900 XTX 上的用户级服务 `strata-llm`，OpenAI 兼容协议 `/v1/chat/completions`，模型 ID `qwen3.8-flash-next-iq3_s`（窗口 512K，支持图片理解与工具调用，并发上限 2＝双槽位）。端点（以 `-Probe` 实测为准）按网络三选一：本机 `http://127.0.0.1:8080/v1`、内网 `http://192.168.11.125:8080/v1`、公网 `http://47.122.104.97:8080/v1`；**Base URL 必须带 `/v1`**（缺则 404）。鉴权 `Authorization: Bearer <KEY>` 或 `x-api-key: <KEY>` 均可。健康判定：`GET /health` 返回 200 且 `GET /v1/models` 中该模型 `status.value` 为 `loaded`。
- **25.7 参数硬约束（强制）**：客户端上下文窗口字段填 `524288`，单次 `max_tokens` 不超过 `32768`；服务端 `fit_max_tokens=false`，硬约束 `prompt_tokens + max_tokens ≤ 524288`（输入上限随 `max_tokens` 变动），超限返回 `400 invalid_request_error`——此时拆材料或降 `max_tokens` 腾空间，不得静默截断证据。严谨复核用 `temperature 0.3`、`top_p 0.9`。并发上限 2（第 3 路起排队；并行满载时单请求耗时实测拉长 40%~100%，超时预算须按并行路数留余量）；单次超时**默认 900 s、不得低于 600 s**——480K 输入最坏 prefill 约 191 s、32K 满输出约 468 s，合计约 660 s，600 s 在满窗场景会先超时（2026-12-09 实测折算后定）。思考内容在独立字段 `reasoning_content`，只取 `content` 入报告，需要留档时才 `-KeepReasoning`。
- **25.8 调用入口（唯一，禁止临时样板代码）**：一律用 `tools/ai_review.ps1`（入口登记见第 0 章 0.2 第 7 项）。
  - `tools\ai_review.ps1 -Probe`：探测三条链路并输出可用端点；无可用端点按 25.10 处置。
  - `tools\ai_review.ps1 -PromptFile <材料文件> -OutFile <复核结果文件>`：送审并落盘，输出头部自带调用时间、端点、模型、tokens，可直接并入报告。
  - `-MaxTokens`/`-Temperature`/`-TopP`/`-Model`/`-BaseUrl`/`-TimeoutSec` 可覆盖默认值；端点默认按 本机 → 内网 → 公网 自动选择；`-TimeoutSec` 默认 900 s，复核任务不得调到 600 s 以下。
  - 升级复核（25.5）的候选池 = 本机 Qwen（本脚本）+ 豆包侧其他可用模型，「不同模型」以模型 ID 为准（见 25.5）；每次调用都要在报告里记下模型标识与端点。
  - 脚本送审前按 25.7 做窗口上限粗估，超限直接拒绝并提示拆分，不发出注定 400 的请求。
- **25.9 密钥保管（强制，本仓库为公开仓库）**：API Key **严禁**写入本文件、源码、文档、脚本、注释、提交信息、截图或任何入库文件。脚本读取顺序为 `-ApiKey` → 环境变量 `STRATA_AI_KEY` → 本机文件 `%LOCALAPPDATA%\dwLaser\strata_ai_key.txt`（仓库外、逐机配置，口径同 0.6 的代理）。缺 Key 时向所有者索取；接入说明与密钥原文由所有者在仓库外保管，不得复制进仓库“方便下次用”。
- **25.10 不可用时的处置（强制）**：`-Probe` 无可用端点、`/v1/models` 未 `loaded`（服务重启后模型重载约 1 分钟）、升级复核可用模型不足 3 个、或单次调用在 `-TimeoutSec` 内无返回（超时先按 600 s≤T≤1200 s 重试一次，仍超时才算；超时**不计入**“模型不足”，也不进入 25.5 升级）时，报告必须标明受阻级别：初始复核无法执行时写「本地模型复核未执行」，仅升级复核（25.5）因模型不足无法完成时写「交叉复核未完成（升级复核模型不足）」；两者都须写明探测结果与原因，并作为质量门的受阻项登记（受阻口径见质量门第 6 节），交所有者决定是否以受阻报告提交；**不得宣称复核完成，也不得把它当成“已按规则审计通过”**。端点自动选择只解决可达性：走到公网端点时，报告须记明「公网 / 明文 HTTP（frp tcp）」，链路属性不改变结论效力，审计证据等级仍按 0.4 以本机机检与实测为准；链路优先级为 本机 > 内网 > 公网，按 25.8 顺序取首个可用端点，不因“内网优先”跳过本机。
- **25.11 归档**：复核输出随审计报告归档到 `MCU_Application/Doc/`（报告内嵌或同名附件即可，不另建目录、不进 0.2 第 10 项的必读清单）；报告须含调用时间、端点、模型 ID、tokens，以及全部不一致项的升级复核结论，便于下次审计比对。

# 第六部分：取用与并行（第 26 章）

## 第 26 章 规格取用加速与多 Agent 并行（强制）

- **26.1 先索引、后精读**：凡是需要读规格文件的任务，先跑 `tools/rules_index.ps1`（索引缺失、规则改动后或 `-Check` 非 0 时），用 `out/rules_index/RULES_INDEX.md` 的章节表定位行区间，再按 0.2 第 6 项定点读取；按符号反查条款只读同目录 `RULES_SYMBOLS.md`。只读单一条款、单点改 bug 的任务直接精确打开对应行，不因此升级为必跑索引或必读全量。**行号只在 `-Check` 退出 0 时可信**，过期索引的行号会漂移、直接导致读错条款，故 `-Check` 非 0 必须先重建。
- **26.2 索引与切片的性质**：索引/切片由脚本机械生成（只取标题、行区间、条目数、摘要、关键词），属导航件、**不是规则**，不得当规则引用；与源文件冲突一律以源文件为准（0.3 裁决顺序不变）。`out/rules_index/` 是工作产物目录，不入库（`.gitignore` 忽略 `/out/`），可随时删除重建。
- **26.3 通读义务的并行化（另须按 0.3 取得授权后施行，本条为授权后的执行方式）**：0.2 第 10 项与第 5 章要求的“完整通读”，允许按切片拆给多个子 agent 并行读，但必须同时满足：① 切片出自同一次索引，且索引覆盖校验为“连续覆盖 1..末行”；② 汇总端给出「文件 × 行区间 × 结论」的覆盖清单，任一段无回传即判未通读；③ 子 agent 只回传条款级结论与坐标（文件、章/条号、行号），不回传原文段落；④ 关键坐标能在当前文件里复核。四条缺一即退回单 agent 通读，**不得以“多个 agent 都读过”替代覆盖证明**。并行拆分只适用于“逐条核对 + 结论产出”，通读义务由“全体读取方之和”承担：聚合端必须把覆盖清单（文件 × 行区间 × 结论）写进报告作为通读证据，缺失即判未通读；聚合端不得据此声称原文要点已整体掌握；凡需要跨章连续推理（条款引用链、编号连续性、裁决顺序判断）的审计，仍须由单 agent 通读全文。未按 0.3 取得授权的任务，一律按 0.2 第 10 项单 agent 通读。
- **26.4 派工单最小字段**：目标、切片清单（文件 + 行区间）、只读白名单、输出格式（结论 + 坐标 + 未覆盖项）、token 上限、禁止事项（不改规则/规格/源码、不新增文件、不提交与推送、不跑构建）。缺字段不得下发；子 agent 结论先由主 agent 按坐标复核、按 25.4 归并为“本方结论”，再按 25.1 判断本任务是否需要第 25 章复核——子 agent 之间不一致本身不触发 25.5 升级。
- **26.5 写者唯一（强制）**：读可并行 ≤4 路；其中**调用本地复核服务的并行度不得超过 2**（服务并发上限 2，第 3 路起排队，且并行时单请求耗时拉长 40%~100%），超出须错峰派发；**同一文件同一时刻只允许一个写者**，写与提交只由主 agent 或被明确授权的单一子 agent 执行。子 agent 不得改本文件、核心规格文件、`.uvprojx`/`.ioc`，不得提交或推送。并行只用于分摊读与机检，不用来分摊写冲突。
- **26.6 结论聚合**：子 agent 结论一律按“定向检索/逐行复核”证据级处理，主 agent须抽查关键坐标（打开对应行确认）；子 agent 之间冲突时按坐标回源裁决，**不以“多数 agent”定论**；只有本次任务属于 25.1 的两类审计（规则文件审核、按规则全面代码审计）时，才把聚合结果按第 25 章送本地模型复核，其他任务不送。
- **26.7 机检复用（增量）**：`audit_rules.ps1`/`rtos_guard.ps1` 的结论可按“文件哈希清单”复用，未改动文件沿用并在报告注明「沿用（hash 未变）」；“未改动”的证明：① 这些文件在 `git status` 中无修改、`git diff --stat` 为空；② 未跟踪文件与生成文件（`.map`、`version_generated.h`、`out/` 下的产物）以 SHA256 清单比对一致；拿不出该证明（含上一次会话遗留输出、他人改动、生成文件被重写）一律重跑。有改动文件、规则/板级配置/工程选项变动、换编译器时必须全量重跑，不得沿用旧结论。**审计开始时工作区已脏的口径（2026-12-11 所有者确认）**：审计/规则核对开始前工作区就存在未提交改动（含所有者本人在途改动、生成物、他人分支工作）时，报告必须：① 附 `git status --porcelain` 摘要，并逐条标明归属（本次任务改动／他人在途改动／生成物）；② 显式声明结论基于“工作区（脏）状态”，并列出哪些结论必须在提交后的干净树复现才算成立；③ 不得以脏状态下的机检或构建结果代替干净树基线，也不得因此跳过全量重跑；④ 结论若依赖未提交代码，须给出该代码的提交号，或声明“未入库、仅工作区可见”。
- **26.8 并行不降低验证等级**：并行读取与机检只省时间，不改变 0.4 证据口径——编译仍以 Keil 日志为准、上板仍须实测，不得以“多 agent 已核对”声称已验证。

