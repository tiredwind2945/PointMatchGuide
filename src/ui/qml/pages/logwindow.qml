import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls" as Ui

Ui.ThemedDialog {
    id: dialog
    objectName: "dlg_application_logs"
    required property QtObject state
    required property QtObject exportState
    property string projectDirectory: ""
    property int viewMode: 0
    property bool detailVisible: true
    readonly property bool packet: state.kind === 1
    readonly property bool narrow: width < 1120
    Ui.TableCopyMenu { id: tableCopyMenu; colors: dialog.colors }
    component LogCell: Label {
        required property var copySource
        property string copyText: text
        Layout.fillHeight: true
        verticalAlignment: Text.AlignVCenter
        Ui.TableCopyHandler { copyMenu: tableCopyMenu; cellText: parent.copyText; rowProvider: () => parent.copySource.copyTexts() }
    }
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(1480, parent.width - 40)
    height: Math.min(880, parent.height - 64)
    padding: 20
    modal: true
    closePolicy: exportState.busy ? Popup.NoAutoClose : Popup.CloseOnEscape
    function followLatest() {
        if (visible && viewMode === 0 && follow.checked && !state.paused) records.positionViewAtBeginning()
    }
    function applyFilter() {
        state.filter(level.currentIndex - 1, category.text, search.text,
            protocol.currentIndex > 0 ? protocol.currentText : "", channel.text,
            direction.currentIndex > 0 ? ["", "TX", "RX"][direction.currentIndex] : "", anomalies.checked)
    }
    function resetFilters() {
        level.currentIndex = 0; category.text = ""; search.text = ""; protocol.currentIndex = 0
        channel.text = ""; direction.currentIndex = 0; anomalies.checked = false; applyFilter()
    }
    function showLogs(directory) { projectDirectory = directory; viewMode = 0; open() }
    function showForProject(directory) {
        if (exportState.busy) return
        projectDirectory = directory; viewMode = 2; exportPanel.csv = false
        open(); exportPanel.showForProject(directory)
    }
    function exportCsv() {
        if (exportState.busy || state.visibleCount === 0) return
        const criteria = ["系统", "报文", "性能"][state.kind] || "全部"
        state.prepareCsv(exportState, criteria + " · " + level.currentText + (category.text ? " · 模块：" + category.text : "")
            + (protocol.currentIndex > 0 ? " · " + protocol.currentText : "") + (channel.text ? " · 端点：" + channel.text : "")
            + (direction.currentIndex > 0 ? " · " + direction.currentText : "") + (anomalies.checked ? " · 仅警告 / 错误" : "")
            + (search.text ? " · 搜索：" + search.text : ""))
        exportPanel.csv = true; viewMode = 1
    }
    Connections {
        target: dialog.state
        function onChanged() { Qt.callLater(dialog.followLatest) }
        function onSelectionChanged() { if (Object.keys(dialog.state.selected).length) dialog.detailVisible = true }
    }
    onOpened: Qt.callLater(dialog.followLatest)
    onVisibleChanged: state.active = visible && viewMode === 0
    onViewModeChanged: state.active = visible && viewMode === 0
    contentItem: ColumnLayout {
        spacing: 12
        RowLayout {
            Layout.fillWidth: true
            Ui.Button { colors: dialog.colors; enabled: false; opacity: 1; flat: true; implicitWidth: 24; implicitHeight: 28; leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0; icon.source: "qrc:/qml/assets/log.svg"; icon.color: dialog.colors.ink; Accessible.ignored: true; background: Item {} }
            ColumnLayout {
                spacing: 3
                Label { text: "运行日志"; color: dialog.colors.ink; font.pixelSize: 20; font.bold: true }
                Label { text: "系统事件、通信报文与性能诊断"; color: dialog.colors.muted; font.pixelSize: 12 }
            }
            Item { Layout.fillWidth: true }
            Ui.Button { colors: dialog.colors; objectName: "btn_log_csv"; visible: dialog.viewMode === 0; primary: true; text: "导出当前筛选（" + dialog.state.visibleCount + " 条）"; font.pixelSize: 13; enabled: !dialog.exportState.busy && dialog.state.visibleCount > 0; onClicked: dialog.exportCsv() }
            Ui.Button { colors: dialog.colors; objectName: "btn_log_archive"; visible: dialog.viewMode === 0; text: "打包日志文件（ZIP）"; font.pixelSize: 13; enabled: !dialog.exportState.busy; onClicked: dialog.showForProject(dialog.projectDirectory) }
            Ui.Button { colors: dialog.colors; objectName: "btn_log_close"; text: "关闭"; implicitWidth: 64; font.pixelSize: 13; enabled: !dialog.exportState.busy; onClicked: dialog.close() }
        }
        Rectangle {
            Layout.fillWidth: true; implicitHeight: 38; color: dialog.colors.color; radius: 4
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 12
                Label { Layout.fillWidth: true; text: dialog.projectDirectory ? "当前工程：" + dialog.projectDirectory : "当前工程：未打开"; elide: Text.ElideMiddle; textFormat: Text.PlainText; color: dialog.colors.muted; font.pixelSize: 12 }
                Label { text: !dialog.state.available ? "日志服务未启动" : dialog.state.paused ? "已暂停显示 · 新到 " + dialog.state.pendingCount + " 条" : "● 实时接收"; color: dialog.state.paused ? dialog.colors.muted : dialog.colors.accent; font.pixelSize: 12 }
            }
        }
        Label {
            objectName: "lbl_log_storage_error"
            visible: !dialog.state.storageHealthy
            Layout.fillWidth: true
            text: "日志写盘异常，部分记录可能未保存：" + dialog.state.storageError
            color: dialog.colors.themeColor("#ff9898", "#b3261e", "#ff9898")
            textFormat: Text.PlainText; font.pixelSize: 12; wrapMode: Text.Wrap
        }
        ColumnLayout {
            visible: dialog.viewMode === 0; Layout.fillWidth: true; Layout.fillHeight: true; spacing: 10
            RowLayout {
                Layout.fillWidth: true; spacing: 8
                Repeater {
                    model: ["系统", "报文", "性能", "全部"]
                    Ui.Button {
                        required property string modelData
                        required property int index
                        colors: dialog.colors; objectName: "btn_log_kind_" + index
                        flat: true; checked: dialog.state.kind === (index === 3 ? -1 : index)
                        text: modelData + "  " + dialog.state.counts[index]; font.pixelSize: 14
                        onClicked: { dialog.state.kind = index === 3 ? -1 : index; dialog.resetFilters() }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 2; color: dialog.colors.accent; visible: parent.checked }
                    }
                }
                Item { Layout.fillWidth: true }
                Label { visible: dialog.state.anomalyCount > 0; text: "警告 / 错误 " + dialog.state.anomalyCount; color: dialog.colors.themeColor("#ffd179", "#885510", "#ffd179"); font.pixelSize: 12 }
            }
            GridLayout {
                Layout.fillWidth: true; columns: dialog.narrow ? 4 : 7; rowSpacing: 8; columnSpacing: 8
                Ui.Combo { colors: dialog.colors; id: level; objectName: "cmb_log_level"; visible: !dialog.packet; model: ["全部级别", "Debug", "Info", "Warning", "Error"]; onActivated: dialog.applyFilter(); Layout.preferredWidth: 115; implicitHeight: 36; font.pixelSize: 13 }
                Ui.Field { colors: dialog.colors; id: category; objectName: "le_log_category"; visible: !dialog.packet; placeholderText: "模块 / 来源"; onTextChanged: dialog.applyFilter(); Layout.preferredWidth: 150; implicitHeight: 36; font.pixelSize: 13 }
                Ui.Combo { colors: dialog.colors; id: protocol; objectName: "cmb_log_protocol"; visible: dialog.packet || dialog.state.kind === -1; model: ["全部协议", "IEC 104", "MMS", "NTP"]; onActivated: dialog.applyFilter(); Layout.preferredWidth: 120; implicitHeight: 36; font.pixelSize: 13 }
                Ui.Field { colors: dialog.colors; id: channel; objectName: "le_log_channel"; visible: dialog.packet; placeholderText: "通道 / 端点"; onTextChanged: dialog.applyFilter(); Layout.preferredWidth: 150; implicitHeight: 36; font.pixelSize: 13 }
                Ui.Combo { colors: dialog.colors; id: direction; objectName: "cmb_log_direction"; visible: dialog.packet; model: ["全部方向", "发送 TX", "接收 RX"]; onActivated: dialog.applyFilter(); Layout.preferredWidth: 120; implicitHeight: 36; font.pixelSize: 13 }
                Ui.Field { colors: dialog.colors; id: search; objectName: "le_log_search"; placeholderText: dialog.packet ? "搜索报文 / HEX" : "搜索日志内容"; onTextChanged: dialog.applyFilter(); Layout.fillWidth: true; Layout.minimumWidth: 150; implicitHeight: 36; font.pixelSize: 13 }
                Ui.CheckBox { id: anomalies; colors: dialog.colors; visible: !dialog.packet; text: "仅警告 / 错误"; font.pixelSize: 12; onClicked: dialog.applyFilter() }
                Ui.Button { colors: dialog.colors; text: "重置"; implicitWidth: 64; implicitHeight: 36; font.pixelSize: 13; onClicked: dialog.resetFilters() }
            }
            RowLayout {
                Layout.fillWidth: true
                Label { text: "显示 " + dialog.state.visibleCount + " / " + dialog.state.count + " 条"; color: dialog.colors.muted; font.pixelSize: 12 }
                Item { Layout.fillWidth: true }
                Ui.CheckBox { colors: dialog.colors; id: follow; objectName: "chk_log_follow"; text: "跟随最新"; checked: true; font.pixelSize: 12; onClicked: if (checked) records.positionViewAtBeginning() }
                Ui.Button { colors: dialog.colors; objectName: "btn_log_pause"; text: dialog.state.paused ? "恢复显示" : "暂停显示"; implicitHeight: 32; font.pixelSize: 12; onClicked: dialog.state.paused = !dialog.state.paused }
                Ui.Button { colors: dialog.colors; text: dialog.detailVisible ? "收起详情" : "展开详情"; implicitHeight: 32; font.pixelSize: 12; onClicked: dialog.detailVisible = !dialog.detailVisible }
                Ui.Button { colors: dialog.colors; text: "更多 ▾"; implicitHeight: 32; font.pixelSize: 12; onClicked: more.open()
                    Ui.Menu {
                        id: more; colors: dialog.colors; y: parent.height
                        Ui.MenuItem { colors: dialog.colors; objectName: "btn_log_copy"; text: "复制筛选结果"; enabled: dialog.state.visibleCount > 0; onClicked: dialog.state.copyVisible() }
                        Ui.MenuItem { colors: dialog.colors; objectName: "btn_log_clear"; text: "清空视图"; enabled: dialog.state.count > 0 || dialog.state.pendingCount > 0; onClicked: dialog.state.clear() }
                    }
                }
            }
            GridLayout {
                Layout.fillWidth: true; Layout.fillHeight: true; columns: dialog.narrow ? 1 : 2; columnSpacing: 12; rowSpacing: 8
                Rectangle {
                    Layout.fillWidth: true; Layout.fillHeight: true; color: dialog.colors.surface; border.color: dialog.colors.edge; radius: 4
                    ColumnLayout {
                        anchors.fill: parent; spacing: 0
                        Rectangle {
                            Layout.fillWidth: true; height: 38; color: dialog.colors.color
                            RowLayout {
                                anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10; spacing: 10
                                Label { text: "时间"; Layout.preferredWidth: 92; color: dialog.colors.muted; font.pixelSize: 12 }
                                Label { text: dialog.packet ? "协议" : "级别"; Layout.preferredWidth: dialog.packet ? 70 : 64; color: dialog.colors.muted; font.pixelSize: 12 }
                                Label { text: dialog.packet ? "通道 / 端点" : "模块 / 来源"; Layout.preferredWidth: dialog.narrow ? 130 : 170; color: dialog.colors.muted; font.pixelSize: 12 }
                                Label { visible: dialog.packet || dialog.state.kind === -1; text: dialog.packet ? "方向" : "类型"; Layout.preferredWidth: 65; color: dialog.colors.muted; font.pixelSize: 12 }
                                Label { visible: dialog.packet; text: "字节"; Layout.preferredWidth: 42; color: dialog.colors.muted; font.pixelSize: 12 }
                                Label { text: dialog.state.kind === 2 ? "事件 / 指标" : "内容摘要"; Layout.fillWidth: true; color: dialog.colors.muted; font.pixelSize: 12 }
                            }
                        }
                        ListView {
                            id: records; objectName: "lsv_log_records"
                            Layout.fillWidth: true; Layout.fillHeight: true; clip: true; model: dialog.state.table
                            boundsBehavior: Flickable.StopAtBounds
                            ScrollBar.vertical: Ui.ScrollBar { colors: dialog.colors }
                            onMovementStarted: follow.checked = false
                            delegate: Rectangle {
                                id: entry
                                required property int index
                                required property string recordedAt
                                required property int severity
                                required property string category
                                required property string recordId
                                required property int kind
                                required property string protocol
                                required property string channel
                                required property string direction
                                required property int byteCount
                                required property string summary
                                required property string message
                                function copyTexts() {
                                    const cells = [recordedAt, dialog.packet ? protocol : ["Debug", "Info", "Warning", "Error"][severity],
                                                   dialog.packet ? channel || "未提供" : category]
                                    if (dialog.packet || dialog.state.kind === -1)
                                        cells.push(dialog.packet ? direction === "TX" ? "发送 TX" : direction === "RX" ? "接收 RX" : "—" : ["系统", "报文", "性能"][kind])
                                    if (dialog.packet) cells.push(byteCount < 0 ? "—" : String(byteCount))
                                    cells.push(message)
                                    return cells
                                }
                                width: records.width; height: 42
                                color: dialog.state.selected.recordId === recordId ? dialog.colors.themeColor("#164b8b", "#edf4ff", "#1c2b3f") : index % 2 ? dialog.colors.color : dialog.colors.surface
                                RowLayout {
                                    anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10; spacing: 10
                                    LogCell { copySource: entry; text: entry.recordedAt; Layout.preferredWidth: 92; font.pixelSize: 12; color: dialog.colors.muted }
                                    LogCell { copySource: entry; text: dialog.packet ? entry.protocol : ["Debug", "Info", "Warning", "Error"][entry.severity]; Layout.preferredWidth: dialog.packet ? 70 : 64; font.pixelSize: 12; color: entry.severity >= 2 ? dialog.colors.themeColor("#ffd179", "#885510", "#ffd179") : dialog.colors.accent; elide: Text.ElideRight }
                                    LogCell { copySource: entry; text: dialog.packet ? entry.channel || "未提供" : entry.category; Layout.preferredWidth: dialog.narrow ? 130 : 170; font.pixelSize: 12; color: dialog.colors.muted; textFormat: Text.PlainText; elide: Text.ElideRight }
                                    LogCell { copySource: entry; visible: dialog.packet || dialog.state.kind === -1; text: dialog.packet ? entry.direction === "TX" ? "发送 TX" : entry.direction === "RX" ? "接收 RX" : "—" : ["系统", "报文", "性能"][entry.kind]; Layout.preferredWidth: 65; font.pixelSize: 12; color: dialog.colors.accent }
                                    LogCell { copySource: entry; visible: dialog.packet; text: entry.byteCount < 0 ? "—" : entry.byteCount; Layout.preferredWidth: 42; font.pixelSize: 12; color: dialog.colors.muted }
                                    LogCell { objectName: "lbl_log_content_" + entry.recordId; copySource: entry; text: entry.summary; copyText: entry.message; Layout.fillWidth: true; font.pixelSize: 13; color: dialog.colors.ink; textFormat: Text.PlainText; elide: Text.ElideRight }
                                }
                                MouseArea { anchors.fill: parent; onClicked: { follow.checked = false; dialog.state.selectRow(entry.index) } }
                            }
                            Label { anchors.centerIn: parent; visible: records.count === 0; text: dialog.state.count > 0 ? "没有符合筛选条件的日志" : "等待本次运行日志"; color: dialog.colors.muted; font.pixelSize: 13 }
                        }
                    }
                }
                LogDetailPanel { state: dialog.state; colors: dialog.colors; visible: dialog.detailVisible; Layout.preferredWidth: dialog.narrow ? -1 : 350; Layout.preferredHeight: dialog.narrow ? 220 : -1; Layout.fillWidth: dialog.narrow; Layout.fillHeight: !dialog.narrow }
            }
            Label { Layout.fillWidth: true; text: "每类保留最近 2000 条（另有内存上限），最新在上。清空仅影响视图，落盘日志仍保留。" + (dialog.state.dropped ? " · 当前类型已淘汰 " + dialog.state.dropped + " 条" : ""); color: dialog.colors.muted; font.pixelSize: 12; wrapMode: Text.Wrap }
        }
        LogExportPanel { id: exportPanel; visible: dialog.viewMode !== 0; state: dialog.exportState; colors: dialog.colors; Layout.fillWidth: true; Layout.fillHeight: true; onBackRequested: dialog.viewMode = 0 }
    }
}
