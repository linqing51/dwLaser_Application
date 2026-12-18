# 待办：屏幕工程 STANDBY_MP 删除 与 NEW/REGISTER 底图必填提示（2026-12-18 登记）

> 本文件登记需所有者在 VisualTFT 中手工完成的屏幕工程事项。按 AI_RULES 第 9 章，AI 未获授权不改动屏幕工程文件，只做只读核对与待办登记。

## 一、R6-Q2：删除废弃页 GDDC_PAGE_STANDBY_MP

- 背景：2026-12-18 所有者裁决确认 `vTFT_HMI/GDDC_PAGE_STANDBY_MP.tft` 废弃（`MainApp/dcHmiRes.h` 无对应页面宏、固件未引用，画布 800×600 与其余 1024×600 不一致，引用 5 张缺失图，控件名含 `GDDC_PAGC_` 拼写错误）。
- 待办（所有者操作）：
  - [ ] 在 VisualTFT 工程中删除 STANDBY_MP 页面及其工程登记；
  - [ ] 确认删除后 `dwLaser.tftprj` 页面顺序与 `dcHmiRes.h` 页号映射仍一致（9.5 机检 PAGEMAP）；
  - [ ] 重新编译屏幕工程并下载。
- AI 侧：不删除、不移动该 tft 文件；废弃结论已登记于 AI_RULES 9.1 与《病历列表页UI规格.md》附录 B 第 1 条。

## 二、N-27：NEW/REGISTER 两页底图「Optional」改为必填提示

- 核对结论（2026-12-18，AI 解包核对）：**两页底图均未改，仍为 Optional**。
  - NEW 页（页面 23 `GDDC_PAGE_REVIEW_TREATMENT_NEW`）：底图 `vTFT_HMI/Images/P23/23_GDDC_PAGE_REVIEW_TREATMENT_NEW_0.png` 仍显示 `Gender    Optional`、`Age    Optional`；
  - REGISTER 页（页面 18 `GDDC_PAGE_REGISTER_PATIENT`）：底图 `vTFT_HMI/Images/P19/18_GDDC_PAGE_REGISTER_PATIENT_0.png` 同样仍显示 `Gender    Optional`、`Age    Optional`；
  - 两 tft 内无 "Optional" 文本控件字段，提示文字烤在底图图片中；《文字规格表.csv》第 134/135、177/178 行仍登记为 Gender/Age Optional。
- 规则口径：《病历列表页UI规格.md》5.6（第 290 行）规定姓名/年龄/性别**三项均为必填**，底图 `Optional` 字样必须改为必填提示，本页不得出现“可选”语义；固件侧三项校验（姓名非空、年龄 1–150、性别男/女）已生效。
- 待办（所有者操作）：
  - [ ] 在 VisualTFT 中重画两页底图，将 Gender/Age 的 `Optional` 提示改为必填提示（如 `*` 或 `Required`，风格与 Patient name 旁的 `*` 一致）；
  - [ ] 同步更新《文字规格表.csv》对应行的文字规格；
  - [ ] 重新编译屏幕工程并下载；
  - [ ] 完成后通知 AI 做修订后核对并收口 N-27。
- AI 侧：不直接改屏幕工程与底图。
