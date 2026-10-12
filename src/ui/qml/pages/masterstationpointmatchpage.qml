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
    rightPadding: ScrollBar.vertical.visible ? ScrollBar.vertical.width : 0
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: Ui.ScrollBar {
        colors: viewport.colors
        parent: viewport
        anchors.right: parent.right
        y: viewport.topPadding
        height: viewport.availableHeight
    }
ColumnLayout {
    id: page
    width: viewport.availableWidth
    height: implicitHeight
    readonly property QtObject imports: viewport.imports
    readonly property QtObject workflow: viewport.workflow
    readonly property QtObject colors: viewport.colors
    readonly property QtObject state: imports.masterPointMatch
    readonly property var channel104: imports.network.channels[0] || ({})
    property int receivedPointId: 0
    readonly property real fixedContentHeight: toolbar.implicitHeight + filters.implicitHeight
        + spacing * 2
    Component.onCompleted: page.applyFilter()
    function applyFilter(failuresOnly) {
        page.receivedPointId = 0
        pointTable.selectedRow = -1
        followDelay.stop()
        page.state.filter(type.currentIndex + 1, search.text,
            failuresOnly === undefined ? page.state.failuresOnly : failuresOnly)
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
    GridLayout {
        id: toolbar
        objectName: "grp_master_station_toolbar"
        Layout.fillWidth: true
        columns: page.width >= 1150 ? 2 : 1
        columnSpacing: 16; rowSpacing: 8
        RowLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 8
            Label {
                id: pointCounts
                objectName: "lbl_master_station_counts"
                Layout.minimumWidth: 0
                text: page.state.counts
                wrapMode: Text.Wrap
                color: page.colors.ink
                HoverHandler { id: countsHover }
                ToolTip.visible: countsHover.hovered
                ToolTip.delay: 500
                ToolTip.text: "已收到点数按可唯一对应的主站点去重，歧义点不计入；点值接收逐条累计。重复上送只增加次数，转发结果请看表格状态。"
            }
            Rectangle {
                objectName: "sep_master_station_exceptions"
                Layout.preferredWidth: 1; Layout.maximumWidth: 1
                Layout.preferredHeight: 20; Layout.alignment: Qt.AlignVCenter
                Layout.leftMargin: 4; Layout.rightMargin: 4
                color: page.colors.edge
            }
            Ui.Button {
                id: exceptions
                objectName: "btn_master_station_exceptions"
                colors: page.colors
                implicitHeight: 28
                implicitWidth: contentItem.implicitWidth + 16
                leftPadding: 8; rightPadding: 8; topPadding: 3; bottomPadding: 3
                font.pixelSize: 13
                flat: true
                checkable: true
                checked: page.state.failuresOnly
                enabled: page.state.exceptionCount > 0 || page.state.failuresOnly
                text: "异常 " + page.state.exceptionCount
                Accessible.name: type.currentIndex === 0 ? "遥信异常 " + page.state.exceptionCount
                    : "遥测异常 " + page.state.exceptionCount
                Accessible.description: "仅筛选显示，不改变接收、转发与报告；再次点击恢复全部点位"
                Accessible.checkable: true
                Accessible.checked: checked
                onClicked: {
                    page.applyFilter(!page.state.failuresOnly)
                    if (page.state.exceptionCount === 0) search.forceActiveFocus()
                }
                onEnabledChanged: if (!enabled && activeFocus) search.forceActiveFocus()
                ToolTip.visible: hovered
                ToolTip.text: (checked ? "再次点击取消异常筛选" : "点击只显示异常点位")
                    + "；仅筛选显示，不改变接收、转发与报告"
                contentItem: Label {
                    text: exceptions.text
                    font: exceptions.font
                    color: exceptions.enabled ? page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c") : page.colors.muted
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle {
                    radius: 6
                    color: exceptions.checked ? page.colors.themeColor("#3c2b36", "#fff1f2", "#3c2b36")
                        : exceptions.hovered && exceptions.enabled ? page.colors.themeColor("#164b8b", "#edf4ff", "#1c2b3f")
                        : "transparent"
                    border.color: exceptions.checked ? page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c")
                        : exceptions.activeFocus ? page.colors.accent : "transparent"
                    border.width: exceptions.activeFocus ? 2 : 1
                }
            }
            Item { Layout.fillWidth: true }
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
            Ui.Button { colors: page.colors; objectName: "btn_master_station_start"; text: "▷ 开始"; primary: true; enabled: page.state.canStart; onClicked: { page.receivedPointId = 0; followDelay.stop(); page.state.start() } }
            Ui.Button { colors: page.colors; objectName: "btn_master_station_pause"; text: page.state.paused ? "▷ 继续" : "Ⅱ 暂停"; enabled: page.state.running && !page.state.stopping && page.imports.accounts.canOperate; onClicked: page.state.pause() }
            Ui.Button { colors: page.colors; objectName: "btn_master_station_stop"; text: page.state.persistenceFailed ? "重试保存" : "□ 结束"; enabled: page.state.canStop; onClicked: page.state.stop() }
            Rectangle {
                objectName: "sep_master_station_connection"
                Layout.preferredWidth: 1; Layout.preferredHeight: 24
                Layout.leftMargin: 6; Layout.rightMargin: 6
                color: page.colors.edge
            }
            Ui.ConnectionStatus {
                objectName: "grp_master_station_connections"
                colors: page.colors
                Layout.minimumWidth: implicitWidth; Layout.maximumWidth: implicitWidth
                entries: [
                    { "protocol": "104", "status": page.channel104.status || "未连接",
                      "tone": page.channel104.connected === true ? "connected"
                          : page.channel104.status === "连接中" ? "pending" : "neutral",
                      "details": "主站对点模块 · 104\n" + (page.channel104.ip || "未配置 IP 地址"),
                      "objectName": "grp_master_station_connection_104" },
                    { "protocol": "61850", "status": page.imports.network.serverConnectionStatus,
                      "tone": page.imports.network.serverConnectionPhase,
                      "details": "IEC 61850 · " + page.imports.network.serverStatus
                          + "\nMMS 会话：" + page.imports.network.sessions.length,
                      "objectName": "grp_master_station_connection_61850" }
                ]
            }
        }
    }
    RowLayout {
        id: filters
        Layout.fillWidth: true
        spacing: 8
        Ui.Segmented { colors: page.colors; id: type; objectName: "tab_master_station_type"; model: ["遥信","遥测"]; onActivated: page.applyFilter(false) }
        Item { Layout.fillWidth: true }
        Ui.Field { colors: page.colors; id: search; objectName: "le_master_station_search"; Layout.fillWidth: true; Layout.minimumWidth: 100; Layout.preferredWidth: 360; Layout.maximumWidth: 360; placeholderText: "搜索点名、子信号或 Reference"; Accessible.name: "搜索点名、子信号或 Reference"; onTextEdited: page.applyFilter() }
        Ui.Button { colors: page.colors; id: clearDisplay; objectName: "btn_master_station_clear"; text: "清空显示"; enabled: !page.state.busy && page.imports.accounts.canOperate; onClicked: page.state.clear() }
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
