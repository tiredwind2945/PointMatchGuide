import QtQuick
import QtQuick.Dialogs
import "controls" as Ui
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: window
    required property QtObject workflow
    required property QtObject imports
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
        if (imports.accounts.busy || imports.accounts.pending || workflow.logExport.busy || imports.projects.creating || imports.importing || imports.report.exporting || imports.simulation.busy || imports.validation.running || imports.network.busy || imports.network.preview.length > 0) {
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
    readonly property bool dark: workflow.theme === 2
    readonly property color surface: dark ? "#17243a" : "#ffffff"
    readonly property color ink: dark ? "#dce7f7" : "#102e57"
    readonly property color muted: dark ? "#9db0cc" : "#6c809f"
    readonly property color edge: dark ? "#34465f" : "#d7e2f2"
    readonly property color accent: dark ? "#79aaff" : "#285fc5"
    color: dark ? "#101a2b" : workflow.theme === 1 ? "#f6f8fc" : "#f1f5fa"
    palette.window: color
    palette.windowText: ink
    palette.text: ink
    palette.buttonText: ink
    palette.base: surface
    palette.button: surface
    palette.highlight: accent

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
                    source: "qrc:/qml/assets/wiscomlogo.png"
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
                        color: window.dark ? "#1c2c43" : "#f3f6fa"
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
                                    Accessible.name: modelData
                                    onClicked: window.workflow.currentPage = index
                                    background: Rectangle {
                                        radius: 7
                                        color: navigation.checked ? window.surface : navigation.hovered ? (window.dark ? "#294363" : "#e8eef7") : "transparent"
                                        border.color: navigation.activeFocus ? window.accent : navigation.checked ? window.edge : "transparent"
                                    }
                                    contentItem: Row {
                                        spacing: window.width > 1100 ? 10 : 5
                                        leftPadding: Math.max(0, (width - number.width - label.width - spacing) / 2)
                                        Text {
                                            id: number
                                            text: navigation.index + 1
                                            font.pixelSize: 11
                                            font.weight: Font.DemiBold
                                            color: navigation.checked ? window.accent : window.muted
                                            anchors.verticalCenter: parent.verticalCenter
                                        }
                                        Text {
                                            id: label
                                            text: navigation.modelData
                                            font.pixelSize: window.width > 1100 ? 14 : 13
                                            font.weight: navigation.checked ? Font.DemiBold : Font.Normal
                                            color: navigation.checked ? window.accent : window.muted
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
                        color: parent.hovered ? (window.dark ? "#294363" : "#edf4ff") : window.surface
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
                        color: parent.hovered ? (window.dark ? "#294363" : "#edf4ff") : window.surface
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
                        y: parent.height
                        Repeater {
                            model: ["标准", "浅色模式", "深色模式"]
                            delegate: MenuItem {
                                required property int index
                                required property string modelData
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
                        color: parent.hovered ? (window.dark ? "#294363" : "#edf4ff") : window.surface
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
        spacing: 0
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 58
            Layout.leftMargin: 4
            Layout.rightMargin: 4
            spacing: 16
            Label { text: imports.hasProject ? imports.projectName : "尚未打开工程"; color: window.ink; font.pixelSize: 13; font.weight: Font.DemiBold; elide: Text.ElideRight; Layout.maximumWidth: window.width * 0.4 }
            Label { visible: imports.hasProject; text: "/"; color: window.muted }
            Label { visible: imports.hasProject; text: imports.projectMode; color: window.muted; font.pixelSize: 13 }
            Item { Layout.fillWidth: true }
            Ui.Button {
                colors: window
                text: imports.hasProject ? "工程管理" : "打开 / 新建工程"
                implicitHeight: 32
                flat: true
                onClicked: projectMenu.open()
                Menu {
                    id: projectMenu
                    y: parent.height
                    MenuItem { objectName: "btn_new_project"; text: "新建工程…"; enabled: window.imports.accounts.canOperate && !window.imports.busy && !window.imports.projects.creating; onClicked: projectManager.item.showNew() }
                    MenuItem { objectName: "btn_open_project"; text: imports.hasProject ? "切换工程…" : "打开工程…"; enabled: !window.imports.busy; onClicked: projectFolder.open() }
                    MenuItem { objectName: "btn_recent_projects"; text: "最近工程…"; enabled: !window.imports.projects.creating; onClicked: projectManager.item.showRecent() }
                    MenuSeparator {}
                    MenuItem { objectName: "btn_refresh_project"; text: "刷新工程"; enabled: window.imports.hasProject && !window.imports.busy; onClicked: window.imports.refresh() }
                    MenuItem { objectName: "btn_close_project"; text: "关闭工程"; enabled: !window.imports.importing && (window.imports.hasProject || window.imports.busy); onClicked: window.imports.closeProject() }
                }
            }
            Label { visible: window.imports.accounts.ready && !window.imports.accounts.canOperate; text: "只读用户 · 可查看工程与结果"; color: window.muted; font.pixelSize: 12 }
        }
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
            function loadPage() { setSource(window.imports.projectModeId === "master_station_simulation" ? "qrc:/qml/masterstationpage.qml" : "qrc:/qml/simulationpage.qml", {"imports": window.imports, "workflow": window.workflow, "colors": window}) }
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
        visible: window.workspaceReady && !(projectManager.item && projectManager.item.visible)
        implicitHeight: 42
        color: window.surface
        Rectangle { width: parent.width; height: 1; color: window.edge }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 24; anchors.rightMargin: 24
            spacing: 16
            Label {
                Layout.fillWidth: true; Layout.preferredWidth: 1
                text: {
                    if (imports.accounts.enabled && imports.accounts.message.length > 0) return imports.accounts.message
                    if (!imports.hasProject) return "未打开工程"
                    if (imports.importing) return imports.awaitingConfirmation ? "等待导入确认" : "正在导入文件"
                    return "就绪 · 已打开工程"
                }
                elide: Text.ElideRight; font.pixelSize: 12; color: window.muted
            }
            Label {
                text: {
                    const states = []
                    if (imports.network.channel104Supported) states.push("104 已连接 " + imports.network.channels.filter(channel => channel.status === "已连接").length + " / 4")
                    if (imports.network.serverSupported) states.push(imports.network.serverStatus)
                    return states.join("　 |　 ")
                }
                font.pixelSize: 12; color: window.muted
            }
            Label {
                Layout.fillWidth: true; Layout.preferredWidth: 1
                text: "PointMatchGuide"
                horizontalAlignment: Text.AlignRight; font.pixelSize: 12; color: window.muted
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
