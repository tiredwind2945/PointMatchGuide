import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import PointMatch.Clipboard 1.0
import "controls" as Ui

Ui.WorkbenchViewport {
    id: viewport
    objectName: "scv_station_automatic"
    required property QtObject imports
    required property QtObject workflow
    property bool backendView: false
    TableClipboard { id: timeClipboard }
    property Component statusBarContent: footer
    implicitHeight: 0
    contentHeight: page.implicitHeight
    function showLogPrompt() {
        if (visible && page.automatic.logPromptPending && !settings.visible && !logs.visible && !details.visible)
            logPrompt.open()
    }
    function openLogs() {
        const revision = page.backend.revisionSummary
        if (logs.runKey !== revision.sourceRunId) {
            logs.runKey = revision.sourceRunId || ""
            threshold.text = page.automatic.completed ? String(revision.nameThreshold) : "1.0"
            windowSeconds.value = page.automatic.completed ? revision.windowSeconds : 60
            advanced.visible = false
        }
        logs.open()
    }
    function validateLogParameters() {
        if (threshold.acceptableInput) return true
        advanced.visible = true
        threshold.forceActiveFocus()
        return false
    }
    Component.onCompleted: Qt.callLater(showLogPrompt)
    onVisibleChanged: Qt.callLater(showLogPrompt)
    Connections {
        target: page.automatic
        function onChanged() {
            if (!page.automatic.hasCurrentRun || page.automatic.running) { logPrompt.close(); logs.close() }
            Qt.callLater(viewport.showLogPrompt)
        }
    }
    Connections {
        target: page.backend
        function onChanged() {
            if ((page.backend.revisionSummary.sourceFile || "").length > 0) logPrompt.close()
        }
    }
Column {
    id: page
    width: viewport.availableWidth
    readonly property QtObject imports: viewport.imports
    readonly property QtObject workflow: viewport.workflow
    readonly property QtObject colors: viewport.colors
    readonly property QtObject automatic: imports.simulation.automatic
    readonly property QtObject backend: imports.simulation.backend
    spacing: 12
    component Action: Ui.Button { colors: page.colors; compact: true }
    component IconAction: Action {
        implicitWidth: implicitHeight; leftPadding: 8; rightPadding: 8
        display: AbstractButton.IconOnly
        toolTipText: text
        Accessible.name: text
    }
    Component {
        id: footer
        RowLayout {
            spacing: 16
            Ui.ConnectionStatus {
                objectName: "grp_simulation_connections"; colors: page.colors; implicitHeight: 32
                entries: {
                    const channels = page.imports.network.channels
                    const enabled = channels.filter(channel => channel.enabled)
                    const connected = enabled.filter(channel => channel.connected).length
                    const pending = enabled.some(channel => channel.status === "连接中")
                    const failed = enabled.some(channel => channel.failed)
                    return [
                        {protocol: "104", status: enabled.length === 1 ? enabled[0].status
                            : enabled.length ? connected + "/" + enabled.length + " 已连接" : "未配置",
                         tone: enabled.length && connected === enabled.length ? "connected" : pending ? "pending" : failed ? "failed" : "neutral",
                         details: "站内远动校核 · 104\n" + (enabled.length
                            ? channels.map((channel, index) => channel.enabled
                                ? "远动机 " + (index + 1) + " · " + channel.ip + " · " + channel.status : "").filter(text => text.length).join("\n")
                            : "未配置启用的网关机 104 通道"),
                         objectName: "grp_simulation_connection_104"},
                        {protocol: "61850", status: page.imports.network.serverConnectionStatus,
                         tone: page.imports.network.serverConnectionPhase,
                         details: "IEC 61850 · " + page.imports.network.serverStatus
                            + "\nMMS 会话：" + page.imports.network.sessions.length,
                         objectName: "grp_simulation_connection_61850"}
                    ]
                }
            }
            Label {
                id: taskStatus
                objectName: "lbl_simulation_status"; color: page.colors.accent
                text: page.automatic.running ? page.automatic.progressText
                    : page.automatic.message.length > 0 && page.automatic.message !== page.automatic.startHint
                        ? page.automatic.message : page.automatic.phase
                visible: text.length > 0 && text !== "待开始自动校核"
                elide: Text.ElideRight; Layout.fillWidth: true; Layout.minimumWidth: 0
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: 12
                readonly property string details: [text, page.automatic.phase, page.automatic.message]
                    .filter((value, index, values) => value.length > 0 && values.indexOf(value) === index).join("\n")
                Accessible.description: details
                HoverHandler { id: statusHover }
                ToolTip.visible: statusHover.hovered
                ToolTip.text: details
            }
            Item { Layout.fillWidth: true; visible: !taskStatus.visible }
            Action { objectName: "btn_simulation_retry_save"; text: "重试结果保存"; visible: page.automatic.saveFailed; onClicked: page.automatic.retrySave() }
            Action { objectName: "btn_backend_retry_save"; text: "重试证据保存"; visible: page.backend.persistenceFailed; onClicked: page.backend.retryCaptureSave() }
        }
    }
    Ui.WorkbenchToolbar {
        id: taskCard
        objectName: "grp_simulation_toolbar"
        width: page.width
        singleRow: true
        executionContent: RowLayout {
            id: executionTools
            spacing: 4; Layout.alignment: Qt.AlignLeft
            RowLayout {
                spacing: 4; Layout.alignment: Qt.AlignLeft
                Action {
                    objectName: "btn_simulation_start"
                    text: page.automatic.needsLogVerification ? "▷ 重新开始" : "▷ 开始"; primary: true; enabled: page.automatic.canStart
                    toolTipText: page.automatic.startHint; Accessible.description: toolTipText
                    onClicked: page.automatic.start()
                }
                Action {
                    objectName: "btn_simulation_pause"
                    text: page.automatic.paused ? "▷ 继续" : page.automatic.pausing ? "暂停中" : "Ⅱ 暂停"; enabled: page.automatic.running && !page.automatic.finishing && !page.automatic.pausing
                    toolTipText: page.automatic.paused ? "继续后续阶段，不重发已完成阶段。" : "完成当前点合分后暂停，不开始下一点。"
                    Accessible.description: toolTipText
                    onClicked: page.automatic.paused ? page.automatic.resume() : page.automatic.pause()
                }
                Action {
                    objectName: "btn_simulation_stop"
                    text: "□ 结束"; enabled: page.automatic.running && !page.automatic.finishing
                    toolTipText: "完成当前点合分后停止后续点，等待终态校核及证据保存后继续核对后台日志。"
                    Accessible.description: toolTipText
                    onClicked: page.automatic.finishSending()
                }
            }
            Rectangle {
                objectName: "sep_simulation_settings"
                Layout.preferredWidth: 1; Layout.preferredHeight: 24
                Layout.leftMargin: 8; Layout.rightMargin: 8
                color: page.colors.edge; Accessible.ignored: true
            }
            IconAction { objectName: "btn_simulation_settings"; text: "校核设置"; icon.source: "qrc:/qml/assets/settings.svg"; enabled: page.automatic.canConfigure; onClicked: settings.open() }
            IconAction {
                objectName: "btn_backend_import"; text: "后台日志核对"; icon.source: "qrc:/qml/assets/log.svg"
                primary: page.automatic.needsLogVerification
                enabled: page.automatic.hasCurrentRun && page.backend.canImport
                toolTipText: enabled ? text
                    : page.automatic.saveFailed || page.backend.persistenceFailed ? "证据保存失败，请先在状态栏重试保存。"
                    : page.automatic.running ? "请等待本轮自动校核结束并保存证据，再核对后台日志。"
                    : page.automatic.busy || page.backend.busy ? "正在处理本轮校核证据或后台日志，请稍候。"
                    : !page.automatic.hasCurrentRun ? "请先完成本轮自动校核，再导入后台日志。"
                    : "本轮暂不可核对，请检查操作权限及校核证据状态。"
                onClicked: viewport.openLogs()
            }
        }
        displayContent: Ui.DisplayTools {
            id: displayTools
            colors: page.colors
            Layout.fillWidth: true
            searchObjectName: "le_simulation_search"
            clearObjectName: "btn_simulation_clear"
            filterObjectName: "btn_simulation_filter"
            exceptionActionObjectName: "act_simulation_filter_exceptions"
            searchPlaceholder: "搜索点名或 Reference"
            clearEnabled: page.automatic.canConfigure
            clearToolTipText: "清空全部点的校核结果显示和计数。\n点表、搜索、筛选条件及已保存证据和报告保留。"
            exceptionsOnly: page.automatic.problemsOnly
            filterDescription: "仅筛选表格显示，不改变本轮执行范围、后台核对与报告"
            onSearchEdited: text => page.automatic.filter(text, page.automatic.problemsOnly)
            onClearRequested: { table.selectedRow = -1; page.automatic.clear() }
            onExceptionsToggled: onlyExceptions => page.automatic.filter(searchText, onlyExceptions)
        }
    }
    Ui.ValueTable {
        id: table; objectName: "tbv_simulation_points"
        width: page.width
        height: Math.max(320, viewport.availableHeight - taskCard.height - page.spacing)
        colors: page.colors; tableModel: page.automatic.table
        widths: [100,260,100,220,260,140,220,200,150,350,110,130,300,300,190]
        frozenColumnCount: 2
        defaultHiddenColumns: ({9: true,10: true,11: true,12: true,13: true})
        alwaysVisibleColumns: [14]
        choiceColumn: 4
        choicePopupWidth: 600
        editable: page.automatic.canConfigure
        statusColumn: 6
        statusIcons: true
        availabilityIndicators: false
        emptyText: page.automatic.ready ? "当前筛选没有匹配的主站遥信" : "请导入主站点表并检查遥信关联"
        onRowDoubleClicked: function(row, column) { page.automatic.showDetails(row); details.open() }
        onChoiceSelected: function(row, choice) { page.automatic.selectChild(row, choice) }
    }
    Ui.ThemedDialog {
        id: settings; objectName: "dlg_simulation_settings"; parent: Overlay.overlay; colors: page.colors
        anchors.centerIn: parent; modal: true; closePolicy: Popup.CloseOnEscape
        title: "校核设置"; width: Math.min(480, viewport.width - 24)
        standardButtons: Dialog.Ok | Dialog.Cancel; acceptText: "保存"; acceptObjectName: "btn_simulation_settings_save"
        onOpened: interval.value = page.automatic.intervalMs
        onAccepted: page.automatic.saveInterval(interval.value)
        onClosed: Qt.callLater(viewport.showLogPrompt)
        contentItem: ColumnLayout {
            spacing: 12
            Label { text: "发送间隔（ms）"; color: page.colors.ink }
            Ui.SpinBox { id: interval; objectName: "spb_simulation_interval"; colors: page.colors; from: 10; to: 300000; value: 200; editable: true; enabled: page.automatic.canConfigure; Accessible.name: "自动遥信发送间隔，毫秒" }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "先将全部可执行点输出置分，再逐点置合、置分。各阶段等待反馈或超时，并保持设定的最小间隔；取反点自动换算模拟输入。"; color: page.colors.muted }
        }
    }
    Ui.ThemedDialog {
        id: logPrompt; objectName: "dlg_simulation_log_prompt"; parent: Overlay.overlay; colors: page.colors
        anchors.centerIn: parent; modal: true; closePolicy: Popup.CloseOnEscape
        title: "待核对后台日志"; width: Math.min(560, viewport.width - 24)
        standardButtons: Dialog.Ok | Dialog.Cancel
        acceptText: "导入后台日志"; rejectText: "稍后导入"
        acceptObjectName: "btn_simulation_prompt_import"; rejectObjectName: "btn_simulation_prompt_later"
        onOpened: page.automatic.dismissLogPrompt()
        onAccepted: viewport.openLogs()
        contentItem: ColumnLayout {
            spacing: 12
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.ink; text: "自动发送与 104 接收检查已结束，证据已保存。请导入本轮后台遥信日志，完成本轮核对。" }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; text: "主站遥信 " + page.automatic.statistics.total + " 点，104 通过 " + page.automatic.statistics.received + " 点。存在异常或未完成点时，仍需核对后台日志。" }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; text: "选择稍后导入后，可通过状态栏右侧“导入后台日志”或工具栏日志图标继续；核对完成后才能查看报告。" }
        }
    }
    Ui.ThemedDialog {
        id: logs; objectName: "dlg_simulation_backend_log"; parent: Overlay.overlay; colors: page.colors
        property string runKey: ""
        anchors.centerIn: parent; modal: true; closePolicy: Popup.CloseOnEscape
        title: "本轮后台日志核对"; width: Math.min(720, viewport.width - 24); height: Math.min(620, viewport.height - 24)
        standardButtons: Dialog.Close
        onClosed: Qt.callLater(viewport.showLogPrompt)
        contentItem: ScrollView {
            objectName: "scv_backend_log_content"
            contentWidth: availableWidth; contentHeight: logContent.implicitHeight; clip: true
            ColumnLayout {
                id: logContent; width: parent.width; spacing: 8
                RowLayout {
                    Layout.fillWidth: true
                    Label { Layout.fillWidth: true; text: "本轮执行时间（本地时间）"; font.bold: true; color: page.colors.ink }
                    Action {
                        objectName: "btn_backend_copy_run_time"; text: "复制时间范围"
                        enabled: page.backend.logImportSummary.canCopyRunTime
                        toolTipText: "复制本轮起止时间，便于在监控后台导出覆盖本轮的遥信日志。"
                        onClicked: timeClipboard.copyCell(page.backend.logImportSummary.runTimeRange)
                    }
                }
                Label {
                    objectName: "lbl_backend_run_time"
                    Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.ink
                    text: page.backend.logImportSummary.runTimeRange
                }
                Label {
                    id: fileHelp
                    objectName: "lbl_backend_file_help"
                    Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted
                    visible: !page.backend.logImportSummary.hasLog
                    text: "支持 CSV、TXT、XLSX。请从监控后台导出覆盖上述时间范围的本轮遥信日志；东方电子请选择“历史事项表”（可无扩展名），操作记录表不作为变位证据。"
                }
                Flow {
                    Layout.fillWidth: true; spacing: 8
                    Action { objectName: "btn_backend_choose_file"; text: "选择日志并核对"; primary: true; enabled: page.backend.canImport && threshold.acceptableInput; toolTipText: threshold.acceptableInput ? fileHelp.text : thresholdError.text; onClicked: if (viewport.validateLogParameters()) importLog.open() }
                    Action { objectName: "btn_backend_verify"; text: "重新核对"; enabled: page.backend.canVerify && threshold.acceptableInput; toolTipText: threshold.acceptableInput ? "" : thresholdError.text; onClicked: if (viewport.validateLogParameters()) page.backend.verify(Number(threshold.text), windowSeconds.value) }
                    Action { objectName: "btn_backend_export"; text: "导出核对明细"; enabled: page.backend.canExport; onClicked: exportLog.open() }
                }
                Label {
                    objectName: "lbl_backend_log_file"
                    Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.ink
                    visible: page.backend.logImportSummary.hasLog
                    text: "已导入：" + page.backend.logImportSummary.fileName
                }
                Label {
                    objectName: "lbl_backend_log_range"
                    Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted
                    visible: page.backend.logImportSummary.hasLog
                    text: "识别日志 " + page.backend.logImportSummary.eventCount + " 条 · 时间范围（本地）："
                        + page.backend.logImportSummary.historyTimeRange
                        + (page.backend.logImportSummary.untimedEventCount > 0
                            ? "\n其中 " + page.backend.logImportSummary.untimedEventCount + " 条无有效时标。" : "")
                }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.accent; text: page.backend.message }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; text: page.backend.summary }
                Action { objectName: "btn_backend_advanced"; text: "高级核对设置与证据"; checkable: true; checked: advanced.visible; enabled: !page.backend.busy; onClicked: advanced.visible = !advanced.visible }
                ColumnLayout {
                    id: advanced; visible: false; Layout.fillWidth: true; spacing: 8
                    Label { text: "名称匹配阈值（0～1）"; color: page.colors.ink }
                    Ui.Field { id: threshold; objectName: "le_backend_name_threshold"; colors: page.colors; text: "1.0"; enabled: !page.backend.busy; Accessible.name: "主站点名与后台对象名称匹配阈值，1表示完全匹配"; Accessible.description: acceptableInput ? "" : thresholdError.text; validator: DoubleValidator { bottom: 0; top: 1; decimals: 3; notation: DoubleValidator.StandardNotation; locale: "C" } }
                    Label {
                        id: thresholdError; objectName: "lbl_backend_name_threshold_error"
                        Layout.fillWidth: true; wrapMode: Text.Wrap
                        visible: !threshold.acceptableInput
                        text: "请输入 0～1 范围内的有效名称匹配阈值，不能留空。"
                        color: "#cc5353"
                    }
                    Label { text: "配对时间窗（秒）"; color: page.colors.ink }
                    Ui.SpinBox { id: windowSeconds; objectName: "spb_backend_window"; colors: page.colors; from: 1; to: 3600; value: 60; editable: true; enabled: !page.backend.busy }
                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; text: "默认按完整主站点名匹配，时间窗用于寻找候选，同名歧义不判通过。修改规则后须重新核对。" }
                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; text: "本轮任务：" + (page.backend.revisionSummary.sourceRunId || "尚未开始") + "\n日志 SHA-256：" + (page.backend.revisionSummary.sourceSha256 || "尚未导入") }
                }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; text: "导入成功后自动核对，结果回填主站点表。时间范围用于辅助选择文件，最终结论以逐条核对结果为准。" }
            }
        }
    }
    FileDialog { id: importLog; objectName: "dlg_simulation_import_log"; title: "导入本轮监控后台遥信日志"; fileMode: FileDialog.OpenFile; nameFilters: ["遥信日志 (*.csv *.txt *.xlsx)", "所有文件 (*)"]; onAccepted: if (viewport.validateLogParameters()) page.backend.importAndVerifyLog(selectedFile, Number(threshold.text), windowSeconds.value) }
    FileDialog { id: exportLog; title: "导出本轮后台日志核对明细"; fileMode: FileDialog.SaveFile; defaultSuffix: "xlsx"; nameFilters: ["Excel (*.xlsx)"]; onAccepted: page.backend.exportResults(selectedFile) }
    Ui.ThemedDialog {
        id: details; objectName: "dlg_simulation_point_details"; parent: Overlay.overlay; colors: page.colors; anchors.centerIn: parent; modal: true
        title: "本轮遥信完整记录"; width: Math.min(900, page.width - 24); height: Math.min(600, page.height - 24); standardButtons: Dialog.Close
        onClosed: Qt.callLater(viewport.showLogPrompt)
        contentItem: ScrollView { TextArea { text: page.automatic.detail; readOnly: true; selectByMouse: true; wrapMode: Text.Wrap; color: page.colors.ink } }
    }
}
}
