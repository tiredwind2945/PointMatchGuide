# IEC 61850 协议栈

本目录保存项目原有的 **IEC 61850 协议完整实现栈**。该协议栈已从原工程迁移到本项目，并作为第三方/复用源码参与当前项目的构建，为 IEC 61850 相关功能提供底层通信、服务及数据模型支持。

## 目录结构

- `inc/`：协议栈对外公共头文件及接口定义。
- `mmslite/`：MMSLite/MMSEASE-LITE 协议栈核心实现。
- `mmssrc/`：MMS 服务适配、事件处理及用户回调等实现。
- `mmssrv/`：MMS Server 封装及相关数据处理实现。
- `p61850srv/`：IEC 61850 服务端核心，包括数据模型、SCD/CID 加载、报告和控制等功能。
- `tool/`：协议栈使用的公共工具及辅助定义。

## 代码规模

以下数据按当前仓库内容统计。统计范围为各目录下的 C/C++ 源文件和头文件（`.c`、`.cc`、`.cpp`、`.cxx`、`.h`、`.hh`、`.hpp`、`.hxx`），行数为包含空行和注释的物理行数，因此仅用于了解模块规模。

| 目录 | 文件数 | 代码行数 | 构建归属 |
| --- | ---: | ---: | --- |
| `inc/` | 5 | 99 | 公共头文件，不单独生成库 |
| `mmslite/` | 614 | 208,909 | 构建为一组 MMSLite 静态库，并由 `mmslite` 接口目标聚合 |
| `mmssrc/` | 10 | 7,485 | 作为桥接源码编入 `iec_mmssrv` 静态库 |
| `mmssrv/` | 11 | 1,820 | 与 `mmssrc/` 一同构建为 `iec_mmssrv` 静态库 |
| `p61850srv/` | 33 | 5,463 | 构建为 `iec61850srv` 静态库 |
| `tool/` | 2 | 35 | 公共工具头文件，不单独生成库 |
| **合计** | **675** | **223,811** | — |

代码调整后如需更新统计，应使用相同扩展名和物理行数口径重新计算。

## 编译方式

本目录不是独立应用程序，而是由主工程的 `src/CMakeLists.txt` 通过 `add_subdirectory` 纳入构建。依赖和链接顺序如下：

```text
mmslite（纯 C/C++ 静态库组，不依赖 Qt）
    ↓
iec_mmssrv（mmssrc + mmssrv，依赖 Qt5 Core/Widgets/Network）
    ↓
iec61850srv（p61850srv，依赖 Qt5 Core/Xml/Network）
    ↓
pointmatchguide / pmg_61850_smoke
```

- `mmslite/CMakeLists.txt`：根据平台选择 Windows 或 Unix 的底层实现，生成 MMSLite 各功能静态库，并通过 `mmslite` 接口目标统一导出链接依赖；Windows 额外链接 `ws2_32` 和 `winmm`。
- `mmssrv/CMakeLists.txt`：将 `mmssrc/` 桥接代码与 `mmssrv/` 封装代码合并编译为静态库 `iec_mmssrv`，并链接 `mmslite`。
- `p61850srv/CMakeLists.txt`：将 IEC 61850 数据模型、报告、控制等代码编译为静态库 `iec61850srv`，并链接 `iec_mmssrv`。
- 主程序只需链接最上层的 `iec61850srv`，其余依赖由 CMake 目标传递；冒烟测试 `pmg_61850_smoke` 使用相同方式链接。
- 当前 CMake 配置同时支持 Windows 和 Linux；协议栈采用静态链接，不生成需要随程序单独发布的 IEC 61850 动态库。

项目约定的完整构建方式以仓库根目录 `README.md` 为准。修改本目录的源文件清单时，必须同步维护相应模块的 `CMakeLists.txt`。

## 部署方式

IEC 61850 协议栈已静态链接到 `pointmatchguide`，部署时无需复制本目录的源码或单独的 IEC 61850 DLL/SO。运行包应保持以下结构：

```text
发布目录/
├── bin/
│   └── pointmatchguide[.exe]
└── etc/
    └── p61850.ini    # 首次启动 IEC 61850 服务时自动生成
```

- 内核按可执行文件的 `../etc` 相对路径查找配置，因此 `bin/` 和 `etc/` 的相对位置不可改变。
- Windows 使用根目录的 `package_windows.bat` 打包，由 `windeployqt` 收集 Qt 运行库和插件，并创建 `etc/` 目录。
- Linux 使用根目录的 `package_linux.sh` 打包，优先由 `linuxdeployqt` 收集依赖，未安装时通过脚本手动收集，并创建 `etc/` 目录。
- `p61850.ini` 无需预置；首次启动 IEC 61850 服务时会自动写入 `etc/`。

## 集成说明

协议栈保留了原有实现和模块划分，并通过各模块的 `CMakeLists.txt` 接入本项目。迁移时主要完成了构建系统和项目依赖的适配，协议功能仍由本目录内的完整实现提供。

修改本目录代码时，应注意以下事项：

- 尽量保持协议栈原有结构和接口兼容性，避免无关重构。
- 上层业务通过公开接口使用协议能力，不应直接依赖协议栈内部实现。
- 通信处理应保持事件驱动，不在协议层引入 Qt Widgets 依赖。
- 新增或调整源文件时，同步维护对应模块的 `CMakeLists.txt`。

## 授权说明

本目录包含原协议栈及其相关组件。发布或向第三方分发项目前，应结合各组件的授权文件和实际许可情况完成合规确认。
