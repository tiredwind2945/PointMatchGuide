# PointMatchGuide 架构说明

本文档是 PointMatchGuide 的统一架构入口，也是系统边界、分层职责、依赖方向、运行时模型、数据边界和主要设计决策的系统级权威来源。`AGENTS.md` 只保留 AI 执行约束和少量高风险架构红线；文末链接的专题文档在各自范围内说明协议、业务页面和模块实现细节，但不得覆盖本文定义的系统级边界。

开发规范、命名规则和代码生成约束见 [AGENTS.md](AGENTS.md)；项目功能、构建与使用入口见 [README.md](README.md)。

Qt 6.8+ / QML 是唯一应用入口。独立工具、顺序自动转发及 QR 日志发送不在产品范围内。

状态约定：文中的“当前”“已实现”和“支持”表示现有能力；“待完善”“后续”和“演进”表示目标状态，不得据此假定对应实现已经存在。

## 1. 系统定位

PointMatchGuide 是部署在变电站厂站侧的自动化联调与验收工具。它通过解析工程文件、构建跨协议点表映射、模拟通信端点并核对运行结果，降低人工逐点测试的工作量。

系统的主要外部参与者包括：

- 通信网关机或远动装置：在 IEC 61850 与 IEC 104 之间采集、转换和转发数据。
- 监控后台：接收厂站数据并导出历史事件或告警记录。
- 调度主站或外部自动对点系统：在正式联调场景中承担主站侧任务和结果判定。
- 工程文件：SCD、RCD、CIME、主站 Excel 点表及后台历史事件文件。

## 2. 系统上下文

```text
                         调度主站 / 外部自动对点系统
                                      │
                                      │ 调度数据网 / 任务协同
                                      ▼
┌─────────────────────────────────────────────────────────────┐
│                      PointMatchGuide                        │
│                                                             │
│  A 网：IEC 104 Client              B 网：IEC 61850 Server   │
│  模拟调度主站                      模拟保护/测控 IED          │
│                                                             │
│  C 网：导入或获取监控后台告警记录并核对                       │
└───────────────┬──────────────────────────┬──────────────────┘
                │                          │
                │ IEC 104                  │ IEC 61850 MMS
                ▼                          ▼
             ┌────────────────────────────────┐
             │      通信网关机 / 远动装置       │
             └────────────────┬───────────────┘
                              │
                              ▼
                          监控后台
```

典型数据路径：

- 上行闭环：61850 模拟点变化 → 远动采集与转发 → 104 接收 → 对点引擎判定。
- 下行闭环：104 遥控/遥调 → 远动转发 → MMS 控制落地 → 对点引擎判定。
- 后台核对：监控后台告警文件 → 历史事件解析 → 与点映射和发送记录交叉核对。

详细报文方向见 [通信架构](src/docs/架构/通信架构.md)。

## 3. 工作模式

工作模式是工程的业务属性，决定本工具承担的通信角色和可用页面，而不只是界面显示选项。

| 模式 | 标识 | 本工具职责 | 实现状态与能力边界 |
| --- | --- | --- | --- |
| 站内远动校核 | `station_remote_check` | 同时模拟 104 主站和 61850 间隔层设备 | **当前：**启用本地闭环、后台核对及 A/B/C 网配置 |
| 模拟主站对点 | `master_station_simulation` | 模拟 104 主站，配合继保仪或真实装置发点 | **当前：**启用 104 主站能力，不启用本机装置模拟和后台自动核对 |
| 主厂站自动对点 | `master_station_point_match` | 厂站端执行器和 61850 装置模拟器 | **当前：**不启用本机 104 主站判定；**待完善：**通过独立接口模块实现外部任务协同 |
| 顺序转发模式 | `sequence_forwarding` | 按 RCD 同类型顺序更新 61850 模型 | **当前：**已接入模式选择、顺序持久化、遥信/遥测手动综合批次、本地模型更新、运行快照和逐点尝试记录 |

模式能力集中由 `pointmatch/common/core/projectmode.*` 的 `UiPolicy` 表达，QML 状态根据策略开放页面和通道。禁止在各业务槽函数中重复散布模式字符串判断。

完整流程与主站/厂站职责见 [对点模式介绍](src/docs/架构/对点模式介绍.md)。

## 4. 分层架构与目录映射

```text
┌──────────────────────────────────────────────────────────────┐
│ App / QML / Qt Quick                                        │
│ qmlmain、工作流页面、状态对象、共享 QML 控件                 │
├──────────────────────────────────────────────────────────────┤
│ UI States / Tasks / Models                                  │
│ 页面编排、用户交互、Model/View、异步任务生命周期             │
├──────────────────────────────────────────────────────────────┤
│ PointMatch / Core / Validate                                 │
│ 四种模式、共享契约、映射、校验、状态机、后台核对、报告数据     │
├───────────────────────┬──────────────────────────────────────┤
│ Parser                │ Store                                │
│ 文件 → 领域数据        │ 领域数据 ↔ SQLite                    │
├───────────────────────┴──────────────────────────────────────┤
│ Protocol Facades                                            │
│ IEC 104、IEC 61850 MMS、SNTP；只暴露事件和领域数据           │
├──────────────────────────────────────────────────────────────┤
│ Qt / SQLite / QXlsx / PowerCommCore / PowerCommFoundation   │
└──────────────────────────────────────────────────────────────┘
```

架构级目录图如下。它描述源码归属和稳定模块边界，不枚举模块内部实现文件，也不包含 `.build/`、`src/out/`、`install/`、`dist/` 等构建或发布产物：

```text
pointmatchguide/
├── AGENTS.md                 AI 开发、执行、测试与命名约束
├── ARCHITECTURE.md           系统级架构与目录职责权威入口
├── README.md                 产品能力、构建、测试和使用入口
├── database/                 SQLite 目标表结构与数据库设计
├── doc/                      面向用户和运维的文档
├── src/
│   ├── app/                  qmlmain 唯一入口与应用组装
│   ├── cmake/                按生产模块拆分的主程序源码清单
│   ├── integration/
│   │   └── powercomm/        PowerCommCore 公共门面的产品侧适配
│   ├── pointmatch/           对点模式及模式内 Core/Store/Report/UI
│   │   ├── common/           模式标识、共享契约、规则和公共适配
│   │   ├── report/           读取各模式公开结果的跨模式报告聚合
│   │   ├── stationremotecheck/
│   │   ├── masterstationsimulation/
│   │   ├── masterstationpointmatch/
│   │   └── sequenceforwarding/
│   ├── platform/             跨平台网络、提权与时间同步
│   │   ├── diagnostics/      进程 CPU/RSS 等只读诊断采样
│   │   ├── network/          common 规则及 Linux/Windows 执行器
│   │   ├── privilege/        提权启动与受控通信基础设施
│   │   └── timesync/         对时 Runner 与 Service
│   ├── projectdata/          工程数据导入、校验、匹配与映射
│   │   ├── import/           异步导入、写库及事务生命周期
│   │   ├── validate/         单文件、跨文件规则及异步 Worker
│   │   ├── matching/         Reference 与点名称语义匹配
│   │   ├── compare/          SCD/RCD 版本差异纯规则
│   │   └── mapping/          确定性映射重建与人工维护
│   ├── report/               共享报告数据及 Excel/PDF 输出
│   ├── simulation/           104/61850 模拟功能
│   │   ├── core/             点快照、构建器与模拟规则
│   │   └── models/           MMS 模拟点值 Model
│   ├── store/                通用持久化能力
│   │   ├── facade/           工程创建、会话与维护组合门面
│   │   ├── metadata/         用户、最近工程及工程元数据
│   │   ├── configuration/    通道、对点及点表导入配置
│   │   └── pointdata/        IED、点表与映射 CRUD
│   ├── ui/                   QML 表现层与无 Widgets 的任务适配
│   │   ├── context/          工作流准入值契约
│   │   ├── qml/              页面、状态、只读 Model 及工作流
│   │   └── widgets/          纯视觉 QML 控件与原生 Quick 窗口适配
│   ├── logging/              产品分类/上下文策略、性能探针与日志归档
│   ├── resources/            图片、字典和 QML 视觉资源
│   ├── docs/                 工程需求、详细设计和模块说明
│   └── test/                 按生产模块镜像的测试及 CMake 清单
├── 3rdparty/                 本项目直接集成的 QXlsx
├── packaging/               Windows/Linux 发布打包脚本与资源
└── testfile/                 测试样本与协议冒烟数据
```

新增或调整顶层、`src` 一级及架构关键二级目录时，必须同步更新本图；更细的内部结构由对应模块或专题文档维护。

### 4.1 App 与 UI

- `src/app/qmlmain.cpp`：唯一应用入口，负责 QGuiApplication、配置库、日志与性能运行时、状态对象及 QML 引擎组装，通过初始属性注入状态，不承载页面业务规则。
- 工程管理是启动入口。只有工程数据库成功打开后才进入工作台；取消选择或关闭管理页退出应用，打开失败保留管理页及错误信息。工作台顶部工程栏可以重新打开管理页。
- `src/ui/context`：工作流步骤准入的轻量值契约。
- `src/ui/qml`：默认 Qt 6/QML 表现层，包含五步导航、主题、工程导入文件总览、静态校验、通道建立、站内远动校核、后台验证、主厂站对点、顺序手动转发及模式报告工作台。`ImportPageState` 在 QtConcurrent 任务中调用 Store 的 `ProjectOverviewReader`，只向 QML 发布值快照；QML 不直接访问数据库或协议。读取使用任务内独立的只读连接，在同一读事务内冻结工程信息、当前文件及点数；快照读取本身不建表、不更新最近工程或活动工程单例；成功的用户打开操作由工程管理状态另行登记最近工程，单纯刷新不登记。四类导入由 `projectdata/import` 的 `CimeImportTask`、`EngineeringImportTask` 复用现有 Worker。SCD 先预解析并选择 IED，RCD/主站点表预解析后确认偏移，主站模拟模式允许无 SCD 导入 RCD/主站点表，其他模式及 CIME 保留先有 SCD 的前置条件；稳定副本、数据替换、偏移保存、必要的映射重建和版本登记按原事务契约提交后才刷新页面。预览不持有数据库连接，取消或失败清理副本及工程导入锁；令牌仅允许提交一次。关闭工程丢弃在途读取结果，写入期间禁止关闭、切换和重复导入，销毁状态时等待任务释放连接。`src/app/qmlmain.cpp` 通过初始属性注入状态，QML 引擎先于状态销毁。该入口不加载 Widgets，是 `pointmatchguide` 唯一构建入口。保留 `PointMatchGuideQml` 配置命名空间，不自动合并旧配置库。安全开关开启时由 `AccountState` 完成登录、首次改密和操作授权后进入工作台。
- `src/ui/widgets`：不承载工程业务规则；`qml` 子目录提供由页面注入主题色的纯视觉 Qt Quick 控件，通过工作流 QRC 发布，`QuickWindowChrome` 仅适配原生窗口交互。菜单统一使用共享 `Menu`、`MenuItem` 和 `MenuSeparator`，包括自动生成的子菜单入口；菜单、下拉选项和工具服务弹层复用 `MenuBackground`，页面只配置内容、主题和交互。目录名不表示依赖 Qt Widgets。

UI 只负责展示、采集输入和触发用例，不应包含协议编解码、SQL 或核心判定算法。

帮助菜单集中提供主题切换和文档中心；工程管理页也提供无工程时的使用说明入口。`WorkflowState` 通过 Qt parent-child 持有 `DocumentationState`，后者只读取固定白名单中的 QRC Markdown 手册资源，不依赖工程、数据库或协议。`documentationwindow.qml` 提供独立非模态阅读窗口、目录、章节定位、正文查找、复制和字号调节，主题色由主窗口注入；`ui/widgets/MarkdownDocumentStyle` 只负责 Qt Quick 文本文档的视觉排版，不改写正文语义或访问业务状态。主窗口退出时关闭阅读窗口。内置正文直接复用 `doc/` 中的现行用户文档，随应用版本编入资源，内部链接仅导航到已收录文章。

QML 工程管理由 `ProjectManagementState` 编排新建、模式选择、最近工程读取、只读选中预览、移除快捷入口及已关闭工程的编辑/删除确认。预览复用 `ProjectOverviewReader` 的任务内独立只读连接，发布元数据及当前文件值快照；只在选择仍匹配时采纳结果，销毁时等待读取结束，预览不改变活动工程或最近打开记录。
`store/facade/ProjectSessionRepository` 组合各工程 Store，在同级临时目录完成完整建表、
工程记录和 INI 副本后发布新目录；不访问活动工程单例、不覆盖同名目标，失败只清理本次暂存目录。
`store/metadata/RecentProjectRepository` 在任务线程独立连接 QML 配置库并复用 ConfigStore，
只为成功打开且仍被会话接受的工程登记规范路径；移除记录不删除工程数据。
QML 新建时可选择四种模式；顺序转发工作台只开放手动批次，不规划迁移自动转发。创建期间禁止工程切换、
通信启动和正常退出，其他界面仍以原有工程保护条件控制切换。

工程维护由 `store/facade/ProjectMaintenanceRepository` 提供独立连接及值快照，编辑保持目录和资料路径不变，同步工程库、`project_info.ini` 和已有最近工程记录；删除必须确认冻结的规范路径，并拒绝当前活动工程、非法工程、符号链接及源码仓库。提交前重新核对快照并取得 `.qmlimport.lock`，确认与写入期间禁止切换工程、导入、通信启动及正常退出。移除最近快捷入口仍不删除数据。

文件查看由 `FileContentState` 编排 `projectdata/import/FileContentTask`：Store 读取已提交点表、当前文件登记及 IED 元数据；ProjectData 仅为 RCD 原始合成表达式复制并核验登记副本的大小/MD5，再调用 PowerComm::Data 公共解析门面。副本缺失或变化只影响表达式展示，不影响数据库点表读取。Model 仅持有值行；Excel 导出冻结当前可见筛选结果并复用 `TableReportWriter`，后台导出期间保护工程会话与退出。

### 4.2 UI 状态、任务与 Models

`src/ui/qml` 的状态对象编排所属功能的 Core、ProjectData、Simulation、Store 或协议门面，管理异步任务、输入冻结和页面状态。QML 只展示状态、采集输入及触发用例；状态不得反向依赖 App 或 QML 对象。跨页面协作由持有状态的上层对象显式注入或连接信号。

模式专属任务放在 `src/pointmatch/*/ui`，例如后台验证及主站点定义转换；这些文件不依赖 Qt Widgets。可复用规则和状态机归所属 Core，不持续堆入页面状态。Model 保存值快照并提供筛选、选择和展示，不直接访问数据库或协议栈。

IEC 61850 模型点值由 `simulation/models/Simu61850Model` 持有。装载快照时建立完整引用、P6 兼容引用和 IED 限定引用索引；持续 MMS Write/控制回写按索引定位行，不为单条通信事件扫描全量点表。

### 4.3 已退役范围

独立 IEC 104 Client/Server、文件传输、网络排障、独立文件差异工具、GOOSE 仿真及顺序自动转发不再作为产品入口保留；文件版本比较与主站 104 操作仍由 QML 工作流提供。

QR 日志发送、筛选日志 CSV、自定义 MMS 端口和关于窗口版本显示已明确退出当前范围。历史设计只用于追溯，不作为恢复旧源码或扩展当前能力的依据。共享规则、Store、Report、QML 使用的纯任务和 Model 按实际依赖保留；数据库 Schema 和 `PointMatchGuideQml` 配置命名空间不因界面退役改变。

### 4.4 共享业务规则

仓库不设置通用的顶层 `src/core`。共享规则按所有权归入最接近的功能模块：

- `src/projectdata/pointtypes.h`：供 Store、导入、校验、对点、模拟和报告共同使用的稳定点类型及 IOA 归一化规则；Store 对该文件的类型依赖是允许的共享值类型依赖，不表示 Store 可以依赖 ProjectData 的流程实现。
- `src/projectdata/matching`：引用、名称及网关通信控制点语义匹配。
- `src/simulation/core`：QML 使用的稳定模拟值类型及 104 命令规则。
- `src/simulation/models`：MMS 模拟点值 Model，只消费值快照。
- `src/store/*/*types.h`、`src/store/pointdata/pointdatarecords.h`：按持久化所有权划分的稳定值对象。

共享业务规则不得依赖 Qt Widgets。若业务对象需要异步通知，使用 `QObject`、signals/slots 或纯数据回调，而不是操作界面控件。

### 4.5 对点模式

`src/pointmatch` 采用功能优先、模式内分层的结构：

- `common`：模式标识、`UiPolicy`、通信抽象、选择规则、值判定和公共适配；作为底层共享模块，不得反向依赖具体模式。
- `report`：跨模式报告聚合入口，可以读取各模式公开结果和 Store 门面，但不得包含模式业务规则或依赖 UI。
- `stationremotecheck`：站内远动校核及后台核对。
- `masterstationsimulation`：由 `ui/qml/MasterStationMonitor` 消费 NetworkPageState 的当前通道事件，提供会话级接收监视、工程主站点表展示、总召、遥控/遥调单步操作、报文/事件诊断及对时/链路操作，接收监视本身不产生验收判定或持久化结果。默认 Qt 6 版本的数据模拟页同时提供人工预验收面板，由 `PreAcceptanceState` 编排所有已启用 104 通道的同步人工预验收；`masterstationsimulation/core/PreAcceptancePolicy` 校验主站工程基准及人工确认，Store 冻结批次主站点表、文件版本、静态校验摘要、通道与操作员，追加保存接收/执行回执及人工确认，模式 Report 构建厂站侧预验收报告。点表文件只能通过数据导入页加载并持久化；预验收与接收监视均以已导入工程主站点表为基准，RCD 只作可选校验资料，不提供临时加载、来源切换或 RCD 回退。收到数据或执行回执不会自动判为通过。断线结束为 INTERRUPTED，保存失败保留待提交事件并冻结工程直至重试。`masterstationsimulation/store/MasterStationPointRepository` 在独立只读事务中读取当前主站文件登记及已保存地址，再由模式 UI 层 MasterStationPointImport 校验为点定义；不重新解析源文件，不写工程资料。工程变更和通信目标切换使在途读取失效；通信启动后不得替换点表，断开后自动同步。 `MasterStationCommandState` 仅绑定当前客户端的协议门面，肯定预置确认后按冻结参数执行/撤销；一次维护一个已确认预置，断线和命令失败清除执行资格，不自动重发。 `MasterStationDiagnostics` 消费网络状态层仅针对当前通道转发的原始帧与事件，以有界会话模型展示本机记录时间；切换工程或通信目标清空。链路操作通过原协议门面执行，存在未结束的遥控/遥调上下文时拒绝，不将请求提交描述为远端成功。
- `masterstationpointmatch`：主厂站自动对点、模式专属映射/报告和执行记录。
- `sequenceforwarding`：顺序转发任务、执行记录、专属报告构建/导出和页面编排。

各模式在 QML 数据模拟页展示独立的执行状态、连接状态、统计及错误反馈；主站模拟预验收同时保留人工确认状态区。页面反馈不替代持久化的逐点结果与历史报告。

模式目录内部按需拆分 `core/`、`store/`、`report/`、`ui/`。模式 Core 不得依赖同模式 UI；模式专属报告只消费本模式的公开值对象，不主动查询 Store，也不依赖 Widget。底层跨模式复用必须提升到 `pointmatch/common` 或现有共享模块；读取多个模式结果的高层报告聚合归入 `pointmatch/report`，不得下沉到 `common`。通用协议模拟器、共享报告值对象/Writer 和 DB 门面不归入任一模式。

### 4.6 ProjectData 与 Report

- `PowerComm::Data`：解析 SCD、RCD、CIME、主站 Excel 点表和后台历史事件，产品侧不保留这些解析器副本。
- `src/projectdata/import`：管理工程文件目录、复制、登记和导入事务，并在工作线程中编排 PowerComm::Data 解析和 Store 写入。
- `src/projectdata/matching`：提供 Reference 和点名称语义匹配规则，供校验、映射及对点模式复用。
- `src/projectdata/compare`：通过 PowerComm::Data 公共解析门面构建 SCD/RCD 记录并计算版本差异，不依赖 Tools 或 UI；QML 在静态校验页比较稳定副本并导出完整差异快照。
- `src/projectdata/mapping`：在独立数据库连接上编排确定性映射重建和人工映射维护；人工维护必须复核读取快照、点类型及 RCD 唯一聚合根，在同一事务更新关联、备注及人工标记。关联变更清除最近测试缓存，保留追加验收历史；可以依赖 Store 接口，但不承担表级 CRUD。
- `src/projectdata/report`：编排静态校验与版本差异记录封存，复用共享 Writer/完整性工具和 Store 审计接口。
- `src/projectdata/validate`：执行单文件及跨文件规则，并承载异步校验 Worker。
- `src/report`：集中保存跨功能共享的报告值对象及 Excel/PDF Writer；模式统计与明细构建归入对应 `pointmatch/<mode>/report`，跨模式聚合入口归入 `pointmatch/report`。Writer 只消费稳定报告值对象，不依赖 Qt Widgets 或页面对象。

解析器只负责把外部格式转换为稳定领域结构；校验器负责解释结构是否满足工程规则。两者分离后，可以直接构造领域数据测试校验规则，也可以用最小文件样本测试解析器。

耗时导入通过 Worker 在工作线程执行，结果以信号返回 UI 状态。

### 4.7 Store 与数据库门面

- `src/store/facade`：工程会话、创建与维护的组合门面，组合通用 Store，并提供独立连接及值快照；它不是底层 Store 可以反向依赖的基础层。
- `src/store/metadata`：用户、最近工程、工程元数据和导入文件记录。
- `src/store/configuration`：通道、自动对点参数和点表导入配置。
- `src/store/pointdata`：IED、点表及映射 CRUD；映射重建流程位于 `src/projectdata/mapping`。
- `src/pointmatch/*/store`：只保存对应模式的运行、结果和尝试记录。

根目录 `database/` 是 SQLite 目标表结构和设计文档，`src/store/` 是运行时持久化代码。二者职责不同，因此代码目录使用 `store`，不使用 `database`。

业务层不直接拼接 SQL，也不持有 UI 状态。数据库代码只面向当前表结构，不承担历史数据库迁移；
表结构变化必须同步修改对应的 `database/configschema.sql` 或
`database/projectschema.sql`，并通过 Schema 契约测试。

QML 通道状态 `ui/qml/networkpagestate` 由导入状态持有，页面卸载不释放通信。通道显示和配置/启动权限统一消费 `ProjectMode::uiPolicy`：主站模拟仅 104，顺序转发仅 61850；无工程及未知模式均拒绝。隐藏的通道也由状态层阻止写配置或启动服务。配置快照和事务读写由
`store/configuration/channelconfigrepository` 管理；104 四个公共 Client 独立运行，普通监视、站内闭环和主厂站转发仍只消费当前通道；人工预验收独立订阅带通道编号的四路事件，不混合同 IOA 来源，不自动故障切换。61850 网络计划沿用平台纯规则；无 Widgets 的
`platform/network/common/qmlnetworkoperation` 通过独立提权助手应用并验证网络后才启动公共 MMS Server。
Linux 请求执行体 `receivernetworkhelper` 由唯一 App 入口分派，Windows 复用原 broker；SNTP 生命周期
与服务关联。通信运行或网络操作期间禁止工程数据切换，退出先停止协议/对时并回收助手。
临时网络清理基于本机级受控恢复记录，不限定当前工程。平台事务持久化时发布普通用户可读、
仅管理员可写的资源清单摘要；原恢复日志保持私有并继续作为执行依据。QML 只读查询摘要，
无待恢复资源时隐藏入口；旧版私有日志不可读或记录异常时保留状态未知的清理入口。
确认窗口列出清理范围，确认前重新读取，范围变化须重新确认；系统写入仍经原提权助手执行。

### 4.8 平台与协议层

- `src/platform/diagnostics`：跨平台进程 CPU、驻留内存等只读诊断采样；不解释业务状态。
- `src/platform/network/common`：跨平台网络值对象、查询契约、配置请求、校验、方案和受控事务。
- `src/platform/network/linux`：Linux 网卡查询、静态配置、网络资源和接收方网络执行器。
- `src/platform/network/windows`：Windows 网卡查询、静态配置、网络资源、状态回读、接收方执行器和提权 Broker。
- `src/platform/privilege`：管理员权限检测、提权启动参数及 Unix 提权进程间的受控句柄传递。
- `src/platform/timesync`：IEC 61850 对时服务和持续 SNTP Runner。

- `PowerCommFramework`（默认位于同级 `../powercommframework`，兼容更名前的 `powercommfoundation` 路径）按组件接入。产品启用 Core 的 Data、IEC104、IEC61850Server（QT6_LEGACY）和 TimeSync 公共门面；`foundation/` 仅启用 `PowerComm::Logging`。协议内核、解析器、通用日志处理器、异步写盘与轮转在框架维护；产品负责 QtSvg/QML、日志分类、工程上下文及日志归档编排。
- `src/integration/powercomm`：产品侧 PowerCommCore 适配边界，只暴露公共
  Qt/领域值类型，不暴露 lib60870、MMSLite 或 P6Data。
- 应用启动阶段通过 `PowerComm::PlatformHelpers` 的统一入口处理核心提权辅助
  进程，不感知 PrivPort、GooseRoot、JSON 载荷或内部命令格式。
- 通道建立页的 IEC 104 主站只配置远动机地址及协议参数，使用操作系统路由，
  不指定本机网卡、不绑定工程保存的本机 IP，也不修改 IP、掩码、网关或 DHCP。
  页面只保留保存并连接及正式协议状态，不提供独立 TCP 连通性测试。
  四路远动机各自持有一个 PowerCommCore Client，共用协议参数；普通点表监视及自动对点仅消费当前通道；人工预验收接收全部启用通道并保留来源，控制只发到当前通道，不自动跨通道故障转移。切换需先断开全部连接。
  通道地址、启用状态与当前序号随工程保存。QML 新工程默认显示一个远动机，通过添加按钮最多扩展到四个；打开工程时按已配置地址、启用状态及当前通道恢复可见范围。
- 通道建立页的 IEC 61850 区域按网络/SNTP 与接入方案左右排列；主工程只展示交换机接入，
  默认一个远动机和一个监控后台，可添加多个接收方。交换机上的跨网段接收方使用精确
  /32 on-link 回程路由，当前页面不提供直连接线选项。SNTP 绑定用户选择的网卡：
  A/B 承载卡使用本侧主 IP，其他网卡使用系统已有同网段地址，不修改其网络配置。
- Linux 保存并启动 IEC 61850 时，产品侧一次性提权完成网卡配置和 102 端口
  预绑定，并通过 Unix Socket `SCM_RIGHTS` 把监听句柄交给 PowerCommCore；
  PowerCommCore 仅接管通用监听句柄，不依赖产品的网卡配置业务。
- IEC 103 目前不是主程序已交付能力；后续如需接入，必须通过
  PowerCommCore 的公开门面，不在本仓库恢复协议实现副本。

协议层不得依赖 Qt Widgets、页面 Controller 或 Store。协议事件通过 signals/slots 上送，由 UI 状态或所属功能 Core 决定如何展示和处理，协议回调不得直接更新页面或 Model。

## 5. 依赖规则

允许的主要依赖方向：

```text
App/QML → UI States/Tasks/Models → PointMatch Core/Simulation
                                ├──→ Store/ProjectData/Validate
                                └──→ Protocol Facades

Store CRUD（metadata/configuration/pointdata）→ SQLite/Qt Sql、ProjectData 共享值类型（仅 `projectdata/pointtypes.h`）
Store Facade → 通用 Store 及稳定值类型
ProjectData Import/Mapping/Validate → PowerComm::Data、Store、Qt Core
Protocol Facades → Qt Core/Network、第三方协议栈
```

工程映射与导入流程由 ProjectData 编排，Store 只负责 SQL 和持久化值对象。

禁止的依赖：

- Core、Import、Store、Validate 或协议层依赖 Qt Widgets。
- Store 访问页面对象或发起用户交互。
- 协议回调直接更新页面或 Model。
- UI 绕过 Core/Store，直接修改协议内部状态或数据库表。
- Parser 同时承担数据库写入；导入 Worker 可以编排“解析 → Store 写入”，但两个职责仍由独立对象完成。

若新功能确需改变上述依赖方向，应先引入领域接口、门面或适配器并同步更新本文档，不得通过包含 UI 头文件或全局单例绕过分层。

## 6. 运行时与线程模型

主线程运行 Qt 事件循环、QML 状态和 Model，Qt Quick 管理场景渲染。耗时工作与通信循环不得阻塞主线程。

| 运行单元 | 所在线程 | 通信方式 |
| --- | --- | --- |
| QML 状态、对话框和 Models | GUI 主线程 | 直接调用短操作、signals/slots |
| SCD/RCD/Excel 导入与一致性校验 Worker | 临时工作线程 | started/finished/progress 信号 |
| IEC 104 Client Worker | 专用 `QThread` | 排队信号调用和状态/数据事件 |
| IEC 61850 Server 与 MMS 内核 | 专用工作线程 | 门面信号、排队调用 |
| 名称批量匹配 | QtConcurrent 线程池 | 结果集合/完成通知 |

线程规则：

- QObject 的创建、使用和销毁必须符合线程亲和性。
- 跨线程只传递值对象、不可变快照或明确注册的 Qt 元类型。
- 每个线程使用独立的 `QSqlDatabase` 连接，禁止跨线程复用数据库连接。
- 停止顺序应为：停止产生新任务 → 请求 Worker 收尾 → 退出线程事件循环 → 回收对象。
- 不通过轮询界面状态驱动通信；状态变化必须由事件触发。

## 7. 数据架构

系统使用两个 SQLite 数据库：

### 7.1 `config.db`

位于 `QStandardPaths::AppConfigLocation`，保存跨工程配置：

- 用户信息。
- 只追加的登录、权限复核、用户管理和报告封存安全审计；口令仅保存带随机盐和
  工作因子的 PBKDF2-HMAC-SHA256 散列。编译开关 `POINTMATCH_ENABLE_TEST_SECURITY`
  默认关闭：启动直接进入工程管理，使用不落库的“本地操作员”身份（用户 ID 为 0），
  隐藏账号菜单，操作和报告导出无需密码复核。开启后启动必须完成登录，初始管理员
  首次登录必须修改初始密码，并启用角色权限及操作口令复核。该开关独立于 `BUILD_TESTING`，
  不改变用户表结构、密码存储和底层账号验证规则。
- 最近打开的工程。

QML 账号由 `ui/qml/AccountState` 持有会话，`store/metadata/AccountRepository` 复用 ConfigStore 与 PasswordSecurity，不依赖活动工程单例或 Qt Widgets。初始化、登录、改密、用户管理、密码复核在 QtConcurrent 中使用任务专属连接；账号变更和安全审计在同一事务提交，审计失败回滚且拒绝放行。短时权限检查重新读取有效账号与角色，不等待数据库锁；密码、散列不进入 UI 列表或审计。账号列表及最近 200 条审计仅管理员可读；禁止删除当前账号和最后一个启用的管理员。

QML 的导入、新建、校验、后台验证、网络写入、通信命令、自动对点及报告导出在 C++ 状态入口执行角色校验。通信启动、网络恢复、104 总召/链路/遥控遥调、对点启动和报告签署另需口令复核；停止通信/任务保留直接操作能力。授权只在原对象、原动作的单次回调内消费，等待期间禁止改变工程、网络参数和对点选择，断线、对象销毁、快照失效或取消使待执行动作失效，不保留通用免密票据。密码散列异步计算；析构等待账号任务退出，QML 正常关闭在认证/授权过程中受保护。退出账号必须先关闭工程并结束工程相关任务，避免跨账号复用在途通信和结果；对点运行冻结登录者姓名，报告签署/封存记录真实身份。

### 7.2 `project.db`

位于每个工程目录，保存工程独立数据。每个 `project.db` 只允许一个工程；新建过程可暂时
没有 `project` 记录，正常工程必须恰有一条，打开或初始化发现多条记录时拒绝使用：

- 工程元数据和工作模式。
- 导入文件记录和 SCD 版本信息。
- IED、SCD 点、RCD 点、主站点和 CIME 记录。
- 点映射及人工确认状态。
- 104/61850/后台通道配置。
- 自动对点参数、执行结果；静态校验结果不入库，仅在工程 `project_info.ini` 留存最近校验时间。
- 站内逐点验收的只追加过程记录，固化点信息、动作/复归/验收时间、验收人和
  通道结果；数据库触发器拒绝更新和删除既有记录。

核心映射链：

```text
master_point ─┐
rcd_point ────┼── point_mapping ── scd_point
cime_records ─┘                        │
                                      └── ied
```

`config.db` 与 `project.db` 的表结构权威参考分别是
[configschema.sql](database/configschema.sql) 和
[projectschema.sql](database/projectschema.sql)；Store 对应关系见
[数据库设计](database/数据库设计.md)。运行时仍由各 Store 建表，测试比较两条建表路径的
表、字段、外键、索引和检查约束，并检查设计文档的逐表逐字段覆盖，防止结构定义漂移。

## 8. 关键业务流程

### 8.1 文件导入与映射

```text
SCD：选择文件 → 复制为未登记的稳定快照 → Worker 解析 → 选择 IED
     → 同一事务写入 IED/点位、重建映射并登记当前文件版本 → 刷新 Model
RCD/主站点表：选择文件 → 复制为未登记的稳定快照 → Worker 预解析点表与起始号
     → 确认偏移参数 → Worker 复用稳定快照的解析结果
     → 同一事务写入点表/偏移、重建映射并登记当前文件版本 → 刷新 Model
CIME：选择文件 → 复制为未登记的稳定快照 → Worker 解析
      → 同一事务替换 CIME 记录并登记当前文件版本 → 刷新 Model
```

文件快照在事务成功前不进入 `project_file`，失败时只删除未登记副本。业务数据、
映射重建和当前文件版本切换必须原子提交，避免异常退出后出现“新文件配旧数据”。
RCD 与主站点表分别保存各自适用的四遥偏移参数；RCD 偏移只修改点号，
不得修改文件内各点类型的稳定转发顺序。偏移参数与对应点表数据在同一事务提交。
主站 XLS/XLSX 预解析直接消费 PowerCommCore 返回的工作表/表头诊断；偏移确认窗口
展示实际选择的点号列、信号列和跳过行数量，不在 UI 层重复推断 Excel 结构。

QML 新建工程在四模式轮播确认后必须选取 SCD。`projectdata/import/projectcreationtask` 通过 PowerComm::Data 提取稳定副本中的工程信息，再在暂存工程内复用 SCD 导入流程写入全部 IED 和点位；Store 门面负责将已登记文件路径改为最终目录并发布完整工程。未成功导入不发布、不进入工作台，失败清理私有暂存目录且不覆盖已有工程。此必选条件只约束新建工程；已有主站模拟工程仍可在数据导入页无 SCD 导入主站点表及可选 RCD。

### 8.2 静态校验

```text
解析结果/数据库快照 → 单文件 Validator → 跨文件一致性校验
                    → 内存缓存 → 总览与导出
```

Error、Warning、Info 的含义必须稳定，界面颜色和报告只消费校验结果，不重新解释规则。
主站点表的遥控工作表为可选输入；存在有效遥控数据时，重复点号、空信号和范围
必须与遥信、遥测执行同等级校验。解析阶段跳过的无效点号和空信号行进入 Warning。
分类、严重级别和一致性角色使用枚举表达，仅在 UI、日志和报告边界转换为稳定文本。
QML 入口由 `ui/qml/validationpagestate` 编排 `projectdata/validate/validationtask`：
任务线程通过 Store 在独立只读 SQL 事务中冻结同批次输入，再依次执行原文件和一致性 Worker；
任务全程持有 QML 导入互斥锁。以 RCD 遥信/遥测为集合保留缺少映射记录的点；重复映射及读取失败
中止批次。工程或导入数据变更使旧批次令牌失效，迟到结果不能发布到新工程；结果仅驻留内存，
有效批次完成后保存最近校验时间。统计和筛选不改变原始严重级别及一致性角色。

### 8.3 自动对点

```text
读取可执行映射 → 生成任务 → 61850 激励点值
              → 等待匹配的 104 事件 → PtmVerifier 判定
              → 写回 PASS/FAIL/TIMEOUT → 下一点/重试/结束
```

`StationRemoteCheckEngine` 负责状态机和任务顺序，协议门面只负责收发，`PtmVerifier` 只负责纯判定。
引擎通过注入的 `StationRemoteCheckData` 获取映射/参数并保存结果，使用 `stationremotecheck/store/StationRemoteCheckRepository` 的独立工程快照与 Store 写回。
QML `SimulationPageState` 持有任务锁并管理任务生命周期，`QmlPointMatchTransport` 仅消费当前 104
通道事件并按目标 IED association 判断 MMS 就绪。模式 `models` 只消费值对象并提供筛选/勾选，
不接触 Store 或协议。QML 站内远动及后台验证、主厂站对点和顺序手动转发工作台已接入。

QML `BackendVerificationState` 只采集引擎接受的正式任务遥信，由模式 Store 的
`BackendVerificationRepository` 通过独立 SQL 连接保存轮次、事件及结果。模式 UI 层的
`BackendVerificationTask` 持有工程操作锁，在后台编排日志解析、原有 `BackendVerifier`
纯规则、Store 事务及模式内无 Widgets 的 Excel 明细导出；表格 Model 只消费值快照。
替换日志与清空旧比对结果在同一事务中完成，采集未正常完成的轮次不可比对。
该明细导出不替代下节的签署验收报告。


### 普通遥信 0→1→0 策略

站内远动校核模式提供单点普通遥信策略，`stationremotecheck/core/YxStrategy` 负责事件驱动执行，`YxStrategyStore` 保存只追加检查点，`SimulationPageState` 编排授权、工程锁及界面。
主动 0→1→0 分支接受正极性或取反的非合成、非通信中断遥信，以 RCD IOA 与唯一 SCD 映射发点；模拟主站人工预验收模式不启用 MMS，不能使用此自动策略。
每个阶段依次保存 DISPATCHING、提交异步 MMS 更新、等待实际成功回执、核对全部启用的 1～4 路 104 反馈。每阶段重新收集样本，值和品质必须正确；有协议时标时须处于本阶段触发至超时窗口内，无时标时明确标记并依据本阶段接收判定。相同值未重复上送也会超时，不以旧样本补足初始 0。
每阶段反馈到齐后进入稳定保持，初始 0、动作 1 和最终复归 0 均须完成保持后才推进或判 PASS。保持期间继续记录参与通道反馈；值回跳、品质异常、过期/逆序/超窗时标立即中断并保留证据，不自动复归。同值正常上送不重启保持计时，其他 IOA 或未参与通道不影响判定。反馈等待与保持分别计时；保持期间协议时标上界为阶段触发时间加超时及保持时间。保持完成追加 HELD 检查点，保存失败不推进。延时自动复归策略的初始 0 同样遵循此保持规则。
保持时间和阶段超时均为 10～300000 ms。初始 0、动作 1、复归 0 全部通过才写 PASS；其他检查点撤销旧 PASS 并标识未完成。动作/复归主字段是本机触发时间，各通道协议及接收时标另存证据。
断线、超时和人工停止不自动重发或复归；已在途更新先取消并等待实际终态，期间保留工程任务锁。保存失败停止派发并保留快照，显式重试可靠收口后解锁。异常退出留下的检查点不冒充已完成。
继验须操作员确认现场状态，复核文件版本、映射、通道和时间参数一致，再从初始 0 重新执行完整策略，保留原 run_id 和前次历史，不沿用任何旧反馈。已 PASS 的策略不直接恢复。
`station_yx_strategy` 检查点、最近结果和 `point_acceptance_record` 在同一事务保存。Excel/PDF 增加完整策略过程证据；原自动对点与后台采集流程保持独立，策略不生成后台核对轮次。


### 批量遥信策略与任务级继验

`stationremotecheck/core/YxBatch` 顺序编排 `YxStrategy`，每批使用一种策略及同一组参数，按 RCD 协议点号升序执行所有勾选的普通遥信。开始前验证整批点类型、唯一映射/点号/模拟引用；文件版本、点集、映射、全部参与通道及参数冻结。初始及最终状态仍逐点确认，不执行全站同时置零，也不监视已完成点的后续变化。
`YxBatchStore` 保存 `station_yx_batch` 只追加检查点；批次进度、当前单点检查点、映射最近结果与验收档案在同一事务提交。单点成功后通过队列启动下一点，完整终态保存后释放工程锁；在途请求取消仍等待实际回执。任一点未通过即停止后续派发；失败点保留证据，后续点不写虚假的失败结果。
页面列出工程已有批次。操作员确认现场状态后选择批次继续，使用原点集及参数，不受当前筛选或勾选影响；对照当前工程映射、文件及通道拒绝依据变化。已 PASS 点保留且不重发，首个未通过点重新执行完整策略。异常进程遗留 RUNNING 批次也仅在显式继验时恢复，不在打开工程或启动通信时自动发点。原批次 UUID 及单点 UUID、历史证据保留，新增操作使用当前授权身份。
保存失败时冻结整批及工程锁；显式重试同一修订可靠保存后中断收口，不自动继续。只有全部点 PASS 才标记 COMPLETED，已完成批次不可继验。报告单点完整过程带所属批次 UUID；现有站内报告仍按工程各点最近结果汇总，未增加批次专属导出或后台核对轮次。

### 延时自动复归遥信验收

站内远动校核的单点遥信策略增加“延时自动复归”，继续使用普通非合成遥信（支持正极性和取反）的 SCD/RCD 映射。`YxAutoResetPolicy` 是纯观测规则，`YxStrategy` 提供计时、协议编排及持久化。
流程为按极性确认初始输出的新反馈（正 0／反 1） → 保持 → MMS 输入置 1 并等待实际回执 → 保持输入为 1，观测每通道动作和自然复归 → 所有通道稳定保持 → 冻结 OBSERVED 结论 → 独立清理输入为 0。清理只等待 MMS 实际更新回执，清理阶段的 104 反馈不进入自然复归证据。
预期延时为 10～300000 ms，允许偏差非负且小于预期延时，通道时差上限为 0～300000 ms。观察超时从置 1 阶段开始，须至少覆盖预期延时、偏差和稳定保持；动作反馈传输消耗同一观察预算。稳定保持同时用于初始 0 至动作的间隔。
每通道取首次有效动作/复归配对。两个协议时标都有效时用协议时长，否则用本机单调时钟的接收间隔，明确标注包含传输延迟；不混减不同时钟。通道动作/复归时差在全部时标完整时用协议时标，否则统一用接收单调时间。无动作先收到复归值（正 0／反 1）、品质异常、旧/逆序/越窗时标、提前或延迟超差、复归后再次动作、时差超限、缺报或稳定观察不足均不能通过。同值重复上送不算重复变位。
MMS 回执前的动作和复归序列会缓冲，只有实际更新成功后才判定。自然复归失败也可在结论保存后清理输入；停止、断线或未结算的请求超时则中断，不自动清理。自然复归 PASS 和清理 UPDATED 同时成立才标记整项 PASS；清理失败保留自然结论，整项为 INTERRUPTED。
延时、偏差和时差参数存入现有检查点 JSON 的 autoReset，并作为不可改变的继验依据；autoResetResult 保存逐通道动作/复归、持续/偏差和计时依据，cleanup 独立保存计划、请求记录时间及实际结算状态。表结构不变。重试保存仅可靠收口，不自动补发清理；继验须重新确认现场状态。
报告明确分开自然复归结论和输入清理。主动作时间为本机触发时间，主复归时间不填入工具清理时间；真实自然复归时间逐通道列入完整过程证据。

### 8.4 主站模拟预验收与校验配套

主站预验收只绑定 NetworkPageState 当前通道，不建立独立客户端窗口。点表仅在数据导入页加载并登记；数据模拟页只读同步工程主站点表，不提供临时文件加载或 RCD 来源切换。开始前拒绝已有未结束遥控/遥调上下文；批次期间冻结工程、目标通道与配置，结束前须结算或撤销命令。每次数据库任务创建线程内连接；只读基准/报告读取不建表。新建工程同时创建 `master_simulation_run`、`master_simulation_event`、`master_simulation_confirmation`，其表结构以 `database/projectschema.sql` 为准。事件、确认只追加，冻结基准不可更新；确认引用同批次事件。PASS 要求已知类型/IOA、本轮有效样本（接收品质正常或成功执行回执）及现场说明；缺少时标明确记录无协议时标。未知点保留在接收审计，不进入基准统计。

主站模拟静态校验以主站点表及可选 RCD 为范围，不要求 SCD 或 CIME；以类型和规范化 IOA 对应 RCD，再检查名称，人工确认映射显式保留为 Manual。未导入 RCD 时比对跳过；RCD 多余点记录为警告。映射维护成功使整个工程数据世代变化，校验及模式工作台重新读取。校验结果及版本比较导出使用冻结快照，不受页面筛选影响；选择已有输出文件时拒绝覆盖。人工预验收通过率以人工确认点为分母，不代表外部调度主站正式验收。

页面、任务和导出细节见[QML 工作流运行契约](src/docs/运行契约/qml工作流契约.md)。

### 四通道同步人工预验收契约

模拟主站模式开始预验收时要求所有启用通道在线，并冻结 1～4 路编号/端点、控制通道、比对时间窗和遥测容差。
`NetworkPageState` → `QmlPointMatchTransport` 提供带通道编号的遥信/遥测值事件；其他模式原有当前通道事件及控制路由保持不变。
`PreAcceptancePolicy` 按类型、IOA、参与通道核对最新样本，全部到齐、品质有效、值和时间窗一致才允许人工确认通过，不自动产生 PASS。
遥测容差使用百分比乘 max(1, 各通道绝对值最大值)，默认 0.1%；默认时间窗 1000 ms，范围 10～300000 ms。
接收时间跨度始终检查，所有参与样本都有协议时标时另检查协议时标跨度；缺失协议时标明确展示，不伪造。
缺报/差异到达时间窗后由单次定时事件提示；后续接收实时刷新逐点差异。任一参与通道断线收尾为 INTERRUPTED，不自动切换控制通道。
事件记录 channel，批次固化 channels_json/comparison_window_ms/yc_tolerance_pct；人工确认的 sample_sequence 同时作为该点多通道证据截止序号，后续事件不改写历史结论。
Excel/PDF 保留逐通道值、品质、协议/接收时间及遥信动作/复归时间。无样本的点仍为未测；该功能不表示站内自动闭环已改为多通道。


人工预验收支持原批次中断继验：选择 INTERRUPTED、INCOMPLETE 或异常退出遗留 RUNNING 批次，所有参与通道在线后继续。
在工程任务锁内重新核对文件登记/版本、冻结点表、控制及参与通道、时间窗与容差；变化时拒绝继验，需恢复原配置或新建批次。
恢复沿用 run_id，保留历史人工结论，清空实时样本并从已保存最大序号继续；新的通过确认只允许引用最近 RESUME 之后的各通道样本或控制回执。
结束、中断、恢复及遗留运行检测以 LIFECYCLE 事件追加保存，记录本机时间和操作员；遗留检测时间不冒充实际中断时间。报告保留这些审计记录和原确认引用的历史证据。
继验使用当前登录者作新确认人，批次原始操作员和验收依据保持不可变；静态校验摘要保留原始快照，不以重新打开后的会话摘要覆盖。

### 8.5 报告生成

```text
工程信息 + 映射测试结果 + 可选后台核对结果
              → ReportBuilder
              → 页面 Model / 验收人密码复核
              → Excel / PDF → 只读文件 + SHA-256 完整性清单 + 安全审计哈希
```

开启 `POINTMATCH_ENABLE_TEST_SECURITY` 时，报告导出必须由管理员或操作员使用当前口令签署；
默认日常模式无需口令，以“本地操作员”署名。导出文件包含报告编号、签署人和
签署时间；封存后报告与清单设置为只读，清单保存 SHA-256 摘要，同时在只追加的
配置库安全审计中保存报告编号、路径和摘要，用于发现离线修改。只读属性不作为
唯一完整性边界，校验以摘要和审计记录为准。

正式模式没有主站侧结果时，不得用本地闭环结果冒充正式联调结论。

Qt 6/QML 站内报告由 `pointmatch/report/PointMatchReportReader` 获取独立只读事务快照，
`PointMatchReportBuilder::buildSnapshot` 负责纯统计规则；报告 Model 只消费值对象。
步骤准入的后台读取使用 `readCommitted`，读取一致的已提交数据且不占工程任务锁；QML 状态以会话代次丢弃工程或输入变化前的结果。原 `read` 保留工程任务锁检查。
当前以工程各点最近保存结果汇总，不虚构任务轮次。QML 状态负责后台读取、导出及生命周期，
Excel 值对象 Writer 与原 PDF Writer 位于共享 `report`；跨模式报告导出编排位于 `pointmatch/report`。
默认本地操作员导出使用原完整性封存，并通过 `store/metadata/ReportAuditStore` 在 QML 配置库
追加签署/封存审计；校验同时匹配文件摘要和本机审计。已存在目标不覆盖，审计失败清理新文件。
安全模式由 ReportPageState 复核当前账号密码后冻结签署身份，报告及审计保存真实用户名和用户 ID；没有授权身份的公开导出入口拒绝写出。主厂站报告复用模式 Builder 和共享 Writer；顺序报告按已结束的 run_id 选择独立快照，复用模式专属 Excel/PDF 导出，采用同一封存审计链。


Qt 6 主厂站对点由 `ui/qml/MasterStationPointMatchState` 编排原引擎，`masterstationpointmatch/store/MasterStationRepository` 提供点表/映射/最近结果的只读快照与运行写回。开始前取得工程任务锁并持久创建运行；正式数据按 RCD 标准化 IOA 匹配，初始化期间不更新模型，不主动总召，暂停期间只记录未转发事件。结果在独立连接中批量串行保存；写入失败停止派发并保留记录和工程锁，显式重试可靠收口后才允许关闭工程。异常进程遗留运行在下一次开始前标记中断。

正式模型更新使用公共协议门面的异步请求和唯一编号回执，按接收顺序单请求派发。排队请求取消后不得迟到写入；已经开始的原子更新等待真实终态，之后才能结束运行、保存终态和释放工程锁。停止/断线不自动重发，断线及超时按类型化结束原因标记中断。新运行创建成功后清空上轮点值、状态和计数；重新读取最近运行时恢复对应计数。

主厂站遥信按 RCD 负极性反向还原模型输入，组合遥信尚不支持自动反向求值，因此不得进入可执行映射；遥测除有限性校验外还须满足目标 FLOAT32 范围。104 品质异常（遥测含 OV）转换为 BAD。产品协议适配仅保留有效完整 CP56 源时标，CP24、无时标及无效时标采用样本接收时捕获的本机时间，不以排队执行时间或兼容层占位日期替代。运行记录的 SQLite UTC 时间明确按 UTC 读取并在报告中转为本地时间，点名使用 RCD 点名；暂停记录单独计入未执行，不纳入异常筛选。

QML 通道页按模式标注 104 连接对象：主厂站自动对点使用“主站对点模块”，由该模块提供 IEC 104 Server、本工具作为 Client；站内远动校核和主站模拟使用“远动机”，顺序模式只展示 61850。`NetworkPageState` 只转发当前 104 Client 的初始化完成和点样本；`QmlPointMatchTransport` 使用公共 PowerComm 门面映射同步处理与异步请求回执，不接触 Store。会话诊断消费 Association、RCB 状态事件及有界流量快照，独立于业务结果通知；Report 提交仅表示交给本地协议栈。活动任务冻结通道配置；停止服务先由模式状态停止派发、结算回执和持久化，再断开协议服务。

### 8.6 顺序转发

当前仅提供手动流程，顺序自动转发已退役：`ui/qml/SequenceManualState` 编排原异步引擎，`sequenceforwarding/store/SequenceManualRepository` 组合现有模式 Store 和点表 Store，任务内连接由 `store/metadata/ProjectDatabase` 管理。打开工程只读取；开始批次前在工程锁内恢复遗留运行并保存全量遥信/遥测可执行点快照。可见任务以主站点表为集合，合成子信号解析由 `sequenceforwarding/core/SequenceForwardingMapping` 供 QML 使用。一次单点发送必须先保存 IN_PROGRESS，再提交协议请求；实际回执与尝试/结果事务保存结束后才解除发送互斥。未可靠保存的在途点由模式 Store 标记 UNKNOWN。遥信读取实时模型值反向变位，遥测仅成功后递增；一轮包含两类型，结束时提示未发送和遥信单状态覆盖，确认空批次取消记录。累计历史覆盖不替代本轮覆盖。Model 仅消费共享值行，QML 只负责显示、筛选、输入与触发用例。

`Gate.LD0.<IED>.netAErr/netBErr` 通信控制遥信通过 PowerCommCore 公共门面控制对应 IED 的 A/B 网准入：合位断开现有连接并持续拒绝重连，分位解除禁用。禁用持续到显式分位或通信服务停止后重启；结束转发任务不自动解除，其他 IED 和另一网络不受影响。

单点转发通过 `PointMatchTransport` 的异步更新请求与唯一编号等待协议回执。共享 PowerCommCore 在 Worker 执行入口使用可取消门闩，确保排队超时或取消后不会迟到写入；已开始的原子更新必须结算真实结果后，才允许结束批次、停止通信或关闭工程。断链取消当前子操作并保留手动批次，恢复后由用户重新双击。

Store 按实际逐点记录计算统计，部分完成与结果未知计入异常。手动批次开始时清理遥信与遥测两张表的上轮结果，使“本地模型状态”只投影当前一轮；静态不可执行原因继续保留，历史运行与累计覆盖依据由 Store 和报告追溯。停止或持久化失败不得显示正常完成提示。

## 9. 日志与可观测性

系统日志使用 `QLoggingCategory` 分类；最终可执行程序在 `main()` 中安装并持有
`PowerComm::Logging`，覆盖窗口创建、业务运行和数据库关闭阶段。唯一 Qt 6 入口安装该公共运行时，工程快照变化时切换 context 目录；日志服务晚于 QML、工程状态及协议生产者析构。`ui/qml/LogPageState` 订阅批量 UI 通知，以最多 2000 行的纯值模型提供级别/模块/内容筛选、复制和清空视图，不直接读写日志文件，不将报文与性能流混入系统日志窗口。完整协议报文、普通运行日志
与性能诊断日志分离；通用处理器、轮转和有界异步队列位于平台组件，产品侧
`PointMatchGuide::Logging` 分类和 `logging/logconfiguration.*` 只定义产品分类、Release 规则
和工程上下文路由。性能日志使用独立
目录和独立写入队列，避免通信报文过载时丢失关键诊断时间线；常驻探针在 GUI 主线程检测
事件循环迟到，并通过 `platform/diagnostics` 读取进程 CPU 与 RSS。探针保持每秒检测，活动期
按分钟汇总、空闲期按 10 分钟汇总；进程周期汇总只进入全局性能目录，卡顿告警及工程/协议
性能事件在工程打开期间同时进入工程性能目录。Qt 6 入口在安装日志及加载过滤规则后、构造工作流和 QML 引擎前启动同一 `PerformanceMonitor`，不依赖页面、工程或账号安全开关；作用域销毁时先完成页面及协议收尾，再停止探针，最后由日志服务排空最终性能记录。

日志导出由 `logging/logarchive.*` 枚举全局和当前工程的三类已落盘日志，按日期选择后生成
ZIP；它不操作正在运行的写入器，不排空队列，不修改源文件。QML 的 `LogExportState` 调用该实现；QML 打开弹窗时冻结工程目录，后台枚举并默认选择系统日志，日期修改使旧选择失效。打包仅消费所选文件值快照，忙碌时禁止重复操作及正常退出，析构等待任务收尾。ZIP 适配私有使用 Qt 6 Core
的 QZipWriter（现有 QXlsx 已要求该私有开发组件），不依赖 Widgets。每次最多 512 个文件、
原始内容最多 64 MiB。异步打包只持有文件值快照。QR 日志发送和筛选日志 CSV 已退役。软件更新入口目前仅说明不可用，不选择、接收或安装更新包。

关键分类包括 `log.app`、`log.project`、`log.db`、`log.import`、`log.validate`、`log.comm`、`log.sim`、`log.ptm`、`log.performance.runtime`、`log.performance.runtime.summary` 和 `log.performance.iec61850`。详细格式、轮转与归属规则见 [日志系统设计](src/docs/架构/日志系统设计.md)。

## 10. 测试架构

测试按风险和依赖分层：

| 层级 | 目标 | 示例 |
| --- | --- | --- |
| 纯单元测试 | 无文件、数据库、网络和 UI 的业务规则 | `pointtype`、`projectmode`、`corelogic`、`scdvalidator` |
| 解析器测试 | 最小临时文件和异常输入 | `historyeventparser`、`scdversion` |
| Store 集成测试 | 临时 SQLite 数据库中的多 Store 协作 | `mappingrebuild`、`storeintegration` |
| QML UI 测试 | offscreen 下验证状态、Model、页面和信号 | `qmlshell`、`qmlsimulation`、`qmlreport` |
| 协议接入回归 | 本机回环验证产品侧通信接入 | `qmlmastercommand`、`qmlnetwork` |
| IEC 61850/网络回归 | 验证 MMS 状态适配和网络事务规则 | `qmlnetwork`、`receivernetworktransaction` |
| 现场诊断 | 真实网卡、权限及通信闭环，按目标环境独立验收 | 不以离屏测试替代 |

测试覆盖和执行约束以 `AGENTS.md` 为准。测试层级应与生产模块边界一致，UI 测试聚焦行为、状态和信号，不承担像素级样式验证。

生产构建清单与代码模块保持同一边界：`src/CMakeLists.txt` 创建并配置主目标，
`src/cmake/qml.cmake` 维护共享工作流及 App 的源码清单，数据与日志依赖由对应的依赖 CMake 管理。测试目标继续由
`src/test/cmake/qmltests.cmake`、`qt6coretests.cmake` 和 `packagingtests.cmake` 独立组织，避免生产清单与测试清单相互混杂。
当前产品版本由 `src/CMakeLists.txt` 的 `PROJECT_VERSION` 以目标私有编译定义注入 App，
`qmlmain.cpp` 写入 Qt 应用元数据；发布脚本从同一构建缓存读取版本用于包名。
更完整的构建来源追溯仍属于版本管理规划。

## 11. 平台差异

| 能力 | Windows | Linux |
| --- | --- | --- |
| 桌面 UI、SQLite、IEC 104、MMS | 支持 | 支持 |
| MMS 102 端口 | 通常可直接绑定 | 特权端口，需要提升权限 |
| 发布打包 | `packaging/package_windows.bat`、Qt 6 windeployqt、7-Zip | `packaging/package_linux.sh`、Qt 6 qmlimportscanner、ldd |
| 网络系统依赖 | Winsock、IP Helper 等 | POSIX socket 与平台网络库 |

平台差异应收敛在协议适配、网络辅助和打包层，业务规则与 Store 接口保持一致。

发布脚本面向默认 Qt 6.8+ / QML Release 入口，从指定的生产 CMake 构建缓存确认源码、
产物路径、版本及 Qt SDK，不从 Debug 或其他构建目录猜测可执行文件。
QRC 内嵌产品 QML 和资源；打包层扫描其外部 Qt QML 导入，并收集主程序、QML 插件及
平台/图像/SQL 插件的动态依赖。Qt SDK 必须与构建一致，只部署与所选 Qt 6 SDK 匹配的插件。
目录包保持 `bin/` 与 `etc/` 相邻，QML 模块位于 `bin/qml/`；Linux 插件位于
`bin/plugins/`，Windows 插件按类型位于 `bin/` 子目录。`qt.conf` 和 Linux 启动脚本
定位包内依赖；61850 内核在 `bin/../etc/` 写配置，该目录须可写。
依赖不完整时停止打包，已存在的发布产物保留。

## 12. 第三方边界

- QXlsx/libxls：源码与集成由 PowerCommCore 统一维护，分别用于 XLSX 与 XLS 主站点表解析；产品 UI 层复用 `QXlsx::QXlsx` 输出 Excel 报表，本仓库不保存重复源码。
- PowerCommCore：通过公开 Qt/领域门面提供 IEC 104、IEC 61850、文件传输、SCD、RCD、CIME 和主站点表解析，以及
  GOOSE，并在其内部封装 lib60870-C、SISCO MMSLite/P61850。
- Qt 6.8+：唯一 QML 应用的事件循环、UI、线程、网络、XML、SQL、测试和跨平台抽象。Qt6Core5Compat 用于工程文本解码。
- PowerCommFoundation：与 PowerCommCore 同属 PowerCommFramework 且组件间独立；产品仅通过 `PowerComm::Logging` 使用公共日志运行时，不引入 QrTransfer、EquipmentIcons、Crypto、License 或 Updater。PowerCommCore 仍只输出 Qt 分类日志，不依赖 Foundation。

第三方类型和回调应由 PowerCommCore 门面转换为 `QString`、Qt 值类型和领域事件，避免第三方 API 扩散到业务层。本项目自带组件的许可证要求见 [第三方组件说明](3rdparty/README.md)，通信依赖的授权由 PowerCommCore 统一管理。

## 13. 演进原则

- 外部主站任务协同应形成独立的协议门面和任务领域模型，不与 IEC 104 远动业务通道混用。
- 对点任务应从工程属性中独立出来，固化模式、点表版本、参数和执行快照。
- 将页面状态中可复用的判断下沉至所属功能 Core 或明确的共享模块，保持 UI 可替换、核心逻辑可测试。
- Store 建表语句与对应的 `database/configschema.sql` 或
  `database/projectschema.sql` 必须保持同步，由 Schema 契约测试校验；不加入历史迁移分支。
- 新协议通过门面和统一点事件接入，不让业务引擎感知第三方协议栈对象。

## 14. 程序退出

默认 QML 入口退出时先销毁 QML 引擎和页面，再销毁注入状态、等待后台任务及协议收尾，随后停止性能探针、排空日志，最后销毁 QGuiApplication。工程状态析构先停止主站监视订阅，等待文件读取、导出和工程维护任务，随后拆除网络及工程快照，防止网络退出信号触发已失效工程数据的读取。

## 15. 文档索引

- [README](README.md)：项目能力、构建、测试和打包。
- [AGENTS](AGENTS.md)：开发规范与工作约束。
- [工程文档索引](src/docs/README.md)：文档分类、实现状态、权威来源和维护规则。
- [通信架构](src/docs/架构/通信架构.md)：现场网络、通信角色和报文方向。
- [对点模式介绍](src/docs/架构/对点模式介绍.md)：现有业务模式和职责边界。
- [数据库设计](database/数据库设计.md)：表结构、数据归属和 Store 映射。
- [日志系统设计](src/docs/架构/日志系统设计.md)：日志分类、格式和生命周期。
- [RCD/SCD 引用匹配策略](src/docs/校验与匹配规则/rcdscd引用匹配策略.md)：RCD 与 SCD Reference 匹配规则。
- [P61850 模型引用匹配策略](src/docs/校验与匹配规则/p61850模型引用匹配策略.md)：数据库点引用与 P6 模型匹配规则。
- [104 协议解析](src/docs/协议/104协议解析.md)：IEC 104 解析和交互细节。
- [QML 工作流运行契约](src/docs/运行契约/qml工作流契约.md)：当前页面、任务及模式实现契约。
- [接收方网络与对时](src/docs/架构/接收方网络与对时.md)：交换机方案、受控网络事务及 SNTP。
- [用户与参考资料索引](doc/README.md)：操作说明、标准及参考资料。
- [迁移验证记录](src/docs/验收记录/qt6qmlmigration.md)：分阶段验证、退役范围和待完成验收。

### 合成遥信布尔组合策略

RCD 工程文件仍统一由 PowerComm 公共门面解析。导入事务通过 `PointTableStore` 将原始 `mergedExpressions` 与点表、参与量一起保存到 `rcd_logic_expression`；重导入清除同工程旧公式，失败整体回滚。`StationRemoteCheckRepository` 在同一读取快照中将参与量唯一匹配到 SCD ST 遥信，协议元数据包含实际子信号，不为合成输出伪造单一 SCD 映射。

`YxCompositePolicy` 是已解析表达式的布尔验收规则求值器，不解析工程文件。支持 2～6 个唯一输入、正极性或取反输出、`!`、`&/&&`、`|/||`、`=/==/!=`、括号、0/1；可递归引用生成量，表达式限 4096 字符、嵌套限 32 层。未知/循环依赖、歧义映射、算术及函数均拒绝执行。按 Gray 顺序生成全部组合并追加全零输入，末态输出按公式及 RCD 输出极性计算。

页面单独选择一个合成点，以单点 `YxBatch` 复用工程互斥、审计和继验。`basis.composite` 冻结公式、输入别名、引用与 SCD ID；当前定义不同则拒绝继验。`YxStrategy` 顺序更新输入，每项更新具有超时及实际回执记录，全部确认前不采纳输出。之后向全部参与通道逐一提交总召，按通道及请求编号接收 COT=20 的目标遥信，并要求每路总召成功结束；自发上送、过期请求、缺点、坏品质或总召失败均不能替代本轮证据。未变化点允许保留原协议时标，报告同时保存总召编号、来源和接收时间，不把总召当作变位时标测量。总召完整通过后再进入稳定保持，期间继续监测自发上送的值、品质和时标。总召数据的 TEST、无效时标标志、无效双点状态按坏品质处理。不得混用自动复归；中断不自动清理已写输入，继验重做全部组合。

站内汇总报告在普通可测试映射之外，按 RCD 点定义纳入合成点及 Gate 通讯点，不要求特殊输出拥有单一 SCD 映射；未执行特殊点计入总数和未执行数，即使当前策略无法执行也不隐藏。Excel/PDF 的“合成逻辑”证据包含公式、输入值、逐项写入回执、期望输出和各通道观测；最终全零指输入，不保证输出为零。

总召通过 `PointMatchTransport` 值类型接口与信号传递；QML 适配器调用 PowerComm 公共请求门面，按通道内唯一在途请求关联样本与完成通知，不在产品侧解析 APDU。总召不携带线上事务 ID，关联范围由底层通道串行总召及事件顺序限定。输入全部实际更新成功后才能开始总召，反馈超时独立计时；停止或保存失败立即释放结果订阅，不取消已经发往远动机的总召，也不清理输入，底层尚忙时继验的新总召被拒绝。每次提交及终态进入原追加式策略证据，无新表。

### 取反遥信主动序列

RCD 导入使用公共解析门面返回的极性字段，在产品映射边界将 `Positive/0` 归一为 0、`Negative/1` 归一为 1（文本不区分大小写）；未知值在预览时拒绝，写入端再次检查并回滚，不能通过 `QString::toInt()` 将未知文本默认为正极性。历史已误存的数据不迁移，需从原 RCD 重新导入。

普通主动策略按 RCD 极性冻结 `basis.inverted=true`（正极性省略该键，保留既有检查点比较语义）。MMS 输入始终为 0→1→0，取反点的 104 期望为 1→0→1；初始反馈、所有参与通道、稳定保持、异常处理沿用原规则，不自动总召补初始反馈。正/反极性点可在同一主动批次逐点执行；极性变化时拒绝继验。取反点也支持延时自动复归，按下述极性观测契约执行。

报告策略名称仍表示输入序列，完整证据明确记录 RCD 取反、每阶段输入和期望输出。取反项的动作/复归主字段留空，避免把输入置 1/置 0 的时间误作输出动作/复归时间；实际阶段触发、通道协议及接收时标保留。末态输入为 0、远动输出为 1，中断不自动复归。表结构不变。

合成输出极性使用 `basis.composite.inverted=true` 冻结，正极性省略该键，兼容既有正极性检查点依据。先完整计算原根公式，再对最终结果取反一次；参与量、嵌套公式及输入组合不变。不得同时叠加普通点的 `basis.inverted=true`；极性字段非布尔值或数据库极性不为 0/1 时拒绝。原值以 `formulaValue` 保存，`expected` 表示应用极性后的 104 期望值；每阶段报告同时列出二者。合成点选择项标识“输出取反”，正反两种极性均执行逐组合四通道总召及稳定保持，末态全零输入不意味着输出为零。极性变更拒绝原批次继验，不与延时自动复归混用。

延时自动复归按冻结的 `basis.inverted` 向 `YxAutoResetPolicy` 传入动作值：正极性为 1，取反为 0，复归值为其反值。取反点先确认输出 1，再将 MMS 输入置 1，观察输出动作 0、自然复归 1；观察期间不修改 MMS 输入。规则直接识别实际值，不翻转或覆盖原始样本，`autoResetResult.actionValue/resetValue` 与逐通道动作/复归证据保留实际输出含义。延时、偏差、通道时差、稳定保持与异常规则保持一致；结论冻结后才独立清理输入，清理不得补足自然复归证据。取反项动作/复归主字段留空，逐通道真实时标与本机触发时刻保留在过程证据中。正反点均可批量执行及继验，极性变化仍拒绝继验；合成逻辑与自动复归仍不混用。

通讯中断/遥测全点自动策略由 `stationremotecheck/core/StationSequence` 负责全点初始态、逐点变化、独立全点终态及继验状态重建；`SimulationPageState` 管理授权和工程锁。传输门面提供通道/请求编号标记的总召遥测样本。批次继续使用 `YxBatchStore` 的只追加 JSON 存储（历史表名 `station_yx_batch`），初始撤销旧结果及最终全点结论分别与检查点原子提交。具体范围、数值单位和恢复契约见 [QML 工作流契约](src/docs/运行契约/qml工作流契约.md)“通讯中断与遥测多通道自动策略”。

### 全点遥信、版本重验与 SFTP 边界

`StationSequence` 的 YX 分支负责全点输入清零、逐点 0→1→0 与独立全点终态总召，极性只作用于预期输出；COMM/YC 原契约不变。普通遥信新任务从 QML 入口进入全点流程，`YxBatch` 保留历史检查点继验及自然复归/合成编排，不混用两类检查点。普通 `StationRemoteCheckEngine` 间隔放宽到 10～300000 ms，使用 Qt 精确定时器。

`projectdata/compare/FileDifference` 经 PowerComm Data 公共解析门面比较 SCD、RCD 四遥/公式和监控信息 XLS/XLSX。`FileComparisonState` 在工作线程读取 Store 的既有映射与人工预验收确认，文件内容摘要或字段变化时生成保守重验候选；不修改验收数据库结论，导出冻结比较快照。此保守依赖策略避免漏掉解析字段外变化，也会增加重验范围。

`platform/filetransfer/SftpTransfer` 只管理系统 OpenSSH 客户端、冻结传输副本、路径编码、限时、取消及原子发布，不处理工程语义；`ui/qml/FileTransferState` 编排身份授权和冻结报告完整性校验。复制/摘要及校验在 QtConcurrent 中只传值执行，进程状态由 QProcess 信号驱动。忙碌状态纳入工程/正常退出保护，析构等待准备任务并终止、回收子进程。SFTP 不是 IEC 104/61850 实现，不引入协议栈副本；Windows/Linux 都要求系统提供 `sftp`。上传新建随机批次目录、不覆盖既有远端文件；下载不覆盖已有本地文件、不自动导入。私钥由 OpenSSH 使用，应用只传身份文件路径；主机密钥必须已受信任，不提供跳过校验选项。

### 验收证据完整性补充

`StationSequence` 和合成 `YxStrategy` 从每通道目标点收到本轮总召样本开始，持续监视该点的自发上送，覆盖等待其他点/通道总召完成的时间；异常值或品质立即中断。自发事件不能替代总召样本、完整点集或成功终态。新阶段不沿用旧阶段监视基线。

静态校验和版本差异导出由 `projectdata/report/StaticReportExport` 编排，依赖共享 TableReportWriter、ReportIntegrity 与 Store 的 ReportAuditStore；共享 Writer 仍只生成值快照文件。UI 先授权并冻结账号身份，后台任务写入报告编号、签署人及时间，封存只读 XLSX 和摘要清单，在独立配置库连接中追加审计。目标报告或清单存在时拒绝覆盖；封存或审计失败不报告成功，审计失败撤回新文件。不修改现有数据库结构。

### 版本重验任务与下载容量控制

`store/metadata/ReacceptanceStore` 管理跨版本重验台账及其结果关联，只使用 SQLite/Qt 值类型。导入 Worker 在修改点表前冻结当前 PASS 映射、最新人工 PASS 和未完成任务，版本登记后同事务建立 `reacceptance_task`；失败整体回滚。按 source、点类型和归一化 IOA 标识重验对象，不绑定可能被重建的 mapping_id；新文件版本即使内容相同也保守重验。台账绑定当前 SCD/RCD/监控信息表全部版本编号。旧未完成任务转为 SUPERSEDED，新任务继续覆盖；历史 PASS 和原始验收档案不改写。

MappingStore 新增验收档案和人工 PreAcceptanceStore 确认在原结果事务中回写任务状态与证据编号。跨来源结果不能互相关闭；人工验收仅允许建单后创建的新批次关闭任务，旧批次的新确认也不计入。FAIL 保留任务待重验，再次 PASS 后完成；再次文件变更重新建单。版本比较页可重新读取、展示并封存导出台账，报告快照携带未完成数量和版本/点/证据编号。删除或改地址的点不会自动算通过，保留待重验，需按新点表核实；不提供手工一键置通过。当前仍保守覆盖，不声称精确依赖影响分析。

SFTP 下载启动前要求磁盘可用空间覆盖配置下载上限（默认且最多 256 MiB）及 32 MiB 余量，传输期间每 50 ms 检查暂存大小和可用空间，异常终止子进程并清理临时文件。Linux/Unix 另外使用子进程 RLIMIT_FSIZE 硬限制文件大小；Windows 使用周期检查，终止前可能存在短暂超限，不承诺硬上限。最终发布仍检查大小、进程成功和目标不覆盖。进程回收后才释放忙碌状态。
