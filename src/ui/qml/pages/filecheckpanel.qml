import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls" as Ui

ColumnLayout {
    id: panel
    objectName: "panel_filecheck"
    required property QtObject colors
    required property QtObject validation
    readonly property var records: validation.fileChecks
    property string sourceFilter: ""
    property string levelFilter: ""
    property string search: ""
    property int sortColumn: 0
    property bool ascending: true
    property var hiddenColumns: ({})
    property var widths: [85, 105, 190, 235, 155, 330, 300]
    readonly property var columns: ["级别", "文件类型", "检查项", "对象 / 点号", "行号 / 记录", "检查说明", "处理建议"]
    readonly property var keys: ["level", "source", "title", "object", "location", "description", "suggestion"]
    readonly property var levels: ["", "错误", "警告", "信息"]
    readonly property var sources: ["", "SCD", "RCD", "主站点表", "CIME", "引用关联"]
    readonly property real tableWidth: widths.reduce((sum, w, i) => sum + columnWidth(i), 0)
    readonly property var filteredRows: records.filter(r => (!sourceFilter || r.source === sourceFilter)
        && (!levelFilter || r.level === levelFilter)
        && (r.code + " " + keys.map(k => r[k]).join(" ")).toLowerCase().indexOf(search.trim().toLowerCase()) >= 0)
        .sort((a, b) => {
            const av = String(a[keys[sortColumn]]), bv = String(b[keys[sortColumn]])
            const order = sortColumn === 0 ? a.rank - b.rank
                : sortColumn === 4 && av !== "—" && bv !== "—" ? Number(av) - Number(bv) : av.localeCompare(bv)
            return (ascending ? order : -order)
        })
    onRecordsChanged: { if (detail.visible) detail.close() }
    function columnWidth(i) { return hiddenColumns[i] ? 0 : widths[i] }
    function resizeColumn(i, value) { const next = widths.slice(); next[i] = Math.max(64, Math.min(1000, value)); widths = next }
    function toggleColumn(i) {
        if (!hiddenColumns[i] && columns.length - Object.keys(hiddenColumns).length <= 1) return
        const next = Object.assign({}, hiddenColumns)
        if (next[i]) delete next[i]; else next[i] = true
        hiddenColumns = next
        table.contentX = Math.min(table.contentX, Math.max(0, tableWidth - table.width))
    }
    function clearFilters() { sourceFilter = ""; levelFilter = ""; search = "" }
    function cellText(record, column) {
        return column === 2 ? record.title + "\n" + record.code : String(record[keys[column]] || "—")
    }
    function copyTexts(record) { return keys.map((key, column) => cellText(record, column)) }
    Ui.TableCopyMenu { id: tableCopyMenu; colors: panel.colors }
    function tone(level) { return level === "错误" ? (colors.themeColor("#ff96a6", "#ce334d", "#ff889c")) : level === "警告" ? (colors.themeColor("#ffd082", "#c77800", "#ffae26")) : colors.muted }
    function openDetail(record) { detail.record = record; detail.open() }
    spacing: 8
    Flow {
        Layout.fillWidth: true; spacing: 8
        Repeater {
            model: panel.levels
            delegate: Ui.Button {
                id: countButton
                required property string modelData
                colors: panel.colors; flat: true; checkable: true
                checked: panel.levelFilter === modelData
                text: (modelData || "全部记录") + "  " + (panel.validation.completed ? panel.records.filter(r => !modelData || r.level === modelData).length : "—")
                contentItem: Label { text: countButton.text; color: panel.tone(countButton.modelData); verticalAlignment: Text.AlignVCenter }
                onClicked: panel.levelFilter = modelData
            }
        }
        Label { height: 40; verticalAlignment: Text.AlignVCenter; text: "信息不等于通过，过程日志不列入明细"; color: panel.colors.muted; font.pixelSize: 12 }
    }
    RowLayout {
        Layout.fillWidth: true
        Ui.Combo {
            colors: panel.colors; Layout.preferredWidth: 130
            model: panel.sources.map(s => s || "全部文件")
            currentIndex: panel.sources.indexOf(panel.sourceFilter)
            onActivated: panel.sourceFilter = panel.sources[currentIndex]
            Accessible.name: "文件类型"
        }
        Ui.Combo {
            colors: panel.colors; Layout.preferredWidth: 120
            model: panel.levels.map(s => s || "全部级别")
            currentIndex: panel.levels.indexOf(panel.levelFilter)
            onActivated: panel.levelFilter = panel.levels[currentIndex]
            Accessible.name: "检查级别"
        }
        Ui.Field {
            colors: panel.colors; Layout.fillWidth: true; Layout.minimumWidth: 60
            objectName: "le_filecheck_search"
            placeholderText: "搜索检查项、规则编号、对象或说明"
            text: panel.search; onTextEdited: panel.search = text
        }
        Ui.Button { colors: panel.colors; text: "清空筛选"; onClicked: panel.clearFilters() }
        Ui.Button { colors: panel.colors; text: "显示列"; onClicked: columnMenu.popup() }
    }
    Ui.Menu {
        colors: panel.colors
        id: columnMenu
        objectName: "menu_filecheck_columns"
        title: "显示列"
        palette.window: panel.colors.surface; palette.text: panel.colors.ink
        Instantiator {
            model: panel.columns
            delegate: Ui.MenuItem {
                colors: panel.colors
                required property int index
                required property string modelData
                objectName: "menu_filecheck_column_" + index
                text: modelData; checkable: true; checked: !panel.hiddenColumns[index]
                enabled: panel.hiddenColumns[index] === true || panel.columns.length - Object.keys(panel.hiddenColumns).length > 1
                onTriggered: panel.toggleColumn(index)
            }
            onObjectAdded: (index, object) => columnMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => columnMenu.removeItem(object)
        }
        Ui.MenuSeparator { colors: panel.colors }
        Ui.MenuItem { colors: panel.colors; text: "显示全部列"; objectName: "menu_filecheck_columns_all"; onTriggered: panel.hiddenColumns = ({}) }
    }
    Item {
        id: header
        objectName: "header_filecheck"
        Layout.fillWidth: true; implicitHeight: 36; clip: true
        Row {
            x: -table.contentX
            Repeater {
                model: panel.columns
                delegate: Rectangle {
                    id: headerCell
                    required property int index
                    required property string modelData
                    visible: !panel.hiddenColumns[index]
                    width: panel.columnWidth(index); height: 36
                    color: panel.colors.themeColor("#123d7a", "#f8fafc", "#181f27")
                    Ui.Button {
                        colors: panel.colors; flat: true; width: parent.width; height: 36
                        leftPadding: 8; rightPadding: 8; font.pixelSize: 12
                        text: headerCell.modelData + (panel.sortColumn === headerCell.index ? (panel.ascending ? " ↑" : " ↓") : "")
                        onClicked: { panel.ascending = panel.sortColumn === headerCell.index ? !panel.ascending : true; panel.sortColumn = headerCell.index }
                    }
                    Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: panel.colors.edge }
                    MouseArea {
                        id: resizeHandle
                        objectName: "drag_filecheck_column_" + headerCell.index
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
                        onPositionChanged: mouse => { if (pressed) panel.resizeColumn(headerCell.index, startWidth + mapToItem(null, mouse.x, mouse.y).x - startX) }
                    }
                }
            }
        }
        TapHandler { acceptedButtons: Qt.RightButton; onTapped: eventPoint => columnMenu.popup(header, eventPoint.position.x, eventPoint.position.y) }
    }
    ListView {
        id: table
        objectName: "lsv_filecheck_results"
        Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 100
        clip: true; model: panel.filteredRows; contentWidth: panel.tableWidth
        flickableDirection: Flickable.AutoFlickDirection
        ScrollBar.vertical: Ui.ScrollBar { colors: panel.colors }
        ScrollBar.horizontal: Ui.ScrollBar { colors: panel.colors }
        delegate: Rectangle {
            id: recordRow
            required property var modelData
            required property int index
            width: panel.tableWidth; height: 52
            color: index % 2 ? (panel.colors.themeColor("#123d7a", "#f6f8fb", "#181f27")) : panel.colors.surface
            activeFocusOnTab: true
            Keys.onReturnPressed: panel.openDetail(modelData)
            TapHandler { onDoubleTapped: panel.openDetail(recordRow.modelData) }
            Row {
                Repeater {
                    model: panel.keys
                    delegate: Item {
                        id: cell
                        required property int index
                        required property string modelData
                        width: panel.columnWidth(index); height: 52; visible: !panel.hiddenColumns[index]
                        Ui.TableCopyHandler { copyMenu: tableCopyMenu; cellText: panel.cellText(recordRow.modelData, cell.index); rowProvider: () => panel.copyTexts(recordRow.modelData) }
                        Label {
                            anchors.fill: parent; leftPadding: 10; rightPadding: 10
                            visible: cell.index !== 2
                            text: recordRow.modelData[cell.modelData] || "—"
                            textFormat: Text.PlainText; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter
                            color: cell.index === 0 ? panel.tone(recordRow.modelData.level) : panel.colors.ink
                            font.pixelSize: 12
                            ToolTip.visible: hover.hovered && truncated; ToolTip.text: text
                            HoverHandler { id: hover }
                        }
                        Ui.Button {
                            colors: panel.colors; flat: true
                            objectName: cell.index === 2 ? "btn_filecheck_detail" : ""
                            visible: cell.index === 2; anchors.fill: parent
                            text: recordRow.modelData.title
                            contentItem: Column {
                                Label { width: parent.width; text: recordRow.modelData.title; textFormat: Text.PlainText; elide: Text.ElideRight; color: panel.colors.accent; font.pixelSize: 12 }
                                Label { text: recordRow.modelData.code; color: panel.colors.muted; font.pixelSize: 10 }
                            }
                            onClicked: panel.openDetail(recordRow.modelData)
                        }
                    }
                }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: panel.colors.edge }
        }
        Label {
            anchors.centerIn: parent; color: panel.colors.muted
            visible: table.count === 0
            text: panel.validation.running ? "正在校验…" : !panel.validation.completed ? "完成校验后显示文件检查明细" : !panel.records.length ? "本次校验没有文件检查记录" : "没有符合条件的检查记录，请调整筛选"
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Label { text: "显示 " + panel.filteredRows.length + " / " + panel.records.length + " 条检查记录"; color: panel.colors.muted }
        Item { Layout.fillWidth: true }
        Label { Layout.fillWidth: true; text: "点击检查项查看详情 · 表头排序、调宽及右键显隐列"; horizontalAlignment: Text.AlignRight; elide: Text.ElideRight; font.pixelSize: 12; color: panel.colors.muted }
    }
    Ui.ThemedDialog {
        id: detail
        colors: panel.colors
        objectName: "dlg_filecheck_detail"
        property var record: ({})
        parent: Overlay.overlay; anchors.centerIn: parent
        width: Math.min(860, parent.width - 40); height: Math.min(540, parent.height - 40)
        title: (record.code || "") + " · " + (record.title || "")
        modal: true
        contentItem: ScrollView {
            clip: true
            TextArea {
                background: Rectangle { color: "transparent" }
                id: detailText
                objectName: "txt_filecheck_detail"
                text: detail.record.detail || ""; textFormat: TextEdit.PlainText
                readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap; color: panel.colors.ink
            }
        }
        footer: Ui.DialogFooter {
            colors: panel.colors
            Ui.Button { colors: panel.colors; text: "复制详情"; objectName: "btn_filecheck_copy"; onClicked: { detailText.selectAll(); detailText.copy(); detailText.deselect() } }
            Ui.Button { colors: panel.colors; text: "关闭"; onClicked: detail.close() }
        }
    }
}
