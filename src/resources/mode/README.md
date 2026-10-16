# 新建工程模式插画

`devices/` 中四张透明 PNG 由内置 imagegen 编辑原轮播图，改为银灰设备层，移除背景及原有文字连线。原始轮播 PNG 保留作素材来源；运行时 QRC 同名图片别名指向设备层。

通信图由 `ui/qml/pages/projectmodediagram.qml` 使用 Qt Quick 图元与原生文字绘制，布局位于 `projectmodediagrams.js`。图表直接消费应用主题，不依赖浏览器 CSS、固定深色底或 SVG 媒体查询；新建工程页与通信图弹窗不提供主题开关。

素材来自网页原型评审版，编辑提示词保存在 `prototypes/v1/assets/projectcreation/themeprompts.json`。四张图仅展示当前模式的主要数据流向，不以连通图标表示验收通过。站内图区分 104 回传与离线后台日志；主站模拟不预设后台接线；主厂站图仅表示厂站侧接收转发；顺序模式为人工逐点触发。

`icons/` 取自 Lucide 官方图标 workflow、radio-tower、network、list-ordered，采用固定低饱和描边；授权见同目录 lucidelicense.txt。
