// Ported from PowerCommTools: src/qml/components/AppCheckBox.qml
import QtQuick
import QtQuick.Controls
import "."

CheckBox {
    id: control
    implicitHeight: Math.max(32, contentItem.implicitHeight + topPadding + bottomPadding)
    spacing: 8
    padding: 4
    font.pixelSize: Theme.fontBody
    palette.windowText: enabled ? Theme.primaryText : Theme.mutedText
    indicator: Rectangle {
        implicitWidth: 20
        implicitHeight: 20
        x: control.mirrored ? control.width - width - control.rightPadding : control.leftPadding
        y: (control.height - height) / 2
        radius: 5
        opacity: control.enabled ? 1 : 0.45
        color: control.checkState !== Qt.Unchecked ? Theme.accent
               : control.down ? Theme.accentSoft : Theme.surface
        border.color: control.checkState !== Qt.Unchecked || control.hovered
                      ? Theme.accent : Theme.controlBorder
        Rectangle {
            anchors.fill: parent
            anchors.margins: -3
            radius: 8
            color: "transparent"
            border.color: Theme.accent
            visible: control.visualFocus
        }
        ModernIcon {
            anchors.centerIn: parent
            name: "check"
            iconSize: Theme.iconSmall
            iconColor: Theme.surface
            visible: control.checkState === Qt.Checked
        }
        Rectangle {
            anchors.centerIn: parent
            width: 10
            height: 2
            radius: 1
            color: Theme.surface
            visible: control.checkState === Qt.PartiallyChecked
        }
    }
}
