# PointMatchGuide

面向变电站自动化联调、验收与对点测试的桌面工具。程序围绕“站内远动校核、主站模拟预验收、主厂站自动对点”三种已交付模式完成工程数据解析、点表映射、静态校验、通信仿真、动态对点、后台核对与报告导出；“顺序转发模式”当前已接入模式选择、RCD 同类型顺序持久化、遥信/遥测双 Tab 独立执行和本地 IEC 61850 模型更新。

当前产品发布版本为 `1.2.0`；`src/CMakeLists.txt` 中的 `0.1` 仅为工程元数据，不代表对外发布版本。发布时，Windows/Linux 打包脚本与用户手册中的产品版本必须保持一致。

系统边界、分层职责、依赖方向和运行时设计见 [ARCHITECTURE.md](ARCHITECTURE.md)。

## 核心能力

- 工程管理：创建、打开和维护独立工程，保存工程模式、导入文件及通道配置。
- 数据导入：通过 PowerCommCore 解析 SCD、RCD、CIME 和主站 Excel 点表，由产品侧 Worker 编排异步入库。
- 点表映射：以 RCD 点为核心建立 `RCD 点 → SCD 点 → 主站点` 关联，四种点类型采用统一链路，支持自动重建和人工修正。
- 静态校验：校验单文件结构、字段约束及跨文件一致性，支持新旧 SCD/RCD 差异比较。
- IEC 104：通过 PowerCommCore 的 Client/Server 门面完成总召、遥信/遥测接收及遥控/遥调处理。
- IEC 61850：通过 PowerCommCore 的 MMS/P61850 门面提供 SCD/CID 建模、Server、Report、控制和 GOOSE 能力；MMS Server 支持单实例承载 A/B 双网，GOOSE 双网尚未实现。
- 61850 接收方网络：支持多远动机/后台列表；Windows/Linux 同网段单网 MMS 通过“保存并启动”统一保存 IED、接收方和可选 SNTP 对时装置配置，应用交换机/多网卡直连方案，首次对时成功后再启动服务；Linux 复用本次授权在程序运行期间持续对时。主页面和独立模拟器均以受控事务原子应用 A/B 网络；服务运行后持续监测 A/B 链路及服务 IP，单腿故障显示网络降级并自动识别恢复。保留失败回滚与切换时的旧资源清理；Windows 使用 UAC、原生网络 API 和运行期归属记录。真实网卡应用、系统校时权限、Linux 隔离内核冒烟和三客户端现场联调仍需在目标环境验收，操作边界见 [接收方网络应用](src/docs/接收方网络应用.md)。
- 站内远动校核：按映射逐点激励 IEC 61850 数据，核对 IEC 104 接收值、品质和时标，并可结合后台日志验证。
- 主厂站自动对点：接收主站侧 IEC 104 初始化和逐点数据，根据主站点表、RCD 和 SCD 映射更新 IEC 61850 模型。
- 后台验证：导入 CSV/TXT/XLSX 告警记录，与映射点表及测试结果比对。
- 结果输出：导出校验、文件差异、对点及后台比对结果，以及 Excel/PDF 验收报告。
- 日志中心：按级别、模块和关键字查看日志，并导出 CSV。

> IEC 103 当前不是主程序已交付能力。后续如需接入，应通过 PowerCommCore 的公共门面实现。

## 工作模式

| 模式 | 标识 | 本工具角色 | 主要能力 |
| --- | --- | --- | --- |
| 站内远动校核 | `station_remote_check` | 104 模拟主站 + 61850 装置模拟器 | 单机闭环动态校核和后台日志验证，默认模式 |
| 主站模拟预验收 | `master_station_simulation` | IEC 104 模拟主站 | 配合继保仪或真实装置实发点位，完成厂站侧预验收和记录 |
| 主厂站自动对点 | `master_station_point_match` | 104 接收 + 三表映射 + 61850 转发 | 接收主站侧初始化和逐点数据，完成厂站侧映射、转发、记录与报告 |
| 顺序转发模式 | `sequence_forwarding` | 遥信/遥测双 Tab 顺序转发 | 部分实现：当前可创建同类型任务快照，按 RCD 顺序更新本地 IEC 61850 模型；执行记录持久化和报告尚未交付 |

完整业务边界见 [对点模式介绍](src/docs/架构/对点模式介绍.md)；工程文档的分类、状态和权威来源见 [工程文档索引](src/docs/README.md)。

## 已交付模式的数据流

```text
                    PointMatchGuide
          ┌────────────────────────────────┐
          │ IEC 104 Client    MMS Server   │
          │  A 网：模拟主站   B 网：模拟 IED │
          └───────┬───────────────┬────────┘
                  │ IEC 104       │ IEC 61850
                  ▼               ▼
          ┌────────────────────────────────┐
          │       通信网关机 / 远动装置       │
          └────────────────┬───────────────┘
                           ▼
                       监控后台
                    C 网：告警记录核对
```

- 上行闭环：61850 状态/测量变化 → 远动转发 → 104 接收 → 自动判定。
- 下行闭环：104 遥控/遥调 → 远动转发 → MMS 控制落地 → 自动判定。
- 后台核对：监控后台告警文件 → 解析 → 与点表和闭环结果交叉验证。
- 主站模拟预验收：继保仪/真实装置发点 → 远动采集 → 本工具 IEC 104 Client 接收与记录。
- 主厂站自动对点：主站侧 IEC 104 数据 → 本工具初始化判定与三表映射 → IEC 61850 模型更新/报告 → 通信网关机或远动机。

## 使用流程

1. 新建工程并选择对点模式；顺序转发模式可按 RCD 同类型顺序预览并更新已映射的 IEC 61850 点，其余模式决定完整的必需文件、通信角色和页面组合。
2. 按当前模式导入 SCD、RCD、主站点表和可选 CIME 文件。主站模拟预验收只强制要求主站点表，RCD 为可选校验资料。
3. 执行文件及一致性校验，必要时人工修正映射。
4. 根据模式配置 IEC 104、IEC 61850 及可选的后台通道。
5. 启动对应工作台：站内远动校核、独立主站模拟预验收，或主厂站 104 接收转 61850 执行流程。
6. 在报告页汇总当前模式允许的执行结果，导出 Excel/PDF。

详细操作见 [使用说明书](doc/使用说明书.md)。

## 技术栈与依赖

- C++17、CMake、Qt 5.15
- Qt：Widgets、Xml、Network、WebSockets、Concurrent、Sql、Svg
- SQLite（Qt SQL/QSQLITE）
- [QXlsx](3rdparty/QXlsx)：Excel 点表读取和报告导出
- [PowerCommCore](../powercommcore)：统一提供 IEC 60870-5-104、IEC 61850
  Client/Server、GOOSE，以及 SCD、RCD、CIME、主站 Excel 点表解析；lib60870-C、
  MMSLite/P61850 均由该核心封装和管理。
- Windows、Linux

本仓库自带第三方源码的来源、集成方式和许可证说明见
[3rdparty/README.md](3rdparty/README.md)。通信核心所使用的 MMSLite 和 lib60870-C
由 PowerCommCore 统一管理，产品分发前仍必须在 PowerCommCore 侧确认授权与合规性。

### 通信协议与解析迁移

当前仓库不再维护 IEC 104、IEC 61850、GOOSE 及 SCD/RCD/CIME/主站 Excel 解析器的实现副本：

- PowerCommCore 是协议门面、通信生命周期、平台提权辅助和工程数据解析的权威实现。
- `src/integration/powercomm` 只提供 PowerCommCore 公共门面的产品侧适配头，防止 lib60870、MMSLite 或 P6 内部类型进入 UI 和业务模块。
- `src/projectdata` 集中编排工程数据导入、匹配、映射重建和校验，`src/report` 负责产品 Excel 报表输出；工程文件及后台历史事件解析均由 `PowerComm::Data` 提供。
- 产品代码只依赖 PowerCommCore 公开头文件、Qt 值类型和 signals/slots，不得重新引入已迁移的协议源码。

## 构建

### 前置条件

- CMake 3.22 或更高版本（与 PowerCommCore 的最低版本一致）
- Qt 5.15 开发环境和 QSQLITE 插件
- Windows：MSVC 2019 x64 + Ninja（仓库预设环境）
- Linux：支持 C++17 的 GCC/Clang 及 Qt 5.15
- 仓库同级目录中的完整 `powercommcore` 源码（可通过
  `POWERCOMMCORE_SOURCE_DIR` 指定其他位置）
- 本仓库 `3rdparty/QXlsx` 源码（通过 `POWERCOMM_QXLSX_SOURCE_DIR`
  指定其他位置）

### Windows 预设

`src/CMakePresets.json` 是被 Git 忽略的本机配置，包含工具链绝对路径。以下预设名以本机配置为例；其他机器请配置自己的预设，或使用下方通用方式。

```powershell
cd src
cmake --preset msvc2019-release
cmake --build --preset msvc2019-release --parallel
cd ..
```

本机 Release 构建预设同时指定 `pointmatchguide` 目标，因此即使已有缓存开启测试，也只编译主程序及其依赖；需要测试请使用下方独立测试预设。

### 通用方式

```bash
cmake -S src -B .build/release \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=OFF \
  -DCMAKE_PREFIX_PATH=/path/to/Qt/5.15
cmake --build .build/release
```

Unix Makefiles、Ninja 等单配置生成器未指定 `CMAKE_BUILD_TYPE` 时默认使用 `Release`；仍可显式传入 `Debug`、`RelWithDebInfo` 或 `MinSizeRel`。Visual Studio 等多配置生成器继续在构建阶段选择配置。

默认 `BUILD_TESTING=OFF`，全量构建只生成 `pointmatchguide` 及其必要依赖，不构建测试、诊断程序或编译回归目标，也不要求 Qt Test 模块。Qt Creator 中可在项目的 CMake 配置里将 `BUILD_TESTING` 设为 `OFF` 后重新配置。

已有构建目录如果曾开启测试，需要显式传入 `-DBUILD_TESTING=OFF` 重新配置；不必清理已有产物。临时只构建主程序时，无论测试开关如何设置，都可以指定目标：

```bash
cmake --build .build/release --target pointmatchguide --parallel
```

`OFF` 默认值不会覆盖已有缓存，单独执行 `cmake --build` 也不会应用配置预设里的缓存变量；必须先重新配置。使用 Windows 预设时，将上述构建目录换为 `.build/msvc2019-release`，或在 `src` 目录使用 `cmake --build --preset msvc2019-release` 保留工具链环境。

| 参数 | 默认值 | 用途 |
| --- | --- | --- |
| `CMAKE_BUILD_TYPE` | `Release`（仅单配置生成器） | 选择优化、调试信息及断言配置 |
| `BUILD_TESTING` | `OFF` | 显式开启测试、协议诊断程序和编译回归目标；开启后需要 Qt Test |
| `DEP_ROOT` | 仓库根目录下 `install` | 产物输出根目录 |
| `POWERCOMM_QXLSX_SOURCE_DIR` | `3rdparty/QXlsx` | PowerCommCore 主站点表解析和产品报表导出共用的 QXlsx 源码目录 |
| `EXT_INC_DIR` | 仓库外共享 `inc` 目录 | 可选公共头文件目录 |
| `Qt5_DIR` / `CMAKE_PREFIX_PATH` | 平台探测值 | Qt 5 CMake 包位置 |

默认 Release 主程序位于 `install/bin/pointmatchguide[.exe]`。

## 测试

测试源码按生产模块镜像放在 `src/test/<module>`，模块目标清单位于 `src/test/cmake`；`src/test/tests.cmake` 仅按稳定顺序加载这些清单。顶层 CMake 在 `BUILD_TESTING=ON` 时启用测试。建议使用独立构建目录和产物目录，避免切换测试开关或覆盖日常主程序产物。

本机 Windows 配置提供 `msvc2019-tests` 预设，复用 Release 工具链及环境，测试产物位于 `.build/msvc2019-tests/artifacts`。从仓库根目录执行：

```powershell
cd src
cmake --preset msvc2019-tests
cmake --build --preset msvc2019-tests --parallel
ctest --preset msvc2019-tests
cd ..
```

Linux 等环境使用普通 CMake 参数配置同样的独立目录：

```bash
cmake -S src -B .build/tests \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/path/to/Qt/5.15 \
  -DBUILD_TESTING=ON \
  -DDEP_ROOT="$PWD/.build/tests/artifacts"
cmake --build .build/tests --parallel
ctest --test-dir .build/tests --output-on-failure
```

也可以只构建并运行指定测试，避免每次全量构建；`ctest` 本身不会编译测试程序：

```bash
cmake --build .build/tests --target pmg_corelogic_test pmg_104_smoke --parallel
ctest --test-dir .build/tests -R "^(corelogic|iec104_smoke)$" --output-on-failure
```

Windows 预设对应的按需命令在 `src` 目录执行：

```powershell
cmake --build --preset msvc2019-tests --target pmg_corelogic_test pmg_104_smoke --parallel
ctest --preset msvc2019-tests -R "^(corelogic|iec104_smoke)$"
```

CMake 已按职责接入以下 CTest 用例：

- 模式与核心规则：`pointtype`、`projectmode`、`corelogic`、`pointmatchselection`、`simu104eventpolicy`、`simu104commandpolicy`、`masterstationrowfilter`。
- 主厂站对点：`masterstationpointmatchengine`、`iec104initializationmarker`、`masterstationpointmatchstore`、`masterstationreportbuilder`。
- 解析与校验：`historyeventparser`、`rcdparser`、`scdvalidator`、`scdversion`。
- Store 与映射：`pointmatchconfigstore`、`storeintegration`、`mappingrebuild`。
- Qt UI 与可复用控件：`uibusiness`、`modeslideshow`、`columnfilter`、`iec61850clientdialog`。
- IEC 61850 产品适配：`iec61850reportdecoder`、`iec61850simuhelper`。
- 协议冒烟：`iec104_smoke`；`pmg_104_gi_test` 用于连接真实 IEC 104 服务端，不属于默认 CTest。
- PowerCommCore 内的协议门面、服务端、数据解析和生命周期测试由该仓库自行维护。

`mappingrebuild` 必须能加载 QSQLITE 插件。`pmg_104_gi_test` 是连接真实 IEC 104 服务端的诊断程序，不属于默认 CTest 用例。

## 打包与运行

```powershell
# Windows：复用已有 Release 产物，生成 dist 下的单文件程序
.\packaging\package_windows.bat

# 先构建再打包
.\packaging\package_windows.bat -Build
```

```bash
# Linux：默认生成单文件 .run
./packaging/package_linux.sh

# 仅生成目录包
./packaging/package_linux.sh --dir
```

Windows 打包需要 `windeployqt` 和 7-Zip；Linux 优先使用 `linuxdeployqt`，否则尝试通过 `ldd` 收集依赖。Linux 打包机须安装 `fcitx-frontend-qt5`，脚本会把 Fcitx 输入上下文插件及 Qt5DBus/FcitxQt5 依赖收入发布包并在缺失时停止打包；目录包应通过根目录的 `run.sh` 启动，以设置私有 Qt 插件路径和输入法模块。61850 内核要求可执行文件与 `etc/` 保持发布包中的相对位置。

打包脚本的可选构建步骤均显式指定 `--target pointmatchguide`，不会因构建目录启用了测试而顺带构建测试程序。

运行注意事项：

- IEC 61850 MMS 默认端口为 102；Linux 绑定特权端口时需要提升权限。
- GOOSE 使用二层原始套接字，当前仅支持 Linux，并需要 root 权限。
- IEC 104 常用端口为 2404，应确保网卡、路由和防火墙允许测试通信。
- `config.db` 位于 Qt 用户应用配置目录；工程数据位于工程目录的 `project.db`。

## 目录结构

```text
pointmatchguide/
├── src/
│   ├── app/                 程序入口、主窗口和应用组装
│   ├── integration/         外部公共门面的产品侧适配边界
│   │   └── powercomm/       PowerCommCore 兼容别名和适配头
│   ├── pointmatch/          四种对点模式、共享契约及模式内 Core/Store/UI
│   ├── platform/            网络规则与执行器、提权通信及时间同步服务
│   │   └── network/         common 规则及 Linux/Windows 平台实现
│   ├── tools/               七个独立工具、全部应用入口及工具内分层
│   ├── projectdata/         工程数据导入、校验、语义匹配及映射重建
│   │   ├── import/          异步导入、写库及导入事务生命周期
│   │   ├── validate/        文件与跨文件校验器及异步校验 Worker
│   │   ├── matching/        Reference 与点名称语义匹配
│   │   └── mapping/         导入后的确定性映射重建流程
│   ├── report/              共享报告数据汇总及 Excel/PDF 输出
│   ├── simulation/          104/61850 模拟功能模块
│   │   ├── core/            点快照构建与模拟规则
│   │   ├── models/          模拟点表 Model/Proxy
│   │   └── ui/              模拟页面编排及专属对话框
│   ├── store/               通用持久化层
│   │   ├── facade/          DBManager 数据库组合门面
│   │   ├── metadata/        用户、最近工程及工程元数据
│   │   ├── configuration/   通道、对点及点表导入配置
│   │   └── pointdata/       IED、点表与映射 CRUD
│   ├── ui/                  主程序共享界面适配层
│   │   ├── components/      主程序与独立工具共享的复合控件
│   │   ├── context/         Controller 使用的最小工程会话端口
│   │   ├── controllers/     跨页面用例编排与异步生命周期
│   │   ├── dialogs/         主程序共享业务对话框
│   │   ├── helpers/         通用 Widgets 辅助函数
│   │   ├── models/          Qt Model/Proxy Model
│   │   ├── pages/           主工作流页面控件及页面专属对话框
│   │   ├── theme/           主题与样式应用
│   │   └── widgets/         无业务规则的可复用控件
│   ├── logging/             分类日志
│   ├── resources/           图标、样式、词典和协议资源
│   ├── test/                按生产模块镜像组织的测试源码和 CMake 清单
│   └── docs/                模块及架构设计文档
├── database/                SQLite 目标表结构与数据库设计文档
├── 3rdparty/                本项目直接使用的 QXlsx
├── packaging/               Windows/Linux 发布打包脚本与辅助资源
│   ├── package_windows.bat  Windows 单文件打包
│   ├── package_linux.sh     Linux 单文件/目录打包
│   └── tools/               Windows SFX 模块与清单
├── doc/                     用户手册、规范与参考资料
└── testfile/                示例工程文件和测试数据
```
