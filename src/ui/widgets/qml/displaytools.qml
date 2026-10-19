import QtQuick
import QtQuick.Layouts
import "." as Ui

RowLayout {
    id: tools
    required property QtObject colors
    property alias searchText: search.text
    property alias searchPlaceholder: search.placeholderText
    property alias searchObjectName: search.objectName
    property alias clearObjectName: clear.objectName
    property alias filterObjectName: filter.objectName
    property alias exceptionActionObjectName: filter.exceptionActionObjectName
    property alias clearEnabled: clear.enabled
    property alias clearToolTipText: clear.toolTipText
    property alias exceptionsOnly: filter.exceptionsOnly
    property alias filterDescription: filter.filterDescription
    signal searchEdited(string text)
    signal clearRequested()
    signal exceptionsToggled(bool enabled)
    spacing: 12

    Item { Layout.fillWidth: true }
    Ui.Field {
        id: search
        colors: tools.colors
        compact: true
        Layout.fillWidth: true
        Layout.minimumWidth: 100
        Layout.preferredWidth: 360
        Layout.maximumWidth: 360
        Accessible.name: placeholderText
        onTextEdited: tools.searchEdited(text)
    }
    Ui.Button {
        id: clear
        colors: tools.colors
        compact: true
        text: "清空显示"
        onClicked: tools.clearRequested()
    }
    Ui.DisplayFilter {
        id: filter
        colors: tools.colors
        compact: true
        onExceptionsToggled: enabled => tools.exceptionsToggled(enabled)
    }
}
