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
| `M_SP_NA_1` | 1 | 单点遥信 | 接收 |
| `M_ME_NA_1` | 9 | 归一化遥测 | 接收 |
| `M_ME_NC_1` | 13 | 短浮点遥测 | 接收 |
| `C_SC_NA_1` | 45 | 单点遥控 | 发送 |
| `C_IC_NA_1` | 100 | 总召（全数据召唤） | 发送/接收 |
| `C_CS_NA_1` | 103 | 时钟同步 | 发送 |

### 对象数据结构

| 类型 | 每个对象的字节数 (SQ=1) | 数据格式 |
|------|----------------------|----------|
| M_SP_NA_1 (YX) | `IOA(3) + SPI(1) + QDS(1) = 5` | SPI: bit0=值, QDS: 品质 |
| M_ME_NA_1 (YC归一化) | `IOA(3) + NVA(2) + QDS(1) = 6` | NVA: 16bit 有符号整型 |
| M_ME_NC_1 (YC浮点) | `IOA(3) + float(4) + QDS(1) = 8` | IEEE 754 32bit 小端浮点 |

> 连续寻址(SQ=1)时，后续对象省略 IOA，IOA = baseIoa + i。

---

## 定时器

| 定时器 | 间隔 | 作用 |
|--------|------|------|
| T1 | 15s | I帧确认超时，超时断开连接 |
| T3 | 20s | 链路空闲测试，超时发送测试帧 |
| 重连定时器 | 5s | 断开后自动重连 |