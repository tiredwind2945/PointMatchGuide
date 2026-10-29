import QtQuick
import "controls" as Ui
import QtQuick.Controls
import QtQuick.Layouts

Ui.WorkbenchViewport {
    id: viewport
    required property QtObject imports
    required property QtObject workflow
    readonly property Component statusBarContent: page.acceptanceView
        ? acceptancePanel.statusBarContent : monitorStatusContent
ColumnLayout {
    id: page
    width: viewport.availableWidth
    height: Math.max(implicitHeight, viewport.availableHeight)
    objectName: "page_master_monitor"
    readonly property QtObject imports: viewport.imports
    readonly property QtObject workflow: viewport.workflow
    readonly property QtObject colors: viewport.colors
    readonly property QtObject monitor: imports.masterMonitor
    readonly property QtObject commands: monitor.commands
    property bool commandPanel: false
    property bool diagnosticsView: false
    property bool acceptanceView: true
    property bool toolsExpanded: false
    readonly property QtObject diagnostics: monitor.diagnostics
    readonly property QtObject network: imports.network
    Component.onCompleted: monitor.filter(monitorType.currentIndex + 1, monitorSearch.text)
    readonly property var currentChannel: network.channels[Number(network.fields.activeChannel)] || ({})
    spacing: 12
    Ui.TableCopyMenu { id: monitorCopyMenu; colors: page.colors }
    Ui.TableCopyMenu { id: recordsCopyMenu; colors: page.colors }
    component ViewTab: Ui.Tab {
        colors: page.colors
        property bool active: false
        checked: active
    }
    Component {
        id: monitorStatusContent
        RowLayout {
            spacing: 16
            Ui.ConnectionStatus {
                onEntryClicked: protocol => { if (protocol === "104") page.imports.network.communication.showLogs() }
                colors: page.colors
                implicitHeight: 32
                entries: [{protocol: "104", interactive: true, status: page.currentChannel.status || "未连接",
                    tone: page.currentChannel.connected ? "connected" : page.currentChannel.status === "连接中"
                        ? "pending" : page.currentChannel.failed ? "failed" : "neutral",
                    details: "当前通道：远动机 " + (Number(page.network.fields.activeChannel) + 1)
                        + "\n" + (page.currentChannel.ip || "未设置") + "\n" + page.monitor.message,
                    objectName: "grp_master_monitor_connection_104"}]
            }
            Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 22; color: page.colors.edge }
            ColumnLayout {
                Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 0
                Label {
                    objectName: "lbl_master_monitor_counts"
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    text: page.diagnosticsView ? "已保留 " + page.diagnostics.count + " / 2000 条 · 已淘汰 "
                        + page.diagnostics.dropped + " 条 · 本机记录时间"
                        : (page.monitor.source.length ? page.monitor.source + " · " : "") + page.monitor.count + " 点"
                    elide: Text.ElideRight; font.pixelSize: 13; color: page.colors.muted
                    HoverHandler { id: monitorCountsHover }
                    ToolTip.visible: monitorCountsHover.hovered
                    ToolTip.text: page.diagnosticsView ? "会话报文和事件只用于诊断，不产生验收结论。"
                        : "工程主站基准与当前通道会话点数；接收监视不产生人工验收结论。"
                }
                Label {
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    text: page.monitor.message
                    visible: text.length > 0 && !/^(就绪|已打开工程)/.test(text)
                    elide: Text.ElideRight; font.pixelSize: 12; color: page.colors.muted
                }
            }
        }
    }
    ColumnLayout {
        id: secondaryTools
        Layout.fillWidth: true
        visible: !page.acceptanceView && (page.toolsExpanded || page.commandPanel)
        spacing: 12
    }
    PreAcceptancePanel {
        id: acceptancePanel
        imports: page.imports; workflow: page.workflow; colors: page.colors
        visible: page.acceptanceView
        Layout.fillWidth: true; Layout.fillHeight: true
    }
    Ui.PromptDialog {
        id: presetDialog
        colors: page.colors
        objectName: "dlg_master_preset"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(560, parent.width - 40)
        title: "确认发送预置"
        modal: true
        visible: page.commands.awaitingConfirmation
        tone: "warning"
        iconText: "!"
        message: page.commands.summary
        acceptText: "确认发送"
        onAccepted: page.commands.confirmPreset(true)
        onRejected: page.commands.confirmPreset(false)
    }
    ColumnLayout {
        // The controls keep their command context when switching workbench views.
        parent: page.acceptanceView ? acceptancePanel.extraToolsContainer : secondaryTools
        Layout.fillWidth: true
        spacing: 12
        RowLayout {
            Layout.fillWidth: true
            ViewTab { objectName: "btn_master_preacceptance"; text: "人工预验收"; active: page.acceptanceView; onClicked: { page.acceptanceView = true; page.diagnosticsView = false; acceptancePanel.settingsExpanded = false } }
            ViewTab { objectName: "btn_master_monitor"; text: "接收监视"; active: !page.diagnosticsView && !page.acceptanceView; onClicked: { page.diagnosticsView = false; page.acceptanceView = false; page.toolsExpanded = false } }
            ViewTab { objectName: "btn_master_diagnostics"; text: "报文与事件"; active: page.diagnosticsView; onClicked: { page.diagnosticsView = true; page.acceptanceView = false; page.toolsExpanded = false } }
            Item { Layout.fillWidth: true }
        }
        Label { Layout.fillWidth: true; text: "由真实装置发点，本工具作为 104 主站接收。点表在数据导入页维护；遥控/遥调需先预置，确认后再执行或撤销，控制只发送到当前通道。"; wrapMode: Text.Wrap; color: page.colors.muted; font.pixelSize: 12 }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Ui.Button { colors: page.colors; objectName: "btn_master_gi"; text: "总召"; enabled: page.monitor.connected; onClicked: page.monitor.interrogate() }
            Ui.Button { colors: page.colors; objectName: "btn_master_clock"; text: "104 对时"; enabled: page.monitor.connected; onClicked: page.monitor.operate("clock") }
            Ui.Button { colors: page.colors; objectName: "btn_master_test"; text: "测试帧"; enabled: page.monitor.connected; onClicked: page.monitor.operate("test") }
            Ui.Button { colors: page.colors; objectName: "btn_master_reset"; text: "链路复位"; enabled: page.monitor.connected; onClicked: page.monitor.operate("reset") }
            Ui.Button { colors: page.colors; objectName: "btn_master_data_import"; text: "数据导入"; onClicked: page.workflow.currentPage = 0 }
            Ui.Button { colors: page.colors; objectName: "btn_master_network"; text: "通道配置"; onClicked: page.workflow.currentPage = 2 }
            Item { Layout.fillWidth: true }
        }
        Label {
            objectName: "lbl_master_protocol_feedback"
            Layout.fillWidth: true
            visible: text.length > 0 && !/^(就绪|已打开工程)/.test(text)
            text: page.monitor.message
            wrapMode: Text.Wrap; font.pixelSize: 12; color: page.colors.muted
        }
        Ui.Button { colors: page.colors; objectName: "btn_master_commands"; text: page.commandPanel ? "遥控 / 遥调  ▴" : "遥控 / 遥调  ▾"; onClicked: page.commandPanel = !page.commandPanel }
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
            Label { Layout.fillWidth: true; text: page.commands.summary.length ? page.commands.summary : "暂无遥控 / 遥调预置"; color: page.colors.ink; wrapMode: Text.Wrap }
            Ui.Button { colors: page.colors; objectName: "btn_master_execute"; text: "执行已确认预置"; enabled: page.commands.connected && page.commands.prepared && !page.commands.busy && !page.commands.awaitingConfirmation; onClicked: page.commands.execute() }
            Ui.Button { colors: page.colors; objectName: "btn_master_cancel"; text: "撤销预置"; enabled: page.commands.connected && page.commands.prepared && !page.commands.busy && !page.commands.awaitingConfirmation; onClicked: page.commands.cancel() }
        }
        Label { visible: page.commandPanel; Layout.fillWidth: true; text: page.commands.message; color: page.colors.accent; wrapMode: Text.Wrap }
    }
    ColumnLayout {
        visible: !page.diagnosticsView&&!page.acceptanceView
        Layout.fillWidth: true; Layout.fillHeight: true
        spacing: 12
            RowLayout {
                Layout.fillWidth: true
                Ui.Segmented {
                    id: monitorType
                    colors: page.colors
                    objectName: "tab_master_monitor_type"
                    model: ["遥信", "遥测"]
                    currentIndex: 0
                    onActivated: index => page.monitor.filter(index + 1, monitorSearch.text)
                }
                Item { Layout.fillWidth: true }
                Ui.Button { colors: page.colors; objectName: "btn_master_monitor_tools"; text: "模拟设置"; checkable: true; checked: page.toolsExpanded || page.commandPanel; onClicked: { page.toolsExpanded = !(page.toolsExpanded || page.commandPanel); if (!page.toolsExpanded) page.commandPanel = false } }
                Ui.Field { id: monitorSearch; colors: page.colors; objectName: "le_master_monitor_search"; Layout.minimumWidth: 160; Layout.preferredWidth: 360; Layout.maximumWidth: 360; placeholderText: "搜索点名 / 类型"; onTextChanged: page.monitor.filter(monitorType.currentIndex + 1, text) }
                Ui.Button { colors: page.colors; objectName: "btn_master_monitor_clear"; text: "清空显示"; enabled: page.monitor.count>0 && !page.monitor.loading; onClicked: page.monitor.clear() }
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
                    function cellText(column) {
                        switch (column) {
                        case 0: return pointType
                        case 1: return String(ioa)
                        case 2: return pointName
                        case 3: return pointValue
                        case 4: return quality
                        case 5: return timestamp
                        default: return String(updates)
                        }
                    }
                    function copyTexts() { return [pointType, String(ioa), pointName, pointValue, quality, timestamp, String(updates)] }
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
                        Repeater { model: 7
                            Label { objectName: "lbl_master_monitor_cell_" + pointRow.index + "_" + index; Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: index===5 ? 280 : index===2 ? 220 : 85; text: pointRow.cellText(index); color: page.colors.ink; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter
                                Ui.TableCopyHandler { copyMenu: monitorCopyMenu; cellText: parent.text; rowProvider: () => pointRow.copyTexts() }
                            }
                        }
                    }
                }
                Label { anchors.centerIn: parent; visible: list.count===0; text: page.monitor.count>0 ? "没有匹配的接收点" : "等待远动机发送遥信、遥测数据"; color: page.colors.muted }
            }
    }
    ColumnLayout {
        visible: page.diagnosticsView
        Layout.fillWidth: true; Layout.fillHeight: true
        spacing: 12
            RowLayout {
                Ui.Combo { colors: page.colors; id: recordKind; model: ["全部记录", "接收报文 RX", "发送报文 TX", "事件"]; onActivated: page.diagnostics.filter(["", "RX", "TX", "事件"][currentIndex], recordSearch.text) }
                Ui.CheckBox { colors: page.colors; id: followRecords; text: "跟随最新"; checked: true }
                Item { Layout.fillWidth: true }
                Ui.Button { colors: page.colors; objectName: "btn_master_record_tools"; text: "模拟设置"; checkable: true; checked: page.toolsExpanded || page.commandPanel; onClicked: { page.toolsExpanded = !(page.toolsExpanded || page.commandPanel); if (!page.toolsExpanded) page.commandPanel = false } }
                Ui.Field { colors: page.colors; id: recordSearch; objectName: "le_master_record_search"; Layout.minimumWidth: 160; Layout.preferredWidth: 360; Layout.maximumWidth: 360; placeholderText: "搜索十六进制报文或事件内容"; onTextChanged: page.diagnostics.filter(["", "RX", "TX", "事件"][recordKind.currentIndex], text) }
                Ui.Button { colors: page.colors; objectName: "btn_master_clear_records"; text: "清空显示"; onClicked: page.diagnostics.clear() }
            }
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
                    function copyTexts() { return [recordedAt, kind, content] }
                    width: records.width
                    height: Math.max(48, recordText.implicitHeight+16)
                    color: index%2 ? page.colors.surface : page.colors.color
                    RowLayout {
                        anchors.fill: parent; anchors.margins: 8; spacing: 12
                        Label { Layout.preferredWidth: 200; Layout.fillHeight: true; Layout.alignment: Qt.AlignTop; text: record.recordedAt; color: page.colors.muted; font.pixelSize: 12
                            Ui.TableCopyHandler { copyMenu: recordsCopyMenu; cellText: parent.text; rowProvider: () => record.copyTexts() }
                        }
                        Label { Layout.preferredWidth: 45; Layout.fillHeight: true; Layout.alignment: Qt.AlignTop; text: record.kind; color: page.colors.accent
                            Ui.TableCopyHandler { copyMenu: recordsCopyMenu; cellText: parent.text; rowProvider: () => record.copyTexts() }
                        }
                        TextEdit { id: recordText; Layout.fillWidth: true; Layout.fillHeight: true; Layout.alignment: Qt.AlignTop; text: record.content; textFormat: TextEdit.PlainText; readOnly: true; selectByMouse: true; wrapMode: TextEdit.WrapAnywhere; color: page.colors.ink; font.family: "monospace"; font.pixelSize: 13
                            Ui.TableCopyHandler { copyMenu: recordsCopyMenu; cellText: parent.text; rowProvider: () => record.copyTexts() }
                        }
                    }
                }
                Label { anchors.centerIn: parent; visible: records.count===0; text: "暂无匹配记录"; color: page.colors.muted }
            }
    }

}

}
