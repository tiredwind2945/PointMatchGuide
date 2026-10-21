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

各模式线上协议和数据方向见[用户指南](docs/user/README.md)中的流向图。

## 3. 工作模式

工作模式是工程的业务属性，决定本工具承担的通信角色和可用页面，而不只是界面显示选项。

| 模式 | 标识 | 本工具职责 | 实现状态与能力边界 |
| --- | --- | --- | --- |
| 站内远动校核 | `station_remote_check` | 同时模拟 104 主站和 61850 间隔层设备 | **当前：**启用本地闭环、后台核对及 A/B/C 网配置 |
| 模拟主站对点 | `master_station_simulation` | 模拟 104 主站，配合继保仪或真实装置发点 | **当前：**启用 104 主站能力，不启用本机装置模拟和后台自动核对 |
| 主厂站自动对点 | `master_station_point_match` | 厂站端执行器和 61850 装置模拟器 | **当前：**104 逐点下发驱动全遥信/遥测冻结任务及本地执行报告，工作台不提供本地范围配置、历史任务继验或单点重发；不启用本机主站判定；**待完善：**独立外部任务协同接口 |
| 顺序转发模式 | `sequence_forwarding` | 按 RCD 同类型顺序更新 61850 模型 | **当前：**已接入模式选择、顺序持久化、遥信/遥测手动综合批次、本地模型更新、运行快照和逐点尝试记录 |

模式能力集中由 `pointmatch/common/core/projectmode.*` 的 `UiPolicy` 表达，QML 状态根据策略开放页面和通道。禁止在各业务槽函数中重复散布模式字符串判断。

现行执行与验收职责见[工作流契约](docs/development/workflow.md)。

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
├── docs/                     统一文档入口
│   ├── user/                 用户手册、模式指南与离线帮助图
│   ├── development/          工作流、数据规则与通信运行契约
│   └── reference/            标准、草案、方案与参考软件原始资料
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
│   ├── simulation/           104/61850 模拟共享规则
│   ├── store/                通用持久化能力
│   │   ├── facade/           工程创建、会话与维护组合门面
│   │   ├── metadata/         用户、最近工程及工程元数据
│   │   ├── configuration/    通道、对点及点表导入配置
│   │   └── pointdata/        IED、点表与映射 CRUD
│   ├── ui/                   QML 表现层与无 Widgets 的任务适配
│   │   ├── context/          工作流准入值契约
│   │   ├── qml/              工作流资源与表现层
│   │   │   ├── pages/        QML 页面、面板、对话框与窗口
│   │   │   ├── states/       用例编排、异步生命周期与通信适配
│   │   │   └── models/       值快照及筛选 Model
│   │   └── widgets/          纯视觉 QML 控件与原生 Quick 窗口适配
│   ├── logging/              产品分类/上下文策略、性能探针与日志归档
│   ├── resources/            图片、字典和 QML 视觉资源
│   └── test/                 按生产模块镜像的测试及 CMake 清单
├── packaging/               Windows/Linux 发布打包脚本与资源
└── prototypes/               网页交互原型及资源同步入口
```

新增或调整顶层、`src` 一级及架构关键二级目录时，必须同步更新本图；更细的内部结构由对应模块或专题文档维护。

### 4.1 App 与 UI

- `src/app/qmlmain.cpp`：唯一应用入口，负责 QGuiApplication、配置库、日志与性能运行时、状态对象及 QML 引擎组装，通过初始属性注入状态，不承载页面业务规则。
- 工程管理是启动入口。只有工程数据库成功打开后才进入工作台；取消选择或关闭管理页退出应用，打开失败保留管理页及错误信息。工作台顶部工程栏可以重新打开管理页。
- `src/ui/context`：工作流步骤准入的轻量值契约。
- `src/ui/qml`：默认 Qt 6/QML 表现层，包含五步导航、主题、工程导入文件总览、静态校验、通道建立、站内远动校核、后台验证、主厂站对点、顺序手动转发及模式报告工作台。`ImportPageState` 在 QtConcurrent 任务中调用 Store 的 `ProjectOverviewReader`，只向 QML 发布值快照；QML 不直接访问数据库或协议。读取使用任务内独立的只读连接，在同一读事务内冻结工程信息、当前文件及点数；快照读取本身不建表、不更新最近工程或活动工程单例；成功的用户打开操作由工程管理状态另行登记最近工程，单纯刷新不登记。四类导入由 `projectdata/import` 的 `CimeImportTask`、`EngineeringImportTask` 复用现有 Worker。SCD 先预解析并选择 IED，RCD/主站点表预解析后确认偏移，主站模拟模式允许无 SCD 导入 RCD/主站点表，其他模式及 CIME 保留先有 SCD 的前置条件；稳定副本、数据替换、偏移保存、必要的映射重建和版本登记按原事务契约提交后才刷新页面。预览不持有数据库连接，取消或失败清理副本及工程导入锁；令牌仅允许提交一次。关闭工程丢弃在途读取结果，写入期间禁止关闭、切换和重复导入，销毁状态时等待任务释放连接。`src/app/qmlmain.cpp` 通过初始属性注入状态，QML 引擎先于状态销毁。该入口不加载 Widgets，是 `pointmatchguide` 唯一构建入口。保留 `PointMatchGuideQml` 配置命名空间，不自动合并旧配置库。安全开关开启时由 `AccountState` 完成登录、首次改密和操作授权后进入工作台。
- `src/ui/widgets`：不承载工程业务规则；`qml` 子目录提供由页面注入主题色的纯视觉 Qt Quick 控件，通过工作流 QRC 发布，`QuickWindowChrome` 仅适配原生窗口交互。菜单统一使用共享 `Menu`、`MenuItem` 和 `MenuSeparator`，包括自动生成的子菜单入口；菜单、下拉选项和工具服务弹层复用 `MenuBackground`，页面只配置内容、主题和交互。目录名不表示依赖 Qt Widgets。
- `src/ui/qml/pages` 保存 QML 视图，`states` 保存页面编排和通信适配，`models` 保存只消费值快照的文件、日志与主站数据模型。模型不访问数据库或协议；资源清单保持既有 QRC URL 与别名。

UI 只负责展示、采集输入和触发用例，不应包含协议编解码、SQL 或核心判定算法。

表格复制由 `ui/widgets` 的 `TableClipboard` 和共享 QML `TableCopyMenu`/`TableCopyHandler` 提供。页面从当前显示模型或值行取得文本，弹出菜单时冻结单元格和整行快照；剪贴板适配只读取值模型、写系统剪贴板，不访问工程、数据库或协议。整行按表头顺序包含隐藏的数据列，排除纯操作和勾选列；单元格保留完整原文，日志内容使用完整消息而非截短摘要。

帮助菜单集中提供主题切换、文档中心和“本页帮助”（F1）；工程管理页也提供无工程时的使用说明入口。`WorkflowState` 通过 Qt parent-child 持有 `DocumentationState`，后者只读取固定白名单中的 QRC Markdown 手册资源，不依赖工程、数据库或协议。本页帮助接收当前工作流步骤和模式标识，以固定文档目标定位五步及四模式的文章、章节；不读取业务点表或调用通信。`documentationwindow.qml` 提供独立非模态阅读窗口、目录、章节定位、八篇文档搜索、当前正文查找、复制和字号调节，主题色由主窗口注入。全文搜索只处理内置正文，使用 QtGui 原生 Markdown 解析得到的可见文本建立值数据缓存，结果携带文章、章节、摘要及命中位置供阅读层导航；Ctrl+F 继续查找当前正文。`ui/widgets/MarkdownDocumentStyle` 只负责 Qt Quick 文本文档的视觉排版，不改写正文语义或访问业务状态。主窗口退出时关闭阅读窗口。内置正文直接复用 `docs/user/` 中的现行用户文档，随应用版本编入资源，内部链接仅导航到已收录文章。

QML 工程管理由 `ProjectManagementState` 编排新建、模式选择、最近工程读取、只读选中预览、移除快捷入口及已关闭工程的编辑/删除确认。预览复用 `ProjectOverviewReader` 的任务内独立只读连接，发布元数据及当前文件值快照；只在选择仍匹配时采纳结果，销毁时等待读取结束，预览不改变活动工程或最近打开记录。
`store/facade/ProjectSessionRepository` 组合各工程 Store，在同级临时目录完成完整建表、
工程记录和 INI 副本后发布新目录；不访问活动工程单例、不覆盖同名目标，失败只清理本次暂存目录。
`store/metadata/RecentProjectRepository` 在任务线程独立连接 QML 配置库并复用 ConfigStore，
只为成功打开且仍被会话接受的工程登记规范路径；读取最近列表时在同一事务内删除本地目录已不存在的记录，清理失败回滚并报告错误，目录恢复后须重新打开才能登记。移除记录不删除工程数据。
QML 新建时可选择四种模式；顺序转发工作台只开放手动批次，不规划迁移自动转发。创建期间禁止工程切换、
通信启动和正常退出，其他界面仍以原有工程保护条件控制切换。

工程维护由 `store/facade/ProjectMaintenanceRepository` 提供独立连接及值快照，编辑保持目录和资料路径不变，同步工程库、`project_info.ini` 和已有最近工程记录；删除必须确认冻结的规范路径，并拒绝当前活动工程、非法工程、符号链接及源码仓库。提交前重新核对快照并取得 `.qmlimport.lock`，确认与写入期间禁止切换工程、导入、通信启动及正常退出。移除最近快捷入口仍不删除数据。

文件查看由 `FileContentState` 编排 `projectdata/import/FileContentTask`：Store 读取已提交点表、当前文件登记及 IED 元数据；ProjectData 仅为 RCD 原始合成表达式复制并核验登记副本的大小/MD5，再调用 PowerComm::Data 公共解析门面。副本缺失或变化只影响表达式展示，不影响数据库点表读取。Model 仅持有值行；Excel 导出冻结当前可见筛选结果并复用 `TableReportWriter`，后台导出期间保护工程会话与退出。

### 4.2 UI 状态、任务与 Models

`src/ui/qml/states` 的状态对象编排所属功能的 Core、ProjectData、Simulation、Store 或协议门面，管理异步任务、输入冻结和页面状态。QML 只展示状态、采集输入及触发用例；状态不得反向依赖 App 或 QML 对象。跨页面协作由持有状态的上层对象显式注入或连接信号。

模式工作台的状态展示由 `StationAutoModel` 和共享 `PointMatchTableModel` 将业务快照投影为五种展示状态；QML `ValueTable` 只在对应状态列绘制图标和底色，说明保留详细原因。展示分组不改写业务结果、持久证据、报告统计或异常筛选；本地模型更新成功与人工确认、后台核对及外部验收分别解释，完整规则见[工作流契约](docs/development/workflow.md#页面状态与导航)。

模式专属任务放在 `src/pointmatch/*/ui`，例如后台验证及主站点定义转换；这些文件不依赖 Qt Widgets。可复用规则和状态机归所属 Core，不持续堆入页面状态。Model 保存值快照并提供筛选、选择和展示，不直接访问数据库或协议栈。

`simulation/MmsReferenceIndex` 只消费 IED 名和工程引用，装载时建立完整及剥 IED 前缀的 P6 兼容引用索引。`QmlPointMatchTransport` 用该索引将 MMS Write/控制回写定位到完整工程引用，不为单条通信事件扫描全量点表。索引不继承 Qt Model，不保存点值或界面状态；原独立模拟点值 Model 及快照类型已退役。

### 4.3 已退役范围

独立 IEC 104 Client/Server、文件传输、网络排障、独立文件差异工具、GOOSE 仿真及顺序自动转发不再作为产品入口保留；文件版本比较与主站 104 操作仍由 QML 工作流提供。

QR 日志发送、自定义 MMS 端口和关于窗口版本显示已明确退出当前范围。不因旧需求恢复已退役源码或扩展当前能力。共享规则、Store、Report、QML 使用的纯任务和 Model 按实际依赖保留；数据库 Schema 和 `PointMatchGuideQml` 配置命名空间不因界面退役改变。

### 4.4 共享业务规则

仓库不设置通用的顶层 `src/core`。共享规则按所有权归入最接近的功能模块：

- `src/projectdata/pointtypes.h`：供 Store、导入、校验、对点、模拟和报告共同使用的稳定点类型及 IOA 归一化规则；Store 对该文件的类型依赖是允许的共享值类型依赖，不表示 Store 可以依赖 ProjectData 的流程实现。
- `src/projectdata/matching`：引用、名称及网关通信控制点语义匹配。
- `src/simulation`：104 命令规则及只消费引用快照的 MMS 引用索引。
- `src/store/*/*types.h`、`src/store/pointdata/pointdatarecords.h`：按持久化所有权划分的稳定值对象。

共享业务规则不得依赖 Qt Widgets。若业务对象需要异步通知，使用 `QObject`、signals/slots 或纯数据回调，而不是操作界面控件。

### 4.5 对点模式

`src/pointmatch` 采用功能优先、模式内分层的结构：

- `common`：模式标识、`UiPolicy`、通信抽象、选择规则、值判定和公共适配；作为底层共享模块，不得反向依赖具体模式。
- `report`：跨模式报告聚合入口，可以读取各模式公开结果和 Store 门面，但不得包含模式业务规则或依赖 UI。
- `stationremotecheck`：站内远动校核及后台核对。
- `masterstationsimulation`：由 `ui/qml/states/MasterStationMonitor` 消费 NetworkPageState 的当前通道事件，提供会话级接收监视、工程主站点表展示、总召、遥控/遥调单步操作、报文/事件诊断及对时/链路操作，接收监视本身不产生验收判定或持久化结果。默认 Qt 6 版本的数据模拟页同时提供人工预验收面板，由 `PreAcceptanceState` 编排所有已启用 104 通道的同步人工预验收；`masterstationsimulation/core/PreAcceptancePolicy` 校验主站工程基准及人工确认，Store 冻结批次主站点表、文件版本、静态校验摘要、通道与操作员，追加保存接收/执行回执及人工确认，模式 Report 构建厂站侧预验收报告。点表文件只能通过数据导入页加载并持久化；预验收与接收监视均以已导入工程主站点表为基准，RCD 只作可选校验资料，不提供临时加载、来源切换或 RCD 回退。收到数据或执行回执不会自动判为通过。断线结束为 INTERRUPTED，保存失败保留待提交事件并冻结工程直至重试。`masterstationsimulation/store/MasterStationPointRepository` 在独立只读事务中读取当前主站文件登记及已保存地址，再由模式 UI 层 MasterStationPointImport 校验为点定义；不重新解析源文件，不写工程资料。工程变更和通信目标切换使在途读取失效；通信启动后不得替换点表，断开后自动同步。 `MasterStationCommandState` 仅绑定当前客户端的协议门面，肯定预置确认后按冻结参数执行/撤销；一次维护一个已确认预置，断线和命令失败清除执行资格，不自动重发。 `MasterStationDiagnostics` 消费网络状态层仅针对当前通道转发的原始帧与事件，以有界会话模型展示本机记录时间；切换工程或通信目标清空。链路操作通过原协议门面执行，存在未结束的遥控/遥调上下文时拒绝，不将请求提交描述为远端成功。
- `masterstationpointmatch`：主厂站自动对点、模式专属映射/报告和执行记录。
- `sequenceforwarding`：顺序转发任务、执行记录、专属报告构建/导出和页面编排。

模式之间不得直接包含彼此的 UI 或 Store；底层复用归 Common，跨模式报告读取归 `pointmatch/report`。Builder 只聚合本模式公开值对象，不访问文件或查询 Store；Writer/Exporter 可输出冻结快照，仍不查询 Store 或依赖界面。站内 `models` 保存值表格，后台比对任务位于模式 UI，独立连接和事务位于对应 Repository。

各模式在 QML 数据模拟页展示独立的执行状态、连接状态、统计及错误反馈；主站模拟预验收同时保留人工确认状态区。页面反馈不替代持久化的逐点结果与历史报告。

模式目录内部按需拆分 `core/`、`store/`、`report/`、`ui/`。模式 Core 不得依赖同模式 UI；模式专属报告只消费本模式的公开值对象，不主动查询 Store，也不依赖 Widget。底层跨模式复用必须提升到 `pointmatch/common` 或现有共享模块；读取多个模式结果的高层报告聚合归入 `pointmatch/report`，不得下沉到 `common`。通用协议模拟器、共享报告值对象/Writer 和 DB 门面不归入任一模式。

### 4.6 ProjectData 与 Report

- `PowerComm::Data`：解析 SCD、RCD、CIME、主站 Excel 点表和后台历史事件，产品侧不保留这些解析器副本。
- `src/projectdata/import`：管理工程文件目录、复制、登记和导入事务，并在工作线程中编排 PowerComm::Data 解析和 Store 写入。
- `src/projectdata/matching`：提供 Reference 和点名称语义匹配规则，供校验、映射及对点模式复用。
- `src/projectdata/compare`：通过 PowerComm::Data 公共解析门面构建 SCD/RCD 记录并计算版本差异，不依赖 Tools 或 UI；QML 在静态校验页比较稳定副本并导出完整差异快照。
- `src/projectdata/mapping`：在独立数据库连接上编排确定性映射重建和人工映射维护；人工维护必须复核读取快照、点类型及 RCD 唯一聚合根，在同一事务更新关联、备注及人工标记。关联变更清除最近测试缓存，保留追加验收历史；可以依赖 Store 接口，但不承担表级 CRUD。
- `src/projectdata/report`：编排静态校验与版本差异记录封存，复用共享 Writer/完整性工具和 Store 审计接口。
- `src/projectdata/validate`：执行单文件及跨文件规则，并承载异步校验 Worker。`FileValidationWorker` 按冻结的分类直接调用各 Validator，解析器和校验规则保持独立，不另设纯转调管理器。
- `src/report`：集中保存跨功能共享的报告值对象及 Excel/PDF Writer；模式统计与明细构建归入对应 `pointmatch/<mode>/report`，跨模式聚合入口归入 `pointmatch/report`。Writer 只消费稳定报告值对象，不依赖 Qt Widgets 或页面对象。`ReportIntegrity` 统一封存、无覆盖文件发布和撤回，不访问 Store；审计由各导出用例通过 Store 完成。

解析器只负责把外部格式转换为稳定领域结构；校验器负责解释结构是否满足工程规则。两者分离后，可以直接构造领域数据测试校验规则，也可以用最小文件样本测试解析器。

耗时导入通过 Worker 在工作线程执行，结果以信号返回 UI 状态。

### 4.7 Store 与数据库门面

- `src/store/facade`：工程会话、创建与维护的组合门面，组合通用 Store，并提供独立连接及值快照；它不是底层 Store 可以反向依赖的基础层。
- `src/store/metadata`：用户、最近工程、工程元数据、导入文件记录及连接/Schema 校验基础设施。
- `src/store/configuration`：通道、自动对点参数和点表导入配置。
- `src/store/pointdata`：IED、点表及映射 CRUD；映射重建流程位于 `src/projectdata/mapping`。
- `src/pointmatch/*/store`：只保存对应模式的运行、结果和尝试记录。

根目录 `database/` 是 SQLite 目标表结构和设计文档，`src/store/` 是运行时持久化代码。二者职责不同，因此代码目录使用 `store`，不使用 `database`。

业务层不直接拼接 SQL，也不持有 UI 状态。数据库代码只面向当前表结构，不承担历史数据库迁移；
表结构变化必须同步修改对应的 `database/configschema.sql` 或
`database/projectschema.sql`，并通过 Schema 契约测试。

QML 通道状态 `ui/qml/states/networkpagestate` 由导入状态持有，页面卸载不释放通信。通道显示和配置/启动权限统一消费 `ProjectMode::uiPolicy`：主站模拟仅 104，顺序转发仅 61850；无工程及未知模式均拒绝。隐藏的通道也由状态层阻止写配置或启动服务。配置快照和事务读写由
`store/configuration/channelconfigrepository` 管理；104 容量按模式限制：站内远动校核和主站模拟最多四个远动机，主厂站自动对点最多一个主站对点模块，顺序转发不使用 104。容量内的公共 Client 独立运行，普通监视及旧闭环消费当前通道，主厂站转发消费唯一模块；站内自动遥信及人工预验收独立订阅带通道编号的四路事件，不混合同 IOA 来源，不自动故障切换。61850 网络计划沿用平台纯规则；无 Widgets 的
`platform/network/common/qmlnetworkoperation` 通过独立提权助手应用并验证网络后才启动公共 MMS Server。
通道页统一启动由 `NetworkPageState` 事件驱动编排：按模式先校验全部未就绪配置，等待 MMS 真实运行后才派发未连接的 104 Client；聚合启动只登记一次自动导航请求。失败或取消不派发后续阶段，重试保留已就绪服务，不自动启动对点任务。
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

平台命名用 Service、Runner、Query、Executor 表达职责；查询只返回值快照，系统修改必须经平台 Executor，页面不执行网络命令。

- `PowerCommFramework`（默认位于同级 `../powercommframework`，兼容更名前的 `powercommfoundation` 路径）按组件接入。产品启用 Core 的 Data、IEC104、IEC61850Server（QT6_LEGACY）和 TimeSync 公共门面；`foundation/` 仅启用 `PowerComm::Logging`。协议内核、解析器、通用日志处理器、异步写盘与轮转在框架维护；产品负责 QtSvg/QML、日志分类、工程上下文及日志归档编排。
- `src/integration/powercomm`：产品侧 PowerCommCore 适配边界，只暴露公共
  Qt/领域值类型，不暴露 lib60870、MMSLite 或 P6Data。
- 应用启动阶段通过 `PowerComm::PlatformHelpers` 的统一入口处理核心提权辅助
  进程，不感知 PrivPort、GooseRoot、JSON 载荷或内部命令格式。
- 通道建立页的 IEC 104 只配置对端地址及协议参数，使用操作系统路由，
  不指定本机网卡、不绑定工程保存的本机 IP，也不修改 IP、掩码、网关或 DHCP。
  页面只保留保存并连接及正式协议状态，不提供独立 TCP 连通性测试。
  站内远动校核和主站模拟最多四路远动机，各自持有一个 PowerCommCore Client，共用端口、公共地址 CA 等协议参数；普通点表监视及旧闭环仅消费当前通道，站内自动遥信及人工预验收接收全部启用通道并保留来源，控制只发到当前通道，不自动跨通道故障转移。切换需先断开全部连接。
  通道地址、启用状态与当前序号随工程保存。上述两种模式的新工程默认显示一个远动机，可增删至一到四个；删除要求配置已加载、104 与 61850 均停止且无活动任务、后台操作或待确认方案，至少保留一个。删除后紧凑重编号，保留未删除的当前端点；若删除当前通道，优先选剩余启用通道，无启用通道时保留有效序号，连接前仍须启用通道。打开工程时按已配置地址、启用状态及当前通道恢复可见范围，增删仅在显式保存或保存并连接后持久化。主厂站自动对点只配置一个主站对点模块，不提供增删或当前通道选择；状态层在配置与启动入口同样执行模式容量限制。主厂站工程的已保存配置若含多通道，加载时保留原当前通道的端点及启用状态并折叠为通道 0，禁用并清空其余通道；打开工程不写库，下次显式保存只写归一化后的配置，既有表结构不变。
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
| 站内结果、全点检查点及后台采集批量保存 | QtConcurrent 线程池 | 冻结值请求、独立 SQL 连接、真实提交回执；完成前保护会话 |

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

QML 账号由 `ui/qml/states/AccountState` 持有会话，`store/metadata/AccountRepository` 复用 ConfigStore 与 PasswordSecurity，不依赖活动工程单例或 Qt Widgets。初始化、登录、改密、用户管理、密码复核在 QtConcurrent 中使用任务专属连接；账号变更和安全审计在同一事务提交，审计失败回滚且拒绝放行。短时权限检查重新读取有效账号与角色，不等待数据库锁；密码、散列不进入 UI 列表或审计。账号列表及最近 200 条审计仅管理员可读；禁止删除当前账号和最后一个启用的管理员。

QML 的导入、新建、校验、后台验证、网络写入、通信命令、自动对点及报告导出在 C++ 状态入口执行角色校验。通信启动、网络恢复、104 总召/链路/遥控遥调、对点启动和报告签署另需口令复核；停止通信/任务保留直接操作能力。授权只在原对象、原动作的单次回调内消费，等待期间禁止改变工程、网络参数和对点选择，断线、对象销毁、快照失效或取消使待执行动作失效，不保留通用免密票据。密码散列异步计算；析构等待账号任务退出，QML 正常关闭在认证/授权过程中受保护。退出账号必须先关闭工程并结束工程相关任务，避免跨账号复用在途通信和结果；对点运行冻结登录者姓名，报告签署/封存记录真实身份。

### 7.2 `project.db`

位于每个工程目录，保存工程独立数据。每个 `project.db` 只允许一个工程；新建过程可暂时
没有 `project` 记录，正常工程必须恰有一条，打开或初始化发现多条记录时拒绝使用：

- 工程元数据和工作模式。
- 导入文件记录和 SCD 版本信息。
- IED、SCD 点、RCD 点、主站点和 CIME 记录。
- 点映射及人工确认状态。
- 104/61850/后台通道配置。
- 自动对点参数、执行结果；主厂站任务另冻结任务 UUID、原操作员、完整文件/映射/通道依据和遥信/遥测点集，以只追加样本与生命周期事件保留后台继验数据契约及历史报告；当前工作台不提供历史任务继验入口。静态校验结果不入库，仅在工程 `project_info.ini` 留存最近校验时间。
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

`StoreSchema` 复用当前必需字段校验与建表 SQL 错误处理。IED、点表、映射和通道配置 Store 的 `createTables` 只创建缺失的当前表；已有表缺字段时在执行 DDL 前返回错误，保留原结构、数据和调用方的外键设置，不补列或删表重建。建表 SQL 失败同样返回错误，工程创建门面据此回滚并保留诊断。RCD 导入仍要求全部相关表和字段已存在，复用同一校验器；读取工程不执行建表。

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

QML 新建工程的 SCD 前置条件由 `ProjectMode::UiPolicy::creationRequiresScd` 统一表达：主站模拟预验收可手填工程信息，无 SCD 创建完整空工程，随后在数据导入页导入必需的主站点表及可选 RCD；其他模式必须选取 SCD 并至少选择一个 IED。主站模拟也可选择 SCD，此时与其他模式共用 `projectdata/import/projectcreationtask` 的 PowerComm::Data 稳定副本预解析、工程信息与解析摘要展示及 IED 选择流程；所选 SCD 读取失败时拒绝创建，只有明确清除可选 SCD 后才能按空工程创建。带 SCD 创建时在暂存工程内复用导入流程，只写入所选 IED 和点位；Store 门面负责将已登记文件路径改为最终目录并发布完整工程，未成功导入不发布。无 SCD 创建复用 `ProjectSessionRepository` 的完整建表、元数据写入及发布流程。两条路径均异步执行，失败只清理本次私有暂存目录，不覆盖已有工程。

间隔归属由 `store/pointdata/BayStore` 保存工程内的完整名称及 RCD/主站点身份绑定；导入 Worker 在原点表事务中消费 PowerComm 公共解析结果的 `bayName`。RCD 显式归属优先，否则仅从唯一关联的主站点继承，不根据点名猜测。`BayRepository` 用独立连接及工程锁读取、批量赋值；`BayAssignmentState` 异步编排维护并发布值模型，通信、验收和导出期间禁止写入。重导入按点身份级联清除旧绑定。主站预验收按间隔 ID 筛选显示，包括未归属项；显示筛选不改变冻结任务范围和勾选。站内自动遥信使用全部主站基准，不提供间隔范围和勾选入口，已有归属作为冻结上下文保留。主厂站工作台不提供间隔筛选或归属维护入口，默认处理全部遥信/遥测且不限制 IOA；工程已有归属仍保留。各批次冻结当时归属，后续工程维护不重写历史依据。

### 8.2 静态校验

```text
解析结果/数据库快照 → 单文件 Validator → 跨文件一致性校验
                    → 内存缓存 → 总览与导出
```

Error、Warning、Info 的含义必须稳定，界面颜色和报告只消费校验结果，不重新解释规则。
主站点表的遥控工作表为可选输入；存在有效遥控数据时，重复点号、空信号和范围
必须与遥信、遥测执行同等级校验。解析阶段跳过的无效点号和空信号行进入 Warning。
分类、严重级别和一致性角色使用枚举表达，仅在 UI、日志和报告边界转换为稳定文本。
QML 入口由 `ui/qml/states/validationpagestate` 编排 `projectdata/validate/validationtask`：
任务线程通过 Store 在独立只读 SQL 事务中冻结同批次输入，再依次执行原文件和一致性 Worker；
任务全程持有 QML 导入互斥锁。以 RCD 遥信/遥测为集合保留缺少映射记录的点；重复映射及读取失败
中止批次。工程或导入数据变更使旧批次令牌失效，迟到结果不能发布到新工程；结果仅驻留内存，
有效批次完成后保存最近校验时间。统计和筛选不改变原始严重级别及一致性角色。

### 8.3 自动对点

站内当前工作台采用 `StationRemoteAutoState` + 模式 Core `StationAutoYx`：读取完整主站遥信与唯一 RCD/SCD 关联 → 异步创建冻结 LOG 自动任务 → 全点输出置分并转发 → 各通道总召确认分位基线 → 默认最小 200 ms 间隔逐点输出置合、置分并检查各通道自发反馈 → 总召校核全点最终分位 → 追加点结果与实收证据 → 结束提醒导入本轮监控后台日志 → 弹窗导入后按主站点名自动逐事件核对 → 原表结果及报告。

`StationRemoteCheckRepository` 在独立事务中提供 RCD 协议关联及主站遥信基准，未映射点不丢弃。合成输出使用唯一 RCD 父点及所选叶子 SCD 路由，未选择时按 RCD 成员源顺序默认首条；首条无效不跳选。切换复用通用 PointTableStore 的成员选择事务及工程锁，任务冻结子信号身份、选择列表和实际引用，后续切换不重写历史。`StationAutoYx` 只依赖公共 Transport，按输出 `0→1→0` 冻结初始化、动作和复归计划，普通取反点的模拟输入为 `1→0→1`；所选子信号直接写 `0→1→0`，不叠加父点极性、不反算公式或修改其他叶子，通过仍要求主站输出实收符合预期。全部可执行点初始化更新成功并经各通道总召确认后，才逐点执行合分；每阶段等待实际更新回执及反馈或超时，并保持最小阶段间隔，不重发。异步创建期间失去通信或目标就绪会锁存取消，首次派发前再次校验；Core 在启动及派发前复核参与通道。总召独立等待 30 秒，冻结为任务依据，不复用单点反馈等待。状态相符但源时标偏早的事件保留为 LATE，若等不到新鲜反馈则明确报告时标及阶段归属异常，不作为漏收或通过。初始或最终总召失败中断；总召不代替合分自发变位证据。暂停和“结束”在当前点合分边界生效，初始化期间结算当前更新后可停止后续初始化；异常中断及退出不补发复归。状态编排工程锁及生命周期，Store 在线程内独立连接追加任务与 `AUTO_RESULT` 生命周期；保存失败保持待写证据和工程保护。普通旧引擎和全点策略的 Core/Store 及历史证据保留，不在本站工作台提供执行入口。

`BackendVerificationState` 复用现有采集、日志和核对修订存储。自动任务使用 `STATION_AUTO_YX` 来源、任务 UUID 及 LOG 核对类型，首次派发前冻结全量主站点、映射、名称、文件、参与通道和输出序列版本及分阶段计划。全部通道的自发遥信带通道、品质、源/接收时刻留证。`BackendVerifier::verifyAutomatic` 以冻结主站 IOA 定位实收、以主站名称匹配后台对象，逐通道一对一核对状态、品质、时间候选、合分阶段覆盖及日志先后顺序，缺报、多报不能通过。后台日志核对是本轮完成和报告准入的必需步骤；流程完成允许有异常，不等同全部通过。

`StationAutoModel` 只消费值快照，固定主站身份两列，对照 RCD 及子信号，以“自动校核”一列展示当前阶段或汇总结果，另列展示后台结论；初始分位、合位、分位及终态分位的完整证据保留在详情。主站全部遥信为分母，搜索和异常筛选不改变任务范围。报告按同一任务冻结基准聚合，不能把其他轮次的 PASS 附入本轮。旧单次变位任务按其冻结版本读取；旧严格 SOE 不与本轮普通 LOG 合分流程混用。完整状态及证据规则见[工作流契约](docs/development/workflow.md#站内远动校核与后台核对)。

发送间隔在“校核设置”弹窗编辑，由模式 Repository 在独立连接及工程锁内复用 `PointMatchConfigStore` 保存，运行中冻结；104 反馈等待沿用内部规则，不提供界面设置。自动结束提醒由采集终态实际提交事件驱动，每轮仅自动提醒一次；选择稍后或重新打开工程保留日志待办入口和报告准入约束。日志参数及证据收进核对弹窗。组合导入及核对任务持有同一工程锁、分别追加日志及核对修订；若导入已提交而核对失败，必须发布新的待核对快照，禁止继续显示旧 VERIFIED 结论。

日志解析继续归 PowerComm::Data，东方电子历史事项表区分普通变位和 RTUSOE，排除操作、停闪及人工置入；原始对象编码不推测为 IOA。Store 沿用只追加日志修订、核对修订及生命周期 Schema；原始实收、所有日志、参数、结果和 SHA-256 副本可追溯。替换日志使当前结论失效；新任务不沿用旧事件、日志和结论。Excel/PDF 使用既有报告完整性封存，不改写旧档案。

### 8.4 主站模拟预验收与校验配套

主站接收监视与命令只绑定 NetworkPageState 当前通道，人工预验收独立收集全部启用通道，不建立独立客户端窗口。点表仅在数据导入页加载并登记；数据模拟页只读同步工程主站点表，不提供临时文件加载或 RCD 来源切换。开始前拒绝已有未结束遥控/遥调上下文；批次期间冻结工程、目标通道与配置，结束前须结算或撤销命令。每次数据库任务创建线程内连接；只读基准/报告读取不建表。新建工程同时创建 `master_simulation_run`、`master_simulation_event`、`master_simulation_confirmation`，其表结构以 `database/projectschema.sql` 为准。事件、确认只追加，冻结基准不可更新；确认引用同批次事件。PASS 要求已知类型/IOA、本轮有效样本（接收品质正常或成功执行回执）及现场说明；缺少时标明确记录无协议时标。未知点保留在接收审计，不进入基准统计。

主站模拟静态校验以主站点表及可选 RCD 为范围，不要求 SCD 或 CIME；以类型和规范化 IOA 对应 RCD，再检查名称，人工确认映射显式保留为 Manual。未导入 RCD 时比对跳过；RCD 多余点记录为警告。映射维护成功使整个工程数据世代变化，校验及模式工作台重新读取。校验结果及版本比较导出使用冻结快照，不受页面筛选影响；选择已有输出文件时拒绝覆盖。人工预验收通过率以人工确认点为分母，不代表外部调度主站正式验收。

页面、任务和导出细节见[QML 工作流运行契约](docs/development/workflow.md)。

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
工程信息 + 模式冻结任务/测试结果 + 站内必需后台核对结果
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
主厂站报告页历史任务选择列表只读取轻量摘要，完整冻结依据和点集按所选任务读取；普通样本保存通过运行状态和索引身份查询验证，不重复读取全任务。
站内当前自动任务以冻结主站基准及同任务 104/后台核对结果汇总；旧格式仅保留历史读取，不混入当前任务。QML 状态负责后台读取、导出及生命周期，
Excel 值对象 Writer 与原 PDF Writer 位于共享 `report`；跨模式报告导出编排位于 `pointmatch/report`。
默认本地操作员导出使用原完整性封存，并通过 `store/metadata/ReportAuditStore` 在 QML 配置库
追加签署/封存审计；校验同时匹配文件摘要和本机审计。已存在目标不覆盖，审计失败清理新文件。
安全模式由 ReportPageState 复核当前账号密码后冻结签署身份，报告及审计保存真实用户名和用户 ID；没有授权身份的公开导出入口拒绝写出。主厂站报告复用模式 Builder 和共享 Writer；顺序报告按已结束的 run_id 选择独立快照，复用模式专属 Excel/PDF 导出，采用同一封存审计链。


Qt 6 主厂站对点由 `ui/qml/states/MasterStationPointMatchState` 编排引擎与任务生命周期，任务交互实现在同目录 `masterstationtaskstate.cpp`；模式 Core 只依赖通信值接口，`core/masterstationtask.h` 保存任务点和生命周期值。`MasterStationRepository` 在独立连接读取三表、子信号绑定、文件内容摘要及网络配置，生成确定性冻结依据；模式 Store 持久化任务 UUID、原操作员、依据和点集，禁止修改冻结内容、删除或改写点结果及生命周期事件。读取不建表，旧结构明确拒绝，不执行历史迁移。

任务仍由唯一主站模块通过 IEC 104 逐点下发驱动，不主动总召，也不依赖初始化完成标志。当前工作台不提供“任务管理”入口，每次开始以全部主站遥信/遥测创建新任务，不限制 IOA；搜索、类型显示及异常筛选不改变范围。Core/Store 保留显式点类型、标准化 IOA 区间及历史冻结范围的数据契约，范围外表内样本记 OUT_OF_SCOPE，不派发模型、不计任务覆盖；表外 IOA 沿用忽略契约。未映射点保留冻结诊断和未完成状态。普通点沿用唯一三表路由，合成点独立保存所选叶子，不反算公式；正极性 Gate A/B 通信告警以唯一 RCD 点号或已有关联建立专用路由，不伪造 SCD 叶子。

开始先取得工程锁并在事务内创建冻结任务，再按接收顺序单请求派发异步更新。暂停样本及暂停时尚未派发样本只留档，不自动补发；当前暂停轮的“继续”恢复接收，需主站补发暂停点。断线中断后恢复通信并开始新轮，工作台不提供历史任务继验或单点重发入口。后台既有继验及重发契约保留：原任务继验须确认现场状态，重新核对文件实际 SHA-256、点表、映射、子信号及通道依据，变化拒绝；继验保留原 run_id、UUID、原操作员和历史样本，从已保存最大序号继续；最后暂停、取消、失败或超时样本显式重发时，新记录引用原序号。恢复接收、暂停及重发均留生命周期审计。参数、工程和绑定在任务或授权期间冻结。

普通遥信按 RCD 负极性还原模型输入，合成叶子直接使用接收布尔值；遥测有限 FLOAT32 原值转发，不用主站变比，以足够有效位保存供可靠重发。坏品质映射为 BAD，通信控制坏品质拒绝网络操作。有效 CP56 保留源时标，CP24/无时标/无效时标使用接收时捕获的本机时间。Gate 控制复用公共异步网络门面，本轮目标 IED 计划禁用期间允许在同轮接收恢复命令；其他 IED 意外断线仍中断，解除禁用后等待真实重连，超过 30 秒中断。新轮启动仍须满足通信及目标设备、接收方就绪条件，不提供仅 Gate 范围启动入口。

排队请求取消后不得迟到写入，已开始原子更新等待真实回执，再结束并持久化释放锁。写入失败停止派发、保留结果及工程锁，显式重试只可靠收口。遗留 RUNNING 在下一次写入任务生命周期时标记中断，并追加检测事件，不把检测时间冒充真实退出时间。用户结束时仅当全部冻结点的最新结果均 UPDATED 才为 COMPLETED，其余 INCOMPLETE；断线、超时或积压为 INTERRUPTED。此处完成仅表示本地执行完成。

报告可选择历史任务，以冻结点集为分母，每点投影最近样本，未收到、暂停和取消计未执行；重复上送不膨胀点数，范围外样本不进入任务统计。Excel/PDF 同时保留全部逐事件、重发来源、生命周期和原依据。报告明确本地模型更新与外部验收职责，未获取主站结论时不得生成主站正式 PASS。工程或文件后续变化不重解释历史任务。

QML 通道页主厂站仅配置一个“主站对点模块”，由该模块提供 IEC 104 Server、本工具作为 Client。`QmlPointMatchTransport` 使用公共 PowerComm 门面及异步回执，不接触 Store；会话诊断独立于业务记录，Report 提交仅表示交给本地协议栈。停止服务由状态先结算回执和持久化，再断开通信。

### 8.6 顺序转发

当前仅提供手动流程，顺序自动转发已退役：`ui/qml/states/SequenceManualState` 编排原异步引擎，`sequenceforwarding/store/SequenceManualRepository` 组合现有模式 Store 和点表 Store，任务内连接由 `store/metadata/ProjectDatabase` 管理。打开工程只读取；开始批次前在工程锁内恢复遗留运行并保存全量遥信/遥测可执行点快照。可见任务以主站点表为集合，合成子信号解析由 `sequenceforwarding/core/SequenceForwardingMapping` 供 QML 使用。一次单点发送必须先保存 IN_PROGRESS，再提交协议请求；实际回执与尝试/结果事务保存结束后才解除发送互斥。未可靠保存的在途点由模式 Store 标记 UNKNOWN。遥信读取实时模型值反向变位，遥测仅成功后递增；一轮包含两类型，结束时提示未发送和遥信单状态覆盖，确认空批次取消记录。累计历史覆盖不替代本轮覆盖。活动批次冻结合成子信号，只允许开始前或结束后改选；结果目标不可覆盖，累计覆盖按 RCD 点与实际 Reference 区分。Model 仅消费共享值行，QML 只负责显示、筛选、输入与触发用例。

`SequenceForwardingMapping::ScdIndex` 为当前只读 SCD 快照建立精确引用及排序前缀索引，缓存命中和未命中结果，随工程重新加载整体替换。匹配顺序保持为原引用、归一化引用、前缀最小 ID、`general/stVal` 叶子兼容；只有原始合成引用未命中时才使用选中的子信号。索引只保存业务值对象，由页面所属线程使用。

`Gate.LD0.<IED>.netAErr/netBErr` 通信控制遥信通过 PowerCommCore 公共门面控制对应 IED 的 A/B 网准入：合位断开现有连接并持续拒绝重连，分位解除禁用。禁用持续到显式分位或通信服务停止后重启；结束转发任务不自动解除，其他 IED 和另一网络不受影响。

单点转发通过 `PointMatchTransport` 的异步更新请求与唯一编号等待协议回执。共享 PowerCommCore 在 Worker 执行入口使用可取消门闩，确保排队超时或取消后不会迟到写入；已开始的原子更新必须结算真实结果后，才允许结束批次、停止通信或关闭工程。断链取消当前子操作并保留手动批次，恢复后由用户重新双击。

Store 按实际逐点记录计算统计，部分完成与结果未知计入异常。手动批次开始时清理遥信与遥测两张表的上轮结果，使“本地模型状态”只投影当前一轮；静态不可执行原因继续保留，历史运行与累计覆盖依据由 Store 和报告追溯。停止或持久化失败不得显示正常完成提示。

### 8.7 自动策略、重验与文件传输

`StationSequence` 保留旧普通遥信、通讯中断及遥测的全点初始化、逐点变化、独立终态与恢复契约，当前站内工作台由 `StationAutoYx` 执行按输出定义的全点分位初始化及逐点合分；`YxStrategy` / `YxBatch` 保留历史逐点继验及自然复归/合成编排。`YxCompositePolicy` 只求值已解析布尔表达式，工程解析仍归公共 Data 门面。极性、公式、点集、版本、通道和参数冻结在只追加检查点，依据变化拒绝继验。总召样本与成功终态是验收证据，自发事件不能代替；收到本轮基线后持续监视异常。全点策略采用按冻结 IOA 定位的索引和按点数/通道数计算的阶段容量；GUI 串行等待后台增量检查点提交，持久历史仍只追加，完整报告重组全部修订，停止及析构先结算实际保存；正常停止等待实际协议回执，析构时仍无回执的请求如实按 UNKNOWN 中断留证。普通逐点通过 UI 的异步 Data 适配保存结果，Core 只消费异步保存回执；数值判定不依赖显示文本。后台实收按批次原子保存、增量更新模型，终态提交后才释放工程保护，失败或队列超限冻结采集。详细时序与证据见[工作流契约](docs/development/workflow.md#自动策略与版本重验)。

`ReacceptanceStore` 管理版本绑定重验台账；导入建单和对应来源的新验收证据回写各自与所属业务同事务。按来源、类型和 IOA 关联，历史 PASS/档案不改写，旧未完成任务被后续版本替代，人工旧批次不能完成新任务。比较只提供保守影响候选；正式台账由导入产生，不声称精确依赖分析。

`platform/filetransfer/SftpTransfer` 管理系统 OpenSSH、冻结副本、编码、限时、取消和原子发布，不处理工程语义；`FileTransferState` 编排授权及报告完整性校验。复制/摘要在工作线程只传值，QProcess 信号驱动进程状态，忙碌保护工程及退出，析构等待准备任务并回收进程。两平台要求系统 sftp，密钥由 OpenSSH 使用，必须已有受信主机密钥；上传新建随机目录，下载拒绝覆盖且不自动导入。容量、磁盘余量和失败清理见工作流契约。

静态报告的 `projectdata/report/StaticReportExport` 复用共享值 Writer、ReportIntegrity 及 Store 审计，不让共享 Writer 查询库。身份冻结、只读封存、摘要和独立配置库审计全部成功才发布成功；失败撤回本次文件。

## 9. 日志与可观测性

系统日志使用 `QLoggingCategory` 分类；最终可执行程序在 `main()` 中安装并持有
`PowerComm::Logging`，覆盖窗口创建、业务运行和数据库关闭阶段。唯一 Qt 6 入口安装该公共运行时，工程快照变化时切换 context 目录；日志服务晚于 QML、工程状态及协议生产者析构。`ui/qml/states/LogPageState` 订阅公共 `entriesLogged` 批量值通知，在同一窗口提供系统、报文、性能及全部视图；每类独立保留最多 2000 条、16 MiB 表现数据，默认系统视图，最新在上。支持类型适用的级别、模块、协议、端点、方向和内容筛选、固定详情、暂停显示、复制和清空视图；暂停继续受理有界数据，清空同时移除待显示记录，不直接读写日志文件。`logging/logrecord.*` 仅提取现有文本中的方向、HEX 和 JSON 指标，不解码协议或推断缺失通道。关闭或进入导出页时仅缓存有界原始值，不解析详情或更新展示模型，重新展示时一次重建。写盘异常及恢复通过公共状态通知进入窗口，消息展示不代表落盘成功。完整协议报文、普通运行日志
与性能诊断日志分离；通用处理器、轮转、全局日志保留期限和三类独立有界异步写盘队列位于平台组件，产品侧
`PointMatchGuide::Logging` 分类和 `logging/logconfiguration.*` 只定义产品分类、Release 规则
和工程上下文路由。全局日志默认保留最近 30 个日历日，可用 `logging.ini [storage] retentionDays` 调整或设 0 禁用；工程日志不自动清理。系统队列在过载时保护高等级消息，报文洪峰不挤占系统写盘队列。性能日志使用独立
目录和独立写入队列，避免通信报文过载时丢失关键诊断时间线；常驻探针在 GUI 主线程检测
事件循环迟到，并通过 `platform/diagnostics` 读取进程 CPU 与 RSS。探针保持每秒检测，活动期
按分钟汇总、空闲期按 10 分钟汇总；进程周期汇总只进入全局性能目录，卡顿告警及工程/协议
性能事件在工程打开期间同时进入工程性能目录。Qt 6 入口在安装日志及加载过滤规则后、构造工作流和 QML 引擎前启动同一 `PerformanceMonitor`，不依赖页面、工程或账号安全开关；作用域销毁时先完成页面及协议收尾，再停止探针，最后由日志服务排空最终性能记录。

日志导出由 `logging/logarchive.*` 枚举全局和当前工程的三类已落盘日志，按日期选择后生成
ZIP；它不操作正在运行的写入器，不排空队列，不修改源文件。QML 的 `LogExportState` 调用该实现；运行日志窗口内的导出确认页冻结工程目录，后台枚举并默认选择范围内全部三类日志，日期或全局/工程范围修改使旧选择失效。帮助菜单进入同一窗口的 ZIP 页。打包核对刷新时记录的原生文件身份，拒绝轮转造成的同名替换；打包仅消费所选文件值快照，忙碌时禁止重复操作及正常退出，析构等待任务收尾。ZIP 适配私有使用 Qt 6 Core
的 QZipWriter（现有 QXlsx 已要求该私有开发组件），不依赖 Widgets。每次最多 512 个文件、
原始内容最多 64 MiB。异步打包只持有文件值快照。筛选 CSV 由同一 `LogExportState` 冻结当前显示记录，后台生成 UTF-8 BOM、正确转义引号与换行并防止公式单元格执行的 CSV，通过 `QSaveFile` 原子保存。截断通知在详情与 CSV 明确标记，落盘文件另经 ZIP 读取。CSV 与 ZIP 共用忙碌、关闭及退出保护，后台仅持有值快照。QR 日志发送已退役。软件更新入口目前仅说明不可用，不选择、接收或安装更新包。

关键分类包括 `log.app`、`log.project`、`log.db`、`log.import`、`log.validate`、`log.comm`、`log.sim`、`log.ptm`、`log.performance.runtime`、`log.performance.runtime.summary` 和 `log.performance.iec61850`。详细格式、轮转与归属规则见[通信与运行维护](docs/development/runtime.md#日志性能与归档)。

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
共享工作流编译为 `pmg_qml_workflow` OBJECT 目标，主程序和 QML 回归直接链接同一份对象及资源；App 入口和各测试入口仍独立编译。账号安全开关在同一构建目录中保持一致，开启和关闭安全流程分别使用独立构建目录。
`qml.cmake` 按模块维护网络规则、引用匹配、名称匹配、SCD 校验、点表 Store、模式标识、MMS 引用索引、报告完整性及顺序转发引用索引的静态目标，工作流和回归复用同一份实现。规则回归在 `qt6coretests.cmake` 中链接所属模块与 Qt Core/Test，网络规则额外链接 Qt Network；Store、导入及协议交互回归复用通用业务测试支撑库。
当前产品版本由 `src/CMakeLists.txt` 的 `PROJECT_VERSION` 以目标私有编译定义注入 App，
`qmlmain.cpp` 写入 Qt 应用元数据；发布脚本从同一构建缓存读取版本用于包名。
统一版本文件与完整构建来源追溯尚未接入，现有版本入口见根 README。

## 11. 平台差异

| 能力 | Windows | Linux |
| --- | --- | --- |
| 桌面 UI、SQLite、IEC 104、MMS | 支持 | 支持 |
| MMS 102 端口 | 通常可直接绑定 | 特权端口，需要提升权限 |
| 发布打包 | `packaging/package_windows.bat`、Qt 6 windeployqt、7-Zip | `packaging/package_linux.sh`、Qt 6 qmlimportscanner、ldd |
| 网络系统依赖 | Winsock、IP Helper 等 | POSIX socket 与平台网络库 |

平台差异应收敛在协议适配、网络辅助和打包层，业务规则与 Store 接口保持一致。

无边框主窗口的四角由 `ui/widgets/QuickWindowChrome` 统一处理：Windows 11 优先使用 DWM 原生圆角及阴影；不支持该属性的平台使用 12 个逻辑像素的圆角窗口遮罩（Linux X11、Windows 10），同时裁切标题栏、状态栏和模态遮层。窗口大小变化时更新遮罩，最大化和全屏时清除遮罩、还原时恢复；其他 Linux 窗口系统的外形裁切由平台对窗口遮罩的支持决定。

发布脚本面向默认 Qt 6.8+ / QML Release 入口，从指定的生产 CMake 构建缓存确认源码、
产物路径、版本及 Qt SDK，不从 Debug 或其他构建目录猜测可执行文件。
QRC 内嵌产品 QML 和资源；打包层扫描其外部 Qt QML 导入，并收集主程序、QML 插件及
平台/图像/SQL 插件的动态依赖。Qt SDK 必须与构建一致，只部署与所选 Qt 6 SDK 匹配的插件。
目录包保持 `bin/` 与 `etc/` 相邻，QML 模块位于 `bin/qml/`；Linux 插件位于
`bin/plugins/`，Windows 插件按类型位于 `bin/` 子目录。`qt.conf` 和 Linux 启动脚本
定位包内依赖；61850 内核在 `bin/../etc/` 写配置，该目录须可写。
Linux 默认输入法策略部署所选 Qt SDK 中已有的 IBus、Compose、Fcitx / Fcitx5 插件及其
动态依赖，默认优先 IBus、其次 Compose；启动器保留桌面选择的已部署输入法，未部署时
回退包内默认值。显式选择 Fcitx 时缺少匹配插件须停止打包。目标桌面的输入法服务及
中文引擎由运行环境提供，不混用其他 Qt SDK 的输入上下文插件。
CI 镜像从上游源码构建与所选 Qt SDK 匹配的 Fcitx5 Qt 输入法插件，兼容 Fcitx 4 / 5
桌面服务；上游许可、通知和原始源码归档通过 SDK 的 `share/licenses/fcitx5-qt/`
随插件保留到发布包，不将该插件源码或类型引入产品业务模块。
依赖不完整时停止打包，已存在的发布产物保留。
Linux 发布兼容基线为 Ubuntu 20.04 x86_64 / glibc 2.31。打包层随包部署 C++ 运行库，
以及所选 Qt XCB 插件实际依赖的 `libxcb*`、`libxkbcommon*` 库（含 cursor 和传递依赖），
并部署 Qt Core 使用的 PCRE2 16 位运行库；
这些库即使位于构建机系统目录也必须收集，发布校验要求从包内解析，避免系统预装掩盖漏包。
检查主程序和所有共享库（含 QML/平台插件）的 ELF 版本需求：glibc 不得超出基线，
GLIBCXX、CXXABI 和 GCC 符号版本须由包内运行库提供；不部署 glibc 或替换系统动态加载器。
流水线使用满足该基线的 Qt SDK 编译，并在上传前通过 Xvfb 启动实际自解压包，验证
QML 主窗口显示和正常退出。系统 X11、基础库和图形驱动仍由运行环境提供。

## 12. 第三方边界

- QXlsx/libxls：源码与集成由 PowerCommCore 统一维护，分别用于 XLSX 与 XLS 主站点表解析；产品 UI 层复用 `QXlsx::QXlsx` 输出 Excel 报表，本仓库不保存重复源码。
- PowerCommCore：通过公开 Qt/领域门面提供 IEC 104、IEC 61850、文件传输、SCD、RCD、CIME 和主站点表解析，以及
  GOOSE，并在其内部封装 lib60870-C、SISCO MMSLite/P61850。
- Qt 6.8+：唯一 QML 应用的事件循环、UI、线程、网络、XML、SQL、测试和跨平台抽象。Qt6Core5Compat 用于工程文本解码。
- PowerCommFoundation：与 PowerCommCore 同属 PowerCommFramework 且组件间独立；产品仅通过 `PowerComm::Logging` 使用公共日志运行时，不引入 QrTransfer、EquipmentIcons、Crypto、License 或 Updater。PowerCommCore 仍只输出 Qt 分类日志，不依赖 Foundation。

第三方类型和回调应由 PowerCommCore 门面转换为 `QString`、Qt 值类型和领域事件，避免第三方 API 扩散到业务层。第三方源码、集成与依赖授权由 PowerCommCore 统一管理；本仓库不保留独立第三方目录。

## 13. 演进原则

- 外部主站任务协同应形成独立的协议门面和任务领域模型，不与 IEC 104 远动业务通道混用。
- 对点任务应从工程属性中独立出来，固化模式、点表版本、参数和执行快照。
- 将页面状态中可复用的判断下沉至所属功能 Core 或明确的共享模块，保持 UI 可替换、核心逻辑可测试。
- Store 建表语句与对应的 `database/configschema.sql` 或
  `database/projectschema.sql` 必须保持同步，由 Schema 契约测试校验；不加入历史迁移分支。
- 新协议通过门面和统一点事件接入，不让业务引擎感知第三方协议栈对象。

## 14. 程序退出

默认 QML 入口退出时先销毁 QML 引擎和页面，再销毁注入状态、等待后台任务及协议收尾，随后停止性能探针、排空日志，最后销毁 QGuiApplication。工程状态析构先停止主站监视订阅，等待文件读取、导出和工程维护任务，随后拆除网络及工程快照，防止网络退出信号触发已失效工程数据的读取。

对点执行期间的窗口关闭请求先由主窗口确认。操作员选择继续时保留任务；选择退出时调用当前模式的停止通信与任务收口入口，待在途操作、结果写入及其他退出保护结束后再关闭窗口。非对点后台任务继续由原退出保护拦截。

## 15. 文档索引

- [README](README.md)：当前能力、版本、构建、测试和打包。
- [AGENTS](AGENTS.md)：开发与执行约束。
- [开发文档](docs/development/README.md)：工作流、校验匹配、通信运行维护及能力边界。
- [数据库设计](database/数据库设计.md)：逐表字段语义和追加审计，结构以两份 SQL Schema 为准。
- [用户文档](docs/user/README.md)：八篇离线帮助和四模式流向图。
- [参考资料](docs/reference/README.md)：外部原始资料。
