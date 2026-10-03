# GOOSE 仿真功能说明

> 状态：已归档（Qt 5/Widgets 历史设计）；归档日期：2026-10-02。旧 Widgets GOOSE 仿真入口已删除，当前产品不启用 GOOSE。

> 适用版本：PointMatchGuide（Qt5.15 / C++17 / Linux）
> 模块：`PowerCommCore/src/iec61850/gse/`（协议/传输/引擎）+
> `PowerCommCore/src/data/parser/`（公共 SCD/Communication 解析）

## 一、功能目标

在"装置模拟"（B 网口）中仿真 IEC 61850 **GOOSE 发布/订阅**，使远动装置（作为 GOOSE
订阅方）能收到仿真 IED 发出的 GOOSE 变位报文，从而在不停用真实装置、不依赖 MMS 的
场景下验证"装置 → 远动"的 GOOSE 链路。

- 发布（GSE TX）：模型点值变化 → 发出 GOOSE 变位报文（stNum+1），
  从 MinTime 快速重发并逐步退避至 MaxTime 稳态心跳；
- 订阅（GSE RX）：接收网卡上的 GOOSE 帧，校验通道标识与序号后按
  DataSet 引用映射回 61850 点。

> 说明：GOOSE 是二层组播报文（EtherType 0x88B8），不走 TCP/IP 协议栈，需要
> AF_PACKET 原始套接字（Linux 专属，需要 root）。

## 二、架构与数据流

```
┌────────────────────────── PointMatchGuide ─────────────────────────┐
│   Simu61850Controller（编排：启动/停止/状态栏/日志）                  │
│        │ onPointChanged（点表变位）                                  │
│        ▼                                                           │
│   GooseEngine（gooseengine.*）                                     │
│        ├─ GoosePublisher ──┐    ├─ GooseSubscriber ──┐             │
│        │  stNum/sqNum/心跳  │    │  按 DataSet 映射回引用│             │
│        └────────┬─────────┘    └─────────┬──────────┘             │
│                 └────── GooseSocket ─────┘                        │
│                    AF_PACKET 原始套接字（pkexec 提权取 fd）          │
└──────────────────────────────┬─────────────────────────────────────┘
                               │ 二层组播（01-0C-CD-01-xx-xx / VLAN / APPID）
                               ▼
                      远动装置（GOOSE 订阅方）/ 抓包分析
```

模块划分：

| 文件 | 职责 |
|------|------|
| `goosetypes.h` | 纯数据结构（GooseChannel / GoosePdu），不依赖 UI |
| `goosecodec.*` | BER/ASN.1 编解码 + 以太网帧构建/解析（可独立单测） |
| `googlesocket.*` | AF_PACKET 套接字：打开/绑定/组播订阅/收发（pkexec 提权） |
| `gooseroot.*` | root 提权子进程侧：打开原始套接字并 SCM_RIGHTS 传回 fd |
| `goosepublisher.*` | 发布器：数据集值、stNum/sqNum 维护、MinTime→MaxTime 退避重发 |
| `goosesubscriber.*` | 订阅器：解码帧、通道与序号校验、映射回点引用 |
| `goosebuilder.*` | SCD 控制块 + Communication/GSE 合并为发布通道 |
| `gooseengine.*` | 引擎编排：一键启动/停止、收发统计 |

## 三、配置来源（SCD 解析）

GOOSE 仿真配置完全来自 SCD 文件，无需手工填写：

1. **GSEControl**（`<IED>/<LDevice>/<LN0>/<GSEControl>`）：控制块名、datSet、appID、confRev；
2. **DataSet → FCDA**：同一 `<LN0>` 下按 datSet 关联出数据集全部 FCDA，生成与模型一致的
   完整 61850 引用（`IED/LD/LLN0$FC$DO$DA`）；
3. **Communication/GSE**（`<Communication>/<SubNetwork>/<ConnectedAP>/<GSE>`）：组播 MAC、
   APPID、VLAN-ID、VLAN-PRIORITY、MinTime、MaxTime。

合并逻辑（`goosebuilder.cpp`）：

- 以 `IED/LD/CB` 三元组把 GSEControl 与 GSE 通信参数配对；
- 缺少 GSE 通信配置的控制块回退默认组播 MAC `01-0C-CD-01-00-xx` 与默认 APPID `000x`，
  并在事件日志给出提示；
- 通道个数 = SCD 中 GOOSE 控制块个数（每块独立 stNum/sqNum/心跳）。

> 注意：GOOSE 通道与 MMS 共用"装置模拟"所选网卡（B 网口）。

## 四、协议实现要点

### 4.1 APDU 编码（IEC 61850-8-1）

字段顺序与上下文标签与 IEC 61850-8-1 一致：

| 字段 | 标签 | 类型 |
|------|------|------|
| gocbRef | 0x80 | VisibleString |
| timeAllowedToLive | 0x81 | INTEGER |
| datSet | 0x82 | VisibleString |
| goID | 0x83 | VisibleString |
| t | 0x84 | UtcTime（8 字节） |
| stNum | 0x85 | INTEGER |
| sqNum | 0x86 | INTEGER |
| test | 0x87 | BOOLEAN |
| confRev | 0x88 | INTEGER |
| ndsCom | 0x89 | BOOLEAN |
| numDatSetEntries | 0x8A | INTEGER |
| allData | 0xAB | SEQUENCE OF Data |

外层以 `[APPLICATION 1]（0x61）` 包裹。BER 长/短长度、正数 INTEGER 前导零均按规范处理。

### 4.2 以太网帧

```
[目标MAC 6][源MAC 6][可选 VLAN 4][0x88B8 2][APPID 2][长度 2][Reserved 4][APDU]
```

- 长度字段从 APPID 开始计算，包含 APPID、Length 本身、两个保留字段
  和 APDU，因此为 `APDU 长度 + 8`；
- 源 MAC 取自所选网卡（`/sys/class/net/<if>/address`），读取失败时回退本地管理地址
  `02-00-00-00-00-01`，避免全零源地址被交换机丢弃。

### 4.3 时间戳 t 的编码约定

`t` 字段按 IEC 61850 UTC Time 的 8 字节布局编码：4 字节大端秒、
3 字节二进制秒小数、1 字节时间质量。当前时间质量填 0，表示时钟已同步
且未声明精度。

### 4.4 发布行为（GSE TX）

- 数据变化：对应通道 `stNum+1`、`sqNum=0`，立即发送一帧；
- 重发：变位后从 SCD `MinTime`（缺省 4ms）开始，每次将间隔翻倍，
  直至 `MaxTime`（缺省 1000ms）；稳态后按 MaxTime 心跳，每帧 `sqNum+1`；
- 每个通道独立维护 `stNum/sqNum` 与数据集当前值。

### 4.5 订阅行为（GSE RX）

- 套接字加入所有通道的组播 MAC（`PACKET_ADD_MEMBERSHIP`）；
- 设置 `PACKET_IGNORE_OUTGOING`，不回读本机自己发出的帧，避免发布/订阅自环；
- 收到的帧必须同时匹配目标 MAC、APPID、`datSet`、`gocbRef` 和
  `confRev`，且数据集条目数一致；
- 基于 `stNum/sqNum` 拒绝重复帧、乱序帧和旧帧；旧状态 TTL 过期且设备时间
  确实前进时，允许设备重启后序号复位；
- 校验通过后按数据集引用发出 `refReceived`。

## 五、权限与平台

- GOOSE 需要 `CAP_NET_RAW`（root）。非 root 启动时，通过 `pkexec <程序> --goose-open
  <json>` 唤起授权，root 子进程打开 AF_PACKET 原始套接字后经 Unix 域套接字
  `SCM_RIGHTS` 把 fd 传回主程序继续收发。
- Windows 下无 AF_PACKET，`GooseSocket::open` 直接失败并提示"仅 Linux 支持"，不影响
  主程序其它功能。

> 说明：pkexec 授权是阻塞式弹窗，与 61850 特权端口（102）的提权机制一致。若系统中未
> 安装 polkit / pkexec，或授权被取消，GOOSE 将启动失败（事件日志会提示），MMS 等其它
> 功能不受影响。

## 六、使用方法

1. **配置 SCD**：导入带 GOOSE 控制块（GSEControl）与 Communication/GSE 的 SCD 文件；
2. **启用 GOOSE**：通信管理 → 61850 协议对话框勾选"启用 GOOSE"（默认开启，工程级持久化）；
3. **启动仿真**：进入"装置模拟"页，选择 B 网口网卡后点击"启动"；
   - 启动成功：事件日志出现 `GOOSE: 已启动，N 个控制块，网卡 xxx`；
   - 状态栏出现 `GOOSE发:x 收:y` 计数；
4. **验证发布**：在点表里翻转某个遥信点 → 事件日志出现 `GOOSE发布: <gocbRef>`，
   状态栏"发"计数 +1（含后续心跳）；
5. **验证接收**：用另一台主机抓包（如 Wireshark，EtherType 0x88B8）或运行 GOOSE 订阅
   程序观察变位报文；本机已屏蔽自收，需第二台主机/交换机镜像端口观察。

> 提示：未配置 GOOSE 控制块的 SCD，或未启用 GOOSE 时，启动会静默跳过并在事件日志提示。

## 七、状态栏与日志

- 状态栏：`GOOSE发:x 收:y`（仅运行中显示）；
- 事件日志：
  - `GOOSE发布: <gocbRef>` —— 每次变位/首次发送记录（心跳不重复记录）；
  - `GOOSE接收: <gocbRef> stNum=n sqNum=m ...` —— 仅在 stNum 变化（数据变位）时记录，
    周期性心跳不刷屏；接收计数仍累计在状态栏。

## 八、已知限制与简化（当前版本）

| 项 | 说明 |
|----|------|
| 数据集品质/时标 | 变位时仅更新 `stVal` 对应的数据集条目；`q`（品质）、`t`（时标）条目未随点变化写入，发布为默认值 |
| 数据编码类型 | 按 QVariant 值类型区分 BOOLEAN(0x83)、INTEGER(0x85)、Unsigned(0x86) 和 FLOAT(0x87)；尚未根据 SCD CDC 模型校验每个条目的目标类型 |
| 大数据集 | 接收缓冲 2048 字节，数据集过大时帧可能被截断（一般变电站 GOOSE 远小于此） |
| 平台 | GOOSE 仅 Linux 支持 |

## 九、验收清单

- [ ] 带 GSEControl + Communication/GSE 的 SCD 启动后状态栏出现 `GOOSE发` 计数；
- [ ] 翻转遥信点 → 事件日志出现 `GOOSE发布`，计数 +1；
- [ ] 第二台主机 Wireshark（过滤 `eth.type == 0x88b8`）能看到组播帧，目标 MAC/APPID
      与 SCD Communication 配置一致；
- [ ] 未勾选"启用 GOOSE"或无 GOOSE 控制块时，启动不报错、事件日志有跳过提示；
- [ ] 停止/关闭工程后 GOOSE 停止，计数清零，网卡可被其它程序正常使用。
