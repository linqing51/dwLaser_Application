# AGENTS.md — AI 智能体入口（先读规则再改动）

> 本文件仅为 AI 智能体进入本仓库的入口，不维护具体规则与摘要。
> 做任何修改、编译、提交之前，必须先完整阅读仓库根目录 `AI_RULES.md` 并严格遵守；规则以 `AI_RULES.md` 为唯一权威，本文件与其冲突时一律以 `AI_RULES.md` 为准。

- 开发主线：`master` 为唯一主线；`run_treatment` 已合并并永久冻结（冻结点 tag `frozen/run_treatment`），不再提交。
- 维护工程集合以 `AI_RULES.md` 第 13 章 13.1 为唯一权威（现含主力板 `MCU_Application/targetBoard_G5_TRI_A1_20260915` 与 RASPI 系列 8 个工程及其板级层）；集合外工程停止维护、禁止修改。
- 网络代理：见 `AI_RULES.md` 0.6（按机器配置，不入库；仓库内不记录代理地址与端口，也不假定其他电脑同样可用）。
- HMI 交互规格：`MCU_Application/Doc/病历列表页UI规格.md` 是全硬件板通用的病历 HMI 交互单一事实源（通读范围见 `AI_RULES.md` 0.2 第 10 项、效力见 0.3（裁决顺序）；与 `AI_RULES.md` 冲突时以后者为准）。
- 工程质量门：`MCU_Application/Doc/工程质量门检查清单.md`（全硬件板通用）是各质量门的检查清单；改动后按其条目逐项核对（判据见 `AI_RULES.md` 第 12 章及各领域章，时点数字以最新构建日志与 `.map` 实测为准）。
- 速查卡与工具入口：`AI速查卡.md` 是页面ID/控件ID/数据模型/DM地址/CLI命令/编译口径的一页事实索引（非规则，冲突以 `AI_RULES.md` 为准）；构建/烧录/串口 CLI/现状汇总的工具口径见 `AI_RULES.md` 0.2 第 7–8 项与第 16 章（烧录一律 `tools/deploy.ps1 -Mode Full`）。高效协作（任务隔离/输出最小化/批量构建）见 `AI_RULES.md` 0.2 第 5–9 项。
- 规则变更只在 `AI_RULES.md` 进行，本文件不重复细则。
- 三方模型会诊（至高规则）：规则文件审核与按规则做的全面代码审计，必须由豆包 + `qwen4-35b-a3b`（公网 `47.122.104.97:8081`）+ `qwen3.8-flash-next-iq3_s`（公网 `47.122.104.97:8080`）三方独立会诊，逐条（含改进建议）一致才成立；不一致按条复合至一致，3 轮未决交所有者裁决，不得以多数票或单方结论收口；两台本地模型一律经公网 IP 连接（`-AllowLan` 才回退内网）；入口 `tools/audit_consensus.ps1`（单模型底层 `tools/ai_review.ps1`），细则见 `AI_RULES.md` 0.9 与第 25 章；API Key 不入库（在本机仓库外配置）。
- 规格取用加速与多 Agent：开工先跑 `tools/rules_index.ps1` 生成章节索引与切片（`out/rules_index/`，不入库），按行区间定点精读；并行通读须留覆盖清单、写者唯一，细则见 `AI_RULES.md` 第 26 章。
