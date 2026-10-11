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
    property string highlightedKey: ""
    property int selectedRow: -1
    property real choicePopupWidth: 0
    property bool editable: false
    property var widths: []
    property var defaultHiddenColumns: ({})
    property var hiddenColumns: Object.assign({}, defaultHiddenColumns)
    readonly property int rowHeight: 44
    readonly property real contentHeight: header.implicitHeight + Math.max(1, table.rows) * rowHeight + horizontalScrollBar.implicitHeight
    readonly property int visibleColumnCount: {
        let count = 0
        for (let column = 0; column < header.columns; ++column)
            if (!hiddenColumns[column]) ++count
        return count
    }
    signal rowClicked(int row, int column)
    signal rowDoubleClicked(int row, int column)
    signal choiceSelected(int row, int choice)
    spacing: 0
    function statusTone(status) {
        if (status === "UPDATED") return "success"
        if (status === "PAUSED" || status === "CANCELLED") return "warning"
        if (["UNMAPPED", "AMBIGUOUS", "INVALID_VALUE", "SEND_FAILED", "TIMEOUT", "INTERRUPTED"].includes(status))
            return "failure"
        return ""
    }
    function toggleColumn(column) {
        if (column < 0 || column >= header.columns
                || (!hiddenColumns[column] && visibleColumnCount <= 1)) return
        const next = Object.assign({}, hiddenColumns)
        if (next[column]) delete next[column]
        else next[column] = true
        hiddenColumns = next
    }
    function revealRow(row) {
        if (row >= 0 && row < table.rows)
            table.positionViewAtRow(row, TableView.AlignVCenter)
    }
    function updateColumnLayout() {
        Qt.callLater(function() {
            table.forceLayout()
            header.forceLayout()
            table.contentX = Math.min(table.contentX, Math.max(0, table.contentWidth - table.width))
        })
    }
    onHiddenColumnsChanged: updateColumnLayout()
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
                checked: !panel.hiddenColumns[index]
                enabled: panel.hiddenColumns[index] === true || panel.visibleColumnCount > 1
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
    HorizontalHeaderView {
        id: header
        objectName: "header_mode_points"
        syncView: table
        Layout.fillWidth: true
        clip: true
        resizableColumns: true
        TapHandler {
            acceptedButtons: Qt.RightButton
            onTapped: eventPoint => columnMenu.popup(header, eventPoint.position.x, eventPoint.position.y)
        }
        delegate: Rectangle {
            required property var display
            implicitWidth: 180; implicitHeight: 42
            color: panel.colors.themeColor("#123d7a", "#f8fafc", "#181f27")
            border.color: panel.colors.edge
            Label { anchors.fill: parent; anchors.margins: 8; text: display; elide: Text.ElideRight; color: panel.colors.muted; verticalAlignment: Text.AlignVCenter }
        }
    }
    TableView {
        id: table
        objectName: "tbv_mode_points"
        Layout.fillWidth: true; Layout.fillHeight: true
        model: panel.tableModel
        clip: true
        columnWidthProvider: function(column) {
            if (panel.hiddenColumns[column]) return 0
            return table.explicitColumnWidth(column) > 0 ? table.explicitColumnWidth(column) : (panel.widths[column] || 180)
        }
        rowHeightProvider: function(row) { return panel.rowHeight }
        ScrollBar.vertical: Ui.ScrollBar { colors: panel.colors }
        ScrollBar.horizontal: Ui.ScrollBar { id: horizontalScrollBar; colors: panel.colors }
        delegate: Rectangle {
            required property int row
            required property int column
            required property var display
            required property string pointKey
            required property string pointStatus
            required property var choices
            required property int choice
            required property bool choiceEnabled
            readonly property string tone: column === panel.statusColumn ? panel.statusTone(pointStatus) : ""
            readonly property bool highlighted: panel.highlightedKey !== "" && pointKey === panel.highlightedKey
            readonly property bool selected: highlighted && row === panel.selectedRow
            readonly property string currentChoiceText: choiceControl.currentText
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: eventPoint => {
                    const cells = tableCopyMenu.modelRowTexts(panel.tableModel, row)
                    if (panel.choiceColumn >= 0 && choices.length > 0) {
                        // An async selection write may leave the displayed option ahead of the model.
                        const choiceCell = table.itemAtCell(Qt.point(panel.choiceColumn, row))
                        cells[panel.choiceColumn] = choiceCell ? choiceCell.currentChoiceText
                            : choice >= 0 && choice < choices.length ? choices[choice].text : ""
                    }
                    tableCopyMenu.openCell(parent, eventPoint.position, cells[column], cells)
                }
            }
            objectName: column === panel.statusColumn ? "cell_mode_status_" + row : ""
            implicitWidth: 180; implicitHeight: panel.rowHeight
            color: tone === "success" ? panel.colors.themeColor("#174d43", "#e9f7ef", "#183629")
                : tone === "failure" ? panel.colors.themeColor("#5d2236", "#fdebec", "#452329")
                : tone === "warning" ? panel.colors.themeColor("#54431c", "#fff4d8", "#42351a")
                : selected ? panel.colors.themeColor("#20588f", "#c8e0ff", "#244b70")
                : highlighted ? panel.colors.themeColor("#1b497e", "#e8f2ff", "#203851")
                : row % 2 ? panel.colors.themeColor("#1a315f", "#f6f8fb", "#151c23") : panel.colors.surface
            Label {
                anchors.fill: parent; anchors.margins: 8
                visible: column !== panel.choiceColumn || choices.length === 0
                text: display; elide: Text.ElideRight
                font.bold: selected
                color: tone === "success" ? panel.colors.themeColor("#a6f0cc", "#176236", "#88d9ae")
                    : tone === "failure" ? panel.colors.themeColor("#ffc5ce", "#a3293b", "#ffb8c2")
                    : tone === "warning" ? panel.colors.themeColor("#ffe1a3", "#7a4a00", "#ffd17c")
                    : panel.colors.ink
                verticalAlignment: Text.AlignVCenter
            }
            MouseArea {
                anchors.fill: parent
                enabled: column !== panel.choiceColumn || choices.length === 0
                hoverEnabled: true
                onClicked: panel.rowClicked(row,column)
                onDoubleClicked: panel.rowDoubleClicked(row,column)
                ToolTip.visible: containsMouse && String(display).length > 0
                ToolTip.text: String(display)
            }
            Ui.Combo {
                id: choiceControl
                colors: panel.colors
                anchors.fill: parent; anchors.margins: 4
                visible: column === panel.choiceColumn && choices.length > 0
                enabled: panel.editable && choiceEnabled
                popupPreferredWidth: panel.choicePopupWidth > 0 ? panel.choicePopupWidth : width
                model: choices; textRole: "text"; currentIndex: choice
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
    Label {
        objectName: "lbl_mode_empty"
        parent: table
        anchors.centerIn: parent
        visible: table.rows === 0
        text: "暂无符合条件的点位"
        color: panel.colors.muted
    }
}
