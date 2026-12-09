import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "." as Ui
ColumnLayout {
    id: panel
    required property QtObject colors
    required property var tableModel
    property int choiceColumn: -1
    property int statusColumn: -1
    property int availabilityColumn: 1
    property bool availabilityIndicators: true
    property bool statusIcons: false
    property string highlightedKey: ""
    property int selectedRow: -1
    property real choicePopupWidth: 0
    property bool editable: false
    property string emptyText: "暂无符合条件的点位"
    property var widths: []
    property int frozenColumnCount: 0
    property var defaultHiddenColumns: ({})
    property var alwaysVisibleColumns: []
    property var hiddenColumns: Object.assign({}, defaultHiddenColumns)
    readonly property int rowHeight: 44
    readonly property real frozenWidth: {
        let width = 0
        for (let column = 0; column < Math.min(frozenColumnCount, table.columns); ++column)
            if (!isColumnHidden(column)) width += widths[column] || 180
        return width
    }
    readonly property bool hasScrollableColumns: {
        for (let column = Math.max(0, frozenColumnCount); column < table.columns; ++column)
            if (!isColumnHidden(column)) return true
        return false
    }
    readonly property real contentHeight: headers.implicitHeight + Math.max(1, table.rows) * rowHeight + horizontalScrollBar.implicitHeight
    readonly property int visibleColumnCount: {
        let count = 0
        for (let column = 0; column < header.columns; ++column)
            if (!isColumnHidden(column)) ++count
        return count
    }
    readonly property int availabilityMarkerColumn: {
        if (!availabilityIndicators) return -1
        if (availabilityColumn >= 0 && availabilityColumn < table.columns
                && !isColumnHidden(availabilityColumn) && availabilityColumn !== choiceColumn
                && (availabilityColumn < frozenColumnCount || table.rightColumn < 0
                    || (availabilityColumn >= table.leftColumn && availabilityColumn <= table.rightColumn)))
            return availabilityColumn
        for (let column = 0; column < table.columns; ++column)
            if (!isColumnHidden(column) && column !== choiceColumn
                    && (column < frozenColumnCount || column >= table.leftColumn)) return column
        return -1
    }
    signal rowClicked(int row, int column)
    signal rowDoubleClicked(int row, int column)
    signal choiceSelected(int row, int choice)
    spacing: 0
    function statusTone(status) {
        if (statusIcons && status === "BLOCKED") return "disabled"
        if (statusIcons && status === "SENDING") return "progress"
        if (statusIcons && ["AUTO_INCOMPLETE", "AUTO_UNKNOWN"].includes(status)) return "warning"
        if (["UPDATED", "COMPLETED", "ACCEPTED", "PASS"].includes(status)) return "success"
        if (["PAUSED", "CANCELLED", "PARTIAL", "UNKNOWN", "UNAVAILABLE"].includes(status)) return "warning"
        if (["UNMAPPED", "AMBIGUOUS", "INVALID_VALUE", "SEND_FAILED", "TIMEOUT", "INTERRUPTED", "FAILED", "FAIL", "SKIP"].includes(status))
            return "failure"
        return ""
    }
    function statusIconSource(status) {
        const icons = {BLOCKED: "circlex", UNTESTED: "circledashed", SENDING: "loadercircle",
                       PASS: "circlecheck", FAIL: "trianglealert", AUTO_INCOMPLETE: "circleminus",
                       AUTO_UNKNOWN: "circlequestion"}
        return icons[status] ? "qrc:/qml/assets/mode/icons/" + icons[status] + ".svg" : ""
    }
    function isColumnHidden(column) {
        return !alwaysVisibleColumns.includes(column) && !!hiddenColumns[column]
    }
    function toggleColumn(column) {
        if (column < 0 || column >= header.columns
                || alwaysVisibleColumns.includes(column)
                || (!isColumnHidden(column) && visibleColumnCount <= 1)) return
        const next = Object.assign({}, hiddenColumns)
        if (next[column]) delete next[column]
        else next[column] = true
        hiddenColumns = next
    }
    function revealRow(row) {
        if (row >= 0 && row < table.rows)
            table.positionViewAtRow(row, TableView.AlignVCenter)
    }
    function openColumnMenu(anchor) {
        const owner = anchor || panel
        columnMenu.popup(owner, 0, anchor ? anchor.height : 0)
    }
    function updateColumnLayout() {
        Qt.callLater(function() {
            table.forceLayout()
            header.forceLayout()
            if (frozenTable.visible) {
                frozenTable.forceLayout()
                frozenHeader.forceLayout()
                frozenTable.contentX = 0
            }
            table.contentX = Math.min(table.contentX, Math.max(0, table.contentWidth - table.width))
        })
    }
    function rememberFrozenWidths() {
        const next = widths.slice()
        let changed = false
        for (let column = 0; column < Math.min(frozenColumnCount, frozenTable.columns); ++column) {
            const width = frozenTable.explicitColumnWidth(column)
            if (width > 0 && Math.abs((next[column] || 180) - width) > 0.5) {
                next[column] = width
                changed = true
            }
        }
        if (changed) widths = next
    }
    onHiddenColumnsChanged: updateColumnLayout()
    onAlwaysVisibleColumnsChanged: updateColumnLayout()
    onFrozenColumnCountChanged: updateColumnLayout()
    onWidthsChanged: updateColumnLayout()
    onHighlightedKeyChanged: if (highlightedKey === "") selectedRow = -1
    onDefaultHiddenColumnsChanged: hiddenColumns = Object.assign({}, defaultHiddenColumns)
    onTableModelChanged: hiddenColumns = Object.assign({}, defaultHiddenColumns)
    Ui.TableCopyMenu { id: tableCopyMenu; colors: panel.colors }
    Ui.Menu {
        id: columnMenu
        objectName: "menu_mode_columns"
        colors: panel.colors
        title: "显示列"
        Instantiator {
            model: Math.max(0, header.columns)
            delegate: Ui.MenuItem {
                required property int index
                objectName: "menu_mode_column_" + index
                colors: panel.colors
                text: panel.tableModel.headerData(index, Qt.Horizontal, Qt.DisplayRole)
                checkable: true
                checked: !panel.isColumnHidden(index)
                enabled: !panel.alwaysVisibleColumns.includes(index)
                    && (panel.isColumnHidden(index) || panel.visibleColumnCount > 1)
                onTriggered: panel.toggleColumn(index)
            }
            onObjectAdded: (index, object) => columnMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => columnMenu.removeItem(object)
        }
        Ui.MenuSeparator { colors: panel.colors }
        Ui.MenuItem {
            objectName: "menu_mode_columns_all"
            colors: panel.colors
            text: "显示全部列"
            onTriggered: panel.hiddenColumns = ({})
        }
    }
    Component {
        id: headerDelegate
        Rectangle {
            required property var display
            implicitWidth: 180; implicitHeight: 42
            color: panel.colors.themeColor("#123d7a", "#f8fafc", "#181f27")
            border.color: panel.colors.edge
            Label { anchors.fill: parent; anchors.margins: 8; text: display; elide: Text.ElideRight; color: panel.colors.muted; verticalAlignment: Text.AlignVCenter }
        }
    }
    Component {
        id: cellDelegate
        Rectangle {
            required property int row
            required property int column
            required property var display
            required property string pointKey
            required property string pointStatus
            required property var choices
            required property int choice
            required property bool choiceEnabled
            required property string pointAvailability
            required property string availabilityReason
            required property string pointStatusDetail
            readonly property bool blocked: pointAvailability === "BLOCKED"
            readonly property bool waiting: pointAvailability === "WAITING"
            readonly property string availabilityText: blocked ? "不可执行" : waiting ? "待就绪" : ""
            readonly property bool hasAvailabilityMark: (blocked || waiting) && column === panel.availabilityMarkerColumn
            readonly property bool hasStatusIcon: panel.statusIcons && column === panel.statusColumn
                && panel.statusIconSource(pointStatus).length > 0
            readonly property string tone: column === panel.statusColumn
                ? blocked && ["UNMAPPED", "UNAVAILABLE"].includes(pointStatus) ? "warning" : panel.statusTone(pointStatus) : ""
            readonly property bool highlighted: panel.highlightedKey !== "" && pointKey === panel.highlightedKey
            readonly property bool selected: highlighted && row === panel.selectedRow
            readonly property string currentChoiceText: choiceControl.displayText
            HoverHandler {
                id: choiceHover
                enabled: column === panel.choiceColumn && choices.length > 0
            }
            ToolTip.visible: choiceHover.hovered && !choiceControl.popup.visible
                && (currentChoiceText.length > 0 || availabilityReason.length > 0)
            ToolTip.delay: 600
            ToolTip.text: currentChoiceText + (availabilityReason.length ? "\n" + availabilityText + "：" + availabilityReason : "")
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: eventPoint => {
                    const cells = tableCopyMenu.modelRowTexts(panel.tableModel, row)
                    if (panel.choiceColumn >= 0 && choices.length > 0) {
                        // An async selection write may leave the displayed option ahead of the model.
                        const choiceView = panel.choiceColumn < panel.frozenColumnCount ? frozenTable : table
                        const choiceCell = choiceView.itemAtCell(Qt.point(panel.choiceColumn, row))
                        cells[panel.choiceColumn] = choiceCell ? choiceCell.currentChoiceText
                            : choice >= 0 && choice < choices.length ? choices[choice].text : "未选择"
                    }
                    tableCopyMenu.openCell(parent, eventPoint.position, cells[column], cells)
                }
            }
            objectName: column === panel.statusColumn ? "cell_mode_status_" + row : ""
            implicitWidth: 180; implicitHeight: panel.rowHeight
            color: tone === "success" ? panel.colors.themeColor("#174d43", "#e9f7ef", "#183629")
                : tone === "failure" ? panel.colors.themeColor("#5d2236", "#fdebec", "#452329")
                : tone === "warning" ? panel.colors.themeColor("#54431c", "#fff4d8", "#42351a")
                : tone === "disabled" ? panel.colors.themeColor("#2c3b50", "#eef1f5", "#272e36")
                : tone === "progress" ? panel.colors.themeColor("#1c4777", "#eaf3ff", "#203950")
                : selected ? panel.colors.themeColor("#20588f", "#c8e0ff", "#244b70")
                : highlighted ? panel.colors.themeColor("#1b497e", "#e8f2ff", "#203851")
                : panel.availabilityIndicators && blocked ? panel.colors.themeColor("#393521", "#fff9ed", "#302b20")
                : panel.availabilityIndicators && waiting ? panel.colors.themeColor("#203454", "#f3f7fb", "#1c2630")
                : row % 2 ? panel.colors.themeColor("#1a315f", "#f6f8fb", "#151c23") : panel.colors.surface
            Image {
                id: statusIcon
                objectName: "img_mode_status_" + row
                anchors.left: parent.left; anchors.leftMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                width: 18; height: 18
                visible: parent.hasStatusIcon
                source: visible ? panel.statusIconSource(pointStatus) : ""
                sourceSize.width: 18; sourceSize.height: 18
                RotationAnimator on rotation {
                    from: 0; to: 360; duration: 1200; loops: Animation.Infinite
                    running: statusIcon.visible && panel.visible && pointStatus === "SENDING"
                }
            }
            Label {
                anchors.fill: parent; anchors.margins: 8
                anchors.leftMargin: parent.hasStatusIcon ? 36 : 8
                anchors.rightMargin: parent.hasAvailabilityMark ? availabilityBadge.width + 16 : 8
                visible: column !== panel.choiceColumn || choices.length === 0
                text: display ?? ""; elide: Text.ElideRight
                font.bold: selected
                color: tone === "success" ? panel.colors.themeColor("#a6f0cc", "#176236", "#88d9ae")
                    : tone === "failure" ? panel.colors.themeColor("#ffc5ce", "#a3293b", "#ffb8c2")
                    : tone === "warning" ? panel.colors.themeColor("#ffe1a3", "#7a4a00", "#ffd17c")
                    : tone === "disabled" ? panel.colors.muted
                    : tone === "progress" ? panel.colors.themeColor("#b9d9ff", "#245da0", "#a9d1f6")
                    : panel.colors.ink
                verticalAlignment: Text.AlignVCenter
                Accessible.name: String(display)
                Accessible.description: column === panel.statusColumn ? pointStatusDetail
                    : panel.availabilityIndicators ? availabilityReason : ""
            }
            Rectangle {
                id: availabilityBadge
                objectName: "badge_mode_availability_" + row + "_" + column
                anchors.right: parent.right; anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(badgeText.implicitWidth + 12, Math.max(0, parent.width - 16)); height: 24
                visible: parent.hasAvailabilityMark
                radius: 4
                color: blocked ? panel.colors.themeColor("#54431c", "#fff0c7", "#42351a")
                    : panel.colors.themeColor("#284361", "#e2ebf4", "#293a4a")
                Accessible.role: Accessible.StaticText
                Accessible.name: availabilityText
                Accessible.description: availabilityReason
                Label {
                    id: badgeText
                    anchors.fill: parent; anchors.margins: 4
                    text: blocked ? "! 不可执行" : "待就绪"
                    font.pixelSize: 11; elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                    color: blocked ? panel.colors.themeColor("#ffe1a3", "#7a4a00", "#ffd17c") : panel.colors.muted
                }
            }
            MouseArea {
                anchors.fill: parent
                enabled: column !== panel.choiceColumn || choices.length === 0
                hoverEnabled: true
                onClicked: panel.rowClicked(row,column)
                onDoubleClicked: panel.rowDoubleClicked(row,column)
                readonly property string condition: column === panel.statusColumn ? pointStatusDetail
                    : panel.availabilityIndicators ? availabilityReason : ""
                ToolTip.visible: containsMouse && (String(display).length > 0 || condition.length > 0)
                ToolTip.text: String(display) + (condition.length ? "\n" + (panel.availabilityIndicators ? availabilityText + "：" : "") + condition : "")
            }
            Ui.Combo {
                id: choiceControl
                colors: panel.colors
                anchors.fill: parent; anchors.margins: 4
                visible: column === panel.choiceColumn && choices.length > 0
                enabled: panel.editable && choiceEnabled
                popupPreferredWidth: panel.choicePopupWidth > 0 ? panel.choicePopupWidth : width
                model: choices; textRole: "text"; currentIndex: choice
                displayText: currentIndex >= 0 && currentIndex < count ? currentText : "未选择"
                Accessible.name: displayText
                onActivated: panel.choiceSelected(row,currentIndex)
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: panel.colors.edge }
            Rectangle {
                anchors.top: parent.top
                width: parent.width; height: selected ? 3 : 2
                color: panel.colors.accent
                visible: highlighted
            }
            Rectangle {
                anchors.left: parent.left
                width: 4; height: parent.height
                color: panel.colors.accent
                visible: selected && column === 0
            }
        }
    }
    RowLayout {
        id: headers
        Layout.fillWidth: true
        spacing: 0
        HorizontalHeaderView {
            id: frozenHeader
            objectName: "header_mode_frozen_points"
            visible: panel.frozenWidth > 0
            Layout.preferredWidth: panel.frozenWidth
            Layout.minimumWidth: panel.frozenWidth
            Layout.maximumWidth: panel.frozenWidth
            syncView: visible ? frozenTable : null
            clip: true
            resizableColumns: true
            delegate: headerDelegate
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: eventPoint => columnMenu.popup(frozenHeader, eventPoint.position.x, eventPoint.position.y)
            }
        }
        HorizontalHeaderView {
            id: header
            objectName: "header_mode_points"
            syncView: table
            Layout.fillWidth: true
            clip: true
            resizableColumns: true
            delegate: headerDelegate
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: eventPoint => columnMenu.popup(header, eventPoint.position.x, eventPoint.position.y)
            }
        }
    }
    Item {
        id: tableViewport
        Layout.fillWidth: true; Layout.fillHeight: true
        RowLayout {
            anchors.fill: parent
            spacing: 0
            TableView {
                id: frozenTable
                objectName: "tbv_mode_frozen_points"
                visible: panel.frozenWidth > 0
                Layout.preferredWidth: panel.frozenWidth
                Layout.minimumWidth: panel.frozenWidth
                Layout.maximumWidth: panel.frozenWidth
                Layout.fillHeight: true
                model: panel.frozenColumnCount > 0 ? panel.tableModel : null
                syncView: visible ? table : null
                syncDirection: Qt.Vertical
                flickableDirection: Flickable.VerticalFlick
                clip: true
                onLayoutChanged: panel.rememberFrozenWidths()
                columnWidthProvider: function(column) {
                    return column < panel.frozenColumnCount && !panel.isColumnHidden(column)
                        ? (frozenTable.explicitColumnWidth(column) > 0 ? frozenTable.explicitColumnWidth(column)
                            : panel.widths[column] || 180) : 0
                }
                delegate: cellDelegate
            }
            TableView {
                id: table
                objectName: "tbv_mode_points"
                Layout.fillWidth: true; Layout.fillHeight: true
                model: panel.tableModel
                clip: true
                columnWidthProvider: function(column) {
                    if (column < panel.frozenColumnCount || panel.isColumnHidden(column)) return 0
                    return table.explicitColumnWidth(column) > 0 ? table.explicitColumnWidth(column) : (panel.widths[column] || 180)
                }
                rowHeightProvider: function(row) { return panel.rowHeight }
                // Fixed row heights give an exact extent, including model resets
                // and layouts where only frozen columns remain visible.
                contentHeight: rows * panel.rowHeight
                ScrollBar.vertical: Ui.ScrollBar {
                    objectName: "scb_mode_points_vertical"
                    colors: panel.colors
                }
                ScrollBar.horizontal: Ui.ScrollBar {
                    id: horizontalScrollBar
                    objectName: "scb_mode_points_horizontal"
                    colors: panel.colors
                }
                delegate: cellDelegate
            }
        }
        Label {
            objectName: "lbl_mode_empty"
            anchors.centerIn: parent
            visible: table.rows === 0
            text: panel.emptyText
            color: panel.colors.muted
        }
    }
}
