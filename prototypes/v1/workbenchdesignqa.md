# 数据模拟工作台布局评审检查

## 2026-10-12 站内远动校核布局

- 范围：修改现有网页原型，参考同目录主厂站工作台；用户评审期间明确去掉遥控/遥调，站内原型仅保留遥信/遥测。未修改生产 QML、协议或数据库。
- 视觉：在默认 1149 × 905 窗口中将主厂站参考截图与站内最终截图同时对照，保留品牌、导航、两行工具栏、40 px 按钮、42 px 表头、44 px 行及轻量通信状态。站内增加执行点位复选框和校核结果列，低频参数折叠到校核设置；主操作与统计在默认窗口保持同排。
- 交互：验证开始后参数与点位冻结、暂停/继续/结束，完整 12 点演示产生 11 通过、1 异常；仅看异常显示 1 行，报告显示 12 条。验证全不选时开始禁用、无匹配结果、Reference 搜索、表头右键显列、遥测切换和后台验证往返。退出站内时恢复共享控件文案、禁用状态及表格标签。
- 响应式：检查 820 × 720、390 × 844 及 1280 × 720 的页面宽度，均与 viewport 一致；长点表在自身容器滚动，窄窗口工具栏换行。临时 viewport 已重置，原型保留在默认窗口、遥信、设置收起状态。
- 验证：修改的 JavaScript 语法检查、差异空白检查通过；浏览器控制台未发现警告或错误。未执行 Qt 构建、现场通信或深色主题专项验证。本记录只证明演示原型交互，不证明真实校核业务。

### 当前类型统计调整

- 首项改为“遥信总点数”或“遥测总点数”，统计栏和校核设置摘要明确当前类型。已选按当前类型点表索引计数；已测、通过、异常按执行结果的类型过滤。继续沿用原型既有的切换类型后开始新一轮行为，未增加跨类型批次或结果保存。
- 浏览器验证：遥信取消一个点后显示已选 11；执行后已测 11、通过 10、异常 1。重复点击遥信不清空结果；搜索无匹配行和仅看异常分别显示 0 行、1 行，顶部统计均保持不变。切换遥测后标题和点表同步切换，已测/通过/异常为 0，全选后已选为 12。执行过程中类型按钮仍冻结。
- 本轮 JavaScript 语法与差异空白检查通过，浏览器控制台无警告或错误；仅修改原型。

### 搜索框宽度与分组

- 用户要求缩短搜索框并放到整行正中间，与左侧类型及右侧筛选/操作分开。常规宽度由约 641 px 收到 360 px，三组采用左右等宽的布局轨道；不足 1000 px 时搜索另起一行居中，小窗口按组分行。
- 浏览器检查：1149 px 窗口搜索中心与整行中心均为 574.5 px；820 px 窗口均为 410 px，搜索宽度均为 360 px。390 px 窗口搜索缩到 351 px，三个窗口均无页面横向溢出。搜索“保护装置告警”正确显示 1 行，清空后恢复点表；临时 viewport 已重置。
- 仅调整网页原型布局与控件分组，JavaScript 语法及差异空白检查通过，不新增业务测试。

### 数据模拟搜索不匹配点号

- 站内及共享模拟工作台改为按点名、名称、Reference、子信号和 IED 等适用文字列匹配；主厂站显式使用主站点名、RCD 点名、当前子信号和两类 Reference，顺序转发从既有匹配字段中移除主站及 RCD 点号。同步输入提示，点号列与顺序浏览保留。数字仍可作为点名或 Reference 本身的一部分匹配。
- 浏览器验证：站内、主站模拟、61850 装置模拟、后台验证和主厂站搜索独有点号 `101` 均为 0 行；点名“保护装置告警”或“全站事故总信号”分别显示 1 行。站内/装置/主厂站 Reference 搜索显示 1 行，装置 IED 搜索显示 12 行，主厂站当前子信号搜索显示 1 行。
- 顺序遥测搜索主站点号 `1001` 或 RCD 点号 `201` 为 0 行；点名“母线 A 相电压”及 Reference 片段 `PhV$phsA` 各显示 1 行，IED `C_B5011X` 显示 8 行。清空搜索后恢复该类型点表。
- 四个修改的 JavaScript 文件语法检查、差异空白检查通过；只修改网页原型，未运行 Qt 或协议测试。

### 顶部异常统计作为筛选入口

- 站内、主厂站、顺序及共享模拟工作台统一点击顶部“异常 N”筛选，再次点击恢复；删除独立异常复选框，增加选中状态与键盘操作支持。异常统计按当前类型，不受搜索影响；无异常时禁用，已筛选状态下异常变为 0 时仍可退出。主厂站“清空显示”依用户纠正保留。
- 站内浏览器验证：完整 12 点执行得到 11 通过、1 异常，点击统计显示 1 行，再按空格恢复 12 行，勾选和统计不变。异常筛选加无匹配搜索使表格为 0 行，仍按 12 个勾选点执行；显式选择“仅失败”范围时计划为 1 点。执行开始后异常为 0 时仍可取消筛选。
- 主厂站浏览器验证：异常 1 对应 1 个不可转发点，空格取消后恢复 12 行；无匹配搜索不改变异常数。无异常样例的按钮禁用。恢复后的“清空显示”可重置接收统计和显示结果，运行中禁用，结束后重新可用；旧异常复选框不存在。
- 顺序浏览器验证：遥信异常 1 对应不可执行点；遥测无异常时禁用。异常场景的遥测总数 8、模型更新成功 2、失败 1、异常 1，筛选后只显示失败行，统计不变。模型发送回调刷新时仍保留异常按钮焦点，空格可恢复点表；旧异常复选框不存在。
- 已执行四个工作台 JavaScript 语法检查和差异空白检查。以上为网页原型验证，未运行 Qt 构建、真实协议或数据库测试。

### 顺序转发搜索框收窄并居中

- 取消搜索框填满剩余空间的布局，常规宽度固定为 360 px；第二行采用左右等宽列，偏移量与清除筛选放入右侧操作组。搜索提示精简为“搜索点名、子信号、IED 或 Reference”，匹配字段保持不变。
- 1149 × 905 浏览器验证：遥测搜索宽度从约 670 px 收到 360 px；遥信与遥测的搜索中心、整行中心均为 574.5 px，右侧操作均无重叠。搜索“有功功率”显示 1 / 8 点，清除筛选恢复 8 / 8 点。按用户要求，本轮不扩展窄窗口检查。
- 仅修改现有网页原型的控件分组、样式和提示；JavaScript 语法及差异空白检查通过，不新增业务测试。

以下为此前主厂站与顺序转发检查记录。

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


## 底栏集中状态与统一筛选评审（2026-10-12）

- 范围：仅修改现有网页原型。顶部协议状态移到底栏，沿用协议名、状态灯、语义颜色和白色卡片样式；开始、暂停、结束移到类型与搜索所在行。删除异常数量按钮，在“清空显示”右侧提供“筛选”菜单，目前仅有“异常”复选项。主厂站接收统计移到底栏；底栏隐藏“就绪、已打开工程”静态信息，保留运行、暂停、结束与错误反馈。生产 QML 保持上一轮已提交实现，本轮需重新评审后再决定是否落地。
- source visual truth path：`/home/epacs/.codex/visualizations/2026/10/12/01a12d9e-9ab0-7880-b570-44ca3b10aa80/displayreview/before-review.png`，顺序遥信、活动批次、errors 场景。用户本轮五项要求是刻意改变布局的依据。
- implementation screenshot path：同一证据目录的 `after-review.png`、`station-review.png`、`manual-review.png`、`master-review.png`。前后顺序截图均为 1149 × 905 px，CSS viewport 1149 × 905，DPR=1，不做密度缩放。主厂站最终截图为任务结束、17/20 点已收到、17 次点值接收、筛选菜单展开且未勾选。
- full-view comparison evidence：同一证据目录 `fullcomparison.png`；focused region comparison evidence：`focusedcomparison.png`，并列展示操作行和底栏。已同时查看原页面与新页面的全图和局部对照，新页面协议信息只在底栏出现，搜索右侧依次为清空显示和筛选。
- Fonts and typography：沿用 Segoe UI / Microsoft YaHei / sans-serif，操作控件 14 px、统计 13 px、底栏辅助信息 12 px；协议名保留半粗。截图中的按钮、接收统计和协议文字可读，未出现异常换行。
- Spacing and layout rhythm：保持 24 px 页面边距、40 px 操作控件及既有表格密度；底栏统一 48 px 高，通信卡压缩为 32 px 高以适合状态栏。卡片颜色、边框、圆角和内部信息形式沿用旧顶部样式，此高度差为底栏优化的有意选择。主厂站移走全部顶部统计后不保留空白行。桌面视口无页面横向溢出；表格保留自身横向滚动。按用户要求未追加窄窗口评审。
- Colors and tokens：沿用浅色背景、蓝色主操作、绿色在线和红色错误；筛选菜单展开或已勾选时有蓝色边框与浅蓝底，停用按钮使用原有低透明度。
- Image quality and asset fidelity：保留原品牌位图与既有工具栏图标，无新图像资产或替代品牌。截图无品牌裁切或压缩异常。
- Copy and content：移除异常计数按钮及重复协议标签，菜单仅显示“异常”；接收统计仍区分去重的收到点数与累计接收次数。空态“没有符合条件的点位”保留。就绪文字保留内部状态写入以兼容原演示逻辑，但数据模拟页面不显示该标签。
- 浏览器交互：站内、顺序、主厂站和主站模拟的异常菜单均可勾选与取消；顺序遥信筛选显示不可执行点，遥测筛选显示有功功率更新失败点，取消恢复完整点表，当前类型统计不受筛选影响。主厂站开始后底栏接收数更新，暂停变为继续，结束后可清空显示，清空后计数回到 0/20、0 次。运行中清空显示禁用。Escape 关闭菜单并恢复 summary 焦点，菜单外点击关闭。第四模式新增 `?preview=manual#simulation` 直接入口，复用已有演示通道快照；异常为空时显示筛选空态。
- 比较历史：[P2] 首轮顺序筛选 summary 同时有显式箭头和全局伪元素，出现双箭头；隐藏显式装饰箭头，最终 `after-review.png` 显示单一箭头。[P2] 只读检查发现主厂站有效运行反馈随全局就绪标签一起隐藏；补充底栏消息槽，仅对就绪/已打开工程抑制，浏览器确认运行、暂停、结束提示，最终 `master-review.png` 可见结束反馈。以上发现的首次证据来自本轮浏览器截图与差异检查，修复后证据已保存。
- 验证：五个相关 JavaScript 文件 `node --check` 通过，`git diff --check` 通过；浏览器 error/warn 日志为空。未改 Qt 生产代码、协议、数据库，不执行生产构建或设备通信验收。尚待用户评审布局方向，无待处理 P0/P1/P2 视觉问题。

final result: passed


## 站内与顺序统计移到底栏（2026-10-12）

- 用户要求：将站内校核、顺序转发最顶部的统计文字也移入最底部状态栏。沿用既有 DOM 和统计更新逻辑，仅调整展示位置；删除两页空出的统计行，操作行统一从 y=108 开始。站内为当前类型总点数、已选、已测、通过；顺序为当前类型总点数、本批次模型更新成功与失败。底栏仍为 48 px，统计 13 px / 20 px，有效任务反馈在下方 12 px / 18 px；空闲无反馈时统计居中。通信状态与右侧帮助/报告位置保持。
- source visual truth path：证据目录 `/home/epacs/.codex/visualizations/2026/10/12/01a12d9e-9ab0-7880-b570-44ca3b10aa80/displayreview/` 的 `station-statistics-before.png`、`sequence-statistics-before.png`；implementation screenshot path：同目录 `station-statistics-after.png`、`sequence-statistics-after.png`。均为 1149 × 905 CSS / 截图 px，DPR=1、浅色、无密度缩放；站内为遥信空闲且全选，顺序为遥信 errors 演示活动批次。
- full-view comparison evidence：同目录 `station-statistics-comparison.png`、`sequence-statistics-comparison.png`；focused region comparison evidence：`station-statistics-focused.png`、`sequence-statistics-focused.png`。已同时查看前后完整截图与操作行/底栏局部对照，统计未截断、未覆盖右侧操作；顺序统计右边界 x=539.22，右侧操作起点 x=973.64，中间信息区高 38 px。
- Fonts and typography / Spacing and layout rhythm：保留原字体、字号和数字字重，统计改用底栏统一字体环境，状态文字可读；操作行与点表上移，站内点表从 y=164 开始。原表格列宽、44 px 行高与滚动方式保持。底栏按通信、统计/反馈、操作分组，站内与顺序均无页面横向溢出；按用户约束不追加窄窗口检查。
- Colors and tokens / Image quality and asset fidelity / Copy and content：沿用原蓝色主操作、绿色通过/在线、红色异常与浅色边框；品牌位图与工具栏图标保持，没有新增图像资产。统计含义、单位、tooltip 与当前类型口径保持，重复的顺序“显示 N/N 点”slot 保留更新但不再可见。
- 浏览器交互：站内切换遥测后统计文案随之切换，取消第一个点后已选从 12 更新到 11，勾选并返回遥信恢复 12。顺序遥测显示 8 点、成功 2 点、失败 1 点；勾选异常显示 1 行且统计不变，取消并回到遥信恢复 12 行、成功 3 点、失败 0 点。两页统计节点均只存在于底栏，顶部不再包含统计节点。
- findings / comparison history：本轮没有 P0/P1/P2 视觉问题；没有进一步改变统计业务行为。两页浏览器 error/warn 日志为空，相关 JavaScript `node --check` 与 `git diff --check` 通过。原型说明同步；仅网页原型变更，未改生产 QML，未执行生产构建或设备通信验证。

final result: passed


## 顺序底栏提示文字删除（2026-10-12）

- 按用户截图删除顺序底栏的任务提示节点（包括“有功功率写入失败 · 遥测下次发送值保持不变”），同步移除对应 DOM 写入和样式。底栏只保留通信状态、当前类型统计和帮助/报告入口；点表失败原因、报告记录及失败后下次值不递增的演示逻辑保留。
- source visual truth path：`/home/epacs/.codex/visualizations/2026/10/12/01a12d9e-9ab0-7880-b570-44ca3b10aa80/displayreview/sequence-feedback-before.png`；implementation screenshot path：同目录 `sequence-feedback-after.png`；viewport 与前后截图均为 1149 × 905、DPR=1、浅色、遥信 errors 活动批次，无密度缩放。full-view comparison evidence：同目录 `sequence-feedback-comparison.png`；focused region comparison evidence：`sequence-feedback-focused.png`。已同时检查完整前后对照与底栏局部。
- Fonts and typography / Spacing and layout rhythm：剩余统计沿用 13 px / 20 px 字体，删除第二行后在 48 px 底栏内垂直居中，没有空白提示槽；按钮及表格位置保持，无横向溢出。Colors and tokens：通信绿色、蓝色操作、统计颜色保持。Image quality and asset fidelity：原品牌与图标保持，无新增资产。Copy and content：底栏不再重复具体点位失败文案。
- 浏览器验证：已不存在 `seq-message`；遥测仍为总数 8、成功 2、失败 1，点表保留“模拟模型写入失败；下次发送值保持不变”，返回遥信为总数 12、成功 3、失败 0。浏览器 error/warn 日志为空。相关 JavaScript 语法检查、差异检查及只读引用复核通过；本轮没有 P0/P1/P2 问题，只修改网页原型，未执行生产构建。

final result: passed


## 主站模拟统一样式与记录批次语义（2026-10-12）

- 范围：新增 `manualworkbench.js/.css`，复用原点表、搜索、清空显示、异常菜单及协议按钮。移除主站旧卡片、多行工具区和常驻逐列过滤，四遥分段标签、主操作与搜索/清空/筛选同排，统计与帮助/报告放到底栏。按用户进一步澄清，只保留开始/结束，开始界定接收记录批次，不提供暂停，也不使用执行勾选、测试值、范围或发送间隔。与 `workflow.md` 主站预验收及 `ARCHITECTURE.md` 8.4 的职责区分一致：接收不自动产生人工 PASS。
- source visual truth path：`/home/epacs/.codex/visualizations/2026/10/12/01a12d9e-9ab0-7880-b570-44ca3b10aa80/displayreview/manual-style-before.png`；implementation screenshot path：同目录 `manual-style-after.png`。前后均为 1149 × 905 CSS / 截图 px、DPR=1、浅色、无密度缩放。前图为遥信空闲旧布局，后图为用户当前遥测清空显示状态；类型与数据文案变化是展示状态差异，非视觉漂移。独立后台记录状态图 `manual-style-recorded.png` 与接收报告 `manual-receive-report.png` 为 1280 × 720、DPR=1，未参与前后尺寸比较。
- full-view comparison evidence：同目录 `manual-style-comparison.png`；focused region comparison evidence：`manual-style-focused.png`，按实际工具栏/表头与底栏区域对照。已同时查看完整前后截图及局部，参考站内/主厂站/顺序的现有样式。新操作行 y=108、点表 y=164，与站内/顺序一致；当前桌面可显示全部 12 点。
- Fonts and typography：点表与按钮采用另三种工作台的 Noto Sans CJK SC / Microsoft YaHei / sans-serif、14 px，类型标签与统计 13 px、底栏反馈 12 px。Spacing and layout rhythm：40 px 控件、42 px 表头、44 px 数据行、24 px 页面边距、48 px 底栏；搜索常规 360 px，靠右紧邻清空显示。IOA/点名冻结，选择列隐藏。逐列过滤默认收起，表头右键可展开；关闭时清除列条件，避免隐性筛选。Colors and tokens：蓝色 #1677ff、浅色 #f1f5f9、边框 #e2e8f0，与另三页一致，保留绿色在线与红色异常。Image quality and asset fidelity：原品牌与工具栏资产保持，无新增图像。Copy and content：主操作表示记录边界，协议操作单独折叠；接收状态为“已接收/异常”，报告使用接收值、品质、状态、源端时标，不出现自动“通过”结论。
- 交互与业务演示验证：四遥标签可切换，原总召按钮仍显示已模拟执行；列显隐、列过滤空态、关闭过滤恢复 12 行已验证。记录期间类型可切换，来报生成独立于当前显示类型；清空显示禁用，无可见暂停按钮。75 条来报后仍在记录（24 个遥信/遥测点，含重复与 2 个品质异常点），不会按点表完成自动结束；结束后 104 仍在线。报告显示累计 75、去重点数 24、品质异常 2，不显示通过率或通过筛选。
- 报告与边界：筛选异常显示 2 点，导出仍包含全部 75 条样本，CSV 共 82 行（含 7 行元信息/表头），无“通过”值，证据同目录 `manual-receive-records.csv`。清空显示后当前统计归零，报告仍保留 24 点/75 条样本；报告筛选条件仍保留。空记录开始后立即结束，报告为 0 条、导出禁用且使用接收记录空态文案。顺序 ended 场景报告回归仍为 5 行，恢复原“测试值/实际值”表头与通过筛选，未受主站专用报告分支影响。
- 共享控件生命周期：临时测试页仅显露原模式选择器，通过同步释放事件验证主站→站内→主站、报告往返。站内遗留“仅人工关联”范围不会隐藏主站点位；主站结束后跨模式返回，收到点数与次数均归零，控件/统计归属正确。临时测试文件与后台页已删除/关闭。
- findings / comparison history：[P2，已修复] 只读复核发现主站闭包记录次数可能在切换模式后残留，与共享批次清空不一致；离开主站时同步复位，实际浏览器从 1 点/1 次切换后恢复 0/12、0 次。首轮暂用了通用暂停/自动测试语义，按用户澄清调整为持续记录，最终上述截图与交互证据确认无暂停、无自动 PASS。无待处理 P0/P1/P2。
- 验证与限制：相关 app/manual/station JavaScript 语法与差异检查通过，浏览器 error/warn 日志为空。仅网页原型，未改生产 QML、协议、数据库，未运行生产构建；演示仍不实现真实收包、人工确认、多通道证据冻结、持久化或中断继验，不表示完整生产预验收交付。本轮桌面检查，不扩大到用户已排除的窄窗口。

final result: passed


## 四模式布局落实到 Qt/QML（2026-10-12）

- 四个生产工作台采用顶部类型与执行操作、右侧设置/搜索/清空显示/筛选、底部通信与统计布局。搜索常规宽度 360 px；异常数量按钮删除，筛选菜单暂只提供异常，零异常仍可筛选和取消。菜单关闭后焦点返回筛选按钮。站内及顺序顶部统计移到底栏，顺序不再重复展示逐点任务提示。
- 主站模拟默认人工预验收，四遥类型、开始/结束与显示工具采用统一样式，不增加暂停。保留真实多通道冻结、人工确认、命令预置/执行/撤销、保存重试、中断继验与批次报告；接收及回执不自动产生 PASS，网页的简化接收记录演示不替代生产契约。
- 显式构建 pointmatchguide Release 及相关测试目标。注册用例 qmlsimulation 219 passed、qmlpointmatchmodes 47 passed、qmlmastercommand 7 passed、qmlshell 36 passed、documentationstate 60 passed，均无失败或跳过。最终菜单与站内布局专项重复验证通过；工程交互专项 5 passed，覆盖四遥切换、连接/持久化/退出保护和保存重试。未修改协议、业务规则或数据库表结构。
- 实际 Qt 截图位于 implementationreview/ 证据目录，已查看主站模拟、主厂站、顺序和站内截图；更新说明书 screenshots/simulation.png。差异检查与 QML 语法检查通过。未进行现场设备联调。

final result: passed
