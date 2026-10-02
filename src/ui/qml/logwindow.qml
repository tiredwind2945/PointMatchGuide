import QtQuick
import "controls" as Ui
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "dlg_application_logs"
    required property QtObject state
    required property QtObject colors
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(1360, parent.width - 48)
    height: Math.min(800, parent.height - 48)
    title: "运行日志"
    footer: DialogButtonBox { Ui.Button { colors: dialog.colors; text: "关闭"; DialogButtonBox.buttonRole: DialogButtonBox.RejectRole; onClicked: dialog.close() } }
    closePolicy: Popup.CloseOnEscape
    background: Rectangle { color: dialog.colors.surface; radius: 8; border.color: dialog.colors.edge }
    function applyFilter() { state.filter(level.currentIndex - 1, category.text, search.text) }
    contentItem: ColumnLayout {
        spacing: 14
        Label {
            Layout.fillWidth: true
            text: dialog.state.available ? "本次运行最近 2000 条系统日志；落盘日志保存在全局／工程日志目录，报文和性能日志单独记录。" : "日志服务未启动。"
            color: dialog.colors.muted; wrapMode: Text.Wrap
        }
        RowLayout {
            Ui.Combo { colors: dialog.colors; id: level; objectName: "cmb_log_level"; model: ["全部级别", "Debug", "Info", "Warning", "Error"]; onActivated: dialog.applyFilter(); Layout.preferredWidth: 130 }
            Ui.Field { colors: dialog.colors; id: category; objectName: "le_log_category"; placeholderText: "筛选模块"; color: dialog.colors.ink; placeholderTextColor: dialog.colors.muted; onTextChanged: dialog.applyFilter(); Layout.preferredWidth: 160 }
            Ui.Field { colors: dialog.colors; id: search; objectName: "le_log_search"; placeholderText: "搜索日志内容"; color: dialog.colors.ink; placeholderTextColor: dialog.colors.muted; onTextChanged: dialog.applyFilter(); Layout.fillWidth: true }
            Ui.CheckBox { colors: dialog.colors; id: follow; text: "跟随最新"; checked: true }
        }
        RowLayout {
            Label { text: "显示 " + dialog.state.visibleCount + " / " + dialog.state.count + " 条" + (dialog.state.dropped ? " · 已淘汰 " + dialog.state.dropped + " 条" : ""); color: dialog.colors.muted }
            Item { Layout.fillWidth: true }
            Ui.Button { colors: dialog.colors; objectName: "btn_log_copy"; text: "复制筛选结果"; enabled: dialog.state.visibleCount > 0; onClicked: dialog.state.copyVisible() }
            Ui.Button { colors: dialog.colors; objectName: "btn_log_clear"; text: "清空视图"; enabled: dialog.state.count > 0; onClicked: dialog.state.clear() }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: dialog.colors.edge }
        RowLayout {
            Layout.fillWidth: true; Layout.leftMargin: 8; Layout.rightMargin: 8; spacing: 12
            Label { text: "记录时间"; Layout.preferredWidth: 200; color: dialog.colors.muted }
            Label { text: "级别"; Layout.preferredWidth: 65; color: dialog.colors.muted }
            Label { text: "模块"; Layout.preferredWidth: 170; color: dialog.colors.muted }
            Label { text: "内容"; Layout.fillWidth: true; color: dialog.colors.muted }
        }
        ListView {
            id: records
            Layout.fillWidth: true; Layout.fillHeight: true; clip: true
            model: dialog.state.table
            ScrollBar.vertical: Ui.ScrollBar { colors: dialog.colors }
            onCountChanged: if (dialog.visible && follow.checked) Qt.callLater(positionViewAtEnd)
            delegate: Rectangle {
                id: entry
                required property int index
                required property string recordedAt
                required property int severity
                required property string category
                required property string message
                width: records.width
                implicitHeight: row.implicitHeight + 16
                color: index % 2 ? dialog.colors.surface : dialog.colors.color
                RowLayout {
                    id: row
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: 8 }
                    spacing: 12
                    Label { text: entry.recordedAt; Layout.preferredWidth: 200; Layout.alignment: Qt.AlignTop; color: dialog.colors.muted; font.pixelSize: 12 }
                    Label { text: ["Debug", "Info", "Warning", "Error"][entry.severity]; Layout.preferredWidth: 65; Layout.alignment: Qt.AlignTop; color: entry.severity >= 2 ? (dialog.colors.themeColor("#ffd082", "#a44816", "#ffba8c")) : dialog.colors.ink }
                    Label { text: entry.category; Layout.preferredWidth: 170; Layout.alignment: Qt.AlignTop; elide: Text.ElideRight; color: dialog.colors.muted }
                    TextArea { text: entry.message; readOnly: true; selectByMouse: true; textFormat: TextEdit.PlainText; wrapMode: TextEdit.Wrap; padding: 0; background: null; Layout.fillWidth: true; color: dialog.colors.ink }
                }
            }
            Label { anchors.centerIn: parent; visible: records.count === 0; text: dialog.state.count ? "没有符合筛选条件的日志" : "暂无运行日志"; color: dialog.colors.muted }
        }
        Label { text: "清空只影响显示，不删除日志文件。可选择内容复制。"; color: dialog.colors.muted; font.pixelSize: 12 }
    }
    onOpened: if (follow.checked) records.positionViewAtEnd()
}
