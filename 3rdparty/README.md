# 第三方依赖与许可

通信协议栈、工程数据解析器及 QXlsx/libxls 源码由同级 PowerCommCore 统一维护，本仓库不保存重复实现。
产品通过 `src/cmake/qmldatadependencies.cmake` 接入 PowerCommCore，Excel 报表复用其 `QXlsx::QXlsx` target。
默认使用 PowerCommCore 自带的 QXlsx，也可通过 `POWERCOMM_QXLSX_SOURCE_DIR` 指定完整源码目录。

## QXlsx

- 用途：XLSX 主站点表解析与 Excel 报告导出。
- 来源：PowerCommCore 的 `3rdparty/QXlsx`，QXlsx 1.5.1。
- 许可：MIT，随发布包附带 `licenses/qxlsx.txt`。
- 集成：仅使用产品所选的 Qt 6 SDK，QXlsx 需要对应的 GuiPrivate 开发组件。

## GCC 运行库（Linux）

- 用途：随 Linux 包提供 `libstdc++.so.6` 和 `libgcc_s.so.1`，避免依赖目标机的 C++ 运行库版本。
- 来源：Ubuntu 20.04 构建镜像中的 GCC 10 运行库。
- 许可：GPLv3 及 GCC Runtime Library Exception；随包附带 `licenses/gccruntime.txt` 中的版权和例外声明，以及 `licenses/gpl3.txt`。

`licenses/` 只保留当前发布所用的许可文本；通信内核及其他依赖的来源、集成和许可由 PowerCommCore 统一管理。
