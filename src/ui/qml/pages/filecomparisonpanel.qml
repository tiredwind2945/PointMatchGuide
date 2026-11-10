import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "controls" as Ui

ScrollView {
    id: viewport
    required property QtObject imports
    required property QtObject colors
    function closeDialogs() {
        file.close()
        save.close()
    }
    contentWidth: availableWidth
    clip: true
    rightPadding: ScrollBar.vertical.visible ? ScrollBar.vertical.width : 0
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: Ui.ScrollBar {
        colors: viewport.colors
    }
    ColumnLayout {
        id: panel
        readonly property QtObject imports: viewport.imports
        readonly property QtObject colors: viewport.colors
        width: viewport.availableWidth
        height: Math.max(implicitHeight, viewport.availableHeight)
        readonly property QtObject state: imports.fileComparison
        property bool selectOld: true
        function versions() {
            return state.versions.filter(f => Number(f.file_type) === (mode.currentIndex === 2 ? 4 : mode.currentIndex + 1)).map(f
                                                                                                             => ({
                                                                                                                     text: "版本 "
                                                                                                                           + f.version
                                                                                                                           + " · " + f.file_name,
                                                                                                                     path: f.file_path
                                                                                                                 }));
        }
        RowLayout {
            Ui.Combo {
                id: mode
                colors: panel.colors
                model: ["SCD 比较", "RCD 比较", "监控信息表比较"]
                enabled: !panel.state.busy
            }
            Label {
                Layout.fillWidth: true
                text: "按 Reference（SCD）或类型与点号（RCD）比较，逐字段展示差异。"
                wrapMode: Text.Wrap
                color: panel.colors.muted
            }
        }
        GridLayout {
            columns: 3
            Layout.fillWidth: true
            Label {
                text: "旧文件"
                color: panel.colors.ink
            }
            Ui.Field {
                id: oldPath
                colors: panel.colors
                Layout.fillWidth: true
                enabled: !panel.state.busy
                placeholderText: "本地路径，或选择工程版本"
            }
            Ui.Button {
                colors: panel.colors
                text: "浏览"
                enabled: !panel.state.busy
                onClicked: {
                    panel.selectOld = true;
                    file.open();
                }
            }
            Label {
                text: "旧版本"
                color: panel.colors.ink
            }
            Ui.Combo {
                colors: panel.colors
                Layout.fillWidth: true
                model: panel.versions()
                textRole: "text"
                enabled: !panel.state.busy
                onActivated: oldPath.text = model[currentIndex].path
            }
            Item {}
            Label {
                text: "新文件"
                color: panel.colors.ink
            }
            Ui.Field {
                id: newPath
                colors: panel.colors
                Layout.fillWidth: true
                enabled: !panel.state.busy
                placeholderText: "本地路径，或选择工程版本"
            }
            Ui.Button {
                colors: panel.colors
                text: "浏览"
                enabled: !panel.state.busy
                onClicked: {
                    panel.selectOld = false;
                    file.open();
                }
            }
            Label {
                text: "新版本"
                color: panel.colors.ink
            }
            Ui.Combo {
                colors: panel.colors
                Layout.fillWidth: true
                model: panel.versions()
                textRole: "text"
                enabled: !panel.state.busy
                onActivated: newPath.text = model[currentIndex].path
            }
            Item {}
        }
        RowLayout {
            Ui.Button {
                colors: panel.colors
                objectName: "btn_file_compare"
                text: "开始比较"
                primary: true
                enabled: !panel.state.busy
                onClicked: panel.state.comparePaths(mode.currentIndex + 1, oldPath.text,
                                                    newPath.text)
            }
            Ui.Field {
                colors: panel.colors
                Layout.fillWidth: true
                placeholderText: "搜索差异"
                onTextEdited: panel.state.filter(text)
            }
            Ui.Button {
                colors: panel.colors
                text: "导出完整差异"
                enabled: panel.state.canExport
                onClicked: save.open()
            }
        }
        Label {
            Layout.fillWidth: true; wrapMode: Text.Wrap; color: panel.colors.ink
            text: panel.state.reacceptance.length ? "需重验清单（保守覆盖当前已通过点）：\n" + panel.state.reacceptance.slice(0,100).map(p => p.pointNo + " · " + p.name + " · " + p.reason).join("\n") + (panel.state.reacceptance.length > 100 ? "\n仅显示前 100 项，完整清单随差异导出。" : "") : ""
            visible: panel.state.reacceptance.length > 0
        }
        RowLayout {
            Ui.Button { colors: panel.colors; objectName: "btn_retest_refresh"; text: "刷新重验任务"; enabled: !panel.state.busy; onClicked: panel.state.reload() }
            Label { text: "新版本导入后自动建单，重新验收后刷新查看结果。"; color: panel.colors.ink }
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: 140
            visible: panel.state.retestTasks.length > 0
            TextArea {
                background: Rectangle { color: "transparent" }
                objectName: "txb_retest_tasks"
                readOnly: true
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.Wrap
                color: panel.colors.ink
                text: "版本重验任务（完整清单可导出）：\n" + panel.state.retestTasks.slice(0,100).map(p => "#" + p.id + " · 文件#" + p.fileId + " · " + p.source + "/" + p.type + " IOA " + p.ioa + " · " + p.name + " · " + ({PENDING:"待重验",PASS:"已完成",FAIL:"重验未通过"}[p.status] || p.status)).join("\n")
            }
        }
        Ui.ValueTable {
            colors: panel.colors
            tableModel: panel.state.table
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 160
            widths: [80, 240, 80, 100, 270, 270]
            onRowClicked: function (row, column) {
                panel.state.showDetails(row);
            }
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: 100
            TextArea {
                background: Rectangle { color: "transparent" }
                text: panel.state.detail
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                color: panel.colors.ink
            }
        }
        Label {
            Layout.fillWidth: true
            text: panel.state.message
            color: panel.colors.accent
            wrapMode: Text.Wrap
        }
        FileDialog {
            id: file
            title: "选择工程对比文件"
            nameFilters: mode.currentIndex === 0 ? ["SCD (*.scd *.xml)"] : mode.currentIndex === 1 ? ["RCD (*.rcd *.txt *.xml)"] : ["Excel (*.xls *.xlsx)"]
            onAccepted: panel.selectOld ? oldPath.text = String(selectedFile) : newPath.text = String(
                                              selectedFile)

        }
        FileDialog {
            id: save
            title: "导出文件差异"
            fileMode: FileDialog.SaveFile
            nameFilters: ["Excel (*.xlsx)"]
            onAccepted: panel.state.exportReport(selectedFile)
        }
    }
}
