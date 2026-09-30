import QtQuick
import "controls" as Ui
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

Dialog {
    id: dialog
    objectName: "dlg_log_export"
    required property QtObject state
    required property QtObject colors
    property string projectDirectory: ""
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(1000, parent.width - 48)
    height: Math.min(760, parent.height - 48)
    title: "导出日志"
    modal: true
    closePolicy: state.busy ? Popup.NoAutoClose : Popup.CloseOnEscape
    background: Rectangle { color: dialog.colors.surface; radius: 8; border.color: dialog.colors.edge }
    function showForProject(directory) {
        if (state.busy) return
        projectDirectory = directory
        open()
        refreshFiles()
    }
    function refreshFiles() { state.refresh(projectDirectory, from.text, to.text) }
    footer: DialogButtonBox {
        Ui.Button { colors: dialog.colors; text: "关闭"; enabled: !dialog.state.busy; DialogButtonBox.buttonRole: DialogButtonBox.RejectRole; onClicked: dialog.close() }
    }
    FileDialog {
        id: destination
        title: "保存 ZIP 日志包"
        fileMode: FileDialog.SaveFile
        defaultSuffix: "zip"
        nameFilters: ["ZIP 日志包 (*.zip)"]
        onAccepted: dialog.state.save(selectedFile)
    }
    contentItem: ColumnLayout {
        spacing: 14
        Label { Layout.fillWidth: true; text: "选择已落盘的系统、通信或性能日志。global 为软件日志，project 为当前工程日志。"; color: dialog.colors.muted; wrapMode: Text.Wrap }
        RowLayout {
            enabled: !dialog.state.busy
            Label { text: "日期"; color: dialog.colors.ink }
            Ui.Field { colors: dialog.colors; id: from; objectName: "le_log_export_from"; text: Qt.formatDate(new Date(), "yyyy-MM-dd"); placeholderText: "YYYY-MM-DD"; Layout.preferredWidth: 145; color: dialog.colors.ink; onTextEdited: dialog.state.invalidate() }
            Label { text: "至"; color: dialog.colors.muted }
            Ui.Field { colors: dialog.colors; id: to; objectName: "le_log_export_to"; text: Qt.formatDate(new Date(), "yyyy-MM-dd"); placeholderText: "YYYY-MM-DD"; Layout.preferredWidth: 145; color: dialog.colors.ink; onTextEdited: dialog.state.invalidate() }
            Ui.Button { colors: dialog.colors; objectName: "btn_log_export_refresh"; text: "刷新列表"; onClicked: dialog.refreshFiles() }
            Item { Layout.fillWidth: true }
            Ui.Button { colors: dialog.colors; objectName: "btn_log_export_toggle"; text: dialog.state.files.length > 0 && dialog.state.selectedCount === dialog.state.files.length ? "全不选" : "全选"; enabled: dialog.state.files.length > 0; onClicked: dialog.state.toggleAll() }
        }
        Label { Layout.fillWidth: true; text: dialog.state.scope; textFormat: Text.PlainText; elide: Text.ElideMiddle; color: dialog.colors.muted }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: dialog.colors.edge }
        ListView {
            id: files
            Layout.fillWidth: true; Layout.fillHeight: true; clip: true
            model: dialog.state.files
            enabled: !dialog.state.busy
            ScrollBar.vertical: Ui.ScrollBar { colors: dialog.colors }
            delegate: Ui.CheckBox { colors: dialog.colors;
                required property var modelData
                required property int index
                width: files.width
                text: modelData.path + "   ·   " + Math.ceil(modelData.bytes / 1024) + " KiB"
                checked: modelData.selected
                onClicked: dialog.state.select(index, checked)
            }
            Label { anchors.centerIn: parent; visible: files.count === 0 && !dialog.state.busy; text: "此日期范围没有可导出的日志"; color: dialog.colors.muted }
        }
        Label { Layout.fillWidth: true; text: dialog.state.message; textFormat: Text.PlainText; color: dialog.colors.accent; wrapMode: Text.Wrap }
        RowLayout {
            BusyIndicator { running: dialog.state.busy; visible: running; Layout.preferredWidth: 28; Layout.preferredHeight: 28 }
            Label { text: "已选 " + dialog.state.selectedCount + " 个文件 · " + (dialog.state.selectedBytes / 1048576).toFixed(2) + " MiB"; color: dialog.colors.ink }
            Item { Layout.fillWidth: true }
            Ui.Button { colors: dialog.colors; objectName: "btn_log_export_save"; text: "保存 ZIP…"; enabled: !dialog.state.busy && dialog.state.selectedCount > 0; onClicked: destination.open() }
        }
        Label { Layout.fillWidth: true; text: "每次最多 512 个文件、64 MiB 原始内容。只读取刷新时记录的文件长度；未落盘及之后追加的日志不包含在此包中。"; color: dialog.colors.muted; wrapMode: Text.Wrap; font.pixelSize: 12 }
    }
}
