import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls" as Ui

ColumnLayout {
    id: panel
    objectName: "panel_coherence"
    required property QtObject colors
    required property QtObject validation
    property string typeFilter: ""
    property string roleFilter: ""
    property string search: ""
    property var columnFilters: ({})
    property bool showFilters: false
    property int sortColumn: 0
    property bool ascending: false
    property var widths: [100, 230, 80, 310, 310, 140, 110, 230, 100, 100, 230]
    property var hiddenColumns: ({})
    readonly property var columns: ["RCD 点号", "RCD 点名", "类型", "RCD Reference", "SCD Reference", "IED 名称", "主站点号", "主站点名", "IOA", "结果", "原因 / 说明"]
    readonly property var keys: ["point", "name", "type", "rcd", "scd", "ied", "masterPoint", "masterName", "ioa", "result", "reason"]
    readonly property var points: validation.coherencePoints
    onPointsChanged: { if (detail.visible) detail.close() }
    readonly property real tableWidth: widths.reduce((a, b, i) => a + columnWidth(i), 0)
    readonly property real fixedWidth: columnWidth(0) + columnWidth(1)
    readonly property var metrics: [
        {key: "", title: "处理完成"}, {key: "pass", title: "通过"}, {key: "failed", title: "失败"},
        {key: "manual", title: "人工确认"}, {key: "synthetic", title: "合成点"},
        {key: "gateway", title: "网关监视"}, {key: "unchecked", title: "未检查"}]
    readonly property var counts: {
        const out = {"": points.length, pass: 0, failed: 0, manual: 0, synthetic: 0, gateway: 0, unchecked: 0}
        points.forEach(p => out[group(p)]++)
        return out
    }
    readonly property var filteredRows: points.filter(p => {
        if (typeFilter && p.type !== typeFilter) return false
        if (roleFilter && group(p) !== roleFilter) return false
        if (search.trim() && (keys.map(k => p[k]).join(" ") + p.detail).toLowerCase().indexOf(search.trim().toLowerCase()) < 0) return false
        return Object.keys(columnFilters).every(k => cell(p, Number(k)).toLowerCase().indexOf(columnFilters[k].toLowerCase()) >= 0)
    }).sort((a, b) => {
        const av = cell(a, sortColumn), bv = cell(b, sortColumn)
        const numberColumn = [0, 6, 8].indexOf(sortColumn) >= 0
        const order = numberColumn && av.trim() && bv.trim() && isFinite(Number(av)) && isFinite(Number(bv)) ? Number(av) - Number(bv) : av.localeCompare(bv)
        return ascending ? order : -order
    })
    function group(p) { return p.role === "diff" || p.role === "suspect" ? "failed" : p.role || "unchecked" }
    function cell(p, column) {
        if (keys[column] === "result") return metrics.filter(m => m.key === group(p))[0].title
        if (["masterPoint", "masterName", "ioa"].indexOf(keys[column]) >= 0 && !p.masterApplicable) return "不适用"
        return String(p[keys[column]] || (["scd", "masterPoint", "masterName"].indexOf(keys[column]) >= 0 ? "未关联" : "—"))
    }
    function tone(p) { return group(p) === "failed" ? (colors.themeColor("#ff96a6", "#ce334d", "#ff889c")) : group(p) === "pass" ? (colors.themeColor("#62e7b2", "#008a3d", "#58e58c")) : colors.muted }
    function resizeColumn(index, value) { const next = widths.slice(); next[index] = Math.max(64, Math.min(1000, value)); widths = next }
    function clearFilters() { typeFilter = ""; roleFilter = ""; search = ""; columnFilters = ({}) }
    function columnWidth(index) { return hiddenColumns[index] ? 0 : widths[index] }
    function toggleColumn(index) {
        if (!hiddenColumns[index] && columns.length - Object.keys(hiddenColumns).length <= 1) return
        const next = Object.assign({}, hiddenColumns)
        if (next[index]) delete next[index]
        else next[index] = true
        hiddenColumns = next
        // A hidden filter must not silently exclude points.
        const filters = Object.assign({}, columnFilters)
        delete filters[index]
        columnFilters = filters
        table.contentX = Math.min(table.contentX, Math.max(0, tableWidth - table.width))
    }
    function openDetail(row) { detail.point = row; detail.open() }
    function copyTexts(point) { return keys.map((key, column) => cell(point, column)) }
    Ui.TableCopyMenu { id: tableCopyMenu; colors: panel.colors }
    spacing: 8

    Flow {
        Layout.fillWidth: true
        spacing: 6
        Repeater {
            model: panel.metrics
            delegate: Ui.Button {
                id: metricButton
                required property var modelData
                colors: panel.colors; flat: true; checkable: true
                contentItem: Label {
                    text: metricButton.text; verticalAlignment: Text.AlignVCenter
                    color: metricButton.modelData.key === "failed" ? (panel.colors.themeColor("#ff96a6", "#ce334d", "#ff889c"))
                        : metricButton.modelData.key === "pass" ? (panel.colors.themeColor("#62e7b2", "#008a3d", "#58e58c")) : panel.colors.ink
                }
                objectName: "btn_coherence_metric_" + (modelData.key || "all")
                visible: modelData.key !== "unchecked" || panel.counts.unchecked > 0
                checked: panel.roleFilter === modelData.key
                text: modelData.title + "  " + (panel.validation.completed ? panel.counts[modelData.key] : "—")
                onClicked: { panel.roleFilter = modelData.key }
            }
        }
        Label {
            height: 40; verticalAlignment: Text.AlignVCenter; color: panel.colors.muted
            text: "判定通过率  " + (panel.counts.pass + panel.counts.failed > 0 ? (100 * panel.counts.pass / (panel.counts.pass + panel.counts.failed)).toFixed(1) + "%" : "—")
                + "  (" + panel.counts.pass + " / " + (panel.counts.pass + panel.counts.failed) + ")"
            ToolTip.visible: rateHover.hovered
            ToolTip.text: "通过 /（通过 + 失败）；人工确认、合成点、网关监视和未检查不计入。仅反映本次已导入文件范围。"
            HoverHandler { id: rateHover }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Repeater {
            model: ["全部", "遥信", "遥测"]
            delegate: Ui.Tab {
                required property string modelData
                colors: panel.colors
                objectName: "btn_coherence_type_" + modelData
                text: modelData; checked: panel.typeFilter === (modelData === "全部" ? "" : modelData)
                onClicked: panel.typeFilter = modelData === "全部" ? "" : modelData
            }
        }
        Ui.Combo {
            colors: panel.colors; Layout.preferredWidth: 130
            model: panel.metrics.map(m => ({key: m.key, title: m.key ? m.title : "全部结果"})); textRole: "title"
            currentIndex: panel.metrics.findIndex(m => m.key === panel.roleFilter)
            onActivated: { panel.roleFilter = panel.metrics[currentIndex].key }
            Accessible.name: "结果筛选"
        }
        Ui.Field {
            colors: panel.colors; Layout.fillWidth: true; Layout.minimumWidth: 80
            objectName: "le_coherence_search"
            placeholderText: "搜索点号、点名、IED 或 Reference"
            text: panel.search; onTextEdited: panel.search = text
        }
        Ui.Button { colors: panel.colors; text: "列筛选"; checkable: true; checked: panel.showFilters; onClicked: panel.showFilters = checked }
        Ui.Button { colors: panel.colors; text: "清空筛选"; objectName: "btn_coherence_clear"; onClicked: panel.clearFilters() }
    }
    component CellLabel: Label {
        property var copyPoint: null
        property int copyColumn: -1
        Ui.TableCopyHandler {
            enabled: parent.copyPoint !== null && parent.copyColumn >= 0
            copyMenu: tableCopyMenu; cellText: parent.text
            rowProvider: () => panel.copyTexts(parent.copyPoint)
        }
        elide: Text.ElideRight; textFormat: Text.PlainText
        leftPadding: 10; rightPadding: 10; verticalAlignment: Text.AlignVCenter
        font.pixelSize: 12
        ToolTip.visible: hovered.hovered && truncated
        ToolTip.text: text
        HoverHandler { id: hovered }
    }
    component HeaderCell: Rectangle {
        id: headerCell
        required property int column
        visible: !panel.hiddenColumns[column]
        width: panel.columnWidth(column); height: panel.showFilters ? 78 : 36
        color: panel.colors.themeColor("#123d7a", "#f8fafc", "#181f27")
        Ui.Button {
            colors: panel.colors; flat: true; width: parent.width; height: 36
            leftPadding: 8; rightPadding: 8; font.pixelSize: 12
            text: panel.columns[headerCell.column] + (panel.sortColumn === headerCell.column ? (panel.ascending ? " ↑" : " ↓") : "")
            onClicked: { panel.ascending = panel.sortColumn === headerCell.column ? !panel.ascending : true; panel.sortColumn = headerCell.column }
        }
        Ui.Field {
            colors: panel.colors; x: 4; y: 39; width: parent.width - 8; height: 34
            visible: panel.showFilters; placeholderText: "过滤"
            Accessible.name: "过滤" + panel.columns[headerCell.column]
            text: panel.columnFilters[headerCell.column] || ""
            onTextEdited: { const next = Object.assign({}, panel.columnFilters); next[headerCell.column] = text; panel.columnFilters = next }
        }
        Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: panel.colors.edge }
        MouseArea {
            id: resizeHandle
            objectName: "drag_coherence_column_" + headerCell.column
            anchors.right: parent.right; width: 10; height: 36
            hoverEnabled: true
            ToolTip.visible: containsMouse && !pressed
            ToolTip.text: "左右拖动调整列宽"
            Rectangle {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                width: 2; height: 22; radius: 1
                visible: resizeHandle.containsMouse || resizeHandle.pressed
                color: panel.colors.accent
            }
            cursorShape: Qt.SplitHCursor; preventStealing: true
            property real startX
            property real startWidth
            onPressed: mouse => { startX = mapToItem(null, mouse.x, mouse.y).x; startWidth = headerCell.width }
            onPositionChanged: mouse => { if (pressed) panel.resizeColumn(headerCell.column, startWidth + mapToItem(null, mouse.x, mouse.y).x - startX) }
        }
    }
    Ui.Menu {
        colors: panel.colors
        id: columnMenu
        objectName: "menu_coherence_columns"
        title: "显示列"
        palette.window: panel.colors.surface
        palette.text: panel.colors.ink
        Instantiator {
            model: panel.columns
            delegate: Ui.MenuItem {
                colors: panel.colors
                required property int index
                required property string modelData
                objectName: "menu_coherence_column_" + index
                text: modelData; checkable: true
                checked: !panel.hiddenColumns[index]
                enabled: panel.hiddenColumns[index] === true || panel.columns.length - Object.keys(panel.hiddenColumns).length > 1
                onTriggered: panel.toggleColumn(index)
            }
            onObjectAdded: (index, object) => columnMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => columnMenu.removeItem(object)
        }
        Ui.MenuSeparator { colors: panel.colors }
        Ui.MenuItem { colors: panel.colors; text: "显示全部列"; objectName: "menu_coherence_columns_all"; onTriggered: panel.hiddenColumns = ({}) }
    }
    Item {
        id: tableHeader
        objectName: "header_coherence"
        Layout.fillWidth: true; implicitHeight: panel.showFilters ? 78 : 36
        clip: true
        Row {
            x: -table.contentX
            Repeater { model: 11; delegate: HeaderCell { required property int index; column: index } }
        }
        Row { HeaderCell { column: 0 } HeaderCell { column: 1 } }
        TapHandler {
            acceptedButtons: Qt.RightButton
            onTapped: eventPoint => columnMenu.popup(tableHeader, eventPoint.position.x, eventPoint.position.y)
        }
    }
    ListView {
        id: table
        objectName: "lsv_coherence_results"
        Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 90
        clip: true; model: panel.filteredRows; contentWidth: panel.tableWidth
        flickableDirection: Flickable.AutoFlickDirection
        ScrollBar.vertical: Ui.ScrollBar { colors: panel.colors }
        ScrollBar.horizontal: Ui.ScrollBar { colors: panel.colors }
        delegate: Rectangle {
            id: pointRow
            required property var modelData
            required property int index
            width: panel.tableWidth; height: 36
            color: index % 2 ? (panel.colors.themeColor("#123d7a", "#f6f8fb", "#181f27")) : panel.colors.surface
            activeFocusOnTab: true
            Keys.onReturnPressed: panel.openDetail(modelData)
            TapHandler { onDoubleTapped: panel.openDetail(pointRow.modelData) }
            Row {
                Repeater {
                    model: 11
                    delegate: CellLabel {
                        required property int index
                        visible: !panel.hiddenColumns[index]
                        width: panel.columnWidth(index); height: 36
                        text: panel.cell(pointRow.modelData, index)
                        copyPoint: pointRow.modelData; copyColumn: index
                        color: index === 9 || (index === 7 && pointRow.modelData.role === "diff")
                            || (index === 4 && (pointRow.modelData.reasons.indexOf("引用不匹配") >= 0 || pointRow.modelData.reasons.indexOf("无SCD对应点") >= 0))
                            ? panel.tone(pointRow.modelData) : panel.colors.ink
                    }
                }
            }
            // Counteract horizontal scrolling so point identity stays visible.
            Rectangle {
                x: table.contentX; width: panel.fixedWidth; height: parent.height; color: pointRow.color
                Row {
                    Ui.Button {
                        colors: panel.colors; flat: true
                        objectName: "btn_coherence_detail"
                        visible: !panel.hiddenColumns[0]
                        width: panel.columnWidth(0); height: 36
                        text: panel.cell(pointRow.modelData, 0)
                        Ui.TableCopyHandler { copyMenu: tableCopyMenu; cellText: parent.text; rowProvider: () => panel.copyTexts(pointRow.modelData) }
                        onClicked: panel.openDetail(pointRow.modelData)
                    }
                    CellLabel { visible: !panel.hiddenColumns[1]; width: panel.columnWidth(1); height: 36; text: panel.cell(pointRow.modelData, 1); color: panel.colors.ink; copyPoint: pointRow.modelData; copyColumn: 1 }
                }
                Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: panel.colors.edge }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: panel.colors.edge }
        }
        Label {
            anchors.centerIn: parent; color: panel.colors.muted
            visible: table.count === 0
            text: panel.validation.running ? "正在校验…" : !panel.validation.completed ? "完成校验后显示 RCD 逐点结果" : !panel.points.length ? "本次范围无 RCD 一致性点位" : "没有符合条件的点位，请调整或清空筛选"
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Label { objectName: "lbl_coherence_visible"; text: "显示 " + panel.filteredRows.length + " / " + panel.points.length + " 点"; color: panel.colors.muted }
        Item { Layout.fillWidth: true }
        Label { text: "点号 / 点名固定 · 表头右键显示/隐藏列 · 拖动调宽 · 点击点号查看详情"; color: panel.colors.muted; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true; horizontalAlignment: Text.AlignRight }
    }
    Ui.ThemedDialog {
        id: detail
        colors: panel.colors
        objectName: "dlg_coherence_detail"
        property var point: ({})
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(1020, parent.width - 40); height: Math.min(570, parent.height - 40)
        title: "点位 " + (point.point || "") + " · 关联核对"
        modal: true
        contentItem: ScrollView {
            clip: true; contentWidth: availableWidth
            ColumnLayout {
                width: parent.width; spacing: 16
                Label { text: detail.point.result || ""; wrapMode: Text.Wrap; Layout.fillWidth: true; color: panel.colors.ink }
                GridLayout {
                    Layout.fillWidth: true; columns: detail.width < 760 ? 1 : 3
                    Repeater {
                        model: ["RCD 原始点位", "SCD 关联", "主站关联"]
                        delegate: Rectangle {
                            required property string modelData
                            required property int index
                            Layout.fillWidth: true; Layout.preferredWidth: 1; implicitHeight: 245
                            color: panel.colors.themeColor("#123d7a", "#f8fafc", "#181f27"); radius: 6
                            ColumnLayout {
                                anchors.fill: parent; anchors.margins: 14
                                Label { text: modelData; font.bold: true; color: panel.colors.ink }
                                TextArea {
                                    background: Rectangle { color: "transparent" }
                                    Layout.fillWidth: true; Layout.fillHeight: true
                                    readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText
                                    color: panel.colors.ink
                                    text: index === 0 ? "点号：" + (detail.point.point || "—") + "\n点名：" + (detail.point.name || "—") + "\n类型：" + (detail.point.type || "—") + "\nReference：\n" + (detail.point.rcd || "—")
                                        : index === 1 ? "IED：" + (detail.point.ied || "—") + "\nReference：\n" + (detail.point.scd || "未关联")
                                        : !detail.point.masterApplicable ? "本轮未纳入主站点表" : "点号：" + (detail.point.masterPoint || "未关联") + "\n点名：" + (detail.point.masterName || "未关联") + "\nIOA：" + (detail.point.ioa || "—")
                                }
                            }
                        }
                    }
                }
                TextArea {
                    background: Rectangle { color: "transparent" }
                    id: detailText
                    objectName: "txt_coherence_detail"
                    Layout.fillWidth: true; readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText
                    text: "说明：" + (detail.point.reason || "—") + (detail.point.issue ? "\n\n处理建议：核对文件版本、IED 名称、数据引用与关联关系，修正后重新导入并校验。" : "")
                    color: panel.colors.ink
                }
            }
        }
        TextEdit { id: copyText; visible: false; text: detail.point.detail || ""; textFormat: TextEdit.PlainText }
        footer: Ui.DialogFooter {
            colors: panel.colors
            Ui.Button { colors: panel.colors; text: "复制详情"; objectName: "btn_coherence_copy"; onClicked: { copyText.selectAll(); copyText.copy(); copyText.deselect() } }
            Ui.Button { colors: panel.colors; text: "关闭"; onClicked: detail.close() }
        }
    }
}
