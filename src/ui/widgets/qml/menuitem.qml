import QtQuick
import QtQuick.Controls as Controls

Controls.MenuItem {
    id: control
    required property QtObject colors
    implicitWidth: 236
    implicitHeight: 34
    leftPadding: 10; rightPadding: 10
    topPadding: 6; bottomPadding: 6
    spacing: 10
    hoverEnabled: true
    font.pixelSize: 13
    opacity: enabled ? 1 : 0.45
    background: Rectangle {
        radius: 6
        color: control.down ? (control.colors.themeColor("#123f75", "#dbeafe", "#172c47"))
            : control.highlighted || control.hovered ? (control.colors.themeColor("#164b8b", "#edf4ff", "#1c2b3f")) : "transparent"
        border.color: control.visualFocus ? control.colors.accent : "transparent"
    }
    indicator: Rectangle {
        x: control.mirrored ? control.width - width - control.rightPadding : control.leftPadding
        y: (control.height - height) / 2
        width: 16; height: 16; radius: 4
        visible: control.checkable
        color: control.checked ? control.colors.accent : "transparent"
        border.color: control.checked ? control.colors.accent : control.colors.edge
        Item {
            anchors.centerIn: parent; width: 12; height: 12
            visible: control.checked
            Rectangle { x: 1; y: 6; width: 5; height: 1.6; radius: 0.8; rotation: 45; color: "white" }
            Rectangle { x: 4; y: 5; width: 8; height: 1.6; radius: 0.8; rotation: -45; color: "white" }
        }
    }
    contentItem: Text {
        text: control.text; textFormat: Text.PlainText
        font: control.font; elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
        leftPadding: control.checkable && !control.mirrored ? 26 : 0
        rightPadding: control.checkable && control.mirrored ? 26 : 0
        color: control.checkable ? control.colors.ink : control.colors.accent
    }
}
