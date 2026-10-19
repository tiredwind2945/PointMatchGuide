import QtQuick
import QtQuick.Shapes
import QtQuick.Controls as Controls

Controls.ComboBox {
    id: control
    required property QtObject colors
    property bool compact: false
    property real popupPreferredWidth: width
    hoverEnabled: true
    implicitWidth: 150
    implicitHeight: compact ? 36 : 42
    leftPadding: 12
    rightPadding: 30
    font.pixelSize: 14
    opacity: enabled ? 1 : 0.5
    indicator: Shape {
        width: 12; height: 8
        x: control.mirrored ? 12 : control.width - width - 12
        y: (control.height - height) / 2
        rotation: control.popup.visible ? 180 : 0
        ShapePath {
            strokeColor: control.hovered || control.popup.visible ? control.colors.accent : control.colors.muted
            strokeWidth: 1.5
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            fillColor: "transparent"
            startX: 1; startY: 1
            PathLine { x: 6; y: 6 }
            PathLine { x: 11; y: 1 }
        }
    }
    contentItem: Text {
        text: control.displayText
        font: control.font
        color: control.colors.ink
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    background: Rectangle {
        radius: 6
        color: control.down ? (control.colors.themeColor("#164b8b", "#e8f3ff", "#1c2b3f")) : control.colors.surface
        border.color: control.activeFocus || control.hovered || control.popup.visible ? control.colors.accent : control.colors.edge
        border.width: control.activeFocus ? 2 : 1
    }
    delegate: MenuItem {
        colors: control.colors
        required property int index
        width: control.popup.availableWidth
        text: control.textAt(index)
        font: control.font
        highlighted: control.highlightedIndex === index
        checkable: true
        autoExclusive: true
        checked: control.currentIndex === index
        Controls.ToolTip.visible: hovered
        Controls.ToolTip.text: text
    }
    popup: Controls.Popup {
        y: control.height + 4
        width: Math.max(control.width, control.popupPreferredWidth)
        implicitHeight: Math.min(contentItem.implicitHeight + topPadding + bottomPadding, 280)
        padding: 6
        margins: 12
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            highlightMoveDuration: 0
            spacing: 2
            Controls.ScrollBar.vertical: ScrollBar { colors: control.colors }
        }
        background: MenuBackground { colors: control.colors }
    }
}
