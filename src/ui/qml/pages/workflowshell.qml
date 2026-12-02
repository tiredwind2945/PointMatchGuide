import QtQuick
import QtQuick.Dialogs
import "controls" as Ui
import "controls/powercomm" as LogUi
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: window
    required property QtObject workflow
    required property QtObject imports
    Binding { objectName: "binding_workflow_navigation"; target: window.workflow; property: "navigation"; value: window.imports.workflowNavigation }
    objectName: "window_workflow"
    property bool detailsLogOwnsView: false
    Binding { target: LogUi.Theme; property: "mode"; value: window.standard ? "standard" : window.dark ? "dark" : "light" }
    Binding { target: LogUi.Theme; property: "hostColors"; value: window }
    readonly property int defaultWindowWidth: 1440
    readonly property int defaultWindowHeight: 900
    width: defaultWindowWidth
    height: defaultWindowHeight
    minimumWidth: defaultWindowWidth
    minimumHeight: defaultWindowHeight
    visible: true
    title: (Qt.platform.os === "windows" ? "自动对点向导 · Windows 演示版" : "自动对点向导")
           + (imports.hasProject ? " — " + imports.projectName + " 【" + imports.projectMode + "】" : "")
    readonly property bool customChrome: Qt.platform.os === "windows" || Qt.platform.os === "linux"
    flags: Qt.Window | (customChrome ? Qt.FramelessWindowHint | Qt.WindowSystemMenuHint
                                     | Qt.WindowMinimizeButtonHint | Qt.WindowMaximizeButtonHint
                                     | Qt.WindowCloseButtonHint : 0)
    Ui.WindowChrome {
        window: window
        colors: window
        visible: window.customChrome
        // Keep window controls available above modal project/account dialogs.
        parent: window.Overlay.overlay
        z: 1000000
        width: window.width
        height: window.height
    }
    property bool exitAfterPointMatch: false
    readonly property bool pointMatchRunning: imports.projectModeId === "station_remote_check"
        ? imports.simulation.running : imports.projectModeId === "master_station_simulation"
        ? imports.preAcceptance.executing : imports.projectModeId === "master_station_point_match"
        ? imports.masterPointMatch.executing : imports.projectModeId === "sequence_forwarding"
        ? imports.sequenceManual.executing : false
    // Simulation completion notifies its own state, independently of imports.pointMatchBusy.
    readonly property bool shutdownBlocked: imports.simulation.busy || imports.accounts.busy || imports.accounts.pending
        || imports.network.communication.log.exporting || workflow.logExport.busy || imports.projects.scdBusy || imports.projects.creating
        || imports.projects.protectsSession || imports.fileContent.exporting || imports.importing
        || imports.report.exporting || imports.pointMatchBusy
        || imports.validation.running || imports.network.busy || imports.network.preview.length > 0
    readonly property bool stationExitSaveFailed: imports.projectModeId === "station_remote_check"
        && (imports.simulation.automatic.saveFailed || imports.simulation.backend.persistenceFailed)
    function stopCurrentPointMatch() {
        if (imports.projectModeId === "station_remote_check") imports.simulation.stopServices()
        else if (imports.projectModeId === "master_station_simulation") imports.preAcceptance.stopServices()
        else if (imports.projectModeId === "master_station_point_match") imports.masterPointMatch.stopServices()
        else if (imports.projectModeId === "sequence_forwarding") imports.sequenceManual.stopServices()
    }
    function closeAfterPointMatch() {
        if (exitAfterPointMatch && stationExitSaveFailed) {
            Qt.callLater(function() {
                if (exitAfterPointMatch && stationExitSaveFailed && !exitSaveFailed.visible)
                    exitSaveFailed.open()
            })
            return
        }
        if (exitAfterPointMatch && !pointMatchRunning && !shutdownBlocked) {
            exitAfterPointMatch = false
            Qt.callLater(function() { window.close() })
        }
    }
    onPointMatchRunningChanged: closeAfterPointMatch()
    onShutdownBlockedChanged: closeAfterPointMatch()
    onStationExitSaveFailedChanged: closeAfterPointMatch()
    onClosing: function(close) {
        if (pointMatchRunning || stationExitSaveFailed) {
            close.accepted = false
            if (!exitAfterPointMatch && !exitPointMatch.visible) exitPointMatch.open()
        } else if (shutdownBlocked) {
            close.accepted = false
            if (!exitAfterPointMatch) {
                message.title = "任务执行中"
                message.message = "请等待后台操作完成，或关闭当前确认弹窗后再退出程序。"
                message.tone = "warning"
                message.open()
            }
        }
        if (close.accepted && documentationWindow.item) documentationWindow.item.close()
        if (close.accepted && communicationWindow.item) communicationWindow.item.close()
        if (close.accepted && mmsDiagnosticsWindow.item) mmsDiagnosticsWindow.item.close()
    }
    readonly property bool workspaceReady: imports.accounts.ready && imports.hasProject
    readonly property bool scdLoading: imports.projects.scdBusy || imports.projects.creating || imports.scdLoading
    onWorkspaceReadyChanged: {
        if (!workspaceReady) {
            servicesPopup.close()
            sftpDialog.close()
        }
    }
    function syncProjectEntry() {
        if (!projectManager.item) return
        if (!imports.accounts.ready) projectManager.item.close()
        else if (!imports.hasProject) {
            if (!projectManager.item.visible) projectManager.item.showRecent()
        }
        else projectManager.item.close()
    }
    Loader {
        id: projectManager
        visible: false
        Component.onCompleted: setSource("qrc:/qml/projectmanager.qml", {"imports": window.imports, "colors": window, "parent": window.contentItem})
        onLoaded: window.syncProjectEntry()
    }
    Connections {
        target: window.imports
        function onProjectChanged() {
            window.workflow.cancelServiceStartup()
            window.syncProjectEntry()
        }
        function onImportSucceeded(details) {
            message.title = "导入成功"
            message.message = details
            message.tone = "info"
            message.open()
        }
    }
    Connections {
        target: window.imports.network
        function onServiceStartupStarted() { window.workflow.beginServiceStartup() }
        function onServiceStartupAborted() { window.workflow.cancelServiceStartup() }
        function onChanged() {
            if (window.imports.network.servicesReady)
                window.workflow.completeServiceStartup()
        }
    }
    Connections {
        target: window.workflow
        function onSimulationNavigationCompleted() {
            pageNavigation.itemAt(3).forceActiveFocus(Qt.OtherFocusReason)
        }
        function onSimulationNavigationBlocked(reason) {
            message.title = "服务已就绪"
            message.message = "暂不能进入数据模拟：" + reason
            message.tone = "info"
            message.open()
        }
    }
    Connections {
        target: window.imports.accounts
        function onChanged() {
            if (!window.imports.accounts.ready || window.imports.accounts.locked)
                window.workflow.cancelServiceStartup()
            if (!window.imports.accounts.ready || !window.imports.hasProject)
                window.syncProjectEntry()
        }
    }
    Connections {
        target: projectManager.item
        function onDocumentationRequested() { window.showDocumentCenter() }
        function onClosed() {
            if (window.imports.accounts.ready && !window.imports.hasProject) {
                window.close()
                if (window.visible) projectManager.item.open()
            }
        }
    }
    FolderDialog { id: projectFolder; title: "选择包含 project.db 的工程文件夹"; onAccepted: window.imports.openProject(selectedFolder) }
    Loader { id: logWindow; visible: false; Component.onCompleted: setSource("qrc:/qml/logwindow.qml", {"state":window.workflow.logs,"exportState":window.workflow.logExport,"colors":window}) }
    Loader { id: mmsDiagnosticsWindow; objectName: "loader_mms_diagnostics" }
    Connections {
        target: window.imports.network
        function onMmsDiagnosticsRequested() {
            const previousFocus = window.activeFocusItem
            if (!mmsDiagnosticsWindow.item)
                mmsDiagnosticsWindow.setSource("qrc:/qml/mmsdiagnosticswindow.qml", {"network": window.imports.network, "colors": window})
            if (mmsDiagnosticsWindow.item) {
                const opening = !mmsDiagnosticsWindow.item.visible
                mmsDiagnosticsWindow.item.returnFocusItem = previousFocus
                mmsDiagnosticsWindow.item.show()
                if (opening) mmsDiagnosticsWindow.item.reset()
                if (mmsDiagnosticsWindow.item.visibility === Window.Minimized)
                    mmsDiagnosticsWindow.item.showNormal()
                mmsDiagnosticsWindow.item.raise()
                mmsDiagnosticsWindow.item.requestActivate()
            }
        }
    }
    Loader { id: communicationWindow; objectName: "loader_communication" }
    Binding { target: communicationWindow.item; property: "logViewActive"; value: !window.detailsLogOwnsView; when: communicationWindow.item !== null }
    Connections {
        target: communicationWindow.item
        function onLogViewActivated() { window.detailsLogOwnsView = false }
    }
    Connections {
        target: window.imports.network.communication
        function onOpenRequested() {
            if (!communicationWindow.item)
                communicationWindow.setSource("qrc:/qml/communicationlogwindow.qml", {"state": window.imports.network.communication, "network": window.imports.network, "colors": window})
            if (communicationWindow.item) {
                communicationWindow.item.show()
                communicationWindow.item.raise()
                communicationWindow.item.requestActivate()
            }
        }
        function onProjectReset() {
            if (communicationWindow.item) communicationWindow.item.close()
            if (mmsDiagnosticsWindow.item) mmsDiagnosticsWindow.item.close()
        }
    }
    Loader { id: documentationWindow; objectName: "loader_documentation" }
    function showDocumentCenter() {
        if (!documentationWindow.item)
            documentationWindow.setSource("qrc:/qml/documentationwindow.qml", {"state": window.workflow.documentation, "colors": window})
        if (documentationWindow.item) {
            documentationWindow.item.show()
            if (documentationWindow.item.visibility === Window.Minimized)
                documentationWindow.item.showNormal()
            documentationWindow.item.raise()
            documentationWindow.item.requestActivate()
        }
    }
    function currentHelpTarget() {
        if (!imports.hasProject)
            return {topic: "manual", section: "1. 启动、账号与工程管理"}
        if (workflow.currentPage === 0)
            return {topic: "manual", section: "3. 数据导入"}
        if (workflow.currentPage === 1)
            return {topic: "manual", section: "4. 静态校验、版本比较与映射"}
        const modeTargets = {
            station_remote_check: {topic: "station", sections: ["3. 通道配置与开工核对", "4. 自动遥信校核", "6. 同表结果与报告"]},
            master_station_simulation: {topic: "mastersimulation", sections: ["4. 配置并连接 104 通道", "5. 设置参数并开始预验收", "11. 查看和导出报告"]},
            master_station_point_match: {topic: "masterpointmatch", sections: ["4. 建立两侧通信", "5. 开始转发", "9. 查看报告和历史记录"]},
            sequence_forwarding: {topic: "sequence", sections: ["4. 建立 61850 通信", "5. 开始一个手动批次", "10. 结束批次与查看报告"]}
        }
        const target = modeTargets[imports.projectModeId] || modeTargets.station_remote_check
        return {topic: target.topic, section: target.sections[workflow.currentPage - 2]}
    }
    function showPageHelp() {
        // Create the reader first so it receives navigation even on its first opening.
        showDocumentCenter()
        const target = currentHelpTarget()
        if (documentationWindow.item)
            documentationWindow.item.showSection(target.topic, target.section)
    }
    Shortcut {
        sequence: "F1"
        // Help remains available when the project manager covers the workspace.
        context: Qt.ApplicationShortcut
        enabled: window.imports.accounts.ready
        onActivated: window.showPageHelp()
    }
    font.family: "Noto Sans CJK SC"
    font.pixelSize: 14
    // Standard is deep blue; both standard and dark need light foregrounds.
    readonly property bool standard: workflow.theme === 0
    readonly property bool dark: workflow.theme !== 1
    function themeColor(standardColor, lightColor, darkColor) {
        return workflow.theme === 0 ? standardColor : workflow.theme === 1 ? lightColor : darkColor
    }
    readonly property color surface: themeColor("#0a235c", "#ffffff", "#11171e")
    readonly property color ink: themeColor("#f0fcff", "#0f172a", "#f4f5f7")
    readonly property color muted: themeColor("#9fc4ff", "#64748b", "#a8afb9")
    readonly property color edge: themeColor("#1a4d87", "#e2e8f0", "#303740")
    readonly property color accent: themeColor("#40beff", "#1677ff", "#2383ff")
    readonly property color primaryFill: themeColor("#0d59b0", "#1677ff", "#2383ff")
    color: themeColor("#222d5a", "#f1f5f9", "#0d131a")
    palette.window: color
    palette.windowText: ink
    palette.text: ink
    palette.buttonText: ink
    palette.base: surface
    palette.alternateBase: themeColor("#123d7a", "#f8fafc", "#181f27")
    palette.placeholderText: muted
    palette.toolTipBase: themeColor("#123d7a", "#f8fafc", "#181f27")
    palette.toolTipText: ink
    palette.button: surface
    palette.highlight: primaryFill
    palette.highlightedText: "white"

    Loader {
        id: accountPanel; anchors.fill: parent; z: 10
        Component.onCompleted: setSource("qrc:/qml/accountpanel.qml", {"state":window.imports.accounts,"colors":window})
    }
    Popup {
        id: servicesPopup
        objectName: "popup_services"
        parent: servicesButton
        width: Math.min(360, window.width - 32)
        x: servicesButton.width - width
        y: servicesButton.height + 8
        margins: 16
        padding: 16
        focus: true
        modal: false
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        onClosed: if (!sftpDialog.visible) servicesButton.forceActiveFocus()
        background: Ui.MenuBackground { colors: window }
        contentItem: ColumnLayout {
            spacing: 12
            Label { text: "工具与服务"; color: window.ink; font.weight: Font.DemiBold }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: window.edge }
            Label { text: "SFTP 文件传输"; color: window.ink; font.weight: Font.DemiBold }
            Label {
                Layout.fillWidth: true
                text: "下载工程文件，上传记录与报告"
                color: window.muted
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: window.imports.fileTransfer.statusText
                    color: window.imports.fileTransfer.failed ? window.themeColor("#ff96a6", "#ce334d", "#ff889c") : window.muted
                }
                Ui.Button {
                    objectName: "btn_service_sftp"
                    colors: window
                    text: "打开"
                    Accessible.name: "打开 SFTP 文件传输"
                    onClicked: {
                        servicesPopup.close()
                        sftpDialog.open()
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: window.imports.fileTransfer.busy ? "传输在后台执行，可打开查看或取消。" : window.imports.fileTransfer.unavailableReason
                color: window.muted
                wrapMode: Text.Wrap
            }
        }
    }
    Ui.ThemedDialog {
        id: sftpDialog
        colors: window
        objectName: "dlg_sftp_transfer"
        parent: window.Overlay.overlay
        title: "SFTP 文件传输"
        readonly property int titleBarHeight: window.customChrome ? 46 : 0
        width: Math.min(760, parent.width - 32)
        height: Math.min(650, parent.height - titleBarHeight - 32)
        x: (parent.width - width) / 2
        y: titleBarHeight + (parent.height - titleBarHeight - height) / 2
        modal: false
        focus: true
        closePolicy: Popup.CloseOnEscape
        onClosed: servicesButton.forceActiveFocus()
        footer: Item {
            implicitHeight: 64
            Ui.Button {
                objectName: "btn_sftp_close"
                colors: window
                text: "关闭"
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                onClicked: sftpDialog.close()
            }
        }
        contentItem: ScrollView {
            id: transferViewport
            objectName: "view_sftp_fields"
            contentWidth: availableWidth
            clip: true
            ScrollBar.vertical: Ui.ScrollBar { colors: window; policy: ScrollBar.AsNeeded; parent: transferViewport; anchors.right: parent.right }
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            FileTransferPanel {
                width: transferViewport.availableWidth
                imports: window.imports
                colors: window
            }
        }
    }
    header: Column {
        Item { width: 1; height: window.customChrome ? 46 : 0 }
        Rectangle {
            width: parent.width
            visible: window.workspaceReady && !(projectManager.item && projectManager.item.visible)
            enabled: window.workspaceReady
            height: 88
            color: window.surface
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: window.width > 1100 ? 28 : 20
                anchors.rightMargin: window.width > 1100 ? 28 : 20
                anchors.topMargin: 16
                anchors.bottomMargin: 16
                spacing: window.width > 1100 ? 26 : 14
                Image {
                    source: "qrc:/qml/assets/wiscomlogo.svg"
                    sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)
                    Layout.preferredWidth: window.width < 1000 ? 110 : 150
                    Layout.preferredHeight: 48
                    fillMode: Image.PreserveAspectFit
                }
                Rectangle { Layout.preferredWidth: 1; Layout.fillHeight: true; color: window.edge }
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Rectangle {
                        width: Math.min(960, parent.width)
                        height: 50
                        anchors.centerIn: parent
                        radius: 10
                        color: window.themeColor("#123d7a", "#f8fafc", "#181f27")
                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 4
                            spacing: window.width > 1100 ? 24 : 17
                            Repeater {
                                id: pageNavigation
                                model: window.workflow.pages
                                delegate: Button {
                                    id: navigation
                                    required property int index
                                    required property string modelData
                                    objectName: "btn_page_" + index
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 1
                                    Layout.fillHeight: true
                                    checked: window.workflow.currentPage === index
                                    readonly property var stepState: window.workflow.navigation[index]
                                    readonly property string modeHelp: index === 3 && window.imports.projectModeId === "master_station_point_match"
                                        ? "数据流向：主站侧 104 Server → 本工具 104 Client → 三表映射 → 61850 模型。\n开始后逐条转发收到的初始化和测试点值，本工具不发送总召。" : ""
                                    readonly property string toolTipText: stepState.reason.length > 0 ? stepState.reason : modeHelp
                                    enabled: stepState.available
                                    hoverEnabled: true
                                    Accessible.name: modelData
                                    Accessible.description: stepState.reason.length > 0 ? stepState.reason
                                        : (stepState.complete ? "该步骤已有完成记录；检查与验收结论请查看页面。" : "可进入")
                                            + (modeHelp.length > 0 ? "\n" + modeHelp : "")
                                    ToolTip {
                                        id: navigationTip
                                        objectName: "tip_page_" + navigation.index
                                        parent: navigation
                                        visible: (navigation.hovered || (navigation.activeFocus
                                            && (navigation.focusReason === Qt.TabFocusReason || navigation.focusReason === Qt.BacktabFocusReason)))
                                            && navigation.toolTipText.length > 0
                                        text: navigation.toolTipText
                                        width: Math.min(implicitWidth, window.width - 48)
                                        x: (navigation.width - width) / 2
                                        y: navigation.height + 8
                                        margins: 12
                                    }
                                    onClicked: window.workflow.currentPage = index
                                    background: Rectangle {
                                        radius: 7
                                        color: navigation.checked ? window.surface : navigation.hovered ? (window.themeColor("#164b8b", "#edf4ff", "#1c2b3f")) : "transparent"
                                        border.color: navigation.checked ? window.edge : "transparent"
                                    }
                                    contentItem: Row {
                                        spacing: window.width > 1100 ? 10 : 5
                                        leftPadding: Math.max(0, (width - number.width - label.width - spacing) / 2)
                                        Text {
                                            id: number
                                            text: navigation.stepState.complete ? "✓" : navigation.index + 1
                                            font.pixelSize: 11
                                            font.weight: Font.DemiBold
                                            color: navigation.checked ? window.accent : window.muted
                                            opacity: navigation.enabled ? 1 : 0.5
                                            anchors.verticalCenter: parent.verticalCenter
                                        }
                                        Text {
                                            id: label
                                            text: navigation.modelData
                                            font.pixelSize: window.width > 1100 ? 14 : 13
                                            font.weight: navigation.checked ? Font.DemiBold : Font.Normal
                                            color: navigation.checked ? window.accent : window.muted
                                            opacity: navigation.enabled ? 1 : 0.5
                                            anchors.verticalCenter: parent.verticalCenter
                                        }
                                    }
                                    Text {
                                        anchors.left: parent.right
                                        anchors.leftMargin: window.width > 1100 ? 8 : 4
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "›"
                                        visible: navigation.index < 4
                                        color: window.muted
                                        font.pixelSize: 19
                                    }
                                }
                            }
                        }
                    }
                }
                Ui.Button {
                    colors: window
                    objectName: "btn_account"
                    visible: window.imports.accounts.enabled && window.imports.accounts.authenticated
                    text: window.imports.accounts.username + " · " + window.imports.accounts.role
                    onClicked: accountMenu.open()
                    Ui.Menu {
                        id: accountMenu
                        objectName: "menu_account"
                        colors: window
                        x: parent.width - width
                        y: parent.height + 8
                        Ui.MenuItem { colors: window; text: "修改密码"; onTriggered: accountPanel.item.openPassword() }
                        Ui.MenuItem { colors: window; text: "账号管理与审计"; visible: window.imports.accounts.canManageUsers; height: visible ? implicitHeight : 0; onTriggered: accountPanel.item.openManagement() }
                        Ui.MenuItem { colors: window; text: "退出账号"; onTriggered: window.imports.accounts.logout() }
                    }
                }
                RowLayout {
                    spacing: 8
                ToolButton {
                    id: servicesButton
                    objectName: "btn_services"
                    Layout.preferredWidth: 36
                    Layout.preferredHeight: 34
                    padding: 6
                    icon.width: 20
                    icon.height: 20
                    icon.source: "qrc:/qml/assets/services.svg"
                    icon.color: window.ink
                    background: Rectangle {
                        radius: 6
                        color: parent.hovered || servicesPopup.visible ? window.themeColor("#164b8b", "#edf4ff", "#1c2b3f") : window.surface
                        border.color: window.edge
                    }
                    Accessible.name: "工具与服务"
                    Accessible.description: "SFTP 文件传输：" + window.imports.fileTransfer.statusText
                    ToolTip.visible: hovered
                    ToolTip.text: "工具与服务 · SFTP " + window.imports.fileTransfer.statusText
                                  + (window.imports.fileTransfer.message.length > 0 ? "\n" + window.imports.fileTransfer.message : "")
                    onClicked: servicesPopup.visible ? servicesPopup.close() : servicesPopup.open()
                    Label {
                        objectName: "lbl_services_status"
                        anchors.right: parent.right
                        anchors.top: parent.top
                        width: 13
                        height: 13
                        visible: window.imports.fileTransfer.busy || window.imports.fileTransfer.failed
                        text: window.imports.fileTransfer.failed ? "!" : "…"
                        font.pixelSize: 10
                        font.bold: true
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        color: "white"
                        Accessible.name: "SFTP " + window.imports.fileTransfer.statusText
                        background: Rectangle {
                            radius: 6
                            color: window.imports.fileTransfer.failed ? "#ce334d" : window.primaryFill
                        }
                    }
                }
                ToolButton {
                    objectName: "btn_logs"
                    Layout.preferredWidth: 36
                    Layout.preferredHeight: 34
                    padding: 6
                    icon.width: 20
                    icon.height: 20
                    background: Rectangle {
                        radius: 6
                        color: parent.hovered ? (window.themeColor("#164b8b", "#edf4ff", "#1c2b3f")) : window.surface
                        border.color: window.edge
                    }
                    icon.source: "qrc:/qml/assets/log.svg"
                    icon.color: window.ink
                    Accessible.name: "日志"
                    ToolTip.visible: hovered
                    ToolTip.text: "日志"
                    onClicked: logWindow.item.showLogs(window.imports.projectDirectory)
                }
                ToolButton {
                    objectName: "btn_help"
                    Layout.preferredWidth: 36
                    Layout.preferredHeight: 34
                    padding: 6
                    icon.width: 20
                    icon.height: 20
                    background: Rectangle {
                        radius: 6
                        color: parent.hovered ? (window.themeColor("#164b8b", "#edf4ff", "#1c2b3f")) : window.surface
                        border.color: window.edge
                    }
                    icon.source: "qrc:/qml/assets/help.svg"
                    icon.color: window.ink
                    Accessible.name: "帮助"
                    ToolTip.visible: hovered
                    ToolTip.text: "帮助"
                    onClicked: helpMenu.open()
                    Ui.Menu {
                        id: helpMenu
                        objectName: "menu_help"
                        colors: window
                        x: parent.width - width
                        y: parent.height + 8
                        Ui.MenuItem { colors: window; objectName: "act_documentation"; text: "文档中心…"; onTriggered: window.showDocumentCenter() }
                        Ui.MenuItem { colors: window; objectName: "act_page_documentation"; text: "本页帮助（F1）"; onTriggered: window.showPageHelp() }
                        Ui.MenuSeparator { colors: window }
                        Ui.Menu {
                            id: projectMenu
                            objectName: "menu_project_management"
                            colors: window
                            title: "工程管理"
                            Ui.MenuItem { colors: window; objectName: "btn_new_project"; text: "新建工程…"; enabled: window.imports.accounts.canOperate && !window.imports.busy && !window.imports.projects.creating; onClicked: projectManager.item.showNew() }
                            Ui.MenuItem { colors: window; objectName: "btn_open_project"; text: imports.hasProject ? "切换工程…" : "打开工程…"; enabled: !window.imports.busy; onClicked: projectFolder.open() }
                            Ui.MenuItem { colors: window; objectName: "btn_recent_projects"; text: "最近工程…"; enabled: !window.imports.projects.creating; onClicked: projectManager.item.showRecent() }
                            Ui.MenuSeparator { colors: window }
                            Ui.MenuItem { colors: window; objectName: "btn_refresh_project"; text: "刷新工程"; enabled: window.imports.hasProject && !window.imports.busy; onClicked: window.imports.refresh() }
                            Ui.MenuItem { colors: window; objectName: "btn_close_project"; text: "关闭工程"; enabled: !window.imports.importing && (window.imports.hasProject || window.imports.busy); onClicked: window.imports.closeProject() }
                        }
                        Ui.MenuSeparator { colors: window }
                        Ui.Menu {
                            id: themeMenu
                            objectName: "menu_theme"
                            colors: window
                            title: "主题"
                            Instantiator {
                                model: ["标准主题", "浅色主题", "深色主题"]
                                delegate: Ui.MenuItem {
                                    colors: window
                                    required property int index
                                    required property string modelData
                                    objectName: "act_theme_" + index
                                    text: modelData
                                    checkable: true
                                    autoExclusive: true
                                    checked: window.workflow.theme === index
                                    onTriggered: window.workflow.theme = index
                                }
                                onObjectAdded: (index, object) => themeMenu.insertItem(index, object)
                                onObjectRemoved: (index, object) => themeMenu.removeItem(object)
                            }
                        }
                        Ui.MenuSeparator { colors: window }
                        Ui.MenuItem {
                            colors: window
                            text: "软件更新（暂不可用）"
                            onTriggered: { message.title = "软件更新"; message.message = "请使用正式发布的安装包更新软件。"; message.tone = "info"; message.open() }
                        }
                        Ui.MenuItem { colors: window; objectName: "action_export_logs"; text: "导出日志…"; enabled: !window.workflow.logExport.busy; onTriggered: logWindow.item.showForProject(window.imports.projectDirectory) }
                        Ui.MenuSeparator { colors: window }
                        Ui.MenuItem {
                            colors: window
                            text: "关于 PointMatchGuide"
                            onTriggered: { message.title = "关于 PointMatchGuide"; message.message = "PointMatchGuide 自动对点向导\n自动对点向导"; message.tone = "info"; message.open() }
                        }
                    }
                }
                }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: window.edge }
        }
    }
    ColumnLayout {
        visible: window.workspaceReady && !(projectManager.item && projectManager.item.visible)
        enabled: !window.imports.accounts.busy && !window.imports.accounts.pending
        anchors.fill: parent
        anchors.leftMargin: 24
        anchors.rightMargin: 24
        anchors.bottomMargin: 20
        anchors.topMargin: 20
        spacing: 0
        Loader {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: workflow.currentPage === 0
            Component.onCompleted: setSource("qrc:/qml/importpage.qml", {"imports": window.imports, "colors": window})
        }
        Loader {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: workflow.currentPage === 1
            Component.onCompleted: setSource("qrc:/qml/validationpage.qml", {"imports": window.imports, "colors": window, "workflow": window.workflow})
        }
        Loader {
            Layout.fillWidth: true
            Layout.fillHeight: true
            id: networkLoader
            objectName: "page_network"
            visible: workflow.currentPage === 2
            Component.onCompleted: setSource("qrc:/qml/networkpage.qml", {"network": window.imports.network, "colors": window,
                "modes": window.imports.projects.modes, "previewTopMargin": (window.customChrome ? 46 : 0) + 16})
            onLoaded: {
                item.communicationLogActivated.connect(function() { window.detailsLogOwnsView = true })
                item.communicationLogDeactivated.connect(function() { window.detailsLogOwnsView = false })
            }
            Binding { target: networkLoader.item; property: "communicationLogActive"; value: window.detailsLogOwnsView; when: networkLoader.item !== null }
        }
        Loader {
            Layout.fillWidth: true; Layout.fillHeight: true
            visible: workflow.currentPage === 3
            id: simulationLoader
            function loadPage() { setSource(window.imports.projectModeId === "master_station_simulation" ? "qrc:/qml/masterstationpage.qml" : window.imports.projectModeId === "master_station_point_match" ? "qrc:/qml/masterstationpointmatchpage.qml" : window.imports.projectModeId === "sequence_forwarding" ? "qrc:/qml/sequencemanualpage.qml" : "qrc:/qml/simulationpage.qml", {"imports": window.imports, "workflow": window.workflow, "colors": window}) }
            Component.onCompleted: loadPage()
            Connections { target: window.imports; function onProjectChanged() { simulationLoader.loadPage() } }
        }
        Loader {
            Layout.fillWidth: true; Layout.fillHeight: true
            objectName: "page_report"
            visible: workflow.currentPage === 4
            Component.onCompleted: setSource("qrc:/qml/reportpage.qml", {"report": window.imports.report, "workflow": window.workflow, "colors": window})
        }
    }
    footer: Rectangle {
        objectName: "bar_workflow_status"
        visible: window.workspaceReady && window.workflow.currentPage !== 2 && !(projectManager.item && projectManager.item.visible)
        id: statusBar
        readonly property bool simulationPage: window.workflow.currentPage === 3
        readonly property Component modeContent: simulationPage && simulationLoader.item
            ? simulationLoader.item.statusBarContent : null
        implicitHeight: simulationPage ? 48 : 42
        color: window.surface
        Rectangle { width: parent.width; height: 1; color: window.edge }
        RowLayout {
            id: statusRow
            anchors.fill: parent
            anchors.leftMargin: 24; anchors.rightMargin: 24
            spacing: 12
            Loader {
                id: modeStatus
                objectName: "loader_simulation_status"
                Layout.fillWidth: true; Layout.minimumWidth: 0
                visible: statusBar.modeContent !== null
                sourceComponent: statusBar.modeContent
            }
            Label {
                objectName: "lbl_workflow_task_status"
                visible: text.length > 0
                Layout.maximumWidth: statusRow.width * 0.3
                Layout.minimumWidth: 0
                text: {
                    if (imports.accounts.enabled && imports.accounts.message.length > 0) return imports.accounts.message
                    if (!imports.hasProject) return "未打开工程"
                    if (imports.importing) return imports.awaitingConfirmation ? "等待导入确认" : "正在导入文件"
                    if (window.workflow.currentPage === 0) return imports.status || imports.importGuidance
                    if (window.workflow.currentPage === 2) return imports.network.startupStatus
                    if (statusBar.simulationPage) return ""
                    return "就绪 · 已打开工程"
                }
                elide: Text.ElideRight; font.pixelSize: 12; color: window.muted
                ToolTip.visible: taskStatusHover.hovered && text.length > 0
                ToolTip.text: text
                HoverHandler { id: taskStatusHover }
            }
            Label {
                objectName: "lbl_workflow_communication"
                visible: statusBar.modeContent === null && window.workflow.currentPage !== 0 && window.workflow.currentPage !== 1
                Layout.maximumWidth: statusRow.width * 0.35
                Layout.minimumWidth: 0
                elide: Text.ElideRight
                text: {
                    const states = []
                    if (imports.network.channel104Supported) states.push("104 已连接 " + imports.network.channels.filter(channel => channel.status === "已连接").length + " / " + imports.network.max104Channels)
                    if (imports.network.serverSupported) states.push(imports.network.serverStatus)
                    return states.join("　 |　 ")
                }
                font.pixelSize: 12; color: window.muted
            }
            Label {
                objectName: "lbl_workflow_blocked"
                visible: statusBar.modeContent === null
                Layout.fillWidth: true; Layout.minimumWidth: 0
                readonly property string details: window.workflow.navigationHint
                text: window.workflow.navigation.map((step, index) => {
                    if (index === 0 || step.available) return ""
                    return index === 4 ? "暂无报告" : window.workflow.pages[index] + "待准备"
                }).filter(text => text.length > 0).join(" · ")
                textFormat: Text.PlainText
                elide: Text.ElideRight; font.pixelSize: 12; color: window.muted
                Accessible.description: details
                ToolTip.visible: statusHover.hovered && details.length > 0
                ToolTip.text: details
                HoverHandler { id: statusHover }
            }
            Ui.Button {
                colors: window; objectName: "btn_page_help"
                text: "本页帮助"
                flat: true; implicitHeight: 32; font.pixelSize: 12
                leftPadding: 8; rightPadding: 8
                onClicked: window.showPageHelp()
                Accessible.name: "本页帮助（F1）"
                ToolTip.visible: hovered
                ToolTip.text: "查看当前步骤的说明（F1）"
            }
            Ui.Button {
                colors: window; objectName: "btn_simulation_backend"
                flat: true; implicitHeight: 32; font.pixelSize: 12
                leftPadding: 8; rightPadding: 8
                visible: false
                text: visible && simulationLoader.item && simulationLoader.item.backendView ? "返回远动校核" : "后台验证"
                enabled: !!simulationLoader.item && !window.imports.simulation.running && !window.imports.accounts.busy && !window.imports.accounts.pending
                onClicked: simulationLoader.item.backendView = !simulationLoader.item.backendView
            }
            Ui.Button {
                colors: window; objectName: "btn_workflow_report"
                readonly property bool stationMode: window.imports.projectModeId === "station_remote_check"
                readonly property var nextAction: stationMode ? window.imports.simulation.automatic.nextAction : ({})
                flat: true; implicitHeight: 32; font.pixelSize: 12
                leftPadding: 8; rightPadding: 8
                text: stationMode ? nextAction.text : "查看执行报告"
                visible: ["station_remote_check", "master_station_point_match", "sequence_forwarding", "master_station_simulation"].includes(window.imports.projectModeId) && window.workflow.currentPage === 3
                enabled: !window.imports.accounts.busy && !window.imports.accounts.pending
                    && (stationMode ? nextAction.enabled && (nextAction.kind !== "report" || window.workflow.navigation[4].available)
                                    : window.workflow.navigation[4].available)
                toolTipText: stationMode ? nextAction.description : window.workflow.navigation[4].reason
                onClicked: {
                    if (stationMode && nextAction.kind === "logs") {
                        if (simulationLoader.item) simulationLoader.item.openLogs()
                    } else window.workflow.currentPage = 4
                }
            }
        }
    }
    FocusScope {
        id: blockingProgress
        objectName: "overlay_blocking_progress"
        parent: window.Overlay.overlay
        anchors.fill: parent
        z: 1000001
        visible: window.imports.network.serverStarting || window.scdLoading
        focus: visible
        onVisibleChanged: if (visible) forceActiveFocus()
        Keys.onPressed: function(event) { event.accepted = true }
        Keys.onReleased: function(event) { event.accepted = true }
        Rectangle { anchors.fill: parent; color: "#99000000" }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            hoverEnabled: true
            preventStealing: true
            onPressed: function(mouse) { mouse.accepted = true }
            onWheel: function(wheel) { wheel.accepted = true }
        }
        Rectangle {
            anchors.centerIn: parent
            width: Math.min(440, blockingProgress.width - 48)
            height: startupContent.implicitHeight + 48
            radius: 10
            color: window.surface
            border.color: window.edge
            ColumnLayout {
                id: startupContent
                anchors.fill: parent
                anchors.margins: 24
                spacing: 14
                Label {
                    objectName: "lbl_blocking_progress_title"
                    Layout.fillWidth: true
                    text: window.imports.network.serverStarting ? "正在启动 61850 服务" : "正在加载 SCD"
                    font.pixelSize: 18
                    font.bold: true
                    color: window.ink
                }
                Label {
                    Layout.fillWidth: true
                    text: window.imports.network.serverStarting ? window.imports.network.serverStatus
                          : window.imports.projects.creating ? "正在创建工程并导入 SCD，请等待完成…"
                          : window.imports.projects.scdBusy ? "正在读取 SCD 工程信息，请等待完成…"
                          : window.imports.status
                    wrapMode: Text.Wrap
                    color: window.muted
                }
                ProgressBar {
                    objectName: "prg_blocking_progress"
                    Layout.fillWidth: true
                    indeterminate: true
                    Accessible.name: window.imports.network.serverStarting ? "61850 服务启动进度" : "SCD 加载进度"
                }
            }
        }
    }
    Ui.PromptDialog {
        id: exitPointMatch
        objectName: "dlg_exit_point_match"
        readonly property bool waitingForSave: window.stationExitSaveFailed && !window.pointMatchRunning
        parent: window.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(500, parent.width - 48)
        colors: window
        title: waitingForSave ? "对点记录尚未保存" : "对点正在进行"
        subtitle: waitingForSave ? "是否处理保存问题后退出程序？" : "是否结束本次对点并退出程序？"
        iconText: "!"
        tone: "warning"
        detail: waitingForSave ? "" : "将停止新的对点操作，等待在途操作及结果保存完成后关闭程序。"
        rejectText: waitingForSave ? "返回程序" : "继续对点"
        acceptText: waitingForSave ? "继续退出" : "结束并退出"
        rejectObjectName: "btn_continue_point_match"
        acceptObjectName: "btn_end_point_match_exit"
        closePolicy: Popup.CloseOnEscape
        onAccepted: {
            window.exitAfterPointMatch = true
            window.stopCurrentPointMatch()
            window.closeAfterPointMatch()
        }
    }
    Ui.PromptDialog {
        id: exitSaveFailed
        objectName: "dlg_exit_save_failed"
        parent: window.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(520, parent.width - 48)
        colors: window
        title: "对点结果尚未保存"
        iconText: "!"
        tone: "warning"
        message: [window.imports.simulation.automatic.saveFailed ? window.imports.simulation.automatic.message : "",
                  window.imports.simulation.backend.persistenceFailed ? window.imports.simulation.backend.message : ""]
                 .filter(value => value.length > 0).join("\n")
        detail: "请先排除保存错误，再重试保存。保存完成后程序会继续退出。"
        rejectText: "返回程序"
        acceptText: "重试保存"
        rejectObjectName: "btn_cancel_exit_save"
        acceptObjectName: "btn_retry_exit_save"
        closePolicy: Popup.CloseOnEscape
        onRejected: window.exitAfterPointMatch = false
        onAccepted: {
            if (window.imports.simulation.automatic.saveFailed) window.imports.simulation.automatic.retrySave()
            if (window.imports.simulation.backend.persistenceFailed) window.imports.simulation.backend.retryCaptureSave()
            window.closeAfterPointMatch()
        }
    }
    Ui.PromptDialog {
        id: message
        objectName: "dlg_workflow_message"
        anchors.centerIn: parent
        width: Math.min(520, window.width - 48)
        colors: window
        iconText: "i"
        showCancel: false
        acceptText: "知道了"
    }
}
