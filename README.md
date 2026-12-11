# PointMatchGuide

面向变电站自动化联调、验收与对点测试的厂站段桌面工具。程序围绕“站内远动校核、主站模拟预验收、主厂站自动对点、顺序对点模式”四种已交付模式完成工程数据解析、点表映射、静态校验、通信仿真、动态对点、后台核对与报告导出；“顺序转发模式”已接入模式选择、RCD 同类型顺序持久化、遥信/遥测手动综合批次、本地 IEC 61850 模型更新、执行记录持久化和报告导出。Qt 6.8+ / QML 是唯一入口。

当前构建版本元数据为 `1.3.0`，由 `src/CMakeLists.txt` 注入应用及 Linux 包名。现场及目标平台发布验收仍需完成。

应用版本的唯一现行入口是 `src/CMakeLists.txt` 的 `project(... VERSION ...)`，配置时注入 `QCoreApplication::applicationVersion()`，打包读取指定构建缓存的版本。改版本后须重新配置和构建；统一版本文件、buildinfo、依赖来源及程序来源校验尚未接入。当前关于窗口不展示版本和构建来源。

系统边界、分层职责、依赖方向和运行时设计见 [ARCHITECTURE.md](ARCHITECTURE.md)。

## 软件界面

五步工作流操作见[用户手册](docs/user/使用说明书.md)，交互演示见[网页原型](prototypes/README.md)。

以下截图来自原生 Qt/QML 客户端，使用离线示例工程与合成点表；画面不是现场接线或联调结果。点击图片可查看原图。

### 共享工作流

**数据导入**：在这里核对工程文件与点位数量。

[![数据导入（离线示例工程）](docs/screenshots/02-data-import.png)](docs/screenshots/02-data-import.png)

<details>
<summary>工程管理与模式选择</summary>

在工程管理中选择工程；新建时选择工作模式，后续的通道配置和任务工作台随之变化。

[![工程管理（离线示例工程）](docs/screenshots/01-project-management.png)](docs/screenshots/01-project-management.png)

[![工程模式选择（离线示例工程）](docs/screenshots/13-mode-picker.png)](docs/screenshots/13-mode-picker.png)

</details>

<details>
<summary>静态校验与查看报告</summary>

**静态校验**：检查导入文件和点表间的一致性。

[![静态校验（离线示例工程）](docs/screenshots/03-validation.png)](docs/screenshots/03-validation.png)

**查看报告**：检查任务统计与逐点验收记录。下图用于说明报告布局，不代表执行过真实对点任务。

[![查看报告（离线示例工程）](docs/screenshots/12-report.png)](docs/screenshots/12-report.png)

</details>

### 四种模式的通道与任务

每组先展示**通道建立**，再展示该模式的**数据模拟**工作台。

<details>
<summary>站内远动校核</summary>

模拟站内 IED 和调度主站，核对远动转发及后台记录。

[![站内远动校核：通道建立（离线示例工程）](docs/screenshots/05-network-station-remote.png)](docs/screenshots/05-network-station-remote.png)

[![站内远动校核：数据模拟（离线示例工程）](docs/screenshots/09-task-station-remote.png)](docs/screenshots/09-task-station-remote.png)

</details>

<details>
<summary>主站模拟预验收</summary>

模拟调度主站接收 104 上送，按点核对厂站侧信号。

[![主站模拟预验收：通道建立（离线示例工程）](docs/screenshots/06-network-master-simulation.png)](docs/screenshots/06-network-master-simulation.png)

[![主站模拟预验收：数据模拟（离线示例工程）](docs/screenshots/10-task-master-simulation.png)](docs/screenshots/10-task-master-simulation.png)

</details>

<details>
<summary>主厂站自动对点</summary>

接收主站侧 104 数据，通过点表映射更新本地 IEC 61850 模型。

[![主厂站自动对点：通道建立（离线示例工程）](docs/screenshots/04-network-master-station.png)](docs/screenshots/04-network-master-station.png)

[![主厂站自动对点：数据模拟（离线示例工程）](docs/screenshots/08-task-master-station.png)](docs/screenshots/08-task-master-station.png)

</details>

<details>
<summary>顺序转发模式</summary>

按 RCD 中的同类点序模拟遥信或遥测，不要求 104 闭环。

[![顺序转发模式：通道建立（离线示例工程）](docs/screenshots/07-network-sequence.png)](docs/screenshots/07-network-sequence.png)

[![顺序转发模式：数据模拟（离线示例工程）](docs/screenshots/11-task-sequence.png)](docs/screenshots/11-task-sequence.png)

</details>

### 页面说明

数据导入页集中管理 SCD、RCD、主站点表和 CIME 文件，并展示各类点位数量及导入状态。

静态校验页汇总工程文件状态、单文件校验结果和跨文件一致性检查结果。

数据模拟页按工程模式显示工作台，提供任务控制、逐点状态、搜索及异常筛选；通信和任务反馈集中在底部状态栏。四模式状态列统一使用图标、文字及底色，主厂站和顺序的“模型已更新”表示本地更新成功，主站模拟须人工确认通过，站内最终结论还须后台日志核对。状态、清空显示和恢复操作见[使用说明书](docs/user/使用说明书.md#6-数据模拟与模式执行)及[各模式指南](docs/user/README.md)。

验收报告页汇总任务数量、成功率、逐点动作/复归/验收时间、验收人和异常明细。主站模拟预验收支持导出综合、遥信或遥测 Excel/PDF 报告，按厂站侧范本列出原始点号和多通道证据；缺报或无时标如实保留，单类报告仍附完整批次审计。
当前 QML 的 Excel/PDF 导出默认以本地操作员署名；仅安全开关开启时复核当前用户口令。导出成功后生成 SHA-256 完整性清单并将报告设为只读。

Qt 6/QML 入口已启用常驻性能探针：每秒采样主线程延迟和 CPU/RSS，活动期按分钟汇总，空闲期每 10 分钟心跳，迟到达到 250 ms 写告警。性能文件保存于应用数据目录的 `logs/performance`，工程打开时卡顿告警也写入工程 `logs/performance`；可在“帮助 → 导出日志”中勾选导出，在运行日志的“性能”视图查看。独立 Qt 6 测试目标 `pmg_qt6performance_test` 对应 CTest 用例 `qt6performance`。

## 网页交互原型

交互原型位于 [`prototypes/v1/index.html`](prototypes/v1/index.html)，保留现有五步导航，并整合新版通道建立布局。在项目根目录先运行 `python3 prototypes/syncassets.py` 同步共享图标，再使用浏览器打开；运行说明与演示范围见 [原型说明](prototypes/README.md)。

## 核心能力

- 工程管理：创建、打开独立工程，编辑已关闭工程的信息和模式、确认删除工程目录，保存导入文件及通道配置。
- 数据导入：通过 PowerCommCore 解析 SCD、RCD、CIME 和主站 Excel 点表，由产品侧 Worker 编排异步入库。
- 点表映射：以 RCD 点为核心建立 `RCD 点 → SCD 点 → 主站点` 关联，四种点类型采用统一链路，支持自动重建和人工修正。
- 静态校验：校验单文件结构、字段约束及跨文件一致性，支持新旧 SCD/RCD 差异比较。
- IEC 104：通过 PowerCommCore 的 Client 门面完成总召、遥信/遥测接收及遥控/遥调处理。
- IEC 61850：通过 PowerCommCore 的 MMS/P61850 门面提供 SCD/CID 建模、Server、Report 和控制能力；MMS Server 支持单实例承载 A/B 双网，当前产品不启用 GOOSE。
- 通道网络：按设备配置 104 和 61850；交换机接入共享网卡，双网的 A/B 地址共用物理链路，单网直连使用逐设备网卡，站内远动机可分别配置 104 上行。SNTP 支持直连和纯 104，首次对时成功后继续建立通道并在运行期间持续对时。104 静态配置与 61850 直连只清理所选网卡的旧 IPv4 再应用新配置，失败停止、不回滚；交换机网络仍保留失败恢复。真实网卡应用、系统校时权限和现场联调仍需在目标环境验收。
- 站内远动校核：以主站点表全部遥信为基准，先将全部可执行点输出置分，再逐点输出置合、置分；不使用总召数据；通道建立后 104 和 61850 本地显示值从 0 开始，后续按实收变位及本地更新回执刷新；默认最小 200 ms 阶段间隔（在“校核设置”保存）；分别记录网关机 104 实收，自动阶段及证据保存结束后提醒导入后台日志，弹窗内导入并自动核对，原表展示结论，完成核对后生成同任务报告。不提供单点手动发送或遥测入口。
- 主厂站自动对点：接收主站侧 IEC 104 初始化和逐点数据，根据主站点表、RCD 和 SCD 映射更新 IEC 61850 模型；默认处理全部遥信/遥测且不限制 IOA，冻结点集与版本依据，支持当前轮暂停/继续、同轮 Gate 通讯中断/恢复及历史任务完整覆盖报告。工作台不提供本地范围配置、历史任务继验或单点重发入口。
- 间隔归属：主站表保留真实间隔列，RCD 可维护或继承归属；主站模拟预验收可按完整间隔显示筛选。站内自动校核使用全部主站遥信，主厂站默认全部遥信/遥测；其已有归属和历史任务依据保留。
- 后台验证：站内自动校核的必需步骤；导入 CSV/TXT/XLSX 及东方电子无扩展名“历史事项表”，按冻结主站点名、状态和时间逐通道一对一核对，保留漏报、多报及歧义原因。默认普通 LOG；可在校核设置启用严格 SOE 并设置毫秒时标容差，规则随新任务冻结。
- 主站模拟预验收支持独立 SOE 核对：按批次采集 104 自发遥信，结束后导入后台日志逐通道核对并保留报告证据，不改变人工确认结论。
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
| 主厂站自动对点 | `master_station_point_match` | 104 接收 + 三表映射 + 61850 转发 | 接收主站侧初始化和逐点数据，完成全遥信/遥测的厂站侧映射、转发、冻结任务与历史报告；主站验收结论由外部核对 |
| 顺序转发模式 | `sequence_forwarding` | 遥信/遥测双 Tab 顺序转发 | 部分实现：提供遥信/遥测手动综合批次；顺序自动转发已退役；已支持 RCD 顺序更新、执行与尝试记录持久化及 Excel/PDF 报告；跳过、自动单点重发、全部置初值、复归和外部验收核对尚未交付 |

完整业务边界见 [系统架构](ARCHITECTURE.md#3-工作模式)；工程文档的分类、状态和权威来源见 [工程文档索引](docs/development/README.md)。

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

1. 新建工程并选择对点模式；主站模拟可直接填写工程信息创建，SCD 可选，其他模式须选择 SCD 和至少一个 IED。顺序转发模式可按 RCD 同类型顺序预览并更新已映射的 IEC 61850 点，其余模式决定完整的必需文件、通信角色和页面组合。
2. 按当前模式导入 SCD、RCD、主站点表和可选 CIME 文件。主站模拟预验收只强制要求主站点表，RCD 为可选校验资料。
3. 执行文件及一致性校验，必要时人工修正映射。
4. 根据模式配置 IEC 104、IEC 61850；站内模式核对网关机及监控后台主机接入。
5. 启动对应工作台：站内自动遥信结束后按提醒导入本轮后台日志并核对，也可稍后从页面入口继续；其他模式执行人工预验收、主厂站 104 接收转 61850 或顺序手动转发。
6. 在报告页汇总当前模式允许的执行结果并导出只读 Excel/PDF；默认署名本地操作员，
   安全开关开启时复核当前账号密码。归档时同时保留同名 `.sha256.json` 完整性清单。

当前操作步骤见[使用说明书](docs/user/使用说明书.md)，开发契约见[QML 工作流说明](docs/development/workflow.md)。

通道页顶部工具栏以单行展示协议、状态及各自的“连接详情 / 接入详情”。104 连接详情窗口提供“连接详情 / 通信日志”两个页面，分别展示各启用通道的端点、CA、建立时间、真实帧计数、最近收发和连接提示，并可按通道跳转查看已采集的 104 事件和报文；61850 接入详情窗口提供“接入详情 / 通信事件”两个页面，分别展示实际 MMS 会话、RCB 和本地报告提交，以及服务、接入、RCB 状态和 Report 提交汇总事件；事件支持筛选和导出，Report 提交不代表对端实收。模拟 IED 保留已选数量摘要，可展开查看名称和 A 网 IP，双网时同时显示 B 网 IP；支持名称/IP 搜索、单个勾选及针对全部已导入 IED 的全选/取消全选。已有子集按保存值加载，展开、搜索和切换单双网不改变范围；仅空范围且工程有 IED 时提供“恢复工程范围”，建立通道时自动保存并应用网络；独立启动服务时保留方案预览。

站内数据模拟页集成自动发送、104 接收与后台日志核对，以主站遥信表对照 RCD 和合成点子信号，“自动校核”列显示当前阶段或汇总结果，另列展示后台结果，双击行查看各阶段明细。合成点默认选首条子信号，开始前可切换并冻结实际目标；子信号更新成功不能代替主站输出实收通过。发送间隔默认 200 ms，配置及后台日志规则收进弹窗，104 反馈等待使用内部规则；搜索/异常筛选只改变显示，暂停和结束在当前点合分边界生效，继续不重发完成阶段；异常中断不补发复归。选择稍后导入或重新打开工程仍保留当前日志待办；主站点表与后台日志核对均为必需环节，报告绑定同一自动任务。其他模式保留各自设置、筛选和清空显示契约。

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
- Linux：现场运行平台
- Windows：演示构建，尚需目标环境验证

主站 XLS/XLSX 点表导入兼容点号、转发号、序号、顺序号以及受约束的顺序/编号表头，
偏移确认窗口会展示解析器实际选择的工作表、点号列、信号列和被跳过的数据行。

通信协议栈、工程数据解析器及 QXlsx/libxls 的源码与集成由 PowerCommCore 统一维护。
本仓库通过公共门面及 CMake target 接入，不保存第三方源码或独立许可目录。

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

### Windows 演示版

Windows 复用完整界面与离线业务，窗口标题标明演示版；网络配置、临时网络清理、系统对时、真实通信及 SFTP 不可用，不会伪装为已连接。CPU/内存性能指标显示为不可用。资料导入和报告页仍沿用原有工程与数据准入规则，展示历史报告需要自行准备可用于演示的脱敏工程及结果。

以下为 Windows PowerShell 示例，需安装 Visual Studio 2022 C++ 工具链、对应 MSVC x64 的 Qt 6.8+（含私有开发头文件）、完整 PowerCommFramework 及其第三方依赖。根据实际路径调整；工具链及 Qt 的 ABI 必须一致。Windows 适配和发布包尚待目标机验证。

```powershell
$qtRoot = 'C:/Qt/6.10.0/msvc2022_64'
cmake -S src -B .build/windows-demo -G "Visual Studio 17 2022" -A x64 `
  -DCMAKE_PREFIX_PATH="$qtRoot" -DBUILD_TESTING=OFF
cmake --build .build/windows-demo --config Release --target pointmatchguide --parallel
```

默认多配置生成器的程序位于 `install/bin/Release/pointmatchguide.exe`。可将 Release 产物复制到独立目录，在该目录对程序运行同一 Qt SDK 的 `windeployqt --release --qmldir <仓库>/src <程序路径>`，部署 Qt DLL、QML 和平台/SQLite 等插件；同时检查 PowerComm 和其他非 Qt 运行库是否随包提供。发布前须在没有开发环境的 Windows 机器验证启动、导入、页面浏览和插件依赖；以上命令不代表已完成发布验收。

### 默认 Qt 6/QML 构建

```bash
cmake -S src -B .build/qt6-release \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=OFF \
  -DCMAKE_PREFIX_PATH=/path/to/Qt/6.x/toolchain
cmake --build .build/qt6-release --target pointmatchguide --parallel
```

默认目标仍为 `pointmatchguide`，入口已切到 `src/app/qmlmain.cpp`。单配置生成器的 Release 程序输出到
`install/bin/pointmatchguide`；共享库位于 `install/lib`。
单配置生成器默认 Release；Debug 使用 `install/bin/debug` 与 `install/lib/debug`。
`DEP_ROOT` 可覆盖产物根目录。Qt Creator 请选择 Qt 6 Kit，并使用对应的构建目录。已有可执行文件不会因修改源码自动更新，需由开发者重新配置和构建。

### GitLab 自动构建与 Nextcloud 发布

根目录 `.gitlab-ci.yml` 在默认分支（当前 `main`）推送或正式版本标签（如 `v1.3.0`）推送后自动执行 Linux Release 构建、打包及 Nextcloud 上传。标签必须与 `src/CMakeLists.txt` 的版本完全一致，否则构建失败。

流水线沿用旧 Docker Runner 标签 `qt5-ubuntu20`，实际构建环境为 Qt `6.10.3` / GCC 10 / Ubuntu 20.04 镜像 `local/qt-builder:6.10.3-pointmatchguide-ubuntu20.04`；标签名称不表示使用 Qt 5。镜像基于现有 `local/qt-builder:5.15.2-6.10.3-ubuntu20.04`，其中 Qt 6 SDK 可在 glibc 2.31 上运行。`packaging/cisetup.sh` 检查完整 SDK，并补齐 ccache、回归和 Xvfb 启动验证工具。首次准备、更换 Runner 主机或升级此构建镜像时，在 Runner 的 Docker 主机执行：

```bash
docker build -f packaging/ciimage.dockerfile \
  -t local/qt-builder:6.10.3-pointmatchguide-ubuntu20.04 packaging
```

准备镜像需要访问 Ubuntu 软件源。已有其他完整 Qt 6 Runner 时可在 GitLab CI/CD Variables 覆盖 `BUILD_RUNNER_TAG`、`BUILD_IMAGE`、`QT_ROOT` 与 `QT_VERSION`；SDK 必须具备前置条件中的模块和工具，且 SDK 与程序均须满足 Ubuntu 20.04 x86_64 / glibc 2.31 基线。高版本 glibc 编译的 Qt 库不能通过仅打包 C++ 运行库兼容旧系统，须使用低基线 SDK 重新编译。

`packaging/cibuild.sh` 将 PowerCommFramework 检出到任务私有 `.build/ci-framework`，仅检出 Core 与 Foundation，并在 GitLab 支持时按需下载文件内容。`main` 推送时先拉取 `POWERCOMM_FRAMEWORK_MAIN_REF` 指向的框架 `main` 分支最新提交，再配置、编译和打包；构建日志记录实际检出的提交 SHA。正式版本标签仍使用 `POWERCOMM_FRAMEWORK_REF` 固定提交 `5245703eaf05ee72c8adc520247323c260e00636`，避免标签发布依赖随分支变动。该提交包含产品所需的日志批次订阅及存储状态接口、大型 SCD 解析内存优化、IEC 61850 异步更新的工作线程分派修复，以及后台历史事件源证据和非变位计数接口。构建中间文件与程序输出均在 `.build/ci-*`，不占用本机构建产物。仅显式构建 `pointmatchguide`；默认按 Runner 可用 CPU 数并行编译。安装 ccache 的构建镜像会通过 GitLab Cache 复用编译结果，缓存按 Qt 版本和 GCC 10 隔离；ccache 根据源码和编译器内容校验命中，不会复用已改变依赖的旧对象。首次构建仍需填充缓存。旧镜像缺少 ccache 时构建会继续执行并提示重建镜像。构建前自动执行 `linuxpackagingdependencies`、`linuxqmlpackaging`、`linuxreleasepipeline`、`linuxpackagingabi` 四项回归。打包时部署 C++ 运行库、Qt 实际依赖的 ICU 运行库及 Qt XCB 所需的 `libxcb*`、`libxkbcommon*` 依赖，最终依赖校验要求从包内解析，不能由构建机预装库掩盖缺失。全部 ELF 的 glibc 要求不得高于 2.31，C++ 符号版本均须由包内运行库提供。构建完成后使用 Xvfb 启动实际 `.run`，确认 QML 主窗口显示并正常关闭；任一步失败均阻止上传。

新增框架公共接口时，须先将实现、测试和契约推送到框架 `main`，再发布调用这些接口的产品代码。

GitLab 的 **Settings → CI/CD → Variables** 沿用原有配置：

| 变量 | 用途 |
| --- | --- |
| `GITLAB_DEPENDENCY_USER`、`GITLAB_DEPENDENCY_PASSWORD` | 成对配置，用于读取同 GitLab 的 PowerCommFramework；密码设置为 Masked，不能写入仓库 |
| `POWERCOMM_FRAMEWORK_MAIN_REF` | `main` 构建时拉取的 PowerCommFramework 分支，默认 `refs/heads/main` |
| `POWERCOMM_FRAMEWORK_REF` | 正式版本标签使用的固定 PowerCommFramework 提交 |
| `NEXTCLOUD_PASSWORD` | 原 Nextcloud 用户的应用密码，设置为 Masked |
| `NEXTCLOUD_USER`、`NEXTCLOUD_DAV_URL` | 已保留旧默认用户及“07 产品发布/对点/厂站侧”DAV 目录，可按实际环境覆盖 |
| `BUILD_JOBS` | 编译并行数，默认 `auto`（Runner 可用 CPU 数）；内存不足时可覆盖为较小正整数 |

未配置依赖账号时可使用 `CI_JOB_TOKEN`，需先在 PowerCommFramework 的 Job token permissions 中允许本项目读取。Protected 变量仅在受保护分支/标签可用；使用 `v1.3.0` 发布时须保证该标签能读取发布凭据。Nextcloud 目标目录需已存在。

成功产物仅为 `package/PointMatchGuide_1.3.0.run`，GitLab 保存 7 天。`packaging/cipublish.sh` 在上传前核对包名版本及非空产物，随后按旧规则直接上传到指定 DAV 目录；同版本再次推送会更新同名文件。上传成功后清理此前为该包上传的同名 `.run.sha256` 附件，工程人员只需下载 `.run`。上传或旧附件清理失败会使发布任务失败，构建产物仍可从 GitLab 下载；修复配置后重试发布任务即可。需要保留正式发布记录时，在发布提交上创建并推送与产品版本一致的标签：

```bash
git tag -a v1.3.0 -m "PointMatchGuide 1.3.0"
git push origin v1.3.0
```

标签记录源码版本，当前打包缓存检查不等于完整程序来源校验。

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

默认 Release 主程序位于 `install/bin/pointmatchguide`。

## 测试

### 按需验证

独立 Qt 6 测试入口为 `src/test/ui`，不构建或启动主程序；生产配置的 `BUILD_TESTING=ON` 加载同一清单。旧入口 `src/test/ui/qmlshell` 的缓存继续保留，新入口使用新的构建目录。Qt 私有开发组件须与运行库版本匹配。

```bash
cmake -S src/test/ui -B .build/qmltests \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<Qt6安装目录>
# 示例：仅构建并运行数据库契约与帮助正文用例
cmake --build .build/qmltests \
  --target pmg_qt6schemacontract_test pmg_documentationstate_test --parallel 4
ctest --test-dir .build/qmltests \
  -R '^(qt6schemacontract|documentationstate)$' --output-on-failure --no-tests=error
```

按改动替换目标及 CTest 名称，并从 `src/test/cmake/qmltests.cmake`、`qt6coretests.cmake` 和 `packagingtests.cmake` 核实；CTest 不会编译程序，未运行/跳过不算通过。QML 回归已设置 offscreen/software 环境。站内旧引擎流程回归分为 `qmlsimulation`、`qmlsimulationcontinuation`，异步持久化压力用例为 `qmlsimulationpersistence`，输入边界的全部 56 行按四种点类型分为 `qmlsimulationvalues1`～`qmlsimulationvalues4`；修改该流程时同时选择这七组，各组保留 120 秒超时及完整断言。当前主站基准自动流程由 `stationremoteauto`、`stationremoteautoworkflow`、`stationautopersistence`、`stationbackendlogworkflow`、`stationbackendlogparameters` 和 `stationremotecommunication` 分组覆盖，修改该流程时同时选择这六组，各组保留 60 秒超时及完整断言。目录、专项用例及共享夹具见[测试说明](src/test/README.md)，页面与业务契约见[开发文档](docs/development/README.md)。

主厂站、顺序转发和模拟主站的完整交互回归由 `qmlpointmatchmodes`、`qmlpointmatchmodesmapping`、`qmlpointmatchmodesworkbench`、`qmlpointmatchmodesworkflow` 和 `qmlpointmatchstarthints` 五组共同覆盖，需同时选择；前四组保留 120 秒超时和原有断言，启动提示专项组保留 60 秒超时。共享表格的行标记、隐藏列、横向滚动及复制行为由 `qmltablecopy` 覆盖。

真实网卡/系统校时、现场闭环、大文件及目标发行版验收仍须完成；网页原型和离屏测试不代替这些验收。

### 测试验收安全开关

日常构建默认 `POINTMATCH_ENABLE_TEST_SECURITY=OFF`：直接进入工程管理，隐藏账号菜单，
操作和报告导出免输密码，报告署名为“本地操作员”。报告封存和完整性校验保持启用。
Qt 6/QML 入口支持安全流程。需要登录、首次改密、角色权限及操作密码复核时，在 CMake 配置参数中添加
`-DPOINTMATCH_ENABLE_TEST_SECURITY=ON`；恢复日常模式设为 `OFF`，重新配置并编译。
Qt Creator 可在项目的 CMake 配置中设置同名选项。`BUILD_TESTING` 只控制自动化测试目标，
不会自动开启这些安全流程；已有账号、密码及配置库结构不受此开关影响。

QML 安全模式首次建立配置库时创建 `admin`，初始密码为 `admin123`，首次登录必须改为至少 10 位且同时含字母和数字的新密码。管理员可管理账号、查看安全审计；操作员可导入、校验、通信、对点和签署报告；只读用户只能查看。敏感操作弹窗复核当前账号密码，授权仅用于本次操作。退出账号前须关闭工程并结束相关任务；QML 使用自己的 `PointMatchGuideQml` 配置目录。

Qt 6 账号回归使用独立入口 `src/test/ui`，在单独测试目录配置 `-DPOINTMATCH_ENABLE_TEST_SECURITY=ON`，显式构建 `pmg_qmlaccount_test` 并运行 `ctest -R '^qmlaccount$' --output-on-failure`；另一个 `OFF` 目录验证本地模式及原工作流。无需构建或运行主程序。

### 共享工程测试数据

同级仓库 `../powercommtestdata` 统一保存本项目与其他 PowerComm 工程复用的 SCD、RCD、CIM/E、点表和历史事件等工程样本，可用于导入、校验、映射重建、跨文件关联和大文件人工验证。选择样本时以该仓库 `archive_manifest.csv` 中的稳定 ID 和 `CurrentPath` 为准，并核对 SHA-256；不要把共享工程文件复制到本仓库的 `testfile/` 或测试目录，也不要写死开发机绝对路径。

本仓库 `src/test/` 中的夹具继续服务独立构建及可重复的自动化测试，并保持最小、合成或脱敏。需要共享样本的本地或集成验证应显式准备同级仓库；新增、归类、改名及测试用途统一在 `powercommtestdata` 中维护，并遵循其 README 与 `SAMPLE_INDEX.md`。

共享规则与 Store 测试也接入 `src/test/ui` 的 Qt 6 独立入口。目标和 CTest 名称以 `src/test/cmake/qmltests.cmake`、`src/test/cmake/qt6coretests.cmake` 为准；`ctest` 不会编译测试程序。只构建并运行本次改动涉及的目标和用例，示例见 [测试目录说明](src/test/README.md)。

## 打包与运行

打包脚本面向默认 Qt 6.8+ / QML 的 Release 产物。先按上文配置生产构建目录；脚本从其 `CMakeCache.txt` 读取 Qt SDK、`DEP_ROOT` 和产品版本，校验产物位置，仅接受与 Qt 6 SDK 匹配的 Release 构建。默认输出位于仓库 `dist/`。

```bash
# Linux：复用 .build/linux-qt6-release，生成单文件 .run
bash packaging/package_linux.sh

# 指定构建目录，先构建主程序再打包
bash packaging/package_linux.sh --build --build-dir=.build/linux-qt6-release

# 输出目录包
bash packaging/package_linux.sh --dir
```

Linux 需要 Bash、Python 3、`ldd`、`readelf` 和同一 Qt SDK 的 `qmake` / `qmlimportscanner`。`--qt=<Qt安装根>` 可显式指定 SDK。脚本扫描 `src/ui/qml` 和共享 QML 控件的导入，复制外部 QML 模块及其运行资源，并递归收集主程序、QML 插件及平台、SVG、QSQLITE 等插件的动态依赖。默认输入法策略 `auto` 部署同一 SDK 中已有的 IBus / Compose 和 Fcitx / Fcitx5 插件，默认仍优先 IBus、其次 Compose；桌面设置的 `QT_IM_MODULE=fcitx` 可使用包内 Fcitx 插件。`--input-method=fcitx` 要求所选 SDK 已安装匹配的 Qt 6 插件，并将 Fcitx 设为默认。

Linux 包以 Ubuntu 20.04 x86_64 / glibc 2.31 为基线，随包提供 C++ 运行库及 Qt XCB 所需的 `libxcb*`、`libxkbcommon*` 库，包括 `libxcb-cursor.so.0` 及其传递依赖；Qt Core 使用的 PCRE2 16 位运行库及 Qt 实际依赖的 ICU 运行库（按 SONAME 收集 uc、i18n、data 等组件）也随包提供。目标机不必另装这些库。系统 glibc、X11 服务和图形驱动仍由目标机提供。打包时的 ABI 检查会拒绝超出基线的主程序或插件，不能用新系统编译产物替代低基线构建。流水线额外执行 `packaging/linuxsmoketest.sh <发布包.run>`，需要 Xvfb、X11 工具和 xdotool。

通过 `qt.conf` 定位包内 Qt 插件和 QML 模块，依赖缺失或 SDK 混用时停止打包，失败保留已有发布产物。Linux 目录包通过根目录 `run.sh` 启动，以定位包内共享库及输入法；`.run` 在临时目录解压后启动并清理。61850 内核要求可执行文件与 `etc/` 保持包内相对位置，且 `etc/` 可写。系统基础库和图形驱动由目标系统提供，发布包仍须在目标平台验收。

Linux 启动器覆盖开发环境中的 Qt 路径，继承的输入法未部署时回退到包内默认输入法。

中文输入还需要目标桌面运行对应的 IBus / Fcitx 服务并安装中文引擎，Compose 只提供组合键输入。Fcitx 桌面使用的发布包须包含与应用 Qt 6 SDK 匹配的 Fcitx 输入上下文插件；仅设置 `QT_IM_MODULE=fcitx` 或复制目标机 Qt 5 / 其他 Qt SDK 的插件不能补齐该依赖。

CI 镜像构建与所选 Qt 6 SDK 匹配的 Fcitx5 Qt 输入法插件，该插件兼容 Fcitx 4 / 5 桌面服务。旧镜像须重建后才能生成包含该插件的发布包；SDK 中 `share/licenses/fcitx5-qt/` 的上游许可、通知和原始源码归档随插件保留在包内同一路径。

打包脚本的可选构建步骤均显式指定 `--target pointmatchguide`。脚本回归使用模拟构建缓存、SDK 和依赖工具，不构建或启动主程序：

```bash
cmake -S src/test/packaging -B .build/packagingtests
ctest --test-dir .build/packagingtests -R '^(linuxpackagingdependencies|linuxqmlpackaging|linuxreleasepipeline|linuxpackagingabi)$' --output-on-failure --no-tests=error
```

运行注意事项：

- IEC 61850 MMS 默认端口为 102；Linux 绑定特权端口时需要提升权限。
- IEC 104 常用端口为 2404，应确保网卡、路由和防火墙允许测试通信。
- `config.db` 位于 Qt 用户应用配置目录；工程数据位于工程目录的 `project.db`。

## 目录与文档

| 路径 | 内容 |
| --- | --- |
| `src/` | QML 应用、功能模块、源码清单及镜像测试 |
| `database/` | 两份 SQL Schema 和字段语义 |
| `docs/user/` | 八篇内置帮助及 SVG 流向图 |
| `docs/development/` | 工作流、数据规则与通信运行契约 |
| `docs/reference/` | 外部标准和参考资料 |
| `packaging/` | 两平台发布脚本及部署资源 |
| `prototypes/` | 网页交互演示及共享资源同步 |
| `.build/`、`install/`、`dist/` | 构建、安装和发布产物，不维护源码 |

职责及依赖见[系统架构](ARCHITECTURE.md)，文档从[统一入口](docs/README.md)阅读。已实现需求并入现行契约，重复设计和历史验收记录不再单独维护。
