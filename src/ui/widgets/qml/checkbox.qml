import QtQuick
import QtQuick.Controls as Controls

Controls.CheckBox {
    id: control
    required property QtObject colors
    padding: 4
    spacing: 8
    implicitHeight: Math.max(32, contentItem.implicitHeight + topPadding + bottomPadding)
    font.pixelSize: 13
    hoverEnabled: true
    opacity: enabled ? 1 : 0.45
    indicator: Rectangle {
        implicitWidth: 20
        implicitHeight: 20
        x: control.mirrored ? control.width - width - control.rightPadding : control.leftPadding
        y: (control.height - height) / 2
        radius: 5
        color: control.checkState !== Qt.Unchecked ? control.colors.accent : control.colors.surface
        border.color: control.checkState !== Qt.Unchecked || control.hovered ? control.colors.accent : control.colors.muted
        Rectangle {
            anchors.fill: parent
            anchors.margins: -3
            radius: 8
            color: "transparent"
            border.color: control.colors.accent
            visible: control.visualFocus
        }
        // Geometry keeps the check crisp without a platform-dependent glyph.
        Item {
            anchors.centerIn: parent
            width: 12; height: 12
            visible: control.checkState === Qt.Checked
            Rectangle { x: 1; y: 6; width: 5; height: 2; radius: 1; rotation: 45; color: "white" }
            Rectangle { x: 4; y: 5; width: 9; height: 2; radius: 1; rotation: -45; color: "white" }
        }
        Rectangle {
            anchors.centerIn: parent
            width: 10; height: 2; radius: 1; color: "white"
            visible: control.checkState === Qt.PartiallyChecked
        }
    }
    contentItem: Text {
        text: control.text
        font: control.font
        color: control.colors.ink
        verticalAlignment: Text.AlignVCenter
        leftPadding: !control.mirrored ? control.indicator.width + control.spacing : 0
        rightPadding: control.mirrored ? control.indicator.width + control.spacing : 0
        elide: Text.ElideRight
    }
}
