import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls" as Ui
ScrollView {
    id: viewport
    required property QtObject imports
    required property QtObject workflow
    required property QtObject colors
    contentWidth: availableWidth
    clip: true
    ScrollBar.vertical: Ui.ScrollBar { colors: viewport.colors; parent: viewport; anchors.right: parent.right }
ColumnLayout {
    id: page
    width: viewport.availableWidth
    height: Math.max(720,viewport.availableHeight)
    readonly property QtObject imports: viewport.imports
    readonly property QtObject workflow: viewport.workflow
    readonly property QtObject colors: viewport.colors
    readonly property QtObject state: imports.sequenceManual
    property int pointType: 1
    Component.onCompleted: applyFilter()
    spacing: viewport.availableHeight < 650 ? 8 : 16
    function applyFilter() { state.filter(pointType,search.text,failures.checked) }
    RowLayout {
        Layout.fillWidth: true
        Label { text: "顺序转发 · 手动批次"; font.pixelSize: 20; font.bold: true; color: page.colors.ink; Layout.fillWidth: true }
        Ui.Button { colors: page.colors; text: "通道配置"; onClicked: page.workflow.currentPage=2 }
        Ui.Button { colors: page.colors; text: "刷新点表"; enabled: !page.state.busy; onClicked: page.state.reload() }
    }
    RowLayout {
        Layout.fillWidth: true
        Ui.Button { colors: page.colors; objectName: "btn_sequence_manual_session"; text: page.state.active ? "结束转发并生成报告" : "开始手动转发"; primary: true; enabled: page.state.active ? !page.state.sending && page.imports.accounts.canOperate : page.state.canStart; onClicked: page.state.active ? page.state.finish() : page.state.start() }
        Item { Layout.fillWidth: true }
    }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "先在通道配置中启动 61850 Server，再开始批次并双击“主站点名”单点转发。遥信按模型实时值反向变位，遥测成功后递增下一值。遥信与遥测共用本次批次。"; color: page.colors.muted }
    Label { Layout.fillWidth: true; text: page.state.counts; wrapMode: Text.Wrap; color: page.colors.ink }
    RowLayout {
        Ui.Tab { colors: page.colors; text: "遥信转发"; checked: page.pointType===1; onClicked: {page.pointType=1;page.applyFilter()} }
        Ui.Tab { colors: page.colors; text: "遥测转发"; checked: page.pointType===2; onClicked: {page.pointType=2;page.applyFilter()} }
        Item { Layout.fillWidth: true }
        Label { text: "遥测偏移量"; color: page.colors.muted }
        Ui.Field { colors: page.colors; objectName: "le_sequence_offset"; text: String(page.state.offset); enabled: !page.state.busy && page.imports.accounts.canOperate; implicitWidth: 100; onEditingFinished: page.state.setOffset(Number(text)) }
    }
    RowLayout {
        Layout.fillWidth: true
        Ui.Field { colors: page.colors; id: search; Layout.fillWidth: true; placeholderText: "搜索主站点名、RCD、IED 或原因"; onTextEdited: page.applyFilter() }
        Ui.CheckBox { colors: page.colors; id: failures; text: "仅看异常"; onClicked: page.applyFilter() }
        Ui.Button { colors: page.colors; text: "清除筛选"; onClicked: {search.clear();failures.checked=false;page.applyFilter()} }
    }
    Ui.ValueTable {
        colors: page.colors; tableModel: page.state.table; Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 180
        widths: [110,240,100,230,150,240,130,290,180,130,300,220]
        choiceColumn: 5; editable: !page.state.sending && page.imports.accounts.canOperate
        onRowDoubleClicked: function(row,column) { page.state.send(row,column) }
        onChoiceSelected: function(row,choice) { page.state.selectChild(row,choice) }
    }
    Label { Layout.fillWidth: true; text: page.state.message; color: page.colors.accent; wrapMode: Text.Wrap }
    RowLayout {
        Ui.Button { colors: page.colors; text: "停止通信服务"; onClicked: page.state.stopServices() }
        Item { Layout.fillWidth: true }
        Ui.Button { colors: page.colors; text: "查看批次报告"; enabled: page.workflow.navigation[4].available; onClicked: page.workflow.currentPage=4 }
    }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "“已验收”仅表示本工具成功覆盖规定的本地发送值，不代表 Report 已提交或外部系统验收通过。"; color: page.colors.muted }
    Connections { target: page.state; function onChanged() { if(page.state.confirmation.length>0 && !confirmation.visible)confirmation.open() } }
    Dialog {
        id: confirmation; parent: Overlay.overlay; objectName: "dlg_sequence_finish"; title: "本轮手动转发尚未完成"
        anchors.centerIn: parent; width: Math.min(560,page.width-32); modal: true
        standardButtons: Dialog.Ok | Dialog.Cancel
        contentItem: Label { text: page.state.confirmation; wrapMode: Text.Wrap; color: page.colors.ink }
        onAccepted: page.state.finish(true)
        onRejected: page.state.cancelConfirmation()
    }
}
}
