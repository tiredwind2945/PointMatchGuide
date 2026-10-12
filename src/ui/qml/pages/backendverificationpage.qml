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
                    Label { text: "后台日志比对"; font.bold: true; font.pixelSize: 18; color: page.colors.ink }
                    Label { text: page.backend.capturing ? "正在采集当前任务遥信" : page.backend.source; color: page.colors.muted; elide: Text.ElideMiddle; Layout.fillWidth: true }
                }
                Action { objectName: "btn_backend_import"; text: "导入后台日志"; enabled: page.backend.canImport; onClicked: importFile.open() }
                Action { objectName: "btn_backend_export"; text: "导出比对明细"; enabled: page.backend.canExport; onClicked: exportFile.open() }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: page.colors.edge }
            Flow {
                Layout.fillWidth: true; spacing: 16
                Row {
                    spacing: 8
                    Label { text: "名称阈值"; color: page.colors.ink; anchors.verticalCenter: parent.verticalCenter }
                    Ui.Field { colors: page.colors; id: threshold; text: "0.5"; implicitWidth: 90; enabled: !page.backend.busy && !page.backend.capturing; selectByMouse: true }
                    Label { text: "时间窗（秒）"; color: page.colors.ink; anchors.verticalCenter: parent.verticalCenter }
                    Ui.SpinBox { colors: page.colors; id: windowSeconds; from: 1; to: 3600; value: 60; editable: true; enabled: !page.backend.busy && !page.backend.capturing }
                    Action { objectName: "btn_backend_verify"; text: page.backend.busy ? "处理中…" : "开始比对"; primary: true; enabled: page.backend.canVerify; onClicked: page.backend.verify(threshold.text.trim().length ? Number(threshold.text) : NaN,windowSeconds.value) }
                }
            }
            Label { Layout.fillWidth: true; text: "先执行站内遥信对点，再导入本轮后台日志。以主站点表名称匹配，一条后台记录只参与一次比对。"; wrapMode: Text.Wrap; color: page.colors.muted }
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
                    columnWidthProvider: function(column) { if(view.currentIndex===0) return [90,240,100,110,200,200,200,140,140,140,220,160,300][column]; return Math.max(160,(table.width-8)/table.columns) }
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
                        Label { anchors.fill: parent; anchors.margins: 8; text: display; color: display==="一致" ? "#248360" : display==="可疑" || display==="未找到" || display==="未映射" ? "#cc5353" : page.colors.ink; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter }
                        MouseArea { anchors.fill: parent; onDoubleClicked: {page.backend.showDetails(row);details.open()} }
                    }
                    Label { anchors.centerIn: parent; visible: table.rows===0; text: page.backend.busy ? "正在处理…" : "暂无记录 · 完成遥信任务并导入后台日志后开始比对"; color: page.colors.muted }
                }
            }
            Label { text: "双击查看完整记录 · 导出包含本轮全部已保存结果，不受筛选影响"; color: page.colors.muted }
        }
    }
    FileDialog { id: importFile; title: "导入本轮后台日志"; nameFilters: ["后台日志 (*.csv *.txt *.xlsx)"]; onAccepted: page.backend.importLog(selectedFile) }
    FileDialog { id: exportFile; title: "导出后台比对明细"; fileMode: FileDialog.SaveFile; nameFilters: ["Excel 文件 (*.xlsx)"]; defaultSuffix: "xlsx"; onAccepted: page.backend.exportResults(selectedFile) }
    Ui.ThemedDialog { id: details; colors: page.colors; anchors.centerIn: parent; title: "后台验证记录"; width: Math.min(800,page.width-32); modal: true; standardButtons: Dialog.Close; contentItem: TextArea { text: page.backend.detail; readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap; color: page.colors.ink } }
}
