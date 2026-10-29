// Ported from PowerCommTools: src/qml/components/AppScrollBar.qml
import QtQuick
import QtQuick.Controls
import "."

ScrollBar {
    id: control
    padding: 2
    minimumSize: 0.08
    implicitWidth: horizontal ? 100 : 10
    implicitHeight: horizontal ? 10 : 100
    contentItem: Rectangle {
        implicitWidth: 6
        implicitHeight: 6
        radius: 3
        color: control.pressed ? Theme.accent : control.hovered ? Theme.scrollbarHover : Theme.scrollbarIdle
        opacity: control.size < 1 && control.enabled ? 1 : 0
    }
    background: Rectangle {
        radius: 5
        color: control.hovered || control.pressed ? Theme.surfaceBlue : "transparent"
    }
}
