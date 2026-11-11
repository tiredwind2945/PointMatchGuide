import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls" as Ui

ColumnLayout {
    id: panel
    required property QtObject imports
    required property QtObject workflow
    required property QtObject colors
    readonly property QtObject state: imports.preAcceptance
    property bool settingsExpanded: false
    readonly property Item extraToolsContainer: settingsExtras
    readonly property Component statusBarContent: Component {
        RowLayout {
            spacing: 16
            Ui.ConnectionStatus {
                onEntryClicked: protocol => { if (protocol === "104") panel.imports.network.communication.showLogs() }
                colors: panel.colors
                implicitHeight: 32
                entries: {
                    const channels = panel.imports.network.channels
                    const enabled = channels.filter(channel => channel.enabled)
                    const connected = enabled.filter(channel => channel.connected).length
                    const pending = enabled.some(channel => channel.status === "连接中")
                    const failed = enabled.some(channel => channel.failed)
                    const current = Number(panel.imports.network.fields.activeChannel) + 1
                    return [{protocol: "104", interactive: true, status: enabled.length ? connected + "/" + enabled.length + " 已连接" : "未配置",
                        tone: connected === enabled.length && enabled.length ? "connected" : pending ? "pending" : failed ? "failed" : "neutral",
                        details: "控制通道：远动机 " + current + "\n" + panel.state.channelSummary
                            + "\n" + channels.map((channel, index) => channel.enabled
                                ? "远动机 " + (index + 1) + " · " + channel.ip + " · " + channel.status : "").filter(text => text.length).join("\n"),
                        objectName: "grp_preacceptance_connection_104"}]
                }
            }
            Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 22; color: panel.colors.edge }
            Label {
                objectName: "lbl_preacceptance_counts"
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: panel.state.counts
                elide: Text.ElideRight
                font.pixelSize: 13; color: panel.colors.muted
                HoverHandler { id: countsHover }
                ToolTip.visible: countsHover.hovered
                ToolTip.delay: 500
                ToolTip.text: panel.state.counts + "\n人工结论按完整冻结基准统计，不受当前类型、搜索或异常筛选影响。\n" + panel.state.channelSummary
            }
        }
    }
    Component.onCompleted: state.filter(type.currentIndex + 1, displayTools.searchText, state.failuresOnly)
    spacing: 12
    Ui.WorkbenchToolbar {
        colors: panel.colors
        objectName: "bar_preacceptance_controls"
        singleRow: false
        Layout.fillWidth: true
        executionContent: RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Ui.Segmented {
                id: type
                colors: panel.colors
                objectName: "tab_preacceptance_type"
                model: ["遥信", "遥测", "遥控", "遥调"]
                Layout.fillWidth: true
                Layout.minimumWidth: count * 44 + 4
                Layout.preferredWidth: 276
                Layout.maximumWidth: 276
                currentIndex: 0
                onActivated: index => panel.state.filter(index + 1, displayTools.searchText, false)
            }
            Rectangle {
                objectName: "grp_preacceptance_execution"
                implicitWidth: executionButtons.implicitWidth + 12
                implicitHeight: executionButtons.implicitHeight + 12
                radius: 8; color: "transparent"; border.color: panel.colors.edge
                RowLayout {
                    id: executionButtons
                    anchors.fill: parent; anchors.margins: 6
                    spacing: 6
                    Ui.Button {
                        colors: panel.colors; compact: true
                        objectName: "btn_preacceptance_start"
                        text: "▷ 开始"; primary: true
                        enabled: panel.state.canStart
                        Accessible.name: "开始人工预验收"
                        toolTipText: panel.state.startHint
                        onClicked: panel.state.start()
                    }
                    Ui.Button {
                        colors: panel.colors; compact: true
                        objectName: "btn_preacceptance_finish"
                        text: panel.state.persistenceFailed ? "重试保存" : "□ 结束"
                        enabled: panel.state.active
                        Accessible.name: panel.state.persistenceFailed ? "重试保存验收记录" : "结束本轮人工预验收"
                        toolTipText: panel.state.persistenceFailed ? "重试保存待提交的验收记录。" : "结束本轮人工预验收并保留已保存记录。"
                        onClicked: panel.state.persistenceFailed ? panel.state.retrySave() : endRun.open()
                    }
                }
            }
            Ui.Button {
                colors: panel.colors; compact: true
                objectName: "btn_preacceptance_settings"
                text: "模拟设置"
                checkable: true; checked: panel.settingsExpanded
                onClicked: panel.settingsExpanded = !panel.settingsExpanded
                toolTipText: "展开比对参数、继验批次、协议操作与工作台切换"
            }
            Ui.Button {
                colors: panel.colors; compact: true; objectName: "btn_preacceptance_soe"
                text: "SOE 核对"; enabled: !panel.state.busy && panel.state.soeRuns.length > 0
                toolTipText: "选择已结束批次，导入后台 SOE 并核对。"
                onClicked: soeDialog.open()
            }
        }
        displayContent: Ui.DisplayTools {
            id: displayTools
            colors: panel.colors
            Layout.fillWidth: true
            searchObjectName: "le_preacceptance_search"
            clearObjectName: "btn_preacceptance_clear"
            filterObjectName: "btn_preacceptance_filter"
            exceptionActionObjectName: "act_preacceptance_filter_exceptions"
            searchPlaceholder: "搜索主站点名、确认人或说明"
            clearEnabled: panel.state.canClearDisplay
            clearToolTipText: "清空全部点的接收值、通道比对、人工结论显示和计数，并退出异常筛选。\n搜索、验收基准及已保存的批次、验收证据和报告保留。"
            exceptionsOnly: panel.state.failuresOnly
            onSearchEdited: text => panel.state.filter(type.currentIndex + 1, text, panel.state.failuresOnly)
            onClearRequested: panel.state.clearDisplay()
            onExceptionsToggled: enabled => panel.state.filter(type.currentIndex + 1, searchText, enabled)
        }
        contextContent: RowLayout {
            spacing: 8
            Ui.Combo {
                objectName: "cmb_preacceptance_bay"; colors: panel.colors; compact: true
                Layout.preferredWidth: 160; Layout.minimumWidth: 120
                model: panel.state.bayOptions; textRole: "name"; valueRole: "id"
                currentIndex: {
                    for (let i=0; i<model.length; ++i) if (model[i].id === panel.state.selectedBay) return i
                    return 0
                }
                onActivated: panel.state.setBayFilter(currentValue)
                Accessible.name: "按间隔筛选显示"
                ToolTip.visible: hovered; ToolTip.text: "按完整间隔归属筛选显示，执行范围和勾选保留。"
            }
            Ui.Button {
                colors: panel.colors; compact: true
                objectName: "btn_preacceptance_bays"; text: "间隔归属"
                onClicked: bayDialog.open()
            }
        }
    }
    Rectangle {
        visible: panel.settingsExpanded
        Layout.fillWidth: true
        implicitHeight: settings.implicitHeight + 28
        radius: 6; color: panel.colors.surface; border.color: panel.colors.edge
        ColumnLayout {
            id: settings
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            anchors.margins: 14
            spacing: 12
            RowLayout {
                Layout.fillWidth: true
                Label { text: "比对时间窗（ms）"; color: panel.colors.muted }
                Ui.SpinBox {
                    colors: panel.colors
                    objectName: "spb_preacceptance_window"
                    from: 10; to: 300000; value: panel.state.comparisonWindowMs; editable: true
                    enabled: !panel.state.busy
                    onValueModified: panel.state.configureComparison(value, panel.state.ycTolerancePct)
                }
                Label { text: "遥测容差（%）"; color: panel.colors.muted }
                Ui.Field {
                    colors: panel.colors
                    objectName: "le_preacceptance_tolerance"
                    Layout.preferredWidth: 90
                    text: String(panel.state.ycTolerancePct)
                    enabled: !panel.state.busy
                    onEditingFinished: panel.state.configureComparison(panel.state.comparisonWindowMs, Number(text))
                }
                Item { Layout.fillWidth: true }
                Ui.Button {
                    colors: panel.colors
                    objectName: "btn_preacceptance_reload"
                    text: "刷新基准"
                    enabled: !panel.state.busy
                    onClicked: panel.state.reload()
                }
            }
            Label {
                Layout.fillWidth: true; wrapMode: Text.Wrap
                text: panel.state.channelSummary
                color: panel.colors.ink
            }
            Label {
                Layout.fillWidth: true; wrapMode: Text.Wrap
                text: "启用通道均连接后开始；遥信/遥测同时比对，遥控/遥调仅使用当前控制通道。遥测容差以 max(1, 各通道绝对值最大值) 为基准；无协议时标时仅比较接收时间。"
                color: panel.colors.muted
            }
            RowLayout {
                visible: panel.state.resumableRuns.length > 0 && !panel.state.active
                Layout.fillWidth: true
                Ui.Combo {
                    id: resumeRun
                    colors: panel.colors
                    objectName: "cmb_preacceptance_resume"
                    Layout.fillWidth: true
                    model: panel.state.resumableRuns
                    textRole: "label"
                    enabled: !panel.state.busy
                }
                Ui.Button {
                    colors: panel.colors
                    objectName: "btn_preacceptance_resume"
                    text: "继续所选批次"
                    enabled: panel.state.canStart && resumeRun.currentIndex >= 0
                    onClicked: panel.state.resume(panel.state.resumableRuns[resumeRun.currentIndex].id)
                }
            }
            ColumnLayout {
                id: settingsExtras
                Layout.fillWidth: true
                spacing: 12
            }
        }
    }
    Label {
        objectName: "lbl_preacceptance_alert"
        Layout.fillWidth: true; wrapMode: Text.Wrap
        text: panel.state.alert
        visible: text.length > 0
        color: panel.colors.accent
    }
    Ui.ValueTable {
        objectName: "tbv_preacceptance_points"
        colors: panel.colors
        tableModel: panel.state.table
        Layout.fillWidth: true; Layout.fillHeight: true
        Layout.minimumHeight: 180
        frozenColumnCount: 3
        statusColumn: 11
        statusIcons: true
        availabilityIndicators: false
        widths: [80, 85, 240, 130, 120, 210, 90, 120, 260, 120, 210, 240, 600]
        onRowClicked: function (row, column) { panel.state.select(row) }
    }
    RowLayout {
        Layout.fillWidth: true
        Label {
            Layout.fillWidth: true
            text: panel.state.selection.known ? panel.state.selection.name + " · IOA "
                                                + panel.state.selection.ioa : "请选择基准表中的点"
            elide: Text.ElideRight
            color: panel.colors.ink
        }
        Ui.Combo {
            id: status
            colors: panel.colors
            objectName: "cmb_preacceptance_confirmation"
            model: ["通过", "失败", "未测"]
            enabled: panel.state.canConfirm
        }
        Ui.Button {
            colors: panel.colors
            objectName: "btn_preacceptance_confirm"
            text: "保存人工确认"
            enabled: panel.state.canConfirm
            onClicked: panel.state.confirm(["PASS", "FAIL", "UNTESTED"][status.currentIndex], note.text)
        }
    }
    Ui.Field {
        id: note
        colors: panel.colors
        objectName: "le_preacceptance_note"
        Layout.fillWidth: true
        placeholderText: "填写现场核对说明（通过或失败必填）"
        enabled: panel.state.active && !panel.state.persistenceFailed
    }
    Label {
        Layout.fillWidth: true; wrapMode: Text.Wrap
        text: "现场人员核对实际装置和后台后人工确认；接收值、命令回执均不自动判为通过。本结果不代表外部调度主站正式验收。"
        color: panel.colors.muted
        font.pixelSize: 12
    }
    Label {
        Layout.fillWidth: true; wrapMode: Text.Wrap
        text: panel.state.message
        visible: text.length > 0
        color: panel.colors.accent
    }
    Ui.PromptDialog {
        id: endRun
        colors: panel.colors
        parent: Overlay.overlay
        anchors.centerIn: parent
        title: "结束本轮预验收"
        modal: true; tone: "warning"; iconText: "!"
        message: "结束后保留已接收及人工确认记录，未确认点仍为未测。"
        acceptText: "结束本轮"
        width: Math.min(520, panel.width)
        onAccepted: panel.state.finish()
    }
    Ui.ThemedDialog {
        id: soeDialog; objectName: "dlg_preacceptance_soe"; colors: panel.colors
        parent: Overlay.overlay; anchors.centerIn: parent; modal: true
        title: "预验收 SOE 核对"; width: Math.min(1100, parent.width - 24); height: Math.min(720, parent.height - 24)
        standardButtons: Dialog.Close
        property int requestedRun: 0
        function loadRequested() {
            if (requestedRun > 0 && !panel.imports.simulation.backend.busy) {
                const run = requestedRun; requestedRun = 0
                panel.imports.simulation.backend.selectPreAcceptanceRun(run)
            }
        }
        onOpened: { soeRun.currentIndex = 0; requestedRun = panel.state.soeRuns.length ? panel.state.soeRuns[0].id : 0; loadRequested() }
        Connections { target: panel.imports.simulation.backend; function onChanged() { Qt.callLater(soeDialog.loadRequested) } }
        contentItem: ColumnLayout {
            spacing: 8
            Ui.Combo {
                id: soeRun; objectName: "cmb_preacceptance_soe_run"; colors: panel.colors
                Layout.fillWidth: true; model: panel.state.soeRuns; textRole: "label"; valueRole: "id"
                enabled: !panel.imports.simulation.backend.busy
                onActivated: { soeDialog.requestedRun = currentValue; soeDialog.loadRequested() }
            }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: panel.colors.muted
                text: "核对本批次现场发点记录；SOE 结论与人工确认分别保存。中断批次须先继验结束。" }
            Loader {
                Layout.fillWidth: true; Layout.fillHeight: true
                visible: soeRun.currentIndex >= 0 && panel.imports.simulation.backend.revisionSummary.sourceKind === "MASTER_PREACCEPTANCE"
                    && panel.imports.simulation.backend.revisionSummary.sourceRunId === String(soeRun.currentValue)
                Component.onCompleted: setSource("qrc:/qml/backendverificationpage.qml", {"backend":panel.imports.simulation.backend,"colors":panel.colors})
            }
            Label { Layout.fillWidth: true; visible: !panel.imports.simulation.backend.busy
                    && panel.imports.simulation.backend.revisionSummary.sourceRunId !== String(soeRun.currentValue)
                text: "此批次没有 SOE 采集记录；旧批次请新建任务后重新采集。"; color: panel.colors.muted; wrapMode: Text.Wrap }
        }
    }
    Ui.ThemedDialog {
        id: bayDialog; objectName: "dlg_preacceptance_bays"; colors: panel.colors
        parent: Overlay.overlay; anchors.centerIn: parent
        title: "间隔归属管理"; modal: true; standardButtons: Dialog.Close
        width: Math.min(1080, parent ? parent.width - 40 : 1080)
        height: Math.min(760, parent ? parent.height - 40 : 760)
        contentItem: Loader {
            active: bayDialog.visible
            onActiveChanged: {
                if (active) setSource("qrc:/qml/BayAssignmentPanel.qml", {"imports": panel.imports, "colors": panel.colors})
                else source = ""
            }
        }
    }

}
