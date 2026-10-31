import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Control {
    id: toolbar
    required property QtObject colors
    property alias executionContent: executionSlot.data
    property alias displayContent: displaySlot.data
    property alias contextContent: contextSlot.data
    property bool singleRow: true
    readonly property bool stacked: !singleRow && availableWidth < executionSlot.implicitWidth + displaySlot.implicitWidth + groups.columnSpacing
    padding: 12
    topPadding: 10; bottomPadding: 10
    implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
    implicitHeight: Math.max(64, contentItem.implicitHeight + topPadding + bottomPadding)
    background: Rectangle {
        radius: 8; color: toolbar.colors.surface; border.color: toolbar.colors.edge
    }
    contentItem: ColumnLayout {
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
                Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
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
}
