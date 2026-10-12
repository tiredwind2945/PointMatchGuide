import QtQuick
import "controls" as Ui
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: viewport
    required property QtObject imports
    required property QtObject workflow
    required property QtObject colors
    contentWidth: availableWidth
    clip: true
    rightPadding: ScrollBar.vertical.visible ? ScrollBar.vertical.width : 0
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
ColumnLayout {
    id: page
    objectName: "panel_simulation"
    width: viewport.availableWidth
    height: Math.max(700, viewport.availableHeight, implicitHeight)
    readonly property QtObject imports: viewport.imports
    readonly property QtObject workflow: viewport.workflow
    readonly property QtObject colors: viewport.colors
    readonly property QtObject simulation: imports.simulation
    readonly property QtObject network: imports.network
    property bool backendView: false
    readonly property var columns: ["选择", "RCD 点号", "类型", "RCD 点名称", "RCD Reference", "61850 Reference", "测试值", "实际值", "最近状态", "误差(%)", "失败原因"]
    readonly property var columnWidths: [55,90,70,200,240,260,90,90,120,90,220]
    property var resizedColumnWidths: ({})
    property var hiddenColumns: ({4: true, 5: true})
    readonly property int visibleColumnCount: columns.length - Object.keys(hiddenColumns).length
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
    function applyFilter() { page.simulation.filter(type.currentIndex + 1, ["ALL","AUTO","MANUAL","UNMAPPED","UNTESTED","FAILED"][scope.currentIndex], search.text, failed.checked) }
    function clearFilters() {
        scope.currentIndex = 0; search.text = ""; failed.checked = false
        page.simulation.clearColumnFilters()
        page.applyFilter()
    }
    function openDetails(row) { page.simulation.showDetails(row); details.open() }
    function columnWidth(column) {
        if (hiddenColumns[column]) return 0
        if (resizedColumnWidths[column] !== undefined) return resizedColumnWidths[column]
        const total = columnWidths.reduce((sum, width, index) => sum + (hiddenColumns[index] ? 0 : width), 0)
        const flexible = [3,10].filter(index => !hiddenColumns[index])
        return columnWidths[column] + (flexible.includes(column) ? Math.max(0,table.width-total)/flexible.length : 0)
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
            table.contentX = Math.min(table.contentX, Math.max(0, table.contentWidth - table.width))
        })
    }
    onHiddenColumnsChanged: updateColumnLayout()
    onResizedColumnWidthsChanged: updateColumnLayout()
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
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: 48
        color: "transparent"
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.colors.edge }
        RowLayout {
            anchors.fill: parent; spacing: 8
            Ui.Tab { colors: page.colors; text: "站内远动校核"; checked: !page.backendView; onClicked: page.backendView = false }
            Ui.Tab { colors: page.colors; objectName: "btn_simulation_backend"; text: "后台验证"; checked: page.backendView; onClicked: page.backendView = true }
            Item { Layout.fillWidth: true }
            Label { text: "站内远动校核 · 当前工程"; color: page.colors.muted; font.pixelSize: 13 }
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
            RowLayout {
                Label { text: "104 当前通道：远动机 " + (Number(page.network.fields.activeChannel)+1); color: page.colors.ink }
                Label { text: page.network.channels[Number(page.network.fields.activeChannel)].status; color: page.colors.accent }
                Label { text: "  ·  61850：" + page.network.serverStatus; color: page.simulation.serverReady ? page.colors.ink : page.colors.muted }
                Label { objectName: "lbl_simulation_receiver"; text: "接收方：" + (page.simulation.receiverReady ? "已接入" : "待接入"); color: page.simulation.receiverReady ? page.colors.ink : page.colors.muted }
                Item { Layout.fillWidth: true }
                Action { objectName: "btn_simulation_channel"; text: "通道配置"; onClicked: page.workflow.currentPage = 2 }
                Action { text: "停止通信服务"; enabled: !page.network.busy; onClicked: page.simulation.stopServices() }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: page.colors.edge }
            Item {
                id: simulationToolbar
                Layout.fillWidth: true
                readonly property int controlHeight: 40
                readonly property bool stacked: width < simulationFields.width + simulationActions.width + 16
                implicitHeight: stacked ? simulationFields.height + 12 + simulationActions.height : simulationFields.height
                Row {
                    id: simulationFields
                    spacing: 14
                    enabled: !page.simulation.running
                    Column { spacing: 6; Label { height: 20; text: "关联 / 结果范围"; color: page.colors.muted } Ui.Combo { colors: page.colors; id: scope; height: simulationToolbar.controlHeight; model: ["全部关联状态","仅自动关联","仅人工关联","仅未关联","仅未测","仅失败 / 超时"]; onActivated: page.applyFilter() } }
                    Column { spacing: 6; Label { height: 20; text: "类型"; color: page.colors.muted } Ui.Segmented { colors: page.colors; id: type; objectName: "tab_simulation_type"; height: simulationToolbar.controlHeight; model: ["遥信","遥测"]; onActivated: page.applyFilter() } }
                    Column { visible: page.simulation.requiresTestValue; spacing: 6; Label { height: 20; text: "测试值"; color: page.colors.muted } Field { id: testValue; objectName: "le_simulation_testvalue"; Accessible.name: "遥测一次值 / 遥调设定值"; width: 110; height: simulationToolbar.controlHeight; text: "50" } }
                    Column { spacing: 6; Label { height: 20; text: "间隔（ms）"; color: page.colors.muted } Ui.SpinBox { colors: page.colors; id: interval; width: 110; height: simulationToolbar.controlHeight; from: 10; to: 300000; value: 400; stepSize: 10; editable: true } }
                }
                Row {
                    id: simulationActions
                    spacing: 8
                    x: simulationToolbar.stacked ? 0 : simulationToolbar.width - width
                    y: simulationToolbar.stacked ? simulationFields.height + 12 : simulationFields.height - height
                    Action { height: simulationToolbar.controlHeight; objectName: "btn_simulation_start"; text: page.simulation.paused ? "▷ 继续" : "▷ 开始对点"; primary: true; enabled: page.imports.accounts.canOperate && (page.simulation.canStart || page.simulation.paused); onClicked: page.simulation.paused ? page.simulation.resume() : page.simulation.start(testValue.text, interval.value) }
                    Action { height: simulationToolbar.controlHeight; text: "Ⅱ 暂停"; enabled: page.simulation.running && !page.simulation.paused && !page.simulation.strategyActive; onClicked: page.simulation.pause() }
                    Action { height: simulationToolbar.controlHeight; text: "□ 停止"; enabled: page.simulation.running; onClicked: page.simulation.stop() }
                    Action { height: simulationToolbar.controlHeight; text: "刷新点表"; enabled: !page.simulation.busy && !page.simulation.loading; onClicked: page.simulation.reload() }
                }
            }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: page.simulation.requiresTestValue ? "测试值用于遥测的一次值和遥调设定值；遥信、遥控按原合/分规则执行。" : "遥信、遥控按原合/分规则执行，无需填写测试值。"; color: page.colors.muted }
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
            RowLayout {
                Label { Layout.fillWidth: true; text: page.simulation.counts; color: page.colors.ink }
                Ui.CheckBox { colors: page.colors; id: failed; text: "仅看失败"; enabled: !page.simulation.running; onClicked: page.applyFilter() }
                Field { id: search; objectName: "le_simulation_search"; placeholderText: "搜索点名 / 点号 / Reference"; implicitWidth: 280; height: 40; enabled: !page.simulation.running; onTextEdited: page.applyFilter() }
                Action { objectName: "btn_simulation_clear"; text: "清空筛选"; enabled: !page.simulation.running; onClicked: page.clearFilters() }
                Action { text: "显示列"; onClicked: columnMenu.popup() }
            }
            ColumnLayout {
                Layout.fillWidth: true; Layout.fillHeight: true; spacing: 0
                HorizontalHeaderView {
                    id: header; objectName: "header_simulation"; syncView: table; Layout.fillWidth: true; clip: true
                    TapHandler { acceptedButtons: Qt.RightButton; onTapped: eventPoint => columnMenu.popup(header, eventPoint.position.x, eventPoint.position.y) }
                    delegate: Rectangle {
                        id: headerCell
                        required property var display
                        required property int index
                        implicitWidth: table.columnWidthProvider(index); implicitHeight: 34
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
                            ToolTip.visible: containsMouse && !pressed
                            ToolTip.text: "左右拖动调整列宽；双击恢复默认宽度"
                            Rectangle {
                                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                width: 2; height: 22; radius: 1
                                visible: resizeHandle.containsMouse || resizeHandle.pressed
                                color: page.colors.accent
                            }
                            onPressed: mouse => { startX = mapToItem(null, mouse.x, mouse.y).x; startWidth = headerCell.width }
                            onPositionChanged: mouse => {
                                if (pressed) page.resizeColumn(headerCell.index, startWidth + mapToItem(null, mouse.x, mouse.y).x - startX)
                            }
                            onDoubleClicked: page.resetColumnWidth(headerCell.index)
                        }
                    }
                }
                TableView {
                    id: table; objectName: "tbv_simulation_points"
                    Layout.fillWidth: true; Layout.fillHeight: true
                    Layout.minimumHeight: 184
                    clip: true; model: page.simulation.table
                    columnSpacing: 0; rowSpacing: 0
                    columnWidthProvider: column => page.columnWidth(column)
                    rowHeightProvider: function(row) { return 46 }
                    ScrollBar.horizontal: Ui.ScrollBar { colors: page.colors }
                    ScrollBar.vertical: Ui.ScrollBar { colors: page.colors }
                    delegate: Rectangle {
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
                                cells[7] += session ? " · " + session : ""
                                tableCopyMenu.openCell(parent, eventPoint.position, column > 0 ? cells[column - 1] : "", cells, column !== 0)
                            }
                        }
                        implicitWidth: table.columnWidthProvider(column); implicitHeight: 46
                        activeFocusOnTab: column !== 0
                        Accessible.role: Accessible.Button
                        Accessible.name: String(display) + (column === 8 ? "，" + sessionText : "")
                        Accessible.description: "按 Enter 查看点位详情"
                        Keys.onReturnPressed: page.openDetails(row)
                        Keys.onEnterPressed: page.openDetails(row)
                        color: currentPoint || activeFocus ? (page.colors.themeColor("#164b8b", "#e8f3ff", "#1c2b3f")) : cellHover.hovered ? (page.colors.themeColor("#123d7a", "#f8fafc", "#181f27")) : row%2 ? (page.colors.themeColor("#1a315f", "#f6f8fb", "#151c23")) : page.colors.surface
                        HoverHandler { id: cellHover }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.colors.edge; opacity: 0.5 }
                        Ui.CheckBox { colors: page.colors; anchors.centerIn: parent; visible: column===0; checked: chosen; enabled: executable && !page.simulation.running; Accessible.name: "选择点位第 " + (row+1) + " 行"; onClicked: page.simulation.selectRow(row,checked) }
                        Label { anchors.fill: parent; anchors.margins: 8; anchors.bottomMargin: column===8 ? 23 : 8; visible: column!==0; text: display; color: column===8 && display==="通过" ? (page.colors.themeColor("#62e7b2", "#248360", "#58e58c")) : column===8 && (display==="失败" || display==="超时") ? (page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c")) : page.colors.ink; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter; font.pixelSize: 13 }
                        Label { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 8; visible: column===8; text: page.simulation.paused && currentPoint ? "本轮已暂停" : sessionText; color: page.colors.muted; font.pixelSize: 11; elide: Text.ElideRight }
                        ToolTip.visible: cellHover.hovered && column!==0 && String(display).length>0
                        ToolTip.delay: 500
                        ToolTip.text: String(display) + (column===8 ? " · " + sessionText : "") + "\n双击或按 Enter 查看详情；右键复制"
                        MouseArea { anchors.fill: parent; enabled: column!==0; onClicked: pointCell.forceActiveFocus(); onDoubleClicked: page.openDetails(row) }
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
    Ui.Button { colors: page.colors; id: eventToggle; visible: !page.backendView; text: (checked ? "⌃" : "⌄") + " 执行事件 · " + page.simulation.events.length + " 条"; checkable: true; flat: true }
    ScrollView { visible: !page.backendView && eventToggle.checked; Layout.fillWidth: true; Layout.preferredHeight: 110; TextArea { text: page.simulation.events.join("\n"); readOnly: true; color: page.colors.ink } }
    Ui.ThemedDialog { id: details; colors: page.colors; objectName: "dlg_simulation_details"; title: "点位与映射详情"; anchors.centerIn: parent; width: Math.min(800,page.width-30); modal: true; standardButtons: Dialog.Close; contentItem: ColumnLayout { TextArea { id: detailText; Layout.fillWidth: true; text: page.simulation.details; readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap; color: page.colors.ink } Action { text: "复制详情"; onClicked: { detailText.selectAll(); detailText.copy(); detailText.deselect() } } } }
}

}
