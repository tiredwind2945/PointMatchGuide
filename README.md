# PointMatchGuide

面向变电站自动化联调、验收与对点测试的桌面工具。程序围绕“站内远动校核、主站模拟预验收、主厂站自动对点”三种已交付模式完成工程数据解析、点表映射、静态校验、通信仿真、动态对点、后台核对与报告导出；“顺序转发模式”已接入模式选择、RCD 同类型顺序持久化、遥信/遥测手动综合批次、本地 IEC 61850 模型更新、执行记录持久化和报告导出。Qt 6.8+ / QML 是唯一入口；独立工具和顺序自动转发不在产品范围内。

当前构建版本元数据为 `1.3.0`，由 `src/CMakeLists.txt` 注入应用及 Windows/Linux 包名。现场及目标平台发布验收仍需完成。

应用启动时由 CMake 的 `PROJECT_VERSION` 注入 `QCoreApplication::applicationVersion()`。进一步统一版本声明、构建来源与发布校验的待实施方案见 [版本管理设计](src/docs/演进方案/版本管理设计.md)，配套流程见 [版本管理使用说明](doc/版本管理使用说明.md)。

系统边界、分层职责、依赖方向和运行时设计见 [ARCHITECTURE.md](ARCHITECTURE.md)。

## 软件界面

五步工作流操作见[用户手册](doc/使用说明书.md)，交互演示见[网页原型](prototypes/README.md)。

数据导入页集中管理 SCD、RCD、主站点表和 CIME 文件，并展示各类点位数量及导入状态。

静态校验页汇总工程文件状态、单文件校验结果和跨文件一致性检查结果。

自动对点工作区提供模式切换、执行参数、任务控制、逐点状态和通信服务状态。

验收报告页汇总任务数量、成功率、逐点动作/复归/验收时间、验收人和异常明细。
当前 QML 的 Excel/PDF 导出默认以本地操作员署名；仅安全开关开启时复核当前用户口令。导出成功后生成 SHA-256 完整性清单并将报告设为只读。

Qt 6/QML 入口已启用常驻性能探针：每秒采样主线程延迟和 CPU/RSS，活动期按分钟汇总，空闲期每 10 分钟心跳，迟到达到 250 ms 写告警。性能文件保存于应用数据目录的 `logs/performance`，工程打开时卡顿告警也写入工程 `logs/performance`；可在“帮助 → 导出日志”中勾选导出，在运行日志的“性能”视图查看。独立 Qt 6 测试目标 `pmg_qt6performance_test` 对应 CTest 用例 `qt6performance`。

## 网页交互原型

交互原型位于 [`prototypes/v1/index.html`](prototypes/v1/index.html)，保留现有五步导航，并整合新版通道建立布局。可直接使用浏览器打开，运行说明与演示范围见 [原型说明](prototypes/README.md)。

## 核心能力

- 工程管理：创建、打开独立工程，编辑已关闭工程的信息和模式、确认删除工程目录，保存导入文件及通道配置。
- 数据导入：通过 PowerCommCore 解析 SCD、RCD、CIME 和主站 Excel 点表，由产品侧 Worker 编排异步入库。
- 点表映射：以 RCD 点为核心建立 `RCD 点 → SCD 点 → 主站点` 关联，四种点类型采用统一链路，支持自动重建和人工修正。
- 静态校验：校验单文件结构、字段约束及跨文件一致性，支持新旧 SCD/RCD 差异比较。
- IEC 104：通过 PowerCommCore 的 Client 门面完成总召、遥信/遥测接收及遥控/遥调处理。
- IEC 61850：通过 PowerCommCore 的 MMS/P61850 门面提供 SCD/CID 建模、Server、Report 和控制能力；MMS Server 支持单实例承载 A/B 双网，当前产品不启用 GOOSE。
- 61850 接收方网络：支持多远动机/后台列表；Windows/Linux 同网段单网 MMS 通过“保存并启动”统一保存 IED、接收方和可选 SNTP 对时装置配置，应用交换机接入方案，首次对时成功后再启动服务；Linux 复用本次授权在程序运行期间持续对时。通道页以受控事务原子应用 A/B 网络；服务运行后持续监测 A/B 链路及服务 IP，单腿故障显示网络降级并自动识别恢复。保留失败回滚与切换时的旧资源清理；Windows 使用 UAC、原生网络 API 和运行期归属记录。真实网卡应用、系统校时权限、Linux 隔离内核冒烟和三客户端现场联调仍需在目标环境验收。
- 站内远动校核：按映射逐点激励 IEC 61850 数据，核对 IEC 104 接收值、品质和时标，并可结合后台日志验证。
- 主厂站自动对点：接收主站侧 IEC 104 初始化和逐点数据，根据主站点表、RCD 和 SCD 映射更新 IEC 61850 模型。
- 后台验证：导入 CSV/TXT/XLSX 告警记录，与映射点表及测试结果比对。
- 结果输出：导出校验、文件差异、对点及后台比对结果，以及 Excel/PDF 验收报告。
- 日志中心：系统、报文、性能和全部视图按类型提供筛选、固定详情、暂停/恢复显示、复制及清空视图，每类独立保留最近 2000 条（另有内存上限）。窗口内可导出当前筛选 CSV，或按日期和全局/工程范围打包三类落盘日志 ZIP；性能诊断使用独立目录和写入队列，常驻探测主线程延迟、CPU/RSS，空闲时仅按 10 分钟写入全局心跳，工程目录保留卡顿及 IEC 61850 服务启动、Association 接入、总召和流量窗口等工程性能事件。
- 帮助菜单：提供离线文档中心、按当前步骤和模式定位的本页帮助（F1）、标准/浅色/深色主题选择，以及按日期选择全局/当前工程日志并导出 ZIP（可包含性能诊断文件）；文档中心支持八篇正文搜索及当前文章查找，软件内更新暂不可用。
- 已退役范围：独立工具、顺序自动转发、QR 日志发送、自定义 MMS 端口和关于窗口版本显示。

> IEC 103 当前不是主程序已交付能力。后续如需接入，应通过 PowerCommCore 的公共门面实现。

## 工作模式

| 模式 | 标识 | 本工具角色 | 主要能力 |
| --- | --- | --- | --- |
| 站内远动校核 | `station_remote_check` | 104 模拟主站 + 61850 装置模拟器 | 单机闭环动态校核和后台日志验证，默认模式 |
| 主站模拟预验收 | `master_station_simulation` | IEC 104 模拟主站 | 配合继保仪或真实装置实发点位，完成厂站侧预验收和记录 |
| 主厂站自动对点 | `master_station_point_match` | 104 接收 + 三表映射 + 61850 转发 | 接收主站侧初始化和逐点数据，完成厂站侧映射、转发、记录与报告 |
| 顺序转发模式 | `sequence_forwarding` | 遥信/遥测双 Tab 顺序转发 | 部分实现：提供遥信/遥测手动综合批次；顺序自动转发已退役；已支持 RCD 顺序更新、执行与尝试记录持久化及 Excel/PDF 报告；跳过、自动单点重发、全部置初值、复归和外部验收核对尚未交付 |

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
- 主厂站自动对点：主站侧 IEC 104 初始化赋值与逐点数据 → 本工具三表映射及按序转发 → IEC 61850 模型更新/报告 → 通信网关机或远动机。

## 使用流程

启动后先进入工程管理页。当前版本不提供独立工具或“全部应用”入口。成功打开工程后进入对应工作页面，打开失败留在管理页；取消或关闭工程管理页退出程序。

1. 新建工程并选择对点模式；顺序转发模式可按 RCD 同类型顺序预览并更新已映射的 IEC 61850 点，其余模式决定完整的必需文件、通信角色和页面组合。
2. 按当前模式导入 SCD、RCD、主站点表和可选 CIME 文件。主站模拟预验收只强制要求主站点表，RCD 为可选校验资料。
3. 执行文件及一致性校验，必要时人工修正映射。
4. 根据模式配置 IEC 104、IEC 61850 及可选的后台通道。
5. 启动对应工作台：站内远动校核、数据模拟页内的主站模拟预验收，主厂站 104 接收转 61850，或顺序转发手动批次。
6. 在报告页汇总当前模式允许的执行结果并导出只读 Excel/PDF；默认署名本地操作员，
   安全开关开启时复核当前账号密码。归档时同时保留同名 `.sha256.json` 完整性清单。

当前操作步骤见[使用说明书](doc/使用说明书.md)，开发契约见[QML 工作流说明](src/docs/运行契约/qml工作流契约.md)。

## 技术栈与依赖

- C++17、CMake、Qt 6.8+ / QML
- Qt：Quick、QuickControls2、QuickDialogs2、Core5Compat、Xml、Network、Concurrent、Sql、Svg；不依赖 Qt Widgets
- SQLite（Qt SQL/QSQLITE）
- QXlsx：由 PowerCommCore 统一集成，用于 XLSX 点表读取和报告导出；XLS 点表由其私有集成的 libxls 读取
- [PowerCommCore](../powercommframework/core)：统一提供 IEC 60870-5-104、IEC 61850
  Client/Server、文件传输、GOOSE，以及 SCD、RCD、CIME、主站 Excel 点表解析；lib60870-C、
  MMSLite/P61850 均由该核心封装和管理。
- [PowerCommFoundation](../powercommframework/foundation)：通过 `PowerComm::Logging` 提供公共日志运行时，不保存日志写盘器副本；产品不启用 QrTransfer、EquipmentIcons、Crypto、License 或 Updater。
- Qt6Core5Compat：保留工程文本解码兼容能力，使用 Qt 6 库。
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

- CMake 3.22 或更高版本、C++17 编译器，以及与所选 Qt 安装匹配的工具链。
- 唯一入口使用 Qt 6.8+，需要 Quick、QuickControls2、QuickDialogs2、Core5Compat、Svg、Sql、Concurrent、GuiPrivate/CorePrivate 和 QSQLITE 插件。
- 同级 `powercommframework/core` 及其第三方子模块；自定义位置使用 `PMG_QML_POWERCOMM_SOURCE_DIR`。
- PowerCommCore 的 QXlsx/libxls 依赖须完整；QXlsx 可用 `POWERCOMM_QXLSX_SOURCE_DIR` 指定。

### 默认 Qt 6/QML 构建

```bash
cmake -S src -B .build/qt6-release \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=OFF \
  -DCMAKE_PREFIX_PATH=/path/to/Qt/6.x/toolchain
cmake --build .build/qt6-release --target pointmatchguide --parallel
```

默认目标仍为 `pointmatchguide`，入口已切到 `src/app/qmlmain.cpp`。Release 程序输出到
`install/bin/pointmatchguide[.exe]`；Linux 共享库位于 `install/lib`，Windows DLL 与程序同目录。
单配置生成器默认 Release；Debug 使用 `install/bin/debug` 与 `install/lib/debug`。
`DEP_ROOT` 可覆盖产物根目录。Qt Creator 请选择 Qt 6 Kit，并使用对应的构建目录。已有可执行文件不会因修改源码自动更新，需由开发者重新配置和构建。

### GitLab 自动构建与 Nextcloud 发布

根目录 `.gitlab-ci.yml` 在默认分支（当前 `main`）推送或正式版本标签（如 `v1.3.0`）推送后自动执行 Linux Release 构建、打包及 Nextcloud 上传。标签必须与 `src/CMakeLists.txt` 的版本完全一致，否则构建失败。Windows 包继续使用下文的本地打包入口。

流水线沿用旧 Docker Runner 标签 `qt5-ubuntu20`，实际构建环境为 Qt `6.10.3` / GCC 10 / Ubuntu 20.04 镜像 `local/qt-builder:6.10.3-pointmatchguide-ubuntu20.04`；标签名称不表示使用 Qt 5。镜像基于现有 `local/qt-builder:5.15.2-6.10.3-ubuntu20.04`，其中 Qt 6 SDK 可在 glibc 2.31 上运行。`packaging/cisetup.sh` 检查完整 SDK，并补齐 ccache、回归和 Xvfb 启动验证工具。首次准备、更换 Runner 主机或升级此构建镜像时，在 Runner 的 Docker 主机执行：

```bash
docker build -f packaging/ciimage.dockerfile \
  -t local/qt-builder:6.10.3-pointmatchguide-ubuntu20.04 packaging
```

准备镜像需要访问 Ubuntu 软件源。已有其他完整 Qt 6 Runner 时可在 GitLab CI/CD Variables 覆盖 `BUILD_RUNNER_TAG`、`BUILD_IMAGE`、`QT_ROOT` 与 `QT_VERSION`；SDK 必须具备前置条件中的模块和工具，且 SDK 与程序均须满足 Ubuntu 20.04 x86_64 / glibc 2.31 基线。高版本 glibc 编译的 Qt 库不能通过仅打包 C++ 运行库兼容旧系统，须使用低基线 SDK 重新编译。

`packaging/cibuild.sh` 将 PowerCommFramework 检出到任务私有 `.build/ci-framework`，使用固定提交 `e62c12cbd74a07c192d03790c84149305f4bea47`（`codex/qt6-legacy`），仅检出 Core 与 Foundation，并在 GitLab 支持时按需下载文件内容，仅显式构建 `pointmatchguide`。该提交包含产品所需的日志批次订阅及存储状态接口。升级依赖须核验后修改 `POWERCOMM_FRAMEWORK_REF`。构建中间文件与程序输出均在 `.build/ci-*`，不占用本机构建产物。默认按 Runner 可用 CPU 数并行编译；安装 ccache 的构建镜像会通过 GitLab Cache 复用编译结果，缓存按 Qt 版本、GCC 10 和依赖提交隔离，首次构建仍需填充缓存。旧镜像缺少 ccache 时构建会继续执行并提示重建镜像。构建前自动执行 `linuxpackagingdependencies`、`linuxqmlpackaging`、`linuxreleasepipeline`、`linuxpackagingabi` 四项回归。打包时部署 C++ 运行库及 Qt XCB 所需的 `libxcb*`、`libxkbcommon*` 依赖，最终依赖校验要求从包内解析，不能由构建机预装库掩盖缺失。全部 ELF 的 glibc 要求不得高于 2.31，C++ 符号版本均须由包内运行库提供。构建完成后使用 Xvfb 启动实际 `.run`，确认 QML 主窗口显示并正常关闭；任一步失败均阻止上传。

GitLab 的 **Settings → CI/CD → Variables** 沿用原有配置：

| 变量 | 用途 |
| --- | --- |
| `GITLAB_DEPENDENCY_USER`、`GITLAB_DEPENDENCY_PASSWORD` | 成对配置，用于读取同 GitLab 的 PowerCommFramework；密码设置为 Masked，不能写入仓库 |
| `NEXTCLOUD_PASSWORD` | 原 Nextcloud 用户的应用密码，设置为 Masked |
| `NEXTCLOUD_USER`、`NEXTCLOUD_DAV_URL` | 已保留旧默认用户及“07 产品发布/对点/厂站侧”DAV 目录，可按实际环境覆盖 |
| `BUILD_JOBS` | 编译并行数，默认 `auto`（Runner 可用 CPU 数）；内存不足时可覆盖为较小正整数 |

未配置依赖账号时可使用 `CI_JOB_TOKEN`，需先在 PowerCommFramework 的 Job token permissions 中允许本项目读取。Protected 变量仅在受保护分支/标签可用；使用 `v1.3.0` 发布时须保证该标签能读取发布凭据。Nextcloud 目标目录需已存在。

成功产物仅为 `package/PointMatchGuide_1.3.0.run`，GitLab 保存 7 天。`packaging/cipublish.sh` 在上传前核对包名版本及非空产物，随后按旧规则直接上传到指定 DAV 目录；同版本再次推送会更新同名文件。上传成功后清理此前为该包上传的同名 `.run.sha256` 附件，工程人员只需下载 `.run`。上传或旧附件清理失败会使发布任务失败，构建产物仍可从 GitLab 下载；修复配置后重试发布任务即可。需要保留正式发布记录时，在发布提交上创建并推送与产品版本一致的标签：

```bash
git tag -a v1.3.0 -m "PointMatchGuide 1.3.0"
git push origin v1.3.0
```

标签记录源码版本；完整程序来源校验仍属于上文的版本管理规划。

Linux 本机只保留 `install/bin/build.sh` 构建入口，在该目录运行 `./build.sh`。脚本默认自动选择 `~/Qt/6.*/gcc_64` 下版本最高的 Qt 6，使用独立 `.build/linux-qt6-release` 目录，只构建主程序目标。也可设置 `QT6_ROOT`、`Qt6_DIR` 或 `CMAKE_PREFIX_PATH` 指定 Qt 6.8+；`BUILD_JOBS` 控制并行数。`./build.sh --dry-run` 仅打印命令，不配置或构建。该本机脚本随 `install/` 被 Git 忽略。

`PointMatchGuideQml` 配置命名空间用于保存主题、最近工程和本机报告审计。

默认 `BUILD_TESTING=OFF`；显式开启后仅注册 Qt 6 测试。

| 参数 | 默认值 | 用途 |
| --- | --- | --- |
| `CMAKE_BUILD_TYPE` | `Release`（仅单配置生成器） | 选择优化、调试信息及断言配置 |
| `POINTMATCH_ENABLE_TEST_SECURITY` | `OFF` | 测试验收安全流程：登录、首次改密、角色权限及操作/报告密码复核；与自动化测试构建开关独立 |
| `BUILD_TESTING` | `OFF` | 显式开启自动化测试；需要 Qt Test |
| `DEP_ROOT` | 仓库根目录下 `install` | 产物输出根目录 |
| `PMG_QML_POWERCOMM_SOURCE_DIR` | 同级 `powercommframework/core` | PowerCommCore 源码位置 |
| `PMG_QML_FOUNDATION_SOURCE_DIR` | 所选 Core 同级的 `foundation` | Foundation Logging 源码位置 |
| `POWERCOMM_QXLSX_SOURCE_DIR` | PowerCommCore 默认位置 | 主站点表解析和产品报表导出共用的 QXlsx 源码目录 |
| `CMAKE_PREFIX_PATH` | 用户指定 | Qt 6.8+ 安装位置 |

默认 Release 主程序位于 `install/bin/pointmatchguide[.exe]`。

## 测试

### Qt 6 / QML 工作流

默认 `pointmatchguide` 现使用 Qt 6/QML 入口，以 `prototypes/v1` 为视觉与交互基准。
Qt 6/QML 步骤按已导入文件、当前模式的页面数据条件和已保存报告数据开放；主厂站对点有主站点位即可进入第四步维护合成子信号绑定，开始转发仍检查可执行映射。空工程可提前配置通道，其他受限步骤显示缺少条件，历史报告可独立查看。页面准入与开始执行分开检查，数据变更会重新计算可用状态。
当前实现五步导航、主题切换及独立主题设置保存，并支持工作模式轮播、新建工程、最近工程管理、已关闭工程信息编辑与目录删除、只读打开工程、刷新导入文件总览和查看文件信息；文件查看支持当前筛选点表 Excel 导出、原始 RCD 合成表达式和 SCD IED 元数据；QML 新建先确认模式，再必选 SCD 自动读取工程信息，实际导入成功后才发布并打开工程；已接入 SCD、RCD、主站 XLS/XLSX 点表及 CIME 导入与替换，支持 IED 选择、点号偏移确认和事务写库。静态校验已接入真实文件规则及跨文件一致性检查，支持范围总览、筛选与问题详情。通道页已接入四路 104、61850 网络方案、MMS 服务启停及 SNTP；数据模拟已接入站内远动校核及后台日志验证（导入、比对、持久化及 Excel 明细导出），站内报告已支持最近结果汇总、筛选、Excel/PDF 封存导出及本机审计校验；主站模拟已支持接收监视、工程导入点表、总召及遥控/遥调，主厂站自动对点已接入初始化赋值和逐点数据的 104 接收映射转发及执行报告；顺序转发已接入遥信/遥测手动综合批次、合成子信号选择、执行及尝试记录和历史批次报告，顺序自动转发已退役。顶部运行日志已接入系统、报文和性能流，支持分类筛选、固定详情、暂停显示、复制及清空视图，并在窗口内导出筛选 CSV 或落盘文件 ZIP，日志按原分类落盘，写盘异常在窗口明确提示；帮助菜单已支持文档中心、主题选择和按日期选择日志并导出本地 ZIP，二维码导出已退役。入口切换不表示所有功能迁移或发布验收完成。

新建工程选择 SCD 和工作台导入工程文件共用最近选择的源目录；目录会在下次打开文件选择框及重启后继续使用。工程创建或文件导入成功后显示“导入成功”提示。
新建工程在读取 SCD 后可查看解析摘要并选择要导入的 IED；重新导入前显示新旧文件与已知点数，CIME 的新记录数在解析后确定。

工作台“帮助 → 主题”保留三种主题的即时切换、当前项勾选及重启记忆。“帮助 → 本页帮助”（F1）按五步工作流和当前工程模式定位文章、章节。“帮助 → 文档中心…”以独立非模态窗口提供可滚动目录、章节定位、全文搜索、当前正文查找、文章互链和正文选择复制；未打开工程时可从工程管理页的“使用说明”按钮访问。独立“搜索全部文档”入口检索八篇正文，结果显示文章、章节和摘要，点击定位命中词；Ctrl+F 保留当前正文查找。八篇内置文档随工作流 QRC 离线交付，直接复用 `doc/` 中的[使用说明书](doc/使用说明书.md)、[站内远动校核指南](doc/站内远动校核使用指南.md)、[主站模拟预验收指南](doc/主站模拟预验收使用指南.md)、[主厂站自动对点指南](doc/主厂站自动对点使用指南.md)、[顺序手动转发指南](doc/顺序手动转发使用指南.md)、[104 字段速查](doc/104字段速查.md)、[61850 MMS 字段速查](doc/61850字段速查.md)及[常见问题](doc/常见问题.md)，不维护第二份正文。
需要 Qt 6.8 以上的 Quick、QuickControls2、QuickDialogs2、Svg、Sql、Concurrent 及 QSQLITE 插件；解析复用同级 `powercommframework/core` 的 `PowerComm::Data`，可通过 `PMG_QML_POWERCOMM_SOURCE_DIR` 指定源码位置；默认入口启用 Qt 6 数据解析、QXlsx/libxls、IEC104、LEGACY IEC61850Server 及 TimeSync；QXlsx 还需要所选 Qt 版本的 GuiPrivate 开发组件。打包入口已迁到 Qt 6；Windows 原生部署及目标发行版验收仍需完成。
迁移边界和后续步骤见 [迁移验证记录](src/docs/验收记录/qt6qmlmigration.md)。

两种模式共用模式感知通道页：主厂站对点只配置一个主站对点模块地址（模块提供 IEC 104 Server，本工具作为 Client），并启动本工具 61850 Server；顺序转发只显示 61850 通道。站内远动校核和主站模拟预验收可增删一到四个 104 远动机通道，删除须停止通信且无活动任务，至少保留一个。MMS 会话诊断按钮暂时隐藏；执行中的批次冻结配置，停止通信须先结算在途更新并保存记录。结果仅代表本地模型处理，不代替外部验收。

Qt 6 主站模拟人工预验收在数据模拟页完成，同时接收通道页全部启用的 1～4 路 104 Client，按类型/IOA 校核值、品质和时间窗；控制命令仍只发送到当前通道。支持工程主站点表基准、接收与命令回执记录、通过/失败/未测人工确认及 Excel/PDF 批次报告。静态校验页提供文件/一致性结果导出、SCD/RCD 历史版本比较和人工映射新建、编辑、重置、确认/取消。点表仅在数据导入页加载并保存；接收监视和预验收统一读取工程主站点表，RCD 仅用于配套校验，接收数据不会自动判为通过。


本次迁移专项验证：

```bash
cmake --build .build/qmlshelltests --target pmg_qmlpointmatchmodes_test pmg_qt6masterstationengine_test pmg_qt6sequenceengine_test
ctest --test-dir .build/qmlshelltests -R '^(qmlpointmatchmodes|qt6masterstationengine|qt6sequenceengine|qt6sequencepolicy)$' --output-on-failure
```

日志 ZIP 归档使用 Qt 私有接口，Qt 6 构建环境需安装与运行库版本一致的 GuiPrivate/CorePrivate 开发组件。
全局日志默认保留最近 30 个日历日，可在应用配置目录的 `logging.ini` 中设置 `[storage] retentionDays=30`（0 禁用，范围 0–3650）；工程日志随工程保留。104 日志记录带端点、连接代次和采集时间的实际 I/S/U APDU。ZIP 以文件身份和长度校验刷新快照，轮转替换后须刷新重试。

统一运行日志窗口需要同级 PowerCommFramework 的 `publishAllStreams`、`entriesLogged`、`lastEntrySequence` 和写盘健康状态公共接口；共享框架修改需与产品一起同步。日志专项验证：

```bash
cmake --build .build/qmlshelltests --target pmg_qmllogging_test pmg_qmllogexport_test pmg_qt6performance_test
ctest --test-dir .build/qmlshelltests -R '^(qmllogging|qmllogexport|qt6performance)$' --output-on-failure --no-tests=error
```


框架独立测试不配置或构建主程序，在仓库根目录执行（替换 Qt 安装位置）：

```bash
cmake -S src/test/ui/qmlshell -B .build/qmlshelltests -DCMAKE_PREFIX_PATH=<Qt6安装目录>
cmake --build .build/qmlshelltests --target pmg_qmlshell_test pmg_qmlengineeringworkflow_test pmg_qt6schemacontract_test pmg_qt6pointtablestore_test pmg_qmlengineeringimport_test pmg_qt6legacyxls_test pmg_qmlvalidation_test pmg_qt6coherence_test pmg_qmlnetwork_test pmg_qmlsimulation_test pmg_qmlbackendverification_test pmg_qmlreport_test pmg_qmlprojectmanagement_test pmg_qmlfilecontent_test pmg_qmlmastercommand_test pmg_qmllogging_test pmg_qmllogexport_test
ctest --test-dir .build/qmlshelltests -R '^(qmlshell|qmlengineeringworkflow|qt6schemacontract|qt6pointtablestore|qmlengineeringimport|qt6legacyxls|qmlvalidation|qt6coherence|qmlnetwork|qmlsimulation|qmlbackendverification|qmlreport|qmlprojectmanagement|qmlfilecontent|qmlmastercommand|qmllogging|qmllogexport)$' --output-on-failure
```

步骤准入专项回归：

```bash
cmake --build .build/qmlshelltests --target pmg_qmlworkflownavigation_test pmg_qmlservicestartupnavigation_test pmg_qmlshell_test
ctest --test-dir .build/qmlshelltests -R '^(qmlworkflownavigation|qmlservicestartupnavigation|qmlshell)$' --output-on-failure --no-tests=error
```

通道页主动启动后，当前模式所需服务全部就绪且资料满足步骤准入时，自动进入数据模拟一次。失败、取消、主动离页或返回通道页不会触发重复跳转；进入页面后仍须手动开始任务。`qmlservicestartupnavigation` 覆盖实际 104 握手、单次导航和异常输入；Linux 另以本地临时监听句柄验证四模式的服务就绪、61850 启动失败/取消及两种启动顺序，不修改系统网络。

主题菜单及离线文档中心专项回归（八篇正文与内链、四模式 SVG 流向图、排版与字号调节、滚动目录、正文滚轮与触摸板、长文章节定位、五步四模式本页帮助及 F1、全文搜索和结果定位、Ctrl+F 正文查找、无工程入口与窗口关闭）：

```bash
cmake --build .build/qmlshelltests --target pmg_qmlshell_test pmg_documentationstate_test pmg_documentationnavigation_test pmg_markdowndocumentstyle_test
ctest --test-dir .build/qmlshelltests -R '^(qmlshell|documentationstate|documentationnavigation|markdowndocumentstyle)$' --output-on-failure
```

### 现有业务测试

测试源码按生产模块镜像放在 `src/test/<module>`，模块目标清单位于 `src/test/cmake`；`qmltests.cmake` 加载共享业务与打包测试清单。顶层 CMake 在 `BUILD_TESTING=ON` 时启用测试，QML 回归复用共享工作流编译对象及资源。建议使用独立构建目录和产物目录，避免切换测试开关或覆盖日常主程序产物。

### 测试验收安全开关

日常构建默认 `POINTMATCH_ENABLE_TEST_SECURITY=OFF`：直接进入工程管理，隐藏账号菜单，
操作和报告导出免输密码，报告署名为“本地操作员”。报告封存和完整性校验保持启用。
Qt 6/QML 入口支持安全流程。需要登录、首次改密、角色权限及操作密码复核时，在 CMake 配置参数中添加
`-DPOINTMATCH_ENABLE_TEST_SECURITY=ON`；恢复日常模式设为 `OFF`，重新配置并编译。
Qt Creator 可在项目的 CMake 配置中设置同名选项。`BUILD_TESTING` 只控制自动化测试目标，
不会自动开启这些安全流程；已有账号、密码及配置库结构不受此开关影响。

QML 安全模式首次建立配置库时创建 `admin`，初始密码为 `admin123`，首次登录必须改为至少 10 位且同时含字母和数字的新密码。管理员可管理账号、查看安全审计；操作员可导入、校验、通信、对点和签署报告；只读用户只能查看。敏感操作弹窗复核当前账号密码，授权仅用于本次操作。退出账号前须关闭工程并结束相关任务；QML 使用自己的 `PointMatchGuideQml` 配置目录。

Qt 6 账号回归使用独立入口 `src/test/ui/qmlshell`，在单独测试目录配置 `-DPOINTMATCH_ENABLE_TEST_SECURITY=ON`，显式构建 `pmg_qmlaccount_test` 并运行 `ctest -R '^qmlaccount$' --output-on-failure`；另一个 `OFF` 目录验证本地模式及原工作流。无需构建或运行主程序。

### 共享工程测试数据

同级仓库 `../powercommtestdata` 统一保存本项目与其他 PowerComm 工程复用的 SCD、RCD、CIM/E、点表和历史事件等工程样本，可用于导入、校验、映射重建、跨文件关联和大文件人工验证。选择样本时以该仓库 `archive_manifest.csv` 中的稳定 ID 和 `CurrentPath` 为准，并核对 SHA-256；不要把共享工程文件复制到本仓库的 `testfile/` 或测试目录，也不要写死开发机绝对路径。

本仓库已有的 `testfile/` 和 `src/test/` 夹具继续服务独立构建及可重复的自动化测试，并保持最小、合成或脱敏。需要共享样本的本地或集成验证应显式准备同级仓库；新增、归类、改名及测试用途统一在 `powercommtestdata` 中维护，并遵循其 README 与 `SAMPLE_INDEX.md`。

共享规则与 Store 测试也接入 `src/test/ui/qmlshell` 的 Qt 6 独立入口。目标和 CTest 名称以 `src/test/cmake/qmltests.cmake`、`src/test/cmake/qt6coretests.cmake` 为准；`ctest` 不会编译测试程序。只构建并运行本次改动涉及的目标和用例，示例见 [测试目录说明](src/test/README.md)。

## 打包与运行

打包脚本面向默认 Qt 6.8+ / QML 的 Release 产物。先按上文配置生产构建目录；脚本从其 `CMakeCache.txt` 读取 Qt SDK、`DEP_ROOT` 和产品版本，校验产物位置，仅接受与 Qt 6 SDK 匹配的 Release 构建。默认输出位于仓库 `dist/`。

```powershell
# Windows：复用 .build/qt6-release，生成单文件自解压程序
.\packaging\package_windows.bat

# 指定构建目录，先构建主程序再打包
.\packaging\package_windows.bat -Build -BuildDir .build/qt6-release

# 输出目录包及 ZIP
.\packaging\package_windows.bat -Directory
```

```bash
# Linux：复用 .build/linux-qt6-release，生成单文件 .run
bash packaging/package_linux.sh

# 指定构建目录，先构建主程序再打包
bash packaging/package_linux.sh --build --build-dir=.build/linux-qt6-release

# 输出目录包
bash packaging/package_linux.sh --dir
```

Windows 需要同一 Qt SDK 的 `windeployqt` 和 MSVC `dumpbin.exe`，单文件包还需要 7-Zip；`-QtBin`、`-SevenZip`、`-Dumpbin` 可指定工具路径。`windeployqt --qmldir` 扫描产品 QML，随后递归检查主程序、QML 和 Qt 插件的 DLL 导入，收集工程私有库及本地 VC 运行库；SQL 驱动只保留 QSQLITE。

Linux 需要 Bash、Python 3、`ldd`、`readelf` 和同一 Qt SDK 的 `qmake` / `qmlimportscanner`。`--qt=<Qt安装根>` 可显式指定 SDK。脚本扫描 `src/ui/qml` 和共享 QML 控件的导入，复制外部 QML 模块及其运行资源，并递归收集主程序、QML 插件及平台、SVG、QSQLITE 等插件的动态依赖，输入法默认部署同一 SDK 的 IBus / Compose；需 Fcitx 时使用 `--input-method=fcitx` 并安装匹配的 Qt 6 插件。

Linux 包以 Ubuntu 20.04 x86_64 / glibc 2.31 为基线，随包提供 C++ 运行库及 Qt XCB 所需的 `libxcb*`、`libxkbcommon*` 库，包括 `libxcb-cursor.so.0` 及其传递依赖；Qt Core 使用的 PCRE2 16 位运行库也随包提供。目标机不必另装这些库。系统 glibc、X11 服务和图形驱动仍由目标机提供。打包时的 ABI 检查会拒绝超出基线的主程序或插件，不能用新系统编译产物替代低基线构建。流水线额外执行 `packaging/linuxsmoketest.sh <发布包.run>`，需要 Xvfb、X11 工具和 xdotool。

两端通过 `qt.conf` 定位包内 Qt 插件和 QML 模块，依赖缺失或 SDK 混用时停止打包，失败保留已有发布产物。Linux 目录包通过根目录 `run.sh` 启动，以定位包内共享库及输入法；`.run` 在临时目录解压后启动并清理。61850 内核要求可执行文件与 `etc/` 保持包内相对位置，且 `etc/` 可写。系统基础库和图形驱动由目标系统提供，发布包仍须在目标平台验收。

Windows 启动仍尊重用户设置的 Qt/QML 环境变量；运行发布包前应清除指向其他 Qt SDK 的插件及 QML 导入路径。Linux 启动器覆盖这些开发路径，继承的输入法未部署时回退到包内默认输入法。

打包脚本的可选构建步骤均显式指定 `--target pointmatchguide`。脚本回归使用模拟构建缓存、SDK 和依赖工具，不构建或启动主程序：

```bash
cmake -S src/test/packaging -B .build/packagingtests
ctest --test-dir .build/packagingtests -R '^(linuxpackagingdependencies|linuxqmlpackaging|linuxreleasepipeline|linuxpackagingabi)$' --output-on-failure --no-tests=error
```

Windows 对应命令为 `powershell -NoProfile -ExecutionPolicy Bypass -File src/test/packaging/windowsdependenciestest.ps1`，CTest 用例为 `windowspackagingdependencies`，完整入口模拟回归为 `windowsqmlpackaging`（`windowsentrypointtest.ps1`）；Qt 6 测试配置也按平台注册这些打包用例。

运行注意事项：

- IEC 61850 MMS 默认端口为 102；Linux 绑定特权端口时需要提升权限。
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

默认 Qt 6/QML 的主站模拟模式现提供会话级 104 接收监视（遥信/遥测、筛选、质量码、时标、总召）及人工预验收；点表只能在数据导入页导入，接收页和预验收自动读取已保存的工程主站点表及偏移，不提供临时加载或来源切换，RCD 仅作可选校验资料。已有工程支持无 SCD 导入主站点表及 RCD；遥控/遥调支持预置、执行及撤销，已接入原始报文与事件筛选、104 对时、TESTFR 及链路复位，网络页按模式显示对应通道，详见 [QML 工作流运行契约](src/docs/运行契约/qml工作流契约.md)。

### 人工预验收中断继验

在模拟主站人工预验收面板选择未完成批次，重连所有参与通道后点击“继续所选批次”。文件版本、点表、参与及控制通道、比对参数必须与原批次一致。已有确认保留；继续确认前须重新同步发点，遥控/遥调需重新执行取得回执。报告追加保留中断和恢复记录。该能力限于人工预验收。

### 普通遥信自动策略

在“站内远动校核”数据模拟页筛选并勾选一个或多个普通遥信，连接全部启用的 104 通道及目标 IED，设置阶段保持和超时时间，点击“执行 0→1→0”。每阶段等待 MMS 实际更新回执及所有通道的新反馈，只有三个阶段全部通过才判为 PASS。初始 0 也必须上送，旧值不能替代。三个阶段均须完成稳定保持，最终复归不会一收到反馈就判通过。保持期间发生值回跳、品质或时标异常会中断并保留证据；同值正常上送不延长保持。

超时、断线或停止后不会自动复归。核实现场状态后，可在批次列表选择原批次并点击“继续所选批次”：保留已通过点，从首个未通过点重新执行完整序列。使用原点集和参数，当前筛选不改变继验范围；原文件版本、映射和通道须一致。保存失败时使用“重试策略保存”，成功收口后再继验。Excel/PDF 提供逐阶段、逐通道过程证据。批次按点号顺序执行，任一点未通过就停止后续发点；保存失败保持工程占用。主动序列支持普通点正极性及取反，合成和通信中断信号不通过该入口执行。

### 延时自动复归验收

在站内远动校核页勾选一个或多个普通遥信，将“遥信策略”切换为“延时自动复归”，填写预期延时、允许偏差、通道时差上限、稳定保持和观察超时。工具先按极性确认初始输出（正 0／反 1），再置 MMS 输入为 1 并观察远动自行复归。观察超时须覆盖延时、偏差和稳定保持，并为反馈传输留出时间。

自然复归结论保存后，工具单独清理输入为 0；清理反馈不会补足自然复归证据。停止或断线后请核实现场输入状态。报告按通道列出持续时间、偏差及计时依据，并单独记录清理结果；无成对协议时标时使用本机单调时钟，结果包含传输延迟。

### 合成遥信逻辑验证

在站内远动校核页选择“合成逻辑”和目标合成点。RCD 导入时保存原公式；支持 2～6 个唯一、可映射到 SCD ST 遥信的布尔输入，以及 `!`、`&/&&`、`|/||`、`=/==/!=`、括号和 0/1 常量，可引用嵌套生成量。支持按 RCD 极性对根公式最终输出取反；不支持算术、比较大小、函数及与延时自动复归混用；不可执行的点显示原因。

策略遍历全部输入组合，每次只改变一个输入，结束时回到全零输入（输出不一定为零）。初始化逐项写入并等待实际回执，每个组合自动向全部参与的 104 通道发起总召，必须收到本轮目标点且各路总召成功结束，输出不变也不会沿用旧反馈。总召忙碌、缺点、失败或超时会中断。总召返回的未变化点可保留原时标，不作为本轮变位时间。保持期间持续检查输出，报告保存原公式、输入写入及各通道结果。

停止、断线或失败后不会自动恢复输入。核实现场状态后通过原批次继验，从全零输入重新验证；公式、映射、文件或通道变化时拒绝继验。本次支持一次选择一个合成点。

### 取反遥信验收

勾选具有唯一 SCD 映射的普通遥信，执行“0→1→0”；工具按 RCD 极性自动校核，正极性期望输出 0→1→0，取反期望输出 1→0→1，支持同批逐点执行。末态 MMS 输入为 0，取反输出应为 1。各阶段仍要求全部参与通道新反馈和稳定保持，极性改变后不能继续旧批次。报告明确列出输入、期望输出及实际反馈。

RCD 极性支持 Positive/Negative 或 0/1，未知值拒绝导入。此前版本可能将 Negative 文本误存为正极性，使用取反验收前应从原 RCD 重新导入并确认点表。取反点支持延时自动复归：先确认输出 1，置 MMS 输入为 1 后观察输出动作 0、自然复归 1；观察期间输入保持 1，结论保存后才独立清理输入。实际反馈不会被翻转后写入报告。合成输出取反通过“合成逻辑”入口执行，点名旁标识“输出取反”；输入与原公式不改动，报告同时列出公式原值和最终期望输出。输出极性变化后不能继续旧合成批次。

站内远动校核新增“通讯中断”和“遥测自动”：前者使用全部可执行正极性 Gate A/B 网络告警点，先全部中断、逐点恢复、最后全点正常校核；后者使用勾选遥测，先全零、按 RCD 点号加偏移设置、最后全点复核。均支持 1～4 个启用 104 通道总召校核、稳定保持、保存失败重试、冻结依据继验及 Excel/PDF 过程证据。停止不自动恢复网络/值；继验先重建已验证全点状态。详情见使用说明书与 QML 工作流契约。

站内远动校核“主动 0→1→0”入口现采用全点遥信流程：全点输入清零/全通道总召 → 依点号逐点动作与复归 → 独立全点最终总召；支持取反输出。历史逐点批次仍按原策略继验。普通对点间隔可设 10～300000 ms，使用精确定时器；这不是现场时间精度认证。

版本比较新增监控信息表 XLS/XLSX，RCD 覆盖四遥及合成公式，SCD 包括 IED A/B 地址变化。比较文件内容变化时生成当前已通过映射与人工预验收点的保守重验候选清单，可随完整差异导出；历史结果不被比较操作改写。保守清单可能多列点，不宣称已精确计算全部转发依赖。

顶部工具栏右侧的 **工具与服务** 图标打开紧凑服务列表，选择 **SFTP 文件传输** 进入独立操作窗口，五个工作流页面均可使用。关闭窗口保留输入与结果，在途传输继续；顶部显示执行中或失败提示，可重新打开查看结果或取消。工程操作、对点或相关导出占用，以及账号不可操作时，“开始传输”禁用并说明原因。依赖系统 OpenSSH `sftp`（Windows 需安装 OpenSSH 客户端），须预先配置可信 `known_hosts` 与密钥/SSH Agent；不存储密码、不自动接受未知主机。下载到新本地文件，随后通过既有导入流程校验；上传记录/报告到随机新建批次目录，附 SHA-256 传输摘要，已有报告封存清单一并上传并先校验冻结副本。失败/取消不发布本地半成品，远端可能留有不完整批次目录。测试目标 `pmg_sftptransfer_test`、`pmg_qmlshell_test` 对应 CTest 用例 `sftptransfer`、`qmlshell`；进程契约与界面回归不代表已与现场服务器联调。

本轮范围：两组人员并行验收按用户要求暂不实现；告警直传等待具体协议/报文或文件样例。255 台 IED 并行、遥信分辨率、遥测精度、对时精度、网口数量和第三方安全认证仍需目标设备现场验证，不以功能实现或离屏测试判定达标。

静态校验和版本差异记录的 XLSX 导出已接入只读封存、SHA-256 清单与本机审计校验，安全模式需口令签署。报告总数包含未执行合成点和 Gate 通讯点；全点与合成策略从各通道收到本轮目标点总召样本起连续监视，等待其他通道期间的异常反馈也会中断验收。

版本重验已接入导入和验收结果事务：新版本自动建单、未完成任务延续、新结果更新状态，版本比较页可刷新/封存导出台账，报告展示未完成任务。范围仍为保守覆盖。SFTP 下载已增加传输前磁盘预算、传输中容量/空间检查及 Linux 子进程文件大小硬限制；Windows 的周期检查允许终止前短暂超限。
