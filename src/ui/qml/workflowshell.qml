import QtQuick
import QtQuick.Dialogs
import "controls" as Ui
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: window
    required property QtObject workflow
    required property QtObject imports
    Binding { target: window.workflow; property: "navigation"; value: window.imports.workflowNavigation }
    objectName: "window_workflow"
    width: 1440
    height: 900
    minimumWidth: 820
    minimumHeight: 600
    visible: true
    title: imports.hasProject ? "自动对点向导 — " + imports.projectName + " 【" + imports.projectMode + "】" : "自动对点向导"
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
    onClosing: function(close) {
        if (imports.accounts.busy || imports.accounts.pending || workflow.logExport.busy || imports.projects.creating || imports.projects.protectsSession || imports.fileContent.exporting || imports.importing || imports.report.exporting || imports.pointMatchBusy || imports.validation.running || imports.network.busy || imports.network.preview.length > 0) {
            close.accepted = false
            message.title = "任务执行中"
            messageText.text = "请等待后台操作完成，或关闭当前确认弹窗后再退出程序。"
            message.open()
        }
    }
    readonly property bool workspaceReady: imports.accounts.ready && imports.hasProject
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
        function onProjectChanged() { window.syncProjectEntry() }
    }
    Connections {
        target: window.imports.accounts
        function onChanged() {
            if (!window.imports.accounts.ready || !window.imports.hasProject)
                window.syncProjectEntry()
        }
    }
    Connections {
        target: projectManager.item
        function onClosed() {
            if (window.imports.accounts.ready && !window.imports.hasProject) {
                window.close()
                if (window.visible) projectManager.item.open()
            }
        }
    }
    FolderDialog { id: projectFolder; title: "选择包含 project.db 的工程文件夹"; onAccepted: window.imports.openProject(selectedFolder) }
    Loader { id: logExportWindow; visible: false; Component.onCompleted: setSource("qrc:/qml/logexportdialog.qml", {"state":window.workflow.logExport,"colors":window}) }
    Loader { id: logWindow; visible: false; Component.onCompleted: setSource("qrc:/qml/logwindow.qml", {"state":window.workflow.logs,"colors":window}) }
    font.family: Qt.platform.os === "windows" ? "Microsoft YaHei" : "Noto Sans CJK SC"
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
                    Layout.preferredWidth: 150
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
                                    enabled: stepState.available
                                    Accessible.name: modelData
                                    Accessible.description: stepState.reason.length > 0 ? stepState.reason : stepState.complete ? "该步骤已有完成记录；检查与验收结论请查看页面。" : "可进入"
                                    ToolTip.visible: hovered && stepState.reason.length > 0
                                    ToolTip.text: stepState.reason
                                    onClicked: window.workflow.currentPage = index
                                    background: Rectangle {
                                        radius: 7
                                        color: navigation.checked ? window.surface : navigation.hovered ? (window.themeColor("#164b8b", "#edf4ff", "#1c2b3f")) : "transparent"
                                        border.color: navigation.activeFocus ? window.accent : navigation.checked ? window.edge : "transparent"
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
                Button {
                    objectName: "btn_account"
                    visible: window.imports.accounts.enabled && window.imports.accounts.authenticated
                    text: window.imports.accounts.username + " · " + window.imports.accounts.role
                    onClicked: accountMenu.open()
                    Menu {
                        id: accountMenu; y: parent.height
                        MenuItem { text: "修改密码"; onTriggered: accountPanel.item.openPassword() }
                        MenuItem { text: "账号管理与审计"; visible: window.imports.accounts.canManageUsers; height: visible ? implicitHeight : 0; onTriggered: accountPanel.item.openManagement() }
                        MenuItem { text: "退出账号"; onTriggered: window.imports.accounts.logout() }
                    }
                }
                RowLayout {
                    spacing: 8
                ToolButton {
                    objectName: "btn_logs"
                    Layout.preferredWidth: 36
                    Layout.preferredHeight: 34
                    icon.width: 20
                    icon.height: 18
                    background: Rectangle {
                        radius: 6
                        color: parent.hovered ? (window.themeColor("#164b8b", "#edf4ff", "#1c2b3f")) : window.surface
                        border.color: parent.activeFocus ? window.accent : window.edge
                    }
                    icon.source: "qrc:/qml/assets/log.svg"
                    icon.color: window.ink
                    Accessible.name: "日志"
                    ToolTip.visible: hovered
                    ToolTip.text: "日志"
                    onClicked: logWindow.item.open()
                }
                ToolButton {
                    objectName: "btn_theme"
                    Layout.preferredWidth: 36
                    Layout.preferredHeight: 34
                    padding: 3
                    icon.width: 27
                    icon.height: 18
                    background: Rectangle {
                        radius: 6
                        color: parent.hovered ? (window.themeColor("#164b8b", "#edf4ff", "#1c2b3f")) : window.surface
                        border.color: parent.activeFocus ? window.accent : window.edge
                    }
                    icon.source: "qrc:/qml/assets/palette.svg"
                    icon.color: window.ink
                    Accessible.name: "主题"
                    ToolTip.visible: hovered
                    ToolTip.text: "主题"
                    onClicked: themeMenu.open()
                    Menu {
                        id: themeMenu
                        objectName: "menu_theme"
                        y: parent.height
                        Repeater {
                            model: ["标准主题", "浅色主题", "深色主题"]
                            delegate: MenuItem {
                                required property int index
                                required property string modelData
                                objectName: "act_theme_" + index
                                text: modelData
                                checkable: true
                                checked: window.workflow.theme === index
                                onTriggered: window.workflow.theme = index
                            }
                        }
                    }
                }
                ToolButton {
                    objectName: "btn_help"
                    Layout.preferredWidth: 36
                    Layout.preferredHeight: 34
                    padding: 3
                    icon.width: 27
                    icon.height: 18
                    background: Rectangle {
                        radius: 6
                        color: parent.hovered ? (window.themeColor("#164b8b", "#edf4ff", "#1c2b3f")) : window.surface
                        border.color: parent.activeFocus ? window.accent : window.edge
                    }
                    icon.source: "qrc:/qml/assets/help.svg"
                    icon.color: window.ink
                    Accessible.name: "帮助"
                    ToolTip.visible: hovered
                    ToolTip.text: "帮助"
                    onClicked: helpMenu.open()
                    Menu {
                        id: helpMenu
                        y: parent.height
                        Menu {
                            id: projectMenu
                            title: "工程管理"
                            MenuItem { objectName: "btn_new_project"; text: "新建工程…"; enabled: window.imports.accounts.canOperate && !window.imports.busy && !window.imports.projects.creating; onClicked: projectManager.item.showNew() }
                            MenuItem { objectName: "btn_open_project"; text: imports.hasProject ? "切换工程…" : "打开工程…"; enabled: !window.imports.busy; onClicked: projectFolder.open() }
                            MenuItem { objectName: "btn_recent_projects"; text: "最近工程…"; enabled: !window.imports.projects.creating; onClicked: projectManager.item.showRecent() }
                            MenuSeparator {}
                            MenuItem { objectName: "btn_refresh_project"; text: "刷新工程"; enabled: window.imports.hasProject && !window.imports.busy; onClicked: window.imports.refresh() }
                            MenuItem { objectName: "btn_close_project"; text: "关闭工程"; enabled: !window.imports.importing && (window.imports.hasProject || window.imports.busy); onClicked: window.imports.closeProject() }
                        }
                        MenuSeparator {}
                        MenuItem {
                            text: "软件更新（暂不可用）"
                            onTriggered: { message.title = "软件更新"; messageText.text = "请使用正式发布的安装包更新软件。"; message.open() }
                        }
                        MenuItem { objectName: "action_export_logs"; text: "导出日志…"; enabled: !window.workflow.logExport.busy; onTriggered: logExportWindow.item.showForProject(window.imports.projectDirectory) }
                        MenuSeparator {}
                        MenuItem {
                            text: "关于 PointMatchGuide"
                            onTriggered: { message.title = "关于 PointMatchGuide"; messageText.text = "PointMatchGuide 自动对点向导\n自动对点向导"; message.open() }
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
            objectName: "page_network"
            visible: workflow.currentPage === 2
            Component.onCompleted: setSource("qrc:/qml/networkpage.qml", {"network": window.imports.network, "colors": window})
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
        visible: window.workspaceReady && !(projectManager.item && projectManager.item.visible)
        implicitHeight: 42
        color: window.surface
        Rectangle { width: parent.width; height: 1; color: window.edge }
        RowLayout {
            id: statusRow
            anchors.fill: parent
            anchors.leftMargin: 24; anchors.rightMargin: 24
            spacing: 12
            Label {
                Layout.maximumWidth: statusRow.width * 0.3
                Layout.minimumWidth: 0
                text: {
                    if (imports.accounts.enabled && imports.accounts.message.length > 0) return imports.accounts.message
                    if (!imports.hasProject) return "未打开工程"
                    if (imports.importing) return imports.awaitingConfirmation ? "等待导入确认" : "正在导入文件"
                    return "就绪 · 已打开工程"
                }
                elide: Text.ElideRight; font.pixelSize: 12; color: window.muted
            }
            Label {
                Layout.maximumWidth: statusRow.width * 0.35
                Layout.minimumWidth: 0
                elide: Text.ElideRight
                text: {
                    const states = []
                    if (imports.network.channel104Supported) states.push("104 已连接 " + imports.network.channels.filter(channel => channel.status === "已连接").length + " / 4")
                    if (imports.network.serverSupported) states.push(imports.network.serverStatus)
                    return states.join("　 |　 ")
                }
                font.pixelSize: 12; color: window.muted
            }
            Label {
                objectName: "lbl_workflow_blocked"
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
                colors: window; objectName: "btn_workflow_import"
                flat: true; implicitHeight: 32; font.pixelSize: 12
                leftPadding: 8; rightPadding: 8
                text: "返回数据导入"
                visible: window.workflow.navigationHint.length > 0 && window.workflow.currentPage !== 0
                enabled: !window.imports.accounts.busy && !window.imports.accounts.pending
                onClicked: window.workflow.currentPage = 0
            }
        }
    }
    Dialog {
        id: message
        objectName: "dlg_workflow_message"
        anchors.centerIn: parent
        width: Math.min(520, window.width - 48)
        modal: true
        standardButtons: Dialog.Ok
        contentItem: Label { id: messageText; color: window.ink; wrapMode: Text.Wrap }
    }
}
