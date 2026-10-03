# 测试目录

Qt 6.8+ 是唯一测试入口，测试源码按生产模块镜像组织：

- `logging/`：日志运行时。
- `platform/network/`：网络规则、受控事务、平台执行器及提权句柄交接。
- `pointmatch/`：模式规则、Store、报告与引擎。
- `projectdata/`：解析、导入、校验、匹配和映射重建。
- `simulation/`：共享 104 命令规则。
- `store/`：持久化和临时数据库集成。
- `report/`：报告完整性、封存与审计契约。
- `ui/qmlshell/`：QML 页面、状态、Model 和跨模块工作流。
- `packaging/`：Linux/Windows 打包脚本与依赖闭包。

`cmake/qmltests.cmake` 注册 QML 回归并加载 `qt6coretests.cmake` 的共享业务回归；`packagingtests.cmake` 注册当前平台的打包回归。旧 Qt 5 入口、Widgets UI 和独立工具测试已移除。新增测试必须加入相应清单。

独立配置与按需验证：

```bash
cmake -S src/test/ui/qmlshell -B .build/qmlshelltests \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/path/to/Qt/6.x/toolchain
cmake --build .build/qmlshelltests \
  --target pmg_storeintegration_test pmg_mappingrebuild_test \
  --parallel 4
ctest --test-dir .build/qmlshelltests \
  -R '^(storeintegration|mappingrebuild)$' --output-on-failure
```

将示例目标和用例替换为本次改动涉及的注册项；CTest 不会编译程序。QML 测试已配置 offscreen/software 环境。独立测试入口不构建或启动主程序；生产构建中的 `BUILD_TESTING=ON` 也加载同一 Qt 6 清单。

`excelimportoffset` 使用仓库内 `projectdata/legacymasterpoints.xls` 最小 BIFF8 工作簿，覆盖三类点、IOA 和偏移入库；XLSX 工作簿在测试内生成，不依赖现场文件。该 BIFF8 样本来自 PowerCommCore 的合成回归工作簿，包含一条遥信、遥测、遥控；派生夹具补入 `配置!A1=遥控起始`、`B1=6001`，不含客户工程数据。

`linuxreceivernetwork_smoke` 是显式启用的系统网络诊断，可能修改测试网卡；普通回归不运行它，不能将跳过视为通过。Windows 原生系统网络、权限和部署仍须在对应环境验收。

打包脚本也可以独立配置，不构建业务程序：

```bash
cmake -S src/test/packaging -B .build/packagingtests
ctest --test-dir .build/packagingtests \
  -R '^(linuxpackagingdependencies|linuxqmlpackaging)$' --output-on-failure
```

Windows 用例名为 `windowspackagingdependencies`、`windowsqmlpackaging`，使用 Windows PowerShell 运行；在其他平台用 PowerShell 执行脚本只能验证模拟部署契约，不能替代原生发布验收。
