# 测试目录

Qt 6.8+ 是唯一测试入口，测试源码按生产模块镜像组织：

- `logging/`：日志运行时。
- `platform/network/`：网络规则、受控事务、平台执行器及提权句柄交接。
- `pointmatch/`：模式规则、Store、报告与引擎。
- `projectdata/`：解析、导入、校验、匹配和映射重建。
- `simulation/`：共享 104 命令规则与 MMS Reference 索引。
- `store/`：持久化和临时数据库集成。
- `report/`：报告完整性、封存与审计契约。
- `ui/`：QML 页面、状态、Model 和跨模块工作流。
- `packaging/`：Linux 打包脚本与依赖闭包。

`cmake/qmltests.cmake` 注册 QML 回归并加载 `qt6coretests.cmake` 的共享业务回归；`packagingtests.cmake` 注册当前平台的打包回归。新增测试必须加入相应清单。
QML 回归共享 `pmg_qml_workflow` 编译对象及 QRC，各测试只编译自己的入口。安全开关开启和关闭使用独立构建目录，避免混用不同编译设置的工作流对象。
`qmlapplicationicon`（目标 `pmg_qmlapplicationicon_test`）直接运行生产应用入口，在主窗口加载后验证应用图标可按任务栏常用尺寸渲染，且主窗口继承有效图标。
`qt6coretests.cmake` 的规则目标通过 `pmg_add_qt6_rule_test` 以 Qt Core/Test 为基础依赖，并链接 `qml.cmake` 中所属模块的共享实现；`pointtype`、`mmsreferenceindex`、`projectmode`、`pointmatchselection`、`stationremotecheckpolicy`、`simu104commandpolicy` 和 `powerpointmatching` 无需构建通用业务支撑库。包含 Store、导入或协议交互的回归继续复用 `pmg_qt6core_test_support`。
`networkdhcpconfiguration`、`iec61850dualnetworkpolicy`、`iec61850networkvalidation` 和 `iec61850receiverconfig` 复用网络规则模块；网络规则额外链接 Qt Network，测试使用虚拟配置或注入的命令执行器，不修改实际网卡。`reportintegrity` 仅依赖 Qt Core/Test，以临时文件验证无覆盖发布、只读属性与失败撤回。

`linuxinterfacerebuild` 使用模拟 NetworkManager 验证空闲 61850 网卡启用和失败恢复；`linuxinterfacerebuild_kernel` 在隔离网络命名空间用两条虚拟直连链路验证两台接收方可访问同一个 IED TCP 地址，且非承载网卡不分配 IPv4。

`qmlnetwork` 覆盖站内模式未配置通道时默认启用 SNTP、保留已保存的开关、其他模式默认值不变，以及对时参数默认展开、手动收起和重载恢复；打开页面不写库、不启动服务。`channelconfigstoredualnetwork` 同时覆盖区分配置缺失、已保存及读取失败的结果。

涉及真实 104 报文的 QML 用例注入独立网卡快照和模拟网络助手，不修改系统网卡；客户端绑定本机现有的非回环 IPv4，并连接本地 TCP 测试服务。运行环境须允许读取网卡地址和创建本地套接字。

`qmlnetworkinput` 同时覆盖含多个 IED 时启停 SNTP 开关、删除首个/末个接收方不触发 IED 清单通知、保留已有 IED 控件及选择范围；SNTP 开关也不触发接收方清单通知。

`qmlnetworkdeviceinteraction` 复用 `pmg_qmlnetworkinput_test --device-interaction`，验证通信期间当前通道保持锁定、可用设备恢复后的当前选择，以及站内校核和主站模拟的 104 命令格式编辑、取消、保存与重开工程。

`qmlnetworkcardinteraction` 验证主厂站模式中从地址输入框点击共享或直连网卡时，下拉框首次就能打开；选中网卡保留设备卡实例，不重置主厂站点表，公共地址变化仍会更新点表。

`qmlnetworkdataflow` 复用 `pmg_qmlnetworkinput_test --dataflow`，独立验证四模式数据流向图的悬停延迟、移入保持、离开关闭、点击固定、键盘操作、窗口缩放及页面/模式切换收起；未知模式不提供入口，查看不修改通道配置或启动服务。此组与 `qmlnetworkinput` 分别执行，保留各自的超时约束。

`qmlsimulationupdates` 复用 `pmg_qmlnetworkinput_test`，专项验证连续实收保留监视单元格、动态角色及筛选结果正确，间隔选项使用独立通知；`qmltablecopy` 覆盖间隔缓存随元数据新增、改名、移除及空基准失效，值和状态更新不触发选项通知。`stationremoteauto` 比较增量投影与完整汇总的展示、统计和证据，覆盖冲突映射、未知/无效事件、终态及核对修订；`stationremoteautoworkflow` 验证执行期间结果与实收局部更新，普通状态、搜索和详情通知不重置自动表格。

IED 模型用例覆盖空清单、非法索引、未知名称、重复选择无通知、单行及批量选择角色更新和清空。交互回归覆盖单项勾选、筛选后勾选、全选/取消与恢复范围，不发送通信/导航通知或重置 IED/自动对点模型；既有单/双网搜索、保存子集和冻结期间只读查看用例继续验证。

目录整理前的独立 UI 构建缓存记录 `src/test/ui/qmlshell` 入口。保留这些产物，并为新入口配置新的构建目录；以下示例使用 `.build/qmltests`。

独立配置与按需验证：

版本比较专项使用目标 `pmg_qmlengineeringworkflow_test` 和 CTest 用例 `qmlfilecomparison`，覆盖无效请求撤销旧结果、RCD 遥测精度、台账刷新保留比较与完整导出，以及独立窗口最大化、还原和关闭生命周期。

```bash
cmake -S src/test/ui -B .build/qmltests \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/path/to/Qt/6.x/toolchain
cmake --build .build/qmltests \
  --target pmg_storeintegration_test pmg_mappingrebuild_test \
  --parallel 4
ctest --test-dir .build/qmltests \
  -R '^(storeintegration|mappingrebuild)$' --output-on-failure
```

四模式数据模拟工作台的跨主题与窄窗口布局由 `pmg_qmlworkbenchlayout_test` / `qmlsimulationlayout` 覆盖；`qmlpointmatchlayoutregression` 使用 `pmg_qmlpointmatchmodes_test` 的现有页面交互用例，站内自动流程使用 `pmg_stationremoteauto_test`，分为 `stationremoteauto`（执行、规则及子信号）、`stationremoteautoworkflow`（持久化和工作流）、`stationbackendlogworkflow`（日志和界面交互）、`stationbackendlogparameters`（日志参数输入校验）及 `stationremotecommunication`（通信边界），五组须同时运行，各自保留 60 秒超时及完整断言。新增用例须加入对应分组。该用例覆盖按输出 `0→1→0` 的全点初始化、基线/终态总召、正反极性及多通道合分、暂停/结束边界、分阶段持久化、后台日志有序配对和报告，以及子信号源顺序默认选择、无效首条不跳选、空闲切换持久化、任务目标冻结和主站输出判定；总召不能代替合分实收，复归通过不能覆盖动作失败。合并后的“自动校核”列覆盖阶段进度、全阶段通过及后台待核对、各阶段失败、超时、未知结果、未完成和详情证据保留。

`pmg_qmlpointmatchmodes_test` 的完整用例分为 `qmlpointmatchmodes`（生命周期及执行条件）、`qmlpointmatchmodesmapping`（映射、持久化和筛选）、`qmlpointmatchmodesworkbench`（表格交互）、`qmlpointmatchmodesworkflow`（工作台操作、通道及报告导航）和 `qmlpointmatchstarthints`（各模式所需协议、禁用按钮悬停及条件恢复），五组共同覆盖全部用例；前四组保留 120 秒超时，启动提示专项组保留 60 秒超时，全部保留完整断言；新增用例须加入对应分组。行标记回归覆盖配置阻断、目标未就绪及恢复、清空显示保留静态原因、修复子信号后恢复，以及模拟主站不要求映射。`qmltablecopy` 同时验证隐藏列和横向滚动后标记可见、失败结果独立显示、复制和改选能力保留。

`qmlsimulationlayout` 的长点表用例使用 81 行主站遥信，验证普通列和固定列上的上下滚轮、垂直滚动条拖动、固定列同步，以及清空显示和空筛选恢复后的滚动范围。

站内进度专项覆盖正常及超时合分结算、不可执行点不进入进度分母、暂停和新轮复位、提前结束不补足进度；状态栏交互验证进度不随表格筛选变化，位于通信状态与帮助入口之间，且默认及最小窗口下工具栏保持单行、控件不重叠。其他模式继续保留窄窗口换行。

`stationautopersistence` 使用独立目标 `pmg_stationautopersistence_test`，覆盖证据写入失败后先重试、延迟取消回执及点结果全部提交后才保存中断终态，并验证重试不重发、工程锁释放及 SQL 具体失败原因保留。修改站内自动流程时与上述五组共同运行；批量结果的冻结归属校验、原子回滚及 SQL 错误传递由 `backendverificationstore` 覆盖。

`stationremotecommunication` 复用同一测试目标，覆盖创建任务期间 104/61850/接收方及目标掉线、重连不自动派发、缺少通知时再次检查、显式重启、源时标偏早的明确诊断与原证据保留、无源时标回退、新鲜反馈后到、总召独立等待及缺失终态、非法总召等待参数。模拟 Transport 按真实通道状态拒绝断线总召。

`stationbackendlogworkflow` 复用 `pmg_stationremoteauto_test`，覆盖状态栏等待、导入、处理中、继续核对及报告导航，核对异常与全部通过的区别、清空显示不改变已保存结论，以及日志弹窗时间复制、文件信息和大小窗口布局。时间摘要覆盖空值、无效/倒置范围、同一时刻及无序/无时标日志；`backendverificationstore`、`qmlbackendverification` 与站内重新打开工程用例验证起止时间来自数据库、与提交回执一致，且不随日志/核对修订改变。

`stationbackendlogparameters` 复用同一测试目标，覆盖名称匹配阈值的空值、未完成小数、越界值、0/1 边界及有效小数。按钮禁用和就地提示须一致；重新核对处理器及文件选择确认均拒绝无效输入，不生成日志或核对修订；合法输入按原值保存。

`stationremoteauto` 的列模型专项与 `stationbackendlogworkflow` 的表格交互专项覆盖移除 104 IOA 列、执行时间展示，以及“最近执行时间”默认可见且不能通过列菜单或隐藏列配置隐藏；共享表格的其他列仍可正常切换和复制。

子信号回归固定首次加载时的通信引用注册集，在同一页面切换到 `general/stVal` 兼容子信号后验证合分执行、后台核对及冻结报告，避免测试通过重新登记目标掩盖缺陷。执行时间专项验证实际结束时刻、UTC/带偏移时区、延迟或重试保存后的表格与报告一致性，以及缺少、空值或无效结束时刻的记录兼容行为。

将示例目标和用例替换为本次改动涉及的注册项；CTest 不会编译程序。QML 测试已配置 offscreen/software 环境。独立测试入口不构建或启动主程序；生产构建中的 `BUILD_TESTING=ON` 也加载同一 Qt 6 清单。

`powerpointmatching` 使用产品 QRC 词典，锁定名称评分权重、同义词、末次语义词优先、UTF-16 编辑距离以及空值与长短字符串边界；优化匹配实现时不得改变这些既有评分。

`excelimportoffset` 使用仓库内 `projectdata/legacymasterpoints.xls` 最小 BIFF8 工作簿，覆盖三类点、IOA 和偏移入库；XLSX 工作簿在测试内生成，不依赖现场文件。该 BIFF8 样本来自 PowerCommCore 的合成回归工作簿，包含一条遥信、遥测、遥控；派生夹具补入 `配置!A1=遥控起始`、`B1=6001`，不含客户工程数据。

`qmlprojectmanagement` 的 `largeScdReadAndSelectedCreation` 使用合成 DOI/SDI/DAI 实例值验证后台读取与所选 IED 创建。设置 `PMG_SCD_REGRESSION_FILE` 为共享样本“镇边堡站大同_全设备.scd”的路径时，额外验证该站 176 个 IED、86524 个点的读取和单 IED 创建；未设置时只运行合成数据行，不复制现场文件到仓库。

`linuxinterfacerebuild_kernel` 在独立网络命名空间的临时网卡上回读 IPv4 前缀，覆盖共卡 A/B 使用不同掩码、IED 附加地址使用 /32，以及应用失败回滚。`linuxreceivernetwork_smoke` 和 `linuxreceiverexistingaddress` 在隔离的网络及挂载命名空间中验证临时资源迁移、恢复和已有地址保留。这三组内核测试需显式启用，跳过的用例不计为通过。现场网卡、实际系统授权及远端设备仍需现场验收。

打包脚本也可以独立配置，不构建业务程序：

```bash
cmake -S src/test/packaging -B .build/packagingtests
ctest --test-dir .build/packagingtests \
  -R '^(linuxpackagingdependencies|linuxqmlpackaging)$' --output-on-failure
```


`scdvalidator` 仅链接 SCD 校验及引用规则，直接构造解析门面公开的值类型，不构建解析器或业务支撑库。`sequenceforwardingmapping` 验证快照索引的匹配优先级、前缀最小 ID、状态叶子兼容、未命中、快照替换及合成子信号映射。

`qt6schemacontract` 对照权威 SQL 与运行时建表结果，同时验证重复建表保留数据、缺字段表拒绝且不改动、外键设置保留、只读与未打开数据库错误。
