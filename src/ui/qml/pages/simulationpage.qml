import QtQuick
import "controls" as Ui
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: viewport
    required property QtObject imports
    required property QtObject workflow
    required property QtObject colors
    property alias backendView: page.backendView
    property Component statusBarContent: page.backendView ? null : stationFooter
    contentWidth: availableWidth
    clip: true
    rightPadding: ScrollBar.vertical.visible ? ScrollBar.vertical.width : 0
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    Component {
        id: stationFooter
        RowLayout {
            spacing: 12
            Ui.ConnectionStatus {
                objectName: "grp_simulation_connections"; colors: page.colors
                implicitHeight: 32
                Layout.minimumWidth: implicitWidth; Layout.maximumWidth: implicitWidth
                entries: [
                    {protocol: "104", status: page.channel104.status || "未连接", tone: page.simulation.channel104Ready ? "connected" : page.channel104.status === "连接中" ? "pending" : "neutral",
                        details: "当前通道：远动机 " + (Number(page.network.fields.activeChannel)+1) + "\n" + (page.channel104.ip || "未配置 IP 地址"), objectName: "grp_simulation_connection_104"},
                    {protocol: "61850", status: page.network.serverConnectionStatus, tone: page.network.serverConnectionPhase,
                        details: "IEC 61850 · " + page.network.serverStatus + "\nMMS 会话：" + page.network.sessions.length, objectName: "grp_simulation_connection_61850"},
                    {protocol: "接收方", status: page.simulation.receiverReady ? "已接入" : "待接入", tone: page.simulation.receiverReady ? "connected" : "neutral",
                        details: "站内校核需等待 61850 接收方接入", objectName: "lbl_simulation_receiver"}
                ]
            }
            Label {
                id: footerCounts
                objectName: "lbl_simulation_counts"
                Layout.fillWidth: true; Layout.minimumWidth: 0
                readonly property string pointSummary: (type.currentIndex === 0 ? "遥信" : "遥测") + "总点数 " + page.simulation.statistics.total
                    + "   已选 " + page.simulation.statistics.selected
                    + "   已测 " + page.simulation.statistics.tested
                readonly property string groupGap: "&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;"
                text: (type.currentIndex === 0 ? "遥信" : "遥测") + "总点数&nbsp;<b><font color='" + page.colors.ink
                    + "'>" + page.simulation.statistics.total + "</font></b>" + groupGap
                    + "已选&nbsp;<b><font color='" + page.colors.ink + "'>" + page.simulation.statistics.selected + "</font></b>" + groupGap
                    + "已测&nbsp;<b><font color='" + page.colors.ink + "'>" + page.simulation.statistics.tested + "</font></b>" + groupGap
                    + "<font color='" + page.colors.themeColor("#62e7b2", "#248360", "#58e58c")
                    + "'>通过&nbsp;<b>" + page.simulation.statistics.passed + "</b></font>"
                textFormat: Text.RichText
                Accessible.name: pointSummary + "   通过 " + page.simulation.statistics.passed
                color: page.colors.muted; font.pixelSize: 13
                elide: Text.ElideRight
                HoverHandler { id: countsHover }
                ToolTip.visible: countsHover.hovered
                ToolTip.delay: 500
                ToolTip.text: footerCounts.pointSummary + "   通过 " + page.simulation.statistics.passed
                    + "\n统计当前类型全部点位，不受搜索、范围和异常筛选影响。已测、通过使用最近结果，包含加载的历史结果；表格状态下方区分历史与本轮。失败和超时计入异常。"
            }
            Item { Layout.fillWidth: true }
            Label {
                id: footerProgress
                objectName: "lbl_simulation_task_status"
                Layout.fillWidth: true; Layout.minimumWidth: 0
                Layout.preferredWidth: 180; Layout.maximumWidth: 240
                visible: page.simulation.progress !== page.simulation.startHint && !page.simulation.progress.startsWith("就绪")
                text: page.simulation.progress
                color: page.colors.muted; font.pixelSize: 12
                elide: Text.ElideRight
                HoverHandler { id: progressHover }
                ToolTip.visible: progressHover.hovered
                ToolTip.text: footerProgress.text
            }
        }
    }
ColumnLayout {
    id: page
    objectName: "panel_simulation"
    width: viewport.availableWidth
    height: Math.max(viewport.availableHeight, implicitHeight)
    readonly property QtObject imports: viewport.imports
    readonly property QtObject workflow: viewport.workflow
    readonly property QtObject colors: viewport.colors
    readonly property QtObject simulation: imports.simulation
    readonly property QtObject network: imports.network
    readonly property var channel104: network.channels[Number(network.fields.activeChannel)] || ({})
    property bool backendView: false
    property bool settingsExpanded: false
    readonly property var columns: ["选择", "RCD 点号", "RCD 点名称", "测试值", "实际值", "最近状态", "误差(%)", "失败原因", "RCD Reference", "61850 Reference", "类型"]
    readonly property var columnWidths: [55,90,220,90,90,120,90,230,240,260,70]
    property var resizedColumnWidths: ({})
    property var hiddenColumns: ({8: true, 9: true, 10: true})
    readonly property int visibleColumnCount: columns.length - Object.keys(hiddenColumns).length
    readonly property real frozenWidth: {
        let width = 0
        for (let column = 0; column < 3; ++column) width += columnWidth(column)
        return width
    }
    readonly property bool hasScrollableColumns: columns.some((name, index) => index >= 3 && !hiddenColumns[index])
    spacing: 12
    component Action: Ui.Button { colors: page.colors }
    component Field: Ui.Field { colors: page.colors }
    function runStrategy(resume) {
        if (strategyKind.currentIndex >= 3)
            page.simulation.startSequence(strategyKind.currentIndex === 3 ? "COMM" : "YC", strategyHold.value, strategyTimeout.value, strategyKind.currentIndex === 3 ? 0 : Number(sequenceOffset.text), strategyKind.currentIndex === 3 ? 0 : Number(sequenceTolerance.text))
        else if (strategyKind.currentIndex === 2)
            page.simulation.startComposite(compositePoint.currentValue, strategyHold.value, strategyTimeout.value)
        else if (strategyKind.currentIndex === 1)
            page.simulation.startAutoReset(strategyHold.value, strategyTimeout.value, resetDelay.value, resetTolerance.value, resetSkew.value, resume)
        else page.simulation.startSequence("YX", strategyHold.value, strategyTimeout.value, 0, 0)
    }
    Component.onCompleted: page.applyFilter()
    function applyFilter(failuresOnly) { page.simulation.filter(type.currentIndex + 1, ["ALL","AUTO","MANUAL","UNMAPPED","UNTESTED","FAILED"][scope.currentIndex], search.text, failuresOnly === undefined ? page.simulation.failuresOnly : failuresOnly) }
    function openDetails(row) { page.simulation.showDetails(row); details.open() }
    function columnWidth(column) {
        if (hiddenColumns[column]) return 0
        if (resizedColumnWidths[column] !== undefined) return resizedColumnWidths[column]
        const total = columnWidths.reduce((sum, width, index) => sum + (hiddenColumns[index] ? 0 : resizedColumnWidths[index] !== undefined ? resizedColumnWidths[index] : width), 0)
        return columnWidths[column] + (column === 7 ? Math.max(0,tableArea.width-total) : 0)
    }
    function resizeColumn(column, width) {
        const next = Object.assign({}, resizedColumnWidths)
        next[column] = Math.max(column === 0 ? 40 : 64, Math.min(2000, width))
        resizedColumnWidths = next
    }
    function resetColumnWidth(column) {
        const next = Object.assign({}, resizedColumnWidths)
        delete next[column]
        resizedColumnWidths = next
    }
    function toggleColumn(index) {
        if (!hiddenColumns[index] && visibleColumnCount <= 1) return
        const next = Object.assign({}, hiddenColumns)
        if (next[index]) delete next[index]
        else next[index] = true
        hiddenColumns = next
    }
    function updateColumnLayout() {
        Qt.callLater(function() {
            if (!table || !header) return
            table.forceLayout()
            header.forceLayout()
            if (frozenTable.visible) {
                frozenTable.forceLayout()
                frozenHeader.forceLayout()
                frozenTable.contentX = 0
            }
            table.contentX = Math.min(table.contentX, Math.max(0, table.contentWidth - table.width))
        })
    }
    onHiddenColumnsChanged: updateColumnLayout()
    onResizedColumnWidthsChanged: updateColumnLayout()
    Connections {
        target: page.simulation
        function onPointStarted(mappingId) {
            if (!followExecution.checked) return
            followDelay.mappingId = mappingId
            followDelay.restart()
        }
    }
    Timer {
        id: followDelay
        property int mappingId: 0
        interval: 180
        onTriggered: {
            if (!followExecution.checked || !viewport.visible) return
            const row = page.simulation.visibleRowForMapping(mappingId)
            if (row >= 0 && row < table.rows)
                table.positionViewAtRow(row, TableView.AlignVCenter)
        }
    }
    Ui.TableCopyMenu {
        id: tableCopyMenu
        objectName: "menu_simulation_cell"
        colors: page.colors
    }
    Ui.Menu {
        id: columnMenu
        colors: page.colors
        objectName: "menu_simulation_columns"
        title: "显示列"
        Instantiator {
            model: page.columns
            delegate: Ui.MenuItem {
                colors: page.colors
                required property int index
                required property string modelData
                objectName: "menu_simulation_column_" + index
                text: modelData; checkable: true; checked: !page.hiddenColumns[index]
                enabled: page.hiddenColumns[index] === true || page.visibleColumnCount > 1
                onTriggered: page.toggleColumn(index)
            }
            onObjectAdded: (index, object) => columnMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => columnMenu.removeItem(object)
        }
        Ui.MenuSeparator { colors: page.colors }
        Ui.MenuItem { colors: page.colors; objectName: "menu_simulation_columns_all"; text: "显示全部列"; onTriggered: page.hiddenColumns = ({}) }
    }
    Component {
        id: headerDelegate
        Rectangle {
            id: headerCell
            required property var display
            required property int index
            implicitWidth: page.columnWidth(index); implicitHeight: 34
            color: page.colors.themeColor("#123d7a", "#f8fafc", "#181f27")
            Label {
                anchors.fill: parent
                leftPadding: 12; rightPadding: 12
                visible: index !== 0
                text: display; color: page.colors.muted; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
            }
            Rectangle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; width: 1; height: 18; color: page.colors.edge }
            Ui.CheckBox {
                colors: page.colors
                anchors.centerIn: parent
                width: 32; height: 32; visible: index === 0
                enabled: !page.simulation.running
                Accessible.name: "切换当前筛选点位的选择"
                checkState: page.simulation.visibleSelectionState
                onClicked: page.simulation.toggleVisible()
            }
            MouseArea {
                id: resizeHandle
                objectName: "drag_simulation_column_" + headerCell.index
                anchors.right: parent.right; width: 10; height: parent.height
                hoverEnabled: true
                cursorShape: Qt.SplitHCursor
                preventStealing: true
                property real startX
                property real startWidth
                property int draggedColumn
                ToolTip.visible: containsMouse && !pressed
                ToolTip.text: "左右拖动调整列宽；双击恢复默认宽度"
                Rectangle {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    width: 2; height: 22; radius: 1
                    visible: resizeHandle.containsMouse || resizeHandle.pressed
                    color: page.colors.accent
                }
                onPressed: mouse => { draggedColumn = headerCell.index; startX = mapToItem(null, mouse.x, mouse.y).x; startWidth = headerCell.width }
                onPositionChanged: mouse => {
                    if (pressed) page.resizeColumn(draggedColumn, startWidth + mapToItem(null, mouse.x, mouse.y).x - startX)
                }
                onDoubleClicked: page.resetColumnWidth(headerCell.index)
            }
        }
    }
    Component {
        id: cellDelegate
        Rectangle {
            id: pointCell
            objectName: "btn_simulation_detail_" + row + "_" + column
            required property int row
            required property int column
            required property var display
            required property bool chosen
            required property bool executable
            required property string sessionText
            required property bool currentPoint
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: eventPoint => {
                    const cells = tableCopyMenu.modelRowTexts(page.simulation.table, row, [0])
                    const session = page.simulation.paused && currentPoint ? "本轮已暂停" : sessionText
                    cells[4] += session ? " · " + session : ""
                    tableCopyMenu.openCell(parent, eventPoint.position, column > 0 ? cells[column - 1] : "", cells, column !== 0)
                }
            }
            implicitWidth: page.columnWidth(column); implicitHeight: 46
            activeFocusOnTab: column !== 0
            Accessible.role: Accessible.Button
            Accessible.name: String(display) + (column === 5 ? "，" + sessionText : "")
            Accessible.description: "按 Enter 查看点位详情"
            Keys.onReturnPressed: page.openDetails(row)
            Keys.onEnterPressed: page.openDetails(row)
            color: currentPoint || activeFocus ? (page.colors.themeColor("#164b8b", "#e8f3ff", "#1c2b3f")) : cellHover.hovered ? (page.colors.themeColor("#123d7a", "#f8fafc", "#181f27")) : row%2 ? (page.colors.themeColor("#1a315f", "#f6f8fb", "#151c23")) : page.colors.surface
            HoverHandler { id: cellHover }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.colors.edge; opacity: 0.5 }
            Ui.CheckBox { colors: page.colors; anchors.centerIn: parent; visible: column===0; checked: chosen; enabled: executable && !page.simulation.running; Accessible.name: "选择点位第 " + (row+1) + " 行"; onClicked: page.simulation.selectRow(row,checked) }
            Label { anchors.fill: parent; anchors.margins: 8; anchors.bottomMargin: column===5 ? 23 : 8; visible: column!==0; text: display; color: column===5 && display==="通过" ? (page.colors.themeColor("#62e7b2", "#248360", "#58e58c")) : column===5 && (display==="失败" || display==="超时") ? (page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c")) : page.colors.ink; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter; font.pixelSize: 13 }
            Label { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 8; visible: column===5; text: page.simulation.paused && currentPoint ? "本轮已暂停" : sessionText; color: page.colors.muted; font.pixelSize: 11; elide: Text.ElideRight }
            ToolTip.visible: cellHover.hovered && column!==0 && String(display).length>0
            ToolTip.delay: 500
            ToolTip.text: String(display) + (column===5 ? " · " + sessionText : "") + "\n双击或按 Enter 查看详情；右键复制"
            MouseArea { anchors.fill: parent; enabled: column!==0; onClicked: pointCell.forceActiveFocus(); onDoubleClicked: page.openDetails(row) }
        }
    }
    Label { visible: !page.backendView && text.length>0; Layout.fillWidth: true; text: page.simulation.supported ? page.simulation.message : "当前工程模式尚未接入此工作台。"; color: page.colors.accent; wrapMode: Text.Wrap }
    Rectangle {
        visible: !page.backendView
        Layout.fillWidth: true; Layout.fillHeight: true
        Layout.minimumHeight: simulationContent.implicitHeight + 32
        color: page.colors.surface; border.color: page.colors.edge; radius: 8
        ColumnLayout {
            id: simulationContent
            anchors.fill: parent; anchors.margins: 16; spacing: 14
            GridLayout {
                id: toolbar
                objectName: "grp_simulation_toolbar"
                Layout.fillWidth: true
                columns: simulationContent.width >= 1250 ? 2 : 1
                columnSpacing: 16; rowSpacing: 8
                RowLayout {
                    Layout.alignment: Qt.AlignLeft
                    spacing: 8
                    Ui.Segmented {
                        colors: page.colors; id: type; objectName: "tab_simulation_type"
                        model: ["遥信","遥测"]; enabled: !page.simulation.running
                        onActivated: page.applyFilter(false)
                        background: Rectangle {
                            radius: 8
                            color: page.colors.themeColor("#1e4273", "#e2eaf5", "#253244")
                            border.color: page.colors.themeColor("#365f93", "#c1cee2", "#40536c")
                        }
                    }
                    Rectangle {
                        objectName: "sep_simulation_type"
                        Layout.preferredWidth: 1; Layout.preferredHeight: 24
                        Layout.alignment: Qt.AlignVCenter
                        Layout.leftMargin: 2; Layout.rightMargin: 2
                        color: page.colors.themeColor("#365f93", "#c1cee2", "#40536c")
                    }
                    Switch {
                        id: followExecution
                        objectName: "chk_simulation_follow"
                        text: "跟随执行"; checked: true
                        implicitHeight: type.implicitHeight; padding: 4; spacing: 8
                        font.pixelSize: 13; hoverEnabled: true
                        onCheckedChanged: {
                            if (!checked) followDelay.stop()
                            else if (page.simulation.currentRow >= 0 && page.simulation.currentRow < table.rows)
                                table.positionViewAtRow(page.simulation.currentRow, TableView.AlignVCenter)
                        }
                        ToolTip.visible: hovered
                        ToolTip.text: "执行点位变化时定位到表格对应行；筛选隐藏的点位不会改变执行"
                        indicator: Rectangle {
                            implicitWidth: 38; implicitHeight: 22
                            x: followExecution.leftPadding; y: (followExecution.height - height) / 2
                            radius: 6
                            color: followExecution.checked ? page.colors.accent : page.colors.themeColor("#42648e", "#cbd5e1", "#475569")
                            border.color: followExecution.visualFocus ? page.colors.accent : followExecution.checked ? page.colors.accent : page.colors.edge
                            border.width: followExecution.visualFocus ? 2 : 1
                            Rectangle {
                                width: 16; height: 16; radius: 3; y: 3
                                x: followExecution.checked ? parent.width - width - 3 : 3
                                color: "white"
                                Behavior on x { NumberAnimation { duration: 130 } }
                            }
                        }
                        contentItem: Text {
                            text: followExecution.text; font: followExecution.font; color: page.colors.ink
                            verticalAlignment: Text.AlignVCenter
                            leftPadding: followExecution.indicator.width + followExecution.spacing
                        }
                    }
                    Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 24; Layout.leftMargin: 2; Layout.rightMargin: 2; color: page.colors.edge }
                    Action {
                        objectName: "btn_simulation_start"; implicitHeight: type.implicitHeight; topPadding: 6; bottomPadding: 6
                        text: "▷ 开始"; primary: true
                        enabled: page.imports.accounts.canOperate && page.simulation.canStart
                        toolTipText: !page.imports.accounts.canOperate ? "当前账号没有操作权限。" : page.simulation.startHint
                        Accessible.description: toolTipText
                        onClicked: page.simulation.start(testValue.text, interval.value)
                    }
                    Action { objectName: "btn_simulation_pause"; implicitHeight: type.implicitHeight; topPadding: 6; bottomPadding: 6; text: page.simulation.paused ? "▷ 继续" : "Ⅱ 暂停"; enabled: page.imports.accounts.canOperate && page.simulation.running && !page.simulation.strategyActive; onClicked: page.simulation.paused ? page.simulation.resume() : page.simulation.pause() }
                    Action { objectName: "btn_simulation_stop"; implicitHeight: type.implicitHeight; topPadding: 6; bottomPadding: 6; text: "□ 结束"; enabled: page.imports.accounts.canOperate && page.simulation.running; onClicked: page.simulation.stop() }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignRight
                    spacing: 8
                    Item { Layout.fillWidth: true }
                    Action { objectName: "btn_simulation_settings"; implicitHeight: type.implicitHeight; topPadding: 6; bottomPadding: 6; text: "校核设置"; checkable: true; checked: page.settingsExpanded; onClicked: page.settingsExpanded = !page.settingsExpanded; Accessible.description: checked ? "校核设置已展开" : "校核设置已折叠" }
                    Ui.Combo {
                        objectName: "cmb_simulation_bay"; colors: page.colors
                        Layout.preferredWidth: 160; Layout.minimumWidth: 120
                        model: page.simulation.bayOptions; textRole: "name"; valueRole: "id"
                        currentIndex: {
                            for (let i=0; i<model.length; ++i) if (model[i].id === page.simulation.selectedBay) return i
                            return 0
                        }
                        onActivated: page.simulation.setBayFilter(currentValue)
                        ToolTip.visible: hovered; ToolTip.text: "按完整间隔归属筛选显示，执行范围和勾选保留。"
                    }
                    Ui.Button { colors: page.colors; objectName: "btn_simulation_bays"; text: "间隔归属"; onClicked: bayDialog.open() }
                    Ui.Button { colors: page.colors; objectName: "btn_simulation_clear_selection"; text: "清除勾选"; enabled: !page.simulation.busy; onClicked: page.simulation.clearSelection() }
                    Ui.Button { colors: page.colors; objectName: "btn_simulation_select_visible"; text: "勾选可见"; enabled: !page.simulation.busy; onClicked: page.simulation.selectVisible(true) }
                    Field {
                        id: search; objectName: "le_simulation_search"; implicitHeight: type.implicitHeight; topPadding: 7; bottomPadding: 7
                        Layout.fillWidth: true; Layout.minimumWidth: 100
                        Layout.preferredWidth: 360; Layout.maximumWidth: 360
                        placeholderText: "搜索 RCD 点名或 Reference"
                        Accessible.name: "搜索 RCD 点名或 Reference"
                        onTextEdited: page.applyFilter()
                    }
                    Action {
                        objectName: "btn_simulation_clear_results"; implicitHeight: type.implicitHeight
                        topPadding: 6; bottomPadding: 6; text: "清空显示"
                        enabled: !page.simulation.busy && page.imports.accounts.canOperate
                        toolTipText: "清空全部点的校核结果显示和计数，并退出异常筛选。\n点表、勾选、搜索、执行范围及已保存记录和报告保留。"
                        Accessible.description: toolTipText
                        onClicked: page.simulation.clearResults()
                    }
                    Ui.DisplayFilter {
                        objectName: "btn_simulation_filter"
                        implicitHeight: type.implicitHeight; topPadding: 6; bottomPadding: 6
                        exceptionActionObjectName: "act_simulation_filter_exceptions"
                        colors: page.colors
                        exceptionsOnly: page.simulation.failuresOnly
                        onExceptionsToggled: checked => page.applyFilter(checked)
                    }
                }
            }
            Rectangle {
                visible: page.settingsExpanded
                Layout.fillWidth: true
                implicitHeight: settingsContent.implicitHeight + 28
                color: page.colors.surface; border.color: page.colors.edge; radius: 6
                ColumnLayout {
                    id: settingsContent
                    anchors.fill: parent; anchors.margins: 14; spacing: 12
                    RowLayout {
                        Label { text: "执行范围"; color: page.colors.muted }
                        Ui.Combo { colors: page.colors; id: scope; objectName: "cmb_simulation_scope"; model: ["全部关联状态","仅自动关联","仅人工关联","仅未关联","仅未测","仅失败 / 超时"]; enabled: !page.simulation.running; onActivated: page.applyFilter() }
                        Label { visible: page.simulation.requiresTestValue; text: "遥测测试值"; color: page.colors.muted }
                        Field { id: testValue; objectName: "le_simulation_testvalue"; visible: page.simulation.requiresTestValue; Accessible.name: "遥测一次值"; Layout.preferredWidth: 110; enabled: !page.simulation.running; text: "50" }
                        Label { text: "间隔（ms）"; color: page.colors.muted }
                        Ui.SpinBox { colors: page.colors; id: interval; objectName: "spb_simulation_interval"; Layout.preferredWidth: 110; from: 10; to: 300000; value: 400; stepSize: 10; editable: true; enabled: !page.simulation.running }
                        Item { Layout.fillWidth: true }
                    }
                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "使用表格复选框选择执行点位；开始后冻结类型、点位和参数。搜索与异常筛选仅改变显示。"; color: page.colors.muted }
                    RowLayout {
                        Action { objectName: "btn_simulation_channel"; text: "通道配置"; onClicked: page.workflow.currentPage = 2 }
                        Action { objectName: "btn_simulation_refresh"; text: "刷新点表"; enabled: !page.simulation.busy && !page.simulation.loading; onClicked: page.simulation.reload() }
                        Action { text: "显示列"; onClicked: columnMenu.popup() }
                        Item { Layout.fillWidth: true }
                    }
                    Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: page.colors.edge }
                    Label {
                        Layout.fillWidth: true; wrapMode: Text.Wrap
                        text: strategyKind.currentIndex === 3
                            ? "通讯中断：使用工程全部可执行正极性 Gate.LD0.<IED>.netAErr/netBErr 点（不受表格勾选影响）。先全部中断，按点号恢复，最后全部正常校核；会实际切换 IED A/B 网络，停止不自动恢复。"
                            : strategyKind.currentIndex === 4
                            ? "遥测自动：仅勾选已映射遥测。先全部置零，按点号设置 RCD 点号+偏移量，最终全点复核。MMS 输入=目标/变比，104 校核目标工程值；每阶段均需全部启用通道总召和稳定保持。"
                            : strategyKind.currentIndex === 2
                            ? "布尔合成验收：输入更新成功后自动总召全部参与通道，核对目标点并等待总召完成。中断不自动清理输入。"
                            : strategyKind.currentIndex === 1
                            ? "延时自动复归：初始输出按 RCD 极性校核（正 0／反 1）；动作后保持 MMS 输入为 1，观察远动自然复归及稳定保持。判定保存后单独清理输入，清理不作为通过证据；停止或断线不自动清理。"
                            : "全点遥信策略：先全部输入置零并总召校核，再按点号逐点 0→1→0，最后独立全点总召。输出按 RCD 极性校核；所有参与通道完整点集须一致。中断后不自动复归。"
                        color: page.colors.muted
                    }
                    RowLayout {
                        Label { text: "自动策略"; color: page.colors.muted }
                        Ui.Combo { id: strategyKind; objectName: "cmb_simulation_strategy"; colors: page.colors; model: ["主动 0→1→0", "延时自动复归", "合成逻辑", "通讯中断", "遥测自动"]; enabled: !page.simulation.busy && !page.imports.accounts.locked }
                        Item { Layout.fillWidth: true }
                    }
                    Ui.Combo {
                        id: compositePoint; objectName: "cmb_simulation_composite"; colors: page.colors; Layout.fillWidth: true
                        visible: strategyKind.currentIndex === 2; model: page.simulation.compositePoints; textRole: "label"; valueRole: "mappingId"
                        enabled: !page.simulation.busy && !page.imports.accounts.locked
                    }
                    RowLayout {
                        visible: strategyKind.currentIndex === 1
                        Label { text: "预期延时（ms）"; color: page.colors.muted }
                        Ui.SpinBox { id: resetDelay; colors: page.colors; from: 10; to: 300000; value: 1000; editable: true; enabled: !page.simulation.busy && !page.imports.accounts.locked }
                        Label { text: "允许偏差（ms）"; color: page.colors.muted }
                        Ui.SpinBox { id: resetTolerance; colors: page.colors; from: 0; to: 300000; value: 100; editable: true; enabled: !page.simulation.busy && !page.imports.accounts.locked }
                        Item { Layout.fillWidth: true }
                    }
                    RowLayout {
                        visible: strategyKind.currentIndex === 1
                        Label { text: "通道时差上限（ms）"; color: page.colors.muted }
                        Ui.SpinBox { id: resetSkew; colors: page.colors; from: 0; to: 300000; value: 100; editable: true; enabled: !page.simulation.busy && !page.imports.accounts.locked }
                        Item { Layout.fillWidth: true }
                    }
                    RowLayout {
                        visible: strategyKind.currentIndex === 4
                        Label { text: "点号偏移"; color: page.colors.muted }
                        TextField { id: sequenceOffset; objectName: "le_simulation_ycoffset"; text: "0.99"; enabled: !page.simulation.busy; Layout.preferredWidth: 100 }
                        Label { text: "绝对容差（104 工程值单位）"; color: page.colors.muted }
                        TextField { id: sequenceTolerance; objectName: "le_simulation_yctolerance"; text: "0.01"; enabled: !page.simulation.busy; Layout.preferredWidth: 100 }
                    }
                    RowLayout {
                        Label { text: strategyKind.currentIndex >= 3 ? "响应等待/稳定保持（ms）" : strategyKind.currentIndex === 1 ? "稳定保持（ms）" : "阶段保持（ms）"; color: page.colors.muted }
                        Ui.SpinBox { id: strategyHold; colors: page.colors; from: 10; to: 300000; value: 1000; editable: true; enabled: !page.simulation.busy }
                        Label { text: "阶段超时（ms）"; color: page.colors.muted }
                        Ui.SpinBox { id: strategyTimeout; colors: page.colors; from: 10; to: 300000; value: 5000; editable: true; enabled: !page.simulation.busy }
                        Item { Layout.fillWidth: true }
                    }
                    RowLayout {
                        Action { objectName: "btn_simulation_yxstrategy"; text: strategyKind.currentIndex === 3 ? "执行全部通信点" : strategyKind.currentIndex === 4 ? "执行遥测策略" : strategyKind.currentIndex === 2 ? "验收合成逻辑" : strategyKind.currentIndex === 1 ? "验收自动复归" : "执行 0→1→0"; enabled: page.imports.accounts.canOperate && !page.imports.accounts.locked && (strategyKind.currentIndex === 3 ? page.simulation.ready && !page.simulation.busy && page.simulation.channel104Ready && page.simulation.serverReady : strategyKind.currentIndex === 2 ? page.simulation.ready && !page.simulation.busy && page.simulation.channel104Ready && page.simulation.serverReady && page.simulation.receiverReady && compositePoint.currentIndex >= 0 : page.simulation.canStart); onClicked: page.runStrategy(false) }
                        Action { objectName: "btn_simulation_yxresume"; text: "继续所选批次"; enabled: page.imports.accounts.canOperate && !page.imports.accounts.locked && !page.simulation.busy && page.simulation.ready && page.simulation.channel104Ready && page.simulation.serverReady && strategyBatch.currentIndex >= 0 && page.simulation.strategyBatches[strategyBatch.currentIndex].state !== "COMPLETED"; onClicked: strategyResume.open() }
                        Action { text: "重试策略保存"; visible: page.simulation.strategySaveFailed; onClicked: page.simulation.retryStrategySave() }
                        Item { Layout.fillWidth: true }
                    }
                    Ui.Combo {
                        id: strategyBatch; objectName: "cmb_simulation_yxbatch"; colors: page.colors
                        Layout.fillWidth: true; model: page.simulation.strategyBatches; textRole: "label"; valueRole: "runId"
                        enabled: !page.simulation.busy && !page.imports.accounts.locked
                    }
                    Ui.ThemedDialog {
                        id: strategyResume; parent: Overlay.overlay; anchors.centerIn: parent; modal: true
                        colors: page.colors
                        title: "确认现场状态后继验"; standardButtons: Dialog.Ok | Dialog.Cancel
                        width: Math.min(520, page.width)
                        height: Math.min(420, parent.height - 32)
                        contentItem: ScrollView {
                            id: resumeViewport; contentWidth: availableWidth; clip: true
                            Label { width: resumeViewport.availableWidth; wrapMode: Text.Wrap; color: page.colors.ink; text: (strategyBatch.currentIndex >= 0 ? page.simulation.strategyBatches[strategyBatch.currentIndex].detail + "\n\n" : "") + "请先确认现场装置和信号状态。继续使用原点集及参数。普通遥信跳过已通过点，从首个未通过点重做；通讯/遥测策略先重建并重新验证上次已验证全点状态，再执行剩余步骤；不会沿用旧反馈。当前筛选不改变原批次，文件、映射和通道必须保持一致。" }
                        }
                        onAccepted: page.simulation.resumeStrategyBatch(strategyBatch.currentValue)
                    }
                }
            }
            ColumnLayout {
                Layout.fillWidth: true; Layout.fillHeight: true; spacing: 0
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    HorizontalHeaderView {
                        id: frozenHeader; objectName: "header_simulation_frozen"
                        visible: page.frozenWidth > 0
                        Layout.preferredWidth: page.frozenWidth
                        Layout.minimumWidth: page.frozenWidth
                        Layout.maximumWidth: page.frozenWidth
                        syncView: visible ? frozenTable : null
                        clip: true
                        delegate: headerDelegate
                        TapHandler { acceptedButtons: Qt.RightButton; onTapped: eventPoint => columnMenu.popup(frozenHeader, eventPoint.position.x, eventPoint.position.y) }
                    }
                    HorizontalHeaderView {
                        id: header; objectName: "header_simulation"
                        syncView: table; Layout.fillWidth: true; clip: true
                        delegate: headerDelegate
                        TapHandler { acceptedButtons: Qt.RightButton; onTapped: eventPoint => columnMenu.popup(header, eventPoint.position.x, eventPoint.position.y) }
                    }
                }
                Item {
                    id: tableArea
                    Layout.fillWidth: true; Layout.fillHeight: true
                    Layout.minimumHeight: 184
                    RowLayout {
                        anchors.fill: parent
                        spacing: 0
                        TableView {
                            id: frozenTable; objectName: "tbv_simulation_frozen_points"
                            visible: page.frozenWidth > 0
                            Layout.preferredWidth: page.frozenWidth
                            Layout.minimumWidth: page.frozenWidth
                            Layout.maximumWidth: page.frozenWidth
                            Layout.fillHeight: true
                            model: page.simulation.table
                            syncView: visible ? table : null
                            syncDirection: Qt.Vertical
                            flickableDirection: Flickable.VerticalFlick
                            clip: true
                            columnSpacing: 0; rowSpacing: 0
                            columnWidthProvider: column => column < 3 ? page.columnWidth(column) : 0
                            rowHeightProvider: function(row) { return 46 }
                            delegate: cellDelegate
                        }
                        TableView {
                            id: table; objectName: "tbv_simulation_points"
                            Layout.fillWidth: true; Layout.fillHeight: true
                            clip: true; model: page.simulation.table
                            columnSpacing: 0; rowSpacing: 0
                            columnWidthProvider: column => column >= 3 ? page.columnWidth(column) : 0
                            rowHeightProvider: function(row) { return 46 }
                            ScrollBar.horizontal: Ui.ScrollBar { colors: page.colors }
                            ScrollBar.vertical: Ui.ScrollBar { colors: page.colors }
                            delegate: cellDelegate
                        }
                    }
                    Binding {
                        target: table
                        property: "contentHeight"
                        when: page.frozenWidth > 0 && !page.hasScrollableColumns
                        value: table.rows * 46
                        restoreMode: Binding.RestoreBindingOrValue
                    }
                    Label { anchors.centerIn: parent; visible: table.rows===0; text: page.simulation.loading ? "正在加载点表…" : "没有符合条件的 RCD 点位"; color: page.colors.muted }
                }
            }
        }
    }
    Loader {
        Layout.fillWidth: true; Layout.fillHeight: true; visible: page.backendView
        Component.onCompleted: setSource("qrc:/qml/backendverificationpage.qml", {"backend": page.simulation.backend, "colors": page.colors})
    }
    Ui.ThemedDialog { id: details; colors: page.colors; objectName: "dlg_simulation_details"; title: "点位与映射详情"; anchors.centerIn: parent; width: Math.min(800,page.width-30); modal: true; standardButtons: Dialog.Close; contentItem: ColumnLayout { TextArea { id: detailText; Layout.fillWidth: true; text: page.simulation.details; readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap; color: page.colors.ink } Action { text: "复制详情"; onClicked: { detailText.selectAll(); detailText.copy(); detailText.deselect() } } } }
    Ui.ThemedDialog {
        id: bayDialog; objectName: "dlg_simulation_bays"; colors: page.colors
        parent: Overlay.overlay; anchors.centerIn: parent
        title: "间隔归属管理"; modal: true; standardButtons: Dialog.Close
        width: Math.min(1080, parent ? parent.width - 40 : 1080)
        height: Math.min(760, parent ? parent.height - 40 : 760)
        contentItem: Loader {
            active: bayDialog.visible
            onActiveChanged: {
                if (active) setSource("qrc:/qml/BayAssignmentPanel.qml", {"imports": page.imports, "colors": page.colors})
                else source = ""
            }
        }
    }

}

}
