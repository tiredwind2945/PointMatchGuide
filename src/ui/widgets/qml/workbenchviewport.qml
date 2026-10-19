import QtQuick
import QtQuick.Controls
import "." as Ui

ScrollView {
    id: viewport
    required property QtObject colors
    contentWidth: availableWidth
    clip: true
    rightPadding: ScrollBar.vertical.visible ? ScrollBar.vertical.width : 0
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: Ui.ScrollBar {
        colors: viewport.colors
        parent: viewport
        anchors.right: parent.right
        y: viewport.topPadding
        height: viewport.availableHeight
    }
}
