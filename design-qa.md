# 后台日志核对弹窗设计验收

- Source visual truth: `/home/epacs/.codex/generated_images/01a1589b-c9f2-7c82-a25d-cb0b2cd04f22/exec-451f3780-e567-47ac-aaed-a50a7bc93e9d.png`（用户选定的第一版）。
- Implementation screenshot: `/tmp/pmg-log-layout-20261020/backend-completed-dialog-1.png`。
- Full-view comparison: `/tmp/pmg-log-layout-20261020/comparison-final.png`。
- Focused-region comparison: `/tmp/pmg-log-layout-20261020/comparison-details-final.png`（结果、文件、时间与折叠规则）。
- Viewport: Qt Quick 主窗口 1440 × 900；另检查 820 × 600。
- State: 本轮核对完成，4 项一致、2 项异常，规则默认折叠。
- Density normalization: 原图 1352 × 1163；裁去外围空白后 1304 × 1107，等比缩放至 720 × 611。最终实现为 720 × 620、设备像素比 1。使用 Qt 逻辑像素，CSS 尺寸不适用；未拉伸两图以掩盖比例差异。

## Findings / comparison history

第一轮对照已同时打开源图与原生 Qt 截图，发现：

- [P2] 820 × 600 时，自绘窗口标题栏遮挡弹窗标题。初始证据：`/tmp/pmg-log-layout-20261020/backend-completed-small-initial.png`。已按现有 SFTP 弹窗的可用区域规则扣除标题栏并重新居中，新增背景顶部不得进入标题栏的回归断言。
- [P2] 关闭图标距右边缘过远。初始证据：`/tmp/pmg-log-layout-20261020/comparison-initial.png`。最终改用独立右锚点定位关闭按钮，避免行布局分配影响位置。
- [P3] 默认高度比源图略大，规则行下方留白偏多。已恢复 720 × 620 的默认尺寸，并统一时间标签列宽。

最终复拍（2026-10-20 17:54，晚于最后的界面修改）已再次同时打开源图和实现的完整、局部对照图：关闭图标靠右，标题完整，时间列对齐。`backend-completed-small-1.png` 确认 820 × 600 展开规则并滚动到底时，标题、当前结论及底部操作仍完整可见。无剩余 P0/P1/P2。

## Required fidelity surfaces

- Fonts and typography: 沿用产品 Noto Sans CJK SC / Microsoft YaHei；标题 20、正文 14、次要信息 12–13、计数 18。层级与源图一致，长文件名省略，时间和提示换行；最终局部图确认无截断。
- Spacing and layout rhythm: 结论置顶、结果/文件/规则分组及固定底部操作与选定图一致；使用单一白色表面、细分隔线和 12px 圆角。最终复拍确认正常与窄窗口均无关键内容被覆盖。
- Colors and visual tokens: 沿用产品白/深蓝/暗色主题令牌，完成异常用琥珀色，通过用绿色，失败和参数错误用红色；不只依赖颜色表达状态。
- Image quality and assets: 复用产品已有 QRC 文档图标和 Lucide 状态图标。相比生成图的实心图标，保留产品现有线性图标是有意的系统一致性选择；无占位图或手绘图标。
- Copy and content: “项”与原始“条”分开，成功状态不再显示失效；文件名和毫秒时间来自真实测试夹具，替换源图示例值。UTF-8 未硬编码，因为当前展示契约未提供可靠的编码字段。

## Implementation checklist

- 已接入实际导入、重新核对、导出、复制、关闭和参数校验。
- 已覆盖未导入、核对失败、完成异常/全通过、参数草稿及导入警示。
- 已复拍正常/小窗口，完成全图及局部对照，无剩余 P0/P1/P2。
- `stationremoteauto`、`stationremoteautoworkflow`、`stationbackendlogworkflow`、`stationbackendlogparameters`、`stationremotecommunication`、`qmlbackendverification` 六组回归均通过，无跳过或超时；最后一次仅调整关闭按钮定位后，再次通过 `stationbackendlogworkflow`。
- QML 用例检查引擎 warnings 为空；测试系统输出中的既有环境告警不等同 QML 错误。原生系统文件选择器和读屏未进行完整人工验收。

## Follow-up polish

- [P3] 状态/文件图标保留产品现有资源，较生成图更偏线性；无需阻塞本轮交付。

final result: passed
