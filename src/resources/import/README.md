# 导入页图标

本目录是主程序与网页原型导入图标的唯一维护源；原型运行 `python3 prototypes/syncassets.py` 生成副本，不维护第二份源码。

- `document.svg`、`location.svg`：Microsoft Fluent System Icons，MIT，来源 https://github.com/microsoft/fluentui-system-icons 。分别为 Document Text 48 Color、Location 24 Filled。
- `eye.svg`、`upload.svg`、`info.svg`、`chartcolumn.svg`：Lucide，ISC / MIT，来源 https://github.com/lucide-icons/lucide/tree/main/icons 。
- 取得日期：2026-08-31。源图形保持不变；Qt 渲染时只替换主题颜色，提供禁用态及高 DPI 尺寸。
- 完整授权见同目录 `fluentlicense.txt`、`lucidelicense.txt`，随 QRC 一起发布。

- QML 使用的 `documentrcd.svg`、`documentcime.svg` 是 `document.svg` 的原型配色变体（分别对应网页的 319° / 1.6 饱和度、39° 色相变换）；`locationgold.svg` 仅将 `location.svg` 的填充改为 `#f5a623`。`chartcolumnmuted.svg` 将 `chartcolumn.svg` 的描边固化为 `#96a3bb`，适应原型空状态及深色背景。路径几何与授权保持不变。

- 工程管理复用四类导入图标及类型角标；`folder.svg` 使用 Fluent Folder 24 Filled（仅填充替换为蓝色），`folderopen.svg`、`plus.svg` 使用 Lucide，授权同上，取得于 2026-09-30。
