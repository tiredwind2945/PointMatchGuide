# PointMatchGuide（点位匹配向导）

简洁说明：
- 一个基于 Qt 的桌面工具，用于将 IEC 61850 SCD、CIME、RCD 和 Excel 等文件中的点位信息进行解析与匹配，辅助完成电力系统设备/点位迁移或映射工作。

主要特性：
- 支持解析：SCD（IEC 61850）、CIME、RCD、XLSX（含中文路径与名称）。
- 图形化向导：逐步完成导入、匹配、校验与导出流程。
- IEC 60870-5-104（IEC104）模块：提供基础的连接/服务实现（用于测试或集成）。
- 可扩展：解析模块与 UI 模块分离，便于添加新的解析器或导出格式。
- 资源管理：使用 Qt 资源文件（.qrc）统一管理图标与样式表。

运行环境（推荐）：
- 操作系统：Linux（已在内核 5.4.x 上验证）
- 编译器：GCC 或 Clang，支持 C++17
- Qt：5.15
- CMake：>= 3.10
- Shell：bash

目录概览：
- 根：CMakeLists.txt、main.cpp、pointmatchguide.qrc、README.md
- UI：mainwindow.{h,cpp,ui}、page_61850.{h,cpp,ui}、page_importscd.{h,cpp}
- include/：公共头文件（constexpr_string.h、helper.h、network_helper.h、pointnamematcher.h）
- parser/：解析器实现（cimeparser.{h,cpp}、rcdparser.{h,cpp}、scdparser.{h,cpp}、scdworker.h、xlsxparser.{h,cpp}）
- iec104/：iec104connection.{h,cpp}、iec104server.{h,cpp}、iec104defs.h
- delegate/：flowalarmdelegate.h
- custom_widgets/：stepbar.{h,cpp}
- resources/：图标、qss 样式与 SVG/PNG 资源
- testfile/：示例文件集（含中文路径示例）

快速构建与运行：
1. 安装依赖（示例）：
   - sudo apt install build-essential cmake qtbase5-dev libqt5svg5-dev
2. 在项目根目录执行：
   - mkdir -p build && cd build
   - cmake -DCMAKE_BUILD_TYPE=Release ..
   - make -j$(nproc)
3. 运行：
   - ./build/bin/pointmatchguide
   或（项目中已有预置运行程序）
   - /usr/wiscom/tools/naritool/dep/bin/pointmatchguide

使用提示：
- 导入页面支持拖放文件或者通过“导入”按钮选择 SCD/CIME/RCD/XLSX。
- 使用“测试文件”目录中的样例验证解析与 UI 显示。
- 调试时可以在 VSCode 使用 CMake + Debug 配置（.vscode/ 中已含示例任务/启动配置）。

开发说明：
- 代码风格：C++17，Qt 信号/槽用于模块间通信。
- 扩展解析器：在 parser/ 下新增解析器类，并在 UI 导入流程中注册新的解析器。
- 资源更新：修改 resources/ 中文件后，运行 rcc 重新生成 qrc（CMake 已处理资源自动化）。

测试：
- 使用 testfile/ 中样例进行手工测试。
- 可在解析模块单元测试中加入更多自动化用例（建议使用 GoogleTest 或 QtTest）。

常见问题：
- 若解析中文路径的文件失败，确认文件编码与 Qt 的 QFile 支持（项目中已处理常见中文路径问题）。
- 若 Qt 库版本不匹配，请安装或指向 Qt5.15 开发包。