# 数据模拟工作台布局评审检查

日期：2026-10-11。范围：当前主厂站自动对点网页原型校准，以及参考它的顺序手动转发方案；未修改生产 QML、通信或数据库。

## 依据与证据

- 布局与统计契约：`src/ui/qml/pages/masterstationpointmatchpage.qml`、`src/ui/qml/states/masterstationpointmatchstate.cpp`；顺序业务范围：`ARCHITECTURE.md` 第 8.6 节及 `sequencemanualpage.qml`。
- source visual truth path：`/home/epacs/.codex/visualizations/2026/10/11/01a12b38-1e06-7850-90f0-62aba2687d8e/sequence-review/master_station_point_match.actions.wide.png`。
- 使用晚于当前 QML 源文件的现有测试二进制捕获实际控件，运行 `masterActionLayoutAndSavedReport`、`masterStatisticsAndConnectionBadge`、`masterTableFollowsRowsWithinViewport`。三项实际执行通过，0 失败、0 跳过。隔离测试环境报告了系统网络探测受限和最近工程登记只读警告，未影响页面截图与断言。
- implementation screenshot path：同目录 `master-after.jpg`、`master-final.jpg`、`sequence-final.jpg`、`master-many-narrow.jpg`、`sequence-narrow.jpg`。
- full-view comparison evidence：同目录 `master-full-comparison.jpg`。focused region comparison evidence：`master-detail-comparison.jpg`。两种工作台的信息结构对照：`workbench-comparison.jpg`。
- 宽屏实页为 1920 × 1100 px，去掉 45 px 原生标题栏后为 1920 × 1055 px；浏览器同为 1920 × 1055 CSS/截图 px，DPR=1，无缩放。窄窗口实页 820 × 600 px，对应浏览器 820 × 555 px。常用桌面另验证 1280 × 720 px。
- 主厂站校准状态：浅色、遥信、最小测试点表、未开始、Reference 默认隐藏。测试注入的协议门面使实页未连接徽标下仍可开始；原型要求演示通道就绪才启用开始，属于测试夹具差异。Qt 标题栏、既有网页导航外壳与真实通信不作一比一承诺。

## 对照结果

- 字体：工作台采用 Noto Sans CJK SC / Microsoft YaHei，正文与表格 14 px；说明和连接徽标 12–13 px。核对字号、换行、截断和正常/禁用状态。
- 间距：保持 24 px 页边距、20 px 顶部留白、40 px 操作控件、42 px 表头、44 px 数据行；主厂站窄窗口沿用统计与动作分行，顺序统计与开始、结束按钮同排，表格在可用高度内滚动。
- 颜色：浅色背景 `#f1f5f9`、白色表面、`#0f172a` 正文和 `#1677ff` 操作色；连接及执行成功、等待、失败采用不同语义色。
- 资源：沿用已有品牌与工具栏资源。用户要求保留旧原型 ▷ / Ⅱ / □ 操作图标，这是相对当前 QML 纯文字按钮的明确接受差异。
- 文案：主厂站采用“已收到点数 / 点值接收次数”，不再显示范围、测试值、间隔、选点和逐列过滤。顺序突出“下次发送值 / 本地模型状态 / 发送值”，仅显示 61850。工程名称、模式下拉、原型标识和工作台高级调试标题行均不显示。
- 已查看实际控件与浏览器的完整并排图及工具栏/表头放大对照。顺序保留自身手动批次动作、遥测偏移与列菜单，表格列顺序是本次待评审方案。

## 修正与复查

- [P2，已修复] 隐藏工程条后仍保留四行网格，使底栏提前到内容后方：改为三行外壳，复查底栏固定在窗口底部，通道页启动栏也完整可见。
- [P2，已修复] 主厂站表格无效字体简写回落为 13 px：拆分字体属性并实际读取 14 px。
- [P2，已修复] 保留图标后窄窗口动作超出内容左边界：缩小动作按钮横向内边距，复查最左动作位于 x=36.56，大于 24 px 页边界。
- [P2，已修复] 多行主厂站表格未扣除 main 底部内边距，产生第二层滚动：按 main 实际边界计算余量；1280 × 720 与 820 × 555 的 main 滚动高均等于客户高。
- [P2，已修复] 顺序双层底栏：合并反馈、连接、帮助及报告到唯一 42 px 全局底栏，并根据实际可用高度布置表格。
- [P2，已修复] 顺序报告沿用远动机标签，且顶部报告导航可绕过结束条件：使用对应模式的通信目标，活动批次拦截报告导航。实际确认报告显示“IEC 61850 模拟服务”。
- 修正后重新捕获宽/窄窗口并查看对照，无待处理 P0/P1/P2。浏览器日志无错误；JavaScript 语法与 `git diff --check` 通过。

## 浏览器交互验证

- 主厂站：开始、暂停、暂停期间继续记收、继续、停止；运行中报告不可用，停止后可用；搜索空结果、列显隐、默认隐藏 Reference。
- 顺序：开始后双击主站点名发送；等待回执期间禁止结束；遥信反向变位；类型切换保留同一批次结果；遥测偏移锁定，成功后递增，失败保留发送值。
- 顺序：异常筛选、断链保留批次、搜索空结果与清除筛选、Reference 列展开；未发送与遥信单状态覆盖确认；空批次取消且无报告；活动批次顶部报告导航被阻止，结束后可查看报告。
- 共享外壳：通道页顺序模式不出现 104 配置；返回工作台恢复唯一底栏。窄窗口无页面横向溢出，表格允许水平滚动；已重置临时 viewport，并保留顺序原型标签供用户评审。

原型使用固定样例与浏览器内状态；未验证真实设备、源文件解析或生产协议行为。未新增业务测试或进行产品构建。

## 前轮工具栏评审修正（历史方案）

- 用户要求：顺序统计与开始按钮同排；优化 104 / 61850 状态；停止通信服务改图标；两版主按钮统一为“开始 / 结束”。
- source visual truth path：上述证据目录 `sequence-toolbar-before.jpg`，1149 × 905 px；implementation screenshot path：`sequence-toolbar-final.png`，同尺寸。CSS viewport 1149 × 905、DPR=1，浅色、遥信、待开始、已连接；原图不缩放。另以 820 × 555 验证完整统计不截断、主动作与连接状态同排、页面无横向溢出。
- full-view comparison evidence：`sequence-toolbar-full-comparison.png`；focused region comparison evidence：`sequence-toolbar-focused-comparison.png`。第二次用户追加的图标及文字修正以 `sequence-toolbar-final.png`、`master-connections-final.png` 复查；最终全图与工具栏对照见 `sequence-toolbar-final-comparison.png`、`sequence-toolbar-final-focused.png`。
- [P2，已修复] 原 ≤1150 px 断点把统计整体放到按钮上方。改成统计与开始/结束的主操作组；1149 px 与 820 px 中两者垂直中心均为 y=128，完整统计可见；≤760 px 仅将通信区移到下一行。
- [P2，已修复] 原大面积有色连接徽标像操作按钮。改为 40 px 轻量状态条，内部 13 px 半粗协议名、6 px 状态灯、12 px 状态文案；协议名保持正文色，状态用绿色、灰色、琥珀色或红色表达。浅色及深色的未启动、断链状态均已实测查看。
- 字体与文案：统计为 13 px、数字中等字重；主操作改为“开始 / 结束”并保留原图标，省去长模式名。底栏、表格和未覆盖的按钮文字沿用既有设计。
- 资源与清晰度：品牌与原按钮图标保持。当轮曾采用 36 × 40 px 电源图标按钮，该方案已由下一轮反馈撤回，图标与专用授权副本也已移除；旧截图只作为比较历史。最终图使用正常浏览器尺寸重新捕获，避免临时 viewport 显示缩放影响清晰度。
- 交互验证：顺序开始后成功数更新；电源按钮在待开始时停止模拟服务、禁用开始，在空批次中进入原结束确认，确认取消后停止服务且不生成报告；主厂站开始/结束及电源停止后两个协议的未连接/未启动文本正常。更多菜单仍可打开，浏览器无 console error。两版语法检查及 `git diff --check` 通过，未执行本轮生产构建或业务测试。
- 状态判定沿用原有浏览器演示语义，本轮不验证真实协议状态独立性。无待处理 P0/P1/P2，临时 viewport 已重置，顺序评审页保留为待开始状态。

## 当前停止通信操作位置

- 用户要求：删除主厂站与顺序数据模拟工作台的停止通信按钮，将操作集中到通道建立页。复用已有“更多操作”菜单，统一项名为“停止通信服务”，不新增重复入口。
- source visual truth path：证据目录 `service-location-before.png`；implementation screenshot path：`service-location-sequence.png`、`service-location-master.png`；通道菜单位置为 `service-location-network.png`。同为 1149 × 905 CSS / 截图 px、DPR=1、浅色；工作台以遥信、未开始、已连接状态对照，无缩放。
- full-view comparison evidence：`service-location-full-comparison.png`；focused region comparison evidence：`service-location-focused-comparison.png`；两页调整结果见 `service-location-review.png`。已查看完整对照与工具栏放大图，按钮删除后未出现空洞或截断。
- 字体、颜色、品牌与原按钮图标沿用前轮设计；仅移除停止通信控件，连接条仍为 40 px，“开始 / 结束”与统计同排且垂直中心均为 y=128。工作台滚动高与客户高均为 775 px。
- 已移除两个按钮的 DOM、点击绑定、顺序渲染中的 disabled 引用、图标 CSS 和无使用的图标资源；无空引用。顺序结束只处理批次结算，不再包含同时停止服务的不可达分支。
- 浏览器验证：活动顺序批次在通道页锁定服务操作；结束并确认取消空批次后可打开菜单停止服务；返回工作台显示“未启动”，开始不可用。主厂站从通道页停止后显示“104 未连接 / 61850 未启动”。两版页面不再存在停止通信按钮；结束确认仍正常，浏览器无 console error。
- 语法检查及 `git diff --check` 通过。本轮未改生产 QML、协议或数据库，未新增业务测试或执行生产构建。无待处理 P0/P1/P2；顺序页已恢复为待开始、通道就绪状态供评审。

## 当前类型统计语义

- 用户要求：解释总点数、成功与失败的含义，并随遥信 / 遥测 Tab 只显示当前类型信息。改为“遥信总点数 12 点 / 本批次模型更新 成功 3 点 · 失败 0 点”，切换遥测显示其 8 点与成功 2 点；不再并列显示两个类型或合并成功点数。
- source visual truth path：证据目录 `type-statistics-before.png`；implementation screenshot path：`type-statistics-yx.png`、`type-statistics-yc.png`。均为 1149 × 905 CSS / 截图 px、DPR=1、浅色、同一演示活动批次，未经缩放；Tab 与点表类型对应。
- full-view comparison evidence：`type-statistics-full-comparison.png`；focused region comparison evidence：`type-statistics-focused-comparison.png`；两种 Tab 对照为 `type-statistics-review.png`。已查看全图与统计区域对照。
- 字体、语义色、品牌和图标沿用既有设计，统计依然 13 px；统计与开始按钮保持同排。820 × 555 下完整统计无截断，两者中心均为 y=128，页面横向宽度为 820 px，main 客户高与滚动高均为 425 px；截图为 `type-statistics-narrow.png`。
- 文案及悬浮说明明确：单位为点；总点数含不可执行点；当前类型每点最近一次模型更新决定成功或失败，重复更新不累加；未发送与不可执行点不计失败；不受搜索和异常筛选影响。批次仍由两种类型共用，未更改报告或结算口径。
- 浏览器验证：初始遥信 12 / 成功 3 / 失败 0，遥测 8 / 成功 2 / 失败 0；遥测重复成功更新一个已有点后仍为成功 2；新增成功点及失败点后为成功 3 / 失败 1。勾选异常筛选后统计不变，切回遥信仍为成功 3 / 失败 0。宽窄窗口均检查通过，浏览器无 console error。
- `node --check` 与 `git diff --check` 通过；未改生产代码，未新增业务测试或执行生产构建。无待处理 P0/P1/P2；临时 viewport 已重置，保留双类型结果演示批次以便评审。

final result: passed

## 生产 QML 落地验证

- 根据已评审方案实现顺序工作台：统计与主操作同排、遥信/遥测独立展示统计、遥测偏移仅在遥测显示且批次中锁定；前两列冻结，IED/Reference/时间默认隐藏。IED 后的“映射状态”默认显示关联情况，与本地模型更新结果分别展示，下一列为“不可执行原因”。列显隐通过表头右键操作，通道配置和批次报告使用既有导航入口，工作台不再设置“更多”按钮。
- 两种转发工作台统一“开始 / 结束”并保留原操作图标；共享纯视觉连接状态条保持真实 104、61850 独立状态。停止通信移到通道页更多操作，仍先等待真实回执与持久化，再关闭服务。
- 模型更新统计使用本批次最新可靠保存的尝试，按当前类型的 RCD 点去重；成功重试替换失败，未知不计为明确失败。报告覆盖与双类型共用批次保持既有契约。
- 实现截图保存在上述证据目录的 `implementation/`：`sequence_forwarding.table.many.wide.png`（1920 × 1100）、`sequence_forwarding.table.many.narrow.png`、`sequence_forwarding.actions.yc.narrow.png`、`sequence_forwarding.table.dark.png`（820 × 600）。已检查宽窄、遥测活动批次、深色、空态和仅显示冻结列；实际 QML 使用测试工程与模拟传输，不代表现场设备连接。
- 使用 Qt 6.10.0 的独立测试构建，显式构建相关目标。CTest `qmlpointmatchmodes`、`qmlnetworkinput`、`qmltablecopy`、`documentationstate` 全部通过；`qmlshell` 中 `sharedComboSelectionAndTableSignal`、`qmlBindingsAndLifetime` 通过。没有跳过用例或降低断言；报告审计回归在允许写入 Qt 专用 `.qttest` 配置的测试权限下通过。
- 修复共享表格空态进入布局导致的 QML 警告，并适配旧空态查找及网络测试代理通知。`git diff --check` 通过。未执行真实设备或目标平台现场通信验收。

final result: passed

## 顺序工作台列与入口简化

- 按最新反馈，顺序点表默认隐藏 IED，与原先隐藏的 Reference、时间均可在表头右键菜单中重新显示。移除工作台“更多”按钮及其快捷菜单；通道配置使用顶部“通道建立”，批次报告通过底栏或顶部“查看报告”进入。
- 表头右键列菜单改为在鼠标位置弹出，并限制在当前窗口内；点击菜单外或按 Escape 关闭。演示状态仍可通过 `scenario` URL 参数进入，开始、结束、发送和批次统计逻辑未调整。
- 保留通道建立页面的“更多操作 → 停止通信服务”，主厂站原型及既有操作差异不变。同步原型说明、顺序使用指南及开发工作流文档。
- 本轮 JavaScript 语法与差异静态检查通过，未进行浏览器验证。显式构建 `pmg_qmlpointmatchmodes_test`、`pmg_documentationstate_test`，列显隐及顺序工作台操作专项回归通过（5 passed、0 failed、0 skipped），CTest `documentationstate` 通过。窄窗口通过表头右键和键盘导航显示、隐藏 IED，并验证默认隐藏状态恢复；“更多”按钮和菜单不存在。更新并检查 `implementation/` 下的宽窄窗口实页截图，未执行主程序构建或现场通信验收。

## 顺序映射状态列恢复

- 按最新反馈，将“映射状态”放在 IED 后、“不可执行原因”前，默认显示；IED、Reference、时间仍默认隐藏，工作台“更多”按钮保持移除。
- 原型复用已有演示文案：合成点显示“合成信号 → 子信号”，普通关联点显示“RCD → SCD 已关联”，缺失关联点显示“未关联 SCD”。映射状态显示关联情况，本地模型状态显示更新执行结果；两列独立展示。
- 同步生产 QML、原型和说明文档，显式构建 `pmg_qmlpointmatchmodes_test`、`pmg_documentationstate_test`；CTest 两项均通过，模式回归 37 passed、文档回归 60 passed，均无失败或跳过。验证关联状态在批次开始、成功、失败和未知结果后保持，在子信号目标有效/缺失切换后刷新，顺序非法不误报映射失败；列菜单、默认隐藏与冻结列行为通过。更新并检查 `implementation/` 下宽窄窗口实页截图。JavaScript 语法和差异静态检查通过；未进行本轮浏览器或现场通信验证。

## 表格滚动条交互修复（2026-10-12）

- 真实鼠标复现：顺序转发、主厂站自动对点的内层水平条被外层 ScrollView 的无溢出透明水平条覆盖，按下后内条 `pressed=false`，表格 `contentX` 保持 0。共享条此前只隐藏滑块，控制本身仍会命中鼠标；两页自定义外竖条还遗漏了可用高度。
- 共享 ScrollBar 在 AsNeeded 且无溢出时真正隐藏，保持 AlwaysOn/AlwaysOff 策略；八个固定内容宽度的表格父页面关闭外层水平条，为可见外竖条预留右侧空间。顺序及主厂站页修正外竖条的位置和高度，表格仍由 Qt 原生滚动位置和冻结列同步驱动。
- 新增两模式横/纵条的初始滑块拖动、轨道点击、再次拖动回归，检查表头和冻结列同步；新增共享表格内外竖条独立鼠标目标回归，覆盖页面溢出、恢复及显示策略。人工预验收旧测试的父节点定位适配冻结列容器，保留全部原行为断言。
- 显式构建相关目标，模式鼠标/布局/列菜单专项 9 passed；共享表格 CTest `qmltablecopy` 11 passed；共享菜单及页面生命周期专项 4 passed；仿真布局、报告页面、校验页面专项各 3 passed；人工预验收、映射维护、版本比较专项 5 passed。以上均 0 failed、0 skipped，无 QML 绑定警告；报告导出回归在允许写入 Qt 专用测试配置的权限下执行。复查更新后的窄窗口实页截图及 `git diff --check`。本轮未验证现场设备或 Windows 原生窗口。
- 显式构建生产目标 `pointmatchguide` 成功，修复已进入 `install/bin/pointmatchguide`；正在运行的旧进程需重新启动以载入新 QRC。
