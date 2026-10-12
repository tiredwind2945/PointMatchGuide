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
        readonly property real fixedContentHeight: toolbar.implicitHeight + filters.implicitHeight + spacing * 2
        spacing: viewport.availableHeight < 650 ? 8 : 16
        Component.onCompleted: applyFilter()
        function applyFilter() { state.filter(pointType, search.text, failures.checked) }
        GridLayout {
            id: toolbar
            objectName: "grp_sequence_toolbar"
            Layout.fillWidth: true
            columns: page.width >= 680 ? 2 : 1
            columnSpacing: 16; rowSpacing: 8
            Label {
                objectName: "lbl_sequence_manual_counts"
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: (page.pointType === 1 ? "遥信" : "遥测") + "总点数 <b><font color='" + page.colors.accent
                    + "'>" + page.state.pointCount + "</font></b> 点　|　本批次模型更新　成功 <b><font color='"
                    + page.colors.accent + "'>" + page.state.succeededCount + "</font></b> 点 · 失败 <b><font color='"
                    + page.colors.accent + "'>" + page.state.failedCount + "</font></b> 点"
                textFormat: Text.RichText
                Accessible.name: page.state.counts
                wrapMode: Text.Wrap
                font.pixelSize: 13; color: page.colors.muted
                HoverHandler { id: countsHover }
                ToolTip.visible: countsHover.hovered
                ToolTip.delay: 500
                ToolTip.text: "总点数为当前类型的全部主站点，包含不可执行点，不受搜索或异常筛选影响。\n本批次模型更新按当前类型的 RCD 点去重，只看最近一次已保存的更新结果；重复发送不增加点数，重试成功后移入成功。未尝试、不可执行和结果未知不计失败。\n成功表示本地模型更新成功，不代表外部系统验收通过，也不代表遥信分、合值均已覆盖。遥信和遥测共用一个批次。"
            }
            RowLayout {
                id: actions
                objectName: "bar_sequence_actions"
                Layout.alignment: Qt.AlignRight
                spacing: 4
                Ui.Button {
                    colors: page.colors; objectName: "btn_sequence_manual_start"
                    text: "▷ 开始"; primary: true; enabled: page.state.canStart
                    onClicked: page.state.start()
                    Accessible.name: "开始顺序转发批次"
                    ToolTip.visible: hovered
                    ToolTip.text: "开始遥信、遥测共用的手动批次，再双击主站点名逐点发送。"
                }
                Ui.Button {
                    colors: page.colors; objectName: "btn_sequence_manual_finish"
                    text: "□ 结束"
                    enabled: page.state.active && !page.state.sending && page.imports.accounts.canOperate
                    onClicked: page.state.finish()
                    Accessible.name: "结束顺序转发批次"
                    ToolTip.visible: hovered
                    ToolTip.text: "结束当前批次并保存记录；未转发或遥信值覆盖不完整时需确认。"
                }
                Rectangle { Layout.leftMargin: 8; Layout.rightMargin: 8; Layout.preferredWidth: 1; Layout.preferredHeight: 24; color: page.colors.edge }
                Ui.ConnectionStatus {
                    colors: page.colors
                    entries: [{protocol: "61850", status: page.network.serverConnectionStatus,
                        tone: page.network.serverConnectionPhase,
                        details: "IEC 61850 · " + page.network.serverStatus + "\nMMS 会话 " + page.network.sessions.length,
                        objectName: "grp_sequence_connection_61850"}]
                }
            }
        }
        RowLayout {
            id: filters; objectName: "bar_sequence_filters"
            Layout.fillWidth: true; spacing: 12
            Ui.Segmented { id: type; colors: page.colors; objectName: "tab_sequence_type"; model: ["遥信", "遥测"]; onActivated: page.applyFilter() }
            Ui.Field {
                id: search; colors: page.colors; objectName: "le_sequence_search"
                Layout.fillWidth: true; Layout.minimumWidth: 100
                placeholderText: "搜索点号、点名、RCD、IED 或不可执行原因"
                onTextEdited: page.applyFilter()
            }
            Ui.CheckBox { id: failures; colors: page.colors; objectName: "chk_sequence_failures"; text: "仅看异常"; onClicked: page.applyFilter() }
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
            Ui.Button {
                colors: page.colors; objectName: "btn_sequence_clearfilter"; text: "清除筛选"
                onClicked: { search.clear(); failures.checked = false; page.applyFilter() }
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
