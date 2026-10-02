import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls" as Ui

ColumnLayout {
    id: panel
    required property QtObject imports
    required property QtObject workflow
    required property QtObject colors
    readonly property QtObject state: imports.preAcceptance
    spacing: 8
    RowLayout {
        Ui.Button {
            colors: panel.colors
            objectName: "btn_preacceptance_start"
            text: "开始预验收"
            primary: true
            enabled: panel.state.canStart
            onClicked: panel.state.start()
        }
        Ui.Button {
            colors: panel.colors
            text: panel.state.persistenceFailed ? "重试保存" : "结束本轮"
            enabled: panel.state.active
            onClicked: panel.state.persistenceFailed ? panel.state.retrySave() : endRun.open()
        }
        Ui.Button {
            colors: panel.colors
            text: "刷新基准"
            enabled: !panel.state.busy
            onClicked: panel.state.reload()
        }
        Item {
            Layout.fillWidth: true
        }
        Ui.Button {
            colors: panel.colors
            text: "查看验收报告"
            enabled: panel.workflow.navigation[4].available
            onClicked: panel.workflow.currentPage = 4
        }
    }
    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: "以工程主站点表为基准。现场人员核对实际装置和后台后人工确认；接收值、命令回执均不自动判为通过。本结果不代表外部调度主站正式验收。"
        color: panel.colors.muted
    }
    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: panel.state.counts
        color: panel.colors.ink
    }
    RowLayout {
        Ui.Combo {
            id: type
            colors: panel.colors
            model: ["全部类型", "遥信", "遥测", "遥控", "遥调"]
            onActivated: panel.state.filter(currentIndex, search.text, issues.checked)
        }
        Ui.Field {
            id: search
            colors: panel.colors
            Layout.fillWidth: true
            placeholderText: "搜索 IOA、主站点名、确认人和说明"
            onTextEdited: panel.state.filter(type.currentIndex, text, issues.checked)
        }
        Ui.CheckBox {
            id: issues
            colors: panel.colors
            text: "仅看异常"
            onClicked: panel.state.filter(type.currentIndex, search.text, checked)
        }
    }
    Ui.ValueTable {
        colors: panel.colors
        tableModel: panel.state.table
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 180
        widths: [80, 85, 240, 130, 120, 210, 90, 120, 260, 120, 210]
        onRowClicked: function (row, column) {
            panel.state.select(row);
        }
    }
    RowLayout {
        Label {
            Layout.fillWidth: true
            text: panel.state.selection.known ? panel.state.selection.name + " · IOA "
                                                + panel.state.selection.ioa : "请选择基准表中的点"
            elide: Text.ElideRight
            color: panel.colors.ink
        }
        Ui.Combo {
            id: status
            colors: panel.colors
            model: ["通过", "失败", "未测"]
            enabled: panel.state.canConfirm
        }
        Ui.Button {
            colors: panel.colors
            objectName: "btn_preacceptance_confirm"
            text: "保存人工确认"
            enabled: panel.state.canConfirm
            onClicked: panel.state.confirm(["PASS", "FAIL", "UNTESTED"][status.currentIndex], note.text)
        }
    }
    Ui.Field {
        id: note
        colors: panel.colors
        Layout.fillWidth: true
        placeholderText: "填写现场核对说明（通过或失败必填）"
        enabled: panel.state.active && !panel.state.persistenceFailed
    }
    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: panel.state.message
        color: panel.colors.accent
    }
    Dialog {
        id: endRun
        parent: Overlay.overlay
        anchors.centerIn: parent
        title: "结束本轮预验收"
        modal: true
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(520, panel.width)
        contentItem: Label {
            text: "结束后保留已接收及人工确认记录，未确认点仍为未测。"
            wrapMode: Text.Wrap
        }
        onAccepted: panel.state.finish()
    }
}
