# can_twin —— CAN 外设总线协议 P0 参考实现

对应文档：`MCU_Application/Doc/CAN外设总线协议设计方案_v0.1.md`（v0.1.16）。
本目录是**协议的可执行定义**：文档说"应该怎样"，这里跑出"实际怎样"。凡两者不一致，以能跑通的这一侧为准，并回头改文档。

## 它是什么 / 不是什么

| 是 | 不是 |
|---|---|
| 29 位 ID、CRC、ISO-TP 子集、TLV、SVC 的**参考实现**（PC 侧） | 主机固件，**不链接进 `MCU_Application`** |
| 离散事件虚拟总线 + 3 类外设 + 主机的**行为仿真** | 电路级/位时序级仿真（不建模采样点、位填充、地偏移） |
| 协议一致性的**回归测试**（45 单测 + 7 场景） | 台架实测（功耗、耐压、漏电流仍需硬件） |

零依赖（只用标准库），不需要 pytest、不需要装包、不碰 Keil。

## 运行

必须在 `tools/` 目录下（包名为 `can_twin`）：

```powershell
cd D:\GitHub\dwLaser_Application\tools
python -m can_twin.run_p0                     # 7 个场景，彩色分级输出
python -m can_twin.run_p0 -v                  # 附带枚举日志
python -m unittest discover -s can_twin/tests -t . -v
```

`run_p0.py` 退出码：0 全通过 / 1 有失败断言 / 2 脚本异常。

## 真总线对打（P1，PCAN-USB × G5）

`pcan.py` 是 PCAN-USB 后端（ctypes 直调 `PCANBasic.dll`，**不需要 python-can**）；`run_pcan.py` 是入口：

```powershell
cd D:\GitHub\dwLaser_Application\tools
python -m can_twin.run_pcan info                          # 通道在位 + 500 kbps 确认
python -m can_twin.run_pcan monitor --seconds 10          # 被动抓包，按 §5.1 五段解码
python -m can_twin.run_pcan monitor --seconds 10 --listen-only   # 只观察不回 ACK
python -m can_twin.run_pcan device --node 1 --seconds 60  # 假外设：SVC Read 应答 + NMT 心跳
python -m can_twin.run_pcan periph --uid 0x11223344 --uid 0x55667788 --seconds 60   # 多台假外设（完整九步）
python -m can_twin.run_pcan periph --uid 0x11223344 --steady 380 --steady 900 --peak 520 --peak 1100   # 功耗超限注入
python -m can_twin.run_pcan periph --uid 0x11223344 --desc-class-mismatch   # 描述符/应答类码打架（E71）
python -m can_twin.run_pcan periph --uid 0x11223344 --safe-bad-every 20     # 每 20 帧写坏 SAFE 的 CRC
python -m can_twin.run_pcan periph --uid 0x11223344 --alive-jump 3          # alive 每 10 帧跳 3（>2 应判不可信）
python -m can_twin.run_pcan periph --uid 0x11110001 --uid 0x22220002 --class 0x0101 --class 0x0201   # 按台指定 class（测温 + 抽拉）
```

`--class` 可按台重复（未给则沿用 `--class-code`），用来在同一次对打里同时挂测温/抽拉/聚焦三类外设；
`periph` 会把收到的主机参数下发（`0x2001/0x2002/0x2003`）打印成 `参数 temp_mC=37032 node=0x01 (4B)` 并计入 `targets`，
同时统计 `TYPE=0x07` SYNC 的帧数、最小/最大间隔（`SYNC 间隔: min=… max=…`）。

配合固件侧 `can_bus`（`sPlcPort/sPlcCanBus.c`）与 `can_dev`（`sPlcPort/sPlcCanDevMgr.c`）：
`can_bus stat` 看计数器 → `can_bus send ...` 验 G5→PC → PC 跑 `device` 后 `can_bus ping 1 10` 验 PC→G5 →
PC 跑 `periph` 后 `can_dev scan` / `can_dev list` / `can_dev cap 0xF` 验枚举-绑定-心跳-能力门；
P1 收口新增：`can_dev bind`（看掉电绑定表）/ `bind save` / `bind clear confirm`、
`can_dev param temp|pos|power <v>`（值下发）、`can_dev need <mask>`（E78 门控）、`can_dev page`（设备页单行文本）、
`can_dev rate [ms]`（总线帧率/负载率实测，标称 130 bit 与 worst 150 bit 两档）。

`periph` 按 §7.6 应答广播 ReportUID（`slot=CRC8(UID)&7` × 2 ms 时隙）、接受带 UID 的 `Write 0x000A`（走 ISO-TP 分段）、
应答 `ReadDesc 0x04` 分块读取（`total+chunk`，一次 48 B，走分段）、接受 `SetRate` 与 `Write 0x1000=1`，
**使能之后才**按 `100+(node-1)×13 ms` 起心跳、并按 `SetRate` 周期发 SAFE 帧（alive+CRC8）；
`--hb-until N` 在 N 秒后停发心跳，用来验 §8.2 的 300 ms 掉线判定。
`--gap NODE,AFTER_S,GAP_MS,GOOD`（可重复）做 §8.2 分档超时注入：该台使能后 AFTER_S 秒起停发 SAFE GAP_MS 毫秒，
然后只发 GOOD 帧（`GOOD<0` 发完恢复常态；`GOOD>=0` 发完永久停发 SAFE、心跳继续）；心跳/SAFE 用**绝对排程**（到期点累加），
`recv` 等到最近到期点为止（否则 5 ms 周期的 SAFE 实测只跑到 ~144 Hz）。
**收到广播 ReportUID 时若已分配节点，先退回 0xFE**（打印 `复位 node=0x01 -> 0xFE (重新枚举)`）——协议 §7.6 硬约束 4，
不这么做的话"主机重启、外设不断电"时重新枚举永远失败（`can_dev scan` 恒 `bound=0`）。

2026-12-28 代码侧收口（对应协议 §4.1.7，真机复测待做）：`periph` 假外设的对象字典已按 §7.1 对齐——`0x0001` UID 为
u64 8 B 小端（高 32 位 `0xA5A50000`、低 32 位=UID32，9 B 应答走 FF+FC+CF 分段，供主机步骤⑥低 32 位复核）、
`0x0007` ProfileVer 为 u16；SetRate 只认 `SVC 0x06`（收到后立即打印 `rate=Nms (XHz)`，汇总行回显每台实际周期）。
`device` 单台 ping 模式仍保留 4 B UID 单帧旧口径，不参与九步枚举。新增 `tests/test_config_matrix.py` 8 条用例覆盖
§12 台数形态 0 台/单台×3/双台×3/三台全部 8 种组合（含 E78 只拦功能不锁整机）；全量单测 33→**41** 条。
本机无 PCAN 硬件，以下 §4.1.2–§4.1.6 实测结论仍是 2026-12-25/26 的旧记录，新收口的真机复测项见协议 §4.1.7。

2026-12-28 第二轮收口（对应协议 §4.1.8，真机复测待做）：
- **事件端到端指标 ≤5 ms**（所有者裁决，原 ≤3 ms；200 Hz 周期天然粒度，`SPLC_CANDEV_PERIOD_MS=5 ms` 下事件帧入环到处理最坏即 5 ms）：
  `run_p0` S1 与 `tests/test_scenarios.py` 阈值同步为 0.005 s / 5.0 ms（实测 0.220 ms）。
- **§8.2 恢复语义**：仿真主机 `sim/host.py` 与服务端对齐——测温 15 ms 告警（E75）不锁出光，
  须连续 5 帧正常才清；测温 >30 ms 锁存（E75 + 禁止出光，数据恢复也不自动解除）；抽拉 >50 ms 锁存（E74 不清零）。
  （2026-12-28 第三轮测温周期放宽到 100 ms 后，上列测温门限换算为 **300 ms 告警 / 600 ms 锁存**，见下条。）
  `active_fault()` 优先级改为 E70 > E75 > E74 > E71 > E78 > E73（§8.4）。新增 `tests/test_timeout_recovery.py` 4 条用例，
  全量单测 41→**45** 条。

实测结论（2026-12-25）：§4.1.2 双向单帧字节一致、`tx_fail=0/tec=0`（ACK 通）、`ping` 10/10，往返 min 1.99 / avg 2.98 / max 4.00 ms（含 1 ms 轮询粒度）；
§4.1.3 两台假外设 `can_dev scan` → `bound=2 online=2 took=44 ms`，停心跳 300 ms 内转 `offline`（`drop_count=1`），重扫恢复 `online`；
§4.1.4 九步全流程 `bound=2 online=2 took=87 ms`，SAFE 200 Hz 连跑 1383 帧 `bad=0`、解码 `37032`（37.032 ℃），
功耗 `380+1100 > 1200 mA` 只拒该台（`state=power`），`--desc-class-mismatch` 落 `incompat`；
§4.1.5 绑定表 save→复位→回读 `valid=1 cnt=2`、反序插入后节点号仍回到 01/02，`param temp 37032` / `param pos 12000` 各 `acked=1`（4 B 走 FF+CF），
SYNC 由 `vTaskDelayUntil` 后固件自测 `avg/max=5/5 ms`（改前相对延时实测 26.5 ms 均值，别回退），报警码 E70/E71/E73/E78 = `alarm=1/2/3/4` 逐项点亮。

§4.1.6（2026-12-26 P1 验收）：0/1/2/3 台四形态 `bound=online=0/1/2/3`，0 台时 `alarm=1`(E70) 且总线 `rx=tx=0`（负载 0%），
3 台同挂 `alarm=0`、460 fps / **负载 11.9%**（worst@150b 13.8%），超配额只拒第 3 台；
`can_dev scan` 可**连续重复执行**（`took=320/120 ms`）。三个坑：接收环 16→64 帧、收集期改忙读、枚举交管理器任务代跑。

PCAN 参数号/缓冲长度坑见 `pcan.py` 文件头注释（`BITRATE_INFO=0x18`、字符串要 64 B 缓冲、`0x0F` 是 RECEIVE_STATUS 等），不要再猜。

## 目录

```
can_twin/
├── canproto/          # 协议本身（纯函数，无状态，可逐条对照文档）
│   ├── id.py          # 29 位 ID：PRI(3)|TYPE(5)|DST(8)|SRC(8)|SUB(5) + 默认 PRI 表
│   ├── crc.py         # CRC8(SAE J1850) / CRC32(IEEE)
│   ├── frame.py       # Frame 元数据、SAFE 帧 alive+CRC8 打包与校验
│   ├── isotp.py       # TP 子集：SF/FF/CF/FC 状态机、bits_on_wire()
│   ├── tlv.py         # 描述符 TLV 编解码（未知 TAG 必须保留）
│   ├── svc.py         # 服务码/NRC/对象字典索引
│   └── profiles.py    # 3 类设备 Profile：周期、帧体、能力位、功耗、超时门限
├── sim/
│   ├── bus.py         # 离散事件总线：按 ID 仲裁、按 bitrate 算占线时间、统计
│   ├── device.py      # 外设节点：枚举应答、描述符、SVC 从机、本地内环、周期/心跳
│   ├── host.py        # 主机：枚举/绑定/配额/使能 + 超时监控 + 故障码 E70–E78
│   └── scenarios.py   # 7 个场景（S1–S7）
├── tests/             # unittest：协议单测 + 场景断言
├── pcan.py            # PCAN-USB 后端（ctypes 直调 PCANBasic.dll，零依赖）
├── run_p0.py          # 入口（仿真）
├── run_pcan.py        # 入口（真总线：info/monitor/device）
└── P0_REPORT.md       # 本轮的实测结论与"仿真抓到的 4 个真缺陷"
```

## 与真机的对应关系（落地时按这张表搬）

| 仿真里 | 主机固件里应落在 | 备注 |
|---|---|---|
| `Host.enumerate()` | `sPlcPort/CanBus/CanDevMgr.c` 的枚举状态机 | 步骤顺序照 §7.6，别改 |
| `Host._tick_monitor()` | 1 ms 周期性 task 或 sPlc 扫描里的降级判定 | 判据照 §8.2 超时矩阵 |
| `Device._tick_inner_loop()` | 外设侧本地闭环（位置环/测温滤波/去抖） | **不得**上移到主机 |
| `TpTx/TpRx` | 主机 `CanTp` 层；外设侧只实现从机半边 | N_Bs/N_Cr 100 ms、BS 8、STmin 0 |
| `tlv.py` | 描述符读写与版本校验 | 未知 TAG 一律忽略，不得拒绝整机 |

## 已知边界（不要在这里浪费时间）

- 仿真不模拟**位填充、采样点、地偏移、EMC**，因此"能跑通"不等于"上板能跑通"。
- 功耗只按描述符申报值核算，**真实电流必须台架实测**（P0 判据里的"功耗台账闭合"只能由硬件闭合）。
- 光纤测温探头的物理刷新率（荧光寿命型 5–50 ms/次）未实测；2026-12-28 所有者裁决测温周期改为 100 ms（10 Hz，温度非瞬态量）后已不低于该刷新率区间，200 Hz 重复上报问题随之消除。

## 字段定稿（T1–T5，2026-12-22 P0 冻结）

文档 **§7.8** 已把 5 项逐字节定死，代码与规范对齐；布局固化在 `tests/test_canproto.py::TestFrozenLayouts`：

| 编号 | 事项 | 代码位置 |
|---|---|---|
| T1 | SAFE 帧 body/alive/CRC8 布局 | `canproto/frame.py` `SafeState.wrap` |
| T2 | 枚举应答 7 B 字段（全小端） | `sim/host.py` 枚举分支、`sim/device.py` 应答分支 |
| T3 | ReadDesc 请求/应答统一小端 | `sim/device.py` ReadDesc 分支、`sim/host.py` `_read_desc` |
| T4 | 心跳 NMT 载荷 4 B | `sim/device.py` `_tick_heartbeat` |
| T5 | `0x2001–0x2003` 量纲与范围 | `canproto/svc.py` OD 常量 |

## 台架实测（2026-12-28，G5 + PCAN-USB，对应协议 §4.1.9）

3 台假外设（`0x11110001` 测温 / `0x22220002` 抽拉 / `0x33330003` 聚焦）挂 G5 主板，`tools/deploy.ps1 -Mode Full` 烧录后实测：

- 真机发现并已修 `sPlcCanDevMgrScan()` 收尾时基未对齐（扫描结束后首轮 Poll 对测温/抽拉误置 `safe_latch`
  → 一上电/重扫就自报 E75/E74，缺陷登记 DEF-CAN-001）：修后 `can_dev scan: bound=3 online=3 safe=0 took=160ms`，
  `can_dev safe: all_ok=1 temp_warn=0`、`can_dev list: safe=ok alarm=0`。
- `reset_mcu` 后 15 s 零 CLI：`bound=3 online=3 safe=ok alarm=0`（开机自动枚举）、`sync avg/max=5/21ms`；
  `can_dev rate 2000` → `rx=1059 tx=401 fps=529 load=13.7% (worst@150b 15.8%)`（SYNC ≈200.5 Hz）。
- `SetRate 0x06` 生效：SAFE 实测 200.4/200.4/100.4 Hz（下发 5/5/10 ms）。
- 分档时序：25 ms 只告警不锁存、恢复自动清零；只补 4 帧不够清 warn；抽拉 80 ms 锁存 E74（`alarm=6`）需重扫恢复；
  聚焦 80 ms 不锁存自动恢复。E75/E74 态注入 READY 键 → `ready refused, can_dev alarm msg=73/74` 且按键被消费。
- HmiTwin 触摸屏仿真器（COM1 115200）联机复测（2026-12-28）：密码页 7（`0000`+ENTER）→ 待机页 9 → READY 页 26
  真实按钮帧全流程通过；E75/E74 锁存态待机页报警栏实显对应文案（截图 `out/hmitwin_e75_standby.png`），
  点待机页 READY 键返回 `ready refused, can_dev alarm msg=73/74` 且页面停在 9；重扫恢复后报警栏清空并放行进 26。
- 观测坑：`can_dev list` 输出 460 余字符走阻塞 TX 约 40 ms（cliTask 优先级 8 > canDevMgr 2），会把 SYNC 拉出
  47~50 ms 尖峰并可能把测温/抽拉打进 `safe_latch`（重扫即清），读结果时要区分是否为打印副作用。
- 事件端到端 ≤5 ms 仍**未**真机实测：EVENT 帧体/AckEvent(0x05) 布局未冻结、固件尚无事件路径
- **第三轮（2026-12-28，测温降频 100 ms，协议 v0.1.18）**：`PROFILES[0x0101].period_ms=100`、`TIMEOUT_WARN_S/SAFE_S=0.300/0.600`，仿真 S4 改为 offline ≤300 ms / 禁止出光 ≤650 ms，单测 45 条 + P0 7 场景 32 断言全绿；上一条台架记录的 25 ms/80 ms 注入时长属旧 5/15/30 ms 口径，新口径实测见协议 §4.1.10。。
- **2026-12-28 临时屏蔽**：G5 板级 `CONFIG_CAN_DEV_ALARM_ENABLE=0`，CAN E7x 报警对外全部屏蔽（不置 R_FAULT/不拦 READY/不显 E7x，`can_dev list alarm=0`，`can_dev safe` 诊断保留）；以上 E75/E74/READY 拒绝台架记录为开关=1 时的历史实测，复测报警需先将该宏置 1 并完整 Rebuild。
