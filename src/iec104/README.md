# IEC 60870-5-104 模拟主站

## 协议简介

IEC 60870-5-104（简称 IEC 104）是电力系统远动通信标准，基于 TCP/IP 传输 IEC 101 的 ASDU 报文。

### 帧结构

每条 APDU（Application Protocol Data Unit）结构如下：

```
 0     1     2-3       4-5       6+
+-----+-----+---------+---------+---------+
| 0x68|长度  | APCI(4) |  ASDU   |
+-----+-----+---------+---------+---------+
 起始    len=4+ASDU   控制信息   应用数据
```

控制信息的前两位标识帧类型：

| 帧类型 | ctrl1 & 0x03 | 用途 |
|--------|-------------|------|
| **I帧** | `00` | 带序号的**数据帧**，收发 yx/yc/遥控/总召等业务数据 |
| **S帧** | `01` | 仅带接收序号的**确认帧**，用于确认收到的 I 帧 |
| **U帧** | `11` | **控制帧**，用于 STARTDT/STOPDT/测试等连接管理 |

### ASDU 结构

标准 ASDU 头为 **6 字节**（TypeId + VSQ + COT(2) + CA(2)），多字节字段均为**低字节在前**（little-endian）：

```
APDU
│
├── APDU Header (6字节)
│   ├── [0] 0x68
│   ├── [1] APDU长度（= 控制域4 + ASDU）
│   └── [2-5] 控制域(4字节)：发送序号(2) + 接收序号(2)
│
└── ASDU
    │
    ├── [0] Type Identification (TI)
    ├── [1] VSQ
    ├── [2] COT 低
    ├── [3] COT 高
    ├── [4] CA 低（公共地址）
    ├── [5] CA 高
    │
    └── 信息体
        ├── [6] IOA 低
        ├── [7] IOA 中
        ├── [8] IOA 高
        └── [9] SCO / 数据
```

- **TI**：报文类型，如 1=单点遥信、13=短浮点遥测、45=单点遥控、50=短浮点设定、100=总召
- **VSQ**：高 1 位 = SQ（0=单个寻址，1=连续寻址），低 7 位 = 对象个数
- **COT**：2 字节，低字节在前，如 3=自发、6=激活、20=总召唤
- **CA**：公共地址，2 字节，**低字节在前**
- **信息体**：IOA(3，低中高) + 具体值 + QDS(1)

---

## 实现架构

```
┌─────────────────────────────────────────────────────────┐
│  MainWindow (UI)                                        │
│  ├── 点击"总召" → onSimu104GI() → sendGeneralInterrogation │
│  ├── yxDataReceived → onSimu104YXReceived → updateYXValue │
│  └── ycDataReceived → onSimu104YCReceived → updateYCValue │
├─────────────────────────────────────────────────────────┤
│  Iec104Client                                           │
│  ├── sendGeneralInterrogation() — 构造总召 ASDU 并发送   │
│  ├── sendYX() / sendYC() — 发送遥信遥测                 │
│  ├── sendRemoteSelect() / sendRemoteExecute() — 遥控    │
│  ├── onSocketReadyRead() — 接收 TCP 数据并提取 APDU     │
│  ├── processApdu() — 解析 APCI，区分 U/S/I 帧           │
│  ├── handleIFrame() — 解析 ASDU 数据                    │
│  └── handleUFrame() / handleSFrame() — 控制/确认处理     │
├─────────────────────────────────────────────────────────┤
│  Simu104Model + Simu104FilterProxy                      │
│  └── updateYXValue() / updateYCValue() — 更新表格数据    │
└─────────────────────────────────────────────────────────┘
```

---

## 数据接收流程

```
[104 Server] ──TCP──→ [Iec104Client]
                           │
                    onSocketReadyRead()
                    ┌─────┴─────┐
                    │ 提取完整   │  while(缓冲区 >= apduLen+2)
                    │ APDU      │  校验 0x68 起始字节
                    └─────┬─────┘
                          │
                     processApdu()
                    ┌─────┴─────┐
                    │ 解析 ctrl1 │  ctrl1 & 0x03 判断帧类型
                    └─────┬─────┘
                    ┌─────┼─────┐
                    │     │     │
               U帧处理  S帧处理  I帧处理
           handleUFrame  │     handleIFrame()
                         │     ┌──────┴──────┐
                   更新接收序号  按 type 分支解析 ASDU
                         │     │     │     │
                    ┌────┘     │     │     └──────────┐
                    │     type=1   type=13   type=100 │
               sendSFrame()    │     │      cot==10   │
               回复确认帧    yxData   ycData  总召完成
                           ──emit── ──emit── ──emit──
                              │        │        │
                              ▼        ▼        ▼
                    onSimu104YX/YCReceived    refresh()
                              │              proxy视图刷新
                              ▼
                     updateYXValue/YCValue
                     dataChanged → 表格更新
```

---

## 已支持的报文类型

| 常量 | 值 | 含义 | 方向 |
|------|-----|------|------|
| `M_SP_NA_1` | 1 | 单点遥信（无时标） | 接收 |
| `M_DP_NA_1` | 3 | 双点遥信（断路器/刀闸位置，无时标） | 接收 |
| `M_ME_NA_1` | 9 | 归一化遥测（无品质，NVA=2 字节） | 接收 |
| `M_ME_NB_1` | 10 | 归一化遥测（带品质） | 接收 |
| `M_ME_ND_1` | 12 | 短浮点遥测（带品质，标准定义） | 接收 |
| `M_ME_NC_1` | 13 | 短浮点遥测（现场互通约定，float+QDS） | 接收 |
| `M_SP_TB_1` | 30 | 单点遥信（带时标 CP56Time2a） | 接收 |
| `M_DP_TB_1` | 31 | 双点遥信（带时标 CP56Time2a） | 接收 |
| `M_ME_TD_1` | 34 | 归一化遥测（带时标 CP56Time2a） | 接收 |
| `M_ME_TE_1` | 35 | 标度化遥测（带时标 CP56Time2a） | 接收 |
| `M_ME_TF_1` | 36 | 短浮点遥测（带时标 CP56Time2a） | 接收 |
| `C_SC_NA_1` | 45 | 单点遥控 | 发送/接收确认 |
| `C_SE_NC_1` | 50 | 短浮点设定命令（遥调） | 发送/接收确认 |
| `C_IC_NA_1` | 100 | 总召（全数据召唤） | 发送/接收 |
| `C_CS_NA_1` | 103 | 时钟同步 | 发送 |

> 说明：标准 IEC 60870-5-101/104 中 TI=12/13/34/35/36 定义与
> 早期现场的“13=不带时标短浮点”约定不同。本模块按标准定义解析
> 12/30/31/34/35/36，同时保留对 13（现场互通约定，float+QDS）的兼容。

### 对象数据结构

| 类型 | 每个对象的字节数 (SQ=1) | 数据格式 |
|------|----------------------|----------|
| M_SP_NA_1 / M_DP_NA_1 (YX) | `IOA(3) + SPI/DPI(1) + QDS(1) = 5` | 单点: bit0=值；双点: bit0-1=0不确定/1分/2合/3中间 |
| M_SP_TB_1 / M_DP_TB_1 (YX带时标) | `IOA(3) + SPI/DPI(1) + QDS(1) + CP56Time2a(7) = 12` | 同上，追加 7 字节时标 |
| M_ME_NA_1 (YC归一化无品质) | `IOA(3) + NVA(2) = 5` | NVA: 16bit 有符号整型，无品质字节 |
| M_ME_NB_1 (YC归一化带品质) | `IOA(3) + NVA(2) + QDS(1) = 6` | NVA: 16bit 有符号整型 |
| M_ME_ND_1 / M_ME_NC_1 (YC浮点) | `IOA(3) + float(4) + QDS(1) = 8` | IEEE 754 32bit 小端浮点 |
| M_ME_TD_1 / M_ME_TE_1 (YC带时标) | `IOA(3) + NVA(2) + QDS(1) + CP56Time2a(7) = 13` | 归一化/标度化值 |
| M_ME_TF_1 (YC浮点带时标) | `IOA(3) + float(4) + QDS(1) + CP56Time2a(7) = 15` | IEEE 754 32bit 小端浮点 |

> 连续寻址(SQ=1)时，后续对象省略 IOA，IOA = baseIoa + i。
> 接收侧校验公共地址（ASDU，两字节，默认 1），与配置不一致的帧将被丢弃；
> 遥控/遥调激活确认（COT=7）按 P/N 位区分肯定/否定，否定不再被当作成功。

---

## 定时器

| 定时器 | 间隔 | 作用 |
|--------|------|------|
| T1 | 15s | I帧确认超时，超时断开连接 |
| T3 | 20s | 链路空闲测试，超时发送测试帧 |
| 重连定时器 | 5s | 断开后自动重连 |
| 命令确认超时 | 默认 5000ms（通道配置可调） | 遥控/遥调等待激活确认，超时判定命令失败 |

---

## 遥控/遥调命令状态机

遥控（C_SC_NA_1）与遥调（C_SE_NC_1）均走统一状态机：

```
 发送命令 ──► busy（单飞，仅一条在途）
                │
                ├─ 收到激活确认(COT=7) P/N=0 ──► 肯定，发出 commandFinished(ok=true)
                ├─ 收到激活确认(COT=7) P/N=1 ──► 否定，发出 commandFinished(ok=false)，清空队列
                └─ 超时（命令确认超时） ────────► commandFinished(ok=false, 原因=超时)，清空队列
```

- **单飞**：一次只允许一条命令在途（`isCommandBusy()`）。UI 单步命令（`sendRemoteSelect`/
  `sendRemoteExecute`/`sendSetpointCommand`/`sendRemoteCancel`）忙时直接拒绝并记录事件；
  对点引擎串联命令（`sendRemoteControl`/`sendSetpoint`）忙时自动排队，确认后发下一步，不丢命令。
- **串联**：`sendRemoteControl(ioa, close)` = 选择→确认→执行；`sendSetpoint(ioa, value)` = 预置→确认→执行。
  执行帧只在选择/预置得到**肯定确认**后发出（修复原先“选择执行背靠背连发、无确认间隔”的缺陷）。
- **结果回调**：`commandFinished(type, ioa, ok, desc, silent)`。`silent=true` 表示自动化链路
  （对点引擎）发起，UI 不应弹窗。
- **预置门控**：UI 侧仅在预置“肯定确认”后置 pending，未确认通过不允许执行。

## SCO / SEP 编码格式（通道配置可切换）

遥控命令字（SCO）与遥调限定符（SEP）的 S/E（选择/执行）位位置可由通道配置“遥控规约”选择：

| 格式 | SCO S/E 位 | SEP S/E 位 | 取值示例 |
|------|-----------|------------|----------|
| 国标 IEC104（默认） | bit0（1=选择/0=执行） | bit0（1=预置/0=执行） | 选择合 `0x21`、执行合 `0x20`；SEP 预置 `0x01` |
| 南网扩展 | bit7（0x80=选择/0x00=执行） | bit7（0x80=预置/0x00=执行） | 选择合 `0xA0`、执行合 `0x20`；SEP 预置 `0x80` |

DCS（合/分）恒为 bit4-5（合=2<<4、分=1<<4）；取消命令 SCO 恒为 `0x00`。
格式在建立连接前由 `setCommandFormat()` 配置（连接时从通道配置读取并下发）。