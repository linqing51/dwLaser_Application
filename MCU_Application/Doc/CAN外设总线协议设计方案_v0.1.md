# 治疗仪 CAN 外设总线协议设计方案（v0.1 规划稿）

> 状态：规划定案前讨论稿，**不含代码改动**。
> 依据硬件版本：`MCU_Application/targetBoard_G5_TRI_A1_20260915/原理图/SCH_Schematic_2026-12-13.pdf`（8 页，现行有效版）。
> 依据软件基线：`MCU_Application/targetBoard_G5_TRI_A1_20260915`（STM32F405RGT6 + FreeRTOS/CMSIS-OS2 + sPlcPort 共享层）、`MCU_Bootloader/targetBoard_G5_TRI_A1_20260915`。
> 本文件只回答两件事：**这套协议以后能走多远**，以及**为了走远，现在板子和固件骨架必须先定死哪些东西**。
> 配套实施规范：`MCU_Application/Doc/CAN外设节点通信协议_v1.0.md`（字节级外设节点/主机通信实现手册，其它 AI 可直接照此实现两端通信软件；本文保留设计论证、裁决与实测记录）。

### 0.0 已裁决输入（2026-12-22，所有者）

| 项 | 裁决 | 对协议的直接影响 |
|---|---|---|
| 供电 | **24 V / 全口 1.5 A（36 W）**，链上所有外设共享 | 必须加"功耗配额"机制：枚举时按描述符申报稳态/峰值电流，主机求和后放行；电机类峰值要申请窗口（见 4.3、7.2） |
| 拓扑 | **链式（单口进出）** | 每个外设两个 4 芯口（IN/OUT），24V 与 CAN 直通；端接只在链两端；中间节点断开即下游失联，主机须 ≤100 ms 识别（见 4.2） |
| 隔离 | **总线不做电气隔离；患者电路用隔离变压器与市电隔离**（IEC 60601-1 合规，耐压 >4 kV），2026-12-22 定案 | 总线侧以"地电位偏移 + 共模范围"论证（4.5）；患者侧靠隔离变压器；**两者地各管一段、不得跨接**（4.4） |
| 外设供电 | **允许外设自带 IEC 60601 合规电源**，与总线 24 V 并存（2026-12-22 定案） | 描述符 `PowerProfile` 增加"供电来源"位，主机只对总线取电部分做配额（4.3.1）；自带电源须 II 类浮地、CAN 收发器仍由总线供电（5 条硬约束） |
| 外设平台 | **全部 STM32**；下游主控倾向 **F405（与主机同型号）**，基准按 F405 定，尺寸受限小件可降级 G4/G0 | 身份直接用芯片 96 位唯一 ID；Option Bytes 做写保护；**同在 bxCAN 上，CAN 驱动与 Bootloader 主从共用一份源码**（F405 的 1 MB 非均匀扇区决定分区表，见 9.4） |
| 生态 | **全自研，不兼容第三方** | 不做 CANopen 网关，协议可精简；但"版本/能力"校验要更严——同族设备的代际混用是唯一剩下的兼容风险 |
| 升级通路 | **主机读 U 盘固件 → 经 CAN 转发给外设；主机侧不落地**；**外设侧 A/B 双区 + 独立参数区（口径 A 已定案，2026-12-22）** | 主机零 Flash 占用（正好绕开 559 KB 无余量的问题）；OTA 退化为"流式转发"，必须处理 U 盘拔出、文件损坏、断点续传（见 9.1–9.3）；外设断电可回 A 区（见 9.3.1/9.4） |
| 总线规模 | **节点总数 4（含主机）= 主机 + 最多 3 台外设**，**外设数量可变（0–3 台，插一台就可用一台）**；速率固定 **500 kbps**；线长 < 2 m（2026-12-22 定案） | 三类外设可**同时在线**，产品组合不再互斥；**没有任何规格要求把外设插满**，单台/双台/三台/零台都是合法配置；协议地址仍保留 8 个（零成本），`CAN_MAX_NODES = 4` 只是上限；线损/地偏移降到可忽略（见 4.1–4.3、4.2.1） |
| 实时性 | **缩短周期、提高跟手**（2026-12-22 要求） | 周期数据由 100/50 Hz 提升到 **200 Hz**（测温 0x0101 于 2026-12-28 所有者裁决放宽为 **100 ms / 10 Hz**，见 §7.3.1/§8.2），并把按键/故障改为**事件帧立即发**；内环留在外设本地，主机只发目标。端到端目标 ≤5 ms（事件，2026-12-28 所有者裁决由 ≤3 ms 调整，见 §4.1.6/§14）/ ≤5 ms（周期），见 7.3.1 |
| 接地 | **CAN 地与 24 V 地是同一个地网络**，两者之间无电位差（2026-12-22 澄清） | 不再论证"要不要隔离"，只保留一条布局硬要求：CAN_GND 走 `CN8-4` 专用脚，不借屏蔽层/机壳回流（见 4.5） |
| 字段定稿 | **T1–T5 字节级布局 P0 冻结**（2026-12-22） | SAFE `body/alive/CRC8`、枚举应答 7 B、ReadDesc 小端、心跳 4 B、`0x2001–0x2003` 量纲逐字节定死（§7.8）；规范与 `tools/can_twin` 代码口径对齐 |

---

## 0 一页纸结论

### 0.1 十条架构决策（建议直接采纳）

| 编号 | 决策 | 一句话理由 |
|---|---|---|
| D1 | 物理层 **经典 CAN 2.0B，500 kbps 单档**（250 kbps 仅作延长线诊断） | F405 的 bxCAN 上限 1 Mbps 且不支持 CAN FD；约束要求 <1 M，而 42 MHz 分频到 800 k 无法整除，500 k（6/14 tq）是唯一干净且余量大的点 |
| D2 | **单主机**（治疗仪）+ 多从机；从机不得直接改激光参数，只能"请求" | 激光输出权限必须唯一，避免多点写入绕过安全逻辑 |
| D3 | 29 位扩展 ID，固定五段 `PRI(3) | TYPE(5) | DST(8) | SRC(8) | SUB(5)` | 优先级、类型、寻址、实例一次到位，且不依赖 CANopen 的 PDO 映射复杂度 |
| D4 | 传输层取 **ISO-TP（ISO 15765-2）子集**，应用层再加 CRC | 分段/流控被验证过，PC 端 CANoe/Wireshark 现成解析器，省自研风险 |
| D5 | **"设备类 Profile + TLV 描述符"双轨**：安全/实时数据走固定布局，扩展信息走 TLV | 既要即插即用，又不能把 200 Hz 温控回路交给"任意长度描述符" |
| D6 | 身份用 **64 位 UID**，寻址用 **8 位节点号**；UID→角色槽的绑定表存在主机配置区 | 换件可追溯、可审计；节点号短且稳定 |
| D7 | 安全层：**Alive Counter + CRC8 + 超时安全态**，安全相关帧必须带 | 单帧误码/丢帧不能变成"温度正常"的假象 |
| D8 | 外设升级：**A/B 双区 + 4 KB 块 CRC32 + 断点续传 + 未确认自动回滚** | 断电不能变砖，这是外设能现场升级的前提 |
| D9 | 主机自身 **不做 CAN OTA**（当前 Flash 布局不允许），只保留 U 盘/调试口升级 | 559 KB 应用 + 64 KB Bootloader，1 MB 放不下第二份镜像 |
| D10 | CAN 永远**不是唯一安全手段**：急停、互锁、脚踏仍走硬线 | GB 9706.1 单故障原则要求安全功能不依赖单一通信链路 |

### 0.2 必须现在（改板前）决定的 6 个硬件点

| 编号 | 现状（12-13 版原理图） | 建议改法 | 不改的后果 |
|---|---|---|---|
| H1 | CN8 的 `+24V` 直接挂在板上 24V 母线，该支路**未见独立限流/熔断** | 按额定 **1.5 A** 加 eFuse（1.8–2.0 A 跳闸、10 ms 内切断）+ 电流采样送 ADC | 短路电流仍由 24V 母线供给，可能把供 TEC（LT3763，13 A）的 24V 拉到欠压，一次外设故障变成整机治疗中断 |
| H2 | CN8 是 XH2.54-4P，与风扇 CN6（同为 XH2.54-4P）**同型同数**；链式还要每台设备加一个 OUT 口，插错概率翻倍 | 改 5P 键位/颜色区分：`24V / CANH / CANL / GND / ID`，ID 用分压电阻编码"IN/OUT + 序号" | 插错口即 24V 灌进 CAN 或反接，现场必然发生 |
| H3 | 终端电阻 R25=120 Ω **焊死**在板上 | 改跳线/焊桥，或用 MOSFET 由固件控制投切 | 链式下机器固定当端点尚可，但一旦做延长线/中继/双链就调不了 |
| H4 | CAN 侧只有共模电感 ICMEF112P900MFR，**无隔离**（已裁决保持） | 总线不加隔离；改为：外设侧 CAN 加 TVS、**病人接触前端用隔离变压器隔离（IEC 60601-1，耐压 >4 kV）** | 不补这一步，病人侧就与 24V/GND 共地，漏电流与除颤抗扰只能靠整机风险分析硬扛 |
| H5 | TCAN1044 的 `STB` 直接接地（常使能） | 改接一个 GPIO（可选） | 失去总线故障隔离与低功耗能力；非必须，但便宜 |
| H6 | 只有 **CAN2 一路**（PB12/PB13），CAN1 引脚已被 HSE/USB FS 占用 | 接受单路为硬上限；协议按"**≤4 节点（含主机）、500 k、1.5 A**"设计，未来要带宽换 CAN FD 平台 | 若先按"以后加第二路"设计，协议会过度复杂却永远用不上 |

> 另：`原理图标注索引.md` 第 6 页条目写 `PB10/PB11=CAN_TX/RX`，**与原理图不符**。实测 12-13 版为 `PB12(33 脚)=CAN_RX`、`PB13(34 脚)=CAN_TX`（PB10/PB11 是 DBG_TX/DBG_RX），与 `Core/Src/can.c` 的 CAN2 配置一致。该索引条目应更正，否则后续按索引改引脚必错。

### 0.3 三个阶段的里程碑（建议排期）

| 阶段 | 内容 | 完成判据 |
|---|---|---|
| P0（协议冻结，2–3 周） | 本文档评审定稿 + 硬件 6 点定案 + PC 端总线仿真器 + 1 个设备类（温度手柄）打通 + 功耗台架实测 | 仿真器能跑通"上电枚举→读描述符→周期数据→拔线安全态"全流程；功耗台账闭合；协议 v1.0 冻结 |

> **P0 进展（2026-12-22）**：PC 端总线仿真器已完成并跑通判据——`tools/can_twin/`（`canproto` 协议桩 + `sim` 虚拟总线/外设/主机 + 7 个场景 + 33 条单测），实测 3 台满配 638 帧/s、负载 14.6%、单帧最大仲裁等待 0.068 ms、按键事件端到端 0.22 ms、拔线后 28 ms 禁止出光 / 300 ms 判离线。**仿真器同时反过来抓出 4 个真协议缺陷**（枚举应答多帧互污、广播写无 UID 过滤、心跳齐发排队、SAFE 帧体超 6 B），已全部回写本文档（见 15.3 v0.1.9）。剩余未闭合项只有需要台架的两条：功耗实测与协议 v1.0 冻结。
| P1（量产骨架，4–6 周） | 主机侧 CAN 服务层 + 设备管理器 + HMI 设备页 + 第 2/3 个设备类 | **3 台外设同时在总线上互不干扰**；200 Hz 下总线负载实测 ≤30%、事件端到端 ≤5 ms（2026-12-28 所有者裁决，原 ≤3 ms，见 §4.1.6） |
| P2（现场可维护，4 周） | 外设 Bootloader 参考实现 + 主机 OTA 服务端 + 升级失败恢复验证 | 升级过程随机断电 50 次，100% 可恢复；升降级版本校验生效 |
| P3（演进） | CAN FD 迁移评估、一致性测试工具、外设准入规范、4 类以上外设并发 | 一致性测试用例全通过，形成《外设准入规范》 |

---

## 1 现状与约束（都是查过的事实，不是假设）

### 1.1 硬件侧

| 项 | 实测值 | 影响 |
|---|---|---|
| MCU | STM32F405RGT6，168 MHz，1 MB Flash / 192 KB RAM | 只有 bxCAN（经典 CAN，≤1 Mbps，无 FD、无 >8 B 载荷） |
| CAN 控制器 | **CAN2**，`PB12=CAN_RX(33)`、`PB13=CAN_TX(34)`，AF9 | 与 CAN1 共用 28 组过滤器，CAN2 只能用 14–27 共 **14 组** |
| 收发器 | TCAN1044AVDRQ1，VCC=+5V，STB 接地常使能，RXD 经 `CAN_RX` 直连 MCU（无独立电平转换器件） | 无待机控制；RXD 电平按 VIO 接法定（PB12/PB13 为 FT 脚，可接受 5 V） |
| 总线端接 | **R25 = 120 Ω 常接**（CANL–CANH） | 机器固定为端点 |
| 共模/防护 | ICMEF112P900MFR 共模电感；无 TVS 阵列在 CAN 侧（需确认） | 外设热插拔/浪涌余量偏弱 |
| 隔离 | **无**（CAN 地与 24V 地同网络），**已裁决保持** | 可行性论证见 4.5；病人侧隔离责任落在外设自身 |
| 连接器 | CN8 `WAFFER_XH2.54-4PLB`：1=+24V、2=B_CANL、3=B_CANH、4=GND，5/6=壳地 | 单口、无 ID 脚、无插入检测、无屏蔽 |
| 供电 | +24V 来自 U22（VN5016A）6 路功率开关之一；该支路无独立过流；全口额定 **24 V / 1.5 A** | 见 H1；1.5 A 由链上所有外设共享（见 4.3） |

**结论**：这块板子的物理层能力是"**一条 500 k / 最长 2 m / 24 V 1.5 A / 4 个节点（主机 + 最多 3 台外设，数量可变）**"的链式现场总线，主机侧只有一个口。协议必须按这个上限设计，不能假设有第二路 CAN、不能假设有端口号、不能假设有隔离，**也不能假设外设一定挂满**。

### 1.2 软件侧

| 项 | 现状 | 对协议的影响 |
|---|---|---|
| 调度 | FreeRTOS + CMSIS-OS2，`sPlc` 1 ms 扫描时基（TIM 自管），主循环喂 IWDG | CAN 收发做成独立任务 + 队列，不能塞进 1 ms 扫描里阻塞 |
| 寄存器模型 | SPREG/DM 区（NVRAM），EPROM 含 CONFIG/CFG CRC、病历区、日志区 | 外设绑定表、使能位、超时阈值应按 DM 区新段落地，禁止进病历区 |
| 参数持久化 | `sPlcEprom`（SPI EPROM，自动容量、几何签名、CRC） | 外设参数（标定/绑定）走同一套 CRC + 版本迁移规范 |
| 配置框架 | `sPlcDeviceCfg.c`（设备配置/机型） | 外设能力应并入"设备配置"概念，而不是另起一套 |
| 诊断 | `sPlcCli`（90 KB，彩色分级）+ 诊断页 | CAN 必须提供 CLI 只读命令与诊断页状态，便于产线/售后 |
| 看门狗 | IWDG，只有人工入口开关；`sPlcWatchdog` | 升级/长操作必须分块喂狗（已有先例） |
| 启动 | Bootloader `0x08000000`，保留到 `0x0800FFFF`（64 KB，含 git 版本区 `0x0800FE00`、型号字节 `0x0800FFFC`） | 应用从 `0x08010000` 起 |
| 应用体积 | `MDK-ARM/ld_mcu.bin` = 572,472 B（≈559 KB） | 剩余 Flash ≈ 400 KB，**装不下第二份应用镜像** |

### 1.3 法规与安全侧

- 设备为治疗类激光产品，适用 GB 9706.1（等同 IEC 60601-1）+ 专用标准；软件按 IEC 62304 管理。
- **病人接触类外设（光纤测温手柄、聚焦头）通过 CAN 与主机相连，属于"应用部分与 ME 设备之间的连接"**。风险分析里必须回答：漏电流路径、单一故障（线缆断裂/短路/插错口）、EMC 抗扰（除颤放电、电刀干扰）。
- 因此定一条不可让步的原则：**CAN 用于"感知 + 协调 + 维护"，不承担"必须动作"的安全功能**。停光、断电、互锁仍由硬线（`ESTOP_NC`、`INTERLOCK_NC`、脚踏双路）完成，CAN 失联只作为"禁止出光/降级"的一个条件参与判断。
- 追溯要求：外设信息**不进病历**（2026-12-22 定案）。设备身份/版本/标定存主机配置区 `CAN_BIND` 段，插拔与升级事件进日志区；**病历 CSV 保持 13 列不变、`treatmentLog_t` 不改**（见 8.4.1）。

---

## 2 需求分解

| 类别 | 需求 | 量化目标 |
|---|---|---|
| 可扩展 | 新增外设种类不改主机固件即可"识别 + 有限使用" | 描述符自描述；主机对未知设备走通用模式 |
| 即插即用 | 上电/热插后 ≤ 1 s 完成枚举 | 枚举（含重试）≤ 180 ms |
| 实时 | 温控闭环、抽拉同步、按键跟手 | **周期 5 ms（抽拉/200 Hz）、10 ms（聚焦）、100 ms（测温，2026-12-28 裁决）**，端到端事件路径 ≤5 ms（2026-12-28 裁决，原 ≤3 ms）、周期路径 ≤5 ms，抖动 <0.5 ms，丢帧可检出（见 7.3.1） |
| 安全 | 通信失效必须落到确定的安全态 | 3 帧超时检出；安全相关帧带计数器 + CRC |
| 可维护 | 外设固件可现场升级（U 盘 → CAN） | 48 KB 镜像 ≤ 8 s、192 KB 镜像 ≤ 30 s；任意时刻断电/拔盘可恢复，续传从断点块继续 |
| 可制造 | 产线可烧录、可绑定、可打标 | CLI 命令 + 诊断页入口 |
| 可测试 | 无硬件也能验证协议 | PC 仿真器 + 一致性用例 |
| 成本 | 外设 MCU 统一 STM32（M0+/M4），资源受限 | 协议栈 ROM ≤ 16 KB、RAM ≤ 4 KB |

---

## 3 协议总体架构

```
应用层    设备类Profile(温度/抽拉/聚焦) │ 描述符TLV │ 参数/标定 │ 事件 │ OTA
          ─────────────────────────────────────────────────────────────
服务层    SVC(读/写/块传输/进入升级)  NMT(心跳/状态/复位)  SYNC(时基)
          ─────────────────────────────────────────────────────────────
传输层    ISO-TP 子集 (SF/FF/CF/FC，≤4095 B)
          ─────────────────────────────────────────────────────────────
数据链路  经典CAN 2.0B，29位ID，500 kbps，14组过滤器
          ─────────────────────────────────────────────────────────────
物理层    差分双绞 + 共模电感 + 120Ω端接 + 24V同缆供电
```

分层原则：**下层不感知上层语义**；设备类差异全部收敛在"对象字典 + 描述符 + Profile"三件套里，主机服务层只认对象索引。

---

## 4 物理层与拓扑规范

### 4.1 位定时（F405，APB1 = 42 MHz）

| 速率 | 预分频 | tq/bit | BS1 | BS2 | SJW | 采样点 | 用途 |
|---|---|---|---|---|---|---|---|
| **500 kbps** | 6 | 14 | 11 | 2 | 1 | 85.7% | **唯一运行档** |
| 250 kbps | 12 | 14 | 11 | 2 | 1 | 85.7% | 仅售后延长线/排障 |

- 约束"速率 < 1 Mbps"之下，500 k 与 1 M 之间只有 800 k 可选，而 42 MHz / (0.8 M × 14 tq) = 3.75，**不是整数分频**，实际误差会让采样点漂移；因此不设 800 k 档。
- 1 Mbps 本身能满足约束（预分频 3、14 tq 整除），但已无必要：4 节点（含主机）、2 m 线、负载 <10%，500 k 的抖动与 EMI 余量都更好。**速率就定 500 k，不要再改**——改速率等于全系外设重烧。
- **外设若也用 F405（推荐）**：同芯片同 APB1=42 MHz，上表就是同一份配置，`canBsp.c` 主从共用、零差异。若小件被迫改用 G4/G0（FDCAN、内核时钟树不同），位定时要按那颗芯片重算一遍并单独验证——这是"平台一散"最直接的代价。

> 现状提醒：`Core/Src/can.c` 原为 CubeMX 默认占位值（Prescaler=16、BS1=1TQ、BS2=1TQ → 实际 875 kbps、采样点 66.7%，且 `AutoRetransmission=DISABLE`、无过滤器、无中断）。阶段 0（2026-12-22）已按上表重写为 500 kbps 定稿位定时，并开启自动重传与 Bus-Off 自动恢复；真机自环验证记录见 §4.1.1。

### 4.1.1 阶段 0 真机自环验证记录（2026-12-22，G5 主板）

> 外设尚未到位，先用 G5 主板 bxCAN **Loopback 板内自发自收**，验证 MCU 侧 CAN 控制器、寄存器路径、500 kbps 位定时与 29 位扩展帧格式可用；本阶段不接外部总线、不需要第二个节点，示波器/逻辑分析仪用不上。

- **硬件/链路**：G5 主板 STM32F405RGT6；SWD 烧录（Device ID 0x413 / 3.27 V）；CLI 走 ST-Link V3 虚拟串口 115200 8N1。
- **位定时**：500 kbps，Prescaler=6 / BS1=11 / BS2=2 / SJW=1，采样点 85.7%（APB1=42 MHz）。
- **测试方法**：Loopback 模式连续发 16 帧 29 位扩展帧，每帧确定性 8 B 负载，回环后逐字节比对 ID/IDE/DLC/数据。
- **实测结果（连跑两次一致）**：`tx_ok=16 / rx_ok=16`，ID 误码、数据误码、发送失败、接收超时均为 0；EWG=0、BusOff=0。末次帧 ID `0x0C20200F`（五段 `PRI=3 | TYPE=01 | DST=01 | SRC=00 | SUB=15`），DLC=8，与协议 ID 拼装值逐位吻合。
- **踩出的 bxCAN 归属坑（P1 主从共用驱动必须固化）**：F4 双 CAN 共 28 个过滤器 bank，`CAN2SB=14` 拆分后 **bank 0–13 归 CAN1、bank 14–27 归 CAN2**。测试过滤器误挂 bank 0（被 CAN1 占用），CAN2 过滤器保持禁止 → 全部帧被丢弃（表现为 TX 16、RX 超时 16）；改到 bank 14 后自环通过。
- **覆盖边界**：自环只证明 MCU 控制器/寄存器/帧格式路径可用；物理层位定时、总线仲裁、ACK 应答、多节点枚举/TP/OTA 语义仍需阶段 1 对打节点（USB-CAN 适配器或第二块 STM32 开发板）在真总线上复测。
- **固件落点**：`Core/Src/can.c`（协议位定时、自动重传、AutoBusOff）；板级调试命令 `can_lb` 模块 `Core/Src/can_lb_test.c/.h`（经所有者授权保留为调试能力，登记见工程质量门 6.1）。

### 4.1.2 阶段 1 真总线对打验证记录（2026-12-25，G5 主板 + PCAN-USB）

> 阶段 0 只证明 MCU 控制器可用；阶段 1 把 G5 接上真实总线，与 PC 侧 USB-CAN 适配器（PEAK PCAN-USB）互为节点，验物理层、ACK/仲裁与 SVC 单帧问答链路。

- **对手盘**：PCAN-USB 单通道（`PCANBasic.dll` 4.9.0.942，500 kbps = BTR0BTR1 `0x001C`），PC 侧工具 `tools/can_twin/run_pcan.py`（`info`/`monitor`/`device`，ctypes 直调，零第三方依赖）。
- **接线**：G5 `CN8`（1=+24V / 2=CANL / 3=CANH / 4=GND）↔ PCAN-USB DB9（2=CANL / 7=CANH / 3,6=GND）；G5 侧 `R25=120 Ω` 已焊死，PCAN 侧补 120 Ω。**CAN 线不接 +24V**。
- **固件落点**：`sPlcPort/sPlcCanBus.c/.h`（过滤器 bank=14 / `HAL_CAN_Start` / FIFO0 中断 / 发送 / SVC 单帧问答 / 统计），板级宏在 `config/G5_TRI_A1_20260915/BoardConfig.h`（`CONFIG_BOARD_HAS_CAN=1`、`_CAN_IRQ_PRIO=3`），CLI `can_bus stat|mon|ping|read|send`。
- **实测结果**：
  - 初始化 `init=1 start=1 err=0 bank=14`，控制器启动后 TEC/REC=0、EWG=0、无 Bus-Off；
  - **G5→PC** `can_bus send` 单帧，PCAN `monitor` 收到 `id=0x10800020`（五段 `P4|SVC|DST=0x00|SRC=0x01|SUB=0`）+ 4 B 负载逐字节一致，G5 侧 `tx_ok=1 tx_fail=0 tec=0`（说明 PCAN 回了 ACK，物理层与 ACK 时隙可用）；
  - **PC→G5** PCAN `device` 假外设（node=1，100 ms NMT 心跳 + SVC Read 应答），G5 `can_bus ping 1 10` 得 `ok=10 neg=0 tmo=0 mis=0`，`Read 0x0006` 正确取回 `class=0x0001`（小端 2 B），往返 `min 1.99 ms / avg 2.98 ms / max 4.00 ms`（含 1 ms 轮询粒度）；
  - 累计 `rx_ext=184`（174 心跳 + 10 应答）、`rx_std=0`，`can_bus mon` 能把心跳解成 `NMT P2 0x01->0xFF`。
- **覆盖边界（未做，属 P1 后续）**：枚举状态机（§7.6 全流程）、周期调度（§7.3.1）、ISO-TP 分段（FF/CF/FC 只在 Python 侧有）、SAFE 帧 alive/CRC 真机、多节点（>1 台外设）、负载率与抖动统计、热插拔与错插。
- **接口口径**：G5 侧 CLI 是"设备作主机"的正式命令（高频调试能力固化，非临时诊断代码）；PC 侧脚本属对打工具，`tools/can_twin/` 为 §12 测试矩阵既定交付物，本次在其下补 PCAN 后端。

### 4.1.3 阶段 P1 后半段验证记录：传输层分段 + 枚举/绑定/心跳（2026-12-25，G5 + PCAN-USB）

> 4.1.2 只到"能收发、能单帧问答"；本节把缺的两块补上：**ISO-TP 分段**（主机侧 FF/CF 发送 + FF/CF 接收拼装）与**设备管理器**（§7.6 的 ②④⑤⑥ 步 + §8.2 心跳超时）。对手盘是 PC 侧多台假外设 `run_pcan periph`。

- **固件落点**：
  - `sPlcPort/sPlcCanBus.c` 新增 `sPlcCanBusTpRequest()`：应用层 ≤7 B 走 SF，>7 B 走 `FF(6 B) → 等对端 FC(BS/STmin) → CF(7 B/帧)`；接收侧自动拼装对端 FF/CF 并回 FC（`BS=8`、`STmin=0`），单条上限 64 B（`SPLC_CAN_TP_APP_MAX`）。**注意口径**：请求头 `CUR` **不带** bit7，只有应答头是 `CUR|0x80`（§7.4）——早期实现曾把请求也置 0x80，PC 侧按协议判为"应答"而静默丢弃，本次修正。
  - `sPlcPort/sPlcCanDevMgr.c/.h`（新增）：`can_dev list|scan|cap`；自带 5 ms 轮询任务（栈 384 字），上电 200 ms 后自动枚举一次；`sPlcCanDevMgrCapMask()/Require(mask)` 作为 E78 判定出口（**只判定，不写报警码**，是否上 HMI 主报警条由 MainApp 决定）。
  - CLI 注册点：`sPlcCliPort.c` 的 `CliPortRegisterBoardCommands()`；`main.c` 在 `sPlcCanBusInit()` 后调 `sPlcCanDevMgrInit()`（调度器未起时由 CLI 注册处补建任务，避免 `osKernelInitialize()` 前建任务）。
- **枚举口径（与 §7.6 一致）**：广播 DESC/ReportUID（`SF + 子码 0x01`，dst=0xFF）→ 20 ms 窗口收 7 B 应答（`UID32(4,LE)+Class(2,LE)+ProfileMajor`）→ 按 UID32 升序占 0x01..0x03 → 逐台 `Write 0x000A`（载荷 `node(1B)+UID32(4B)`，9 B 应用层，**必须走分段**）→ 读 `Class 0x0006`（应答 3 B）与 `Capability 0x0008`（应答 5 B）校验。
- **实测结果（两台假外设，UID 0x11223344 / 0x55667788）**：
  - `can_dev scan` → `bound=2 online=2 took=44 ms`（含 20 ms 应答窗口 + 2×分段写 + 4 次读），两槽 `node=01/02`、`class=0x0001`、`cap=0x0000000F`、心跳 10 Hz 正常，`age_ms` 稳定 <100 ms；
  - 单台形态 `bound=1 online=1 took=31 ms`；换 UID 重扫可整表重建（热插/换机复用同一套流程）；
  - **能力门**：`can_dev cap 0xF` → `OK`；`can_dev cap 0xF0` → `MISSING(E78)`；
  - **掉线注入**（假外设 `--hb-until 10` 停发心跳）：停后 300 ms 内两槽转 `offline`、`drop_count=1`、`age_ms` 持续增长，绑定信息（uid/class/cap）保留；重新 `scan` 后回到 `online`（§8.2 的热插恢复口径）。
- **本轮未做（下一步）**：描述符 TLV（ReadDesc + CRC 校验）、功耗配额、参数下发与 Enable 使能、周期调度（§7.3.1）、`CAN_BIND` 掉电绑定段、SAFE 帧 alive/CRC 真机、E70/E71/E78 接入 HMI 主报警条。→ 前四项中的描述符/功耗/使能/SAFE 与 SetRate 已在 §4.1.4 补齐。
- **布线更正**：本节实测用 12-13 版原理图的 `CN2`（1=+24V / 2=B_CANL / 3=B_CANH / 4=GND），§4.1.2 里的 `CN8` 是旧位号，见 `原理图/原理图标注索引.md` 的「CAN 链路」小节。

### 4.1.4 阶段 P1 剩余验证记录：描述符 / 功耗配额 / 使能 / SAFE 校验（2026-12-25，G5 + PCAN-USB）

> 4.1.3 的枚举只到"分到节点号 + 读 Class/Cap"；本节把 §7.6 剩下四步补完（⑤描述符 → ⑥校验 → ⑦参数 → ⑧使能 → ⑨SAFE），并把 §4.3 功耗配额、§8.1 安全帧接收端校验接到真总线。

- **固件落点**：
  - `sPlcPort/sPlcCanDevMgr.c`：`prvDescRead()`（ReadDesc `offset(u16 LE)+len(u16 LE)` → `total(u16 LE)+chunk`，单块 48 B，块间 total 不一致即判损坏、最多读 3 次）、`prvDescParse()`（只取 0x02/0x03/0x05/0x06/0x30，未知 TAG 忽略）、`prvPowerAdmit()`（§4.3 逐台 `Σ其他稳态 + 本机峰值 ≤ 1200 mA`，`power_src=01 自带` 不占总线配额、未申报 0x30 按放行并记 `power_known=0`）、`prvWriteObj()`（SetRate + Enable）、`prvHandleFrame()` 的 SAFE 分支（CRC8 SAE J1850 覆盖 body+alive、alive 高 4 位必须 0、计数器前进 1 或 2 视为合法（允许丢 1 帧）、跳变 >2 判不可信、`SPLC_CANDEV_SAFE_TIMEOUT_MS=60` 超时即置不可信），CLI 增加 `can_dev safe`，`can_dev list` 增加 `en / mA(ss/pk) / safe(ok/bad)` 列。
  - `sPlcPort/sPlcCanBus.h`：补 `SPLC_CAN_SVC_SET_RATE=0x06`、`SPLC_CAN_OD_PROFILE_VER=0x0007`、`SPLC_CAN_OD_NODE_ID=0x000A`、`SPLC_CAN_OD_ENABLE=0x1000`。
  - 设备状态位扩充：`4=descbad（描述符损坏）`、`5=power（功耗超限被拒）`、`6=noenable（Enable 被拒）`，与 3=`incompat` 一起构成 E71/E73/E70 的判定出口（**仍只判定不写报警码**）。
- **对手盘口径变更（重要）**：`run_pcan periph` 改为"**使能后才起心跳 + SAFE**"，与 §7.6 硬约束 3 一致；描述符由 `tlv.encode` 现场拼（52 B，2 块读完），`ReadDesc` 应答走 ISO-TP 分段；新增 `--steady/--peak/--power-src/--desc-class-mismatch/--safe-bad-every/--alive-jump` 注入开关。
- **实测结果（两台测温类假外设 0x11223344 / 0x55667788，cap=0x3，380/520 mA 总线取电）**：
  - 九步全流程：`can_dev scan` → `bound=2 online=2 took=87 ms`（20 ms 应答窗 + 2×分段写 + 2×两段描述符 + 2×读 Cap + 2×SetRate + 2×Enable）；`can_dev list` 两槽 `en=1`、`mA(ss/pk)=380/520`、`hb` 稳定增长、`drop=0`；
  - SAFE：`can_dev safe` → `all_ok=1`，连跑 1383 帧 `bad=0`、`age=2 ms`、`val=37032`（37.032 ℃，与假外设的 `37000+n` 量纲一致）；说明 200 Hz、alive 递增、CRC8 与 body 布局全对；
  - **CRC 注入**（`--safe-bad-every 20`）：550 帧里 `bad=28`（≈1/20），单帧坏 CRC 只丢该帧、下一帧恢复 `ok=1`；
  - **alive 跳变**：`--alive-jump 2`（等价丢 1 帧）连跑 752 帧 `bad=0`（协议允许）；`--alive-jump 3` 连跑 751 帧 `bad=75`（每 10 帧一次全部命中）；
  - **功耗配额**：两台 380/520 与 900/1100 → `bound=2 online=1`，第二台 `state=power`、`en=0`、无心跳无 SAFE（`380+1100=1480 > 1200 mA`），第一台照常在线；
  - **类码打架**（`--desc-class-mismatch`，描述符 0x05 写 0x0100、应答写 0x0101）：`state=incompat`、`class` 显示描述符里的 0x0100（HMI 售后判据所需）；
  - **超时门限**：杀掉假外设后该槽 `safe(ok/bad)` 在 60 ms 内转 `0`，300 ms 内转 `offline`、`drop_count=1`，绑定信息（uid/class/cap）保留。
- **本节踩出的坑（实现侧）**：肯定应答首字节也是 `CUR|0x80`，**只能靠"长度==2"识别否定应答**（早期按 bit7 判定，导致 ReadDesc/Write 的正向应答全被判失败，值为 0）。这条已写进 `prvReadObj/prvWriteObj/prvDescRead` 三处注释。
- **本轮仍未做**：`CAN_BIND` 掉电绑定段（当时按 EPROM 8 槽×16 B 记；2026-12-26 按派生规则落地为 4 槽，见 §7.7.1）、运行参数值下发（0x2001–0x2003 需上层治疗方案，当前只下发 SetRate）、周期调度主人侧相序（§7.3.1 SYNC 5 ms + 时隙）、峰值窗口 0x2005 裁决、E70/E71/E73/E78 接入 HMI 主报警条与设备页（需所有者点头，屏页面属 VisualTFT 工程）；另按用户指示，总线健康检查、枚举失败自动重试、TP 分段上限放宽三项推迟。

### 4.1.5 阶段 P1 收口验证记录：绑定掉电保存 / 参数下发 / SYNC 相序 / 报警码出口（2026-12-26，G5 + PCAN-USB）

> 4.1.4 之后剩下四项（CAN_BIND、`0x2001–0x2003` 值下发、§7.3.1 SYNC、E70/E71/E73/E78 上主报警条）在本节闭合。健康检查、枚举失败自动重试、TP 分段上限放宽按用户指示继续推迟。

- **① CAN_BIND 掉电绑定表**（`sPlcPort/sPlcCanDevMgr.c` + `sPlcCanDevMgr.h`）：
  - 位置与布局：`CONFIG_EPROM_CONFIG_START + sizeof(deviceConfig_t)`（= 配置区 offset 392）起 **76 B** 独立小节 = `magic(4) + ver(1) + cnt(1) + rsv(2) + 4 槽×16 B + crc32(覆盖前 72 B)`；槽 = `uid(4)+class(2)+prof(1)+node(1)+steady(2)+peak(2)+src(1)+flags(1)+rsv(2)`。
  - **刻意不改 `deviceConfig_t`**：它的长度参与 CFG CRC 覆盖口径（AI_RULES 0.8 "升级前后 CFG CRC 不变"），加字段会让存量机 CFG CRC 失效并触发 `loadDeviceConfig()` 播种默认值、丢标定。绑定小节自带 magic/ver/crc，**不参与 CFG CRC**。配置区 512 B 减去 392 B 只剩 120 B，故槽数按派生规则落地为"外设上限 + 1 = 4 槽"（2026-12-26 所有者裁决，见 §7.7.1）。
  - 写策略：**枚举只读表**，按表分配"老设备先占回原节点号"，新设备取剩余号；写表只走 `can_dev bind save`（过 `treatmentHmiDebugWriteBlock()` 门控），清空需 `can_dev bind clear confirm` —— 与 `eprom_clear dev_cfg confirm` 同范式，满足"绑定关系：管理员/工程模式"。
  - 实测：两台（0x11110001 测温 / 0x22220002 抽拉）`can_dev bind save` → `valid=1 cnt=2`；**复位后回读仍 `valid=1 cnt=2`**；把假外设**反序**启动再枚举，节点仍分别回到 01/02（`bound=2 online=2 took=83 ms`），证明节点号跨掉电/跨插入顺序稳定；`can_dev bind clear` 无 `confirm` 被拒，带 `confirm` 后 `valid=0`，再 save 恢复。
  - **CFG CRC 未被扰动**：写表后复位，启动日志仍 `[EPROM] ... device config preserved (crc=732D32EE)`、`system_info` 报 `EPROM ... IDSTAT=OK CRC=OK`。
- **② 运行参数值下发（`0x2001–0x2003`，§7.8 T5）**：新增 `sPlcCanDevMgrParamSet(kind, value)` 与 CLI `can_dev param <temp|pos|power> <value>`，按 class 定向：`0x0101→0x2002`、`0x0201→0x2001`、`0x0301→0x2003`；只对"在线且已使能"的设备发；值全程小端，i32 必然走 ISO-TP `FF+CF` 两帧（同时也验证了分段路径）。
  - 实测：`param temp 37032` → `acked=1`，假外设收到 `temp_mC=37032 (4B)`；`param pos 12000` → `acked=1`，收到 `pos_um=12000 (4B)`；`param power 60` 在无 0x0301 设备时 `acked=0`（不误发）。
- **③ SYNC 周期相序（§7.3.1）**：载荷按 **T6 = `seq(u8)`（0..255 循环，与 alive 同构）** 定稿；管理器任务在无在线外设时不发（基础机形态不占带宽），有在线设备时每 5 ms 广播 `TYPE=0x07 / PRI=1 / DST=0xFF / SRC=0x00`。
  - **踩坑（重要）**：原先用 `vTaskDelay(5)` 相对延时，周期 = 5 ms + Poll 耗时 + 抢占抖动，实测设备侧 SYNC 间隔均值 **26.5 ms**（min 3.13 / max 38 ms），相序完全跑偏；改为 `vTaskDelayUntil()` 绝对节拍后，固件侧自测 `avg/max=5/5 ms`（n 连续增长），设备侧同窗口统计也回到 5 ms 级。
  - 已知：CLI 大段打印（串口阻塞）会把单拍拉长（实测出现过 37 ms 的单次间隔），仅出现在人工敲 CLI 时；断档（离线/枚举）不计入统计。
- **④ E70/E71/E73/E78 上主报警条 + 设备页数据**：
  - `sPlcCanDevMgrAlarm()` 给判定出口（含 600 ms 去抖），优先级 **E70 离线 > E71 不兼容/描述符读不出 > E78 能力缺失（需上层先声明需求）> E73 功耗超限**（2026-12-28 增补 E75 测温无效 / E74 抽拉故障，完整优先级见 §7.9/§4.1.8）；`sPlcCanDevMgrSetRequireMask()`/CLI `can_dev need <mask>` 声明本机能力需求（0 = 不声明，E78 永不触发）。
  - MainApp：`dcHmiLanguage` 新增 `ERR_CAN_DEV_OFFLINE/INCOMPAT/POWER/CAP_MISSING`（E70/E71/E73/E78 文案）；`dcHmiApp.c` 在待机页报警链末尾与"无故障/常驻提示"分支接入，并在进 READY 前增加硬拒绝（与 E62/E64 同样的 1 s 保持 + 消费按键）。
  - 设备页：屏页面属 VisualTFT 工程（AI 不改屏工程），固件侧给 `sPlcCanDevMgrPageText()` 与 CLI `can_dev page` 输出每台一行文本（`N1 37.047C q0` / `N2 POS 0um v120` / `N1 OFFLINE` / `N2 POWER>1200mA` …），页面/控件清单见 §7.9。
  - 实测：在线 `alarm=0`；杀掉假外设 → 300 ms `offline` + 600 ms 去抖后 `alarm=1`（E70）；`--desc-class-mismatch` → `alarm=2`（E71）；`--steady 380 / 1100` → 第二台 `power`、`alarm=3`（E73）；`can_dev need 0x1F`（设备 cap=0x0F）→ `alarm=4`（E78），`need 0` 后回到 0。
- **本轮仍未做**：设备页本体（VisualTFT 页面 + 控件 ID 绑定，交所有者）、`0x2005` 峰值窗口裁决、外设 OTA（§9）、以及用户明确推迟的三项（健康检查/枚举失败自动重试/TP 分段上限）。

### 4.1.6 阶段 P1 验收：0/1/2/3 台形态 + 负载率 + 重新枚举（2026-12-26，G5 + PCAN-USB 500 k）

按 §13 P1 验收口径（0/1/2/3 台四形态、3 台同挂互不干扰、200 Hz 下负载 ≤30%）逐项实测。假外设用 `tools/can_twin/run_pcan.py periph`，每台稳态/峰值 250/300 mA（§4.3 配额 1200 mA 内可同时使能 3 台）。

**台数形态**（每档 `can_dev scan` + `can_dev list`）：

| 台数 | bound | online | alarm | scan 耗时 | 总线（`can_dev rate`） |
|---|---|---|---|---|---|
| 0 台（拔线后） | 1（绑定表保留） | 0 | **1 = E70** | — | rx=0 tx=0 → **0%**，基础机不占带宽 |
| 1 台 | 1 | 1 | 0 | 54 ms | — |
| 2 台 | 2 | 2 | 0 | 82~88 ms | — |
| 3 台 | 3 | 3 | 0 | 120~320 ms | 460 fps → **11.9%**（worst@150b 13.8%） |
| 3 台超配额（各 380/520 mA） | 3 | 2 | **3 = E73** | 113 ms | — |

结论：**3 台同挂互不干扰**达成（3 台各自 hb/drop 独立、`alarm=0`、`safe=1`）；**负载 11.9% ≪ 30% 指标**。超配额时只拒第 3 台（`state=power`）、前两台保持在线使能，符合 §4.3 逐台裁决。

**连带修掉的 4 个真实缺陷**（都是"开机首次枚举正常、之后 `can_dev scan` 永远 bound=0"这一个现象背后叠着的）：

| # | 缺陷 | 证据 | 修复 |
|---|---|---|---|
| 1 | 接收历史环只有 16 帧，3 台 SAFE 洪水（≈1.5 k 帧/s）只覆盖 25 ms，枚举窗口 20 ms 边缘即丢 UID 应答 | `can_bus stat` 实测 rx_ext 增速 1475 fps；改环深后仍复现 → 说明还有别因 | `SPLC_CAN_HIST_DEPTH` 16→**64**（覆盖 ~100 ms，+960 B RAM） |
| 2 | 收集循环用 `vTaskDelay(1)` 轮询，被上级任务抢占后单轮拉长到 ~7 ms，20 轮 = 140 ms，窗口内帧数远超环深 | `scan took=140~145 ms` 恒定（窗口应为 20 ms） | 收集期改**忙读**，跟住中断入环速度 |
| 3 | 枚举在 cliTask 上下文执行，优先级低、延迟不可控 | 同上 | 枚举**只在管理器任务执行**：CLI 置 `s_scanReq` 握手等结果（3 s 超时），任务侧代跑 |
| 4 | **已配置设备收到广播 ReportUID 后不复位 node**，仍按"只收 dst=自己/广播"过滤，主机随后的 `dst=0xFE` 分配节点请求它收不到 | 假外设日志：重新枚举只打印"UID 上报"、不打印"分配节点"；主机 `0x000A` 超时 3×40 ms | 设备侧口径写进 §7.6：**收到广播 ReportUID 必须退回未配置地址 0xFE**（假外设已实现，真机外设照此实现） |

另外给"扫不到就清空"加了保护：`scan` 收到 0 台应答时**保留原在线状态**并打印 `(no reply, previous state kept)`，避免敲一次 scan 把整条总线扫没、且 `s_dev` 空导致 E70 也不报。掉线判据仍由 300 ms 心跳超时负责。

**实时性指标裁决（2026-12-28，所有者裁决）：事件端到端指标由 ≤3 ms 改为 ≤5 ms。** 原 ≤3 ms 目标与当前管理器轮询周期 `SPLC_CANDEV_PERIOD_MS = 5 ms` 结构冲突——事件帧从入环到被处理最坏就是 5 ms，200 Hz 周期天然粒度即 5 ms。所有者采用"调整指标为 ≤5 ms"方案（不重构为中断置标志 + 更高频处理）。记录：本裁决同步更新 §0.0/§0.3/§2/§7.3.1/§12 及 `tools/can_twin` 仿真断言（S1 事件延迟上限 0.005 s）。

**真机复测仍待做（如实记录）：** 假外设在 PC 上由 Python 驱动，Windows 调度抖动本身几十 ms，测不出 5 ms 量级时延，事件端到端 ≤5 ms 仍需真实外设 + 示波器/逻辑分析仪按 §12 复测（本机无 PCAN 硬件，本轮未上板）。

### 4.1.7 阶段 P1 协议符合性收口（2026-12-28，代码侧；台架复测见 §4.1.9）

> 2026-12-26 P1 验收后，对照 §7.3/§7.4/§7.6/§7.8 T5/§8.2 又查出 6 处主机侧实现与协议不一致，代码已修；本节只记录代码/仿真侧证据，真机复测另列。健康检查（§8.3/E77）、枚举失败自动重试、TP 分段上限放宽、E78 需求位来源、0x2005 峰值窗口仍按既定口径不动（用户明确推迟 / 待裁决 / 属所有者）；事件端到端指标已按 2026-12-28 所有者裁决改为 ≤5 ms（见 §4.1.6/§14）。

- **① SetRate 服务码修正 + 周期分档（§7.4/§7.3）**：原 `prvWriteObj(node, 0x0000, ...)` 发的是 SVC_WRITE(0x02)，而协议 §7.4 的 SetRate 服务码是 0x06（假外设 `run_pcan.py` 只处理 SVC_SET_RATE），实际被回 NRC 0x01、设备一直沿用默认周期。改为 `sPlcCanBusTpRequest(..., SPLC_CAN_SVC_SET_RATE, 0x0000, 0, rate, 2, ...)` 发送；测温/抽拉 5 ms（200 Hz）、聚焦头 10 ms（100 Hz 保底刷新）；否定应答仍忽略（视为设备用默认周期）。
- **② §8.2 分类超时门限**：由统一 60 ms 改为 测温告警 15 ms / 禁止出光 30 ms、抽拉 50 ms、聚焦 50 ms、未知类兜底 60 ms；测温新增独立 `safe_warn` 告警档；新增公开判定出口 `sPlcCanDevMgrSafeTimeoutMs(class)` / `sPlcCanDevMgrClassSafeOk(class)` / `sPlcCanDevMgrTempWarn()`；`can_dev safe` 打印分档门限与每台 `to=/warn=`。（§8.2 告警 5 帧恢复、测温/抽拉超时锁存与 E74/E75 报警出口在 §4.1.8 补齐。）
- **③ 设备页聚焦头 PWR 字段**：`sPlcCanDevMgrPageText()` 原来用 `value_i32&0xFF`（聚焦头恒 0）打印功率，改为 `req_power`（§7.3 0x0301 body[1]）。
- **④ 枚举 ⑤/⑥ 身份与版本复核（§7.6）**：补读对象 `0x0001` UID（u64 8 B，应答 9 B 走 TP；低 32 位必须等于 ReportUID 的 UID32）、`0x0006` ClassCode（u16）、`0x0007` ProfileVer（u16，高字节主版本必须等于描述符/ReportUID）；任一不符 → `INCOMPAT`（E71）；已知三类 0x0101/0x0201/0x0301 加主版本硬门禁必须 `==1`。
- **⑤ §7.8 T5 参数范围前置校验**：温度 20000..90000（0.001 ℃）、位置 0..40000 µm、功率 0..100 %，越界 `sPlcCanDevMgrParamSet()` 直接返回 0 不发总线，CLI `can_dev param` 打印 out of range。
- **⑥ 工具侧同步**：`tools/can_twin/run_pcan.py` 的 `_VirtDev` 将 `0x0001` 改为 8 B u64（低 32 位=UID32，应答走 FF+FC+CF）、`0x0007` 改为 u16、收到 SetRate(0x06) 后实时打印并回显每台 `rate=`；`cmd_device` ping 模式保留 4 B 单帧旧口径并注明不参与九步枚举。
- **本轮验证（本机无 PCAN 硬件，仅代码/仿真侧）**：`tools/build.ps1 -Mode Inc` 0 Error / 0 Warning；`tools/audit_rules.ps1` 退出码 0；`python -m unittest discover -s can_twin/tests -t .` **41 条**通过（新增 `test_config_matrix.py` 8 条覆盖 §12 台数形态 0 台/单台×3/双台×3/三台共 8 种组合，含 E78 只拦功能不锁整机）；`python -m can_twin.run_p0` 7 场景 32 断言全过。
- **待真机（G5 + PCAN-USB 500 k）复测项**：SetRate 0x06 后假外设/真外设实际按 5 ms（测温/抽拉）、10 ms（聚焦）起 SAFE；`0x0001`(9 B)/`0x0006`(3 B)/`0x0007`(3 B) 读应答下 `can_dev scan` 仍 `bound=online=3`；分档超时注入（如 `--safe-bad-every` / `--hb-until`）下 `can_dev safe` 的 `ok/warn/to` 行为。**本轮未上板，不得把本节当实测记录。** → 2026-12-28 已在 G5 + PCAN-USB 台架复测，结果见 **§4.1.9 ①③④**（真外设/屏端项仍见 §4.1.9 ⑤⑦）。

### 4.1.8 2026-12-28 裁决落地与 P1 剩余收口（代码侧；台架复测见 §4.1.9）

- **事件实时性裁决落地**：按 2026-12-28 所有者裁决，事件端到端指标由 ≤3 ms 改为 **≤5 ms**；同步 §0.0/§0.3/§2/§7.3.1/§12/§14、`tools/can_twin/sim/scenarios.py`（S1 阈值 0.005 s）与 `tests/test_scenarios.py`（5.0 ms），并更新 `tools/can_twin/README.md` / `P0_REPORT.md`。理由：200 Hz 周期天然粒度，`SPLC_CANDEV_PERIOD_MS=5 ms` 下事件帧入环到被处理最坏即 5 ms；不重构轮询。
- **§8.2 恢复语义（主机管理器 + 仿真器）**：
  - 测温 15 ms 黄警 `safe_warn` 不再单帧清零，须连续 5 帧有效 SAFE（`SPLC_CANDEV_SAFE_GOOD_FRAMES=5`，`safe_good` 计数）才恢复；坏帧/CRC 错/alive 异常清计数；非测温类 `safe_warn` 恒 0（消除 age 超 65535 ms 误置）。
  - 测温 >30 ms、抽拉 >50 ms 超时置 `safe_latch=1`，有效帧只刷新显示值、`safe_ok` 保持 0，需操作者确认（重新 `scan` 枚举/重新使能，结构体重建清零）才恢复；聚焦 0x0301 与未知类不锁存、可自动恢复。
  - 新增 `sPlcCanDevMgrSafeLatched(class)`；`can_dev safe` 每设备行加 `latch=`。
- **§8.4 E74/E75 报警出口接 MainApp**：
  - 管理器新增 `SPLC_CANDEV_ALARM_TEMP_INVALID=5`（E75）、`SPLC_CANDEV_ALARM_PULLER_FAULT=6`（E74）；`prvAlarmRaw()` 对已使能在线测温/抽拉 `safe_ok==0` 判定，优先级 E70 > E75 > E74 > E71 > E78 > E73（600 ms 去抖不变）。→ 2026-12-28 第二轮裁决：测温 `safe_warn!=0`（黄警未锁存）同样进 E75 原始码，黄警也报 E75 并拦 READY（§4.1.11 ①）。
  - MainApp：`dcHmiLanguage` 新增 `ERR_CAN_DEV_TEMP_INVALID` / `ERR_CAN_DEV_PULLER_FAULT`（`"E75: Peripheral temperature invalid"` / `"E74: Peripheral puller fault"`），`canDevAlarmMsg()` 映射后自动复用现有主报警条与进 READY 硬拒绝；未做治疗中停光改造（仍属治疗安全路径接缝）→ 2026-12-28 第二轮已补：READY 全阶段（401/402/403/404）遇 can_dev 报警强制停光并退待机，报警消失不自动恢复（§4.1.11 ②）。
  - 仿真器 `sim/host.py` 同步恢复语义（`temp_warn/temp_good/temp_latched/puller_latched`；15–30 ms 只告警不锁出光、>30 ms 锁存不自动恢复、E75 连续 5 帧清除、抽拉 >50 ms 锁存不自动清 E74），`active_fault()` 优先级改为 E70 > E75 > E74 > E71 > E78 > E73；新增 `tests/test_timeout_recovery.py` 4 条用例。
- **本轮验证（无 PCAN 硬件，代码/仿真侧）**：`tools/build.ps1 -Mode Inc` 0 Error / 0 Warning；`tools/audit_rules.ps1` 退出码 0；`python -m unittest discover -s can_twin/tests -t .` **45 条**通过（41 + 新增 4）；`python -m can_twin.run_p0` 7 场景 32 断言全过（S1 事件实测 0.220 ms ≤5 ms）。
- **待真机/台架复测**：§8.2 恢复与锁存时序（15/30/50 ms）、E74/E75 主报警条与 READY 拒绝、事件端到端 ≤5 ms 示波器实测，仍需 G5 + PCAN-USB/真实外设。**不得把本节当实测记录。** → 2026-12-28 已在 G5 + PCAN-USB 台架复测恢复/锁存时序与 READY 拒绝（见 **§4.1.9 ④⑤**）；主报警条屏显、事件 ≤5 ms 真机时延仍未测（见 §4.1.9 ⑤⑦）。

### 4.1.9 2026-12-28 台架实测：G5 + PCAN-USB 500 k + 3 台假外设（§4.1.7/§4.1.8 真机复测）

> 本节是**实测记录**（台架 DESKTOP-285K：G5_TRI_A1_20260915 主板 + PCAN-USB + 3 台 Python 假外设 `tools/can_twin/run_pcan.py`；固件 = `7a89bc82` + 下方①的 scan 收尾时基修复，`tools/deploy.ps1 -Mode Full` 烧录，Code=372964，0 Error/2 Warning 属既有 usbh_cdc 基线）。原始日志在 `out/`（不入库）。假外设仍是 PC 软件，Windows 调度抖动几十 ms，**不能**用于 5 ms 量级时延实测（见⑦）。

- **① 真机发现并已修：scan 收尾时基未对齐 → 上电/重扫后首轮 Poll 误锁存**
  - 现象：`can_dev scan: bound=3 online=3` 后 1 s 内 node1（测温）就 `ok=0 warn=1 latch=1`，`can_dev list` → `safe=STALE alarm=5`（E75）；单台抽拉同样 `alarm=6`（E74）。
  - 根因：`sPlcCanDevMgrScan()` 逐台使能时把 `safe_tick` 写成"该台使能时刻"，但扫描还要继续枚举后续设备（约 100 ms+），扫描期间 `sPlcCanDevMgrPoll()` 不判超时；扫描结束后首轮 Poll 用"使能时刻"算 age，测温（30 ms）/抽拉（50 ms）已超门限 → 立刻 `safe_latch=1`。
  - 修复：`sPlcCanDevMgrScan()` 末尾（`s_scanning = 0` 之前）把 `state == SPLC_CANDEV_ST_ONLINE` 设备的 `safe_tick`、`last_seen` 统一切到 `prvNow()`。修后 `can_dev scan: bound=3 online=3 safe=0 took=160ms`、`can_dev safe: all_ok=1 temp_warn=0`（三台 ok=1 warn=0 latch=0）、`can_dev list: safe=ok alarm=0`（日志 `p1_final_verify.log`）。
- **② 工具侧 `tools/can_twin/run_pcan.py`**：心跳/SAFE 改**绝对排程**（累加到期点，迟到超一个周期才回落到 now），`recv` 等待掐到最近到期点（原 `now+period` 排程 + 固定 `recv(2 ms)` 让 SAFE 平均晚 1–2 ms，实测只跑到 ~144/144/86 Hz）；新增 `--gap NODE,AFTER_S,GAP_MS,GOOD` 故障注入（使能后 AFTER_S 秒起停发 SAFE GAP_MS，随后发 GOOD 帧；GOOD<0 发完恢复常态、GOOD≥0 发完永久停发 SAFE、心跳继续）。修后 SAFE 实测：node1 200.4 Hz、node2 200.4 Hz、node3 100.4 Hz（对应下发 5/5/10 ms）。
- **③ 枚举 / SetRate / 负载（§4.1.7 复测项）**
  - `reset_mcu` 后 15 s 零 CLI：`can_dev list` → `bound=3 online=3 safe=ok alarm=0`，三台 `hb=80~81`、`drop=0`；开机自动枚举（任务启动 200 ms 后）无需人工 scan。掉电绑定表 `slots=2/4`：`11110001→node1`、`22220002→node2`，`33330003` 取最小空闲 node3。
  - `can_dev scan: bound=3 online=3 safe=0 took=160ms` —— 枚举 ⑤/⑥ 新增的 `0x0001`(9 B)/`0x0006`(3 B)/`0x0007`(3 B) 复核经 TP 全部通过（任一不符会进 INCOMPAT/E71，`bound` 就不等于 3）。
  - `SetRate 0x06`：假外设日志 `<SVC ... [06 06 00 00 00 0A 00]>` → `SetRate node=0x01 uid=0x33330003 rate=10ms (100Hz)`，另两台 `05 00` → 5 ms；G5 `can_dev safe` 的 `cnt` 增量 200.4/200.4/100.4 Hz。
  - 带宽/负载：`can_dev rate 2000` → `rx=1059 tx=401 fps=529 load=13.7% (worst@150b 15.8%) 500k`（G5 自发的 401/2 s ≈ 200.5 Hz 是 SYNC）。3 台满配 13.7% 远低于 §13 P1 的 ≤30%。
- **④ §8.2 / §4.1.8 分档超时与恢复语义（实测，单台注入）**

  | 注入（`--gap`） | 设备/节点 | 实测结果 | 日志 |
  |---|---|---|---|
  | 停发 25 ms 后恢复常态 | 测温 node1 | `can_dev safe`: all_ok=1 temp_warn=0、node1 ok=1 warn=0 latch=0；`list` alarm=0 → 15–30 ms 只告警不锁存，warn 被后续有效帧清零、自动恢复 | `t3_gap25_resume.log` |
  | 停发 25 ms 后只补 4 帧有效帧再静默 | 测温 node1 | 4 帧不够清 warn（门限 5 帧）→ warn=1 保持，随后 age>30 ms → latch=1 ok=0；`list` alarm=5(E75)，设备仍 online（心跳未丢） | `t1_warn4.log` |
  | 停发 80 ms（>50 ms）后恢复 | 抽拉 node2 | 恢复后 cnt 照涨、age=9 ms（帧在解码）但 ok=0 latch=1 → alarm=6(E74)；重新 `can_dev scan`（操作者确认）后 ok=1 latch=0 alarm=0 | `t4_puller80.log` |
  | 停发 80 ms（>50 ms）后恢复 | 聚焦 node1 | 不锁存：恢复后 ok=1 warn=0 latch=0，alarm=0 | `t5_focus80.log` |

- **⑤ §8.4 E75/E74 的 READY 硬拒绝（实测）**：E75 锁存态（alarm=5）注入 READY 按键位 → 串口 `..\..\MainApp\dcHmiApp.c,4309,dcHmiLoop:ready refused, can_dev alarm msg=73`（msg 73 = `ERR_CAN_DEV_TEMP_INVALID`），按键位被消费（`reg_bit 1646` 1→0，RRES）；E74 态（alarm=6）→ `msg=74`（`ERR_CAN_DEV_PULLER_FAULT`）。**口径限制**：台架 HMI 屏未接（`system_info`: `PAGE=7 STEP=301`，停在开机密码页），故用 `reg_set 349 400 confirm` 把 `EM_HMI_OPERA_STEP` 强置 STANDBY + `reg_bit_set 1646 1 confirm` 注入按键位来打这条分支；**主报警条屏上文案与真实触屏按 READY 仍待屏到位复验**（文案映射走 `updateWarnMsgDisplay(canDevAlarmMsg())`，代码上复用既有刷新；未做屏端抓图）。→ **2026-12-28 HmiTwin 触摸屏仿真器联机复测已补**（DESKTOP-285K，HmiTwin 重编译连 COM1 115200）：开机密码页 7 用 HmiTwin 点击 `0 0 0 0`+ENTER（普通模式）正常进待机页 9（`STEP=400`）；E75 锁存态待机页报警栏实显 `E75: Peripheral temperature invalid`，点 `GDDC_PAGE_STANDBY_KEY_STANDBY`（真实 `B1 11` 按钮帧）→ 串口 `ready refused, can_dev alarm msg=73`，页面仍停 9 且报警栏文本保持；重启无注入假外设 + `can_dev scan` 后报警栏清空、再点同键 → `page=26 GDDC_PAGE_READY`、`STEP=403`（放行）；页 26 点 `GDDC_PAGE_READY_KEY_READY` 回到页 9；E74 锁存态报警栏实显 `E74: Peripheral puller fault`，点 READY 键 → `msg=74`，重扫后恢复放行进 26。**残留**：物理 DC10600M101 实屏与 HmiTwin Canvas 渲染的像素级差异、VisualTFT 设备页本体仍属所有者/实屏复验；HmiTwin 联机截图 `out/hmitwin_e75_standby.png`（不入库）。
- **⑥ SYNC 相序实测与观测副作用**：`reset_mcu` 后 15 s 零 CLI：`sync=1620(avg/max=5/21ms n=1619)`；`can_dev rate 2000` → `tx=401`（≈200.5 Hz）。CLI 大量打印会把 SYNC 拉出尖峰：`can_dev list` 一行 460 余字符走调试串口 115200 **轮询 TX 阻塞约 40 ms**，cliTask（优先级 8）高于 canDevMgr（优先级 2），期间 canDevMgr 得不到 CPU → `sync max` 记到 47–50 ms，且超 30 ms 就可能把测温/抽拉写进 `safe_latch`（实测出现 `safe`/`list` 打印后 latch=1，重新 scan 即清）。属**台架 CLI 观测副作用**（治疗路径不走 CLI 输出）；复测读 `safe`/`list` 时须区分"打印本身造成的锁存"。改进方向（未做）：CLI 输出改中断/DMA，或降 cliTask 优先级。→ 2026-12-28 第二轮已把 `cliTask` 优先级 8→1（低于 `canDevMgr` 2），CLI 连续长打印期间 `sync max` 由 42–76 ms 降到 8 ms（§4.1.11 ③）；中断/DMA 输出仍未做。
- **⑦ 事件端到端 ≤5 ms：本轮仍无法在真机测**。EVENT 帧体与 AckEvent(0x05) 的字节布局未进 §7.8 T1–T6 冻结（§4.1.6 遗留），固件尚无事件路径；仿真 S1 的 0.220 ms 与"200 Hz 粒度 ≤5 ms"只是口径/仿真结论，真机时延需协议冻结后 + 真实外设 + 示波器/逻辑分析仪按 §12 测。
- **⑧ 台架工具坑（非固件）**：PCAN-USB 长跑偶发"硬件仍 ACK、`CAN_Read` 恒空"挂死 → `pnputil /restart-device` 重启设备（本机经 UAC 提权）；`run_pcan periph` 直跑偶发用户态卡死（进程在、日志停）→ 用带看门狗线程栈 dump 的包装脚本跑；两者都会表现为 G5 侧设备离线 → E70，须与固件问题区分。另 `can_dev rate 2000` 这类 2 s 命令期间若假外设/PCAN 抖动 >30 ms 也会造成一次锁存（见⑥，非 rate 命令本身）。


### 4.1.10 2026-12-28 台架复测：测温周期放宽到 100 ms（所有者裁决）落地验证

> 本节是**实测记录**（台架 DESKTOP-285K：G5_TRI_A1_20260915 + PCAN-USB 500 k + 3 台假外设 `tools/can_twin/run_pcan.py` + HmiTwin 触摸屏仿真器 COM1 115200；固件 = 本次改动经 `tools/deploy.ps1 -Mode Full` 烧录，Code=372984，0 Error/2 Warning 属既有 usbh_cdc 基线）。原始日志在 `out/`（不入库）。

- **① 裁决与代码改动**：0x0101 测温 SetRate 5 ms → **100 ms（10 Hz）**（新增 `SPLC_CANDEV_RATE_TEMP_MS=100u`，`sPlcCanDevMgrScan()` ⑦ 按类分档：测温 100 ms / 抽拉 5 ms / 聚焦 10 ms）；测温超时按 3 帧/6 帧由 15/30 ms 等比换算为 `SPLC_CANDEV_SAFE_WARN_MS=300u`、`SPLC_CANDEV_SAFE_TEMP_STALE_MS=600u`，`SAFE_GOOD_FRAMES=5`（=500 ms 清 warn）不变；抽拉/聚焦 50 ms、心跳 300 ms、管理器轮询 `SPLC_CANDEV_PERIOD_MS=5 ms` 均未动。仿真侧 `PROFILES[0x0101].period_ms=100`、`TIMEOUT_WARN_S/SAFE_S=0.300/0.600`，单测 45 条 + P0 7 场景 32 断言全绿（S4 实测 offline 300 ms / 禁出光 568 ms）。
- **② SetRate 与周期实测**：假外设日志 `SetRate node=0x01 uid=0x11110001 rate=100ms (10Hz)`、`node=0x02 uid=0x22220002 rate=5ms (200Hz)`、`node=0x03 uid=0x33330003 rate=10ms (100Hz)`；`can_dev safe` 的 `cnt` 增量 node1 152 帧/15 s（≈10 Hz）、node2 3033（≈200 Hz）、node3 1516（≈100 Hz），`bad=0`；`can_dev scan: bound=3 online=3 safe=0 took=155~165 ms`；固件自报 `timeout: temp=600ms(warn=300ms) puller=50ms focus=50ms other=60ms`。
- **③ 带宽/负载**：`can_dev rate 2000` → `rx=680 tx=400 fps=340 load=8.8% (worst@150b 10.2%) 500k`（改前测温 200 Hz：`rx=1059 tx=401 fps=529 load=13.7% worst 15.8%`）；SYNC 仍 ≈200 Hz。
- **④ §8.2 分档时序（实测，单台测温注入，`--gap` 见 §4.1.9 ②）**

  | 注入 | 实测 | 结论 |
  |---|---|
  | 停发 420 ms 后恢复常态（`--gap 1,1.0,420,-1`） | age=298 ms 时 `warn=0`；age=439/581 ms 时 `ok=1 warn=1 latch=0`、`temp_warn=1`（`all_ok=1`）；恢复后 age 回落到 24 ms 但 `warn=1` 保持，`cnt` 11→14（恢复后第 5 帧）才 `warn=0 temp_warn=0` | 300 ms 黄警不锁出光；warn 只能由有效帧清、连续 5 帧才清 |
  | 停发 420 ms 后只补 3 帧再静默（`--gap 1,1.0,420,3`） | 3 帧（`cnt` 9→12）后 `warn` 仍 1；age=705 ms 时 `ok=0 warn=1 latch=1`；随后静默 latch 保持；`can_dev list` → `safe=STALE alarm=5`(E75)，node1 仍 `online`（心跳未丢） | 3 帧不够清 warn；>600 ms 锁存并报 E75 |
  | 停发 700 ms 后恢复（`--gap 1,1.0,700,-1`） | 恢复后帧照到（`cnt=47`、`age=79 ms`、`val` 刷新）但 `ok=0 warn=1 latch=1`，`alarm=5`(E75) | 锁存后有效帧只刷新显示值、不自动解除；需操作者确认 |
  | 恢复常态 + `can_dev scan` | `bound=3 online=3 safe=0`；`safe`: `all_ok=1 temp_warn=0`、三台 `ok=1 warn=0 latch=0`；`list alarm=0` | 重扫=操作者确认，清锁存 |

- **⑤ HMI（HmiTwin 联机，COM1 115200）**：密码页 7 点 `0 0 0 0`+ENTER → 待机页 9；E75 锁存态待机页报警栏实显 `E75: Peripheral temperature invalid`；点 `GDDC_PAGE_STANDBY_KEY_STANDBY` → 串口 `dcHmiApp.c,4309,dcHmiLoop:ready refused, can_dev alarm msg=73`，页面停 9、报警栏保持；`can_dev scan` 恢复后报警栏清空（`TEXT_WARN` 空），再点同键 → `@HMI notify page=26`（`/api/state` page=26，放行）。
- **⑥ 观测副作用变化**：测温门限放宽到 300/600 ms 后，CLI `can_dev safe`/`list` 阻塞打印（~20–40 ms，SYNC 峰值 42–76 ms）**不再**把测温/抽拉打进 `safe_latch`——本轮全程 `sync avg/max=5/42~76ms` 下三台 `ok=1 latch=0`（§4.1.9 ⑥ 的 SYNC 尖峰仍在，误锁存风险随门限放宽消除；尖峰本身未修）。
- **⑦ 台架工具观察（非固件）**：`--gap` 复测期间有两次 `can_dev scan` 得 `bound=2`（缺抽拉 0x22220002：其 UID 上报槽位 14 ms 贴近 20 ms 枚举窗口，Python 调度抖动下偶发漏收）；同一固件随后 `scan` 即恢复 `bound=3`。枚举窗口/槽位余量是否加大列待办，不影响本轮结论。→ 2026-12-28 第二轮曾试窗口 20→36 ms，**同日所有者澄清裁决：窗口本身设为 20 ms（现状不变），已回退 20 ms**；回退后端到端实测见 §4.1.12。

### 4.1.11 2026-12-28 第三轮台架实测：黄警 E75 / READY+EMITING 强制停光 / CLI 降优先级 / 枚举窗口（曾试 36 ms，已回退 20 ms）

> 实测记录（DESKTOP-285K：G5_TRI_A1_20260915 + PCAN-USB 500 k + 3 台 Python 假外设 `tools/can_twin/run_pcan.py` + HmiTwin 触摸屏仿真器 COM1 115200；固件 = 本次改动经 `tools/deploy.ps1 -Mode Full` 烧录，Code=373308，0 Error/2 Warning 属既有 usbh_cdc 基线）。原始日志在 `out/`（不入库）。

- **① 黄警（未锁存）即报 E75（代码 + 实测）**：`sPlcCanDevMgr.c prvAlarmRaw()` 的 E75 原始码条件由 `safe_ok==0` 扩为 `(safe_ok==0) || (class==0x0101 && safe_warn!=0)`（`sPlcCanDevMgr.h` 注释同步；仿真 `sim/host.py` 原本已是 warn→E75，无需改）。实测注入 `--gap 1,1.0,420,4`（node1 停发 420 ms→补 4 帧不足 5 帧清警→永久静默），`can_dev list` 高频轮询（`out/hw_r2_warn_only_e75.log`）：最早 1809 ms 起 `safe=ok ... alarm=5`（黄警未锁存，`ok=1 warn=1 latch=0`）持续约 550 ms，至 2354 ms 后转 `safe=STALE ... alarm=5`（>600 ms 锁存，`ok=0 latch=1`）；期间设备仍 `online`（心跳未丢）。即 300 ms 黄警经 600 ms 去抖即可上报 E75，不再等 600 ms 锁存才报。
- **② READY 全阶段强制停光 + 退待机 + 不自动恢复（代码 + HmiTwin/串口实测）**：`dcHmiApp.c` 在 READY 步骤分派前加统一守卫（`EM_HMI_OPERA_STEP ∈ {401 READY_LOAD_PARA, 402 READY_LOAD_DONE, 403 LASER_WAIT_TRIGGER, 404 LASER_EMITING}` 且 `canDevAlarmMsg()!=ERR_NO_ERROR`）：`EDLAR()` 停光、`prvSpeakerStop()` 停声、DAC0–7/16/17 清零、停 2 s 定时器、`returnStandbyDisplay()` 回待机页并 `updateWarnMsgDisplay()` 强制重发报警码（SetScreen 重绘会把报警栏恢复空串，先清缓存再重发）。
  - E75 锁存态待机页点 `GDDC_PAGE_STANDBY_KEY_STANDBY` → 串口 `dcHmiApp.c,4310,dcHmiLoop:ready refused, can_dev alarm msg=73`，页面保持 9、报警栏保持 `E75: Peripheral temperature invalid`（HmiTwin `/api/state`）。
  - 无报警进入 READY 页（page=26）后杀假外设注入 E70：串口 `dcHmiApp.c,4501,dcHmiLoop:can_dev alarm forced stop, step=402 msg=69`（另一轮为 `step=403`）→ `@HMI notify page=9`，HmiTwin page=9 且报警栏 `E70: Peripheral offline`。
  - EMITING 分支（避开真实出光，用 CLI `reg_set 349 404 confirm` 注入步骤 404 + 报警在存）→ 串口 `can_dev alarm forced stop, step=404 msg=73/69` → page=9，报警栏保留 `E75: Peripheral temperature invalid`（首版此处报警栏被 SetScreen 重绘清空，已按上款修复并复测）。
  - 报警消失后不自动恢复：重启正常假外设 + `can_dev scan` → `alarm=0`、报警栏清空、页面仍停 9（未自动回 READY/未起光）；点 `GDDC_PAGE_STANDBY_KEY_STANDBY` 才人工进 page=26，点 `GDDC_PAGE_READY_KEY_READY` 回 page=9。
- **③ CLI 降优先级（实测）**：`freertos.c` `cliTask_attributes.priority` `osPriorityLow(8)` → `osPriorityIdle(1)`（低于 `canDevMgr` 的 `tskIDLE_PRIORITY+2=2`，`.ioc` `cliTask,8,1024`→`cliTask,1,1024` 同步）。实测连续 6 s 每 120 ms 发一条 `can_dev list`（共 48 条长打印）期间，`can_dev list` 自带统计 `sync=5802(avg/max=5/8ms n=5800)`（改前同口径 42–76 ms），三台全程 `ok=1 latch=0 drop=0`。
- **④ 枚举窗口（曾试 36 ms，已回退 20 ms）**：`SPLC_CANDEV_ENUM_WINDOW_MS 20u→36u`（最大槽位 `(1+CRC8&7)×2 ms=16 ms` + 20 ms 余量；`run_pcan.py` 实现即 `(1+(crc8&7))×2 ms`）。36 ms 下 3 台假外设正常在线连续 6 次 `can_dev scan` 全部 `bound=3 online=3 safe=0`，`took=168–174 ms`。**同日所有者澄清语义：窗口本身设为 20 ms（即现状不变）**，已回退 `20u`（不因 PC 假外设调度抖动加宽）；回退后端到端实测见 §4.1.12。
- **⑤ 事件 ≤5 ms 真机实测方案（待协议冻结，未测）**：① 先冻结 EVENT 帧与 AckEvent(0x05) 字节布局（§4.1.6 遗留，写入 §7.8 T1–T6）；② 真外设 + 逻辑分析仪/示波器双通道法：外设按键/采样触发点打 GPIO-A（上升沿），主机收到 EVENT 帧进入处理/置标志处打 GPIO-B，双臂测 A→B 延时，连续 1000 次取 p50/p95/p99/max，门限 ≤5 ms（同时记录主机 `SPLC_CANDEV_PERIOD_MS=5 ms` 轮询等待贡献，用于判定是否需中断置标志优化）；③ 无 GPIO 打点条件时可用主机 CLI 读 DWT CYCCNT：CAN RX 中断置时间戳 + 处理落地时间戳，统计同一分布。假外设/PC Windows 调度抖动几十 ms，不能用于该量级实测。
- **⑥ 实屏复验待办**：物理 DC10600M101 实屏像素级外观、VisualTFT 设备页/报警栏本体与外设节点一并复验，等外设节点完成后再测（记入 `MCU_Application/Doc/软件缺陷列表.md` 待办，不阻塞本轮）。
- **⑦ 质量门**：`tools/build.ps1 -Mode Full` 0 Error/2 Warning（既有 usbh_cdc 基线），`tools/audit_rules.ps1` 退出码 0，单测 45 条、P0 7 场景 32 断言全绿。


### 4.1.12 2026-12-28 第四轮台架实测：can_dev EXX 并入 R_FAULT 统一退 READY + 枚举窗口回退 20 ms


> 实测记录（DESKTOP-285K：G5_TRI_A1_20260915 + PCAN-USB 500 k + 3 台 Python 假外设 `tools/can_twin/run_pcan.py` + HmiTwin 触摸屏仿真器 COM1 115200 + `tools/cli_serial.ps1` COM2 115200；固件经 `tools/deploy.ps1 -Mode Full` 全量构建烧录，0 Error / 2 Warning 属既有 usbh_cdc 基线）。原始日志在 `out/`（不入库）。


- **① can_dev EXX 并入 R_FAULT 统一故障路径（所有者裁决：与设备故障同一条路径，风格统一）**：

  - `statusLoop.c` 故障聚合在 `R_ESTOP`/`R_INTERLOCK` 后新增 `#if CONFIG_BOARD_HAS_CAN flag |= (sPlcCanDevMgrAlarm() != SPLC_CANDEV_ALARM_NONE); #endif`——E70/E71/E73/E74/E75/E78 与硬件故障同级置 R_FAULT（含黄警 E75 的 600 ms 去抖后），待机页沿用 `if(LD(R_FAULT))` 故障分支：禁触控、报警音、CAN 兜底分支显示对应 E7x 文案。

  - `dcHmiApp.c` 删除原 can_dev 专用守卫，改为 READY 全阶段（401/402/403/404）统一守卫：`LD(R_FAULT)` 成立即 `EDLAR()` 停光、`prvSpeakerStop()` 停音、DAC0–7/16/17 清零、停 2 s 定时器、`returnStandbyDisplay()`、`standbyKeyValue(0)`、清报警栏缓存后返回；补上原 401/402（LOAD_PARA/LOAD_DONE）本不检查 R_FAULT 的缺口。报警消失后不自动恢复出光/不回 READY，须操作者重新按 READY。

  - **实测 1（READY 402 杀假外设 → E70）**：HmiTwin 点 `GDDC_PAGE_STANDBY_KEY_STANDBY` 进 page 26（STEP=402），杀假外设后串口 `dcHmiApp.c,4500,dcHmiLoop:ready fault exit(R_FAULT), step=403 can_msg=69` → `@HMI notify page=9`，HmiTwin page=9 报警栏 `E70: Peripheral offline`、`reg_bit 1595=1`（R_FAULT）、`reg_get 349=400`；故障态点 READY 被忽略（page 仍 9、STEP=400）。重启假外设 + `can_dev scan` → `alarm=0`、R_FAULT=0、报警栏清空、页面仍停 9；人工点 READY 才进 page 26。

  - **实测 2（READY 402 注入测温黄警/锁存 → E75）**：`--gap 1,1.0,420,4` 同法进 READY，串口 `ready fault exit(R_FAULT), step=402 can_msg=73` → page=9，报警栏 `E75: Peripheral temperature invalid`、R_FAULT=1；故障态点 READY 被忽略；重启正常假外设 + 重扫后 `alarm=0`、R_FAULT=0、报警栏清空、页面仍停 9、不自动出光。

  - **实测 3（EMITING step 404 强停，避开真实出光）**：待机页 E70 在存（R_FAULT=1）时 CLI `reg_set 349 404 confirm` 注入步骤 404 → 串口 `ready fault exit(R_FAULT), step=404 can_msg=69` → page=9/STEP=400、E70 保留、R_FAULT=1（停光/清 DAC/停音路径执行）。

- **② 枚举窗口按所有者裁决回退 20 ms**：`SPLC_CANDEV_ENUM_WINDOW_MS 36u→20u`（注释同步：窗口本身 20 ms，不再加 20 ms 余量）。回退后 3 台假外设（槽位 10/14/8 ms）连续 6 次 `can_dev scan` 全部 `bound=3 online=3 safe=0`，`took=151–162 ms`（20 ms 窗口口径；槽位最大 16 ms < 20 ms 窗口，留 4 ms 裕量）。

- **③ 新规范文件**：起草 `MCU_Application/Doc/CAN外设节点通信协议_v1.0.md`，字节级覆盖物理层/ID/TP/SVC/对象字典/描述符 TLV/SAFE/心跳/SYNC/枚举九步/状态机/超时矩阵/报警码/EVENT 与 AckEvent（§7.8 新增 T7 定稿）/实现伪代码/测试向量与验收清单，供其它 AI 直接实现外设节点与主机通信软件。

- **④ 质量门与回归**：`tools/build.ps1 -Mode Full` 0 Error/2 Warning（既有 usbh_cdc 基线）；`tools/audit_rules.ps1` 退出码 0；45 单测 + P0 7 场景 32 断言全绿；提交前还原 `RTE_Components.h`。实屏复验仍按待办等外设节点完成后进行。

### 4.1.13 2026-12-28 所有者裁决：CAN 外设报警功能临时全部屏蔽（外设未就绪，不正式发布）

- **板级开关**：`config/G5_TRI_A1_20260915/BoardConfig.h` 新增 `CONFIG_CAN_DEV_ALARM_ENABLE 0`（`sPlcBoardCap.h` 兜底同为 0）；置 `1` 即恢复全部 E70/E71/E73/E74/E75/E78 报警动作。
- **屏蔽范围（`=0` 时）**：`sPlcCanDevMgrAlarm()` 恒返回 `SPLC_CANDEV_ALARM_NONE`，`prvAlarmUpdate()` 不计算/不保持报警码且 `s_alarm=0`：
  - 不置 `R_FAULT`（`statusLoop` 的 CAN 并入分支恒为假，纯 CAN 故障不会触发 READY 401–404 停光/退待机）；
  - `canDevAlarmMsg()` 恒为 `ERR_NO_ERROR`：READY 入口不因 CAN 报警拒绝，待机报警栏不显示 E7x，不触发 CAN 故障蜂鸣/禁触控；
  - `can_dev list` 的 `alarm=` 恒为 0；`can_dev need` 输出改为 `E78 alarm masked`。
- **保留不变（台架调试可继续）**：CAN 枚举/绑定/心跳/SAFE 周期与超时判定、`safe_ok`/`safe_warn`/`safe_latch` 内部状态、`can_dev scan/list/safe/cap/rate/page/param/bind` 命令、描述符/功耗/能力校验全部照常；`can_dev safe` 仍可观测超时/锁存/黄警。
- **其它故障不受影响**：急停/温度/联锁/湿度/流量/光纤/RFID/无线适配器等硬件故障的 `R_FAULT` 路径与 READY 守卫保持原样。
- **恢复方法**：将 `CONFIG_CAN_DEV_ALARM_ENABLE` 置 `1` 并完整 Rebuild；无需改 MainApp/管理器调用点。§4.1.11/§4.1.12 的 CAN EXX 报警/HMI/R_FAULT 台架记录为开关=1 时的历史实测，开关=0 时相应报警行为按本节屏蔽。



```
[治疗仪 0x00]═══[外设A]═══[外设B]═══[外设C]
  120Ω(板上)   IN  OUT   IN  OUT   IN  OUT(端接)
               ↑ 24V/CAN 在本机内"直通"，不经过本机电源开关
   每段 ≤ 0.6 m（3 段 ≤ 1.8 m），总长 ≤ 2 m；节点总数 4（含主机）
```

规则：
1. **链式（daisy-chain）**，治疗仪固定在一端；**节点总数 4（含主机），即 3 台外设可同时在线**（2026-12-22 定案）。协议地址仍保留 8 个（见 5.5），产品配置区 `CAN_MAX_NODES = 4`——**上限改配置不改协议**。
2. **每个外设两只 4 芯口（IN / OUT）**，24V、GND、CANH、CANL 在机内**硬直通**（不走本机电源开关）。好处：中间某台设备没上电或固件挂了，下游仍能工作；代价：中间设备内部短路会拖垮下游，所以**每台设备自己的支路必须有本地保险/PTC**。
3. 端接：**只有链的两端各 120 Ω**，中间节点一律不端接。末端判定三选一：
   - 首选：OUT 口插"端接堵头"（物理件，最不会错）；
   - 次选：OUT 口带机械检测脚，未插下游线时自动投 120 Ω；
   - 兜底：DIP/焊桥 + 设备上报"是否端接"标志，主机枚举时校验并报警。
4. 支线（stub）≤ 0.1 m；**总线总长 ≤ 2 m**（3 台外设时每段 ≤ 0.6 m）。2 m 之下 500 k 的传播延迟与分布电容都可以忽略，端接甚至允许只在一端（不推荐，保留双端以便延长线）。
5. 线束：CANH/CANL 必须**双绞**（连接器 2/3 脚相邻，已满足），24V/GND 另一对；建议整体屏蔽，屏蔽层**只在治疗仪端接机壳**。
6. 连接器必须**带键位并区分 IN/OUT**（见 H2）。链式下每条线两端都是 4 芯口，插错方向/插错设备的概率比单口高得多。
7. 单点故障：链路断在中间 → 下游全失联。**每个外设必须能独立安全停机**；主机必须在 ≤100 ms 内算出"哪些设备掉了、当前治疗配置是否还成立"，并把结论送到安全逻辑。
8. 热插拔：只允许在非治疗状态插拔；插入后由主机走枚举（见 7.6），**不得**因为"总线上多了一个节点"就自动纳入治疗配置。
9. **外设数量可变，但主机不假设"配置集合"固定**：**插一台就可用一台**——0 台（纯基础机，只用本地传感器+脚踏）、1 台、2 台、3 台都是合法状态，**没有任何规格要求把外设插满**。校验的对象不是"设备清单是否齐全"，而是"当前这个动作需要的能力是否具备"（能力位见 4.2.1）；只有被点选的功能缺能力才报 `E78`，**且只拦该功能，不锁整机**。

### 4.2.1 外设数量可变与"能力按需校验"（0–3 台任意组合）

总线定位是**能力扩展口**，不是"必须凑齐的背板"。三条硬原则：

1. **缺设备不是故障**。主机启动后先按实际在线设备建立"能力集"，HMI 只点亮具备的功能；不具备的功能**灰显**并示因（"未接入测温手柄"），**不进报警条、不点灯、不出提示音**。
2. **报警只看"当前动作缺不缺能力"**，不看"设备清单全不全"。判定式：
   \[
   \text{required}(mode) \subseteq \text{online-capability}(t) \;\Rightarrow\; \text{允许}
   \]
   不满足时 `E78` 的语义是"**该功能所需外设未就绪**"，作用于当前方案/按钮，**不把整机锁进故障态**——基础机永远能出光（本地硬件保护链独立于 CAN）。
3. **能力位必须前向兼容**：沿用对象字典 `0x0008` / TLV `0x06` 的 `Capability u32`，只新增定义、不改结构；**未知位一律忽略**（老主机遇新外设不误判）。

能力位定义（v0.1.6 起，位号固定不再挪动）：

| 位 | 名称 | 提供者 | 缺了影响哪个功能 |
|---|---|---|---|
| b0 | `TEMP_MEASURE` | 测温手柄 | 光纤温度显示与测温相关方案灰显 |
| b1 | `TEMP_CLOSED_LOOP` | 测温手柄 + 固件 | 闭环温控不可选（仅开环） |
| b2 | `PULLER_AXIS` | 抽拉机构 | 自动抽拉不可选（只能手动/固定） |
| b3 | `PULLER_POS_FB` | 抽拉机构 | 位置闭环与失步检测不可用 |
| b4 | `HANDLE_INPUT` | 聚焦头 / 手柄按键 | 手柄控制出光不可用 |
| b5 | `FOCUS_AIM` | 聚焦头 | 瞄准/理疗头功能不可选 |
| b6–b31 | 预留 | — | **必须忽略** |

各台数下的功耗与带宽（由 §4.3 预算与 §7.3.1 带宽表按实际在挂设备折算，非另立一套口径）：

| 在挂设备 | 稳态 | 最坏峰值 | 负载（估） |
|---|---|---|---|
| 无（基础机） | 0 | 0 | ≈6%（仅 SYNC + 主机心跳） |
| 测温 | 80 mA | 150 mA | ≈12% |
| 聚焦头 | 60 mA | 100 mA | ≈9% |
| 抽拉 | 200 mA | 900 mA | ≈12% |
| 测温 + 聚焦头 | 140 mA | 250 mA | ≈16% |
| 测温 + 抽拉 | 280 mA | 1000 mA | ≈18% |
| 聚焦头 + 抽拉 | 260 mA | 950 mA | ≈16% |
| 三台 | 340 mA | 1040 mA | ≈22% |

> 注（2026-12-28）：测温 0x0101 周期放宽到 100 ms 后，上表含"测温"的组合负载再降约 4~5 个百分点（测温 200 Hz→10 Hz），其余组合不变。

> 结论：**设备越少越宽松**，配额与带宽都不是"必须满配才能跑"的约束。反过来说，协议也不为"少配"做特殊分支——同一套枚举、同一套配额求和，数量只是求和项个数。

**对后续设计的连带要求**（写进 P1 验收）：
- HMI 设备页与治疗参数页必须支持**1/2/3/0 台四种形态**，不能出现"设备页空白但无提示"的状态；
- 治疗方案的"能力需求集合"随方案走（数据驱动的配置表，不是代码里写死 3 台）；
- **病历与本协议无关**：不动病历 CSV（保持 13 列）、不动 `treatmentLog_t`；0 台治疗产生的病历与现状完全一致（见 8.4.1）；
- 出厂与售后话术：**外设是选配，不是必需**。

### 4.3 供电与功耗配额（24 V / 1.5 A 全口共享）

| 项 | 规范 |
|---|---|
| 输入电压 | 24 V 标称，工作范围 **18–30 V**；外设欠压保护 ≤17.5 V、过压保护 ≥32 V |
| 全口额定 | **1.5 A（36 W）**；协议内设计上限取 **1.2 A**，留 20% 给浪涌与线损 |
| 单台预算 | 见下表，超预算的设备在枚举阶段就被拒绝 |
| 线损 | 22AWG（0.33 mm²）双程 0.106 Ω/m；**2 m × 1.2 A → 0.25 V** 压降，可忽略；外设输入下限仍按 18 V 设计 |
| 地偏移 | **常态 0.25 V**、电机启动峰值（3 A/10 ms）约 0.64 V；离 CAN 收发器 ±12 V 共模上限还有 ≥18× 余量（见 4.5） |
| 浪涌 | 热插冲击 ≤ 3 A、≤ 10 ms；外设侧 ≥ 470 µF 储能 + eFuse/NTC 限流 |
| 掉电检测 | 外设必须检测 24 V 跌落并提前 ≥5 ms 上报"掉电预警"，用于保存标定/收尾 |
| 主机侧 | 必须能回答"这一口有没有电、电流多大、有没有过流"（H1 的 ADC 采样） |

建议的单台预算（**按台累加，实际在挂几台就加几项**；3 台满配时 1.5 A 余量仍充足，各台数组合见 4.2.1）：

| 设备类 | 稳态 | 峰值 | 峰值时长 | 说明 |
|---|---|---|---|---|
| 0x0101 测温手柄 | 80 mA | 150 mA | 持续 | MCU + AFE + 光源 |
| 0x0301 聚焦头 | 60 mA | 100 mA | 持续 | MCU + 按键/指示 |
| 0x0201 抽拉机构 | 200 mA | 900 mA | ≤300 ms | 电机启动/堵转 |
| **3 台合计** | **340 mA** | **最坏 1040 mA** | — | 见下方算法 |

**功耗配额流程（必须实现，否则 1.5 A 一定会被某台设备吃穿）**：
1. 枚举时读描述符 `PowerProfile`（稳态/峰值/峰值时长/上电冲击/供电来源），主机累加**只算总线取电部分**；
2. **逐台裁决**：对每台总线取电设备校验 `Σ(其他设备稳态) + 本机峰值 ≤ 1.2 A`；不满足的那一台 → 对它回 `NRC 0x04` 并**只拒绝这一台**（其余设备照常使能），HMI 提示"XX 功耗超限，请减少设备"。
   - 必须是"逐台"而不是"整轮一刀切"：一刀切会让后插的一台劣质设备把已经在用的三台一起踢下线，用户看到的现象是"插个东西整机外设全掉"，极难解释。
   - **注意：不能写成 `Σ稳态 + max(峰值)`**，那样会把峰值设备自己的稳态算两遍。3 台同时挂在最坏情况是 `80 + 60 + 900 = 1040 mA`，仍有 160 mA 余量。
3. 运行时，电机类设备启动前必须 `Write 0x2005 = 1` 申请"峰值窗口"，主机按当前余量回 ACK/NACK，窗口 300 ms 后自动失效；
4. 实测电流与申报值偏差 > 30% → 报警"外设功耗异常或线缆老化"，并禁止进入治疗。

> 2 m 线长让线损与地偏移都退到可忽略，**功耗配额现在只剩"电机峰值"一个真实约束**，且在 3 台满配下也还剩 160 mA 余量（约 13%）。**只挂 1–2 台时约束更松**（见 4.2.1 组合表）；抽拉机构若后续加码（更大电机/更快加减速），优先走 4.3.1 的自带供电，而不是去动 1.2 A 这条线。

#### 4.3.1 外设自带供电（2026-12-22 所有者允许，须守五条）

允许外设在自带 IEC 60601 合规电源的同时接总线，但它会把"共地"这件事变成一项必须写进规范的设计约束：

1. **GND 仍必须共**：总线不隔离（已定案），外设自带电源的地必须与 24 V/GND 脚（`CN8-4`）相连，CAN 收发器才有共同参考。**"自带电源"不等于"可以浮地"。**
2. **外设电源须为 II 类（双重绝缘、二次侧浮地、不接 PE）**，或至少保证其二次侧不引入保护接地。否则两套电源的地互联，会把 PE 经总线引进治疗仪，破坏主机侧的漏电流与绝缘配合。
3. **CAN 收发器必须由总线 24 V 供电**（经小 DC-DC 取 5 V/3.3 V），**不得**由外设自备电源供。这样"外设主电源掉了、总线还在"时，主机仍能收到它的故障/离线事件，而不是无声消失。这条是本方案里最容易做错、也最值钱的一条。
4. **功耗配额只算总线取电那部分**：描述符 `PowerProfile` 的 bit7-6 标"总线/自带/混合"，主机只对"总线"部分求和放行；混合供电设备必须申报"两路各取多少"，否则按全部算在总线上（保守）。
5. **两路电同时存在时的倒灌**：自带电源与总线 24 V 之间必须有 OR-ing（理想二极管/肖特基 + 软启动），禁止直接并联；两路都断时设备必须能安全停机并保持 CAN 静默，不得反复 Bus-Off 干扰总线。

> 顺带的好处：自带供电的设备可以吃掉抽拉机构那 900 mA 峰值，把 1.2 A 配额整个让给测量类设备——如果抽拉机构最终因为电机峰值被卡，这是最省事的解法。

### 4.4 EMC 与防护（外设侧最低要求）

- CAN 接口：共模电感 + TVS（±30 V 以上钳位，如 PESD1CAN），总线耐 ±8 kV 接触放电。
- 24 V 输入：SMBJ33A 级 TVS + 反接 MOS + π 滤波 + 软启动。
- **总线不隔离**（已定案）：CAN 地与 24 V 地同网络，因此 CAN_GND 必须走 4 号专用脚，**严禁**借屏蔽层或机壳回流。
- **病人接触部分仍必须隔离**（2026-12-22 定案：**隔离变压器**）：测温探头、聚焦头等与患者接触的前端，通过隔离变压器与其 24 V/GND/CAN 侧隔离，变压器满足 IEC 60601-1 且**隔离耐压 > 4 kV**（覆盖 2×MOPP，优于 1×MOPP 的 1500 VAC 底线）。**总线不隔离 ≠ 患者侧不隔离**；两者的地各管一段，不得跨接。
- 隔离变压器靠"磁场耦合"隔直流、但**隔不掉高频**：一次/二次之间必须加 Y 电容受控的屏蔽层（或按 IEC 60601-1 8.9 做跨接），否则几百 kHz 的开关噪声会把"隔离"变成"高速通路"，EMC 测试时才暴露。
- 外设 PCB 模拟前端单点接地；屏蔽层只在主机端接机壳，避免形成地环流。

### 4.5 接地（2026-12-22 澄清：CAN 地与 24 V 地是同一个地网络）

**前提已由所有者定死：CAN 地与 24 V 地同网络、同一参考点，设计上不引入两套地。** 因此本节不再论证"要不要隔离"，只记三件仍需守住的事，避免这条前提被后来的板子悄悄改掉：

| 项 | 事实 / 计算 | 结论 |
|---|---|---|
| "同一个地"不等于"每一点电位都相同" | 同一根地线上有电流就有 IR 压降：2 m × 0.106 Ω/m × 1.2 A ≈ **0.25 V**；抽拉电机 3 A/10 ms 脉冲 ≈ **0.64 V** | 这是同一网络不同点的电位差，不是两套地；相对 TCAN1044 的 ±12 V 共模范围，余量 **≥18×**，不构成风险 |
| 布局硬要求（唯一必须守的一条） | CAN_GND 必须走 `CN8-4` 专用脚回流 | **严禁**借屏蔽层或机壳当回流通路——那会把 1.2 A 的回路电流灌进屏蔽层，产生几十 mV 的共模抖动和辐射 |
| 单点故障 | 外设内部 24 V 对地短路 → 本地保险动作；主机侧 eFuse 兜底 | 需做 1.5 A 短路试验（P0） |

与安全相关的两条**不因本澄清而取消**（它们属于患者侧，不属于总线侧）：
1. **24 V 电源对市电满足 2×MOPP**（电源选型时确认，不是本板能补的）。
2. **患者电路经隔离变压器与市电隔离，耐压 > 4 kV（IEC 60601-1）**；外设自己的病人接触前端也必须有自己的隔离——**禁止跨机箱借用**主机隔离变压器的二次侧。
3. 自带供电的外设，其电源必须是 **II 类（二次侧浮地、不接 PE）**，否则会把保护接地经总线引进来（见 4.3.1 第 2 条）。

必须做的验证（P0 阶段一并做）：
- 满负载（1.2 A）+ 抽拉脉冲下抓 CAN 波形：共模抬升 ≤1 V、零错误帧；
- 24 V 输出短路，主机 eFuse 在 10 ms 内切断，TEC 的 24 V 不跌落超过 5%；
- 主机隔离变压器：>4 kV 耐压 + 患者漏电流（对地/外壳）实测符合 IEC 60601-1；
- ±8 kV 接触放电后通信自恢复。

---

## 5 数据链路层：29 位 ID 规划

### 5.1 位域

```
 bit28 .......................... bit0
 ┌────┬──────┬────────┬────────┬─────┐
 │PRI │ TYPE │  DST   │  SRC   │ SUB │
 │ 3  │  5   │   8    │   8    │  5  │
 └────┴──────┴────────┴────────┴─────┘
```

| 字段 | 位 | 含义 |
|---|---|---|
| PRI | 28–26 | 0 最高（仲裁优先），7 最低。按 TYPE 给默认值，安全帧可单独提升 |
| TYPE | 25–21 | 报文类型（见 5.2） |
| DST | 20–13 | 目的节点：`0x00` 主机，`0x01–0x3F` 设备，`0xFE` 未配置，`0xFF` 广播 |
| SRC | 12–5 | 源节点 |
| SUB | 4–0 | 子通道/实例号（0–31），用于同一设备的多路数据（如双通道测温） |

### 5.2 TYPE 分配

| 值 | 名称 | 默认 PRI | 用途 | 是否带安全层 |
|---|---|---|---|---|
| 0x00 | NMT | 2 | 心跳、状态机、复位、节点号设置 | 否（自身带 alive） |
| 0x01 | SAFE | 1 | 安全相关过程数据（温度、位置、使能回执） | **是** |
| 0x02 | PDATA | 3 | 普通过程数据（显示值、进度、电流） | 否 |
| 0x03 | EVENT | 2 | 报警/事件（边沿触发，需 ACK） | 否 |
| 0x04 | SVC | 4 | 对象读写、块传输、进入升级 | 否（TP 层重传保证） |
| 0x05 | DESC | 4 | 描述符枚举/分片读取 | 否 |
| 0x06 | FILE | 5 | 固件/日志文件传输 | 否（块级 CRC） |
| 0x07 | SYNC | 1 | 时基广播（**5 ms / 200 Hz**） | 否 |
| 0x08 | DIAG | 5 | 统计、错误计数、自检 | 否 |
| 0x09–0x1F | — | — | 预留（**不得**自定义占用） | — |

### 5.3 ID 示例

| 场景 | PRI | TYPE | DST | SRC | SUB | 29 位 ID |
|---|---|---|---|---|---|---|
| 1 号测温手柄 上报温度（周期 PDATA，10 Hz / 100 ms） | 3 | 0x02 | 0xFF | 0x01 | 0 | `0x0C5FE020` |
| 3 号抽拉机构 上报位置（周期 PDATA，200 Hz） | 3 | 0x02 | 0xFF | 0x03 | 0 | `0x0C5FE060` |
| 1 号测温手柄 安全帧（SAFE，含 alive + CRC8） | 1 | 0x01 | 0xFF | 0x01 | 0 | `0x043FE020` |
| 2 号测温手柄 报警事件（EVENT → 主机） | 2 | 0x03 | 0x00 | 0x02 | 0 | `0x08600040` |
| 主机 → 2 号 写目标位置（SVC） | 4 | 0x04 | 0x02 | 0x00 | 0 | `0x10804000` |
| 主机 → 1 号 文件传输（OTA，块号放 SUB） | 5 | 0x06 | 0x01 | 0x00 | 3 | `0x14C02003` |
| 主机广播 SYNC（200 Hz） | 1 | 0x07 | 0xFF | 0x00 | 0 | `0x04FFE000` |
| 未配置设备 应答枚举（DESC 广播） | 4 | 0x05 | 0xFF | 0xFE | 0 | `0x10BFFFC0` |

计算口径：`ID = (PRI<<26) | (TYPE<<21) | (DST<<13) | (SRC<<5) | SUB`，29 位内取值 ≤ `0x1FFFFFFF`。

> **两次算错的更正记录（2026-12-22）**：本表最初 6 行里有 4 行错、v0.1.9 的"修正"又错了 3 行（`0x0C1FE060` 实为 TYPE=0x00 的 NMT 帧、`0x086000E0` 漏了 DST、`0x081FE0A0` 实为 NMT）。现表全部由 P0 代码 `CanId.make()` 生成后**原样复制**，并固化为 `tests/test_canproto.py::TestId::test_examples` 的 8 条断言——任何人再改错，单测立刻红。**教训：29 位 ID 一律用工具算，禁止手算。**

### 5.4 过滤器预算（CAN2 只有 14 组）

| 组 | 匹配 | FIFO | 说明 |
|---|---|---|---|
| 0 | TYPE=0x01（SAFE），任意 DST/SRC | FIFO0 | 安全帧优先、最高中断优先 |
| 1 | TYPE=0x00（NMT） | FIFO0 | 心跳/状态 |
| 2 | TYPE=0x07（SYNC） | FIFO0 | 时基 |
| 3 | TYPE=0x04，DST=0x00 | FIFO1 | 服务请求 |
| 4 | TYPE=0x04，DST=0xFF | FIFO1 | 广播服务（升级/枚举） |
| 5 | TYPE=0x02，DST=0x00 | FIFO1 | 过程数据（定向上报） |
| 6 | TYPE=0x02，DST=0xFF | FIFO1 | 过程数据（广播） |
| 7 | TYPE=0x03，DST=0x00 | FIFO1 | 事件 |
| 8 | TYPE=0x05 | FIFO1 | 描述符 |
| 9 | TYPE=0x06 | FIFO1 | 文件/OTA |
| 10–13 | 预留 | — | 新设备类/诊断 |

> 实现注意：F405 上 CAN2 的过滤器（14–27）仍需通过 **CAN1 的 FMR/FA1R 寄存器**统一配置，且必须使能 CAN1 时钟；这是 bxCAN 双 CAN 的经典坑。

### 5.5 节点号与身份

| 号段 | 用途 |
|---|---|
| 0x00 | 治疗仪（唯一主机） |
| 0x01–0x03 | **当前产品可用**（节点总数 4，即主机 + 最多 3 台外设；**按实际枚举顺序分配，不要求用满，单台合法**） |
| 0x04–0x0F | 预留（`CAN_MAX_NODES` 放开时启用，协议不动） |
| 0x10–0x3F | 动态分配（枚举时按 UID 分配，写入设备 NVM） |
| 0x7E | 维修/出厂模式 |
| 0xFE | 未配置（出厂态，只响应广播枚举） |
| 0xFF | 广播 |

- **设备永不改变自己的"身份"**：身份 = 64 位 UID（+ 型号 + 序列号），节点号只是总线别名。
- 首次上电：设备以 `0xFE` 启动。设备侧算出的"候选节点号" = `1 + CRC8(UID低32位) % (CAN_MAX_NODES-1)`（当前 = `% 3`，正好落在 0x01–0x03，不会生成 0x04–0x0F 的预留段），**这个号只用于两件事：错开枚举应答时隙（`候选号×2 ms`）、以及给主机一个"可能重号"的提示**。
- **节点号由主机分配，不采信设备的候选号**：主机按 `UID 低 32 位` 升序，依次分配 `0x01 → 0x02 → 0x03`。这样分配结果是**确定性、可复现、与设备侧算法无关**的（换批次的设备固件算错候选号也不会导致抢号）；同槽冲突在主机这一层就自然消解，"冲突退避"降级为兜底手段（仅在主机不在场、两台设备被迫自组织时使用）。
- 主机把 `UID → 角色槽` 的绑定写入配置区（**槽数 = 外设上限 + 1**，每槽 16 B，见 §7.7.1；容量随产品外设上限派生，不再写死槽数）。**换件 = 解绑 + 绑定 + 标定确认**，必须走管理员/工程模式，不允许自动顶替。

---

## 6 传输层（ISO-TP 子集）

| 帧 | PCI 高 4 位 | 格式 | 说明 |
|---|---|---|---|
| 单帧 SF | 0x0 | `0x0L` + L 字节 | L ≤ 7 |
| 首帧 FF | 0x1 | `0x1L LL` + 6 字节 | 12 位长度，≤ 4095 B |
| 连续帧 CF | 0x2 | `0x2S` + 7 字节 | S 循环 0–15 |
| 流控 FC | 0x3 | `0x3F BS STmin` | BS=0 表示不再发 FC |

| 参数 | 取值 | 理由 |
|---|---|---|
| N_As / N_Ar | 100 ms | 500 k 下单帧 ≤ 0.3 ms，100 ms 足够宽松 |
| N_Bs / N_Cr | 100 ms | 2 m / 4 节点（含主机）下链路极短；从机写 Flash 需要更久时用流控 `FC.WAIT` 明说，而不是靠拉长全局超时 |
| BS | 8 | 8 帧一次流控，兼顾效率与从机缓冲 |
| STmin | 0 ms | 节点少、线短，没必要人为限速；从机跟不上就回 `FC.WAIT` |
| 单条消息上限 | 4095 B | 描述符/参数块足够；文件走块协议 |

> 大于 4 KB 的固件镜像不用一条 ISO-TP 消息硬塞，改为**块级协议**（见第 9 章），每块一条 ISO-TP 消息。

---

## 7 应用层

### 7.1 对象字典（16 位索引 + 8 位子索引）

| 区间 | 用途 | 访问 |
|---|---|---|
| 0x0000–0x00FF | 设备标识（UID、厂商、型号、版本、类、序列号） | 只读 |
| 0x0100–0x01FF | 状态/诊断（状态机、错误码、运行时间、总线错误计数、内部温度） | 只读 |
| 0x1000–0x1FFF | 过程数据配置（上报速率、使能、通道映射） | 读写 |
| 0x2000–0x2FFF | 运行参数（阈值、增益、目标值） | 读写（受状态限制） |
| 0x3000–0x3FFF | 标定（零点、斜率、出厂标定值） | 受保护写（工程/产线） |
| 0x4000–0x4FFF | 报警阈值与动作 | 读写 |
| 0x5000–0x5FFF | 记录/日志（最近 N 条事件、累计运行） | 只读 |
| 0x6000–0x6FFF | 文件/OTA 控制（会话、块、校验、激活） | 只读/写 |
| 0x7000–0x7FFF | 厂商自定义（**新功能必须先用这里，稳定后再提规范**） | 自定义 |

强制对象（所有外设必须实现）：

| 索引 | 名称 | 类型 | 说明 |
|---|---|---|---|
| 0x0001 | UID | u64 | 全局唯一（STM32 96 位唯一 ID 取低 64 位） |
| 0x0002 | VendorID | u16 | 厂商码 |
| 0x0003 | Model | string(16) | 型号 |
| 0x0004 | HwRev | u16 | 硬件版本（主/次） |
| 0x0005 | FwRev | u32 | 固件版本（主.次.修订.构建） |
| 0x0006 | ClassCode | u16 | 设备类（见 7.3） |
| 0x0007 | ProfileVer | u16 | 该类规范的版本 |
| 0x0008 | Capability | u32 | 能力位图 |
| 0x000A | NodeID | u8 | 主机枚举分配的节点号（广播写，见 7.6 硬约束 2） |
| 0x0010 | DevState | u8 | 状态机当前态 |
| 0x0011 | ErrorCode | u16 | 当前错误 |
| 0x0013 | BusErrCnt | u16×2 | TEC/REC 镜像 |
| 0x0014 | BoardTemp | i16 | 外设内部温度（0.1 ℃） |
| 0x0015 | MeasCurrent | u16 | 实测 24 V 支路电流（mA），主机据此核对功耗申报 |
| 0x1000 | Enable | u8 | 使能：1=进 READY，0=回 CONFIG；ACTIVE 态禁止写 0 |
| 0x2001 | TargetPos | i32 | 目标位置（µm，0..40000），抽拉机构；仅 READY/ACTIVE 可写 |
| 0x2002 | TargetTemp | i32 | 目标温度（0.001 ℃，20000..90000），测温手柄；仅 READY/ACTIVE 可写 |
| 0x2003 | ReqPower | u8 | 请求功率（0..100 %），聚焦头；主机裁决后才改功率 |
| 0x2005 | PeakWindow | u8 | 峰值窗口由主机裁决，外设只回 ACK |

> **字节序定稿（2026-12-22 P0 冻结）**：对象数据值一律**小端**（ARM/STM32 惯例）；SVC 帧头里的对象索引 u16 按**大端**排布（`IDX_HI` 先，见 7.4）。`0x2000–0x2FFF` 运行参数段按 Profile 后续追加，新参数先占该段，稳定后再提规范。临时设定（目标温度/位置/功率）只存 RAM，掉电不保存。

### 7.2 描述符 TLV（自描述，未知设备也能"看懂一部分"）

| Tag | 名称 | 长度 | 用途 |
|---|---|---|---|
| 0x01 | VendorID | 2 | 与对象字典一致，便于一次读全 |
| 0x02 | Model | 变长 | HMI 显示 |
| 0x03 | DisplayName | 变长(UTF-8) | 中文名，如"光纤测温手柄" |
| 0x04 | HwRev / FwRev | 2+4 | 版本门禁 |
| 0x05 | ClassCode + ProfileVer | 2+2 | 匹配 Profile |
| 0x06 | Capability | 4 | 能力位图（有无加热、有无位置反馈…） |
| 0x10 | PdataLayout | 变长 | 过程数据字段表：offset/type/scale/unit |
| 0x11 | SampleRate | 2 | 建议上报周期（ms） |
| 0x12 | ParamList | 变长 | 参数索引清单（主机据此生成界面） |
| 0x20 | SafetyDecl | 变长 | 声明哪些数据是安全相关、超时阈值、安全态 |
| 0x21 | RequiredSvc | 变长 | 该设备需要主机提供的服务（如"必须 10 ms 给一次目标值"） |
| 0x30 | PowerProfile | 8 | 稳态 mA(u16) / 峰值 mA(u16) / 峰值时长 ms(u16) / 上电冲击 A×10(u8) / **bit7-6 供电来源**(00=总线 24 V、01=自带电源、10=混合) —— 主机**只对"从总线取电"的部分**做 1.5 A 配额求和 |
| 0x40 | CalibInfo | 变长 | 标定版本、标定日期、标定点数 |

编码规则：`TAG(1) + LEN(1) + VALUE(LEN)`；**未知 TAG 必须忽略且不报错**；总长 ≤ 1024 B（超过走块读）。

### 7.3 设备类 Profile

Profile = "这一类设备必须长什么样"的硬约束。第一个版本建议只定三类：

| ClassCode | 名称 | 周期数据（SAFE 帧体 ≤6 B + alive + CRC8） | 周期（2026-12-22 提速） | 关键约束 |
|---|---|---|---|---|
| 0x0101 | 光纤测温手柄 | `temp_mC i32(LE, 0.001 ℃) / quality u8 / 保留 u8` + `alive u8 + CRC8 u8` | **100 ms**（10 Hz；2026-12-28 所有者裁决） | 超时 600 ms → 禁止出光（若方案依赖测温；300 ms 黄警，见 8.2）；上限受探头物理刷新率约束，见 7.3.1 |
| 0x0201 | 光纤抽拉机构 | `pos_um i32(LE, µm) / speed i16(LE, µm/s)` + `alive u8 + CRC8 u8` | **200 Hz**（5 ms） | 超时 50 ms → 停止抽拉并保持位置；**位置环在外设本地闭环** |
| 0x0301 | 理疗聚焦头 | `按键位图 u8 / 功率请求 u8 / 保留 u8` + `alive u8 + CRC8 u8` | **事件立即发 + 100 Hz 保底刷新** | 按键/请求走事件帧（PRI=0），不等周期；只允许"请求"，主机裁决后才改功率 |

> 帧体里的"保留 u8"必须填 0，接收端忽略；诊断/质量位不塞安全帧，统一走心跳 `err` 字段与 EVENT。各 Profile 字段的 offset/type/scale/unit 由描述符 `0x10 PdataLayout` 声明。

Profile 版本规则：
- **主版本不同 = 不兼容**，主机拒绝装载并把设备标为"版本不匹配"（不可用，但不影响其他外设）。
- 次版本增加 = 只允许"新增可选字段/新增对象"，旧主机必须能按 `ProfileVer.minor` 降级解析。
- 任何字段布局变化 = 主版本 +1。

### 7.3.1 实时性设计：周期、事件与延迟预算（2026-12-22：要更跟手）

**先说一句工程事实**：CAN 本身不是瓶颈。"跟手"取决于 **采样 → 排队 → 传输 → 处理 → 执行** 这条链，其中"等周期"往往比"传一帧"贵一个数量级。500 k 下一帧 8 B 扩展帧只传 **约 0.26 ms**，而 50 Hz 周期本身就让你平均等 **10 ms**。所以提速是三件套，缺一件都白搭。

**① 事件与周期分离（最有效）**

| 数据类别 | 触发方式 | 周期/时延 | PRI | 举例 |
|---|---|---|---|---|
| 紧急事件 | **事件帧，立即发** | 产生即发，不等周期 | 0 | 聚焦头按键按下/松开、外设故障、超温、抽拉堵转 |
| 控制指令 | **变化即发 + 10 ms 保底刷新** | ≤1 ms（变化时） | 1 | 主机下发目标功率/目标位置、使能 |
| 闭环反馈 | 周期 | **抽拉 200 Hz（5 ms）、测温 10 Hz（100 ms，2026-12-28 裁决）** | 2 | 测温值、抽拉位置 |
| 状态/诊断 | 周期 | 10 Hz（100 ms） | 4 | 内部温度、丢帧率、版本 |
| 心跳 | 周期 | 10 Hz（100 ms） | 5 | 存活判定（超时门限见 8.2） |

**② 内环留在外设，主机只发目标**

- 抽拉的位置/速度环、测温的滤波与补偿、聚焦头按键去抖，**全部在外设本地完成**；主机只下发目标值与策略。
- 反例（坚决不做）：主机按 5 ms 收到位置再回算 PWM 下发——远程闭环会把总线抖动与主机调度延迟全塞进控制环，既不稳也不跟手。
- 这也是"事件帧 + 200 Hz 反馈"能成立的前提：主机拿到的是**已收敛好的状态**，不是回路里的中间量。

**③ 时隙相位错开，避免三台同刻抢总线**

- 主机每 5 ms 发一次 `SYNC`（TYPE=0x07）；外设按 `0.6 ms + (node-1) × 1.2 ms` 相对 SYNC 偏移发自己的周期帧。**留 0.6 ms 起步间隙是刻意的**：SYNC 一帧占 0.27 ms，若 1 号设备从 0 ms 起发，它会和 SYNC 抢同一时刻；从 0.6 ms 起发，5 ms 窗口内的排布是 `SYNC(0–0.27) · n1(0.6) · n2(1.8) · n3(3.0)`，各帧互不重叠且都在窗口内完成。
- **心跳也错开**：`0.100 s + (node-1) × 13 ms`，且只在**使能成功后**才起跳。三条独立流（SYNC、周期帧、心跳）如果都落在 100 ms 整数倍上，会一次性排 7 帧队（实测等待冲到 1.876 ms）；错开后 P0 实测 1 秒窗口内**最大单帧等待 0.068 ms**。
- 事件帧不受时隙限制，随时可发（PRI=0 保证仲裁优先）。

**延迟预算（端到端，主机视角）**

| 环节 | 事件路径 | 周期路径 |
|---|---|---|
| 外设采样/去抖 → 组帧 | ≤0.2 ms | ≤0.2 ms |
| 总线仲裁 + 8 B 传输 @500 k | ≤0.3 ms | ≤0.3 ms |
| RX 中断 → 队列 → `CanRxTask` | ≤0.5 ms | ≤0.5 ms |
| sPlc 1 ms 扫描落地（`DM_CAN_*`） | ≤1.0 ms | ≤1.0 ms |
| 主机裁决 → `CanTxTask` 发出 | ≤0.5 ms | ≤0.5 ms |
| 外设接收 → 执行 | ≤0.2 ms | ≤0.2 ms |
| 等待周期（仅周期路径） | 0 | 抽拉/聚焦平均 2.5 ms / 最坏 5 ms（测温 100 ms 周期：平均 50 ms / 最坏 100 ms，见下方裁决） |
| **合计** | **≤2.7 ms（理论预算，不含主机 5 ms 轮询等待）；事件端到端指标 ≤5 ms** | **≤5.2 ms（均值）/ ≤7.7 ms（最坏）** |

> 2026-12-28 所有者裁决：事件端到端指标由 ≤3 ms 调整为 **≤5 ms**（200 Hz 周期天然粒度）。理由：当前管理器轮询周期 `SPLC_CANDEV_PERIOD_MS = 5 ms`，事件帧从入环到被处理最坏即 5 ms；上表理论预算未计这 5 ms 等待。采用"调整指标"而非"中断置标志 + 更高频处理"重构，记录见 §4.1.6 与 §14。
> 2026-12-28 所有者裁决（测温降频）：**0x0101 测温周期由 5 ms 放宽为 100 ms（10 Hz）**——温度不是瞬态变化的量，100 ms 刷新足够（人工测温同样足够）。抽拉 5 ms、聚焦 10 ms、SYNC 5 ms、主机轮询 `SPLC_CANDEV_PERIOD_MS = 5 ms` 与心跳 100 ms 均不变；测温超时门限按 3 帧/6 帧等比换算为 300 ms 黄警 / 600 ms 禁止出光（§8.2 已同步，台架实测见 §4.1.10）；仿真 `PROFILES[0x0101].period_ms=100`、`TIMEOUT_WARN_S/SAFE_S=0.300/0.600`。
> 2026-12-28 所有者裁决（第二轮，EXX 安全收口）：① 测温**黄警 safe_warn（未锁存）也报 E75 并拦 READY**（与 600 ms 锁存态同码，600 ms 去抖不变）；② 治疗中/READY 阶段**出现 EXX 报警立即强制停光并退出 READY 回待机，报警消失后不自动恢复出光，须操作者重新进入 READY**；③ 锁存后恢复需操作者确认（重新 `can_dev scan`）；④ 抽拉 50 ms 门限不变；⑤ CLI 降优先级（`cliTask` 8 → 1，低于 `canDevMgr` 2），CLI 打印不得阻塞实时任务；⑥ 枚举窗口余量放宽到 20 ms（窗口 20 → 36 ms）；⑦ 事件 ≤5 ms 真机实测方案见 §4.1.11 ⑤；⑧ 物理实屏复验记为待办（等外设节点完成）。台架实测见 §4.1.11。

**带宽核算（3 台外设满配）**

| 流量 | 帧数/s | 说明 |
|---|---|---|
| 周期反馈：抽拉 200 Hz + 测温 10 Hz | 210 | 抽拉 5 ms + 测温 100 ms（原测温 200 Hz，2026-12-28 裁决后降频） |
| 聚焦头保底刷新 100 Hz | 100 | 其余靠事件帧 |
| 事件 + 控制指令 | ≤100 | 按键、目标变化 |
| 心跳 4 节点 × 10 Hz | 40 | 含主机 |
| SYNC 200 Hz | 200 | 主机广播 |
| **合计** | **≈650 帧/s** | 每帧扩展帧 ≈130 bit → **≈85 kbit/s，负载 17%**（测温降频前 840 帧/s / 22%） |

≈17%（650 帧/s）是测温降频到 100 ms 后三台满配的结果（降频前 ≈22%），仍有一倍余量。**建议分两步落地**：先把"事件帧 + 内环下放"做对（对跟手贡献最大），再把周期从 100 Hz 提到 200 Hz；只提频不改架构，抖动会跟着涨。

**三条不能突破的上限（决定提到哪停）**：
1. **探头物理刷新率**：光纤测温单次测量时间取决于原理（荧光寿命型通常 5–50 ms/次，FBG 解调 10–100 ms/次）。**周期不能快于探头能给出新值的速度**，否则只是在重复上报同一个数。先让外设确认刷新率，再定最终值。
2. **外设 MCU 负载**：200 Hz 意味着每 5 ms 一次采样+组帧+发送，G4/F405 都轻松，但要给电机 FOC 和安全逻辑留时间片。
3. **抖动随帧率上升**：200 Hz 下最坏等待仍 <1 ms；再往上要重算队列与时隙。

### 7.4 服务集（SVC）

请求载荷：`CUR(1) | IDX_HI | IDX_LO | SUBIDX | DATA(≤3)`；长数据走 TP。索引 u16 **大端**（`IDX_HI` 先），`DATA` 内对象值**小端**。
应答：`CUR|0x80` 表示否定，第二字节为 NRC；肯定应答首字节 `CUR|0x80` 之后直接跟数据。

ReadDesc（0x04）载荷定稿：请求 `offset(u16 LE) + len(u16 LE)`；应答 `total(u16 LE) + chunk`，块长 ≤128 B，描述符总长 ≤1024 B。

| 命令 | 码 | 说明 |
|---|---|---|
| Read | 0x01 | 读对象（可分段） |
| Write | 0x02 | 写对象（带长度与范围校验） |
| WriteVerify | 0x03 | 写入后回读比对 |
| ReadDesc | 0x04 | 读描述符块（按 offset/len） |
| AckEvent | 0x05 | 确认事件 |
| SetRate | 0x06 | 设置上报周期 |
| GetStatus | 0x07 | 状态 + 错误 + 时间戳 |
| EnterBoot | 0x08 | 进入 Bootloader（需二级确认） |
| BlockRead | 0x09 | 块读（日志/标定表） |
| BlockWrite | 0x0A | 块写 |
| Abort | 0x0B | 中止当前会话 |

NRC：`0x01` 不支持服务、`0x02` 对象不存在、`0x03` 无权限、`0x04` 超范围、`0x05` 状态不允许、`0x06` 长度错、`0x07` 忙、`0x08` CRC 错、`0x09` 版本不匹配、`0x0A` 会话过期。

> **实现提醒**：SVC 头占 4 B（CUR+IDX_HI+IDX_LO+SUBIDX），单帧只剩 3 B 数据，所以**写 u32 参数（如目标温度 `int32`）必然要用 FF+CF 两帧**，这是正常路径、不是错误。别为了"塞进单帧"去砍字段宽度——目标温度是 0.001 ℃ 分辨率，砍成 u16 就废了。

### 7.5 设备状态机

```
   ┌────────┐  枚举/读描述符   ┌────────┐  主机下发参数+使能  ┌───────┐
   │  INIT  │────────────────▶│ CONFIG │───────────────────▶│ READY │
   └────────┘                 └────────┘                    └───────┘
        ▲                          │                            │  ▲
        │ 复位/掉电                 │ 参数非法/版本不符            │  │ 治疗开始
        │                          ▼                            ▼  │
   ┌────────┐                 ┌────────┐   自检失败/超温     ┌───────┐
   │  FAULT │◀────────────────│  IDLE  │◀───────────────────│ ACTIVE│
   └────────┘                 └────────┘                    └───────┘
        ▲                                                       │
        │ 升级失败                                             │ 主机停止
   ┌────────────┐                                             ▼
   │  UPDATE    │◀──────────────────────────────────────  (回 READY)
   └────────────┘
```

规则：
- 只有 `READY/ACTIVE` 允许输出（抽拉、加热、按键上报）。
- 任何 `FAULT` 必须主动发 EVENT，并停止输出，等待主机 ACK。
- `UPDATE` 期间禁止一切物理输出，且主机必须处于"非治疗、光闸关闭"状态。

### 7.6 枚举与绑定时序（即时插即用）

```
主机                                    外设(0xFE)
 │ ① 广播 NMT/Reset? (可选)                 │
 │ ② 广播 DESC/ReportUID ─────────────────▶ │ 按 slot=CRC8(UID32)&0x07 延时应答
 │ ◀──── UID32+Class+ProfileMaj（单帧 7 B） │ ((1+slot)×2 ms = 2–16 ms，窗口本身 20 ms)
 │ ③ 冲突检测：同 slot 多应答 → 主机按序改派 │
 │ ④ 分配节点号 (Write 0x000A = node+UID32)▶ │ 仅 UID 匹配者接受；其余静默退出
 │ ⑤ 读描述符块 (DESC/ReadDesc) ──────────▶ │
 │ ◀──────────────── TLV 描述符 ─────────── │
 │ ⑥ 版本/能力/功率 校验，与绑定表比对        │
 │ ⑦ 下发参数 + 标定校验 (Write) ─────────▶ │
 │ ⑧ 使能 (Write 0x1000=1) ───────────────▶ │ → READY，此后才起心跳
 │ ⑨ 周期数据 + 心跳                        │
```

**三条硬约束（P0 仿真把这三条踩出来过，必须写进实现）**：

1. **枚举应答必须是单帧 7 B**（T2 定稿：`UID32(4, 小端) + ClassCode(2, 小端) + ProfileMajor(1)`，ISO-TP SF，SF PCI 1 B + 7 B = 8 B；**不带候选节点号**，应答时隙由主机 CRC8 派生，设备不参与选号）。
   未配置设备全在 `0xFE`，一旦某个应答走多帧，主机发出的 FC(流控) 会被**所有** `0xFE` 设备当成自己的流控，三台的 CF 交错后 SN 撞车，整段会话被判非法。这是 P0 第一个真实缺陷。
   完整 8 B UID 在步骤 ⑤ 读描述符 `0x0001` 时复核，不影响身份可信度。
2. **广播写 `0x000A` 必须带 UID**：`data = node(1 B) + UID32(4 B)`，设备比对不匹配就**静默退出、不得回 NRC**。否则三台未配置设备会同时接受同一个节点号，主机会收到一堆否定应答。P0 第二个真实缺陷。
3. **心跳在使能成功后才起跳**，且按节点错开 13 ms（`0.100 + (node-1)×13 ms`）。若所有设备从上电就 100 ms 齐发，会与 SYNC、周期帧在 100 ms 整点叠成 7 帧排队（实测单帧等待冲到 1.876 ms，正是这条被 P0 抓出来的）。
4. **收到广播 ReportUID 必须退回未配置地址 `0xFE`**（2026-12-26 真机新增硬约束）。广播 ReportUID 的语义是"主机要重新走一遍九步"，设备**不论当前是否已分配节点**都要把 node 清回 `0xFE`、停心跳与 SAFE、丢弃分段残留，然后用 `0xFE` 应答。若已配置设备只应答 UID 却不复位，它仍按"只收 dst=自己/广播"过滤，主机紧接着的 `dst=0xFE` 分配节点请求它收不到 → **重新枚举永远失败**。这条是"主机重启、外设没断电"场景的必需项，实测表现为 `can_dev scan` 恒 `bound=0`、设备日志只有"UID 上报"没有"分配节点"。

时间预算（台架实测，3 台满配）：广播应答窗口 **20 ms（窗口本身，2026-12-28 所有者裁决现状不变；最大槽位 (1+7)×2 ms=16 ms）** + 三台分配/描述符/使能 ≈ 40 ms，**满配枚举实测 151–162 ms**（含 ⑤⑥ 复核读与分段，§4.1.12 ②），远好于"上电 1 s 内可用"。
失败处理（主机现行实现）：分配节点 40 ms 无应答 → 跳过该台（不占槽、无自动重试）；ReadDesc 单块 100 ms 超时，最多尝试 3 次失败 → 标记"描述符损坏"；类码/Profile 主版本/UID 低 32 位/能力位/描述符解析任一不符 → "不兼容"（仍显示在 HMI，便于售后判断）；心跳超时 300 ms → 离线。

### 7.7 参数、标定与权限

| 类别 | 存放 | 谁可写 | 掉电保存 |
|---|---|---|---|
| 出厂标定（传感器零点/斜率） | 外设 NVM | 产线（需工程码） | 是，带 CRC + 标定版本号 |
| 使用参数（阈值/速率） | 主机配置区 + 外设镜像 | 主机（管理员） | 是 |
| 临时设定（目标温度/功率） | 仅 RAM | 主机 | 否 |
| 绑定关系（UID→槽） | 主机配置区 | 管理员/工程模式 | 是 |

**双份校验**：主机侧策略（上限、允许范围）与外设侧出厂标定必须交叉验证；任一侧 CRC 失效 → 设备置 `FAULT`，禁止参与治疗。

#### 7.7.1 CAN_BIND 掉电绑定表落地口径（2026-12-26）

| 项 | 落地值 | 说明 |
|---|---|---|
| 位置 | `CONFIG_EPROM_CONFIG_START + sizeof(deviceConfig_t)` = 配置区 offset 392 | 与 `deviceConfig` 同区但**不重叠**；不改 `deviceConfig_t`，故 CFG CRC 覆盖口径（AI_RULES 0.8）不变 |
| 长度 | `8 + 槽数×16 + 4` B；MAX=3 时 = **76 B**（512 B 配置区 − 392 B = 120 B 余量内，余 44 B） | 结构 `magic(4)+ver(1)+cnt(1)+rsv(2)+N 槽×16 B+crc32(4)`，CRC32 覆盖除末 4 B 外全部 |
| 槽数 | **派生：槽数 = 外设上限 + 1**（`SPLC_CANDEV_BIND_SLOTS = SPLC_CANDEV_MAX + 1`）；MAX=3 → **4 槽** | 不写死数字。`+1` 是"设备已换新、旧记录未过期"的过渡位；槽数随 `SPLC_CANDEV_MAX` 自动走，杜绝"协议写死 8 槽、实现只有 3 台"这类对不上。**2026-12-26 所有者裁决：保持 4 槽，不按原文 8 槽。** 容量边界：MAX=5→6 槽(108 B) 仍可；MAX=6→7 槽(124 B) 超 120 B，编译期守卫 `sPlcCanDevBindFitsConfigRegion` 直接报错，届时须人工裁决"扩配置区(+LAYOUT_VER 与迁移)"或"压槽结构(steady/peak 改 1 B×10 mA)" |
| 槽字段 | `uid(4)+class(2)+profile(1)+node(1)+steady(2)+peak(2)+src(1)+flags(1)+rsv(2)` = 16 B | `flags.bit0` = 上次使能成功 |
| 写入门控 | `can_dev bind save`（过 `treatmentHmiDebugWriteBlock()`）；`can_dev bind clear confirm` | 枚举**只读表**、绝不自动写；符合 §7.7"管理员/工程模式" |
| 节点分配 | 表里有记录且未被占 → 占回原节点号；否则取最小空闲号（1..3） | 节点号跨掉电、跨插入顺序稳定 |
| 失效处理 | magic/ver/CRC/cnt 任一不符 → 按"无绑定关系"处理，不阻塞启动、不写 EPROM | 坏表不进播种路径 |

### 7.8 字节级字段定稿（T1–T7，2026-12-22 P0 冻结 + 2026-12-26 增补 T6 + 2026-12-28 增补 T7 EVENT/AckEvent）

P0 仿真器按下列口径实现并跑通全流程；2026-12-22 在 P0 内闭合这 5 项，现以 `tools/can_twin/` 代码为准逐字节定死。真机实现与本口径不一致时，先回归对应单测（`tests/test_canproto.py::TestFrozenLayouts`），再改实现。

| 编号 | 事项 | 定稿口径 |
|---|---|---|
| T1 | SAFE 帧 alive 与状态字节布局 | `body(≤6 B) + alive(u8，低 4 位 0..15 循环，高 4 位为 0) + CRC8(u8)`；CRC8 覆盖 body+alive（不含 CAN ID）；状态/错误位不进 SAFE 帧，走心跳与 EVENT。代码 `canproto/frame.py` `SafeState.wrap` |
| T2 | 枚举应答载荷（DESC/ReportUID 应答） | ISO-TP SF 7 B：`UID32(4, 小端) + ClassCode(2, 小端) + ProfileMajor(1)`；不带候选节点号；完整 8 B UID 在描述符 `0x0001` 复核 |
| T3 | ReadDesc 分块编码 | 请求 `offset(u16 LE) + len(u16 LE)`；应答 `total(u16 LE) + chunk`；两端统一小端 |
| T4 | 心跳（NMT 上行）载荷 | 4 B：`DevState(u8) + ErrLo(u8) + ErrHi(u8) + alive(u8)`；err = u16 小端；alive 复用 SAFE 同一低 4 位计数器；**不带 CRC8**，存活判定靠 §8.2 超时门限 |
| T5 | 运行参数 `0x2001–0x2003` 语义与量纲 | `0x2001` 目标位置 i32 LE（µm，0..40000）；`0x2002` 目标温度 i32 LE（0.001 ℃，20000..90000）；`0x2003` 请求功率 u8 LE（0..100 %）；仅 READY/ACTIVE 可写，临时值只存 RAM |
| T6 | SYNC 周期帧（TYPE=0x07，主机→广播，2026-12-26 定稿） | 载荷 **1 B**：`seq(u8)`，从 0 到 255 循环递增（与 SAFE/心跳的 alive 同构），主机每 5 ms 发一帧；`PRI=1`、`DST=0xFF`、`SRC=0x00`、DLC=1；无 CRC（单字节相位基准，丢帧只影响当拍相位，不回退）。主机无在线外设时不发。代码 `sPlcCanDevMgr.c` `prvSyncTick()` |
| T7 | EVENT 帧与 AckEvent(0x05)（2026-12-28 起草冻结，待双端实现） | EVENT：TYPE=0x03、PRI=0、DST=0x00、SRC=node、SUB=0、DLC=8；载荷 `EvtCode(u8) + EvtSeq(u8) + Arg(u16 LE) + UptimeLo(u16 LE) + Rsv(u8=0) + CRC8(u8)`，CRC8（SAE J1850，0x1D/0xFF/xorout 0xFF）覆盖前 7 B；EvtCode：0x01=KEY（Arg=按键位图 u16）、0x02=FAULT（Arg=错误码 u16）、0x03=STATE（Arg=DevState u8）；设备 200 ms 未收 ACK 重发同 EvtSeq，最多 3 次，ACK 前 FAULT 不得恢复输出。AckEvent：SVC 请求 `CUR=0x05/IDX=0x0000/SUB=0/DATA=EvtSeq(u8)`，肯定应答 1 B `0x85`；设备收到后清该事件并允许 FAULT→CONFIG。详见 `CAN外设节点通信协议_v1.0.md` |

> 后续新增字段先占 `0x7000–0x7FFF` 厂商自定义段，稳定后再提规范；任何字节序/布局变更必须先改本表与对应单测。

### 7.9 HMI 设备页与报警码落地（2026-12-26，页面交所有者）

固件侧已完成"判定 + 文案 + 数据出口"，**屏页面本体属 VisualTFT 工程，由所有者建页并绑控件 ID**。本节是给屏工程的规格，不是已实现页面。

**① 主报警条**（复用现有待机页 `TEXT_WARN`，无需新控件）：

| 码 | 触发（`sPlcCanDevMgrAlarm()`） | 文案 | 是否拦治疗 |
|---|---|---|---|
| E70 | 任一已绑定设备 `state=offline`（心跳 300 ms 超时） | `E70: Peripheral offline` | 拦进 READY |
| E75 | 测温 0x0101 已使能在线且（`safe_ok=0` 600 ms 超时/锁存，**或 `safe_warn!=0` 300 ms 告警档未锁存**；2026-12-28 按测温 100 ms 周期换算，第二轮裁决黄警同样报 E75） | `E75: Peripheral temperature invalid` | 拦进 READY；黄警与锁存态同码同拦；禁止出光判定出口 `sPlcCanDevMgrClassSafeOk(0x0101)` / `sPlcCanDevMgrTempWarn()`；READY/EMITING 中出现即强制停光退待机、不自动恢复（2026-12-28 第二轮） |
| E74 | 抽拉 0x0201 已使能在线且 `safe_ok=0`（50 ms 超时/锁存） | `E74: Peripheral puller fault` | 拦进 READY；停止抽拉并保持位置，重新枚举+回零恢复（2026-12-28 增补） |
| E71 | `state=incompat`/`descbad`（类码/版本不符或描述符读不出） | `E71: Peripheral incompatible` | 拦进 READY |
| E78 | 声明了能力需求 `need!=0` 且在线设备能力不覆盖 | `E78: Peripheral capability missing` | 拦进 READY |
| E73 | `state=power`/`noenable`（§4.3 配额拒绝） | `E73: Peripheral power over limit` | 拦进 READY |

优先级 E70 > E75 > E74 > E71 > E78 > E73（2026-12-28 增补 E75/E74 后按 §8.4 排序）；判定带 600 ms 去抖，避免插拔/重枚举闪码。2026-12-28 第二轮：**黄警（未锁存）也报 E75 并拦 READY**；**READY 全阶段（401/402/403/404，含 EMITING）出现任一 EXX 报警即强制停光并退待机，报警消失后不自动恢复出光，须操作者重新进入 READY**；锁存恢复只认操作者确认（重新 `can_dev scan`）。

**② 设备页**（新建一页，建议 3 行 × 每行一个文本控件 `TEXT_DEVn`，刷新 200 ms）：

| 行 | 内容来源 | 示例（CLI `can_dev page` 同源） |
|---|---|---|
| line0 | 槽 0 | `N1 37.047C q0`（测温：温度℃ + 质量位） |
| line1 | 槽 1 | `N2 POS 0um v120`（抽拉：位置 µm + 速度） |
| line2 | 槽 2 | `N3 PWR 30% K01`（聚焦：功率 % + 按键位图） |

异常态同一行替换为 `N<node> OFFLINE / INCOMPAT / DESCBAD / POWER>1200mA / NOENABLE`。固件出口：`sPlcCanDevMgrPageText(idx, buf, len)`（ASCII，单行 ≤ 31 B）。

**③ 需所有者完成的屏侧工作**：新建设备页（页面 ID 未占用，建议紧随 `GDDC_PAGE_WEAR_SAFETY` 之后）、建 3 个文本控件、把控件 ID 登记进 `DefineID.h` 与 `config/<board>/AppConfig.h`，之后固件在此处补 `SetTextValue()` 调用即可（当前**不加**任何未定义页面/控件宏，避免破坏屏工程与其它板）。

---

## 8 安全与故障处理

### 8.1 安全相关帧格式（TYPE=0x01）

定稿布局（T1，见 §7.8）：

```
byte0..n-1: 数据 body（按 Profile 定义，最多 6 B；多字节小端）
byte n:     alive u8（低 4 位 0..15 循环，高 4 位必须为 0）
byte n+1:   CRC8 u8（SAE J1850，覆盖 body + alive，不含 CAN ID）
```

- **帧体上限 6 B 是硬约束，不是"最好别超"**：8 B 里 alive 占 1、CRC 占 1，只剩 6。P0 实现时抽拉机构一开始按"位置 4 B + 速度 2 B + 质量 1 B = 7 B"组帧，直接撞上这条断言。各 Profile 因此必须**先算帧体预算再定字段**：抽拉头只报 位置(int32 µm) + 速度(int16 µm/s) = 6 B，诊断/质量位统一放**心跳的 err 字段**，不塞安全帧。
- 若某 Profile 6 B 装不下（例如要同时报温度和温升速率），办法是两个：① 缩短量纲（µm→0.01 mm）；② 拆成两条 SAFE 帧（不同 SUB）。**不允许**扩帧长或借 ISO-TP 分段——安全帧必须是单帧，才能在丢帧时立刻可见。
- 接收端校验：计数器必须"前进 1"（允许丢 1 帧），CRC 必须对；连续 2 帧计数器跳变 → 判"数据不可信"。
- 发送端：计数器每帧递增，**不得在故障时冻结计数器**。

### 8.2 超时与降级矩阵

| 外设 | 周期（新） | 告警门限 | 安全动作 | 恢复 |
|---|---|---|---|---|
| 温度手柄 | 100 ms（10 Hz） | 300 ms（3 帧） | HMI 黄警 + 记录 | 连续 5 帧正常（=500 ms）自动恢复 |
| 温度手柄 | 100 ms（10 Hz） | 600 ms（6 帧） | **禁止出光**（若方案依赖测温闭环） | 需操作者确认后重新使能 |
| 抽拉机构 | 200 Hz | 50 ms | 停止抽拉、保持当前位置、禁止再启动 | 重新枚举 + 回零 |
| 聚焦头 | 事件 + 100 Hz | 50 ms（无事件且无刷新） | 忽略其所有请求（功率保持当前值） | 自动 |
| 任意设备心跳 | 10 Hz | 300 ms（3 帧） | 标记离线，从"当前治疗配置"移除 | 热插后自动重新枚举 |
| 总线 Bus-Off | — | 立即 | 主机记录 + HMI 报警；外设侧本地停机 | 自动恢复（`AutoBusOff`），2 s 内重入 |

> 超时门限一律按周期帧数定义：2026-12-22 提速到 200 Hz 时收紧为 15/30 ms（3/6 帧）。**2026-12-28 所有者裁决测温放宽到 100 ms（10 Hz，温度不是瞬态量）后，按同口径换算为 300 ms 黄警（3 帧）/ 600 ms 禁止出光（6 帧）**；抽拉 5 ms/50 ms、聚焦 10 ms/50 ms 不变。600 ms 锁存与 300 ms 心跳离线门限并存：整机断连时优先级更高的 E70 先在 300 ms 报出；"心跳在但 SAFE 断流"由 600 ms 锁存 E75 兜底。
> 2026-12-28 第二轮裁决：测温 300 ms 黄警 `safe_warn!=0` **也上报 E75 并拦 READY 进入**（与锁存态同码，600 ms 去抖不变）；锁存后恢复**只认操作者确认**（重新 `can_dev scan` 枚举/重新使能，有效帧只刷新显示值）；**READY 全阶段（含 EMITING）出现任一 EXX 报警 → 立即停光并退待机，报警消失后不自动恢复出光，须操作者重新按 READY 进入**；抽拉 50 ms 门限保持不变。

> **心跳载荷定稿（T4，§7.8）**：NMT 上行广播 4 B = `DevState(u8) + ErrLo(u8) + ErrHi(u8) + alive(u8)`，err = u16 小端，alive 复用 SAFE 同一低 4 位计数器；心跳不带 CRC8，存活只靠 300 ms 超时门限判定。

### 8.3 总线健康

- 主机维护：TEC/REC、Bus-Off 次数、错误帧计数、每设备丢帧率；全部进 DIAG 对象 + 诊断页 + 日志区。
- 丢帧率 > 1%（10 s 窗口）→ 报警"总线质量差"，提示检查端接/线束。
- 上电自检：主机发一轮"全网心跳"，未应答设备列入"缺失清单"，与上次治疗配置比对，不一致则要求操作者确认。

### 8.4 与现有 `E` 码体系的衔接（码表已核，2026-12-22）

现有码表在 `MainApp/dcHmiLanguage.c`，**E01–E65 已用满**（E01 互锁 → E65 脚踏源丢失），因此新增段从 **E70** 起，E66–E69 留给近期零散需求。

| 新码 | 枚举名（建议） | 文案 | 触发条件 | 治疗影响 |
|---|---|---|---|---|
| E70 | `ERR_CAN_DEV_OFFLINE` | 外设离线 | 心跳 300 ms（3 × 100 ms）未收到（含链式下游断开） | 依赖该设备的方案禁止进入 READY |
| E71 | `ERR_CAN_DEV_INCOMPAT` | 外设不兼容 | ClassCode/Profile 主版本/HwRev 不匹配 | 该设备不可用，其余外设不受影响 |
| E72 | `ERR_CAN_DEV_CALIB` | 外设标定失效 | 标定 CRC 错、未标定、标定版本不匹配 | 该设备不可用（不得"按默认值凑"） |
| E73 | `ERR_CAN_POWER_OVER` | 外设功耗超限 | 配额求和超 1.2 A，或实测与申报偏差 >30% | 拒绝使能 / 禁止进入治疗 |
| E74 | `ERR_CAN_PULLER_FAULT` | 抽拉机构故障 | 堵转、失步、50 ms 超时 | 停止抽拉并保持位置，退出 READY |
| E75 | `ERR_CAN_TEMP_INVALID` | 光纤测温无效 | 测温手柄 600 ms 超时（300 ms 黄警）或 quality 位为差 | 依赖测温的方案禁止出光 |
| E76 | `ERR_CAN_OTA_FAIL` | 外设升级失败 | 块重传 3 次仍失败、校验不过、已回滚 A 区 | 该设备停在 A 区，提示重试 |
| E77 | `ERR_CAN_BUS_QUALITY` | 总线质量差 | 丢帧率 >1%、错误帧骤增、Bus-Off | 提示检查端接/线束，不直接停治疗 |
| E78 | `ERR_CAN_CAP_MISSING` | 功能所需外设未就绪 | 当前**被点选的功能/方案**所需能力位（4.2.1）不在在线能力集内；缺设备本身不报此码 | **只拦该功能**（按钮不可用/退不出光），不锁整机；基础机功能不受影响 |
| E79 | 预留 | — | — | — |

约定沿用现有风格：**一次只报一个主码**（取优先级最高者），附属明细走诊断页/日志，不进主报警条。优先级建议：E03 急停 > E77 总线 > E70/E75/E74 设备 > E71/E72/E78 配置 > E73/E76。

### 8.4.1 外设信息**不进病历**（2026-12-22 定案，撤销前两版的 CSV 扩列方案）

**结论先写死**：**病历 / 历史治疗数据与外设是两件互不相干的事，CAN 协议不往病历里加任何字段。**

理由是三类，不是偏好问题：

| 维度 | 病历（现有） | 外设（本协议） |
|---|---|---|
| 记录对象 | **患者**的治疗参数与结果 | **设备**的身份、配置、健康 |
| 生命周期 | 长期保存、需可回读、可导出 U 盘 | 随设备插拔变化，随时可变 |
| 变更代价 | 改结构体要动 EPROM 病历区、版本迁移、**压缩单机可存条数** | 只动一个独立配置段/日志段，失败互不影响 |

把设备字段塞进病历，等于**用患者的可存病历条数**去换一条与治疗无关的信息——代价与收益完全不对等。**前两版（v0.1.4 的 14–16 列、v0.1.6 的 14–17 列 + `treatmentLog_t` +18 B）作废，不再实现。**

**那外设信息放哪里（三条，各管一件事，都不碰病历区）**：

1. **当前绑定关系** → 主机配置区独立段 `CAN_BIND`（**槽数 = 外设上限 + 1** × 16 B，含 UID/ClassCode/节点号/标定版本 + 段头版本 + CRC，口径见 §7.7.1）。这是"现在挂的是哪台"，随枚举刷新。
2. **事件流水** → 现有**日志区**（`sPlcEprom` 的日志段）：插拔、枚举失败、升级结果、断电重启都写这里，掉电可查。这是"发生过什么"。
3. **需要按次追溯时的出口** → **独立的设备使用记录文件**（导出到 U 盘，与 `treatment.csv` 并列存放、不同文件名），或诊断页只读清单。**格式与字段归属外设协议，与病历 CSV 的 13 列无任何耦合**；要不要做、什么时候做，属产品需求，不在本协议范围。

**明确不做的**（防止以后又绕回来）：
- 不改 `treatmentCsv.c` 的 `TREATMENT_CSV_COLUMNS`（保持 13）；
- 不改 `treatmentLog_t`，不动 EPROM 病历区块与版本号；
- 不因"外设少/无外设"给病历加任何标志位——0 台治疗写出来的病历与现在**完全一致**。

### 8.5 不可逾越的边界

- 急停、互锁、脚踏、超温硬件保护**不得**经 CAN 传递。
- 主机不得因"外设说没事"而忽略本地传感器（LAS_NTC、TEC_CUR、FB-PD 等）。
- 任何"外设请求提高功率"必须经主机本地速率/能量限制器二次裁决。

---

## 9 固件升级（U 盘 → CAN 流式转发）

### 9.1 角色、通路与前提

```
U 盘 \DWOTA\xxx.dwf  ──►  主机（FATFS + USB Host）  ──►  CAN/FILE  ──►  外设 Bootloader
                        只做流式转发，不落地 Flash
```

- **主机 = 编程器（client）**，外设 = 目标（server），走 `FILE(0x06)` + `SVC.EnterBoot`。
- **固件来源是 U 盘，主机全程不落地**：不复制进主机 Flash、不缓存整包，RAM 里只有 2 个 4 KB 块缓冲（当前块 + 预取块）。这正好绕开"应用 559 KB、Flash 没余量"的死结（见 9.5）。
- 前提：设备 `READY/IDLE`、治疗未开始、光闸关闭、24 V 稳定；主机进入"维护模式"并禁止治疗启动；U 盘已挂载。
- 主机自身固件**不在这条通路上**，仍走现有 `sPlcBoot` 的 U 盘升级路径；两个目录必须分开，避免误刷主机。

U 盘目录与命名（必须固定，否则售后没法指导现场）：

| 项 | 规范 |
|---|---|
| 目录 | `\DWOTA\`（只读这个目录，不执行其它目录的任何文件） |
| 文件名 | `DWLF_<ClassCode>_<HwRev>_<FwVer>.dwf`，例 `DWLF_0101_A_1.2.3.dwf` |
| 选择规则 | 主机扫目录 → 校验 header magic/型号/硬件版本 → 同一 class 取"版本最高且 ≤ 允许上限"的包；维护页可手工指定 |
| 多设备 | **串行升级，一次一台**；3 台设备也不并发（避免总线与 24 V 同时波动） |

### 9.2 镜像格式

| 段 | 长度 | 内容 |
|---|---|---|
| Header | 64 B | Magic `"DWLF"`、头版本、VendorID、ClassCode、HwRevMin/Max、FwVer(u32)、镜像长度、加载地址、入口地址、块大小、镜像 CRC32、密钥 ID、保留 |
| Payload | N×4 KB | 按块对齐，末块补 0xFF |
| Trailer | 16/64 B | 整体 CRC32 + （可选）AES-CMAC / ECDSA 签名 |

规则：
- 头里的 `HwRevMin/Max` 必须与设备实际硬件版本匹配，否则拒绝（防烧错板）。
- `FwVer` **单调递增**，默认禁止降级；允许降级需工程码显式放行（便于返修）。
- 校验顺序：块 CRC → 整体 CRC → （可选）签名 → 版本/型号 → 才允许置"可启动"标志。
- **先验后传**：主机在发送前先把整个文件读一遍算 CRC32（48 KB 约 0.3 s），与 header 里的值比对。不通过就直接拒绝——不要等传到 90% 才发现 U 盘上的包是坏的。

### 9.3 传输流程（U 盘 → 主机 → CAN → 外设）

```
① 维护模式：挂载 U 盘 → 扫描 \DWOTA\ → 解析 header → 与在线设备匹配
② 预扫校验：逐块 f_read 算 CRC32，与 header 比对（不通过 → 拒绝，不动设备）
③ EnterBoot（二次确认）→ 设备回 READY_FOR_UPDATE，停止所有输出
④ 读设备断点：Read 0x6006 = 已写入的最高块号 N（首次为 0）
⑤ 循环 block = N..last：
     f_lseek(block × 4096) → f_read 4 KB → BlockWrite(block, 4KB)
     设备写 B 区 → 回 ACK / NACK(块 CRC)；NACK 重传 3 次
     主循环同时做 1 ms 喂狗（沿用现有长操作惯例）
⑥ 整体校验（0x6003 = Verify）→ 设备回结果
⑦ Activate（0x6004）→ 写启动标志 → 复位 → 从 B 区启动
⑧ 自检通过 → Confirm（0x6005）；未确认 → 下次上电自动回滚 A 区
```

- **断点续传靠文件偏移**：设备只记"块号"，主机用 `f_lseek(block × 4096)` 回到对应位置，不需要在主机侧保存任何进度（换 U 盘、重启主机都不影响）。
- **U 盘拔出/读错误**：`f_read` 返回 `FR_DISK_ERR`/`FR_NOT_READY` → 立即 `Abort`；设备保持 A 区可启动，HMI 提示"请重新插入 U 盘，将从第 N 块继续"。
- **时间预算**：48 KB @500 k、BS=8、STmin=0，理论 ~2.2 s，加流控与 Flash 写入实测按 **5–8 s** 计；瓶颈在 Flash 写入与 U 盘读延迟，不在总线带宽。
- **并发约束**：升级期间停发非必要 PDATA（只保留心跳与 SAFE），把总线让给 FILE 帧。

### 9.3.1 "外设固件不占 Flash"的边界（**已定案：口径 A**，2026-12-22 第六批）

这句话有两种读法，必须选一个，否则 9.4 的 Bootloader 设计会推倒重来：

| 读法 | 含义 | 结论 |
|---|---|---|
| **A（所有者定案，本文按此实现）** | 固件包不占**主机** Flash，U 盘直读直发；**外设侧仍做 A/B 双区 + 独立参数区** | **定案**：主机零 Flash 占用；外设保持"任何时刻断电都能回 A 区"的现场可维护性 |
| B（已否决） | 外设侧只留单区、不预留 Bootloader | 不采纳：升级任一时刻断电即变砖，医疗设备只能返厂 SWD，现场不可维护 |

**定案口径的三条落地含义**（后续代码按此对齐，不再讨论）：

1. **主机侧**：`CanOtaTask` 只有 2 × 4 KB 块缓冲（当前块 + 预取块），无固件落地区、无镜像校验缓存；包的完整性靠 9.2 的"每块 CRC32 + 整包 CRC32"，不靠主机存副本。
2. **外设侧**：Bootloader 不可自更新并写保护；**B 区未整包校验通过前不得动 A 区**；参数区存块进度，断点续传的依据在**外设**而不是主机（主机重启/换盘都不影响续传）。
3. **代价明确接受**：外设 Flash 需要 2 份镜像空间 —— 按 F405RG（1 MB）镜像上限 192 KB、按 128 KB 小件上限 48 KB（分区表见 9.4）。**这是"不返厂"的安全成本，不省。**

### 9.4 外设 Bootloader 最低要求（写进外设准入规范）

| 项 | 要求 |
|---|---|
| Flash | **基准 F405RG（1 MB）**，镜像上限 192 KB；被迫用 128 KB 型号时镜像 ≤ 48 KB（见下方两张分区表） |
| Bootloader 体积 | ≤ 12 KB，**不可自更新**，写保护（Option Bytes `WRP`） |
| 双区 | 必须 A/B（9.3.1 **口径 A 已定案**，不可改为单区）；B 区未校验通过前不得修改 A 区 |
| 参数区 | 独立 4 KB，存节点号、标定、块进度、启动标志（双份 + CRC） |
| 通信 | 只需实现 CAN 500 k + ISO-TP + FILE 子集（≤ 6 KB 代码） |
| 超时 | 升级会话 30 s 无数据 → 自动退出并回 A 区 |
| 防砖 | 任何时刻断电，上电必须在 ≤ 1 s 内进入可通信状态 |
| 版本上报 | Bootloader 自身版本可读（0x0005 的保留高字节） |

**分区表 A：基准 F405RG（1 MB，必须按扇区切）**

F4 的 1 MB Flash 扇区是**非均匀**的：S0–S3 各 16 KB、S4 一个 64 KB、S5–S11 各 128 KB。擦除最小单位是整个扇区，所以分区只能落在扇区边界上——**绝不能**用"12 KB + 48 KB + 48 KB"这种按 KB 切的排法（一次擦 B 区会把相邻的 Boot 或参数一起擦掉）。

| 区 | 扇区 | 地址 | 大小 | 说明 |
|---|---|---|---|---|
| Boot | S0–S3 | `0x08000000`–`0x0800FFFF` | 64 KB | **与主机 Bootloader 完全同一布局**（gitver `0x0800FE00`、型号字节 `0x0800FFFC`），代码 ≤12 KB，其余留白 |
| A 区（当前） | S4+S5 | `0x08010000`–`0x0803FFFF` | 192 KB | **起点与主机应用起点一致**，运行区 |
| B 区（候选） | S6+S7 | `0x08040000`–`0x0807FFFF` | 256 KB | 整扇区擦，只用前 192 KB（多出的 64 KB 是扇区粒度的代价，不用白不用） |
| 参数区 | S8 头 | `0x08080000`–`0x08081FFF` | 8 KB | 双份 4 KB + CRC：节点号/标定/块进度/启动标志 |
| 黑匣子 | S9–S11 | `0x080A0000` 起 | 384 KB | 故障录波/快照（F405 有 192 KB RAM，这里可落盘；G431 做不了，见下） |

**分区表 B：128 KB 型号（G431/G0B1 等小件例外）**

G4/G0 的页粒度是 2 KB，可以按 KB 切，所以这类小件仍可用紧凑排法：

| 区 | 地址 | 大小 | 说明 |
|---|---|---|---|
| Boot | `0x08000000` | 12 KB | 只做 CAN 升级 + 跳转 + 回滚，绝不参与业务 |
| A 区（当前） | `0x08003000` | 48 KB | 运行区 |
| B 区（候选） | `0x0800F000` | 48 KB | 升级写入区 |
| 参数区 | `0x0801B000` | 8 KB | 节点号/标定/块进度/启动标志（双份 + CRC） |
| 余量 | `0x0801D000` | 12 KB | 预留扩容 |

注意两张表**应用起点不同**（`0x08010000` vs `0x08003000`），所以 Bootloader 源码必须把分区表参数化（一个 `bootLayout_t` 常量），不能写死地址。

- **UID 来源**：STM32 出厂 96 位唯一 ID（`0x1FFF7A10` @F4、`0x1FFF7590` @G0/G4，按型号手册取址）。协议里的 64 位 UID = 该 96 位 ID 的低 64 位；与 VendorID/ClassCode 一起构成全局唯一身份，**不得**用软件随机数代替。
- **写保护**：`RDP=Level 1` + `WRP` 保护 Boot 区；`nBOOT0/BOOT0` 引脚只在产线与返修时使用。
- **兜底通道**：STM32 内置 ROM Bootloader 作最后手段（BOOT0 + 上位机直烧）。**选型时必须确认该型号 ROM Bootloader 支持 CAN**——部分 G0/G4 型号只支持 USART/I2C/SPI/USB，若不支持，兜底只能靠 SWD 排针，产线要预留。
- **CAN 外设**：**F405 与主机同为 bxCAN**，驱动、位定时、过滤器（含 CAN2 需 CAN1 时钟/FMR 那个坑）全部主从共用一份代码，零差异；若小件用 G0/G4，则为 FDCAN，本协议只用经典帧（≤8 B），配成 Classic 模式，语义与 bxCAN 一一对应，但**寄存器模型不同 → 驱动要写第二份**。

> **平台建议（2026-12-22 追加，下游外设主控倾向 F405）：基准 STM32F405RGT6，与主机同型号。**
>
> 三条实质收益：
> 1. **CAN 一套驱动**：同是 bxCAN，`canBsp.c` 主从共用，位定时表（4.1）与过滤器配置零差异，不存在 bxCAN↔FDCAN 两套实现；错误处理/Bus-Off 恢复的调试经验也能直接搬。
> 2. **Bootloader 一个二进制**：Boot 占 S0–S3（64 KB）、应用起点 `0x08010000`，与主机布局完全重合（分区表 A）。一套源码、一套烧录流程，只换 B 区地址。
> 3. **接上现有双固件机制**：`G5配置与双固件方案.md` 已定"按 `MODLE_*` 宏编译期切换"，主机/外设放进同一工程树，多一个 `MODLE_SLAVE_xxxx` 即可，不必再开一套工程骨架。
>
> 四项代价，都能算清：
> 1. **扇区粒度**：F4 非均匀扇区 → 分区必须按扇区切，镜像预算从 48 KB 放宽到 **192 KB**（分区表 A）。这是唯一需要改协议参数的地方，且是放宽不是收紧。
> 2. **封装下限 LQFP64（10×10 mm）**：F405 最小就是 LQFP64。聚焦头、手柄的 PCB 必须塞得下；塞不下的小件才降级 G431KBU6（QFN32 5×5）/G0B1，并强制"同源码 + Bootloader 分区表参数化"。
> 3. **功耗**：F405 @168 MHz 满载工作电流 40 mA 量级，约为 G431 的两倍。外设建议降到 48–84 MHz 跑（MCU 15–25 mA）。两台外设合计比 G4 方案多吃 30–50 mA——1.2 A 配额仍够，但抽拉电机峰值窗口的余量会变紧，4.3 的实测必须先做。
> 4. **无 FDCAN**：F405 只有 bxCAN，将来要做 CAN FD 必须换平台；但速率已定 500 k 单档，短期无此需求。
>
> 另外两件必须落的事（不进协议，但会决定这条路能走多远）：
> - **供货**：F405 属 ST 长期供货系列，但医疗设备生命周期 8–10 年，必须向代理索取**书面 longevity 承诺**并定备货/替代策略。
> - **成本**：F405RG 比 G431 贵约 ¥15–25/片，每台 2–3 片外设 ≈ ¥30–75/台 BOM，相对整机价值可忽略——**不要为这点差价把平台拆成两套**，那才是真正贵的。
>
> 统一平台是 OTA 能否长期维护的分水岭——外设平台一散，Bootloader 就得维护 N 份，现场升级迟早失控。

### 9.5 主机自身升级的现状（明确不做）

- Flash：Bootloader `0x08000000–0x0800FFFF`（64 KB）+ 应用 `0x08010000` 起，应用 559 KB → 至 `0x0809BC00`，剩余 ≈ 400 KB。
- 要支持 CAN OTA，必须满足 `64 KB + 2×应用 ≤ 1024 KB` → **应用必须压到 ≤ 448 KB**，或外挂 QSPI Flash 做暂存。
- 结论：**本期走 U 盘/调试口升级（现有 `sPlcBoot` + Bootloader 路径）**；协议层保留通用文件传输服务，将来若主机硬件换平台（≥2 MB Flash 或双 Bank）可直接复用。

---

## 10 主机侧软件落地架构（只做接口规划，不改代码）

### 10.1 模块划分（建议新建 `sPlcPort/CanBus/`）

| 文件 | 职责 | 依赖 |
|---|---|---|
| `canBsp.c` | 位定时、过滤器、中断、错误/Bus-Off 处理、发送邮箱管理 | HAL CAN |
| `canTp.c` | ISO-TP 收发、超时、流控 | canBsp |
| `canSvc.c` | 服务编解码、NRC、会话管理 | canTp |
| `canDevMgr.c` | 枚举、节点号分配、绑定表、心跳/超时、状态机 | canSvc, 配置区 |
| `canClass_0101.c` / `_0201.c` / `_0301.c` | 各设备类 Profile 实现（解析/校验/安全层） | canDevMgr |
| `canOtaFile.c` | U 盘挂载与扫描 `\DWOTA\`、header 解析与型号匹配、CRC 预扫、按块 `f_lseek+f_read`、拔出/读错处理 | FATFS、USB Host |
| `canOtaSes.c` | 升级会话：EnterBoot、块调度与重传、Verify/Activate/Confirm、断点续传、失败回滚 | canSvc、canOtaFile |
| `canCfg.c` | 绑定表/使能/阈值的持久化与迁移 | sPlcEprom |
| `canCliExt.c` | CLI 只读命令：`can status/scan/desc/ota` | sPlcCli |

### 10.2 任务与中断

| 对象 | 优先级 | 周期 | 说明 |
|---|---|---|---|
| CAN RX 中断 | 高于 sPlc 扫描（与激光时基同级或低一级） | 事件 | 只做"取出→入队"，禁止解析 |
| `CanRxTask` | 高 | 事件驱动（队列） | TP 重组 + 分发 |
| `CanMgrTask` | 中 | 10 ms | 心跳、超时、状态机、绑定 |
| `CanTxTask` | 中 | 事件/1 ms | 按 PRI 排队发送，处理邮箱满 |
| `CanOtaTask` | 低 | 事件 | 升级时才创建；**双缓冲**：乙块 f_read 预取与甲块 CAN 发送重叠，避免 U 盘读延迟拖慢流控；每块间喂狗 |

### 10.3 资源预算（按**最大配置** 4 节点 = 主机 + 3 台外设估算；实际按在挂台数递减，见 4.2.1）

| 项 | 估算 | 说明 |
|---|---|---|
| 总线负载 | 抽拉 200 Hz + 测温 10 Hz + 聚焦 100 Hz + SYNC 200 + 心跳 40 + 事件 ≤100 ≈ **650 帧/s ≈ 17%**（测温 100 ms 后；降频前 840 帧/s ≈ 22%） | 与 7.3.1 核算一致；500 k 下仍有一倍余量，剩余给 OTA 与诊断（少挂设备时更低，见 4.2.1） |
| OTA 期间 | FILE 帧占 ~85%，PDATA 暂停 | 升级严格串行、单台进行 |
| CPU | < 3%（168 MHz） | 每帧中断 ~4 µs，队列+任务 ~10 µs |
| RAM | RX 队列 32×16 B + 每节点 96 B×4 + TP 缓冲 2×1 KB + **OTA 双缓冲 8 KB** ≈ **10.7 KB** | OTA 缓冲是最大项；升级完释放 |
| Flash | 协议栈 ~40–60 KB（含三个 Profile + OTA 客户端） | 应用余量充足 |

### 10.4 与现有系统的接缝

| 接缝 | 做法 |
|---|---|
| sPlc 扫描（1 ms） | 只做"取最新值写 DM 寄存器"，不阻塞；外设数据落 DM 区新段（`DM_CAN_*`） |
| 配置区 | 新增 `CAN_BIND` 段（**槽数 = 外设上限 + 1** × 16 B，见 §7.7.1）+ 段头版本号 + 段 CRC，迁移规则沿用 EPROM 现有版本机制 |
| 病历 | **明确不接**：病历/历史治疗数据与外设是两个独立功能，不读不写、不改列、不改结构体（见 8.4.1） |
| HMI | 新增"外设"页：在线/离线/不兼容/需标定 四态；绑定操作需工程模式密码 |
| CLI | `can status`、`can scan`、`can desc <node>`、`can ota start <node> <file>`（写操作需 `confirm` 二次确认，沿用现有风格） |
| 看门狗 | OTA 与整片擦写分块喂狗（已有先例） |
| 日志 | 总线错误、外设插拔、升级结果进日志区（掉电可追溯） |
| 功耗 | 功耗配额可并入 `canDevMgr`：枚举求和 + 峰值窗口仲裁 + 实测电流比对；超限时 HMI 直接给"减少设备"提示，而不是等欠压复位 |

---

## 11 外设侧参考实现要求

| 项 | 要求 |
|---|---|
| MCU | **基准 STM32F405RGT6（与主机同型号，bxCAN）**；Flash ≥256 KB、RAM ≥32 KB、片内 CAN。尺寸放不下的小件可降级 G431KBU6/G0B1，但须同源码 + 分区表参数化；**禁用外挂 CAN 控制器**（MCP2515 之类） |
| 端口 | IN/OUT 各一只 4 芯口（键位区分方向）；24 V/GND/CAN 机内直通，**本机支路必须带保险** |
| 协议栈 | 只实现从机侧：TP 从机、SVC 从机、描述符、1 个 Profile、Bootloader 子集 |
| 安全层 | SAFE 帧发送端必须实现 alive + CRC8；接收端（若订阅主机 SAFE 帧）同样校验 |
| 本地保护 | 超时、过温、过流、堵转必须本地闭环处理，不得依赖主机 |
| 隔离 | 总线不隔离（已定案）；**病人接触前端用隔离变压器隔离，IEC 60601-1、耐压 >4 kV**，CAN_GND 独立走线不借地 |
| 功耗申报 | 描述符 `PowerProfile` 必须与实测一致（偏差 >30% 触发报警） |
| 标识 | 外壳贴 UID 二维码，与 0x0001 一致，便于产线扫码绑定 |

---

## 12 测试与验证

| 层级 | 手段 | 通过判据 |
|---|---|---|
| 单元 | PC 端协议库（Python/C#）跑编解码/CRC/TP 分片用例 | 覆盖率 ≥ 90%（协议栈分支） |
| 仿真 | **已在 `tools/can_twin/` 落地**（纯 Python、零依赖、虚拟总线 + 3 类外设 + 主机 + 7 场景 + 33 单测） | 枚举、超时、冲突退避、版本不匹配全部可复现；`python -m can_twin.run_p0` 与 `python -m unittest discover -s can_twin/tests -t .` 全绿 |
| 实物对打 | **PCAN-USB × G5 主总线（§4.1.2，2026-12-25 已打通）**：`tools/can_twin/run_pcan.py` 的 `info`/`monitor`/`device` | 双向单帧收发字节一致、`tx_fail=0/tec=0`（ACK 通）、SVC Read 往返 10/10 |
| 总线 | CANoe/PCAN 抓包统计 | 负载 ≤ 30%（3 台满配：抽拉 200 Hz + 测温 100 ms + 聚焦 100 ms）、≤ 60%（升级）；无错误帧 |
| **实时性** | 示波器双通道：外设按键/采样点打 IO，主机落地打 IO；统计 1000 次 | **事件路径 ≤5 ms（2026-12-28 所有者裁决，原 ≤3 ms，见 §4.1.6）、周期路径 ≤5 ms（均值）/≤8 ms（最坏）**；周期抖动 <0.5 ms；抽拉 200 Hz 下无丢帧（测温 100 ms 见 §8.2） |
| 故障注入 | 拔线、短路、反接、断电、错插、错误 ID 洪水 | 全部落入预期安全态，无"假正常" |
| 供电 | 1.5 A 满载、3 台同挂 + 抽拉峰值、单口短路 | eFuse ≤10 ms 动作、TEC 的 24 V 跌落 ≤5%、通信零错误帧；3 台最坏 1040 mA 不被 eFuse 误跳 |
| 功耗 | 申报值与实测偏差注入（±30%/±60%） | >30% 报警，>50% 禁止进入治疗 |
| 升级 | 随机断电 50 次、CRC 破坏、版本回退、错型号镜像 | 100% 可恢复，A 区不被破坏 |
| 升级（U 盘通路） | 升级中拔 U 盘、U 盘内文件被改写/截断/CRC 错、FAT 损坏、换盘续传、主机重启后续传、`\DWOTA\` 内放错型号包 | 任一情况：设备停在 A 区可启动、主机不崩、重新插盘能从第 N 块继续；坏包在预扫阶段就被拒（设备零写入） |
| **台数形态** | 0 台 / 单台（三种各一遍）/ 双台（三种组合）/ 3 台，共 8 种配置逐一上电 | 任一配置都能正常启动与出光；缺设备只灰显不报警；被点选功能缺能力才报 `E78` 且不锁整机；**病历 CSV 始终 13 列、0 台治疗的病历与现状逐字节一致** |
| 一致性 | 《外设准入测试用例》 | 新外设不经改主机即可通过 |

---

## 13 路线图与工作量估算

| 阶段 | 交付物 | 估算 |
|---|---|---|
| P0 | 本文档定稿 + 硬件 6 点定案 + PC 仿真器 + 温度手柄 Profile 打通 | 2–3 周（1 人） |
| P1 | 主机 CAN 服务层 + 设备管理器 + HMI 设备页 + 3 个 Profile（**0/1/2/3 台四种形态都验**：单台独立可用、双台叠加、3 台同挂互不干扰、0 台基础机无报警） | 4–6 周 |
| P2 | 外设 Bootloader 参考实现 + 主机 U 盘流式 OTA（预扫/续传/回滚） + 恢复验证 | 4 周 |
| P3 | 一致性测试工具 + 外设准入规范 + CAN FD 迁移评估 | 持续 |

关键路径：**硬件 6 点必须在下次投板前定**（尤其 H1 限流、H2 连接器、H3 端接），否则软件做完也上不了量产。

---

## 14 风险与待裁决问题

| 编号 | 风险/问题 | 影响 | 建议 |
|---|---|---|---|
| R1 | 24 V 无独立限流（H1） | 线缆短路可能把供 TEC 的 24 V 拉到欠压 | 投板前必改，按 1.5 A 选 eFuse |
| R2 | 连接器与风扇同型（H2），链式还要 IN/OUT 两向 | 现场插错即硬件损坏 | 投板前必改（键位 + 方向标识） |
| R3 | 无隔离成立的前提没人守（见 4.5 八条） | 任一前提失守，共地风险立即变成整机风险 | 写进外设准入规范，逐条验收 |
| R4 | 1.5 A 配额靠"设备自觉申报" | 申报造假/漂移 → 总线欠压、设备复位 | 主机侧实测电流（H1 ADC）+ 偏差 30% 报警 |
| R5 | 链式单点：中间设备断线 | 下游全失联 | 每台设备可独立安全停机 + ≤100 ms 识别 |
| R6 | 单路 CAN、无 FD | 带宽与节点数上限固定 | 接受；协议按 FD 兼容设计（长度字段/TYPE 预留） |
| R7 | 应用 559 KB，主机无法 OTA | 主机升级仍靠 U 盘 | 接受；或后续精简至 ≤448 KB |
| R8 | 同族设备代际混用（全自研唯一的兼容风险） | 老主机遇新外设可能误解析 | Profile 主版本硬门禁 + 描述符能力位 |
| R9 | **"把外设塞进病历"的旧念头回潮**（前两版曾计划 CSV 扩到 17 列 + `treatmentLog_t` +18 B） | 一旦动手就会触发 EPROM 病历区扩容、版本迁移、压缩单机可存病历条数，用患者的记录空间换设备信息 | 8.4.1 已定案：**外设信息与病历完全解耦**；代码评审时"改 `treatmentCsv.c` 列数 / 改 `treatmentLog_t`"一律视为越界 |
| R10 | **200 Hz 提速后，探头刷新率可能跟不上** | 周期快于物理采样 → 重复上报同一个数，"看起来更快"但没更准 | 先实测探头刷新率；不够就把该设备降频并写进 Profile，别靠主机侧插值凑数 |
| R11 | 升级依赖 U 盘（质量/文件损坏/中途拔盘） | 现场升级失败、售后体验差 | 预扫 CRC + 断点续传 + 只用 FAT32/正品盘；维护页显示"已写入 N 块/共 M 块" |
| R12 | U 盘 FATFS 读延迟抖动（劣质盘可达数十 ms/块） | 块间超时误判、吞吐下降 | 双缓冲预取 + `FC.WAIT` 而非拉长全局超时；准入测试覆盖低速盘 |
| R13 | 外设改 F405 后的一项隐性成本：1 MB 非均匀扇区，分区切错会误擦 Boot/参数（封装尺寸与功耗属硬件设计问题，协议层不跟踪） | 一次误擦 = 现场变砖 | 分区表参数化 + 烧录前静态校验（断言各区落在扇区边界） |

**已裁决（2026-12-22 第一批）**：24 V/1.5 A 全口、链式、总线不隔离、外设全 STM32、全自研封闭生态。
**已裁决（2026-12-22 第二批）**：升级走"主机读 U 盘 → CAN 流式转发"、外设固件不占（主机）Flash、速率 <1 M（定 500 k 单档）、距离 <2 m。
**已裁决（2026-12-22 第三批）**：患者电路用**隔离变压器**隔离、耐压 >4 kV、符合 IEC 60601-1；**外设允许自带 IEC 60601 合规电源**（见 4.3.1 五条约束）；故障码从 **E70** 起编（8.4）。
**已裁决（2026-12-22 第五批）**：**外设是选配、可只用一台**——没有任何规格要求把外设插满，0/1/2/3 台都是合法配置；校验改为"**能力按需**"而非"设备清单齐全"（**新增 4.2.1**：能力位 b0–b5、缺设备只灰显不报警、`E78` 只拦功能不锁整机、各台数功耗/带宽表）；`E78` 改名 `ERR_CAN_CAP_MISSING`。
**已裁决（2026-12-22 第六批）**：升级口径**定案为 A**——主机不落地 Flash（仅 2×4 KB 流式缓冲），**外设侧仍做 A/B 双区 + 独立参数区**，B 区否决（理由：单区升级断电即变砖，医疗设备不可返厂维护）；断点续传依据放在外设参数区，主机重启/换盘不影响续传。
**已裁决（2026-12-22 第四批）**：外设报警进 **E7x**；速率**固定 500 k**；**节点 4（含主机）= 3 台外设可同跑**；**周期提速**（200 Hz + 事件帧，见 7.3.1）；CAN 地与 24 V 地**同网络**、无电位差（4.5 改为只记布局要求）；堵转电流与 LQFP64 尺寸**不再作为协议层待决项**（属硬件设计问题）。
**已裁决（2026-12-22 第七批）**：**病历 / 历史治疗数据与外设是两件互不相干的事**——协议**不往病历加任何字段**；v0.1.4/v0.1.6 的 CSV 扩列方案（14–17 列、`treatmentLog_t` +18 B、EPROM 病历区扩容）**全部撤销**；外设信息改由主机配置区 `CAN_BIND` 段 + 日志区承载（8.4.1）。
**已裁决（2026-12-22 第八批 / P0 软件层）**：T1–T5 字节级字段定稿（§7.8）：SAFE 帧布局、枚举应答 7 B、ReadDesc 统一小端、心跳 4 B 载荷、`0x2001–0x2003` 量纲与范围；规范文字与 P0 代码对齐，单测固化。
**已裁决（2026-12-28）**：事件端到端指标由 **≤3 ms 调整为 ≤5 ms**——理由：200 Hz 周期天然粒度，且 `SPLC_CANDEV_PERIOD_MS = 5 ms`，事件帧从入环到被处理最坏即 5 ms；采用调整指标方案，不重构 5 ms 轮询为"中断置标志 + 更高频处理"（见 §4.1.6，§0.0/§0.3/§2/§7.3.1/§12 同步更新）。
**已裁决（2026-12-28，测温降频）**：**0x0101 测温周期由 5 ms 放宽为 100 ms（10 Hz）**——理由：温度不是瞬态变化的量，100 ms 刷新足够；抽拉 5 ms、聚焦 10 ms、SYNC 5 ms、`SPLC_CANDEV_PERIOD_MS = 5 ms` 与心跳 100 ms 不变；测温超时按 3 帧/6 帧换算为 300 ms 黄警 / 600 ms 禁止出光（§7.3/§7.3.1/§8.2/§8.4/§12/§14 同步，实测见 §4.1.10）。

**已裁决（2026-12-28，第二轮 EXX 安全收口，实测见 §4.1.11）**：① 测温**黄警（未锁存）也报 E75 并拦 READY**（`safe_warn!=0` 进 E75 原始码，600 ms 去抖不变）；② **READY 全阶段（401/402/403/404，含 EMITING）出现任一 EXX 报警立即强制停光并退待机，报警消失后不自动恢复出光，须操作者重新进入 READY**；③ 锁存后恢复需操作者确认（重新 `can_dev scan` 枚举/重新使能）；④ 抽拉 50 ms 门限保持不变；⑤ 报警优先级/去抖/文案按现状；⑥ CLI 不得影响正常应用，`cliTask` 优先级 8→1（低于 `canDevMgr` 2）；⑦ 枚举窗口曾试放宽余量（窗口 20→36 ms）；**同日补充裁决：枚举窗口语义=窗口本身 20 ms（现状不变），已回退 20u（见下行 2026-12-28 防矛盾收尾）**；⑧ 事件 ≤5 ms 真机实测方案：协议冻结 EVENT/AckEvent(0x05) 布局后示波器/逻辑分析仪双通道 GPIO 打点 1000 次统计（§4.1.11 ⑤）；⑨ 物理实屏（DC10600M101 像素级外观 + VisualTFT 设备页本体）复验记为待办，等外设节点完成后再测。

**已裁决（2026-12-28，防矛盾收尾，实测见 §4.1.12）**：① 枚举窗口=**窗口本身 20 ms（现状不变）**，`SPLC_CANDEV_ENUM_WINDOW_MS` 36→20 u，槽位 `(1+(CRC8(UID32_LE)&7))×2 ms` = 2–16 ms，不加宽不迁就 PC 假外设抖动；② **can_dev EXX 并入 R_FAULT 统一故障路径**：`statusLoop` 将 `sPlcCanDevMgrAlarm()!=SPLC_CANDEV_ALARM_NONE` 并入 R_FAULT，`dcHmiApp` 在 READY 401–404 统一以 `LD(R_FAULT)` 停光/清 DAC/退待机并补上 401/402 缺口；报警消失不自动恢复，须操作者重新按 READY；待机故障分支 CAN 兜底显示 E70/E75/E74/E71/E78/E73；③ 新增字节级实施规范 `CAN外设节点通信协议_v1.0.md`（含 EVENT/AckEvent T7 定稿）；④ 实屏复验仍待外设节点完成后进行。

**已裁决（2026-12-28，CAN 报警临时屏蔽）**：外设尚未就绪、本功能不正式发布，与 CAN 外设有关的报警功能暂时全部屏蔽——G5 板级 `CONFIG_CAN_DEV_ALARM_ENABLE=0`（`sPlcBoardCap.h` 兜底 0）：`sPlcCanDevMgrAlarm()` 恒 `NONE`、`prvAlarmUpdate()` 不发布报警码（`s_alarm=0`），不置 `R_FAULT`、不拦 READY、不显示 E7x、`can_dev list alarm=0`；内部枚举/心跳/SAFE 超时/锁存与 `can_dev safe` 等诊断保留；其它硬件故障 `R_FAULT` 路径不受影响；置 1 并完整 Rebuild 即恢复（详见 §4.1.13）。

**待拍板项：无协议层决策。** 上述各批裁决已覆盖拓扑、节点、速率、周期、供电、接地、报警码、升级口径（9.3.1 **口径 A 定案**）、"外设/病历解耦"（8.4.1 定案）与实时性事件指标（2026-12-28）；T1–T5 已冻结。剩余未闭合项均为**硬件实测依赖**（功耗台账、探头刷新率、隔离耐压/漏电流、500 k 眼图采样点），不在协议层决策范围，清单见 `tools/can_twin/P0_REPORT.md` §5；`0x2005` 峰值窗口属应用层参数待所有者定，不阻塞 P1 协议收口。

其余（探头刷新率实测、各台数功耗实测、隔离变压器耐压验证）都是**验证项**，不阻塞本轮规划，已列进 P0 与 12 章测试。

---

## 15 附录

### 15.1 与其它方案对比（为什么不用 CANopen / J1939 / UDS）

| 方案 | 优点 | 缺点 | 结论 |
|---|---|---|---|
| CANopen (CiA301+402) | 生态成熟、工具多 | PDO 映射/对象字典配置复杂；402 面向运动控制，与"测温手柄"不匹配；从机栈体积偏大 | 不采用（全自研生态，也不做网关） |
| J1939 | 长报文、诊断完善 | 面向商用车，地址claim/多包协议偏重 | 不采用 |
| ISO 14229 (UDS) | 诊断/升级规范完整 | 面向诊断仪，实时数据模型弱 | **只借用 UDS 的服务语义与 NRC** |
| 自定义（本方案） | 轻、可控、贴合设备类 | 需自建工具与用例 | **采用**，但严格借用 ISO-TP 与 UDS 的成熟部分 |

### 15.2 术语

| 缩写 | 含义 |
|---|---|
| PDATA | 过程数据（周期性、固定布局） |
| SVC | 服务（请求/应答，访问对象字典） |
| NMT | 网络管理（心跳/状态机） |
| TP | 传输层（ISO-TP 分段） |
| Profile | 设备类规范（该类设备的强制数据布局与行为） |
| UID | 64 位全局唯一标识 |
| NRC | 否定应答码 |

### 15.3 变更记录

| 版本 | 日期 | 说明 |
|---|---|---|
| v0.1 | 2026-12-22 | 初稿：物理层/ID/TP/服务/安全/OTA/落地架构与路线图 |
| v0.1.1 | 2026-12-22 | 纳入所有者裁决：24 V/1.5 A 全口、链式双口、总线不隔离（补 4.5 论证）、外设全 STM32（补 9.4 分区/UID/ROM 兜底）、全自研封闭生态 |
| v0.1.2 | 2026-12-22 | 纳入第二批约束：升级改"U 盘 → CAN 流式转发，主机不落地"（9.1/9.3 重写，新增 9.3.1 口径）、速率定 500 k 单档（4.1/D1）、节点 ≤3 与总长 ≤2 m（4.2/5.5/7.6/10.3 收紧，新增第 9 条组合互斥）、线损/功耗表按 2 m 重算、TP 超时收紧、测试与风险补 U 盘与组合用例 |
| v0.1.3 | 2026-12-22 | 外设平台基准由 G431 改为 **F405（与主机同型号）**：9.4 新增 F405 1 MB 扇区对齐分区表（Boot 64 KB / A 192 KB / B 256 KB / Param 8 KB，应用起点 `0x08010000` 与主机一致）、镜像上限 48 KB→192 KB、保留 128 KB 小件例外表并明确"应用起点不同 → 分区表必须参数化"；4.1 补"同芯片位定时零差异"；0.0/11 同步 |
| v0.1.4 | 2026-12-22 | 纳入第三批裁决：患者侧隔离改为**隔离变压器 >4 kV**（4.4/4.5 补"隔不掉高频"与"禁止跨机箱借用隔离变压器"）；新增 **4.3.1 外设自带供电五条约束**（II 类浮地、CAN 收发器仍由总线供电、配额只算总线部分）；`PowerProfile` 增供电来源位；**8.4 落地 E70–E79 具体码位**（核过 E01–E65 已满）；~~新增 8.4.1 病历 CSV 第 14–16 列方案~~（**已由 v0.1.8 撤销**）；14 章风险/待决同步 |
| v0.1.5 | 2026-12-22 | 纳入第四批裁决：**节点 4（含主机）= 3 台外设可同跑**（0.0/4.2/5.5/7.6/10.3/13 同步，删"组合互斥"）；**周期提速到 200 Hz + 事件帧立即发**（新增 **7.3.1 实时性与延迟预算**：延迟 ≤2.7 ms 事件 / ≤5.2 ms 周期、带宽 22%、时隙相位错开、内环下放）；8.2 超时门限按新周期收紧（测温 30 ms、抽拉 50 ms、心跳 300 ms）；4.3 修正配额算法（`Σ其他稳态 + 峰值 ≤1.2 A`，3 台最坏 1040 mA）；**4.5 改为"同地网络"只记布局要求**；12 章补实时性与 3 台供电用例；堵转电流/LQFP64 移出协议层待决项 |
| v0.1.6 | 2026-12-22 | 纳入第五批裁决：**外设是选配，0–3 台任意数量都合法，单台即可独立使用**。新增 **4.2.1 外设数量可变与能力按需校验**（能力位 b0–`FOCUS_AIM`、判定式 `required ⊆ online`、缺设备只灰显不报警、8 种台数组合的功耗/带宽表、HMI/病历/话术四项连带要求）；4.2 第 9 条改写（校验对象由"清单齐全"改为"能力按需"）；`E78` 改名 `ERR_CAN_CAP_MISSING` 并降级为**功能级**（不锁整机）；~~CSV 扩到 17 列 + `treatmentLog_t` +18 B~~（**已由 v0.1.8 撤销**）；1 章物理能力结论、0.0 总线规模行同步"数量可变"；12 章新增"台数形态"8 配置用例；13 章 P1 验收改为覆盖 0/1/2/3 台 |
| v0.1.7 | 2026-12-22 | 纳入第六批裁决：**升级口径定案为 A**——9.3.1 由"待确认两种读法"改为**定案 + 三条落地含义**（主机仅 2×4 KB 流式缓冲、B 区未过校验不得动 A 区、断点续传依据在外设参数区；明确接受外设需 2 份镜像空间）；B 区（单区）否决并记录理由；9.4 双区行、0.0 升级通路行标注"已定案" |
| v0.1.8 | 2026-12-22 | 纳入第七批裁决：**病历/历史治疗数据与外设解耦**——8.4.1 **整节重写**为"外设信息不进病历（定案）"，撤销 v0.1.4/v0.1.6 的 CSV 扩列与 `treatmentLog_t` 扩容；给出三类代价对比（记录对象/生命周期/变更代价）与三条替代落点（`CAN_BIND` 段、日志区、独立使用记录文件）；同步 §1 追溯要求、§4.2.1 连带要求、§10.4 病历接缝（改为"明确不接"）、§12 台数用例判据、R9 改为"旧方案回潮"治理风险；两处历史变更行标注"已撤销" |
| v0.1.9 | 2026-12-22 | **P0 构建反哺文档**（15 处修订，全部由可运行代码实证）：<br>① §5.3 ID 示例表**整表重算**——原 6 行错 4 行，v0.1.9 前一轮"修正"又错 3 行（`0x0C1FE060` 实为 NMT、`0x086000E0` 漏 DST、`0x081FE0A0` 实为 NMT），现表由 `CanId.make()` 生成并固化为 8 条单测；<br>② **枚举应答必须单帧 7 B**（§7.6 新增硬约束 1）：三台同在 `0xFE` 时多帧应答会让主机 FC 被所有设备误认，CF 交错后 SN 撞车；<br>③ **广播写 `0x000A` 必须带 UID 且不匹配者静默退出**（§7.6 硬约束 2）：否则三台同时接受同一节点号；<br>④ **心跳使能后才起跳 + 按节点错开 13 ms**（§7.6 硬约束 3 / §7.3.1③）：齐发实测单帧等待 1.876 ms，错开后 0.068 ms；<br>⑤ 周期帧相位改为 `0.6 + (node-1)×1.2 ms`（§7.3.1③），避开 SYNC 自身 0.27 ms 占用；<br>⑥ **SAFE 帧体上限 6 B 硬约束**（§8.1）并给出抽拉头 7 B 撞线的实例与两条整改路径；<br>⑦ §4.3 配额流程改**逐台裁决**（只拒超限那一台，不整轮一刀切）；<br>⑧ §5.5 候选节点号改 `% (CAN_MAX_NODES-1)`、明确**节点号由主机按 UID32 升序分配**、冲突退避降为兜底；<br>⑨ §7.6 枚举时间预算按实测更新（单台 ≈20 ms、满配 ≈40 ms，原估 ≤180 ms）；<br>⑩ §15.3 追加本行 |
| v0.1.10 | 2026-12-22 | 新增 **§7.8 待冻结假设清单 T1–T5**：把 P0 代码已实现、规范尚未逐字节定死的 5 项（SAFE alive 布局、枚举应答字段、ReadDesc 字节序、心跳载荷、`0x2001–0x2003` 量纲）从代码注释提为显式冻结项；§8.1 帧图加 T1 未冻结指向；未改协议定案口径 |
| v0.1.11 | 2026-12-22 | **T1–T5 P0 冻结**（软件层闭合，规范与 `tools/can_twin` 代码对齐）：<br>① §7.8 由"待冻结假设"改为"字节级字段定稿"——T1 SAFE `body(≤6 B)+alive(低4位)+CRC8`，CRC 覆盖 body+alive 不含 ID；T2 枚举应答 SF 7 B（UID32/Class/ProfileMajor 全小端，不带候选号）；T3 ReadDesc 请求/应答头统一小端；T4 心跳 4 B（DevState/ErrLo/ErrHi/alive，err u16 LE，复用 SAFE 计数器，不带 CRC）；T5 `0x2001–0x2003` 量纲/范围/写权限进 §7.1 对象字典；<br>② §8.1 帧图重画为定稿布局；§7.1 补 `0x000A/0x1000/0x2001/0x2002/0x2003/0x2005` 对象与"数据小端、索引大端"字节序约定；§7.3 Profile 帧体对齐代码（保留位填 0）；§7.4 ReadDesc 编码定稿；§8.2 补心跳载荷；<br>③ 代码侧：ReadDesc 两端改小端（原请求/应答字节序不一致隐患消除），新增 `TestFrozenLayouts` 6 条单测固化布局；回归 33 单测 + 7 场景全绿 |
| v0.1.12 | 2026-12-22 | **阶段 0 真机自环证据回写**：新增 §4.1.1 记录 G5 主板 bxCAN Loopback 实测——16/16 扩展帧收发、ID/数据零误码、无 EWG/BusOff，末次帧 `0x0C20200F`；固化 F4 双 CAN 过滤器 bank 归属约束（CAN2 用 bank 14–27，`CAN2SB=14`）；§4.1 现状提醒更新为 can.c 已按定稿位定时重写。未改协议定案口径 |
| v0.1.13 | 2026-12-22 | **P0 收尾口径同步**（未改协议定案）：§0.3/§12 仿真器单测计数由旧值 27 更正为实测 **33**；未闭合项采样点 87.5% 更正为 **85.7%**（与 §4.1 位定时一致）；`tools/can_twin/P0_REPORT.md`、README 版本引用同步；阶段 0 控制器自环结果在未闭合项边界注明（真总线眼图/仲裁/ACK 仍留阶段 1） |
| v0.1.14 | 2026-12-28 | **P1 协议符合性收口（代码侧，新增 §4.1.7）**：① SetRate 改走 SVC 0x06 并按 Profile 分档（测温/抽拉 5 ms、聚焦 10 ms）；② §8.2 分类超时门限落地（测温 15/30 ms、抽拉/聚焦 50 ms、未知 60 ms + 判定出口）；③ 设备页聚焦头 PWR 改用 `req_power`；④ 枚举补 `0x0001` UID/`0x0006` ClassCode/`0x0007` ProfileVer 交叉复核与已知三类主版本硬门禁；⑤ T5 参数范围前置校验；⑥ `run_pcan.py` 假外设同步 u64 UID/u16 ProfileVer/SetRate 回显，新增 §12 台数形态 8 组合矩阵单测（共 41 单测）。未改协议定案；真机复测项见 §4.1.7 |
| v0.1.15 | 2026-12-28 | **所有者裁决：事件端到端指标 ≤3 ms → ≤5 ms**（200 Hz 周期天然粒度，`SPLC_CANDEV_PERIOD_MS=5 ms` 下事件帧入环到处理最坏即 5 ms），同步更新 §0.0/§0.3/§2/§7.3.1/§12/§14 与 `tools/can_twin` 仿真断言；新增 §4.1.8：§8.2 告警连续 5 帧恢复、测温 30 ms/抽拉 50 ms 超时锁存、E75/E74 报警出口接入 MainApp（主报警条/拦进 READY，新增语言码）、仿真器恢复语义与单测。未改协议定案 |
| v0.1.16 | 2026-12-28 | **台架实测回写（新增 §4.1.9，G5 + PCAN-USB 500 k + 3 台假外设）**：① 修真机暴露的 scan 收尾时基未对齐（扫描结束后首轮 Poll 对测温/抽拉误置 `safe_latch` → 一上电/重扫就自报 E75/E74）；② 实测 SetRate 0x06 生效（SAFE 200.4/200.4/100.4 Hz）、枚举 `bound=online=3`、SYNC 200.5 Hz、总线负载 13.7%（worst 15.8%）；③ 分档时序逐项复测（25 ms 告警不锁存、4 帧不够清 warn、抽拉 80 ms 锁存 E74 需重扫恢复、聚焦 80 ms 不锁存自动恢复）；④ E75/E74 READY 拒绝实测（`msg=73/74` + 按键消费；屏未接，触屏与主报警条屏显待复验）；⑤ 事件 ≤5 ms 仍待协议冻结后在真外设实测；⑥ 记录 CLI 打印阻塞对 SYNC 的观测副作用；⑦ `tools/can_twin/run_pcan.py` 绝对排程 + `--gap` 故障注入 |
| v0.1.17 | 2026-12-28 | **HmiTwin 触摸屏仿真器联机复测（补 §4.1.9 ⑤ 残留）**：COM1 115200 接 HmiTwin，密码页 7（`0000`+ENTER）→ 待机页 9（STEP=400）→ READY 页 26（STEP=403）真实按钮帧全流程通过；E75/E74 锁存态待机页报警栏实显 `E75: Peripheral temperature invalid` / `E74: Peripheral puller fault`，点待机页 READY 键（`GDDC_PAGE_STANDBY_KEY_STANDBY`）→ 串口 `ready refused, can_dev alarm msg=73/74`、页面停 9；重扫恢复后报警栏清空、再点同键进 READY 页 26。未改协议定案；物理实屏像素级外观与 VisualTFT 设备页仍属所有者 |
| v0.1.18 | 2026-12-28 | **所有者裁决：测温 0x0101 周期 5 ms → 100 ms（10 Hz）**（温度不是瞬态量，100 ms 刷新足够）：新增 `SPLC_CANDEV_RATE_TEMP_MS=100u` 按类分档 SetRate（测温 100 / 抽拉 5 / 聚焦 10 ms）；测温超时按 3 帧/6 帧换算为 300 ms 黄警 / 600 ms 禁出光；同步 §0.0/§2/§4.2/§5.3/§7.3/§7.3.1/§7.5/§8.2/§8.4/§10.3/§12/§14、仿真 `profiles.py`/`host.py`/`scenarios.py`/单测与 README；新增 §4.1.10：台架实测 SetRate 100/5/10 ms、SAFE 10/200/100 Hz、负载 8.8%（worst 10.2%，改前 13.7%）、300 ms 黄警不锁存 / 5 帧清 warn / 600 ms 锁存 E75 不自动解除 / 重扫恢复、HmiTwin 联机报警栏与 READY 拒绝（msg=73）/放行 |
| v0.1.20 | 2026-12-28 | **第四轮收尾（新增 §4.1.12，实测 G5 + PCAN-USB + 3 台假外设 + HmiTwin）**：① 枚举窗口语义按所有者裁决回退为**窗口本身 20 ms**（`36u→20u`，不迁就假外设抖动），连续 6 次 `scan` 全 `bound=3`、`took=151–162 ms`；② **can_dev EXX 并入 R_FAULT 统一故障路径**：`statusLoop.c` 将 `sPlcCanDevMgrAlarm()!=NONE` 并入 R_FAULT，`dcHmiApp.c` 用统一 `LD(R_FAULT)` 守卫覆盖 READY 401–404（补 401/402 缺口）、待机故障分支 CAN 兜底显示；实测 E70/E75（含黄警去抖）/step=404 注入均经 `ready fault exit(R_FAULT)` 退待机、报警保留、不自动恢复；③ 新增 §7.8 **T7 EVENT/AckEvent(0x05) 字节布局定稿**；④ 新增字节级实施规范 `CAN外设节点通信协议_v1.0.md`；⑤ 质量门与回归全绿 |
| v0.1.19 | 2026-12-28 | **所有者第二轮裁决落地 + 台架实测（新增 §4.1.11，G5 + PCAN-USB + 3 台假外设 + HmiTwin）**：① 测温黄警 `safe_warn!=0` 进 E75 原始码 → 未锁存也报 E75 并拦 READY（实测 `safe=ok alarm=5` 持续 ~550 ms 后转锁存）；② `dcHmiApp.c` READY 全阶段（401–404）遇 can_dev 报警强制停光退待机，报警消失不自动恢复（实测 `forced stop, step=402/403/404` → page 9；首版报警栏被重绘清空已修）；③ `cliTask` 优先级 8→1（`.ioc`/`freertos.c` 同步），CLI 连续长打印期间 `sync max` 42–76 → 8 ms；④ `SPLC_CANDEV_ENUM_WINDOW_MS` 20→36 ms（最大槽位 16 + 20 ms 余量），连续 6 次重扫全 `bound=3`、`took=168–174 ms`；⑤ 记录实屏复验待办与事件 ≤5 ms 真机测量方案；抽拉 50 ms / 优先级 / 去抖 / 文案不变 |
| v0.1.21 | 2026-12-28 | **所有者裁决：CAN 外设报警功能暂时全部屏蔽（外设未就绪，不正式发布）**：新增 §4.1.13；`CONFIG_CAN_DEV_ALARM_ENABLE`（G5 板级与 `sPlcBoardCap.h` 默认 0）关闭 `sPlcCanDevMgrAlarm()`/`prvAlarmUpdate()` 报警发布，`R_FAULT`/READY 拒绝/待机 E7x/蜂鸣均不再由 CAN 触发，`can_dev list alarm=0`、`can_dev need` 提示 masked；枚举/SAFE/超时/锁存及 `can_dev safe` 等诊断保留；置 1 可恢复。 |
