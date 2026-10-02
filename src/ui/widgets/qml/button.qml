import QtQuick
import QtQuick.Controls as Controls

Controls.Button {
    id: control
    required property QtObject colors
    property bool primary: highlighted
    property bool outlined: false
    implicitWidth: Math.max(80, contentItem.implicitWidth + leftPadding + rightPadding)
    implicitHeight: 40
    leftPadding: 15
    rightPadding: 15
    topPadding: 8
    bottomPadding: 8
    spacing: 10
    hoverEnabled: true
    opacity: enabled ? 1 : 0.5
    font.pixelSize: 14
    icon.width: 20
    icon.height: 20
    icon.color: primary ? "white" : colors.accent
    palette.buttonText: primary ? "white" : colors.accent
    palette.text: primary ? "white" : colors.accent
    palette.brightText: primary ? "white" : colors.accent
    palette.windowText: primary ? "white" : colors.accent
    background: Rectangle {
        radius: 6
        color: control.primary ? (control.down ? Qt.darker(control.colors.primaryFill, 1.2) : control.hovered ? Qt.lighter(control.colors.primaryFill, 1.1) : control.colors.primaryFill)
            : control.down || control.hovered || control.checked ? (control.colors.themeColor("#164b8b", "#edf4ff", "#1c2b3f"))
            : control.flat ? "transparent" : control.colors.surface
        border.color: control.activeFocus || control.outlined ? control.colors.accent
            : control.primary ? color : control.flat ? "transparent" : control.colors.edge
        border.width: control.activeFocus ? 2 : 1
    }
}
