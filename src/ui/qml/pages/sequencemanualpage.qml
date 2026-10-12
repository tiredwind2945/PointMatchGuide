import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls" as Ui

ScrollView {
    id: viewport
    objectName: "page_sequence_manual"
    required property QtObject imports
    required property QtObject workflow
    required property QtObject colors
    property Component statusBarContent: sequenceFooter
    contentWidth: availableWidth
    contentHeight: page.implicitHeight
    clip: true
    rightPadding: ScrollBar.vertical.visible ? ScrollBar.vertical.width : 0
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: Ui.ScrollBar {
        colors: viewport.colors
        parent: viewport
        anchors.right: parent.right
        y: viewport.topPadding
        height: viewport.availableHeight
    }
    Component {
        id: sequenceFooter
        RowLayout {
            spacing: 16
            Ui.ConnectionStatus {
                colors: page.colors
                implicitHeight: 32
                entries: [{protocol: "61850", status: page.network.serverConnectionStatus,
                    tone: page.network.serverConnectionPhase,
                    details: "IEC 61850 · " + page.network.serverStatus + "\nMMS 会话 " + page.network.sessions.length,
                    objectName: "grp_sequence_connection_61850"}]
            }
            Label {
                objectName: "lbl_sequence_manual_counts"
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: (page.pointType === 1 ? "遥信" : "遥测") + "总点数 <b><font color='" + page.colors.accent
                    + "'>" + page.state.pointCount + "</font></b> 点　|　本批次模型更新　成功 <b><font color='"
                    + page.colors.accent + "'>" + page.state.succeededCount + "</font></b> 点 · 失败 <b><font color='"
                    + page.colors.accent + "'>" + page.state.failedCount + "</font></b> 点"
                textFormat: Text.RichText
                Accessible.name: page.state.counts
                wrapMode: Text.NoWrap; elide: Text.ElideRight
                font.pixelSize: 13; color: page.colors.muted
                HoverHandler { id: countsHover }
                ToolTip.visible: countsHover.hovered
                ToolTip.delay: 500
                ToolTip.text: "总点数为当前类型的全部主站点，包含不可执行点，不受搜索或异常筛选影响。\n本批次模型更新按当前类型的 RCD 点去重，只看最近一次已保存的更新结果；重复发送不增加点数，重试成功后移入成功。未尝试、不可执行和结果未知不计失败。\n成功表示本地模型更新成功，不代表外部系统验收通过，也不代表遥信分、合值均已覆盖。遥信和遥测共用一个批次。"
            }
        }
    }
    ColumnLayout {
        id: page
        width: viewport.availableWidth
        height: implicitHeight
        readonly property QtObject imports: viewport.imports
        readonly property QtObject workflow: viewport.workflow
        readonly property QtObject colors: viewport.colors
        readonly property QtObject state: imports.sequenceManual
        readonly property QtObject network: imports.network
        readonly property int pointType: type.currentIndex + 1
        readonly property real fixedContentHeight: filters.implicitHeight + spacing
        spacing: viewport.availableHeight < 650 ? 8 : 16
        Component.onCompleted: state.filter(pointType, search.text, false)
        function applyFilter() { state.filter(pointType, search.text, state.failuresOnly) }
        GridLayout {
            id: filters; objectName: "bar_sequence_filters"
            Layout.fillWidth: true
            columns: page.width >= 1060 ? 2 : 1
            columnSpacing: 16; rowSpacing: 8
            RowLayout {
                Layout.fillWidth: false; Layout.alignment: Qt.AlignLeft
                spacing: 16
                Ui.Segmented {
                    id: type; colors: page.colors; objectName: "tab_sequence_type"
                    model: ["遥信", "遥测"]
                    onActivated: page.state.filter(page.pointType, search.text, false)
                }
                RowLayout {
                    id: actions
                    objectName: "bar_sequence_actions"
                    spacing: 4
                    HoverHandler { id: actionStatusHover }
                    ToolTip.visible: actionStatusHover.hovered && page.state.message.length > 0
                    ToolTip.delay: 600
                    ToolTip.text: page.state.message
                    Ui.Button {
                        colors: page.colors; objectName: "btn_sequence_manual_start"
                        text: "▷ 开始"; primary: true; enabled: page.state.canStart
                        onClicked: page.state.start()
                        Accessible.name: "开始顺序转发批次"
                        Accessible.description: page.state.message
                        ToolTip.visible: hovered
                        ToolTip.text: "开始遥信、遥测共用的手动批次，再双击主站点名逐点发送。"
                            + (page.state.message.length ? "\n" + page.state.message : "")
                    }
                    Ui.Button {
                        colors: page.colors; objectName: "btn_sequence_manual_finish"
                        text: "□ 结束"
                        enabled: page.state.active && !page.state.sending && page.imports.accounts.canOperate
                        onClicked: page.state.finish()
                        Accessible.name: "结束顺序转发批次"
                        Accessible.description: page.state.message
                        ToolTip.visible: hovered
                        ToolTip.text: "结束当前批次并保存记录；未转发或遥信值覆盖不完整时需确认。"
                            + (page.state.message.length ? "\n" + page.state.message : "")
                    }
                }
                RowLayout {
                    visible: page.pointType === 2; spacing: 8
                    Label { text: "偏移量"; color: page.colors.muted; font.pixelSize: 13 }
                    Ui.Field {
                        colors: page.colors; objectName: "le_sequence_offset"
                        text: String(page.state.offset)
                        enabled: !page.state.busy && page.imports.accounts.canOperate
                        Layout.preferredWidth: 80
                        onEditingFinished: page.state.setOffset(Number(text))
                        Accessible.name: "遥测偏移量"
                        ToolTip.visible: hovered
                        ToolTip.text: "用于计算遥测初值及每次成功后的增量；批次中不可修改。"
                    }
                }
            }
            RowLayout {
                id: filterActions
                Layout.fillWidth: true; Layout.alignment: Qt.AlignRight
                spacing: 12
                Item { Layout.fillWidth: true }
                Ui.Field {
                    id: search; colors: page.colors; objectName: "le_sequence_search"
                    Layout.preferredWidth: 360; Layout.minimumWidth: 100; Layout.maximumWidth: 360
                    placeholderText: "搜索点名、IED 或 Reference"
                    onTextEdited: page.applyFilter()
                }
                Ui.Button {
                    colors: page.colors; objectName: "btn_sequence_cleardisplay"; text: "清空显示"
                    enabled: page.state.ready && !page.state.busy && page.imports.accounts.canOperate
                    onClicked: page.state.clearDisplay()
                    ToolTip.visible: hovered
                    ToolTip.text: "清空两类点的执行显示和计数并退出异常筛选，保留搜索、点表、下次发送值、历史验收与报告。"
                }
                Ui.DisplayFilter {
                    colors: page.colors; objectName: "btn_sequence_filter"
                    exceptionActionObjectName: "act_sequence_filter_exceptions"
                    exceptionsOnly: page.state.failuresOnly
                    filterDescription: "仅筛选表格显示，不改变批次、发送目标或报告；异常包含不可执行、失败、部分完成和结果未知等当前异常状态。"
                    onExceptionsToggled: function(onlyExceptions) {
                        page.state.filter(page.pointType, search.text, onlyExceptions)
                    }
                }
            }
        }
        Ui.ValueTable {
            id: pointTable; objectName: "tbv_sequence_points"
            colors: page.colors; tableModel: page.state.table
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, Math.max(180, viewport.availableHeight - page.fixedContentHeight))
            Layout.minimumHeight: 96
            widths: [100, 240, 100, 230, 130, 190, 110, 240, 130, 180, 300, 290, 220]
            defaultHiddenColumns: ({8: true, 11: true, 12: true})
            frozenColumnCount: 2
            choiceColumn: 7; statusColumn: 5; choicePopupWidth: 600
            editable: !page.state.sending && page.imports.accounts.canOperate
            onRowDoubleClicked: function(row, column) { page.state.send(row, column) }
            onChoiceSelected: function(row, choice) { page.state.selectChild(row, choice) }
        }
        Connections {
            target: page.state
            function onChanged() { if (page.state.confirmation.length > 0 && !confirmation.visible) confirmation.open() }
        }
        Ui.PromptDialog {
            id: confirmation; parent: Overlay.overlay; objectName: "dlg_sequence_finish"
            title: "本轮手动转发尚未完成"; colors: page.colors
            anchors.centerIn: parent; width: Math.min(560, page.width - 32); modal: true
            tone: "warning"; iconText: "!"; message: page.state.confirmation
            acceptText: "确认结束"
            onAccepted: page.state.finish(true)
            onRejected: page.state.cancelConfirmation()
        }
    }
}
