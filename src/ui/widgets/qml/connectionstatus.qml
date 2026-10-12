import QtQuick
import QtQuick.Controls

Rectangle {
    id: strip
    required property QtObject colors
    property var entries: []
    implicitWidth: statusRow.implicitWidth + 20
    implicitHeight: 40
    radius: 6
    color: colors.surface
    border.color: colors.edge

    Row {
        id: statusRow
        anchors.centerIn: parent
        spacing: 10
        height: 28
        Repeater {
            model: strip.entries
            delegate: Row {
                id: entry
                required property var modelData
                required property int index
                spacing: 10
                height: 28
                Rectangle {
                    visible: entry.index > 0
                    width: 1; height: 20
                    y: 4
                    color: strip.colors.edge
                }
                Item {
                    id: badge
                    objectName: entry.modelData.objectName || "grp_connection_" + protocol
                    readonly property string protocol: entry.modelData.protocol || ""
                    readonly property string status: entry.modelData.status || ""
                    readonly property string tone: entry.modelData.tone || "neutral"
                    readonly property string details: entry.modelData.details || ""
                    readonly property bool connected: tone === "connected"
                    readonly property color statusColor: tone === "connected"
                        ? strip.colors.themeColor("#83e2ba", "#157449", "#8cdeb5")
                        : tone === "pending" ? strip.colors.themeColor("#f5d28d", "#8b651a", "#efd28e")
                        : tone === "failed" ? strip.colors.themeColor("#ffb2bf", "#ad394b", "#efacb8")
                        : strip.colors.muted
                    width: Math.max(105, labels.implicitWidth)
                    height: 28
                    Accessible.role: Accessible.StaticText
                    Accessible.name: protocol + "：" + status
                    Row {
                        id: labels
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        Label {
                            objectName: "lbl_connprotocol_" + badge.protocol
                            text: badge.protocol
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            color: strip.colors.ink
                        }
                        Rectangle {
                            width: 6; height: 6; radius: 3
                            y: (labels.height - height) / 2
                            color: badge.statusColor
                        }
                        Label {
                            objectName: "lbl_connstatus_" + badge.protocol
                            text: badge.status
                            font.pixelSize: 12
                            color: badge.statusColor
                        }
                    }
                    HoverHandler { id: badgeHover }
                    ToolTip.visible: badgeHover.hovered && details.length > 0
                    ToolTip.text: details
                }
            }
        }
    }
}
