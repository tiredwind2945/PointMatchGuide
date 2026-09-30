import QtQuick
import QtQuick.Controls as Controls

Controls.SpinBox {
    id: control
    required property QtObject colors
    implicitWidth: 150
    implicitHeight: 38
    leftPadding: 34
    rightPadding: 34
    font.pixelSize: 14
    hoverEnabled: true
    opacity: enabled ? 1 : 0.45
    contentItem: TextInput {
        text: control.displayText
        font: control.font
        color: control.colors.ink
        selectionColor: control.colors.accent
        selectedTextColor: "white"
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        readOnly: !control.editable
        validator: control.validator
        inputMethodHints: control.inputMethodHints
        selectByMouse: true
    }
    background: Rectangle {
        radius: 6
        color: control.colors.surface
        border.color: control.activeFocus || control.hovered ? control.colors.accent : control.colors.edge
        border.width: control.activeFocus ? 2 : 1
    }
    up.indicator: Rectangle {
        x: control.mirrored ? 1 : control.width - width - 1
        y: 1; width: 30; height: control.height - 2; radius: 5
        color: control.up.pressed || control.up.hovered ? control.colors.edge : "transparent"
        opacity: control.up.enabled ? 1 : 0.35
        Text { anchors.centerIn: parent; text: "+"; font.pixelSize: 20; color: control.colors.accent }
    }
    down.indicator: Rectangle {
        x: control.mirrored ? control.width - width - 1 : 1
        y: 1; width: 30; height: control.height - 2; radius: 5
        color: control.down.pressed || control.down.hovered ? control.colors.edge : "transparent"
        opacity: control.down.enabled ? 1 : 0.35
        Text { anchors.centerIn: parent; text: "−"; font.pixelSize: 20; color: control.colors.accent }
    }
}
