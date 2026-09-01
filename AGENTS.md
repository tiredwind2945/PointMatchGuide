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
│   ├── app/                  程序入口、MainWindow 与移动端子工程
│   ├── core/                 领域数据、业务规则、状态机与报告数据
│   ├── import/               工程文件异步导入、写库与映射重建 Worker
│   ├── validate/             静态校验规则、组合器与异步校验 Worker
│   ├── report/               依赖 UI 数据的产品侧报表导出
│   ├── store/                SQLite 建表、CRUD、映射重建与执行记录
│   ├── iec104/               IEC 60870-5-104 Client/Server 门面与 Worker
│   ├── iec61850/             MMS/P61850 门面、特权端口与 GOOSE 组件
│   ├── ui/controllers/       页面用例编排、信号连接与异步任务生命周期
│   ├── ui/dialogs/           独立业务对话框及其 .ui 文件
│   ├── models/               点表、映射的 Qt Model/Proxy
│   ├── custom_widgets/       无业务规则的可复用界面控件
│   ├── logging/              日志分类、文件管理与可观测性基础设施
│   ├── include/              小型通用头文件，不存放业务实现
│   ├── resources/            图片、字典等程序资源
│   ├── docs/                 工程需求、详细设计与模块说明
│   └── test/                 单元、集成、Qt UI 和协议冒烟测试
├── 3rdparty/                 QXlsx、lib60870-C 和 SISCO MMSLite/P61850
├── testfile/                 测试样本与协议冒烟数据
├── package_windows.bat       Windows 发布打包
└── package_linux.sh          Linux 发布打包
```

`.build/`、`src/out/`、`install/`、`dist/` 等是本地构建或发布产物目录，不得在其中编写或维护源码，不得将临时产物当作源文件提交。

---

## 模块职责

### App 与 UI

- `src/app/main.cpp` 只负责应用初始化和启动。
- `MainWindow` 负责组装页面、Controller 和工作模式，不承载可复用业务判定、协议编解码或 SQL。
- `ui/controllers` 负责把用户操作编排成用例，调用 Core、Import、Store、Validate 和协议门面，管理界面状态及 Worker 生命周期。
- `ui/dialogs` 只处理对话框交互；可复用规则必须下沉至 Core。新对话框优先使用 `.ui` 文件。
- `models` 封装大点表和映射的展示、编辑及筛选，不直接访问数据库或协议栈。
- `custom_widgets` 仅放可复用视觉组件，不引用工程、点表或通信业务对象。

### Core 业务层

- `dbtypes.*` / `ptmtypes.*`：稳定的领域数据和点类型定义；跨模块传值优先使用这些类型。
- `projectmanager.*` / `projectmode.*`：工程生命周期、模式识别和 `UiPolicy`；模式能力不得以字符串判断分散到各页面。
- `dbmanager.*`：配置库、当前工程库和 Store 的组合门面；不实现界面交互。
- `refmatcher.*` / `powerdictmanager.*` / `powerpointenginepro.*`：Reference 与名称语义匹配。
- `ptmverifier.*`：无 UI、无网络的单点结果判定。
- `masterstationpointmatchengine.*`：主厂站自动对点任务状态机和步骤编排。
- `stationremotecheckengine.*`：站内远动校核的任务状态机和本地闭环编排。
- `pointmatchtransport.*`：对点引擎使用的通信抽象；业务引擎不得直接依赖具体 Controller 或第三方协议对象。
- `pointmatchselection.h`、`masterstationmappingpolicy.h`、`masterstationrowfilter.h`、`simu104eventpolicy.h`、`simu104commandpolicy.h`：可独立测试的策略和纯函数规则。
- `backendverifier.*`：后台历史事件与发送记录核对。
- `reportbuilder.*` / `masterstationreportbuilder.*` / `reportpdfwriter.*`：报告数据汇总、模式语义和 PDF 输出；不从 Widget 反向抓取业务数据。

Core 不得依赖 Qt Widgets。需要异步通知时可使用 `QObject` 和 signals/slots，但公开边界优先传递值对象、不可变快照或明确注册的 Qt 元类型。

### Import、Validate 与 Report

- `PowerComm::Data` 统一解析 SCD、RCD、CIME、主站 Excel 点表和后台历史事件；产品侧不得恢复这些解析器副本。
- `import` 中的 Worker 编排“Core 解析 → Store 写入 → 映射重建”并报告进度，不实现文件格式解析。
- `validate` 对已解析数据执行单文件规则和跨文件一致性规则；异步校验 Worker 也位于该目录。
- `report` 保存依赖产品 UI 数据的导出器；不得将 `QTableWidget` 等 Widgets 类型下沉到 PowerCommCore。
- 校验结果中 Error、Warning、Info 的语义在 Validate 层确定，UI 和报告不得重新解释规则。

### Store 与数据库

- `configstore.*`：用户和最近工程等跨工程配置。
- `projectstore.*`：工程元数据和导入文件记录。
- `iedstore.*` / `pointtablestore.*`：IED、SCD、RCD、主站和 CIME 点数据。
- `mappingstore.*` / `mappingrebuild.*`：点映射 CRUD 与确定性重建流程。
- `channelconfigstore.*` / `pointmatchconfigstore.*`：通道与自动对点参数。
- `masterstationpointmatchstore.*`：主厂站对点运行和步骤结果。

Store 不得访问 Widget、弹出对话框或持有页面状态。业务层不得绕过 Store 直接拼接 SQL。每个线程使用独立的 `QSqlDatabase` 连接，禁止跨线程复用连接。

### 协议与通信

- `iec104` 封装 lib60870-C，Client/Server 对外暴露 Qt 事件和领域数据，Worker 管理通信循环。
- `iec61850` 封装 SISCO MMSLite/P61850；`gse/` 负责 GOOSE 编解码、套接字、发布、订阅和引擎。
- `iec103` 当前是保留模块，不得在文档或 UI 中将其描述为已交付的主程序能力。
- 协议层不得依赖 Qt Widgets、页面 Controller 或 Store，协议回调不得直接更新 Widget。
- 第三方类型和回调必须在协议门面转换为 `QString`、Qt 值类型或领域事件，不得扩散到 Core 和 UI。

### 日志、资源与文档

- `logging` 提供 `QLoggingCategory` 分类和文件生命周期；业务模块只记录事件，不依赖日志窗口。
- `resources` 中的资源必须通过 QRC 或明确的运行时路径访问，不写死开发机绝对路径。
- 工程文档分类、状态与权威来源见 `src/docs/README.md`；代码行为或目录职责变更时，必须同步更新对应文档。

### 依赖方向

```text
App/UI → UI Controllers/Models → Core → Store/Parser/Validate
                                  └──→ Protocol Facades

Store → Qt Sql / SQLite
Import/Validate → PowerComm::Data / Store / Qt Core
Protocol Facades → Qt Core/Network / 第三方协议栈
```

禁止 Core、Import、Validate、Store 和协议层反向依赖 UI。若新功能需要打破上述方向，必须先引入领域接口、门面或适配器，不得通过包含 UI 头文件或全局单例规避分层。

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
