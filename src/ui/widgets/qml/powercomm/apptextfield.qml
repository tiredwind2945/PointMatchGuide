// Ported from PowerCommTools: src/qml/components/AppTextField.qml
import QtQuick
import QtQuick.Controls
import "."

TextField {
    id: control
    implicitHeight: Theme.controlHeight
    leftPadding: 10
    rightPadding: 10
    font.pixelSize: Theme.fontBody
    color: enabled ? Theme.primaryText : Theme.mutedText
    placeholderTextColor: Theme.neutralMuted
    selectionColor: Theme.accent
    selectedTextColor: Theme.surface
    selectByMouse: true
    background: Rectangle {
        implicitWidth: 160
        implicitHeight: Theme.controlHeight
        radius: Theme.radiusSmall
        color: !control.enabled || control.readOnly ? Theme.surfaceMuted : Theme.surface
        border.width: control.activeFocus ? 2 : 1
        border.color: control.activeFocus ? Theme.accent
                      : control.hovered ? Theme.controlBorderHover : Theme.controlBorder
    }
}
