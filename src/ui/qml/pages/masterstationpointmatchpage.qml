import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls" as Ui
ScrollView {
    id: viewport
    objectName: "page_master_station_point_match"
    required property QtObject imports
    required property QtObject workflow
    required property QtObject colors
    contentWidth: availableWidth
    contentHeight: page.implicitHeight
    clip: true
    ScrollBar.vertical: Ui.ScrollBar { colors: viewport.colors; parent: viewport; anchors.right: parent.right }
ColumnLayout {
    id: page
    width: viewport.availableWidth
    height: implicitHeight
    readonly property QtObject imports: viewport.imports
    readonly property QtObject workflow: viewport.workflow
    readonly property QtObject colors: viewport.colors
    readonly property QtObject state: imports.masterPointMatch
    property int receivedPointId: 0
    readonly property real fixedContentHeight: toolbar.implicitHeight + filters.implicitHeight
        + spacing * 2
    Component.onCompleted: page.applyFilter()
    function applyFilter() {
        page.receivedPointId = 0
        pointTable.selectedRow = -1
        followDelay.stop()
        page.state.filter(type.currentIndex + 1, search.text, failures.checked)
    }
    Connections {
        target: page.state
        ignoreUnknownSignals: true
        function onPointReceived(masterPointId) {
            if (!followReceived.checked) return
            page.receivedPointId = masterPointId
            pointTable.selectedRow = page.state.visibleRowForPoint(masterPointId)
            if (!followDelay.running) followDelay.start()
        }
    }
    Connections {
        target: page.state.table
        function onModelReset() { page.receivedPointId = 0; pointTable.selectedRow = -1; followDelay.stop() }
    }
    Timer {
        id: followDelay
        interval: 180
        onTriggered: {
            if (!followReceived.checked || !viewport.visible) return
            pointTable.revealRow(page.state.visibleRowForPoint(page.receivedPointId))
        }
    }
    spacing: viewport.availableHeight < 650 ? 8 : 16
    component ConnectionBadge: Rectangle {
        id: badge
        required property string protocol
        required property string status
        required property string tone
        property string details: ""
        readonly property bool connected: tone === "connected"
        readonly property color statusColor: tone === "connected" ? page.colors.themeColor("#83e2ba", "#157449", "#8cdeb5")
            : tone === "pending" ? page.colors.themeColor("#f5d28d", "#8b651a", "#efd28e")
            : tone === "failed" ? page.colors.themeColor("#ffb2bf", "#ad394b", "#efacb8")
            : page.colors.themeColor("#afbed4", "#596b7d", "#b8c3ce")
        implicitWidth: 120; implicitHeight: 40
        Layout.minimumWidth: implicitWidth; Layout.maximumWidth: implicitWidth
        radius: 6
        color: tone === "connected" ? page.colors.themeColor("#173f39", "#e1f4e8", "#193d31")
            : tone === "pending" ? page.colors.themeColor("#4a3b24", "#fff0cc", "#463923")
            : tone === "failed" ? page.colors.themeColor("#4c2936", "#fde5e8", "#472a31")
            : page.colors.themeColor("#223751", "#eef1f5", "#28313a")
        border.color: tone === "connected" ? page.colors.themeColor("#2f8668", "#a5d5b8", "#3a8060")
            : tone === "pending" ? page.colors.themeColor("#8f6b32", "#e9c570", "#8b6b31")
            : tone === "failed" ? page.colors.themeColor("#934255", "#e6a8b0", "#854552")
            : page.colors.themeColor("#3c5875", "#d5dce5", "#46515d")
        Accessible.role: Accessible.StaticText
        Accessible.name: protocol + "：" + status
        Label {
            objectName: "lbl_connstatus_" + badge.protocol
            anchors.fill: parent
            anchors.leftMargin: 8; anchors.rightMargin: 8
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: badge.protocol + " · " + badge.status
            font.pixelSize: 12
            color: badge.statusColor
        }
        HoverHandler { id: badgeHover }
        ToolTip.visible: badgeHover.hovered
        ToolTip.text: details
    }
    GridLayout {
        id: toolbar
        objectName: "grp_master_station_toolbar"
        Layout.fillWidth: true
        columns: page.width >= 1150 ? 2 : 1
        columnSpacing: 16; rowSpacing: 8
        Label {
            id: pointCounts
            objectName: "lbl_master_station_counts"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: page.state.counts
            wrapMode: Text.Wrap
            color: page.colors.ink
            HoverHandler { id: countsHover }
            ToolTip.visible: countsHover.hovered
            ToolTip.delay: 500
            ToolTip.text: "已收到点数按可唯一对应的主站点去重，歧义点不计入；点值接收逐条累计。重复上送只增加次数，转发结果请看表格状态。"
        }
        RowLayout {
            id: actions
            objectName: "bar_master_station_actions"
            Layout.fillWidth: toolbar.columns === 1
            Layout.alignment: Qt.AlignRight
            spacing: 4
            Item { Layout.fillWidth: true }
            Switch {
                id: followReceived
                objectName: "chk_master_station_follow"
                text: "跟随接收"
                checked: true
                implicitHeight: 40
                padding: 4
                spacing: 8
                font.pixelSize: 13
                hoverEnabled: true
                onCheckedChanged: if (!checked) { page.receivedPointId = 0; followDelay.stop() }
                ToolTip.visible: hovered
                ToolTip.text: "收到主站点值后高亮并定位到表格对应行"
                indicator: Rectangle {
                    implicitWidth: 38; implicitHeight: 22
                    x: followReceived.leftPadding
                    y: (followReceived.height - height) / 2
                    radius: 6
                    color: followReceived.checked ? page.colors.accent
                        : page.colors.themeColor("#42648e", "#cbd5e1", "#475569")
                    border.color: followReceived.visualFocus ? page.colors.accent
                        : followReceived.checked ? page.colors.accent : page.colors.edge
                    border.width: followReceived.visualFocus ? 2 : 1
                    Rectangle {
                        width: 16; height: 16; radius: 3
                        y: 3
                        x: followReceived.checked ? parent.width - width - 3 : 3
                        color: "white"
                        Behavior on x { NumberAnimation { duration: 130 } }
                    }
                }
                contentItem: Text {
                    text: followReceived.text
                    font: followReceived.font
                    color: page.colors.ink
                    verticalAlignment: Text.AlignVCenter
                    leftPadding: followReceived.indicator.width + followReceived.spacing
                }
            }
            Rectangle {
                objectName: "sep_master_station_follow"
                Layout.preferredWidth: 1; Layout.preferredHeight: 24
                Layout.leftMargin: 2; Layout.rightMargin: 2
                color: page.colors.edge
            }
            Ui.Button { colors: page.colors; objectName: "btn_master_station_start"; text: "开始转发"; primary: true; enabled: page.state.canStart; onClicked: { page.receivedPointId = 0; followDelay.stop(); page.state.start() } }
            Ui.Button { colors: page.colors; objectName: "btn_master_station_pause"; text: page.state.paused ? "继续" : "暂停"; enabled: page.state.running && !page.state.stopping && page.imports.accounts.canOperate; onClicked: page.state.pause() }
            Ui.Button { colors: page.colors; objectName: "btn_master_station_stop"; text: page.state.persistenceFailed ? "重试保存" : "停止转发"; enabled: page.state.canStop; onClicked: page.state.stop() }
            Rectangle {
                objectName: "sep_master_station_connection"
                Layout.preferredWidth: 1; Layout.preferredHeight: 24
                Layout.leftMargin: 6; Layout.rightMargin: 6
                color: page.colors.edge
            }
            ConnectionBadge {
                id: connection104
                objectName: "grp_master_station_connection_104"
                readonly property var channel: page.imports.network.channels[0] || ({})
                protocol: "104"
                status: channel.status || "未连接"
                tone: channel.connected === true ? "connected" : status === "连接中" ? "pending" : "neutral"
                details: "主站对点模块 · 104\n" + (channel.ip || "未配置 IP 地址")
            }
            ConnectionBadge {
                objectName: "grp_master_station_connection_61850"
                protocol: "61850"
                status: page.imports.network.serverConnectionStatus
                tone: page.imports.network.serverConnectionPhase
                details: "IEC 61850 · " + page.imports.network.serverStatus
                    + "\nMMS 会话：" + page.imports.network.sessions.length
            }
            Ui.Button { colors: page.colors; objectName: "btn_master_station_stop_services"; text: "停止通信服务"; onClicked: page.state.stopServices() }
        }
    }
    RowLayout {
        id: filters
        Layout.fillWidth: true
        Ui.Segmented { colors: page.colors; id: type; objectName: "tab_master_station_type"; model: ["遥信","遥测"]; onActivated: page.applyFilter() }
        Ui.Field { colors: page.colors; id: search; objectName: "le_master_station_search"; Layout.fillWidth: true; placeholderText: "搜索主站点、RCD 点、子信号或 Reference"; onTextEdited: page.applyFilter() }
        Ui.CheckBox { colors: page.colors; id: failures; text: "仅看异常"; onClicked: page.applyFilter() }
        Ui.Button { colors: page.colors; text: "清空显示"; enabled: !page.state.busy && page.imports.accounts.canOperate; onClicked: page.state.clear() }
    }
    Ui.ValueTable {
        id: pointTable
        objectName: "tbv_master_station_points"
        colors: page.colors; tableModel: page.state.table; Layout.fillWidth: true
        Layout.preferredHeight: Math.min(pointTable.contentHeight, Math.max(96, viewport.availableHeight - page.fixedContentHeight))
        Layout.minimumHeight: Layout.preferredHeight
        Layout.maximumHeight: Layout.preferredHeight
        widths: [100,240,100,220,260,110,110,280,280,90,150,300,220]
        defaultHiddenColumns: ({7: true, 8: true})
        choiceColumn: 4
        statusColumn: 10
        highlightedKey: followReceived.checked && page.receivedPointId > 0
            ? String(page.receivedPointId) : ""
        choicePopupWidth: 600
        editable: !page.state.busy && page.imports.accounts.canOperate
        onChoiceSelected: function(row, choice) { page.state.selectChild(row, choice) }
    }
}
}
