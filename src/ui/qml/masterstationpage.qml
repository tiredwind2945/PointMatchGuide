import QtQuick
import "controls" as Ui
import QtQuick.Controls
import QtQuick.Controls as Controls
import QtQuick.Layouts
import QtQuick.Dialogs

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
    height: Math.max(740, viewport.availableHeight)
    objectName: "page_master_monitor"
    readonly property QtObject imports: viewport.imports
    readonly property QtObject workflow: viewport.workflow
    readonly property QtObject colors: viewport.colors
    readonly property QtObject monitor: imports.masterMonitor
    readonly property QtObject commands: monitor.commands
    property bool commandPanel: false
    property bool diagnosticsView: false
    readonly property QtObject diagnostics: monitor.diagnostics
    readonly property QtObject network: imports.network
    spacing: 16
    component ViewTab: Ui.Tab {
        colors: page.colors
        property bool active: false
        checked: active
    }
    FileDialog {
        id: pointFile
        title: "加载主站模拟点表（本次会话）"
        nameFilters: ["点表文件 (*.rcd *.xlsx *.xls)"]
        onAccepted: page.monitor.loadPointTable(selectedFile)
    }
    RowLayout {
        Label { text: "主站模拟预验收 · 接收监视"; font.pixelSize: 20; font.bold: true; color: page.colors.ink }
        Item { Layout.fillWidth: true }
        Ui.Button { colors: page.colors; objectName: "btn_master_clock"; text: "104 对时"; enabled: page.monitor.connected; onClicked: page.monitor.operate("clock") }
        Ui.Button { colors: page.colors; objectName: "btn_master_test"; text: "测试帧"; enabled: page.monitor.connected; onClicked: page.monitor.operate("test") }
        Ui.Button { colors: page.colors; objectName: "btn_master_reset"; text: "链路复位"; enabled: page.monitor.connected; onClicked: page.monitor.operate("reset") }
        Ui.Button { colors: page.colors; text: "通道配置"; onClicked: page.workflow.setCurrentPage(2) }
    }
    Label { Layout.fillWidth: true; text: "由真实装置发点，本工具作为 104 主站接收。工程点表自动加载（主站点表优先），可切换 RCD，也可临时加载文件；无需 SCD。遥控/遥调需先预置，确认后再执行或撤销。"; wrapMode: Text.Wrap; color: page.colors.muted }
    RowLayout {
        ViewTab { text: "点表"; active: !page.diagnosticsView; onClicked: page.diagnosticsView=false }
        ViewTab { objectName: "btn_master_diagnostics"; text: "报文与事件"; active: page.diagnosticsView; onClicked: page.diagnosticsView=true }
        Label { Layout.fillWidth: true; text: page.monitor.message; color: page.colors.muted; wrapMode: Text.Wrap }
    }
    Controls.Dialog {
        id: presetDialog
        objectName: "dlg_master_preset"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(560, parent.width - 40)
        title: "确认发送预置"
        modal: true
        visible: page.commands.awaitingConfirmation
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAccepted: page.commands.confirmPreset(true)
        onRejected: page.commands.confirmPreset(false)
        contentItem: Label { text: page.commands.summary; wrapMode: Text.Wrap; color: page.colors.ink }
    }
    ColumnLayout {
        Layout.fillWidth: true
        ToolButton { objectName: "btn_master_commands"; text: page.commandPanel ? "遥控 / 遥调  ▴" : "遥控 / 遥调  ▾"; onClicked: page.commandPanel = !page.commandPanel }
        RowLayout {
            visible: page.commandPanel
            Layout.fillWidth: true
            enabled: !page.commands.busy && !page.commands.awaitingConfirmation
            Ui.Combo { colors: page.colors; id: commandType; model: ["遥控", "遥调"]; Layout.preferredWidth: 95 }
            Ui.Field { colors: page.colors; id: commandIoa; objectName: "le_master_command_ioa"; placeholderText: "IOA（十进制）"; Layout.preferredWidth: 170; selectByMouse: true }
            Ui.CheckBox { colors: page.colors; id: commandOffset; text: "+0x6000" }
            Ui.Combo { colors: page.colors; id: controlValue; visible: commandType.currentIndex===0; model: ["控分（0）", "控合（1）"]; Layout.preferredWidth: 115 }
            Ui.Field { colors: page.colors; id: setpointValue; visible: commandType.currentIndex===1; placeholderText: "遥调目标值"; Layout.preferredWidth: 140; selectByMouse: true }
            Ui.Button { colors: page.colors; objectName: "btn_master_preset"; text: "预置"; enabled: page.commands.connected && !page.monitor.loading; onClicked: page.commands.requestPreset(commandType.currentIndex===1, commandIoa.text, commandType.currentIndex===1 ? setpointValue.text : String(controlValue.currentIndex), commandOffset.checked) }
            Item { Layout.fillWidth: true }
        }
        RowLayout {
            visible: page.commandPanel
            Layout.fillWidth: true
            Label { Layout.fillWidth: true; text: page.commands.summary.length ? page.commands.summary : "双击点表中的遥控/遥调点可填入 IOA，也可手动输入。"; color: page.colors.ink; wrapMode: Text.Wrap }
            Ui.Button { colors: page.colors; objectName: "btn_master_execute"; text: "执行已确认预置"; enabled: page.commands.connected && page.commands.prepared && !page.commands.busy && !page.commands.awaitingConfirmation; onClicked: page.commands.execute() }
            Ui.Button { colors: page.colors; objectName: "btn_master_cancel"; text: "撤销预置"; enabled: page.commands.connected && page.commands.prepared && !page.commands.busy && !page.commands.awaitingConfirmation; onClicked: page.commands.cancel() }
        }
        Label { visible: page.commandPanel; Layout.fillWidth: true; text: page.commands.message; color: page.colors.accent; wrapMode: Text.Wrap }
    }
    Rectangle {
        visible: !page.diagnosticsView
        Layout.fillWidth: true; Layout.fillHeight: true
        color: page.colors.surface; radius: 8; border.color: page.colors.edge
        ColumnLayout {
            anchors.fill: parent; anchors.margins: 20; spacing: 14
            RowLayout {
                Label { text: "远动机 " + (Number(page.network.fields.activeChannel)+1); font.bold: true; color: page.colors.ink }
                Label { text: page.monitor.connected ? "已连接 · 实时接收" : "未连接 · 保留会话数据"; color: page.monitor.connected ? page.colors.accent : page.colors.muted }
                Item { Layout.fillWidth: true }
                Ui.Button { colors: page.colors;
                    objectName: "btn_master_project_points"
                    text: "工程点表 ▾"
                    enabled: !page.monitor.loading && !page.network.active104 && !page.network.busy && !page.imports.busy
                    onClicked: projectPoints.open()
                    Menu {
                        id: projectPoints
                        MenuItem { text: "使用工程主站点表"; onTriggered: page.monitor.loadProjectPointTable(4) }
                        MenuItem { text: "使用工程 RCD"; onTriggered: page.monitor.loadProjectPointTable(2) }
                    }
                }
                Ui.Button { colors: page.colors; objectName: "btn_master_import"; text: page.monitor.loading ? "加载中…" : "临时加载…"; enabled: !page.monitor.loading && !page.network.active104 && !page.network.busy && !page.imports.busy; onClicked: pointFile.open() }
                Ui.Button { colors: page.colors; objectName: "btn_master_gi"; text: "总召"; enabled: page.monitor.connected; onClicked: page.monitor.interrogate() }
                Ui.Button { colors: page.colors; text: "清空接收值"; enabled: page.monitor.count>0 && !page.monitor.loading; onClicked: page.monitor.clear() }
            }
            RowLayout {
                Ui.Field { colors: page.colors; Layout.preferredWidth: 320; placeholderText: "搜索点名 / IOA / 类型"; onTextChanged: page.monitor.search(text) }
                Item { Layout.fillWidth: true }
                Label { text: (page.monitor.source.length ? page.monitor.source + " · " : "") + page.monitor.count + " 点"; color: page.colors.muted }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: page.colors.edge }
            RowLayout {
                Layout.fillWidth: true
                Repeater { model: ["类型", "IOA", "点名", "最新值", "质量码", "协议时标", "接收次数"]
                    Label { Layout.fillWidth: true; Layout.preferredWidth: index===5 ? 280 : index===2 ? 220 : 85; text: modelData; color: page.colors.muted }
                }
            }
            ListView {
                id: list
                Layout.fillWidth: true; Layout.fillHeight: true; clip: true
                model: page.monitor.table
                ScrollBar.vertical: Ui.ScrollBar { colors: page.colors }
                delegate: Rectangle {
                    id: pointRow
                    required property int index
                    required property string pointType
                    required property string pointName
                    required property int ioa
                    required property string pointValue
                    required property string quality
                    required property string timestamp
                    required property double updates
                    width: list.width; height: 44
                    color: index%2 ? page.colors.surface : page.colors.color
                    MouseArea {
                        anchors.fill: parent
                        enabled: !page.commands.busy && !page.commands.awaitingConfirmation && (pointRow.pointType === "遥控" || pointRow.pointType === "遥调")
                        onDoubleClicked: {
                            page.commandPanel = true
                            commandType.currentIndex = pointRow.pointType === "遥调" ? 1 : 0
                            commandIoa.text = String(pointRow.ioa)
                            commandOffset.checked = false
                        }
                    }
                    RowLayout {
                        anchors.fill: parent
                        Repeater { model: [pointType, String(ioa), pointName, pointValue, quality, timestamp, String(updates)]
                            Label { Layout.fillWidth: true; Layout.preferredWidth: index===5 ? 280 : index===2 ? 220 : 85; text: modelData; color: page.colors.ink; elide: Text.ElideRight }
                        }
                    }
                }
                Label { anchors.centerIn: parent; visible: list.count===0; text: page.monitor.count>0 ? "没有匹配的接收点" : "等待远动机发送遥信、遥测数据"; color: page.colors.muted }
            }
        }
    }
    Rectangle {
        visible: page.diagnosticsView
        Layout.fillWidth: true; Layout.fillHeight: true
        color: page.colors.surface; radius: 8; border.color: page.colors.edge
        ColumnLayout {
            anchors.fill: parent; anchors.margins: 16; spacing: 12
            RowLayout {
                Ui.Combo { colors: page.colors; id: recordKind; model: ["全部记录", "接收报文 RX", "发送报文 TX", "事件"]; onActivated: page.diagnostics.filter(["", "RX", "TX", "事件"][currentIndex], recordSearch.text) }
                Ui.Field { colors: page.colors; id: recordSearch; Layout.fillWidth: true; placeholderText: "搜索十六进制报文或事件内容"; onTextChanged: page.diagnostics.filter(["", "RX", "TX", "事件"][recordKind.currentIndex], text) }
                Ui.CheckBox { colors: page.colors; id: followRecords; text: "跟随最新"; checked: true }
                Ui.Button { colors: page.colors; objectName: "btn_master_clear_records"; text: "清空记录"; onClicked: page.diagnostics.clear() }
            }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "远动机 " + (Number(page.network.fields.activeChannel)+1) + (page.monitor.connected ? " · 已连接" : " · 未连接") + " · 本机记录时间 · 已保留 " + page.diagnostics.count + " / 2000 条 · 已淘汰 " + page.diagnostics.dropped + " 条"; color: page.colors.muted }
            ListView {
                id: records
                objectName: "list_master_records"
                Layout.fillWidth: true; Layout.fillHeight: true; clip: true
                model: page.diagnostics.table
                ScrollBar.vertical: Ui.ScrollBar { colors: page.colors }
                onCountChanged: { if (followRecords.checked) positionViewAtEnd() }
                delegate: Rectangle {
                    id: record
                    required property int index
                    required property string recordedAt
                    required property string kind
                    required property string content
                    width: records.width
                    height: Math.max(48, recordText.implicitHeight+16)
                    color: index%2 ? page.colors.surface : page.colors.color
                    RowLayout {
                        anchors.fill: parent; anchors.margins: 8; spacing: 12
                        Label { Layout.preferredWidth: 200; Layout.alignment: Qt.AlignTop; text: record.recordedAt; color: page.colors.muted; font.pixelSize: 12 }
                        Label { Layout.preferredWidth: 45; Layout.alignment: Qt.AlignTop; text: record.kind; color: page.colors.accent }
                        TextEdit { id: recordText; Layout.fillWidth: true; Layout.alignment: Qt.AlignTop; text: record.content; textFormat: TextEdit.PlainText; readOnly: true; selectByMouse: true; wrapMode: TextEdit.WrapAnywhere; color: page.colors.ink; font.family: "monospace"; font.pixelSize: 13 }
                    }
                }
                Label { anchors.centerIn: parent; visible: records.count===0; text: "暂无匹配记录"; color: page.colors.muted }
            }
        }
    }

}

}
