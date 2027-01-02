# 病历功能 UI 行为规格（全硬件板通用）— 覆盖 GDDC_PAGE_LIST_PATIENT 等 12 个病历相关页面

本文件固化 12 个病历相关页面（页面清单见第十六节 16.1）的**强制交互行为**，涵盖 `GDDC_PAGE_LIST_PATIENT` 的页码、搜索、关闭按钮、患者选择闭环、删除患者确认，`GDDC_PAGE_OPERATOR_USB` 及导出/导入确认页，`GDDC_PAGE_REVIEW_TREATMENT_NEW`/`GDDC_PAGE_REVIEW_TREATMENT_USER` 两个核对页的现场新建与只读确认保存，以及全部病历页面的**按键互锁**（第十六节）。任何 AI 维护这些页面前必须先读完本文件，并按此实现，不得擅自更改匹配口径、排序规则、显示格式、页面跳转出口、患者选择归属、删除确认流程与按键互锁规则。

> **适用范围（全硬件板通用）**：本规格不绑定任何具体 targetBoard 板，对仓库内全部硬件板（含主力板 `targetBoard_G5_TRI_A1_20260915` 与 `AI_RULES.md` 第 13 章第 1 条维护集合内的其他板）统一生效；其引用的 `GDDC_PAGE_*` 控件宏定义于全板共享的 `MainApp/dcHmiRes.h`，故规则对所有板具有同等约束力。停止维护板仅冻结代码改动，不改变本规格的适用效力。

> **层级关系**：本文件从属于仓库根目录 `AI_RULES.md`。`AI_RULES.md` 中的规则描述具有最高优先级；本文件是其在病历 HMI 交互上的具体规格补充，与 `AI_RULES.md` 冲突时一律以 `AI_RULES.md` 为准。

> **体例（强制）**：正文只写现行规则，不写规则的制定/修订时点与演进过程。规则的时点、演进与"曾经误用/旧口径"过程一律记入同目录《病历列表页UI规格_过程叙事归档_20261218.md》（`N26-xx` / `N27-xx`），正文只在必要处引条目号。正文中出现的日期仅限两类：界面示例里的时间戳、实测取证的日期。历史变更日志仍见《病历规格变更日志归档.md》，正文不再累积。

> **强制规格：导出后机内病历数据不清空。** 从设备导出病历到 U 盘后，机内患者表与治疗记录必须完整保留，不得删除或清空。本规则在本文件范围内强制，任何软件功能改动与页面文案不得违背；确需“导出后清空本机病历”时，必须**先修改本规格并经用户明确确认**，之后才允许进行软件修改。任何 AI 不得擅自在导出流程中加入清空逻辑（详见第八节）。
>
> **范围限定（所有者定案）**：本条与第八节约束的是“导出流程”与任何隐藏/间接清空；诊断页 `Clear EPROM` 是**明示全清入口**，语义为“清除 EPROM 内全部数据，包括机内病历”，其口径见第八节第 7 条，不属于本节禁止范围。

> **强制规格（本文件交互总纲；性别两键为所有者确认的例外）：当前 12 个病历页面的按键除三页性别两键外均为瞬变按钮（`button_style = 0`，编号 14/15/16/17/18/19/20/21/22/23/24/25）；三页性别两键（见本纲第 5 条与 17.4）为 `button_type = 1`、`button_style = 2`（按下置位，承认屏工程现状；目标风格由所有者确认）；将来若确需改回自锁，必须先修改本规格、由仓库所有者明确授权，并按第 9 章在 VisualTFT 中手工改按键类型，AI 不得自行改回。** 以下两种风格的语义与释放责任作为口径定义保留，供将来授权变更时直接引用：
> 1. 瞬变按钮（操作风格 `button_style = 0`）：手指按下上报 `state = 1`，手指松开时屏幕自身自动把按钮弹起并上报 `state = 0`；MCU 无需为“让按钮弹起”下发 `SetButtonValue(...,0)`，`state = 1` 分支执行业务动作，`state = 0` 分支用于解除按键互锁。
> 2. 自锁按钮（屏幕不会自行补发 `state = 0`）：按键在 `NotifyButton` 的 `state = 1` 分支、功能函数调用之后无条件调用 `treatmentReleaseButton(screen, control)`，由其**实时解除互锁**；该函数**不下发** `SetButtonValue(...,0)`——按键视觉复位一律由屏幕在手指松开时自行完成（`AI_RULES.md` 24.14② 禁止固件写 0 复位按键视觉，`treatmentHmi.c` 现实现即只调 `treatmentBtnLockRelease()`）；将来若确需启用自锁键，必须先修改本条并取得仓库所有者明确授权，再由驱动层单独下发复位帧。即使功能函数因空槽位、边界或忙状态提前 return（空操作），也必须释放，严禁出现“按下后无任何路径释放”的死锁。
> 3. 翻页键（`GDDC_PAGE_LIST_PATIENT_KEY_PAGE_UP`/`GDDC_PAGE_LIST_PATIENT_KEY_PAGE_DOWN`、`GDDC_PAGE_LIST_RECORD_KEY_PAGE_PREVIOUS`/`GDDC_PAGE_LIST_RECORD_KEY_PAGE_NEXT`）按各页面章节口径处理，并按边界收敛"显示+使能"：列表页 14 与记录页 16 同构——首页隐藏并禁用向前键、末页隐藏并禁用向后键（见 16.7）。
> 4. 校验类按键（如 `GDDC_PAGE_REGISTER_PATIENT_KEY_OK`、`GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_SAVE_RECORD`/`GDDC_PAGE_REVIEW_TREATMENT_USER_KEY_SAVE_RECORD`）输入非法时，在对应提示文本框显示英文错误并停留本页；其弹起与释放按该键所属风格（瞬变/自锁）的上述口径执行。
> 5. 三页性别选择改为"男/女两键互斥"（按键风格按所有者确认，承认屏工程现状）：`GDDC_PAGE_EDIT_PATIENT_KEY_MALE`/`GDDC_PAGE_EDIT_PATIENT_KEY_FEMALE`、`GDDC_PAGE_REGISTER_PATIENT_KEY_MALE`/`GDDC_PAGE_REGISTER_PATIENT_KEY_FEMALE`、`GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_MALE`/`GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_FEMALE` 三页两键实测与目标风格均为 `button_type = 1`（type=1 为按下/抬起均通知，以屏幕工程手动配置为准，禁止为对齐本规格反改屏幕工程按键类型）、`button_style = 2`（按下置位，承认屏工程现状），按下 `state = 1` 即由 `NotifyButton` 回写 `treatmentLog.gender`；两键的选中态由固件对选中键下发 `SetButtonValue(...,1)`、对另一键下发 `0` 表达（按下图形＝已选），互斥由固件保证。`GDDC_PAGE_REVIEW_TREATMENT_USER` 不设性别两键，性别以合并文本显示。原 `GDDC_PAGE_*_MENU_GENDER` 下拉菜单与 `GDDC_PAGE_*_TEXT_GENDER` 文本控件已废止，屏幕工程与固件均不得再引用（详见 17.4）。
> 6. 异步确认键 `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_OK`/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_OK` 按下只授权（`usbState` 6→7），实际 CSV 读写在 `listTreatmentUsbLoop` 完成后才释放；确认页被切走时由 loop 中止路径统一弹起（见 4.4、16.3）。
> 7. 各页面/控件当前究竟为瞬变还是自锁，以对应章节的具体规格为准；真实属性与手感最终由仓库所有者上板确认，AI 不做虚拟屏验证。

- 实现位置（按三层三文件组织，详见 `病历规格变更日志归档.md` 第 62 条）：
  - `MainApp/treatment.c/.h`：病历领域逻辑 + EPROM 存储（含断电原子提交、ID 回收、诊断），**不依赖 HMI**；可调配置经 `AppConfig.h`。
  - `MainApp/treatmentCsv.c/.h`：病历 U 盘 CSV 数据层，经 `treatmentReportProgress` 进度回调上报，**不直接调 HMI**。
  - `MainApp/treatmentHmi.c/.h`：病历全部 HMI 交互（过滤/排序/刷新/各页面与弹窗），含进度回调适配；按键通知仍在 `dcHmiNotifyButton.c`、文本输入在 `dcHmiNotifyText.c`，经本头调用。
- 控件 ID 定义：`MainApp/dcHmiRes.h`
- 列表页病历容量只用进度条 `GDDC_PAGE_LIST_PATIENT_PROGRESS_CAPACITY`（控件 50）表达，口径见第十八节；原容量文本控件 `TEXT_CAPACITY`（历史控件号 16；该号现已归搜索框，见下句）已删除，不得恢复。**控件编号一律以屏幕工程 `GDDC_PAGE_LIST_PATIENT.tft` 实测 id 为准**：搜索框 `GDDC_PAGE_LIST_PATIENT_TEXT_SEARCH_NAME` 为 **16**、页码文本框 `GDDC_PAGE_LIST_PATIENT_TEXT_PAGE_NUM` 为 **17**，18/19 号为空号——删除容量文本后屏幕工程并未顺移编号；固件一律引用宏，不得写死数字。
- 每页固定显示 `LIST_TREATMENT_WINDOW_SIZE = 5` 个患者；**记录数**无任何业务硬上限（只受患者表与记录表之间的剩余空间 `FreeBytesPR` 以及病历区块物理容量约束，动态致密增长）；**患者数**受 `TREATMENT_PATIENT_VIEW_CAP`（与 HMI 静态索引数组等长，见 `AI_RULES.md` 14.4）与区块物理容量双重约束——视图上限由 `TREATMENT_PATIENT_VIEW_CAP` 决定，写入侧各路径（手动新建、U 盘导入等）均须各自校验该上限，不得让运行期容量决定静态数组尺寸。RAM 侧不恢复按业务上限定尺寸的整行大数组，仅保留：
  - **紧凑排序索引** `sortedIndex`（`uint16`，2 字节/患者，按物理容量 `TREATMENT_PHYSICAL_PATIENT_CAP` 定尺寸，最坏 4642 字节 = 2321 项 × 2 字节），只存全局索引、不存整行；翻页/选择经该索引 O(1) 定位。
  - **RAM 排序键 + 患者表批量读**：重建时用 `treatmentPatientReadRows()` 分块连续批量读患者表（每块 16 行、1 次 FRAM 事务，地址自增），把命中患者的“全局索引 + 姓名”写入固定大小的 `ramKeys`（256 个），随后在 RAM 内纯 CPU 堆排序、排序过程零 FRAM 回读，再生成 `sortedIndex`。命中数超过 256 时自动回退到 FRAM 堆排序（正确、仅更慢）——这是 RAM 策略阈值，不是业务上限，不限制写入。
  - 记录侧仍用 2 字节 id 轻读（替代整行 28 字节），完整行仅在渲染时才读。

---

## 一、页码文本框 GDDC_PAGE_LIST_PATIENT_TEXT_PAGE_NUM（控件 ID 17）

1. 显示当前窗口在“过滤后患者视图”中的页码，**格式固定为 `PAGE 当前页/总页数`**，例如 `PAGE 2/3`。
2. 总页数 = `ceil(filteredCount / 5)`（整数向上取整）；**空视图（0 个患者）强制按 1 页显示，输出 `PAGE 1/1`，严禁出现 `0/0`**。
3. 当前页 = `topIndex / 5 + 1`。
4. `topIndex` 必须恒为 5 的整数倍（整页对齐）：任何路径改完 `topIndex` 后，由 `listTreatmentClampWindow` 先向下对齐到整页边界、再夹到合法上限 `listTreatmentGetMaxTop()`，保证页码与窗口位置一致、且“上一页/下一页”按钮不会失效。
5. 所有会改变窗口或过滤的路径（翻页、搜索、新建、删除、U 盘导入、返回列表）都必须调用 `refreshListTreatmentDisplay()`，以同步刷新该文本框。
6. **U 盘导入（整体替换 EPROM）后必须先重建过滤**：导入会清空并改写全部患者/记录，RAM 中的 `filteredCount`、`sortedIndex`、`ramKeys` 是导入前的旧值；从 USB 流程返回列表页（`listTreatmentOperatorUsbBack`）时必须先 `listTreatmentRebuildFilter()`（按当前 `findText` 重建，保留搜索与窗口）再 `refreshListTreatmentDisplay()`，否则会显示空白/旧数量，只能关闭重进才正常。

---

## 二、搜索框 GDDC_PAGE_LIST_PATIENT_TEXT_SEARCH_NAME（控件 ID 16）与姓名列 TEXT_NAME_0–4

1. **前缀匹配、大小写敏感（不忽略大小写）**：搜索框输入按姓名前缀**逐位直接比较**，任一位大小写不同即不匹配，输入字母全部命中才匹配；空串 = 不过滤、显示全部患者。
   - 输入小写 `l` 只命中小写 l 开头的姓名，**不**命中大写 `L` 开头；输入 `li` 只命中 `li` 开头的姓名。
   - 实现沿用 `listTreatmentMatchFind`，比较时直接 `name[i] != findText[i]`，不做大小写归一。
2. **大小写敏感的 ASCII 字典序全序排序**：命中结果必须先按字符原始值（ASCII）排序，再写入 `GDDC_PAGE_LIST_PATIENT_TEXT_NAME_0–4`：
   - 从第一个不同的字符位决定先后，**大写字母（A–Z，码值 65–90）整体排在小写字母（a–z，97–122）之前**；短名先结束（如 `li` 排在 `linqing` 之前）。
   - 姓名比较沿用 `listTreatmentCompareName`，直接按原始字节 `(uint8_t)` 比较，不做大小写归一；姓名完全相同时，由 `listTreatmentOrderCmp` 再按患者原始存储索引决定先后。即排序键为“姓名 → 原始存储索引”的**全序键**，以原始索引为最终 tie-break，保证结果唯一确定；大顶堆排序本身不要求稳定，全序键已消除并列，无需依赖排序算法的稳定性。
3. **多字母前缀**：先按输入的多个字母过滤，再按其后一位字母继续字典序比较；本质仍是“前缀匹配 + 全名字典序”。
4. **患者表批量读 + RAM 内排序，翻页/选择零重扫**：`listTreatmentRebuildFilter()` 用 `treatmentPatientReadRows()` 分块连续批量读患者表（每块 16 行、单次 FRAM 事务、地址自增，替代逐行各一次事务），单遍把命中患者的全局索引收集到 `sortedIndex`、并把“全局索引 + 姓名”写入 RAM 键 `ramKeys`。命中数 ≤ 256 时由 `listTreatmentSortKeys()` 做**原地大顶堆排序**（无递归、栈占用恒定，纯内存比较、零 FRAM 回读，O(N log N)），再生成 `sortedIndex`；超过 256 则回退 `listTreatmentSortIndices()` 的 FRAM 堆排序。此后任意翻页、选择都直接经 `sortedIndex` O(1) 定位，不再重复扫描；仅在数据变化（新建/删除/U 盘载入）或查找字母变化时才重建。256 是 RAM 策略阈值而非业务上限，写入不受限。

### 标准示例（5 个用户：linqing, lijing, ksfjing, harqig, larsein）

| 搜索输入 | TEXT_NAME_0–4 显示顺序 |
|---|---|
| `l` | larsein, lijing, linqing |
| `k` | ksfjing |
| `h` | harqig |
| `li` | lijing, linqing |
| `lin` | linqing |
| `la` | larsein |
| 空串 | 全部患者，按字典序 |
| `L`（大写） | 无匹配（5 个用户均为小写，大小写敏感） |

**大小写混合排序补充**：若同时存在 `Linqing`、`lijing`、`Ksfjing`，空串（显示全部）时按 ASCII 码值排序为 `Ksfjing`（K=75）、`Linqing`（L=76）、`lijing`（l=108），即大写开头者整体排在小写开头者之前。

---

## 三、关闭按钮 GDDC_PAGE_LIST_PATIENT_KEY_CLOSE（控件 ID 38）

1. 点击该按钮必须回到待机页 `GDDC_PAGE_STANDBY`，不得跳到其他页面、也不得仅关闭弹窗而停留原页。
2. `GDDC_PAGE_STANDBY` 是板级别名，由各板自己的 `config/<板型>/AppConfig.h` 映射到该板的具体待机页（如 G5 工程 `config/G5_TRI_A1_20260915/AppConfig.h` 映射为 `GDDC_PAGE_STANDBY_DUAL_1470_635`）；维护时一律引用 `GDDC_PAGE_STANDBY`，不要硬编码具体板型待机页。
3. 实现统一走 `returnStandbyDisplay()`：把状态机切回 `FSMSTEP_STANDBY`、显式写入 `NVRAM0[EM_DC_PAGE] = GDDC_PAGE_STANDBY`，先 `updateStandbyDisplay()` 预刷新再 `SetScreen()`，避免目标页控件残留。
4. 本要求为**强制规格，任何时刻打开/维护此页都必须保留此行为**，不得改为返回其他页面或删除该退出出口。

---

## 四、USB 操作页 GDDC_PAGE_OPERATOR_USB（页面 ID 20）与导出/导入确认页（页面 ID 21/22）

### 4.0 操作页 GDDC_PAGE_OPERATOR_USB（页面 ID 20）

本节为**新增强制规格**，与旧描述冲突时以本节为准。控件编号必须与屏幕工程 `vTFT_HMI/GDDC_PAGE_OPERATOR_USB.tft` 完全一致（`GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY` = 1、`GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY_USB` = 2、`GDDC_PAGE_OPERATOR_USB_KEY_SAVE_UDISK` = 3、`GDDC_PAGE_OPERATOR_USB_KEY_LOAD_UDISK` = 4、`GDDC_PAGE_OPERATOR_USB_KEY_CLOSE` = 5）；若宏值被改成 10/11/12 等与屏幕工程不符的编号，按键事件无法命中，表现为按键无响应。

1. 列表页 `GDDC_PAGE_LIST_PATIENT_KEY_USB_TRANSFER`（控件 40）按下（`state = 1`）调用 `enterOperatorUsbPage()`：置 `NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_LIST_TREATMENT`、`NVRAM0[EM_DC_PAGE] = GDDC_PAGE_OPERATOR_USB`，先 `refreshOperatorUsbDisplay()` 预刷新本页控件，再 `SetScreen(GDDC_PAGE_OPERATOR_USB)`，避免上一页控件残留。
2. `GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY`（控件 1）显示机内病历储存概况，**文本控件内的显示内容一律英文**（英文显示为全工程至高规格，适用范围与人工授权要求见根目录 `AI_RULES.md`），格式固定为 `Existing patients: X, total treatment records: Y`，即“现有患者数量X，累计历史治疗记录Y”的英文表述：
   - `X` = `treatmentEpromGetPatientCount()`，机内去重患者数；
   - `Y` = `listTreatmentGetCount()`（即 `NVRAM0[DM_TREATMENT_NUM]`，负值防御返回 0），累计历史治疗记录数。
   - 该文本框在进入本页与页面冷加载完成时都必须刷新，不受列表页搜索过滤影响（全局口径）。
   - 文案为纯 ASCII，不存在屏幕字库中文编码（GB2312/UTF-8）不匹配导致乱码的风险。
3. `GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY_USB`（控件 2）在进入本页时显示 U 盘在位状态：`USB disk ready for patient record transfer.` / `No USB disk detected.`（完整英文句，纯 ASCII）；导出/导入完成后显示本次结果，从确认页取消返回时清空。其内容统一由 `listTreatmentCtx.usbText` 维护、经 `refreshOperatorUsbDisplay()` 下发，页面冷加载重发同一内容，不会被在位状态覆盖；从列表页重新进入本页时才恢复为在位状态。
4. `GDDC_PAGE_OPERATOR_USB_KEY_SAVE_UDISK`（控件 3）按下调用 `listTreatmentSaveUsbStart()`，进入导出确认页 `GDDC_PAGE_OPERATOR_USB_SAVE`，不得直接读写 U 盘。
5. `GDDC_PAGE_OPERATOR_USB_KEY_LOAD_UDISK`（控件 4）按下调用 `listTreatmentLoadUsbStart()`，进入导入确认页 `GDDC_PAGE_OPERATOR_USB_LOAD`，不得直接覆盖机内病历。
6. `GDDC_PAGE_OPERATOR_USB_KEY_CLOSE`（控件 5）按下调用 `listTreatmentOperatorUsbBack()`：不改动 EPROM，置 `NVRAM0[EM_DC_PAGE] = GDDC_PAGE_LIST_PATIENT`，刷新列表后 `SetScreen(GDDC_PAGE_LIST_PATIENT)`，返回上一级病历列表页。
7. 进入本页时 `usbState` 必须为 0（空闲），否则触摸总闸会屏蔽按键。

### 4.1 确认页通用约定

导出确认页 `GDDC_PAGE_OPERATOR_USB_SAVE` 与导入确认页 `GDDC_PAGE_OPERATOR_USB_LOAD` 分别独立，由 `listTreatmentCtx.usbOp` 区分流程（`1` = 导出 SAVE，`2` = 导入 LOAD）；两个确认页上的文字按根目录 `AI_RULES.md` 至高规格**一律英文显示**。`GDDC_PAGE_OPERATOR_USB_KEY_SAVE_UDISK` / `GDDC_PAGE_OPERATOR_USB_KEY_LOAD_UDISK` **都不立即读写 U 盘**，先进入对应确认页。

### 4.2 导出 SAVE（usbOp = 1，点 GDDC_PAGE_OPERATOR_USB_KEY_SAVE_UDISK）

1. 本页只刷新一个动态文本框（屏幕工程该页只有控件 1）：标题 `Export Patient Backup?` 与提示 `Device records will be retained. Any existing patient backup on the USB drive will be replaced.` 已烧进背景图 `Images\P21\21_USB_SAVE_0.png`，固件不得再向控件 2/3/4 写入；`GDDC_PAGE_OPERATOR_USB_SAVE_TEXT_SUMMARY_1/2/3` 三个宏已随屏幕工程导出删除（当时工程内 2/3/4 已是空号），不得恢复。
   - `GDDC_PAGE_OPERATOR_USB_SAVE_TEXT_SUMMARY_0`（控件 1，动态）：`Export X patients and Y records to USB?`
     - “确认将机内共 X 位患者、Y 条治疗记录导出至 USB？”（句中 records 即治疗记录，与导入页句式一致）
     - 文案长度限制（强制）：控件 602px 宽、`font = 6`（2027-01-02 读 `.tft` 实测：`GDDC_PAGE_OPERATOR_USB_SAVE_TEXT_SUMMARY_0` 为 602×35、位置 (208,222)、`text_align = 0` 左对齐），字号按 20px 等宽字体（10px/字符）假设，单行约 59 字符上限（`[代码推算]`：602 px ÷ 10 px/字符 = 60.2，取 59 留 1 位余量；10 px/字符为屏工程 20 px 等宽字体的等宽假设，字号实测待确认），超过即被截断；当前文案双 4 位数也仅 46 字符，后续改文案不得超出该上限。
     - `X` = 机内患者数 `treatmentEpromGetPatientCount()`；`Y` = 机内治疗记录数 `listTreatmentGetCount()`（即 `NVRAM0[DM_TREATMENT_NUM]`，负值防御返回 0），取**进入本页时**的机内当前值。
2. `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_CANCEL`（控件 10）：取消写入，不修改 U 盘与机内 EPROM，返回操作页 `GDDC_PAGE_OPERATOR_USB`，并**清空**该页 `GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY_USB`（写空串）；该页 `GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY` 保持进入本页前显示的内容不变。
3. `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_OK`（控件 11）：授权把机内病历转换成 CSV 写入 U 盘，复用 `treatmentLogSaveToUdisk`，文件名由 `TREATMENTLOG_FILENAME` 宏指定（`/treatment_v1.csv`，覆盖同名文件）；实际写入在 `listTreatmentUsbLoop` 中执行一次，不在按键回调里阻塞。
4. 写入完成后自动返回 `GDDC_PAGE_OPERATOR_USB`，并在 `GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY_USB`（控件 2）显示本次备份概况：
   - 成功：`USB backup: X patients, Y treatment records`
     - `X` = 机内患者数 `treatmentEpromGetPatientCount()`；`Y` = 本次实际写入 U 盘的治疗记录数 `listTreatmentCtx.usbCount`。
   - 失败按错误码显示完整英文句（完整英文句）：
     - `TREATMENT_USB_ERR_MOUNT`（无盘/挂载失败/写中途拔出）：`USB disk not detected or removed. Export cancelled.`
     - `TREATMENT_USB_ERR_EMPTY`（机内无病历）：`No device records to export.`
     - `TREATMENT_USB_ERR_OPEN`（U 盘上无法创建临时文件）：`Cannot create the backup file on the USB disk.`
     - 其他 `IO`/`FORMAT`（写入或改名失败）：`Export failed. Existing USB backup was preserved.`
5. 结果栏内容统一保存在 `listTreatmentCtx.usbText`，由 `refreshOperatorUsbDisplay()` 下发；因此回到操作页后的页面冷加载刷新不会把结果覆盖成在位状态提示。重新从列表页进入操作页时，`usbText` 恢复为 U 盘在位状态（`USB disk ready for patient record transfer.` / `No USB disk detected.`）。
6. 导出流程**只写 U 盘、不删除机内病历**（强制规格，见第八节，优先于任何功能改动）；确认页只提示 U 盘原有备份将被替换，**不得出现任何“设备档案将被清除”的文案**，也不得据此实现清空。

### 4.3 导入 LOAD（usbOp = 2，点 GDDC_PAGE_OPERATOR_USB_KEY_LOAD_UDISK）

1. 本页只刷新一个动态文本框（屏幕工程该页只有控件 1）：标题 `Replace Device Records?` 与提示 `Existing device records will be replaced. Export them to another USB drive first if needed. This action cannot be undone.` 已烧进背景图 `Images\P22\20_USB_LOAD_0.png`，固件不得再向控件 2/3/4 写入；`GDDC_PAGE_OPERATOR_USB_LOAD_TEXT_SUMMARY_1/2/3` 三个宏已删除（工程内 2/3/4 为空号），不得恢复。`X`/`Y` 取**进入本页时**的机内当前值。
   - `GDDC_PAGE_OPERATOR_USB_LOAD_TEXT_SUMMARY_0`（控件 1，动态）：`Replace X patients and Y records with USB backup?`
     - “确认用 USB 备份替换设备中 X 位患者、Y 条治疗记录？”（`X`/`Y` 均为**机内**现有数量，U 盘备份内容由回读核对保证一致）
     - 文案长度限制（强制）：控件 611px 宽、`font = 6`（2027-01-02 读 `.tft` 实测：`GDDC_PAGE_OPERATOR_USB_LOAD_TEXT_SUMMARY_0` 为 611×35、位置 (209,278)、`text_align = 0` 左对齐），字号按 20px 等宽字体（10px/字符）假设，单行约 60 字符上限（`[代码推算]`：611 px ÷ 10 px/字符 = 61.1，取 60 留 1 位余量；10 px/字符前提同上，字号实测待确认），超过即被截断；当前文案双 4 位数也仅 55 字符，后续改文案不得超出该上限。
     - `X` = 机内患者数 `treatmentEpromGetPatientCount()`；`Y` = 机内治疗记录数 `listTreatmentGetCount()`（即 `NVRAM0[DM_TREATMENT_NUM]`，负值防御返回 0）。
2. `GDDC_PAGE_OPERATOR_USB_LOAD_KEY_CANCEL`（控件 10）：取消载入，不读写 U 盘、不修改机内 EPROM，返回操作页 `GDDC_PAGE_OPERATOR_USB`（与导出共用 `listTreatmentUsbCancel()`，返回时同时清空该页 `GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY_USB`）。
3. `GDDC_PAGE_OPERATOR_USB_LOAD_KEY_OK`（控件 11）：授权从 U 盘读取由 `TREATMENTLOG_FILENAME` 宏指定文件名的 CSV（`/treatment_v1.csv`）并载入本机病历空间，复用 `treatmentLogLoadFromUdisk`；实际读写在 `listTreatmentUsbLoop` 中执行一次，不在按键回调里阻塞。**授权后该键立即 `SetControlEnable(...,0)` 物理禁用，读取过程中重复按下不产生任何通知；读取与回读核对完成、恢复使能后才返回操作页**（见 4.4）。
4. 载入完成后自动返回 `GDDC_PAGE_OPERATOR_USB`，**必须再回读核对**：`treatmentLogVerifyUdisk()` 重新打开 U 盘同一 CSV，按索引逐条与本机 EPROM 病历比较全部字段（ID/姓名/性别/年龄/功率/波长/方案/能量/治疗时间），并要求 U 盘数据行数与机内条数完全一致。`GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY_USB`（控件 2）按下述口径显示：
   - 载入成功**且**回读比较完全相同：`Backup imported from USB. Device records have been replaced.`（“已从 USB 导入备份，设备档案已替换。”）
   - 已写入但回读比较存在差异（行数不一致、任一字段不同、U 盘拔出）：`Backup verification failed. Please retry the import.`
   - 按失败原因显示明确英文提示（便于操作者区分“无盘 / 无文件 / 文件非法 / 读写中断”）：
     - `TREATMENT_USB_ERR_MOUNT`（U 盘不在位/挂载失败/预检或写中途拔出）：`No USB disk detected. Import cancelled.`（预检阶段返回，机内病历不变）
     - `TREATMENT_USB_ERR_OPEN`（U 盘无 `TREATMENTLOG_FILENAME` 指定文件）：`No backup file found on the USB disk.`
     - `TREATMENT_USB_ERR_FORMAT`（文件存在但无有效数据行、表头/字段非法）：`Invalid backup file. Import cancelled.`
     - `TREATMENT_USB_ERR_WRITE_ABORT`（已清空机内区块后，写入段因拔盘/读失败/写失败/行非法/计数不符中断）：`Import failed. Device records were cleared; retry.`（已回滚为空病历，计数与 EPROM 一致）
     - `TREATMENT_USB_ERR_IO`（预检读错误；或清空/回滚本身失败，无法保证空病历一致态）：`Import failed. Check the USB disk and retry.`
     - 其他未分类错误：`USB backup import failed!`
   - **机内数据边界（强制）**：`OPEN`/`FORMAT`/`MOUNT`（预检前）与预检 `IO` 均在执行 `treatmentEpromClear()` 之前返回，机内病历逐字节不变；进入写入段后发生任何中断统一返回 `WRITE_ABORT`，并在数据层把机内区块再次清空、`DM_TREATMENT_NUM=0`，杜绝“旧数据已清空 + 部分新数据”的半写入态；若回滚清空本身失败则返回 `IO`，此时界面只提示检查 U 盘后重试，不声称数据未变。若全部记录写完但回读核对因拔盘失败，则保留完整导入数据并按核对失败提示，不回滚。
   - `NO FILE` / `BAD FILE` / `USB IMPORT FAILED` 等缩写文案不得使用；不得回到单一笼统提示，也不得中英文混排。
5. 结果栏内容同样存入 `listTreatmentCtx.usbText`，由 `refreshOperatorUsbDisplay()` 下发，回到操作页后的冷加载刷新不会覆盖结果；返回时操作页 `GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY` 按载入后的机内数量刷新。

### 4.4 通用触摸与状态约束

1. 确认页等待期间（状态 6）只放行本页 `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_CANCEL`/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_CANCEL` 与 `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_OK`/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_OK`，读写执行期间（状态 7）屏蔽一切触摸。
2. **读写期间确认页两键必须物理禁用（强制）**：`listTreatmentUsbConfirm`（状态 6→7）在切页前对本页 `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_OK`/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_OK`（控件 11）、`GDDC_PAGE_OPERATOR_USB_SAVE_KEY_CANCEL`/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_CANCEL`（控件 10）下发 `SetControlEnable(...,0)`（CANCEL 同时先 `SetButtonValue(0)`），使读写过程中即使反复按下也不产生任何触摸通知——既禁止中途取消，也禁止重复按确认键持续下发 `state=1`。读取/写入完成后，在返回操作页之前先弹起确认键、解除互锁，并对两键 `SetControlEnable(...,1)` 恢复使能，再 `SetScreen` 回操作页。
3. 确认/取消回调导出/导入通用：`listTreatmentUsbConfirm`（状态 6→7）、`listTreatmentUsbCancel`（状态 6→0 回操作页）。
4. 若确认页被别处切走（如关机确认/休眠），轮询检测到当前页不符即放弃本次流程、弹起两键并恢复使能后退出忙状态，避免触摸被永久屏蔽。

### 4.5 进度条控件（PROGRESS，起始值 0、终止值 100，强制规格）

两个确认页各有一个进度条控件，屏幕工程中类型为 `progress`，起始值 `min_value = 0`、终止值 `max_value = 100`、初始值 `value = 0`，禁止滑动（`enable_sliding = 0`，只读显示、不接受触摸拖动）；固件经 `SetProgressValue` 下发 0–100 的整数百分比，控件按起始/终止值自行换算填充长度，固件不做浮点运算。**读写期间 MCU 不重发刷新**：进度值按本节序列逐段下发、由屏侧自行换算显示；“进度动画持续刷新”属另行授权事项，见 §4.6 第 10 条。

1. `GDDC_PAGE_OPERATOR_USB_SAVE_PROGRESS_SDISK`（控件 20，导出确认页 `GDDC_PAGE_OPERATOR_USB_SAVE`）：关联介质校验与机内病历写入 U 盘 CSV 的进度，分两段映射、全程不回退，边界由 `TREATMENT_USB_EXPORT_PRECHECK_END = 20` 固化：
   - 进入确认页（`enterOperatorUsbConfirmPage`）与 `treatmentLogSaveToUdisk` 开始前各下发一次 0，等待确认期间显示 0%；
   - 介质校验段（0–20%）：确认 U 盘在位（MSC 单元就绪）→ 挂载共享卷 → 读取剩余空间并核对可容纳“表头 + 全部病历单行最坏 512 字节”的容量（512 = 单行序列化缓冲 `treatmentCsvLineBuf` 容量，`treatmentCsv.c:36`；导出侧 `needBytes` 亦按该容量估算，`:305`。`[代码推算]`）；过程中依次下发 0、5、10、20%，校验失败停在当前值并进入错误提示；
   - 写入段（20–100%）：打开临时文件、写入表头后从 20% 起，每成功 `f_write` 一条病历记录按 `20 + written * 80 / count` 下发（上限 99%）；全部记录关闭并完成原子改名（临时文件→正式文件）后才到 100%。`count` 为机内病历总数（已保证非 0）。导出不做回读核对，故无独立核对段；写入失败只清理临时文件，旧正式文件保持原样。
2. `GDDC_PAGE_OPERATOR_USB_LOAD_PROGRESS_LDISK`（控件 20，导入确认页 `GDDC_PAGE_OPERATOR_USB_LOAD`）：同时关联 U 盘读取与软件处理（含回读核对），分三段映射、全程不回退，进度边界由 `TREATMENT_USB_PROGRESS_PRECHECK_END = 30`、`TREATMENT_USB_PROGRESS_WRITE_END = 70`、`TREATMENT_USB_PROGRESS_VERIFY_END = 100` 固化：
   - 进入确认页与 `treatmentLogLoadFromUdisk` 开始读取前各下发一次 0；
   - 预检段（0–30%，第一遍只读校验、统计 `validCount`）：每读一行按文件读取位置 `f_tell / f_size` 映射（`f_tell * 30 / fileSize`），读到文件末尾到 30%；
   - 写入段（30–70%，第二遍 `treatmentEpromWriteAt` 写机内）：每写入一条按 `written / validCount` 映射（`30 + written * 40 / validCount`），与预检末尾 30% 衔接，写完最后一条到 70%；
   - 核对段（70–100%，`treatmentLogVerifyUdisk` 重新挂载 U 盘、逐行回读并与机内 EPROM 逐字段比较）：每核对一条按 `i / localCount` 映射（`70 + i * 30 / localCount`），最后一条核对完到 100%。此段把原本无进度反馈的软件核对纳入进度条，消除“到 100% 后仍长时间等待”的空档。
3. 100% 完成停留：状态 7 执行完毕（进度条到 100%）后，`listTreatmentUsbLoop` 记录 `usbDoneTick = HAL_GetTick()` 并切到状态 8（完成态），不立即切页；状态 8 非阻塞轮询，经过 `CONFIG_USB_DONE_HOLD_MS`（默认 1000 毫秒）后，才按本确认页（SAVE 或 LOAD：两页共用控件 ID，源码按 `usbOp` 选择 `confirmPage`）恢复 OK/CANCEL 使能并 `SetScreen` 切回 `GDDC_PAGE_OPERATOR_USB`。停留期间触摸保持屏蔽（状态非 0），导入/导出统一走该停留；若停留期间页面被别处切走，函数开头的中止分支同样弹起按键、恢复使能并复位状态。
4. 进度条仅在确认页可见期间更新；流程结束切回操作页后，下次进入确认页由 `enterOperatorUsbConfirmPage` 重新清零，不残留上一次的 100%。错误中止时进度条停在当前值，随页面切走并在下次进入时清零，不影响错误提示。

### 4.6 读/写阶段 U 盘异常处理（强制规格）

1. **在位轮询**：`treatmentLogSaveToUdisk` 的写记录循环与 `treatmentLogLoadFromUdisk` 的写机内循环，每处理一条前调用 `treatmentUsbDiskPresent()`；返回 0 立即中止。拔盘不等同于普通 `IO`，导出/导入分别按 `MOUNT`（预检/写入中止）与 `WRITE_ABORT`（清空后写入中止）上报。
2. **预检真错误判定（强制）**：导入第一遍 `f_gets` 返回 NULL 可能是正常 EOF，也可能是拔盘/读错误；必须在该循环结束后检查 `f_error(&file)` 与 `treatmentUsbDiskPresent()`。任一项异常即中止，**不得执行 `treatmentEpromClear()`**，防止把半份文件当完整备份覆盖机内数据。
3. **导出原子性**：导出始终写临时文件 `TREATMENTLOG_TEMP_FILENAME`，全部写完关闭后才 `treatmentUsbReplaceExport()` 原子改名。写表头/写记录/关闭/改名任一步失败或中途拔盘：删除临时文件、不触碰正式文件与机内 EPROM，结果栏按 4.2 第 4 条提示 `Export failed. Existing USB backup was preserved.` 或 `USB disk not detected or removed. Export cancelled.`。
4. **导入回滚**：`treatmentEpromClear()` 成功后进入写入段，此后任何中断（拔盘、`f_gets` 读失败、`f_write`/`treatmentEpromWriteAt` 失败、行解析防御失败、写入条数少于预检 `validCount`、写完后 `treatmentEpromGetCount()` 与条数不符）统一执行：
   - `NVRAM0[DM_TREATMENT_NUM] = 0`；
   - 再次调用 `treatmentEpromClear()`，把已写入的部分记录清掉；
   - 返回 `TREATMENT_USB_ERR_WRITE_ABORT`，结果栏显示 `Import failed. Device records were cleared; retry.`。
   目的：机内只允许“完整旧数据”或“完整新数据”或“空病历”三种状态，禁止半写入态进入列表与后续治疗。
5. **全部写完但核对失败**：若 `written == validCount` 且计数一致，导入数据完整；随后 `treatmentLogVerifyUdisk()` 因拔盘/文件不可读失败时**不得回滚清空**，保留完整导入数据并提示 `Backup verification failed. Please retry the import.`。
6. **进度条**：中止时停在当前百分比，不强行置 100%；错误提示与实际机内状态以本条为准。
7. **卷访问互斥（加固）**：导入 `treatmentLogLoadFromUdisk` 与核对 `treatmentLogVerifyUdisk` 的公开入口都必须先取 `sPlcUsbLock`（最多等 3 秒），与 CLI `disk`/`dir`/`copy` 等磁盘命令共用同一把锁；等锁超时按 `IO` 返回，不得无锁并发访问同一 `USBHFatFS`（FatFs 非可重入）。
8. **挂载等待上限（加固）**：`USBH_FatFsMount()` 等待其他任务释放 `s_usbhMountBusy` 的循环增加 20 秒上限，超时返回 `FR_NOT_READY`，调用方按 `MOUNT`/`IO` 提示；禁止无限等锁导致主循环永久卡死。
9. **最坏阻塞边界**：底层 `USBH_MSC_Read/Write` 对每次传输有 `10000 ms × 扇区数` 超时，且 U 盘拔出会置 `PortEnabled=0` 立即返回；FatFs 单次调用有界，导入/导出循环在每次记录前后还会检查在位。因此任何 USB 异常最终都会返回错误码并回到操作页，不会永久挂死。
10. **UI 同步锁死口径（所有者确认，强制）**：U 盘导入/导出/核对执行期间**允许整个 UI 锁死**——主循环同步执行 CSV 读写，界面可不刷新、触摸与按键可不响应，直到操作完成或返回错误码；该现象不属于死机，不得因此改为异步或多任务架构，也不得把“界面长时间无响应”当作缺陷。唯一强制要求是：操作必须有界并最终返回、把错误显示到结果栏、恢复页面与按键使能，禁止永久挂死。若后续确需进度动画持续刷新，须另行授权并重做任务模型。

---

## 五、患者选择闭环（`GDDC_PAGE_STANDBY_KEY_ENTER_TREATMENT` / `GDDC_PAGE_LIST_PATIENT_KEY_SELECT_PATIENT_0–4` / `GDDC_PAGE_STANDBY_TEXT_PATIENT_NAME`）

本部分固化“待机页进入列表 → 选中患者 → 自动返回待机并显示患者名 → 后续病历归属该患者”的完整闭环。涉及控件：待机页 `GDDC_PAGE_STANDBY_KEY_ENTER_TREATMENT`（控件 46）、待机页 `GDDC_PAGE_STANDBY_TEXT_PATIENT_NAME`（控件号随待机页变体而异，**不得写死**：2027-01-02 读 `vTFT_HMI` 工程 XML 实测——`STANDBY_TRI_1470_980_635`（G5 主力板）、`STANDBY_DUAL_1940_635`、`STANDBY_DUAL_450_980` 为 **3**；`STANDBY_DUAL_1470_635`、`STANDBY_TRI_1940_1470_635` 为 **39**；`STANDBY_MP` 无该控件。固件一律引用宏，见 5.3 第 4 条）、列表页 `GDDC_PAGE_LIST_PATIENT_KEY_SELECT_PATIENT_0–4`（控件 20–24）。

### 5.1 待机页进入列表页（已实现，必须保留）

1. 在待机页点 `GDDC_PAGE_STANDBY_KEY_ENTER_TREATMENT`（控件 46），按钮回调只置标志 `R_STANDBY_KEY_ENTER_LIST_TREATMENT_DOWN`。
2. 主循环待机状态机检测到该标志后：置 `FSMSTEP_LIST_TREATMENT`、`NVRAM0[EM_DC_PAGE] = GDDC_PAGE_LIST_PATIENT`，先 `enterListTreatmentPage()` 重建患者视图并刷新，再 `SetScreen(GDDC_PAGE_LIST_PATIENT)`，随后清除进入标志。
3. 该入口行为为强制规格，不得改为直接进编辑页或其他页面。

### 5.2 列表页选中患者并自动返回待机页

1. 点 `GDDC_PAGE_LIST_PATIENT_KEY_SELECT_PATIENT_0–4`（控件 20–24）调用 `listTreatmentSelect(slot)`，其中 `slot = control_id - GDDC_PAGE_LIST_PATIENT_KEY_SELECT_PATIENT_0`（取值 0–4），分别对应窗口内 `GDDC_PAGE_LIST_PATIENT_TEXT_NAME_0–4` 的患者。
2. `slot` 越界（`>= 5`）直接返回；对应视图位置 `viewPos = topIndex + slot` 若 `>= filteredCount`（空槽位）则不响应。
3. 命中有效患者时，`listTreatmentSelect` 必须依次完成：
   - 置 `selectedIndex = viewPos` 记录列表内选中位置；该字段仅作内部状态使用，不再驱动 `GDDC_PAGE_LIST_PATIENT_KEY_SELECT_PATIENT_0–4` 按钮高亮。
   - 经 `listTreatmentGetViewPatient(viewPos, &pat)`（经紧凑索引 `sortedIndex[viewPos]` O(1) 定位全局索引，再单次回读整行）解析出患者原始记录，把稳定患者编号缓存到 `listTreatmentCtx.selectedPatientId`、姓名缓存到 `listTreatmentCtx.selectedPatientName`。
   - **自动返回待机页**：统一走 `returnStandbyDisplay()`（切回 `FSMSTEP_STANDBY`、`SetScreen(GDDC_PAGE_STANDBY)`），不得停留在列表页，也不得进入编辑页。

### 5.3 待机页 TEXT_PATIENT_NAME 显示选中患者名

1. 待机页患者名由 `updateStandbyDisplay()` 统一刷新（`returnStandbyDisplay()` 会先调用它预刷新），保证任何路径回到待机页显示都一致：
   - `selectedPatientId != 0`（已选患者）：`SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_PATIENT_NAME, selectedPatientName)`，显示刚选中的患者名字。
   - `selectedPatientId == 0`（开机后尚未选择）：向该控件写固定占位串 **`no patient selected`**（全小写、纯 ASCII），表示“尚未选择患者”；**不得留空、不得残留上一次患者名、不得残留屏幕工程默认内容**（强制，所有者口径）。
2. 显示内容为患者姓名原文（`patientRecord_t.name`），不追加编号、不做大小写转换。
3. **占位串只是显示提示，不是患者姓名（强制）**：
   - `no patient selected` **只能**作为 `GDDC_PAGE_STANDBY_TEXT_PATIENT_NAME` 的显示内容，**禁止**写入任何患者数据字段（`patientRecord_t.name`、`treatmentLog.name`、`listTreatmentCtx.selectedPatientName`），也**禁止**作为 `GDDC_PAGE_EDIT_PATIENT_TEXT_NAME`、`GDDC_PAGE_REGISTER_PATIENT_TEXT_NAME`、`GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_NAME` 等任何姓名输入控件的初值或回填内容；
   - **禁止**用 `GetTextValue` 或任何方式回读该控件来判断“是否已选患者”或还原患者姓名——判定只认 `selectedPatientId != 0`，姓名只认 `selectedPatientName`；该控件是纯显示出口（`text_display`，无输入路径）；
   - 因此“未选择患者”状态下进入病历编辑/注册/核对页时，姓名输入框必须是空白（或按该页既有规则清空），**不得出现 `no patient selected`**；上板验收必须专门核对这一条。
4. 控件几何与容量（强制）：`GDDC_PAGE_STANDBY_TEXT_PATIENT_NAME` 在屏幕工程中为 **220×30**、`font = 7`、居中（`text_align = 1`、`text_align_v = 1`），`x = 36`、`y = 79`；五个待机页变体（`STANDBY_DUAL_1470_635`、`STANDBY_DUAL_1940_635`、`STANDBY_DUAL_450_980`、`STANDBY_TRI_1470_980_635`、`STANDBY_TRI_1940_1470_635`）几何一致（2027-01-02 读 `.tft` 实测）。`font = 7`（`ASC_CHS_22`）为等宽字体 11 px/字符，220 px 容 20 个 ASCII 字符：占位串 19 字符需 209 px、18 字符姓名字符上限需 198 px，均在控件内（`[代码推算]`：220 ÷ 11 = 20）。**控件宽度不得小于 209 px**（占位串），亦不得小于 198 px（18 字符姓名）；姓名一律完整显示，**不得靠固件截断**。患者姓名按 **ASCII 字节口径**处理——HMI 不提供中文显示与输入支持（`AI_RULES.md` 第 1 章第 4 条），18 字符即 18 个 ASCII 字节，不存在中文字形双宽适配问题。改控件几何属屏幕工程变更，须按 `AI_RULES.md` 第 9 章取得所有者逐次授权并完成 VisualTFT 编译；屏侧显示效果由所有者上板确认。截断类缺陷与残余边界见台账 `DEF-HMI-012`（`软件缺陷列表.md`）。

### 5.4 后续病历在该患者名下储存

1. 患者选择确立后，后续治疗记录通过 `selectedPatientId` 关联，**不新增 EPROM 寄存器**：`selectedPatientId`/`selectedPatientName` 与窗口、搜索等运行状态一致，放在 `listTreatmentCtx`（RAM/ZI 段），开机为 0（未选择），不做掉电持久化。
2. **手动新建旁路（仅列表页入口；激光记录一律走 5.5）**：点 `GDDC_PAGE_LIST_PATIENT_KEY_CREATE_NEW`（控件 39）直接进入注册页 `GDDC_PAGE_REGISTER_PATIENT`（19），链路为 `GDDC_PAGE_REGISTER_PATIENT_KEY_OK` → `treatmentPatientCreate` 建 24 字节患者行；若存在待存快照（`pendingValid != 0`），同一次点击内再 `treatmentEpromAddToPatient` 追加 28 字节记录并回待机页，否则只建患者并回列表页 14。该旁路**不经** `GDDC_PAGE_EDIT_PATIENT`，也不再使用 `treatmentEpromAdd` 自动建患者的旧机制（现行模型已由 `treatmentPatientCreate` 取代）。
   - 已选患者的后续治疗由 5.5/5.7 的核对页自动归属，不在本条重复；本条只描述“无本次治疗记录时手动补建患者”的场景。
3. 本闭环为强制规格：选中患者后任何保存路径都不得再为该次治疗新建重复患者；同一患者的多次治疗只在其名下追加记录，患者主表中该患者仍只出现一次。
4. **治疗完成即清空选中患者（强制）**：一次 ready 会话**确实完成了一次治疗**（即有实际发射、并已有核对页结论["保存成功"或"放弃记录"]）后，**无论本次是否储存病历**，回到 `GDDC_PAGE_STANDBY` 时都必须是"未选择任何患者"的状态，即 `selectedPatientId = 0`、`selectedPatientName` 清空、待机页 `GDDC_PAGE_STANDBY_TEXT_PATIENT_NAME` 显示 `no patient selected`（见 5.3 第 1 条）。目的：杜绝下一位患者沿用上一位的归属，把记录误存到上一位名下。
   - **不计为治疗完成、必须保留原选中患者的两类退出（强制）**：① 进入过 READY 但**整场无发射**直接按 READY 键退出（`pendingValid == 0`，不弹核对页，直接回待机）；② 发射中**急停 `X_ESTOP_NC` 或故障 `R_FAULT`** 退出（这两类事件不弹核对页，直接回待机）。两者都不产生本次病历，且操作者并未换患者，故回待机页必须仍是原患者姓名，**不得显示 `no patient selected`**。
   - 实现为单一入口 `listTreatmentClearSelection()`（只清 RAM 态、不写 EPROM、并立即刷新待机页姓名栏），共在三条路径各调用一次：① 核对页保存成功经 5.9 弹窗回待机（`listTreatmentSavePopupFinish()` 的 `LIST_SAVE_POPUP_NAV_STANDBY` 分支）；② 放弃页 CANCEL 确认放弃后回待机（`listTreatmentDiscardCancel()`）；③ 列表页 `GDDC_PAGE_LIST_PATIENT_KEY_CLEAR_SELECT` 取消选中（`listTreatmentClearSelectKey()`，语义与 ①② 同为“只清 RAM 态、不写 EPROM”，交互细节见 5.11）。
   - **禁止在以下位置清空**：`listTreatmentExitReadyVerify()` 任一返回分支（该函数只做"是否弹核对页"判定与 `treatmentLog` 固化，不清会话态）；`dcHmiApp.c` 两条 ready 退出分支的 `returnStandbyDisplay()` 之前；`returnStandbyDisplay()`/`updateStandbyDisplay()` 内部（被 10 余处非治疗场景共用）。
   - 清空与归属的数据关系：核对页渲染与落盘只依赖 `listTreatmentVerifyAfterLaser()` 固化好的 `treatmentLog`，不依赖 `selectedPatientId`，故清空只发生在核对流程收尾，不影响本次记录归属。
   - 例外（不得据此清空）：`GDDC_PAGE_LIST_PATIENT` 选中患者后自动回待机（`listTreatmentSelect`）属于"选择患者"；`GDDC_PAGE_EDIT_PATIENT` 保存回记录页、`GDDC_PAGE_REGISTER_PATIENT` 手动新建回列表页、`GDDC_PAGE_DISCARD_TREATMENT_KEY_RETURN` 取消放弃回到核对页，均不属于治疗完成，不触发清空。
   - 后果（已确认口径）：完成一次治疗并保存完成后，下一次治疗必须重新选择患者；核对页 USER 路径的归属只对本次会话有效，不得依赖上一疗程的残留选择。

### 5.5 以一次 ready 会话为单位的病历保存与核对页自动归属（强制规格）

本节固化病历记录的保存口径：**记录单位是一次 ready 会话，不是单次脚踏发射周期**；保存的是整个 ready 期间累计的发射时间/能量。与 5.4 的旧 CREATE 链路相互独立，激光流程以本节为准。退出 ready 后按“是否已有选中患者”进入两个核对页之一：`GDDC_PAGE_REVIEW_TREATMENT_NEW`（页面 23，未选患者、现场新建）与 `GDDC_PAGE_REVIEW_TREATMENT_USER`（页面 24，已选患者、归其名下保存）。

1. **ready 会话边界与累计口径**：
   - 进入 ready（`updateReadyDisplay`）时 `clearReleaseTimeEnergy()` 清零一次发射计数；此后整个 ready 期间（含多次踩下/弹起脚踏）`EM_LASER_TRIG_TIME` 等持续累加。脚踏弹起只是从 `FSMSTEP_LASER_EMITING` 回到 `FSMSTEP_LASER_WAIT_TRIGGER`，**不清零、不弹核对页**，用户可继续踩脚踏，发射时间/能量在原有基础上继续累加。
   - 因此单次脚踏弹起（发射→等待触发）不再触发核对页，也不产生独立记录；同一 ready 内的多次发射合并为一条记录。
2. **退出 ready 回待机时进入对应核对页**：用户点 `GDDC_PAGE_READY_KEY_READY`（置 `R_STANDBY_KEY_STNADBY_UP`）正常退出 ready 时，`listTreatmentExitReadyVerify()` 调 `listTreatmentPendingCapture()`，用整个 ready 期间的累计值抓一次快照（含退出 READY 回待机那一刻的 RTC 时间戳）：
   - 整个 ready 确有发射（`EM_LASER_TRIG_TIME > 0`，`pendingValid = 1`）：调 `listTreatmentVerifyAfterLaser()`，由 `listTreatmentPrefillSelectedPatient()` 的返回值决定入口——返回 1 进 `GDDC_PAGE_REVIEW_TREATMENT_USER`（页面 24）；返回 0 先清空姓名/年龄/性别，再进 `GDDC_PAGE_REVIEW_TREATMENT_NEW`（页面 23）。整个 ready 只弹这一次。
   - 整个 ready 没有发射（`EM_LASER_TRIG_TIME = 0`，`pendingValid = 0`）：**不进入任何一个核对页、不进行患者新建或选择后储存**，直接经 `returnStandbyDisplay()` 回待机页。
   - 急停（`X_ESTOP_NC`）、故障（`R_FAULT`）、`FSMSTEP_READY_ERROR` 等异常退出路径不弹核对页，按原导航立即回待机，不打断安全处置。
   - **停光与停提示音必须同拍（强制，缺陷 DEF-HMI-001）**：退出 ready 的每条路径（发射中弹核对页的早退分支、`FSMSTEP_LASER_WAIT_TRIGGER` 退出分支、急停/故障分支、无发射直接回待机分支）在 `EDLAR()` 之后必须调用 `prvSpeakerStop()` 清 `SPCOIL_BEEM_ENABLE`。该位是提示音的唯一总开关：`speakerLoop()` 的 else 分支负责 `sPlcSpeakerDisable()`、清 `SPCOIL_BEEM_BUSY`、把 `SPREG_BEEM_COUNTER` 归 0；`BEEM_MODE_2/4/5` 的节奏只认该位、不看激光状态，一旦漏清就是“功率表确认已停光、发射提示音继续循环”。**禁止只停激光不停提示音**，也禁止新增“提前 return”分支时不带这一步。
3. **自动预填与分页判定**：`listTreatmentVerifyAfterLaser` 先把 `treatmentLog.id` 置 0，再调 `listTreatmentPrefillSelectedPatient()`：
   - **返回 1（已选患者且仍存在）**：经 `treatmentPatientFind` + `treatmentPatientGetByIndex` 取出该患者，把 `treatmentLog` 的 `id`/`name`/`age`/`gender` 覆盖为该患者，进入 `GDDC_PAGE_REVIEW_TREATMENT_USER`（页面 24）；本页只读展示，本次 ready 的累计治疗默认归其名下，无需再手动选患者。
   - **返回 0（未选择或选中患者已被删除）**：保持 `id = 0`，并把 `age = 0`、`gender = 0`、`name` 清空，进入 `GDDC_PAGE_REVIEW_TREATMENT_NEW`（页面 23）现场录入，避免外键悬空与上一位患者的字段残留。
4. **两页显示口径**：
   - `GDDC_PAGE_REVIEW_TREATMENT_NEW`：`GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_ID`（控件 1）只读，按第十五节显示最小空缺患者编号 `AR %04u`；`GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_NAME`（2）、`GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_AGE`（3）、`GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_MALE`（23）/`GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_FEMALE`（24）为可编辑输入；摘要为 `GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_SUMMARY_TIME`（4）/`..._ENERGY`（5）/`..._OUTTIME`（6）/`..._POWER`（7）/`..._SCHEME`（8）；`GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_MSG`（10）进入时空白。
   - `GDDC_PAGE_REVIEW_TREATMENT_USER`：`GDDC_PAGE_REVIEW_TREATMENT_USER_TEXT_NAME`（控件 1）只读；`GDDC_PAGE_REVIEW_TREATMENT_USER_TEXT_SUMMARY_ID_YEAR`（2）只读，格式见 5.7 第 3 条；摘要为 `GDDC_PAGE_REVIEW_TREATMENT_USER_TEXT_SUMMARY_TIME`（3）/`..._ENERGY`（4）/`..._OUTTIME`（5）/`..._POWER`（6）/`..._SCHEME`（7）；`GDDC_PAGE_REVIEW_TREATMENT_USER_TEXT_MSG`（8）进入时空白；本页无文本输入控件、无性别两键。
   - 两页摘要字段口径一致：时间 `YYYY-MM-DD HH:MM`（退出 READY 回待机那一刻盖章，完整 4 位年）；能量 `x.x J`（0.1 J 精度）；时长 `MM:SS`；功率 `x W`；方案固定三种英文格式——自定义显 `Custom`；连续模式显 `<方案名> <序号> - CW`；脉冲模式显 `<方案名> <序号> - Pulse - ON <正脉宽> / OFF <负脉宽> ms`，与历史记录页 13.2 完全一致。
   - 患者资料完整性由 NEW 页录入保证（5.6 第 2 条三项必填），USER 页不设“资料不完整→禁保存”分支，SAVE 永不禁用；仅渲染层对 `age = 0`/`gender = 0` 做防御显示 `--`（见 5.7 第 3 条）。
5. **SAVE 确认储存**：
   - `GDDC_PAGE_REVIEW_TREATMENT_USER`：`treatmentLog.id != 0`，调 `treatmentEpromAddToPatient(treatmentLog.id, &treatmentLog)` 只追加 28 字节治疗记录，患者主表 24 字节不变；成功后清待存、先经 5.9 的储存提示页（页面 39）停留 1 秒，再 `returnStandbyDisplay()` 回待机页；回待机前按 5.4 第 4 条清空 `selectedPatientId`（治疗完成不再保留选择）。
   - `GDDC_PAGE_REVIEW_TREATMENT_NEW`：`treatmentLog.id == 0`，先在本页校验姓名/年龄/性别（见 5.6 第 2 条），通过后 `treatmentPatientCreate` 建 24 字节患者（最小空缺 ID）、再 `treatmentEpromAddToPatient` 追加 28 字节记录；成功后设 `selectedPatientId = newId`、`selectedPatientName`（**仅 RAM、掉电不保持**，见 5.4 第 1 条），清待存、先经 5.9 的储存提示页（页面 39）停留 1 秒，**再按 5.4 第 4 条清空选择**回待机页；**全程不跳注册页 `GDDC_PAGE_REGISTER_PATIENT`**。
   - 落盘失败（强制）：`treatmentPatientCreate` 或 `treatmentEpromAddToPatient` 返回非 `TREATMENT_EPROM_OK` 时，在所属页的 `TEXT_MSG` 显示 `Save failed, please retry!`，**保留 `pendingValid`、待存数据与当前页**，不回待机；`GDDC_PAGE_REVIEW_TREATMENT_NEW` 若患者已建（`treatmentLog.id` 已非 0），重试自动走“已有患者”分支，不重复建患者。
   - 患者已建但记录未存的锁定态（强制，所有者口径）：`GDDC_PAGE_REVIEW_TREATMENT_NEW` 上 `treatmentPatientCreate` 成功、`treatmentEpromAddToPatient` 失败时，该患者已真实落盘且本页显示的三项资料就是它的最终资料，故本页对 `GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_NAME`（2）/`GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_AGE`（3）/`GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_MALE`（23）/`GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_FEMALE`（24）四项下发 `SetControlEnable(...,0)` 锁死输入，**不切页、不改写患者**；`GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_SAVE_RECORD`（20）保持可用，重试只追加记录；重试成功、离开本页或重新进入本页时，必须对这四项恢复 `SetControlEnable(...,1)`，不得把锁定态带到下一次进入。`treatmentPatientCreate` 本身失败（`treatmentLog.id` 仍为 0）时不锁输入，用户可就地改资料后重试。
   - 锁定态下的放弃与改选（强制，所有者口径）：`GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_DISCARD_RECORD`（21）与 `GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_SELECT_TREATMENT`（22）**保持可用**，不得禁用；两者都等于放弃本次新建的患者，故在离开本页（切列表页或回待机）之前，若 `treatmentLog.id != 0` 且 `treatmentGetRecordCountForPatient(treatmentLog.id) == 0`，必须先调 `treatmentPatientDelete(treatmentLog.id)` 级联删除该患者（此时其名下无记录，等价于只空白 24 字节患者行），杜绝“0 条记录的患者”残留；删除失败不得阻断导航，残留留给 `GDDC_PAGE_LIST_RECORD` 的管理流程手工删除。该清理只针对本页本次新建的患者，USER 页与既有患者不受影响。
6. 本链路为强制规格：一 ready 一条记录；脚踏弹起不弹页、不拆记录；已有患者不得重复建患者；**不设每患者记录条数上限**——记录总量只受病历区块物理容量约束，全局满额时 `treatmentEpromAddToPatient` 返回 `TREATMENT_EPROM_ERR_FULL`，按落盘失败处理。

### 5.6 核对页 GDDC_PAGE_REVIEW_TREATMENT_NEW（页面 23）：未选患者时现场新建患者并保存（强制规格）

本节固化 `GDDC_PAGE_REVIEW_TREATMENT_NEW` 的控件、必填校验与保存流程。本页只在“本次 ready 退出时没有有效选中患者”时进入；**页面只显示即将保存的这一条治疗数据，不显示任何历史记录**，也不承担历史记录管理。患者姓名/年龄/性别必须在本页录入，SAVE 不得跳注册页。

1. **控件清单**（控件宏前缀均为 `GDDC_PAGE_REVIEW_TREATMENT_NEW`）：

   | 控件完整宏名 | 控件 ID | 类型 | 职责 | 本页可否编辑 |
   |---|---|---|---|---|
   | `GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_ID` | 1 | 文本（只读） | 显示最小空缺患者编号 `AR %04u`；无法分配时显示 `----` | 否 |
   | `GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_NAME` | 2 | 文本输入 | 输入患者姓名，最长 18 字符 | **是** |
   | `GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_AGE` | 3 | 文本输入 | 输入患者年龄 1–150 | **是** |
   | `GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_SUMMARY_TIME` | 4 | 文本（只读） | 该条记录生成 RTC 时间 | 否 |
   | `GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_SUMMARY_ENERGY` | 5 | 文本（只读） | 本次治疗累计总能量 | 否 |
   | `GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_SUMMARY_OUTTIME` | 6 | 文本（只读） | 本次治疗累计输出时长 | 否 |
   | `GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_SUMMARY_POWER` | 7 | 文本（只读） | 本次治疗激光功率 | 否 |
   | `GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_SUMMARY_SCHEME` | 8 | 文本（只读） | 本次治疗方案/发射模式 | 否 |
   | `GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_MSG` | 10 | 文本（只读） | 校验/落盘错误提示；进入时空白，位于页面底部 | 否 |
   | `GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_SAVE_RECORD` | 20 | 按键 | 校验后保存 | — |
   | `GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_DISCARD_RECORD` | 21 | 按键 | 放弃本次记录 | — |
   | `GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_SELECT_TREATMENT` | 22 | 按键 | 进列表页改选已有患者 | — |
   | `GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_MALE` | 23 | 按键（按下置位，style=2） | 性别男，回写 `MALE` 并保持按下图形 | **是** |
   | `GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_FEMALE` | 24 | 按键（按下置位，style=2） | 性别女，回写 `FEMALE` 并保持按下图形 | **是** |

2. **必填字段（强制）**：
   - **姓名**：非空（`listTreatmentNameValid`），全空格视为未填；最长 18 字符，超长由 `NotifyText` 截断并补字符串结束符。
   - **年龄**：`1 … PATIENT_AGE_LIMIT`（150）；非数字、0、负数、超上限均非法；`age = 0` 时显示空白，不显示数字 0。
   - **性别**：必须为 `MALE`/`FEMALE`，由 `GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_MALE`（23）/`GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_FEMALE`（24）两键互斥选择，任一时刻最多一键按下；`gender = 0` 判非法。医学上只有男、女两种性别，不提供第三选项，不设性别菜单、不设性别文本输入。
   - **三项均为必填**；屏幕工程底图上的 `Optional` 字样必须改为必填提示，本页不得出现“可选”语义。
3. **摘要字段（控件 4–8）**：时间/能量/时长/功率/方案格式同 5.5 第 4 条。
4. **`GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_SAVE_RECORD`（控件 20）**：点击后按第 2 条逐项校验；校验失败在 `GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_MSG`（10）显示对应英文错误并停留本页；校验通过后 `treatmentPatientCreate` 建患者 + `treatmentEpromAddToPatient` 追加记录，成功后把新患者设为当前选中患者（仅 RAM）、清待存、先经 5.9 的储存提示页（页面 39）停留 1 秒，**再按 5.4 第 4 条清空选择**回待机。落盘失败按 5.5 第 5 条处理。
5. **`GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_SELECT_TREATMENT`（控件 22）**：置 `verifySelectMode = 1`，进 `GDDC_PAGE_LIST_PATIENT`（页面 14）。锁定态（`treatmentLog.id != 0` 且该患者 0 条记录）进列表前先按 5.5 第 5 条删除该患者并把 `treatmentLog.id` 置 0，清理失败不阻断切页：
   - 选中患者：`listTreatmentSelect` 回填 `id`/`name`/`age`/`gender`，更新 `selectedPatientId`/`selectedPatientName`，清 `verifySelectMode`，进入 `GDDC_PAGE_REVIEW_TREATMENT_USER`（页面 24）保存，**不再回本页**。
   - `GDDC_PAGE_LIST_PATIENT_KEY_CLOSE`（不选择）：`listTreatmentVerifySelectCancel` 清 `verifySelectMode`，回本页 23，待存数据保留；因进入列表前已把 `treatmentLog.id` 置 0，回页时必须恢复 `TEXT_NAME`（2）/`TEXT_AGE`（3）/`KEY_MALE`（23）/`KEY_FEMALE`（24）四项使能，回到可编辑态。
   - **核对流程不提供新建患者入口、也不允许借道 USB 操作页（强制，所有者口径）**：`verifySelectMode = 1` 期间，`GDDC_PAGE_LIST_PATIENT_KEY_CREATE_NEW`（控件 39）、`GDDC_PAGE_LIST_PATIENT_KEY_USB_TRANSFER`（控件 40）与 `GDDC_PAGE_LIST_PATIENT_KEY_CLEAR_SELECT`（控件 30，与新建/USB 键同组，见 5.11 第 4 条）必须**同时隐藏并禁止触摸**：隐藏一律调用 HMI 驱动函数 `SetControlVisiable(GDDC_PAGE_LIST_PATIENT, 控件号, 0/1)`，使能一律调用 `SetControlEnable(..., 0/1)`，本模式下两键均下发 `0`，正常模式恢复 `1`。**禁止在业务代码里写死/拼装大彩协议帧（不得出现硬编码的指令字节或 `TX_8`/`TX_16` 序列），协议帧只能由驱动函数内部生成**；这样屏幕协议一旦变动只需改驱动，业务层不必跟随（所有者口径）。不得进注册页、不得进 USB 导入导出页，杜绝借注册页间接建患者、借 USB 页绕过核对流程。禁用不改变列表浏览与选中功能，退出核对模式（回到列表页正常入口）后恢复显示与使能。现场新建患者只能走本页 5.6 第 2 条三项录入或列表页正常入口，注册页 19 仍只服务列表页手动新建（见 17.1）。
   - **收敛方式（强制）**：两键的显示/使能不做"进入时一次性设置"，而是由列表页渲染函数每轮收敛（`refreshListTreatmentDisplay()` 调 `listTreatmentApplyListKeyMode()`），保证页面冷加载、翻页、搜索、删除返回等任何重绘后都仍隐藏；`dcHmiNotifyButton` 的两键通知处理中各加一道防御判断，`verifySelectMode != 0` 时直接丢弃输入。
6. **`GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_DISCARD_RECORD`（控件 21）**：进放弃页 `GDDC_PAGE_DISCARD_TREATMENT`（25）；RETURN 回本页 23 并保持原状态（含锁定态）；CANCEL 先按 5.5 第 5 条清理 0 记录患者（若存在），再清待存回待机，清理失败不阻断回待机。
7. **进入清空与按键基线（强制）**：每次进入先清 `TEXT_NAME`（2）/`TEXT_AGE`（3）/`TEXT_MSG`（10）并把两键弹起，再按 `treatmentLog` 渲染；同时对 `TEXT_NAME`（2）/`TEXT_AGE`（3）/`KEY_MALE`（23）/`KEY_FEMALE`（24）四项使能**按 `treatmentLog.id` 收敛**：`treatmentLog.id == 0`（全新录入）下发 `SetControlEnable(...,1)` 解除上次“患者已建、记录未存”的锁定态，`treatmentLog.id != 0`（锁定态从放弃页 RETURN 回来）保持 `0` 继续锁死，与第 6 条“RETURN 保持原状态（含锁定态）”一致；这两条按同一判据落地，不得出现“新进入仍锁死”或“RETURN 后被解锁”两种偏差（审计口径）。`NotifyScreen` 冷加载后重发同一渲染与同一使能（按 `id` 收敛，不再无条件下发 `1`）。`listTreatmentReleaseVerifyKeys` 对本页只发 `KEY_SAVE_RECORD`（20）/`KEY_DISCARD_RECORD`（21）/`KEY_SELECT_TREATMENT`（22）三键弹起；性别两键的按下态只由 17.4 的刷新逻辑管理，**不得列入该基线**。
    **切页后必须重下发基线（强制）**：本工程 `DeviceScreenNotify=0`，冷加载回传不可靠，且屏幕加载画面时会把控件恢复成工程默认态/上次残留态，**切页前**下发的弹起帧会被这次加载覆盖。因此两核对页的进入函数统一走 `listTreatmentShowVerifyPage()`：`SetScreenUpdateEnable(0)` 冻结 → `SetScreen(页)` → 重发 `listTreatmentReleaseVerifyKeys()`（三键弹起）与 `dcHmiGenderPageShow(页, treatmentLog.gender)`（性别两键选中态）→ `SetScreenUpdateEnable(1)` 解冻，与记录页（页面 16）的“冻结切页+解冻前重下发”同一口径。切页前的基线帧保留（幂等），但**不得**作为唯一保障。另外 `listTreatmentShowVerifyPage()` 末尾调 `listTreatmentVerifyResendArm()` 置 3 次、`dcHmiLoop()` 每拍跑 `listTreatmentVerifyResendLoop()`，在切页后按 100 ms 节拍再重发同一基线 3 次（幂等，页面被切走即放弃），用于兜住"屏幕画面加载晚于切页帧"的时序；本工程收不到画面切换回传（缺陷登记见 `软件缺陷列表.md` DEF-HMI-006），故兜底只能放在 MCU 侧定时重发。
8. **ID 显示**：`GDDC_PAGE_REVIEW_TREATMENT_NEW_TEXT_ID`（1）按第十五节显示 `AR %04u`（不足 4 位补零）；`treatmentPatientSuggestId()` 返回 0 时显示 `----`。

### 5.7 核对页 GDDC_PAGE_REVIEW_TREATMENT_USER（页面 24）：已选患者只读确认并归其名下保存（强制规格）

本节固化 `GDDC_PAGE_REVIEW_TREATMENT_USER`。本页只在“本次 ready 退出时存在有效选中患者”时进入；**患者资料只读展示，治疗记录直接追加到该患者名下**，本页不新建患者、不修改患者主表。

1. **控件清单**（控件宏前缀均为 `GDDC_PAGE_REVIEW_TREATMENT_USER`）：

   | 控件完整宏名 | 控件 ID | 类型 | 职责 | 本页可否编辑 |
   |---|---|---|---|---|
   | `GDDC_PAGE_REVIEW_TREATMENT_USER_TEXT_NAME` | 1 | 文本（只读） | 显示患者姓名 | 否 |
   | `GDDC_PAGE_REVIEW_TREATMENT_USER_TEXT_SUMMARY_ID_YEAR` | 2 | 文本（只读） | 患者信息行：`AR 编号 - 年龄 years - 性别` | 否 |
   | `GDDC_PAGE_REVIEW_TREATMENT_USER_TEXT_SUMMARY_TIME` | 3 | 文本（只读） | 该条记录生成 RTC 时间 | 否 |
   | `GDDC_PAGE_REVIEW_TREATMENT_USER_TEXT_SUMMARY_ENERGY` | 4 | 文本（只读） | 本次治疗累计总能量 | 否 |
   | `GDDC_PAGE_REVIEW_TREATMENT_USER_TEXT_SUMMARY_OUTTIME` | 5 | 文本（只读） | 本次治疗累计输出时长 | 否 |
   | `GDDC_PAGE_REVIEW_TREATMENT_USER_TEXT_SUMMARY_POWER` | 6 | 文本（只读） | 本次治疗激光功率 | 否 |
   | `GDDC_PAGE_REVIEW_TREATMENT_USER_TEXT_SUMMARY_SCHEME` | 7 | 文本（只读） | 本次治疗方案/发射模式 | 否 |
   | `GDDC_PAGE_REVIEW_TREATMENT_USER_TEXT_MSG` | 8 | 文本（只读） | 落盘失败等错误提示；进入时空白，不用作“资料不完整”提示 | 否 |
   | `GDDC_PAGE_REVIEW_TREATMENT_USER_KEY_SAVE_RECORD` | 20 | 按键 | 追加记录到当前患者 | — |
   | `GDDC_PAGE_REVIEW_TREATMENT_USER_KEY_DISCARD_RECORD` | 21 | 按键 | 放弃本次记录 | — |
   | `GDDC_PAGE_REVIEW_TREATMENT_USER_KEY_SELECT_TREATMENT` | 22 | 按键 | 改选患者（底图 “Change Patient”） | — |
   | `GDDC_PAGE_REVIEW_TREATMENT_USER_KEY_MANAGE_RECORD` | 23 | 按键 | 进该患者历史记录页（底图 “Manage Records”） | — |

2. **只读约束（强制）**：本页无文本输入控件、无性别两键、无 `NotifyText` 分支；姓名与患者信息行只由固件按 `treatmentLog` 渲染，用户不能在本页修改患者资料。修改资料必须经 `MANAGE_RECORD` 进入记录页，再经 `GDDC_PAGE_EDIT_PATIENT` 完成。
3. **患者信息行格式（强制）**：`GDDC_PAGE_REVIEW_TREATMENT_USER_TEXT_SUMMARY_ID_YEAR`（2）显示
   `AR %04u - %u years - Male` 或 `AR %04u - %u years - Female`；
   三段之间统一用“空格-空格”分隔，**全 ASCII**，禁止使用 `·` 等非 ASCII 符号。
   - 患者资料视为**必然完整**：姓名/年龄/性别由 NEW 页（5.6 第 2 条）强制必填后才建患者，且固件升级清除会话数据与病历区、保留设备配置区（见 `AI_RULES.md` 第 0 章 0.8 与第 14 章第 7 条）；病历区不按旧格式兼容，设备配置区按第 0 章 0.8 保留，故本页不设“资料不完整”状态——`GDDC_PAGE_REVIEW_TREATMENT_USER_KEY_SAVE_RECORD` **永不禁用、不置灰、不隐藏**（所有者口径）。
   - 渲染层仅保留纯防御：`age = 0` 时年龄段显示 `-- years`；`gender` 非 `MALE`/`FEMALE` 时性别段显示 `--`（例：`AR 0002 - -- years - --`）；该防御显示不改变 SAVE 可用性，也不产生额外提示文案。
4. **`GDDC_PAGE_REVIEW_TREATMENT_USER_KEY_SAVE_RECORD`（控件 20）**：`treatmentLog.id != 0`，直接调 `treatmentEpromAddToPatient(treatmentLog.id, &treatmentLog)` 追加一条 28 字节治疗记录；成功后清待存、先经 5.9 的储存提示页（页面 39）停留 1 秒，再 `returnStandbyDisplay()` 回待机（回待机前按 5.4 第 4 条清空 `selectedPatientId`）；失败在 `TEXT_MSG`（8）显示 `Save failed, please retry!`，保留当前页与待存。**本页不新建患者、不修改患者主表。**
5. **`GDDC_PAGE_REVIEW_TREATMENT_USER_KEY_SELECT_TREATMENT`（控件 22）**：置 `verifySelectMode = 1`，进列表页 14；选中患者后回填并仍进入本页 24（只更换归属患者）；`GDDC_PAGE_LIST_PATIENT_KEY_CLOSE` 取消回本页 24；核对模式下列表页 `GDDC_PAGE_LIST_PATIENT_KEY_CREATE_NEW`、`GDDC_PAGE_LIST_PATIENT_KEY_USB_TRANSFER` 与 `GDDC_PAGE_LIST_PATIENT_KEY_CLEAR_SELECT` 均隐藏并禁用，不提供新建患者入口、不能进 USB 操作页、也不能清空归属患者（同 5.6 第 5 条、5.11 第 4 条）。
6. **`GDDC_PAGE_REVIEW_TREATMENT_USER_KEY_MANAGE_RECORD`（控件 23）**：进入该患者历史记录页 `GDDC_PAGE_LIST_RECORD`（页面 16），只列 `treatmentLog.id` 名下记录，可查看、删除单条记录、编辑患者资料；`GDDC_PAGE_LIST_RECORD_KEY_BACK_TO_REVIEW` 回本页 24。返回前必须按 EPROM 重读该患者行，刷新 `treatmentLog.name`/`age`/`gender` 与本页显示；若患者已不存在，回退 `GDDC_PAGE_REVIEW_TREATMENT_NEW`（23）并保留待存治疗参数。
7. **`GDDC_PAGE_REVIEW_TREATMENT_USER_KEY_DISCARD_RECORD`（控件 21）**：进放弃页 25；RETURN 回本页 24，CANCEL 清待存回待机。
8. **无条数上限且无资料门槛（强制）**：不设每患者记录条数上限，SAVE 不因历史条数置灰，也不因患者字段缺失置灰（资料完整性由 NEW 页录入保证，见 5.7 第 3 条）；记录区块全局满额时按落盘失败提示 `Save failed, please retry!`。
9. **进入清空与按键基线（强制）**：每次进入先清 `TEXT_MSG`（8），再按 `treatmentLog` 渲染姓名/患者信息行/摘要；`NotifyScreen` 冷加载后重发同一渲染。`listTreatmentReleaseVerifyKeys` 对本页发 `KEY_SAVE_RECORD`（20）/`KEY_DISCARD_RECORD`（21）/`KEY_SELECT_TREATMENT`（22）/`KEY_MANAGE_RECORD`（23）四键弹起。

### 5.8 进入 READY 页画面冻结防闪烁（强制规格）

点 `GDDC_PAGE_STANDBY_KEY_STANDBY` 从待机进入 `GDDC_PAGE_READY` 时，主循环必须在 `updateReadyDisplay` 预刷新与 `SetScreen` 切页前后用画面更新指令成对包裹，消除整屏重绘造成的“闪一下”：

1. **根因**：`SetScreen` 切换页面时屏幕要加载并绘制新页面（全屏背景图＋全部控件），若不冻结，该清屏/逐元素绘制过程实时可见，肉眼即一次闪烁；该现象在提交 957b3cb8 基线上同样存在，属切页机制固有、而非某次功能改动引入。
2. **强制顺序**（`dcHmiLoop` 进入 READY 分支）：
   - 置 `EM_DC_PAGE = GDDC_PAGE_READY` 后先 `SetScreenUpdateEnable(0)` 禁止画面更新，屏幕保持 STANDBY 静态画面；
   - 冻结期间依次 `readyPageTouchEnable(0)`、`readyKeyValue(1)`、`updateReadyDisplay()` 完成后台 READY 页控件预填，再 `SetScreen(GDDC_PAGE_READY)` 切页——屏幕内部完成加载渲染但不输出；
   - 最后 `SetScreenUpdateEnable(1)` 立即更新，把完整 READY 页（背景图＋已预填控件）一次性重绘，无中间清屏/逐元素过程，故不闪烁。
3. **配对纪律**：冻结期间屏幕仍正常接收并缓存指令，仅暂停视觉输出；`SetScreenUpdateEnable(0)` 与 `(1)` 必须严格成对，中间不得有提前 `return`/`continue` 分支，防止屏幕被永久冻结。

### 5.9 病历储存弹出提示页 GDDC_PAGE_POPUP_RECORD_SAVE（页面 39，强制规格）

四个“储存病历”按键在**写盘成功后**必须先把画面切到 `GDDC_PAGE_POPUP_RECORD_SAVE`（页面 39），在该页 `GDDC_PAGE_POPUP_RECORD_SAVE_TEXT_NAME`（控件 1）上显示本次储存的患者姓名与编号，停留 `CONFIG_SAVE_POPUP_HOLD_MS`（默认 1000 毫秒）后自动关闭，再继续该按键原本的导航（回记录页 / 回列表页 / 回待机页）。目的：储存瞬间让操作者看到“存的是谁”，避免误存到上一位患者名下。

1. **触发按键（仅这四个，不得外扩）**：
   - `GDDC_PAGE_EDIT_PATIENT_KEY_OK`（编辑患者保存，`listTreatmentEditPatientConfirm`）
   - `GDDC_PAGE_REGISTER_PATIENT_KEY_OK`（注册页保存，`listTreatmentRegisterConfirm`）
   - `GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_SAVE_RECORD`（核对页 NEW 保存，`listTreatmentVerifySaveRecord`）
   - `GDDC_PAGE_REVIEW_TREATMENT_USER_KEY_SAVE_RECORD`（核对页 USER 保存，同一函数）
2. **执行顺序：写盘先行、成功才弹（强制）**：新建患者的编号只有 `treatmentPatientCreate` 成功后才知道，故弹窗必须在写盘之后：
   - 校验失败 / `treatmentPatientCreate` 失败 / `treatmentEpromAddToPatient` 失败：**不弹窗**，按 5.5/5.6/5.7 在原页 `TEXT_MSG` 显示错误并停留原页（弹出页无按键、无错误栏，错误写到那里等于不可见）。
   - 写盘成功：调 `listTreatmentSavePopupShow(nav, backPage, name, id)`，下发文本并切到页面 39，记录导航目标与起显时刻，当次按键处理立即返回；原导航改由 5.9 第 5 条的轮询在满时后执行。
3. **显示内容（强制格式）**：`<姓名>  AR %04u`（姓名与编号之间两个空格，编号 4 位补零，全 ASCII），例 `linqing  AR 0007`。姓名上限 18 字符（`CONFIG_TREATMENT_NAME_LEN`），最长为 18+2+3+4=27 个字符；控件宽度与字号必须容纳 27 个 ASCII 字符，宽度不足按 5.3 第 4 条处置（改短文案或经所有者授权改宽控件），不得靠固件截断姓名。
4. **弹出页要求（屏幕工程侧）**：本页**无任何按键、无输入控件、无错误栏**，只允许一个文本控件 `TEXT_NAME`（控件 1）加背景/提示底图；必须是可见底图（不透明或半透明遮罩），**不得是 0 控件的空壳页**——空壳页上 `SetTextValue` 无控件可写，屏上等于没有任何提示。
5. **非阻塞实现（强制）**：禁止 `HAL_Delay`/`softDelayMs`/空循环延时。`listTreatmentSavePopupShow()` 只置 `savePopupNav`/`savePopupBackPage`/`savePopupTick = HAL_GetTick()`；主循环 `dcHmiLoop` 每拍调用 `listTreatmentSavePopupLoop()`，满 `CONFIG_SAVE_POPUP_HOLD_MS` 后执行导航并清 `savePopupNav`——与 4.5 的 U 盘 100% 完成态同一范式。
6. **不改 `EM_DC_PAGE`（强制）**：页面 39 是纯提示页，弹出期间不写 `NVRAM0[EM_DC_PAGE]`，避免误触发各流程的“页面被切走”守卫（如 `listTreatmentUsbLoop` 头部的中止分支）；导航目标由 `savePopupNav` 显式记录，不依赖 `EM_DC_PAGE`。
7. **导航目标（必须逐一还原原流程）**：
   - `NAV_EDIT`：`GDDC_PAGE_EDIT_PATIENT_KEY_OK` → 冻结后 `SetScreen(editReturnPage)`（通常为记录页 16），与 `KEY_CANCEL` 同口径防闪。
   - `NAV_LIST`：`GDDC_PAGE_REGISTER_PATIENT_KEY_OK` 且无待存快照 → `listTreatmentGoListPage()`（列表页 14）。
   - `NAV_STANDBY`：注册页有待存快照、以及两个核对页保存 → `returnStandbyDisplay()`（待机页）。
8. **故障/急停不额外插页**：1 秒停留期间的安全处置（`EDLAR()`、`prvSpeakerStop()` 等）照常生效；故障文案仍由 `updateWarnMsgDisplay` 写待机页，停留结束后按第 7 条继续导航，不在中间另插故障页。
9. **按钮互锁**：页面 39 无按键，不参与第十六节的 12 页按键互锁；停留期间触摸无效属正常现象。

### 5.10 待机页进入治疗引导高亮按键 GDDC_PAGE_STANDBY_KEY_HIGHLIGHT_TREATMENT（控件 47，强制规格）

待机页 `GDDC_PAGE_STANDBY_KEY_HIGHLIGHT_TREATMENT`（控件 47，**button 按钮控件，置于最上层**，与底层常驻入口 `GDDC_PAGE_STANDBY_KEY_ENTER_TREATMENT`（控件 46）同位置 874,20、60×60）是“进入治疗”入口的新手引导高亮按键：**每次开机/复位后默认显示并使能；本次运行一旦点过控件 47 即禁用并隐藏，之后在本次运行内不再出现；每次开机固件会主动软复位 HMI 使其恢复工程默认显示，因此掉电或仅复位 MCU（HMI 不复位）后重新开机都会再次显示并使能**；其按下效果与控件 46 完全相同（进入治疗列表）。

> **控件选型现状（过程叙事已按 N-26 迁入《病历列表页UI规格_过程叙事归档_20261218.md》N26-05）**：image 图片控件不响应 B1 03 显隐指令（先 B1 04 使能再隐藏同样无效），不能用于运行时显隐；控件 47 采用 button 按钮控件（B1 03 隐藏、B1 04 使能均可靠生效，见指令集 2.62/2.63），放在最上层覆盖控件 46。

> **控件行为现状**：B1 03 对该 button 的**隐藏（en=0）有效，但重新显示（en=1）在 HMI 持续运行时无效**；`SetScreen` 切页（包括先切到别的页再切回待机页）同样不能恢复已隐藏控件。**只有 HMI 自身软复位（`resetGddcHmi`，EE 07 35 5A 53 A5）后，控件才恢复工程默认显示。** 因此“重新显示”只能靠开机软复位 HMI 实现，不能依赖 B1 03 en=1 或切页。

1. **运行期标志（EM 寄存器，不持久化）**：用 EM 字 `EM_ENTER_TREATMENT_HINT_HIDDEN`（G5/M450 统一为 `EM_START + 70`；EM 区不写 EPROM、开机清零）记录“本次运行是否已隐藏”：
   - 0（开机默认）：高亮按键显示并使能；
   - 1（本次运行已点击）：高亮按键禁用并隐藏。
2. **点击即禁用隐藏（强制）**：控件 47 的按键回调（state=1）必须依次：
   - `NVRAM0[EM_ENTER_TREATMENT_HINT_HIDDEN] = 1` 置运行期标志（EM 不写 EPROM，不触发持久化）；
   - `SetControlVisiable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_HIGHLIGHT_TREATMENT, 0)` 立即隐藏；
   - `SetControlEnable(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_KEY_HIGHLIGHT_TREATMENT, 0)` 立即禁用；
   - `SSET(R_STANDBY_KEY_ENTER_LIST_TREATMENT_DOWN)` 执行与控件 46 相同的进入列表动作。
3. **每轮收敛（强制）**：`updateStandbyDisplay()` 每次进入/返回待机页都按 EM 字同时收敛控件 47 的显隐与使能——`hint = (NVRAM0[EM_ENTER_TREATMENT_HINT_HIDDEN] != 0)`；`SetControlVisiable(...,47, hint ? 0 : 1)`、`SetControlEnable(...,47, hint ? 0 : 1)`。其中 en=0 隐藏在运行期可靠生效；en=1 仅为状态记账，真正的“重新显示”由第 5 条开机软复位 HMI 保证。
4. **两键分工**：控件 47 在最上层，未隐藏时该位置的触摸由控件 47 接收；控件 47 隐藏后，底层控件 46 暴露并继续作为常驻“进入治疗”入口（其回调只置 `R_STANDBY_KEY_ENTER_LIST_TREATMENT_DOWN`，不再操作控件 47）。
5. **开机软复位 HMI（强制，恢复显示的唯一可靠路径）**：
   - `FSMSTEP_POWERUP` 末尾 `RRES(R_DCHMI_RESET_REQ)` 清“本次开机已发软复位”标志；
   - 进入 `FSMSTEP_RESTORE_HMI` 开头：若 `LD(R_DCHMI_RESET_REQ) == 0`，则 `resetGddcHmi()` 发软复位帧、`queue_reset()` 清残留、`SSET(R_DCHMI_RESET_REQ)` 后返回，本轮不启动握手；下一轮 REQ=1 起进入既有握手/等待，待 HMI 重启完成再 `restoreHmiProceed()` 下发页面；
   - 冷启动与热复位（仅 MCU 复位）统一执行，保证 HMI 控件状态确定、控件 47 每次开机都按工程默认显示。
6. **工程边界**：控件 47 由所有者在屏幕工程中添加（button 类型，最上层），AI 不擅改 `vTFT_HMI` 工程文件（`AI_RULES.md` 第 9 章）；显隐/使能/复位一律经 `SetControlVisiable()`/`SetControlEnable()`/`resetGddcHmi()` 下发，禁止业务代码写死协议帧。

### 5.11 列表页取消患者选择 GDDC_PAGE_LIST_PATIENT_KEY_CLEAR_SELECT（控件 30，强制规格；点击后退出到待机页）

`GDDC_PAGE_LIST_PATIENT_KEY_CLEAR_SELECT`（控件 30，button、瞬变键 `button_style = 0`，底图 “Clear Select”，位于页底 190,533、212×44，夹在 `KEY_CLOSE`（38）与 `KEY_PAGE_UP`（36）之间）用于在列表页**取消当前已选定的患者并立即退出到待机页**：点一次即把设备恢复为“未选择任何患者”、返回 `GDDC_PAGE_STANDBY`，本次 ready 退出后改走核对 NEW 页（23）现场录入，不再沿用上一位患者（所有者口径：清选择后不再停留列表页）。

1. **控件编号核对**：屏幕工程 `vTFT_HMI/GDDC_PAGE_LIST_PATIENT.tft` 实测 id = 30，宏 `GDDC_PAGE_LIST_PATIENT_KEY_CLEAR_SELECT = 30` 由 VisualTFT 导出生成，两者必须一致；不得手改序号（同 4.0 节首段：控件编号必须与屏幕工程实测编号完全一致）。
2. **点击行为（强制）**：`state = 1` 时唯一入口 `listTreatmentClearSelectKey()`，随后由回调退出待机，依次：
   - `listTreatmentClearSelection()`：`selectedPatientId = 0`、`selectedPatientName` 清空，并立即把待机页 `GDDC_PAGE_STANDBY_TEXT_PATIENT_NAME` 改写为占位串 `no patient selected`（见 5.3）；
   - `selectedIndex = 0`：列表内选中位置复位；
   - `refreshListTreatmentDisplay()`：重发各槽位姓名/ID/病历数、槽位三键、页码、翻页键边界与按键模式，杜绝旧选中态残留；
   - 回调内随后 `treatmentReleaseButton(GDDC_PAGE_LIST_PATIENT, 控件 30)` 解除互锁（切页前完成，同 16.6）；
   - 回调内最后调用 `returnStandbyDisplay()`：统一置 `FSMSTEP_STANDBY`、`EM_DC_PAGE = GDDC_PAGE_STANDBY`、刷新待机页并 `SetScreen` 切页；因选择已清，待机页姓名栏为占位串。
3. **数据边界（强制）**：只清 RAM 态，**不写 EPROM、不删患者、不删记录、不改 `findText` 与窗口 `topIndex`**；患者表与治疗记录逐字节不变，禁止调用 `treatmentPatientDelete()`/`treatmentEpromDelete()`/`treatmentEpromClear()`。
4. **与核对改选模式的关系（强制）**：`verifySelectMode = 1`（见 5.6 第 5 条、5.7 第 5 条）期间，本键与 `KEY_CREATE_NEW`（39）/`KEY_USB_TRANSFER`（40）同组**隐藏并禁止触摸**——由 `listTreatmentApplyListKeyMode()` 每轮收敛、`SetControlVisiable()`/`SetControlEnable()` 同值下发；`dcHmiNotifyButton` 回调再加一道 `listTreatmentIsVerifySelectMode()` 防御，命中直接丢弃。理由：核对流程必须有且仅有一个归属患者，清空选择会使 22/23 页归属悬空。退出核对模式（回列表页正常入口）后恢复显示与使能。
5. **点击后退出到待机页（强制，所有者口径）**：点击后不再停留列表页，按第 2 条顺序清选择、释放按键后调用 `returnStandbyDisplay()` 统一退出到 `GDDC_PAGE_STANDBY`（状态机 `FSMSTEP_STANDBY`，页面地址由该函数写入 `NVRAM0[EM_DC_PAGE]`）；禁止只清选择留在本页，也禁止由回调自行拼 `SetScreen` 或直接写页面寄存器绕过统一返回函数。操作者如需另选患者，须从待机页重新进入列表页。
6. **常显常亮（所有者口径）**：本键在正常模式下**始终显示并使能**，不按 `selectedPatientId` 收敛显隐——未选患者时点击不改变任何数据（幂等），但仍按第 5 条退出到待机页；不得因“当前无选中患者”而隐藏或置灰。
7. **语义即“回到刚开机状态”（强制）**：点击后的设备状态必须与**刚开机、尚未选择任何患者**时等价：`selectedPatientId = 0`、`selectedPatientName` 为空、待机页 `TEXT_PATIENT_NAME` 显示 `no patient selected`、后续 ready 退出走核对 NEW 页（23）、不自动预填任何患者（见 5.7 的 `listTreatmentPrefillSelectedPatient` 只认 `selectedPatientId != 0`）。只清归属，不清患者表/治疗记录/搜索词/窗口；点击后设备停留在待机页（不再停在列表页），与“刚开机”一致。
8. **冷加载与页面重载**：本页基线由 `refreshListTreatmentDisplay()` 每轮重发；`dcHmiApp.c` 的 `NotifyScreen(GDDC_PAGE_LIST_PATIENT)` 冷加载分支已在调用 `listTreatmentApplyListKeyMode()`，本键随该调用一并恢复显示/使能，无需另加分支。本键为无状态瞬变键，运行期不新增 EM/EPROM 寄存器。

---

## 六、删除患者确认（KEY_DELETE_0–4 / GDDC_PAGE_DELETE_PATIENT）

本部分固化“列表页删除按钮 → 进入删除确认页 → 确认后级联删除患者及其全部病历”的强制闭环。涉及控件：列表页 `GDDC_PAGE_LIST_PATIENT_KEY_DELETE_0–4`（控件 25–29）、确认页 `GDDC_PAGE_DELETE_PATIENT`，确认页按钮 `GDDC_PAGE_DELETE_PATIENT_KEY_OK`（控件 1）、`GDDC_PAGE_DELETE_PATIENT_KEY_CANCEL`（控件 2），文本框 `GDDC_PAGE_DELETE_PATIENT_TEXT_NAME_ID`（控件 3）、`GDDC_PAGE_DELETE_PATIENT_TEXT_SUMMARY_0`（控件 4）、`GDDC_PAGE_DELETE_PATIENT_TEXT_SUMMARY_1`（控件 5）、`GDDC_PAGE_DELETE_PATIENT_TEXT_SUMMARY_2`（控件 6）。页面上所有文字按根目录 `AI_RULES.md` 至高规格一律英文显示。

### 6.1 列表页进入删除确认页（不立即删除）

1. 点 `GDDC_PAGE_LIST_PATIENT_KEY_DELETE_0–4`（控件 25–29）调用 `listTreatmentDeleteStart(slot)`，`slot = control_id - GDDC_PAGE_LIST_PATIENT_KEY_DELETE_0`（取值 0–4），分别对应窗口内 `GDDC_PAGE_LIST_PATIENT_TEXT_NAME_0–4` 的患者。
2. `slot` 越界（`>= 5`）直接返回；`viewPos = topIndex + slot` 若 `>= filteredCount`（空槽位）不响应；视图位置取不到患者也不响应。
3. 命中后把该患者稳定编号缓存到 `listTreatmentCtx.deletePatientId`（非 0 即表示处于删除确认流程），**先只进入确认页、不得在列表页直接删除**；确认页文案（英文）：
   - `GDDC_PAGE_DELETE_PATIENT_TEXT_NAME_ID`（控件 3，标题）：`Delete Patient?`
   - `GDDC_PAGE_DELETE_PATIENT_TEXT_SUMMARY_0`（控件 4，动态）：`Delete patient <name> and all their treatment records?`（`<name>` 为该患者姓名原文）
   - `GDDC_PAGE_DELETE_PATIENT_TEXT_SUMMARY_1`（控件 5，动态）：`This patient has <n> treatment record(s).`（`<n>` = `treatmentGetRecordCountForPatient(id)`，该患者已有病历数）
   - `GDDC_PAGE_DELETE_PATIENT_TEXT_SUMMARY_2`（控件 6）：`This action cannot be undone.`
4. 置 `NVRAM0[EM_DC_PAGE] = GDDC_PAGE_DELETE_PATIENT` 后 `SetScreen(GDDC_PAGE_DELETE_PATIENT)`，等待用户确认或取消。

### 6.2 确认删除（`GDDC_PAGE_DELETE_PATIENT_KEY_OK`）

1. 点确认页 `GDDC_PAGE_DELETE_PATIENT_KEY_OK`（控件 1）调用 `listTreatmentDeleteConfirm()`；仅当 `deletePatientId != 0` 时执行。
2. 调用数据层 `treatmentPatientDelete(deletePatientId)` 完成**级联删除**：墓碑并致密该患者的全部治疗记录，再逻辑删除并致密患者表——即同时删除患者名字与其全部历史病历，其他患者 id 与记录保持不变。
3. 删除后必须：
   - 清除 `deletePatientId`（退出删除流程）。
   - 若被删患者正是当前选中患者（`deletePatientId == selectedPatientId`），同时清空 `selectedPatientId`/`selectedPatientName`，避免后续病历外键与待机页患者名悬空。
   - 调用 `listTreatmentRebuildFilter()` + `refreshListTreatmentDisplay()` 重建患者视图（窗口由 `listTreatmentClampWindow` 自动夹取到合法范围），再返回列表页 `GDDC_PAGE_LIST_PATIENT`。

### 6.3 取消删除（`GDDC_PAGE_DELETE_PATIENT_KEY_CANCEL`）

1. 点确认页 `GDDC_PAGE_DELETE_PATIENT_KEY_CANCEL`（控件 2）调用 `listTreatmentDeleteCancel()`；仅当 `deletePatientId != 0` 时执行。
2. 不做任何 EPROM 删除，清除 `deletePatientId`，刷新并返回列表页 `GDDC_PAGE_LIST_PATIENT`，患者表与病历保持原样。

### 6.4 触摸放行与状态约束

1. 删除确认页等待期间，触摸总闸 `listTreatmentUsbButtonAllowed` 只放行本页 `GDDC_PAGE_DELETE_PATIENT_KEY_OK`/`GDDC_PAGE_DELETE_PATIENT_KEY_CANCEL`，其余控件与其他页面触摸一律屏蔽；删除为本地同步操作，在确认回调内一次执行完毕，不设异步忙状态。
2. `deletePatientId` 与其他运行状态一致放 `listTreatmentCtx`（RAM/ZI），开机为 0（不在删除流程），不新增 EPROM 寄存器、不做掉电持久化。
3. 本闭环为强制规格：任何时刻维护都必须保留“先确认后删除”，不得改为点 DELETE 直接删除、不得跳过确认页。

---

## 七、维护约束

- 本规格为全硬件板通用规格，不绑定任何 targetBoard 板；实际代码改动只在 `AI_RULES.md` 第 13 章第 1 条维护集合内的工程进行（现为主力板 `targetBoard_G5_TRI_A1_20260915` 与 RASPI 系列），集合外工程禁止改动；UTF-8 编码与代码风格统一遵循仓库根 `AI_RULES.md`（权威规则主文件）。
- 文本控件英文显示与非 ASCII 符号转换要求已提升为**全工程至高规格**，统一以根目录 `AI_RULES.md` 的“显示文本一律英文、非 ASCII 符号一律转换”条款为准（适用全部页面，修改或开口子须经仓库所有者人工授权）；本文件不再维护局部规则，原中点 `·` 等非 ASCII 分隔符一律改为 ASCII 符号。
- 改动后按 `AI_RULES.md` 第 12 章（编译与验证门）做 AC5 完整 Rebuild：**0 Error、且自编代码 0 Warning（仅允许第三方库 `usbh_cdc.c` 的 #225-D 固定基线）、hex 正常生成**才算编译验证通过（当前活跃工程不迁移 AC6）；编译日志须留存到 `MDK-ARM/build_logs/`，并记录 Code/RO/RW/ZI 实测值。无硬件时只能称为“编译级验证”，不得声称上板功能/时序已验证。
- 若控件 ID、页面编号或本文件描述的规则发生变化，必须同步更新本文件，保持规格与代码一致。

---

## 八、导出后机内病历数据保留（强制规格；第 7 条为诊断页明示全清入口）

1. 执行导出（`GDDC_PAGE_OPERATOR_USB_KEY_SAVE_UDISK` → `GDDC_PAGE_OPERATOR_USB_SAVE` → `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_OK`，最终调用 `treatmentLogSaveToUdisk`）后，机内患者表与治疗记录必须**完整保留**，患者数、记录数与导出前一致。
2. 导出流程中**禁止**调用任何删除/清空病历的接口，包括 `treatmentEpromClear()`、`treatmentPatientDelete()`、`treatmentEpromDelete()`，也不得以“释放空间”“防止重复导入”等理由间接清空。
3. 不论 CSV 写入成功、失败，或 U 盘中途拔出，机内数据都不得被修改；失败只允许在操作页结果栏提示错误码。
4. 导出完成返回 `GDDC_PAGE_OPERATOR_USB` 时，`GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY` 的患者数/记录数照常按机内实际数量刷新（正常情况下与导出前相同）。
5. **本规格优先于任何软件功能改动与页面文案。** 确需“导出后清空本机病历”时，必须先修改本节并经用户明确确认，确认后才允许修改代码；任何 AI 不得擅自添加、预留或预埋清空逻辑。
6. 代码核对（正文按函数名 + 语义指代，具体行号属时变坐标，已移入《病历规格变更日志归档》第 113 条）：`treatmentLogSaveToUdisk` 只按槽位读取并写 CSV，不调用任何删除接口；`treatmentEpromClear()` 的调用点（包括但不限于）——固件 CRC 变化清空（`dcHmiApp.c` 启动自检分支）、工程模式“清空 EPROM”（`dcHmiApp.c` 诊断 YES 分支）、U 盘导入回滚/重建（`treatmentCsv.c` 两处）、演示填充（`treatment.c`）、CLI `eprom_clear treatment`（`sPlcPort/sPlcCli.c`），均与导出路径无关，符合本节要求。
7. **明示全清入口（所有者定案，不属于第 1–5 条禁止范围）**：诊断页 `GDDC_PAGE_DIAGNOSIS_KEY_CLEAR_EPROM`（屏上文案 `Clear EPROM`，按下态 `Clearing`）的语义固定为“**清除 EPROM 内全部数据，包括机内病历**”——会话数据（NVRAM/FDRAM）+ 设备配置区（序列号/功率表/风扇与热管理标定）+ 病历区一次清完并重启，不提供“保留病历”选项。它属人工维护口，不是导出流程，按下列条件执行：
   - **前置条件**：仅工程模式可进诊断页（开机管理员密码 → `R_ENGINEER_MODE`；MCU 侧在 `R_OPTION_KEY_ENTER_DIAGNOSIS_DOWN` 分支二次校验，非工程模式打印 `diagnosis refused, engineer mode required` 并拒绝）。
   - **二次确认**：按下 `Clear EPROM` 不立即执行，只上屏确认提示（复用 `GDDC_PAGE_DIAGNOSIS_KEY_UPDATE_BOOTLOAD_YES/NO` 与 `GDDC_PAGE_DIAGNOSIS_TEXT_FIRMWARE_INFO`）；提示文案必须写明将清除**全部数据（含病历、序列号与标定）**；按 YES 才执行，按 NO 只撤提示、不动 EPROM。
   - **确认与失败处理**：确认提示必须带数量（`Erase ALL: <patients> patients, <records> records, serial & cal? YES/NO`）；执行后若配置区或病历区任一段清除失败，**不得重启**——停在确认页显示 `Erase FAILED (cfg=x rec=y)`，YES 为重试、NO 为退出，防止操作者误以为已清完。
   - **审计**：执行前后必须串口打印清除范围与清除前序列号，清除失败必须报警，不得静默重启。
   - **数据后果（执行前已知）**：病历区整区写空、`DM_TREATMENT_PATIENT_NUM`/`DM_TREATMENT_NUM` 归零、下一个患者 ID 从 1 开始（`treatmentEpromClear()`），不做逐条墓碑；配置区清空后按 `BoardCalib.h` 默认值播种，未标定通道不出光。
   - **适用前提（所有者澄清）**：本入口只用于设备已**退出现役、返厂维护**的场景（供应商/厂家在自有工位操作），此时不存在“终端临床用户是否同意清空”的授权问题，因此不要求用户确认、也不需要为此另改规格；返厂前是否导出备份属厂家维护流程，不由本规格约束。除此之外任何新增清空病历路径（尤其是设备仍在现役现场的）仍须先改本节并经所有者重新确认。

---

## 九、病历数据规则：治疗时刻 RTC 与姓名长度（强制规格）

1. **治疗时刻必须落盘**：每条治疗记录保存“退出 ready 回待机瞬间”（一次 ready 会话结束）的 RTC 时刻（完整 4 位年 + 月/日/时/分/秒），用于病历追溯；不得只保存不显示、也不得留空。**口径明确（所有者拍板）**：记录时刻就是退出 READY 页回待机那一刻，不是激光最后一次停止的瞬时；停光后仍停留在 READY 页的时间不计入记录时刻。
2. 数据结构：RAM 复合视图 `treatmentLog_t` 与片上 `treatmentRecord_t` 均带 `rtcYear/rtcMonth/rtcDay/rtcHour/rtcMinute/rtcSecond`，片上存年份后两位（实际年 = +2000，0 = 未记录）。
3. 采集与保存链路：`listTreatmentPendingCapture()` 在退出 ready 时抓取 RTC，经 `listTreatmentCtx.pending` 整条复制进 `treatmentLog`（ready 会话内只在退出时抓一次），再由 5.5 第 5 条的 SAVE 路径按页调 `treatmentEpromAddToPatient` 落盘；**编辑页 `GDDC_PAGE_EDIT_PATIENT` 只做既有患者资料更新（`treatmentPatientUpdate`），不再承担记录落盘，不得从编辑页写 RTC**；漏抓兜底路径（发射时间计数判断）必须用当前 RTC 补齐。
4. **U 盘 CSV 必须带时间并带回**：当前 `rtc` 为第 10 列，格式 `YYYY-MM-DD HH:MM:SS`；未记录时间时该列留空。当前完整表头为 13 列（`id` 加 AR 前缀，`rtc` 后追加 `pulseMode,posWidth,negWidth`）；列序与表头文本以 `treatmentCsv.c` 的 `TREATMENT_CSV_COLUMNS*` 常量与表头生成函数为单一事实源，本节不另列列清单。
   - 导入解析：列数 ≥ 9 即接受，旧版 9 列/10 列备份仍可载入，时间按“未记录”、脉冲按 CW 处理；有新列但格式/范围非法则整行载入失败。
   - 导入回读核对（`treatmentLogVerifyUdisk`）必须同时比较 RTC 6 个字段与脉冲三字段，不允许跳过。
   - 客户端如 Excel 另存，需保持该列格式（空格分隔日期与时间，不拆成两列）。
5. **患者姓名长度 18 个字符**：由板级 `config/<board>/AppConfig.h` 的 `CONFIG_TREATMENT_NAME_LEN = 18` 定义（G5 板在 `config/G5_TRI_A1_20260915/AppConfig.h`；`MainApp/treatment.h` 不定义该值，只派生 `TREATMENT_NAME_SIZE = CONFIG_TREATMENT_NAME_LEN + 1 = 19`），缓冲区 `TREATMENT_NAME_SIZE`（含结束符），`treatmentLog_t.name` 与 `patientRecord_t.name` 共用该长度；固件在姓名录入处按 `TREATMENT_NAME_SIZE - 1` 截断，屏幕输入控件 `text_len_max` 保持 255，以固件截断为准。
6. 姓名长度改变会改变片上患者行尺寸（当前 24 字节），存量病历与新结构不兼容；沿用既有约定——固件 CRC 变化时只清会话数据（NVRAM、自定义方案、掉电保持区、设备日志）与病历区（`dcHmiApp.c` 的 CRC 变化分支，保留 CONFIG/CFG CRC 设备配置区，`AI_RULES.md` 0.8 第 2 条与第 14 章第 7 条），不做迁移与向后兼容。
7. 本节的 RTC 列与姓名长度属于数据规格，任何后续改动必须先更新本节，并同步 `treatmentCsv.c` 的列定义（`TREATMENT_CSV_COLUMNS_MIN` / `TREATMENT_CSV_COLUMNS_RTC` / `TREATMENT_CSV_COLUMNS`）与 `treatmentCsvHeader`。
8. **字段字节偏移一律用 `offsetof`，禁止写死魔法数字（强制，防数据偏移）**：凡对片上结构做字节级局部写入（如记录 `magic` 状态位、患者正文 `age` 起始），其地址偏移必须取 `offsetof(treatmentRecord_t, magic)` / `offsetof(patientRecord_t, age)`（在 treatment.c 内封装为 `REC_MAGIC_OFFSET` / `PAT_BODY_OFFSET`），严禁直接写 `+ 7`、`+ 2` 等硬编码常量；行尺寸与地址几何一律用 `sizeof`/`PAT_BYTES`/`REC_BYTES`。这样结构字段增减、对齐变化时偏移由编译器自动跟随，不会把正文或状态位写到错误位置。`offsetof`/`sizeof` 均为编译期常量，替换不改变任何运行时行为与镜像尺寸。仅数学取整（如位图字节数 `(n+7)/8`）不属于字段偏移，不受此限。

---

## 十、空槽位控件隐藏与搜索框清空（强制规格）

1. **空槽位判定**：窗口内槽位 `i` 的视图位置 `viewPos = topIndex + i`，当 `viewPos >= filteredCount` 时该槽位为空（搜索命中不足一屏、空视图、末页未满均适用）。用户所述“搜索后只有 2 个对应患者时，槽位 2–4 全部空白”即本条的具体情形；本条对 0–4 任意数量空槽位统一生效，不只限于 2 个患者的场景。
2. **空槽位文本**：`GDDC_PAGE_LIST_PATIENT_TEXT_NAME_i`、`GDDC_PAGE_LIST_PATIENT_TEXT_ID_i`、`GDDC_PAGE_LIST_PATIENT_TEXT_RECORD_COUNT_i` 三个文本框一律下发空串，不显示任何内容。
3. **空槽位按键**：`GDDC_PAGE_LIST_PATIENT_KEY_SELECT_PATIENT_i`、`GDDC_PAGE_LIST_PATIENT_KEY_DELETE_i`、`GDDC_PAGE_LIST_PATIENT_KEY_EDIT_RECORD_i` 三个按键必须同时 `SetControlVisiable(..., 0)` 隐藏、`SetControlEnable(..., 0)` 禁止触摸；各回调函数既有的空槽位 `viewPos >= filteredCount` 直接返回防护继续保留，作为双保险。
4. **有效槽位恢复与冷加载重发**：每次 `refreshListTreatmentDisplay()` 对全部 5 个槽位显式下发状态——有效槽位三个按键 `SetControlVisiable/Enable(..., 1)`，保证过滤、翻页、删除后重新占用的槽位按键能正常显示与触摸，不依赖屏幕工程的默认控件状态；页面冷加载（`NotifyScreen(GDDC_PAGE_LIST_PATIENT)`）必须整页重发一次同一渲染，防止屏幕工程默认可见状态把空槽位的三类按键重新显示出来（补强）。
5. **交互后果（强制）**：患者不足一屏时，空槽位区域不得出现任何"可选/可删/可编辑"入口——既不显示也不可触摸；槽位从空变有效（翻页、搜索放宽、新建患者后返回）时必须同一次刷新内恢复显示与使能，不得等下一次交互才生效。
6. **搜索框清空**：每次经 `enterListTreatmentPage()` 进入本页（含点 `GDDC_PAGE_LIST_PATIENT_KEY_CLOSE` 回到待机页后再次进入），除清空 RAM 中 `findText` 外，必须向 `GDDC_PAGE_LIST_PATIENT_TEXT_SEARCH_NAME` 下发空串，使屏幕搜索框同步清空，随后按空串重建视图、显示全部患者。
7. **例外路径**：`listTreatmentOperatorUsbBack()` 从 USB 操作页返回时保留当前搜索内容与窗口位置，不清空搜索框，不适用本条第 6 点。

---

## 十一、病历数量文本框 TEXT_RECORD_COUNT_0–4 显示格式（强制规格）

1. **有效槽位（有对应患者）**：`GDDC_PAGE_LIST_PATIENT_TEXT_RECORD_COUNT_i` 显示固定英文格式 `Records: X`，其中 `X` 为该患者实际已记录的病历数量；**X 可以为 0**，此时显示 `Records: 0`。`X` 由 `refreshListTreatmentDisplay()` 预读窗口 5 行后，**单遍记录 id 轻读（2 字节/条）一次性统计**窗口各患者的记录数，不再为每个患者各做一次整行全表扫描。
2. **空槽位**：仍按第十节下发空串，不显示任何内容。
3. 文案为纯 ASCII（英文字母、冒号、空格与数字），符合根目录 `AI_RULES.md` 显示文本一律英文的至高规格，屏幕现有字体（font 6，ASC_CHS_20）可直接渲染，无需改屏幕工程。
4. 中文“病历数量X”显示**不采用**（过程叙事已按 N-26 迁入《病历列表页UI规格_过程叙事归档_20261218.md》N26-06）：与 `AI_RULES.md` 英文显示至高规格冲突，且屏幕资源无中文字体（`dwLaser.fidx` 仅含 30 个 ASCII 字体，`charset.txt` 不含“病历数量”字形）。**HMI 不提供中文显示与输入支持，也不需要中文支持**（`AI_RULES.md` 第 1 章第 4 条，所有者口径，属能力边界而非待办）：不存在“将来恢复中文显示”的默认路径，不得据此预留中文编码、中文字库或双宽布局；确有中文需求须由所有者另行裁决并重做屏幕字库、编码与规格，在此之前一律按不支持处理。

---

## 十二、USB 三页面按键瞬变（强制规格；一律瞬变）

1. **适用范围**：`GDDC_PAGE_OPERATOR_USB`、`GDDC_PAGE_OPERATOR_USB_SAVE`、`GDDC_PAGE_OPERATOR_USB_LOAD` 三个页面上的**全部 7 个按键控件**——`GDDC_PAGE_OPERATOR_USB` 页 `GDDC_PAGE_OPERATOR_USB_KEY_SAVE_UDISK`（控件 3）、`GDDC_PAGE_OPERATOR_USB_KEY_LOAD_UDISK`（控件 4）、`GDDC_PAGE_OPERATOR_USB_KEY_CLOSE`（控件 5）；`GDDC_PAGE_OPERATOR_USB_SAVE`/`GDDC_PAGE_OPERATOR_USB_LOAD` 页 `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_OK`（控件 11）/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_OK`（控件 11）、`GDDC_PAGE_OPERATOR_USB_SAVE_KEY_CANCEL`（控件 10）/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_CANCEL`（控件 10）。屏幕工程中 7 个按键均为 `button_style = 0`（瞬变型，按下上报 1、松开屏幕自动弹起并上报 0），该属性为强制配置。
2. **互锁与切页安全不另立规则**：这 7 个按键的互锁放行、切页安全解锁与中止路径，统一遵循第十六节；`treatmentReleaseButton` 在瞬变语义下只解除互锁、不再下发 `SetButtonValue(...,0)`。
3. **确认键异步读写**：`GDDC_PAGE_OPERATOR_USB_SAVE_KEY_OK`/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_OK`（控件 11）按下只授权（`usbState` 6→7），实际 CSV 读写（含导入后的回读核对）在 `listTreatmentUsbLoop` 中完成；按钮的物理弹起由屏幕在手指松开时自动完成，与异步读写时序无关。
4. **读写期间两键物理禁用（强制）**：确认键按下进入状态 7 后，固件须对本页确认键、取消键全部 `SetControlEnable(...,0)`，使读写过程中按下任一键都不产生任何触摸通知：禁止中途取消，也禁止读取期间重复按确认键。读写完成后在返回操作页前对两键 `SetControlEnable(...,1)` 恢复使能并解除互锁。
5. **取消返回操作页时刷新基线（强制）**：点 `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_CANCEL`/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_CANCEL`（状态 6→0）返回操作页 `GDDC_PAGE_OPERATOR_USB` 时，`listTreatmentUsbCancel` 在 `SetScreen` 前调用 `refreshOperatorUsbDisplay()`，重建操作页 SAVE/LOAD/CLOSE 显示基线并清空 `GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY_USB`，再切页。

---

## 十三、患者历史治疗记录页 GDDC_PAGE_LIST_RECORD（页面 ID 16，强制规格）

### 13.1 进入与数据来源

1. 在病历列表页 `GDDC_PAGE_LIST_PATIENT` 点击 `GDDC_PAGE_LIST_PATIENT_KEY_EDIT_RECORD_0–4`（控件 31–35），由 `listTreatmentRecordEnter(slot)` 处理：按窗口槽位解析出对应患者，把稳定患者编号写入 `recordPatientId`，再调用 `listTreatmentRecordEnumerate()` 令窗口缓存失效并收集当前窗口；随后在 `SetScreen(GDDC_PAGE_LIST_RECORD)` **之前**先对本页控件 20–28（`GDDC_PAGE_LIST_RECORD_KEY_DELETE_0–4`/`GDDC_PAGE_LIST_RECORD_KEY_PAGE_PREVIOUS`/`GDDC_PAGE_LIST_RECORD_KEY_PAGE_NEXT`/`GDDC_PAGE_LIST_RECORD_KEY_BACK_TO_REVIEW`/`GDDC_PAGE_LIST_RECORD_KEY_EDIT_PATIENT`，均为按钮）统一下发 `SetButtonValue(...,0)` 建立“全部按键未按下”基线，并调用 `refreshListRecordDisplay()` 完成渲染，最后才切页。
   - **入口按钮区分（不得混淆）**：进入本页的是 `GDDC_PAGE_LIST_PATIENT_KEY_EDIT_RECORD_0–4`（控件 31–35）；同页 `GDDC_PAGE_LIST_PATIENT_KEY_SELECT_PATIENT_0–4`（控件 20–24）按第五节只做“选中患者并自动返回待机页”，不进入本页。
   - **为何在进入函数内渲染（强制）**：本工程 `DeviceScreenNotify=0`，屏幕冷加载回传（`NotifyScreen`）不可靠，不能只靠它渲染；进入函数先“清键+渲染”再切页，与 `GDDC_PAGE_LIST_PATIENT`/`GDDC_PAGE_OPERATOR_USB` 进入路径一致，否则会出现进入即空白、按键停在按下态。`NotifyScreen` 的冷加载分支保留为兜底重发。
2. 枚举口径（无条数硬上限、无整行缓存数组）：`listTreatmentRecordCollectWindow()` 单遍扫描扁平记录，用 `treatmentRecordGetPatientIdByIndex()` **只读记录行首 2 字节外键 id**（替代整行 28 字节），按 `rowId == recordPatientId` 过滤并统计记录总数（`recordCount`，`uint16`），仅把当前窗口 5 条的全局索引缓存到 `recordWindow[0..4]`；翻页时按 `recordTop` 重新轻扫收集对应窗口，完整行在渲染时才读，记录按存储顺序（即追加/时间先后）呈现，条数仅受区块物理容量约束。
3. 页面冷加载时（`screen_id` 分发）必须重新枚举并调用 `refreshListRecordDisplay()`，保证掉电重启回到本页时显示与存储一致。

### 13.2 控件与显示格式

1. **姓名行 `GDDC_PAGE_LIST_RECORD_TEXT_NAME`（控件 1）**：固定格式 `姓名 - AR 编号`，例如 `John Smith - AR 0001`（AR 前缀规则见第十五节）。
2. **时间/能量行 `GDDC_PAGE_LIST_RECORD_TEXT_TIME_ENERGY_0–4`（控件 2–6）**，固定格式：
   `记录时间 - 发射能量 - 发射时间 - 功率 - 波长`
   示例：`2026-11-10 18:00 - 262.7 J - 00:19 - 30 W - 1470 nm`
   - 记录时间取 RTC，格式 `YYYY-MM-DD HH:MM`；未记录时间时该段显示 `---- --:--`。
   - **各数据来源的时间口径**：①AUTOFILL 演示记录由 `demoBuildRecord` 生成，末尾经 `demoStampRandomRtc` 随机附一条合规 RTC——完整年取 2001–2099（`demoRandRange`），月 1–12，日按 `demoDaysInMonth` 取 1..当月天数（闰年规则与 `RtcCheckDate` 一致，2 月闰年 29 天），时 0–23、分 0–59、秒 0–59，故演示记录均显示真实格式时间；②CSV 导入记录仅当源文件第 10 列 RTC 非空才带时间，空列即无时间（显 `----`）；③真实治疗记录在退出 ready 回待机时由 `RtcGetDateTime` 盖章，只要硬件 RTC 已正确校时即显示完整时间。已知边界：片上 `rtcYear` 用 0 表示“无时间”，而 2000 年（`sDate.Year=0`）落盘也为 0，二者无法区分；因此随机年份下限刻意避开 2000、从 2001 起（落盘 1–99，永不为 0），保证可回读显时间。
   - 发射能量底层为 0.1 J（decijoule），显示时除以 10 保留 1 位小数（用整数运算拆整/分，不用浮点）。
   - 发射时间取秒，格式 `MM:SS`；功率取 `laserPower`，单位 `W`；波长单波长如 `1470 nm`，双波长如 `1470+980 nm`。
3. **方案/脉宽行 `GDDC_PAGE_LIST_RECORD_TEXT_SCHEME_WIDTH_0–4`（控件 7–11）**：
   - 连续模式：`大类 序号 - CW`，示例 `Phlebology 1 - CW`。
   - 脉冲模式：`大类 序号 - Pulse - ON 正脉宽 / OFF 负脉宽 ms`，示例 `Phlebology 1 - Pulse - ON 600 / OFF 700 ms`。
   - 自定义方案（`protocol == eCustiom`）：仅显示 `Custom`，不带序号与模式。
   - Endolift 预设（`protocol == eEndolift`，方案分类码 `SCHEME_ENDOLIFT`）按普通大类显示，如 `Endolift 1 - Pulse - ON 50 / OFF 50 ms`；不得再落到 `Custom`。
   - 大类名称复用 `treatmentProtocolName`，序号为 `schemeIndex + 1`。
4. **页码 `GDDC_PAGE_LIST_RECORD_TEXT_PAGE`（控件 12）**：固定格式 `PAGE 当前页/总页数`，例如 `PAGE 1/2`；总页数 = `ceil(recordCount/5)`，无记录时强制 `PAGE 1/1`，严禁 `0/0`。
5. 全部文案为纯 ASCII，符合根目录 `AI_RULES.md` 英文显示至高规格。

### 13.3 空槽位隐藏（不足 5 条）

1. 当槽位 `i` 的记录位置 `recordTop + i >= recordCount` 时该槽为空（如仅 3 条记录，则槽 3–4 为空）。
2. 空槽的 `GDDC_PAGE_LIST_RECORD_TEXT_TIME_ENERGY_i`、`GDDC_PAGE_LIST_RECORD_TEXT_SCHEME_WIDTH_i` 两个文本控件必须 `SetControlVisiable(..., 0)` 隐藏、不显示任何内容（**仅隐藏、不写空串**，与列表页 §10.2 的三文本框“写空串”策略不同，理由见 13.3.4）；`GDDC_PAGE_LIST_RECORD_KEY_DELETE_i` 必须同时隐藏并 `SetControlEnable(..., 0)` 禁止点击。
3. 有效槽位每次刷新显式恢复可见/可点状态，不依赖屏幕默认值。
4. **删除后不足 5 条的具体口径（强制，承接 13.4 示例）**：删除 c 后只剩 a、b、d、e 共 4 条，第 5 槽（`i = 4`）为空——`GDDC_PAGE_LIST_RECORD_TEXT_TIME_ENERGY_4`（控件 6）、`GDDC_PAGE_LIST_RECORD_TEXT_SCHEME_WIDTH_4`（控件 11）必须隐藏（`SetControlVisiable(..., 0)`；**仅隐藏、不写空串**，与列表页 §10.2 不同），`GDDC_PAGE_LIST_RECORD_KEY_DELETE_4`（控件 24）必须同时隐藏并 `SetControlEnable(..., 0)` 禁止点击；其余空槽同理。该规则由 `refreshListRecordDisplay()` 在每次删除确认返回后统一执行，不依赖手动刷新。

### 13.4 翻页与按键

1. `GDDC_PAGE_LIST_RECORD_KEY_PAGE_PREVIOUS`（控件 25）/`GDDC_PAGE_LIST_RECORD_KEY_PAGE_NEXT`（控件 26）：`recordTop` 分别减/加 5，由 `listTreatmentRecordMaxTop()` 夹取到合法整页边界，到首页/末页停止；**窗口确实移动后必须在函数内调用 `refreshListRecordDisplay()` 重新渲染**（仅改 `recordTop` 不渲染则画面不更新）。
2. `GDDC_PAGE_LIST_RECORD_KEY_DELETE_0–4`（控件 20–24）功能：**按下某个 DELETE 键，将删除该键所在行对应的那一条历史治疗记录**。槽位与记录一一对应——第 `i` 行记录的信息显示在 `GDDC_PAGE_LIST_RECORD_TEXT_TIME_ENERGY_i`（控件 2–6）与 `GDDC_PAGE_LIST_RECORD_TEXT_SCHEME_WIDTH_i`（控件 7–11），`GDDC_PAGE_LIST_RECORD_KEY_DELETE_i`（控件 20–24）即删除该行记录。
   - **示例**：当前窗口有 a、b、c、d、e 共 5 条记录，依次显示在 `GDDC_PAGE_LIST_RECORD_TEXT_TIME_ENERGY_0` 至 `GDDC_PAGE_LIST_RECORD_TEXT_TIME_ENERGY_4` 行；点击 `GDDC_PAGE_LIST_RECORD_KEY_DELETE_2`（控件 22）即删除第 3 行记录 c，随后重新刷新本页显示（剩余 a、b、d、e 重排到前 4 行，末行空出）。
   - 删除经确认页 `GDDC_PAGE_DELETE_RECORD` 闭环执行（先确认后删除，见第十四节），防卡按下的禁用/清零机制见 16.10；删除后不足 5 条时空槽文本与 DELETE 键的隐藏、禁用见 13.3。
3. `GDDC_PAGE_LIST_RECORD_KEY_BACK_TO_REVIEW`（控件 27）：notify 先 `treatmentReleaseButton` 弹起本键，再由 `listTreatmentRecordClose()` 清空 `recordPatientId` 并按进入来源返回：默认返回病历列表页 `GDDC_PAGE_LIST_PATIENT`；若由 `GDDC_PAGE_REVIEW_TREATMENT_USER`（24）的 Manage 键进入，则返回 24 并重读该患者行（患者已不存在时回退 `GDDC_PAGE_REVIEW_TREATMENT_NEW`，见 5.7）。
4. `GDDC_PAGE_LIST_RECORD_KEY_EDIT_PATIENT`（控件 28）：notify 先释放本键，再由 `listTreatmentRecordEditPatient()` 跳转患者信息编辑页 `GDDC_PAGE_EDIT_PATIENT`，行为见 13.5。
5. 本页全部按键在屏幕工程均为瞬变按钮（`button_style = 0`，手指松开屏幕自动弹起）。**释放时序（强制，按按键分类）**：
   - `GDDC_PAGE_LIST_RECORD_KEY_BACK_TO_REVIEW`/`GDDC_PAGE_LIST_RECORD_KEY_EDIT_PATIENT`：notify 先 `treatmentReleaseButton`（当前页仍在时解除互锁）再切页，禁止先切页再解锁（设备切走后改由切页安全解锁兜底）；
   - `GDDC_PAGE_LIST_RECORD_KEY_PAGE_PREVIOUS`/`GDDC_PAGE_LIST_RECORD_KEY_PAGE_NEXT`：走 `listTreatmentRecordPageKey` 单点入口、按边界收敛显示与使能（见 16.7、16.8）；
   - `GDDC_PAGE_LIST_RECORD_KEY_DELETE_0–4`：禁用优先、确认页返回时统一处理（见 16.10）。
   各路径统一遵循第十六节；瞬变语义下 `treatmentReleaseButton` 只解除互锁、不再下发 `SetButtonValue(...,0)`。

### 13.5 患者信息编辑（`GDDC_PAGE_EDIT_PATIENT` 复用）

> **命名口径（避免歧义）**：本页页面 ID 宏为 `GDDC_PAGE_EDIT_PATIENT`（`SetScreen` 跳转目标）；本页控件统一以 `GDDC_PAGE_EDIT_PATIENT_*` 为前缀（如 `GDDC_PAGE_EDIT_PATIENT_TEXT_ID`、`GDDC_PAGE_EDIT_PATIENT_KEY_OK`）。即现场所称“EDIT_TREATMENT 页面”即 `GDDC_PAGE_EDIT_PATIENT`，二者指同一页面，固件不混用。

1. 点 `GDDC_PAGE_LIST_RECORD_KEY_EDIT_PATIENT` 由 `listTreatmentRecordEditPatient()` 预填该患者姓名/年龄/性别，ID 行显示 `AR 编号`，并置 `editPatientMode = 1`，`SetScreen(GDDC_PAGE_EDIT_PATIENT)`。
2. `GDDC_PAGE_EDIT_PATIENT_KEY_OK` 在该模式下改走 `listTreatmentEditPatientConfirm()`：调用 `treatmentPatientUpdate()` 原地更新患者信息（id 不变、不追加治疗记录），完成后先经 5.9 的储存提示页（页面 39）停留 1 秒（显示新姓名与 `AR 编号`），再冻结切回记录页 `GDDC_PAGE_LIST_RECORD` 并清 `editPatientMode = 0`。
3. `GDDC_PAGE_EDIT_PATIENT_KEY_CANCEL` 在该模式下走 `listTreatmentEditPatientCancel()`：不更新，回记录页 `GDDC_PAGE_LIST_RECORD`。本页只服务“更新既有患者”，**不存在新建/追加分支**（`listTreatmentCreateStart/Cancel`、`listTreatmentCreateConfirm`、`listTreatmentIsEditPatientMode` 已删除，见归档第 79 条）；`editPatientMode = 0` 仅作防御守卫保留，不承载其他流程。
4. 性别在本页由 `GDDC_PAGE_EDIT_PATIENT_KEY_MALE`（22）/`GDDC_PAGE_EDIT_PATIENT_KEY_FEMALE`（23）两键互斥选择，规则同 17.4：进入页面按预填的患者性别刷新两键按下态（男性男键置 1、女性女键置 1、未选择两键均 0），点另一键即改选并回写 `treatmentLog.gender`，`GDDC_PAGE_EDIT_PATIENT_KEY_OK` 落盘时随姓名/年龄一起写入患者主表（`editPatientMode = 1` 走 `treatmentPatientUpdate`）。本页不设性别菜单、不设性别文本控件。

---

## 十四、单条治疗记录删除确认页 GDDC_PAGE_DELETE_RECORD（页面 ID 17，强制规格）

1. **进入确认页（不直接删除）**：记录页 `GDDC_PAGE_LIST_RECORD` 点击 `GDDC_PAGE_LIST_RECORD_KEY_DELETE_0–4`（控件 20–24）由统一入口 `listTreatmentRecordDeleteKey(slot)` 处理：先禁用 5 个 DELETE 键关闭触摸窗口，再由 `listTreatmentRecordDeleteStart(slot)` 缓存待删记录全局索引到 `deleteRecordGlobalIndex`、下发确认页内容，并在切页前对 `GDDC_PAGE_DELETE_RECORD_KEY_OK`/`GDDC_PAGE_DELETE_RECORD_KEY_CANCEL` 建立未按下基线后 `SetScreen(GDDC_PAGE_DELETE_RECORD)`，即按下 DELETE 后先弹出确认页；不在记录页直接删除，也不在手指仍触摸时立即清零（防卡按下，见 16.10）。
2. **控件**：`GDDC_PAGE_DELETE_RECORD_TEXT_NAME`（控件 1）、`GDDC_PAGE_DELETE_RECORD_TEXT_SUMMARY_0`（控件 2）、`GDDC_PAGE_DELETE_RECORD_KEY_CANCEL`（控件 10）、`GDDC_PAGE_DELETE_RECORD_KEY_OK`（控件 11）。
   - **`GDDC_PAGE_DELETE_RECORD_TEXT_NAME`（控件 1）显示待删记录所属患者**：按“患者姓名 - AR 编号”格式展示该条历史记录对应的患者名字和 ID（与记录页姓名行同口径，见 13.2），不显示通用标题。
3. **`GDDC_PAGE_DELETE_RECORD_TEXT_SUMMARY_0`（控件 2）显示待删记录摘要**：按“治疗日期 - 发射能量 - 发射时间 - 发射功率”四字段展示该条记录的真实数据（不是通用提示语），供用户核对将要删除的对象；该记录无 RTC 时日期段显 `---- --:--`。
4. **`GDDC_PAGE_DELETE_RECORD_KEY_OK`（控件 11）**：`listTreatmentDeleteRecordConfirm()` 调用 `treatmentRecordDeleteByIndex(idx)` 删除该条（墓碑 + 安全压缩），清空缓存索引、重新枚举；**在 `SetScreen(GDDC_PAGE_LIST_RECORD)` 之前**先对记录页控件 20–28 清零、调 `refreshListRecordDisplay()` 重渲染并 `listTreatmentRecordUpdatePageKeys()` 恢复使能，再返回上一级记录页（不依赖切页后的 `NotifyScreen`）。
5. **`GDDC_PAGE_DELETE_RECORD_KEY_CANCEL`（控件 10）**：`listTreatmentDeleteRecordCancel()` 放弃删除、不做任何 EPROM 写入，清空缓存索引；同样在 `SetScreen(GDDC_PAGE_LIST_RECORD)` 前完成清零/重渲染/使能恢复后直接返回上一级记录页。
6. **对应关系与示例**：DELETE 键与窗口行一一对应，`GDDC_PAGE_LIST_RECORD_KEY_DELETE_i` 删除第 i 行（该行信息显示在 `GDDC_PAGE_LIST_RECORD_TEXT_TIME_ENERGY_i`、`GDDC_PAGE_LIST_RECORD_TEXT_SCHEME_WIDTH_i`）。当前窗口有 a、b、c、d、e 共 5 条记录时，点击 `GDDC_PAGE_LIST_RECORD_KEY_DELETE_2`（控件 22）即删除第 3 行记录 c，确认返回后重新刷新本页，剩余 a、b、d、e 重排到前 4 行；只剩 4 条记录后第 5 槽为空，`GDDC_PAGE_LIST_RECORD_KEY_DELETE_4`（控件 24）必须隐藏并 `SetControlEnable(..., 0)`（空槽两文本同样清空隐藏，见 13.3）。
7. 两个按键在屏幕工程均为**瞬变型**（`button_style = 0`，与文首交互总纲、第十二节一致），其释放统一遵循 16.2.4（notify 层无条件 `treatmentReleaseButton`）；本闭环为强制规格，不得改为点 DELETE 直接删除或跳过确认。

---

## 十五、患者 ID 编码规则（AR 前缀，强制规格）

1. **编码格式**：`AR` + 一个空格 + 至少 4 位递增数字，不足 4 位前面补零，例如 `AR 0001`、`AR 0002`、`AR 0011`。
2. **EPROM 只存数字**：为节省空间，患者行 `patientRecord_t.id` 与记录外键均只存 `uint16_t` 递增数字，不存 `AR` 前缀或空格；在 HMI 显示与 CSV 导出/导入时由软件自动加/去 `AR ` 前缀。
3. **自动生成、不可手动修改**：新建患者编号**最小空缺优先回收复用、无空缺才取最大数字加 1**（`treatmentPatientSuggestId` / `FirstFreePatientId`），不接受手动输入；删除患者留下的编号会被后续新患者优先复用，但既有患者自身编号永不重编号。
4. **新患者分配新 ID，老患者复用**：再次治疗选择已有患者时追加治疗记录、沿用原 ID；新建患者的具体编号由数据层按本节第 3 条的最小空缺规则分配（某个时点的已分配编号属于运行数据，不在本强制规格中记录）。
5. **同名不代表同一患者**：选择已有患者即复用其 ID；选择 Create New Patient 则生成新 ID，即使姓名相同也视为不同患者。
6. **CSV 落地**：导出 ID 列输出 `AR 0001`，导入由 `treatmentCsvParseId()` 解析回数字（同时兼容旧版纯数字列）；ID 数字范围对齐片上 `PATIENT_ID_LIMIT`。
7. 本规则任何改动必须先更新本节，并同步 HMI 显示、`treatmentCsv.c` 前缀处理与 `treatment.c` 分配逻辑。

---

## 十六、病历相关 12 页按键互锁（强制规格；覆盖 12 页）

### 16.1 适用范围与目标

1. 本规格适用于以下 **12 个病历相关页面**上的全部按键控件：

| 页面 ID | 页面宏 |
|---|---|
| 14 | `GDDC_PAGE_LIST_PATIENT` |
| 15 | `GDDC_PAGE_DELETE_PATIENT` |
| 16 | `GDDC_PAGE_LIST_RECORD` |
| 17 | `GDDC_PAGE_DELETE_RECORD` |
| 18 | `GDDC_PAGE_EDIT_PATIENT` |
| 19 | `GDDC_PAGE_REGISTER_PATIENT` |
| 20 | `GDDC_PAGE_OPERATOR_USB` |
| 21 | `GDDC_PAGE_OPERATOR_USB_SAVE` |
| 22 | `GDDC_PAGE_OPERATOR_USB_LOAD` |
| 23 | `GDDC_PAGE_REVIEW_TREATMENT_NEW` |
| 24 | `GDDC_PAGE_REVIEW_TREATMENT_USER` |
| 25 | `GDDC_PAGE_DISCARD_TREATMENT` |

2. 目标：任一按键按下（置 1）后，到该按键被单片机重新清零（置 0）的这段“在途”时间内，**同页及跨页的其他所有按键都必须锁定、无法按下**，防止在途动作（FRAM 读写、切页、删除、U 盘读写等）未完成时误触其他按键。
3. 非上述 12 页的页面（待机、方案、诊断、校准、选项、READY 等）不参与本互锁，其按键行为保持原样，互锁门对这些页面直接放行。
4. **`GDDC_PAGE_POPUP_RECORD_SAVE`（页面 39）不参与本互锁**：该页只做 1 秒储存提示、无任何按键控件（见 5.9），触摸无效属正常；其进出不影响在途按键的锁定与释放。

### 16.2 触发、锁定与放行语义

1. **触发（Arm）**：在 12 页内任一按键上报 `state = 1`（按下），且当前无在途按键时，互锁立即记录该按键的“画面 + 控件 ID”并进入在途态。
2. **锁定**：在途期间，凡画面或控件 ID 与在途按键不一致的其他按键上报 `state = 1`，一律拒绝（`NotifyButton` 直接 `return`，不执行任何功能）；锁定对同页其他按键与跨页按键同等生效。
3. **同一按键重复通知放行**：在途按键自身重复上报 `state = 1`（屏幕重发/轮询）时放行，不视为新按键，保证在途动作自身的事件链路不被自己的锁阻断。
4. **弹起释放（统一在 notify 层无条件执行）**：
   - 12 页除三页性别两键外的按键（性别两键仅存在于 `GDDC_PAGE_EDIT_PATIENT`/`GDDC_PAGE_REGISTER_PATIENT`/`GDDC_PAGE_REVIEW_TREATMENT_NEW`）在屏幕工程均为瞬变按钮（`button_style = 0`，手指松开时屏幕自动弹起并补发 `state = 0`），故**每个按键都在 `NotifyButton` 对应分支 `if(state)` 内、调用功能函数之后无条件调用 `treatmentReleaseButton(screen, control)`**；瞬变语义下该函数只同步解除互锁、不再下发 `SetButtonValue(..., 0)`，物理弹起由屏幕完成。**例外定义（不构成对“无条件释放”要求的违反）**：被业务防御直接丢弃的输入——如核对页改选模式 `verifySelectMode != 0` 时对跨键 `state = 1` 的 `break` 丢弃——并不形成在途动作、也不存在在途按键，无需调用 `treatmentReleaseButton`；除此之外“无条件释放”的要求不变。三页性别两键为 `button_type = 1`、`button_style = 2`（按下置位，见本纲第 5 条与 17.4）；其"选中按下态"是固件按 17.4 主动置位的显示态、不是物理按下，`treatmentReleaseButton` 与 16.6 的弹起基线都不得清零它。
   - 释放不得放在功能函数内部的守卫之后：即使功能函数因空槽位、边界、忙状态或校验失败而提前 return（空操作），互锁仍必须解除，严禁出现“按下后互锁无任何路径释放”的死锁。
   - **唯一例外（异步确认键）**：`GDDC_PAGE_OPERATOR_USB_SAVE_KEY_OK`/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_OK` 按下只授权（`usbState` 6→7），实际 CSV 读写在 `listTreatmentUsbLoop` 中完成；该确认键在 loop 工作全部执行完毕后才解除互锁，不在 notify 释放。
   - 若确认页被别处切走（中止路径），由 loop 对该页确认键/取消键统一处理（见 16.3）。
5. 互锁只保存“是否在途 + 画面 ID + 控件 ID”三个标量，不按页面或控件数量分配数组，RAM 开销恒定。

### 16.3 切页安全解锁（防永久锁死）

1. 页面切换完成通知 `NotifyScreen(screen_id)` 触发时，若新页面与在途按键所在页面**不同**（原页面被切走，其按键无法再走正常复位路径），强制解除互锁，避免新页面被上一页遗留的在途锁永久屏蔽。
2. 若新页面与在途按键所在页面**相同**（同一页面的加载/重发通知），不解锁，避免在途动作期间被误放行；在途按键仍由其功能完成路径正常释放。
3. USB 确认页被别处切走的中止路径（见第十二节、4.4）由 `treatmentReleaseButton` 对该页确认键/取消键同步解除互锁，与本条切页安全解锁互为兜底。

### 16.4 与现有触摸状态门的分层关系

1. `NotifyButton` 顶部按顺序串联两道门，**两道都放行才继续分发**：
   - 第一道 `treatmentButtonLockAllowed(screen, control, state)`：本规格的 12 页按键互锁，先判定；
   - 第二道 `listTreatmentUsbButtonAllowed(screen, control)`：既有的 USB 忙/删除确认流程状态门（删除确认等待、U 盘读写忙等期间屏蔽无关触摸），保留不变。
2. 两道门职责不同、不得互相替代：互锁门管“单键在途期间其他键不可按”，状态门管“特定业务流程期间只放行指定控件”；新增业务流程状态门时应接在互锁门之后，不得绕过互锁门。

### 16.5 页面实现位置与启用状态

1. `GDDC_PAGE_REVIEW_TREATMENT_NEW`（23）、`GDDC_PAGE_REVIEW_TREATMENT_USER`（24）、`GDDC_PAGE_DISCARD_TREATMENT`（25）均须建立 `SetScreen`/`NotifyButton` 分支并启用：退出 ready 且有发射时，`listTreatmentPrefillSelectedPatient()` 返回 0 进 23、返回 1 进 24；放弃记录统一进入 25。两核对页的按键须在 `NotifyButton` 分支内无条件 `treatmentReleaseButton`（USER 页 Manage 键同样适用），与本规格一致；页面重编号后原 `GDDC_PAGE_READY` 顺延为页面 26。
2. 实现位置：
   - 互锁状态与判定/放行/释放函数（`treatmentIsLockPage`、`treatmentBtnLockArm/Release/Reset`、`treatmentButtonLockAllowed`、`treatmentReleaseButton`）：`MainApp/treatmentHmi.c`，对外声明在 `MainApp/treatmentHmi.h`。
   - 互锁门接入与各按键释放点：`MainApp/dcHmiNotifyButton.c`、`MainApp/treatmentHmi.c`。
3. 本规格为强制规格：任何新增病历相关页面若需要同样的“在途互锁”，必须先在 16.1 表中登记页面 ID，并确认其按键在 `NotifyButton` 分支内无条件调用 `treatmentReleaseButton`（异步动作键在其完成路径释放），否则该页面按键可能在途后无法正常解锁。

### 16.6 进入/重进页面的按键基线（瞬变口径）

1. 瞬变按钮（`button_style = 0`）切页重绘后默认即未按下；进入与重新进入（含从其他页返回、翻页、过滤重建）时，固件仍可在各 refresh 内对目标页按钮下发幂等 `SetButtonValue(...,0)` 作为防边界残留基线，但这不再是按钮弹起的依赖——按钮的物理弹起由屏幕在手指松开时自动完成。
2. 选中患者不再用按钮 down 态高亮，其归属由 `selectedPatientId/Name` 保持（见第五节）。

### 16.7 翻页键边界收敛（显示+使能，强制）

1. 翻页键按下即翻页，并由单点 helper 按边界确定性收敛"显示 + 使能"（`SetControlVisiable` 与 `SetControlEnable` 同值下发，不得只下发其中一个）：
   - `GDDC_PAGE_LIST_PATIENT` 经 `listTreatmentUpdatePageKeys()`：首页（`topIndex = 0`）**隐藏并禁用** `GDDC_PAGE_LIST_PATIENT_KEY_PAGE_UP`，末页（`topIndex = maxTop`）**隐藏并禁用** `GDDC_PAGE_LIST_PATIENT_KEY_PAGE_DOWN`。该 helper 同时由 `refreshListTreatmentDisplay()` 每轮调用（进入、翻页、搜索、删除、新建、U 盘返回等全部重渲染路径），并在 `NotifyScreen(GDDC_PAGE_LIST_PATIENT)` 冷加载中显式调用一次，避免屏幕工程默认可见把边界键重新显示出来。
   - `GDDC_PAGE_LIST_RECORD` 经 `listTreatmentRecordUpdatePageKeys()`：首页（`recordTop = 0`）**隐藏并禁用** `GDDC_PAGE_LIST_RECORD_KEY_PAGE_PREVIOUS`，末页（`recordTop = maxTop`）**隐藏并禁用** `GDDC_PAGE_LIST_RECORD_KEY_PAGE_NEXT`。该 helper 由 `refreshListRecordDisplay()` 每轮调用（进入、翻页、删除返回、编辑患者返回等全部重渲染路径），并在 `NotifyScreen(GDDC_PAGE_LIST_RECORD)` 冷加载中显式调用一次，与列表页 14 同构。
2. 被隐藏/禁用的按键既不可见、也不响应触摸、不产生 `state=1`；0 条或不足 1 页时两页的两键均隐藏禁用。离开边界后在最近一次重渲染中自动恢复显示与使能，不得等下一次交互才恢复。

### 16.8 翻页入口（瞬变，无去抖无延迟）

1. `GDDC_PAGE_LIST_PATIENT` 的 `listTreatmentPageKey(dir)` 与 `GDDC_PAGE_LIST_RECORD` 的 `listTreatmentRecordPageKey(dir)`（dir 0=向前、1=向后）是翻页键在 `state=1` 的唯一入口：按下直接移动窗口并渲染，再调用 16.7 的 helper 按新边界收敛显示与使能。
2. 不使用任何 `*_DEBOUNCE_MS`/`*_DELAY_MS` 去抖或定时；按钮松开由屏幕自动完成，互锁由 `state=0` 经 `treatmentButtonLockAllowed` 解除。

### 16.9 数据层批量读（翻页跟手）

1. 数据层 `treatmentRecordReadRows()` 以单事务地址自增连续读取若干 28 字节行，refresh 分块批量读、提取每行首字段 `patientId` 计数，避免逐条 SPI 事务的开销，记录扫描耗时显著降低，翻页跟手。

### 16.10 `GDDC_PAGE_LIST_RECORD` DELETE 键禁用优先（强制）

1. `listTreatmentRecordDeleteKey(slot)` 是 `GDDC_PAGE_LIST_RECORD_KEY_DELETE_0–4` 在 `state=1` 的唯一入口：先校验槽位与 `recordTop+slot < recordCount`，非法则复位互锁返回；清掉残留 `deleteRecordGlobalIndex`，再对 5 个 DELETE 键 `SetControlEnable(0)` 关闭动作窗口触摸，随后进入 `GDDC_PAGE_DELETE_RECORD` 并 `treatmentBtnLockReset()` 解除本页互锁。
2. 从 `GDDC_PAGE_DELETE_RECORD` 返回（OK 与 CANCEL 同构）在 `SetScreen(GDDC_PAGE_LIST_RECORD)` 之前完成重渲染与使能恢复，不依赖切页后的回调；只禁用 5 个 DELETE 键，不碰 `GDDC_PAGE_LIST_RECORD_KEY_BACK_TO_REVIEW`/`GDDC_PAGE_LIST_RECORD_KEY_EDIT_PATIENT`。

---

## 十七、新建患者注册页 GDDC_PAGE_REGISTER_PATIENT（页面 ID 19，强制规格）

### 17.1 进入入口

经注册页 `GDDC_PAGE_REGISTER_PATIENT`（19）新建患者，当前只有一条入口：

- **列表页手动新建（与 ready 流程完全无关）**：在 `GDDC_PAGE_LIST_PATIENT` 点击 `GDDC_PAGE_LIST_PATIENT_KEY_CREATE_NEW`（控件 39）进入注册页 `GDDC_PAGE_REGISTER_PATIENT`，仅用于手动建立新患者；该入口不要求发射过激光，也不依赖 ready -> standby 的状态转换，随时可从列表页发起。

> 注：现场新建患者只在核对页 `GDDC_PAGE_REVIEW_TREATMENT_NEW`（23）本页录入姓名/年龄/性别（见 5.6），**不再跳转注册页 `GDDC_PAGE_REGISTER_PATIENT`**；已有患者的确认在 `GDDC_PAGE_REVIEW_TREATMENT_USER`（24）只读显示（见 5.7）。注册页不再承担激光流程的患者录入。另按所有者口径：核对流程（`verifySelectMode = 1`）只允许 `SELECT` 已有患者，列表页 `GDDC_PAGE_LIST_PATIENT_KEY_CREATE_NEW` 与 `GDDC_PAGE_LIST_PATIENT_KEY_USB_TRANSFER` 在核对模式下**一律隐藏并禁用**（见 5.6 第 5 条），注册页与 USB 操作页均不参与核对流程。

### 17.2 按键出口

- `GDDC_PAGE_REGISTER_PATIENT_KEY_CANCEL`（控件 21；编辑页对应 `GDDC_PAGE_EDIT_PATIENT_KEY_CANCEL`）：**不写入任何数据**，按 `listTreatmentCtx.registerReturnPage` 返回来源页：列表页 `GDDC_PAGE_LIST_PATIENT`（唯一来源，当前恒为 14）。
- `GDDC_PAGE_REGISTER_PATIENT_KEY_OK`（控件 20）：校验通过后按“有无待存快照”分两种出口——
  - 列表页手动新建（`pendingValid == 0`）：`treatmentPatientCreate` 只建 24 字节患者行，不追加治疗记录，随后先经 5.9 的储存提示页（页面 39）停留 1 秒，再回列表页 14，新建患者出现在过滤视图首屏。
  - 存在待存快照（`pendingValid != 0`，编辑器/漏抓兜底路径）：**本分支当前无导航入口（注册页唯一入口是列表页 `CREATE_NEW`），属防御性保留，见《软件缺陷列表》DEF-HMI-004；启用前须先改本节、补入口与验收项，不得按现有措辞当作已上线行为。** `treatmentPatientCreate` 建患者后，同一次点击内以新 id 调 `treatmentEpromAddToPatient` 追加 28 字节记录，成功先经 5.9 的储存提示页停留 1 秒，**再按 5.4 第 4 条清空选择**回待机页；追加失败保留待存、留本页提示重试（与 5.5 第 5 条锁定态同理），锁死的是**本注册页**的 `GDDC_PAGE_REGISTER_PATIENT_TEXT_NAME`（2）/`GDDC_PAGE_REGISTER_PATIENT_TEXT_AGE`（3）/`GDDC_PAGE_REGISTER_PATIENT_KEY_MALE`（22）/`GDDC_PAGE_REGISTER_PATIENT_KEY_FEMALE`（23）四项（`SetControlEnable(...,0)`，`treatmentLog.id != 0` 时该锁定态在渲染时保持，`id == 0` 时恢复 `1`），不得把锁定函数作用到核对页 23 的控件上（审计口径）。
  - 该键**不再**经 `treatmentEpromAdd` 隐式建患者，也不存在“只建患者再回核对页”的分支（核对流程不走注册页，见 17.1 注）。
- `registerReturnPage` 为 RAM 态字段（`listTreatmentCtx`），不落盘；当前注册页唯一入口是列表页 `CREATE_NEW`，故取值恒为 `GDDC_PAGE_LIST_PATIENT`。

### 17.3 患者 ID 自动生成（`GDDC_PAGE_REGISTER_PATIENT_TEXT_ID`，控件 1）

进入注册页时，`GDDC_PAGE_REGISTER_PATIENT_TEXT_ID`（控件 1；编辑页对应 `GDDC_PAGE_EDIT_PATIENT_TEXT_ID`）自动生成并显示下一个患者 ID：

1. **无空缺**：取机内最大 ID 加 1。例如最后一个 ID 为 `0098`，则生成 `0099`；
2. **有空缺优先补空缺**：若最大 ID 之前存在一个或多个空缺，取其中**最小**的空缺 ID。例如机内有 `0001`–`0011`、`0013`、`0098`，则生成 `0012`；
3. ID 以 4 位数字显示、不足补零；取值范围 `1 … PATIENT_ID_LIMIT（32767）`，`AR ` 前缀的显示口径按第十五节。

### 17.4 姓名、年龄、性别字段

- **姓名** `GDDC_PAGE_REGISTER_PATIENT_TEXT_NAME`（控件 2）：输入内容作为患者名称；长度超过系统约定 `CONFIG_TREATMENT_NAME_LEN`（18 个字符）时，**截断到 18 个字符**并补字符串结束符。
- **年龄** `GDDC_PAGE_REGISTER_PATIENT_TEXT_AGE`（控件 3）：对应数值作为患者年龄，**按实际人类有效年龄判断**输入是否合法（非数字、负数、0 或超出人类有效年龄上限均判非法）。**进入本页时若年龄未填写（`age = 0`）必须保持完全空白、不得显示数字 `0`（强制）**：`dcHmiShowTreatmentCommon` 仅在 `age != 0` 时才格式化输出数字，`age = 0` 时下发空串；该口径同时适用于复用此函数的 `GDDC_PAGE_EDIT_PATIENT` 及待存记录显示。
- **性别（全局编码，强制）**：全工程统一 `GENDER_ENUM` 逻辑编码——**男性 `MALE = 1`，女性 `FEMALE = 2`，未选择 `0`**（treatment.h 定义，持久层与 `treatmentLog` 均用此值）；`0` 只在录入阶段出现，保存时判非法。
- **性别输入＝男/女两键互斥（强制；过程叙事见《病历列表页UI规格_过程叙事归档_20261218.md》N26-07、N27-10）**：`GDDC_PAGE_EDIT_PATIENT`、`GDDC_PAGE_REGISTER_PATIENT`、`GDDC_PAGE_REVIEW_TREATMENT_NEW` 三页各用两个按键表达性别，男键在前、女键在后——`GDDC_PAGE_EDIT_PATIENT_KEY_MALE`（22）/`GDDC_PAGE_EDIT_PATIENT_KEY_FEMALE`（23）、`GDDC_PAGE_REGISTER_PATIENT_KEY_MALE`（22）/`GDDC_PAGE_REGISTER_PATIENT_KEY_FEMALE`（23）、`GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_MALE`（23）/`GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_FEMALE`（24）。三页原来的性别菜单（`GDDC_PAGE_EDIT_PATIENT_MENU_GENDER`、`GDDC_PAGE_REGISTER_PATIENT_MENU_GENDER`、原 `GDDC_PAGE_VERIFY_TREATMENT_MENU_GENDER`）与性别文本控件（`GDDC_PAGE_EDIT_PATIENT_TEXT_GENDER`、`GDDC_PAGE_REGISTER_PATIENT_TEXT_GENDER`、原 `GDDC_PAGE_VERIFY_TREATMENT_TEXT_GENDER`）**一律删除**，屏幕工程、`dcHmiRes.h`、固件均不得再引用；性别不再有任何文本输入或菜单选择路径，`NotifyMenu` 不得再承担性别回写。`GDDC_PAGE_REVIEW_TREATMENT_USER` 不设性别两键，性别只在本页合并文本中显示（见 5.7）。
- **两键互斥与选中态（强制；按键风格按所有者确认）**：两键在屏幕工程实测为 `button_type = 1`（type=1 为按下/抬起均通知，以屏幕工程手动配置为准，项目规则禁止为对齐规格反改大彩按键类型）、`button_style = 2`（按下置位，承认屏工程现状）；按下上报 `state = 1`，松开由屏幕上报 `state = 0`；固件在 `NotifyButton` 的 `state = 1` 分支把 `treatmentLog.gender` 置为 `MALE`/`FEMALE`，并在同一次动作内对选中键下发 `SetButtonValue(screen, 选中键, 1)`、对另一键下发 `SetButtonValue(screen, 另一键, 0)`，以"按下图形（实心圆）＝已选、弹起图形（空心圆）＝未选"表达当前选择，任一时刻最多一键按下。`gender = 0` 时两键均下发 `0`。按下置位键在手指松开时屏幕会重绘该键，按下帧清掉的另一键可能被重绘覆盖；因此 `state = 0` 分支必须再调用 `listTreatmentGenderRefresh(screen)`，按 `treatmentLog.gender` 重发"选中键 1、另一键 0"，保证松开后仍严格互斥；重复按已选键时同样保持该键按下，不允许两键都弹起。
- **键面文字与选中图形（分工，强制）**：固件只负责用 `SetButtonValue` 表达"哪一键处于按下态"，不下发任何图形或圆点文本；键面文字（ASCII `Male`/`Female`）与选中/未选中的圆形标记由美工在屏幕工程里做成按键的按下/弹起两态图片。两态图片到位前，屏幕工程以 `font_color_down`（按下文字变色）作为临时可视提示。固件侧禁止把 `●`/`○` 等非 ASCII 符号当文本下发（《AI_RULES.md》第 1 章），但图片内容本身不在固件规格范围内。
- **进入页面按性别刷新两键（强制）**：跳转到三页之前/之后，固件按当前 `treatmentLog.gender` 刷新两键按下态——男性：男键 1、女键 0；女性：男键 0、女键 1；未选择：两键均 0。该刷新不依赖用户点击，也不允许残留上一页的按下态；`GDDC_PAGE_REVIEW_TREATMENT_USER` 不设性别两键，性别只在合并文本中显示（见 5.7）。
- **刷新时序兜底**：选中态由固件置位，若上板发现屏幕在松手/冷加载后自行清掉该按下态，必须在 `NotifyScreen` 冷加载完成分支与所在页的分段刷新函数内重发同一组 `SetButtonValue`，不得改用文本控件或菜单回显。
- **进入注册页前无条件清空（强制）**：每次经 `listTreatmentEnterRegisterPage` 进入 `GDDC_PAGE_REGISTER_PATIENT` 时，函数在最开头先调用 `listTreatmentClearRegisterFields()`，把 `GDDC_PAGE_REGISTER_PATIENT_TEXT_NAME`（控件 2）、`GDDC_PAGE_REGISTER_PATIENT_TEXT_AGE`（控件 3）、`GDDC_PAGE_REGISTER_PATIENT_TEXT_SUMMARY_0`（控件 4）下发空串清空，并把 `GDDC_PAGE_REGISTER_PATIENT_KEY_MALE`（22）/`GDDC_PAGE_REGISTER_PATIENT_KEY_FEMALE`（23）下发 `SetButtonValue(...,0)`（原 `TEXT_GENDER`（4）已删除），再执行“先清后绘”（随后由 `dcHmiShowTreatmentCommon` 与性别两键刷新逻辑按当前 `treatmentLog` 回填，未选择则两键保持弹起），杜绝上一次录入内容残留。

### 17.5 非法输入提示

姓名、年龄、性别中**任一项缺失或不符合人类实际情况**时，禁止写入并停留在注册页，在 `GDDC_PAGE_REGISTER_PATIENT_TEXT_SUMMARY_0`（控件 4）显示：

> "Invalid input, please re-enter!"

用户重新填写至全部合法后，按 `GDDC_PAGE_REGISTER_PATIENT_KEY_OK` 才允许新建患者。

### 17.6 校验类按键瞬变（强制，按瞬变口径；事件驱动/定时释放口径已废止）

1. `GDDC_PAGE_REGISTER_PATIENT_KEY_OK`（控件 20）与两个核对页的 `GDDC_PAGE_REVIEW_TREATMENT_NEW_KEY_SAVE_RECORD`（控件 20）、`GDDC_PAGE_REVIEW_TREATMENT_USER_KEY_SAVE_RECORD`（控件 20）在屏幕工程中均为瞬变按钮（`button_style = 0`）：按下上报 `state = 1`，执行业务校验/落盘；松开时屏幕自动把按钮弹起并上报 `state = 0`，由 `treatmentButtonLockAllowed` 解除互锁。
2. 输入非法时，动作函数在对应提示文本框（如 `GDDC_PAGE_REGISTER_PATIENT_TEXT_SUMMARY_0`）显示英文错误并停留本页，不发任何清零帧；按钮随手指松开自动弹起，短按、长按行为一致，从机制上消除卡按下。

### 17.7 弹出层返回与字段清空（强制，按瞬变口径）

1. 点 `GDDC_PAGE_REGISTER_PATIENT_TEXT_NAME`/`GDDC_PAGE_REGISTER_PATIENT_TEXT_AGE` 弹出系统键盘，弹出层关闭返回时屏幕重绘本页；瞬变按钮重绘后默认弹起，不再需要弹出层延迟释放（原 `treatmentPopupReleaseArm`/`treatmentPopupReleaseLoop` 已删除）。**性别两键不再有弹出层**：`GDDC_PAGE_REGISTER_PATIENT_KEY_MALE`（22）/`GDDC_PAGE_REGISTER_PATIENT_KEY_FEMALE`（23）为 `button_style = 2`（按下置位）按键，点一下即回写性别并置位选中态，不弹菜单、不弹键盘（原 `GDDC_PAGE_REGISTER_PATIENT_KEY_GENDER` 弹菜单路径已废止）。
2. 字段清空仍按“预刷新 + 冷加载完成重发”保证：`listTreatmentRenderRegisterDisplay` 封装“先清空再渲染”，`listTreatmentEnterRegisterPage` 在 `SetScreenUpdateEnable(0)` 冻结后预刷新后台页，再 `SetScreen`、`SetScreenUpdateEnable(1)` 解冻；`NotifyScreen` 的 `GDDC_PAGE_REGISTER_PATIENT` 分支在冷加载完成后再次调用该渲染函数重发，可靠清空上一次输入。

---

## 十八、病历容量进度条 GDDC_PAGE_LIST_PATIENT_PROGRESS_CAPACITY（控件 ID 50，强制规格）

1. 列表页病历容量只用进度条表达，**不再使用文本控件**：原 `GDDC_PAGE_LIST_PATIENT_TEXT_CAPACITY`（历史控件号 16——该号现行归搜索框 `GDDC_PAGE_LIST_PATIENT_TEXT_SEARCH_NAME`，见 4.0 节首段；当时显示 `P:患者数/R:记录数`）已删除，固件不得再引用；屏幕工程与固件均不得恢复该文本控件。
2. 控件属性以屏幕工程 `vTFT_HMI/GDDC_PAGE_LIST_PATIENT.tft` **实测**为准（2027-01-02 读工程 XML，控件 `id = 50`）：`type = progress`、`min_value = 0`、`max_value = 100`、`value = 0`、`enable_sliding = 0`（只读，不接受触摸拖动）、`show_text = 0` 且 `show_percent = 0`（控件内**不**显示数值/百分比，容量只由填充长度表达）、位置 x=231 / y=54、尺寸 343×10、`font = 5`。本条第 2 版原写 `show_text = 1`、位置 x=29 / y=20、尺寸 166×24，与工程不符，已按实测订正（2027-01-02 审计 S-08）。
3. 数值语义为**病历区块已用百分比**，0 = 全空、100 = 全满，越满数值越大；固件经 `SetProgressValue(GDDC_PAGE_LIST_PATIENT, GDDC_PAGE_LIST_PATIENT_PROGRESS_CAPACITY, percent)` 下发 0–100 的整数，控件按起始/终止值自行换算填充长度，固件不做浮点运算。
4. 计算公式固定为 `percent = (CONFIG_EPROM_TREATMENT_SIZE - treatmentGetFreeBytes()) * 100 / CONFIG_EPROM_TREATMENT_SIZE`：
   - `CONFIG_EPROM_TREATMENT_SIZE` 为病历区块总字节数（G5 板为浮动值，占满 EPROM 剩余空间）；
   - `treatmentGetFreeBytes()` 返回患者表与记录表之间的剩余空闲字节（`FreeBytesPR`），已用字节 = 区块总字节 − 空闲字节；
   - 整数除法向下取整；空闲字节 ≥ 总字节时按 0 处理，结果超过 100 时强制钳到 100（防御性，不允许越界填充）。
5. 刷新时机：随 `refreshListTreatmentDisplay()` 统一刷新，即进入列表页、翻页、搜索、新建患者/记录、删除患者/记录、U 盘导入返回等所有重渲染路径都会同步更新；数值为全局口径，**不受搜索过滤与窗口位置影响**。
6. 患者数/记录数的文本展示不作保留：需要看具体数量时走 `GDDC_PAGE_OPERATOR_USB`（控件 1，`Existing patients: X, total treatment records: Y`，见 4.0 第 2 条），列表页只保留容量直观表达。

## 十九、验证与证据留存矩阵（强制）

> **作用**：第一至十八节全为行为强制，质量门 §6 已声明「机检只判可机检项，流程与时序须人工/上板」。本节把剩余验证责任逐条显式分配：每行给出「条款 | 手段 | 期望值 | 证据留存」。**改动或审计本节涉及的页面时，提交说明必须写明本轮覆盖了哪几行、哪几行未验**——未验项不得写成「已验证」。

> **手段代号**：`M` 机检 = `tools/audit_rules.ps1`（19 项）+ `tools/rules_index.ps1 -Check/-CheckRefs`；`C` CLI = `tools/cli_serial.ps1` 上的 `rec_stat` / `rec_list` / `rec_pat` / `rec_show` / `rec_check` / `rec_del_pat` / `rec_del_rec` / `rec_demo` / `eprom_clear` / `rtc_get` / `rtc_set` / `reset_mcu` / `reset_hmi`（命令全集与用法以 `sPlcPort/sPlcCli.c` 命令表为准）；`S` 源码静态核对（按函数名与常量指代，**不写行号**，行号属时变坐标）；`B` 上板手测（真机触摸 + 串口回显 + 屏目检）；`G` 屏工程实测（读 `vTFT_HMI/*.tft` 工程 XML，**AI 不改工程**）。

> **判定格式（强制）**：任一行结论必须**同时**给出「期望值 / 实际值 / 判定」三项，缺一即视为未验。数值类结论必须标证据级：`[实测]`（屏工程或上板）、`[CLI 回显]`、`[代码推算]`、`[待确认]`。

> **证据留存（强制）**：`M` → 提交说明写工具名 + 退出码 + 项数与违规数；`C` → 提交说明贴原始回显（可截关键行，`out/` 产物不入库）；`B` → 提交说明写板型、固件构建时间、操作序列、观察结果，失败项登记 `软件缺陷列表.md` 并给 `DEF-*` 编号；`G` → 规格内就地标 `[实测]`，并在 `病历规格变更日志归档.md` 追加条目。

### 19.1 条款矩阵

| 条款 | 手段 | 期望值 | 证据留存 |
|---|---|---|---|
| 一、页码（控件 17） | `B`+`S` | 文案 `PAGE n/m`；n ∈ [1, m]；m = ⌈命中数 / 5⌉；每页固定 5 格，末页不足仍 5 格 | 上板目检记录 |
| 二、搜索框（16）/ 姓名列 | `B`+`S` | 过滤后页码与 `PAGE n/m` 同步重算；同格同时显示 `AR %04u` 与 `Records: %u`；关闭/重进不残留上次过滤 | 上板目检记录 |
| 三、关闭键（38） | `B`+`S` | `state = 1` 经统一返回函数回待机页，不直拼 `SetScreen` | 源码核对 + 目检 |
| 4.0 USB 操作页 | `B`+`S` | 控件 1 显示 `Existing patients: X, total treatment records: Y`；控件 2 在位为 `USB disk ready for patient record transfer.` / `No USB disk detected.`，完成后显示本次结果 | 目检记录 |
| 4.1–4.3 确认页 | `B`+`G`+`S` | 标题与提示来自底图、固件不写控件 2/3/4；计数行为 `Export %u patients and %u records to USB?` / `Replace %u patients and %u records with USB backup?`；文案 ≤ 59 / 60 字符（`font = 6`，602 / 611 px `[实测]`） | `G` 实测记录 + 目检 |
| 4.4 触摸与状态约束 | `S`+`B` | `usbState` 只经单一入口迁移（0 / 6 / 7 / 8）；确认页被切走时 loop 中止并弹起两键、恢复使能 | 源码核对 |
| 4.5 进度条 | `S`+`G` | 只下发 0–100 整数；控件 `show_text = 0`、`show_percent = 0`、343×10 at (231,54) `[实测]`；屏侧自行换算填充长度 | 规格内 `[实测]` 标注 |
| 4.6 U 盘异常处理 | `S`+`B` | 卷访问互斥等锁 3 s、挂载等待 20 s 均超时返回错误码而非死等；`TREATMENT_USB_ERR_*` 分支与文案一一对应 | 拔盘 / 插错盘 / 非 FAT 上板 |
| 五、患者选择闭环 | `B`+`C` | 选中后自动回待机且在 `TEXT_PATIENT_NAME` 显示患者名；`rec_pat <id>` 与屏上姓名一致 | 上板 + CLI 回显 |
| 5.3 占位串 | `B`+`C` | `no patient selected` 全小写 ASCII、19 字符完整可见（209 px ≤ 控件 220×30、`font = 7`、11 px/字符）、居中不偏移 | `DEF-HMI-012` 上板目检项 |
| 5.4 / 5.5 会话单位与清空 | `C`+`S` | 一次 ready 会话 = 1 条记录；`rec_show` 各字段自洽；治疗完成回待机后 `selectedPatientId = 0` 且占位串重现 | CLI 回显 |
| 5.5 锁定态 | `S`+`C` | `treatmentEpromAddToPatient` 失败后四项 `SetControlEnable(...,0)`、`KEY_SAVE_RECORD` 仍可用；离开或重进恢复 `1` | 见 19.3 注入 |
| 5.6 NEW 页（23） | `B`+`S` | 三项必填后才建患者；核对模式下 `CREATE_NEW`(39) / `USB_TRANSFER`(40) / `CLEAR_SELECT`(30) 同时隐藏禁用；两键互斥唯一选中 | 目检记录 |
| 5.7 USER 页（24） | `B`+`S` | 只读；`KEY_SAVE_RECORD` **永不禁用、不置灰、不隐藏** | 目检记录 |
| 5.8 READY 画面冻结 | `B` | 进入 READY 不闪烁；冻结 / 解冻成对，且解冻前已重下发基线 | 目检记录 |
| 5.9 弹窗（39） | `B` | 成功路径停留 1 s 后自动返回并清选择；`Save failed, please retry!` 路径留本页重试 | 目检 + 计时 |
| 5.10 高亮键（47） | `B`+`S` | 首次进待机页高亮；`EM_ENTER_TREATMENT_HINT_HIDDEN` 置位后不再高亮 | 目检记录 |
| 5.11 CLEAR_SELECT（30） | `B`+`C` | 点击清选择并退出待机；`rec_stat` / `rec_pat` 证明只改 RAM 态、不删任何患者或记录 | 上板 + CLI 前后对照 |
| 六、删除患者 | `C`+`B` | 进确认页不删（`rec_stat` 前后一致）；确认后 `rec_pat` 不再命中、`rec_stat` 计数减少；取消回列表 | CLI 前后对照 |
| 七、维护约束 | `M`+`S` | 三文件分层不越界（`treatment*` 不依赖 HMI、`treatmentCsv*` 不直调 HMI）；禁改 `.tft` 与屏侧资源 | 机检 + 源码核对 |
| 八、导出后保留 | `C`+`B` | 导出后 `rec_stat` 计数不变；`eprom_clear dev_cfg` 不动病历区；诊断页 `Clear EPROM` 全清后 `rec_stat` 归 0 | CLI 前后对照 |
| 九、RTC 与姓名长度 | `C`+`S` | `rec_show` 的 rtc = 退出 READY 回待机时刻（与 `rtc_get` 对表，**非**停光瞬时）；姓名上限 18 字符（`TREATMENT_NAME_SIZE` = 19 含结束符） | CLI 回显 |
| 十、十一、空槽位与计数格式 | `B`+`S` | 空槽仅隐藏（列表页三文本框写空串、记录页不写空串）；`Records: %u`，0 条显示 `Records: 0` | 目检记录 |
| 十二、USB 三页面瞬变 | `G`+`S` | 三页按键 `button_style = 0`（瞬变）`[实测]`；固件不写 `SetButtonValue(...,0)` 复位视觉（`AI_RULES.md` 24.14②） | 规格内 `[实测]` + 源码核对 |
| 十三、记录页（16） | `B`+`C` | 标题 `%s - AR %04u`（无患者 `-- - AR %04u`）；每页 5 条；空槽仅隐藏 | 目检 + `rec_show` |
| 十四、删记录确认（17） | `C`+`B` | 进页不删；确认后单条删除；`DEL AR %04u...` → `DEL AR %04u OK` | CLI 前后对照 |
| 十五、AR 编码 | `C`+`S` | `AR %04u`、id ∈ 1..`PATIENT_ID_LIMIT`、删除后按现行回收规则取号且不为 0 | `rec_pat` 校验 |
| 十六、12 页互锁 | `S`+`B` | 触发即锁定目标页、切页安全解锁（防永久锁死）、进页重下发基线、`DELETE` 键禁用优先 | 目检记录 |
| 十七、注册页（19） | `B`+`S` | ID 自动生成 `AR %04u`；`age = 0` 保持空白不显示 `0`；性别两键互斥（`button_style = 2`）；非法输入英文提示并留本页 | 目检记录 |
| 十八、容量进度条（50） | `C`+`S` | `usedPercent = (total − free) × 100 / total` 向下取整、>100 钳 100；与 `rec_stat` 的 free / used 换算一致 | CLI 对照 |

### 19.2 不可机检项（缺证据即标 `[待确认]`，不得写成已验证）

1. **屏侧可读性**：字号、字间距、对比度、长文案在控件内的实际换行与溢出（如 51 字符错误文案在 400×60 控件内），只能 VisualTFT / 真屏量测。
2. **断电原子性**：CSV 临时文件原子改名、记录追加的 magic 状态机提交、患者行两阶段落盘，属「掉电中途」语义，只能掉电测试；禁止为验证而人为断电损坏数据。
3. **USB 锁死期表现**：界面长时间不响应期间屏侧是否刷新、进度是否可见，只在真机可判（§4.6 第 10 条已把「允许锁死」定为规范行为，故该项判的是「有界返回与恢复」）。
4. **互锁真实手感与时序**：基线帧重绘残留、`listTreatmentVerifyResendArm` 的 3×100 ms 重发是否足够、触摸去抖，只有上板可判（`DEF-HMI-006` 一类问题的验收口）。
5. **各板 layout 量纲**：不同板 `CONFIG_EPROM_*` 数值不同，须逐板 `rec_stat` 打印的 block / cap / phys 与编译期 `CONFIG_EPROM_STATIC_MAX_SIZE` 对照，不能跨板套用。

### 19.3 故障注入点（限软件可达路径，用于构造异常分支）

- **空间满**：`rec_demo 0 0 confirm` 追加到 `FreeBytesPR` 不足为止，触发 `TREATMENT_EPROM_ERR_FULL`；新建与 U 盘导入同走 `PatientRowAppend`，据此验证「满额拒绝、无越界写入、计数与 DM 一致」（G5 实测基线：patients=159 / records=1882 / free=24，`rec_check` PASS，见变更日志归档第 116 条）。
- **删除两路**：`rec_del_rec <index> confirm`、`rec_del_pat <id> confirm`（破坏性，须带 `confirm`，并另经 `prvWriteGated()` 门控，1 = 已拒绝 / 0 = 放行）。
- **一致性判据**：`rec_check` 为只读扫描，判据为 `bad = 0` 且 `api = scanned = dm`；任一项不等即 FAIL。
- **复位恢复**：`reset_mcu` / `reset_hmi` 验证 `Recovery()` 重扫、页面基线重下发、`EM_*` 持久位恢复。
- **清区复位**：`eprom_clear treatment` 清病历区并同步归零 DM 计数（清后 `rec_check` 必须 PASS、`rec_stat` 归 0）。
- **不可注入（只能静态核对 + 台账登记）**：FRAM 写失败（写 NAK / 断线）、单字节损坏、真实掉电。**禁止为验证而人为损坏器件或断电**；此类分支若需验证，先登记 `DEF-*` 并说明验收手段。

---

## 附录 A：变更日志（已全量外迁）

> **变更日志与历史核对记录已全部迁出本文件**，见同目录 `病历规格变更日志归档.md`：原第 1–79 条**逐字保留**（未删改一字），并附《落点索引》逐条给出各条目的现行落点，其中 16 条已标注「已废止/被后续条目取代」。
> **审计口径**：本文件正文第一至十九节即**全部现行强制规则**，审计代码只读正文逐节核对即可；需要追溯"某条规则何时、为何而定、是否已被取代"时查归档文件。正文今后不再累积变更日志，每次修改正文须在归档「后续变更记录」追加一条（编号自 80 起）并补落点索引。

---

## 附录 B：页面/资源命名分叉收口记录（已收口）

> 原登记的屏工程资源与代码宏/引用命名分叉已按所有者授权收口（收口明细见《过程叙事归档》N27-13），本附录仅留追溯，不再有待登记项。屏幕页面名必须与 `dcHmiRes.h` 页面宏一一对应，后续改页名或工程名仍须逐次授权，登记口径见《工程质量门检查清单》6.1 节。

1. **已收口**：页面 `GDDC_PAGE_POWERUP_DUAL_1940_635.tft`（位于 `vTFT_HMI/`）已改名对齐页面宏 `GDDC_PAGE_POWERUP_DUAL_1940_635`（`MainApp/dcHmiRes.h:33`，页面 2）；`vTFT_HMI/dwLaser.tftprj` 与测试 golden 同步，`audit_rules.ps1` 的旧页名豁免已删除。原分叉名 `GDDC_PAGE_POWERUP_DUAL_1940_636.tft` 仅作历史追溯，不再存在。
