# AGENTS

## 技术栈

Qt5.15

C++17

CMake

SQLite

Windows + Linux

---

## 目录结构

```text
pointmatchguide/
├── AGENTS.md                 开发、测试与工作约束
├── ARCHITECTURE.md           系统边界、分层、依赖与运行时架构
├── README.md                 项目能力、使用、构建与测试入口
├── database/                 SQLite 目标表结构与数据库设计
├── doc/                      面向用户和运维的文档
├── src/                      主程序、业务模块、协议适配与测试
│   ├── app/                  程序入口、MainWindow 与应用组装
│   ├── cmake/                按生产模块拆分的主程序源码清单
│   ├── integration/powercomm/ PowerCommCore 公共门面的产品侧适配头
│   ├── pointmatch/           四种对点模式、共享契约及各自 Core/Store/UI
│   ├── platform/             网络规则与执行器、提权通信及时间同步服务
│   │   └── network/          按 common、linux、windows 划分的平台网络能力
│   ├── tools/                独立工具、全部应用入口及工具专属 Core/Protocol/UI
│   ├── projectdata/          工程数据导入、校验、语义匹配与映射重建
│   │   ├── import/           异步导入、写库及导入事务生命周期
│   │   ├── validate/         静态校验规则、组合器与异步校验 Worker
│   │   ├── matching/         Reference 与点名称语义匹配
│   │   └── mapping/          确定性映射重建流程
│   ├── report/               共享报告数据汇总及 Excel/PDF 输出
│   ├── simulation/           104/61850 模拟功能模块
│   │   ├── core/             点快照、构建器及可独立测试的模拟规则
│   │   ├── models/           模拟点表 Model 与筛选代理
│   │   └── ui/               模拟页面 Controller 与专属对话框
│   ├── store/                通用持久化门面、元数据、配置与点数据访问
│   │   ├── facade/           DBManager 数据库组合门面
│   │   ├── metadata/         用户、最近工程及工程元数据
│   │   ├── configuration/    通道、对点及点表导入配置
│   │   └── pointdata/        IED、点表与映射 CRUD
│   ├── ui/context/           App 提供给页面 Controller 的最小界面会话端口
│   ├── ui/components/        主程序与独立工具共享的业务感知复合控件
│   ├── ui/controllers/       页面用例编排、信号连接与异步任务生命周期
│   ├── ui/dialogs/           主程序共享业务对话框及其 .ui 文件
│   ├── ui/helpers/           仅依赖 Widgets 的通用界面辅助函数
│   ├── ui/pages/             主工作流页面、页面专属复合控件及对话框
│   ├── ui/theme/             主题选择、样式表生成与应用
│   ├── ui/widgets/           无业务规则的可复用界面控件
│   ├── ui/models/            跨功能复用的 Qt Model/Proxy
│   ├── logging/              日志分类、文件管理与可观测性基础设施
│   ├── resources/            图片、字典等程序资源
│   ├── docs/                 工程需求、详细设计与模块说明
│   └── test/                 按生产模块镜像组织的单元、集成及冒烟测试
├── 3rdparty/                 本项目直接集成的 QXlsx
├── packaging/                Windows/Linux 发布打包脚本与辅助资源
│   ├── package_windows.bat   Windows 发布打包
│   ├── package_linux.sh      Linux 发布打包
│   └── tools/                Windows 发布所需的 SFX 模块与清单
└── testfile/                 测试样本与协议冒烟数据
```

`.build/`、`src/out/`、`install/`、`dist/` 等是本地构建或发布产物目录，不得在其中编写或维护源码，不得将临时产物当作源文件提交。

---

## 模块职责

### App 与 UI

- `src/app/main.cpp` 只负责应用初始化和启动。
- `MainWindow` 负责组装页面、Controller 和工作模式，不承载可复用业务判定、协议编解码或 SQL；`app/mainwindowcontrollerbindings.*` 是生成 UI 到各 Controller 最小 View 的唯一适配点。
- `ui/controllers` 负责把用户操作编排成用例，调用所属功能 Core、ProjectData、Simulation、Store、Validate 和协议门面，管理界面状态及 Worker 生命周期。
- 页面 Controller 不得包含或依赖 App 层 `MainWindow` 或 `Ui::MainWindow`；控件通过 Controller 专属最小 View 注入，工程会话状态通过 `ui/context` 的最小端口注入，窗口父对象仅使用 `QWidget`。
- `pointmatch/*/ui` 只编排所属对点模式；共享模式选择和通信适配位于 `pointmatch/common/ui`。
- `tools` 集中保存“全部应用”中的独立工具；每个工具使用独立目录，复杂工具在目录内按 Core/Protocol/UI 分层。
- `ui/components` 保存主程序与独立工具共享的业务感知复合控件；可以依赖共享值类型，但不得访问 Store、协议栈或应用会话状态。
- `ui/dialogs` 只保存跨页面共享的主程序对话框；页面专属对话框放入对应 `ui/pages/<page>`，模式专属对话框放入对应 `pointmatch/<mode>/ui`，工具专属对话框放入 `tools/<tool>`。新对话框优先使用 `.ui` 文件。
- `ui/pages` 保存主工作流页面、页面专属复合控件和对话框，跨页面纯视觉复用控件放在 `ui/widgets`。
- `ui/theme` 只负责主题与样式应用，不读取工程业务状态。
- `ui/models` 封装跨功能复用的展示、编辑及筛选；功能专属 Model 放入所属模块，所有 Model 均不得直接访问数据库或协议栈。
- `ui/widgets` 仅放可复用视觉组件，不引用工程、点表或通信业务对象。

### 共享业务与基础设施

- 顶层不设置通用 `src/core`；共享代码必须归入最接近的功能模块，避免形成无明确所有权的公共目录。
- `projectdata/pointtypes.h` 保存跨导入、校验、对点和报告使用的点类型及 IOA 归一化规则。
- Store 值对象按所有权分别位于 `store/metadata/metadatatypes.h`、`store/configuration/configurationtypes.h` 和 `store/pointdata/pointdatarecords.h`。
- `simulation/core` 保存点快照、Store 记录转换器及可独立测试的模拟策略；`simulation/models` 只接收值快照，不直接访问数据库或协议栈；`simulation/ui` 负责页面和协议用例编排。
- `platform/network/common` 保存无系统调用的网络规则、请求、查询契约和受控事务；`linux`、`windows` 保存各自的网卡查询与配置执行器，纯规则不得反向依赖执行器。
- `integration/powercomm` 只保存对 PowerCommCore 公共门面的产品侧别名和适配头，不得放置协议实现副本。
- `test` 按 `pointmatch`、`projectdata`、`simulation`、`store`、`platform/network`、`tools`、`ui`、`logging` 镜像生产模块；各模块测试目标清单位于 `test/cmake`。

共享业务规则和平台层不得依赖 Qt Widgets。需要异步通知时可使用 `QObject` 和 signals/slots，但公开边界优先传递值对象、不可变快照或明确注册的 Qt 元类型。

### 对点模式

- `pointmatch/common`：`ProjectMode`、`PointMatchTransport`、选择规则、值判定和公共 UI 适配。
- `pointmatch/stationremotecheck`：站内远动校核状态机、后台核对、执行记录和页面编排。
- `pointmatch/masterstationsimulation`：主站模拟预验收独立工作台的生命周期编排；复用 `tools/iec104client` 的 IEC 104 客户端窗口。
- `pointmatch/masterstationpointmatch`：主厂站自动对点状态机、映射策略、报告、执行记录和页面编排。
- `pointmatch/sequenceforwarding`：顺序转发领域对象、状态机、执行记录和页面编排。

每个模式内部按需使用 `core/`、`store/`、`ui/` 子目录。模式 Core 不得依赖同模式 UI；跨模式复用必须提升到 `pointmatch/common` 或现有共享模块。

### 独立工具

- `tools/launcher` 只负责工具注册、单实例窗口和生命周期管理。
- `tools/iec104client`、`tools/iec104server`、`tools/iec61850client`、`tools/iec61850server` 保存协议独立工具的窗口适配。
- `tools/filediff` 保存文件对比窗口；静态校验页可复用其公开对话框。
- `tools/filetransfer` 在模块内部拆分 Core、协议客户端和 UI。
- `tools/networktool` 在模块内部拆分输入规则与 UI 编排。

工具可以依赖相关功能模块、UI Models、UI Components、UI Widgets、平台适配和协议门面；工具之间不得直接调用，除 `launcher` 注册并创建各工具窗口外。共享模块不得依赖 `launcher`。

### ProjectData 与 Report

- `PowerComm::Data` 统一解析 SCD、RCD、CIME、主站 Excel 点表和后台历史事件；产品侧不得恢复这些解析器副本。
- `projectdata/import` 保存工程文件目录、复制与登记，并由 Worker 编排“Core 解析 → Store 写入 → 映射重建”；不实现文件格式解析。
- `projectdata/matching` 保存 Reference、网关通信控制点与名称语义匹配规则，可供 Store、Validate 和对点模式复用。
- `projectdata/mapping` 编排确定性映射重建；可以依赖 Store 接口，但不直接承担表级 CRUD。
- `projectdata/validate` 对已解析数据执行单文件规则和跨文件一致性规则；异步校验 Worker 也位于该目录。
- `report` 集中保存共享报告数据汇总及 Excel/PDF 输出；不得将 `QTableWidget` 等 Widgets 类型下沉到 PowerCommCore。
- 校验结果中 Error、Warning、Info 的语义在 Validate 层确定，UI 和报告不得重新解释规则。

### Store 与数据库

- `store/facade/dbmanager.*`：配置库、当前工程库和各 Store 的组合门面；不实现界面交互。
- `store/metadata`：用户、最近工程、工程元数据和导入文件记录。
- `store/configuration`：通道、自动对点参数和点表导入配置。
- `store/pointdata`：IED、SCD、RCD、主站、CIME 点数据及点映射 CRUD；确定性重建流程位于 `projectdata/mapping/mappingrebuild.*`。
- 模式专属 Store 位于对应的 `pointmatch/<mode>/store`，通用 Store 保持在 `src/store`。
- 根目录 `database/` 只保存目标表结构和数据库设计文档，不承载 C++ 数据访问实现。

Store 不得访问 Widget、弹出对话框或持有页面状态。业务层不得绕过 Store 直接拼接 SQL。每个线程使用独立的 `QSqlDatabase` 连接，禁止跨线程复用连接。

### 协议与通信

- IEC 104、IEC 61850、GOOSE 与工程数据解析由外部 `PowerCommCore` 统一提供，本仓库只依赖其公共门面。
- `iec103` 当前是保留模块，不得在文档或 UI 中将其描述为已交付的主程序能力。
- 协议层不得依赖 Qt Widgets、页面 Controller 或 Store，协议回调不得直接更新 Widget。
- 第三方类型和回调必须在协议门面转换为 `QString`、Qt 值类型或领域事件，不得扩散到 Core 和 UI。

### 日志、资源与文档

- `logging` 提供 `QLoggingCategory` 分类和文件生命周期；业务模块只记录事件，不依赖日志窗口。
- `platform/network/common` 保存网络纯规则、请求、查询契约和受控事务，`platform/network/linux`、`platform/network/windows` 保存操作系统查询与执行器及 Windows 提权 Broker；`platform/privilege` 保存提权启动与 Unix 提权通信基础设施，`platform/timesync` 保存对时 Runner/Service。这些模块不得依赖 Widgets。
- `resources` 中的资源必须通过 QRC 或明确的运行时路径访问，不写死开发机绝对路径。
- `src/CMakeLists.txt` 只负责构建选项、依赖发现和目标组装；生产源码清单按模块维护在 `src/cmake/<module>.cmake`，新增文件必须加入所属模块清单。
- 工程文档分类、状态与权威来源见 `src/docs/README.md`；代码行为或目录职责变更时，必须同步更新对应文档。

### 依赖方向

```text
App/UI → PointMatch UI/UI Controllers/UI Models → PointMatch Core/Simulation
       └──→ Tools UI → Tools Core/Protocol ───┤
                                              ├──→ Store/ProjectData/Validate
                                              └──→ Protocol Facades

Store → Qt Sql / SQLite
ProjectData → PowerComm::Data / Store / Qt Core
Protocol Facades → Qt Core/Network / 第三方协议栈
```

禁止 Core、ProjectData、Store 和协议层反向依赖 UI。若新功能需要打破上述方向，必须先引入领域接口、门面或适配器，不得通过包含 UI 头文件或全局单例规避分层。

---

## 项目原则

业务层不得依赖UI。

协议层不得依赖Qt Widget。

所有通信采用事件驱动。

统一使用智能指针。

禁止new/delete。

统一QString。

统一signals/slots。

涉及界面的实现优先使用 .ui 文件。

---

## 数据库约定

任何数据库相关代码（建表、读写、Store 等）一律不考虑历史库迁移问题，按当前新设计的表结构编写。

数据库表结构有改动时，必须同步更新 database/init_database.sql。

---

## 命名规范

类：

PascalCase

成员：

m_xxx

函数：

camelCase

宏：

ALL_CAPS

文件：

全小写，多词直接连写，不使用下划线/中划线/大写（如 scdparser.cpp、simu104model.h）

UI 控件 objectName：

控件缩写 + 功能描述，多词用下划线分隔、全小写（如 btn_ptm_start、lbl_connstatus_104）

Qt 控件缩写：

| 控件 | 缩写 |
| --- | --- |
| QLabel | lbl |
| QCheckBox | chk |
| QPushButton | btn |
| QSpinBox | spb |
| QToolButton | btn |
| QComboBox | cmb |
| QRadioButton | rdo |
| QLineEdit | le |
| QGroupBox | grp |
| QTabWidget | tab |
| QToolBox | tb |
| QStackedWidget | stk |
| QDialog | dlg |
| QSlider | sld |
| QScrollBar | scb |
| QTextBrowser | txb |
| QListView | lsv |
| QListWidget | lsw |
| QTableView | tbv |
| QTableWidget | tbw |
| QTreeView | tree |
| QTreeWidget | tree |
| QSplitter | sp |
| 图表控件 | plot |

---

## AI生成代码要求

必须写注释。

必须拆分hpp/cpp。

不得超过2000行。

不要对低收益问题过度防御而引入高复杂度

必须可测试。

必须符合SOLID。

---

## 工作约束

禁止编译/构建项目（包括 cmake、编译器、运行编译产物等）；只改代码，不编译。

唯一例外：测试可以编译、运行并验证。

完成功能后（代码量高于200行的大改动），为核心逻辑编写单元测试；覆盖正常、边界和异常输入；执行冒烟测试验证主流程；修改已有代码时执行回归测试；涉及多个模块时增加集成测试；发现失败测试后先定位原因再修改代码，不允许为了通过测试而删除测试用例。
