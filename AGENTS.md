# AGENTS.md — AI 智能体入口（先读规则再改动）

> 本文件仅为 AI 智能体进入本仓库的入口，不维护具体规则与摘要。
> 做任何修改、编译、提交之前，必须先完整阅读仓库根目录 `AI_RULES.md` 并严格遵守；规则以 `AI_RULES.md` 为唯一权威，本文件与其冲突时一律以 `AI_RULES.md` 为准。

- 开发主线：`master` 为唯一主线；`run_treatment` 已合并并永久冻结（冻结点 tag `frozen/run_treatment`），不再提交。
- 维护工程集合以 `AI_RULES.md` 第 13 章 13.1 为唯一权威（现含主力板 `MCU_Application/targetBoard_G5_TRI_A1_20260915` 与 RASPI 系列工程及其板级层；M450 app 目录已改名 `targetBoard_M450_RASPI_1V0`、`targetBoard_M450_RASPI_2V0`，新增 `targetBoard_M450_RASPI_3V0` 占位目录；boot 侧 2V0 已改名入库为 `MCU_Bootloader/targetBoard_M450_RASPI_2V0`）；集合外工程停止维护、禁止修改。`targetBoard_M450_RASPI_1V0`（app 与 boot 两侧）于 2026-12-31 起随 app 侧一起暂时停止维护，不属本维护集合。
- 维护状态表见 `AI_RULES.md` 13.1：`EC_Application/`（永久停更并废弃）、`vTFT_Bootload/`（永久停更未废弃）、`targetBoard_G5_A0`/`targetBoard_G5_A1`/`targetBoard_G5_TRI_A1`（app 与 bootloader 两侧）、`targetBoard_M450_RASPI_1V0`（app 与 bootloader 两侧，boot 侧于 2026-12-31 自旧名改名）、`targetBoard_G9_A1`/`targetBoard_G9_TRI_A1_RASPI`/`targetBoard_M12_A1`（app 与 bootloader 两侧；`MCU_Application/targetBoard_M12_A1` 与已废弃 `EC_Application/targetBoard_M12_A1` 区分）为暂时停止维护——这些对象 AI 每次无需扫描其目录内容，保留文件不删除、不修改；主力板仍为 `targetBoard_G5_TRI_A1_20260915`。
- 网络代理：见 `AI_RULES.md` 0.6（按机器配置，不入库；仓库内不记录代理地址与端口，也不假定其他电脑同样可用）。
- HMI 交互规格：`MCU_Application/Doc/病历列表页UI规格.md` 是全硬件板通用的病历 HMI 交互单一事实源（通读范围见 `AI_RULES.md` 0.2 第 10 项、效力见 0.3（裁决顺序）；与 `AI_RULES.md` 冲突时以后者为准）。
- 总线驱动规范：`MCU_Application/Doc/SPI与I2C总线驱动开发规范.md` 是 I2C/SPI 外设驱动接入 `sPlcBus` 的通用规范（分层职责、公共接口、板级注册、器件驱动范式与接入检查清单）；新增或迁移 I2C/SPI 器件按此执行。
- 工程质量门：`MCU_Application/Doc/工程质量门检查清单.md`（全硬件板通用）是各质量门的检查清单；改动后按其条目逐项核对（判据见 `AI_RULES.md` 第 12 章及各领域章，时点数字以最新构建日志与 `.map` 实测为准）。
- 速查卡与工具入口：`AI速查卡.md` 是页面ID/控件ID/数据模型/DM地址/CLI命令/编译口径的一页事实索引（非规则，冲突以 `AI_RULES.md` 为准）；构建/烧录/串口 CLI/现状汇总的工具口径见 `AI_RULES.md` 0.2 第 7–8 项与第 16 章（正式烧录/交付/提测/发布用 `tools/deploy.ps1 -Mode Full`；增量构建后烧录仅限排障，见 `AI_RULES.md` 0.2 第 8 项与 12.3）。高效协作（任务隔离/输出最小化/批量构建）见 `AI_RULES.md` 0.2 第 5–9 项。
- 规则变更只在 `AI_RULES.md` 进行，本文件不重复细则。
- 本地 AI 交叉复核：规则文件审核与按规则做的全面代码审计，必须按 `AI_RULES.md` 第 25 章送当次实际接入并实测可用的复核模型取得复核结论（模型 ID、端点、窗口以当次实测为准；不一致项再用 ≥3 个不同模型升级），入口 `tools/ai_review.ps1`，API Key 不入库（在本机仓库外配置）。
- 规格取用加速与多 Agent：开工先跑 `tools/rules_index.ps1` 生成章节索引与切片（`out/rules_index/`，不入库），按行区间定点精读；并行通读须留覆盖清单、写者唯一，细则见 `AI_RULES.md` 第 26 章。
