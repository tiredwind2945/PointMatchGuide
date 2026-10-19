import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import "controls" as Ui

ScrollView {
    id: viewport
    objectName: "scv_station_automatic"
    required property QtObject imports
    required property QtObject workflow
    required property QtObject colors
    property bool backendView: false
    property Component statusBarContent: footer
    implicitHeight: 0
    contentWidth: availableWidth
    contentHeight: page.implicitHeight
    clip: true
    rightPadding: 10
    ScrollBar.vertical: Ui.ScrollBar { colors: viewport.colors }
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
Column {
    id: page
    width: viewport.availableWidth
    readonly property QtObject imports: viewport.imports
    readonly property QtObject workflow: viewport.workflow
    readonly property QtObject colors: viewport.colors
    readonly property QtObject automatic: imports.simulation.automatic
    readonly property QtObject backend: imports.simulation.backend
    spacing: 10
    component Action: Ui.Button { colors: page.colors }
    Ui.TableCopyMenu { id: tableCopyMenu; colors: page.colors }
    Component {
        id: footer
        RowLayout {
            spacing: 16
            Label { color: page.colors.muted; text: "104 " + page.imports.network.channels.filter(channel => channel.enabled && channel.status === "已连接").length + "/" + page.imports.network.channels.filter(channel => channel.enabled).length + "　61850 " + page.imports.network.serverConnectionStatus; elide: Text.ElideRight; Layout.maximumWidth: 260 }
            Label { color: page.colors.muted; text: "主站遥信 " + page.automatic.statistics.total + "　104 通过 " + page.automatic.statistics.received + "　最终通过 " + page.automatic.statistics.passed + "　异常 " + page.automatic.statistics.exceptions; elide: Text.ElideRight; Layout.fillWidth: true }
            Label { color: page.colors.accent; text: page.automatic.phase; elide: Text.ElideRight; Layout.maximumWidth: 400 }
        }
    }
    Rectangle {
        id: taskCard
        width: page.width
        height: implicitHeight
        implicitHeight: taskContent.implicitHeight + 24
        radius: 8; color: page.colors.surface; border.color: page.colors.edge
        ColumnLayout {
            id: taskContent
            anchors.fill: parent; anchors.margins: 12; spacing: 10
            Label { text: "自动遥信校核与后台日志核对"; font.pixelSize: 18; font.bold: true; color: page.colors.ink }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; text: "以主站点表全部遥信为本轮基准：每点将当前模拟值变位一次 → 网关机 104 回传 → 导入监控后台日志 → 按主站点名逐条核对。搜索只改变显示。" }
            Flow {
                Layout.fillWidth: true; spacing: 10
                Row {
                    spacing: 8
                    Label { anchors.verticalCenter: parent.verticalCenter; text: "发送间隔（ms）"; color: page.colors.ink }
                    Ui.SpinBox { id: interval; objectName: "spb_simulation_interval"; colors: page.colors; from: 10; to: 300000; value: 200; editable: true; enabled: !page.automatic.busy && !page.backend.busy && !page.backend.capturing; Accessible.name: "自动遥信发送间隔，毫秒" }
                }
                Action { objectName: "btn_simulation_start"; text: "开始自动校核"; primary: true; enabled: page.automatic.canStart; toolTipText: page.automatic.startHint; onClicked: page.automatic.start(interval.value) }
                Action { objectName: "btn_simulation_pause"; text: page.automatic.paused ? "继续自动发送" : "暂停后续发送"; enabled: page.automatic.running; onClicked: page.automatic.paused ? page.automatic.resume() : page.automatic.pause() }
                Action { objectName: "btn_simulation_stop"; text: "结束本轮发送"; enabled: page.automatic.running; onClicked: page.automatic.stop() }
                Action { text: "通道配置"; enabled: !page.automatic.busy; onClicked: page.workflow.currentPage = 2 }
                Action { objectName: "btn_simulation_retry_save"; text: "重试结果保存"; visible: page.automatic.saveFailed; onClicked: page.automatic.retrySave() }
            }
            Label { objectName: "lbl_simulation_start_hint"; Layout.fillWidth: true; wrapMode: Text.Wrap; visible: !page.automatic.canStart && !page.automatic.busy; text: page.automatic.startHint; color: page.colors.accent }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: page.automatic.message.length > 0; text: page.automatic.message; color: page.colors.accent }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: page.automatic.running; text: "暂停只停止后续发送，仍采集已发点的反馈；继续不会重发已发点。结束后保留实际模拟值。"; color: page.colors.muted }
        }
    }
    Rectangle {
        id: logCard
        width: page.width
        height: implicitHeight
        implicitHeight: logContent.implicitHeight + 24
        radius: 8; color: page.colors.surface; border.color: page.colors.edge
        ColumnLayout {
            id: logContent
            anchors.fill: parent; anchors.margins: 12; spacing: 8
            Flow {
                Layout.fillWidth: true; spacing: 10
                Label { text: "后台日志核对（必需）"; color: page.colors.ink; font.bold: true; height: 40; verticalAlignment: Text.AlignVCenter }
                Action { objectName: "btn_backend_import"; text: "导入本轮后台日志"; enabled: page.automatic.hasCurrentRun && page.backend.canImport; onClicked: importLog.open() }
                Action { objectName: "btn_backend_verify"; text: page.backend.busy ? "处理中…" : "执行日志核对"; enabled: page.automatic.hasCurrentRun && page.backend.canVerify; primary: true; onClicked: page.backend.verify(Number(threshold.text), windowSeconds.value) }
                Action { objectName: "btn_backend_export"; text: "导出核对明细"; enabled: page.automatic.hasCurrentRun && page.backend.canExport; onClicked: exportLog.open() }
                Action { objectName: "btn_backend_retry_save"; text: "重试证据保存"; visible: page.backend.persistenceFailed; onClicked: page.backend.retryCaptureSave() }
                Action { text: "核对规则与证据"; checkable: true; checked: advanced.visible; onClicked: advanced.visible = !advanced.visible }
            }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: (page.automatic.hasCurrentRun ? page.backend.source : "等待导入本轮后台日志") + "　" + page.automatic.phase; color: page.colors.muted }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: page.automatic.hasCurrentRun && page.backend.message.length > 0; text: page.backend.message; color: page.colors.accent }
            ColumnLayout {
                id: advanced; visible: false; Layout.fillWidth: true
                Flow {
                    Layout.fillWidth: true; spacing: 10
                    Row {
                        spacing: 8
                        Label { text: "名称匹配阈值（0～1）"; color: page.colors.ink; anchors.verticalCenter: parent.verticalCenter }
                        Ui.Field { id: threshold; colors: page.colors; text: "1.0"; implicitWidth: 80; enabled: !page.backend.busy; Accessible.name: "主站点名与后台对象名称匹配阈值，1表示完全匹配" }
                    }
                    Row {
                        spacing: 8
                        Label { text: "配对时间窗（秒）"; color: page.colors.ink; anchors.verticalCenter: parent.verticalCenter }
                        Ui.SpinBox { id: windowSeconds; colors: page.colors; from: 1; to: 3600; value: 60; editable: true; enabled: !page.backend.busy }
                    }
                }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; text: "默认按主站点名完全匹配，再核对状态与时间；同名歧义不判通过。东方电子请选择“历史事项表”（可无扩展名）。导入新日志后须重新核对。" }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; text: "本轮任务：" + (page.backend.revisionSummary.sourceRunId || "尚未开始") + "　日志 SHA-256：" + (page.backend.revisionSummary.sourceSha256 || "尚未导入") }
            }
        }
    }
    Rectangle {
        id: tableCard
        width: page.width
        height: Math.max(320, viewport.availableHeight - taskCard.height - logCard.height - 2 * page.spacing)
        implicitHeight: 320
        color: page.colors.surface; radius: 8; border.color: page.colors.edge
        ColumnLayout {
            anchors.fill: parent; anchors.margins: 12; spacing: 8
            RowLayout {
                Layout.fillWidth: true
                Label { text: "主站遥信点表 · 本轮结果"; color: page.colors.ink; font.bold: true }
                Ui.CheckBox { id: problems; colors: page.colors; text: "仅看异常"; onClicked: page.automatic.filter(search.text, checked) }
                Ui.Field { id: search; objectName: "le_simulation_search"; colors: page.colors; Layout.fillWidth: true; Layout.minimumWidth: 100; placeholderText: "搜索主站点号 / 点名 / IOA / Reference"; onTextEdited: page.automatic.filter(text, problems.checked) }
            }
            HorizontalHeaderView {
                syncView: table; Layout.fillWidth: true; clip: true
                delegate: Rectangle {
                    required property var display
                    implicitHeight: 40; color: page.colors.themeColor("#123d7a", "#f8fafc", "#181f27")
                    Label { anchors.fill: parent; anchors.margins: 8; text: display; color: page.colors.ink; verticalAlignment: Text.AlignVCenter }
                }
            }
            TableView {
                id: table; objectName: "tbv_simulation_points"; Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 140
                model: page.automatic.table; clip: true
                columnWidthProvider: column => [100,260,100,140,100,180,160,160,350,300][column]
                rowHeightProvider: row => 42
                ScrollBar.horizontal: Ui.ScrollBar { colors: page.colors }
                ScrollBar.vertical: Ui.ScrollBar { colors: page.colors }
                delegate: Rectangle {
                    required property int row
                    required property int column
                    required property var display
                    required property string resultStatus
                    color: row % 2 ? page.colors.themeColor("#1a315f", "#f6f8fb", "#151c23") : page.colors.surface
                    Label {
                        anchors.fill: parent; anchors.margins: 8; text: display; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter
                        color: column === 7 && resultStatus === "PASS" ? page.colors.themeColor("#62e7b2", "#248360", "#58e58c") : column === 7 && ["FAIL","SKIP","TIMEOUT","UNKNOWN"].includes(resultStatus) ? page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c") : page.colors.ink
                    }
                    MouseArea { anchors.fill: parent; onDoubleClicked: { page.automatic.showDetails(row); details.open() } }
                    TapHandler { acceptedButtons: Qt.RightButton; onTapped: eventPoint => tableCopyMenu.openModelCell(parent, eventPoint.position, page.automatic.table, row, column) }
                }
                Label { anchors.centerIn: parent; visible: table.rows === 0; text: page.automatic.ready ? "当前筛选没有匹配的主站遥信" : "请导入主站点表并检查遥信关联"; color: page.colors.muted }
            }
            Label { text: "双击查看本点 104 实收与后台匹配记录；未映射及未收到的点始终计入本轮基准。"; color: page.colors.muted; Layout.fillWidth: true; wrapMode: Text.Wrap }
        }
    }
    FileDialog { id: importLog; title: "导入本轮监控后台遥信日志"; fileMode: FileDialog.OpenFile; nameFilters: ["遥信日志 (*.csv *.txt *.xlsx)", "所有文件 (*)"]; onAccepted: page.backend.importLog(selectedFile) }
    FileDialog { id: exportLog; title: "导出本轮后台日志核对明细"; fileMode: FileDialog.SaveFile; defaultSuffix: "xlsx"; nameFilters: ["Excel (*.xlsx)"]; onAccepted: page.backend.exportResults(selectedFile) }
    Ui.ThemedDialog {
        id: details; parent: Overlay.overlay; colors: page.colors; anchors.centerIn: parent; modal: true
        title: "本轮遥信完整记录"; width: Math.min(900, page.width - 24); height: Math.min(600, page.height - 24); standardButtons: Dialog.Close
        contentItem: ScrollView { TextArea { text: page.automatic.detail; readOnly: true; selectByMouse: true; wrapMode: Text.Wrap; color: page.colors.ink } }
    }
}
}
