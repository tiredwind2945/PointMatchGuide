import QtQuick
import QtQuick.Shapes
import QtQuick.Controls as Controls

Controls.ComboBox {
    id: control
    required property QtObject colors
    hoverEnabled: true
    implicitWidth: 150
    implicitHeight: 42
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
    delegate: Controls.ItemDelegate {
        required property int index
        width: control.popup.width - 8
        implicitHeight: 38
        text: control.textAt(index)
        font: control.font
        highlighted: control.highlightedIndex === index
        contentItem: Text {
            text: parent.text
            font: control.font
            color: index === control.currentIndex ? control.colors.accent : control.colors.ink
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        background: Rectangle {
            radius: 4
            color: parent.highlighted ? (control.colors.themeColor("#164b8b", "#e8f3ff", "#1c2b3f")) : "transparent"
        }
    }
    popup: Controls.Popup {
        y: control.height + 4
        width: control.width
        implicitHeight: Math.min(contentItem.implicitHeight + 8, 280)
        padding: 4
        topMargin: 8
        bottomMargin: 8
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            highlightMoveDuration: 0
            Controls.ScrollBar.vertical: ScrollBar { colors: control.colors }
        }
        background: Rectangle {
            radius: 6
            color: control.colors.surface
            border.color: control.colors.edge
        }
    }
}
