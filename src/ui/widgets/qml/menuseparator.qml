import QtQuick
import QtQuick.Controls as Controls

Controls.MenuSeparator {
    id: control
    required property QtObject colors
    leftPadding: 10; rightPadding: 10
    topPadding: 5; bottomPadding: 5
    contentItem: Rectangle {
        implicitWidth: 216; implicitHeight: 1
        color: control.colors.edge
    }
}
