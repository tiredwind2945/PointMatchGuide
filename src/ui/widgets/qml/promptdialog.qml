import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ThemedDialog {
    id: prompt
    property string message: ""
    property string detail: ""
    property bool showCancel: true

    modal: true
    focus: true
    standardButtons: showCancel ? Dialog.Ok | Dialog.Cancel : Dialog.Ok
    contentItem: ColumnLayout {
        spacing: 10
        Label {
            Layout.fillWidth: true
            visible: prompt.message.length > 0
            text: prompt.message
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: prompt.colors.ink
            font.pixelSize: 14
        }
        Rectangle {
            Layout.fillWidth: true
            visible: prompt.detail.length > 0
            implicitHeight: detailText.implicitHeight + 28
            radius: 8
            color: prompt.colors.themeColor("#123b76", "#f3f7fd", "#1c2b3b")
            border.color: prompt.colors.edge
            Label {
                id: detailText
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                text: prompt.detail
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: prompt.colors.ink
                font.pixelSize: 13
            }
        }
    }
}
