import QtQuick
import QtQuick.Controls

Rectangle {
    id: strip
    required property QtObject colors
    property var entries: []
    signal entryClicked(string protocol)
    Accessible.role: Accessible.Grouping
    Accessible.name: "通信状态"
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
                    readonly property bool interactive: entry.modelData.interactive === true
                    readonly property string actionDescription: entry.modelData.actionDescription || "打开通信日志与问题排查"
                    readonly property bool connected: tone === "connected"
                    readonly property color statusColor: tone === "connected"
                        ? strip.colors.themeColor("#83e2ba", "#157449", "#8cdeb5")
                        : tone === "pending" ? strip.colors.themeColor("#f5d28d", "#8b651a", "#efd28e")
                        : tone === "failed" ? strip.colors.themeColor("#ffb2bf", "#ad394b", "#efacb8")
                        : strip.colors.muted
                    width: Math.max(105, labels.implicitWidth)
                    height: 28
                    activeFocusOnTab: interactive
                    Accessible.role: interactive ? Accessible.Button : Accessible.StaticText
                    Accessible.name: protocol + "：" + status + (interactive ? "，" + actionDescription : "")
                    Accessible.onPressAction: if (interactive) strip.entryClicked(protocol)
                    Keys.onReturnPressed: if (interactive) strip.entryClicked(protocol)
                    Keys.onSpacePressed: if (interactive) strip.entryClicked(protocol)
                    TapHandler { enabled: badge.interactive; onTapped: strip.entryClicked(badge.protocol) }
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: -2
                        visible: badge.activeFocus && badge.interactive
                        color: "transparent"
                        border.color: strip.colors.accent
                        radius: 4
                    }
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
                    HoverHandler { id: badgeHover; cursorShape: badge.interactive ? Qt.PointingHandCursor : Qt.ArrowCursor }
                    ToolTip.visible: badgeHover.hovered && (interactive || details.length > 0)
                    ToolTip.text: interactive ? actionDescription + "\n" + details : details
                    ToolTip.delay: 500
                }
            }
        }
    }
}
