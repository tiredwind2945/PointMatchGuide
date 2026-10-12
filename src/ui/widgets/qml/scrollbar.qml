import QtQuick
import QtQuick.Controls as Controls

Controls.ScrollBar {
    id: control
    required property QtObject colors
    padding: 2
    minimumSize: 0.08
    hoverEnabled: true
    // Transparent bars still receive mouse input and can cover nested table bars.
    visible: policy === Controls.ScrollBar.AlwaysOn
        || (policy === Controls.ScrollBar.AsNeeded && size < 1)
    implicitWidth: horizontal ? 100 : 10
    implicitHeight: horizontal ? 10 : 100
    contentItem: Rectangle {
        implicitWidth: 6
        implicitHeight: 6
        radius: 3
        color: control.pressed ? control.colors.accent : control.colors.muted
        opacity: control.size < 1 && control.enabled ? (control.hovered || control.pressed ? 0.85 : 0.45) : 0
    }
    background: Rectangle {
        radius: 5
        color: control.hovered || control.pressed ? control.colors.edge : "transparent"
    }
}
