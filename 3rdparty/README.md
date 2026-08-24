# 3rdparty

本目录只存放 PointMatchGuide 直接构建和分发的第三方源码。
通信协议栈和 IEC 61850 仿真内核已迁移至同级 `PowerCommCore`
仓库，不再在此保留副本。

## QXlsx

- 位置：`QXlsx/`
- 用途：主站点表（Excel）解析与 Excel 报告导出
- 来源：QXlsx 1.5.1（QtXlsxWriter 的 MIT 协议分支，https://github.com/QtExcel/QXlsx）
- 集成方式：Windows 和 Linux 统一由 `src/CMakeLists.txt` 通过 `add_subdirectory`
  编译本仓库中的 QXlsx 源码；可使用 `QXLSX_SOURCE_DIR` 指定其他源码目录，不依赖系统预编译库。
