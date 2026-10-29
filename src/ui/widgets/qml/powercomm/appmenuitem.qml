// Ported from PowerCommTools: src/qml/components/AppMenuItem.qml
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

MenuItem {
    id: control
    property string iconName: ""
    property bool destructive: false

    implicitHeight: visible
                    ? Math.max(Theme.buttonHeight, implicitContentHeight + topPadding + bottomPadding)
                    : 0
    leftPadding: 10
    rightPadding: 10
    font.pixelSize: Theme.fontBody
    // 勾选标记统一放在样式 indicator 槽（锚定行尾），由控件自身管理位置；
    // 不要在 contentItem 里再画勾选图标，否则与 Basic 样式自带的
    // indicator 叠加出现双重勾选（表现为文字“重影”）。
    indicator: ModernIcon {
        visible: control.checkable && control.checked
        name: "check"
        iconSize: Theme.iconControl
        iconColor: control.enabled ? Theme.accentDark : Theme.mutedText
        anchors.verticalCenter: parent.verticalCenter
        x: control.availableWidth + control.leftPadding - width
    }
    palette.text: enabled ? (destructive ? Theme.danger : Theme.primaryText) : Theme.mutedText
    palette.highlightedText: enabled ? (destructive ? Theme.danger : Theme.accentDark) : Theme.mutedText
    palette.buttonText: enabled ? (destructive ? Theme.danger : Theme.accentDark) : Theme.mutedText

    contentItem: RowLayout {
        spacing: 10

        ModernIcon {
            visible: control.iconName.length > 0
            name: control.iconName
            iconSize: Theme.iconControl
            iconColor: !control.enabled ? Theme.mutedText
                       : control.destructive ? Theme.danger
                       : control.highlighted || control.hovered ? Theme.accentDark
                       : Theme.secondaryText
            Layout.alignment: Qt.AlignVCenter
        }

        Text {
            text: control.text
            color: !control.enabled ? Theme.mutedText
                   : control.destructive ? Theme.danger
                   : control.highlighted || control.hovered ? Theme.accentDark
                   : Theme.primaryText
            font: control.font
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            Layout.fillWidth: true
        }
    }

    background: Rectangle {
        radius: Theme.radiusSmall
        color: control.enabled && (control.highlighted || control.hovered || control.down)
               ? (control.destructive ? Theme.dangerSoft : Theme.accentSoft) : "transparent"
        border.width: control.visualFocus ? 1 : 0
        border.color: control.destructive ? Theme.danger : Theme.accent
    }
}
