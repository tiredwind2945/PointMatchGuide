import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import "controls" as Ui

ColumnLayout {
    id: panel
    objectName: "grp_log_export"
    required property QtObject state
    required property QtObject colors
    property bool csv: false
    property string projectDirectory: ""
    signal backRequested()
    spacing: 14
    function showForProject(directory) {
        if (state.busy) return
        projectDirectory = directory
        global.checked = true; project.checked = directory.length > 0
        refreshFiles()
    }
    function refreshFiles() { state.refresh(projectDirectory, from.text, to.text, global.checked, project.checked) }
    FileDialog {
        id: destination
        title: panel.csv ? "保存当前筛选 CSV" : "保存 ZIP 日志包"
        fileMode: FileDialog.SaveFile
        defaultSuffix: panel.csv ? "csv" : "zip"
        nameFilters: panel.csv ? ["CSV 日志 (*.csv)"] : ["ZIP 日志包 (*.zip)"]
        onAccepted: { if (panel.csv) panel.state.saveCsv(selectedFile); else panel.state.save(selectedFile) }
    }
    RowLayout {
        Layout.fillWidth: true
        Ui.Button { colors: panel.colors; objectName: "btn_log_export_back"; text: "‹ 返回日志"; enabled: !panel.state.busy; onClicked: panel.backRequested() }
        Label { text: panel.csv ? "导出当前筛选（CSV）" : "打包日志文件（ZIP）"; color: panel.colors.ink; font.pixelSize: 18; font.bold: true; Layout.fillWidth: true }
    }
    Label {
        Layout.fillWidth: true; wrapMode: Text.Wrap; color: panel.colors.muted; font.pixelSize: 13
        text: panel.csv ? "本次导出已冻结的筛选记录，包含完整内容与原始报文；预览仅展示前 5 条。"
            : "按日期选择已落盘的系统、报文和性能日志，默认全部选中。"
    }
    RowLayout {
        visible: !panel.csv; enabled: !panel.state.busy; Layout.fillWidth: true
        Label { text: "日期"; color: panel.colors.ink }
        Ui.Field { colors: panel.colors; id: from; objectName: "le_log_export_from"; text: Qt.formatDate(new Date(), "yyyy-MM-dd"); Layout.preferredWidth: 142; onTextEdited: panel.state.invalidate() }
        Label { text: "至"; color: panel.colors.muted }
        Ui.Field { colors: panel.colors; id: to; objectName: "le_log_export_to"; text: Qt.formatDate(new Date(), "yyyy-MM-dd"); Layout.preferredWidth: 142; onTextEdited: panel.state.invalidate() }
        Ui.CheckBox { id: global; colors: panel.colors; text: "全局"; checked: true; onClicked: panel.state.invalidate() }
        Ui.CheckBox { id: project; colors: panel.colors; text: "工程"; enabled: panel.projectDirectory.length > 0; onClicked: panel.state.invalidate() }
        Item { Layout.fillWidth: true }
        Ui.Button { colors: panel.colors; objectName: "btn_log_export_refresh"; text: "刷新列表"; onClicked: panel.refreshFiles() }
    }
    Label {
        Layout.fillWidth: true; text: panel.csv ? panel.state.csvScope : panel.state.scope
        textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere; color: panel.colors.muted; font.pixelSize: 12
    }
    RowLayout {
        visible: !panel.csv; Layout.fillWidth: true
        Label { text: "日志文件 · " + panel.state.files.length + " 个"; font.bold: true; color: panel.colors.ink; Layout.fillWidth: true }
        Ui.Button { colors: panel.colors; objectName: "btn_log_export_toggle"; text: panel.state.files.length > 0 && panel.state.selectedCount === panel.state.files.length ? "全不选" : "全选"; enabled: !panel.state.busy && panel.state.files.length > 0; onClicked: panel.state.toggleAll() }
    }
    Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: panel.colors.edge }
    ListView {
        id: files
        visible: !panel.csv; Layout.fillWidth: true; Layout.fillHeight: true; clip: true
        model: panel.state.files; enabled: !panel.state.busy
        ScrollBar.vertical: Ui.ScrollBar { colors: panel.colors }
        delegate: Rectangle {
            required property var modelData
            required property int index
            width: files.width; height: 48; color: index % 2 ? panel.colors.color : panel.colors.surface
            RowLayout {
                anchors.fill: parent; anchors.margins: 8
                Ui.CheckBox { colors: panel.colors; checked: modelData.selected; Accessible.name: modelData.path; onClicked: panel.state.select(index, checked) }
                Label { Layout.preferredWidth: 50; text: modelData.typeName; color: panel.colors.accent; font.pixelSize: 12 }
                Label { Layout.fillWidth: true; text: modelData.path; textFormat: Text.PlainText; elide: Text.ElideMiddle; color: panel.colors.ink; font.pixelSize: 13 }
                Label { Layout.preferredWidth: 85; text: Math.ceil(modelData.bytes / 1024) + " KiB"; horizontalAlignment: Text.AlignRight; color: panel.colors.muted; font.pixelSize: 12 }
            }
        }
        Label { anchors.centerIn: parent; visible: files.count === 0 && !panel.state.busy; text: "此范围没有可导出的日志，请调整后刷新"; color: panel.colors.muted }
    }
    ListView {
        visible: panel.csv; Layout.fillWidth: true; Layout.fillHeight: true; clip: true
        model: panel.state.csvPreview
        ScrollBar.vertical: Ui.ScrollBar { colors: panel.colors }
        delegate: Rectangle {
            required property var modelData
            width: ListView.view.width; height: preview.implicitHeight + 24; color: panel.colors.color
            ColumnLayout {
                id: preview; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 12
                Label { text: modelData.recordedAt + " · " + modelData.typeName + " · " + modelData.category; color: panel.colors.muted; font.pixelSize: 12; textFormat: Text.PlainText; Layout.fillWidth: true; elide: Text.ElideRight }
                Label { text: modelData.message.substring(0, 400); color: panel.colors.ink; font.pixelSize: 13; textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere; maximumLineCount: 3; elide: Text.ElideRight; Layout.fillWidth: true }
            }
        }
    }
    Label { Layout.fillWidth: true; text: panel.state.message; textFormat: Text.PlainText; color: panel.colors.accent; wrapMode: Text.Wrap; font.pixelSize: 13 }
    RowLayout {
        Layout.fillWidth: true
        BusyIndicator { running: panel.state.busy; visible: running; Layout.preferredWidth: 28; Layout.preferredHeight: 28 }
        Label { text: panel.csv ? "已冻结 " + panel.state.csvCount + " 条记录" : "已选 " + panel.state.selectedCount + " 个文件 · " + (panel.state.selectedBytes / 1048576).toFixed(2) + " MiB"; color: panel.colors.ink; Layout.fillWidth: true }
        Ui.Button { colors: panel.colors; objectName: "btn_log_export_save"; primary: true; text: panel.csv ? "保存 CSV…" : "保存 ZIP…"; enabled: !panel.state.busy && (panel.csv ? panel.state.csvCount > 0 : panel.state.selectedCount > 0); onClicked: destination.open() }
    }
    Label {
        Layout.fillWidth: true; wrapMode: Text.Wrap; color: panel.colors.muted; font.pixelSize: 12
        text: panel.csv ? "UTF-8（含 BOM），正确保留逗号、引号和换行；内容超长时明确标记截断。"
            : "每次最多 512 个文件、64 MiB 原始内容。读取刷新时的文件长度，不包含尚未落盘或随后追加的记录。"
    }
}
