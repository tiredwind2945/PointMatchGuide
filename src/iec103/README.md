# IEC 60870-5-103 解析与模拟模块

> 设计说明见 [IEC103协议解析模块详细设计说明](../../src/docs/IEC103协议解析模块详细设计说明.md)。

## 协议简介

IEC 60870-5-103 是电力系统**保护装置**串行通信规约，物理层通常为
RS232/RS485/光电转换设备，链路层采用 **FT1.2**，应用层 ASDU 与 101/104 同源但差异显著：

| 项目 | 101/104 | 103 |
|------|---------|-----|
| COT（传送原因） | 2 字节 | **1 字节** |
| 公共地址 | 2 字节 | **1 字节** |
| 信息地址 | IOA（3 字节） | **FUN + INF**（各 1 字节） |

### FT1.2 帧结构

```
固定帧： 10  控制域  地址域  校验码  16          （共 5 字节）
可变帧： 68  长度    长度    68  控制域  地址域  ASDU  校验码  16
```

- 固定帧校验码 = (控制域 + 地址域) mod 256
- 可变帧校验码 = (控制域 + 地址域 + sum(ASDU)) mod 256
- 可变帧长度 = 控制域 + 地址域 + ASDU 的字节数（即 ASDU + 2）

### ASDU 结构

```
TypeID | VSQ | COT | 公共地址 | 信息体
```

支持类型：

| TypeID | 含义 | 信息对象布局 |
|--------|------|--------------|
| 1 | 报文（带时标） | FUN INF + CP24Time2a(3) |
| 2 | 时间同步 | FUN INF + CP24Time2a(3)/CP56Time2a(7) |
| 3 | 测量值 | FUN INF + NVA(2) |
| 4 | 状态量 | FUN INF + SPI(1) |
| 5 | 事件（带时标） | FUN INF + 值(1) + CP24Time2a(3) |
| 6/7 | 通用分类数据/命令 | FUN INF + GIN(4) + 典型类型(1) + 数据 |

测量值以**归一化原始值（NVA）**编码，工程值 = 原始值 × 点表倍率（`scale`），
换算在解析门面完成。

## 模块结构

```
src/iec103/
├── iec103defs.h        协议常量（TypeID/COT/控制域/FUN INF/通用典型类型）
├── iec103ft12.h/.cpp   FT1.2 链路层解析（固定/可变帧、校验、组帧）
├── iec103asdu.h/.cpp   ASDU 解码（头 + 信息对象，含 CP24/CP56 时标）
├── iec103point.h/.cpp  点模型（Iec103Point/Iec103PointTable）与统一点模型 DevicePoint
├── iec103parser.h/.cpp 解析门面：字节流 → FT1.2 → ASDU → 点表匹配 → DevicePoint
├── iec103serial.h/.cpp 串口通信层（QSerialPort 封装，事件驱动）
├── iec103store.h/.cpp  iec103_point 表 CRUD（数据库映射）
└── iec103simulator.h/.cpp 保护装置模拟器（轮询应答/自发事件/保护动作）
```

数据处理流程：

```
串口接收数据 → FT1.2 解析 → 校验 → ASDU 解析 → TypeID 判断
             → FUN/INF 匹配 → IEC103 点库 → 统一点模型(DevicePoint)
```

## 使用示例

```cpp
// 解析（主站侧：串口数据直接喂入）
Iec103Parser parser;
parser.setPointTable(table);                  // 点表（可来自 Iec103Store）
connect(&parser, &Iec103Parser::pointValueUpdated,
        [](const DevicePoint &dp) { /* 消费统一模型 */ });
parser.appendData(serialBytes);               // 串口 dataReceived 直接转发

// 模拟（从站侧：保护装置模拟）
Iec103Simulator sim;
sim.setAddress(1);
sim.setPointTable(table);
sim.setMeasuredValue(32, 1, 8000);            // 修改测量值
sim.simulateProtectionAction(48, 2, true);    // 模拟保护动作（自发上送事件）
connect(&sim, &Iec103Simulator::frameToSend, serialPtr, &Iec103Serial::send);
```

## 数据库

`iec103_point` 表（见 `database/init_database.sql`）：

| 字段 | 说明 |
|------|------|
| id | 主键 |
| device_id | 装置编号 |
| fun / inf | 功能类型 / 信息序号（FUN+INF 寻址） |
| name | 点名称 |
| type | 点类型（PointType：1遥信 2遥测 3遥控 4遥调） |
| unit | 单位 |
| scale | 倍率（测量值换算） |

## 测试

```
pmg_103_smoke    // 冒烟测试：FT1.2/ASDU/点表匹配/模拟器（已接入 CTest）
```
