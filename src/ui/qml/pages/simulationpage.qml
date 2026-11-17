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
            if (!page.automatic.currentPointId) page.followPointId = 0
            Qt.callLater(viewport.showLogPrompt)
        }
        function onCurrentPointDispatched(masterPointId) { page.followPoint(masterPointId) }
    }
    Connections {
        target: page.automatic.table
        function onModelReset() { Qt.callLater(page.syncFollowSelection) }
        function onRowsInserted() { Qt.callLater(page.syncFollowSelection) }
        function onRowsRemoved() { Qt.callLater(page.syncFollowSelection) }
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
    property int followPointId: 0
    property int followRevision: 0
    function syncFollowSelection() {
        table.selectedRow = followCurrent.checked && followPointId === automatic.currentPointId && followPointId > 0
            ? automatic.visibleRowForPoint(followPointId) : -1
    }
    function followPoint(masterPointId) {
        if (!followCurrent.checked || !masterPointId) return
        followPointId = masterPointId
        const revision = ++followRevision
        syncFollowSelection()
        Qt.callLater(() => {
            if (followCurrent.checked && viewport.visible && followPointId === masterPointId && followRevision === revision)
                table.revealRow(automatic.visibleRowForPoint(masterPointId))
        })
    }
    function applyFilter(search, problems) {
        ++followRevision
        automatic.filter(search, problems)
        syncFollowSelection()
    }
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
                onEntryClicked: protocol => { if (protocol === "104") page.imports.network.communication.showLogs(); else if (protocol === "61850") page.imports.network.showMmsDiagnostics() }
                objectName: "grp_simulation_connections"; colors: page.colors; implicitHeight: 32
                entries: {
                    const channels = page.imports.network.channels
                    const enabled = channels.filter(channel => channel.enabled)
                    const connected = enabled.filter(channel => channel.connected).length
                    const pending = enabled.some(channel => channel.status === "连接中")
                    const failed = enabled.some(channel => channel.failed)
                    return [
                        {protocol: "104", interactive: true, status: enabled.length === 1 ? enabled[0].status
                            : enabled.length ? connected + "/" + enabled.length + " 已连接" : "未配置",
                         tone: enabled.length && connected === enabled.length ? "connected" : pending ? "pending" : failed ? "failed" : "neutral",
                         details: "站内远动校核 · 104\n" + (enabled.length
                            ? channels.map((channel, index) => channel.enabled
                                ? "远动机 " + (index + 1) + " · " + channel.ip + " · " + channel.status : "").filter(text => text.length).join("\n")
                            : "未配置启用的网关机 104 通道"),
                         objectName: "grp_simulation_connection_104"},
                        {protocol: "61850", interactive: true, actionDescription: "打开通信诊断", status: page.imports.network.serverConnectionStatus,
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
                readonly property string saveErrors: [
                    page.automatic.saveFailed ? "结果保存：" + (page.automatic.message || "保存失败，请重试。") : "",
                    page.backend.persistenceFailed ? "证据保存：" + (page.backend.message || "保存失败，请重试。") : ""
                ].filter(value => value.length > 0).join("；")
                text: saveErrors.length > 0 ? saveErrors
                    : page.automatic.running ? page.automatic.progressText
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
            Action {
                objectName: "btn_simulation_retry_save"; text: "重试结果保存"; visible: page.automatic.saveFailed
                toolTipText: "重试保存待写结果，不重新发送信号。"
                onClicked: page.automatic.retrySave()
            }
            Action {
                objectName: "btn_backend_retry_save"; text: "重试证据保存"; visible: page.backend.persistenceFailed
                toolTipText: "重试保存待写证据，不重新发送信号。"
                onClicked: page.backend.retryCaptureSave()
            }
        }
    }
    Ui.WorkbenchToolbar {
        colors: page.colors
        id: taskCard
        objectName: "grp_simulation_toolbar"
        width: page.width
        singleRow: false
        executionContent: RowLayout {
            id: executionTools
            spacing: 4; Layout.alignment: Qt.AlignLeft
            Switch {
                id: followCurrent
                objectName: "chk_simulation_follow"
                text: "跟随当前校核点"
                checked: true
                padding: 4; spacing: 4; font.pixelSize: 13; hoverEnabled: true
                onCheckedChanged: {
                    if (checked) page.followPoint(page.automatic.currentPointId)
                    else { page.followPointId = 0; table.selectedRow = -1 }
                }
                ToolTip.visible: hovered
                ToolTip.text: "合、分校核时高亮并定位当前可见的点，不改变筛选条件。"
                Accessible.description: ToolTip.text
                indicator: Rectangle {
                    implicitWidth: 38; implicitHeight: 22
                    x: followCurrent.leftPadding; y: (followCurrent.height - height) / 2
                    radius: 6
                    color: followCurrent.checked ? page.colors.accent : page.colors.themeColor("#42648e", "#cbd5e1", "#475569")
                    border.color: followCurrent.checked ? page.colors.accent : page.colors.edge
                    Rectangle {
                        width: 16; height: 16; radius: 3; y: 3
                        x: followCurrent.checked ? parent.width - width - 3 : 3
                        color: "white"
                        Behavior on x { NumberAnimation { duration: 130 } }
                    }
                }
                contentItem: Text {
                    text: followCurrent.text; font: followCurrent.font; color: page.colors.ink
                    verticalAlignment: Text.AlignVCenter
                    leftPadding: followCurrent.indicator.width + followCurrent.spacing
                }
            }
            Rectangle {
                Layout.preferredWidth: 1; Layout.preferredHeight: 24
                Layout.leftMargin: 8; Layout.rightMargin: 8
                color: page.colors.edge; Accessible.ignored: true
            }
            Rectangle {
                objectName: "grp_simulation_execution"
                implicitWidth: executionButtons.implicitWidth + 12
                implicitHeight: executionButtons.implicitHeight + 12
                radius: 8; color: "transparent"; border.color: page.colors.edge
                RowLayout {
                    id: executionButtons
                    anchors.fill: parent; anchors.margins: 6
                    spacing: 6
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
            onSearchEdited: text => page.applyFilter(text, page.automatic.problemsOnly)
            onClearRequested: { table.selectedRow = -1; page.automatic.clear() }
            onExceptionsToggled: onlyExceptions => page.applyFilter(searchText, onlyExceptions)
        }
    }
    Ui.ValueTable {
        id: table; objectName: "tbv_simulation_points"
        width: page.width
        height: Math.max(320, viewport.availableHeight - taskCard.height - page.spacing)
        colors: page.colors; tableModel: page.automatic.table
        widths: [100,260,130,130,100,220,260,140,220,200,150,350,110,130,300,300,190]
        frozenColumnCount: 2
        defaultHiddenColumns: ({11: true,12: true,13: true,14: true,15: true})
        alwaysVisibleColumns: [16]
        choiceColumn: 6
        choicePopupWidth: 600
        editable: page.automatic.canConfigure
        statusColumn: 8
        statusIcons: true
        availabilityIndicators: false
        highlightedKey: followCurrent.checked && page.followPointId > 0 ? String(page.followPointId) : ""
        emptyText: page.automatic.ready ? "当前筛选没有匹配的主站遥信" : "请导入主站点表并检查遥信关联"
        onRowDoubleClicked: function(row, column) { page.automatic.showDetails(row); details.open() }
        onChoiceSelected: function(row, choice) { page.automatic.selectChild(row, choice) }
    }
    Ui.ThemedDialog {
        id: settings; objectName: "dlg_simulation_settings"; parent: Overlay.overlay; colors: page.colors
        anchors.centerIn: parent; modal: true; closePolicy: Popup.CloseOnEscape
        title: "校核设置"; width: Math.min(480, viewport.width - 24)
        standardButtons: Dialog.Ok | Dialog.Cancel; acceptText: "保存"; acceptObjectName: "btn_simulation_settings_save"
        onOpened: { interval.value = page.automatic.intervalMs; strictSoe.checked = page.automatic.strictSoeEnabled; soeTolerance.value = page.automatic.soeToleranceMs }
        onAccepted: page.automatic.saveSettings(interval.value, strictSoe.checked, soeTolerance.value)
        onClosed: Qt.callLater(viewport.showLogPrompt)
        contentItem: ColumnLayout {
            spacing: 12
            Label { text: "发送间隔（ms）"; color: page.colors.ink }
            Ui.SpinBox { id: interval; objectName: "spb_simulation_interval"; colors: page.colors; from: 10; to: 300000; value: 200; editable: true; enabled: page.automatic.canConfigure; Accessible.name: "自动遥信发送间隔，毫秒" }
            Ui.CheckBox { id: strictSoe; objectName: "chk_simulation_strict_soe"; colors: page.colors; text: "启用严格 SOE 核对"; enabled: page.automatic.canConfigure }
            Label { visible: strictSoe.checked; text: "SOE 源时标容差（ms）"; color: page.colors.ink }
            Ui.SpinBox { id: soeTolerance; objectName: "spb_simulation_soe_tolerance"; visible: strictSoe.checked; colors: page.colors; from: 0; to: 300000; value: 0; editable: true; enabled: page.automatic.canConfigure; Accessible.name: "SOE 源时标容差，毫秒" }
            Label { visible: strictSoe.checked; Layout.fillWidth: true; wrapMode: Text.Wrap; text: "按现场要求设置容差；无源时标不通过，仅影响新任务。"; color: page.colors.muted }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "先全点置分，再逐点合分；阶段间保持设定间隔，取反自动换算。"; color: page.colors.muted }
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
        readonly property var hostWindow: parent ? parent.Window.window : null
        readonly property int titleBarHeight: hostWindow && hostWindow.customChrome ? 46 : 0
        readonly property var verificationResult: page.backend.resultSummary
        readonly property bool hasLog: page.backend.logImportSummary.hasLog
        readonly property bool invalidParameters: !threshold.acceptableInput
        readonly property bool parametersPending: verificationResult.verified && (!threshold.acceptableInput
            || Number(threshold.text) !== Number(page.backend.revisionSummary.nameThreshold)
            || windowSeconds.value !== page.backend.revisionSummary.windowSeconds)
        readonly property color warningInk: page.colors.themeColor("#ffd082", "#a86200", "#ffca75")
        readonly property color successInk: page.colors.themeColor("#70e0ac", "#16845b", "#70d4a0")
        readonly property color errorInk: page.colors.themeColor("#ff96a6", "#c52b43", "#ff889c")
        readonly property bool showError: !page.backend.busy && (verificationResult.failed || invalidParameters)
        readonly property bool warning: !page.backend.busy && verificationResult.verified && verificationResult.exceptionCount > 0
        readonly property string fileInstructions: "支持 CSV、TXT、XLSX。请导出覆盖本轮时间的后台遥信日志；东方电子选择“历史事项表”（可无扩展名），操作记录不作为变位证据。"
        readonly property string ruleDescription: {
            const revision = page.backend.revisionSummary
            const value = verificationResult.verified ? revision.nameThreshold : threshold.text
            const name = !verificationResult.verified && invalidParameters ? "名称阈值待修正"
                : Number(value) === 1 ? "完整点名匹配" : "名称阈值 " + value
            return (verificationResult.verified ? "" : "待应用：") + (page.backend.strictSoe ? "严格 SOE · 时标容差 ±" + revision.toleranceMs + " ms · " : "普通 LOG · ") + name + " · 时间窗 "
                + (verificationResult.verified ? revision.windowSeconds : windowSeconds.value) + " 秒"
        }
        modal: true; closePolicy: Popup.CloseOnEscape
        title: "本轮后台日志核对"
        width: Math.min(720, parent.width - 32); height: Math.min(620, parent.height - titleBarHeight - 32)
        x: (parent.width - width) / 2
        y: titleBarHeight + (parent.height - titleBarHeight - height) / 2
        standardButtons: Dialog.Close
        onOpened: backToTable.forceActiveFocus()
        onClosed: Qt.callLater(viewport.showLogPrompt)
        header: Item {
            width: logs.width; implicitHeight: 76
            ColumnLayout {
                anchors.left: parent.left; anchors.leftMargin: 24
                anchors.right: logClose.left; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                spacing: 3
                Label { text: logs.title; color: page.colors.ink; font.pixelSize: 20; font.weight: Font.DemiBold }
                Label { text: "站内远动校核"; color: page.colors.muted; font.pixelSize: 13 }
            }
            Action {
                id: logClose; objectName: "btn_backend_close"; text: "关闭"; flat: true
                anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                width: 36; height: 36; leftPadding: 8; rightPadding: 8
                display: AbstractButton.IconOnly; icon.source: "qrc:/qml/assets/windowclose.svg"; icon.color: page.colors.muted
                Accessible.name: text; toolTipText: text; onClicked: logs.close()
            }
        }
        contentItem: ColumnLayout {
            spacing: 12
            Rectangle {
                Layout.fillWidth: true; implicitHeight: statusContent.implicitHeight + 24; radius: 8
                color: page.backend.busy ? page.colors.themeColor("#164b8b", "#edf4ff", "#1c2b3f")
                    : logs.showError ? page.colors.themeColor("#743b55", "#fff0f1", "#472a34")
                    : logs.warning ? page.colors.themeColor("#493a25", "#fff6e5", "#493a25")
                    : logs.verificationResult.verified ? page.colors.themeColor("#163f40", "#edf8f2", "#1b3b30")
                    : page.colors.themeColor("#164b8b", "#edf4ff", "#1c2b3f")
                RowLayout {
                    id: statusContent
                    anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    anchors.margins: 16; spacing: 12
                    Action {
                        enabled: false; opacity: 1; flat: true; implicitWidth: 32; implicitHeight: 32
                        leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                        icon.width: 30; icon.height: 30
                        icon.source: page.backend.busy ? "qrc:/qml/assets/mode/icons/loadercircle.svg"
                            : logs.showError ? "qrc:/qml/assets/mode/icons/circlex.svg"
                            : logs.warning ? "qrc:/qml/assets/mode/icons/trianglealert.svg"
                            : logs.verificationResult.verified ? "qrc:/qml/assets/mode/icons/circlecheck.svg" : "qrc:/qml/assets/info.svg"
                        icon.color: page.backend.busy ? page.colors.accent : logs.showError ? logs.errorInk : logs.warning ? logs.warningInk
                            : logs.verificationResult.verified ? logs.successInk : page.colors.accent
                        background: Item {}
                        Accessible.ignored: true
                    }
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 4
                        Label {
                            objectName: "lbl_backend_status_title"
                            Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: 16; font.weight: Font.DemiBold
                            color: page.backend.busy ? page.colors.ink : logs.showError ? logs.errorInk : logs.warning ? logs.warningInk
                                : logs.verificationResult.verified ? logs.successInk : page.colors.ink
                            text: page.backend.busy ? "正在处理本轮后台日志"
                                : logs.invalidParameters ? "核对参数需要修正"
                                : logs.verificationResult.failed ? (logs.verificationResult.verified ? "本次操作失败，保留上次核对结果" : logs.hasLog ? "日志已导入，核对失败" : "日志导入失败")
                                : logs.verificationResult.verified ? (logs.verificationResult.exceptionCount > 0 ? "核对完成，存在 " + logs.verificationResult.exceptionCount + " 项异常" : "核对完成，全部通过")
                                : logs.hasLog ? "后台日志待核对" : "待导入本轮后台日志"
                        }
                        Label {
                            id: statusDetail; objectName: "lbl_backend_status_detail"
                            Layout.fillWidth: true; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                            color: logs.showError ? logs.errorInk : logs.warning ? logs.warningInk : page.colors.muted
                            text: page.backend.busy ? page.backend.message : logs.invalidParameters ? thresholdError.text
                                : logs.verificationResult.failed || logs.verificationResult.exported ? page.backend.message
                                : logs.verificationResult.verified ? "结果已保存，可返回点表查看具体原因。"
                                : logs.hasLog ? "日志已保存，请重新核对后查看本轮结果。" : "请导入覆盖本轮时间的后台遥信日志，导入后自动核对。"
                            HoverHandler { id: statusHover }
                            ToolTip.visible: statusHover.hovered && statusDetail.truncated
                            ToolTip.text: text
                            Accessible.description: text
                        }
                    }
                }
            }
            ScrollView {
                id: logScroll; objectName: "scv_backend_log_content"
                Layout.fillWidth: true; Layout.fillHeight: true
                contentWidth: availableWidth; contentHeight: logContent.implicitHeight; clip: true
                ColumnLayout {
                    id: logContent; width: logScroll.availableWidth; spacing: 8
                    Label { text: "核对结果"; font.pixelSize: 16; font.weight: Font.DemiBold; color: page.colors.ink }
                    RowLayout {
                        objectName: "lbl_backend_result_counts"
                        readonly property string text: logs.verificationResult.verified ? "一致 " + logs.verificationResult.passCount + " 项，异常 " + logs.verificationResult.exceptionCount + " 项" : "一致 — 项，异常 — 项，待核对"
                        Accessible.role: Accessible.StaticText; Accessible.name: text
                        Layout.fillWidth: true; Layout.topMargin: 4; spacing: 12
                        Image { visible: logs.verificationResult.verified; source: "qrc:/qml/assets/mode/icons/circlecheck.svg"; sourceSize.width: 28; sourceSize.height: 28; Accessible.ignored: true }
                        Label { text: "一致"; color: page.colors.ink; font.pixelSize: 16; Accessible.ignored: true }
                        Label { text: (logs.verificationResult.verified ? logs.verificationResult.passCount : "—") + " 项"; color: page.colors.accent; font.pixelSize: 18; font.weight: Font.DemiBold; Accessible.ignored: true }
                        Rectangle { Layout.leftMargin: 8; Layout.rightMargin: 8; implicitWidth: 1; implicitHeight: 24; color: page.colors.edge; Accessible.ignored: true }
                        Action {
                            visible: logs.verificationResult.verified; enabled: false; opacity: 1; flat: true
                            implicitWidth: 28; implicitHeight: 28; leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                            icon.width: 26; icon.height: 26; icon.source: "qrc:/qml/assets/mode/icons/trianglealert.svg"
                            icon.color: logs.verificationResult.exceptionCount > 0 ? logs.warningInk : page.colors.muted
                            background: Item {}
                            Accessible.ignored: true
                        }
                        Label { text: "异常"; color: page.colors.ink; font.pixelSize: 16; Accessible.ignored: true }
                        Label { text: (logs.verificationResult.verified ? logs.verificationResult.exceptionCount : "—") + " 项"; color: page.colors.accent; font.pixelSize: 18; font.weight: Font.DemiBold; Accessible.ignored: true }
                        Item { Layout.fillWidth: true }
                    }
                    Label {
                        objectName: "lbl_backend_evidence_counts"
                        Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: 13; color: page.colors.muted
                        text: "原始证据：104 实收 " + logs.verificationResult.masterEventCount + " 条（含总召） · 后台日志 " + logs.verificationResult.historyEventCount + " 条"
                    }
                    Rectangle { Layout.fillWidth: true; Layout.topMargin: 8; Layout.bottomMargin: 8; implicitHeight: 1; color: page.colors.edge }
                    Label { text: "日志文件"; font.pixelSize: 16; font.weight: Font.DemiBold; color: page.colors.ink }
                    RowLayout {
                        Layout.fillWidth: true; spacing: 12
                        Image { source: "qrc:/qml/assets/document.svg"; sourceSize.width: 40; sourceSize.height: 40; Accessible.ignored: true }
                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 2
                            Label {
                                objectName: "lbl_backend_log_file"
                                Layout.fillWidth: true; elide: Text.ElideMiddle; color: page.colors.ink; font.weight: Font.DemiBold
                                text: logs.hasLog ? page.backend.logImportSummary.fileName : "尚未选择日志文件"
                            }
                            Label {
                                Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; font.pixelSize: 13
                                text: logs.hasLog ? "已识别 " + page.backend.logImportSummary.eventCount + " 条遥信日志" : "支持 CSV、TXT、XLSX"
                            }
                        }
                        Action {
                            objectName: "btn_backend_choose_file"; text: logs.hasLog ? "更换日志" : "选择日志并核对"; primary: !logs.hasLog
                            enabled: page.backend.canImport && threshold.acceptableInput
                            toolTipText: threshold.acceptableInput ? logs.fileInstructions : thresholdError.text
                            onClicked: if (viewport.validateLogParameters()) importLog.open()
                        }
                    }
                    GridLayout {
                        Layout.fillWidth: true; columns: 3; columnSpacing: 12; rowSpacing: 4
                        Label { visible: logs.hasLog; Layout.preferredWidth: 96; text: "日志时间"; color: page.colors.muted; font.pixelSize: 13 }
                        Label {
                            objectName: "lbl_backend_log_range"; visible: logs.hasLog
                            Layout.fillWidth: true; Layout.columnSpan: 2; wrapMode: Text.Wrap; font.pixelSize: 13; color: page.colors.ink
                            text: page.backend.logImportSummary.historyTimeRange
                            Accessible.name: "识别日志 " + page.backend.logImportSummary.eventCount + " 条；日志时间 " + text
                        }
                        Label { Layout.preferredWidth: 96; text: "本轮时间"; color: page.colors.muted; font.pixelSize: 13 }
                        Label {
                            objectName: "lbl_backend_run_time"
                            Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: 13; color: page.colors.ink
                            text: page.backend.logImportSummary.runTimeRange
                        }
                        Action {
                            objectName: "btn_backend_copy_run_time"; text: "复制"; flat: true; implicitWidth: 48
                            leftPadding: 4; rightPadding: 4; implicitHeight: 28
                            enabled: page.backend.logImportSummary.canCopyRunTime
                            toolTipText: "复制本轮起止时间，便于在监控后台导出覆盖本轮的遥信日志。"
                            onClicked: timeClipboard.copyCell(page.backend.logImportSummary.runTimeRange)
                        }
                    }
                    Label {
                        id: fileHelp; objectName: "lbl_backend_file_help"
                        Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: 12; color: page.colors.muted
                        text: logs.hasLog ? "均为本地时间。"
                            + (page.backend.logImportSummary.untimedEventCount > 0 ? "其中 " + page.backend.logImportSummary.untimedEventCount + " 条日志无有效时标。" : "")
                            : "请导出覆盖本轮时间的后台遥信日志。东方电子选择“历史事项表”（可无扩展名）；操作记录不作为变位证据。"
                    }
                    Label {
                        objectName: "lbl_backend_import_notice"
                        Layout.fillWidth: true; wrapMode: Text.Wrap; visible: (logs.verificationResult.importNotice || "").length > 0
                        text: logs.verificationResult.importNotice || ""; color: logs.warningInk; font.pixelSize: 13
                    }
                    Rectangle { Layout.fillWidth: true; Layout.topMargin: 8; Layout.bottomMargin: 4; implicitHeight: 1; color: page.colors.edge }
                    Action {
                        objectName: "btn_backend_advanced"; Layout.fillWidth: true; implicitHeight: 40
                        text: "核对规则与证据"; checkable: true; checked: advanced.visible; enabled: !page.backend.busy
                        flat: true; leftPadding: 0; rightPadding: 0
                        Accessible.description: advanced.visible ? "已展开" : "已折叠"
                        onClicked: advanced.visible = !advanced.visible
                        contentItem: RowLayout {
                            spacing: 10
                            Label { text: "核对规则与证据"; color: page.colors.ink; font.weight: Font.DemiBold }
                            Label {
                                objectName: "lbl_backend_rules_summary"; Layout.fillWidth: true; elide: Text.ElideRight
                                text: logs.ruleDescription; color: page.colors.muted; font.pixelSize: 13
                            }
                            Image {
                                source: "qrc:/qml/assets/chevrondown.svg"; sourceSize.width: 12; sourceSize.height: 8
                                rotation: advanced.visible ? 0 : -90; Accessible.ignored: true
                            }
                        }
                    }
                    Label {
                        objectName: "lbl_backend_parameters_pending"
                        Layout.fillWidth: true; wrapMode: Text.Wrap; visible: logs.parametersPending
                        text: "规则已修改，尚未应用；当前结果仍使用“" + logs.ruleDescription + "”。"; color: logs.warningInk; font.pixelSize: 13
                    }
                    Label {
                        id: thresholdError; objectName: "lbl_backend_name_threshold_error"
                        Layout.fillWidth: true; wrapMode: Text.Wrap; visible: !threshold.acceptableInput
                        text: "请输入 0～1 范围内的有效名称匹配阈值，不能留空。"; color: logs.errorInk
                    }
                    ColumnLayout {
                        id: advanced; visible: false; Layout.fillWidth: true; spacing: 8
                        GridLayout {
                            Layout.fillWidth: true; columns: width < 500 ? 1 : 2; columnSpacing: 20; rowSpacing: 4
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 4
                                Label { text: "名称匹配阈值（0～1）"; color: page.colors.ink }
                                Ui.Field {
                                    id: threshold; objectName: "le_backend_name_threshold"; colors: page.colors; text: "1.0"
                                    Layout.fillWidth: true; compact: true; enabled: !page.backend.busy
                                    Accessible.name: "主站点名与后台对象名称匹配阈值，1表示完全匹配"
                                    Accessible.description: acceptableInput ? "" : thresholdError.text
                                    validator: DoubleValidator { bottom: 0; top: 1; decimals: 3; notation: DoubleValidator.StandardNotation; locale: "C" }
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 4
                                Label { text: "配对时间窗（秒）"; color: page.colors.ink }
                                Ui.SpinBox {
                                    id: windowSeconds; objectName: "spb_backend_window"; colors: page.colors
                                    Layout.fillWidth: true; from: 1; to: 3600; value: 60; editable: true; enabled: !page.backend.busy
                                    Accessible.name: "配对时间窗，秒"
                                }
                            }
                        }
                        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; font.pixelSize: 13; text: "1 表示完整点名匹配；时间窗用于寻找候选，同名歧义不判通过。修改规则后须重新核对。" }
                        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; font.pixelSize: 12; text: "本轮任务：" + (page.backend.revisionSummary.sourceRunId || "尚未开始") + "\n日志 SHA-256：" + (page.backend.revisionSummary.sourceSha256 || "尚未导入") }
                        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; font.pixelSize: 12; text: page.backend.message }
                    }
                }
            }
        }
        footer: Item {
            implicitHeight: 64
            Rectangle { width: parent.width; height: 1; color: page.colors.edge }
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 20; anchors.rightMargin: 20; spacing: 10
                Action {
                    objectName: "btn_backend_verify"; text: "重新核对"; flat: true
                    enabled: page.backend.canVerify && threshold.acceptableInput
                    toolTipText: threshold.acceptableInput ? "使用当前规则重新核对已导入日志。" : thresholdError.text
                    onClicked: if (viewport.validateLogParameters()) page.backend.verify(Number(threshold.text), windowSeconds.value)
                }
                Item { Layout.fillWidth: true }
                Action { objectName: "btn_backend_export"; text: "导出明细"; enabled: page.backend.canExport; onClicked: exportLog.open() }
                Action {
                    id: backToTable; objectName: "btn_backend_back_to_table"
                    text: "返回点表"; primary: logs.verificationResult.verified; onClicked: logs.close()
                }
            }
        }
    }
    FileDialog { id: importLog; objectName: "dlg_simulation_import_log"; title: "导入本轮监控后台遥信日志"; fileMode: FileDialog.OpenFile; nameFilters: ["遥信日志 (*.csv *.txt *.xlsx)", "所有文件 (*)"]; onAccepted: if (viewport.validateLogParameters()) page.backend.importAndVerifyLog(selectedFile, Number(threshold.text), windowSeconds.value) }
    FileDialog { id: exportLog; title: "导出本轮后台日志核对明细"; fileMode: FileDialog.SaveFile; defaultSuffix: "xlsx"; nameFilters: ["Excel (*.xlsx)"]; onAccepted: page.backend.exportResults(selectedFile) }
    Ui.ThemedDialog {
        id: details; objectName: "dlg_simulation_point_details"; parent: Overlay.overlay; colors: page.colors; anchors.centerIn: parent; modal: true
        title: "本轮遥信完整记录"; width: Math.min(900, page.width - 24); height: Math.min(600, page.height - 24); standardButtons: Dialog.Close
        onClosed: Qt.callLater(viewport.showLogPrompt)
        contentItem: ScrollView { TextArea { background: Rectangle { color: "transparent" } text: page.automatic.detail; readOnly: true; selectByMouse: true; wrapMode: Text.Wrap; color: page.colors.ink } }
    }
}
}
