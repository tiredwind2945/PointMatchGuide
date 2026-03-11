## 运行环境

- **OS**：Linux `5.4.18-154-generic`
- **Shell**：`bash`
- **工作区路径**：`/usr/wiscom/tools/naritool/src/pointmatchguide`
- **Git 仓库**：是（`main` 跟踪 `origin/main`）
- **日期**：`Wednesday Mar 11, 2026`
- **当前运行程序**：`/usr/wiscom/tools/naritool/dep/bin/pointmatchguide`

## 目录结构

- **根目录关键文件**
  - `CMakeLists.txt`：CMake 构建入口
  - `main.cpp`：程序入口
  - `mainwindow.{h,cpp,ui}`：主窗口与 UI
  - `page_61850.{h,cpp,ui}`：61850 页面与 UI
  - `page_importscd.{h,cpp}`：导入 SCD 页面逻辑
  - `pointmatchguide.qrc`：Qt 资源索引（QRC）
  - `README.md`：项目说明
  - `.gitignore`：Git 忽略规则
  - `.vscode/{settings.json,tasks.json}`：VSCode/Cursor 配置与任务

- **模块目录**
  - `include/`
    - `constexpr_string.h`
    - `helper.h`
    - `network_helper.h`
    - `pointnamematcher.h`
  - `parser/`：各类文件解析
    - `cimeparser.{h,cpp}`
    - `rcdparser.{h,cpp}`
    - `scdparser.{h,cpp}`、`scdworker.h`
    - `xlsxparser.{h,cpp}`
  - `iec104/`：IEC 60870-5-104 相关
    - `iec104connection.{h,cpp}`
    - `iec104server.{h,cpp}`
    - `iec104defs.h`
  - `delegate/`
    - `flowalarmdelegate.h`
  - `custom_widgets/`
    - `stepbar.{h,cpp}`
  - `resources/`：图标与样式资源
    - `appicon.svg`
    - `qss/qss.qss`
    - `qss/arrow/`、`qss/select/`、`qss/tree/`：SVG/PNG 资源
    - `stategrid_h1_{green,white}.svg`
  - `testfile/`：测试样例数据（`.CIME`、`.scd`、`.rcd`、`.xlsx`，含中文路径样例）
