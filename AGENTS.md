# AGENTS

## 文档职责与阅读规则

- 本文件是 AI 修改代码、执行测试、同步文档和遵循命名规范的权威入口。
- `ARCHITECTURE.md` 是系统边界、分层、模块职责、依赖方向、运行时和数据模型的系统级权威来源。
- `README.md` 保存当前交付能力以及构建、测试、打包和运行入口；实际目标与源码清单以 CMake 文件为准。
- `database/init_database.sql` 是 SQLite 目标表结构的权威来源；`src/docs/README.md` 说明专题文档的状态和归属，专题文档只在自身范围内作为实现细节来源，不得覆盖 `ARCHITECTURE.md` 的系统级边界。

以下改动开始前必须阅读 `ARCHITECTURE.md` 的相关章节：

- 新增或移动模块、引入跨模块依赖、修改公共接口：阅读“分层架构与目录映射”和“依赖规则”。
- 修改异步任务、QObject 生命周期、协议线程或数据库连接：阅读“运行时与线程模型”“数据架构”和“程序退出”。
- 修改导入、校验、自动对点、报告或顺序转发流程：阅读“关键业务流程”及其链接的专题文档。
- 修改平台网络、协议适配或第三方边界：阅读“平台差异”和“第三方边界”。

若文档与代码不一致，不得凭经验选择其一；应检查必要调用链和实际构建清单，按当前任务最小范围修正代码及对应的权威文档。

---

## AI 代码与实现规则

运行环境规定的指令优先级不由本文件改变。在满足上级指令和当前任务明确目标的前提下，仓库内实现方案依次优先考虑：

1. 正确性和安全性。
2. 当前任务明确要求的行为；若任务明确要求调整架构，应同步更新 `ARCHITECTURE.md`。
3. 本文件的执行约束和 `ARCHITECTURE.md` 的现有架构边界。
4. 最小修改和保持现有行为。
5. 代码风格与优化建议。

同级规则冲突时，选择影响范围更小、保持现有行为更多且更容易验证的方案。

- 修改前先定位所属模块、调用方和必要调用链，只阅读并修改完成任务所需的代码。
- 不进行与当前任务无关的重构、格式化、重命名或目录调整。
- 新功能优先复用现有实现，并放入职责最接近的模块。
- 优先采用简单、直接、可测试的实现；遵循 SOLID，但不得为架构形式引入无必要的抽象和复杂度。
- 注释重点说明复杂逻辑、设计意图和特殊处理，不复述显而易见的代码。
- 非模板、非纯值类型的新增类原则上将声明与实现拆分为 `.h/.cpp`；模板、轻量值类型或编译期实现可在理由明确时保持头文件实现。单个源码文件原则上不超过 2000 行。
- 命名必须表达明确业务语义，不得把复杂业务逻辑持续堆入 `MainWindow`、大型 Widget 或万能类。
- 修改公共接口，或对协议、线程、数据库连接、对象生命周期存在不确定时，必须先检查调用方和现有实现。

---

## 技术栈

Qt 5.15、C++17、CMake、SQLite，支持 Windows 与 Linux。

---

## 模块快速定位

完整目录与职责映射见 `ARCHITECTURE.md` 的“分层架构与目录映射”；日常定位可先按以下入口判断：

- `src/app`、`src/ui`：应用组装、主工作流页面和共享界面适配。
- `src/pointmatch`：四种对点模式、共享契约、跨模式报告聚合及模式内 Core/Store/Report/UI。
- `src/projectdata`：工程数据导入、校验、语义匹配和确定性映射重建。
- `src/simulation`：104/61850 模拟规则、快照、Model 和页面编排。
- `src/store`：数据库组合门面、元数据、配置及通用点数据 CRUD；模式专属 Store 位于对应 `pointmatch/<mode>`。
- `src/report`：跨功能共享的报告值对象与 Excel/PDF Writer。
- `src/platform`、`src/integration/powercomm`：平台能力及 PowerCommCore 产品侧边界。
- `src/tools`：可独立启动的工具及工具内 Core/Protocol/UI。
- `src/cmake`、`src/test`、`database`：生产源码清单、镜像测试和 SQLite 目标表结构。

---

## 架构红线

- Core、ProjectData、Store、Validate、平台规则和协议层不得依赖 Qt Widgets；协议回调不得直接更新 Widget。
- `MainWindow` 只负责应用组装；页面 Controller 不得依赖 `MainWindow` 或 `Ui::MainWindow`，生成 UI 到 Controller 最小 View 的适配只位于 `app/mainwindowcontrollerbindings.*`。
- UI Controller 负责用例编排和异步生命周期，不是可复用业务规则的最终归属；Model 不得直接访问数据库或协议栈。
- 业务层不得绕过 Store 拼接 SQL；Store 不得访问 Widget、弹出对话框或持有页面状态。
- 每个线程使用独立的 `QSqlDatabase` 连接，禁止跨线程复用连接；跨线程优先传递值对象、不可变快照或明确注册的 Qt 元类型。
- IEC 104、IEC 61850、GOOSE 和工程数据解析统一通过 PowerCommCore 公共门面提供；本仓库不得恢复协议栈或解析器副本，第三方类型不得扩散到 Core 和 UI。
- 顶层不建立通用 `src/core`；共享代码必须归入职责最接近的功能模块。`pointmatch/common` 只承载具体模式可依赖的底层共享能力，不得反向依赖具体模式；读取多个模式结果的高层聚合归入 `pointmatch/report`。
- 独立工具在各自目录内按需分层；除 `tools/launcher` 负责注册和创建窗口外，工具之间不得直接依赖，共享模块不得依赖 launcher。
- 通信和异步状态通知采用事件驱动，模块间解耦通知优先使用 signals/slots，不通过轮询 UI 状态驱动通信。
- 非 QObject 业务对象优先使用智能指针；QObject 优先使用 Qt parent-child 管理生命周期。不得使用裸 `new/delete` 管理业务对象所有权，Qt 生命周期或第三方接口明确要求时除外。
- 项目内部文本优先使用 `QString`，只在第三方接口或系统边界转换类型。
- 新界面优先使用 `.ui` 文件；可复用纯视觉控件放入 `ui/widgets`，不得混入工程、点表或通信业务。

---

## 执行与测试约束

- 禁止编译、构建或运行主项目，默认只修改代码。
- 测试是唯一例外：允许配置独立测试构建目录，使用 `--target` 显式编译任务所需的测试目标及其必要依赖，并运行对应测试；不得执行会连带构建主程序的无目标全量构建，也不得启动主程序。
- 新增或修改核心逻辑必须覆盖正常、边界和异常输入；修改已有逻辑应执行相关回归测试，跨模块改动应增加必要的集成测试。
- UI 测试优先验证行为、状态和信号，不测试像素级样式；协议现场诊断测试不得代替可重复的自动化测试。
- 测试失败时先定位原因，不得通过删除、跳过、弱化断言或降低测试要求使测试通过。
- 测试预设、目标名称和按需命令见 `README.md` 的“测试”章节；AI 执行时只使用其中显式指定测试目标的按需命令。

---

## 变更同步约束

- 新增生产源码必须加入所属 `src/cmake/<module>.cmake`；新增测试及目标必须加入对应的 `src/test/cmake/*tests.cmake`。
- 数据库代码只面向当前表结构，不考虑历史库迁移；表结构变更必须同步修改 `database/init_database.sql`。
- 代码行为、目录职责、公共边界或运行流程变化时，必须同步更新 `ARCHITECTURE.md` 或 `src/docs/README.md` 指向的对应专题文档。
- 资源必须通过 QRC 或明确的运行时路径访问，不得写死开发机绝对路径。
- `.build/`、`src/out/`、`install/`、`dist/` 等是构建或发布产物目录，不得在其中编写或维护源码，也不得将临时产物当作源文件提交。
- `iec103` 当前不是主程序已交付能力，不得在文档或 UI 中描述为已交付；后续接入必须经过 PowerCommCore 公共门面。

---

## 命名规范

| 对象 | 规则 | 示例 |
| --- | --- | --- |
| 类 | PascalCase | `PointMatchEngine` |
| 成员 | `m_xxx` | `m_currentProject` |
| 函数 | camelCase | `loadProject()` |
| 宏 | ALL_CAPS | `DEFAULT_TIMEOUT` |
| 文件 | 全小写，多词直接连接，不使用下划线、中划线或大写 | `scdparser.cpp`、`simu104model.h` |
| UI objectName | 控件缩写 + 业务语义，多词使用下划线 | `btn_ptm_start`、`lbl_connstatus_104` |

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
