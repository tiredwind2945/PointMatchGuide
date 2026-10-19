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
- `packaging/`：Linux/Windows 打包脚本与依赖闭包。

`cmake/qmltests.cmake` 注册 QML 回归并加载 `qt6coretests.cmake` 的共享业务回归；`packagingtests.cmake` 注册当前平台的打包回归。新增测试必须加入相应清单。
QML 回归共享 `pmg_qml_workflow` 编译对象及 QRC，各测试只编译自己的入口。安全开关开启和关闭使用独立构建目录，避免混用不同编译设置的工作流对象。
`qt6coretests.cmake` 的规则目标通过 `pmg_add_qt6_rule_test` 以 Qt Core/Test 为基础依赖，并链接 `qml.cmake` 中所属模块的共享实现；`pointtype`、`mmsreferenceindex`、`projectmode`、`pointmatchselection`、`stationremotecheckpolicy`、`simu104commandpolicy` 和 `powerpointmatching` 无需构建通用业务支撑库。包含 Store、导入或协议交互的回归继续复用 `pmg_qt6core_test_support`。
`networkdhcpconfiguration`、`iec61850dualnetworkpolicy`、`iec61850networkvalidation` 和 `iec61850receiverconfig` 复用网络规则模块；网络规则额外链接 Qt Network，测试使用虚拟配置或注入的命令执行器，不修改实际网卡。`reportintegrity` 仅依赖 Qt Core/Test，以临时文件验证无覆盖发布、只读属性与失败撤回。

目录整理前的独立 UI 构建缓存记录 `src/test/ui/qmlshell` 入口。保留这些产物，并为新入口配置新的构建目录；以下示例使用 `.build/qmltests`。

独立配置与按需验证：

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

四模式数据模拟工作台的跨主题与窄窗口布局由 `pmg_qmlworkbenchlayout_test` / `qmlsimulationlayout` 覆盖；`qmlpointmatchlayoutregression` 使用 `pmg_qmlpointmatchmodes_test` 的现有页面交互用例，站内自动流程继续运行 `pmg_stationremoteauto_test` / `stationremoteauto`。 该用例覆盖按输出 `0→1→0` 的全点初始化、基线/终态总召、正反极性及多通道合分、暂停/结束边界、分阶段持久化、后台日志有序配对和报告；总召不能代替合分实收，复归通过不能覆盖动作失败。

将示例目标和用例替换为本次改动涉及的注册项；CTest 不会编译程序。QML 测试已配置 offscreen/software 环境。独立测试入口不构建或启动主程序；生产构建中的 `BUILD_TESTING=ON` 也加载同一 Qt 6 清单。

`powerpointmatching` 使用产品 QRC 词典，锁定名称评分权重、同义词、末次语义词优先、UTF-16 编辑距离以及空值与长短字符串边界；优化匹配实现时不得改变这些既有评分。

`excelimportoffset` 使用仓库内 `projectdata/legacymasterpoints.xls` 最小 BIFF8 工作簿，覆盖三类点、IOA 和偏移入库；XLSX 工作簿在测试内生成，不依赖现场文件。该 BIFF8 样本来自 PowerCommCore 的合成回归工作簿，包含一条遥信、遥测、遥控；派生夹具补入 `配置!A1=遥控起始`、`B1=6001`，不含客户工程数据。

`qmlprojectmanagement` 的 `largeScdReadAndSelectedCreation` 使用合成 DOI/SDI/DAI 实例值验证后台读取与所选 IED 创建。设置 `PMG_SCD_REGRESSION_FILE` 为共享样本“镇边堡站大同_全设备.scd”的路径时，额外验证该站 176 个 IED、86524 个点的读取和单 IED 创建；未设置时只运行合成数据行，不复制现场文件到仓库。

`linuxreceivernetwork_smoke` 是显式启用的系统网络诊断，可能修改测试网卡；普通回归不运行它，不能将跳过视为通过。Windows 原生系统网络、权限和部署仍须在对应环境验收。

打包脚本也可以独立配置，不构建业务程序：

```bash
cmake -S src/test/packaging -B .build/packagingtests
ctest --test-dir .build/packagingtests \
  -R '^(linuxpackagingdependencies|linuxqmlpackaging)$' --output-on-failure
```

Windows 用例名为 `windowspackagingdependencies`、`windowsqmlpackaging`，使用 Windows PowerShell 运行；在其他平台用 PowerShell 执行脚本只能验证模拟部署契约，不能替代原生发布验收。

`scdvalidator` 仅链接 SCD 校验及引用规则，直接构造解析门面公开的值类型，不构建解析器或业务支撑库。`sequenceforwardingmapping` 验证快照索引的匹配优先级、前缀最小 ID、状态叶子兼容、未命中、快照替换及合成子信号映射。

`qt6schemacontract` 对照权威 SQL 与运行时建表结果，同时验证重复建表保留数据、缺字段表拒绝且不改动、外键设置保留、只读与未打开数据库错误。
