# 原型资源

导入图标的唯一维护源是项目的 `src/resources/import/`。在项目根目录运行 `python3 prototypes/syncassets.py`，生成本目录 `generated/import/` 下的图标和授权文本；生成目录不入库，不手工编辑。原型引用生成副本，因此通过本地文件或 `--directory prototypes` 服务器均可访问。

- `document.svg`、`location.svg`：Microsoft Fluent System Icons，MIT，来源 https://github.com/microsoft/fluentui-system-icons 。分别为 Document Text 48 Color、Location 24 Filled。
- `eye.svg`、`upload.svg`、`info.svg`、`chartcolumn.svg`：Lucide，ISC / MIT，来源 https://github.com/lucide-icons/lucide/tree/main/icons 。
- 取得日期：2026-08-31。源图形保持不变；Qt 渲染时只替换主题颜色，提供禁用态及高 DPI 尺寸。
- 完整授权见源目录及生成目录的 `fluentlicense.txt`、`lucidelicense.txt`；主程序源资源随 QRC 发布，原型使用同步副本。
