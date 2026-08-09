# mmslite

SISCO **MMSEASE-LITE / MMSLite** 商用协议栈源码（纯 C/C++，2002-2005）。

本目录是 PointMatchGuide B 网 IEC 61850 MMS Server 内核的最底层协议栈，提供
MMS（ISO 9506）之上的 OSI 传输（TP0/CLNP + TCP）、ASN.1 编解码、ACSE 关联、
MMS 服务表、以及 IEC 61850 数据对象/报告/遥控的 MVL 用户层支撑。

---

## 支持的标准

| 标准 | 说明 |
|------|------|
| IEC 61850 **Edition 1**（2003~2004 时代） | 数据模型、CDC、报告（RCB）、遥控（SBO）均按第一版定义 |
| MMS（ISO 9506-1/2） | MMSEASE-LITE 7.0 系列 |
| ISO 8327（COSP）/ ISO 8073（TP0） | 面向 OSI 的会话/传输层 |
| ISO 8473（CLNP）+ TCP | 本工程实际走 TP0/TCP 传输 |

> 依据：`mvl/util/foundry/iec61850/` 下 ODF 数据模型文件明确标注基于
> `61850-7-4_IS-17Apr03_v05.doc`、`61850-7-3_R7-31_IS_PUB-E.doc` 等第一版终稿；
> 版权头时间为 1997-2005。应用层 `protocol_61850_config.version`（默认
> `Edition 2`）仅为界面配置项，底层内核仍是 Edition 1 口径。

## 来源与授权

- 产品：SISCO MMS-EASE-LITE（MMSEASE-LITE / MMSLite）
- 版权：1997-2005，All Rights Reserved
- 性质：**商业软件**，随产品分发需确认公司授权（详见 `../README.md`）
- 集成方式：本仓库以 CMake/MSVC 静态库形式带入，不做改动外的二次开发

## 目录结构

```
mmslite/
├── inc/            SISCO 栈公共头文件（asn1、acse、tp0/tp4、mms 等）
│   └── mmsop_en/   英文 MMS 服务操作名定义
├── src/            核心源码：ASN.1、MMS（Lite/Full 服务表）、CLNP/TP0、
│                   SCL 解析（sclparse/sclstore）、调试日志、内存管理
├── mvl/            制造厂商虚拟层（MVL）：IEC 61850 对象模型、报告、遥控（SBO）、
│                   SCL 装载（sclproc）、示例（client/server/uca_srvr）与工具
├── uca/            传输栈：ACSE（acse2）、LEAN 传输（leant）、RS 事件（rs）
├── security/       安全支撑（ssec，MMS 之上的可选加密层）
├── cmake/          CMake 源文件清单（从原 qmake .pro 提取）
└── CMakeLists.txt  静态库构建脚本（见下）
```

## 构建集成

本目录为纯 C/C++ 协议栈，**不依赖 Qt**，符合项目"协议层不依赖 Qt Widget"原则。

CMake 将源码按原工程划分拆分为多个静态库：

| 库 | 内容 |
|----|------|
| `mmslite_asn1` | ASN.1 编解码 |
| `mmslite_mem` | 内存管理（mem_*） |
| `mmslite_slog` | SISCO 日志（slog/mlog） |
| `mmslite_util` | 通用工具、信号量、异常钩子 |
| `mmslite_mmsl` | MMS Lite 服务表 |
| `mmslite_mmsle` | MMS-EASE 服务表 |
| `mmslite_mvl` | 制造厂商虚拟层 |
| `mmslite_mvls` | MVL 用户回调（含 mvlop_en、reject） |
| `mmslite_ositcps` | LEAN OSI + TP0/TCP 传输 |
| `mmslite_ssec0` | 安全支撑 |

对外通过 `mmslite` INTERFACE 目标聚合链接（顺序与原 `mmssrv.pro` 一致）。
Windows 额外链接 `ws2_32 winmm`。

### 编译宏

| 宏 | 用途 |
|----|------|
| `MMS_LITE` | 启用 Lite 分支（缺省此宏会引用完整版 mms_defs.h） |
| `DEBUG_SISCO` | 启用 SISCO 调试日志 |
| `S_MT_SUPPORT` | 多线程支持 |
| `LEAN_T` / `MOSI` / `TP0_ENABLED` / `GENSOCK_THREAD_SUPPORT` | LEAN 传输配置 |
| `USE_MANUFACTURED_OBJS` | 使用厂商对象（mvls 库） |
| `UNICODE` / `_UNICODE` | 仅 Windows，msjexhnd 异常钩子需要 |

MSVC 下编译告警级别降至 `/W1`（2002-2005 年代 C 代码告警量巨大且无实际价值）。

### 平台

- `src/glbsem_w32.c` + `msjexhnd.cpp`：Windows 分支
- `src/glbsem_unix.c`：Linux/Unix 分支
- 构建脚本自动按平台选择对应源文件

## 依赖关系

```
src/ 应用
 └── 3rdparty/61850/p61850srv   61850 服务器核心（P6 数据模型、LoadSCD/LoadCID、报告、遥控）
      └── 3rdparty/61850/mmssrv  MMS Server Qt 封装（MMSHandler/MMSServer/MMSData）
           └── 3rdparty/61850/mmssrc  MMSLite 的 Qt/C 桥接（事件线程、mvl 用户回调、mmsop 服务表）
                └── 3rdparty/61850/mmslite（本目录）SISCO 协议栈
```

> 注意：MMSLite 为 SISCO 商业软件，随产品分发需确认公司授权。
