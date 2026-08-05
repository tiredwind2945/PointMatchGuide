# 3rdparty

本目录存放随工程携带的第三方/复用源码。

## IEC 61850 仿真内核（从公司通用 61850 模拟器 simu61850 移植）

- 位置：`mmslite/`、`mmssrc/`、`mmssrv/`、`p61850srv/`、`tool/`
- 用途：B 网 IEC 61850 MMS Server 内核，替代手写的最小 MMS 子集实现，
  提供正式 RCB 报告、遥控（Select/Operate/Cancel、SBO）、数据集、SCD/CID 加载等能力。
- 来源：`D:\Code\simu61850`（公司"通用型监测设备测试仪"，已在多个对点现场使用）
- 分层说明：
  - `mmslite/`：SISCO MMSLite/MMSEASE-LITE 商用协议栈源码（C，2002-2005）
  - `mmssrc/`：MMSLite 的 Qt/C 桥接（事件线程、mvl 用户回调、mmsop 服务表）
  - `mmssrv/`：MMS Server Qt 封装（MMSHandler/MMSServer/MMSData，原工程编译为 IECmmssrv）
  - `p61850srv/`：61850 服务器核心（P6 数据模型、LoadSCD/LoadCID、报告、遥控、
    定值、日志；原工程编译为 IEC61850srv）
  - `tool/`：依赖的轻量工具头（tooldef.h 单例宏、toolapi.h 调试宏）
- 构建状态：qmake/MinGW 原工程 → 本仓库 CMake/MSVC 静态库集成（见各目录 CMakeLists）
- 注意：MMSLite 为 SISCO 商业软件，随产品分发需确认公司授权。

## QXlsx

- 位置：`QXlsx/`
- 用途：主站点表（Excel）解析与 Excel 报告导出
- 来源：QXlsx 1.5.1（QtXlsxWriter 的 MIT 协议分支，https://github.com/QtExcel/QXlsx）
- 集成方式：Windows 下无预编译库，由 `src/CMakeLists.txt` 通过 `add_subdirectory` 直接编译；
  Linux 部署机使用系统预编译库（`/home/epacs/epacs5000/sys/libQXlsx.so`），不走本目录。
