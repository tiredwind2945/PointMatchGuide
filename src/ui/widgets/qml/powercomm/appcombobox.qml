// Ported from PowerCommTools: src/qml/components/AppComboBox.qml
import QtQuick
import QtQuick.Controls
import "."

ComboBox {
    id: control
    // Keep model values stable when translating labels, preserving selection.
    property string translationContext: ""
    displayText: translationContext.length ? qsTranslate(translationContext, currentText) : currentText
    implicitHeight: Theme.controlHeight
    implicitWidth: 160
    leftPadding: mirrored ? 32 : 12
    rightPadding: mirrored ? 12 : 32
    font.pixelSize: Theme.fontBody
    palette.text: enabled ? Theme.primaryText : Theme.mutedText
    palette.buttonText: enabled ? Theme.primaryText : Theme.mutedText
    palette.highlight: Theme.accent
    palette.highlightedText: Theme.surface
    // Keep the standard editable content item and ComboBox selection semantics.
    indicator: ModernIcon {
        x: control.mirrored ? 10 : control.width - width - 10
        y: (control.height - height) / 2
        name: "chevron"
        rotation: control.popup.visible ? -90 : 90
        iconSize: Theme.iconSmall
        iconColor: control.enabled ? Theme.secondaryText : Theme.mutedText
    }
    background: Rectangle {
        implicitHeight: Theme.controlHeight
        radius: Theme.radiusSmall
        color: !control.enabled ? Theme.surfaceMuted : control.down ? Theme.accentSoft : Theme.surface
        border.width: control.visualFocus ? 2 : 1
        border.color: control.activeFocus || control.hovered || control.popup.visible
                      ? Theme.accent : Theme.controlBorder
    }
    delegate: ItemDelegate {
        required property int index
        width: control.popup.width - 8
        implicitHeight: Theme.controlHeight
        text: control.translationContext.length
            ? qsTranslate(control.translationContext, control.textAt(index)) : control.textAt(index)
        font: control.font
        highlighted: control.highlightedIndex === index
        contentItem: Text {
            text: parent.text
            font: control.font
            color: index === control.currentIndex ? Theme.accentDark : Theme.primaryText
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        background: Rectangle {
            radius: 4
            color: parent.highlighted ? Theme.accentSoft : "transparent"
        }
    }
    popup: Popup {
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
            ScrollIndicator.vertical: ScrollIndicator {}
        }
        background: Rectangle {
            radius: Theme.radiusSmall
            color: Theme.surface
            border.color: Theme.border
        }
    }
}
