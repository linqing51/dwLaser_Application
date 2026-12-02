# 病历功能 UI 行为规格（全硬件板通用）— 覆盖 GDDC_PAGE_LIST_TREATMENT 等 12 个病历相关页面

本文件固化 12 个病历相关页面（页面清单见第十六节 16.1）的**强制交互行为**，涵盖 `GDDC_PAGE_LIST_TREATMENT` 的页码、搜索、关闭按钮、患者选择闭环、删除患者确认，`GDDC_PAGE_OPERATOR_USB` 及导出/导入确认页，`GDDC_PAGE_VERIFY_TREATMENT_NEW`/`GDDC_PAGE_VERIFY_TREATMENT_USER` 两个核对页的现场新建与只读确认保存，以及全部病历页面的**按键互锁**（第十六节）。任何 AI 维护这些页面前必须先读完本文件，并按此实现，不得擅自更改匹配口径、排序规则、显示格式、页面跳转出口、患者选择归属、删除确认流程与按键互锁规则。

> **适用范围（2026-11-27 起全硬件板通用）**：本规格不绑定任何具体 targetBoard 板，对仓库内全部硬件板（含当前唯一活跃工程 `targetBoard_G5_TRI_A1_20260915` 及将来恢复维护的其他板）统一生效；其引用的 `GDDC_PAGE_*` 控件宏定义于全板共享的 `MainApp/dcHmiRes.h`，故规则对所有板具有同等约束力。停止维护板仅冻结代码改动，不改变本规格的适用效力。

> **层级关系**：本文件从属于仓库根目录 `AI_RULES.md`。`AI_RULES.md` 中的规则描述具有最高优先级；本文件是其在病历 HMI 交互上的具体规格补充，与 `AI_RULES.md` 冲突时一律以 `AI_RULES.md` 为准。

> **强制规格（2026-11-20）：导出后机内病历数据不清空。** 从设备导出病历到 U 盘后，机内患者表与治疗记录必须完整保留，不得删除或清空。本规则在本文件范围内强制，任何软件功能改动与页面文案不得违背；确需“导出后清空本机病历”时，必须**先修改本规格并经用户明确确认**，之后才允许进行软件修改。任何 AI 不得擅自在导出流程中加入清空逻辑（详见第八节）。

> **强制规格（2026-11-27 制定，2026-12-02 修订，本文件交互总纲）：当前 12 个病历页面的全部按键均为瞬变按钮（`button_style = 0`，编号 13/14/15/16/17/18/19/20/21/22/23/24），不存在自锁按键；将来若确需改回自锁，必须先修改本规格、由仓库所有者明确授权，并按第 9 章在 VisualTFT 中手工改按键类型，AI 不得自行改回。** 以下两种风格的语义与释放责任作为口径定义保留，供将来授权变更时直接引用：
> 1. 瞬变按钮（操作风格 `button_style = 0`）：手指按下上报 `state = 1`，手指松开时屏幕自身自动把按钮弹起并上报 `state = 0`；MCU 无需为“让按钮弹起”下发 `SetButtonValue(...,0)`，`state = 1` 分支执行业务动作，`state = 0` 分支用于解除按键互锁。
> 2. 自锁按钮（屏幕不会自行补发 `state = 0`）：按键在 `NotifyButton` 的 `state = 1` 分支、功能函数调用之后无条件调用 `treatmentReleaseButton(screen, control)`，由其下发 `SetButtonValue(...,0)` 并同步解除互锁；即使功能函数因空槽位、边界或忙状态提前 return（空操作），也必须释放，严禁出现“按下后无任何路径释放”的死锁。
> 3. 翻页键（`GDDC_PAGE_LIST_TREATMENT_KEY_PAGE_UP`/`GDDC_PAGE_LIST_TREATMENT_KEY_PAGE_DOWN`、`GDDC_PAGE_LIST_RECORD_KEY_PAGE_UP`/`GDDC_PAGE_LIST_RECORD_KEY_PAGE_DOWN`）按各页面章节口径处理，并按边界更新使能（首页禁用向前键、末页禁用向后键）。
> 4. 校验类按键（如 `GDDC_PAGE_REGISTER_PATIENT_KEY_OK`、`GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_SAVE_RECORD`/`GDDC_PAGE_VERIFY_TREATMENT_USER_KEY_SAVE_RECORD`）输入非法时，在对应提示文本框显示英文错误并停留本页；其弹起与释放按该键所属风格（瞬变/自锁）的上述口径执行。
> 5. 三页性别选择改为"男/女两键互斥"（2026-12-01 起，2026-12-02 随核对页拆分调整页面）：`GDDC_PAGE_EDIT_PATIENT_KEY_MALE`/`GDDC_PAGE_EDIT_PATIENT_KEY_FEMALE`、`GDDC_PAGE_REGISTER_PATIENT_KEY_MALE`/`GDDC_PAGE_REGISTER_PATIENT_KEY_FEMALE`、`GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_MALE`/`GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_FEMALE` 均为瞬变按钮（强制项为 `button_style = 0`；`button_type` **以屏幕工程手动配置为准**，当前为 `1`，禁止为对齐本规格反改屏幕工程按键类型），按下 `state = 1` 即由 `NotifyButton` 回写 `treatmentLog.gender`；两键的选中态由固件对选中键下发 `SetButtonValue(...,1)`、对另一键下发 `0` 表达（按下图形＝已选），互斥由固件保证。`GDDC_PAGE_VERIFY_TREATMENT_USER` 不设性别两键，性别以合并文本显示。原 `GDDC_PAGE_*_MENU_GENDER` 下拉菜单与 `GDDC_PAGE_*_TEXT_GENDER` 文本控件已废止，屏幕工程与固件均不得再引用（详见 17.4）。
> 6. 异步确认键 `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_OK`/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_OK` 按下只授权（`usbState` 6→7），实际 CSV 读写在 `listTreatmentUsbLoop` 完成后才释放；确认页被切走时由 loop 中止路径统一弹起（见 4.4、16.3）。
> 7. 各页面/控件当前究竟为瞬变还是自锁，以对应章节的具体规格为准；真实属性与手感最终由仓库所有者上板确认，AI 不做虚拟屏验证。

- 实现位置（2026-11-26 起按三层三文件组织，详见附录 A 第 62 条）：
  - `MainApp/treatment.c/.h`：病历领域逻辑 + EPROM 存储（含断电原子提交、ID 回收、诊断），**不依赖 HMI**；可调配置经 `AppConfig.h`。
  - `MainApp/treatmentCsv.c/.h`：病历 U 盘 CSV 数据层，经 `treatmentReportProgress` 进度回调上报，**不直接调 HMI**。
  - `MainApp/treatmentHmi.c/.h`：病历全部 HMI 交互（过滤/排序/刷新/各页面与弹窗），含进度回调适配；按键通知仍在 `dcHmiNotifyButton.c`、文本输入在 `dcHmiNotifyText.c`，经本头调用。
- 控件 ID 定义：`MainApp/dcHmiRes.h`
- 列表页病历容量只用进度条 `GDDC_PAGE_LIST_TREATMENT_PROGRESS_CAPACITY`（控件 50）表达，口径见第十八节；原容量文本控件 `TEXT_CAPACITY`（16）已删除，不得恢复。
- 每页固定显示 `LIST_TREATMENT_WINDOW_SIZE = 5` 个患者；患者数与记录数**无任何业务硬上限**，两表按剩余空间（`FreeBytesPR`）动态致密增长，总量上限即病历区块物理容量。RAM 侧不恢复按业务上限定尺寸的整行大数组，仅保留：
  - **紧凑排序索引** `sortedIndex`（`uint16`，2 字节/患者，按物理容量 `TREATMENT_PHYSICAL_PATIENT_CAP` 定尺寸，最坏 4642 字节 = 2321 位 × 2），只存全局索引、不存整行；翻页/选择经该索引 O(1) 定位。
  - **RAM 排序键 + 患者表批量读**：重建时用 `treatmentPatientReadRows()` 分块连续批量读患者表（每块 16 行、1 次 FRAM 事务，地址自增），把命中患者的“全局索引 + 姓名”写入固定大小的 `ramKeys`（256 个），随后在 RAM 内纯 CPU 堆排序、排序过程零 FRAM 回读，再生成 `sortedIndex`。命中数超过 256 时自动回退到 FRAM 堆排序（正确、仅更慢）——这是 RAM 策略阈值，不是业务上限，不限制写入。
  - 记录侧仍用 2 字节 id 轻读（替代整行 28 字节），完整行仅在渲染时才读。

---

## 一、页码文本框 GDDC_PAGE_LIST_TREATMENT_TEXT_PAGE_NUM（控件 ID 18）

1. 显示当前窗口在“过滤后患者视图”中的页码，**格式固定为 `PAGE 当前页/总页数`**，例如 `PAGE 2/3`。
2. 总页数 = `ceil(filteredCount / 5)`（整数向上取整）；**空视图（0 个患者）强制按 1 页显示，输出 `PAGE 1/1`，严禁出现 `0/0`**。
3. 当前页 = `topIndex / 5 + 1`。
4. `topIndex` 必须恒为 5 的整数倍（整页对齐）：任何路径改完 `topIndex` 后，由 `listTreatmentClampWindow` 先向下对齐到整页边界、再夹到合法上限 `listTreatmentGetMaxTop()`，保证页码与窗口位置一致、且“上一页/下一页”按钮不会失效。
5. 所有会改变窗口或过滤的路径（翻页、搜索、新建、删除、U 盘导入、返回列表）都必须调用 `refreshListTreatmentDisplay()`，以同步刷新该文本框。
6. **U 盘导入（整体替换 EPROM）后必须先重建过滤**：导入会清空并改写全部患者/记录，RAM 中的 `filteredCount`、`sortedIndex`、`ramKeys` 是导入前的旧值；从 USB 流程返回列表页（`listTreatmentOperatorUsbBack`）时必须先 `listTreatmentRebuildFilter()`（按当前 `findText` 重建，保留搜索与窗口）再 `refreshListTreatmentDisplay()`，否则会显示空白/旧数量，只能关闭重进才正常。

---

## 二、搜索框 GDDC_PAGE_LIST_TREATMENT_TEXT_SEARCH_NAME 与姓名列 TEXT_NAME_0–4

1. **前缀匹配、大小写敏感（不忽略大小写）**：搜索框输入按姓名前缀**逐位直接比较**，任一位大小写不同即不匹配，输入字母全部命中才匹配；空串 = 不过滤、显示全部患者。
   - 输入小写 `l` 只命中小写 l 开头的姓名，**不**命中大写 `L` 开头；输入 `li` 只命中 `li` 开头的姓名。
   - 实现沿用 `listTreatmentMatchFind`，比较时直接 `name[i] != findText[i]`，不做大小写归一。
2. **大小写敏感的 ASCII 字典序全序排序**：命中结果必须先按字符原始值（ASCII）排序，再写入 `GDDC_PAGE_LIST_TREATMENT_TEXT_NAME_0–4`：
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

## 三、关闭按钮 GDDC_PAGE_LIST_TREATMENT_KEY_CLOSE（控件 ID 38）

1. 点击该按钮必须回到待机页 `GDDC_PAGE_STANDBY`，不得跳到其他页面、也不得仅关闭弹窗而停留原页。
2. `GDDC_PAGE_STANDBY` 是板级别名，由各板自己的 `config/<板型>/AppConfig.h` 映射到该板的具体待机页（如 G5 工程 `config/G5_TRI_A1_20260915/AppConfig.h` 映射为 `GDDC_PAGE_STANDBY_DUAL_1470_635`）；维护时一律引用 `GDDC_PAGE_STANDBY`，不要硬编码具体板型待机页。
3. 实现统一走 `returnStandbyDisplay()`：把状态机切回 `FSMSTEP_STANDBY`、显式写入 `NVRAM0[EM_DC_PAGE] = GDDC_PAGE_STANDBY`，先 `updateStandbyDisplay()` 预刷新再 `SetScreen()`，避免目标页控件残留。
4. 本要求为**强制规格，任何时刻打开/维护此页都必须保留此行为**，不得改为返回其他页面或删除该退出出口。

---

## 四、USB 操作页 GDDC_PAGE_OPERATOR_USB（页面 ID 19）与导出/导入确认页（页面 ID 20/21）

### 4.0 操作页 GDDC_PAGE_OPERATOR_USB（页面 ID 19）

本节为**新增强制规格**，与旧描述冲突时以本节为准。控件编号必须与屏幕工程 `vTFT_HMI/GDDC_PAGE_OPERATOR_USB.tft` 完全一致（`GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY` = 1、`GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY_USB` = 2、`GDDC_PAGE_OPERATOR_USB_KEY_SAVE_UDISK` = 3、`GDDC_PAGE_OPERATOR_USB_KEY_LOAD_UDISK` = 4、`GDDC_PAGE_OPERATOR_USB_KEY_CLOSE` = 5）；若宏值被改成 10/11/12 等与屏幕工程不符的编号，按键事件无法命中，表现为按键无响应。

1. 列表页 `GDDC_PAGE_LIST_TREATMENT_KEY_OPERATOR_USB`（控件 40）按下（`state = 1`）调用 `enterOperatorUsbPage()`：置 `NVRAM0[EM_HMI_OPERA_STEP] = FSMSTEP_LIST_TREATMENT`、`NVRAM0[EM_DC_PAGE] = GDDC_PAGE_OPERATOR_USB`，先 `refreshOperatorUsbDisplay()` 预刷新本页控件，再 `SetScreen(GDDC_PAGE_OPERATOR_USB)`，避免上一页控件残留。
2. `GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY`（控件 1）显示机内病历储存概况，**文本控件内的显示内容一律英文**（英文显示为全工程至高规格，适用范围与人工授权要求见根目录 `AI_RULES.md`），格式固定为 `Existing patients: X, total treatment records: Y`，即“现有患者数量X，累计历史治疗记录Y”的英文表述：
   - `X` = `treatmentEpromGetPatientCount()`，机内去重患者数；
   - `Y` = `listTreatmentGetCount()`（即 `NVRAM0[DM_TREATMENT_NUM]`，负值防御返回 0），累计历史治疗记录数。
   - 该文本框在进入本页与页面冷加载完成时都必须刷新，不受列表页搜索过滤影响（全局口径）。
   - 文案为纯 ASCII，不存在屏幕字库中文编码（GB2312/UTF-8）不匹配导致乱码的风险。
3. `GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY_USB`（控件 2）在进入本页时显示 U 盘在位状态：`UDISK OK` / `NO UDISK`；导出/导入完成后显示本次结果，从确认页取消返回时清空。其内容统一由 `listTreatmentCtx.usbText` 维护、经 `refreshOperatorUsbDisplay()` 下发，页面冷加载重发同一内容，不会被在位状态覆盖；从列表页重新进入本页时才恢复为在位状态。
4. `GDDC_PAGE_OPERATOR_USB_KEY_SAVE_UDISK`（控件 3）按下调用 `listTreatmentSaveUsbStart()`，进入导出确认页 `GDDC_PAGE_OPERATOR_USB_SAVE`，不得直接读写 U 盘。
5. `GDDC_PAGE_OPERATOR_USB_KEY_LOAD_UDISK`（控件 4）按下调用 `listTreatmentLoadUsbStart()`，进入导入确认页 `GDDC_PAGE_OPERATOR_USB_LOAD`，不得直接覆盖机内病历。
6. `GDDC_PAGE_OPERATOR_USB_KEY_CLOSE`（控件 5）按下调用 `listTreatmentOperatorUsbBack()`：不改动 EPROM，置 `NVRAM0[EM_DC_PAGE] = GDDC_PAGE_LIST_TREATMENT`，刷新列表后 `SetScreen(GDDC_PAGE_LIST_TREATMENT)`，返回上一级病历列表页。
7. 进入本页时 `usbState` 必须为 0（空闲），否则触摸总闸会屏蔽按键。

### 4.1 确认页通用约定

导出确认页 `GDDC_PAGE_OPERATOR_USB_SAVE` 与导入确认页 `GDDC_PAGE_OPERATOR_USB_LOAD` 分别独立，由 `listTreatmentCtx.usbOp` 区分流程（`1` = 导出 SAVE，`2` = 导入 LOAD）；两个确认页上的文字按根目录 `AI_RULES.md` 至高规格**一律英文显示**。`GDDC_PAGE_OPERATOR_USB_KEY_SAVE_UDISK` / `GDDC_PAGE_OPERATOR_USB_KEY_LOAD_UDISK` **都不立即读写 U 盘**，先进入对应确认页。

### 4.2 导出 SAVE（usbOp = 1，点 GDDC_PAGE_OPERATOR_USB_KEY_SAVE_UDISK）

1. 进入时刷新以下两个文本框（屏幕工程该页只有控件 1、2；文案为英文，中文语义见括注）：
   - `GDDC_PAGE_OPERATOR_USB_SAVE_TEXT_SUMMARY_0`（控件 1，动态）：`Export X patients and Y saved treatment records to USB?`
     - “确认将共 X 位患者及共 Y 条已保存的治疗记录导出至 USB？”
     - `X` = 机内患者数 `treatmentEpromGetPatientCount()`；`Y` = 机内治疗记录数 `listTreatmentGetCount()`（即 `NVRAM0[DM_TREATMENT_NUM]`，负值防御返回 0），取**进入本页时**的机内当前值。
   - `GDDC_PAGE_OPERATOR_USB_SAVE_TEXT_SUMMARY_1`（控件 2）：`The existing patient backup in this USB will be replaced.`
     - “此 USB 中的原有患者备份将被替换。”
   - 原 `GDDC_PAGE_OPERATOR_USB_SAVE_TEXT_SUMMARY_2/3` 文案作废，本页不再向控件 3/4 写入。
2. `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_CANCEL`（控件 10）：取消写入，不修改 U 盘与机内 EPROM，返回操作页 `GDDC_PAGE_OPERATOR_USB`，并**清空**该页 `GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY_USB`（写空串）；该页 `GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY` 保持进入本页前显示的内容不变。
3. `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_OK`（控件 11）：授权把机内病历转换成 CSV 写入 U 盘，复用 `treatmentLogSaveToUdisk`，文件名由 `TREATMENTLOG_FILENAME` 宏指定（`/treatment_v1.csv`，覆盖同名文件）；实际写入在 `listTreatmentUsbLoop` 中执行一次，不在按键回调里阻塞。
4. 写入完成后自动返回 `GDDC_PAGE_OPERATOR_USB`，并在 `GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY_USB`（控件 2）显示本次备份概况：
   - 成功：`USB backup: X patients, Y treatment records`
     - `X` = 机内患者数 `treatmentEpromGetPatientCount()`；`Y` = 本次实际写入 U 盘的治疗记录数 `listTreatmentCtx.usbCount`。
   - 失败按错误码：`NO UDISK` / `NO RECORDS` / `USB OPEN FAILED` / `USB BACKUP FAILED`
5. 结果栏内容统一保存在 `listTreatmentCtx.usbText`，由 `refreshOperatorUsbDisplay()` 下发；因此回到操作页后的页面冷加载刷新不会把结果覆盖成 `UDISK OK`。重新从列表页进入操作页时，`usbText` 恢复为 U 盘在位状态（`UDISK OK` / `NO UDISK`）。
6. 导出流程**只写 U 盘、不删除机内病历**（强制规格，见第八节，优先于任何功能改动）；确认页只提示 U 盘原有备份将被替换，**不得出现任何“设备档案将被清除”的文案**，也不得据此实现清空。

### 4.3 导入 LOAD（usbOp = 2，点 GDDC_PAGE_OPERATOR_USB_KEY_LOAD_UDISK）

1. 进入时刷新以下两个文本框（屏幕工程该页只用控件 1、2；`X`/`Y` 取**进入本页时**的机内当前值）：
   - `GDDC_PAGE_OPERATOR_USB_LOAD_TEXT_SUMMARY_0`（控件 1，动态）：`Replace all X patients and Y treatment records on the device with the USB backup?`
     - “确认用 USB 的备份替换设备中全部 X 位患者及 Y 条治疗记录？”
     - `X` = 机内患者数 `treatmentEpromGetPatientCount()`；`Y` = 机内治疗记录数 `listTreatmentGetCount()`（即 `NVRAM0[DM_TREATMENT_NUM]`，负值防御返回 0）。
   - `GDDC_PAGE_OPERATOR_USB_LOAD_TEXT_SUMMARY_1`（控件 2，动态）：`Backup contents: X patients, Y treatment records.`
     - “备份内容：X 位患者, Y 条治疗记录。”，数值与上一条同源。
   - 原 `GDDC_PAGE_OPERATOR_USB_LOAD_TEXT_SUMMARY_2/3` 文案作废：控件 3 下发空串避免残留，控件 4 不写入（屏幕未建）。
2. `GDDC_PAGE_OPERATOR_USB_LOAD_KEY_CANCEL`（控件 10）：取消载入，不读写 U 盘、不修改机内 EPROM，返回操作页 `GDDC_PAGE_OPERATOR_USB`（与导出共用 `listTreatmentUsbCancel()`，返回时同时清空该页 `GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY_USB`）。
3. `GDDC_PAGE_OPERATOR_USB_LOAD_KEY_OK`（控件 11）：授权从 U 盘读取由 `TREATMENTLOG_FILENAME` 宏指定文件名的 CSV（`/treatment_v1.csv`）并载入本机病历空间，复用 `treatmentLogLoadFromUdisk`；实际读写在 `listTreatmentUsbLoop` 中执行一次，不在按键回调里阻塞。**授权后该键立即 `SetControlEnable(...,0)` 物理禁用，读取过程中重复按下不产生任何通知；读取与回读核对完成、恢复使能后才返回操作页**（见 4.4）。
4. 载入完成后自动返回 `GDDC_PAGE_OPERATOR_USB`，**必须再回读核对**：`treatmentLogVerifyUdisk()` 重新打开 U 盘同一 CSV，按索引逐条与本机 EPROM 病历比较全部字段（ID/姓名/性别/年龄/功率/波长/方案/能量/治疗时间），并要求 U 盘数据行数与机内条数完全一致。`GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY_USB`（控件 2）按下述口径显示：
   - 载入成功**且**回读比较完全相同：`Backup imported from USB. Device records have been replaced.`（“已从 USB 导入备份，设备档案已替换。”）
   - 载入失败，**或**比较存在任何差异（U 盘拔出、文件读不出、行数不一致、任一字段不同）：`USB backup import failed!`（“导入USB备份失败!”）
   - 旧口径（按 `TREATMENT_USB_ERR_*` 分别显示 `NO UDISK` / `NO FILE` / `BAD FILE` / `USB IMPORT FAILED`）作废，统一为上面两条。
5. 结果栏内容同样存入 `listTreatmentCtx.usbText`，由 `refreshOperatorUsbDisplay()` 下发，回到操作页后的冷加载刷新不会覆盖结果；返回时操作页 `GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY` 按载入后的机内数量刷新。

### 4.4 通用触摸与状态约束

1. 确认页等待期间（状态 6）只放行本页 `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_CANCEL`/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_CANCEL` 与 `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_OK`/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_OK`，读写执行期间（状态 7）屏蔽一切触摸。
2. **读写期间确认页两键必须物理禁用（强制）**：`listTreatmentUsbConfirm`（状态 6→7）在切页前对本页 `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_OK`/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_OK`（控件 11）、`GDDC_PAGE_OPERATOR_USB_SAVE_KEY_CANCEL`/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_CANCEL`（控件 10）下发 `SetControlEnable(...,0)`（CANCEL 同时先 `SetButtonValue(0)`），使读写过程中即使反复按下也不产生任何触摸通知——既禁止中途取消，也禁止重复按确认键持续下发 `state=1`。读取/写入完成后，在返回操作页之前先弹起确认键、解除互锁，并对两键 `SetControlEnable(...,1)` 恢复使能，再 `SetScreen` 回操作页。
3. 确认/取消回调导出/导入通用：`listTreatmentUsbConfirm`（状态 6→7）、`listTreatmentUsbCancel`（状态 6→0 回操作页）。
4. 若确认页被别处切走（如关机确认/休眠），轮询检测到当前页不符即放弃本次流程、弹起两键并恢复使能后退出忙状态，避免触摸被永久屏蔽。

### 4.5 进度条控件（PROGRESS，起始值 0、终止值 100，强制规格，2026-11-26 新增）

两个确认页各有一个进度条控件，屏幕工程中类型为 `progress`，起始值 `min_value = 0`、终止值 `max_value = 100`、初始值 `value = 0`，禁止滑动（`enable_sliding = 0`，只读显示、不接受触摸拖动）；固件经 `SetProgressValue` 下发 0–100 的整数百分比，控件按起始/终止值自行换算填充长度，固件不做浮点运算。

1. `GDDC_PAGE_OPERATOR_USB_SAVE_PROGRESS_SDISK`（控件 20，导出确认页 `GDDC_PAGE_OPERATOR_USB_SAVE`）：关联介质校验与机内病历写入 U 盘 CSV 的进度，分两段映射、全程不回退，边界由 `TREATMENT_USB_EXPORT_PRECHECK_END = 20` 固化：
   - 进入确认页（`enterOperatorUsbConfirmPage`）与 `treatmentLogSaveToUdisk` 开始前各下发一次 0，等待确认期间显示 0%；
   - 介质校验段（0–20%）：确认 U 盘在位（MSC 单元就绪）→ 挂载共享卷 → 读取剩余空间并核对可容纳“表头 + 全部病历单行最坏 512 字节”的容量；过程中依次下发 0、5、10、20%，校验失败停在当前值并进入错误提示；
   - 写入段（20–100%）：打开临时文件、写入表头后从 20% 起，每成功 `f_write` 一条病历记录按 `20 + written * 80 / count` 下发（上限 99%）；全部记录关闭并完成原子改名（临时文件→正式文件）后才到 100%。`count` 为机内病历总数（已保证非 0）。导出不做回读核对，故无独立核对段；写入失败只清理临时文件，旧正式文件保持原样。
2. `GDDC_PAGE_OPERATOR_USB_LOAD_PROGRESS_LDISK`（控件 20，导入确认页 `GDDC_PAGE_OPERATOR_USB_LOAD`）：同时关联 U 盘读取与软件处理（含回读核对），分三段映射、全程不回退，进度边界由 `TREATMENT_USB_PROGRESS_PRECHECK_END = 30`、`TREATMENT_USB_PROGRESS_WRITE_END = 70`、`TREATMENT_USB_PROGRESS_VERIFY_END = 100` 固化：
   - 进入确认页与 `treatmentLogLoadFromUdisk` 开始读取前各下发一次 0；
   - 预检段（0–30%，第一遍只读校验、统计 `validCount`）：每读一行按文件读取位置 `f_tell / f_size` 映射（`f_tell * 30 / fileSize`），读到文件末尾到 30%；
   - 写入段（30–70%，第二遍 `treatmentEpromWriteAt` 写机内）：每写入一条按 `written / validCount` 映射（`30 + written * 40 / validCount`），与预检末尾 30% 衔接，写完最后一条到 70%；
   - 核对段（70–100%，`treatmentLogVerifyUdisk` 重新挂载 U 盘、逐行回读并与机内 EPROM 逐字段比较）：每核对一条按 `i / localCount` 映射（`70 + i * 30 / localCount`），最后一条核对完到 100%。此段把原本无进度反馈的软件核对纳入进度条，消除“到 100% 后仍长时间等待”的空档。
3. 100% 完成停留：状态 7 执行完毕（进度条到 100%）后，`listTreatmentUsbLoop` 记录 `usbDoneTick = HAL_GetTick()` 并切到状态 8（完成态），不立即切页；状态 8 非阻塞轮询，经过 `CONFIG_USB_DONE_HOLD_MS`（默认 1000 毫秒）后，才恢复 `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_OK` / `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_CANCEL` 使能并 `SetScreen` 切回 `GDDC_PAGE_OPERATOR_USB`。停留期间触摸保持屏蔽（状态非 0），导入/导出统一走该停留；若停留期间页面被别处切走，函数开头的中止分支同样弹起按键、恢复使能并复位状态。
4. 进度条仅在确认页可见期间更新；流程结束切回操作页后，下次进入确认页由 `enterOperatorUsbConfirmPage` 重新清零，不残留上一次的 100%。错误中止时进度条停在当前值，随页面切走并在下次进入时清零，不影响错误提示。

---

## 五、患者选择闭环（`GDDC_PAGE_STANDBY_KEY_ENTER_TREATMENT` / `GDDC_PAGE_LIST_TREATMENT_KEY_SELECT_PATIENT_0–4` / `GDDC_PAGE_STANDBY_TEXT_PATIENT_NAME`）

本部分固化“待机页进入列表 → 选中患者 → 自动返回待机并显示患者名 → 后续病历归属该患者”的完整闭环。涉及控件：待机页 `GDDC_PAGE_STANDBY_KEY_ENTER_TREATMENT`（控件 46）、待机页 `GDDC_PAGE_STANDBY_TEXT_PATIENT_NAME`（控件 39）、列表页 `GDDC_PAGE_LIST_TREATMENT_KEY_SELECT_PATIENT_0–4`（控件 20–24）。

### 5.1 待机页进入列表页（已实现，必须保留）

1. 在待机页点 `GDDC_PAGE_STANDBY_KEY_ENTER_TREATMENT`（控件 46），按钮回调只置标志 `R_STANDBY_KEY_ENTER_LIST_TREATMENT_DOWN`。
2. 主循环待机状态机检测到该标志后：置 `FSMSTEP_LIST_TREATMENT`、`NVRAM0[EM_DC_PAGE] = GDDC_PAGE_LIST_TREATMENT`，先 `enterListTreatmentPage()` 重建患者视图并刷新，再 `SetScreen(GDDC_PAGE_LIST_TREATMENT)`，随后清除进入标志。
3. 该入口行为为强制规格，不得改为直接进编辑页或其他页面。

### 5.2 列表页选中患者并自动返回待机页

1. 点 `GDDC_PAGE_LIST_TREATMENT_KEY_SELECT_PATIENT_0–4`（控件 20–24）调用 `listTreatmentSelect(slot)`，其中 `slot = control_id - GDDC_PAGE_LIST_TREATMENT_KEY_SELECT_PATIENT_0`（取值 0–4），分别对应窗口内 `GDDC_PAGE_LIST_TREATMENT_TEXT_NAME_0–4` 的患者。
2. `slot` 越界（`>= 5`）直接返回；对应视图位置 `viewPos = topIndex + slot` 若 `>= filteredCount`（空槽位）则不响应。
3. 命中有效患者时，`listTreatmentSelect` 必须依次完成：
   - 置 `selectedIndex = viewPos` 记录列表内选中位置；该字段仅作内部状态使用，不再驱动 `GDDC_PAGE_LIST_TREATMENT_KEY_SELECT_PATIENT_0–4` 按钮高亮。
   - 经 `listTreatmentGetViewPatient(viewPos, &pat)`（经紧凑索引 `sortedIndex[viewPos]` O(1) 定位全局索引，再单次回读整行）解析出患者原始记录，把稳定患者编号缓存到 `listTreatmentCtx.selectedPatientId`、姓名缓存到 `listTreatmentCtx.selectedPatientName`。
   - **自动返回待机页**：统一走 `returnStandbyDisplay()`（切回 `FSMSTEP_STANDBY`、`SetScreen(GDDC_PAGE_STANDBY)`），不得停留在列表页，也不得进入编辑页。

### 5.3 待机页 TEXT_PATIENT_NAME 显示选中患者名

1. 待机页患者名由 `updateStandbyDisplay()` 统一刷新（`returnStandbyDisplay()` 会先调用它预刷新），保证任何路径回到待机页显示都一致：
   - `selectedPatientId != 0`（已选患者）：`SetTextValue(GDDC_PAGE_STANDBY, GDDC_PAGE_STANDBY_TEXT_PATIENT_NAME, selectedPatientName)`，显示刚选中的患者名字。
   - `selectedPatientId == 0`（开机后尚未选择）：向该控件写空串清空，**不得残留上一次/屏幕工程默认内容**。
2. 显示内容为患者姓名原文（`patientRecord_t.name`），不追加编号、不做大小写转换。

### 5.4 后续病历在该患者名下储存

1. 患者选择确立后，后续治疗记录通过 `selectedPatientId` 关联，**不新增 EPROM 寄存器**：`selectedPatientId`/`selectedPatientName` 与窗口、搜索等运行状态一致，放在 `listTreatmentCtx`（RAM/ZI 段），开机为 0（未选择），不做掉电持久化。
2. **手动新建旁路（仅列表页入口；激光记录一律走 5.5）**：点 `GDDC_PAGE_LIST_TREATMENT_KEY_CREATE_NEW`（控件 39）直接进入注册页 `GDDC_PAGE_REGISTER_PATIENT`（18），链路为 `GDDC_PAGE_REGISTER_PATIENT_KEY_OK` → `treatmentPatientCreate` 建 24 字节患者行；若存在待存快照（`pendingValid != 0`），同一次点击内再 `treatmentEpromAddToPatient` 追加 28 字节记录并回待机页，否则只建患者并回列表页 13。该旁路**不经** `GDDC_PAGE_EDIT_PATIENT`，也不再使用 `treatmentEpromAdd` 自动建患者的旧机制（现行模型已由 `treatmentPatientCreate` 取代）。
   - 已选患者的后续治疗由 5.5/5.7 的核对页自动归属，不在本条重复；本条只描述“无本次治疗记录时手动补建患者”的场景。
3. 本闭环为强制规格：选中患者后任何保存路径都不得再为该次治疗新建重复患者；同一患者的多次治疗只在其名下追加记录，患者主表中该患者仍只出现一次。

### 5.5 以一次 ready 会话为单位的病历保存与核对页自动归属（强制规格，2026-12-02 修订）

本节固化病历记录的保存口径：**记录单位是一次 ready 会话，不是单次脚踏发射周期**；保存的是整个 ready 期间累计的发射时间/能量。与 5.4 的旧 CREATE 链路相互独立，激光流程以本节为准。2026-12-02 起，退出 ready 后按“是否已有选中患者”进入两个核对页之一：`GDDC_PAGE_VERIFY_TREATMENT_NEW`（页面 22，未选患者、现场新建）与 `GDDC_PAGE_VERIFY_TREATMENT_USER`（页面 23，已选患者、归其名下保存）。

1. **ready 会话边界与累计口径**：
   - 进入 ready（`updateReadyDisplay`）时 `clearReleaseTimeEnergy()` 清零一次发射计数；此后整个 ready 期间（含多次踩下/弹起脚踏）`EM_LASER_TRIG_TIME` 等持续累加。脚踏弹起只是从 `FSMSTEP_LASER_EMITING` 回到 `FSMSTEP_LASER_WAIT_TRIGGER`，**不清零、不弹核对页**，用户可继续踩脚踏，发射时间/能量在原有基础上继续累加。
   - 因此单次脚踏弹起（发射→等待触发）不再触发核对页，也不产生独立记录；同一 ready 内的多次发射合并为一条记录。
2. **退出 ready 回待机时进入对应核对页**：用户点 `GDDC_PAGE_READY_KEY_READY`（置 `R_STANDBY_KEY_STNADBY_UP`）正常退出 ready 时，`listTreatmentExitReadyVerify()` 调 `listTreatmentPendingCapture()`，用整个 ready 期间的累计值抓一次快照（含退出瞬间 RTC 时间戳）：
   - 整个 ready 确有发射（`EM_LASER_TRIG_TIME > 0`，`pendingValid = 1`）：调 `listTreatmentVerifyAfterLaser()`，由 `listTreatmentPrefillSelectedPatient()` 的返回值决定入口——返回 1 进 `GDDC_PAGE_VERIFY_TREATMENT_USER`（页面 23）；返回 0 先清空姓名/年龄/性别，再进 `GDDC_PAGE_VERIFY_TREATMENT_NEW`（页面 22）。整个 ready 只弹这一次。
   - 整个 ready 没有发射（`EM_LASER_TRIG_TIME = 0`，`pendingValid = 0`）：**不进入任何一个核对页、不进行患者新建或选择后储存**，直接经 `returnStandbyDisplay()` 回待机页。
   - 急停（`X_ESTOP_NC`）、故障（`R_FAULT`）、`FSMSTEP_READY_ERROR` 等异常退出路径不弹核对页，按原导航立即回待机，不打断安全处置。
3. **自动预填与分页判定**：`listTreatmentVerifyAfterLaser` 先把 `treatmentLog.id` 置 0，再调 `listTreatmentPrefillSelectedPatient()`：
   - **返回 1（已选患者且仍存在）**：经 `treatmentPatientFind` + `treatmentPatientGetByIndex` 取出该患者，把 `treatmentLog` 的 `id`/`name`/`age`/`gender` 覆盖为该患者，进入 `GDDC_PAGE_VERIFY_TREATMENT_USER`（页面 23）；本页只读展示，本次 ready 的累计治疗默认归其名下，无需再手动选患者。
   - **返回 0（未选择或选中患者已被删除）**：保持 `id = 0`，并把 `age = 0`、`gender = 0`、`name` 清空，进入 `GDDC_PAGE_VERIFY_TREATMENT_NEW`（页面 22）现场录入，避免外键悬空与上一位患者的字段残留。
4. **两页显示口径**：
   - `GDDC_PAGE_VERIFY_TREATMENT_NEW`：`GDDC_PAGE_VERIFY_TREATMENT_NEW_TEXT_ID`（控件 1）只读，按第十五节显示最小空缺患者编号 `AR %04u`；`GDDC_PAGE_VERIFY_TREATMENT_NEW_TEXT_NAME`（2）、`GDDC_PAGE_VERIFY_TREATMENT_NEW_TEXT_AGE`（3）、`GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_MALE`（23）/`GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_FEMALE`（24）为可编辑输入；摘要为 `GDDC_PAGE_VERIFY_TREATMENT_NEW_TEXT_SUMMARY_TIME`（4）/`..._ENERGY`（5）/`..._OUTTIME`（6）/`..._POWER`（7）/`..._SCHEME`（8）；`GDDC_PAGE_VERIFY_TREATMENT_NEW_TEXT_MSG`（10）进入时空白。
   - `GDDC_PAGE_VERIFY_TREATMENT_USER`：`GDDC_PAGE_VERIFY_TREATMENT_USER_TEXT_NAME`（控件 1）只读；`GDDC_PAGE_VERIFY_TREATMENT_USER_TEXT_SUMMARY_ID_YEAR`（2）只读，格式见 5.7 第 3 条；摘要为 `GDDC_PAGE_VERIFY_TREATMENT_USER_TEXT_SUMMARY_TIME`（3）/`..._ENERGY`（4）/`..._OUTTIME`（5）/`..._POWER`（6）/`..._SCHEME`（7）；`GDDC_PAGE_VERIFY_TREATMENT_USER_TEXT_MSG`（8）进入时空白；本页无文本输入控件、无性别两键。
   - 两页摘要字段口径一致：时间 `YYYY-MM-DD HH:MM`（退出 ready 瞬间盖章，完整 4 位年）；能量 `x.x J`（0.1 J 精度）；时长 `MM:SS`；功率 `x W`；方案固定三种英文格式——自定义显 `Custom`；连续模式显 `<方案名> <序号> - CW`；脉冲模式显 `<方案名> <序号> - Pulse - ON <正脉宽> / OFF <负脉宽> ms`，与历史记录页 13.2 完全一致。
   - 患者资料完整性由 NEW 页录入保证（5.6 第 2 条三项必填），USER 页不设“资料不完整→禁保存”分支，SAVE 永不禁用；仅渲染层对 `age = 0`/`gender = 0` 做防御显示 `--`（见 5.7 第 3 条）。
5. **SAVE 确认储存**：
   - `GDDC_PAGE_VERIFY_TREATMENT_USER`：`treatmentLog.id != 0`，调 `treatmentEpromAddToPatient(treatmentLog.id, &treatmentLog)` 只追加 28 字节治疗记录，患者主表 24 字节不变；成功后清待存并经 `returnStandbyDisplay()` 回待机页，`selectedPatientId` 保持不变。
   - `GDDC_PAGE_VERIFY_TREATMENT_NEW`：`treatmentLog.id == 0`，先在本页校验姓名/年龄/性别（见 5.6 第 2 条），通过后 `treatmentPatientCreate` 建 24 字节患者（最小空缺 ID）、再 `treatmentEpromAddToPatient` 追加 28 字节记录；成功后设为当前选中患者（`selectedPatientId = newId`、`selectedPatientName`，**仅 RAM、掉电不保持**，见 5.4 第 1 条），清待存、回待机页；**全程不跳注册页 `GDDC_PAGE_REGISTER_PATIENT`**。
   - 落盘失败（强制）：`treatmentPatientCreate` 或 `treatmentEpromAddToPatient` 返回非 `TREATMENT_EPROM_OK` 时，在所属页的 `TEXT_MSG` 显示 `Save failed, please retry!`，**保留 `pendingValid`、待存数据与当前页**，不回待机；`GDDC_PAGE_VERIFY_TREATMENT_NEW` 若患者已建（`treatmentLog.id` 已非 0），重试自动走“已有患者”分支，不重复建患者。
   - 患者已建但记录未存的锁定态（强制，2026-12-02 所有者口径）：`GDDC_PAGE_VERIFY_TREATMENT_NEW` 上 `treatmentPatientCreate` 成功、`treatmentEpromAddToPatient` 失败时，该患者已真实落盘且本页显示的三项资料就是它的最终资料，故本页对 `GDDC_PAGE_VERIFY_TREATMENT_NEW_TEXT_NAME`（2）/`GDDC_PAGE_VERIFY_TREATMENT_NEW_TEXT_AGE`（3）/`GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_MALE`（23）/`GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_FEMALE`（24）四项下发 `SetControlEnable(...,0)` 锁死输入，**不切页、不改写患者**；`GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_SAVE_RECORD`（20）保持可用，重试只追加记录；重试成功、离开本页或重新进入本页时，必须对这四项恢复 `SetControlEnable(...,1)`，不得把锁定态带到下一次进入。`treatmentPatientCreate` 本身失败（`treatmentLog.id` 仍为 0）时不锁输入，用户可就地改资料后重试。
   - 锁定态下的放弃与改选（强制，2026-12-02 所有者口径）：`GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_DISCARD_RECORD`（21）与 `GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_SELECT_TREATMENT`（22）**保持可用**，不得禁用；两者都等于放弃本次新建的患者，故在离开本页（切列表页或回待机）之前，若 `treatmentLog.id != 0` 且 `treatmentGetRecordCountForPatient(treatmentLog.id) == 0`，必须先调 `treatmentPatientDelete(treatmentLog.id)` 级联删除该患者（此时其名下无记录，等价于只空白 24 字节患者行），杜绝“0 条记录的患者”残留；删除失败不得阻断导航，残留留给 `GDDC_PAGE_LIST_RECORD` 的管理流程手工删除。该清理只针对本页本次新建的患者，USER 页与既有患者不受影响。
6. 本链路为强制规格：一 ready 一条记录；脚踏弹起不弹页、不拆记录；已有患者不得重复建患者；**不设每患者记录条数上限**——记录总量只受病历区块物理容量约束，全局满额时 `treatmentEpromAddToPatient` 返回 `TREATMENT_EPROM_ERR_FULL`，按落盘失败处理。

### 5.6 核对页 GDDC_PAGE_VERIFY_TREATMENT_NEW（页面 22）：未选患者时现场新建患者并保存（强制规格，2026-12-02 新增）

本节固化 `GDDC_PAGE_VERIFY_TREATMENT_NEW` 的控件、必填校验与保存流程。本页只在“本次 ready 退出时没有有效选中患者”时进入；**页面只显示即将保存的这一条治疗数据，不显示任何历史记录**，也不承担历史记录管理。患者姓名/年龄/性别必须在本页录入，SAVE 不得跳注册页。

1. **控件清单**（控件宏前缀均为 `GDDC_PAGE_VERIFY_TREATMENT_NEW`）：

   | 控件完整宏名 | 控件 ID | 类型 | 职责 | 本页可否编辑 |
   |---|---|---|---|---|
   | `GDDC_PAGE_VERIFY_TREATMENT_NEW_TEXT_ID` | 1 | 文本（只读） | 显示最小空缺患者编号 `AR %04u`；无法分配时显示 `----` | 否 |
   | `GDDC_PAGE_VERIFY_TREATMENT_NEW_TEXT_NAME` | 2 | 文本输入 | 输入患者姓名，最长 18 字符 | **是** |
   | `GDDC_PAGE_VERIFY_TREATMENT_NEW_TEXT_AGE` | 3 | 文本输入 | 输入患者年龄 1–150 | **是** |
   | `GDDC_PAGE_VERIFY_TREATMENT_NEW_TEXT_SUMMARY_TIME` | 4 | 文本（只读） | 该条记录生成 RTC 时间 | 否 |
   | `GDDC_PAGE_VERIFY_TREATMENT_NEW_TEXT_SUMMARY_ENERGY` | 5 | 文本（只读） | 本次治疗累计总能量 | 否 |
   | `GDDC_PAGE_VERIFY_TREATMENT_NEW_TEXT_SUMMARY_OUTTIME` | 6 | 文本（只读） | 本次治疗累计输出时长 | 否 |
   | `GDDC_PAGE_VERIFY_TREATMENT_NEW_TEXT_SUMMARY_POWER` | 7 | 文本（只读） | 本次治疗激光功率 | 否 |
   | `GDDC_PAGE_VERIFY_TREATMENT_NEW_TEXT_SUMMARY_SCHEME` | 8 | 文本（只读） | 本次治疗方案/发射模式 | 否 |
   | `GDDC_PAGE_VERIFY_TREATMENT_NEW_TEXT_MSG` | 10 | 文本（只读） | 校验/落盘错误提示；进入时空白，位于页面底部 | 否 |
   | `GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_SAVE_RECORD` | 20 | 按键 | 校验后保存 | — |
   | `GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_DISCARD_RECORD` | 21 | 按键 | 放弃本次记录 | — |
   | `GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_SELECT_TREATMENT` | 22 | 按键 | 进列表页改选已有患者 | — |
   | `GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_MALE` | 23 | 按键（瞬变） | 性别男，回写 `MALE` 并保持按下图形 | **是** |
   | `GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_FEMALE` | 24 | 按键（瞬变） | 性别女，回写 `FEMALE` 并保持按下图形 | **是** |

2. **必填字段（强制）**：
   - **姓名**：非空（`listTreatmentNameValid`），全空格视为未填；最长 18 字符，超长由 `NotifyText` 截断并补字符串结束符。
   - **年龄**：`1 … PATIENT_AGE_LIMIT`（150）；非数字、0、负数、超上限均非法；`age = 0` 时显示空白，不显示数字 0。
   - **性别**：必须为 `MALE`/`FEMALE`，由 `GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_MALE`（23）/`GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_FEMALE`（24）两键互斥选择，任一时刻最多一键按下；`gender = 0` 判非法。医学上只有男、女两种性别，不提供第三选项，不设性别菜单、不设性别文本输入。
   - **三项均为必填**；屏幕工程底图上的 `Optional` 字样必须改为必填提示，本页不得出现“可选”语义。
3. **摘要字段（控件 4–8）**：时间/能量/时长/功率/方案格式同 5.5 第 4 条。
4. **`GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_SAVE_RECORD`（控件 20）**：点击后按第 2 条逐项校验；校验失败在 `GDDC_PAGE_VERIFY_TREATMENT_NEW_TEXT_MSG`（10）显示对应英文错误并停留本页；校验通过后 `treatmentPatientCreate` 建患者 + `treatmentEpromAddToPatient` 追加记录，成功后把新患者持久设为当前选中患者、清待存、回待机。落盘失败按 5.5 第 5 条处理。
5. **`GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_SELECT_TREATMENT`（控件 22）**：置 `verifySelectMode = 1`，进 `GDDC_PAGE_LIST_TREATMENT`（页面 13）。锁定态（`treatmentLog.id != 0` 且该患者 0 条记录）进列表前先按 5.5 第 5 条删除该患者并把 `treatmentLog.id` 置 0，清理失败不阻断切页：
   - 选中患者：`listTreatmentSelect` 回填 `id`/`name`/`age`/`gender`，更新 `selectedPatientId`/`selectedPatientName`，清 `verifySelectMode`，进入 `GDDC_PAGE_VERIFY_TREATMENT_USER`（页面 23）保存，**不再回本页**。
   - `GDDC_PAGE_LIST_TREATMENT_KEY_CLOSE`（不选择）：`listTreatmentVerifySelectCancel` 清 `verifySelectMode`，回本页 22，待存数据保留；因进入列表前已把 `treatmentLog.id` 置 0，回页时必须恢复 `TEXT_NAME`（2）/`TEXT_AGE`（3）/`KEY_MALE`（23）/`KEY_FEMALE`（24）四项使能，回到可编辑态。
   - **核对流程不提供新建患者入口（强制，2026-12-02 所有者口径）**：`verifySelectMode = 1` 期间，`GDDC_PAGE_LIST_TREATMENT_KEY_CREATE_NEW`（控件 39）必须 `SetControlEnable(...,0)` 禁用，不得进注册页、不得借注册页间接建患者；核对只允许从已有患者中 `SELECT`。禁用不改变列表浏览与选中功能，退出核对模式（回到列表页正常入口）后恢复使能。现场新建患者只能走本页 5.6 第 2 条三项录入或列表页正常入口，注册页 18 仍只服务列表页手动新建（见 17.1）。
6. **`GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_DISCARD_RECORD`（控件 21）**：进放弃页 `GDDC_PAGE_DISCARD_TREATMENT`（24）；RETURN 回本页 22 并保持原状态（含锁定态）；CANCEL 先按 5.5 第 5 条清理 0 记录患者（若存在），再清待存回待机，清理失败不阻断回待机。
7. **进入清空与按键基线（强制）**：每次进入先清 `TEXT_NAME`（2）/`TEXT_AGE`（3）/`TEXT_MSG`（10）并把两键弹起，再按 `treatmentLog` 渲染；同时对 `TEXT_NAME`（2）/`TEXT_AGE`（3）/`KEY_MALE`（23）/`KEY_FEMALE`（24）无条件 `SetControlEnable(...,1)`，解除上次“患者已建、记录未存”留下的锁定态（见 5.5 第 5 条）。`NotifyScreen` 冷加载后重发同一渲染与同一使能。`listTreatmentReleaseVerifyKeys` 对本页只发 `KEY_SAVE_RECORD`（20）/`KEY_DISCARD_RECORD`（21）/`KEY_SELECT_TREATMENT`（22）三键弹起；性别两键的按下态只由 17.4 的刷新逻辑管理，**不得列入该基线**。
8. **ID 显示**：`GDDC_PAGE_VERIFY_TREATMENT_NEW_TEXT_ID`（1）按第十五节显示 `AR %04u`（不足 4 位补零）；`treatmentPatientSuggestId()` 返回 0 时显示 `----`。

### 5.7 核对页 GDDC_PAGE_VERIFY_TREATMENT_USER（页面 23）：已选患者只读确认并归其名下保存（强制规格，2026-12-02 新增）

本节固化 `GDDC_PAGE_VERIFY_TREATMENT_USER`。本页只在“本次 ready 退出时存在有效选中患者”时进入；**患者资料只读展示，治疗记录直接追加到该患者名下**，本页不新建患者、不修改患者主表。

1. **控件清单**（控件宏前缀均为 `GDDC_PAGE_VERIFY_TREATMENT_USER`）：

   | 控件完整宏名 | 控件 ID | 类型 | 职责 | 本页可否编辑 |
   |---|---|---|---|---|
   | `GDDC_PAGE_VERIFY_TREATMENT_USER_TEXT_NAME` | 1 | 文本（只读） | 显示患者姓名 | 否 |
   | `GDDC_PAGE_VERIFY_TREATMENT_USER_TEXT_SUMMARY_ID_YEAR` | 2 | 文本（只读） | 患者信息行：`AR 编号 - 年龄 years - 性别` | 否 |
   | `GDDC_PAGE_VERIFY_TREATMENT_USER_TEXT_SUMMARY_TIME` | 3 | 文本（只读） | 该条记录生成 RTC 时间 | 否 |
   | `GDDC_PAGE_VERIFY_TREATMENT_USER_TEXT_SUMMARY_ENERGY` | 4 | 文本（只读） | 本次治疗累计总能量 | 否 |
   | `GDDC_PAGE_VERIFY_TREATMENT_USER_TEXT_SUMMARY_OUTTIME` | 5 | 文本（只读） | 本次治疗累计输出时长 | 否 |
   | `GDDC_PAGE_VERIFY_TREATMENT_USER_TEXT_SUMMARY_POWER` | 6 | 文本（只读） | 本次治疗激光功率 | 否 |
   | `GDDC_PAGE_VERIFY_TREATMENT_USER_TEXT_SUMMARY_SCHEME` | 7 | 文本（只读） | 本次治疗方案/发射模式 | 否 |
   | `GDDC_PAGE_VERIFY_TREATMENT_USER_TEXT_MSG` | 8 | 文本（只读） | 落盘失败等错误提示；进入时空白，不用作“资料不完整”提示 | 否 |
   | `GDDC_PAGE_VERIFY_TREATMENT_USER_KEY_SAVE_RECORD` | 20 | 按键 | 追加记录到当前患者 | — |
   | `GDDC_PAGE_VERIFY_TREATMENT_USER_KEY_DISCARD_RECORD` | 21 | 按键 | 放弃本次记录 | — |
   | `GDDC_PAGE_VERIFY_TREATMENT_USER_KEY_SELECT_TREATMENT` | 22 | 按键 | 改选患者（底图 “Change Patient”） | — |
   | `GDDC_PAGE_VERIFY_TREATMENT_USER_KEY_MANAGE_RECORD` | 23 | 按键 | 进该患者历史记录页（底图 “Manage Records”） | — |

2. **只读约束（强制）**：本页无文本输入控件、无性别两键、无 `NotifyText` 分支；姓名与患者信息行只由固件按 `treatmentLog` 渲染，用户不能在本页修改患者资料。修改资料必须经 `MANAGE_RECORD` 进入记录页，再经 `GDDC_PAGE_EDIT_PATIENT` 完成。
3. **患者信息行格式（强制）**：`GDDC_PAGE_VERIFY_TREATMENT_USER_TEXT_SUMMARY_ID_YEAR`（2）显示
   `AR %04u - %u years - Male` 或 `AR %04u - %u years - Female`；
   三段之间统一用“空格-空格”分隔，**全 ASCII**，禁止使用 `·` 等非 ASCII 符号。
   - 患者资料视为**必然完整**：姓名/年龄/性别由 NEW 页（5.6 第 2 条）强制必填后才建患者，且固件升级执行全片 EPROM 清除、不存在存量旧数据，故本页不设“资料不完整”状态——`GDDC_PAGE_VERIFY_TREATMENT_USER_KEY_SAVE_RECORD` **永不禁用、不置灰、不隐藏**（2026-12-02 所有者口径）。
   - 渲染层仅保留纯防御：`age = 0` 时年龄段显示 `-- years`；`gender` 非 `MALE`/`FEMALE` 时性别段显示 `--`（例：`AR 0002 - -- years - --`）；该防御显示不改变 SAVE 可用性，也不产生额外提示文案。
4. **`GDDC_PAGE_VERIFY_TREATMENT_USER_KEY_SAVE_RECORD`（控件 20）**：`treatmentLog.id != 0`，直接调 `treatmentEpromAddToPatient(treatmentLog.id, &treatmentLog)` 追加一条 28 字节治疗记录；成功后清待存、`returnStandbyDisplay()` 回待机，`selectedPatientId` 不变；失败在 `TEXT_MSG`（8）显示 `Save failed, please retry!`，保留当前页与待存。**本页不新建患者、不修改患者主表。**
5. **`GDDC_PAGE_VERIFY_TREATMENT_USER_KEY_SELECT_TREATMENT`（控件 22）**：置 `verifySelectMode = 1`，进列表页 13；选中患者后回填并仍进入本页 23（只更换归属患者）；`GDDC_PAGE_LIST_TREATMENT_KEY_CLOSE` 取消回本页 23；核对模式下列表页 `GDDC_PAGE_LIST_TREATMENT_KEY_CREATE_NEW` 禁用，不提供新建患者入口（同 5.6 第 5 条）。
6. **`GDDC_PAGE_VERIFY_TREATMENT_USER_KEY_MANAGE_RECORD`（控件 23）**：进入该患者历史记录页 `GDDC_PAGE_LIST_RECORD`（页面 15），只列 `treatmentLog.id` 名下记录，可查看、删除单条记录、编辑患者资料；`GDDC_PAGE_LIST_RECORD_KEY_CLOSE` 回本页 23。返回前必须按 EPROM 重读该患者行，刷新 `treatmentLog.name`/`age`/`gender` 与本页显示；若患者已不存在，回退 `GDDC_PAGE_VERIFY_TREATMENT_NEW`（22）并保留待存治疗参数。
7. **`GDDC_PAGE_VERIFY_TREATMENT_USER_KEY_DISCARD_RECORD`（控件 21）**：进放弃页 24；RETURN 回本页 23，CANCEL 清待存回待机。
8. **无条数上限且无资料门槛（强制）**：不设每患者记录条数上限，SAVE 不因历史条数置灰，也不因患者字段缺失置灰（资料完整性由 NEW 页录入保证，见 5.7 第 3 条）；记录区块全局满额时按落盘失败提示 `Save failed, please retry!`。
9. **进入清空与按键基线（强制）**：每次进入先清 `TEXT_MSG`（8），再按 `treatmentLog` 渲染姓名/患者信息行/摘要；`NotifyScreen` 冷加载后重发同一渲染。`listTreatmentReleaseVerifyKeys` 对本页发 `KEY_SAVE_RECORD`（20）/`KEY_DISCARD_RECORD`（21）/`KEY_SELECT_TREATMENT`（22）/`KEY_MANAGE_RECORD`（23）四键弹起。

### 5.8 进入 READY 页画面冻结防闪烁（强制规格，2026-11-25 新增；2026-12-02 顺延编号）

点 `GDDC_PAGE_STANDBY_KEY_STANDBY` 从待机进入 `GDDC_PAGE_READY` 时，主循环必须在 `updateReadyDisplay` 预刷新与 `SetScreen` 切页前后用画面更新指令成对包裹，消除整屏重绘造成的“闪一下”：

1. **根因**：`SetScreen` 切换页面时屏幕要加载并绘制新页面（全屏背景图＋全部控件），若不冻结，该清屏/逐元素绘制过程实时可见，肉眼即一次闪烁；该现象在提交 957b3cb8 基线上同样存在，属切页机制固有、而非某次功能改动引入。
2. **强制顺序**（`dcHmiLoop` 进入 READY 分支）：
   - 置 `EM_DC_PAGE = GDDC_PAGE_READY` 后先 `SetScreenUpdateEnable(0)` 禁止画面更新，屏幕保持 STANDBY 静态画面；
   - 冻结期间依次 `readyPageTouchEnable(0)`、`readyKeyValue(1)`、`updateReadyDisplay()` 完成后台 READY 页控件预填，再 `SetScreen(GDDC_PAGE_READY)` 切页——屏幕内部完成加载渲染但不输出；
   - 最后 `SetScreenUpdateEnable(1)` 立即更新，把完整 READY 页（背景图＋已预填控件）一次性重绘，无中间清屏/逐元素过程，故不闪烁。
3. **配对纪律**：冻结期间屏幕仍正常接收并缓存指令，仅暂停视觉输出；`SetScreenUpdateEnable(0)` 与 `(1)` 必须严格成对，中间不得有提前 `return`/`continue` 分支，防止屏幕被永久冻结。

---

## 六、删除患者确认（KEY_DELETE_0–4 / GDDC_PAGE_DELETE_TREATMENT）

本部分固化“列表页删除按钮 → 进入删除确认页 → 确认后级联删除患者及其全部病历”的强制闭环。涉及控件：列表页 `GDDC_PAGE_LIST_TREATMENT_KEY_DELETE_0–4`（控件 25–29）、确认页 `GDDC_PAGE_DELETE_TREATMENT`，确认页按钮 `GDDC_PAGE_DELETE_TREATMENT_KEY_OK`（控件 1）、`GDDC_PAGE_DELETE_TREATMENT_KEY_CANCEL`（控件 2），文本框 `GDDC_PAGE_DELETE_TREATMENT_TEXT_NAME_ID`（控件 3）、`GDDC_PAGE_DELETE_TREATMENT_TEXT_SUMMARY_0`（控件 4）、`GDDC_PAGE_DELETE_TREATMENT_TEXT_SUMMARY_1`（控件 5）、`GDDC_PAGE_DELETE_TREATMENT_TEXT_SUMMARY_2`（控件 6）。页面上所有文字按根目录 `AI_RULES.md` 至高规格一律英文显示。

### 6.1 列表页进入删除确认页（不立即删除）

1. 点 `GDDC_PAGE_LIST_TREATMENT_KEY_DELETE_0–4`（控件 25–29）调用 `listTreatmentDeleteStart(slot)`，`slot = control_id - GDDC_PAGE_LIST_TREATMENT_KEY_DELETE_0`（取值 0–4），分别对应窗口内 `GDDC_PAGE_LIST_TREATMENT_TEXT_NAME_0–4` 的患者。
2. `slot` 越界（`>= 5`）直接返回；`viewPos = topIndex + slot` 若 `>= filteredCount`（空槽位）不响应；视图位置取不到患者也不响应。
3. 命中后把该患者稳定编号缓存到 `listTreatmentCtx.deletePatientId`（非 0 即表示处于删除确认流程），**先只进入确认页、不得在列表页直接删除**；确认页文案（英文）：
   - `GDDC_PAGE_DELETE_TREATMENT_TEXT_NAME_ID`（控件 3，标题）：`Delete Patient?`
   - `GDDC_PAGE_DELETE_TREATMENT_TEXT_SUMMARY_0`（控件 4，动态）：`Delete patient <name> and all their treatment records?`（`<name>` 为该患者姓名原文）
   - `GDDC_PAGE_DELETE_TREATMENT_TEXT_SUMMARY_1`（控件 5，动态）：`This patient has <n> treatment record(s).`（`<n>` = `treatmentGetRecordCountForPatient(id)`，该患者已有病历数）
   - `GDDC_PAGE_DELETE_TREATMENT_TEXT_SUMMARY_2`（控件 6）：`This action cannot be undone.`
4. 置 `NVRAM0[EM_DC_PAGE] = GDDC_PAGE_DELETE_TREATMENT` 后 `SetScreen(GDDC_PAGE_DELETE_TREATMENT)`，等待用户确认或取消。

### 6.2 确认删除（`GDDC_PAGE_DELETE_TREATMENT_KEY_OK`）

1. 点确认页 `GDDC_PAGE_DELETE_TREATMENT_KEY_OK`（控件 1）调用 `listTreatmentDeleteConfirm()`；仅当 `deletePatientId != 0` 时执行。
2. 调用数据层 `treatmentPatientDelete(deletePatientId)` 完成**级联删除**：墓碑并致密该患者的全部治疗记录，再逻辑删除并致密患者表——即同时删除患者名字与其全部历史病历，其他患者 id 与记录保持不变。
3. 删除后必须：
   - 清除 `deletePatientId`（退出删除流程）。
   - 若被删患者正是当前选中患者（`deletePatientId == selectedPatientId`），同时清空 `selectedPatientId`/`selectedPatientName`，避免后续病历外键与待机页患者名悬空。
   - 调用 `listTreatmentRebuildFilter()` + `refreshListTreatmentDisplay()` 重建患者视图（窗口由 `listTreatmentClampWindow` 自动夹取到合法范围），再返回列表页 `GDDC_PAGE_LIST_TREATMENT`。

### 6.3 取消删除（`GDDC_PAGE_DELETE_TREATMENT_KEY_CANCEL`）

1. 点确认页 `GDDC_PAGE_DELETE_TREATMENT_KEY_CANCEL`（控件 2）调用 `listTreatmentDeleteCancel()`；仅当 `deletePatientId != 0` 时执行。
2. 不做任何 EPROM 删除，清除 `deletePatientId`，刷新并返回列表页 `GDDC_PAGE_LIST_TREATMENT`，患者表与病历保持原样。

### 6.4 触摸放行与状态约束

1. 删除确认页等待期间，触摸总闸 `listTreatmentUsbButtonAllowed` 只放行本页 `GDDC_PAGE_DELETE_TREATMENT_KEY_OK`/`GDDC_PAGE_DELETE_TREATMENT_KEY_CANCEL`，其余控件与其他页面触摸一律屏蔽；删除为本地同步操作，在确认回调内一次执行完毕，不设异步忙状态。
2. `deletePatientId` 与其他运行状态一致放 `listTreatmentCtx`（RAM/ZI），开机为 0（不在删除流程），不新增 EPROM 寄存器、不做掉电持久化。
3. 本闭环为强制规格：任何时刻维护都必须保留“先确认后删除”，不得改为点 DELETE 直接删除、不得跳过确认页。

---

## 七、维护约束

- 本规格为全硬件板通用规格，不绑定任何 targetBoard 板；实际代码改动只在当前活跃工程内进行（活跃工程以 `AI_RULES.md` 为准，现为 `targetBoard_G5_TRI_A1_20260915`），停止维护板禁止改动；UTF-8 编码与代码风格统一遵循仓库根 `AI_RULES.md`（权威规则主文件）。
- 文本控件英文显示与非 ASCII 符号转换要求已提升为**全工程至高规格**，统一以根目录 `AI_RULES.md` 的“显示文本一律英文、非 ASCII 符号一律转换”条款为准（适用全部页面，修改或开口子须经仓库所有者人工授权）；本文件不再维护局部规则，原中点 `·` 等非 ASCII 分隔符一律改为 ASCII 符号。
- 改动后按 `AI_RULES.md` 第 12 章（编译与验证门）做 AC5 完整 Rebuild：**0 Error、且自编代码 0 Warning（仅允许第三方库 `usbh_cdc.c` 的 #225-D 固定基线）、hex 正常生成**才算编译验证通过（当前活跃工程不迁移 AC6）；编译日志须留存到 `MDK-ARM/build_logs/`，并记录 Code/RO/RW/ZI 实测值。无硬件时只能称为“编译级验证”，不得声称上板功能/时序已验证。
- 若控件 ID、页面编号或本文件描述的规则发生变化，必须同步更新本文件，保持规格与代码一致。

---

## 八、导出后机内病历数据保留（强制规格）

1. 执行导出（`GDDC_PAGE_OPERATOR_USB_KEY_SAVE_UDISK` → `GDDC_PAGE_OPERATOR_USB_SAVE` → `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_OK`，最终调用 `treatmentLogSaveToUdisk`）后，机内患者表与治疗记录必须**完整保留**，患者数、记录数与导出前一致。
2. 导出流程中**禁止**调用任何删除/清空病历的接口，包括 `treatmentEpromClear()`、`treatmentPatientDelete()`、`treatmentEpromDelete()`，也不得以“释放空间”“防止重复导入”等理由间接清空。
3. 不论 CSV 写入成功、失败，或 U 盘中途拔出，机内数据都不得被修改；失败只允许在操作页结果栏提示错误码。
4. 导出完成返回 `GDDC_PAGE_OPERATOR_USB` 时，`GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY` 的患者数/记录数照常按机内实际数量刷新（正常情况下与导出前相同）。
5. **本规格优先于任何软件功能改动与页面文案。** 确需“导出后清空本机病历”时，必须先修改本节并经用户明确确认，确认后才允许修改代码；任何 AI 不得擅自添加、预留或预埋清空逻辑。
6. 代码核对（2026-11-20）：`treatmentLogSaveToUdisk` 只按槽位读取并写 CSV，不调用任何删除接口；`treatmentEpromClear()` 现有调用点仅为 `dcHmiLoopInit` 的固件 CRC 变化清空与工程模式“清空 EPROM”，均与导出无关，符合本节要求。

---

## 九、病历数据规则：治疗时刻 RTC 与姓名长度（强制规格）

1. **治疗时刻必须落盘**：每条治疗记录保存“退出 ready 回待机瞬间”（一次 ready 会话结束）的 RTC 时刻（完整 4 位年 + 月/日/时/分/秒），用于病历追溯；不得只保存不显示、也不得留空。**口径明确（2026-11-29 所有者拍板）**：记录时刻就是退出 READY 页回待机那一刻，不是激光最后一次停止的瞬时；停光后仍停留在 READY 页的时间不计入记录时刻。
2. 数据结构：RAM 复合视图 `treatmentLog_t` 与片上 `treatmentRecord_t` 均带 `rtcYear/rtcMonth/rtcDay/rtcHour/rtcMinute/rtcSecond`，片上存年份后两位（实际年 = +2000，0 = 未记录）。
3. 采集与保存链路：`listTreatmentPendingCapture()` 在退出 ready 时抓取 RTC 存入待存快照 `listTreatmentCtx.pending`（ready 会话内只在退出时抓一次）；`listTreatmentCreateStart()` 必须把快照的 6 个 RTC 字段回填到 `treatmentLog`，编辑页 `GDDC_PAGE_EDIT_PATIENT_KEY_OK` 后随 `treatmentEpromAdd` 写入 EPROM；漏抓兜底路径（发射时间计数判断）必须用当前 RTC 补齐。
4. **U 盘 CSV 必须带时间并带回**：当前 `rtc` 为第 10 列，格式 `YYYY-MM-DD HH:MM:SS`；未记录时间时该列留空。当前完整表头为 13 列（`id` 加 AR 前缀，`rtc` 后追加 `pulseMode,posWidth,negWidth`），详见第十三至十五节。
   - 导入解析：列数 ≥ 9 即接受，旧版 9 列/10 列备份仍可载入，时间按“未记录”、脉冲按 CW 处理；有新列但格式/范围非法则整行载入失败。
   - 导入回读核对（`treatmentLogVerifyUdisk`）必须同时比较 RTC 6 个字段与脉冲三字段，不允许跳过。
   - 客户端如 Excel 另存，需保持该列格式（空格分隔日期与时间，不拆成两列）。
5. **患者姓名长度 18 个字符**：由 `treatment.h` 的 `CONFIG_TREATMENT_NAME_LEN = 18` 定义，缓冲区 `TREATMENT_NAME_SIZE = 19`（含结束符），`treatmentLog_t.name` 与 `patientRecord_t.name` 共用该长度；固件在姓名录入处按 `TREATMENT_NAME_SIZE - 1` 截断，屏幕输入控件 `text_len_max` 保持 255，以固件截断为准。
6. 姓名长度改变会改变片上患者行尺寸（当前 24 字节），存量病历与新结构不兼容；沿用既有约定——固件 CRC 变化时 `dcHmiLoopInit` 清空整片 EPROM，不做迁移与向后兼容。
7. 本节的 RTC 列与姓名长度属于数据规格，任何后续改动必须先更新本节，并同步 `treatmentCsv.c` 的列定义（`TREATMENT_CSV_COLUMNS_MIN` / `TREATMENT_CSV_COLUMNS_RTC` / `TREATMENT_CSV_COLUMNS`）与 `treatmentCsvHeader`。
8. **字段字节偏移一律用 `offsetof`，禁止写死魔法数字（强制，防数据偏移）**：凡对片上结构做字节级局部写入（如记录 `magic` 状态位、患者正文 `age` 起始），其地址偏移必须取 `offsetof(treatmentRecord_t, magic)` / `offsetof(patientRecord_t, age)`（在 treatment.c 内封装为 `REC_MAGIC_OFFSET` / `PAT_BODY_OFFSET`），严禁直接写 `+ 7`、`+ 2` 等硬编码常量；行尺寸与地址几何一律用 `sizeof`/`PAT_BYTES`/`REC_BYTES`。这样结构字段增减、对齐变化时偏移由编译器自动跟随，不会把正文或状态位写到错误位置。`offsetof`/`sizeof` 均为编译期常量，替换不改变任何运行时行为与镜像尺寸。仅数学取整（如位图字节数 `(n+7)/8`）不属于字段偏移，不受此限。

---

## 十、空槽位控件隐藏与搜索框清空（强制规格，2026-11-20）

1. **空槽位判定**：窗口内槽位 `i` 的视图位置 `viewPos = topIndex + i`，当 `viewPos >= filteredCount` 时该槽位为空（搜索命中不足一屏、空视图、末页未满均适用）。用户所述“搜索后只有 2 个对应患者时，槽位 2–4 全部空白”即本条的具体情形；本条对 0–4 任意数量空槽位统一生效，不只限于 2 个患者的场景。
2. **空槽位文本**：`GDDC_PAGE_LIST_TREATMENT_TEXT_NAME_i`、`GDDC_PAGE_LIST_TREATMENT_TEXT_ID_i`、`GDDC_PAGE_LIST_TREATMENT_TEXT_RECORD_COUNT_i` 三个文本框一律下发空串，不显示任何内容。
3. **空槽位按键**：`GDDC_PAGE_LIST_TREATMENT_KEY_SELECT_PATIENT_i`、`GDDC_PAGE_LIST_TREATMENT_KEY_DELETE_i`、`GDDC_PAGE_LIST_TREATMENT_KEY_EDIT_RECORD_i` 三个按键必须同时 `SetControlVisiable(..., 0)` 隐藏、`SetControlEnable(..., 0)` 禁止触摸；各回调函数既有的空槽位 `viewPos >= filteredCount` 直接返回防护继续保留，作为双保险。
4. **有效槽位恢复**：每次 `refreshListTreatmentDisplay()` 对全部 5 个槽位显式下发状态——有效槽位三个按键 `SetControlVisiable/Enable(..., 1)`，保证过滤、翻页、删除后重新占用的槽位按键能正常显示与触摸，不依赖屏幕工程的默认控件状态。
5. **搜索框清空**：每次经 `enterListTreatmentPage()` 进入本页（含点 `GDDC_PAGE_LIST_TREATMENT_KEY_CLOSE` 回到待机页后再次进入），除清空 RAM 中 `findText` 外，必须向 `GDDC_PAGE_LIST_TREATMENT_TEXT_SEARCH_NAME` 下发空串，使屏幕搜索框同步清空，随后按空串重建视图、显示全部患者。
6. **例外路径**：`listTreatmentOperatorUsbBack()` 从 USB 操作页返回时保留当前搜索内容与窗口位置，不清空搜索框，不适用本条第 5 点。

---

## 十一、病历数量文本框 TEXT_RECORD_COUNT_0–4 显示格式（强制规格，2026-11-20）

1. **有效槽位（有对应患者）**：`GDDC_PAGE_LIST_TREATMENT_TEXT_RECORD_COUNT_i` 显示固定英文格式 `Records: X`，其中 `X` 为该患者实际已记录的病历数量；**X 可以为 0**，此时显示 `Records: 0`。`X` 由 `refreshListTreatmentDisplay()` 预读窗口 5 行后，**单遍记录 id 轻读（2 字节/条）一次性统计**窗口各患者的记录数，不再为每个患者各做一次整行全表扫描。
2. **空槽位**：仍按第十节下发空串，不显示任何内容。
3. 文案为纯 ASCII（英文字母、冒号、空格与数字），符合根目录 `AI_RULES.md` 显示文本一律英文的至高规格，屏幕现有字体（font 6，ASC_CHS_20）可直接渲染，无需改屏幕工程。
4. 曾提出的中文“病历数量X”方案：与 `AI_RULES.md` 英文显示至高规格冲突，且屏幕资源无中文字体（`dwLaser.fidx` 仅含 30 个 ASCII 字体，`charset.txt` 不含“病历数量”字形），经确认**不采用**。将来若要恢复中文显示，必须先经仓库所有者人工授权并修改 `AI_RULES.md` 至高规格，再完成屏幕中文字体工程（VisualTFT 配置中文字体、加入字形、重建并烧录屏幕资源），固件按 GB2312/GBK 编码下发。

---

## 十二、USB 三页面按键瞬变（强制规格，2026-11-26 修订；原 2026-11-21 自锁口径已修订为瞬变）

1. **适用范围**：`GDDC_PAGE_OPERATOR_USB`、`GDDC_PAGE_OPERATOR_USB_SAVE`、`GDDC_PAGE_OPERATOR_USB_LOAD` 三个页面上的**全部 7 个按键控件**——`GDDC_PAGE_OPERATOR_USB` 页 `GDDC_PAGE_OPERATOR_USB_KEY_SAVE_UDISK`（控件 3）、`GDDC_PAGE_OPERATOR_USB_KEY_LOAD_UDISK`（控件 4）、`GDDC_PAGE_OPERATOR_USB_KEY_CLOSE`（控件 5）；`GDDC_PAGE_OPERATOR_USB_SAVE`/`GDDC_PAGE_OPERATOR_USB_LOAD` 页 `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_OK`（控件 11）/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_OK`（控件 11）、`GDDC_PAGE_OPERATOR_USB_SAVE_KEY_CANCEL`（控件 10）/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_CANCEL`（控件 10）。屏幕工程中 7 个按键均为 `button_style = 0`（瞬变型，按下上报 1、松开屏幕自动弹起并上报 0），该属性为强制配置。
2. **互锁与切页安全不另立规则**：这 7 个按键的互锁放行、切页安全解锁与中止路径，统一遵循第十六节；`treatmentReleaseButton` 在瞬变语义下只解除互锁、不再下发 `SetButtonValue(...,0)`。
3. **确认键异步读写**：`GDDC_PAGE_OPERATOR_USB_SAVE_KEY_OK`/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_OK`（控件 11）按下只授权（`usbState` 6→7），实际 CSV 读写（含导入后的回读核对）在 `listTreatmentUsbLoop` 中完成；按钮的物理弹起由屏幕在手指松开时自动完成，与异步读写时序无关。
4. **读写期间两键物理禁用（强制）**：确认键按下进入状态 7 后，固件须对本页确认键、取消键全部 `SetControlEnable(...,0)`，使读写过程中按下任一键都不产生任何触摸通知：禁止中途取消，也禁止读取期间重复按确认键。读写完成后在返回操作页前对两键 `SetControlEnable(...,1)` 恢复使能并解除互锁。
5. **取消返回操作页时刷新基线（强制）**：点 `GDDC_PAGE_OPERATOR_USB_SAVE_KEY_CANCEL`/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_CANCEL`（状态 6→0）返回操作页 `GDDC_PAGE_OPERATOR_USB` 时，`listTreatmentUsbCancel` 在 `SetScreen` 前调用 `refreshOperatorUsbDisplay()`，重建操作页 SAVE/LOAD/CLOSE 显示基线并清空 `GDDC_PAGE_OPERATOR_USB_TEXT_SUMMARY_USB`，再切页。

---

## 十三、患者历史治疗记录页 GDDC_PAGE_LIST_RECORD（页面 ID 15，强制规格，2026-11-21）

### 13.1 进入与数据来源

1. 在病历列表页 `GDDC_PAGE_LIST_TREATMENT` 点击 `GDDC_PAGE_LIST_TREATMENT_KEY_EDIT_RECORD_0–4`（控件 31–35），由 `listTreatmentRecordEnter(slot)` 处理：按窗口槽位解析出对应患者，把稳定患者编号写入 `recordPatientId`，再调用 `listTreatmentRecordEnumerate()` 令窗口缓存失效并收集当前窗口；随后在 `SetScreen(GDDC_PAGE_LIST_RECORD)` **之前**先对本页控件 20–28（`GDDC_PAGE_LIST_RECORD_KEY_DELETE_0–4`/`GDDC_PAGE_LIST_RECORD_KEY_PAGE_UP`/`GDDC_PAGE_LIST_RECORD_KEY_PAGE_DOWN`/`GDDC_PAGE_LIST_RECORD_KEY_CLOSE`/`GDDC_PAGE_LIST_RECORD_KEY_EDIT_PATIENT`，均为按钮）统一下发 `SetButtonValue(...,0)` 建立“全部按键未按下”基线，并调用 `refreshListRecordDisplay()` 完成渲染，最后才切页。
   - **入口按钮区分（不得混淆）**：进入本页的是 `GDDC_PAGE_LIST_TREATMENT_KEY_EDIT_RECORD_0–4`（控件 31–35）；同页 `GDDC_PAGE_LIST_TREATMENT_KEY_SELECT_PATIENT_0–4`（控件 20–24）按第五节只做“选中患者并自动返回待机页”，不进入本页。
   - **为何在进入函数内渲染（强制）**：本工程 `DeviceScreenNotify=0`，屏幕冷加载回传（`NotifyScreen`）不可靠，不能只靠它渲染；进入函数先“清键+渲染”再切页，与 `GDDC_PAGE_LIST_TREATMENT`/`GDDC_PAGE_OPERATOR_USB` 进入路径一致，否则会出现进入即空白、按键停在按下态。`NotifyScreen` 的冷加载分支保留为兜底重发。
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
   - 大类名称复用 `treatmentProtocolName`，序号为 `schemeIndex + 1`。
4. **页码 `GDDC_PAGE_LIST_RECORD_TEXT_PAGE`（控件 12）**：固定格式 `PAGE 当前页/总页数`，例如 `PAGE 1/2`；总页数 = `ceil(recordCount/5)`，无记录时强制 `PAGE 1/1`，严禁 `0/0`。
5. 全部文案为纯 ASCII，符合根目录 `AI_RULES.md` 英文显示至高规格。

### 13.3 空槽位隐藏（不足 5 条）

1. 当槽位 `i` 的记录位置 `recordTop + i >= recordCount` 时该槽为空（如仅 3 条记录，则槽 3–4 为空）。
2. 空槽的 `GDDC_PAGE_LIST_RECORD_TEXT_TIME_ENERGY_i`、`GDDC_PAGE_LIST_RECORD_TEXT_SCHEME_WIDTH_i` 两个文本控件必须 `SetControlVisiable(..., 0)` 隐藏、不显示任何内容；`GDDC_PAGE_LIST_RECORD_KEY_DELETE_i` 必须同时隐藏并 `SetControlEnable(..., 0)` 禁止点击。
3. 有效槽位每次刷新显式恢复可见/可点状态，不依赖屏幕默认值。
4. **删除后不足 5 条的具体口径（强制，承接 13.4 示例）**：删除 c 后只剩 a、b、d、e 共 4 条，第 5 槽（`i = 4`）为空——`GDDC_PAGE_LIST_RECORD_TEXT_TIME_ENERGY_4`（控件 6）、`GDDC_PAGE_LIST_RECORD_TEXT_SCHEME_WIDTH_4`（控件 11）必须清空（`SetControlVisiable(..., 0)` 隐藏、不显示任何内容），`GDDC_PAGE_LIST_RECORD_KEY_DELETE_4`（控件 24）必须同时隐藏并 `SetControlEnable(..., 0)` 禁止点击；其余空槽同理。该规则由 `refreshListRecordDisplay()` 在每次删除确认返回后统一执行，不依赖手动刷新。

### 13.4 翻页与按键

1. `GDDC_PAGE_LIST_RECORD_KEY_PAGE_UP`（控件 25）/`GDDC_PAGE_LIST_RECORD_KEY_PAGE_DOWN`（控件 26）：`recordTop` 分别减/加 5，由 `listTreatmentRecordMaxTop()` 夹取到合法整页边界，到首页/末页停止；**窗口确实移动后必须在函数内调用 `refreshListRecordDisplay()` 重新渲染**（仅改 `recordTop` 不渲染则画面不更新）。
2. `GDDC_PAGE_LIST_RECORD_KEY_DELETE_0–4`（控件 20–24）功能：**按下某个 DELETE 键，将删除该键所在行对应的那一条历史治疗记录**。槽位与记录一一对应——第 `i` 行记录的信息显示在 `GDDC_PAGE_LIST_RECORD_TEXT_TIME_ENERGY_i`（控件 2–6）与 `GDDC_PAGE_LIST_RECORD_TEXT_SCHEME_WIDTH_i`（控件 7–11），`GDDC_PAGE_LIST_RECORD_KEY_DELETE_i`（控件 20–24）即删除该行记录。
   - **示例**：当前窗口有 a、b、c、d、e 共 5 条记录，依次显示在 `GDDC_PAGE_LIST_RECORD_TEXT_TIME_ENERGY_0` 至 `GDDC_PAGE_LIST_RECORD_TEXT_TIME_ENERGY_4` 行；点击 `GDDC_PAGE_LIST_RECORD_KEY_DELETE_2`（控件 22）即删除第 3 行记录 c，随后重新刷新本页显示（剩余 a、b、d、e 重排到前 4 行，末行空出）。
   - 删除经确认页 `GDDC_PAGE_DELETE_RECORD` 闭环执行（先确认后删除，见第十四节），防卡按下的禁用/清零机制见 16.10；删除后不足 5 条时空槽文本与 DELETE 键的隐藏、禁用见 13.3。
3. `GDDC_PAGE_LIST_RECORD_KEY_CLOSE`（控件 27）：notify 先 `treatmentReleaseButton` 弹起本键，再由 `listTreatmentRecordClose()` 清空 `recordPatientId` 并按进入来源返回：默认返回病历列表页 `GDDC_PAGE_LIST_TREATMENT`；若由 `GDDC_PAGE_VERIFY_TREATMENT_USER`（23）的 Manage 键进入，则返回 23 并重读该患者行（患者已不存在时回退 `GDDC_PAGE_VERIFY_TREATMENT_NEW`，见 5.7）。
4. `GDDC_PAGE_LIST_RECORD_KEY_EDIT_PATIENT`（控件 28）：notify 先释放本键，再由 `listTreatmentRecordEditPatient()` 跳转患者信息编辑页 `GDDC_PAGE_EDIT_PATIENT`，行为见 13.5。
5. 本页全部按键在屏幕工程均为瞬变按钮（`button_style = 0`，手指松开屏幕自动弹起）。**释放时序（强制，按按键分类）**：
   - `GDDC_PAGE_LIST_RECORD_KEY_CLOSE`/`GDDC_PAGE_LIST_RECORD_KEY_EDIT_PATIENT`：notify 先 `treatmentReleaseButton`（当前页仍在时解除互锁）再切页，禁止先切页再解锁（设备切走后改由切页安全解锁兜底）；
   - `GDDC_PAGE_LIST_RECORD_KEY_PAGE_UP`/`GDDC_PAGE_LIST_RECORD_KEY_PAGE_DOWN`：走 `listTreatmentRecordPageKey` 动作期禁用、按边界更新使能（见 16.7、16.8）；
   - `GDDC_PAGE_LIST_RECORD_KEY_DELETE_0–4`：禁用优先、确认页返回时统一处理（见 16.10）。
   各路径统一遵循第十六节；瞬变语义下 `treatmentReleaseButton` 只解除互锁、不再下发 `SetButtonValue(...,0)`。

### 13.5 患者信息编辑（`GDDC_PAGE_EDIT_PATIENT` 复用）

> **命名口径（避免歧义）**：本页页面 ID 宏为 `GDDC_PAGE_EDIT_PATIENT`（`SetScreen` 跳转目标）；本页控件统一以 `GDDC_PAGE_EDIT_PATIENT_*` 为前缀（如 `GDDC_PAGE_EDIT_PATIENT_TEXT_ID`、`GDDC_PAGE_EDIT_PATIENT_KEY_OK`）。即现场所称“EDIT_TREATMENT 页面”即 `GDDC_PAGE_EDIT_PATIENT`，二者指同一页面，固件不混用。

1. 点 `GDDC_PAGE_LIST_RECORD_KEY_EDIT_PATIENT` 由 `listTreatmentRecordEditPatient()` 预填该患者姓名/年龄/性别，ID 行显示 `AR 编号`，并置 `editPatientMode = 1`，`SetScreen(GDDC_PAGE_EDIT_PATIENT)`。
2. `GDDC_PAGE_EDIT_PATIENT_KEY_OK` 在该模式下改走 `listTreatmentEditPatientConfirm()`：调用 `treatmentPatientUpdate()` 原地更新患者信息（id 不变、不追加治疗记录），完成后回记录页 `GDDC_PAGE_LIST_RECORD` 并清 `editPatientMode = 0`。
3. `GDDC_PAGE_EDIT_PATIENT_KEY_CANCEL` 在该模式下走 `listTreatmentEditPatientCancel()`：不更新，回记录页 `GDDC_PAGE_LIST_RECORD`。正常新建/追加流程（`editPatientMode = 0`）仍走原 `listTreatmentCreateConfirm/Cancel`，行为不变。
4. 性别在本页由 `GDDC_PAGE_EDIT_PATIENT_KEY_MALE`（22）/`GDDC_PAGE_EDIT_PATIENT_KEY_FEMALE`（23）两键互斥选择，规则同 17.4：进入页面按预填的患者性别刷新两键按下态（男性男键置 1、女性女键置 1、未选择两键均 0），点另一键即改选并回写 `treatmentLog.gender`，`GDDC_PAGE_EDIT_PATIENT_KEY_OK` 落盘时随姓名/年龄一起写入患者主表（`editPatientMode = 1` 走 `treatmentPatientUpdate`）。本页不设性别菜单、不设性别文本控件。

---

## 十四、单条治疗记录删除确认页 GDDC_PAGE_DELETE_RECORD（页面 ID 16，强制规格，2026-11-21）

1. **进入确认页（不直接删除）**：记录页 `GDDC_PAGE_LIST_RECORD` 点击 `GDDC_PAGE_LIST_RECORD_KEY_DELETE_0–4`（控件 20–24）由统一入口 `listTreatmentRecordDeleteKey(slot)` 处理：先禁用 5 个 DELETE 键关闭触摸窗口，再由 `listTreatmentRecordDeleteStart(slot)` 缓存待删记录全局索引到 `deleteRecordGlobalIndex`、下发确认页内容，并在切页前对 `GDDC_PAGE_DELETE_RECORD_KEY_OK`/`GDDC_PAGE_DELETE_RECORD_KEY_CANCEL` 建立未按下基线后 `SetScreen(GDDC_PAGE_DELETE_RECORD)`，即按下 DELETE 后先弹出确认页；不在记录页直接删除，也不在手指仍触摸时立即清零（防卡按下，见 16.10）。
2. **控件**：`GDDC_PAGE_DELETE_RECORD_TEXT_NAME`（控件 1）、`GDDC_PAGE_DELETE_RECORD_TEXT_SUMMARY_0`（控件 2）、`GDDC_PAGE_DELETE_RECORD_KEY_CANCEL`（控件 10）、`GDDC_PAGE_DELETE_RECORD_KEY_OK`（控件 11）。
   - **`GDDC_PAGE_DELETE_RECORD_TEXT_NAME`（控件 1）显示待删记录所属患者**：按“患者姓名 - AR 编号”格式展示该条历史记录对应的患者名字和 ID（与记录页姓名行同口径，见 13.2），不显示通用标题。
3. **`GDDC_PAGE_DELETE_RECORD_TEXT_SUMMARY_0`（控件 2）显示待删记录摘要**：按“治疗日期 - 发射能量 - 发射时间 - 发射功率”四字段展示该条记录的真实数据（不是通用提示语），供用户核对将要删除的对象；该记录无 RTC 时日期段显 `---- --:--`。
4. **`GDDC_PAGE_DELETE_RECORD_KEY_OK`（控件 11）**：`listTreatmentDeleteRecordConfirm()` 调用 `treatmentRecordDeleteByIndex(idx)` 删除该条（墓碑 + 安全压缩），清空缓存索引、重新枚举；**在 `SetScreen(GDDC_PAGE_LIST_RECORD)` 之前**先对记录页控件 20–28 清零、调 `refreshListRecordDisplay()` 重渲染并 `listTreatmentRecordUpdatePageKeys()` 恢复使能，再返回上一级记录页（不依赖切页后的 `NotifyScreen`）。
5. **`GDDC_PAGE_DELETE_RECORD_KEY_CANCEL`（控件 10）**：`listTreatmentDeleteRecordCancel()` 放弃删除、不做任何 EPROM 写入，清空缓存索引；同样在 `SetScreen(GDDC_PAGE_LIST_RECORD)` 前完成清零/重渲染/使能恢复后直接返回上一级记录页。
6. **对应关系与示例**：DELETE 键与窗口行一一对应，`GDDC_PAGE_LIST_RECORD_KEY_DELETE_i` 删除第 i 行（该行信息显示在 `GDDC_PAGE_LIST_RECORD_TEXT_TIME_ENERGY_i`、`GDDC_PAGE_LIST_RECORD_TEXT_SCHEME_WIDTH_i`）。当前窗口有 a、b、c、d、e 共 5 条记录时，点击 `GDDC_PAGE_LIST_RECORD_KEY_DELETE_2`（控件 22）即删除第 3 行记录 c，确认返回后重新刷新本页，剩余 a、b、d、e 重排到前 4 行；只剩 4 条记录后第 5 槽为空，`GDDC_PAGE_LIST_RECORD_KEY_DELETE_4`（控件 24）必须隐藏并 `SetControlEnable(..., 0)`（空槽两文本同样清空隐藏，见 13.3）。
7. 两个按键均为自锁型，其释放统一遵循第十六节（notify 层无条件 `treatmentReleaseButton`）；本闭环为强制规格，不得改为点 DELETE 直接删除或跳过确认。

---

## 十五、患者 ID 编码规则（AR 前缀，强制规格，2026-11-21）

1. **编码格式**：`AR` + 一个空格 + 至少 4 位递增数字，不足 4 位前面补零，例如 `AR 0001`、`AR 0002`、`AR 0011`。
2. **EPROM 只存数字**：为节省空间，患者行 `patientRecord_t.id` 与记录外键均只存 `uint16_t` 递增数字，不存 `AR` 前缀或空格；在 HMI 显示与 CSV 导出/导入时由软件自动加/去 `AR ` 前缀。
3. **自动生成、不可手动修改**：新建患者编号**最小空缺优先回收复用、无空缺才取最大数字加 1**（`treatmentPatientSuggestId` / `FirstFreePatientId`），不接受手动输入；删除患者留下的编号会被后续新患者优先复用，但既有患者自身编号永不重编号。
4. **新患者分配新 ID，老患者复用**：再次治疗选择已有患者时追加治疗记录、沿用原 ID；新建患者的具体编号由数据层按本节第 3 条的最小空缺规则分配（某个时点的已分配编号属于运行数据，不在本强制规格中记录）。
5. **同名不代表同一患者**：选择已有患者即复用其 ID；选择 Create New Patient 则生成新 ID，即使姓名相同也视为不同患者。
6. **CSV 落地**：导出 ID 列输出 `AR 0001`，导入由 `treatmentCsvParseId()` 解析回数字（同时兼容旧版纯数字列）；ID 数字范围对齐片上 `PATIENT_ID_LIMIT`。
7. 本规则任何改动必须先更新本节，并同步 HMI 显示、`treatmentCsv.c` 前缀处理与 `treatment.c` 分配逻辑。

---

## 十六、病历相关 12 页按键互锁（强制规格，2026-11-21；2026-12-02 增至 12 页）

### 16.1 适用范围与目标

1. 本规格适用于以下 **12 个病历相关页面**上的全部按键控件：

| 页面 ID | 页面宏 |
|---|---|
| 13 | `GDDC_PAGE_LIST_TREATMENT` |
| 14 | `GDDC_PAGE_DELETE_TREATMENT` |
| 15 | `GDDC_PAGE_LIST_RECORD` |
| 16 | `GDDC_PAGE_DELETE_RECORD` |
| 17 | `GDDC_PAGE_EDIT_PATIENT` |
| 18 | `GDDC_PAGE_REGISTER_PATIENT` |
| 19 | `GDDC_PAGE_OPERATOR_USB` |
| 20 | `GDDC_PAGE_OPERATOR_USB_SAVE` |
| 21 | `GDDC_PAGE_OPERATOR_USB_LOAD` |
| 22 | `GDDC_PAGE_VERIFY_TREATMENT_NEW` |
| 23 | `GDDC_PAGE_VERIFY_TREATMENT_USER` |
| 24 | `GDDC_PAGE_DISCARD_TREATMENT` |

2. 目标：任一按键按下（置 1）后，到该按键被单片机重新清零（置 0）的这段“在途”时间内，**同页及跨页的其他所有按键都必须锁定、无法按下**，防止在途动作（FRAM 读写、切页、删除、U 盘读写等）未完成时误触其他按键。
3. 非上述 12 页的页面（待机、方案、诊断、校准、选项、READY 等）不参与本互锁，其按键行为保持原样，互锁门对这些页面直接放行。

### 16.2 触发、锁定与放行语义

1. **触发（Arm）**：在 12 页内任一按键上报 `state = 1`（按下），且当前无在途按键时，互锁立即记录该按键的“画面 + 控件 ID”并进入在途态。
2. **锁定**：在途期间，凡画面或控件 ID 与在途按键不一致的其他按键上报 `state = 1`，一律拒绝（`NotifyButton` 直接 `return`，不执行任何功能）；锁定对同页其他按键与跨页按键同等生效。
3. **同一按键重复通知放行**：在途按键自身重复上报 `state = 1`（屏幕重发/轮询）时放行，不视为新按键，保证在途动作自身的事件链路不被自己的锁阻断。
4. **弹起释放（统一在 notify 层无条件执行）**：
   - 12 页按键（含 2026-12-01 起的男/女性别两键，仅存在于 `GDDC_PAGE_EDIT_PATIENT`/`GDDC_PAGE_REGISTER_PATIENT`/`GDDC_PAGE_VERIFY_TREATMENT_NEW` 三页）在屏幕工程均为瞬变按钮（`button_style = 0`，手指松开时屏幕自动弹起并补发 `state = 0`），故**每个按键都在 `NotifyButton` 对应分支 `if(state)` 内、调用功能函数之后无条件调用 `treatmentReleaseButton(screen, control)`**；瞬变语义下该函数只同步解除互锁、不再下发 `SetButtonValue(..., 0)`，物理弹起由屏幕完成。性别两键的"选中按下态"是固件按 17.4 主动置位的显示态、不是物理按下，`treatmentReleaseButton` 与 16.6 的弹起基线都不得清零它。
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

1. `GDDC_PAGE_VERIFY_TREATMENT_NEW`（22）、`GDDC_PAGE_VERIFY_TREATMENT_USER`（23）、`GDDC_PAGE_DISCARD_TREATMENT`（24）均须建立 `SetScreen`/`NotifyButton` 分支并启用：退出 ready 且有发射时，`listTreatmentPrefillSelectedPatient()` 返回 0 进 22、返回 1 进 23；放弃记录统一进入 24。两核对页的按键须在 `NotifyButton` 分支内无条件 `treatmentReleaseButton`（USER 页 Manage 键同样适用），与本规格一致；页面重编号后原 `GDDC_PAGE_READY` 顺延为页面 25。
2. 实现位置：
   - 互锁状态与判定/放行/释放函数（`treatmentIsLockPage`、`treatmentBtnLockArm/Release/Reset`、`treatmentButtonLockAllowed`、`treatmentReleaseButton`）：`MainApp/treatmentHmi.c`，对外声明在 `MainApp/treatmentHmi.h`。
   - 互锁门接入与各按键释放点：`MainApp/dcHmiNotifyButton.c`、`MainApp/treatmentHmi.c`。
3. 本规格为强制规格：任何新增病历相关页面若需要同样的“在途互锁”，必须先在 16.1 表中登记页面 ID，并确认其按键在 `NotifyButton` 分支内无条件调用 `treatmentReleaseButton`（异步动作键在其完成路径释放），否则该页面按键可能在途后无法正常解锁。

### 16.6 进入/重进页面的按键基线（瞬变口径）

1. 瞬变按钮（`button_style = 0`）切页重绘后默认即未按下；进入与重新进入（含从其他页返回、翻页、过滤重建）时，固件仍可在各 refresh 内对目标页按钮下发幂等 `SetButtonValue(...,0)` 作为防边界残留基线，但这不再是按钮弹起的依赖——按钮的物理弹起由屏幕在手指松开时自动完成。
2. 选中患者不再用按钮 down 态高亮，其归属由 `selectedPatientId/Name` 保持（见第五节）。

### 16.7 翻页键边界使能（强制）

1. 翻页键按下即翻页，并由单点 helper 按边界确定性设置使能：
   - `GDDC_PAGE_LIST_TREATMENT` 经 `listTreatmentUpdatePageKeys()`：首页（`topIndex = 0`）禁用 `GDDC_PAGE_LIST_TREATMENT_KEY_PAGE_UP`，末页（`topIndex = maxTop`）禁用 `GDDC_PAGE_LIST_TREATMENT_KEY_PAGE_DOWN`；
   - `GDDC_PAGE_LIST_RECORD` 经 `listTreatmentRecordUpdatePageKeys()`：首页禁用 `GDDC_PAGE_LIST_RECORD_KEY_PAGE_UP`，末页禁用 `GDDC_PAGE_LIST_RECORD_KEY_PAGE_DOWN`。
2. 被禁用的按键不响应触摸、不产生 `state=1`；0 条或不足 1 页时两键均禁用。进入、翻页、冷加载等重渲染路径都经对应 helper 重算，离开边界自动恢复。

### 16.8 翻页入口（瞬变，无去抖无延迟）

1. `GDDC_PAGE_LIST_TREATMENT` 的 `listTreatmentPageKey(dir)` 与 `GDDC_PAGE_LIST_RECORD` 的 `listTreatmentRecordPageKey(dir)`（dir 0=向前、1=向后）是翻页键在 `state=1` 的唯一入口：按下直接移动窗口并渲染，再调用 16.7 的 helper 按新边界更新使能。
2. 不使用任何 `*_DEBOUNCE_MS`/`*_DELAY_MS` 去抖或定时；按钮松开由屏幕自动完成，互锁由 `state=0` 经 `treatmentButtonLockAllowed` 解除。

### 16.9 数据层批量读（翻页跟手）

1. 数据层 `treatmentRecordReadRows()` 以单事务地址自增连续读取若干 28 字节行，refresh 分块批量读、提取每行首字段 `patientId` 计数，避免逐条 SPI 事务的开销，记录扫描耗时显著降低，翻页跟手。

### 16.10 `GDDC_PAGE_LIST_RECORD` DELETE 键禁用优先（强制）

1. `listTreatmentRecordDeleteKey(slot)` 是 `GDDC_PAGE_LIST_RECORD_KEY_DELETE_0–4` 在 `state=1` 的唯一入口：先校验槽位与 `recordTop+slot < recordCount`，非法则复位互锁返回；清掉残留 `deleteRecordGlobalIndex`，再对 5 个 DELETE 键 `SetControlEnable(0)` 关闭动作窗口触摸，随后进入 `GDDC_PAGE_DELETE_RECORD` 并 `treatmentBtnLockReset()` 解除本页互锁。
2. 从 `GDDC_PAGE_DELETE_RECORD` 返回（OK 与 CANCEL 同构）在 `SetScreen(GDDC_PAGE_LIST_RECORD)` 之前完成重渲染与使能恢复，不依赖切页后的回调；只禁用 5 个 DELETE 键，不碰 `GDDC_PAGE_LIST_RECORD_KEY_CLOSE`/`GDDC_PAGE_LIST_RECORD_KEY_EDIT_PATIENT`。

---

## 十七、新建患者注册页 GDDC_PAGE_REGISTER_PATIENT（页面 ID 18，强制规格，2026-11-22）

### 17.1 进入入口

经注册页 `GDDC_PAGE_REGISTER_PATIENT`（18）新建患者，当前只有一条入口：

- **列表页手动新建（与 ready 流程完全无关）**：在 `GDDC_PAGE_LIST_TREATMENT` 点击 `GDDC_PAGE_LIST_TREATMENT_KEY_CREATE_NEW`（控件 39）进入注册页 `GDDC_PAGE_REGISTER_PATIENT`，仅用于手动建立新患者；该入口不要求发射过激光，也不依赖 ready -> standby 的状态转换，随时可从列表页发起。

> 注：现场新建患者只在核对页 `GDDC_PAGE_VERIFY_TREATMENT_NEW`（22）本页录入姓名/年龄/性别（见 5.6），**不再跳转注册页 `GDDC_PAGE_REGISTER_PATIENT`**；已有患者的确认在 `GDDC_PAGE_VERIFY_TREATMENT_USER`（23）只读显示（见 5.7）。注册页不再承担激光流程的患者录入。另按 2026-12-02 所有者口径：核对流程（`verifySelectMode = 1`）只允许 `SELECT` 已有患者，列表页 `GDDC_PAGE_LIST_TREATMENT_KEY_CREATE_NEW` 在核对模式下禁用，注册页与核对流程完全无关。

### 17.2 按键出口

- `GDDC_PAGE_REGISTER_PATIENT_KEY_CANCEL`（控件 21；编辑页对应 `GDDC_PAGE_EDIT_PATIENT_KEY_CANCEL`）：**不写入任何数据**，按 `listTreatmentCtx.registerReturnPage` 返回来源页：列表页 `GDDC_PAGE_LIST_TREATMENT`（唯一来源，当前恒为 13）。
- `GDDC_PAGE_REGISTER_PATIENT_KEY_OK`（控件 20）：校验通过后按“有无待存快照”分两种出口——
  - 列表页手动新建（`pendingValid == 0`）：`treatmentPatientCreate` 只建 24 字节患者行，不追加治疗记录，随后回列表页 13，新建患者出现在过滤视图首屏。
  - 存在待存快照（`pendingValid != 0`，编辑器/漏抓兜底路径）：`treatmentPatientCreate` 建患者后，同一次点击内以新 id 调 `treatmentEpromAddToPatient` 追加 28 字节记录，成功回待机页；追加失败保留待存、留本页提示重试（与 5.5 第 5 条锁定态同理，锁死姓名/年龄/性别四项输入）。
  - 该键**不再**经 `treatmentEpromAdd` 隐式建患者，也不存在“只建患者再回核对页”的分支（核对流程不走注册页，见 17.1 注）。
- `registerReturnPage` 为 RAM 态字段（`listTreatmentCtx`），不落盘；当前注册页唯一入口是列表页 `CREATE_NEW`，故取值恒为 `GDDC_PAGE_LIST_TREATMENT`。

### 17.3 患者 ID 自动生成（`GDDC_PAGE_REGISTER_PATIENT_TEXT_ID`，控件 1）

进入注册页时，`GDDC_PAGE_REGISTER_PATIENT_TEXT_ID`（控件 1；编辑页对应 `GDDC_PAGE_EDIT_PATIENT_TEXT_ID`）自动生成并显示下一个患者 ID：

1. **无空缺**：取机内最大 ID 加 1。例如最后一个 ID 为 `0098`，则生成 `0099`；
2. **有空缺优先补空缺**：若最大 ID 之前存在一个或多个空缺，取其中**最小**的空缺 ID。例如机内有 `0001`–`0011`、`0013`、`0098`，则生成 `0012`；
3. ID 以 4 位数字显示、不足补零；取值范围 `1 … PATIENT_ID_LIMIT（32767）`，`AR ` 前缀的显示口径按第十五节。

### 17.4 姓名、年龄、性别字段

- **姓名** `GDDC_PAGE_REGISTER_PATIENT_TEXT_NAME`（控件 2）：输入内容作为患者名称；长度超过系统约定 `CONFIG_TREATMENT_NAME_LEN`（18 个字符）时，**截断到 18 个字符**并补字符串结束符。
- **年龄** `GDDC_PAGE_REGISTER_PATIENT_TEXT_AGE`（控件 3）：对应数值作为患者年龄，**按实际人类有效年龄判断**输入是否合法（非数字、负数、0 或超出人类有效年龄上限均判非法）。**进入本页时若年龄未填写（`age = 0`）必须保持完全空白、不得显示数字 `0`（强制，2026-11-25 新增）**：`dcHmiShowTreatmentCommon` 仅在 `age != 0` 时才格式化输出数字，`age = 0` 时下发空串；该口径同时适用于复用此函数的 `GDDC_PAGE_EDIT_PATIENT` 及待存记录显示。
- **性别（全局编码，强制）**：全工程统一 `GENDER_ENUM` 逻辑编码——**男性 `MALE = 1`，女性 `FEMALE = 2`，未选择 `0`**（treatment.h 定义，持久层与 `treatmentLog` 均用此值）；`0` 只在录入阶段出现，保存时判非法。
- **性别输入＝男/女两键互斥（强制，2026-12-01 起，取代原"下拉菜单 + 性别文本回显"；2026-12-02 随核对页拆分调整）**：`GDDC_PAGE_EDIT_PATIENT`、`GDDC_PAGE_REGISTER_PATIENT`、`GDDC_PAGE_VERIFY_TREATMENT_NEW` 三页各用两个按键表达性别，男键在前、女键在后——`GDDC_PAGE_EDIT_PATIENT_KEY_MALE`（22）/`GDDC_PAGE_EDIT_PATIENT_KEY_FEMALE`（23）、`GDDC_PAGE_REGISTER_PATIENT_KEY_MALE`（22）/`GDDC_PAGE_REGISTER_PATIENT_KEY_FEMALE`（23）、`GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_MALE`（23）/`GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_FEMALE`（24）。三页原来的性别菜单（`GDDC_PAGE_EDIT_PATIENT_MENU_GENDER`、`GDDC_PAGE_REGISTER_PATIENT_MENU_GENDER`、原 `GDDC_PAGE_VERIFY_TREATMENT_MENU_GENDER`）与性别文本控件（`GDDC_PAGE_EDIT_PATIENT_TEXT_GENDER`、`GDDC_PAGE_REGISTER_PATIENT_TEXT_GENDER`、原 `GDDC_PAGE_VERIFY_TREATMENT_TEXT_GENDER`）**一律删除**，屏幕工程、`dcHmiRes.h`、固件均不得再引用；性别不再有任何文本输入或菜单选择路径，`NotifyMenu` 不得再承担性别回写。`GDDC_PAGE_VERIFY_TREATMENT_USER` 不设性别两键，性别只在本页合并文本中显示（见 5.7）。
- **两键互斥与选中态（强制）**：两键在屏幕工程均为瞬变按钮（强制项为 `button_style = 0`；`button_type` 以屏幕工程手动配置为准，当前三页 `.tft` 均为 `1`，项目规则禁止为对齐规格反改大彩按键类型），按下上报 `state = 1`、松开由屏幕自动上报 `state = 0`；固件在 `NotifyButton` 的 `state = 1` 分支把 `treatmentLog.gender` 置为 `MALE`/`FEMALE`，并在同一次动作内对选中键下发 `SetButtonValue(screen, 选中键, 1)`、对另一键下发 `SetButtonValue(screen, 另一键, 0)`，以"按下图形（实心圆）＝已选、弹起图形（空心圆）＝未选"表达当前选择，任一时刻最多一键按下。`gender = 0` 时两键均下发 `0`。
- **键面文字与选中图形（分工，强制）**：固件只负责用 `SetButtonValue` 表达"哪一键处于按下态"，不下发任何图形或圆点文本；键面文字（ASCII `Male`/`Female`）与选中/未选中的圆形标记由美工在屏幕工程里做成按键的按下/弹起两态图片。两态图片到位前，屏幕工程以 `font_color_down`（按下文字变色）作为临时可视提示。固件侧禁止把 `●`/`○` 等非 ASCII 符号当文本下发（《AI_RULES.md》第 1 章），但图片内容本身不在固件规格范围内。
- **进入页面按性别刷新两键（强制）**：跳转到三页之前/之后，固件按当前 `treatmentLog.gender` 刷新两键按下态——男性：男键 1、女键 0；女性：男键 0、女键 1；未选择：两键均 0。该刷新不依赖用户点击，也不允许残留上一页的按下态；`GDDC_PAGE_VERIFY_TREATMENT_USER` 不设性别两键，性别只在合并文本中显示（见 5.7）。
- **刷新时序兜底**：选中态由固件置位，若上板发现屏幕在松手/冷加载后自行清掉该按下态，必须在 `NotifyScreen` 冷加载完成分支与所在页的分段刷新函数内重发同一组 `SetButtonValue`，不得改用文本控件或菜单回显。
- **进入注册页前无条件清空（强制，2026-11-25 新增；2026-12-01 随双键改造调整）**：每次经 `listTreatmentEnterRegisterPage` 进入 `GDDC_PAGE_REGISTER_PATIENT` 时，函数在最开头先调用 `listTreatmentClearRegisterFields()`，把 `GDDC_PAGE_REGISTER_PATIENT_TEXT_NAME`（控件 2）、`GDDC_PAGE_REGISTER_PATIENT_TEXT_AGE`（控件 3）、`GDDC_PAGE_REGISTER_PATIENT_TEXT_SUMMARY_0`（控件 5）下发空串清空，并把 `GDDC_PAGE_REGISTER_PATIENT_KEY_MALE`（22）/`GDDC_PAGE_REGISTER_PATIENT_KEY_FEMALE`（23）下发 `SetButtonValue(...,0)`（原 `TEXT_GENDER`（4）已删除），再执行“先清后绘”（随后由 `dcHmiShowTreatmentCommon` 与性别两键刷新逻辑按当前 `treatmentLog` 回填，未选择则两键保持弹起），杜绝上一次录入内容残留。

### 17.5 非法输入提示

姓名、年龄、性别中**任一项缺失或不符合人类实际情况**时，禁止写入并停留在注册页，在 `GDDC_PAGE_REGISTER_PATIENT_TEXT_SUMMARY_0`（控件 5）显示：

> "Invalid input, please re-enter!"

用户重新填写至全部合法后，按 `GDDC_PAGE_REGISTER_PATIENT_KEY_OK` 才允许新建患者。

### 17.6 校验类按键瞬变（强制，2026-11-26 按瞬变口径重写；原事件驱动/定时释放口径已废止）

1. `GDDC_PAGE_REGISTER_PATIENT_KEY_OK`（控件 20）与两个核对页的 `GDDC_PAGE_VERIFY_TREATMENT_NEW_KEY_SAVE_RECORD`（控件 20）、`GDDC_PAGE_VERIFY_TREATMENT_USER_KEY_SAVE_RECORD`（控件 20）在屏幕工程中均为瞬变按钮（`button_style = 0`）：按下上报 `state = 1`，执行业务校验/落盘；松开时屏幕自动把按钮弹起并上报 `state = 0`，由 `treatmentButtonLockAllowed` 解除互锁。
2. 输入非法时，动作函数在对应提示文本框（如 `GDDC_PAGE_REGISTER_PATIENT_TEXT_SUMMARY_0`）显示英文错误并停留本页，不发任何清零帧；按钮随手指松开自动弹起，短按、长按行为一致，从机制上消除卡按下。

### 17.7 弹出层返回与字段清空（强制，2026-11-26 按瞬变口径修订）

1. 点 `GDDC_PAGE_REGISTER_PATIENT_TEXT_NAME`/`GDDC_PAGE_REGISTER_PATIENT_TEXT_AGE` 弹出系统键盘，弹出层关闭返回时屏幕重绘本页；瞬变按钮重绘后默认弹起，不再需要弹出层延迟释放（原 `treatmentPopupReleaseArm`/`treatmentPopupReleaseLoop` 已删除）。**性别两键不再有弹出层**：`GDDC_PAGE_REGISTER_PATIENT_KEY_MALE`（22）/`GDDC_PAGE_REGISTER_PATIENT_KEY_FEMALE`（23）是瞬变按钮，点一下即回写性别并置位选中态，不弹菜单、不弹键盘（2026-12-01 起，原 `GDDC_PAGE_REGISTER_PATIENT_KEY_GENDER` 弹菜单路径已废止）。
2. 字段清空仍按“预刷新 + 冷加载完成重发”保证：`listTreatmentRenderRegisterDisplay` 封装“先清空再渲染”，`listTreatmentEnterRegisterPage` 在 `SetScreenUpdateEnable(0)` 冻结后预刷新后台页，再 `SetScreen`、`SetScreenUpdateEnable(1)` 解冻；`NotifyScreen` 的 `GDDC_PAGE_REGISTER_PATIENT` 分支在冷加载完成后再次调用该渲染函数重发，可靠清空上一次输入。

---

## 十八、病历容量进度条 GDDC_PAGE_LIST_TREATMENT_PROGRESS_CAPACITY（控件 ID 50，强制规格，2026-12-02 新增）

1. 列表页病历容量只用进度条表达，**不再使用文本控件**：原 `GDDC_PAGE_LIST_TREATMENT_TEXT_CAPACITY`（控件 16，显示 `P:患者数/R:记录数`）已删除，`dcHmiRes.h` 中该宏注释保留为历史痕迹，固件不得再引用；屏幕工程与固件均不得恢复该文本控件。
2. 控件属性以屏幕工程 `vTFT_HMI/GDDC_PAGE_LIST_TREATMENT.tft` 现状为准：`type = progress`、`min_value = 0`、`max_value = 100`、`value = 0`、`enable_sliding = 0`（只读，不接受触摸拖动）、`show_text = 1`（控件内显示数值文本）、位置 x=29 / y=20 / 166×24。
3. 数值语义为**病历区块已用百分比**，0 = 全空、100 = 全满，越满数值越大；固件经 `SetProgressValue(GDDC_PAGE_LIST_TREATMENT, GDDC_PAGE_LIST_TREATMENT_PROGRESS_CAPACITY, percent)` 下发 0–100 的整数，控件按起始/终止值自行换算填充长度，固件不做浮点运算。
4. 计算公式固定为 `percent = (CONFIG_EPROM_TREATMENT_SIZE - treatmentGetFreeBytes()) * 100 / CONFIG_EPROM_TREATMENT_SIZE`：
   - `CONFIG_EPROM_TREATMENT_SIZE` 为病历区块总字节数（G5 板为浮动值，占满 EPROM 剩余空间）；
   - `treatmentGetFreeBytes()` 返回患者表与记录表之间的剩余空闲字节（`FreeBytesPR`），已用字节 = 区块总字节 − 空闲字节；
   - 整数除法向下取整；空闲字节 ≥ 总字节时按 0 处理，结果超过 100 时强制钳到 100（防御性，不允许越界填充）。
5. 刷新时机：随 `refreshListTreatmentDisplay()` 统一刷新，即进入列表页、翻页、搜索、新建患者/记录、删除患者/记录、U 盘导入返回等所有重渲染路径都会同步更新；数值为全局口径，**不受搜索过滤与窗口位置影响**。
6. 患者数/记录数的文本展示不作保留：需要看具体数量时走 `GDDC_PAGE_OPERATOR_USB`（控件 1，`Existing patients: X, total treatment records: Y`，见 4.0 第 2 条），列表页只保留容量直观表达。

---

## 附录 A：变更日志与历史核对记录

> 本附录只记录“某时点的屏幕工程/数据状态”与每次规格变更，不承载强制规则；正文各节只保留不随时间变化的规则。下列状态为对应日期的核对快照，最新状态以实际屏幕工程与代码为准。

1. **2026-11-20**：USB 确认页在屏幕工程 `vTFT_HMI/dwLaser.tftprj` 中建立——导出确认页 `GDDC_PAGE_OPERATOR_USB_SAVE.tft`（页面 20）仅控件 1/2；导入确认页 `GDDC_PAGE_OPERATOR_USB_LOAD.tft`（页面 21）建控件 1/2/3，固件只用 1/2，控件 3 下发空串、控件 4 未建立不写入。
2. **2026-11-21**：删除患者确认页 14 在 `GDDC_PAGE_DELETE_TREATMENT.tft` 中建立（按钮 1–2、文本 3–6），与 `dcHmiRes.h` 宏值一致；同日核对 USB 三页（19/20/21）共 7 个按键均为 `button_type = 1`。
3. **2026-11-22**：
   - 导出确认页文案删去 `The archives on the device will be cleared.`，`TEXT_SUMMARY_1` 只保留“U 盘原有备份将被替换”，与第八节“导出不清空”口径一致；
   - 宏名拼写更正：`..._KEY_CANCLE` → `..._KEY_CANCEL`、`..._RECODE` → `..._RECORD`（控件数字 ID 不变，.tft 内部 name 保留旧拼写、不影响通信）；
   - 第十二节、13.4、第十四节的弹起细节收敛为统一引用第十六节，不再各自维护；
   - 排序措辞改为“姓名 → 原始存储索引”的全序键（原始索引为最终 tie-break），不再称堆排序为稳定排序；
   - 正文各时点快照移入本附录，强制规格只保留规则。
   - 页面 13 建立进入/重进“按键未按下”基线：`refreshListTreatmentDisplay` 对全部 20 个按钮（20–29、31–40）显式清零，取消 `SELECT_PATIENT` 按钮 down 态高亮（见 16.6）。
   - 新增第十七节：新建患者注册页（18）规格，固化两个入口（核对页 22 的 SAVE_RECORD、列表页 13 的 CREATE_NEW）、CANCEL 返回上一页、OK 仅建患者、ID 自动补最小空缺（无空缺取最大 ID+1）、姓名超长截断、年龄/性别校验与非法输入 SUMMARY_0 提示。固件已对齐（最小空缺 ID 位图分配、仅建患者路径、SUMMARY_0 英文提示、核对页 22/放弃页 23 接线与激光停光自动弹页），并通过 AC5 Rebuild：0 Error、2 Warning（usbh_cdc.c 固定基线），hex 正常生成（Code=238156，ZI=121204）。
4. **2026-11-22（全工程合规审计）**：按 AI_RULES.md 两条至高规格与本规格全面核对——显示文本无 ASCII 违背、控件类型与驱动接口零跨类误用、无 CANCLE/RECODE 残留、自编源码全部 UTF-8、停止维护工程零改动、EPROM 块保护关闭与固件 CRC 变化清空均符合。同步修正 16.1 表与 16.5 的过时页面编号（核对页 22、放弃页 23，READY 顺延 24）及"未启用"表述，与当前 dcHmiRes.h 及固件实现一致。
5. **2026-11-22（历史旧命名修复）**：按 AI_RULES.md 至高规格 2，将 `dcHmiRes.h` 全部历史控件类型词统一为合规名——`BUTTON`→`KEY`、`TEXTDISPLAY`→`TEXT`，并同步页面改名（删除确认页 `GDDC_PAGE_DELETE_TREATMENT_CONFIRM`→`GDDC_PAGE_DELETE_TREATMENT`，USB 确认页去掉 `_CONFIRM`）。自编代码共 780 处控件引用 + 11 处页面引用整词替换，禁止新旧并存；控件数字 ID、对外函数签名均不变。AC5 Rebuild：0 Error、2 Warning（usbh_cdc.c 固定基线），hex 正常生成，Code/ZI 与改前完全一致（Code=238156，ZI=121204），证明纯改名、零行为变化。`R_` 前缀的 PLC 内部继电器/标志资源（如 `R_RENAME_TEXTDISPLAY_READ_DONE`）不属 HMI 控件命名空间，保持原样。
6. **2026-11-22（修复 USB 导入失败 #86）**：导出 CSV 数据行以 `AR ` 前缀开头（第十五节），但导入第二遍写入与 `treatmentLogVerifyUdisk` 的行首过滤只放行数字开头行、误跳过全部 `AR ` 行，导致预检计数正确却零写入、回读核对失败，统一提示 `USB backup import failed!`。将两处过滤改为与第一遍预检一致（同时接受 `AR ` 与数字开头），字段校验逻辑不变。主机端按完整字段规则复算 1875 行全部通过，区块容量 2019 条足以容纳。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），hex 正常生成（Code=238172，较改前 +16，ZI=121204 不变）。无硬件，仅完成编译级与数据级验证，导入实际写 FRAM 与回读结果待上板确认。
7. **2026-11-23（修复确认页 20/21 按键状态 #87/#88）**：进入确认页时未显式清零自锁键，屏幕保留运行态导致进入即 OK/CANCEL 同时显示按下；OK 确认后仅靠 `SetControlEnable` 禁用 CANCEL，未显式弹起、视觉与状态基线不完整。修复：`enterOperatorUsbConfirmPage` 在 `SetScreen` 前对 OK/CANCEL 先 `SetButtonValue(...,0)` 再恢复触摸使能；`listTreatmentUsbConfirm` 状态 7 时对 CANCEL 先 `SetButtonValue(...,0)` 再 `SetControlEnable(...,0)`。功能上状态 7 本就由互锁门 + USB 触摸门屏蔽一切操作，CANCEL 不可能真正取消，本次补齐显式基线与锁定。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），hex 正常生成（Code=238196，较改前 +24，ZI=121204 不变）。无硬件，按下态视觉与禁用灰化效果待上板确认。
8. **2026-11-23（修复导入后列表页未刷新 #89）**：导入整体替换 EPROM 后，RAM 中的 `filteredCount`/`sortedIndex`/`ramKeys` 仍为导入前旧值；从 USB 操作页 CANCEL 返回列表页（`listTreatmentOperatorUsbBack`）只调 `refreshListTreatmentDisplay` 重渲染、未重建过滤，导入前若为 0 条则 `filteredCount=0`，整页渲染空白，须关闭重进才正常。修复：该返回路径在渲染前先 `listTreatmentRebuildFilter()`（按当前 `findText` 重建，保留搜索与窗口）。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），hex 正常生成（Code=238200，较改前 +4，ZI=121204 不变）。无硬件，返回即显示姓名/记录数的实际效果待上板确认。
9. **2026-11-23（修复取消载入后 LOAD 键卡按下 #90）**：点 LOAD_UDISK 进确认页后再 CANCEL 返回操作页，进入确认页前对 LOAD 下发的释放帧在切页前已发，但屏幕对自锁键运行态保留不可靠，LOAD 键停在按下态。修复：`listTreatmentUsbCancel`（导出/导入确认页通用）在 `SetScreen(19)` 前调用 `refreshOperatorUsbDisplay()`，重建 19 页 SAVE/LOAD/CANCEL 全部未按下基线并清空 `SUMMARY_USB`，同时删去原来单独的 `SetTextValue` 空串。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），hex 正常生成（Code=238196，ZI=121204 不变）。无硬件，LOAD 键实际弹起效果待上板确认。
10. **2026-11-23（补强历史记录页 15 软件规格 #91）**：按现场梳理固化本页全量行为——入口为列表页 `KEY_EDIT_RECORD_0–4`（明确 `KEY_SELECT_PATIENT_0–4` 只回待机、不进本页）；`TEXT_NAME` 显示“姓名 - AR 编号”，`TEXT_TIEM_ENERGY_0–4` 按“记录时间 - 能量 J - 发射时间 MM:SS - 功率 W - 波长”五字段、`TEXT_SCHEME_WIDTH_0–4` 按 CW/Pulse（含正/负脉宽）显示；DELETE 走删除确认页、PAGE_UP/DOWN 翻页、`TEXT_PAGE` 显示 `PAGE 当前/总页`、CLOSE 返回列表页、EDIT_PATIENT 进编辑页 17；删除后不足 5 条时空槽两文本清空、对应 DELETE 隐藏并禁用（新增第 4 条具体口径）。经核对当前固件 `refreshListRecordDisplay()` 已实现上述全部行为，本次为文档对齐、无代码改动，显示仍为英文 ASCII。
11. **2026-11-23（确认入口更正并明确编辑页命名 #91）**：现场更正本页入口为列表页 `KEY_EDIT_RECORD_0–4`（与固件一致，此前口述的 SELECT_PATIENT 作废）；同时明确“EDIT_TREATMENT 页面”即页面 17——页面 ID 宏为 `GDDC_PAGE_EDIT_PATIENT`，其控件前缀为 `GDDC_PAGE_EDIT_TREATMENT_*`，已在 13.5 加注。本次仍为文档对齐、无代码改动，无需重新编译。
12. **2026-11-23（修复记录页进入空白与按键不弹起 #92）**：现场反馈进入页面 15 无任何显示、按键进入非弹起态且操作后不弹起。根因：本页是 11 个病历页中唯一进入函数不重置按键、不渲染、只靠屏幕冷加载回传（`NotifyScreen`）的页面，而本工程 `DeviceScreenNotify=0` 使该回传不可靠，故空白且按键残留；另翻页函数只改 `recordTop` 不重渲染，CLOSE/EDIT_PATIENT/DELETE 均“先切页再发释放帧”，设备切走后可能忽略。修复：①`listTreatmentRecordEnter` 在 `SetScreen` 前对控件 20–28 统一清零并调 `refreshListRecordDisplay()` 渲染；②翻页窗口移动后在函数内重渲染；③上述按键在 notify 改为“先释放再切页/动作”。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），hex 正常生成（Code=238236，较改前 +40，ZI=121204 不变）。无硬件，显示与实际弹起效果待上板确认。
13. **2026-11-23（诊断记录时间全显 `---- --:--` #93）**：现场反馈所有记录时间段均为横线。经核对显示逻辑（`log.rtcYear >= 2000` 才显示时间，否则 `----`）与 record↔log 换算（落盘减 2000、回读加 2000，0 为“无时间”哨兵）均正确，结论为数据本身无 RTC：AUTOFILL 的 `demoBuildRecord` 从不写 `rtcYear`、导入 CSV 的 RTC 列为空；真实治疗记录由停光时 `RtcGetDateTime` 盖章，RTC 正确校时即可显示。本次为诊断与文档补充、无代码改动，无需重新编译。已在 13.2.2 注明数据来源口径与 2000 年哨兵边界。
14. **2026-11-23（AUTOFILL 演示记录随机附合规时间 #94）**：承接 #93，所有者拍板 AUTOFILL 演示记录需带随机合规 RTC。改动均在 `treatment.c`：新增局部宏 `DEMO_RTC_YEAR_MIN/MAX`（2001–2099）、`demoDaysInMonth`（含闰年 2 月，规则同 `RtcCheckDate`）与 `demoStampRandomRtc`（复用 `demoRandRange` 生成年/月/日/时/分/秒，日期与月/闰年匹配），并在 `demoBuildRecord` 末尾调用。年份下限刻意避开 2000，使落盘值为 1–99 永不为 0，规避“无时间”哨兵冲突、保证回读显时间。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），hex 正常生成（Code=238404，较 #92 +168，RO-data=18592 +12，ZI=121204 不变）。主机按同规则模拟 10 万条记录交叉校验零非法、片上年份不含 0。无硬件，页面 15 实际时间显示待上板确认。
15. **2026-11-23（选中患者激光后核对页自动归属 #96）**：新增规则固化“选中患者 → 激光停光 → 核对页自动归属其名下”。改动均在 `dcHmiApp.c`：新增 `listTreatmentPrefillSelectedPatient`（已选患者仍存在则把 id/name/age/gender 填入 `treatmentLog`，未选或被删返回 0 走新患者兜底），`listTreatmentVerifyAfterLaser` 不再无条件置 id=0、改为调用该 helper 自动预填；`listTreatmentRefreshVerifyDisplay` 的 ID 控件对已选患者显真实 ID（id=0 才显建议 ID）。SAVE_RECORD 时 id 非 0 直接 `treatmentEpromAddToPatient` 归属、不新建患者。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），hex 正常生成（Code=238488，较 #94 +84，ZI=121204 不变）。已在第五节新增 5.5。无硬件，核对页自动归属与各控件显示待上板确认。
16. **2026-11-23（修复边界翻页键卡按下 #97）**：现场确认卡按下仅出现在“首/末页继续按 PAGE_UP/PAGE_DOWN”。代码级核对释放帧本就每次下发，根因为时序竞争：正常翻页功能函数先经 `refreshListRecordDisplay()` 下发约 27 帧阻塞 UART（数十毫秒），清零帧天然落在屏幕触摸置 1 提交之后；边界空操作零帧，清零帧与触摸置 1 紧邻竞争，按键视觉停在按下态。修复集中在 `treatmentReleaseButton`：新增常量 `BTN_RELEASE_SETTLE_MS`（30 ms，参考值-非实测验收线），下发清零前先 `softDelayMs` 等待 settle，再 `SetButtonValue(...,0)` 并解锁，对 11 页全部自锁键统一生效（含页面 13 同构翻页键）；HMI 接收为中断入队，忙等不丢帧，调用点均在主循环、单次忙等最坏 30 ms。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），hex 正常生成（Code=238496，较 #96 +8，ZI=121204 不变）。已新增 16.7。无硬件，边界实际弹起与 30 ms 是否足够待上板确认。
17. **2026-11-23（边界 settle 未彻底解决，改确定性边界禁用 #97 收口）**：现场反馈第 16 条的 30 ms settle 仍未彻底消除边界卡按下。结论：该自锁竞争无法靠清零帧时序可靠解决，遂撤回 settle（删除 `BTN_RELEASE_SETTLE_MS`，`treatmentReleaseButton` 恢复直接 `SetButtonValue(0)`+解锁），改为在 `refreshListRecordDisplay()` 末尾按钳制后 `recordTop`/`maxTop` 确定性管理两键使能——首页（`recordTop=0`）禁用 PAGE_UP、末页（`recordTop=maxTop`）禁用 PAGE_DOWN，禁用键不响应触摸、不发 state=1、不进自锁态，从源头无法按下；进入/翻页/冷加载四条重渲染路径均经同一刷新重算，离开边界自动恢复，0 条或不足 1 页时两键均禁用。有效移动到末页的那一次按下仍由 notify 显式清零。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），hex 正常生成（Code=238540，较 #96 +52，ZI=121204 不变）。16.7 已重写为边界禁用。无硬件，禁用灰化与边界实际效果待上板确认。
18. **2026-11-23（翻页瞬间快速连按去抖 #98）**：现场反馈在翻页动作瞬间快速连按 PAGE_UP/PAGE_DOWN 仍可能出现按键状态错误或一次连按翻多页。第二次触摸在第一次阻塞刷新期间已落屏、其 state=1 进入接收队列，物理置 1 与主机清零交错。新增 `listTreatmentRecordPageKey(dir)` 作为两键统一入口（声明入 dcHmiApp.h），以 `HAL_GetTick` 维护 `s_recordPageLastTick`：距上次有效翻页小于 `RECORD_PAGE_DEBOUNCE_MS`（250 ms，参考值）的连按不移动窗口，先 `softDelayMs(RECORD_PAGE_TAP_SETTLE_MS)`（40 ms，参考值）等触摸提交，再由 notify 的 `treatmentReleaseButton` 权威清零；超时窗口外才记为新的有效翻页。去抖只决定是否翻页，释放/解锁仍统一在 notify，被吞掉的连按也有显式释放；仅新增一个 uint32 时间戳。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），hex 正常生成（Code=238592，较 #97 +52，RW-data=1568 +4，ZI=121204 不变）。已新增 16.8。无硬件，去抖手感与连按状态待上板确认。
19. **2026-11-23（去抖仍未彻底，改动作期禁用+完成后清零恢复 #98 收口）**：现场反馈第 18 条的去抖/settle 仍可能在快速连按时出错。结论：概率性时序不可靠，改为确定性地在动作期间关闭触摸。重构：新增 `listTreatmentRecordUpdatePageKeys()` 单点管理两键使能（首页禁 PAGE_UP、末页禁 PAGE_DOWN、0 条全禁），`refreshListRecordDisplay()` 只渲染文本、不再碰使能；`listTreatmentRecordPageKey(dir)` 改为三步——①动作开始立即对两键 `SetControlEnable(0)` 关闭触摸窗口；②250 ms 冷却仅兜底已入队重复帧，窗口外才翻页；③完成后先 `SetButtonValue(0)` 清按下视觉再 `UpdatePageKeys` 恢复使能。进入/动作完成/冷加载三路径均调用 UpdatePageKeys，互锁解除仍由 notify 的 `treatmentReleaseButton` 幂等兜底；删除上一版 `RECORD_PAGE_TAP_SETTLE_MS` 与软延时。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），hex 正常生成（Code=238648，较第 18 条 +56，RW=1568、ZI=121204 不变）。16.8 已重写。无硬件，动作期禁用灰化与连按实际效果待上板确认。
20. **2026-11-23（页面 13 翻页键同款确定性方案 #99）**：现场确认页面 15 方案“快速按下状态异常、边界继续按下状态不对均已解决”，要求把同款方案应用到页面 13 的 PAGE_UP（36）/PAGE_DOWN（37）。改动均在页面 13 符号体系：新增 `listTreatmentUpdatePageKeys()` 单点管理使能（首页禁 PAGE_UP、末页禁 PAGE_DOWN、0 条/不足 1 页全禁），在 `refreshListTreatmentDisplay()` 末尾统一调用，进入/过滤重建/翻页/USB 返回等所有经 refresh 路径建立一致基线；新增 `listTreatmentPageKey(dir)` 统一入口（声明入 dcHmiApp.h），三步——①动作开始立即对两键 `SetControlEnable(0)`；②以 `HAL_GetTick` 维护 `s_listPageLastTick`，`LIST_PAGE_DEBOUNCE_MS`（250 ms，参考值）冷却仅兜底已入队重复帧，窗口外才 `listTreatmentMoveUp/MoveDown`；③完成后先 `SetButtonValue(0)` 清视觉再 `UpdatePageKeys` 恢复。notify 两 case 改走该入口，`treatmentReleaseButton` 仍幂等兜底解锁；保留 refresh 原 20 键清零基线，冷加载工程模式分支不改动。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），hex 正常生成（Code=238804，较第 19 条 +156，RW=1576、ZI=121200）。已新增 16.9。无硬件，灰化/边界/翻页手感待上板确认。
21. **2026-11-23（页面 13 使能架构对齐页面 15，修 PAGE_DOWN 卡按下 #100）**：上板反馈 PAGE_UP 快速按下很少出错，但 PAGE_DOWN 仍容易定在按下态、再按一次恢复。代码级根因：第 20 条在 `refreshListTreatmentDisplay()` 末尾调用 `UpdatePageKeys`，使动作尚未完全结束就提前重新使能、禁用窗口出现缺口；叠加页面 13 每次刷新全表扫描记录数（动作较长，尾部手指仍在触摸），屏幕在清零帧后因持续接触重新锁存且不再发通知，固件与屏幕状态脱节。修复：refresh 改为只渲染、不碰使能（与页面 15 `refreshListRecordDisplay` 同构），保留 20 键清零基线；`listTreatmentUpdatePageKeys()` 改为在进入页、查找过滤、wrapper 动作完成、以及各 `SetScreen(13)` 返回路径（USB 返回/新建确认与取消/注册核对返回/删除患者确认与取消/记录页关闭/删除记录共 10 处）切屏前显式调用，禁用窗口保持到 wrapper 末尾“先清零、后使能”。MoveUp/Down 内的 refresh 不再提前使能，由 wrapper 统一恢复。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），hex 正常生成（Code=238832，较第 20 条 +28，RW=1576、ZI=121200 不变）。16.9 已重写。无硬件，灰化/手感与长动作是否仍复现待上板确认；若仍复现，下一步缩短 refresh 全表扫描耗时。
22. **2026-11-23（非阻塞延迟释放，不再与活动触摸竞争 #101）**：第 21 条上板仍卡按下，且 UP 也开始卡、按 UP 能让卡住的 DOWN 弹起。据此确定根因：自锁键在手指仍触摸时活动触摸压过主机写 0、固件又无手指抬起事件，长动作（全表扫描）使尾部清零必败。改为非阻塞延迟释放状态机：`listTreatmentPageKey` 保留“动作开始禁用两键 + 250 ms 去抖决定是否翻页”，但删除尾部立即清零/使能，改为置 `s_listPageReleasePending`、记录 `s_listPageReleaseTick` 与源控件 `s_listPageControl`，按键保持禁用；新增 `listTreatmentPageLoop()` 挂入 dcHmiLoop，最后一次按下后经 `LIST_PAGE_RELEASE_DELAY_MS`（200 ms，参考值）手指确定抬起、两键仍禁用且无活动触摸，才两键清零 → `UpdatePageKeys` 恢复使能 → `treatmentBtnLockRelease` 解锁；连按每次刷新计时。notify 两 case 移除立即 `treatmentReleaseButton`，互锁延迟到释放点解除，窗口保证必触发。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），hex 正常生成（Code=238916，较第 21 条 +84，RW=1584 +8、ZI=121200 不变）。16.9 已重写。代价：约 200 ms 灰化延迟、约 4 页/秒。无硬件，手感与极端长按（>200 ms）待上板确认；若仍失败，转屏幕“瞬变”按钮根治。
23. **2026-11-24（翻页跟手提速：连续批量读 + 定时器对齐 #102）**：上板确认卡按下已消除，但翻页明显变慢不跟手。两个独立根因：① refresh 第二步对最多 2019 条记录逐条发独立 SPI 事务读 2 字节 id，每事务命令/地址开销累积约百 ms；② 去抖 250 ms 比释放 200 ms 还长，成为实际速率瓶颈（约 2.4–4 页/秒）。数据层新增 `treatmentRecordReadRows(startIndex,buf,bufBytes)`：记录高端向下，从本批最低地址（最大索引）单事务地址自增连续读若干 28 字节行，数据按索引递减序返回；refresh 新增块缓冲 `listRecordChunk`（8 行，224 B），分块批量读并提取每行首字段 `patientId` 计数，记录扫描由约百 ms 降到约 20–30 ms。定时器对齐缩短：`LIST_PAGE_DEBOUNCE_MS` 250→150、`LIST_PAGE_RELEASE_DELAY_MS` 200→150，去抖不再双重限速，翻页上限约 6.7 页/秒且页面内容更快响应。保留 `treatmentRecordGetPatientIdByIndex`（记录页窗口仍在用）。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），hex 正常生成（Code=239064，较第 22 条 +148，RW=1588 +4、ZI=121428 +228）。16.9 已更新。无硬件，150 ms 灰化手感与慢按/长接触（>150 ms）待上板确认；若仍有极端 case，转屏幕“瞬变”按钮（方法 A）实现零额外延迟。
24. **2026-11-24（记录页 DELETE 键禁用优先 + 返回清零，修删不掉/卡按下 #103）**：现场反馈页面 15 的 `KEY_DELETE_0–4`（20–24）删不掉记录且按键始终保持按下态。代码级根因与翻页键同源：DELETE 为自锁键，旧 notify 在手指仍触摸时先 `treatmentReleaseButton` 写 0，必被活动触摸压过而卡按下；且确认页返回/冷加载（`NotifyScreen(15)`）此前只枚举渲染、不清按钮值，残留按下态无法恢复。新增统一入口 `listTreatmentRecordDeleteKey(slot)`（声明入 dcHmiApp.h）：先校验槽位/`recordTop+slot<recordCount`（非法仅复位互锁返回），清掉残留 `deleteRecordGlobalIndex`，再①对 5 个 DELETE 键 `SetControlEnable(0)` 关闭触摸窗口；②调 `listTreatmentRecordDeleteStart(slot)` 置索引/文案并 `SetScreen(16)`；③`treatmentBtnLockReset()` 解除本页互锁（确认页重新武装）。`NotifyScreen(15)` 枚举前先对 20–28 全部 `SetButtonValue(0)` 清残留，随后 refresh 按 occupied 重使能 DELETE、`UpdatePageKeys` 恢复翻页键；只禁用 DELETE 20–24，不碰 CLOSE(27)/EDIT_PATIENT(28)，确认页与数据层删除/压缩逻辑不变。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），hex 正常生成（Code=239172，较第 23 条 +108，RW=1588、ZI=121428 不变）。已新增 16.10。无硬件，禁用灰化/确认页切换/返回弹起与记录是否删除待上板确认。
25. **2026-11-24（确认页返回改切页前清理，修 CANCEL 进入即按下/DELETE 锁定/文本不回缩 #105）**：上板复现三个问题——①进确认页 16 后 CANCEL 键显示按下态；②点 OK 删除返回记录页后 DELETE_0–4 仍按下、其余 DELETE 键被锁定无法按；③TIME_ENERGY/SCHEME_WIDTH 文本未向上回缩。代码级根因：本工程 `DeviceScreenNotify=0`，切页后的 `NotifyScreen(15)` 回传不可靠，而旧的 Confirm/Cancel 把清零/重渲染/使能恢复全寄托在该回调，回调不触发则 DELETE 键保持禁用（锁定）、画面不重渲染。修复：①`DeleteStart` 切页前对确认页 OK/CANCEL 下发 `SetButtonValue(0)` 建立未按下基线；②`listTreatmentDeleteRecordConfirm/Cancel` 在 `SetScreen(15)` 之前（确认页仍为当前页）依次对 20–28 清零 → `refreshListRecordDisplay()` 重渲染（剩余记录上移回缩、空槽文本隐藏、DELETE 按 occupied 隐藏禁用/使能）→ `listTreatmentRecordUpdatePageKeys()` 恢复翻页键；`NotifyScreen(15)` 保留为兜底、不再作主路径。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），hex 正常生成（Code=239580，较第 24 条 +408，RW=1588、ZI=121428 不变）。16.10 与第十四节已重写。无硬件，确认页进入基线、返回弹起/锁定解除与文本回缩待上板确认。
26. **2026-11-24（读写期间确认页 OK 一并物理禁用，修重复按仍发 state=1 #107）**：现场确认 LOAD 页 `KEY_OK` 功能正常（读 CSV、回读核对、返回操作页均正常），但读取过程中继续按该键仍会持续发出按下通知，与预期不符。根因：第 25 条只在确认时对 CANCEL 做了 `SetControlEnable(0)`，OK 仅靠状态7软件门被动拒绝——固件不执行动作，但屏幕控件未禁用、触摸仍会产生通知帧。修复：`listTreatmentUsbConfirm` 状态 7 时在 CANCEL 之外，对 OK 也下发 `SetControlEnable(...,0)`，读写期间两键触摸均不产生任何通知；`listTreatmentUsbLoop` 完成路径在 `treatmentReleaseButton(OK)` 弹起解锁后，对 OK/CANCEL 两键 `SetControlEnable(...,1)` 恢复使能，再 `SetScreen` 回操作页（中止路径本就恢复两键使能）。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），hex 正常生成（Code=239612，较第 25 条 +32，RW=1588、ZI=121428 不变）。4.3、4.4 与第十三节第 5 条已更新。无硬件，禁用灰化、读取期间按下无通知与返回后使能恢复待上板确认。
27. **2026-11-24（全局性别编码男=1女=2、菜单男性在前、进入页面自动刷新性别文本 #108）**：用户拍板全局性别逻辑编码——男性 `MALE=1`、女性 `FEMALE=2`（与 treatment.h 既有 `GENDER_ENUM` 一致，`gender=0` 表示未选择），并要求 HMI 菜单与程序选项男性排在女性前面。改动：①三个屏幕工程（17 EDIT_PATIENT、18 REGISTER_PATIENT、22 VERIFY_TREATMENT）`MENU_GENDER` 的 options 由 `FeMale;Male;` 改为 `Male;Female;`，菜单索引 `0=男(MALE)`、`1=女(FEMALE)`；②菜单索引↔逻辑编码映射随翻转同步——`dcHmiShowTreatmentCommon` 改 `(gender==MALE)?0:1`，`NotifyMenu` 两处改 `(item==0)?MALE:FEMALE`，核对页 `listTreatmentRefreshVerifyDisplay` 性别段重排（MALE→索引0/"Male"，FEMALE→索引1/"Female"）并把女性文本由旧拼写 `FeMale` 统一为 `Female`；③进入页面自动刷新 `TEXT_GENDER`：`listTreatmentEnterRegisterPage` 切页前按性别下发 `Male`/`Female`/空串，编辑页 `listTreatmentRecordEditPatient` 补同口径刷新（公共函数只更新菜单不更新文本），核对页在显示函数内一并处理。CSV 导入按字符串 `Male`/`Female` 解析、与菜单索引无关，不受影响。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线，自编代码零警告），hex 正常生成（Code=239752，较第 26 条 +140，RO=18592、RW=1588、ZI=121428 均不变）。17.4 与核对页条目已重写。无硬件，菜单顺序、进入自动刷新与三页性别文本待上板确认；.tft 菜单顺序需在 VisualTFT 重新编译并烧录屏幕后才生效，未烧录前上板会与固件映射不一致。
28. **2026-11-24（双重规格全面审计：字段偏移改 offsetof，修数据偏移隐患 #109–112）**：按至高规格（ASCII/控件命名）与病历软件规格双重要求对存储链路做全面审计。用 armcc 编译期负数组断言实测结构布局：`patientRecord_t` sizeof=24（id=0/age=2/gender=3/name=4），`treatmentRecord_t` sizeof=28（patientId=0/recSeq=2/laserPower=4/waveProto=6/magic=7/releaseEnergy=8/releaseTime=12/rtcYear=16/modeScheme=22/reserved1=23/posWidth=24/negWidth=26），自然对齐、无实际错位；地址几何、split/join、CSV 13 列映射、HMI 类型化解析、SPI 24 位地址均正确。发现并修复两类问题：①treatment.h 顶部注释把记录行误写为 24 字节，更正为 28；②全部字节级局部写入的硬编码偏移（记录 magic 的 `+7` 共 7 处、患者正文的 `+2` 共 5 处）改为新增宏 `REC_MAGIC_OFFSET=offsetof(treatmentRecord_t,magic)`、`PAT_BODY_OFFSET=offsetof(patientRecord_t,age)`，正文长度同步用 `PAT_BYTES-PAT_BODY_OFFSET`；位图取整 `(n+7)/8` 为数学运算保留。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线，自编代码零警告），hex 正常生成（Code=239756，较第 27 条 +4，RO=18592、RW=1588、ZI=121428 均不变），证明纯编译期替换、零运行时行为变化。第九节新增第 8 条固化 offsetof 规则。无硬件，偏移自动跟随与实际读写位置待上板确认。
29. **2026-11-24（修复两阶段提交判断常量笔误，AUTOFILL/USB 载入误报 IO #113–114）**：上板 AUTOFILL 与 U 盘载入均失败，屏幕报 `DEMO FILL ERR:2`（`TREATMENT_DEMO_ERR_IO`）。根因不是偏移量（`REC_MAGIC_OFFSET`/`PAT_BODY_OFFSET` 实测仍为 7/2），而是第 28 条把硬编码 `+7` 替换为 `REC_MAGIC_OFFSET` 时，两处 COMMIT 点的错误判断常量被一并误改：`treatmentRecordAdd` 与 `RecordReplaceAt` 中写成了 `if(RowWrite(...) != TREATMENT_EPROM_ERR_IO)`，正确应为 `!= TREATMENT_EPROM_OK`。`RowWrite` 成功返回 `TREATMENT_EPROM_OK=0`，使 `0 != ERR_IO(4)` 恒为真，COMMIT 写入即使成功也立即返回 `TREATMENT_EPROM_ERR_IO`；两条路径（AUTOFILL 经 `treatmentEpromAdd`、USB 载入经 `treatmentEpromWriteAt` 追加路径）都汇聚到 `treatmentRecordAdd`，故首个 COMMIT 点必败。修复：两处判断常量改回 `TREATMENT_EPROM_OK`，并全量核对 12 处 `if(RowWrite...)` 均为 `!= TREATMENT_EPROM_OK`，无其他同类笔误。验证盲区教训：第 28 条的“反汇编/段表等价”比较的两个版本（hard/off）都基于同一含笔误的工作区文件构造、仅改偏移表达，保留了共有的判断常量错误，故只能证明偏移表达等价、无法证明判断逻辑正确——基线本身带 bug 时等价性证明不成立；改判断类语句时必须逐字核对返回值语义（成功判 `OK`，不是判 `ERR_IO`）。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），hex 正常生成（Code=239752，较第 28 条 −4，RO=18592、RW=1588、ZI=121428 均不变）。无硬件，AUTOFILL 填满与 U 盘载入实际写入待上板确认。
30. **2026-11-25（病历保存口径改为 ready 会话级累计 #124）**：用户澄清病历记录单位不是单次脚踏发射周期，而是一次 ready 会话——进入 ready 后只要有过激光发射，退出 ready 回待机时才弹一次核对页 22，保存整个 ready 期间累计的发射时间/能量（多次踩脚踏累加为一条记录）。改动均在 `dcHmiApp.c`：①删除每次脚踏弹起（发射→等待触发）即抓快照并弹页的 `listTreatmentStepWatch`（连同其 dcHmiLoop 调用与 `driveStep` 字段），新增 `listTreatmentExitReadyVerify()`——在正常点 READY 键退出（`R_STANDBY_KEY_STNADBY_UP`）时调 `listTreatmentPendingCapture()` 用整个 ready 累计值抓一次快照，确有发射（`EM_LASER_TRIG_TIME > 0`）才调 `listTreatmentVerifyAfterLaser()` 弹一次核对页并返回 1，无发射返回 0 直接回待机；②等待触发态与发射态两个退出点在 `returnStandbyDisplay` 前接入该判定，弹页即 return 不回待机；急停/故障/READY_ERROR 异常路径不弹页。发射计数本就只在进入 ready 时清零、ready 内持续累加，故累计口径天然满足，数据层零改动。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线，自编零警告），hex 正常生成（Code=241344，较仿真脚踏版 +4，RO=18660、RW=1612、ZI=121424）。无硬件，多次踩脚踏累计、退出才弹一次、无发射不弹等待上板确认。
31. **2026-11-25（补核对页 22 控件清单与 SELECT_TREATMENT 规格 #125）**：核查页面 22 两个行为并补齐规格缺失。代码级结论：①SAVE_RECORD 对已有患者（`id != 0`）经 `treatmentEpromAddToPatient` 只追加 28 字节治疗记录、患者主表 24 字节不变；对新患者（`id == 0`）跳注册页 18，注册确认时 `treatmentPatientCreate` 建患者 + `treatmentEpromAddToPatient` 一并落治疗记录。页面 22 的 `TEXT_NAME`/`TEXT_AGE` 为纯显示、无文本输入回调，本页不录入姓名/年龄，新患者信息统一在注册页填；`MENU_GENDER` 可改但已有患者路径不回写患者主表。②SELECT_TREATMENT（控件 32）经 `listTreatmentVerifySelect` 置 `verifySelectMode = 1` 进列表页 13，选中患者填入 `treatmentLog` 回核对页 22（不回待机），CLOSE 走 `listTreatmentVerifySelectCancel` 取消回核对页，再 SAVE_RECORD 即把治疗记录追加到选中患者、其历史记录页 15 可见；功能完整闭环。本次为文档对齐、零代码改动：新增 5.6 节（页面 22 完整控件表、本页可编辑边界、SAVE 两路径落盘时序、SELECT_TREATMENT 完整流程与强制约束）。无代码改动，无需重新编译。
32. **2026-11-25（核对页 22 改为本页直接录入患者信息，废弃跳注册页 #126）**：用户拍板新流程——患者姓名、年龄、性别在核对页 `GDDC_PAGE_VERIFY_TREATMENT`（22）本页直接输入，点 SAVE_RECORD 不再跳注册页 18。本次为规格固化、零代码改动：①重写 5.6 节——`TEXT_NAME`/`TEXT_AGE`（控件 2/3）对新患者改为可键盘输入（关联屏幕系统键盘，经 `NotifyText` 回写 `treatmentLog`，复用 17/18 页同名控件逻辑），`MENU_GENDER` 本页选择；SAVE_RECORD 对新患者先在本页校验（姓名非空、性别、年龄 1–150），通过则 `treatmentPatientCreate` 建患者 + `treatmentEpromAddToPatient` 落治疗记录、不切页，失败在本页提示、就地修改；已有患者仍只读、只追加记录。②同步修订 5.5 第 5 条新患者口径；17.1 移除“核对页 SAVE_RECORD 进注册页”入口，注册页 18 仅保留列表页 `CREATE_NEW` 手动新建，17.2 CANCEL 改为回列表页。驱动层已具备 `NotifyText` 文本输入回调与 `ShowKeyboard` 系统键盘，本页录入可行；后续代码落地需同步改 VisualTFT 屏幕工程（NAME/AGE 控件可输入）与固件 `NotifyText` 分支。无代码改动，无需重新编译。
33. **2026-11-25（细化页面 22 控件职责，性别改 TEXT_GENDER 文本框输入 #127）**：用户逐控件明确页面 22 规格，本次为文档固化、零代码改动。控件口径：①`TEXT_ID`（1）只读，显示插空（最小空缺）患者 ID；②`TEXT_NAME`（2）输入患者名字、`TEXT_AGE`（3）输入患者年龄、`TEXT_GENDER`（9）输入患者性别（输入 `Male`/`Female`，按字符串映射 `MALE`/`FEMALE`）——三者均为本页文本输入控件；③SUMMARY 系列只读：`TIME`（4）记录生成 RTC、`ENERGY`（5）累计总能量、`OUT_TIME`（6）累计总时间、`POWER`（7）激光功率、`SCHEME`（8）方案/发射模式且显示方式沿用既有规则；④三按键：SAVE_RECORD（30）校验后储存、DISCARD_RECORD（31）放弃、SELECT_TREATMENT（32）跳页面 13 经 `GDDC_PAGE_LIST_TREATMENT_KEY_SELECT_PATIENT_0–4`（控件 20–24）选患者后回 22 确认是否在该患者储存，CLOSE 取消回 22。重写 5.6 控件表与流程，明确 `MENU_GENDER`（20）/`KEY_GENDER`（33）不承担本页性别输入职责、停用待落地核对；同步修订 17.4，把页面 22 性别与 17/18 的 `MENU_GENDER` 下拉区分。无代码改动，无需重新编译。
34. **2026-11-25（一致性审查收口：ID 回收、恢复 AC6、性别三页统一、完整宏名全量改写 #128–131）**：用户对《AI_RULES.md》与本规格一致性审查的全部问题逐条拍板，本次为纯文档修订、代码零改动。①患者 ID 口径统一为"回收补空缺"——新建患者最小空缺优先复用、无空缺才取最大 ID 加 1，`NEXT_ID` 仅作高水位（见第十五节第 3 条、17.3），推翻"单调递增不回收"旧文；②本分支恢复 AC6 验证——自编源码 AC5（armcc）与 AC6（armclang）各自完整 Rebuild 均须 0 Error，为将来分支合并做准备；AC6 当前错误（FreeRTOS 缺 GCC/ARM_CM4F port、dcHmiApp.c static 冲突）如实记为待完成的迁移配套工作，而非标准豁免；③性别三页统一——`GDDC_PAGE_EDIT_PATIENT`、`GDDC_PAGE_REGISTER_PATIENT`、`GDDC_PAGE_VERIFY_TREATMENT` 均由 `MENU_GENDER` 下拉选择（经 `NotifyMenu` 回写 `MALE=1`/`FEMALE=2`）、`TEXT_GENDER` 只读显示，页面 22 回退到与 17/18 一致的菜单方案，`TEXT_GENDER` 不再承担文本输入；④完整宏名全量改写——正文一切正式指代必须写完整宏名（明确"哪个页面下的哪个控件"），禁止"页面 13""OK 15"这类简写，仅在 16.1 对照表与变更日志中保留编号；⑤明确 Ready 无实际激光发射退出到 STANDBY 时不进入 `GDDC_PAGE_VERIFY_TREATMENT`，`GDDC_PAGE_LIST_TREATMENT_KEY_CREATE_NEW` 是手动新建患者、与 Ready→Standby 状态流程完全无关；⑥核对头文件后纠正 13.5 控件前缀（实际为 `GDDC_PAGE_EDIT_PATIENT_*`，原误写 `GDDC_PAGE_EDIT_TREATMENT_*`）。无代码改动，无需重新编译。
35. **2026-11-25（修复落盘失败被静默忽略：treatmentEpromAddToPatient 返回值统一检查 #144）**：用户要求修复"先建患者、再加记录"两步流程中第二步返回值被 `(void)` 忽略的问题——原模式在接近满盘（剩余空间够建患者 24B、不够加记录 28B）或 IO/欠压错误时，会出现患者已建但治疗记录未存、却仍清 `pendingValid` 回待机且无提示。改动均在 `dcHmiApp.c`：`listTreatmentVerifySaveRecord`（已有患者/新患者两路径）与 `listTreatmentRegisterConfirm`（`hadPending` 分支）共 3 处，把 `(void)treatmentEpromAddToPatient(...)` 改为接收 `ce` 并判断，非 `TREATMENT_EPROM_OK` 即在本页提示 `Save failed, please retry!`、保留 `pendingValid` 与待存、不回待机不切页；成功才清待存回待机。新患者失败后 `treatmentLog.id` 已为 newId，重试走"已有患者"分支、不会重复建患者。`treatment.c` 内 demo 填充调用点本就正确处理返回值。AC5 Rebuild：0 Error、2 Warning（`usbh_cdc` 固定基线，自编零警告），hex 正常生成（Code=241660，较改前 +48，ZI=121424 不变）。HMI 实际提示与重试手感待上板确认。
36. **2026-11-25（进入核对页22/注册页18前无条件清空指定显示控件 #146）**：用户要求新增强制规则——每次进入 `GDDC_PAGE_VERIFY_TREATMENT`（22）与 `GDDC_PAGE_REGISTER_PATIENT`（18）前，先把指定显示控件清空再渲染，杜绝上一次录入/提示残留。固件在 `dcHmiApp.c` 新增两个静态函数 `listTreatmentClearVerifyFields()`（清空 `GDDC_PAGE_VERIFY_TREATMENT_TEXT_NAME`/`GDDC_PAGE_VERIFY_TREATMENT_TEXT_AGE`/`GDDC_PAGE_VERIFY_TREATMENT_TEXT_GENDER`/`GDDC_PAGE_VERIFY_TREATMENT_TEXT_MSG`，控件 2/3/9/10）与 `listTreatmentClearRegisterFields()`（清空 `GDDC_PAGE_REGISTER_PATIENT_TEXT_NAME`/`GDDC_PAGE_REGISTER_PATIENT_TEXT_AGE`/`GDDC_PAGE_REGISTER_PATIENT_TEXT_GENDER`/`GDDC_PAGE_REGISTER_PATIENT_TEXT_SUMMARY_0`，控件 2/3/4/5），分别在 `listTreatmentRefreshVerifyDisplay`、`listTreatmentEnterRegisterPage` 最开头调用，执行“先清后绘”；已选患者资料随后正常回填，新患者保持空白。`GDDC_PAGE_VERIFY_TREATMENT_TEXT_MSG` 进入时不再显示默认引导语、保持空白，仅校验/落盘失败时显示具体错误。正文规则见 5.6 第 6 条与 17.4。AC5 Rebuild 结果以编译日志为准，HMI 实际清空手感待上板确认。
37. **2026-11-25（注册页年龄空白+选择模式新建返回层级+核对页脉宽补全 #147/#148/#149）**：用户上板发现并要求三项修复，均固化为强制规则。① 注册页 `GDDC_PAGE_REGISTER_PATIENT_TEXT_AGE`（控件 3）进入时残留数字 `0`：改 `dcHmiShowTreatmentCommon`，仅 `age != 0` 才格式化数字、`age = 0` 下发空串，保持完全空白（口径覆盖编辑页17/待存显示）。② 核对页22 点 `GDDC_PAGE_VERIFY_TREATMENT_KEY_SELECT_TREATMENT` 进列表13（`verifySelectMode=1`）后改点 `GDDC_PAGE_LIST_TREATMENT_KEY_CREATE_NEW` 新建患者：注册页点 `GDDC_PAGE_REGISTER_PATIENT_KEY_OK` 只 `treatmentPatientCreate` 建患者、不 AddToPatient、保留 `pendingValid` 与 `verifySelectMode`，点 `GDDC_PAGE_REGISTER_PATIENT_KEY_CANCEL` 不写入，两出口都经 `listTreatmentGoListPage` 回列表页13，由操作者决定是否选中新建患者，选中再回核对页22。③ 核对页 `GDDC_PAGE_VERIFY_TREATMENT_TEXT_SUMMARY_SCHEME`（控件 8）脉冲模式漏脉宽：改为 `<方案名> <序号> - Pulse - ON <posWidth> / OFF <negWidth> ms`，与历史记录页13.2 同口径。正文见 5.6 第 3/5 条与 17.4。AC5 Rebuild 结果以编译日志为准，HMI 实际效果待上板确认。
38. **2026-11-25（进入 READY 画面冻结防闪烁 #150）**：用户反馈点 `GDDC_PAGE_STANDBY_KEY_STANDBY` 进入 READY 时屏幕“闪一下”。先回退提交 957b3cb8 基线 A/B 验证，确认该版本同样闪烁，属 `SetScreen` 切页整屏重绘的固有现象、非功能改动引入。修复：在 `dcHmiLoop` 进入 READY 分支，于 `updateReadyDisplay` 预刷新与 `SetScreen` 前后成对调用 `SetScreenUpdateEnable(0)`/`(1)`，冻结期间屏幕保持 STANDBY 并缓存后台 READY 页更新，解冻时一次性重绘完整 READY 页，消除中间清屏/逐元素绘制。正文规则见新增 5.7。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线），Code=241880，hex 正常生成；实际防闪手感待上板确认。
39. **2026-11-25（注册页/核对页校验失败按键松开兜底释放，修卡按下 #151）**：用户上板发现注册页 `GDDC_PAGE_REGISTER_PATIENT`（18）姓名/性别/年龄填写有误时，点 `GDDC_PAGE_REGISTER_PATIENT_KEY_OK` 显示 `Invalid input, please re-enter!` 后该键未弹起。代码级根因：按下（`state=1`）立即回发的 `SetButtonValue(...,0)` 与仍在进行的物理触摸竞争、被活动触摸压过，而松开（`state=0`）无任何兜底。修复在 `dcHmiNotifyButton.c`：`GDDC_PAGE_REGISTER_PATIENT_KEY_OK` 与同构的 `GDDC_PAGE_VERIFY_TREATMENT_KEY_SAVE_RECORD` 两 case 保留按下分支“先 `treatmentReleaseButton` 再校验”，新增 `else`（`state=0`）分支再下发一次 `SetButtonValue(...,0)`，手指抬起后无活动触摸、释放帧可靠生效。正文规则见新增 17.6。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线，自编零警告），Code=241888，hex 正常生成；实际按键弹起手感待上板确认。
40. **2026-11-25（弹出层返回按键释放 + 二次进入切页后重发清空，修卡按下/残留 #152/#153）**：用户上板发现两个问题——①从系统键盘/性别下拉菜单等弹出层返回注册页时 `GDDC_PAGE_REGISTER_PATIENT_KEY_OK` 未弹起；②第二次进入注册页时姓名/性别/年龄残留第一次输入。代码级根因：弹出层关闭重绘会恢复按钮按下态，且 `DeviceScreenNotify=0` 无法捕获返回；`SetScreen` 切页加载重绘会覆盖切页“前”的清空帧。修复均在固件：新增 `treatmentPopupReleaseArm`/`treatmentPopupReleaseLoop`（挂入 `dcHmiLoop`），在 `NotifyText`/`NotifyMenu` 装填、延迟 150 ms 弹出层关闭后对本页按钮重发 `SetButtonValue(...,0)`，不改使能、无灰化；`listTreatmentEnterRegisterPage` 改为 `SetScreenUpdateEnable(0)` 冻结 → `SetScreen` → 切页后 `listTreatmentClearRegisterFields` 清空并重新渲染 → `SetScreenUpdateEnable(1)` 解冻，清空帧落在屏幕加载之后、可靠生效且无旧值闪烁。正文规则见新增 17.7。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线，自编零警告），Code=242140，hex 正常生成；实际弹起与清空手感待上板确认。
41. **2026-11-25（注册页冷加载完成重发清空，修 READY 流程后再进注册页残留 #154）**：用户上板发现先用 `GDDC_PAGE_LIST_TREATMENT_KEY_CREATE_NEW` 新建过患者、再进 READY 发射激光回 STANDBY 后，再次进入注册页时姓名/年龄/性别仍残留上一次输入。代码级根因：屏幕切页存在冷加载窗口，切页“前”的清空帧被加载重绘覆盖、切页“后立即”的帧在冷加载窗口丢帧（#153 方案仍不可靠）；而 `NotifyScreen` 中注册页分支原本为空，未像其他页面那样在加载完成后重发。修复在固件：将“先清空再渲染”封装为 `listTreatmentRenderRegisterDisplay`；`listTreatmentEnterRegisterPage` 改为冻结后预刷新后台 → `SetScreen` → 解冻；并在 `NotifyScreen` 的 `GDDC_PAGE_REGISTER_PATIENT` 分支（冷加载完成必上报）再次调用该渲染函数重发，帧不丢失、可靠清空。正文规则见 17.7 第 3/4 条。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线，自编零警告），Code=242148，hex 正常生成；实际清空手感待上板确认。
42. **2026-11-25（核对页新患者路径数据层清空 + 冷加载重发，修核对页带旧患者信息 #155）**：用户上板发现之前新建过患者后，激光停光自动弹出核对页 `GDDC_PAGE_VERIFY_TREATMENT`（22）时仍带上过去患者的姓名/年龄/性别，新患者这三项应为空白。代码级根因：停光快照 `listTreatmentCtx.pending` 整条复制 `treatmentLog`（含旧患者字段），`listTreatmentVerifyAfterLaser` 只把 `id` 置 0、未清 name/age/gender，且 `NotifyScreen` 无核对页分支。修复在固件：`listTreatmentVerifyAfterLaser` 中当 `listTreatmentPrefillSelectedPatient` 返回 0（无选中患者）时，将 `age` 置 0、`gender` 置 0、`name` 清空，选中患者才回填；并在 `NotifyScreen` 新增 `GDDC_PAGE_VERIFY_TREATMENT` 分支，冷加载完成后重新 `listTreatmentRefreshVerifyDisplay` 重发。正文规则见 5.6 第 6 条新增子项。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线，自编零警告），Code=242176，hex 正常生成；实际空白手感待上板确认。
43. **2026-11-25（核对页选择患者持久归属 + 待机显示 + 后续自动归属，#156）**：用户要求治疗结束弹核对页、点 `GDDC_PAGE_VERIFY_TREATMENT_KEY_SELECT_TREATMENT`（32）进列表页选具体患者（`GDDC_PAGE_LIST_TREATMENT_KEY_SELECT_PATIENT_0–4`）后，要把该患者记录为当前选中患者，回待机页 `GDDC_PAGE_STANDBY_TEXT_PATIENT_NAME` 显示其名，且重新选择前再次激光核验默认归属该患者。代码级根因：`listTreatmentSelect` 的 `verifySelectMode` 分支原只把患者填入 `treatmentLog`、刻意不更新 `selectedPatientId/Name`（旧口径“不改变待机页归属”），导致选择不持久、待机名不更新、下次核验无法自动回填。修复在固件：该分支在填 `treatmentLog` 后同步更新 `selectedPatientId`/`selectedPatientName`（保留回核对页 SAVE 流程，不立即回待机）；SAVE 落盘后 `returnStandbyDisplay` → `updateStandbyDisplay` 经 `listTreatmentWriteStandbyPatientName` 显示患者名；下次激光 `listTreatmentVerifyAfterLaser` 经 `listTreatmentPrefillSelectedPatient` 自动回填该患者。正文规则见 5.6 第 5 条（旧“不改变归属”表述已修订）。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线，自编零警告），Code=242204，hex 正常生成；实际归属与待机显示待上板确认。
44. **2026-11-25（核对页本页新建患者持久归属 + 待机显示，#157）**：用户要求在核对页 `GDDC_PAGE_VERIFY_TREATMENT`（22）本页直接录入新患者姓名/年龄/性别并 SAVE 储存后，回待机页 `GDDC_PAGE_STANDBY_TEXT_PATIENT_NAME` 也要显示该新建患者名，且重新选择前后续治疗记录归属该患者。代码级根因：`listTreatmentVerifySaveRecord` 新患者成功路径（`treatmentPatientCreate` + `AddToPatient` 成功后）原只清 `pendingValid` 回待机，未设置 `selectedPatientId/Name`，导致待机名空白、下次激光仍走新患者路径而非归属。修复在固件：新患者成功落盘后、回待机前，设置 `selectedPatientId = newId`、`selectedPatientName = treatmentLog.name`；回待机经 `listTreatmentWriteStandbyPatientName` 显示其名，下次激光 `listTreatmentVerifyAfterLaser` 经 `listTreatmentPrefillSelectedPatient` 自动回填归属。正文规则见 5.6 第 4 条新患者子项。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线，自编零警告），Code=242244，hex 正常生成；实际新建归属与待机显示待上板确认。
45. **2026-11-25（核对页进入三键弹起基线，修 SAVE 键再次进入卡按下 #158）**：用户上板发现核对页 `GDDC_PAGE_VERIFY_TREATMENT`（22）的 `GDDC_PAGE_VERIFY_TREATMENT_KEY_SAVE_RECORD`（30）在使用过一次后，再次进入该页时按钮停在按下态、未弹起。代码级根因：SAVE 成功路径在按下（state=1）时先 `treatmentReleaseButton` 再 `returnStandbyDisplay` 切页，切走瞬间手指仍可能压着按钮（活动触摸竞争），切页后手指松开的 state=0 帧已不在当前页，屏幕保存并在下次冷加载重绘时恢复按下态；而 `listTreatmentEnterVerifyPage` 原未对按键做弹起基线。修复在固件：新增 `listTreatmentReleaseVerifyKeys()` 对三键（SAVE=30/DISCARD=31/SELECT=32）下发 `SetButtonValue(...,0)`，进入函数切页前调用一次、`NotifyScreen` 冷加载完成后再调用一次兜底。正文规则见 5.6 第 6 条新增子项。AC5 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线，自编零警告），Code=242292，hex 正常生成；实际弹起手感待上板确认。
46. **2026-11-26（规则冲突复审收口：AC6 本分支不迁移、ID 回收口径维持、入口文件纯引导化）**：仓库所有者对规则一致性复审的三项问题再次拍板，本次为文档修订加一处头文件注释更正。①AC6 迁移——本分支明确不迁移，编译验证落地标准为 AC5 完整 Rebuild 0 Error 并生成 hex；不新增 FreeRTOS GCC/ARM_CM4F port、不处理 armclang 下 static 冲突，双编译器 0 Error 要求保留至将来专门的 AC6 迁移分支（推翻第 34 条②“恢复 AC6 验证”的临时口径）；②患者编号——维持“最小空缺优先回收复用、无空缺才最大 ID+1”口径，同步修正 `sPlcConfig.h` 中 `DM_TREATMENT_NEXT_ID` 的过时注释（高水位、补空缺不拉低）；③分支范围定性——资源节省优化（为病历腾出 RAM/EPROM 空间的直接配套）与工程模式仿真脚踏（调试激光发射后病历记录功能）均属病历配套、在分支范围内，不构成范围扩大；④入口文件——根 `AGENTS.md`、`MCU_Application/AGENTS.md`、`.cursorrules`、`.trae/rules/project_rules.md` 统一精简为纯引导，不再维护易过时摘要。`sPlcConfig.h` 注释改动后 AC5 Rebuild 结果以编译日志为准。
47. **2026-11-26（规则文档措辞修订：残缺句重写、注释口径统一为只用 //）**：仓库所有者要求两项纯文档修订，代码零改动。①第 6 节“规则文档只保留不随时间变化的规则”条目重写——原句缺主语谓语，明确为“时点状态（某时点的屏幕工程/数据状态）与变更日志只允许留在规格文档中，不得写进强制规则正文”；②英文显示至高规格的注解决外条目删除“块注释”字样，明确注释风格统一只用 `//`、不用 `/* */`，与第 5 节代码风格口径一致；中文注释豁免保留。纯文档修订，无需重新编译。
48. **2026-11-26（质量门清单快照口径清理：只留检查方法与判据，时点数字以实测为准）**：仓库所有者要求清理《G5工程质量门检查清单》，纯文档修订、代码零改动。删除固化的基线数字（Code/RO/RW/ZI）、内存表占用与空闲列、失效的他人在途改动名单、释放点计数与警告行号等易过时内容；保留稳定的区域起始/大小、工具链路径与检查方法，统一改为以最新 Keil 日志 Program Size 与 `.map` Execution Region 行实测/复算为准；同时明确 UV4 返回码仅作参考（有警告时返回码仍可能为 0），结果以日志文本判据为准。纯文档修订，无需重新编译。
49. **2026-11-26（删除规则中 COM2 端口固化描述；双编译要求明确为 master 主线约束、本分支豁免）**：仓库所有者拍板两项纯文档修订。①删除 `AI_RULES.md` 中两处固化的虚拟串口 **COM2** 端口号（调试串口物理参数 USART3/115200 8N1 保留）；`host_diag` 脚本的 `--port` 默认参数属工具代码、`CLISerial.h` 的 `serCOM2` 为片上串口枚举，均与该描述无关，不动。②双编译器 0 Error 及“自编代码调用方式在两个编译器下可编译”明确为 **master 主线要求**，本分支（run_treatment）不受该约束，仅须 AC5 完整 Rebuild 0 Error 出 hex；`活跃工程说明.md` 同步该口径。纯文档修订，无需重新编译。
50. **2026-11-26（修复 ID 分配条目内部矛盾；正文裸数字页面 ID 改完整宏名）**：仓库所有者拍板两项纯文档修订，代码零改动。①第十五节第 4 条“按当前最大 ID 递增分配”与同节第 3 条最小空缺回收口径矛盾，改为“由数据层按本节第 3 条的最小空缺规则分配”；②正文 5.1 与 16.10 中 `SetScreen(13)`/`SetScreen(15)` 两处裸数字违反完整宏名规则且与代码不符，分别改为 `SetScreen(GDDC_PAGE_LIST_TREATMENT)`、`SetScreen(GDDC_PAGE_LIST_RECORD)`，与固件实际写法一致；附录 A 变更日志中的历史裸数字保留不动。纯文档修订，无需重新编译。
51. **2026-11-26（补全核对页 TEXT_ID 控件表职责描述）**：5.6 控件表中 `GDDC_PAGE_VERIFY_TREATMENT_TEXT_ID`（控件 1）原仅写“显示插空（最小空缺）患者 ID”，未覆盖已选患者场景，与 5.5 第 179 行口径及代码 `dcHmiApp.c:3730` 的分支逻辑不符。按仓库所有者口径补全为“显示患者 ID：已选患者显真实 ID；之前未选择患者时，新患者（id=0）显最小空缺 ID”。纯文档修订，无需重新编译。
52. **2026-11-26（活跃工程说明对齐实测口径；明确 UI 规格与 AI_RULES 层级映射）**：仓库所有者拍板两项纯文档修订。①《活跃工程说明》“当前验证状态”章节删除固化的 Code/RO/RW/ZI 时点数字与 static 冲突计数，改为“验证状态与判据”，时点数字以最新 Keil 日志 Program Size 实测为准，保留 0 Error 判据、第三方 usbh_cdc 警告基线与 AC6 不迁移等稳定事实；②本文件抬头新增层级关系声明：本文件从属于 `AI_RULES.md`，其规则描述具有最高优先级、本文件为具体规格补充、冲突以 AI_RULES 为准；原“最高优先级规格/最高优先级强制规格”两处自称改为“强制规格”，避免两个“最高”并存。纯文档修订，无需重新编译。
53. **2026-11-26（中文术语统一：全文“病人”改“患者”，术语规则写入 AI_RULES）**：仓库所有者要求统一中文术语，纯文档修订、代码零改动。本文件全部“病人”（含“病人姓名”“所属病人”“对应病人”等）整词替换为“患者”，与全文主体用词一致；根 `AI_RULES.md` 第 5 节新增中文术语统一规则——文档与注释一律用“患者”、不用“病人”，新增内容必须遵循。纯文档修订，无需重新编译。
54. **2026-11-26（代码注释术语统一：4 个 MainApp 源文件“病人”改“患者”）**：承接第 53 条术语规则，把 `dcHmiApp.c`、`dcHmiRes.h`、`treatment.c`、`treatment.h` 注释中残留的 8 处“病人”整词替换为“患者”（仅注释、无字符串与标识符改动，不改变任何运行时行为）；替换后按 AI_RULES 第 2 节执行 AC5 完整 Rebuild 验证，结果以编译日志为准。
55. **2026-11-26（校验类按键改按下即禁用-清零-恢复，修注册页OK键校验失败卡按下 #159）**：用户上板再次发现注册页 `GDDC_PAGE_REGISTER_PATIENT`（18）姓名/年龄/性别填写不正常时，点 `GDDC_PAGE_REGISTER_PATIENT_KEY_OK`（20）显示 `Invalid input, please re-enter!` 后该键仍无法弹起。代码级根因：该键在 `GDDC_PAGE_REGISTER_PATIENT.tft` 中为 `button_type=1` 自锁按钮，一次点击只发 `state=1`、物理抬起无通知，#151 的 `state=0` 兜底在一次点击内永远等不到，按下帧又被活动触摸压过；#152 的弹出层延迟释放不覆盖直接点 OK 的路径。修复在固件：新增 `treatmentConfirmKeyArm`（dcHmiApp.c，声明入 dcHmiApp.h），封装 `treatmentArmKeyBaseline`（先 `SetControlEnable(0)` 阻断触摸再 `SetButtonValue(0)` 清零）+ `treatmentBtnLockRelease` 解锁，150 ms 后由现成 `treatmentKeyArmLoop` 恢复使能；`dcHmiNotifyButton.c` 中 `GDDC_PAGE_REGISTER_PATIENT_KEY_OK` 与同构的 `GDDC_PAGE_VERIFY_TREATMENT_KEY_SAVE_RECORD` 两 case 的 `state=1` 分支改为先 `treatmentConfirmKeyArm` 再执行校验/落盘，`state=0` 幂等兜底保留。正文规则见重写后的 17.6。AC5 完整 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线，自编零警告），Code=242312、RO=18660、RW=1624、ZI=121424，hex 正常生成；实际弹起手感待所有者上板确认。
56. **2026-11-26（第55条上板仍失败，改按下只禁用、延迟到手指抬起后再清零恢复，#160）**：用户上板确认第 55 条固件后卡按下仍旧存在。代码级结论：`treatmentArmKeyBaseline` 在触摸**正在进行**时立即下发的 `SetButtonValue(...,0)` 仍被当前触摸周期压过，触摸期间的清零帧对自锁按钮不可靠；而仓库内翻页键（#101/#102）已验证的有效模式是“按下只禁用、延迟 150 ms 等手指确定抬起、无活动触摸后再清零并恢复使能”。修复在固件：重写 `treatmentConfirmKeyArm` 为只 `SetControlEnable(0)` + `treatmentBtnLockRelease` + 装填新延迟状态（`CONFIRM_RELEASE_DELAY_MS=150`），按下期间不清零；新增 `treatmentConfirmKeyLoop`（声明入 dcHmiApp.h，挂入 `dcHmiLoop`），延迟满后依次 `SetButtonValue(0)`、`SetControlEnable(1)`。`dcHmiNotifyButton.c` 两 case 调用点不变，`state=0` 幂等兜底保留。正文规则见再次重写的 17.6。AC5 完整 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线，自编零警告），Code=242428、RO=18660、RW=1640、ZI=121428，hex 正常生成；实际弹起手感待所有者上板确认。
57. **2026-11-26（长按松开反成按下：接通物理触摸通知，延迟释放等真实松手，#161）**：用户上板确认第 56 条后短按已正常，但持续按住 `GDDC_PAGE_REGISTER_PATIENT_KEY_OK` 再松开时，按键反而变成按下态。代码级根因：固定 150 ms 到点时若手指仍在键上，`treatmentConfirmKeyLoop` 先清零又 `SetControlEnable(1)` 恢复使能，持续接触被屏幕重新锁存为按下。修复在固件：`ProcessMessage` 中空置的 `NOTIFY_TOUCH_PRESS`/`NOTIFY_TOUCH_RELEASE` 两分支接通，维护 `s_hmiTouchPressed`；`treatmentConfirmKeyLoop` 改为最短延迟满**且**触摸态为 0 才清零+恢复使能，长按时保持禁用、直到 `NOTIFY_TOUCH_RELEASE` 后那一拍执行；新增 `CONFIRM_RELEASE_FORCE_MS=3000` 兜底，仅防松开通知丢失导致永久禁用。正文规则见重写的 17.6 第 2/4 条。AC5 完整 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线，自编零警告），Code=242464、RO=18660、RW=1640、ZI=121428，hex 正常生成；短按/长按实际手感待所有者上板确认。
58. **2026-11-26（定时方案上板仍失败，改纯事件驱动：按下记录、物理松开事件清零，#162）**：用户上板确认第 57 条后长按松开仍变按下，并明确要求不要用时间解决。修复在固件：删除全部 confirm 延迟状态机（`CONFIRM_RELEASE_DELAY_MS`/`CONFIRM_RELEASE_FORCE_MS`、`s_confirmRelease*`、`s_hmiTouchPressed`、`treatmentConfirmKeyLoop` 及其 dcHmiLoop 挂点）；`treatmentConfirmKeyArm` 改为只记录源按钮到 `s_pressedConfirmScreen`/`s_pressedConfirmControl`，不发清零帧、不碰使能；新增 `treatmentConfirmKeyRelease`（声明入 dcHmiApp.h），由 `ProcessMessage` 的 `NOTIFY_TOUCH_RELEASE` 分支（物理松开协议事件，与按压时长无关）调用，对记录按钮 `SetButtonValue(0)` 并 `treatmentBtnLockRelease` 后清空记录。松开通知若丢失，再点一次靠 `state=0` 控件通知自愈，无需定时。正文规则见重写的 17.6。AC5 完整 Rebuild：0 Error、2 Warning（usbh_cdc 固定基线，自编零警告），Code=242364、RO=18660、RW=1632、ZI=121424，hex 正常生成；短按/长按实际手感待所有者上板确认。
59. **2026-11-26（11 个病历页面全部 KEY 改瞬变，全面改写，#163）**：用户拍板统一规格，将 `GDDC_PAGE_LIST_TREATMENT`、`GDDC_PAGE_DELETE_TREATMENT`、`GDDC_PAGE_LIST_RECORD`、`GDDC_PAGE_DELETE_RECORD`、`GDDC_PAGE_EDIT_PATIENT`、`GDDC_PAGE_REGISTER_PATIENT`、`GDDC_PAGE_OPERATOR_USB`、`GDDC_PAGE_OPERATOR_USB_SAVE`、`GDDC_PAGE_OPERATOR_USB_LOAD`、`GDDC_PAGE_VERIFY_TREATMENT`、`GDDC_PAGE_DISCARD_TREATMENT` 共 11 页的全部按键改为瞬变（按下=1、松开=0，屏幕 `button_type=0`，共 49 个按钮 1→0）；三个 `GDDC_PAGE_*_KEY_GENDER` 保持 `button_type=4` 弹出菜单不变。屏幕工程与固件两侧同步：固件删除全部自锁 workaround——切页基线、弹出层延迟释放、校验键事件/定时释放、固定延迟导航、列表页非阻塞延迟释放及各 `*_DELAY_MS`/`*_DEBOUNCE_MS` 常量与空占位 `NotifyTouchXY`；`treatmentReleaseButton` 改为只解除互锁、不再下发 `SetButtonValue(0)`；保留翻页边界使能、读写期物理禁用、`SetScreenUpdateEnable` 防闪烁、互锁门与触摸放行等业务规则。文首新增交互总纲，第十二节、16.6–16.10、17.6–17.7 同步改写。AC5 完整 Rebuild：0 Error、0 Warning，hex 正常生成（Code=241032、RO=18592、RW=1568、ZI=121424）；触摸与显示实际手感待所有者上板确认。
60. **2026-11-26（两个 USB 进度条关联 CSV 读写进度，0–100；澄清按钮属性口径，#164）**：用户要求把 `GDDC_PAGE_OPERATOR_USB_SAVE_PROGRESS_SDISK`（写入进度条）与 `GDDC_PAGE_OPERATOR_USB_LOAD_PROGRESS_LDISK`（读取进度条）关联到 U 盘 CSV 读写进度，两控件均为 `progress`、起始值 0、终止值 100、初始值 0、禁止滑动。固件经 `SetProgressValue` 下发整数百分比：导出在 `treatmentLogSaveToUdisk` 按 `written/count` 走 0–100%；导入在 `treatmentLogLoadFromUdisk` 分两段——预检按 `f_tell/f_size` 走 0–50%、写入按 `written/validCount` 走 50–100%；进入确认页 `enterOperatorUsbConfirmPage` 统一清零。同时据大彩《按钮控件应用》澄清属性口径：`button_type` 是“触控用途”（开关描述=1、切换画面=2、弹出菜单=4），`button_style` 才是“操作风格”（瞬变=0、开关=2 等）；第 59 条等历史日志中的 `button_type` 字样属历史记录保留不改，正确瞬变口径以 `button_style=0` 为准。正文规则见新增 4.5。AC5 完整 Rebuild 结果以编译日志为准；进度条实际显示待所有者上板确认。
61. **2026-11-26（导入进度条覆盖核对阶段、改三段映射；100% 后非阻塞停留 1 秒再切页，#164 续）**：用户上板反馈第 60 条导入进度条到 100% 后仍要等一段时间才跳转，根因是 `listTreatmentUsbLoop` 在 `treatmentLogLoadFromUdisk` 返回（进度已 100%）后还要调用 `treatmentLogVerifyUdisk` 重新挂载、逐行回读并与机内 EPROM 逐字段比较，该核对段无进度反馈。本次把核对纳入进度条，导入改三段映射，边界由 `TREATMENT_USB_PROGRESS_PRECHECK_END=30`、`TREATMENT_USB_PROGRESS_WRITE_END=70`、`TREATMENT_USB_PROGRESS_VERIFY_END=100` 固化：预检 0–30（`f_tell/f_size`）、写入 30–70（`written/validCount`）、核对 70–100（`i/localCount`，在 `treatmentLogVerifyUdisk` 内）；导出仍按 `written/count` 单段 0–100（无回读核对）。100% 后停留改用非阻塞状态机而非 `vTaskDelay`：新增完成态 `usbState=8`，状态 7 完成时记录 `usbDoneTick=HAL_GetTick()` 切状态 8，状态 8 轮询满 `CONFIG_USB_DONE_HOLD_MS`（`AppConfig.h` 新增，默认 1000 毫秒）后才恢复 OK/CANCEL 使能并 `SetScreen` 切回 `GDDC_PAGE_OPERATOR_USB`；停留期间触摸屏蔽，导入/导出统一处理，页面被切走由函数开头中止分支兜底。正文 4.5 已同步为三段口径。AC5 完整 Rebuild 结果以编译日志为准；实际显示与停留时长待所有者上板确认。
62. **2026-11-26（病历模块三层三文件解耦重构：treatment / treatmentCsv / treatmentHmi，#165）**：用户拍板候选一，要求病历功能与其他功能解耦、相关函数收敛、配置宏集中。重构为三层：①`treatment.c/.h` 保持病历领域 + EPROM 存储，不依赖 HMI；②新增 `treatmentCsv.c/.h`，由 `minicsvApp.c/.h` 改造，删除其反向 `#include "dcHmiApp.h"`，改依赖 `treatment.h/minicsv.h/ff.h`，原 6 处直接 `SetProgressValue` 全部改为经 `treatmentReportProgress` 上报；③新增 `treatmentHmi.c/.h`，把原 `dcHmiApp.c` 中连续约 2081 行病历 HMI 整体平移，`listTreatmentExitReadyVerify` 及 6 个被屏幕冷加载回调跨文件调用的内部函数改外部可见，并新增 `treatmentHmiResetLockIfPageMoved`（不暴露按键锁变量）、`treatmentHmiProgressCb`（按 `usbOp` 选对应进度条，在确认启动状态 7 注册）。解耦机制：`treatment.h` 新增回调类型 `treatmentProgressFn` 与注册/上报三件套，`treatment.c` 用 `static g_progressFn`（判空转发），数据层不直接依赖 HMI、且不改对外函数签名。配置集中：`CONFIG_TREATMENT_NAME_LEN`、`CONFIG_TREATMENT_DEMO_VERBOSE` 迁到 `AppConfig.h`（VERBOSE 保持原生效值 1），`sPlcConfig.h` 同步移除；删除全工程无引用的死宏 `CONFIG_TREATMENT_DEMO_COUNT`、`CONFIG_TREATMENT_DEMO_SEED`，以及仅内部互引的死函数 `MiniCSV_ReadCsvFile`、`MiniCSV_WriteCsvFile`、`vMiniCSVTestTask`（含其专用缓冲，ZI 因此降约 2044 字节）。`dcHmiApp.c/.h` 移除病历区段与声明、改 `#include "treatmentHmi.h"`，`uvprojx` MainApp 组替换注册，删除 `minicsvApp.c/.h`。本次为结构平移、对外签名与运行行为不变。AC5 完整 Rebuild：0 Error、2 Warning（usbh_cdc 固定 #225-D 基线，自编零警告），Code=241340、RO=18592、RW=1568、ZI=119384，hex 733038 字节正常生成；HMI 实际手感仍待所有者上板确认。
63. **2026-11-27（病历 UI 规格提升为全硬件板通用，去 G5 绑定）**：用户要求把本规格从仅 `targetBoard_G5_TRI_A1_20260915` 目标板生效提升为全部硬件板通用。纯文档改动、代码零改动：①用 `git mv` 把文件从 `targetBoard_G5_TRI_A1_20260915/MDK-ARM/` 移到中立的 `MCU_Application/Doc/`（保留 Git 历史），物理位置不再绑定任何板；②标题标注“全硬件板通用”，文首新增适用范围声明——不绑定具体 targetBoard、对全部硬件板（含活跃工程与将来恢复维护的板）统一生效，依据是 `GDDC_PAGE_*` 宏定义于全板共享的 `MainApp/dcHmiRes.h`，停止维护板仅冻结代码、不影响规格效力；③第三节 `GDDC_PAGE_STANDBY` 板级别名说明泛化为各板 `config/<板型>/AppConfig.h` 通用机制（G5 映射保留为示例）；④第七节维护约束删除“仅 `run_treatment` 分支、G5 工程内修改”的过时限定，改为全板通用、代码改动只在当前活跃工程（现为 G5）内进行，编译验证措辞“本分支”改为“当前活跃工程”；⑤同步更新 `AI_RULES.md` 第 14 章 HMI 单一事实源的路径与全板适用表述。本次为规则适用范围提升，不改动任何停止维护板工程；纯文档修订，无需重新编译。
64. **2026-11-28（仓库所有者换机，工具链路径改为“实时探测优先”，不再固化绝对路径）**：所有者更换电脑后原记在本仓库内的绝对路径全部失效（活跃工程 BeforeMake 钩子写死旧机器的 `python.exe` 与仓库绝对路径，导致命令行 Rebuild 报 `CreateProcess failed`、`version_generated.h` 不生成、链接被跳过、Target not created）。按所有者授权修订规则、代码改动仅限活跃工程构建链：①`AI_RULES.md` 第 16 章整章改写为“实时探测优先、禁止写死绝对路径”——给出 Git/Python/Keil 安装根（注册表 `HKLM\SOFTWARE\WOW6432Node\Keil\Products\MDK`）/AC5 编译器目录/`fromelf`/STM32CubeProgrammer 的探测方法与判据，明确 AC5 目录不可假定为 `ARMCC`（新机实测存在 `ARMCC_506\BIN` 等多份，须以 `armcc --vsn` 确认 5.06 update 7，报 `C9555E` 许可证失败者不可用），并规定当次实测路径只写进构建日志与报告、不写回规则文件；第 7 章第 3 条同步改为按第 16 章探测后调用。②活跃 app 工程 `.uvprojx` 的 BeforeMake 由绝对路径改为 `python ..\..\config\gen_version.py`（UV4 以工程目录为工作目录，钩子只含 PATH 解释器 + 仓库相对路径），`gen_version.py` 新增 Git 探测（`FW_GIT_EXE` → PATH → 常见安装目录），探测不到时打印 `gen_version: WARN git not found` 并兜底 `unknown`、退出码仍为 0。③活跃 app 与活跃 bootloader 的 `MDK-ARM/convert.bat` 内置同一 `fromelf` 探测顺序（注册表 → PATH → 常见目录），探不到即报错退出。④`host_diag/*.py` 的 `STM32_Programmer_CLI` 路径改为环境变量 → PATH → 常见目录探测（本机新机尚未安装 CubeProgrammer，SWD 复位/烧录按第 0 章 0.4 记为受阻，不得声称硬件级验证）。⑤`MCU_Application/Doc/工程质量门检查清单.md` 第 1 章工具表与“常用命令速查”同步改为探测方法与判据（仓库根由 `git rev-parse --show-toplevel` 推导），并新增“BeforeMake 钩子生效判据 = 日志出现 `gen_version:` 行”条目；`活跃工程说明.md` 工具链坑章节同步去路径。本文件的病历交互规格、控件命名与页面出口规则未作任何改动，本条中出现的旧机器路径仅作为历史记录保留。
65. **2026-11-28（AI 编写的诊断程序“用完即删”写入 AI_RULES 第 6 章第 6 条）**：所有者新增软件规格——AI 为定位问题而编写的**整份诊断程序**（`host_diag/` 下的采集/解析/判定脚本、一次性验证小程序及其 `*.txt`/`*.json`/`__pycache__` 产物）在问题闭环或调试任务结束后必须主动删除，不得留在工作区或带进提交；转正为长期能力须所有者明确授权并说明复用场景。规则同时明确：①与第 6 章第 5 条分工——第 5 条管“改在既有文件里的临时调试代码”，处置方式是还原；第 6 条管“AI 新写的整份诊断程序”，处置方式是删除；②每次软件审计/规则核对须把“固件临时调试代码残留”与“AI 诊断程序残留”两项同时列为必检项；③**不追溯**——自 2026-11-28 起生效，生效前已入库并被本文件第 49 条等变更日志引用的 `host_diag/*.py` 保留，其删除或改动仍按 `AI_RULES.md` 第 15 章提交纪律逐项确认（第 49 条“`--port` 属工具代码、不动”的既有口径继续有效）。质量门清单第五节新增对应勾选项。纯文档修订，无需重新编译。
66. **2026-11-29（按 AI_RULES 第 5 章对活跃 app + 活跃 bootloader 自编源码做全面风格审计与全量对齐）**：所有者要求按软件规格全面审计（含 bootloader）。审计范围 110 个团队自编 `.c/.h`（活跃 app `MCU_Application/targetBoard_G5_TRI_A1_20260915` 与活跃 bootloader `MCU_Bootloader/targetBoard_G5_TRI_A1_20260915` 实际编译文件），按第 5 章“全面代码审计时强制全量对齐”执行逐文件核对：①**行首 Tab、行尾空白、真实块注释 `/* */`、“病人”术语、非 UTF-8 编码、非 ASCII 显示文本、控件类型词与驱动接口不匹配、裸数字控件 ID** 八项经逐字节实扫均为 0 处（先前脚本报告的 28 个“块注释文件”经核实为 `^\s*\*` 误报，实为指针声明与续行；第 1、2、3 章在 1368 个 HMI 调用点上无违规）；②**常量宏数值纵向对齐**是唯一确证的大面积偏差，按“区段最长宏名 + 1 空格、只用空格填充”整改 18 个文件、1913 行（`sPlcConfig.h`、`BoardConfig.h`、`AppConfig.h`、`dcHmiRes.h`、`dcHmiApp.h`、`treatment.c/.h`、`treatmentCsv.c`、`sPlc.h`、`flash_if.c/.h`、`fuzzy_pid.h`、`imc_pid.c/.h`、`mpc_pid.c/.h`、`classic_pid.c`、`bootLoader.c`）；③`cmd_fun.c`（23 行）与 `libdbg.c`（1 行）`//` 注释文本内残留的 `/* */` 标记删除、说明文字全保留；④“4 空格缩进减半”一类按“整文件行首缩进全为 4 的整数倍”判据实测**无一个合格文件**（多数文件已混用 2 空格或存在按左括号列对齐的续行，减半会破坏列对齐），故未改动，仅记录；⑤K&R 左大括号 40 处独占行的 `{` 逐条核实全属裸作用域块、聚合初始化器或带注释行，无函数/控制语句违规，未改动。回归证据：两工程整改前后 `Program Size` 四项数字**完全一致**（app `Code=249772 RO=21792 RW=1632 ZI=120596`，0 Error / 2 Warning 为 usbh_cdc `#225-D` 固定基线；bootloader `Code=60932 RO=2240 RW=272 ZI=46440`，0 Error / 0 Warning 且 `.map` 仍 `printf8.o`），18 个对齐文件 `git diff -w` 全空、行数零增减，证明纯排版、零逻辑改动；日志 `ac5_fullalign_20261129_044414_log.txt`。排除项（第 5 章第三方口径，仅计数不整改）：`EasyLogger` 6、`FreeRTOS_CLI` 2、`minicsv` 2、大彩屏厂驱动 `hmiDriver.c/.h`、`hmiCmdQueue.c`、`hmiCmdProcess.h` 4、停止维护板 `sPlcPort` 子目录 7。审计另发现与本次排版无关的**待授权缺陷**（按第 0 章 0.2.4 只记录不修复，见交付报告：`dcHmiNotifyButton.c` 外层 `switch(screen_id)` 5 处缺 `break` 致跨页穿透、7 个病历控件 case 未在 notify 层无条件释放、`treatmentHmi.c` 4 处释放位于守卫之后、78 处注释以数字/简称指代页面控件），本条不改动任何业务逻辑与控件数字 ID。
67. **2026-11-29（修复第 66 条记录的组 1 跨页穿透与组 2 释放位置缺陷）**：经所有者授权修复，`MainApp/dcHmiNotifyButton.c` 与 `MainApp/treatmentHmi.c` 两文件，控件数字 ID、`treatmentReleaseButton` 对外签名与 `treatmentBtnLockRelease` 实现均不变。
    - **组 1｜`NotifyButton` 外层 `switch(screen_id)` 缺 `break;` 造成跨页穿透**：补 5 处外层 `break;` —— `GDDC_PAGE_VERIFY_TREATMENT`、`GDDC_PAGE_DISCARD_TREATMENT`、`GDDC_PAGE_REGISTER_PATIENT`、`GDDC_PAGE_RESTORE`、`GDDC_PAGE_DIAGNOSIS` 各 case 块尾；另补 `GDDC_PAGE_DIAGNOSIS_RAW_KEY_ENTER_OK` 的内层 `break;`（原缺，当前仅落到同 `switch` 的 `default:break;`，无副作用，属同一缺陷类一并补齐）。确证两处现网可复现误触发：① `GDDC_PAGE_RESTORE_KEY_CANCEL`（控件 1）穿透命中 `GDDC_PAGE_INFORMATION_KEY_ENTER_OK`（控件 1），误置 `R_INFORMATION_KEY_OK_DOWN`；该标志仅在 `FSMSTEP_INFORMATION` 分支被消费并复位（`dcHmiApp.c` L4111-4117），故在恢复默认页点“取消”后标志长期挂起，用户此后进入 INFORMATION 页会被直接弹回 `GDDC_PAGE_OPTION`，未经任何确认；② `GDDC_PAGE_DIAGNOSIS_KEY_ENTER_OK`（控件 99）穿透命中 `GDDC_PAGE_DIAGNOSIS_RAW_KEY_ENTER_OK`（控件 99），误置 `R_DIAGNOSIS_RAW_RETURN_DOWN`；同样仅在 `FSMSTEP_DIAGNOSIS_RAW` 消费（`dcHmiApp.c` L4494-4499），导致此后进入原始参数页即被退回诊断页、该页无法进入。其余 3 处穿透经控件 ID 集合逐一比对（DISCARD 10/11、REGISTER 20/21/22、READY 13–17 与 98 与各被穿透页无交集，且 READY 分支以 `default:break;` 收尾）当时不构成误动作，仅消除隐患。
    - **组 2｜释放位置不符 16.2.4 / 13.4.5**：① `dcHmiNotifyButton.c` 的 `GDDC_PAGE_LIST_RECORD_KEY_EDIT_PATIENT` 在 notify 层 `if(state)` 内补 `treatmentReleaseButton`，置于 `listTreatmentRecordEditPatient()` **之前**（13.4.5 要求先释放本键再切页）；② 同文件 `GDDC_PAGE_EDIT_PATIENT_KEY_OK` 与 `GDDC_PAGE_EDIT_PATIENT_KEY_CANCEL` 的释放从 else（create 模式）分支提到 `if(state)` 内 if/else **之后**，edit 与 create 两种模式统一无条件释放；③ `treatmentHmi.c` 删除随之成为冗余死路径的 3 处 `treatmentBtnLockRelease` —— `listTreatmentDoEditPatient`（原位于患者查找失败的早退守卫之后，正是 16.2.4 第二条禁止的形态）、`listTreatmentEditPatientConfirm`（原位于 `editPatientMode == 0` 与姓名为空两处早退之后）、`listTreatmentEditPatientCancel`。三个函数经全仓引用检索确认只有 `dcHmiNotifyButton.c` 按键通知单一入口，删除内部解锁不影响其他路径；`treatmentBtnLockRelease` 仍由 `treatmentReleaseButton` 与 `treatmentButtonLockAllowed` 调用，未沦为未使用静态函数。
    - **核实后判定不是缺陷、按规格保持不动**：`GDDC_PAGE_LIST_TREATMENT_KEY_PAGE_UP`/`PAGE_DOWN` 不在 notify 释放符合 16.8.2「按钮松开由屏幕自动完成，互锁由 `state=0` 经 `treatmentButtonLockAllowed` 解除」；`GDDC_PAGE_REGISTER_PATIENT_KEY_OK` 与 `GDDC_PAGE_VERIFY_TREATMENT_KEY_SAVE_RECORD` 符合 17.6 瞬变口径；`GDDC_PAGE_LIST_RECORD_KEY_DELETE_0–4` 的 `listTreatmentRecordDeleteKey` 内部「非法则复位互锁返回，合法则禁用 5 键 → 进 `GDDC_PAGE_DELETE_RECORD` → `treatmentBtnLockReset()`」为 16.10 强制要求，禁止改成逐键释放；`GDDC_PAGE_OPERATOR_USB_SAVE_KEY_OK`/`GDDC_PAGE_OPERATOR_USB_LOAD_KEY_OK` 为 16.2.4 唯一异步例外，仍由 `listTreatmentUsbLoop` 完成态与中止态路径释放。
    - **复验**：app AC5 完整 Rebuild `0 Error(s), 2 Warning(s)`（2 Warning 为 `usbh_cdc.c` `#225-D` 固定基线），出 `MCU_Application.hex`；`Program Size: Code=249756 RO-data=21792 RW-data=1632 ZI-data=120596` —— 相对第 66 条基线 `Code` 减 16 字节，`RO/RW/ZI` 三项完全不变，减少量来自删除的 3 处 `treatmentBtnLockRelease` 调用点与新增 3 处 `treatmentReleaseButton` 调用的净差，属真实逻辑改动的正常体积变化，数据段与 RAM 布局无变化；`gen_version:` BeforeMake 钩子正常输出；日志 `ac5_notifyfix_20261129_083501_log.txt`。活跃 bootloader 未涉及、未改动。本条仅为**编译级验证**，跨页误触发的消除与病历编辑页解锁时序的最终手感须由所有者上板确认。
68. **2026-11-29（清除描述已删除机制的失效注释，并把「单一释放点」与「外层 switch 完整性」变成质量门可执行判据）**：纯注释与文档改动，业务逻辑零改动。
    - **失效注释**：`dcHmiNotifyButton.c` 的 `GDDC_PAGE_LIST_TREATMENT_KEY_PAGE_UP`/`PAGE_DOWN` 两个 case 的行尾注释原写「动作期禁用+去抖，清零/使能/解锁由**延迟释放轮询**在手指抬起后处理」，而按 `DEBOUNCE|DELAY_MS|PopupRelease|延迟释放|轮询释放` 全 `MainApp` 实扫，该机制的代码**一处都不存在**（仅这两行注释提到它），且规格 16.8.2 明令不使用任何去抖/定时——注释与实现相反，会诱导后续维护者重新实现已废止的机制。已改写为「瞬变按钮按下即翻页，无去抖无延迟；使能按边界重算，互锁由 `state=0` 经 `treatmentButtonLockAllowed` 解除，故本分支不做释放」。同时删除 `treatmentHmi.c` 中原 L556 的**悬空注释**（其描述对象——列表页翻页入口的旧实现已随轮询机制删除，该注释下方隔一个空行紧接着是 `listTreatmentUpdatePageKeys` 自己的注释，实际不解释任何代码；`listTreatmentPageKey` 的准确描述已在自身注释中保留）。
    - **机检判据写入 `工程质量门检查清单.md` 第四节**（把本次两类缺陷从「靠自觉的勾选」升级为「可执行、非零即不过门」）：① 外层 `switch(screen_id)` 完整性——外层 case 行数与外层 `break;` 行数须相等（AC5/armcc 无 `-Wimplicit-fallthrough`，缺 `break` 编译器不报，只能靠本条挡住）；② **单一释放点**——`treatmentHmi.c` 内 `treatmentBtnLockRelease` 只允许出现在 `treatmentButtonLockAllowed` 与 `treatmentReleaseButton`，`treatmentReleaseButton` 只允许出现在 `listTreatmentUsbLoop`（16.2.4 唯一异步例外），`treatmentBtnLockReset` 只允许出现在 `treatmentHmiResetLockIfPageMoved`（16.3）与 `listTreatmentRecordDeleteKey`（16.10），即病历业务函数内部一律不得自行解锁；③ 注释不得描述已删除机制——上述去抖/延迟/弹出层关键词在 `MainApp` 命中行数须为 0。第 67 条修复完成后这三条判据当即全部成立，故作为基线固化。判据命令随条目给出；时点计数按清单本文约定不固化。
    - **复验**：app AC5 完整 Rebuild `0 Error(s), 2 Warning(s)`（`usbh_cdc.c` `#225-D` 固定基线），`Program Size: Code=249756 RO-data=21792 RW-data=1632 ZI-data=120596` —— 与第 67 条**四项数字完全一致**，加上 `dcHmiRes.h` 等文件 `git diff -w` 为空，共同证明本轮为纯注释/文档改动、零逻辑与零布局变化；日志 `ac5_doctypefix_20261129_085705_log.txt`；UV4 写回的 `RTE_Components.h` 已还原。bootloader 未涉及。
69. **2026-11-29（按本机实测工具链复核规则文件，并把工具链规则全面跨机、跨系统化）**：所有者要求按本电脑实际工具链位置重审规格文件，并使规则适用于不同电脑、不同操作系统。本机实测与旧规则记录不一致之处（Keil 安装根与 AC5 编译器目录名、Python/Git 所在方式）证实第 16 章仍带单机、单系统快照；据此修订：
    - **`AI_RULES.md` 第 16 章整章重写为“跨机、跨系统实时探测”**：①新增跨系统能力矩阵——Git/Python/串口全平台可用；UV4、AC5/AC6、VisualTFT 为 Windows 原生（Linux/macOS 经 Wine/虚拟机**不产生验证证据**）；STM32CubeProgrammer CLI 跨平台，SWD 参数三平台一致；缺平台工具时按 0.4 记“受阻”。②仓库内文件一律相对路径，新增“钩子槽位必须与 `RunUserProg1/2` 一致、禁止把名称写在未启用槽位”的强制判据。③新增分隔符与拼接规则（Keil 工程反斜杠，脚本用 `os.path.join`/`pathlib`）。④探测方法分列 Windows（`Get-Command`/`where`、注册表 64 位与 32 位两个视图、`TOOLS.INI`）与 Linux/macOS（`command -v`、Wine 安装根、CubeProgrammer 常见目录）。⑤新增串口跨系统命名（`COMx` / `/dev/ttyACM*` / `/dev/cu.usbmodem*`）与权限口径。⑥删除“本机实测存在 `ARMCC_506\BIN` 等多份”这类单机快照措辞，改为“目录名各机不同、逐个探测 + `armcc --vsn` 判定”；⑦第 7 章第 3 条、第 8 章第 3 条补平台限制，第 4 章补换行符约定（`.gitattributes` 统一，编辑器不得改换行）。
    - **构建钩子缺陷修复（仅活跃 app 工程构建链，业务零改动）**：AfterMake 原为 `RunUserProg1=0`/`RunUserProg2=1`，而 `convert.bat` 的绝对路径写在**未启用**的槽 1、且指向已冻结工程 `targetBoard_G5_TRI_A1` 的脚本——钩子从未执行，`ld_mcu.bin` 长期停在 2026-11-14。改为 `RunUserProg1=1`/`RunUserProg2=0` + `cmd /c convert.bat`（相对本工程目录，换机换路径免改）。`convert.bat` 的 `fromelf` 探测改为“注册表 64/32 位视图 → 安装根下 `dir /b /s` 递归（覆盖 `ARMCC\bin`、`ARMCC\bin64`、`ARMCC_506\BIN` 等各机命名）→ PATH”，删除写死的 `C:\Keil_v5\ARM\ARMCC_506\BIN` 兜底；文件改为 ASCII + CRLF（UTF-8 中文注释在 cmd/GBK 控制台下会被拆行误执行）。
    - **配套脚本与文档**：`gen_version.py` 的 Git 兜底列表补 Linux/macOS 常见目录（`/opt/homebrew/bin`、`/opt/local/bin`、`/snap/bin`）；`工程质量门检查清单.md` 第 1 章工具表按“Windows ｜ Linux/macOS”分列、新增 AfterMake 勾选项与判据、附录补 POSIX 命令块；`活跃工程说明.md` 工具链坑章节同步；根 `AGENTS.md` 的代理条目改为“按本机 `git config` 设置、库内不记录地址端口”。
    - **回归证据**：app AC5 完整 Rebuild `0 Error(s), 2 Warning(s)`（`usbh_cdc.c` `#225-D` 固定基线，自编零警告），`Program Size: Code=249756 RO-data=21792 RW-data=1632 ZI-data=120596` 与第 68 条完全一致，证明构建链改动零代码影响；日志同时打印 `Before Build - User command #1: python ..\..\config\gen_version.py` + `gen_version: updated`、`After Build - User command #1: cmd /c convert.bat` + `convert.bat: using "<探测到的 fromelf>"`，`ld_mcu.bin` 随构建刷新（272032 字节，晚于 axf），两个钩子均经实跑验证；日志 `build_logs/toolchaincheck_20261129_100738.txt`。本机当次实测的绝对路径只记于该日志与交付报告，未写回规则文件。
70. **2026-11-29（第二轮：全链路跨机化——bootloader 构建链与主机侧诊断脚本一并改造）**：所有者要求“全部改成跨机可运行方式”，据此把剩余带单机假设的运行路径全部改为运行期探测：
    - **`AI_RULES.md`**：第 13 章由“唯一活跃 app 工程”扩为“活跃 app 工程 + 配套活跃 bootloader 工程”（bootloader 仅允许维护自编源码与构建链，不得动第三方库/分区/容量）；第 16 章第 7 条细化主机侧脚本口径（`host_diag` 串口用 `serial.tools.list_ports` 自动枚举并优先 ST-Link VCP、`--port` 显式优先、CubeProgrammer 探测推迟到实际复位以便 `--no-reset` 在未装 CLI 的主机可用、Git 兜底含 Linux/macOS 目录）；第 16 章第 9 条明确 `gen_version:` 判据只适用 app（bootloader 无此钩子，只判裸镜像）。
    - **活跃 bootloader 构建链**：AfterMake 原为“名称留空 + 槽 2 启用”（钩子从未执行，`bootload.bin` 停在 2026-11-12、axf 曾被写成 1 字节）；改为 `RunUserProg1=1`/`RunUserProg2=0` + `cmd /c convert.bat`；`convert.bat` 重写为“注册表 64/32 位视图 → 安装根 `dir /b /s` 递归 → PATH”探测式并转 ASCII+CRLF，保留 `--bincombined`（双装载域，改 `--bin` 会产出目录）。
    - **`host_diag` 四个脚本**：`--port` 由固化 `COM2` 改为默认自动枚举并优先 ST-Link VCP（本机实测 `COM2`=STLink VCP、`COM1`=CH340，自动落到 `COM2`）；`PROGRAMMER_GLOBS` 补 Linux `/opt/st/stm32cube`、`/usr/local/STMicroelectronics` 与 macOS `.app` 内 bin；探测由模块导入期改为复位调用期；`capture_frame.py` 默认输出改为脚本目录；`py_compile` 全部通过。
    - **清理**：删除 `MDK-ARM/build_logs` 下 8 个含盘符路径的旧扫描脚本（`_t.py`、`scan_*.py`），按第 6 章第 6 条不留在仓库内。
    - **回归证据**：bootloader 完整 Rebuild `0 Error(s), 0 Warning(s)`，`Program Size: Code=60932 RO-data=2240 RW-data=272 ZI-data=46440`，`After Build - User command #1: cmd /c convert.bat` 实跑并生成 `bootload.bin`（65536 字节，时间戳随本次构建刷新），日志 `MCU_Bootloader/targetBoard_G5_TRI_A1_20260915/MDK-ARM/build_logs/toolchaincheck_20261129_101737.txt`；app 侧沿用第 69 条 Rebuild 证据（构建链代码未再改动）。

71. **2026-11-29（源码审计落地：第 5 章 #define 全量对齐 + 第 14 章 RTC 口径确认，第 17 章查明 CLI 官方源未改动）**：按现行规格对 app 与 bootloader 全部 102 个自编源码做审计后，所有者拍板三项处置：
    - **第 5 章全量对齐**：按“连续 `#define` 块内数值起始列对齐到块内最长宏名 + 1 空格、数值与 `//` 注释间留一个空格”机械整改 31 个文件、2036 行；整改后 `git diff --ignore-all-space` 为空（源码侧只剩空白差异），证明**纯空白改动、零逻辑变化**，控件数字 ID 与对外函数签名未动；函数式宏（`#define NAME(` 形式）的宏名-括号邻接关系逐文件比对无变化。
    - **第 14 章 RTC 口径**：明确为“退出 READY 回待机那一刻”，不是停光瞬时；本节第 1 条补充该消歧说明，固件实现（`listTreatmentPendingCapture()` 退出 ready 盖章）无需改动。
    - **第 17 章查明澄清**：`lib/cli/FreeRTOS_CLI.c/h` 与 FreeRTOS 官方 `FreeRTOS-Plus-CLI`（V202212.00，main 分支）源码**除空白排版外逐字一致**（规范化比对长度均 10777/4596 字符、结果 True）；`FreeRTOS_CLIRegisterCommandStatic` 是官方 `configSUPPORT_STATIC_ALLOCATION` 分支自带 API，非自研扩展，故**不存在需移出的扩展**，文件保持官方原样即可；所有者随后明确授权把第 17 章第 2 条条文改为“官方源保持官方版本原样（允许随官方版本升级），禁止在官方文件内加入自研 API / 结构”，`AI_RULES.md` 已按此更新。
    - **回归证据**：app 与 bootloader 各做一次 AC5 完整 Rebuild，均 0 Error，Program Size 与基线一致；日志见两工程 `MDK-ARM/build_logs/`。

72. **2026-11-29（U 盘公共能力上移、热拔插、导出介质校验并入进度条、原子导出与业务互斥）**：所有者要求把 `sPlcCli.c`/`sPlcDisk.c` 的公共部分上移、板级只留端口适配，并补齐换盘/重新插入、导出前介质校验、原子导出和导出与 CLI 磁盘命令的互斥。
    - **公共能力上移**：新增产品级 `sPlcPort/sPlcCli.c`（EPROM/RTC/BKRAM 命令与产品命令注册 `CliProductInit`）与 `sPlcPort/sPlcDisk.c`（dir/cd/pwd/type/copy/del/ren/mkdir/rmdir/disk 全部语义）；板级仅保留 `sPlcCliPort.c`（调试串口中断/字符队列 + `led_ctrl`/`dac_set`）与 `sPlcDiskPort.c`（MSC 在位、共享卷挂载重试、卷根）。`sPlcDiskPort.h` 固化四个端口函数；工程文件同步替换路径并加入新文件。
    - **热拔插**：`fatfs.c` 新增挂载代次计数与 `USBH_FatFsInvalidate()`，`USB_HOST/App/usb_host.c` 在 FS 口 `HOST_USER_DISCONNECTION` 与 `HOST_USER_CONNECTION` 调用失效；挂载期间发生拔插时本次挂载结果作废并返回 `FR_NOT_READY`，换盘/重新插入后下一次挂载强制重新枚举，不再复用旧卷缓存。
    - **导出介质校验并入进度条**：`treatmentLogSaveToUdisk` 先确认 U 盘在位、挂载、剩余空间可容纳“表头 + 全部病历单行最坏 512 字节”，校验过程占 0–20%（0/5/10/20%）；写入段改为 `20 + written * 80 / count`（上限 99%），原子改名完成后到 100%。4.5 正文同步为两段映射，`TREATMENT_USB_EXPORT_PRECHECK_END = 20`。
    - **原子导出**：写 `/treatment_v1.tmp`，关闭成功后将旧 `/treatment_v1.csv` 转为 `.bak`，临时文件改名为正式文件成功后再删备份；改名失败恢复旧文件；任何写入失败只删除临时文件，正式文件保持原样。下次导出挂载成功后，若正式文件缺失而 `.bak` 存在，先把 `.bak` 恢复为正式文件名，覆盖断电落在两次改名之间的窗口。
    - **业务互斥**：新增 `sPlcPort/sPlcUsbLock.c/h` 递归互斥量，导出整段持有，CLI 磁盘命令每次执行前非阻塞取锁；导出最多等 3 秒，冲突时按 `USB BACKUP FAILED` 提示，CLI 冲突时提示 `USB busy`。`dir`/`type` 流式命令跨多次回调保持锁，命令结束释放。
    - **bootloader 回归**：共享的 `sPlcEprom_SPI.c` 的 RTOS 锁改为按 `CONFIG_BOOTLOADER_BUILD` 条件编译（bootloader 工程新增该宏），无 RTOS 构建下锁为空实现，修复 bootloader 因缺 `FreeRTOS.h` 无法编译的回归。
    - **验证口径**：app 与 bootloader 均完成 AC5 完整 Rebuild；实机 COM2 已验证命令注册、`disk`、`dir`/`type` 流式锁释放、中文 `mkdir`/`cd`/`pwd`/`rmdir` 与中文 `type`。**U 盘热拔插（物理拔出、换盘、重新插入）尚未验证**；HMI 导出进度条、导出与 CLI 并发时序、断电原子性待所有者上板确认。

73. **2026-12-01（性别选择由"下拉菜单 + 文本回显"改为"男/女两键互斥"，规格改写；本轮只改规格不动代码）**：所有者要求三页性别选择改为两个互斥按键（男、女），原性别菜单与性别文本控件全部删除。本次为规格层修订，逐项落实如下。
    - **规格改写落点**：文首交互总纲第 5 条（原"三个性别键保持 `button_type = 4`、由 `NotifyMenu` 处理"整条替换为两键互斥口径）；5.6 控件表（删 `GDDC_PAGE_VERIFY_TREATMENT_TEXT_GENDER`（9）与 `GDDC_PAGE_VERIFY_TREATMENT_MENU_GENDER`（20）两行，`KEY_GENDER`（33）改为 `KEY_MALE`（33）/`KEY_FEMALE`（34）两行）、输入流程第 2 条、屏幕工程约束、第 5 条"已有患者路径"、第 6 条"性别两键分工"、清空口径与"三键弹起基线"（明确两键不列入 `listTreatmentReleaseVerifyKeys()`）；12.2 互锁放开"性别菜单键除外"例外（两键已并入瞬变互斥管理）；13.5 新增第 4 条（编辑页两键规则）；17.4 重写为"全局编码 + 两键互斥 + ASCII 图形约束 + 进入页面刷新 + 冷加载兜底 + 注册页清空"六条；17.7 删除"点性别键弹菜单"路径。
    - **协议与编码口径（新增强制）**：性别仍为 `MALE = 1`/`FEMALE = 2`/`0 = 未选择`，CSV 仍按 `Male`/`Female` 字符串解析，数据层零变化；两键为瞬变按钮（`button_type = 0`、`button_style = 0`），选中态由固件 `SetButtonValue(选中键,1)`＋`SetButtonValue(另一键,0)` 表达，任一时刻最多一键按下，`gender = 0` 时两键均弹起；键面文字只用 ASCII `Male`/`Female`，`●`/`○` 必须做成按键两态图片而非下发文本（《AI_RULES.md》第 1 章）。
    - **落地结果（代码）**：`treatmentHmi.c` 新增 `dcHmiGenderKeysShow`/`dcHmiPatientPageGenderShow` 两个静态刷新助手与对外入口 `listTreatmentGenderSelect`（声明入 `treatmentHmi.h`）；`dcHmiShowTreatmentCommon`、`listTreatmentClearVerifyFields`、`listTreatmentClearRegisterFields`、`listTreatmentRefreshVerifyDisplay`、`listTreatmentDoEditPatient` 全部改按两键刷新，`TEXT_GENDER` 文本下发分支删除；`dcHmiApp.c` 的 `NotifyMenu` 性别分支删除（保留空回调与参数 `(void)` 抑制告警）；`dcHmiNotifyButton.c` 在 `GDDC_PAGE_EDIT_PATIENT`/`GDDC_PAGE_REGISTER_PATIENT`/`GDDC_PAGE_VERIFY_TREATMENT` 三个分支各新增 `KEY_MALE`/`KEY_FEMALE` case（`state=1` 调 `listTreatmentGenderSelect` 后 `treatmentReleaseButton`，不清按下态）；核对页已有患者路径在渲染时对两键 `SetControlEnable(...,0)` 只读。
    - **落地结果（屏幕工程）**：`dcHmiRes.h` 拼写 `GDDC_PAGE_EDIT_PATINET_KEY_FEMALE` 更正为 `GDDC_PAGE_EDIT_PATIENT_KEY_FEMALE`；`GDDC_PAGE_EDIT_PATIENT.tft`/`GDDC_PAGE_REGISTER_PATIENT.tft` 的 `KEY_MALE`（22）/`KEY_FEMALE`（23）由 `button_type = 4` 弹出菜单键改为 `button_type = 0`、`popup_menu_id = 0`、`input_text_id = 0`，键面文字改为 `Male`/`Female`；`GDDC_PAGE_VERIFY_TREATMENT.tft` 删除 `MENU_GENDER`（20）/`KEY_GENDER`（33）/`TEXT_GENDER`（9），新增 `KEY_MALE`（33，x=34,w=220）/`KEY_FEMALE`（34，x=256,w=228），`y=205,h=43`，均为瞬变按钮。三页两键的 `font_color_down` 统一为 `51;204;51`（按下态文字变绿），作为两态图片到位前的临时选中提示。三个 `.tft` 均通过 XML 解析校验。**仍缺美工件**：17/18/22 页背景图与按键两态图（空心/实心圆）尚未更新，当前只有"文字变绿"能区分选中，背景上的圆点仍需美工重做。
    - **验证状态**：AC5 完整 Rebuild 通过——0 Error、2 Warning（`usbh_cdc.c` 固定基线），Code=281168、RO=199824、RW=1708、ZI=128256，hex 正常生成；日志 `MDK-ARM/build_logs/rebuild_gender_keys.log`。**尚未烧录**：页面 22 的新键位与选中图形需先在 VisualTFT 重新编译并下载屏幕工程（当前屏内仍是旧控件），否则固件与屏幕枚举不一致，故本轮不刷 APP；两键互斥手感、选中图形保持、已有患者只读与冷加载重发待所有者上板确认。

    - **设计依据**：`Doc/文字规格表.csv` 的设计稿已按两键绘制（08 术后核对记录 `○  Male`/`○  Female`；09 编辑患者资料 `○  Male`/`●  Female`），与本次规格一致；本次未改动该表。
    - **验证状态**：本轮零代码改动、未编译未上板；两键互斥手感、选中图形与冷加载保持待代码迁移完成并烧录屏幕后由所有者确认。

74. **2026-12-02（治疗核对页拆分为 NEW/USER 两页，规格整块重写；本轮只改规格不动代码）**：所有者将原唯一核对页 `GDDC_PAGE_VERIFY_TREATMENT` 拆为两页——`GDDC_PAGE_VERIFY_TREATMENT_NEW`（22，未选患者→现场新建患者并保存记录）与 `GDDC_PAGE_VERIFY_TREATMENT_USER`（23，已选患者→只读展示并归其名下追加记录）；`GDDC_PAGE_DISCARD_TREATMENT` 顺延为 24、`GDDC_PAGE_READY` 顺延为 25，其后 OPTION…POWEROFF 整体 +1（37 收尾）。5.5–5.8 整块改写（退出 ready 由 `listTreatmentPrefillSelectedPatient()` 返回值选页；NEW 页姓名/年龄/性别三项必填、性别男/女两键互斥、ID 显示 `AR %04u`；USER 页全只读、合并行 `AR %04u - %u years - Male/Female`、资料缺失显示 `--` 并禁用 SAVE、Manage 键可查看/删除、CLOSE 按 `recordReturnPage` 回 23 并重读）。所有者拍板：①取消“每患者 10 条上限”（全局满额按落盘失败处理，USER 页 SAVE 不因患者条数置灰）；②USER 页 Manage 键保留，可查看和删除；③（当日再修正，见 #75：USER 页不设“资料不完整”分支，SAVE 永不禁用）；④NEW 页 MSG 置于页面底部。同步改文首、13.4 CLOSE 出口、第十六节（12 页）、16.5、17.1 注与 17.4 性别两键。
    - **屏幕侧已完成**：`vTFT_HMI/GDDC_PAGE_VERIFY_TREATMENT_NEW.tft`（MSG id=10）、`GDDC_PAGE_VERIFY_TREATMENT_USER.tft`（MSG id=8、MANAGE id=23）、`dwLaser.tftprj` 页面顺序、`output/DefineID.h`；`dcHmiRes.h` 宏已同步（NEW：ID=1/NAME=2/AGE=3/TIME=4/ENERGY=5/OUTTIME=6/POWER=7/SCHEME=8/MSG=10/SAVE=20/DISCARD=21/SELECT=22/MALE=23/FEMALE=24；USER：NAME=1/ID_YEAR=2/TIME=3/ENERGY=4/OUTTIME=5/POWER=6/SCHEME=7/MSG=8/SAVE=20/DISCARD=21/SELECT=22/MANAGE=23）。
    - **遗留**：USER 页 MANAGE 键 `text_state_up/down` 磁盘值仍为 `DISCARD_RECORD`，因 `show_text_state = 0` 不渲染，经所有者确认不构成误操作、无需再改；两页底图烤死示例值（`AR 0011`、`167.9 J`、`10 records saved…`、`Gender/Age Optional`）需美工重画，固件不改图。
    - **验证状态**：本轮只改规格文件，代码零改动、未编译未上板；旧页宏与旧控件号仍分布在 5 个文件约 42 行，待后续迁移。

75. **2026-12-02（性别两键 `button_type` 口径改为“以屏幕工程为准”；取消 USER 页“资料不完整禁用 SAVE”分支）**：所有者拍板两条。①**按键类型不反向改屏**——规格原写性别两键 `button_type = 0`，而三页 `.tft` 实际为 `1`；按项目规则（大彩手册有错、不得改大彩屏工程按键类型）与“以手动修改的大彩按键配置为优先”，文首总纲第 5 条与 17.4 改为：强制项只保留 `button_style = 0`（瞬变，松开由屏幕补发 `state = 0`），`button_type` 以屏幕工程手动配置为准（当前为 `1`），任何 AI 不得为对齐规格去改屏幕按键类型。②**USER 页资料必然完整**——姓名/年龄/性别在 NEW 页是必填项，未填不得建患者，故 USER 页不存在“资料不完整”的正常路径；删除 `Patient data incomplete, please complete it in Manage Records.` 提示与“禁用 SAVE”条款，5.5 第 4 条、5.7 第 3 条、5.7 第 8 条同步改为：SAVE 永不禁用、不置灰、不隐藏；仅保留 `age = 0`/`gender = 0` 的防御性 `--` 渲染（配合“升级全片 EPROM 清除、无存量旧数据”，该分支实际不触发）。
    - **定格口径**：资料完整性由 5.6 第 2 条三项必填保证；USER 页职责只有只读展示与追加记录。
    - **验证状态**：仅改规格文件，代码未动、未编译未上板。

76. **2026-12-02（核对流程只允许 SELECT 已有患者；NEW 页“患者已建、记录未存”锁死三项输入）**：所有者拍板两项行为口径，纯规格修订、代码未动。
    - **核对流程禁新建（口径 A）**：5.6 第 5 条删除“核对页 → 列表页 → `GDDC_PAGE_LIST_TREATMENT_KEY_CREATE_NEW` → 注册页 18 → 再选中”的绕行路径，改为 `verifySelectMode = 1` 期间该键 `SetControlEnable(...,0)` 禁用，核对只允许 `SELECT` 已有患者；5.7 第 5 条同步删除新建分支；17.1 注补“核对模式禁新建、注册页与核对流程无关”。现场新建患者的唯一入口仍是 NEW 页本页三项录入。
    - **落盘失败锁定态（口径 B）**：5.5 第 5 条新增——NEW 页 `treatmentPatientCreate` 成功、`treatmentEpromAddToPatient` 失败时，患者已真实落盘，其资料即为最终资料，故对 `TEXT_NAME`（2）/`TEXT_AGE`（3）/`KEY_MALE`（23）/`KEY_FEMALE`（24）下发 `SetControlEnable(...,0)` 锁死，页面不切、患者不改写，`KEY_SAVE_RECORD`（20）仍可用、重试只追加记录；`treatmentPatientCreate` 本身失败（`id` 仍为 0）不锁输入。5.6 第 7 条补“进入/冷加载无条件恢复四项使能”，防止锁定态被带入下一次进入。
    - **锁定态的放弃与改选（2026-12-02 所有者拍板，方案②）**：`KEY_DISCARD_RECORD`（21）与 `KEY_SELECT_TREATMENT`（22）在锁定态下保持可用、不禁用；离开本页（切列表页或回待机）之前，若 `treatmentLog.id != 0` 且 `treatmentGetRecordCountForPatient(id) == 0`，先 `treatmentPatientDelete(id)` 级联删除，杜绝“0 条记录的患者”；删除失败不阻断导航，残留留待管理流程手工删除。5.5 第 5 条新增对应条目，5.6 第 5/6 条同步该清理时序。
    - **验证状态**：仅改规格文件，代码未动、未编译未上板。

77. **2026-12-02（22/23 双页固件落地 + 规则文件第二轮清理）**：把第 74–76 条定下的口径一次性落到固件，并清理规则文件矛盾。固件侧（`treatmentHmi.c/.h`、`dcHmiNotifyButton.c`、`dcHmiNotifyText.c`、`dcHmiApp.c`）：`listTreatmentVerifyAfterLaser` 按预填结果分流 22/23；渲染、按键基线、清空按页分派（22 三键、23 四键）；SAVE 按页分派（23 只追加、22 校验→建患者→追加，建患者成功而记录失败锁四项输入、重试只追加）；新增 `listTreatmentVerifyManage`（23→15，`recordReturnVerify=1`），记录页 CLOSE 重读患者回 23、患者被删回 22；放弃/改选按方案②在离开前级联删除 0 记录患者；删除注册页 `verifySelectMode` 绕行分支，`enterListTreatmentPage` 在核对模式禁用 `CREATE_NEW`；`treatmentIsLockPage` 改 12 页。规则文件侧：`AI_RULES.md` 0.1 增第 14 章委托例外、第 2 章示例换 22/23 宏、第 8 章改“逐项授权下改 `.tft`”、第 9 章增“按键类型不得改”、头注日期更新；质量门改 12 页/性别两键/宏归属；规格 5.4 改注册页链路、5.5 去“持久”措辞、17.2 重写三种出口、§七编译判据指向第 12 章、`sortedIndex` 改 4642 字节；10 份停止维护说明统一为 `AI_RULES.md` 唯一权威 + `master` 停止维护。
    - **验证状态**：AC5 完整 Rebuild 通过——0 Error、2 Warning（`usbh_cdc.c` #225-D 固定基线，自编零警告），Code=282284、RO=199824、RW=1708、ZI=128256，hex 正常生成，日志 `targetBoard_G5_TRI_A1_20260915/MDK-ARM/build_logs/verify_split_rebuild.log`。编译级验证，22/23 页触摸与显示待上板确认。

78. **2026-12-02（列表页容量改为进度条，删除容量文本控件）**：所有者要求把列表页病历容量从文本改为进度条，理由是 `P:患者数/R:记录数` 无法直观看出“还能存多少”。屏幕工程侧 `GDDC_PAGE_LIST_TREATMENT.tft` 已建 `GDDC_PAGE_LIST_TREATMENT_PROGRESS_CAPACITY`（id=50，`progress`，0–100，`show_text=1`，`enable_sliding=0`，166×24 @ 29,20），`dcHmiRes.h` 中 `TEXT_CAPACITY`（16）改为注释，新增 `PROGRESS_CAPACITY 50`；固件侧删除 `treatmentHmi.c` 三处 `TEXT_CAPACITY` 引用（刷新、进页清空、旧新建路径清空），改在 `refreshListTreatmentDisplay()` 末尾按 `(CONFIG_EPROM_TREATMENT_SIZE - treatmentGetFreeBytes()) * 100 / CONFIG_EPROM_TREATMENT_SIZE` 计算已用率并 `SetProgressValue` 下发，向下取整、钳 0–100；同时删除因此变空的 `recordCount` 局部变量。正文规则见新增第十八节，文首控件说明补进度条口径。
    - **验证状态**：AC5 完整 Rebuild 通过——0 Error、2 Warning（`usbh_cdc.c` #225-D 固定基线，自编零警告），Code=282268、RO=199824、RW=1708、ZI=128256，hex 正常生成，日志 `targetBoard_G5_TRI_A1_20260915/MDK-ARM/build_logs/capacity_progress_20261202_215317.log`。进度条实际填充长度与数值字体可读性待所有者上板确认。

79. **2026-12-02（删除新建病历旧路径死代码）**：所有者确认上板功能正常后，要求删除已无活入口的旧“编辑页新建”链路。`treatmentHmi.c` 删除 `listTreatmentCreateStart()`（唯一进入 `GDDC_PAGE_EDIT_PATIENT` 非更新模式的入口，`CREATE_NEW` 早已改走注册页 18 后无人调用）、`listTreatmentCreateConfirm()`（编辑页 OK 的追加记录分支）、`listTreatmentCreateCancel()`（编辑页 CANCEL 的返回列表分支）及仅供其判断模式的 `listTreatmentIsEditPatientMode()`；`dcHmiNotifyButton.c` 的 `GDDC_PAGE_EDIT_PATIENT` OK/CANCEL 分支删去 `if(listTreatmentIsEditPatientMode())` 二选一，直接调用 `listTreatmentEditPatientConfirm()`/`listTreatmentEditPatientCancel()`（该页现在只有一个用途：更新既有患者资料）；`treatmentHmi.h` 删除上述四个声明，段落注释改为“编辑页 17 仅用于更新既有患者，不再承担新建”。`editPatientMode` 变量与 `listTreatmentEditPatientConfirm()` 内 `== 0` 防御守卫保留，不改变运行行为。
    - **验证状态**：AC5 完整 Rebuild 通过——0 Error、2 Warning（`usbh_cdc.c` #225-D 固定基线，自编零警告），Code=281836（较改前 −432）、RO=199824、RW=1708、ZI=128256，hex 正常生成，日志 `targetBoard_G5_TRI_A1_20260915/MDK-ARM/build_logs/deadcode_cleanup_20261202_*.log`。