// Ported from PowerCommTools: src/qml/components/AppButton.qml
import QtQuick
import QtQuick.Controls
import "."

Button {
    id: root
    property bool primary: false
    property bool subtle: false
    property bool compact: false
    property bool forcedHover: false
    property string iconName: ""
    property bool modernIcons: false
    property bool windowControlStyle: false
    // 窗口控制按钮的图标尺寸；宽画板图标（如主题切换的调色板 + 下拉箭头）需要更大的画板。
    property int windowControlIconSize: 24
    property bool dangerAction: false
    property color accentColor: Theme.accent
    readonly property bool effectiveHover: hovered || forcedHover
    readonly property color effectiveIconColor:
        windowControlStyle
        ? (dangerAction && (effectiveHover || down) ? "white" : Theme.secondaryText)
        : (primary ? "white" : accentColor)

    implicitHeight: compact ? Theme.controlHeight : Theme.buttonHeight
    hoverEnabled: true
    leftPadding: iconName.length > 0 ? (compact ? 32 : 36) : (compact ? 12 : 14)
    rightPadding: compact ? 12 : 14
    font.pixelSize: compact ? Theme.fontSmall : Theme.fontBody
    font.weight: Font.DemiBold
    palette.buttonText: primary ? "white" : (subtle ? Theme.secondaryText : Theme.accentDark)
    palette.windowText: primary ? "white" : (subtle ? Theme.secondaryText : Theme.accentDark)
    palette.highlight: primary ? "white" : (subtle ? Theme.secondaryText : Theme.accentDark)

    background: Rectangle {
        radius: root.windowControlStyle ? 7 : Theme.radiusSmall
        color: root.windowControlStyle
               ? (root.down
                  ? (root.dangerAction ? Qt.darker(Theme.danger, 1.15) : Theme.interactivePressed)
                  : root.effectiveHover
                    ? (root.dangerAction ? Theme.danger : Theme.surfaceBlue)
                    : "transparent")
               : root.down
                 ? (root.primary ? Theme.accentDark : Theme.accentSoft)
                 : root.effectiveHover
                   ? (root.primary ? Theme.accentHover : Theme.surfaceBlue)
                   : root.primary
                     ? root.accentColor
                     : root.subtle ? Theme.surfaceMuted : Theme.surface
        border.width: root.windowControlStyle ? 0 : 1
        border.color: root.primary ? root.accentColor : Theme.border
        opacity: root.enabled ? 1.0 : 0.48
    }

    ModernIcon {
        visible: root.iconName.length > 0 && !root.modernIcons
        name: root.iconName
        iconSize: root.windowControlStyle ? root.windowControlIconSize
                                         : root.compact ? Theme.iconSmall : Theme.iconControl
        iconColor: root.effectiveIconColor
        anchors.left: root.windowControlStyle ? undefined : parent.left
        anchors.horizontalCenter: root.windowControlStyle ? parent.horizontalCenter : undefined
        anchors.leftMargin: root.compact ? 10 : 12
        anchors.verticalCenter: parent.verticalCenter
    }
    ModernIcon {
        visible: root.iconName.length > 0 && root.modernIcons
        name: root.iconName
        iconSize: root.windowControlStyle ? root.windowControlIconSize
                                         : root.compact ? Theme.iconSmall : Theme.iconControl
        iconColor: root.effectiveIconColor
        opacity: root.enabled ? 1 : 0.45
        anchors.left: root.windowControlStyle ? undefined : parent.left
        anchors.horizontalCenter: root.windowControlStyle ? parent.horizontalCenter : undefined
        anchors.leftMargin: root.compact ? 10 : 12
        anchors.verticalCenter: parent.verticalCenter
    }
}
