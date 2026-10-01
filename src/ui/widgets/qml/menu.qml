import QtQuick
import QtQuick.Controls as Controls

Controls.Menu {
    id: control
    required property QtObject colors
    popupType: Controls.Popup.Item
    width: 248
    padding: 6
    margins: 12
    background: Rectangle {
        radius: 10
        color: control.colors.surface
        border.color: control.colors.edge
        // Soft layered shadow avoids adding a graphics-effect dependency.
        Rectangle {
            z: -1; anchors.fill: parent; anchors.margins: -5
            anchors.topMargin: -2; anchors.bottomMargin: -8
            radius: 14; color: control.colors.dark ? "#26000000" : "#09102e57"
        }
        Rectangle {
            z: -1; anchors.fill: parent; anchors.margins: -2
            anchors.topMargin: 0; anchors.bottomMargin: -4
            radius: 12; color: control.colors.dark ? "#33000000" : "#10102e57"
        }
    }
    contentItem: ListView {
        implicitHeight: contentHeight
        model: control.contentModel
        currentIndex: control.currentIndex
        clip: true
        interactive: contentHeight > height
        spacing: 2
        header: Item {
            width: parent.width; height: control.title ? 34 : 0
            Text {
                anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
                text: control.title; font.pixelSize: 12; font.weight: Font.DemiBold
                color: control.colors.muted; verticalAlignment: Text.AlignVCenter
            }
        }
        Controls.ScrollIndicator.vertical: Controls.ScrollIndicator {}
    }
}
