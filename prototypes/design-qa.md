# 共享通信监视原型检查

日期：2026-10-03。范围：现有 v1 网页原型增加工程级底部通信监视面板，不修改 Qt 生产代码。

## 视觉依据与证据

- source visual truth path: `/home/epacs/.codex/visualizations/2026/10/03/01a10080-ce94-7d51-bbc7-f09cdada0c1a/communication-before.jpg`
- implementation screenshot path: `/home/epacs/.codex/visualizations/2026/10/03/01a10080-ce94-7d51-bbc7-f09cdada0c1a/communication-preview.jpg`
- full-view comparison evidence: `/home/epacs/.codex/visualizations/2026/10/03/01a10080-ce94-7d51-bbc7-f09cdada0c1a/communication-comparison.jpg`
- focused region comparison evidence: `/home/epacs/.codex/visualizations/2026/10/03/01a10080-ce94-7d51-bbc7-f09cdada0c1a/communication-header-comparison.jpg`
- 窄屏深色证据：`/home/epacs/.codex/visualizations/2026/10/03/01a10080-ce94-7d51-bbc7-f09cdada0c1a/communication-narrow-dark.jpg`
- viewport：比较采用 1265×713 CSS px；源截图 1265×712，修改后截图 1265×713，均按 1× 像素保留、不缩放；拼图仅为源图底部补齐 1 像素。最终默认视口截图 1256×1014，另检查 740×900 的窄屏。
- state：数据模拟页 / 站内远动校核 / 无真实连接；源为原工作台，修改后展开共享面板。最终画面选中总召确认事件，显示关联报文入口。

## 发现与修正历史

1. P2：初版面板在矮屏占 43vh，首屏看不到点表数据。将矮屏面板调整为 35vh（最低 230px），压紧展开状态下的顶部间距；保留主区独立滚动。修正后的 `communication-after-compact.jpg` 可见点表与事件列表，完整对照图已复查。
2. P2：矮屏媒体规则覆盖放大高度。提高放大状态选择器优先级；在 1265×713 下操作“放大”后 DOM 实测高度为 463px，随后可还原。
3. P2：关联报文操作位于较长详情的底部。移到事件说明下方；最终默认视口截图可直接看到“查看关联报文”。
4. 交互检查：新增记录原先固定首个协议，可能被当前筛选隐藏；调整为优先当前协议、通道、级别，搜索不匹配时说明记录被过滤。连接事件改为冻结原型当前端点和所选 IED；被拒绝且没有状态变化的连接点击不添加记录。

## 必检视觉项目

- 字体与排版：保留原型 Segoe UI / Microsoft YaHei 字体链、字号层次；诊断表为 12px，时间使用等宽数字，长摘要截断后可在详情读取全文。
- 间距与布局：顶部仍为五步流程和工程栏，面板在主区外独占一行；主区、记录表与详情可分别滚动，收起与放大不覆盖主操作区。矮屏压紧间距是本次明确设计变化。
- 颜色与变量：沿用蓝灰主题及原有文本、边框、背景变量；警告使用琥珀色，深色主题有对应背景和文本色。
- 图片与资源：保留原品牌图片和日志图标资源，没有替换为手绘图形或新增占位图片。
- 内容：正式模式限定四种；站内为 104+MMS、主站为 104、主厂站及顺序转发为 MMS。所有样例标为演示回放；MMS 无原始报文时明确显示空态，协议确认不等同验收通过。

## 已验证交互

- 四模式切换、四路 104 通道筛选、协议与级别筛选、搜索空态。
- 总召事件定位两条关联 TX/RX APDU，显示原始字节和字段；返回事件页。
- 暂停后新增记录仅增加待刷新数，恢复后显示。
- 暂停后清空移除待刷新记录，恢复不回灌；其他模式数据独立保留。
- 通道建立与数据模拟页面切换时，共享面板保持可用。
- 收起、展开、放大和还原；窄屏和深色主题。
- 新增 MMS 样例遵循协议筛选，详情使用当前配置端点。
- 浏览器错误/警告日志检查为空；`node --check prototypes/v1/communication.js` 与 `git diff --check` 通过。

## 剩余范围

原型使用固定的回放记录和浏览器内新增样例，没有真实协议、数据库、日志持久化、抓包或生产 Qt 集成。未执行生产 CMake/CTest；这些原型验证不代表通信实现验收。窄屏下列表与详情采用上下排列，需要滚动阅读。

当前无未处理的 P0/P1/P2 视觉问题。

final result: passed
