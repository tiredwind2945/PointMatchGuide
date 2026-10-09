import QtQuick

Rectangle {
    id: surface
    required property QtObject colors
    radius: 10
    color: colors.surface
    border.color: colors.edge

    // Keep the popup shadow consistent without a graphics-effect dependency.
    Rectangle {
        z: -1
        anchors.fill: parent
        anchors.margins: -5
        anchors.topMargin: -2
        anchors.bottomMargin: -8
        radius: 14
        color: surface.colors.dark ? "#26000000" : "#09102e57"
    }
    Rectangle {
        z: -1
        anchors.fill: parent
        anchors.margins: -2
        anchors.topMargin: 0
        anchors.bottomMargin: -4
        radius: 12
        color: surface.colors.dark ? "#33000000" : "#10102e57"
    }
}
