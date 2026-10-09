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

## XCB 与 xkbcommon 运行库（Linux）

- 用途：随 Linux 包提供 Qt XCB 平台插件实际依赖的 `libxcb*.so*` 和 `libxkbcommon*.so*`，用于 X11/XWayland 窗口、光标及键盘处理，包含 Ubuntu 20.04 桌面默认未安装的 `libxcb-cursor.so.0`。
- 来源：Ubuntu 20.04 构建镜像中的 libxcb、xcb-util 系列及 libxkbcommon；`licenses/xcbruntime.txt` 标明各组件包版本和 `/usr/share/doc/<包名>/copyright` 原始路径。
- 许可：运行库上游采用 MIT/X11 族许可，包含 X Consortium、SGI 和 DEC 版权声明；随包附带 `licenses/xcbruntime.txt` 中的完整原文，保留其中 Debian 打包文件的许可说明。

## PCRE2 16 位运行库（Linux）

- 用途：随 Linux 包提供 `libpcre2-16.so.*`，满足所选 Qt 6 Core 的 16 位正则表达式运行依赖。
- 来源：Ubuntu 20.04 构建镜像的 `libpcre2-16-0` 包，版本 `10.34-7ubuntu0.1`；原版权文件为 `/usr/share/doc/libpcre2-16-0/copyright`。
- 许可：BSD 三条款；随包附带 `licenses/pcre2runtime.txt` 中的完整版权和许可原文，包含基本库及即时编译器声明。

`licenses/` 只保留当前发布所用的许可文本；通信内核及其他依赖的来源、集成和许可由 PowerCommCore 统一管理。
