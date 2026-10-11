import QtQuick

TapHandler {
    required property var copyMenu
    required property string cellText
    required property var rowProvider
    property bool cellCopyable: true
    acceptedButtons: Qt.RightButton
    onTapped: eventPoint => copyMenu.openCell(parent, eventPoint.position, cellText, rowProvider(), cellCopyable)
}
