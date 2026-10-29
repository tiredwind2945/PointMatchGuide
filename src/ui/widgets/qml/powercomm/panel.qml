// Ported from PowerCommTools: src/qml/components/Panel.qml
import QtQuick
import "."

Rectangle {
    id: root
    default property alias content: contentItem.data
    property int contentPadding: 16
    property bool flat: false

    color: Theme.surface
    radius: flat ? 0 : Theme.radius
    border.color: Theme.border
    border.width: flat ? 0 : 1

    Rectangle {
        visible: !root.flat
        z: -1
        anchors.fill: parent
        anchors.topMargin: 3
        anchors.leftMargin: 1
        anchors.rightMargin: -1
        anchors.bottomMargin: -3
        radius: parent.radius
        color: Theme.accentDark
        opacity: 0.045
    }

    Item {
        id: contentItem
        anchors.fill: parent
        anchors.margins: root.contentPadding
    }
}
