import QtQuick
import QtQuick.Controls as Controls

Controls.Button {
    id: control
    required property QtObject colors
    property bool primary: highlighted
    property bool outlined: false
    property string toolTipText: ""
    property bool compact: false
    readonly property bool focusBorderVisible: activeFocus
        && (focusReason === Qt.TabFocusReason || focusReason === Qt.BacktabFocusReason)
    implicitWidth: Math.max(80, contentItem.implicitWidth + leftPadding + rightPadding)
    implicitHeight: compact ? 36 : 40
    leftPadding: 15
    rightPadding: 15
    topPadding: compact ? 6 : 8
    bottomPadding: compact ? 6 : 8
    Accessible.description: toolTipText
    spacing: 10
    hoverEnabled: true
    opacity: enabled ? 1 : 0.5
    font.pixelSize: 14
    icon.width: 20
    icon.height: 20
    icon.color: primary ? "white" : colors.accent
    palette.buttonText: primary ? "white" : colors.accent
    palette.text: primary ? "white" : colors.accent
    palette.brightText: primary ? "white" : colors.accent
    palette.windowText: primary ? "white" : colors.accent
    palette.highlight: primary ? "white" : colors.accent
    // Observe the enabled container so disabled buttons can still explain their prerequisite.
    HoverHandler {
        id: tipHover
        parent: control.parent
        enabled: control.visible && control.toolTipText.length > 0
    }
    Controls.ToolTip {
        objectName: "tip_" + control.objectName
        parent: control
        x: (control.width - width) / 2
        y: control.height + 8
        visible: control.visible && control.toolTipText.length > 0 && (control.visualFocus
            || (tipHover.hovered && control.contains(control.mapFromItem(tipHover.parent, tipHover.point.position))))
        text: control.toolTipText
        delay: 500
        width: Math.min(implicitWidth, 480)
    }
    background: Rectangle {
        radius: 6
        color: control.primary ? (control.down ? Qt.darker(control.colors.primaryFill, 1.2) : control.hovered ? Qt.lighter(control.colors.primaryFill, 1.1) : control.colors.primaryFill)
            : control.down || control.hovered || control.checked ? (control.colors.themeColor("#164b8b", "#edf4ff", "#1c2b3f"))
            : control.flat ? "transparent" : control.colors.surface
        border.color: control.focusBorderVisible ? control.colors.accent : control.outlined ? control.colors.accent
            : control.primary ? color : control.flat ? "transparent" : control.colors.edge
        border.width: control.focusBorderVisible ? 2 : 1
    }
}
