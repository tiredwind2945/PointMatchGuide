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
    readonly property QtObject state: imports.masterPointMatch
    Component.onCompleted: page.state.filter(0,"",false)
    spacing: viewport.availableHeight < 650 ? 8 : 16
    RowLayout {
        Layout.fillWidth: true
        Label { text: "主厂站自动对点"; font.pixelSize: 20; font.bold: true; color: page.colors.ink; Layout.fillWidth: true }
        Ui.Button { colors: page.colors; text: "通道配置"; onClicked: page.workflow.currentPage=2 }
        Ui.Button { colors: page.colors; text: "刷新点表"; enabled: !page.state.busy; onClicked: page.state.reload() }
    }
    RowLayout {
        Layout.fillWidth: true
        Ui.Button { colors: page.colors; objectName: "btn_master_station_start"; text: "开始转发"; primary: true; enabled: page.state.canStart; onClicked: page.state.start() }
        Ui.Button { colors: page.colors; text: page.state.paused ? "继续" : "暂停"; enabled: page.state.running && !page.state.stopping && !page.state.waiting && page.imports.accounts.canOperate; onClicked: page.state.pause() }
        Ui.Button { colors: page.colors; text: page.state.persistenceFailed ? "重试保存" : "停止转发"; enabled: page.state.canStop; onClicked: page.state.stop() }
        Item { Layout.fillWidth: true }
    }
    Label { Layout.fillWidth: true; text: "主站侧 104 Server → 本工具 104 Client → 三表映射 → 61850 模型。开始后等待主站初始化完成，本工具不发送总召。"; wrapMode: Text.Wrap; color: page.colors.muted }
    Label { Layout.fillWidth: true; text: page.state.counts; color: page.colors.ink }
    RowLayout {
        Layout.fillWidth: true
        Ui.Combo { colors: page.colors; id: type; model: ["全部类型","遥信","遥测","遥控","遥调"]; onActivated: page.state.filter(currentIndex,search.text,failures.checked) }
        Ui.Field { colors: page.colors; id: search; Layout.fillWidth: true; placeholderText: "搜索 RCD 点名、点号、Reference 或原因"; onTextEdited: page.state.filter(type.currentIndex,text,failures.checked) }
        Ui.CheckBox { colors: page.colors; id: failures; text: "仅看异常"; onClicked: page.state.filter(type.currentIndex,search.text,checked) }
        Ui.Button { colors: page.colors; text: "清空显示"; enabled: !page.state.busy && page.imports.accounts.canOperate; onClicked: page.state.clear() }
    }
    Ui.ValueTable { colors: page.colors; tableModel: page.state.table; Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 180; widths: [70,80,100,240,110,110,130,280,90,150,300,220] }
    Label { Layout.fillWidth: true; text: page.state.message; wrapMode: Text.Wrap; color: page.colors.accent }
    RowLayout {
        Ui.Button { colors: page.colors; text: "停止通信服务"; onClicked: page.state.stopServices() }
        Item { Layout.fillWidth: true }
        Ui.Button { colors: page.colors; text: "查看执行报告"; enabled: page.workflow.navigation[4].available; onClicked: page.workflow.currentPage=4 }
    }
    Label { Layout.fillWidth: true; text: "模型已更新仅表示本地 P6 处理成功；远动机或主站实收结果需在外部系统核对。"; wrapMode: Text.Wrap; color: page.colors.muted }
}
}
