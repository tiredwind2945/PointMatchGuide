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
    property var selectedIeds: []
    readonly property bool creationRequiresScd: projects.modes[mode.currentIndex]?.creationRequiresScd !== false
    readonly property int selectedScdPointCount: selectedIeds.reduce((total, index) => total + Number(projects.scdIeds[index]?.count || 0), 0)
    readonly property var selectedMode: projects.modes[mode.currentIndex] || ({})
    signal documentationRequested()
    readonly property bool compact: width < 1100
    component Action: Ui.Button { colors: dialog.colors; font.pixelSize: 16; implicitHeight: 44 }
    component Preparation: Rectangle {
        objectName: "grp_new_project_materials"
        implicitHeight: preparationContent.implicitHeight + 48
        radius: 14
        color: dialog.colors.surface
        border.color: dialog.colors.edge
        ColumnLayout {
            id: preparationContent
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            anchors.margins: 24
            spacing: 14
            Label { text: "当前工作模式"; color: dialog.colors.muted; font.pixelSize: 12 }
            Label { Layout.fillWidth: true; text: dialog.selectedMode.name || ""; wrapMode: Text.Wrap; color: dialog.colors.ink; font.pixelSize: 21; font.bold: true }
            Label { Layout.fillWidth: true; text: dialog.selectedMode.description || ""; wrapMode: Text.Wrap; color: dialog.colors.muted; font.pixelSize: 13; lineHeight: 1.5 }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: dialog.colors.edge }
            Label { text: "资料准备清单"; color: dialog.colors.ink; font.pixelSize: 17; font.bold: true }
            Label { Layout.fillWidth: true; text: "其余资料可在创建后的数据导入页补齐。"; wrapMode: Text.Wrap; color: dialog.colors.muted; font.pixelSize: 12 }
            Repeater {
                model: dialog.creationRequiresScd ? ["SCD", "RCD", "主站点表", "CIME"] : ["主站点表", "RCD", "SCD", "CIME"]
                RowLayout {
                    required property string modelData
                    readonly property bool requiredFile: (dialog.selectedMode.requiredFiles || []).includes(modelData)
                    Layout.fillWidth: true
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3
                        Label { text: parent.parent.modelData; color: dialog.colors.ink; font.pixelSize: 14; font.bold: true }
                        Label { Layout.fillWidth: true; text: ({"SCD": "装置模型与 IED", "RCD": "远动点位与映射", "主站点表": "主站点位与名称", "CIME": "辅助工程资料"})[parent.parent.modelData]; color: dialog.colors.muted; font.pixelSize: 12; wrapMode: Text.Wrap }
                    }
                    Label { text: parent.requiredFile ? "必需" : "可选"; color: parent.requiredFile ? dialog.colors.accent : dialog.colors.muted; font.pixelSize: 12 }
                }
            }
            Label { Layout.fillWidth: true; text: dialog.selectedMode.preparationNote || ""; wrapMode: Text.Wrap; color: dialog.colors.muted; font.pixelSize: 12 }
        }
    }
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
    closePolicy: projects.scdBusy || projects.creating || projects.protectsSession || imports.busy ? Popup.NoAutoClose : Popup.CloseOnEscape
    onOpened: projects.refresh()
    function showNew() { projects.clearScd(); name.clear(); station.clear(); voltage.clear(); description.clear(); creationStep = 0; if (mode.item) mode.item.currentIndex = 0; selectedTab = 1; open() }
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
        function onChanged() {
            const data = dialog.projects.pendingDetails
            if (dialog.projects.pendingKind === 1 && !editProject.visible) {
                editName.text = data.name || ""
                editStation.text = data.station || ""
                editVoltage.text = data.voltage || ""
                editDescription.text = data.description || ""
                editMode.currentIndex = dialog.projects.modes.findIndex(m => m.key === data.modeId)
                editProject.open()
            } else if (dialog.projects.pendingKind !== 1 && editProject.visible) editProject.close()
            if (dialog.projects.pendingKind === 2 && !deleteProject.visible) {
                deleteName.clear()
                deleteProject.open()
            } else if (dialog.projects.pendingKind !== 2 && deleteProject.visible) deleteProject.close()
        }
        function onProjectCreated(directory) { dialog.openingProject = true }
        function onScdChanged() {
            const data = dialog.projects.scdInformation
            dialog.selectedIeds = dialog.projects.scdIeds.map((item, index) => index)
            if (dialog.projects.scdReady) {
                name.text = data.name || ""
                station.text = data.station || ""
                voltage.text = data.voltage || ""
                description.text = data.description || ""
            }
            if (dialog.projects.scdReady && dialog.visible && dialog.selectedTab === 1 && dialog.creationStep === 1)
                scdIedPicker.open()
            else if (!dialog.projects.scdReady)
                scdIedPicker.close()
        }
    }
    background: Rectangle { color: dialog.colors.color }
    header: Rectangle {
        implicitHeight: 78
        color: dialog.colors.surface
        RowLayout {
            anchors.fill: parent; anchors.leftMargin: 28; anchors.rightMargin: 24; spacing: 16
            Label { text: dialog.title; color: dialog.colors.ink; font.pixelSize: 32; font.bold: true; Layout.fillWidth: true }
            Ui.Button { colors: dialog.colors; objectName: "btn_project_documentation"; text: "使用说明"; flat: true; onClicked: dialog.documentationRequested() }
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
                            ScrollBar.vertical: Ui.ScrollBar { colors: dialog.colors }
                            delegate: ItemDelegate {
                                id: recent
                                required property var modelData
                                required property int index
                                objectName: "btn_recent_project_" + index
                                width: recentList.width; height: 100
                                highlighted: modelData.path === dialog.projects.selectedPath
                                enabled: !dialog.projects.protectsSession
                                onClicked: dialog.projects.selectProject(modelData.path)
                                background: Rectangle {
                                    radius: 5
                                    color: recent.highlighted ? (dialog.colors.themeColor("#123d7a", "#eaf2ff", "#181f27")) : recent.hovered ? (dialog.colors.themeColor("#1a315f", "#f7f9fc", "#151c23")) : "transparent"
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
                                width: parent.width; spacing: 12
                                Label { objectName: "lbl_project_preview_name"; Layout.fillWidth: true; Layout.topMargin: 20; text: dialog.details.name || (dialog.projects.previewBusy ? "正在读取工程…" : "选择一个工程"); elide: Text.ElideRight; font.pixelSize: 24; font.bold: true; color: dialog.colors.ink }
                                Label { Layout.fillWidth: true; visible: text.length > 0; text: dialog.projects.previewError; wrapMode: Text.Wrap; color: "#c65050" }
                                GridLayout {
                                    visible: !!dialog.details.name
                                    Layout.fillWidth: true; Layout.bottomMargin: 18
                                    columns: dialog.compact ? 1 : 2; columnSpacing: 32; rowSpacing: 12
                                    Detail { Layout.fillWidth: true; Layout.preferredWidth: 1; caption: "变电站"; value: dialog.details.station || "" }
                                    Detail { Layout.fillWidth: true; Layout.preferredWidth: 1; caption: "电压等级"; value: dialog.details.voltage || "" }
                                    Detail { Layout.fillWidth: true; Layout.preferredWidth: 1; caption: "对点模式"; value: dialog.details.mode || "" }
                                    Detail { Layout.fillWidth: true; Layout.preferredWidth: 1; caption: "工程目录"; value: dialog.details.path || "" }
                                    Detail { Layout.fillWidth: true; Layout.preferredWidth: 1; caption: "厂商"; value: dialog.details.manufacturers || "" }
                                    Detail { Layout.fillWidth: true; Layout.preferredWidth: 1; caption: "创建时间"; value: dialog.details.createdAt || "" }
                                }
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
                                                    color: dialog.colors.themeColor(["#153d73", "#124851", "#4b3d37", "#343969"][fileRow.index], ["#eef5ff", "#ebfaf5", "#fdf8ee", "#f6f2ff"][fileRow.index], "#181f27")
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
                            Action { objectName: "btn_remove_recent"; text: "从列表移除"; flat: true; enabled: dialog.projects.selectedPath.length > 0 && dialog.imports.accounts.canOperate && !dialog.projects.busy && !dialog.projects.protectsSession; onClicked: dialog.projects.removeRecent(dialog.projects.selectedPath); ToolTip.visible: hovered; ToolTip.text: "仅移除最近工程记录，保留工程文件" }
                            Action { objectName: "btn_edit_selected_project"; text: "编辑"; flat: true; enabled: dialog.projects.canMaintain; onClicked: dialog.projects.prepareEdit(); ToolTip.visible: hovered; ToolTip.text: "编辑工程信息；当前工程须先关闭" }
                            Action { objectName: "btn_delete_selected_project"; text: "删除工程"; flat: true; enabled: dialog.projects.canMaintain; onClicked: dialog.projects.prepareDelete(); ToolTip.visible: hovered; ToolTip.text: "确认后删除整个工程目录；当前工程须先关闭" }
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
                    GridLayout {
                        width: Math.min(parent.width, 1256); x: (parent.width - width) / 2
                        columns: dialog.compact ? 1 : 2; columnSpacing: 26; rowSpacing: 20
                        enabled: !dialog.projects.creating
                        ColumnLayout {
                            Layout.fillWidth: true; Layout.preferredWidth: 820; spacing: 20
                            Label { text: dialog.creationRequiresScd ? "导入 SCD · 确认工程信息" : "确认工程信息 · SCD 可选"; font.bold: true; font.pixelSize: 26; color: dialog.colors.ink }
                            Label { text: "工作模式：" + (dialog.projects.modes[mode.currentIndex]?.name || ""); font.pixelSize: 17; color: dialog.colors.ink }
                            Label { Layout.fillWidth: true; text: dialog.creationRequiresScd ? "先选择 SCD，自动读取站名、说明与厂商，再确认工程名称和保存位置。" : "填写工程名称、变电站和保存位置即可创建。创建后在数据导入页导入主站点表；也可选择 SCD 读取工程信息并导入所选 IED。"; wrapMode: Text.Wrap; color: dialog.colors.muted }
                            RowLayout {
                                Layout.fillWidth: true
                                Ui.Field { objectName: "le_new_project_scd"; colors: dialog.colors; Layout.fillWidth: true; readOnly: true; text: dialog.projects.scdInformation.source || ""; placeholderText: dialog.creationRequiresScd ? "必须选择 SCD 文件" : "SCD 可选，可直接填写下方工程信息"; selectByMouse: true }
                                Action { objectName: "btn_new_project_scd"; text: dialog.projects.scdBusy ? "正在读取…" : "选择 SCD…"; enabled: !dialog.projects.busy; onClicked: { newScdFile.currentFolder = dialog.imports.importFolder; newScdFile.open() } }
                                Action { objectName: "btn_clear_new_project_scd"; text: "清除 SCD"; visible: !dialog.creationRequiresScd && dialog.projects.scdSelected; enabled: !dialog.projects.busy; onClicked: dialog.projects.clearScd() }
                            }
                            Label { Layout.fillWidth: true; visible: text.length > 0; text: dialog.projects.scdError; wrapMode: Text.Wrap; color: "#c65050" }
                            RowLayout {
                                Layout.fillWidth: true
                                visible: dialog.projects.scdReady
                                Label {
                                    Layout.fillWidth: true
                                    text: "已选 " + dialog.selectedIeds.length + " / " + dialog.projects.scdIeds.length
                                          + " 个 IED，约 " + dialog.selectedScdPointCount + " 个点"
                                    color: dialog.colors.ink
                                    wrapMode: Text.Wrap
                                }
                                Action { objectName: "btn_choose_project_ieds"; text: "选择 IED…"; onClicked: scdIedPicker.open() }
                            }
                            GridLayout {
                                Layout.fillWidth: true; columns: 2; rowSpacing: 14; columnSpacing: 20
                                enabled: (dialog.projects.scdReady || !dialog.creationRequiresScd) && !dialog.projects.scdBusy
                                Label { text: "工程名称 *"; color: dialog.colors.ink }
                                Ui.Field { colors: dialog.colors; id: name; objectName: "le_new_project_name"; Layout.fillWidth: true; maximumLength: 120; placeholderText: dialog.creationRequiresScd ? "从 SCD 读取，可修改" : "填写工程名称"; selectByMouse: true }
                                Label { text: "变电站 *"; color: dialog.colors.ink }
                                Ui.Field { colors: dialog.colors; id: station; objectName: "le_new_project_station"; Layout.fillWidth: true; maximumLength: 200; selectByMouse: true }
                                Label { text: "电压等级"; color: dialog.colors.ink }
                                Ui.Field { colors: dialog.colors; id: voltage; objectName: "le_new_project_voltage"; Layout.fillWidth: true; maximumLength: 100; placeholderText: "填写本工程电压等级（可选）" }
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
                            Label { Layout.fillWidth: true; text: dialog.creationRequiresScd || dialog.projects.scdSelected ? "创建时导入勾选的 IED；导入完成后进入工程。其他资料可在数据导入页继续添加。" : "创建后进入数据导入页，导入主站点表并校验后再开始预验收。"; wrapMode: Text.Wrap; color: dialog.colors.muted }
                            Label { Layout.fillWidth: true; visible: dialog.projects.modes[mode.currentIndex].key === "sequence_forwarding"; text: "顺序转发当前提供手动批次。"; wrapMode: Text.Wrap; color: dialog.colors.accent }
                        }
                        Preparation { Layout.fillWidth: true; Layout.preferredWidth: dialog.compact ? 820 : 286; Layout.alignment: Qt.AlignTop }
                    }
                }
            }
        }
    }
    footer: Item {
        implicitHeight: dialog.selectedTab === 1 ? 92 : 0
        visible: dialog.selectedTab === 1
        Rectangle {
            anchors.fill: parent; anchors.margins: 12; anchors.leftMargin: 24; anchors.rightMargin: 24
            radius: 12; color: dialog.colors.surface; border.color: dialog.colors.edge
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 20; anchors.rightMargin: 20; spacing: 12
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Label { Layout.fillWidth: true; text: "已选：" + (dialog.selectedMode.name || ""); color: dialog.colors.ink; font.bold: true; elide: Text.ElideRight }
                    Label { Layout.fillWidth: true; visible: !dialog.compact; text: dialog.creationRequiresScd ? "创建时导入 SCD 并选择 IED，其他资料可在创建后补齐。" : "SCD 可选，可先创建空工程，再导入主站点表。"; color: dialog.colors.muted; font.pixelSize: 12; elide: Text.ElideRight }
                }
                Action { objectName: "btn_confirm_project_mode"; visible: dialog.creationStep === 0; primary: true; text: "下一步 · 确认工程信息"; onClicked: dialog.creationStep = 1 }
                Action { visible: dialog.creationStep === 1; text: "上一步"; enabled: !dialog.projects.creating && !dialog.projects.scdBusy; onClicked: dialog.creationStep = 0 }
                Action { objectName: "btn_create_project"; visible: dialog.creationStep === 1; primary: true; text: dialog.projects.creating ? "正在创建…" : "创建并打开"; enabled: dialog.imports.accounts.canOperate && !dialog.projects.busy && !dialog.imports.busy && (dialog.projects.scdReady ? dialog.selectedIeds.length > 0 : !dialog.creationRequiresScd && !dialog.projects.scdSelected) && name.text.trim().length > 0 && station.text.trim().length > 0; onClicked: { dialog.openingProject = true; dialog.projects.createProject(name.text, station.text, voltage.text, description.text, dialog.projects.modes[mode.currentIndex].key, dialog.selectedIeds) } }
                Action { objectName: "btn_project_close"; text: "取消"; enabled: !dialog.projects.creating && !dialog.imports.busy; onClicked: { dialog.projects.clearScd(); dialog.selectedTab = 0 } }
            }
        }
    }
    FileDialog { id: newScdFile; title: "选择新建工程的 SCD 文件"; nameFilters: ["SCD 文件 (*.scd *.SCD)"]; onAccepted: dialog.projects.prepareScd(selectedFile) }
    FolderDialog { id: parentFolder; title: "选择工程保存目录"; currentFolder: dialog.projects.parentDirectory; onAccepted: dialog.projects.parentDirectory = selectedFolder }
    FolderDialog { id: existingFolder; title: "打开已有工程"; onAccepted: { dialog.openingProject = true; dialog.imports.openProject(selectedFolder) } }
    Ui.ThemedDialog {
        id: scdIedPicker
        colors: dialog.colors
        objectName: "dlg_new_project_ieds"
        property var pendingIeds: []
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(820, parent.width - 32)
        height: Math.min(620, parent.height - 32)
        modal: true
        title: "选择导入的 IED"
        closePolicy: Popup.CloseOnEscape
        onOpened: {
            pendingIeds = dialog.selectedIeds.slice()
            scdIedSearch.text = ""
        }
        contentItem: ColumnLayout {
            spacing: 12
            Label {
                Layout.fillWidth: true
                text: "已选 " + scdIedPicker.pendingIeds.length + " / " + dialog.projects.scdIeds.length
                      + " 个 IED，约 " + scdIedPicker.pendingIeds.reduce((total, index) => total + Number(dialog.projects.scdIeds[index]?.count || 0), 0) + " 个点。"
                color: dialog.colors.ink
            }
            RowLayout {
                Layout.fillWidth: true
                Ui.Field { id: scdIedSearch; colors: dialog.colors; Layout.fillWidth: true; placeholderText: "搜索 IED 名称或描述" }
                Action {
                    objectName: "btn_new_project_toggle_ieds"
                    text: scdIedPicker.pendingIeds.length === dialog.projects.scdIeds.length ? "全不选" : "全选"
                    onClicked: scdIedPicker.pendingIeds = scdIedPicker.pendingIeds.length === dialog.projects.scdIeds.length
                        ? [] : dialog.projects.scdIeds.map((item, index) => index)
                }
            }
            ListView {
                objectName: "lsv_new_project_ieds"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: dialog.projects.scdIeds
                ScrollBar.vertical: Ui.ScrollBar { colors: dialog.colors }
                delegate: Ui.CheckBox {
                    colors: dialog.colors
                    required property int index
                    required property var modelData
                    objectName: "chk_new_project_ied_" + index
                    width: ListView.view.width
                    visible: (modelData.name + modelData.description).toLowerCase().includes(scdIedSearch.text.toLowerCase())
                    height: visible ? implicitHeight : 0
                    text: modelData.name + " · " + modelData.count + " 点  " + modelData.addresses
                    checked: scdIedPicker.pendingIeds.indexOf(index) >= 0
                    ToolTip.visible: hovered
                    ToolTip.text: modelData.description
                    onClicked: {
                        let selected = scdIedPicker.pendingIeds.slice()
                        const position = selected.indexOf(index)
                        if (position < 0) selected.push(index)
                        else selected.splice(position, 1)
                        scdIedPicker.pendingIeds = selected
                    }
                }
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: 72
                TextArea {
                    text: dialog.projects.scdRecognitionSummary
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    color: dialog.colors.muted
                }
            }
        }
        footer: Ui.DialogFooter {
            colors: dialog.colors
            Ui.Button { colors: dialog.colors; objectName: "btn_cancel_new_project_ieds"; text: "取消"; onClicked: scdIedPicker.reject() }
            Ui.Button {
                colors: dialog.colors
                objectName: "btn_confirm_new_project_ieds"
                text: "确定"
                primary: true
                enabled: scdIedPicker.pendingIeds.length > 0
                onClicked: {
                    dialog.selectedIeds = scdIedPicker.pendingIeds.slice()
                    scdIedPicker.accept()
                }
            }
        }
    }
    Ui.ThemedDialog {
        id: editProject
        colors: dialog.colors
        objectName: "dlg_edit_project"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(640, parent.width - 32)
        modal: true
        title: "编辑工程信息"
        closePolicy: dialog.projects.maintaining ? Popup.NoAutoClose : Popup.CloseOnEscape
        onClosed: dialog.projects.cancelMaintenance()
        contentItem: ColumnLayout {
            spacing: 12
            enabled: !dialog.projects.maintaining
            Label { Layout.fillWidth: true; text: dialog.projects.pendingDetails.path || ""; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: dialog.colors.muted }
            Label { Layout.fillWidth: true; text: "保存只修改工程信息，目录和已导入点表保持不变。更换工作模式后，打开工程使用新的工作台。"; wrapMode: Text.Wrap; color: dialog.colors.muted }
            GridLayout {
                columns: 2; Layout.fillWidth: true; columnSpacing: 12; rowSpacing: 12
                Label { text: "工程名称 *"; color: dialog.colors.ink }
                Ui.Field { id: editName; objectName: "le_edit_project_name"; colors: dialog.colors; Layout.fillWidth: true; maximumLength: 120 }
                Label { text: "变电站 *"; color: dialog.colors.ink }
                Ui.Field { id: editStation; objectName: "le_edit_project_station"; colors: dialog.colors; Layout.fillWidth: true; maximumLength: 200 }
                Label { text: "电压等级"; color: dialog.colors.ink }
                Ui.Field { id: editVoltage; objectName: "le_edit_project_voltage"; colors: dialog.colors; Layout.fillWidth: true; maximumLength: 100 }
                Label { text: "工程说明"; color: dialog.colors.ink }
                Ui.Field { id: editDescription; objectName: "le_edit_project_description"; colors: dialog.colors; Layout.fillWidth: true; maximumLength: 2000 }
                Label { text: "工作模式"; color: dialog.colors.ink }
                Ui.Combo { id: editMode; objectName: "cmb_edit_project_mode"; colors: dialog.colors; Layout.fillWidth: true; model: dialog.projects.modes; textRole: "name" }
            }
        }
        footer: Ui.DialogFooter {
            colors: dialog.colors
            Ui.Button { colors: dialog.colors; text: "取消"; enabled: !dialog.projects.maintaining; onClicked: editProject.close() }
            Ui.Button { colors: dialog.colors; objectName: "btn_save_project_edit"; text: dialog.projects.maintaining ? "保存中…" : "保存"; primary: true; enabled: !dialog.projects.maintaining && editName.text.trim().length > 0 && editStation.text.trim().length > 0 && editMode.currentIndex >= 0; onClicked: dialog.projects.saveEdit(editName.text, editStation.text, editVoltage.text, editDescription.text, dialog.projects.modes[editMode.currentIndex].key) }
        }
    }
    Ui.ThemedDialog {
        id: deleteProject
        colors: dialog.colors
        iconText: "!"
        tone: "danger"
        objectName: "dlg_delete_project"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(600, parent.width - 32)
        modal: true
        title: "删除工程"
        closePolicy: dialog.projects.maintaining ? Popup.NoAutoClose : Popup.CloseOnEscape
        onClosed: dialog.projects.cancelMaintenance()
        contentItem: ColumnLayout {
            spacing: 14
            Label { Layout.fillWidth: true; text: "将删除工程“" + (dialog.projects.pendingDetails.name || "") + "”及整个目录内的点表、报告和日志。此操作无法撤销。"; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: dialog.colors.ink }
            Label { Layout.fillWidth: true; text: dialog.projects.pendingDetails.path || ""; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: dialog.colors.muted }
            Label { Layout.fillWidth: true; text: "请输入工程名称确认删除："; color: dialog.colors.ink }
            Ui.Field { id: deleteName; objectName: "le_delete_project_name"; colors: dialog.colors; Layout.fillWidth: true; enabled: !dialog.projects.maintaining; placeholderText: dialog.projects.pendingDetails.name || "" }
        }
        footer: Ui.DialogFooter {
            colors: dialog.colors
            Ui.Button { colors: dialog.colors; text: "取消"; enabled: !dialog.projects.maintaining; onClicked: deleteProject.close() }
            Ui.Button { colors: dialog.colors; objectName: "btn_confirm_project_delete"; text: dialog.projects.maintaining ? "删除中…" : "确认删除整个工程"; enabled: !dialog.projects.maintaining && deleteName.text.length > 0 && deleteName.text === dialog.projects.pendingDetails.name; onClicked: dialog.projects.confirmDelete() }
        }
    }
}
