import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: toolbar
    property alias executionContent: executionSlot.data
    property alias displayContent: displaySlot.data
    property alias contextContent: contextSlot.data
    property bool singleRow: true
    readonly property bool stacked: !singleRow && width < executionSlot.implicitWidth + displaySlot.implicitWidth + groups.columnSpacing
    spacing: 8

    GridLayout {
        id: groups
        Layout.fillWidth: true
        columns: toolbar.stacked ? 1 : 2
        columnSpacing: 8
        rowSpacing: 8
        RowLayout {
            id: executionSlot
            Layout.fillWidth: true
            Layout.maximumWidth: implicitWidth
            Layout.alignment: Qt.AlignLeft | Qt.AlignTop
            spacing: 16
        }
        RowLayout {
            id: displaySlot
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignRight | Qt.AlignTop
            spacing: 12
        }
    }
    RowLayout {
        id: contextSlot
        Layout.fillWidth: true
        visible: children.length > 0
        spacing: 12
    }
}
