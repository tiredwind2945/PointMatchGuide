import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "." as Ui
ColumnLayout {
    id: panel
    required property QtObject colors
    required property var tableModel
    property int choiceColumn: -1
    property bool editable: false
    property var widths: []
    signal rowClicked(int row, int column)
    signal rowDoubleClicked(int row, int column)
    signal choiceSelected(int row, int choice)
    spacing: 0
    HorizontalHeaderView {
        syncView: table
        Layout.fillWidth: true
        clip: true
        resizableColumns: true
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
        columnWidthProvider: function(column) { return table.explicitColumnWidth(column) > 0 ? table.explicitColumnWidth(column) : (panel.widths[column] || 180) }
        rowHeightProvider: function(row) { return 44 }
        ScrollBar.vertical: Ui.ScrollBar { colors: panel.colors }
        ScrollBar.horizontal: Ui.ScrollBar { colors: panel.colors }
        delegate: Rectangle {
            required property int row
            required property int column
            required property var display
            required property var choices
            required property int choice
            required property bool choiceEnabled
            implicitWidth: 180; implicitHeight: 44
            color: row % 2 ? (panel.colors.themeColor("#1a315f", "#f6f8fb", "#151c23")) : panel.colors.surface
            Label {
                anchors.fill: parent; anchors.margins: 8
                visible: column !== panel.choiceColumn || choices.length === 0
                text: display; elide: Text.ElideRight; color: panel.colors.ink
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
                colors: panel.colors
                anchors.fill: parent; anchors.margins: 4
                visible: column === panel.choiceColumn && choices.length > 0
                enabled: panel.editable && choiceEnabled
                model: choices; textRole: "text"; currentIndex: choice
                onActivated: panel.choiceSelected(row,currentIndex)
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: panel.colors.edge }
        }
        Label { anchors.centerIn: parent; visible: table.rows === 0; text: "暂无符合条件的点位"; color: panel.colors.muted }
    }
}
