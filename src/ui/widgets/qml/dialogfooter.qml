import QtQuick
import QtQuick.Controls

DialogButtonBox {
    id: footer
    required property QtObject colors

    implicitHeight: 72
    leftPadding: 24
    rightPadding: 24
    topPadding: 15
    bottomPadding: 16
    spacing: 10
    alignment: Qt.AlignRight
    background: Rectangle {
        color: footer.colors.surface
        Rectangle {
            width: parent.width
            height: 1
            color: footer.colors.edge
        }
    }
}
