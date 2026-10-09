import QtQuick
import QtQuick.Controls as Controls

Controls.Control {
    id: control
    required property QtObject colors
    property var model: []
    property int currentIndex: 0
    readonly property int count: model.length
    signal activated(int index)
    implicitWidth: Math.max(1, count) * 88 + 4
    implicitHeight: 36
    padding: 2
    opacity: enabled ? 1 : 0.5
    function activate(index) {
        if (!enabled || index < 0 || index >= count) return
        currentIndex = index
        const item = segments.itemAt(index)
        if (item) item.forceActiveFocus()
        activated(index)
    }
    background: Rectangle {
        radius: 8
        color: control.colors.themeColor("#153463", "#f4f7fc", "#18212c")
    }
    contentItem: Row {
        Repeater {
            id: segments
            model: control.model
            delegate: Controls.Button {
                id: segment
                required property int index
                required property string modelData
                objectName: control.objectName + "_" + index
                width: control.availableWidth / Math.max(1, control.count)
                height: control.availableHeight
                padding: 4
                text: modelData
                checked: control.currentIndex === index
                hoverEnabled: true
                Accessible.role: Accessible.RadioButton
                Accessible.name: text
                Accessible.checkable: true
                Accessible.checked: checked
                onClicked: control.activate(index)
                Keys.onLeftPressed: control.activate(Math.max(0, index - 1))
                Keys.onRightPressed: control.activate(Math.min(control.count - 1, index + 1))
                contentItem: Text {
                    text: segment.text
                    font.pixelSize: 13
                    font.weight: segment.checked ? Font.Bold : Font.Normal
                    color: segment.checked ? control.colors.accent : control.colors.muted
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
                background: Rectangle {
                    radius: 7
                    color: segment.checked ? control.colors.surface
                                           : segment.hovered ? control.colors.themeColor("#1b4175", "#eaf1fc", "#243143") : "transparent"
                    border.color: segment.visualFocus ? control.colors.accent
                                                      : segment.checked ? control.colors.themeColor("#2f6498", "#d5e4ff", "#3b5575") : "transparent"
                }
            }
        }
    }
}
