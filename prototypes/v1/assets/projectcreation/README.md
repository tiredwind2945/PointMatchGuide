# 新建工程图标与通信示意

图标取自 Lucide 官方仓库，沿用现有原型的线性图标语言。来源为 `https://github.com/lucide-icons/lucide/tree/main/icons`，获取日期 2026-10-16；对应原名为 workflow、radio-tower、network、list-ordered。授权见 lucidelicense.txt。

`diagrams/` 下的四张 SVG 是当前主题适配版，使用透明银灰设备素材与矢量文字、连线。标准和浅色使用深色文字与低饱和蓝线，深色使用浅色文字与灰蓝连线；背景透明，由原型主题提供底色。SVG 内嵌设备 PNG，可独立打开，并通过 `prefers-color-scheme` 适应明暗配色。原型通过 `color-scheme` 传递当前主题，沿用其他原型的 `pmg-prototype-theme` 浏览器保存键；本页与图表弹窗不提供主题切换控件。

- [站内远动校核](diagrams/stationremotecheck.svg)
- [主站模拟预验收](diagrams/masterstationsimulation.svg)
- [主厂站自动对点](diagrams/masterstationpointmatch.svg)
- [顺序转发模式](diagrams/sequenceforwarding.svg)

设备层由内置 imagegen 工具基于上一轮图片编辑，去掉深蓝背景、网格、文字与连线，并改为银灰材质；透明 PNG 保存在 `devices/`，完整编辑提示词见 [themeprompts.json](themeprompts.json)。日期为 2026-10-16。运行 `python3 prototypes/buildmodediagrams.py` 可重建四张 SVG；该脚本只嵌入素材并生成矢量标注，不修改 PNG 像素。原深色稿 `diagrams/*.png` 和 `prompts.json` 留作上轮评审记录。Qt 运行时使用 `src/resources/mode/devices/` 中的透明素材副本，并由 `projectmodediagram.qml` 和 `projectmodediagrams.js` 原生呈现文字、连线和主题配色。

业务依据为 `ARCHITECTURE.md` 的工作模式、`ProjectMode::uiPolicy()` 以及四份现行模式使用指南。图中箭头表示主要数据流向；主站模拟图仅展示上行，后台接线按现场配置；主厂站图仅展示本工具接收与转发范围，不代表完整主站验收闭环。顺序图明确为人工逐点操作。
