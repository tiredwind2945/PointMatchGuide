# IEC 61850 客户端界面 Design QA

> 2026-09-02 follow-up: the user explicitly superseded the reference's standalone light
> palette. The workbench now inherits the application's active global theme and native
> system title bar; the comparison below remains evidence for structure, spacing and
> information hierarchy, not for the current color palette.

- source visual truth: `C:/Users/15717/AppData/Local/Temp/codex-clipboard-85cd307f-79cc-4bda-b6b7-bee9348f302c.png`
- implementation screenshot: `D:/Code/pointmatchguide/.build/iec61850client-redesign-windows.png`
- combined comparison: `D:/Code/pointmatchguide/.build/iec61850client-design-comparison.png`
- viewport: 1672 × 887 desktop pixels
- source pixels: 1672 × 887
- implementation pixels: 1672 × 887
- CSS/logical size: native Qt widget size 1672 × 887
- density normalization: both captures are 1:1 Windows desktop pixels; no scaling before comparison
- state: MMS associated; online model populated; XCBR position selected; RCB enabled; report and communication events populated

## Full-view comparison evidence

The final combined image places the source above the implementation at identical width. Both use the same
top connection/action bar, left session and LD/LN/DO/DA tree, central real-time table, right object/control/RCB
cards, two bottom activity regions, and a compact status footer. The implementation preserves the source's
light neutral surface, blue primary action, green active/report state, fine card borders, and dense desktop rhythm.

## Focused-region comparison evidence

The right-side control and RCB region was inspected at original resolution because it contains the densest form
layout. The final capture has separate non-overlapping RCB, RptEna, DataSet, BufTm, IntgPd, SqNum, report-count
and member-count fields. The central table and top toolbar were also inspected at original resolution: persistent
actions remain visible, selected state is legible, and full timestamps have a dedicated column. No separate crop
was needed because both artifacts are already equal-size native-resolution captures and the original-resolution
combined input keeps the text readable.

## Required fidelity surfaces

- Fonts and typography: Segoe UI with system CJK fallback, 14 px base text and 13 px dense data text; group titles,
  field labels, values and selected rows retain clear hierarchy without wrapping or collision.
- Spacing and layout rhythm: the three-column workbench and two-column activity area match the reference. Session
  and activity heights were corrected after the first pass; cards use consistent 7 px radii and 10 px region gaps.
- Colors and tokens: `#f5f7fa` canvas, white cards, gray-blue borders, `#087cf0` primary actions, green success and
  red false/error states map closely to the source's semantic palette with readable contrast.
- Image quality and assets: the target contains no product imagery, logo, or decorative raster asset. Standard
  toolbar pictograms were not replaced with fake glyphs or handcrafted SVGs; the Qt implementation uses clear
  text actions instead.
- Copy and content: labels use standalone IEC 61850 terminology (读模型、加载 SCD、订阅报告、GI、Select、
  Operate、Cancel、RptEna) and distinguish direct variable write from structured control.
- States and interactions: connected/disconnected, pending/disabled, selection, active subscription, model search,
  domain/type filtering, read, direct write, online model read, report control, control actions and log export are
  wired. A 1280 × 720 layout regression verifies that the final toolbar action and close action remain visible.
- Accessibility: native Qt controls retain keyboard focus and labels/tooltips; semantic state is conveyed by text
  as well as color. The minimum tested viewport has no clipped persistent actions.

## Comparison history

### Pass 1 — blocked

- [P1] RCB combo and RptEna value overlapped in the narrow right card.
- [P2] The session card consumed too much vertical space and compressed the bottom activity area.
- [P2] Hidden legacy metadata columns forced horizontal scrolling and truncated the primary value/time workflow.
- Fixes: reorganized RCB status into a compact four-column grid; constrained the session card; reserved 190 px for
  activity; widened the right panel; hid optional IED/LN/description columns by default while retaining the header
  visibility menu; widened timestamps; increased typography and row rhythm.

### Pass 2 — passed

- Post-fix evidence: `D:/Code/pointmatchguide/.build/iec61850client-design-comparison.png`.
- No P0/P1/P2 layout, overlap, clipping, hierarchy, color, typography, image-asset or core-interaction findings remain.

## Residual P3 differences

- The reference uses small toolbar icons; the existing Qt tool has no matching icon family, so the implementation
  keeps unambiguous text actions instead of introducing inconsistent or fake artwork.
- Report and communication history retain the project's reusable bounded event list and event/frame tabs rather
  than reproducing the mock's illustrative column schema. Region placement and information hierarchy match, while
  the existing widgets preserve raw-frame filtering, copying and export behavior.

final result: passed

---

## 2026-09-02 控制 / 写入面板追加 QA

- Source visual truth: `C:/Users/15717/AppData/Local/Temp/codex-clipboard-9204e60c-0f5f-4702-bc61-1d15a55f7f3f.png`
- Implementation screenshot: `D:/Code/pointmatchguide/.build/iec61850-unified-operation.png`
- Focused comparison: `D:/Code/pointmatchguide/.build/iec61850-operation-comparison.png`
- Viewport: Qt 对话框 1672 × 887 logical px，Windows device pixel ratio 1
- Pixel dimensions: source 438 × 157 px；implementation full view 1672 × 887 px；focused crop 456 × 192 px
- Density normalization: 两个证据均为 1×，未执行缩放
- State: MMS 已关联，选中 `XCBR1.ST.Pos.stVal`，定位到 SBOw 控制对象，尚未 Select

## Full-view comparison evidence

实现将合并面板放在右侧“对象详情 / 操作”区，与实时数据表和 RCB 面板的层级符合整体工作台布局。在 Light 主题下无水平溢出、裁切或遮挡，四个按钮始终可见。

## Focused region comparison evidence

- Fonts and typography: 保留应用主题的中文字体、蓝色分组标题和字重；按钮文案与原型一致。
- Spacing and layout rhythm: “值”标签、可编辑下拉框和四个等宽动作按钮与原型同序；新增两行对象/状态说明是 IEC 61850 安全操作的有意扩展。
- Colors and visual tokens: 直接继承主界面 Light QSS；Write 为主操作，待 Select 使用警示色，不可用 Operate/Cancel 使用禁用色。
- Image quality and assets: 该组件无图片、Logo 或非标准图标，无资产替代或清晰度问题。
- Copy and content: `控制 / 写入`、`值`、`写入`、`Select`、`Operate`、`Cancel` 均与原型一致；附加文本明确区分 Write 目标和控制对象。

## Findings

无可操作的 P0/P1/P2 差异。相比原型增加的写入目标和控制状态行属于协议安全约束，不是视觉漂移。

## Comparison history

1. 首次截图使用 Qt 原生经典风格，无法代表正式程序的主题效果；截图回归已加载应用 Light QSS。
2. 首次布局的值编辑器偏右；已为 QGridLayout 设置 `columnstretch="0,1"`，修正为紧邻“值”标签并填满剩余宽度。
3. 修正后重新以同一运行状态截图，聚焦区域对照无剩余 P0/P1/P2 问题。

## Implementation checklist

- [x] 合并写入与遥控值编辑器
- [x] 同一行放置 Write / Select / Operate / Cancel
- [x] 保留写入目标、控制模型与 Select 状态
- [x] 验证普通 Write 值类型自动解析及 SBOw 控制锁定
- [x] 验证 Light 主题和 1672 × 887 工作台布局

## Follow-up polish

无阻塞性后续项。

final result: passed
