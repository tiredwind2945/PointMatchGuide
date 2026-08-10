# 3rdparty

本目录存放随工程携带的第三方/复用源码。

## IEC 61850 仿真内核

- 位置：`61850/mmslite/`、`61850/mmssrc/`、`61850/mmssrv/`、`61850/p61850srv/`、`61850/tool/`、`61850/inc/`
- 用途：B 网 IEC 61850 MMS Server 内核，替代手写的最小 MMS 子集实现，
  提供正式 RCB 报告、遥控（Select/Operate/Cancel、SBO）、数据集、SCD/CID 加载等能力。
- 分层说明：
  - `61850/mmslite/`：SISCO MMSLite/MMSEASE-LITE 商用协议栈源码（C，2002-2005）
  - `61850/mmssrc/`：MMSLite 的 Qt/C 桥接（事件线程、mvl 用户回调、mmsop 服务表）
  - `61850/mmssrv/`：MMS Server Qt 封装（MMSHandler/MMSServer/MMSData，原工程编译为 IECmmssrv）
  - `61850/p61850srv/`：61850 服务器核心（P6 数据模型、LoadSCD/LoadCID、报告、遥控、
    定值、日志；原工程编译为 IEC61850srv）
  - `61850/tool/`：依赖的轻量工具头（tooldef.h 单例宏、toolapi.h 调试宏）
  - `61850/inc/`：对外公共头（`comm/` 下为 MMS Server 导出接口）
- 构建状态：qmake/MinGW 原工程 → 本仓库 CMake/MSVC 静态库集成（见 61850 下各目录 CMakeLists）
- 注意：MMSLite 为 SISCO 商业软件，随产品分发需确认公司授权。

## QXlsx

- 位置：`QXlsx/`
- 用途：主站点表（Excel）解析与 Excel 报告导出
- 来源：QXlsx 1.5.1（QtXlsxWriter 的 MIT 协议分支，https://github.com/QtExcel/QXlsx）
- 集成方式：Windows 下无预编译库，由 `src/CMakeLists.txt` 通过 `add_subdirectory` 直接编译；
  Linux 部署机使用系统预编译库（`/home/epacs/epacs5000/sys/libQXlsx.so`），不走本目录。

## lib60870

- 位置：`lib60870/`
- 用途：IEC 60870-5-101/104（IEC 104）通信库源码
- 来源：lib60870-C 2.4.0（MZ Automation，https://github.com/mz-automation/lib60870）
- 集成方式：自带独立 `CMakeLists.txt`，由 `src/CMakeLists.txt` 通过 `add_subdirectory`
  编译静态库（`BUILD_EXAMPLES=OFF`、`BUILD_TESTS=OFF`），链接 `lib60870` 目标并加入 include 路径
- 使用方式：`src/iec104/iec104worker.*` 以 **threadless 主站模式**驱动
  `CS104_Connection`（工作线程内 `CS104_Connection_run` 20ms 轮询），
  TCP/APCI 序号/收发窗口（k=12/w=8）/T1/T2/T3/TESTFR 心跳全部由库处理；
  `src/iec104/iec104client.*` 仅做 ASDU 编解码、命令状态机与 Qt 事件桥接
- 注意：lib60870-C 以 GPLv3+ 授权（商业使用需单独授权），随产品分发前需确认合规性。
