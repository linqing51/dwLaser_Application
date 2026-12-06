# AGENTS.md — AI 智能体入口（先读规则再改动）

> 本文件仅为 AI 智能体进入本仓库的入口，不维护具体规则与摘要。
> 做任何修改、编译、提交之前，必须先完整阅读仓库根目录 `AI_RULES.md` 并严格遵守；规则以 `AI_RULES.md` 为唯一权威，本文件与其冲突时一律以 `AI_RULES.md` 为准。

- 开发主线：`master` 为唯一主线；`run_treatment` 已合并并永久冻结（冻结点 tag `frozen/run_treatment`），不再提交。
- 唯一活跃工程：`MCU_Application/targetBoard_G5_TRI_A1_20260915`；其余电路板工程停止维护、禁止修改。
- 网络代理（按机器配置，不入库）：需要经代理访问外网时，在本机用 `git config --global http.proxy` / `https.proxy` 自行设置；仓库内不记录代理地址与端口，也不假定其他电脑同样可用。
- HMI 交互规格必读：`MCU_Application/Doc/病历列表页UI规格.md` 是全硬件板通用的病历 HMI 交互单一事实源；每次检测、审核或维护规则文件（含 `AI_RULES.md`）时，必须同时完整阅读该文件后再开展检查或改动；其与 `AI_RULES.md` 冲突时一律以 `AI_RULES.md` 为准。
- 工程质量门必查：`MCU_Application/Doc/工程质量门检查清单.md`（全硬件板通用）是构建、内存、FRAM、HMI、证据与提交各质量门的检查清单；每次改动后按其条目逐项核对，全部通过才算完成，时点数字以最新构建日志与 `.map` 实测为准。
- 开工先看速查卡：`AI速查卡.md` 是页面ID/控件ID/数据模型/DM地址/CLI命令/编译口径的一页事实索引（非规则，冲突仍以 `AI_RULES.md` 为准）；构建统一走 `tools/build.ps1`（`-Mode Inc` 迭代、`-Mode Full` 交付），现状汇总走 `tools/ctx.ps1`；串口 CLI 一行调用走 `tools/cli_serial.ps1`，构建+SWD 烧录+复位一条龙走 `tools/deploy.ps1`。高效协作（任务隔离/输出最小化/批量构建）见 `AI_RULES.md` 0.2 第 5–9 条。
- 规则变更只在 `AI_RULES.md` 进行，本文件不重复细则。
