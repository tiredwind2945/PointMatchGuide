import QtQuick
import QtQuick.Controls as Controls

Controls.ComboBox {
    id: control
    required property QtObject colors
    implicitWidth: 150
    implicitHeight: 42
    leftPadding: 12
    rightPadding: 30
    font.pixelSize: 14
    opacity: enabled ? 1 : 0.5
    indicator: Image {
        source: control.colors.dark ? "qrc:/qml/assets/chevrondowndark.svg" : "qrc:/qml/assets/chevrondown.svg"
        width: 14; height: 14
        x: control.width - width - 12
        y: (control.height - height) / 2
        opacity: control.colors.dark ? 0.8 : 1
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
        color: control.colors.dark ? "#19273b" : "#f6f8fc"
        border.color: control.activeFocus ? control.colors.accent : control.colors.edge
        border.width: control.activeFocus ? 2 : 1
    }
    delegate: Controls.ItemDelegate {
        required property int index
        required property var model
        width: control.width
        text: control.textRole ? model[control.textRole] : model.modelData
        font: control.font
        highlighted: control.highlightedIndex === index
        palette.text: control.colors.ink
        palette.highlight: control.colors.dark ? "#294363" : "#eaf1ff"
    }
}
