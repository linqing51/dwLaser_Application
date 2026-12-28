# 治疗仪 CAN 外设节点通信协议 v1.0

> 状态：**2026-12-28 起草版（可实施）**。本文件是外设节点固件与主机通信软件的共同实现规范；与《CAN外设总线协议设计方案_v0.1.md》（v0.1.20）冲突时，以本文件字节级定义为准并回写设计稿。
> 适用对象：① 外设节点（F405 等 MCU）通信固件工程师/AI；② 治疗仪主机（G5 主板）CAN 外设管理软件工程师/AI；③ 仿真器/一致性测试工具作者。
> 依据与已验证实现：主机 `MCU_Application/sPlcPort/sPlcCanBus.c/.h`、`sPlcCanDevMgr.c/.h`；仿真与主机侧参考 `tools/can_twin/canproto/*.py`、`tools/can_twin/run_pcan.py`（线级兼容参考）；实测记录见设计稿 §4.1.9–§4.1.12。

约定：**MUST**=必须；**MUST NOT**=禁止；**SHOULD**=推荐；**MAY**=可选。所有多字节数值未特别注明均为**小端（LE）**；SVC 帧头中的 16 位对象索引为**大端（高字节先）**；`u8/u16/u32/i16/i32/u64` 为标准无符号/有符号整数；十六进制写作 `0x..`。

---

## 0. 最快落地路径（给实现者/AI 的清单）

**外设节点固件最小闭环**（按顺序实现，缺一不可）：

1. CAN 控制器：500 kbps、29 位扩展帧、只开过滤器（按 DST/TYPE 分组的实现见 §1）；上电节点号 `0xFE`，不发心跳、不发 SAFE。
2. 接收分派：广播 `DESC [0x01,0x01]` → 复位并延时上报 UID（§6.2 ②）；SVC 写 `0x000A` → 匹配 UID32 才接受节点号（§6.2 ④）；SVC 读写/ReadDesc/SetRate/Enable（§3）；SYNC（§4.4）。
3. ISO-TP 子集：SF/FF/CF/FC（§2）。**所有 SVC 请求/应答都走 ISO-TP 封装**。
4. 描述符 TLV + 对象字典（§4、§5）。主机枚举时实际会校验 `0x05/0x06/0x30` 及对象 `0x0001/0x0006/0x0007/0x0008`（§6.2 ⑥）。
5. 使能（Write `0x1000=1`）后：先启动 100 ms 心跳（按节点错开 13 ms），再按 SetRate 周期发 SAFE 帧（body + alive + CRC8），并响应 SYNC 相位（§4）。
6. 状态机与故障：READY/ACTIVE 才允许输出；FAULT 立即停输出、停 SAFE、发 EVENT FAULT 并等 AckEvent（§7、§8）。
7. 超时/锁存语义按节点本地安全逻辑实现，主机侧按 §4.5 判定 E70/E75/E74 等（本文件不要求外设知道主机报警码，但外设行为必须让主机判定正确）。

**主机通信软件最小闭环**：

1. CAN 500 k + 29 位扩展帧；环形接收缓冲 ≥64 帧；管理器任务 5 ms 轮询（不要用阻塞 CLI 打印）。
2. 枚举九步（§6）：广播 ReportUID → 收单帧 UID 应答（窗口 20 ms）→ 逐台分配节点（DST=0xFE，UID32 过滤）→ 分块 ReadDesc → 对象交叉校验/功耗配额 → SetRate → Enable → 进入周期在线。
3. 周期判定：心跳 300 ms 离线 E70；SAFE 按类超时（§4.5）；报警 600 ms 去抖；机内 `R_FAULT` 统一故障路径（§9.3）。
4. 支持重新枚举（`can_dev scan`）作为锁存恢复的**操作者确认**动作。

---

## 1. 物理层与 29 位标识符

### 1.1 总线参数

| 项 | 规范值 | 备注 |
|---|---|---|
| 位速率 | **500 kbps**（固定单档） | 不支持其它速率 |
| 位定时 | Prescaler=6，BS1=11 TQ，BS2=2 TQ，SJW=1 TQ；APB1=42 MHz | 1+11+2=14 TQ；采样点 (1+11)/14=**85.7%**；TQ=1/7 MHz |
| 帧格式 | **仅 29 位扩展帧**（IDE=1） | 标准帧丢弃并计数 |
| DLC | 0..8（本协议有效帧 DLC=1..8） | 文本如“8 B”均指数据场字节数 |
| 物理拓扑 | 链式，主机固定一端；节点总数 ≤4（主机+3 外设）；总长 ≤2 m | 只有两端 120 Ω 端接；中间节点不端接 |
| 终端电阻 | 主机板载 120 Ω + 链末端外设 120 Ω | 各外设 IN/OUT 直通 24V/GND/CANH/CANL |
| 电气 | CAN 地与 24 V 地同网络；总线不隔离；患者接触部分隔离变压器 >4 kV | 详见设计稿 §4.4/§4.5 |

500 k 下一帧 8 B 扩展帧传输时间约 **0.26 ms**（含位填充量级）。

### 1.2 29 位 ID 位域

```
bit28 .......................... bit0
┌────┬──────┬────────┬────────┬─────┐
│PRI │ TYPE │  DST   │  SRC   │ SUB │
│ 3  │  5   │   8    │   8    │  5  │
└────┴──────┴────────┴────────┴─────┘
ID = (PRI << 26) | (TYPE << 21) | (DST << 13) | (SRC << 5) | SUB
```

- `PRI`：0 最高（仲裁优先），7 最低。本协议按 TYPE 的默认优先级见 §1.4，个别帧（SAFE/EVENT）可提升。
- `TYPE`：报文类型，见 §1.4。
- `DST`：目的节点。`0x00`=主机，`0x01–0x03`=当前产品可用外设节点，`0xFE`=未配置节点，`0xFF`=广播。
- `SRC`：源节点（主机 `0x00`；外设=自己分配的节点，未配置时 `0xFE`）。
- `SUB`：子通道/实例号 0..31；本协议当前单实例均填 0。

**禁止手算 ID**：实现与测试请使用统一函数 `make_id(pri,type,dst,src,sub)`；§13.1 给出已校验样例。

### 1.3 节点号

| 号段 | 用途 |
|---|---|
| 0x00 | 主机（唯一） |
| 0x01–0x03 | 当前产品可用（主机+最多 3 台外设；0/1/2/3 台都是合法配置） |
| 0x04–0x0F | 预留（`CAN_MAX_NODES` 放开时启用） |
| 0x10–0x3F | 动态分配保留（不在当前产品使用） |
| 0x7E | 维修/出厂模式（保留） |
| 0xFE | 未配置（出厂态；只认广播 ReportUID 与 DST=0xFE 的节点分配） |
| 0xFF | 广播 |

规则：

- 设备身份是 **64 位 UID**；节点号只是总线别名，由主机分配。设备上电/重新枚举都必须回到 `0xFE`。
- 主机实际分配策略：优先占用掉电绑定表（`CAN_BIND`）里该 UID 的原节点号；否则按候选排序取最小空闲号 `1..3`。多个候选排序：有绑定记录的按绑定节点号升序，其余按 UID32 升序。
- 节点号与 UID 的绑定关系由主机持久化；外设侧**不得**自行改号或抢占。

### 1.4 报文类型与默认优先级

| TYPE | 名称 | 默认 PRI | 用途 |
|---|---|---|---|
| 0x00 | NMT | 2 | 心跳/状态（本协议仅定义外设→主机广播心跳，见 §4.4） |
| 0x01 | SAFE | 1 | 安全相关周期数据（带 alive+CRC8，见 §4.2） |
| 0x02 | PDATA | 3 | 普通过程数据（当前三类 Profile 不用，保留） |
| 0x03 | EVENT | 0（事件帧提升到最高） | 边沿事件，需 AckEvent 确认（见 §8） |
| 0x04 | SVC | 4 | 服务请求/应答（ISO-TP 封装，见 §2/§3） |
| 0x05 | DESC | 4 | 枚举/描述符（ReportUID 广播与应答，见 §6） |
| 0x06 | FILE | 5 | 固件/日志文件传输（OTA，见设计稿 §9） |
| 0x07 | SYNC | 1 | 主机广播时基（5 ms，见 §4.4） |
| 0x08 | DIAG | 5 | 统计/诊断（保留，当前未用） |
| 0x09–0x1F | — | — | 预留，禁止自定义占用 |

### 1.5 已校验的 ID 样例（工具输出，勿手改）

| 场景 | PRI | TYPE | DST | SRC | SUB | 29 位 ID |
|---|---|---|---|---|---|---|
| 1 号测温手柄 SAFE 广播 | 1 | 0x01 | 0xFF | 0x01 | 0 | `0x043FE020` |
| 1 号心跳广播 | 2 | 0x00 | 0xFF | 0x01 | 0 | `0x081FE020` |
| 主机广播 ReportUID 请求 | 4 | 0x05 | 0xFF | 0x00 | 0 | `0x10BFE000` |
| 未配置设备 ReportUID 应答 | 4 | 0x05 | 0xFF | 0xFE | 0 | `0x10BFFFC0` |
| 主机→未配置节点 分配节点（SVC） | 4 | 0x04 | 0xFE | 0x00 | 0 | `0x109FC000` |
| 未配置节点→主机 分配阶段 FC/应答 | 4 | 0x04 | 0x00 | 0xFE | 0 | `0x10801FC0` |
| 主机→1 号节点 SVC 请求 | 4 | 0x04 | 0x01 | 0x00 | 0 | `0x10802000` |
| 1 号节点→主机 SVC 应答 | 4 | 0x04 | 0x00 | 0x01 | 0 | `0x10800020` |
| 主机广播 SYNC | 1 | 0x07 | 0xFF | 0x00 | 0 | `0x04FFE000` |
| 1 号节点 EVENT→主机 | 0 | 0x03 | 0x00 | 0x01 | 0 | `0x00600020` |
| 主机→2 号 SVC 请求示例 | 4 | 0x04 | 0x02 | 0x00 | 0 | `0x10804000` |
| 1 号文件传输示例（SUB=3） | 5 | 0x06 | 0x01 | 0x00 | 3 | `0x14C02003` |

> 验收要求：实现代码中不得出现手算常量替代 `make_id()`；单测应断言上表（参考 `tools/can_twin/tests/test_canproto.py`）。

---

## 2. 传输层：ISO-TP 子集

SVC 请求与应答**一律**使用下列 ISO-TP 子集封装（等价于 CAN 数据场首字节放 PCI，后续为应用数据）。DESC 的 ReportUID 广播/应答是**特例**：直接单帧发送，PCI 后只有 1 字节子码或 7 字节应答载荷（§6.2）。

### 2.1 帧格式

| 帧类型 | 首字节 PCI | 字节布局（CAN 数据场，DLC≤8） |
|---|---|---|
| SF 单帧 | `0x0L`，L=1..7 | `[0x0L] + L 字节应用数据`；DLC=L+1 |
| FF 首帧 | `0x1H`，H=长度高 4 位 | `[0x10|((len>>8)&0x0F), len&0xFF] + 6 字节应用数据`；DLC=8；len=应用数据总长 |
| CF 连续帧 | `0x2S`，S=1..15 后回绕 0 | `[0x20|(SN&0x0F)] + 最多 7 字节应用数据`；DLC=min(7,剩余)+1；SN 从 1 开始递增 |
| FC 流控帧 | `0x3F`，F=0..2 | `[0x30|FS, BS, STmin]`；FS：0=CTS 继续，1=WAIT 等待，2=OVFLW 溢出；DLC=3 |

### 2.2 长度与缓冲上限（以当前主机实现为准）

| 项 | 设计上限 | **当前主机实现（必须对齐）** |
|---|---|---|
| 单条 ISO-TP 应用消息 | 4095 B | **8..64 B**（`SPLC_CAN_TP_APP_MAX=64`；FF 的 total<8 或 >64 直接丢弃） |
| SVC 单帧请求 | 应用 ≤7 B（SVC 头 4 B + 数据 ≤3 B） | 相同 |
| SVC 分段请求数据上限 | — | 4 头 + 数据 ≤64 → **数据 ≤60 B** |
| ReadDesc 单块请求/应答 | 块长 ≤128 B（设计稿） | 主机请求块长固定 **48 B**；应答应用 = 3 B 头 + chunk ≤ **51 B**（≤64） |
| 描述符总长 | 1024 B（设计稿） | 主机缓存上限 **256 B**（`SPLC_CANDEV_DESC_MAX`；超过判读不出=DESC_BAD） |

**外设节点实现要求**：必须支持收发单条 ≤64 B 的应用消息（FF 总长 8..64）；**描述符总长 MUST ≤256 B**；对 ReadDesc 请求 `len>48` 时也应正常截断返回不超过 51 B 应用帧；不得要求主机接受 >64 B 的单条消息（描述符分块、OTA 走块协议）。

### 2.3 规则与超时

- 发送 FF 后 MUST 等待对端 FC（CTS）才能发 CF。FC 的 `BS`=每块允许的 CF 数（`0` 表示剩余全部一次发完）；`STmin`=相邻 CF 最小间隔 ms。主机接收时回 `FC: 30 08 00`（BS=8、STmin=0 ms）；作为发送方时按对端 FC 的 BS/STmin 发送。
- 接收 FF 后 MUST 回 FC（CTS/WAIT/OVFLW）。推荐固定 `30 08 00`；如接收缓冲不足回 `32 00 00`（OVFLW）。
- CF 序号 MUST 连续（1..15、0..15 回绕）；序号错误、`N_Cr` 超时（设计值 100 ms）→ 丢弃本次拼装，不得交付上层。
- FC 超时 `N_Bs`=100 ms（可发 WAIT 续等，总时延不得超出 SVC 调用方超时）。
- 主机对单条 SVC 请求的超时预算（从发送请求到收齐应答）：单次 Read/Write/参数/SetRate **50 ms**；节点分配 **40 ms**；ReadDesc 单块 **100 ms**（最多 3 次尝试）；Enable **60 ms**。外设必须在这些时间内给出完整应答（SF 或 FF+CF），工程实现建议通常 <10 ms。
- 主机作为接收方，按 `SRC == 本次请求的 DST` 且 `DST ∈ {0x00, 0xFF}` 且 `TYPE=0x04` 过滤应答；节点分配阶段请求 DST=0xFE，故设备应答与 FC 的 SRC 必须是 **0xFE**（见 §6.2 ④）。其它场景设备应答 SRC=自身节点号、DST=0x00。
- 同一时刻每个源节点只允许一条未完成 TP 会话；收到新 FF 时丢弃旧会话。

---

## 3. 服务层（SVC）与对象字典

### 3.1 应用载荷与应答格式

- SVC 请求（应用载荷）：`CUR(1) | IDX_HI(1) | IDX_LO(1) | SUBIDX(1) | DATA(0..60)`。`CUR` 为服务码，不带 bit7。
- IDX 为 16 位**大端**（`IDX_HI` 先）；`DATA` 内对象值为**小端**。
- 肯定应答：`CUR | 0x80`（首字节）后直接跟数据字节；无数据时应用长度=1（如 `82`、`86`）。
- 否定应答：**恰好 2 字节** `[CUR|0x80, NRC]`，`NRC` 非 0。
- **长度判别规则（重要）**：主机以 `应答长度==2 && 首字节 bit7==1 && 第二字节非 0` 判否定应答；故肯定应答若含数据，数据总长度不能恰好为 1 字节且该字节非 0 而不加注意？——当前协议实际肯定应答带数据至少 2 B（如 Read 返回至少 1 B 数据时总长=2 B，首字节 bit7=1，第二字节是数据，若数据恰好非 0 会被主机误判为否定！）。**规避规定**：外设对带数据的肯定应答（Read/ReadDesc/GetStatus）的数据区长度 MUST ≥2 B，或调用方按长度精确匹配；当前主机实际校验流程中对 Read 的对象均 ≥2 B（UID 8、Class 2、Ver 2、Cap 4），实现其它对象时请遵守此约定（数据 1 B 的对象用 Write/特殊接口或明确后续修订）。

**SVC 请求帧**：`PRI=4, TYPE=0x04, DST=目标节点(或 0xFE), SRC=0x00, SUB=0, DLC=应用总长或分段由 TP 决定`。
**SVC 应答帧**：`PRI=4, TYPE=0x04, DST=0x00, SRC=请求的 DST（分配阶段为 0xFE）, SUB=0`。

### 3.2 服务码清单与实现定义

| 服务 | CUR | 主机是否发送 | 请求 DATA | 肯定应答数据（`CUR|0x80` 之后） |
|---|---|---|---|---|
| Read | 0x01 | 是 | 空 | 对象原始字节（LE）；见 §3.1 长度约定 |
| Write | 0x02 | 是 | 要写入的对象值 | 空（应答 `82`） |
| WriteVerify | 0x03 | 否（保留） | 同 Write | 可选回显写入值；当前主机不发送 |
| ReadDesc | 0x04 | 是 | `offset(u16 LE) + len(u16 LE)` 共 4 B | `total(u16 LE) + chunk`；见 §5.5 |
| AckEvent | 0x05 | 待主机事件实现；协议已冻结 | `EvtSeq(u8)`（1 B） | 空（应答 `85`）；见 §8 |
| SetRate | 0x06 | 是 | `rate_ms(u16 LE)` 2 B | 空（应答 `86`）；或回 NRC；见下 |
| GetStatus | 0x07 | 当前主机不调用（保留） | 空 | `DevState(u8)+ErrLo(u8)+ErrHi(u8)+DropCnt(u8)` 共 4 B |
| EnterBoot | 0x08 | 待 OTA 实现 | 空（保留） | 空（应答 `88`）；仅 READY 允许，转 UPDATE；见设计稿 §9 |
| BlockRead | 0x09 | 否（保留） | 保留 | 保留 |
| BlockWrite | 0x0A | 否（保留） | 保留 | 保留 |
| Abort | 0x0B | 否（保留） | 保留 | 保留 |

**逐项细则**：

- **Read (0x01)**：`SUBIDX` 一般 0。对象不存在 → NRC 0x02；对象存在但无读权限 → NRC 0x03。主机枚举实际读的对象及长度见 §6.2 ⑥。
- **Write (0x02)**：长度错 → NRC 0x06；越界 → NRC 0x04；状态不允许 → NRC 0x05（如 ACTIVE 写 Enable=0、未分配节点写参数）。主机等待肯定应答（1 B `82`）；收到 2 B 否定应答/超时均判写失败。
- **ReadDesc (0x04)**：`IDX=0x0000, SUB=0`；请求 DATA 必须 ≥4 B，否则 NRC 0x06；`offset > desc_len` → NRC 0x04；`offset == desc_len` 可回 `total + 空 chunk`（主机循环在 offset>=total 时已停止，不会这样请求）。主机首次请求 `offset=0,len=48`；后续 `offset` 递增，`len=min(48,total-offset)`。每块失败（超时/解析失败）主机最多重试到 **3 次总计**；3 次均失败 → 设备标记 `DESC_BAD`（E71）。见 §5.5。
- **AckEvent (0x05)**：请求 DATA=`[EvtSeq]`（建议也接受带前导保留 0x00 的 2 B 以防误用，但规范发送 1 B）；设备清除该 `EvtSeq` 对应待确认事件；无待确认事件时也回肯定（幂等）。见 §8。
- **SetRate (0x06)**：`IDX=0x0000, SUB=0`；`DATA=rate_ms(u16 LE)`；主机枚举时发送：测温 0x0101 → **100 ms**、抽拉 0x0201 → **5 ms**、聚焦 0x0301 → **10 ms**。设备 MUST 接受并回 `86`（若能力不支持自定义周期可回 NRC 0x01/0x02，主机忽略否定应答并沿用 Profile 默认周期；但为满足超时矩阵，**建议实现方必须接受并生效**）。设备在 Enable 之前收到 SetRate 后，使能后首个 SAFE 起跳间隔即为该周期。
- **GetStatus (0x07)**：当前主机未调用，但建议节点实现以支持诊断工具。应答数据 4 B：`DevState(1)+ErrCode(u16 LE)+DropCnt(u8 低 8 位)`。
- **EnterBoot (0x08)**：仅 `state==READY` 允许，肯定后转入 UPDATE；否则 NRC 0x05。进入 UPDATE 后 MUST 停止所有物理输出、心跳与 SAFE。

### 3.3 NRC 表

| NRC | 名称 | 触发示例 |
|---|---|---|
| 0x01 | 不支持服务/参数 | 未实现的服务码；SetRate 不支持可回此项 |
| 0x02 | 对象不存在 | 读/写未定义索引 |
| 0x03 | 无权限 | 写只读对象（标定/UID 等） |
| 0x04 | 超范围 | 参数越界、offset 超描述符长度、节点号非法 |
| 0x05 | 状态不允许 | 非 CONFIG/READY 写 Enable；ACTIVE 写 Enable=0；非 READY 写参数 |
| 0x06 | 长度错误 | DATA 长度与对象不符；ReadDesc 请求 <4 B；缺 required 分配 UID |
| 0x07 | 忙 | 节点正在执行长操作/上一 TP 未完（本协议短操作通常不用） |
| 0x08 | CRC 错误 | 标定/块写入校验失败 |
| 0x09 | 版本不匹配 | 描述符/固件协议版本不兼容 |
| 0x0A | 会话过期 | EnterBoot/块传输会话超时 |

### 3.4 对象字典（主机枚举实际依赖项标 ★）

| 索引 | 名称 | 类型/长度 | 访问 | 语义与实现要求 |
|---|---|---|---|---|
| ★0x0001 | UID | u64，8 B LE | RO | 64 位 UID；**低 32 位必须等于 ReportUID 上报的 UID32（§6.2 ②）**；主机 Read 应答总长必须=9 B（`0x81` + 8 B = 9 B） |
| 0x0002 | VendorID | u16，2 B LE | RO | 厂商码；建议与描述符 0x01 一致 |
| 0x0003 | Model | 16 B ASCII | RO | 不足补 0x00；建议与描述符 0x02 一致 |
| 0x0004 | HwRev | u16，2 B LE | RO | 高字节主/低字节次；建议与描述符 0x04 一致 |
| 0x0005 | FwRev | 4 B | RO | 主.次.修订.构建 |
| ★0x0006 | ClassCode | u16，2 B LE | RO | 主机 Read 应答总长必须=3 B，且值等于 ReportUID 与描述符 0x05 的 ClassCode |
| ★0x0007 | ProfileVer | u16，2 B LE | RO | 高字节主版本/低字节次版本；主机 Read 应答总长=3 B，高字节必须等于 ReportUID 的 ProfileMajor 与描述符 0x05 高字节 |
| ★0x0008 | Capability | u32，4 B LE | RO | 主机 Read 应答总长=5 B，值必须等于描述符 0x06 能力位图 |
| 0x000A | NodeID | u8，1 B | RW | 读返回当前节点号。写：仅在未配置（node=0xFE）时接受，DATA 必须为 **5 B：`node(1) + UID32_LE(4)`**；非本机 UID32 → **静默丢弃不回 NRC**；UID 匹配但 node 非 1..3 → NRC 0x04；接受后 transition INIT→CONFIG。详见 §6.2 ④ |
| 0x0010 | DevState | u8，1 B | RO | 状态机编码：0 INIT / 1 CONFIG / 2 READY / 3 ACTIVE / 4 FAULT / 5 UPDATE（见 §7.1） |
| 0x0011 | ErrorCode | u16，2 B LE | RO | 当前设备错误码（§8.2） |
| 0x0013 | BusErrCnt | u16×2，4 B | RO | 可选；TEC/REC 镜像 |
| 0x0014 | BoardTemp | i16，2 B LE | RO | 可选；0.1 ℃ |
| 0x0015 | MeasCurrent | u16，2 B LE | RO | 可选；24 V 支路实测电流 mA |
| ★0x1000 | Enable | u8，1 B | RW | `1`=使能（允许 CONFIG/READY→READY）；`0`=禁能（允许 CONFIG/READY→CONFIG，ACTIVE 时 NRC 0x05）；其它值 NRC 0x04。见 §6.2 ⑧ |
| ★0x2001 | TargetPos | i32，4 B LE | RW | 单位 µm，范围 **0..40000**；仅 READY/ACTIVE 可写；只存 RAM（掉电不保存）；写长度≠4 → NRC 0x06；越界 → NRC 0x04；仅抽拉 0x0201 设备接受 |
| ★0x2002 | TargetTemp | i32，4 B LE | RW | 单位 0.001 ℃，范围 **20000..90000**（20.000..90.000 ℃）；仅 READY/ACTIVE 可写；只存 RAM；长度≠4 → NRC 0x06；越界 → NRC 0x04；仅测温 0x0101 设备接受 |
| ★0x2003 | ReqPower | u8，1 B | RW | 单位 %，范围 **0..100**；仅聚焦头 0x0301 接受；写 1 B；超 100 → NRC 0x04 |
| 0x2005 | PeakWindow | u8，1 B | RW | 保留/可选：主机裁决峰值窗口，外设只回肯定 ACK（可不改内部状态） |
| 0x3000–0x6FFF | 标定/日志/OTA | — | 按需 | 见设计稿 §7.1/§9；当前主机通信未使用 |
| 0x7000–0x7FFF | 厂商自定义 | — | — | 新功能先用该段，稳定后提规范；未定义对象回 NRC 0x02 |

> 写 u32/i32 参数（`0x2001/0x2002`）时，应用载荷 `4 头 + 4 数据 = 8 B > 7 B`，**必然走 FF+FC+CF 两帧**（如 `02 20 02 00 20 4E 00 00`，见 §13）；这是正常路径，不要为了塞进单帧而砍字段宽度。

---

## 4. 设备类 Profile、SAFE 帧与心跳/时基

### 4.1 设备类与能力位

| ClassCode | 名称 | 默认周期 | 能力位（`Capability` u32 LE） | 超时特性 |
|---|---|---|---|---|
| 0x0101 | 光纤测温手柄 | 100 ms（SetRate 100） | b0 `TEMP_MEASURE` 0x0001 + b1 `TEMP_CLOSED_LOOP` 0x0002 → 典型 `0x00000003` | 300 ms 黄警 / 600 ms 锁存；有 5 帧清警规则 |
| 0x0201 | 光纤抽拉机构 | 5 ms（200 Hz） | b2 `PULLER_AXIS` 0x0004 + b3 `PULLER_POS_FB` 0x0008 → 典型 `0x0000000C` | 50 ms 锁存（需操作者确认） |
| 0x0301 | 理疗聚焦头 | 10 ms（100 Hz 保底，事件立即发） | b4 `HANDLE_INPUT` 0x0010 + b5 `FOCUS_AIM` 0x0020 → 典型 `0x00000030` | 50 ms 超时，不锁存（自动恢复） |
| 其它 | 未知类 | 设备自定（默认 5 ms） | 按自述 | 60 ms 兜底超时，不锁存、不产生 E75/E74 |

能力位 b0..b5 固定不可挪动；b6–b31 保留（写 0）。

### 4.2 SAFE 帧（TYPE=0x01，T1 定稿）

**帧格式**：`PRI=1, TYPE=0x01, DST=0xFF（广播）, SRC=节点号, SUB=0`；DLC=2..8；数据场：

```
[ body 0..(N-3) ] [ alive:u8 ] [ crc8:u8 ]      N = DLC，body 长度 B = N-2 ≤ 6
alive  = 低 4 位递增计数器 0..15（高 4 位 MUST 为 0）
crc8   = CRC8( body || alive )，不含 CAN ID，SAE J1850: poly=0x1D, init=0xFF, xorout=0xFF
```

CRC8 计算（参考算法，已验证）：
```
crc = 0xFF
for b in data: crc = table[crc ^ b]   // 右移? 不：按位 MSB 优先，poly=0x1D，逐字节查表/移位
return crc ^ 0xFF
```
（等价 Python：`tools/can_twin/canproto/crc.py::crc8`；测试向量见 §13.1：`88 90 00 00 00 00 01 → D0`。）

**各 Profile 的 body 布局**：

| Class | body 长 | body 字段（LE） | 总 DLC |
|---|---|---|---|
| 0x0101 测温 | 6 B（MUST 发满 6 B；主机兼容 ≥5 B） | `temp_mC i32`：温度×1000（0.001 ℃，37.000 ℃=`37000`=`88 90 00 00`） / `quality u8`（0=有效，1=降级，2=无效） / `rsv u8=0` | 8 |
| 0x0201 抽拉 | 6 B | `pos_um i32`（µm，有符号） / `speed_um_s i16`（µm/s，有符号，限幅在 ±32767） | 8 |
| 0x0301 聚焦 | 3 B（主机兼容 ≥2 B） | `key_bits u8`（按键位图，bit0=键1…） / `req_power u8`（0..100 %） / `rsv u8=0` | 5 |
| 未知类 | 0..6 B 自定义（建议 1 B 占位 0x00） | 主机不解析 | ≤8 |

> 保留字节 MUST 填 0；接收端忽略。诊断/质量**不塞入 SAFE**（温度 quality 例外仅测温保留），故障/状态走心跳 `err` 与 EVENT。

**alive 连续规则**：主机只有收到一帧合法 SAFE 后才开始校验 alive；后续每帧 `(alive_new - alive_old) & 0x0F` 必须为 `1` 或 `2`（允许漏 1 帧）。若为 0 或 ≥3，该帧计 `safe_bad++`，置 `safe_ok=0, safe_good=0`。因此外设每个新发 SAFE 帧 alive 必须+1 模 16 循环（即使中间有帧未发/丢，也不能跳超过 2）。

**CRITICAL 规则**：`body+alive+crc` 一帧只要 CRC 错、alive 非法、高 4 位非 0、长度 <2，主机即记坏帧并清 `safe_good` 且置 `safe_ok=0`（恢复规则见 §4.5）。

### 4.3 SAFE 周期、时隙与发送时机

- 设备在 **Enable 成功之后**才开始发心跳和 SAFE；Enable 前 MUST NOT 发（心跳/SAFE 在初始态/配置态静默）。
- 首个心跳：`t_enable_ack + 100 ms + (node-1)×13 ms`；此后每 100 ms 一帧。首个 SAFE：`t_enable_ack + rate_ms`；此后每 `rate_ms` 一帧（绝对排程，避免周期漂移）。
- 相位推荐：若主机已发 SYNC，周期帧相对每次 SYNC 的偏移 `0.6 ms + (node-1)×1.2 ms` 发射（3 台时落位 0.6/1.8/3.0 ms；SYNC 自身约 0–0.27 ms），避免 3 台同刻抢总线。主机只用超时判活，不强制要求相位；但为一致性测试通过，建议实现时隙相位。
- 测温 100 ms、抽拉 5 ms、聚焦 10 ms；未知类用设备默认（设 5 ms），主机超时兜底 60 ms。
- 聚焦头按键变化：除了下一个周期 SAFE 外，**MUST 立即发 EVENT KEY（PRI=0）**；可在事件同时立即补发一帧 PRI=0 的 SAFE（现有假外设曾如此），主机不得因此误判 alive（主机允许 step=1/2；如补发，alive 仍需按正常递增，不得重复使用 alive）。

### 4.4 心跳（NMT，T4）与 SYNC（T6）

**心跳帧**：`PRI=2, TYPE=0x00, DST=0xFF, SRC=node, SUB=0, DLC=4`；载荷：

```
[0] DevState(u8)  0=INIT 1=CONFIG 2=READY 3=ACTIVE 4=FAULT 5=UPDATE
[1] ErrLo(u8)     ErrCode u16 低字节
[2] ErrHi(u8)     ErrCode u16 高字节
[3] alive(u8)     低 4 位与 SAFE alive 复用同一计数器；高 4 位 MUST 为 0
```

- 心跳**不带 CRC8**；存活判定靠主机 300 ms 超时（收到该节点任何有效帧——心跳/SAFE/SVC 应答——都会刷新 `last_seen`）。
- 心跳周期 100 ms；按节点错开 `(node-1)×13 ms`（实测避免与 SYNC/SAFE 在 100 ms 整点叠帧）。
- 心跳在设备处于所有状态（READY/ACTIVE/FAULT…）且已使能后都持续发送；Enable 后首次心跳起跳时间见 §4.3。设备掉线/重新枚举/禁能时停发。

**SYNC 帧**：`PRI=1, TYPE=0x07, DST=0xFF, SRC=0x00, SUB=0, DLC=1`；载荷 `[seq(u8)]` 0..255 循环递增；主机每 **5 ms** 广播一次（仅当至少一台在线外设时发送）。无 CRC。设备只用于相位参考，不回复。

### 4.5 超时矩阵、告警/锁存与恢复语义（主机行为；节点据此设计）

| 对象 | 周期 | 告警门限 | 失效/锁存门限 | 主机动作 | 自动恢复？ |
|---|---|---|---|---|---|
| 测温 0x0101 SAFE | 100 ms | **300 ms**（3 帧）置 `safe_warn=1`，清 `safe_good=0` | **600 ms** 置 `safe_ok=0, safe_latch=1` | E75（原始条件：`safe_ok==0` **或** `safe_warn!=0`；经 600 ms 去抖）；锁存后拦 READY；READY 中退出并停光 | 否。`safe_warn` 仅连续 **5 帧**有效 SAFE 清（坏帧清计数）；`safe_latch` 只由操作者确认（`can_dev scan` 重枚举/重新使能）清；锁存期有效帧仅刷新显示值，`safe_ok` 保持 0 |
| 抽拉 0x0201 SAFE | 5 ms | 无黄警 | **50 ms** 置 `safe_ok=0` → 触发锁存 `safe_latch=1` | E74；停止抽拉并保持位置；READY 中退出并停光 | 否，必须操作者确认（重枚举/重新使能） |
| 聚焦 0x0301 SAFE | 10 ms | 无 | **50 ms** `safe_ok=0` | 忽略该头请求（功率保持）；不报 E75/E74 | 是：下一帧有效 SAFE 恢复 `safe_ok=1` |
| 未知类 SAFE | 5 ms 建议 | 无 | **60 ms** `safe_ok=0` | 该路无效 | 是 |
| 任意设备心跳 | 100 ms | — | **300 ms** 未收到该节点任何有效帧 → `state=offline` | E70（最高优先级）；离线设备使能状态标记为中断；热插心跳恢复 `online`（若仍 enabled）后仍需操作者重新 `scan` 或按流程恢复 | 热插自动回 online，但锁存/报警清除按报警去抖与操作者流程 |
| 总线 Bus-Off | — | 立即 | — | 主机记录+HMI E77（设计）；外设本地停机 | 控制器自动恢复（AutoBusOff） |

**报警原始码与优先级（主机 `sPlcCanDevMgrAlarm()`）**：`E70 离线` > `E75 测温无效` > `E74 抽拉故障` > `E71 不兼容(INCOMPAT/DESC_BAD)` > `E78 能力缺失(requireMask!=0 且在线能力不满足)` > `E73 功耗/使能失败(POWER/NO_ENABLE)`。每次原始码变化重置去抖计时；同一原始码连续稳定 **600 ms** 才对外发布（`ALARM_HOLD_MS=600`）。报警清除同样经 600 ms 稳定（原始码变为 0 后 600 ms 才清除）。

**关键判定细节**：

- E75 的原始条件只针对**已使能、在线**的 0x0101 设备：`safe_ok==0 || safe_warn!=0`。故温度在 300 ms 断流后进入黄警，到 600 ms 去抖已满但尚未到 600 ms 锁存时即可报 E75；随后转锁存仍保持 E75、不会自动清。
- 设备使能后首次 SAFE 尚未到达前由主机给初始宽限（`safe_tick=now`）与扫描结束时基重置；外设在 Enable 应答后按 §4.3 时间发出首帧即可。
- `quality!=0` 目前在主机仅显示于设备页（`qN`），**尚未**作为独立禁止出光判据；节点在测温传感器失效时应进入 FAULT、停发 SAFE（使主机走 300/600 ms 超时→E75）并同时发 EVENT FAULT，禁止仅把 quality 置 2 而继续正常发有效 SAFE（避免主机误判）。
- 锁存恢复只能通过**操作者确认**：主机 `can_dev scan` 重新枚举/重新使能会重建设备表（清 `safe_latch/safe_ok/safe_warn`）；软件不得提供定时自动解锁；报警消失也不得自动恢复出光。

---

## 5. 描述符 TLV（自描述）

### 5.1 编码与主机限制

- 每个 entry：`TAG(1) + LEN(1) + VALUE(LEN)`；`LEN` 0..255；整份描述符总长 **1..256 B（主机现行上限）**，设计稿上限 1024 B 但主机 `SPLC_CANDEV_DESC_MAX=256`，超过判读不出（DESC_BAD/E71）。
- **未知 TAG MUST 被忽略且不报错**；解析越界/截断 → 整份描述符损坏（主机标记 `DESC_BAD`）。
- 主机要求必须存在 `0x05`（Class+ProfileVer），且其值参与和 ReportUID/对象字典交叉校验。

### 5.2 TAG 表

| TAG | 名称 | 长度 | 格式/说明 | 主机枚举是否使用 |
|---|---|---|---|---|
| 0x01 | VendorID | 变长（建议 2 或 4 B） | 厂商码；示例假外设 4 B LE `D0 D0 00 00`，仿真器 2 B LE | 忽略 |
| 0x02 | Model | 变长 | ASCII 型号 | 忽略 |
| 0x03 | DisplayName | 变长 | UTF-8 显示名（可中文） | 忽略 |
| 0x04 | HwRev/FwRev | 变长 | HwRev u16 LE + FwRev 4 B | 忽略 |
| **0x05** | **Class+Profile** | **≥4 B** | `ClassCode(u16 LE) + ProfileVer(u16 LE)`；ProfileVer 高字节=主版本、低字节=次版本（例：0x0100 → `00 01`） | **必须**；主机取 `v[0..1]`=Class、`v[3]`=Profile 主版本 |
| **0x06** | **Capability** | **≥4 B** | u32 LE 能力位，必须等于对象 0x0008 | **必须**（与 0x0008 交叉校验） |
| 0x10 | PdataLayout | 变长（建议 2 B） | `body_len(u8) + safe_flag(u8)` | 忽略 |
| 0x11 | SampleRate | 2 B | 建议上报周期 **ms**（u16 LE；100=10 Hz、5=200 Hz、10=100 Hz） | 忽略（仅自描述） |
| 0x12 | ParamList | 变长 | 参数对象索引清单（u16 LE 数组） | 忽略 |
| 0x20 | SafetyDecl | 变长 | 安全声明（安全字段/超时/安全态） | 忽略 |
| 0x21 | RequiredSvc | 变长 | 需要主机提供的服务码清单（u8 数组，例 `01 02 07`） | 忽略 |
| **0x30** | **PowerProfile** | **8 B** | 见 §5.3 | **必须**（功耗配额；缺失时无法裁决 → 放行但 `power_known=0`） |
| 0x40 | CalibInfo | 变长 | 标定版本/标志等 | 忽略 |

### 5.3 必须 TAG 的精确字节

- **0x05 Class+Profile**：`TAG=05, LEN=04, ClassLo, ClassHi, ProfLo, ProfHi`  
  例：测温 0x0101、ProfileVer 1.0（0x0100）→ `05 04 01 01 00 01`。
- **0x06 Capability**：`TAG=06, LEN=04, cap0..cap3(u32 LE)`  
  例：测温能力 `0x00000003` → `06 04 03 00 00 00`。
- **0x30 PowerProfile**（8 B）：`steady_ma(u16 LE) | peak_ma(u16 LE) | peak_ms(u16 LE) | inrush(u8, 低6位=A×10) | src(u8, bit7-6)`  
  `src`：`00`=总线 24 V，`01`=自带电源，`10`=混合，`11` 保留。  
  主机配额规则：`power_known==0` 放行；`src==01(自带)` 放行且不占总线配额；其余（总线/混合）必须满足 **`已使能总线/混合设备 steady 之和 + 本机 peak ≤ 1200 mA`**（只拒超限那一台，状态 `POWER` → E73）。  
  例：测温 80 mA 稳态 / 150 mA 峰值 / 0 ms / 冲击 3.0 A（30→`1E`）/ 总线取电 → `30 08 50 00 96 00 00 00 1E 00`。

### 5.4 描述符示例（测温节点，共 22 B，一次 ReadDesc chunk 可读完）

```
05 04 01 01 00 01       // Class=0x0101, ProfileVer=0x0100(主1次0)
06 04 03 00 00 00       // Capability=0x00000003 (TEMP_MEASURE|TEMP_CLOSED_LOOP)
30 08 50 00 96 00 00 00 1E 00  // 80mA / 150mA / 0ms / 30(3.0A×10) / src=00 总线
```
（可选再加 0x01/0x02/0x03/0x11/0x20/0x21 等，主机忽略未知/非校验 TAG；总长必须 ≤256。）

### 5.5 ReadDesc 分块（T3 定稿，小端）

- 请求（SVC 0x04，应用载荷）：`04 00 00 00 | offset_lo offset_hi len_lo len_hi`（8 B → ISO-TP FF+CF）。
- 肯定应答（应用载荷）：`84 | total_lo total_hi | chunk...`，其中 `total` 为描述符总字节数，`chunk` 最多 `len` 且不超过剩余字节；应用总长 = 3+len(chunk) ≤51 B。
- 否定：`[84, NRC]`（2 B）。
- 主机流程：`offset=0,len=48` 发首块 → 取 `total`（0 或 >256 → 失败）→ 复制 chunk → `offset+=len(chunk)` → 若 offset<total 继续请求剩余 → 任一块超时/否定/总长不一致/chunk=0 → 本次 ReadDesc 失败，整轮最多 3 次；3 次失败标记 DESC_BAD。

---

## 6. 枚举九步时序（字节级）

### 6.1 总览

```
主机                                          外设（未配置 SRC=DST=0xFE）
 ① （可选 NMT 复位：当前主机不发送）
 ② 广播 DESC ReportUID：ID=0x10BFE000 数据 01 01
                                              → 等待 delay=(1+(CRC8(UID32_LE)&7))×2 ms（2..16 ms）
    ◀── ID=0x10BFFFC0 数据 07 UID32(4 LE) Class(2 LE) ProfileMajor(1)  （单帧 7 B）
 ③ 主机收集 20 ms 窗口内 UID 应答（最多 3 台，去重按 UID32）
 ④ 逐台分配节点：SVC Write 0x000A，DST=0xFE，DATA=node(1)+UID32(4 LE)（ISO-TP 9 B）
    ◀── FC/应答 SRC=0xFE；仅 UID32 匹配的设备接受，其余静默
 ⑤ 分块 ReadDesc（DST=node，SVC 0x04，offset/len u16 LE，块长 48）→ TLV 描述符
 ⑥ 主机校验：描述符 0x05/0x06 vs ReportUID；对象 0x0001/0x0006/0x0007/0x0008 复核；功耗配额
 ⑦ SetRate（SVC 0x06：测温100/抽拉5/聚焦10 ms）
 ⑧ Enable（Write 0x1000=1）→ 设备回 ACK 后起心跳+SAFE
 ⑨ 周期在线：心跳 100 ms + SAFE（SetRate 周期）+ SYNC 5 ms
```

### 6.2 各步字节级定义

**① NMT 复位（可选）**：当前主机不做；若未来实现，仅预留，不得依赖。

**② 广播 ReportUID 请求**：
- ID：`PRI=4, TYPE=0x05(DESC), DST=0xFF, SRC=0x00, SUB=0` = **`0x10BFE000`**。
- 数据（DLC=2）：**`01 01`**。解释：`0x01`=ISO-TP SF PCI（L=1）；应用字节 `0x01`=DESC 子码 ReportUID。
- 所有节点（**无论是否已配置**）收到该广播：MUST 立即复位——节点号清为 `0xFE`，停心跳/SAFE/输出，清 TP 会话，`enabled=0`，状态回 INIT/未配置；然后按槽位延时发送应答。原因：主机重新枚举时分配请求 DST=0xFE，已配置设备若不退号会收不到（2026-12-26 真机坑）。
- 应答：ID=`PRI=4, TYPE=0x05, DST=0xFF, SRC=0xFE, SUB=0` = **`0x10BFFFC0`**；数据（DLC=8）：`07 | UID32_LE(4) | ClassCode_LE(2) | ProfileMajor(1)`。**必须单帧**（PCI=0x07，长度 7）；不得多帧（多台同在 0xFE 会互相污染 FC/CF）。完整 64 位 UID 在 ⑥ 读 `0x0001` 复核。
- 延时：`slot = CRC8(UID32_LE_4bytes) & 0x07`；`delay_ms = (1 + slot) × 2`（2,4,…,16 ms）；主机窗口 **20 ms**（窗口本身，不加余量）。例：UID32=0x11110001 → LE `01 00 11 11` → slot=4 → delay=10 ms。
- 同一 slot 多台同时应答可能撞帧；主机收不到者本轮落选（保留原在线状态当 0 台应答；不自动重试），设备无需退避，下次 ReportUID 再应答。

**③ 收集**：主机发送 ReportUID 后连续忙读 20 ms，只接受 `TYPE=DESC, SRC=0xFE, DLC=8, data[0]&0xF0==0, data[0]&0x0F==7` 的帧；按 `data[1..4]`（UID32 LE）去重，最多取 3 台。若 0 台应答：**保留扫描前设备表并返回 0**，不把已在线总线清空。

**④ 分配节点（SVC Write 0x000A）**：
- 主机 ID：`PRI=4, TYPE=0x04, DST=0xFE, SRC=0x00, SUB=0` = **`0x109FC000`**。
- 应用载荷（共 9 B，ISO-TP 分段）：
```
02 00 0A 00 | node | UID32 4 B（LE）
```
  其中 `02`=Write，`00 0A`=Index 0x000A（大端），`00`=SUB，`node`=分配节点（1..3），后 4 B=该候选 UID32（小端）。
- 线上帧（以 UID32=0x11110001、分配 node=0x01 为例）：
```
主机 FF : ID 0x109FC000, DLC 8 : 10 09 02 00 0A 00 01 01
设备 FC : ID 0x10801FC0, DLC 3 : 30 08 00          (SRC=0xFE, DST=0x00)
主机 CF : ID 0x109FC000, DLC 4 : 21 00 11 11
设备应答: ID 0x10801FC0, DLC 2 : 01 82              (SRC=0xFE, 正应答 CUR|0x80)
```
- 设备行为：收到 DST=0xFE 的 SVC Write 0x000A 后，**按 UID32 过滤**：`data[1..4]` 必须等于本机 UID32_LE；不匹配 MUST 静默退出（不回任何帧、不改状态）；匹配则校验 node∈1..3（否则 NRC 0x04）→ 设置节点号 → 状态 INIT→CONFIG → **以旧地址 SRC=0xFE 发肯定应答**（注意：TP 的 FC 也必须在分配生效前/以 SRC=0xFE 发出，否则主机等不到 FC）。此后设备改用新节点号通信。
- 主机超时：`NODE_ASSIGN_MS=40 ms`；超时该候选跳过（不占槽，无自动重试）。

**⑤ ReadDesc**：见 §5.5；设备应答 SRC=node、DST=0x00、TYPE=0x04。
- 例：offset=0,len=48 → 应用 `04 00 00 00 00 00 30 00`（8 B，FF+CF）；设备应答描述符 22 B：应用 `84 16 00 <22 B TLV>` 共 25 B，走 FF（`10 19` + 前 6 B）+ CF（SN=1..3，最后 5 B）。主机随后在 offset=22 时停止（不再请求空块）。

**⑥ 主机交叉校验与功耗裁决**（任一失败→该台状态 `INCOMPAT` 或 `DESC_BAD`，最终 E71；不阻断其它设备）：
1. `prvDescParse` 失败（越界/长度不足/无 TAG 0x05）或读描述符重试 3 次失败 → `DESC_BAD`。
2. 描述符 0x05 的 ClassCode 与 ReportUID ClassCode 不一致；或 ProfileMajor 不一致；或 ClassCode 属于 {0x0101,0x0201,0x0301} 且 ProfileMajor≠1 → `INCOMPAT`。
3. Read `0x0001`：应答应用总长必须 **9 B**（`81`+8 B），`resp[1..4]`（低 32 位 UID LE）必须等于 ReportUID 的 UID32 → 否则 `INCOMPAT`。
4. Read `0x0006`：总长 3 B，值=ClassCode；Read `0x0007`：总长 3 B，`resp[2]`（高字节）==ProfileMajor；Read `0x0008`：总长 5 B，值==描述符 0x06 Capability → 任一不符 `INCOMPAT`。
5. 功耗：按 §5.3 的 0x30 裁决；超 1200 mA → `POWER`（E73，只拒该台，其它台继续）。

**⑦ SetRate**：主机发 SVC 0x06，应用载荷（6 B，SF 可装）：`06 00 00 00 | rate_lo rate_hi`。例 100 ms → 原始 CAN 数据 `06 06 00 00 00 64 00`（首字节 0x06=SF PCI L=6；后 6 B 应用）。设备应回 `01 86`（肯定）或否定（`[0x86,NRC]`，主机忽略）；设备更新周期但**不**立即发 SAFE（尚未 Enable）。

**⑧ Enable**：主机发 SVC Write 0x1000=1，应用 `02 10 00 00 01`（5 B，SF）：原始 CAN 数据 `05 02 10 00 00 01`。设备校验状态 CONFIG/READY → 置 `state=READY`，安排心跳与 SAFE（§4.3），回肯定 `01 82`（或 `82` 应用；注意应用是 1 B `82`）。若已在 READY 回肯定；若 ACTIVE/FAULT/UPDATE 等不允许 → NRC 0x05。主机超时 `ENABLE_TIMEOUT_MS=60 ms`；失败标 `NO_ENABLE`（E73）。

**⑨ 进入周期**：主机将该台置 enabled/online，开始收心跳+SAFE；主机每 5 ms 发 SYNC（只要 online>0），并按 §4.5 判超时。

### 6.3 失败处理与时间预算

| 阶段 | 超时/重试 | 失败结果 |
|---|---|---|
| ReportUID 等待 | 窗口 20 ms | 0 台 → 保留原表；已收候选继续后续步骤 |
| 分配节点 | 40 ms，单次 | 跳过该候选，不占槽 |
| ReadDesc | 每块 100 ms，最多共 3 次 | `DESC_BAD` → E71 |
| Read 对象复核 | 每次 50 ms | `INCOMPAT` → E71 |
| SetRate | 50 ms，否定/超时忽略 | 沿用设备默认周期 |
| Enable | 60 ms | `NO_ENABLE` → E73 |
| 心跳 | 300 ms | offline → E70 |
| 整轮 3 台满配枚举 | 实测 **151–162 ms** | 上电 1 s 内可用 |

---

## 7. 设备状态机与行为规则

### 7.1 状态编码

| 编码 | 状态 | 含义 |
|---|---|---|
| 0 | INIT | 上电/重新枚举复位后的未配置态：节点=0xFE，无心跳/SAFE，无输出 |
| 1 | CONFIG | 已分配节点、尚未使能；可应答 SVC/ReadDesc；无心跳/SAFE，无输出 |
| 2 | READY | 已使能：按 SetRate 周期发 SAFE + 100 ms 心跳；接受运行参数；可在收到事件/治疗命令后进入 ACTIVE |
| 3 | ACTIVE | 正在执行治疗动作/输出；Enable=0 必须拒绝（NRC 0x05）；治疗中故障→FAULT |
| 4 | FAULT | 故障：立即停物理输出、停 SAFE；心跳继续上报 state=4 + err；立即发 EVENT FAULT 并等 AckEvent |
| 5 | UPDATE | Bootloader/OTA 模式：禁止一切物理输出，停 SAFE/心跳（OTA 流程见设计稿 §9） |

### 7.2 迁移表

| 当前 | 触发 | 条件/动作 | 下一状态 |
|---|---|---|---|
| INIT | 收到匹配 UID32 的 Write 0x000A | 设置节点号，应答 SRC=0xFE | CONFIG |
| INIT/CONFIG/READY/ACTIVE/FAULT | 收到广播 ReportUID（DESC DST=0xFF 数据 `01 01`） | 复位 node=0xFE、停输出/心跳/SAFE、清 TP、enabled=0；按 slot 延时回 UID 应答 | INIT |
| CONFIG | Write 0x1000=1 | 置 enabled，起心跳/SAFE 排程，回 `82` | READY |
| READY | Write 0x1000=0 | 停 SAFE/心跳、停输出，回 `82` | CONFIG |
| READY | EnterBoot(0x08) | 停输出/SAFE/心跳，回 `88` | UPDATE |
| READY | 本地进入治疗/执行动作（主机指令或本地触发） | 开始受控输出 | ACTIVE |
| ACTIVE | 治疗结束/主机停止（正常） | 停止输出，保持使能/周期上报 | READY |
| READY/ACTIVE | 本地故障（超温/堵转/传感器无效/自检失败等） | **立即停物理输出、停 SAFE**；置 ErrCode；发 EVENT FAULT(EvtSeq)；心跳继续 | FAULT |
| FAULT | 收到匹配 EvtSeq 的 AckEvent(0x05) | 清对应事件与 ErrCode?（保留诊断快照可另存），回 `85`；输出保持关闭 | CONFIG |
| FAULT | Write 0x1000=1 | NRC 0x05（必须先 AckEvent 清除；或按 §4.5 主机重新 scan 走重新枚举） | FAULT |
| 任意 | 掉电/复位 | 上电回 INIT，node=0xFE | INIT |

> FAULT 恢复口径与主机一致：**不自动恢复输出**；主机操作者确认（重新 scan 重枚举）或 AckEvent 后再重新 Enable 才可重新进入 READY。

### 7.3 节点强制规则（MUST）

1. 上电/收到广播 ReportUID 后 `node=0xFE`，**不主动发心跳/SAFE**，直到被分配节点且 Enable=1。
2. ReportUID 应答必须单帧 7 B（+PCI=8 B DLC），延时公式见 §6.2 ②；不得在 DST!=0xFF/SRC!=0xFE 的帧里发。
3. 接收过滤：未配置节点只处理 `DST==0xFE` 或 `DST==0xFF` 的帧；已配置节点处理 `DST==本节点` 或 `DST==0xFF` 的帧；其它 DST 静默丢弃。注意广播 ReportUID 例外：所有节点都要处理（DST=0xFF）。
4. SVC 应答必须原路返回：`TYPE=0x04, SRC=请求的 DST（分配阶段 0xFE）, DST=0x00`；不得回广播应答（除 ReportUID）。
5. Write 0x000A 不匹配 UID32 → **静默丢弃**，不得回 NRC/ACK。
6. 任何物理输出只能在 READY/ACTIVE 状态存在；进入 INIT/CONFIG/FAULT/UPDATE 或收到 Enable=0/ReportUID 时必须立即关闭输出（含激光/加热/电机等，具体安全动作由外设硬件定义）。
7. SAFE 帧严格按 §4.2 布局/CRC/alive；每帧 alive+1 (mod16)；不合法帧宁可不发/重传完整帧，不得随意复用/跳 alive。
8. SetRate 后周期生效；测温 100 ms、抽拉 5 ms、聚焦 10 ms 为默认/主机请求值；设备不得自行发送比请求更慢的周期（否则主机超时误报）。
9. Enable 后必须先发首帧心跳（100 ms+偏移）与首帧 SAFE（rate ms）；心跳 100 ms 周期不可停（FAULT 也继续）；SAFE 在 FAULT 停发。
10. FAULT/事件帧按 §8 重发等待 ACK；重发 3 次无 ACK 仍保持 FAULT 与输出关闭（不得自动恢复）。
11. 应答 SVC 必须在主机超时预算内完成；长操作不得阻塞对端 FC/CF 超过 100 ms（必要时先回 FC.WAIT）。
12. 不得修改/篡改主机分配的节点号；如 NVM 保存节点号，仅作掉电后快挂提示（重新枚举仍以 ReportUID 复位为准）。

---

## 8. EVENT 帧与 AckEvent（T7，2026-12-28 冻结）

> 说明：本节字节布局为**协议冻结版**；当前 G5 主机固件尚未实现 EVENT 接收/确认路径（§4.1.11 ⑤ 的 ≤5 ms 真机实测方案待此落地后执行）；外设节点与主机事件软件按本节实现可互操作。

### 8.1 EVENT 帧（TYPE=0x03）

- ID：`PRI=0, TYPE=0x03, DST=0x00, SRC=node, SUB=0`（例 1 号节点：`0x00600020`）。
- DLC=8，载荷：

| 字节 | 字段 | 说明 |
|---|---|---|
| 0 | `EvtCode` u8 | 事件码（§8.2） |
| 1 | `EvtSeq` u8 | 事件序号，0..255 循环；每次新事件+1（FAULT 重发保持同号） |
| 2–3 | `Arg` u16 LE | 事件参数（KEY=按键位图；FAULT=错误码；STATE=新状态） |
| 4–5 | `UptimeLo` u16 LE | 设备开机毫秒计时低 16 位（仅诊断，测试可置 0） |
| 6 | `Rsv` u8 | MUST=0 |
| 7 | `CRC8` u8 | SAE J1850 CRC8，覆盖字节 0..6（不含 CAN ID） |

- 发送时机：事件产生即发（不等周期）；事件帧不受 SAFE 时隙限制；同一节点同一时间只允许一个未确认事件（新事件入队等待；FAULT 优先于 KEY）。

### 8.2 EvtCode 与设备错误码

| EvtCode | 名称 | Arg 含义 |
|---|---|---|
| 0x01 | KEY | 按键位图 u16（低 8 位对应 SAFE `key_bits`；bit0=键1…） |
| 0x02 | FAULT | 设备错误码 u16（下表） |
| 0x03 | STATE | 新 DevState 编码 u8（0..5） |
| 0x04–0xFF | 保留 | 接收端忽略未知码（仍应 ACK 避免外设重发死循环） |

设备错误码 `ErrCode`（用于心跳 ErrLo/ErrHi、EVENT FAULT Arg、对象 0x0011）：

| 值 | 名称 | 含义 |
|---|---|---|
| 0x0000 | NONE | 无错误 |
| 0x0001 | OVERTEMP | 外设/探头超温 |
| 0x0002 | MOTOR_STALL | 抽拉电机堵转/失步 |
| 0x0003 | SENSOR_INVALID | 传感器无效/断路/超量程 |
| 0x0004 | SELFTEST_FAIL | 上电/周期自检失败 |
| 0x0005 | CALIB_INVALID | 标定 CRC/版本无效 |
| 0x0006 | BUS_OFF | 外设本地 CAN Bus-Off/通信异常 |
| 0x0007 | UNDER_VOLTAGE | 24 V 欠压/掉电 |
| 0x8000–0xFFFF | 厂商自定义 | 仅本厂商工具解释 |

### 8.3 AckEvent (SVC 0x05) 与重发

- 主机收到 EVENT 后 MUST 回 AckEvent：
  - SVC 请求：`CUR=0x05, IDX=0x0000, SUB=0, DATA=[EvtSeq]`；原始单帧 CAN 数据（SF，L=5）例：`05 05 00 00 00 01`（ID 主机→该节点，PRI=4 TYPE=4 DST=node SRC=0x00）。
  - 设备应答：肯定 1 B 应用 `85`，原始单帧数据 `01 85`。
- 设备重发规则：发出 EVENT 后若 200 ms 内未收到匹配 `EvtSeq` 的 AckEvent，重发同一载荷（同 EvtSeq）；最多重发 3 次（含首发共最多 4 次）；仍未 ACK → 保持 FAULT/输出关闭，不再自动重发（可等主机下次轮询/重新枚举恢复）。
- 收到匹配 ACK：清除当前待确认事件；如 state==FAULT 则回 CONFIG（输出仍关闭，需重新 Enable 才可恢复 READY）；可发下一排队事件。
- 主机应在收到 EVENT 后立即（建议同 5 ms 轮询周期内）回 AckEvent；事件端到端 ≤5 ms 指标按设计稿 §4.1.11 ⑤ 用 GPIO 打点/真外设实测（当前未测）。

### 8.4 示例（1 号节点 KEY bit0 按下，EvtSeq=1）

```
EVENT 帧 ID=0x00600020 DLC=8 : 01 01 01 00 34 12 00 79
                               ^  ^  ^^^^^ ^^^^^ ^^ ^^
                         EvtCode Seq Arg=0x0001 Uptime=0x1234 Rsv CRC8=0x79
主机 ACK 请求 ID=0x10802000 DLC=6 : 05 05 00 00 00 01
设备 ACK 应答 ID=0x10800020 DLC=2 : 01 85
```

---

## 9. 主机报警码 E7x、去抖与故障联动

> **2026-12-28 临时屏蔽说明**：当前 G5 固件 `CONFIG_CAN_DEV_ALARM_ENABLE=0`（外设未就绪，不正式发布），本节 E7x 报警的对外发布、READY 拦截、`R_FAULT` 联动与 HMI/蜂鸣动作**全部暂不生效**（`sPlcCanDevMgrAlarm()` 恒返回 NONE、`can_dev list alarm=0`）；枚举/SAFE 超时/锁存等内部状态与 `can_dev safe` 诊断照常。置 1 并完整 Rebuild 后本节行为恢复。

### 9.1 报警判定（主机实现，外设需知结果）

| 码 | 主机主报警文案 | 触发原始条件 | 拦 READY | READY/EMITING 时动作 |
|---|---|---|---|---|
| E70 | `E70: Peripheral offline` | 任一已绑定设备 `state=offline`（心跳/任意帧 300 ms 超时） | 是 | 经 R_FAULT 强制停光、退待机，不自动恢复 |
| E75 | `E75: Peripheral temperature invalid` | 已使能在线测温 0x0101 且 `safe_ok==0`（600 ms 锁存）**或** `safe_warn!=0`（300 ms 黄警） | 是 | 同上；黄警与锁存同码同拦 |
| E74 | `E74: Peripheral puller fault` | 已使能在线抽拉 0x0201 且 `safe_ok==0`（50 ms 超时锁存） | 是 | 同上；停止抽拉保持位置，重扫+回零 |
| E71 | `E71: Peripheral incompatible` | 状态 `INCOMPAT` 或 `DESC_BAD`（类码/版本/UID/能力/描述符错误） | 是 | 同上 |
| E78 | `E78: Peripheral capability missing` | `requireMask!=0` 且在线能力不覆盖 | 只拦该功能（主机报表为 E78 时同样按主码拦 READY） | 同上（主码路径）；缺少能力只拦功能 |
| E73 | `E73: Peripheral power over limit` | 状态 `POWER`（配额超 1200 mA）或 `NO_ENABLE`（Enable 失败） | 是 | 同上 |

### 9.2 去抖与恢复

- 原始码变化即重置计时；同码稳定 **600 ms** 才发布到 HMI/逻辑；报警清除同样 600 ms 稳定。
- 报警主码一次只报一个（优先级 §4.5）。报警消失后不自动恢复出光/不回 READY，必须操作者重新进入。
- 锁存恢复见 §4.5（操作者 `scan`/重新使能）。

### 9.3 `R_FAULT` 统一路径（2026-12-28 裁决）

- 主机 `statusLoop` 将 `sPlcCanDevMgrAlarm() != NONE` 与硬件故障（急停/互锁/超温/湿度/流量/光纤/RFID/无线适配器等）同级并入 `R_FAULT`。
- `dcHmiApp` READY 全阶段（401 装载参数、402 装载完成、403 等触发、404 出光）统一：`R_FAULT==1` → `EDLAR()` 停光 + 停提示音 + DAC0–7/16/17 清零 + 停 2 s 定时器 + 回待机页 + 清按键 + 清报警栏缓存；待机页故障分支（`LD(R_FAULT)`）末尾兜底显示 `canDevAlarmMsg()` 的 E7x 文案，禁触控/报警音按既有故障行为。
- 报警未置 R_FAULT 前（600 ms 去抖期间）待机页也先显示 E7x（但不置 R_FAULT）；一旦置位走统一故障路径；故障消失（重扫恢复）后 R_FAULT 清零、页面保持待机、操作者按 READY 才可重新进入。
- 外设侧无需实现 R_FAULT（主机内部逻辑）；但外设超时/报警行为必须使主机在 §4.5 时序内产生对应 E7x。

---

## 10. 时间参数与性能预算汇总

| 参数 | 规范值 | 说明 |
|---|---|---|
| 位速率 / 位定时 | 500 k / 6,11,2,1 @42 MHz | §1.1 |
| SYNC 周期 | 5 ms（200 Hz） | 主机仅当在线外设>0 发送 |
| 主机管理器轮询（接收/状态机） | 5 ms | 事件延迟指标 ≤5 ms 的结构粒度 |
| 枚举报告窗口 | **20 ms** | 窗口本身；槽位延时 `(1+(CRC8(UID32_LE)&7))×2 ms` = 2..16 ms |
| 节点分配超时 | 40 ms（单次） | 跳过无应答候选 |
| ReadDesc 单块超时/重试 | 100 ms ×最多 3 次 | 失败 → E71 |
| Read/Write/SetRate 超时 | 50 ms | 参数下发同 |
| Enable 超时 | 60 ms | 失败 → E73(NO_ENABLE) |
| 心跳周期 / 偏移 / 超时 | 100 ms / `(node-1)×13 ms` / 300 ms | 热插恢复 online（若 enabled） |
| SAFE 周期（默认/SetRate） | 测温 100 ms；抽拉 5 ms；聚焦 10 ms；未知 5 ms | 测温 10 Hz；抽拉/聚焦 200/100 Hz |
| 测温告警/锁存 | 300 ms / 600 ms | 5 帧清 warn |
| 抽拉超时/锁存 | 50 ms / 锁存 | 仅操作者确认解除 |
| 聚焦/未知超时 | 50 ms / 60 ms | 不锁存，自动恢复 |
| 报警去抖 | 600 ms | 原始码变化重计时 |
| 事件重发 | 200 ms × 最多 3 次重发 | 同 EvtSeq 等 AckEvent |
| 事件端到端指标 | **≤5 ms**（p95/p99/max 需真外设实测） | 假外设 PC 抖动不适用；GPIO 双通道 1000 次统计方案见设计稿 §4.1.11 ⑤ |
| 满配总线负载 | ≈8.8%（测温降频后 3 台） | worst 10.2% @150b；上限指标 ≤30% |
| 满配枚举耗时 | 实测 151–162 ms | 3 台假外设（槽位 10/14/8 ms） |
| ISO-TP 参数 | BS=8，STmin=0 ms，N_Bs/N_Cr=100 ms | 单条应用上限主机 64 B；描述符 ≤256 B |

---

## 11. 外设节点固件实现指南（伪代码）

### 11.1 模块建议

```
can_node.c      CAN 收发/过滤器、帧分派
isotp.c         TP 发送/接收（每对端一个 Rx 会话；SVC 串行一个 Tx）
svc.c           SVC 请求解析、NRC 响应、对象字典
desc.c          描述符常量表（TLV）+ 对象字典只读数据
app_state.c     设备状态机、输出安全联锁、内环控制
sched.c         周期调度（1 ms timer 或定时器中断计数）：SAFE/心跳/SYNC 相位/事件重发
event.c         EVENT 发送、AckEvent 匹配、队列
```

### 11.2 CAN 接收分派伪代码

```
on_can_rx(id, data, dlc):
    pri,type,dst,src,sub = decode_id(id)
    if type == SYNC:
        sync_last_ms = now; return                       # 主机广播时基(仅记录)
    if type == DESC and dst == 0xFF and dlc>=2 and (data[0]&0xF0)==0 and data[1]==0x01:
        # 广播 ReportUID：任何已配置/未配置节点都必须复位
        node = 0xFE; enabled = false; state = INIT; stop_outputs(); stop_safe(); stop_hb()
        tp_reset_all()
        delay = (1 + (crc8(uid32_le) & 7)) * 2           # ms
        schedule(after=delay, send_report_uid_reply)
        return
    # 节点过滤
    if node != 0xFE and dst not in (node, 0xFF): return
    if node == 0xFE and dst not in (0xFE, 0xFF): return
    if type == SVC:
        handle_svc_isotp(src, dst, data, dlc)
    # 其它 host→node 类型(预留/OTA)按需扩展
```

```
send_report_uid_reply():
    payload = bytes([0x07]) + uid32_le + class_le + bytes([profile_major])
    send(id=make_id(4,0x05,0xFF,0xFE,0), data=payload, dlc=8)
```

### 11.3 SVC/TP 处理要点

```
handle_svc_isotp(src, dst, data, dlc):
    if PCI_IS_FC(data): feed_fc(tp_tx, data); return         # 主机回给我们的流控
    msg, fc = feed_tp_rx(peer=src, data)
    if fc: send(id=make_id(4,0x04,0x00,node if node!=0xFE else 0xFE,0), data=fc)
    if msg is None: return
    # 主机请求必须是 [CUR,IDX_HI,IDX_LO,SUB,DATA...]
    cur, idx, sub, wdata = parse_req(msg)
    if cur == 0x02 and idx == 0x000A:                       # 节点分配
        if node != 0xFE: return                             # 仅未配置接受（按规范）
        if len(wdata) < 5: nrc=0x06
        elif wdata[1:5] != uid32_le: return                 # UID 不匹配: 静默
        elif wdata[0] < 1 or wdata[0] > 3: nrc=0x04
        else:
            target_node = wdata[0]
            # 先用旧地址 0xFE 发送应答（若走 TP 需先回 FC）
            send_tp_resp(src=0xFE, dst=0x00, app=[0x82])
            node = target_node; state = CONFIG; return
        send_tp_resp(src=0xFE, dst=0x00, app=[0x82, nrc]); return
    # 其余 SVC 使用当前 node 作为 SRC（node 必须 !=0xFE）
    app = dispatch_svc(cur, idx, sub, wdata)  # 返回响应应用载荷；出错返回 [cur|0x80, nrc]
    send_tp_resp(src=node, dst=0x00, app=app)
```

`send_tp_resp`：按 §2 组 SF/FF+CF；因为请求多为单帧，应答 ReadDesc/Read UID 可能多帧（需等待主机 FC，超时 100 ms）。发送期间不要阻塞 1 ms 调度中断里的发送队列，建议用队列异步发；若同步实现，单块读取时间远小于主机超时即可。

### 11.4 周期调度与事件（1 ms 节拍）

```
tick_1ms():
    now++
    if node == 0xFE or not enabled: return
    if now == t_hb_next:
        t_hb_next += 100
        send_hb(state_code, err_u16, alive)                 # ID=0x081FE000|(node<<5)
    if state in (READY, ACTIVE):
        if now >= t_safe_next:
            t_safe_next += rate_ms
            body = build_safe_body()                        # §4.2 对应 class 布局，rsv=0
            frame = body + bytes([alive]) + bytes([crc8(body+bytes([alive]))])
            alive = (alive + 1) & 0x0F
            send_safe(frame)                                # PRI=1 TYPE=1 DST=0xFF SRC=node
    # SYNC 相位(推荐)：每收到 SYNC 置 next_phase = 0.6+(node-1)*1.2 ms 后发当拍 SAFE
    if pending_event and now >= t_event_retry and retries_left > 0:
        resend_event_same_seq(); retries_left -= 1; t_event_retry = now + 200
```

- `build_safe_body()` 必须按已校准/本地闭环计算真实值（温度 i32 0.001 ℃、位置 i32 µm、速度 i16 µm/s、按键位图 u8、请求功率 u8），不能回显主机目标冒充测量值。
- `t_hb_next` 初值 = `enable_ms + 100 + (node-1)*13`；`t_safe_next` 初值 = `enable_ms + rate_ms`；使用绝对累加以免漂移。
- 进入 FAULT：`state=FAULT; err=...; stop_outputs(); stop_safe();` 发 EVENT FAULT 并停 `t_safe_next`；心跳继续。

### 11.5 常见实现坑（必须避免）

1. 未配置设备发送多帧 UID 应答：三台同为 0xFE 时主机 FC 被所有设备误当自己的 → CF 交错 SN 冲突；**UID 应答必须单帧**。
2. 广播写 0x000A 不带 UID32 过滤/不匹配也回 NRC：会多台同号；**不匹配必须静默**。
3. 重新枚举不复位 node=0xFE：主机随后 DST=0xFE 的节点分配收不到，`scan` 永远 bound=0；**任何状态下收到广播 ReportUID 都必须复位**。
4. 节点分配阶段的 FC/应答用了新 node 当 SRC：主机按 `SRC==请求 DST(0xFE)` 过滤，收不到；**分配阶段 FC/应答 SRC 必须 0xFE**（先应答/发 FC，再切 node）。
5. 使能前/禁能后还发心跳/SAFE；或 Enable 后 >rate 才发首帧导致主机超时误报；**严格按 §4.3 起跳**。
6. SAFE alive 高 4 位非 0或跳变 >2；CRC 覆盖范围含/不含 ID 错；`rsv` 非 0；**按 §4.2 冻结布局**。
7. SetRate 不实现或仍按默认 5 ms 发测温：主机 100 ms 超时判据下，设备发 5 ms 虽不超时但占用带宽（实测 3 台仍可 8.8%）；仍应服从 SetRate 以达标。
8. 把温度/位置环做成主机远程闭环：**内环本地闭环**，主机只发目标（0x2001/0x2002/0x2003）。
9. 参数写不校验范围/状态：主机前置校验越界不会发；设备仍必须独立校验（NRC 0x04/0x05），双份校验。
10. 故障只改心跳 err 不停 SAFE/输出：主机 E75/E74 依赖 SAFE 超时；**FAULT 必须停输出且停 SAFE**（心跳继续 ErrCode 上报），这样即使主机还没实现 EVENT，也能在超时矩阵内安全停机。

---

## 12. 主机通信软件实现指南

### 12.1 模块/数据结构

- `can_bus`：500 k 配置、扩展帧滤波器、RX 中断入 64 帧环形缓冲（只存 `{id,dlc,data,tick}`）、发送邮箱等待≤20 ms、统计 TEC/REC/BusOff。
- `isotp`：TP 发送器（串行一条请求）、接收拼装（按 peer 区分）、FC 处理；单条应用上限 64 B（当前）。
- `dev_mgr`：最多 3 台设备表；每台字段至少：
  `node, uid32(hex bytes LE), class_code, profile_major, state(EMPTY/ONLINE/OFFLINE/INCOMPAT/DESC_BAD/POWER/NO_ENABLE), enabled, capability, steady_ma, peak_ma, power_src, power_known, safe_ok, safe_warn, safe_latch, safe_good, safe_alive, safe_tick, last_seen, hb_count, drop_count, value_i32, value_i16, quality, keys, req_power, desc_len, alarm_raw`.
- 任务：`can_bus` RX 中断；`dev_mgr` 5 ms 周期（收发解析、超时、报警、SYNC 5 ms 发送）；枚举在管理任务内执行（CLI 只发请求并等待结果，禁止在低优先级 CLI 任务内阻塞跑枚举）。

### 12.2 枚举实现（主机伪代码）

```
scan():
    snapshot = devices                       # 0 台应答时恢复
    devices = []
    send_desc_report_uid(dst=0xFF, src=0x00, raw=[0x01,0x01])
    deadline = now + 20ms; cand = []
    while now < deadline:                     # 忙读，不 vTaskDelay(1)！环深只有64，3台SAFE洪水会挤掉UID
        drain_rx(); collect DESC src=0xFE DLC8 data[0]==0x07
        if uid32 not in cand and len(cand)<3: cand.append({uid32, class, major})
    if len(cand)==0: devices = snapshot; return 0
    sort cand: saved_bind.node 优先，其次 uid32 升序
    used=0
    for c in cand:
        node = saved_node(c.uid32) if free else lowest_free(1..3)
        if node==0: continue
        used |= 1<<node
        # ④ Write 0x000A -> dst=0xFE; data=node+uid32 LE; timeout 40ms
        if tp_write(dst=0xFE, idx=0x000A, data=[node]+uid32_le, timeout=40ms) 失败: continue
        d = device(node, uid32=..., class=c.class, major=c.major)
        # ⑤ ReadDesc：最多3次、每块100ms、块长48
        if not read_desc(d): d.state=DESC_BAD; append; continue
        # ⑥ 校验/功耗
        if not validate_desc_and_objects(d): d.state=INCOMPAT; append; continue
        if not power_admit(d):               # self 供电放行；总线/混合 Σ已enabled steady + d.peak<=1200
            d.state=POWER; append; continue
        # ⑦ SetRate（否定/超时忽略）
        rate = {0x0101:100, 0x0201:5, 0x0301:10}.get(d.class,5)
        tp_request(node, 0x06, 0x0000, 0, rate_u16_le, timeout=50ms)   # 忽略结果
        # ⑧ Enable Write 0x1000=1，timeout 60ms
        if not tp_write(node, 0x1000, [1], timeout=60ms):
            d.state=NO_ENABLE; append; continue
        d.enabled=true; d.state=ONLINE; d.safe_tick=now; d.last_seen=now; append
    # 收尾：扫描期间 Poll 不判超时；把 ONLINE 设备的 safe_tick/last_seen 重置为 now
    for d in devices if d.state==ONLINE: d.safe_tick=now; d.last_seen=now
    return bound_count
```

> 注意：主机源码 `sPlcCanDevMgrScan()` 解析与校验的实际顺序/失败标记与上面一致；`bound` 计数包含所有已分配并完成到某状态的槽（含 DESC_BAD/INCOMPAT/POWER/NO_ENABLE），online 才是 ONLINE 数。

### 12.3 周期接收/超时/报警（主机伪代码）

```
on_rx_frame(f):
    dev = dev_by_node(extract_src(f.id)); if not dev: return
    type = extract_type(f.id)
    if type==NMT and dlc>=4:
        dev.last_seen=now; hb_count++
        dev.dev_state=f.data[0]; dev.err = u16le(f.data[1..2]); dev.alive=f.data[3]&0x0F
        if dev.state==OFFLINE and dev.enabled: dev.state=ONLINE
    elif type==SAFE:
        dev.last_seen=now; dev.safe_tick=now; safe_cnt++
        # 校验 dlc>=2, CRC8(data[0..dlc-2])==data[dlc-1], highNibble(alive)==0, 连续性 step∈{1,2}
        # 坏帧：safe_bad++, safe_ok=0, safe_good=0
        # 若 safe_latch: 只解码刷新值，return（safe_ok 保持0）
        # 否则 safe_ok=1；若 safe_warn: safe_good++; >=5 清 warn/good
        # decode body per class (§4.2)
    elif type==SVC: dev.last_seen=now   # 应答也算活

poll_5ms():
    drain_rx(); sync tick (若 online>0 每5ms广播 SYNC seq++)
    for d in devices if enabled:
        age = now - d.safe_tick
        if class==0x0101 and age>300ms: d.safe_warn=1; d.safe_good=0
        elif class!=0x0101: d.safe_warn=0
        if age > timeout_ms(class):     # 测温600 / 抽拉50 / 聚焦50 / 未知60
            d.safe_ok=0
            if class in (0x0101,0x0201):
                d.safe_latch=1; d.safe_good=0       # 只认操作者 scan 重新使能
        if d.state==ONLINE and (now-d.last_seen)>300ms:
            d.state=OFFLINE; d.drop_count++
    alarm_update()   # raw: 优先级 E70>E75>E74>E71>E78>E73；同码稳定600ms才对外发布
    if can_alarm != NONE -> R_FAULT (statusLoop) -> READY 401..404 guard stop laser/return standby
```

### 12.4 诊断/CLI 建议（现有实现参考）

- `can_dev list`：`bound=/online=/safe=/alarm=/need=/sync=avg/max`；`can_dev safe`：每台 `ok= warn= latch= to= alive= cnt= bad= age= val= key=`；`can_dev scan`：`bound= online= safe= took=ms`。
- 主机侧 CLI 打印属低频调试，必须低于 `dev_mgr` 任务优先级（实测 `cliTask` 降到空闲级后连续长打印不再拉长 SYNC）；治疗路径不得依赖 CLI。

---

## 13. 测试向量与一致性验收

### 13.1 已校验的 CAN 帧向量（500 k，29 位扩展帧）

| 场景 | ID | DLC | 数据场（hex） | 说明 |
|---|---|---|---|---|
| 主机 ReportUID 请求 | `0x10BFE000` | 2 | `01 01` | SF L=1 + 子码 0x01 |
| 未配置 UID=0x11110001 应答 | `0x10BFFFC0` | 8 | `07 01 00 11 11 01 01 01` | UID32 LE + Class=0x0101 LE + ProfileMajor=1；延时 `(1+(CRC8(01 00 11 11)&7))*2=10 ms` |
| 主机分配节点 1 FF | `0x109FC000` | 8 | `10 09 02 00 0A 00 01 01` | ISO-TP FF total=9；SVC Write idx 0x000A, node=1, UID 首字节 |
| 未配置节点 FC | `0x10801FC0` | 3 | `30 08 00` | SRC=0xFE, DST=0x00（BS=8, STmin=0） |
| 主机分配节点 1 CF | `0x109FC000` | 4 | `21 00 11 11` | 余下 UID 字节 00 11 11 |
| 节点分配应答 | `0x10801FC0` | 2 | `01 82` | 正应答 `82`（SRC=0xFE） |
| 主机→1 号 Enable | `0x10802000` | 6 | `05 02 10 00 00 01` | SVC Write 0x1000 = 1 |
| 1 号 Enable 应答 | `0x10800020` | 2 | `01 82` | 肯定空数据 |
| 主机→1 号 SetRate 100 ms | `0x10802000` | 7 | `06 06 00 00 00 64 00` | SVC 0x06 + idx0 + sub0 + rate=0x0064 |
| 1 号 SetRate 应答 | `0x10800020` | 2 | `01 86` | 肯定 |
| 1 号 SAFE 测温 37.000 ℃ | `0x043FE020` | 8 | `88 90 00 00 00 00 01 D0` | body 6 B + alive=01 + CRC8=0xD0 |
| 1 号心跳 READY/alive=1 | `0x081FE020` | 4 | `02 00 00 01` | DevState=2, err=0, alive=1 |
| 主机 SYNC seq=0 | `0x04FFE000` | 1 | `00` | 5 ms 周期 |
| 1 号 EVENT KEY Arg=1 seq=1 | `0x00600020` | 8 | `01 01 01 00 34 12 00 79` | T7 冻结布局；CRC8=0x79 |
| 主机→1 AckEvent seq=1 | `0x10802000` | 6 | `05 05 00 00 00 01` | SVC 0x05, idx=0, data=seq |
| 1 号 AckEvent 应答 | `0x10800020` | 2 | `01 85` | 肯定 |
| 主机→1 读 UID 请求 | `0x10802000` | 5 | `04 01 00 01 00` | SF L=4: `01 00 01 00` (Read 0x0001 sub0) |
| 1 号读 UID 应答（8 B UID 示例） | `0x10800020` | 8 | FF `10 09 81 ...` | 应用共 9 B：`81 + UID64 LE(8)` → FF+CF；低 4 字节=UID32 LE |

> 向量用法：外设自测可逐帧比对；主机单测参考 `tools/can_twin/tests/test_canproto.py`。任何 ID 用 `make_id()` 生成，勿手算。SAFE 向量依赖 alive 值，测试前按本表 alive=1/温度/quality/rsv 固定生成。

### 13.2 关键场景用例（主机 + 外设联合验收）

| 编号 | 场景 | 注入/步骤 | 期望 |
|---|---|---|---|
| T-01 | 三台枚举 | ReportUID 广播，UID32 0x11110001/0x22220002/0x33330003 | 20 ms 窗口全收到；逐台分配/描述符/校验/SetRate/Enable；`bound=3 online=3 safe=ok`；耗时 ~150–170 ms |
| T-02 | UID 过滤 | 三台同时 0xFE 收到分配 node=1 的 Write 0x000A（UID=11110001） | 仅 11110001 接受并回 `82`（SRC=0xFE）；其余静默；无多帧 UID 应答冲突 |
| T-03 | 重新枚举 | 三台已在线有 SAFE 洪水时发广播 ReportUID | 三台立即退回 0xFE/停 SAFE/停心跳；重新九步全部 bound=3（防"重新 scan 永远 bound=0"回归） |
| T-04 | 描述符异常 | 设备 TLV 缺少/破坏 0x05，或对象 0x0001 低32≠UID32 | 主机标 `DESC_BAD`/`INCOMPAT`，报警原始码 E71，其他设备不受影响 |
| T-05 | 超功耗 | 3 台均申报总线供电 steady 380/peak 520 mA | 第 3 台 `POWER`，前两台 online；E73；只拒第 3 台 |
| T-06 | 测温黄警 | 测温停 SAFE 后 420 ms 恢复但只补 4 帧再静默（或 300 ms 断流+4 帧） | 300 ms 起 warn=1（ok 仍 1）→ 600 ms 报警去抖满后 E75（此时可未锁存）；补满 5 帧有效 SAFE 才清 warn；之后继续静默到 600 ms 锁存 `latch=1`；不自动清 |
| T-07 | 测温锁存恢复 | 停 SAFE >600 ms 后恢复常态 | `ok=0 latch=1`、E75、值刷新；`scan` 重枚举后 `ok=1 latch=0 alarm=0`；期间不得自动出光 |
| T-08 | 抽拉超时 | 抽拉停 SAFE 80 ms 后恢复 | `ok=0 latch=1`、E74；重扫前不恢复；聚焦同类注入不锁存、自动恢复 |
| T-09 | 心跳丢失 | 杀设备/断链 >300 ms | offline → E70；READY 401–404 经 R_FAULT 停光/回待机；心跳恢复后 online 但仍需操作者确认 |
| T-10 | 事件与 ACK | 1 号聚焦按键按下；主机收 EVENT 立即 AckEvent | EVENT 载荷/CRC 匹配向量；设备收 ACK 停重发；若人为丢 ACK，200 ms 重发同 Seq 最多 3 次；≤5 ms 端到端需真外设+GPIO 实测 |
| T-11 | 故障事件 | 节点超温置 FAULT | 节点立即停输出/停 SAFE/心跳 state=4 err=0x0001；发 EVENT FAULT；主机 300/600 ms 内由 SAFE 超时产生 E75/E74 并在 R_FAULT 路径停光；AckEvent 后节点回 CONFIG 不自动输出 |
| T-12 | 参数下发 | 主机 Write 0x2002=42000（42.000 ℃，FF+CF 两帧） | 设备接受回 `82`；越界 19999/90001 主机前置拦截不发；设备独立写也回 NRC 0x04；非 READY/ACTIVE 写回 0x05 |

### 13.3 一致性验收清单

**外设节点侧（MUST 全过）**

- [ ] 上电/广播 ReportUID 后 node=0xFE，心跳/SAFE 静默；广播 ReportUID 在已配置状态也复位。
- [ ] ReportUID 应答单帧 7 B、SRC=0xFE、DST=0xFF，延时公式 2..16 ms（20 ms 窗口内必达）。
- [ ] Write 0x000A 按 UID32_LE 过滤；不匹配静默；FC/应答 SRC=0xFE；node 范围 1..3。
- [ ] ISO-TP：SF/FF/CF/FC 双向通过；单条应用支持到 64 B；应答在 40/50/60/100 ms 预算内。
- [ ] 描述符 ≤256 B，含 0x05/0x06/0x30；对象 0x0001(8 B)/0x0006(2 B)/0x0007(2 B)/0x0008(4 B) 与 ReportUID/描述符一致。
- [ ] Enable 前无心跳/SAFE；Enable 后首帧心跳在 `100+(node-1)*13 ms`、首帧 SAFE 在 `rate ms`；心跳 100 ms 持续；SetRate 生效（测温 100/抽拉 5/聚焦 10 ms）。
- [ ] SAFE 布局/CRC8/alive 高半字节=0/rsv=0；测温 6 B body、抽拉 6 B body、聚焦 3 B body。
- [ ] FAULT：立即停输出、停 SAFE、心跳继续带 ErrCode；EVENT FAULT 按 200 ms×3 重发；不自动恢复。
- [ ] EVENT KEY/FAULT 布局与 CRC8 向量匹配；AckEvent 幂等。
- [ ] 节点写参数独立校验范围/状态，只存 RAM。

**主机侧（MUST 全过）**

- [ ] 500 k/29 位扩展；接收环≥64；5 ms 轮询不被 CLI 阻塞（`sync max` 在长打印时 <10 ms）。
- [ ] 枚举窗口 20 ms、槽位公式忽略；0 台应答保留原表；已配置设备重新枚举退 0xFE 后可重绑定。
- [ ] 枚举校验/失败状态与报警 E7x 映射正确；`bound/online/safe/alarm` 与 CLI 输出一致。
- [ ] 超时矩阵逐档：测温 300/600、抽拉 50、聚焦 50、未知 60、心跳 300；5 帧清 warn；锁存只由 scan/重使能清。
- [ ] 报警 600 ms 去抖、优先级 E70>E75>E74>E71>E78>E73；`R_FAULT` 聚合含 `sPlcCanDevMgrAlarm()!=NONE`。
- [ ] READY 401–404 遇到 R_FAULT 统一停光/清 DAC/退待机/不自动恢复；待机显示 E7x 且禁触控。
- [ ] EVENT/AckEvent 收发实现（待补）；事件 ≤5 ms 真外设+GPIO 1000 次统计达标（待补）。

---

## 14. 实现边界与未决事项（如实记录）

1. **EVENT/AckEvent（T7）**：字节布局本版定稿；G5 主机固件尚未实现 EVENT 接收/ACK 与事件 ≤5 ms 真机测量（按设计稿 §4.1.11 ⑤ 方案在真外设+示波器/逻辑分析仪下 1000 次统计 p50/p95/p99/max）。PC 假外设 `run_pcan.py` 也尚未发送 EVENT；验证事件需真外设或更新假外设。
2. **ISO-TP 单条上限**：协议设计允许 4095 B，但当前主机实现 `SPLC_CAN_TP_APP_MAX=64`；外设/主机实现暂按 64 B，描述符 ≤256 B；将来放开需同步修改主机缓存与单测。
3. **GetStatus/EnterBoot/BlockRead/Write/Abort**：属预留/OTA 接口；当前主机通信未调用（EnterBoot 待 OTA 实现）；实现 OTA 请依设计稿 §9 的块协议与镜像格式。
4. **描述符 0x11 SampleRate**：主机忽略该 TAG；规范单位为 ms（u16 LE）。`tools/can_twin/sim/device.py`（P0 单元仿真）与 `run_pcan.py` 对该 TAG 的写法存在历史差异，不影响主机枚举；以本规范 ms 为准。
5. **质量位 quality**：主机当前只显示（设备页 `qN`），尚未作为独立禁止出光判据；测温传感器失效时节点必须走 FAULT/停 SAFE 让主机 600 ms 超时 E75，不得仅改 quality 继续发有效 SAFE。
6. **旧 P0 仿真器差异**：`tools/can_twin/sim/device.py` 为早期单测仿真，其 UID 应答槽位/UID 对象构造与真机线级口径不完全一致；**线级兼容参考实现以 `tools/can_twin/run_pcan.py`、`canproto/*` 与主机固件为准**。
7. **物理实屏复验**：DC10600M101 像素级外观、VisualTFT 设备页本体与报警栏实屏显示仍记待办，等外设节点完成后复验（HmiTwin 仿真器联测已通过，见设计稿 §4.1.12）。
8. **CAN 报警临时屏蔽（2026-12-28 所有者裁决）**：G5 板级 `CONFIG_CAN_DEV_ALARM_ENABLE=0` 时，本规范 §9 的 E7x 报警对外发布、拦 READY、置 `R_FAULT` 与 HMI 显示全部屏蔽；外设侧只需保证 §4.5 超时/锁存行为不变，待主机置 1 恢复后即可按本节联动。

---

## 15. 参考实现索引与变更记录

| 文件/符号 | 用途 |
|---|---|
| `MCU_Application/sPlcPort/sPlcCanBus.c/.h` | 主机 CAN 底层、29 位 ID、TP 请求/应答、接收历史环 |
| `MCU_Application/sPlcPort/sPlcCanDevMgr.c/.h` | 主机设备管理器：枚举九步、描述符解析、功耗配额、周期/超时/报警、SAFE 解码 |
| `MCU_Application/MainApp/statusLoop.c` | R_FAULT 聚合（2026-12-28 起含 `sPlcCanDevMgrAlarm()`） |
| `MCU_Application/MainApp/dcHmiApp.c` | READY 401–404 统一 R_FAULT 守卫、待机 E7x 显示/禁触控、`can_dev` 报警到 HMI |
| `tools/can_twin/canproto/{id,isotp,svc,tlv,crc,frame,profiles}.py` | 线级协议常量与纯函数参考（单测黄金模型） |
| `tools/can_twin/run_pcan.py` | PC 假外设（九步/周期/心跳/故障注入 `--gap`）与主机对打 |
| `tools/can_twin/tests/*`、`run_p0.py` | 45 单测 + P0 7 场景 32 断言（协议层回归） |
| `MCU_Application/Doc/CAN外设总线协议设计方案_v0.1.md` | 设计论证、裁决记录、台架实测（v0.1.21） |

| 版本 | 日期 | 说明 |
|---|---|---|
| v1.0 | 2026-12-28 | 首版实施规范：汇总 T1–T6 冻结字段与 2026-12-28 第三/四轮裁决（测温 100 ms、300/600 ms、5 帧清 warn、黄警 E75、锁存只认操作者确认、抽拉 50 ms、聚焦 50 ms 自动恢复、E70–E78 优先级与 600 ms 去抖、枚举窗口 20 ms/槽位 2–16 ms/九步字节例、主机 TP 64 B/描述符 256 B 现状、R_FAULT 统一退 READY）；新增冻结 **T7 EVENT/AckEvent(0x05)** 字节布局；给出双方伪代码、已校验 CAN 帧向量与一致性验收清单。 |