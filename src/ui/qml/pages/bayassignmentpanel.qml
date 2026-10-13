import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls" as Ui

ColumnLayout {
    id: panel
    required property QtObject imports
    required property QtObject colors
    readonly property QtObject state: imports.bays
    spacing: 10
    RowLayout {
        Layout.fillWidth: true
        Label { text: "点表"; color: panel.colors.ink }
        Ui.Combo {
            objectName: "cmb_bay_source"; colors: panel.colors
            model: ["RCD 点表", "主站点表"]; currentIndex: panel.state.source - 1
            enabled: !panel.state.busy
            onActivated: panel.state.setSource(currentIndex + 1)
        }
        Ui.Field {
            objectName: "le_bay_search"; colors: panel.colors; Layout.fillWidth: true
            placeholderText: "搜索点名、点号、间隔"
            onTextEdited: panel.state.filter(text)
        }
        Ui.Button { colors: panel.colors; text: "刷新"; enabled: !panel.state.busy; onClicked: panel.state.reload() }
    }
    Label {
        Layout.fillWidth: true; wrapMode: Text.Wrap; color: panel.colors.muted
        text: "主站点表导入已有的间隔列。RCD 可显式维护归属，或继承唯一关联主站点的间隔；清除 RCD 显式归属后可恢复继承。点击行勾选点位，搜索前的勾选仍保留。"
    }
    RowLayout {
        Layout.fillWidth: true
        Ui.Button { colors: panel.colors; objectName: "btn_bay_select_visible"; text: "勾选可见点"; enabled: panel.state.editable; onClicked: panel.state.selectVisible(true) }
        Ui.Button { colors: panel.colors; text: "清除全部勾选"; enabled: panel.state.editable; onClicked: panel.state.clearSelection() }
        Label { color: panel.colors.ink; text: "可见 " + panel.state.visibleCount + " 点 · 已选 " + panel.state.selectedCount + " 点（含隐藏点）" }
        Item { Layout.fillWidth: true }
    }
    Ui.ValueTable {
        objectName: "tbv_bay_points"; colors: panel.colors; tableModel: panel.state.table
        Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 180
        widths: [60,70,80,85,260,190,130]
        onRowClicked: function(row, column) { panel.state.toggle(row) }
    }
    RowLayout {
        Layout.fillWidth: true
        Ui.Combo {
            id: bay; objectName: "cmb_bay_assignment"; colors: panel.colors
            Layout.fillWidth: true; model: panel.state.bays; textRole: "name"; valueRole: "id"
            enabled: panel.state.editable
        }
        Ui.Button {
            objectName: "btn_bay_assign"; colors: panel.colors; text: "保存所选点归属"; primary: true
            enabled: panel.state.editable && panel.state.selectedCount > 0
            onClicked: panel.state.assign(bay.currentValue || 0)
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Ui.Field { id: fullName; objectName: "le_bay_name"; colors: panel.colors; Layout.fillWidth: true; placeholderText: "新间隔完整名称，例如 110kV 甲线"; enabled: panel.state.editable }
        Ui.Button { objectName: "btn_bay_create"; colors: panel.colors; text: "新增间隔"; enabled: panel.state.editable; onClicked: panel.state.create(fullName.text) }
    }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: panel.state.message; color: panel.colors.accent }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "维护间隔须先结束通信及验收。间隔筛选只改变表格显示；执行仍以明确范围和勾选为准。历史批次保存原间隔归属。"; color: panel.colors.muted }
}
