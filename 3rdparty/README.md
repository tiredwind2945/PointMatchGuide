# 3rdparty

本目录存放随工程携带的第三方源码（当前仅有 QXlsx）。

## QXlsx

- 位置：`QXlsx/`
- 用途：主站点表（Excel）解析与 Excel 报告导出
- 来源：QXlsx 1.5.1（QtXlsxWriter 的 MIT 协议分支，https://github.com/QtExcel/QXlsx）
- 集成方式：Windows 下无预编译库，由 `src/CMakeLists.txt` 通过 `add_subdirectory` 直接编译；
  Linux 部署机使用系统预编译库（`/home/epacs/epacs5000/sys/libQXlsx.so`），不走本目录。
