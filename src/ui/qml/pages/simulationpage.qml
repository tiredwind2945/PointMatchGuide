import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import "controls" as Ui

ScrollView {
    id: viewport
    objectName: "scv_station_automatic"
    required property QtObject imports
    required property QtObject workflow
    required property QtObject colors
    property bool backendView: false
    property Component statusBarContent: footer
    implicitHeight: 0
    contentWidth: availableWidth
    contentHeight: page.implicitHeight
    clip: true
    rightPadding: 10
    ScrollBar.vertical: Ui.ScrollBar { colors: viewport.colors }
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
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
    readonly property int toolbarHeight: 36
    spacing: 10
    component Action: Ui.Button { colors: page.colors; implicitHeight: page.toolbarHeight; topPadding: 6; bottomPadding: 6 }
    component IconAction: Action {
        implicitWidth: page.toolbarHeight; leftPadding: 8; rightPadding: 8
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
            Item { Layout.fillWidth: true }
            Label {
                objectName: "lbl_simulation_status"; color: page.colors.accent
                text: page.automatic.message.length > 0 && page.automatic.message !== page.automatic.startHint
                    ? page.automatic.message : page.automatic.phase
                elide: Text.ElideRight; Layout.minimumWidth: 0; Layout.maximumWidth: 400
                HoverHandler { id: statusHover }
                ToolTip.visible: statusHover.hovered
                ToolTip.text: text === page.automatic.phase ? text : page.automatic.phase + "\n" + text
            }
        }
    }
    Column {
        id: taskCard
        width: page.width
        spacing: 8
        ColumnLayout {
            width: parent.width; spacing: 8
            GridLayout {
                objectName: "grp_simulation_toolbar"
                Layout.fillWidth: true
                columns: page.width >= executionTools.implicitWidth + displayTools.implicitWidth + columnSpacing ? 2 : 1
                columnSpacing: 16; rowSpacing: 8
                RowLayout {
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
                            text: page.automatic.paused ? "▷ 继续" : "Ⅱ 暂停"; enabled: page.automatic.running
                            toolTipText: page.automatic.paused ? "继续后续发送，不重发已发送的点。" : "暂停后续发送，仍采集已发点的反馈。"
                            Accessible.description: toolTipText
                            onClicked: page.automatic.paused ? page.automatic.resume() : page.automatic.pause()
                        }
                        Action {
                            objectName: "btn_simulation_stop"
                            text: "□ 结束"; enabled: page.automatic.running
                            toolTipText: "结束本轮发送并保留实际模拟值，结果保存后继续核对后台日志。"
                            Accessible.description: toolTipText
                            onClicked: page.automatic.stop()
                        }
                    }
                    Rectangle {
                        objectName: "sep_simulation_settings"
                        Layout.preferredWidth: 1; Layout.preferredHeight: 24
                        Layout.leftMargin: 8; Layout.rightMargin: 8
                        color: page.colors.edge; Accessible.ignored: true
                    }
                    IconAction { objectName: "btn_simulation_settings"; text: "校核设置"; icon.source: "qrc:/qml/assets/settings.svg"; enabled: page.automatic.canConfigure; onClicked: settings.open() }
                    IconAction { objectName: "btn_backend_import"; text: "后台日志核对"; icon.source: "qrc:/qml/assets/log.svg"; primary: page.automatic.needsLogVerification; enabled: page.automatic.hasCurrentRun && page.backend.canImport; onClicked: viewport.openLogs() }
                    Action { objectName: "btn_simulation_retry_save"; text: "重试结果保存"; visible: page.automatic.saveFailed; onClicked: page.automatic.retrySave() }
                    Action { objectName: "btn_backend_retry_save"; text: "重试证据保存"; visible: page.backend.persistenceFailed; onClicked: page.backend.retryCaptureSave() }
                }
                RowLayout {
                    id: displayTools
                    Layout.fillWidth: true; Layout.alignment: Qt.AlignRight; spacing: 12
                    Item { Layout.fillWidth: true }
                    Ui.Field { id: search; objectName: "le_simulation_search"; colors: page.colors; implicitHeight: page.toolbarHeight; topPadding: 7; bottomPadding: 7; Layout.fillWidth: true; Layout.minimumWidth: 100; Layout.preferredWidth: 360; Layout.maximumWidth: 360; placeholderText: "搜索点名或 Reference"; Accessible.name: "搜索点名或 Reference"; onTextEdited: page.automatic.filter(text, page.automatic.problemsOnly) }
                    Action {
                        objectName: "btn_simulation_clear"; text: "清空显示"
                        enabled: page.automatic.canConfigure
                        toolTipText: "清空全部点的校核结果显示和计数。\n点表、搜索、筛选条件及已保存证据和报告保留。"
                        Accessible.description: toolTipText
                        onClicked: { table.selectedRow = -1; page.automatic.clear() }
                    }
                    Ui.DisplayFilter {
                        objectName: "btn_simulation_filter"; colors: page.colors; implicitHeight: page.toolbarHeight; topPadding: 6; bottomPadding: 6
                        exceptionActionObjectName: "act_simulation_filter_exceptions"
                        exceptionsOnly: page.automatic.problemsOnly
                        filterDescription: "仅筛选表格显示，不改变本轮执行范围、后台核对与报告"
                        onExceptionsToggled: function(onlyExceptions) { page.automatic.filter(search.text, onlyExceptions) }
                    }
                }
            }
        }
    }
    Ui.ValueTable {
        id: table; objectName: "tbv_simulation_points"
        width: page.width
        height: Math.max(320, viewport.availableHeight - taskCard.height - page.spacing)
        colors: page.colors; tableModel: page.automatic.table
        widths: [100,260,100,140,100,180,160,160,350,300]
        defaultHiddenColumns: ({9: true})
        statusColumn: 7
        emptyText: page.automatic.ready ? "当前筛选没有匹配的主站遥信" : "请导入主站点表并检查遥信关联"
        onRowDoubleClicked: function(row, column) { page.automatic.showDetails(row); details.open() }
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
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "每点只将当前模拟值变位一次，不自动复归。后续点按设定间隔发送，不等待上一点回传。"; color: page.colors.muted }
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
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; text: "主站遥信 " + page.automatic.statistics.total + " 点，104 通过 " + page.automatic.statistics.received + " 点。存在漏收或未发送点时，仍需核对后台日志。" }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; text: "选择稍后导入后，可通过页面的“后台日志核对”图标继续；核对完成后才能查看报告。" }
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
            contentWidth: availableWidth; contentHeight: logContent.implicitHeight; clip: true
            ColumnLayout {
                id: logContent; width: parent.width; spacing: 12
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.ink; text: page.backend.source }
                Flow {
                    Layout.fillWidth: true; spacing: 8
                    Action { objectName: "btn_backend_choose_file"; text: "选择日志并核对"; primary: true; enabled: page.backend.canImport; onClicked: importLog.open() }
                    Action { objectName: "btn_backend_verify"; text: "重新核对"; enabled: page.backend.canVerify; onClicked: page.backend.verify(Number(threshold.text), windowSeconds.value) }
                    Action { objectName: "btn_backend_export"; text: "导出核对明细"; enabled: page.backend.canExport; onClicked: exportLog.open() }
                }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.accent; text: page.backend.message }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; text: page.backend.summary }
                Action { objectName: "btn_backend_advanced"; text: "高级核对设置与证据"; checkable: true; checked: advanced.visible; enabled: !page.backend.busy; onClicked: advanced.visible = !advanced.visible }
                ColumnLayout {
                    id: advanced; visible: false; Layout.fillWidth: true; spacing: 8
                    Label { text: "名称匹配阈值（0～1）"; color: page.colors.ink }
                    Ui.Field { id: threshold; objectName: "le_backend_name_threshold"; colors: page.colors; text: "1.0"; enabled: !page.backend.busy; Accessible.name: "主站点名与后台对象名称匹配阈值，1表示完全匹配"; validator: DoubleValidator { bottom: 0; top: 1; decimals: 3; notation: DoubleValidator.StandardNotation; locale: "C" } }
                    Label { text: "配对时间窗（秒）"; color: page.colors.ink }
                    Ui.SpinBox { id: windowSeconds; objectName: "spb_backend_window"; colors: page.colors; from: 1; to: 3600; value: 60; editable: true; enabled: !page.backend.busy }
                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; text: "默认按完整主站点名匹配，时间窗用于寻找候选，同名歧义不判通过。修改规则后须重新核对。" }
                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; text: "本轮任务：" + (page.backend.revisionSummary.sourceRunId || "尚未开始") + "\n日志 SHA-256：" + (page.backend.revisionSummary.sourceSha256 || "尚未导入") }
                }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; text: "请导入同一轮实际遥信日志。东方电子请选择“历史事项表”（可无扩展名），操作记录表不作为变位证据。导入成功后自动核对，结果回填主站点表。" }
            }
        }
    }
    FileDialog { id: importLog; title: "导入本轮监控后台遥信日志"; fileMode: FileDialog.OpenFile; nameFilters: ["遥信日志 (*.csv *.txt *.xlsx)", "所有文件 (*)"]; onAccepted: page.backend.importAndVerifyLog(selectedFile, Number(threshold.text), windowSeconds.value) }
    FileDialog { id: exportLog; title: "导出本轮后台日志核对明细"; fileMode: FileDialog.SaveFile; defaultSuffix: "xlsx"; nameFilters: ["Excel (*.xlsx)"]; onAccepted: page.backend.exportResults(selectedFile) }
    Ui.ThemedDialog {
        id: details; objectName: "dlg_simulation_point_details"; parent: Overlay.overlay; colors: page.colors; anchors.centerIn: parent; modal: true
        title: "本轮遥信完整记录"; width: Math.min(900, page.width - 24); height: Math.min(600, page.height - 24); standardButtons: Dialog.Close
        onClosed: Qt.callLater(viewport.showLogPrompt)
        contentItem: ScrollView { TextArea { text: page.automatic.detail; readOnly: true; selectByMouse: true; wrapMode: Text.Wrap; color: page.colors.ink } }
    }
}
}
