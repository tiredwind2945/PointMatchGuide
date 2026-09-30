import QtQuick
import "controls" as Ui
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: viewport
    required property QtObject imports
    required property QtObject workflow
    required property QtObject colors
    contentWidth: availableWidth
    clip: true
ColumnLayout {
    id: page
    width: viewport.availableWidth
    height: Math.max(700, viewport.availableHeight)
    readonly property QtObject imports: viewport.imports
    readonly property QtObject workflow: viewport.workflow
    readonly property QtObject colors: viewport.colors
    readonly property QtObject simulation: imports.simulation
    readonly property QtObject network: imports.network
    property bool backendView: false
    spacing: 12
    component Action: Ui.Button { colors: page.colors }
    component Field: Ui.Field { colors: page.colors }
    function applyFilter() { page.simulation.filter(type.currentIndex+1, ["ALL","AUTO","MANUAL","UNMAPPED","UNTESTED","FAILED"][scope.currentIndex], search.text, failed.checked) }
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: 48
        color: "transparent"
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.colors.edge }
        RowLayout {
            anchors.fill: parent; spacing: 8
            Ui.Tab { colors: page.colors; text: "站内远动校核"; checked: !page.backendView; onClicked: page.backendView = false }
            Ui.Tab { colors: page.colors; objectName: "btn_simulation_backend"; text: "后台验证"; checked: page.backendView; onClicked: page.backendView = true }
            Item { Layout.fillWidth: true }
            Label { text: "站内远动校核 · 当前工程"; color: page.colors.muted; font.pixelSize: 13 }
        }
    }
    Label { visible: !page.backendView && text.length>0; Layout.fillWidth: true; text: page.simulation.supported ? page.simulation.message : "当前工程模式尚未接入此工作台。"; color: page.colors.accent; wrapMode: Text.Wrap }
    Rectangle {
        visible: !page.backendView
        Layout.fillWidth: true; Layout.fillHeight: true
        color: page.colors.surface; border.color: page.colors.edge; radius: 8
        ColumnLayout {
            anchors.fill: parent; anchors.margins: 16; spacing: 14
            RowLayout {
                Label { text: "104 当前通道：远动机 " + (Number(page.network.fields.activeChannel)+1); color: page.colors.ink }
                Label { text: page.network.channels[Number(page.network.fields.activeChannel)].status; color: page.colors.accent }
                Label { text: "  ·  " + page.network.serverStatus; color: page.colors.muted }
                Item { Layout.fillWidth: true }
                Action { text: "通道配置"; onClicked: page.workflow.setCurrentPage(2) }
                Action { text: "停止通信服务"; enabled: !page.network.busy; onClicked: page.simulation.stopServices() }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: page.colors.edge }
            Flow {
                Layout.fillWidth: true; spacing: 16
                Row {
                    id: simulationFields
                    spacing: 14
                    enabled: !page.simulation.running
                    Column { spacing: 5; Label { text: "范围"; color: page.colors.muted } Ui.Combo { colors: page.colors; id: scope; model: ["全部 RCD 点","仅自动关联","仅人工关联","仅未关联","仅未测","仅失败"]; onActivated: page.applyFilter() } }
                    Column { spacing: 5; Label { text: "类型"; color: page.colors.muted } Ui.Combo { colors: page.colors; id: type; objectName: "cmb_simulation_type"; model: ["遥信","遥测","遥控","遥调"]; onActivated: page.applyFilter() } }
                    Column { spacing: 5; Label { text: "测试值"; color: page.colors.muted } Field { id: testValue; width: 110; height: 34; text: "50" } }
                    Column { spacing: 5; Label { text: "间隔（ms）"; color: page.colors.muted } Ui.SpinBox { colors: page.colors; id: interval; implicitWidth: 110; implicitHeight: 34; from: 100; to: 10000; value: 400; stepSize: 100; editable: true } }
                }
                Row {
                    spacing: 8; topPadding: 22
                    leftPadding: Math.max(0, page.width - simulationFields.width - 450)
                    Action { objectName: "btn_simulation_start"; text: page.simulation.paused ? "▷ 继续" : "▷ 开始对点"; primary: true; enabled: page.imports.accounts.canOperate && page.simulation.ready && page.simulation.supported && (!page.simulation.busy || page.simulation.paused); onClicked: page.simulation.paused ? page.simulation.resume() : page.simulation.start(testValue.text, interval.value) }
                    Action { text: "Ⅱ 暂停"; enabled: page.simulation.running && !page.simulation.paused; onClicked: page.simulation.pause() }
                    Action { text: "□ 停止"; enabled: page.simulation.running; onClicked: page.simulation.stop() }
                    Action { text: "刷新点表"; enabled: !page.simulation.busy && !page.simulation.loading; onClicked: page.simulation.reload() }
                }
            }
            Label { visible: type.currentIndex === 0; text: "遥信按原规则合/分变位；测试值用于遥测和遥调。"; color: page.colors.muted }
            RowLayout {
                Label { Layout.fillWidth: true; text: page.simulation.counts; color: page.colors.ink }
                Ui.CheckBox { colors: page.colors; id: failed; text: "仅看失败"; enabled: !page.simulation.running; onClicked: page.applyFilter() }
                Field { id: search; objectName: "le_simulation_search"; placeholderText: "搜索点名 / 点号 / Reference"; implicitWidth: 280; enabled: !page.simulation.running; onTextEdited: page.applyFilter() }
            }
            ColumnLayout {
                Layout.fillWidth: true; Layout.fillHeight: true; spacing: 0
                HorizontalHeaderView {
                    id: header; syncView: table; Layout.fillWidth: true; clip: true
                    delegate: Rectangle {
                        required property var display
                        required property int index
                        implicitWidth: table.columnWidthProvider(index); implicitHeight: 66
                        color: page.colors.dark ? "#23334c" : "#edf6ff"
                        border.color: page.colors.edge
                        Label {
                            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
                            anchors.leftMargin: 8; anchors.rightMargin: 8
                            height: 35; visible: index !== 0
                            text: display; color: page.colors.muted; verticalAlignment: Text.AlignVCenter; font.pixelSize: 12
                        }
                        Ui.CheckBox {
                            colors: page.colors
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 6; visible: index === 0
                            enabled: !page.simulation.running
                            Accessible.name: "切换当前筛选点位的选择"
                            checkState: page.simulation.visibleSelectionState
                            onClicked: page.simulation.toggleVisible()
                        }
                        Field {
                            objectName: "le_simulation_column_" + index
                            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                            anchors.margins: 3
                            height: 27; visible: index !== 0
                            topPadding: 3; bottomPadding: 3; leftPadding: 6; rightPadding: 6
                            font.pixelSize: 12
                            text: page.simulation.columnFilters[index] || ""
                            placeholderText: "筛选"
                            Accessible.name: "筛选" + display
                            enabled: !page.simulation.running
                            onTextEdited: page.simulation.setColumnFilter(index, text)
                        }
                    }
                }
                TableView {
                    id: table; objectName: "tbv_simulation_points"
                    Layout.fillWidth: true; Layout.fillHeight: true
                    clip: true; model: page.simulation.table
                    columnSpacing: 0; rowSpacing: 0
                    columnWidthProvider: function(column) { const base = [55,90,70,200,240,260,90,90,90,90,220][column] || 100; return base + ([3,4,5,10].includes(column) ? Math.max(0,table.width-1515)/4 : 0) }
                    rowHeightProvider: function(row) { return 35 }
                    ScrollBar.horizontal: Ui.ScrollBar { colors: page.colors }
                    ScrollBar.vertical: Ui.ScrollBar { colors: page.colors }
                    delegate: Rectangle {
                        required property int row
                        required property int column
                        required property var display
                        required property bool chosen
                        required property bool executable
                        implicitWidth: table.columnWidthProvider(column); implicitHeight: 35
                        color: cellHover.hovered ? (page.colors.dark ? "#294363" : "#e8f3ff") : row%2 ? (page.colors.dark ? "#182940" : "#f7faff") : page.colors.surface
                        HoverHandler { id: cellHover }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.colors.edge; opacity: 0.5 }
                        Ui.CheckBox { colors: page.colors; anchors.centerIn: parent; visible: column===0; checked: chosen; enabled: executable && !page.simulation.running; onClicked: page.simulation.selectRow(row,checked) }
                        Label { anchors.fill: parent; anchors.margins: 8; visible: column!==0; text: display; color: display==="通过" ? "#248360" : display==="失败" || display==="超时" ? "#cc5353" : page.colors.ink; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter; font.pixelSize: 12 }
                        MouseArea { anchors.fill: parent; enabled: column!==0; onDoubleClicked: {page.simulation.showDetails(row); details.open()} }
                    }
                    Label { anchors.centerIn: parent; visible: table.rows===0; text: page.simulation.loading ? "正在加载点表…" : "没有符合条件的 RCD 点位"; color: page.colors.muted }
                }
            }
            RowLayout {
                Label { text: page.simulation.progress; color: page.colors.accent; Layout.fillWidth: true }
                Label { text: "双击查看映射详情 · 列表包含历史结果"; color: page.colors.muted; font.pixelSize: 12 }
                Action { text: "查看执行报告 →"; flat: true; onClicked: page.workflow.currentPage = 4 }
            }
        }
    }
    Loader {
        Layout.fillWidth: true; Layout.fillHeight: true; visible: page.backendView
        Component.onCompleted: setSource("qrc:/qml/backendverificationpage.qml", {"backend": page.simulation.backend, "colors": page.colors})
    }
    Ui.Button { colors: page.colors; id: eventToggle; visible: !page.backendView; text: (checked ? "⌃" : "⌄") + " 执行事件 · " + page.simulation.events.length + " 条"; checkable: true; flat: true }
    ScrollView { visible: !page.backendView && eventToggle.checked; Layout.fillWidth: true; Layout.preferredHeight: 110; TextArea { text: page.simulation.events.join("\n"); readOnly: true; color: page.colors.ink } }
    Dialog { id: details; title: "点位与映射详情"; anchors.centerIn: parent; width: Math.min(800,page.width-30); modal: true; standardButtons: Dialog.Close; contentItem: TextArea { text: page.simulation.details; readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap; color: page.colors.ink } }
}

}
