import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "." as Ui

Dialog {
    id: dialog
    required property QtObject colors
    property string subtitle: ""
    property string iconText: ""
    property string tone: "info"
    property string acceptText: ""
    property string rejectText: "取消"
    property string acceptObjectName: ""
    property string rejectObjectName: ""

    padding: 20
    spacing: 0
    enter: Transition {}
    exit: Transition {}
    onOpened: {
        if (footerArea.hasCancel) rejectButton.forceActiveFocus()
        else if (footerArea.hasAccept) acceptButton.forceActiveFocus()
    }
    background: Rectangle {
        radius: 12
        color: dialog.colors.surface
        border.color: dialog.colors.edge
        border.width: 1
    }
    header: Item {
        width: dialog.width
        implicitHeight: dialog.title.length > 0 ? (dialog.subtitle.length > 0 ? 94 : 74) : 0
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 24
            anchors.rightMargin: 24
            anchors.topMargin: 18
            anchors.bottomMargin: 14
            spacing: 14
            Rectangle {
                visible: dialog.iconText.length > 0
                Layout.preferredWidth: visible ? 44 : 0
                Layout.preferredHeight: 44
                radius: 22
                color: dialog.tone === "warning" ? dialog.colors.themeColor("#17477e", "#fff4df", "#493a25")
                    : dialog.tone === "danger" ? dialog.colors.themeColor("#743b55", "#fff0f1", "#472a34")
                    : dialog.colors.themeColor("#164b8b", "#eaf3ff", "#1c2b3f")
                Label {
                    anchors.centerIn: parent
                    text: dialog.iconText
                    color: dialog.tone === "warning" ? dialog.colors.themeColor("#ffd082", "#a86200", "#ffca75")
                        : dialog.tone === "danger" ? dialog.colors.themeColor("#ff96a6", "#c52b43", "#ff889c")
                        : dialog.colors.accent
                    font.pixelSize: 23
                    font.bold: true
                    Accessible.ignored: true
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                Label {
                    Layout.fillWidth: true
                    text: dialog.title
                    color: dialog.colors.ink
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    visible: dialog.subtitle.length > 0
                    text: dialog.subtitle
                    color: dialog.colors.muted
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                }
            }
        }
    }
    footer: Item {
        id: footerArea
        width: dialog.width
        readonly property bool hasCancel: (dialog.standardButtons & Dialog.Cancel) !== 0
        readonly property bool hasAccept: (dialog.standardButtons & (Dialog.Ok | Dialog.Close)) !== 0
        visible: hasCancel || hasAccept
        implicitHeight: visible ? 72 : 0
        Rectangle {
            anchors.top: parent.top
            width: parent.width
            height: 1
            color: dialog.colors.edge
        }
        Ui.Button {
            id: rejectButton
            colors: dialog.colors
            objectName: dialog.rejectObjectName
            visible: footerArea.hasCancel
            text: dialog.rejectText
            width: Math.max(112, implicitWidth)
            anchors.right: acceptButton.visible ? acceptButton.left : parent.right
            anchors.rightMargin: acceptButton.visible ? 10 : 24
            anchors.verticalCenter: parent.verticalCenter
            onClicked: dialog.reject()
        }
        Ui.Button {
            id: acceptButton
            colors: dialog.colors
            objectName: dialog.acceptObjectName
            visible: footerArea.hasAccept
            text: dialog.acceptText.length > 0 ? dialog.acceptText
                : (dialog.standardButtons & Dialog.Close) !== 0 ? "关闭" : "确定"
            primary: (dialog.standardButtons & Dialog.Close) === 0
            width: Math.max(128, implicitWidth)
            anchors.right: parent.right
            anchors.rightMargin: 24
            anchors.verticalCenter: parent.verticalCenter
            onClicked: dialog.accept()
        }
    }
}
