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
    property Component statusBarContent: masterFooter
    Component {
        id: masterFooter
        RowLayout {
            spacing: 16
            Ui.ConnectionStatus {
                objectName: "grp_master_station_connections"
                colors: page.colors
                implicitHeight: 32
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
            Label {
                objectName: "lbl_master_station_counts"
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: page.state.counts
                elide: Text.ElideRight; font.pixelSize: 13; color: page.colors.muted
                HoverHandler { id: countsHover }
                ToolTip.visible: countsHover.hovered
                ToolTip.delay: 500
                ToolTip.text: text + "\n已收到点数按可唯一对应的主站点去重，歧义点不计入；点值接收逐条累计。重复上送只增加次数，转发结果请看表格状态。"
            }
            Label {
                objectName: "lbl_master_station_task_status"
                Layout.maximumWidth: parent.width * 0.3; Layout.minimumWidth: 0
                visible: text.length > 0 && !text.startsWith("就绪")
                text: page.state.message
                elide: Text.ElideRight; font.pixelSize: 12; color: page.colors.muted
                HoverHandler { id: taskHover }
                ToolTip.visible: taskHover.hovered
                ToolTip.text: text
            }
        }
    }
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
    readonly property real fixedContentHeight: filters.implicitHeight + spacing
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
        id: filters
        objectName: "grp_master_station_toolbar"
        Layout.fillWidth: true
        columns: page.width >= executionTools.implicitWidth + displayTools.implicitWidth + columnSpacing ? 2 : 1
        columnSpacing: 16; rowSpacing: 8
        RowLayout {
            id: executionTools
            spacing: 16
            Layout.alignment: Qt.AlignLeft
            Ui.Segmented {
                colors: page.colors; id: type; objectName: "tab_master_station_type"
                model: ["遥信","遥测"]; onActivated: page.applyFilter(false)
                background: Rectangle {
                    radius: 8
                    color: page.colors.themeColor("#1e4273", "#e2eaf5", "#253244")
                    border.color: page.colors.themeColor("#365f93", "#c1cee2", "#40536c")
                }
            }
            Rectangle {
                objectName: "sep_master_station_type"
                Layout.preferredWidth: 1; Layout.preferredHeight: 24
                Layout.alignment: Qt.AlignVCenter
                color: page.colors.themeColor("#365f93", "#c1cee2", "#40536c")
            }
            RowLayout {
                id: actions
                objectName: "bar_master_station_actions"
                spacing: 4
                Switch {
                    id: followReceived
                    objectName: "chk_master_station_follow"
                    text: "跟随接收"
                    checked: true
                    implicitHeight: type.implicitHeight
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
                Ui.Button {
                    colors: page.colors; objectName: "btn_master_station_start"; implicitHeight: type.implicitHeight
                    topPadding: 6; bottomPadding: 6; text: "▷ 开始"; primary: true; enabled: page.state.canStart
                    toolTipText: page.state.startHint
                    Accessible.description: toolTipText
                    onClicked: { page.receivedPointId = 0; followDelay.stop(); page.state.start() }
                }
                Ui.Button { colors: page.colors; objectName: "btn_master_station_pause"; implicitHeight: type.implicitHeight; topPadding: 6; bottomPadding: 6; text: page.state.paused ? "▷ 继续" : "Ⅱ 暂停"; enabled: page.state.running && !page.state.stopping && page.imports.accounts.canOperate; onClicked: page.state.pause() }
                Ui.Button { colors: page.colors; objectName: "btn_master_station_stop"; implicitHeight: type.implicitHeight; topPadding: 6; bottomPadding: 6; text: page.state.persistenceFailed ? "重试保存" : "□ 结束"; enabled: page.state.canStop; onClicked: page.state.stop() }

            }
        }
        RowLayout {
            id: displayTools
            Layout.fillWidth: true; Layout.alignment: Qt.AlignRight
            spacing: 12
            Item { Layout.fillWidth: true }
            Ui.Field { colors: page.colors; id: search; objectName: "le_master_station_search"; implicitHeight: type.implicitHeight; topPadding: 7; bottomPadding: 7; Layout.fillWidth: true; Layout.minimumWidth: 100; Layout.preferredWidth: 360; Layout.maximumWidth: 360; placeholderText: "搜索点名、子信号或 Reference"; Accessible.name: "搜索点名、子信号或 Reference"; onTextEdited: page.applyFilter() }
            Ui.Button {
                colors: page.colors; id: clearDisplay; objectName: "btn_master_station_clear"
                implicitHeight: type.implicitHeight; topPadding: 6; bottomPadding: 6; text: "清空显示"
                enabled: !page.state.busy && page.imports.accounts.canOperate
                toolTipText: "清空全部点的接收、转发结果显示和计数。\n点表、搜索、筛选条件及已保存记录和报告保留。"
                Accessible.description: toolTipText
                onClicked: page.state.clear()
            }
            Ui.DisplayFilter {
                colors: page.colors; objectName: "btn_master_station_filter"
                implicitHeight: type.implicitHeight; topPadding: 6; bottomPadding: 6
                exceptionActionObjectName: "act_master_station_filter_exceptions"
                exceptionsOnly: page.state.failuresOnly
                filterDescription: "仅筛选表格显示，不改变接收、转发与报告"
                onExceptionsToggled: function(onlyExceptions) { page.applyFilter(onlyExceptions) }
            }
        }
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
        onRowClicked: function(row, column) {
            pointTable.selectedRow = row
        }
    }
}
}
