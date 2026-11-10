import QtQuick
import "controls" as Ui
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

ColumnLayout {
    id: page
    required property QtObject backend
    required property QtObject colors
    spacing: 12
    component Action: Ui.Button { colors: page.colors }
    function updateFilter() { backend.filter(view.currentIndex,search.text,problems.checked) }
    Ui.TableCopyMenu { id: tableCopyMenu; colors: page.colors }
    Label { Layout.fillWidth: true; text: backend.message; visible: text.length>0; wrapMode: Text.Wrap; color: page.colors.accent }
    Rectangle {
        Layout.fillWidth: true; Layout.fillHeight: true; color: page.colors.surface; border.color: page.colors.edge; radius: 8
        ColumnLayout {
            anchors.fill: parent; anchors.margins: 16; spacing: 14
            RowLayout {
                ColumnLayout {
                    Layout.fillWidth: true
                    Label { text: page.backend.strictSoe ? "SOE 专项核对" : "后台日志比对"; font.bold: true; font.pixelSize: 18; color: page.colors.ink }
                    Label { text: page.backend.capturing ? "正在采集当前任务遥信" : page.backend.source; color: page.colors.muted; elide: Text.ElideMiddle; Layout.fillWidth: true }
                }
                Action { objectName: "btn_backend_import"; text: "导入后台日志"; enabled: page.backend.canImport; onClicked: importFile.open() }
                Action { objectName: "btn_backend_export"; text: "导出比对明细"; enabled: page.backend.canExport; onClicked: exportFile.open() }
                Action { objectName: "btn_backend_retry_save"; text: "重试证据保存"; visible: page.backend.persistenceFailed; onClicked: page.backend.retryCaptureSave() }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: page.colors.edge }
            Ui.Combo {
                objectName: "cmb_backend_check_revision"; colors: page.colors
                Layout.fillWidth: true; model: page.backend.revisions; textRole: "title"; valueRole: "id"
                enabled: !page.backend.busy && !page.backend.capturing && !page.backend.persistenceFailed
                currentIndex: {for(let i=0;i<page.backend.revisions.length;i++)if(page.backend.revisions[i].id===page.backend.selectedRevision)return i;return 0}
                onActivated: page.backend.selectRevision(currentValue)
            }
            Label { objectName: "lbl_backend_revision_mode"; Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.accent; text: page.backend.historical
                ? "历史核对修订 · 只读查看/导出。返回当前投影后才能新增日志、核对或继验；当前结果不随历史查看改变。"
                : "当前投影 · 导入和核对各自追加新修订，旧日志、规则和结果保留。" }
            Label { objectName: "lbl_backend_revision_rules"; Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; text:
                "核对修订 " + page.backend.revisionSummary.revision + " · 操作员 " + (page.backend.revisionSummary.operatorName || "—") + " · 时间 " + (page.backend.revisionSummary.createdAt || "—")
                + " · 当时源事件 " + page.backend.revisionSummary.sourceEventCount + " 条 · " + page.backend.revisionSummary.checkKind
                + " · 名称阈值 " + page.backend.revisionSummary.nameThreshold + " · 候选窗 " + page.backend.revisionSummary.windowSeconds + " s · 容差 ±" + page.backend.revisionSummary.toleranceMs + " ms" }
            Label { objectName: "lbl_backend_revision_sha"; Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; text: "后台文件 SHA-256  " + (page.backend.revisionSummary.sourceSha256 || "—") }
            Label { objectName: "lbl_backend_revision_source"; Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; text: "核对轮次 " + page.backend.revisionSummary.runId + " · 来源 " + (page.backend.revisionSummary.sourceKind || "普通日志") + " / " + (page.backend.revisionSummary.sourceRunId || "未关联执行批次") }
            Flow {
                Layout.fillWidth: true; spacing: 16
                Row {
                    spacing: 8
                    Label { text: "名称阈值"; color: page.colors.ink; anchors.verticalCenter: parent.verticalCenter }
                    Ui.Field { colors: page.colors; id: threshold; text: page.backend.strictSoe ? "1.0" : "0.5"; implicitWidth: 90; enabled: !page.backend.busy && !page.backend.capturing && !page.backend.historical; selectByMouse: true }
                    Label { text: "配对时间窗（秒）"; color: page.colors.ink; anchors.verticalCenter: parent.verticalCenter }
                    Ui.SpinBox { colors: page.colors; id: windowSeconds; from: 1; to: 3600; value: 60; editable: true; enabled: !page.backend.busy && !page.backend.capturing && !page.backend.historical }
                    Label { text: "SOE 容差（毫秒）"; visible: page.backend.strictSoe; color: page.colors.ink; anchors.verticalCenter: parent.verticalCenter }
                    Ui.SpinBox { colors: page.colors; id: toleranceMs; objectName: "spb_backend_soe_tolerance"; from: 0; to: 300000; value: 0; editable: true; visible: page.backend.strictSoe; enabled: !page.backend.busy && !page.backend.capturing && !page.backend.historical }
                    Action { objectName: "btn_backend_verify"; text: page.backend.busy ? "处理中…" : page.backend.strictSoe ? "核对 SOE" : "开始比对"; primary: true; enabled: page.backend.canVerify; onClicked: {
                        const value = threshold.text.trim().length ? Number(threshold.text) : NaN
                        if(page.backend.strictSoe) page.backend.verifySoe(value,windowSeconds.value,toleranceMs.value)
                        else page.backend.verify(value,windowSeconds.value)
                    } }
                }
            }
            Label { Layout.fillWidth: true; text: page.backend.strictSoe
                ? "导入相同验收批次的遥信日志，核对状态、完整源时标和毫秒差。东方电子使用“历史事项表”中的 RTUSOE；后台存盘时间不能替代源时标，普通变位、操作和停闪记录不补作 SOE。配对时间窗只用于查找候选，不能替代 SOE 容差。"
                : "先执行站内遥信对点，再导入本轮后台日志。东方电子选择“历史事项表”（可无扩展名）；优先核对普通变位，排除遥控、停闪及人工置入。同名歧义须核实，一条后台记录只参与一次比对。"; wrapMode: Text.Wrap; color: page.colors.muted }
            Label { Layout.fillWidth: true; text: page.backend.summary; color: page.colors.ink }
            RowLayout {
                Ui.Combo { colors: page.colors; id: view; objectName: "cmb_backend_view"; model: ["比对结果","主站实收遥信","后台日志"]; onActivated: page.updateFilter() }
                Ui.CheckBox { colors: page.colors; id: problems; text: "仅看问题"; visible: view.currentIndex===0; onClicked: page.updateFilter() }
                Item { Layout.fillWidth: true }
                Ui.Field { colors: page.colors; id: search; objectName: "le_backend_search"; implicitWidth: 300; placeholderText: view.currentIndex===1 ? "搜索值 / 品质 / 时间" : "搜索名称 / 日志内容"; onTextEdited: page.updateFilter() }
            }
            ColumnLayout {
                Layout.fillWidth: true; Layout.fillHeight: true; spacing: 0
                HorizontalHeaderView {
                    syncView: table; Layout.fillWidth: true; clip: true
                    delegate: Rectangle {
                        required property var display
                        implicitHeight: 40; implicitWidth: 180
                        color: page.colors.themeColor("#123d7a", "#f8fafc", "#181f27"); border.color: page.colors.edge
                        Label { anchors.fill: parent; anchors.margins: 8; text: display; color: page.colors.ink; font.bold: true; verticalAlignment: Text.AlignVCenter }
                    }
                }
                TableView {
                    id: table; objectName: "tbv_backend_results"
                    Layout.fillWidth: true; Layout.fillHeight: true; model: page.backend.table; clip: true
                    columnSpacing: 0; rowSpacing: 0
                    columnWidthProvider: function(column) { if(view.currentIndex===0) return [90,240,100,110,200,200,200,140,140,140,220,160,300][column] || 180; return Math.max(160,(table.width-8)/table.columns) }
                    rowHeightProvider: function(row) { return 38 }
                    ScrollBar.horizontal: Ui.ScrollBar { colors: page.colors } ScrollBar.vertical: Ui.ScrollBar { colors: page.colors }
                    delegate: Rectangle {
                        required property int row
                        required property int column
                        required property var display
                        TapHandler {
                            acceptedButtons: Qt.RightButton
                            onTapped: eventPoint => tableCopyMenu.openModelCell(parent, eventPoint.position, page.backend.table, row, column)
                        }
                        implicitHeight: 38; implicitWidth: 180
                        color: cellHover.hovered ? (page.colors.themeColor("#164b8b", "#e8f3ff", "#1c2b3f")) : row%2 ? (page.colors.themeColor("#1a315f", "#f6f8fb", "#151c23")) : page.colors.surface
                        HoverHandler { id: cellHover }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.colors.edge; opacity: 0.5 }
                        Label { anchors.fill: parent; anchors.margins: 8; text: display; color: display==="一致" ? "#248360" : display==="可疑" || display==="未找到" || display==="未映射" || display==="多报" ? "#cc5353" : page.colors.ink; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter }
                        MouseArea { anchors.fill: parent; onDoubleClicked: {page.backend.showDetails(row);details.open()} }
                    }
                    Label { anchors.centerIn: parent; visible: table.rows===0; text: page.backend.busy ? "正在处理…" : "暂无记录 · 完成遥信任务并导入后台日志后开始比对"; color: page.colors.muted }
                }
            }
            Label { text: "双击查看完整记录 · 导出包含所选修订、全过程历史及原始证据，不受筛选影响"; color: page.colors.muted }
        }
    }
    FileDialog { id: importFile; title: "导入本轮后台遥信日志"; nameFilters: ["所有文件 (*)", "后台日志 (*.csv *.txt *.xlsx)"]; onAccepted: page.backend.importLog(selectedFile) }
    FileDialog { id: exportFile; title: "导出后台比对明细"; fileMode: FileDialog.SaveFile; nameFilters: ["Excel 文件 (*.xlsx)"]; defaultSuffix: "xlsx"; onAccepted: page.backend.exportResults(selectedFile) }
    Ui.ThemedDialog { id: details; colors: page.colors; anchors.centerIn: parent; title: "后台验证记录"; width: Math.min(800,page.width-32); modal: true; standardButtons: Dialog.Close; contentItem: TextArea { background: Rectangle { color: "transparent" } text: page.backend.detail; readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap; color: page.colors.ink } }
}
