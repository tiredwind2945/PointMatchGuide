import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls" as Ui

ScrollView {
    id: viewport
    required property QtObject imports
    required property QtObject colors
    readonly property bool confirmationOpen: reset.visible || confirm.visible
    function closeDialogs() { reset.close(); confirm.close() }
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
        readonly property QtObject state: imports.mappings
        function indexOf(items, id) {
            for (let i = 0; i < items.length; ++i)
                if (items[i].id === id)
                    return i;
            return 0;
        }
        spacing: 8
        RowLayout {
            Ui.Field {
                colors: panel.colors
                Layout.fillWidth: true
                placeholderText: "搜索映射、RCD、主站、引用"
                onTextEdited: panel.state.filter(text)
            }
            Ui.Button {
                colors: panel.colors
                text: "刷新"
                enabled: !panel.state.busy
                onClicked: panel.state.reload()
            }
            Ui.Button {
                colors: panel.colors
                text: "新建映射"
                enabled: panel.state.editable
                onClicked: panel.state.newMapping()
            }
        }
        Label {
            text: "选择一行编辑关联；RCD 为必选核心点。关联变化会撤销人工确认及旧的最近测试结果，历史验收记录保留。"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: panel.colors.muted
        }
        Ui.ValueTable {
            colors: panel.colors
            tableModel: panel.state.table
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 150
            widths: [80, 75, 90, 210, 260, 220, 90, 90, 120, 220]
            onRowClicked: function (row, column) {
                panel.state.select(row);
            }
        }
        GridLayout {
            columns: 2
            Layout.fillWidth: true
            Label {
                text: "RCD 核心点"
                color: panel.colors.ink
            }
            Ui.Combo {
                id: rcd
                colors: panel.colors
                objectName: "cmb_mapping_rcd"
                Layout.fillWidth: true
                model: panel.state.rcdPoints
                textRole: "text"
                valueRole: "id"
                currentIndex: panel.indexOf(model, panel.state.selection.rcdId)
                enabled: panel.state.editable
            }
            Label {
                text: "SCD 关联"
                color: panel.colors.ink
            }
            Ui.Combo {
                id: scd
                colors: panel.colors
                Layout.fillWidth: true
                model: panel.state.scdPoints
                textRole: "text"
                valueRole: "id"
                currentIndex: panel.indexOf(model, panel.state.selection.scdId)
                enabled: panel.state.editable
            }
            Label {
                text: "主站关联"
                color: panel.colors.ink
            }
            Ui.Combo {
                id: master
                colors: panel.colors
                Layout.fillWidth: true
                model: panel.state.masterPoints
                textRole: "text"
                valueRole: "id"
                currentIndex: panel.indexOf(model, panel.state.selection.masterId)
                enabled: panel.state.editable
            }
            Label {
                text: "备注"
                color: panel.colors.ink
            }
            Ui.Field {
                id: notes
                colors: panel.colors
                objectName: "le_mapping_notes"
                Layout.fillWidth: true
                text: panel.state.selection.notes || ""
                enabled: panel.state.editable
            }
        }
        RowLayout {
            Ui.Button {
                colors: panel.colors
                objectName: "btn_mapping_save"
                text: "保存关联"
                primary: true
                enabled: panel.state.editable
                onClicked: panel.state.save(rcd.currentValue || 0, scd.currentValue || 0, master.currentValue
                                            || 0, notes.text)
            }
            Ui.Button {
                colors: panel.colors
                objectName: "btn_mapping_reset"
                text: "重置关联"
                enabled: panel.state.editable && panel.state.selection.id > 0
                onClicked: reset.open()
            }
            Ui.Button {
                colors: panel.colors
                text: panel.state.selection.confirmed ? "取消人工确认" : "人工确认已匹配"
                enabled: panel.state.editable && panel.state.selection.id > 0
                onClicked: confirm.open()
            }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: panel.state.message
            color: panel.colors.accent
        }
        Ui.PromptDialog {
            id: reset
            objectName: "dlg_mapping_reset"
            colors: panel.colors
            parent: Overlay.overlay
            anchors.centerIn: parent
            modal: true
            title: "重置映射"
            tone: "danger"
            iconText: "!"
            message: "清除 SCD、主站关联并恢复为未映射？历史验收记录仍保留。"
            acceptText: "重置映射"
            width: Math.min(520, panel.width)
            onAccepted: panel.state.reset()
        }
        Ui.PromptDialog {
            id: confirm
            colors: panel.colors
            parent: Overlay.overlay
            anchors.centerIn: parent
            modal: true
            title: panel.state.selection.confirmed ? "取消人工确认" : "人工确认已匹配"
            iconText: "i"
            message: "请核对实际关联。此操作只改变静态一致性的人工确认标记，不代表动态验收通过。"
            acceptText: panel.state.selection.confirmed ? "取消确认" : "人工确认"
            width: Math.min(520, panel.width)
            onAccepted: panel.state.confirm(!panel.state.selection.confirmed)
        }
    }
}
