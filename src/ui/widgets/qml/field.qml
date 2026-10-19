import QtQuick
import QtQuick.Controls as Controls

Controls.TextField {
    id: control
    required property QtObject colors
    property bool compact: false
    implicitWidth: 150
    implicitHeight: compact ? 36 : 42
    leftPadding: 12
    rightPadding: 12
    topPadding: compact ? 7 : 10
    bottomPadding: compact ? 7 : 10
    font.pixelSize: 14
    color: colors.ink
    placeholderTextColor: colors.muted
    selectByMouse: true
    hoverEnabled: true
    selectionColor: colors.accent
    selectedTextColor: "white"
    opacity: enabled ? 1 : 0.5
    background: Rectangle {
        radius: 6
        color: control.readOnly || !control.enabled ? (control.colors.themeColor("#1a315f", "#f6f8fb", "#151c23")) : control.colors.surface
        border.color: control.activeFocus || control.hovered ? control.colors.accent : control.colors.edge
        border.width: control.activeFocus ? 2 : 1
    }
}
