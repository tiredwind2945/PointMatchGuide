import QtQuick
import QtQuick.Controls as Controls

Controls.Menu {
    id: control
    required property QtObject colors
    popupType: Controls.Popup.Item
    width: 248
    padding: 6
    margins: 12
    // Also style entries that Menu creates for actions and nested menus.
    delegate: MenuItem { colors: control.colors }
    background: MenuBackground { colors: control.colors }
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
