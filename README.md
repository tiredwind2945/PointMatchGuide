# PointMatchGuide

面向变电站自动化联调、验收与对点测试的桌面工具。程序围绕“站内远动校核、主站模拟预验收、主厂站自动对点”三种已交付模式完成工程数据解析、点表映射、静态校验、通信仿真、动态对点、后台核对与报告导出；“顺序转发模式”已接入模式选择、RCD 同类型顺序持久化、遥信/遥测双 Tab、手动综合批次、自动顺序执行、本地 IEC 61850 模型更新、执行记录持久化和报告导出。

当前产品发布版本为 `1.2.0`。`src/CMakeLists.txt` 是应用显示版本的当前构建来源，Windows/Linux 打包脚本与用户手册保持同一版本；本次联合发布使用 Git 标签 `v1.2`，并固定消费 PowerCommCore `v1.2`。发布内容见 [v1.2 发布说明](doc/发布说明-v1.2.md)。

应用启动时由 CMake 的 `PROJECT_VERSION` 注入 `QCoreApplication::applicationVersion()`，关于窗口显示 `1.2.0`。进一步统一打包脚本、构建来源与发布校验的待实施方案见 [版本管理设计](src/docs/版本管理设计.md)，配套流程见 [版本管理使用说明](doc/版本管理使用说明.md)。

系统边界、分层职责、依赖方向和运行时设计见 [ARCHITECTURE.md](ARCHITECTURE.md)。

## 软件界面

数据导入页集中管理 SCD、RCD、主站点表和 CIME 文件，并展示各类点位数量及导入状态。

![数据导入界面](doc/images/readme-data-import.png)

静态校验页汇总工程文件状态、单文件校验结果和跨文件一致性检查结果。

![静态校验界面](doc/images/readme-static-validation.png)

自动对点工作区提供模式切换、执行参数、任务控制、逐点状态和通信服务状态。

![自动对点界面](doc/images/readme-point-match.png)

验收报告页汇总任务数量、成功率、逐点动作/复归/验收时间、验收人和异常明细。
Excel/PDF 导出前需要当前用户口令签署，导出后生成 SHA-256 完整性清单并将报告设为只读。

![验收报告界面](doc/images/readme-acceptance-report.png)

## 网页交互原型

交互原型位于 [`prototypes/v1/index.html`](prototypes/v1/index.html)，保留现有五步导航，并整合新版通道建立布局。可直接使用浏览器打开，运行说明与演示范围见 [原型说明](prototypes/README.md)。

## 核心能力

- 工程管理：创建、打开和维护独立工程，保存工程模式、导入文件及通道配置。
- 数据导入：通过 PowerCommCore 解析 SCD、RCD、CIME 和主站 Excel 点表，由产品侧 Worker 编排异步入库。
- 点表映射：以 RCD 点为核心建立 `RCD 点 → SCD 点 → 主站点` 关联，四种点类型采用统一链路，支持自动重建和人工修正。
- 静态校验：校验单文件结构、字段约束及跨文件一致性，支持新旧 SCD/RCD 差异比较。
- IEC 104：通过 PowerCommCore 的 Client/Server 门面完成总召、遥信/遥测接收及遥控/遥调处理。
- IEC 61850：通过 PowerCommCore 的 MMS/P61850 门面提供 SCD/CID 建模、Server、Report、控制和 GOOSE 能力；MMS Server 支持单实例承载 A/B 双网，GOOSE 双网尚未实现。
- 文件传输：独立工具通过 `PowerComm::FileTransfer` 浏览并下载 IEC 104 / IEC 61850 远端文件；产品侧只负责任务编排、状态和展示。
- 61850 接收方网络：支持多远动机/后台列表；Windows/Linux 同网段单网 MMS 通过“保存并启动”统一保存 IED、接收方和可选 SNTP 对时装置配置，应用交换机/多网卡直连方案，首次对时成功后再启动服务；Linux 复用本次授权在程序运行期间持续对时。主页面和独立模拟器均以受控事务原子应用 A/B 网络；服务运行后持续监测 A/B 链路及服务 IP，单腿故障显示网络降级并自动识别恢复。保留失败回滚与切换时的旧资源清理；Windows 使用 UAC、原生网络 API 和运行期归属记录。真实网卡应用、系统校时权限、Linux 隔离内核冒烟和三客户端现场联调仍需在目标环境验收，操作边界见 [接收方网络应用](src/docs/接收方网络应用.md)。
- 站内远动校核：按映射逐点激励 IEC 61850 数据，核对 IEC 104 接收值、品质和时标，并可结合后台日志验证。
- 主厂站自动对点：接收主站侧 IEC 104 初始化和逐点数据，根据主站点表、RCD 和 SCD 映射更新 IEC 61850 模型。
- 后台验证：导入 CSV/TXT/XLSX 告警记录，与映射点表及测试结果比对。
- 结果输出：导出校验、文件差异、对点及后台比对结果，以及 Excel/PDF 验收报告。
- 日志中心：按级别、模块和关键字查看系统日志，并导出 CSV；性能诊断使用独立目录和写入队列，常驻探测主线程延迟、CPU/RSS，空闲时仅按 10 分钟写入全局心跳，工程目录保留卡顿及 IEC 61850 服务启动、Association 接入、总召和流量窗口等工程性能事件。
- 帮助菜单：查看当前版本、按日期选择全局/当前工程日志并导出 ZIP，或循环播放日志二维码。
  日志二维码使用兼容手机图像识别的可打印封装；发送界面使用 256 字节 DATA 分片、每四个 DATA 重发 SESSION，默认每帧停留 1500 ms，需使用支持 PCQR/1 的接收端才能还原日志包；实际手机连续接收能力由接收端和真机验收决定，软件内更新暂不可用。

> IEC 103 当前不是主程序已交付能力。后续如需接入，应通过 PowerCommCore 的公共门面实现。

## 工作模式

| 模式 | 标识 | 本工具角色 | 主要能力 |
| --- | --- | --- | --- |
| 站内远动校核 | `station_remote_check` | 104 模拟主站 + 61850 装置模拟器 | 单机闭环动态校核和后台日志验证，默认模式 |
| 主站模拟预验收 | `master_station_simulation` | IEC 104 模拟主站 | 配合继保仪或真实装置实发点位，完成厂站侧预验收和记录 |
| 主厂站自动对点 | `master_station_point_match` | 104 接收 + 三表映射 + 61850 转发 | 接收主站侧初始化和逐点数据，完成厂站侧映射、转发、记录与报告 |
| 顺序转发模式 | `sequence_forwarding` | 遥信/遥测双 Tab 顺序转发 | 部分实现：已支持自动同类型任务、手动综合批次、RCD 顺序更新、执行与尝试记录持久化及 Excel/PDF 报告；跳过、自动单点重发、全部置初值、复归和外部验收核对尚未交付 |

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

启动后先进入工程管理页；“全部应用”可直接使用独立工具。成功打开工程后进入对应工作页面，打开失败留在管理页；取消或关闭工程管理页退出程序。

1. 新建工程并选择对点模式；顺序转发模式可按 RCD 同类型顺序预览并更新已映射的 IEC 61850 点，其余模式决定完整的必需文件、通信角色和页面组合。
2. 按当前模式导入 SCD、RCD、主站点表和可选 CIME 文件。主站模拟预验收只强制要求主站点表，RCD 为可选校验资料。
3. 执行文件及一致性校验，必要时人工修正映射。
4. 根据模式配置 IEC 104、IEC 61850 及可选的后台通道。
5. 启动对应工作台：站内远动校核、独立主站模拟预验收，或主厂站 104 接收转 61850 执行流程。
6. 在报告页汇总当前模式允许的执行结果，以当前用户口令签署并导出只读
   Excel/PDF；归档时同时保留同名 `.sha256.json` 完整性清单。

详细操作见 [使用说明书](doc/使用说明书.md)。

## 技术栈与依赖

- C++17、CMake、Qt 5.15
- Qt：Widgets、Xml、Network、WebSockets、Concurrent、Sql、Svg
- SQLite（Qt SQL/QSQLITE）
- [QXlsx](3rdparty/QXlsx)：XLSX 点表读取和报告导出；旧版 XLS 点表由 PowerCommCore 私有集成的 libxls 读取
- [PowerCommCore](../powercommfoundation/core)：统一提供 IEC 60870-5-104、IEC 61850
  Client/Server、文件传输、GOOSE，以及 SCD、RCD、CIME、主站 Excel 点表解析；lib60870-C、
  MMSLite/P61850 均由该核心封装和管理。
- [PowerCommFoundation](../powercommfoundation/foundation)：提供 PCQR/1 日志二维码传输、跨产品设备
  SVG 资源和公共日志运行时；PointMatchGuide 分别链接 `PowerComm::QrTransfer`、
  `PowerComm::EquipmentIcons` 与 `PowerComm::Logging`，不保存设备图标或日志写盘器副本。
- Windows、Linux

主站 XLS/XLSX 点表导入兼容点号、转发号、序号、顺序号以及受约束的顺序/编号表头，
偏移确认窗口会展示解析器实际选择的工作表、点号列、信号列和被跳过的数据行。

本仓库自带第三方源码的来源、集成方式和许可证说明见
[3rdparty/README.md](3rdparty/README.md)。通信核心所使用的 MMSLite 和 lib60870-C
由 PowerCommCore 统一管理，产品分发前仍必须在 PowerCommCore 侧确认授权与合规性。

### 通信协议与解析迁移

当前仓库不再维护 IEC 104、IEC 61850、文件传输、GOOSE 及 SCD/RCD/CIME/主站 Excel 解析器的实现副本：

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
- 仓库同级目录中的完整 `PowerCommFramework` 源码（更名前的检出为 `powercommfoundation`，
  两种同级命名都会被自动探测；可通过 `POWERCOMM_FRAMEWORK_SOURCE_DIR` 指定其他位置），
  并已执行 `git -C ../PowerCommFramework submodule update --init --recursive` 初始化 Core 的
  libxls 及 Foundation 的 ZXing-C++ 2.3.0 等依赖；Core 与 Foundation 仍分别从该仓库的
  `core/` 和 `foundation/` 组件目录接入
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

Linux 单配置构建的可执行文件输出到 `install/bin`，共享库（包括 QXlsx、ZXing）输出到
`install/lib`，静态库输出到 `install/lib/release`；Debug 构建分别使用 `install/bin/debug`
和 `install/lib/debug`。设置 `DEP_ROOT` 可以替换 `install` 根目录，构建产物通过 CMake
自动生成的 RPATH 查找共享库。Windows 的 DLL 仍与可执行文件放在同一目录。
旧构建留在 `install/bin` 的 `.so` 文件不会自动删除，重新构建成功后可清理对应的旧文件。

若配置时提示找不到 PowerCommCore 或 PowerCommFoundation，默认框架目录是本仓库的同级目录，按
`powercommframework` 与更名前的 `powercommfoundation` 依次探测。例如，
`/home/epacs/Code/pointmatchguide/src/../../powercommframework` 指向
`/home/epacs/Code/powercommframework`。请将完整框架源码放在该处，或在原配置命令中追加
`-DPOWERCOMM_FRAMEWORK_SOURCE_DIR=/实际路径/powercommframework` 后重新配置。
其 `core/`、`foundation/` 目录均须包含 `CMakeLists.txt`；后者的 `3rdparty/zxing-cpp`
也须包含 `CMakeLists.txt`。
若 ZXing 源码单独存放，同时指定 `-DPMG_ZXING_SOURCE_DIR=/实际路径/zxing-cpp`。
依赖路径均保存在 CMake 缓存中；本次迁移前的默认框架、Core 与 ZXing 路径会在重新配置时自动更新，
显式配置的自定义路径则继续保留。后续再次更换自定义位置时需显式更新对应缓存值。

默认 `BUILD_TESTING=OFF`，全量构建只生成 `pointmatchguide` 及其必要依赖，不构建测试、诊断程序或编译回归目标，也不要求 Qt Test 模块。Qt Creator 中可在项目的 CMake 配置里将 `BUILD_TESTING` 设为 `OFF` 后重新配置。

已有构建目录如果曾开启测试，需要显式传入 `-DBUILD_TESTING=OFF` 重新配置；不必清理已有产物。临时只构建主程序时，无论测试开关如何设置，都可以指定目标：

```bash
cmake --build .build/release --target pointmatchguide --parallel
```

`OFF` 默认值不会覆盖已有缓存，单独执行 `cmake --build` 也不会应用配置预设里的缓存变量；必须先重新配置。使用 Windows 预设时，将上述构建目录换为 `.build/msvc2019-release`，或在 `src` 目录使用 `cmake --build --preset msvc2019-release` 保留工具链环境。

| 参数 | 默认值 | 用途 |
| --- | --- | --- |
| `CMAKE_BUILD_TYPE` | `Release`（仅单配置生成器） | 选择优化、调试信息及断言配置 |
| `POINTMATCH_ENABLE_TEST_SECURITY` | `OFF` | 测试验收安全流程：登录、首次改密、角色权限及操作/报告密码复核；与自动化测试构建开关独立 |
| `BUILD_TESTING` | `OFF` | 显式开启测试、协议诊断程序和编译回归目标；开启后需要 Qt Test |
| `DEP_ROOT` | 仓库根目录下 `install` | 产物输出根目录 |
| `POWERCOMM_FRAMEWORK_SOURCE_DIR` | 同级 `powercommframework`（兼容 `powercommfoundation`） | PowerCommFramework 源码根目录 |
| `POWERCOMMCORE_SOURCE_DIR` | 框架仓库的 `core` | PowerCommCore 组件源码目录；可单独覆盖 |
| `POWERCOMM_FOUNDATION_SOURCE_DIR` | 框架仓库的 `foundation` | QrTransfer、EquipmentIcons 与 Logging 组件源码目录；可单独覆盖 |
| `POWERCOMM_QXLSX_SOURCE_DIR` | `3rdparty/QXlsx` | PowerCommCore 主站点表解析和产品报表导出共用的 QXlsx 源码目录 |
| `PMG_ZXING_SOURCE_DIR` | Foundation 组件的 `3rdparty/zxing-cpp` | 固定 ZXing-C++ 2.3.0，启用二进制 QR 编码器 |
| `EXT_INC_DIR` | 仓库外共享 `inc` 目录 | 可选公共头文件目录 |
| `Qt5_DIR` / `CMAKE_PREFIX_PATH` | 平台探测值 | Qt 5 CMake 包位置 |

默认 Release 主程序位于 `install/bin/pointmatchguide[.exe]`。

## 测试

测试源码按生产模块镜像放在 `src/test/<module>`，模块目标清单位于 `src/test/cmake`；`src/test/tests.cmake` 仅按稳定顺序加载这些清单。顶层 CMake 在 `BUILD_TESTING=ON` 时启用测试。建议使用独立构建目录和产物目录，避免切换测试开关或覆盖日常主程序产物。

### 测试验收安全开关

日常构建默认 `POINTMATCH_ENABLE_TEST_SECURITY=OFF`：直接进入工程管理，隐藏账号菜单，
操作和报告导出免输密码，报告署名为“本地操作员”。报告封存和完整性校验保持启用。
需要验收登录、首次改密、角色权限及操作密码复核时，在 CMake 配置参数中添加
`-DPOINTMATCH_ENABLE_TEST_SECURITY=ON`；恢复日常模式设为 `OFF`，重新配置并编译。
Qt Creator 可在项目的 CMake 配置中设置同名选项。`BUILD_TESTING` 只控制自动化测试目标，
不会自动开启这些安全流程；已有账号、密码及配置库结构不受此开关影响。

此开关的独立回归可配置 `src/test/ui/operationauthorization`（Release，设置 Qt 路径），
显式构建 `pmg_dbmanagerlifecycle_test` 和 `pmg_operationauthorization_test`，
运行 CTest 筛选 `^(dbmanagerlifecycle|operationauthorization)$`；分别以开关 `OFF`、`ON`
验证日常免密、账号权限以及操作密码框的拒绝、取消和放行行为。


### 共享工程测试数据

同级仓库 `../powercommtestdata` 统一保存本项目与其他 PowerComm 工程复用的 SCD、RCD、CIM/E、点表和历史事件等工程样本，可用于导入、校验、映射重建、跨文件关联和大文件人工验证。选择样本时以该仓库 `archive_manifest.csv` 中的稳定 ID 和 `CurrentPath` 为准，并核对 SHA-256；不要把共享工程文件复制到本仓库的 `testfile/` 或测试目录，也不要写死开发机绝对路径。

本仓库已有的 `testfile/` 和 `src/test/` 夹具继续服务独立构建及可重复的自动化测试，并保持最小、合成或脱敏。需要共享样本的本地或集成验证应显式准备同级仓库；新增、归类、改名及测试用途统一在 `powercommtestdata` 中维护，并遵循其 README 与 `SAMPLE_INDEX.md`。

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
- 解析与校验：`historyeventparser`、`rcdparser`、`scdvalidator`、`scdversion`、`excelimportoffset`、`rcdimportoffset`、`networktoolvalidation`。
- Store 与映射：`pointmatchconfigstore`、`storeintegration`、`schemacontract`、`mappingrebuild`。
- Qt UI 与可复用控件：`uibusiness`、`modeslideshow`、`columnfilter`、`networktoolcontroller`。
- 软件支持：`support`（目标 `pmg_support_test`），覆盖日志 ZIP、文件范围和限额、PCQR/1 图像往返及漏帧恢复、暂停/关闭和帮助菜单。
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

Windows 打包需要 `windeployqt`、7-Zip 和 MSVC `dumpbin.exe`（从 PATH 或 Visual Studio 自动探测，也可传 `-Dumpbin <路径>`）。脚本读取主程序和 Qt 插件的 DLL 导入表，递归从程序输出目录及 Qt bin 收集实际依赖的 ZXing、QXlsx 等 DLL；SQL 驱动只保留产品使用的 QSQLITE，避免把 PostgreSQL/ODBC 等未使用驱动及其客户端依赖带入发布包。系统组件由 Windows 提供，VC 运行库本地部署，依赖缺失或检查失败时停止打包。Linux 优先使用 `linuxdeployqt`，否则尝试通过 `ldd` 收集依赖。两条路径都会先通过 `ldd` 收集主程序及其传递依赖中的工程私有库（包括 ZXing、QXlsx），按加载名称复制实体文件到 `bin/`；Qt、ZXing、QXlsx 即使安装在系统库目录也会收集，其余系统目录下的基础库与图形驱动仍由目标机提供。打包机主程序依赖缺失、运行库复制失败或 `linuxdeployqt` 失败时停止打包。Linux 打包机须安装 `fcitx-frontend-qt5`，脚本会把 Fcitx 输入上下文插件及 Qt5DBus/FcitxQt5 依赖收入发布包并在缺失时停止打包；目录包应通过根目录的 `run.sh` 启动，以设置私有 Qt 插件路径和输入法模块。61850 内核要求可执行文件与 `etc/` 保持发布包中的相对位置。

打包依赖收集可独立回归，无需构建或启动主程序：`bash src/test/packaging/linuxdependenciestest.sh`。Linux 配置测试时也会注册 CTest 用例 `linuxpackagingdependencies`（需要 Bash）。Windows 对应命令为 `powershell -NoProfile -ExecutionPolicy Bypass -File src/test/packaging/windowsdependenciestest.ps1`，CTest 用例为 `windowspackagingdependencies`。

打包脚本的可选构建步骤均显式指定 `--target pointmatchguide`，不会因构建目录启用了测试而顺带构建测试程序。

运行注意事项：

- IEC 61850 MMS 默认端口为 102；Linux 绑定特权端口时需要提升权限。
- GOOSE 使用二层原始套接字，当前仅支持 Linux，并需要 root 权限。
- IEC 104 常用端口为 2404，应确保网卡、路由和防火墙允许测试通信。
- `config.db` 位于 Qt 用户应用配置目录；工程数据位于工程目录的 `project.db`。

## 目录结构

项目按功能模块组织，而不是把所有共享代码集中到通用 Core。完整、权威的目录树和模块归属见 [架构说明：分层架构与目录映射](ARCHITECTURE.md#4-分层架构与目录映射)。

常用入口：

- `src/`：生产源码、模块化 CMake 清单、测试和工程文档。
- `database/`：SQLite 目标表结构与数据库设计。
- `packaging/`：Windows/Linux 发布打包脚本与辅助资源。
- `doc/`：面向用户、实施和运维的文档。
- `testfile/`：示例工程文件、测试样本和协议冒烟数据。
