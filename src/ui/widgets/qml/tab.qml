import QtQuick
import QtQuick.Controls as Controls

Controls.Button {
    id: control
    required property QtObject colors
    property bool focusBorder: true
    implicitHeight: 48
    implicitWidth: contentItem.implicitWidth + 40
    leftPadding: 20
    rightPadding: 20
    hoverEnabled: true
    contentItem: Text {
        text: control.text
        font.pixelSize: 14
        font.weight: control.checked ? Font.DemiBold : Font.Normal
        color: control.checked ? control.colors.accent : control.colors.muted
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        color: control.hovered ? (control.colors.themeColor("#164b8b", "#edf4ff", "#1c2b3f")) : "transparent"
        border.color: control.focusBorder && control.activeFocus ? control.colors.accent : "transparent"
        Rectangle {
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 20
            anchors.rightMargin: 20
            height: 3
            radius: 2
            color: control.colors.accent
            visible: control.checked
        }
    }
}
