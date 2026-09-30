import QtQuick
import QtQuick.Controls as Controls

Controls.CheckBox {
    required property QtObject colors
    padding: 0
    spacing: 7
    implicitHeight: 24
    font.pixelSize: 13
    indicator.implicitWidth: 16
    indicator.implicitHeight: 16
    palette.base: checked ? colors.accent : colors.surface
    palette.text: checked ? "white" : colors.ink
    palette.windowText: colors.ink
    palette.mid: checked ? colors.accent : colors.muted
    opacity: enabled ? 1 : 0.5
}
