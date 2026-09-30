import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "controls" as Ui

Dialog {
    id: dialog
    required property QtObject imports
    required property QtObject colors
    readonly property QtObject projects: imports.projects
    readonly property var details: projects.details
    property int selectedTab: 0
    property int creationStep: 0
    property bool openingProject: false
    readonly property bool compact: width < 1100
    component Action: Ui.Button { colors: dialog.colors; font.pixelSize: 16; implicitHeight: 44 }
    component Detail: RowLayout {
        required property string caption
        required property string value
        spacing: 16
        Label { text: caption; color: dialog.colors.muted; Layout.preferredWidth: 108; font.pixelSize: 17 }
        Label {
            text: value || "—"; color: dialog.colors.ink; font.pixelSize: 17
            Layout.fillWidth: true; elide: Text.ElideMiddle
            ToolTip.visible: valueHover.hovered && value.length > 0
            ToolTip.text: value
            HoverHandler { id: valueHover }
        }
    }
    title: "工程管理"
    objectName: "dlg_project_manager"
    modal: true
    anchors.centerIn: parent
    width: parent.width
    height: parent.height
    padding: 24
    topPadding: 18
    closePolicy: projects.creating || imports.busy ? Popup.NoAutoClose : Popup.CloseOnEscape
    onOpened: projects.refresh()
    function showNew() { projects.clearScd(); creationStep = 0; if (mode.item) mode.item.currentIndex = 0; selectedTab = 1; open() }
    function showRecent() { selectedTab = 0; open() }
    onClosed: projects.clearScd()
    function openSelected() { openingProject = true; projects.openRecent(projects.selectedPath) }
    Connections {
        target: dialog.imports
        function onProjectOpened(directory) { if (dialog.openingProject) { dialog.openingProject = false; dialog.close() } }
        function onErrorChanged() { if (dialog.imports.error.length) dialog.openingProject = false }
    }
    Connections {
        target: dialog.projects
        function onProjectCreated(directory) { dialog.openingProject = true }
        function onScdChanged() {
            const data = dialog.projects.scdInformation
            name.text = data.name || ""
            station.text = data.station || ""
            voltage.text = data.voltage || ""
            description.text = data.description || ""
        }
    }
    background: Rectangle { color: dialog.colors.dark ? "#101a2b" : "#f1f5fa" }
    header: Rectangle {
        implicitHeight: 78
        color: dialog.colors.surface
        RowLayout {
            anchors.fill: parent; anchors.leftMargin: 28; anchors.rightMargin: 24; spacing: 16
            Label { text: dialog.title; color: dialog.colors.ink; font.pixelSize: 32; font.bold: true; Layout.fillWidth: true }
            Action { text: dialog.selectedTab === 1 ? "返回最近工程" : "新建工程"; icon.source: dialog.selectedTab === 0 ? "qrc:/qml/assets/plus.svg" : ""; outlined: true; enabled: !dialog.projects.creating && dialog.imports.accounts.canOperate; onClicked: { if (dialog.selectedTab === 0) dialog.showNew(); else { dialog.projects.clearScd(); dialog.selectedTab = 0 } } }
            Action { objectName: "btn_project_browse"; text: "打开已有工程"; icon.source: "qrc:/qml/assets/folderopen.svg"; outlined: true; enabled: !dialog.projects.creating && !dialog.imports.busy; onClicked: existingFolder.open() }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: dialog.colors.edge }
    }
    contentItem: ColumnLayout {
        spacing: 12
        Label { Layout.fillWidth: true; visible: text.length > 0; text: dialog.projects.message; color: dialog.colors.accent; wrapMode: Text.Wrap }
        Label { Layout.fillWidth: true; visible: text.length > 0; text: dialog.imports.error; color: "#c65050"; wrapMode: Text.Wrap }
        StackLayout {
            Layout.fillWidth: true; Layout.fillHeight: true; currentIndex: dialog.selectedTab
            RowLayout {
                spacing: 12
                Rectangle {
                    Layout.preferredWidth: dialog.compact ? 260 : dialog.width * 0.30
                    Layout.fillHeight: true; color: dialog.colors.surface; radius: 8
                    ColumnLayout {
                        anchors.fill: parent; anchors.margins: 12; spacing: 12
                        Label { text: "最近工程"; color: dialog.colors.ink; font.pixelSize: 19; font.bold: true; Layout.leftMargin: 8; Layout.topMargin: 6; Layout.bottomMargin: 10 }
                        ListView {
                            id: recentList; objectName: "lsv_recent_projects"
                            Layout.fillWidth: true; Layout.fillHeight: true; clip: true
                            model: dialog.projects.recentProjects
                            ScrollBar.vertical: ScrollBar {}
                            delegate: ItemDelegate {
                                id: recent
                                required property var modelData
                                required property int index
                                objectName: "btn_recent_project_" + index
                                width: recentList.width; height: 100
                                highlighted: modelData.path === dialog.projects.selectedPath
                                onClicked: dialog.projects.selectProject(modelData.path)
                                background: Rectangle {
                                    radius: 5
                                    color: recent.highlighted ? (dialog.colors.dark ? "#233852" : "#eaf3ff") : recent.hovered ? (dialog.colors.dark ? "#1c2e47" : "#f6f8fc") : "transparent"
                                    Rectangle { width: 4; height: parent.height; visible: recent.highlighted; color: dialog.colors.accent }
                                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: dialog.colors.edge; visible: !recent.highlighted }
                                }
                                contentItem: RowLayout {
                                    spacing: 16
                                    Image { source: "qrc:/qml/assets/folder.svg"; Layout.preferredWidth: 34; Layout.preferredHeight: 34; sourceSize: Qt.size(68, 68); opacity: recent.highlighted ? 1 : 0.6 }
                                    ColumnLayout {
                                        Layout.fillWidth: true; spacing: 8
                                        Label { text: recent.modelData.name; Layout.fillWidth: true; elide: Text.ElideRight; font.pixelSize: 20; font.bold: true; color: dialog.colors.ink }
                                        Label { text: recent.modelData.available ? (recent.modelData.station || "工程资料") : "路径不可用"; Layout.fillWidth: true; elide: Text.ElideRight; color: dialog.colors.muted; font.pixelSize: 17 }
                                    }
                                    Label { visible: !dialog.compact; text: recent.modelData.lastOpened.substring(0, 10); color: dialog.colors.muted; font.pixelSize: 14 }
                                }
                            }
                            Label { anchors.centerIn: parent; width: parent.width - 24; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; visible: recentList.count === 0; text: dialog.projects.busy ? "正在读取…" : "暂无最近工程\n新建工程或打开已有工程"; color: dialog.colors.muted }
                        }
                    }
                }
                Rectangle {
                    Layout.fillWidth: true; Layout.fillHeight: true; radius: 8; color: dialog.colors.surface
                    ColumnLayout {
                        anchors.fill: parent; anchors.margins: 20; spacing: 0
                        Label { text: "工程详情"; color: dialog.colors.ink; font.pixelSize: 19; font.bold: true; Layout.bottomMargin: 18 }
                        Rectangle { Layout.fillWidth: true; height: 1; color: dialog.colors.edge }
                        ScrollView {
                            Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
                            ColumnLayout {
                                width: parent.width; spacing: 20
                                Label { objectName: "lbl_project_preview_name"; Layout.fillWidth: true; Layout.topMargin: 20; text: dialog.details.name || (dialog.projects.previewBusy ? "正在读取工程…" : "选择一个工程"); elide: Text.ElideRight; font.pixelSize: dialog.compact ? 28 : 40; font.bold: true; color: dialog.colors.ink }
                                Label { Layout.fillWidth: true; visible: text.length > 0; text: dialog.projects.previewError; wrapMode: Text.Wrap; color: "#c65050" }
                                GridLayout {
                                    visible: !!dialog.details.name
                                    Layout.fillWidth: true; Layout.topMargin: 10; Layout.bottomMargin: 18
                                    columns: dialog.compact ? 1 : 2; columnSpacing: 32; rowSpacing: 26
                                    Detail { Layout.fillWidth: true; Layout.preferredWidth: 1; caption: "变电站"; value: dialog.details.station || "" }
                                    Detail { Layout.fillWidth: true; Layout.preferredWidth: 1; caption: "电压等级"; value: dialog.details.voltage || "" }
                                    Detail { Layout.fillWidth: true; Layout.preferredWidth: 1; caption: "对点模式"; value: dialog.details.mode || "" }
                                    Detail { Layout.fillWidth: true; Layout.preferredWidth: 1; caption: "工程目录"; value: dialog.details.path || "" }
                                    Detail { Layout.fillWidth: true; Layout.preferredWidth: 1; caption: "创建时间"; value: dialog.details.createdAt || "" }
                                    Detail { Layout.fillWidth: true; Layout.preferredWidth: 1; caption: "最后修改"; value: dialog.details.modifiedAt || ""; ToolTip.text: "工程数据库文件的修改时间"; ToolTip.visible: modifiedHover.hovered; HoverHandler { id: modifiedHover } }
                                }
                                Rectangle { Layout.fillWidth: true; height: 1; color: dialog.colors.edge }
                                Label { text: "工程资料"; color: dialog.colors.ink; font.pixelSize: 19; font.bold: true }
                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 0; visible: !!dialog.details.name
                                    Repeater {
                                        model: dialog.details.files || []
                                        delegate: Rectangle {
                                            id: fileRow
                                            required property var modelData
                                            required property int index
                                            Layout.fillWidth: true; implicitHeight: 82; color: "transparent"
                                            Rectangle { width: parent.width; height: 1; color: dialog.colors.edge }
                                            RowLayout {
                                                anchors.fill: parent; spacing: 20
                                                Rectangle {
                                                    Layout.preferredWidth: 62; Layout.preferredHeight: 62; radius: 12
                                                    color: dialog.colors.dark ? "#233852" : ["#eef5ff", "#ebfaf5", "#fdf8ee", "#f6f2ff"][fileRow.index]
                                                    Image { anchors.centerIn: parent; width: 48; height: 48; source: "qrc:/qml/assets/" + ["document.svg", "documentrcd.svg", "locationgold.svg", "documentcime.svg"][fileRow.index]; sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio); fillMode: Image.PreserveAspectFit }
                                                    Rectangle {
                                                        visible: fileRow.index !== 2; anchors.right: parent.right; anchors.rightMargin: 5; anchors.bottom: parent.bottom; anchors.bottomMargin: 5
                                                        width: badge.implicitWidth + 6; height: 15; radius: 3; border.color: "white"; color: ["#1677ff", "#05bd96", "#f5a623", "#8250ed"][fileRow.index]
                                                        Text { id: badge; anchors.centerIn: parent; text: ["SCD", "RCD", "", "CIME"][fileRow.index]; color: "white"; font.bold: true; font.pixelSize: 8 }
                                                    }
                                                }
                                                Label { text: ["SCD", "RCD", "主站点表", "CIME"][fileRow.index]; Layout.preferredWidth: dialog.compact ? 70 : 130; color: dialog.colors.ink; font.bold: true; font.pixelSize: 17 }
                                                Label { objectName: "lbl_project_file_" + fileRow.modelData.type; text: fileRow.modelData.path || "未导入"; Layout.fillWidth: true; elide: Text.ElideMiddle; color: dialog.colors.muted; font.pixelSize: 17; ToolTip.visible: fileHover.hovered && fileRow.modelData.path.length > 0; ToolTip.text: fileRow.modelData.path; HoverHandler { id: fileHover } }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        Rectangle { Layout.fillWidth: true; height: 1; color: dialog.colors.edge }
                        RowLayout {
                            Layout.fillWidth: true; Layout.topMargin: 16
                            Action { objectName: "btn_remove_recent"; text: "从列表移除"; flat: true; enabled: dialog.projects.selectedPath.length > 0 && dialog.imports.accounts.canOperate && !dialog.projects.busy; onClicked: dialog.projects.removeRecent(dialog.projects.selectedPath); ToolTip.visible: hovered; ToolTip.text: "仅移除最近工程记录，保留工程文件" }
                            Item { Layout.fillWidth: true }
                            Action { objectName: "btn_open_selected_project"; text: "打开工程"; primary: true; icon.source: "qrc:/qml/assets/folderopen.svg"; enabled: !!dialog.details.name && !dialog.projects.previewBusy && !dialog.projects.creating && !dialog.imports.busy; onClicked: dialog.openSelected() }
                        }
                    }
                }
            }
            StackLayout {
                currentIndex: dialog.creationStep
                Loader {
                    id: mode
                    readonly property int currentIndex: item ? item.currentIndex : 0
                    Component.onCompleted: setSource("qrc:/qml/projectmodepicker.qml", {"modes": dialog.projects.modes, "colors": dialog.colors})
                    Connections { target: mode.item; function onActivated() { dialog.creationStep = 1 } }
                }
                ScrollView {
                    Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
                    ColumnLayout {
                        width: Math.min(parent.width, 1080); x: (parent.width - width) / 2; spacing: 20; enabled: !dialog.projects.creating
                        Label { text: "导入 SCD · 确认工程信息"; font.bold: true; font.pixelSize: 26; color: dialog.colors.ink }
                        Label { text: "工作模式：" + (dialog.projects.modes[mode.currentIndex]?.name || ""); font.pixelSize: 17; color: dialog.colors.ink }
                        Label { Layout.fillWidth: true; text: "先选择 SCD，自动读取站名、说明与厂商，再确认工程名称和保存位置。"; wrapMode: Text.Wrap; color: dialog.colors.muted }
                        RowLayout {
                            Layout.fillWidth: true
                            Ui.Field { colors: dialog.colors; Layout.fillWidth: true; readOnly: true; text: dialog.projects.scdInformation.source || ""; placeholderText: "必须选择 SCD 文件"; selectByMouse: true }
                            Action { objectName: "btn_new_project_scd"; text: dialog.projects.scdBusy ? "正在读取…" : "选择 SCD…"; enabled: !dialog.projects.busy; onClicked: newScdFile.open() }
                        }
                        Label { Layout.fillWidth: true; visible: text.length > 0; text: dialog.projects.scdError; wrapMode: Text.Wrap; color: "#c65050" }
                        GridLayout {
                            Layout.fillWidth: true; columns: 2; rowSpacing: 14; columnSpacing: 20
                            enabled: dialog.projects.scdReady && !dialog.projects.scdBusy
                            Label { text: "工程名称 *"; color: dialog.colors.ink }
                            Ui.Field { colors: dialog.colors; id: name; objectName: "le_new_project_name"; Layout.fillWidth: true; maximumLength: 120; placeholderText: "从 SCD 读取，可修改"; selectByMouse: true }
                            Label { text: "变电站 *"; color: dialog.colors.ink }
                            Ui.Field { colors: dialog.colors; id: station; objectName: "le_new_project_station"; Layout.fillWidth: true; maximumLength: 200; selectByMouse: true }
                            Label { text: "电压等级"; color: dialog.colors.ink }
                            Ui.Field { colors: dialog.colors; id: voltage; objectName: "le_new_project_voltage"; Layout.fillWidth: true; maximumLength: 100; placeholderText: "按原流程从 SCD 文件名识别，可补充" }
                            Label { text: "厂商"; color: dialog.colors.ink }
                            Ui.Field { colors: dialog.colors; Layout.fillWidth: true; readOnly: true; selectByMouse: true; text: dialog.projects.scdInformation.manufacturers || ""; placeholderText: "SCD 未提供厂商" }
                            Label { text: "工程说明"; color: dialog.colors.ink }
                            Ui.Field { colors: dialog.colors; id: description; objectName: "le_new_project_description"; Layout.fillWidth: true; maximumLength: 2000; selectByMouse: true }
                            Label { text: "保存目录 *"; color: dialog.colors.ink }
                            RowLayout {
                                Layout.fillWidth: true
                                Ui.Field { colors: dialog.colors; Layout.fillWidth: true; readOnly: true; selectByMouse: true; text: dialog.projects.parentPath }
                                Action { text: "选择…"; onClicked: parentFolder.open() }
                            }
                        }
                        Label { Layout.fillWidth: true; text: "创建时导入 SCD 中的全部 IED；导入完成后进入工程。其他资料可在数据导入页继续添加。"; wrapMode: Text.Wrap; color: dialog.colors.muted }
                        Label { Layout.fillWidth: true; visible: mode.currentIndex > 1; text: "此模式的 QML 执行工作台尚未迁移，执行任务请使用 Widgets 版本。"; wrapMode: Text.Wrap; color: dialog.colors.accent }
                    }
                }
            }
        }
    }
    footer: Item {
        implicitHeight: dialog.selectedTab === 1 ? 64 : 0
        visible: dialog.selectedTab === 1
        Row {
            anchors.right: parent.right; anchors.rightMargin: 24; anchors.verticalCenter: parent.verticalCenter; spacing: 12
            Action { objectName: "btn_confirm_project_mode"; visible: dialog.creationStep === 0; primary: true; text: "选择此模式 · 下一步"; onClicked: dialog.creationStep = 1 }
            Action { visible: dialog.creationStep === 1; text: "上一步"; enabled: !dialog.projects.creating && !dialog.projects.scdBusy; onClicked: dialog.creationStep = 0 }
            Action { objectName: "btn_create_project"; visible: dialog.creationStep === 1; primary: true; text: dialog.projects.creating ? "正在创建…" : "创建并打开"; enabled: dialog.imports.accounts.canOperate && !dialog.projects.busy && !dialog.imports.busy && dialog.projects.scdReady && name.text.trim().length > 0 && station.text.trim().length > 0; onClicked: { dialog.openingProject = true; dialog.projects.createProject(name.text, station.text, voltage.text, description.text, dialog.projects.modes[mode.currentIndex].key) } }
            Action { objectName: "btn_project_close"; text: "取消"; enabled: !dialog.projects.creating && !dialog.imports.busy; onClicked: { dialog.projects.clearScd(); dialog.selectedTab = 0 } }
        }
    }
    FileDialog { id: newScdFile; title: "选择新建工程的 SCD 文件"; nameFilters: ["SCD 文件 (*.scd *.SCD)"]; onAccepted: dialog.projects.prepareScd(selectedFile) }
    FolderDialog { id: parentFolder; title: "选择工程保存目录"; currentFolder: dialog.projects.parentDirectory; onAccepted: dialog.projects.parentDirectory = selectedFolder }
    FolderDialog { id: existingFolder; title: "打开已有工程"; onAccepted: { dialog.openingProject = true; dialog.imports.openProject(selectedFolder) } }
}
