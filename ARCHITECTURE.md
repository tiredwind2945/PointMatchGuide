# PointMatchGuide 架构说明

本文档是 PointMatchGuide 的统一架构入口，也是系统边界、分层职责、依赖方向、运行时模型、数据边界和主要设计决策的系统级权威来源。`AGENTS.md` 只保留 AI 执行约束和少量高风险架构红线；文末链接的专题文档在各自范围内说明协议、业务页面和模块实现细节，但不得覆盖本文定义的系统级边界。

开发规范、命名规则和代码生成约束见 [AGENTS.md](AGENTS.md)；项目功能、构建与使用入口见 [README.md](README.md)。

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
                │ IEC 104                  │ IEC 61850 MMS/GOOSE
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
| 顺序转发模式 | `sequence_forwarding` | 按 RCD 同类型顺序更新 61850 模型 | **当前：**已接入模式选择、顺序持久化、双 Tab 独立执行、本地模型更新、运行快照和逐点尝试记录 |

模式能力集中由 `pointmatch/common/core/projectmode.*` 的 `UiPolicy` 表达，主窗口根据策略装配页面和通道。禁止在各业务槽函数中重复散布模式字符串判断。

完整流程与主站/厂站职责见 [对点模式介绍](src/docs/架构/对点模式介绍.md)。

## 4. 分层架构与目录映射

```text
┌──────────────────────────────────────────────────────────────┐
│ App / UI / Tools                                            │
│ main、MainWindow、独立工具、共享 Dialogs、UI Widgets          │
├──────────────────────────────────────────────────────────────┤
│ UI Controllers / Models                                     │
│ 页面编排、用户交互、Model/View、异步任务生命周期             │
├──────────────────────────────────────────────────────────────┤
│ PointMatch / Core / Validate                                 │
│ 四种模式、共享契约、映射、校验、状态机、后台核对、报告数据     │
├───────────────────────┬──────────────────────────────────────┤
│ Parser                │ Store                                │
│ 文件 → 领域数据        │ 领域数据 ↔ SQLite                    │
├───────────────────────┴──────────────────────────────────────┤
│ Protocol Facades                                            │
│ IEC 104、IEC 61850、文件传输、GOOSE；只暴露事件和领域数据     │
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
│   ├── app/                  程序入口、MainWindow 与应用组装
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
│   │   ├── network/          common 规则及 Linux/Windows 执行器
│   │   ├── privilege/        提权启动与受控通信基础设施
│   │   └── timesync/         对时 Runner 与 Service
│   ├── tools/                独立工具、全部应用入口及工具内分层
│   ├── projectdata/          工程数据导入、校验、匹配与映射
│   │   ├── import/           异步导入、写库及事务生命周期
│   │   ├── validate/         单文件、跨文件规则及异步 Worker
│   │   ├── matching/         Reference 与点名称语义匹配
│   │   └── mapping/          确定性映射重建流程
│   ├── report/               共享报告数据及 Excel/PDF 输出
│   ├── simulation/           104/61850 模拟功能
│   │   ├── core/             点快照、构建器与模拟规则
│   │   ├── models/           模拟点表 Model 与筛选代理
│   │   └── ui/               模拟页面编排与专属对话框
│   ├── store/                通用持久化能力
│   │   ├── facade/           DBManager 应用级数据库组合门面
│   │   ├── metadata/         用户、最近工程及工程元数据
│   │   ├── configuration/    通道、对点及点表导入配置
│   │   └── pointdata/        IED、点表与映射 CRUD
│   ├── ui/                   主程序共享界面适配层
│   │   ├── context/          Controller 使用的最小工程会话端口
│   │   ├── components/       主程序与工具共享的业务感知控件
│   │   ├── controllers/      跨页面用例编排与异步生命周期
│   │   ├── dialogs/          跨页面共享的主程序对话框
│   │   ├── helpers/          通用 Widgets 辅助函数
│   │   ├── pages/            主工作流页面及页面专属组件
│   │   ├── theme/            主题与样式应用
│   │   ├── widgets/          无业务规则的可复用视觉控件
│   │   └── models/           跨功能复用的 Qt Model/Proxy
│   ├── logging/              产品分类/上下文策略、性能探针与日志归档
│   ├── resources/            图片、样式和字典等资源
│   ├── docs/                 工程需求、详细设计和模块说明
│   └── test/                 按生产模块镜像的测试及 CMake 清单
├── 3rdparty/                 本项目直接集成的 QXlsx
├── packaging/               Windows/Linux 发布打包脚本与资源
└── testfile/                 测试样本与协议冒烟数据
```

新增或调整顶层、`src` 一级及架构关键二级目录时，必须同步更新本图；更细的内部结构由对应模块或专题文档维护。

### 4.1 App 与 UI

- `src/app`：默认 Qt 6/QML 入口为 `qmlmain.cpp`；Qt 5/Widgets 兼容入口为 `main.cpp`，通过 `POINTMATCH_USE_LEGACY_WIDGETS=ON` 显式选择。兼容入口负责配置库初始化、主窗口和应用组装；`main.cpp` 只负责应用初始化和启动，`mainwindowcontrollerbindings.*` 是 `Ui::MainWindow` 到各 Controller 最小 View 的唯一适配点。
- `src/app/mainwindow.ui`：五步工作流和主要页面布局。
- Widgets 兼容入口的工程管理页是启动入口，并提供无需工程的“全部应用”；工具启动由 App 层连接请求信号。只有工程数据库成功打开后才进入对应工作页面，取消选择或关闭管理页退出应用，打开失败留在管理页。主页不提供无工程入口或工程切换入口。
- `src/ui/context`：App 层向页面 Controller 提供的最小工程会话端口。
- `src/ui/components`：主程序与独立工具共享的业务感知复合控件；只依赖共享值类型和 Widgets，不访问 Store、协议栈或应用会话状态。
- `src/ui/dialogs`：跨页面共享的主程序业务对话框，界面优先由 `.ui` 文件定义；页面、模式和工具专属对话框分别放入对应的 `ui/pages/<page>`、`pointmatch/<mode>/ui` 和 `tools/<tool>`。
- 主窗口“帮助”菜单由 `ui/controllers/helpmenu.*` 装配软件更新状态、日志导出和关于；
  只接收工程目录查询，不依赖 MainWindow。`ui/dialogs/logexportdialog.*` 编排日志包导出，
  `qrsenddialog.*` 播放日志二维码；`ui/components/qrtransfer` 私有封装图像编码。
  扫码传输是产品支持功能内部能力，不注册为独立应用。
- `src/ui/pages`：主工作流页面、页面专属复合控件及对话框；跨页面纯视觉复用控件放入 `src/ui/widgets`。
- `src/ui/theme`：主题选择、样式生成和应用，不读取工程业务状态。
- `src/ui/qml`：默认 Qt 6/QML 表现层，包含五步导航、主题、工程导入文件总览、静态校验、通道建立、站内远动校核、后台验证、主厂站对点、顺序手动转发及模式报告工作台。`ImportPageState` 在 QtConcurrent 任务中调用 Store 的 `ProjectOverviewReader`，只向 QML 发布值快照；QML 不直接访问数据库或协议。读取使用任务内独立的只读连接，在同一读事务内冻结工程信息、当前文件及点数；快照读取本身不建表、不更新最近工程或活动工程单例；成功的用户打开操作由工程管理状态另行登记最近工程，单纯刷新不登记。四类导入由 `projectdata/import` 的 `CimeImportTask`、`EngineeringImportTask` 复用现有 Worker。SCD 先预解析并选择 IED，RCD/主站点表预解析后确认偏移，主站模拟模式允许无 SCD 导入 RCD/主站点表，其他模式及 CIME 保留先有 SCD 的前置条件；稳定副本、数据替换、偏移保存、必要的映射重建和版本登记按原事务契约提交后才刷新页面。预览不持有数据库连接，取消或失败清理副本及工程导入锁；令牌仅允许提交一次。关闭工程丢弃在途读取结果，写入期间禁止关闭、切换和重复导入，销毁状态时等待任务释放连接。`src/app/qmlmain.cpp` 通过初始属性注入状态，QML 引擎先于状态销毁。该入口不加载 Widgets，现为 `pointmatchguide` 默认构建入口；Qt 5 与 Qt 6 使用独立构建目录，QML 尚未迁移的功能仍需显式构建 Widgets 兼容入口。保留 `PointMatchGuideQml` 配置命名空间，不自动合并旧配置库。安全开关开启时由 `AccountState` 完成登录、首次改密和操作授权后进入工作台。
- `src/tools`：仅 Qt 5/Widgets 兼容入口可从“全部应用”独立启动的工具及其专属 Core/Protocol/UI。当前 Qt 6 版本不提供独立工具入口，不依赖 `tools/iec104client`；主站 104 操作全部在数据模拟页完成。
- `src/ui/widgets`：可复用控件，不承载工程业务规则；`qml` 子目录提供由页面注入主题色的纯视觉 Qt Quick 控件，通过工作流 QRC 供默认入口复用。

UI 只负责展示、采集输入和触发用例，不应包含协议编解码、SQL 或核心判定算法。

QML 工程管理由 `ProjectManagementState` 编排新建、模式选择、最近工程读取、只读选中预览与移除快捷入口。预览复用 `ProjectOverviewReader` 的任务内独立只读连接，发布元数据及当前文件值快照；只在选择仍匹配时采纳结果，销毁时等待读取结束，预览不改变活动工程或最近打开记录。
`store/facade/ProjectSessionRepository` 组合各工程 Store，在同级临时目录完成完整建表、
工程记录和 INI 副本后发布新目录；不访问活动工程单例、不覆盖同名目标，失败只清理本次暂存目录。
`store/metadata/RecentProjectRepository` 在任务线程独立连接 QML 配置库并复用 ConfigStore，
只为成功打开且仍被会话接受的工程登记规范路径；移除记录不删除工程数据。
QML 新建时可选择四种模式；顺序转发工作台当前只开放手动批次。创建期间禁止工程切换、
通信启动和正常退出，其他界面仍以原有工程保护条件控制切换。

### 4.2 UI Controllers 与 Models

- `src/ui/controllers`：连接共享页面信号，调用所属功能 Core、ProjectData、Simulation、Store、Validate 或协议门面，并管理页面状态。
- `src/pointmatch/*/ui`：编排所属对点模式；共享模式选择和通信适配位于 `pointmatch/common/ui`。
- `src/ui/models`：保存跨功能复用的 `QAbstractItemModel` 和筛选代理；功能专属 Model 放入所属模块，例如模拟专属模型位于 `src/simulation/models`。所有 Model 均不得直接访问数据库或协议栈。

Controller 是界面适配层，不是业务规则的最终归属。可复用的判断和状态机应下沉至所属功能 Core 或明确的共享模块，以便脱离 Widget 测试。
Controller 不得反向依赖 App 层的 `MainWindow` 或生成的 `Ui::MainWindow` 类型：
页面控件通过 Controller 专属最小 View 注入，父窗口统一使用 `QWidget`；工程模式、
目录和导入文件等会话状态通过 `ProjectUiContext` 注入。Controller 需要协作时由
App 层显式注入目标 Controller 或连接信号。

IEC 61850 装置模拟由主窗口“61850 装置模拟”页面提供：`Simu61850Controller` 通过
`Simu61850View` 控件绑定编排页面用例，从工程库读取 SCD、网卡与协议配置。点表使用
`Simu61850Model` / `Simu61850FilterProxy`，筛选、点操作、批量操作、自动模拟和客户端
生命周期逻辑统一在公共实现中，不在页面内重复。工程 Store 记录经 `simulation/core`
的点快照构建器规范化，再通过 `loadPoints` 进入 Model；Model 本身不访问数据库或协议栈。

`Simu61850Model` 在装载快照时同步建立完整引用、P6 兼容引用和 IED 限定引用索引；
持续 MMS Write/控制回写按索引定位行，不得为单条通信事件扫描全量点表。

### 4.3 独立工具

`src/tools` 供 Qt 5/Widgets 兼容入口使用；当前 Qt 6 版本不交付独立工具。按可独立启动的产品功能组织：

- `launcher`：工具注册和单实例窗口生命周期。
- `iec104client` / `iec104server`：IEC 104 独立客户端和服务端。
- `filediff`：文件差异查看，同时供静态校验页面复用。
- `filetransfer`：只保留产品状态/格式化 Core 与 UI 编排；协议客户端由 `PowerComm::FileTransfer` 提供。
- `networktool`：按 `core/ui` 分层的网络排障工具。

工具可依赖相关功能模块、UI Models、UI Components、UI Widgets、Platform 和协议门面。除 launcher 创建工具窗口外，工具之间不互相依赖；共享业务模块不得依赖 launcher。

### 4.4 共享业务规则

仓库不设置通用的顶层 `src/core`。共享规则按所有权归入最接近的功能模块：

- `src/projectdata/pointtypes.h`：供 Store、导入、校验、对点、模拟和报告共同使用的稳定点类型及 IOA 归一化规则；Store 对该文件的类型依赖是允许的共享值类型依赖，不表示 Store 可以依赖 ProjectData 的流程实现。
- `src/projectdata/matching`：引用、名称及网关通信控制点语义匹配。
- `src/simulation/core`：点快照、输入记录转换器，以及跨主程序与独立工具复用的 104/61850 模拟规则。
- `src/simulation/models`：模拟专属 Model/Proxy，只消费值快照。
- `src/simulation/ui`：模拟页面 Controller、GOOSE 生命周期编排和专属对话框。
- `src/store/*/*types.h`、`src/store/pointdata/pointdatarecords.h`：按持久化所有权划分的稳定值对象。

共享业务规则不得依赖 Qt Widgets。若业务对象需要异步通知，使用 `QObject`、signals/slots 或纯数据回调，而不是操作界面控件。

### 4.5 对点模式

`src/pointmatch` 采用功能优先、模式内分层的结构：

- `common`：模式标识、`UiPolicy`、通信抽象、选择规则、值判定和公共适配；作为底层共享模块，不得反向依赖具体模式。
- `report`：跨模式报告聚合入口，可以读取各模式公开结果和 Store 门面，但不得包含模式业务规则或依赖 UI。
- `stationremotecheck`：站内远动校核及后台核对。
- `masterstationsimulation`：Qt 5/Widgets 兼容入口主站模拟预验收独立工作台的生命周期编排，复用 `tools/iec104client` 的 IEC 104 客户端窗口。QML 入口由 `ui/qml/MasterStationMonitor` 消费 NetworkPageState 的当前通道事件，提供会话级接收监视、工程主站点表展示、总召、遥控/遥调单步操作、报文/事件诊断及对时/链路操作，接收监视本身不产生验收判定或持久化结果。默认 Qt 6 版本的数据模拟页同时提供人工预验收面板，由 `PreAcceptanceState` 编排同一当前 104 通道；`masterstationsimulation/core/PreAcceptancePolicy` 校验主站工程基准及人工确认，Store 冻结批次主站点表、文件版本、静态校验摘要、通道与操作员，追加保存接收/执行回执及人工确认，模式 Report 构建厂站侧预验收报告。点表文件只能通过数据导入页加载并持久化；预验收与接收监视均以已导入工程主站点表为基准，RCD 只作可选校验资料，不提供临时加载、来源切换或 RCD 回退。收到数据或执行回执不会自动判为通过。断线结束为 INTERRUPTED，保存失败保留待提交事件并冻结工程直至重试。`masterstationsimulation/store/MasterStationPointRepository` 在独立只读事务中读取当前主站文件登记及已保存地址，再由模式 UI 层 MasterStationPointImport 校验为点定义；不重新解析源文件，不写工程资料。工程变更和通信目标切换使在途读取失效；通信启动后不得替换点表，断开后自动同步。 `MasterStationCommandState` 仅绑定当前客户端的协议门面，肯定预置确认后按冻结参数执行/撤销；一次维护一个已确认预置，断线和命令失败清除执行资格，不自动重发。 `MasterStationDiagnostics` 消费网络状态层仅针对当前通道转发的原始帧与事件，以有界会话模型展示本机记录时间；切换工程或通信目标清空。链路操作通过原协议门面执行，存在未结束的遥控/遥调上下文时拒绝，不将请求提交描述为远端成功。
- `masterstationpointmatch`：主厂站自动对点、模式专属映射/报告和执行记录。
- `sequenceforwarding`：顺序转发任务、执行记录、专属报告构建/导出和页面编排。

站内远动校核、主厂站自动对点和顺序转发共用“数据模拟”页底部的操作反馈栏。
三种模式 Controller 通过 `pointmatch/common/ui/pointmatchstatus.*` 投影状态级别、来源、
结论、详细原因/处理建议和更新时间；App 层只负责激活当前模式来源，非当前模式的
后台刷新不得覆盖当前提示。连接状态、运行进度和统计仍保留在模式页面内。
Qt 5/Widgets 主站模拟预验收使用独立工作台；Qt 6 在数据模拟页展示独立的人工确认状态区，当前不接入该 Widgets 共享底栏。

模式目录内部按需拆分 `core/`、`store/`、`report/`、`ui/`。模式 Core 不得依赖同模式 UI；模式专属报告只消费本模式的公开值对象，不主动查询 Store，也不依赖 Widget。底层跨模式复用必须提升到 `pointmatch/common` 或现有共享模块；读取多个模式结果的高层报告聚合归入 `pointmatch/report`，不得下沉到 `common`。通用协议模拟器、共享报告值对象/Writer 和 DB 门面不归入任一模式。

### 4.6 ProjectData 与 Report

- `PowerComm::Data`：解析 SCD、RCD、CIME、主站 Excel 点表和后台历史事件，产品侧不保留这些解析器副本。
- `src/projectdata/import`：管理工程文件目录、复制、登记和导入事务，并在工作线程中编排 PowerComm::Data 解析和 Store 写入。
- `src/projectdata/matching`：提供 Reference 和点名称语义匹配规则，供校验、映射及对点模式复用。
- `src/projectdata/compare`：通过 PowerComm::Data 公共解析门面构建 SCD/RCD 记录并计算版本差异，不依赖 Tools 或 UI；QML 在静态校验页比较稳定副本并导出完整差异快照。
- `src/projectdata/mapping`：在独立数据库连接上编排确定性映射重建和人工映射维护；人工维护必须复核读取快照、点类型及 RCD 唯一聚合根，在同一事务更新关联、备注及人工标记。关联变更清除最近测试缓存，保留追加验收历史；可以依赖 Store 接口，但不承担表级 CRUD。
- `src/projectdata/validate`：执行单文件及跨文件规则，并承载异步校验 Worker。
- `src/report`：集中保存跨功能共享的报告值对象及 Excel/PDF Writer；模式统计与明细构建归入对应 `pointmatch/<mode>/report`，跨模式聚合入口归入 `pointmatch/report`。产品侧 Writer 可以适配现有 Widget 输入，但可复用报告规则应优先消费稳定数据结构，且不得将 `QTableWidget` 等 Widgets 类型下沉到 PowerCommCore。

解析器只负责把外部格式转换为稳定领域结构；校验器负责解释结构是否满足工程规则。两者分离后，可以直接构造领域数据测试校验规则，也可以用最小文件样本测试解析器。

耗时导入通过 Worker 在工作线程执行，结果以信号返回 UI Controller。

### 4.7 Store 与数据库门面

- `src/store/facade`：`DBManager` 是应用范围的数据库组合门面，组合配置库、当前工程库、通用 Store 和模式专属 Store；它不是可供底层 Store 依赖的通用基础层。
- `src/store/metadata`：用户、最近工程、工程元数据和导入文件记录。
- `src/store/configuration`：通道、自动对点参数和点表导入配置。
- `src/store/pointdata`：IED、点表及映射 CRUD；映射重建流程位于 `src/projectdata/mapping`。
- `src/pointmatch/*/store`：只保存对应模式的运行、结果和尝试记录。

根目录 `database/` 是 SQLite 目标表结构和设计文档，`src/store/` 是运行时持久化代码。二者职责不同，因此代码目录使用 `store`，不使用 `database`。

业务层不直接拼接 SQL，也不持有 UI 状态。数据库代码只面向当前表结构，不承担历史数据库迁移；
表结构变化必须同步修改对应的 `database/configschema.sql` 或
`database/projectschema.sql`，并通过 Schema 契约测试。

`DBManager` 作为组合门面可以聚合 `pointmatch/*/store` 及其稳定值类型；该例外不允许 `store/metadata`、`store/configuration` 或 `store/pointdata` 依赖 PointMatch Core/UI，也不允许模式业务逻辑进入 DBManager。

现存兼容边界：`MainWindow` 仍通过 `DBManager::buildRcdToScdMapping` 和 `buildMasterToRcdMapping` 间接调用 `projectdata/mapping/MappingRebuild`，因此当前存在 `App → store/facade → projectdata/mapping` 的兼容链。该入口不是允许扩展的依赖方向；新代码不得继续向 `DBManager` 增加映射业务，调用方应逐步迁移为由 Controller 或导入用例编排 `projectdata/mapping → Store`。

QML 通道状态 `ui/qml/networkpagestate` 由导入状态持有，页面卸载不释放通信。通道显示和配置/启动权限统一消费 `ProjectMode::uiPolicy`：主站模拟仅 104，顺序转发仅 61850；无工程及未知模式均拒绝。隐藏的通道也由状态层阻止写配置或启动服务。配置快照和事务读写由
`store/configuration/channelconfigrepository` 管理；104 四个公共 Client 独立运行，只将当前通道样本
转给上层，不混合同 IOA 数据，不自动故障切换。61850 网络计划沿用平台纯规则；无 Widgets 的
`platform/network/common/qmlnetworkoperation` 通过独立提权助手应用并验证网络后才启动公共 MMS Server。
Linux 请求执行体 `receivernetworkhelper` 由两种 App 入口共用，Windows 复用原 broker；SNTP 生命周期
与服务关联。通信运行或网络操作期间禁止工程数据切换，退出先停止协议/对时并回收助手。
临时网络清理基于本机级受控恢复记录，不限定当前工程。平台事务持久化时发布普通用户可读、
仅管理员可写的资源清单摘要；原恢复日志保持私有并继续作为执行依据。QML 只读查询摘要，
无待恢复资源时隐藏入口；旧版私有日志不可读或记录异常时保留状态未知的清理入口。
确认窗口列出清理范围，确认前重新读取，范围变化须重新确认；系统写入仍经原提权助手执行。

### 4.8 平台与协议层

- `src/platform/diagnostics`：跨平台进程 CPU、驻留内存等只读诊断采样；不解释业务状态。
- `src/platform/network/common`：跨平台网络值对象、查询契约、配置请求、校验、方案、健康判定和受控事务。
- `src/platform/network/linux`：Linux 网卡查询、静态配置、网络资源、接收方网络和直连路由执行器。
- `src/platform/network/windows`：Windows 网卡查询、静态配置、网络资源、状态回读、接收方执行器和提权 Broker。
- `src/platform/privilege`：管理员权限检测、提权启动参数及 Unix 提权进程间的受控句柄传递。
- `src/platform/timesync`：IEC 61850 对时服务和持续 SNTP Runner。

- `PowerCommFramework`（默认位于仓库同级 `../powercommframework`，兼容更名前同级 `powercommfoundation`）按组件接入：其中
  `core/` 的 PowerCommCore 统一提供 IEC104、IEC61850 Client/Server、FileTransfer 与
  GOOSE 公共门面，本仓库不再维护协议实现副本；`foundation/` 的 PowerCommFoundation 提供
  `PowerComm::QrTransfer`、`PowerComm::EquipmentIcons` 和 `PowerComm::Logging`；设备 SVG
  只在平台资源组件维护，通用日志处理器、异步写盘和轮转只在 Logging 维护。产品继续负责
  QtSvg/UI、日志分类与工程上下文策略、归档和上传编排。
- `src/integration/powercomm`：产品侧 PowerCommCore 适配边界，只暴露公共
  Qt/领域值类型，不暴露 lib60870、MMSLite 或 P6Data。
- 应用启动阶段通过 `PowerComm::PlatformHelpers` 的统一入口处理核心提权辅助
  进程，不感知 PrivPort、GooseRoot、JSON 载荷或内部命令格式。
- 通道建立页的 IEC 104 主站只配置远动机地址及协议参数，使用操作系统路由，
  不指定本机网卡、不绑定工程保存的本机 IP，也不修改 IP、掩码、网关或 DHCP。
  页面只保留保存并连接及正式协议状态，不提供独立 TCP 连通性测试。
  四路远动机各自持有一个 PowerCommCore Client，共用协议参数；仅当前通道进入
  点表和对点事件，控制也只发到当前通道，不自动跨通道故障转移。切换需先断开全部连接。
  通道地址、启用状态与当前序号随工程保存。QML 新工程默认显示一个远动机，通过添加按钮最多扩展到四个；打开工程时按已配置地址、启用状态及当前通道恢复可见范围。
- 通道建立页的 IEC 61850 区域按网络/SNTP 与接入方案左右排列；主工程只展示交换机接入，
  默认一个远动机和一个监控后台，可添加多个接收方。交换机上的跨网段接收方使用精确
  /32 on-link 回程路由，底层独立工具的直连规则保留。SNTP 绑定用户选择的网卡：
  A/B 承载卡使用本侧主 IP，其他网卡使用系统已有同网段地址，不修改其网络配置。
- Linux 保存并启动 IEC 61850 时，产品侧一次性提权完成网卡配置和 102 端口
  预绑定，并通过 Unix Socket `SCM_RIGHTS` 把监听句柄交给 PowerCommCore；
  PowerCommCore 仅接管通用监听句柄，不依赖产品的网卡配置业务。
- IEC 103 目前不是主程序已交付能力；后续如需接入，必须通过
  PowerCommCore 的公开门面，不在本仓库恢复协议实现副本。

协议层不得依赖 Qt Widgets、页面 Controller 或 Store。协议事件通过 signals/slots 上送，由 Controller 或所属功能 Core 决定如何展示和处理，协议回调不得直接更新 Widget。

## 5. 依赖规则

允许的主要依赖方向：

```text
App/UI → PointMatch UI/UI Controllers/UI Models → PointMatch Core/Simulation
       └──→ Tools UI → Tools Core ────────────┤
                                              ├──→ Store/ProjectData/Validate
                                              └──→ Protocol Facades

Store CRUD（metadata/configuration/pointdata）→ SQLite/Qt Sql、ProjectData 共享值类型（仅 `projectdata/pointtypes.h`）
Store Facade（DBManager）→ 通用 Store、PointMatch 模式 Store 及稳定值类型
ProjectData Import/Mapping/Validate → PowerComm::Data、Store、Qt Core
Protocol Facades → Qt Core/Network、第三方协议栈
```

上图表示目标依赖方向。当前 `store/facade → projectdata/mapping` 的兼容委托是“Store 与数据库门面”中记录的待治理例外，不得作为新增依赖的依据。

禁止的依赖：

- Core、Import、Store、Validate 或协议层依赖 Qt Widgets。
- Store 访问页面对象或发起用户交互。
- 协议回调直接更新 Widget。
- UI 绕过 Core/Store，直接修改协议内部状态或数据库表。
- Parser 同时承担数据库写入；导入 Worker 可以编排“解析 → Store 写入”，但两个职责仍由独立对象完成。

若新功能确需改变上述依赖方向，应先引入领域接口、门面或适配器并同步更新本文档，不得通过包含 UI 头文件或全局单例绕过分层。

## 6. 运行时与线程模型

主线程运行 Qt 事件循环与 UI 状态，默认 QML 由 Qt Quick 管理场景渲染；Widgets 兼容入口的全部 Widget 位于主线程。耗时工作与通信循环不得阻塞主线程。

| 运行单元 | 所在线程 | 通信方式 |
| --- | --- | --- |
| MainWindow、Dialogs、Controllers、Models | GUI 主线程 | 直接调用短操作、signals/slots |
| SCD/RCD/Excel 导入与一致性校验 Worker | 临时工作线程 | started/finished/progress 信号 |
| IEC 104 Client/Server Worker | 专用 `QThread` | 排队信号调用和状态/数据事件 |
| IEC 61850 Server 与 MMS 内核 | 专用工作线程 | 门面信号、排队调用 |
| 文件传输客户端 | 每个工具窗口的专用 `QThread` | Controller 排队调用 `PowerComm::FileTransfer`，值对象/信号返回 |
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

QML 账号由 `ui/qml/AccountState` 持有会话，`store/metadata/AccountRepository` 复用 ConfigStore 与 PasswordSecurity，不依赖 DBManager 或 Widgets。初始化、登录、改密、用户管理、密码复核在 QtConcurrent 中使用任务专属连接；账号变更和安全审计在同一事务提交，审计失败回滚且拒绝放行。短时权限检查重新读取有效账号与角色，不等待数据库锁；密码、散列不进入 UI 列表或审计。账号列表及最近 200 条审计仅管理员可读；禁止删除当前账号和最后一个启用的管理员。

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

QML 新建工程在四模式轮播确认后必须选取 SCD。`projectdata/import/projectcreationtask` 通过 PowerComm::Data 提取稳定副本中的工程信息，再在暂存工程内复用 SCD 导入流程写入全部 IED 和点位；Store 门面负责将已登记文件路径改为最终目录并发布完整工程。未成功导入不发布、不进入工作台，失败清理私有暂存目录且不覆盖已有工程。此必选条件只约束 QML 新建工程；已有主站模拟工程仍可在数据导入页无 SCD 导入主站点表及可选 RCD。

### 8.2 静态校验

```text
解析结果/数据库快照 → 单文件 Validator → 跨文件一致性校验
                    → 内存缓存 → 总览与导出
```

Error、Warning、Info 的含义必须稳定，界面颜色和报告只消费校验结果，不重新解释规则。
主站点表的遥控工作表为可选输入；存在有效遥控数据时，重复点号、空信号和范围
必须与遥信、遥测执行同等级校验。解析阶段跳过的无效点号和空信号行进入 Warning。
Widgets 同一校验批次先在主线程冻结文件路径、IED、SCD 引用和映射行快照，再分别交给文件校验与
一致性校验 Worker；一致性结论保存在 Validate 层强类型结果模型中，Widget 只负责投影、
筛选和导出展示，不作为门槛统计的数据源。分类、严重级别和一致性角色使用枚举表达，
仅在 UI、日志和报告边界转换为稳定文本。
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
引擎通过 `StationRemoteCheckData` 获取映射/参数并保存结果；默认 Widgets 适配继续使用 DBManager，
Qt 6/QML 适配使用 `stationremotecheck/store/StationRemoteCheckRepository` 的独立工程快照与 Store 写回。
QML `SimulationPageState` 持有任务锁并管理任务生命周期，`QmlPointMatchTransport` 仅消费当前 104
通道事件并按目标 IED association 判断 MMS 就绪。模式 `models` 只消费值对象并提供筛选/勾选，
不接触 Store 或协议。QML 站内远动及后台验证、主厂站对点和顺序手动转发工作台已接入。

QML `BackendVerificationState` 只采集引擎接受的正式任务遥信，由模式 Store 的
`BackendVerificationRepository` 通过独立 SQL 连接保存轮次、事件及结果。模式 UI 层的
`BackendVerificationTask` 持有工程操作锁，在后台编排日志解析、原有 `BackendVerifier`
纯规则、Store 事务及模式内无 Widgets 的 Excel 明细导出；表格 Model 只消费值快照。
替换日志与清空旧比对结果在同一事务中完成，采集未正常完成的轮次不可比对。
该明细导出不替代下节的签署验收报告。

### 8.4 报告生成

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
`PointMatchReportBuilder::buildSnapshot` 与 Widgets 共用原统计规则；报告 Model 只消费值对象。
步骤准入的后台读取使用 `readCommitted`，读取一致的已提交数据且不占工程任务锁；QML 状态以会话代次丢弃工程或输入变化前的结果。原 `read` 保留工程任务锁检查。
当前以工程各点最近保存结果汇总，不虚构任务轮次。QML 状态负责后台读取、导出及生命周期，
Excel 值对象 Writer 与原 PDF Writer 位于共享 `report`；跨模式报告导出编排位于 `pointmatch/report`。
默认本地操作员导出使用原完整性封存，并通过 `store/metadata/ReportAuditStore` 在 QML 配置库
追加签署/封存审计；校验同时匹配文件摘要和本机审计。已存在目标不覆盖，审计失败清理新文件。
安全模式由 ReportPageState 复核当前账号密码后冻结签署身份，报告及审计保存真实用户名和用户 ID；没有授权身份的公开导出入口拒绝写出。主厂站报告复用模式 Builder 和共享 Writer；顺序报告按已结束的 run_id 选择独立快照，复用模式专属 Excel/PDF 导出，采用同一封存审计链。


Qt 6 主厂站对点由 `ui/qml/MasterStationPointMatchState` 编排原引擎，`masterstationpointmatch/store/MasterStationRepository` 提供点表/映射/最近结果的只读快照与运行写回。开始前取得工程任务锁并持久创建运行；正式数据按 RCD 标准化 IOA 匹配，初始化期间不更新模型，不主动总召，暂停期间只记录未转发事件。结果在独立连接中批量串行保存；写入失败停止派发并保留记录和工程锁，显式重试可靠收口后才允许关闭工程。异常进程遗留运行在下一次开始前标记中断。

QML 主厂站通道页将 104 对端标注为主站服务端，顺序模式只展示 61850。`NetworkPageState` 只转发当前 104 Client 的初始化完成和点样本；`QmlPointMatchTransport` 使用公共 PowerComm 门面映射同步处理与异步请求回执，不接触 Store。会话诊断消费 Association、RCB 状态事件及有界流量快照，独立于业务结果通知；Report 提交仅表示交给本地协议栈。活动任务冻结通道配置；停止服务先由模式状态停止派发、结算回执和持久化，再断开协议服务。

### 8.5 顺序转发

Qt 6 当前只迁入手动流程：`ui/qml/SequenceManualState` 编排原异步引擎，`sequenceforwarding/store/SequenceManualRepository` 组合现有模式 Store 和点表 Store，任务内连接由 `store/metadata/ProjectDatabase` 管理。打开工程只读取；开始批次前在工程锁内恢复遗留运行并保存全量遥信/遥测可执行点快照。可见任务以主站点表为集合，合成子信号解析由 `sequenceforwarding/core/SequenceForwardingMapping` 同时供 Widgets/QML 使用。一次单点发送必须先保存 IN_PROGRESS，再提交协议请求；实际回执与尝试/结果事务保存结束后才解除发送互斥。未可靠保存的在途点由模式 Store 标记 UNKNOWN。遥信读取实时模型值反向变位，遥测仅成功后递增；一轮包含两类型，结束时提示未发送和遥信单状态覆盖，确认空批次取消记录。累计历史覆盖不替代本轮覆盖。Model 仅消费共享值行，QML 只负责显示、筛选、输入与触发用例。

`Gate.LD0.<IED>.netAErr/netBErr` 通信控制遥信通过 PowerCommCore 公共门面控制对应 IED 的 A/B 网准入：合位断开现有连接并持续拒绝重连，分位解除禁用。禁用持续到显式分位或通信服务停止后重启；结束转发任务不自动解除，其他 IED 和另一网络不受影响。

顺序转发通过 `PointMatchTransport` 的异步更新请求与唯一请求编号等待协议回执。共享 PowerCommCore 在 Worker 执行入口使用可取消门闩，确保排队超时或取消后不会迟到写入；已开始的原子更新必须结算真实结果后，才允许结束任务、停止通信服务或关闭工程库。自动任务只以 Server 和合法快照作为整轮启动条件，每个普通点在派发前单独检查目标 IED 的 Client Association、Reference 与模型状态；点级未就绪记为失败（已有部分成功动作时记为部分完成）并继续后续点，只有 Server 停止或用户主动暂停才阻塞整轮。手动单点没有暂停控制，断链时取消当前子操作并保留手动批次，恢复后由用户重新双击。

Store 按实际逐点记录计算统计，部分完成与结果未知计入异常。自动任务开始时清理当前类型、手动批次开始时清理遥信与遥测两张表的上轮结果，使“本地模型状态”只投影当前一轮；静态不可执行原因继续保留，历史运行与累计验收依据仍由 Store 和报告追溯。任务表的本轮状态清理和渲染由 `pointmatch/sequenceforwarding/ui/sequenceforwardingtable.*` 承担，不访问数据库，也不包含业务判断。
自动任务自然完成且运行记录可靠收口后，顺序转发 Controller 携带 `run_id` 通知报告页刷新并选中本轮记录；完成弹窗和“查看报告”的五步向导导航由 App 组装层负责。用户停止或持久化失败不得显示正常报告完成提示。

顺序转发的不可执行、启动失败、执行进度和持久化失败等操作反馈显示在三种内嵌
对点模式共用的固定底栏；点类型作为来源上下文，具体点名、RCD 点号、IED、
Reference、失败原因和可确定的处理建议写入详情及悬浮提示。任务表仍保存逐行原因，
共享底栏不替代表格的可追溯结果。状态摘要和详情不参与页面横向最小宽度计算，
长消息在栏内收缩显示并通过悬浮提示提供完整内容，不能把模式操作区挤出窗口。

## 9. 日志与可观测性

系统日志使用 `QLoggingCategory` 分类；最终可执行程序在 `main()` 中安装并持有
`PowerComm::Logging`，覆盖窗口创建、业务运行和数据库关闭阶段。默认 Qt 6 入口同样安装该公共运行时，工程快照变化时切换 context 目录；日志服务晚于 QML、工程状态及协议生产者析构。`ui/qml/LogPageState` 订阅批量 UI 通知，以最多 2000 行的纯值模型提供级别/模块/内容筛选、复制和清空视图，不直接读写日志文件，不将报文与性能流混入系统日志窗口。完整协议报文、普通运行日志
与性能诊断日志分离；通用处理器、轮转和有界异步队列位于平台组件，产品侧
`PointMatchGuide::Logging` 分类和 `logging/logconfiguration.*` 只定义产品分类、Release 规则
和工程上下文路由。性能日志使用独立
目录和独立写入队列，避免通信报文过载时丢失关键诊断时间线；常驻探针在 GUI 主线程检测
事件循环迟到，并通过 `platform/diagnostics` 读取进程 CPU 与 RSS。探针保持每秒检测，活动期
按分钟汇总、空闲期按 10 分钟汇总；进程周期汇总只进入全局性能目录，卡顿告警及工程/协议
性能事件在工程打开期间同时进入工程性能目录。Qt 6 入口在安装日志及加载过滤规则后、构造工作流和 QML 引擎前启动同一 `PerformanceMonitor`，不依赖页面、工程或账号安全开关；作用域销毁时先完成页面及协议收尾，再停止探针，最后由日志服务排空最终性能记录。

日志导出由 `logging/logarchive.*` 枚举全局和当前工程的三类已落盘日志，按日期选择后生成
ZIP；它不操作正在运行的写入器，不排空队列，不修改源文件。QML 的 `LogExportState` 与 Widgets 导出窗口复用该实现；QML 打开弹窗时冻结工程目录，后台枚举并默认选择系统日志，日期修改使旧选择失效。打包仅消费所选文件值快照，忙碌时禁止重复操作及正常退出，析构等待任务收尾。ZIP 适配私有使用 Qt5 Gui / Qt6 Core
的 QZipWriter（现有 QXlsx 已要求该私有开发组件），不依赖 Widgets。每次最多 512 个文件、
原始内容最多 64 MiB；二维码日志包最多 8 MiB。异步打包只持有文件值快照；二维码收发核心
实例串行使用，单次最多一个图像编码任务，GUI 定时触发下一帧，关闭停止调度并等待在途任务收尾。

当前日志二维码仅提供 LOG 标签的 PCQR/1 循环发送；发送界面将 DATA 分片限制为 256 字节，
每四个 DATA 后重发 SESSION，二维码图像层采用 `PCQR1:` 加 Base64
的可打印封装，接收端去除封装后仍按原始帧处理；接收端通过后续轮次补齐漏帧。不将播放帧数
作为接收进度，PointMatchGuide 本身不提供摄像头反馈、手机接收端或网络上传。软件更新入口目前
仅说明不可用，不选择、接收或安装更新包；平台 Updater 完成验签和安装契约后再接入。

关键分类包括 `log.app`、`log.project`、`log.db`、`log.import`、`log.validate`、`log.comm`、`log.sim`、`log.ptm`、`log.performance.runtime`、`log.performance.runtime.summary` 和 `log.performance.iec61850`。详细格式、轮转与归属规则见 [日志系统设计](src/docs/架构/日志系统设计.md)。

## 10. 测试架构

测试按风险和依赖分层：

| 层级 | 目标 | 示例 |
| --- | --- | --- |
| 纯单元测试 | 无文件、数据库、网络和 UI 的业务规则 | `pointtype`、`projectmode`、`corelogic`、`scdvalidator` |
| 解析器测试 | 最小临时文件和异常输入 | `historyeventparser`、`scdversion` |
| Store 集成测试 | 临时 SQLite 数据库中的多 Store 协作 | `mappingrebuild`、`storeintegration` |
| Qt UI 测试 | offscreen 下验证 Model/Proxy、Dialog 和信号 | `uibusiness` |
| 协议冒烟测试 | 本机回环验证产品侧通信接入 | `iec104_smoke` |
| IEC 61850 适配回归 | 验证 Report 解码和模拟策略 | `iec61850reportdecoder`、`iec61850simuhelper` |
| 现场诊断测试 | 连接真实设备，默认不进入 CTest | `pmg_104_gi_test` |

测试覆盖和执行约束以 `AGENTS.md` 为准。测试层级应与生产模块边界一致，UI 测试聚焦行为、状态和信号，不承担像素级样式验证。

生产构建清单与代码模块保持同一边界：`src/CMakeLists.txt` 创建并配置主目标，
`src/cmake/<module>.cmake` 通过 `target_sources` 维护所属模块的源码。测试目标继续由
`src/test/tests.cmake` 和 `src/test/cmake/*tests.cmake` 独立组织，避免生产清单与测试清单相互混杂。
当前产品版本由 `src/CMakeLists.txt` 的 `PROJECT_VERSION` 以目标私有编译定义注入 App，
`qmlmain.cpp` 和兼容入口 `main.cpp` 写入 Qt 应用元数据；更完整的构建来源与打包校验仍属于版本管理规划。

## 11. 平台差异

| 能力 | Windows | Linux |
| --- | --- | --- |
| 桌面 UI、SQLite、IEC 104、MMS | 支持 | 支持 |
| MMS 102 端口 | 通常可直接绑定 | 特权端口，需要提升权限 |
| GOOSE 原始套接字 | 当前不作为正式支持路径 | 支持，需要 root/CAP_NET_RAW |
| 发布打包 | `packaging/package_windows.bat`、windeployqt、7-Zip | `packaging/package_linux.sh`、linuxdeployqt/ldd |
| 网络系统依赖 | Winsock、IP Helper 等 | POSIX socket 与平台网络库 |

平台差异应收敛在协议适配、网络辅助和打包层，业务规则与 Store 接口保持一致。

## 12. 第三方边界

- QXlsx/libxls：由 PowerCommCore 分别用于 XLSX 与 XLS 主站点表解析；产品 UI 层使用 QXlsx 输出 Excel 报表。
- PowerCommCore：通过公开 Qt/领域门面提供 IEC 104、IEC 61850、文件传输、SCD、RCD、CIME 和主站点表解析，以及
  GOOSE，并在其内部封装 lib60870-C、SISCO MMSLite/P61850。
- Qt 6.8+：默认 QML 应用的事件循环、UI、线程、网络、XML、SQL、测试和跨平台抽象；Qt 5.15 用于 Widgets 兼容入口。
- PowerCommFoundation：与 PowerCommCore 同属 PowerCommFramework 且组件间相互独立，通过 `PowerComm::QrTransfer` 提供 PCQR/1
  字节传输，通过 `PowerComm::EquipmentIcons` 提供跨产品设备 SVG，并通过
  `PowerComm::Logging` 提供日志运行时；Widgets 入口启用这三个独立组件，Qt 6 入口当前仅启用 Logging；不引入 Crypto、
  License、Updater。PowerCommCore 仍只输出 Qt 分类日志，不依赖 PowerCommFoundation。
- ZXing-C++ 2.3.0：由 `cmake/supportdependencies.cmake` 显式接入 PowerCommFoundation 组件中的固定源码，
  私有用于二维码图像编码和集成测试解码，第三方类型不出现在产品公共接口中。

第三方类型和回调应由 PowerCommCore 门面转换为 `QString`、Qt 值类型和领域事件，避免第三方 API 扩散到业务层。本项目自带组件的许可证要求见 [第三方组件说明](3rdparty/README.md)，通信依赖的授权由 PowerCommCore 统一管理。

## 13. 演进原则

- 外部主站任务协同应形成独立的协议门面和任务领域模型，不与 IEC 104 远动业务通道混用。
- 对点任务应从工程属性中独立出来，固化模式、点表版本、参数和执行快照。
- 逐步将 Controller 中可复用的判断下沉至所属功能 Core 或明确的共享模块，保持 UI 可替换、核心逻辑可测试。
- Store 建表语句与对应的 `database/configschema.sql` 或
  `database/projectschema.sql` 必须保持同步，由 Schema 契约测试校验；不加入历史迁移分支。
- 新协议通过门面和统一点事件接入，不让业务引擎感知第三方协议栈对象。

## 14. 程序退出

默认 QML 入口退出时先销毁 QML 引擎和页面，再销毁注入状态、等待后台任务及协议收尾，随后停止性能探针、排空日志，最后销毁 QGuiApplication。工程状态析构先停止主站监视订阅并等待点表读取，随后拆除网络及工程快照，防止网络退出信号触发已失效工程数据的读取。

Widgets 兼容入口退出时，App 通过作用域守卫保证窗口及控制器先析构，随后关闭工程库和
配置库，最后销毁 QApplication。DBManager 移除命名连接前清空各 Store 的
QSqlDatabase 副本；调用方须先结束查询并释放外部连接副本。静态单例在进程
结束时不再访问 Qt 的全局连接表。启动取消、初始化失败也遵循同一清理顺序。
退出阶段日志用于区分窗口/通信清理、数据库清理和 QApplication 后续清理；
单条 `shutdown completed` 或 `QFileSystemWatcher` 警告不能代替 core 调用栈。

## 15. 文档索引

- [README](README.md)：项目能力、构建、测试和打包。
- [AGENTS](AGENTS.md)：开发规范与工作约束。
- [工程文档索引](src/docs/README.md)：文档分类、实现状态、权威来源和维护规则。
- [通信架构](src/docs/架构/通信架构.md)：现场网络、通信角色和报文方向。
- [对点模式介绍](src/docs/架构/对点模式介绍.md)：现有业务模式和职责边界。
- [数据库设计](database/数据库设计.md)：表结构、数据归属和 Store 映射。
- [日志系统设计](src/docs/架构/日志系统设计.md)：日志分类、格式和生命周期。
- [RCD/SCD 引用匹配策略](src/docs/rcdscd引用匹配策略.md)：RCD 与 SCD Reference 匹配规则。
- [P61850 模型引用匹配策略](src/docs/p61850模型引用匹配策略.md)：数据库点引用与 P6 模型匹配规则。
- [自动对点页逻辑](src/docs/自动对点页逻辑.md)：自动对点页面与状态流程。
- [104 协议解析](src/docs/104协议解析.md)：IEC 104 解析和交互细节。
- [61850 数据模拟需求](src/docs/61850数据模拟需求设计.md)：IEC 61850 模拟需求。
- [GOOSE 仿真说明](src/docs/GOOSE仿真说明.md)：GOOSE 发布订阅和平台要求。


### Qt 6 主站模拟与校验配套的运行契约

主站预验收只绑定 NetworkPageState 当前通道，不建立独立客户端窗口。点表仅在数据导入页加载并登记；数据模拟页只读同步工程主站点表，不提供临时文件加载或 RCD 来源切换。开始前拒绝已有未结束遥控/遥调上下文；批次期间冻结工程、目标通道与配置，结束前须结算或撤销命令。每次数据库任务创建线程内连接；只读基准/报告读取不建表。新建工程同时创建 `master_simulation_run`、`master_simulation_event`、`master_simulation_confirmation`，其表结构以 `database/projectschema.sql` 为准。事件、确认只追加，冻结基准不可更新；确认引用同批次事件。PASS 要求已知类型/IOA、本轮有效样本（接收品质正常或成功执行回执）及现场说明；缺少时标明确记录无协议时标。未知点保留在接收审计，不进入基准统计。

主站模拟静态校验以主站点表及可选 RCD 为范围，不要求 SCD 或 CIME；以类型和规范化 IOA 对应 RCD，再检查名称，人工确认映射显式保留为 Manual。未导入 RCD 时比对跳过；RCD 多余点记录为警告。映射维护成功使整个工程数据世代变化，校验及模式工作台重新读取。校验结果及版本比较导出使用冻结快照，不受页面筛选影响；选择已有输出文件时拒绝覆盖。人工预验收通过率以人工确认点为分母，不代表外部调度主站正式验收。
