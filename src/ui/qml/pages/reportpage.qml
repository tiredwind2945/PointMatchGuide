import QtQuick
import "controls" as Ui
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

ScrollView {
    id: viewport
    required property QtObject report
    required property QtObject workflow
    required property QtObject colors
    contentWidth: availableWidth
    clip: true
    rightPadding: ScrollBar.vertical.visible ? ScrollBar.vertical.width : 0
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
ColumnLayout {
    id: page
    width: viewport.availableWidth
    height: Math.max(viewport.availableHeight, width >= 1080 ? 640 : 730)
    readonly property QtObject report: viewport.report
    readonly property QtObject workflow: viewport.workflow
    readonly property QtObject colors: viewport.colors
    property int resultFilter: 0
    readonly property bool preAcceptance: report.summary.mode === "master_station_simulation"
    readonly property bool station: report.summary.mode === "station_remote_check"
    readonly property string fullExportDescription: page.preAcceptance ? "按导出范围生成报告；页面筛选仅影响显示。" : "导出完整报告，共 " + report.summary.count + " 条明细；筛选仅影响页面显示。"
    onVisibleChanged: if (report) report.setActive(visible)
    Component.onCompleted: report.setActive(visible)
    spacing: 10
    component Action: Ui.Button { colors: page.colors }
    component HeaderAction: Action { implicitHeight: 36 }
    function applyFilter() { report.filter(resultFilter, type.currentIndex ? type.currentText : "", search.text) }
    Ui.TableCopyMenu { id: tableCopyMenu; colors: page.colors }
    Rectangle {
        objectName: "bar_report_header"
        Layout.fillWidth: true
        implicitHeight: Math.max(64, reportHeader.implicitHeight + 20)
        radius: 8; color: page.colors.surface; border.color: page.colors.edge
        GridLayout {
            id: reportHeader
            anchors.fill: parent; anchors.margins: 12; anchors.topMargin: 10; anchors.bottomMargin: 10
            columns: width >= 900 ? 2 : 1
            columnSpacing: 12; rowSpacing: 8
            ColumnLayout {
                Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 3
                Label { objectName: "lbl_page_title"; Layout.fillWidth: true; elide: Text.ElideRight; text: "执行报告"; font.pixelSize: 13; font.bold: true; color: page.colors.ink }
                Label { Layout.fillWidth: true; elide: Text.ElideRight; text: page.report.summary.stationAutomatic ? "本轮主站遥信、网关机实收与后台日志核对结果" : page.preAcceptance ? "查看厂站侧人工预验收批次、接收记录及确认结论" : page.station ? "查看当前工程最近保存结果，定位异常点位" : "查看本地执行记录，外部验收结果需另行核对"; font.pixelSize: 13; color: page.colors.muted }
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight; spacing: 6
                HeaderAction { objectName: "btn_report_back"; text: "返回工作台"; enabled: page.workflow.navigation[3].available; onClicked: page.workflow.currentPage=3 }
                HeaderAction { objectName: "btn_report_refresh"; text: page.report.busy ? "处理中…" : "刷新"; enabled: !page.report.busy; onClicked: page.report.refresh() }
                HeaderAction { objectName: "btn_report_verify"; text: "校验报告"; enabled: !page.report.busy; onClicked: verifyFile.open() }
                HeaderAction {
                    objectName: "btn_report_excel"; text: page.preAcceptance ? "导出 Excel" : "导出完整 Excel"; primary: true
                    enabled: page.report.canExport; onClicked: excelFile.open()
                    Accessible.description: page.fullExportDescription
                    ToolTip.visible: hovered || activeFocus
                    ToolTip.delay: 500; ToolTip.text: page.fullExportDescription
                }
                HeaderAction {
                    objectName: "btn_report_pdf"; text: page.preAcceptance ? "导出 PDF" : "导出完整 PDF"
                    enabled: page.report.canExport; onClicked: pdfFile.open()
                    Accessible.description: page.fullExportDescription
                    ToolTip.visible: hovered || activeFocus
                    ToolTip.delay: 500; ToolTip.text: page.fullExportDescription
                }
            }
        }
    }
    Ui.Combo {
        colors: page.colors; objectName: "cmb_report_run"; visible: page.report.runs.length > 0
        model: page.report.runs; textRole: "title"; valueRole: "id"
        currentIndex: { for(let i=0;i<page.report.runs.length;i++)if(page.report.runs[i].id===(page.report.selectedRun || page.report.summary.runId))return i;return -1 }
        onActivated: page.report.selectRun(currentValue)
    }
    RowLayout {
        visible: page.preAcceptance
        Label { text: "导出范围"; color: page.colors.muted }
        Ui.Combo { id: exportScope; objectName: "cmb_report_export_scope"; colors: page.colors; model: ["综合报告", "遥信报告", "遥测报告"] }
        Label { text: "明细按所选类型导出；过程审计保留完整批次。"; color: page.colors.muted }
    }
    Label { Layout.fillWidth: true; text: page.report.message; visible: text.length>0; wrapMode: Text.Wrap; color: page.colors.accent }
    GridLayout {
        Layout.fillWidth: true
        columns: page.width >= 1080 ? 5 : 4
        columnSpacing: 10
        rowSpacing: 10
        Rectangle {
            id: overview
            objectName: "card_report_overview"
            Layout.fillWidth: true
            Layout.columnSpan: page.width >= 1080 ? 1 : 4
            Layout.preferredWidth: page.width >= 1080 ? 460 : page.width
            implicitHeight: overviewContent.implicitHeight + 28
            radius: 8; color: page.colors.surface; border.color: page.colors.edge
            ColumnLayout {
                id: overviewContent
                anchors.fill: parent; anchors.margins: 14; spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: page.report.summary.title || "尚无报告数据"; font.pixelSize: 17; font.bold: true; color: page.colors.ink; Layout.fillWidth: true; elide: Text.ElideRight }
                    Label { text: page.report.summary.stationAutomatic ? "本轮任务 · 主站点表基准" : page.station ? "当前工程 · 最近结果汇总" : "运行状态 · " + (page.report.summary.runState || "—"); color: page.colors.accent; font.pixelSize: 12 }
                }
                Label { Layout.fillWidth: true; text: "快照时间  " + (page.report.summary.generated || "—") + "    可测试点  " + page.report.summary.total + (page.report.summary.stationAutomatic ? "    已判定  " : "    已执行  ") + page.report.summary.executed; color: page.colors.muted; font.pixelSize: 12; elide: Text.ElideRight }
                Rectangle { Layout.fillWidth: true; implicitHeight: 4; radius: 2; color: page.colors.edge
                    Rectangle { height: parent.height; radius: 2; width: parent.width * page.report.summary.executed / Math.max(1,page.report.summary.total); color: page.colors.accent }
                }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: page.report.summary.stationOutputCycle ? "先全点输出置分，再逐点置合、置分；初始化、合分、终态及后台核对完整通过才计为通过，通过率以本批全部主站遥信为分母。" : page.report.summary.stationAutomatic ? "每点发送一次变位，104 接收检查与本轮后台日志均一致才通过；通过率以本批全部主站遥信为分母。" : page.preAcceptance ? "结论来自现场人员确认；未确认点为未测，本报告不代表外部调度主站正式验收。" : page.station ? "逐点结果可能来自不同执行批次；通过率以已执行点计算，不代表本轮任务完成率。" : "成功只表示本地模型执行结果，不代表远动机或主站验收通过。"; color: page.colors.muted; font.pixelSize: 12 }
            }
        }
        Repeater {
            model: [{label:page.preAcceptance ? "人工确认通过" : page.station ? "已通过（点）" : "本地更新成功",value:page.report.summary.pass},{label:page.station ? "异常（点）" : "异常",value:page.report.summary.fail},{label:page.station ? "未执行（点）" : "未执行",value:page.report.summary.unexecuted},{label:page.report.summary.stationAutomatic ? "通过率（本批全部）" : page.preAcceptance ? "人工通过率（已确认）" : page.station ? "通过率（已执行）" : "本地成功率（已处理）",value:page.report.summary.rate}]
            Rectangle {
                required property var modelData
                Layout.fillWidth: true; Layout.preferredWidth: page.width >= 1080 ? 145 : 130
                implicitHeight: page.width >= 1080 ? overview.implicitHeight : 70; radius: 8; color: page.colors.surface; border.color: page.colors.edge
                ColumnLayout { anchors.fill: parent; anchors.margins: 12; spacing: 2
                    Label { Layout.fillWidth: true; text: modelData.label; color: page.colors.muted; font.pixelSize: 12; wrapMode: Text.Wrap }
                    Label { text: modelData.value; font.pixelSize: 23; font.bold: true; color: modelData.label.startsWith("异常") ? (page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c")) : modelData.label.startsWith("已通过") ? (page.colors.themeColor("#62e7b2", "#008a3d", "#58e58c")) : page.colors.ink }
                }
            }
        }
    }
    Rectangle {
        visible: page.report.summary.stationAutomatic
        Layout.fillWidth: true
        implicitHeight: automaticLogContent.implicitHeight + 24
        radius: 8; color: page.colors.surface; border.color: page.colors.edge
        ColumnLayout {
            id: automaticLogContent; anchors.fill: parent; anchors.margins: 12; spacing: 6
            Label { objectName: "lbl_report_backend_kind"; text: page.report.summary.backendLogCheckKind === "SOE" ? "本轮严格 SOE 核对 · 容差 ±" + page.report.summary.backendLogToleranceMs + " ms" : "本轮普通 LOG 核对 · 必需步骤"; font.bold: true; color: page.colors.ink }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "日志：" + (page.report.summary.backendLogSourceFile || "尚未导入"); color: page.colors.muted }
            Label { objectName: "lbl_report_backend_events"; Layout.fillWidth: true; wrapMode: Text.Wrap; text: "按事件计数：一致 " + page.report.summary.backendPass + " 条 · 可疑 " + page.report.summary.backendSuspect + " 条 · 缺报/多报等异常 " + page.report.summary.backendMissing + " 条"; color: page.colors.muted }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "同一点的各通道、各变位阶段分别核对，一个点可能对应多条事件；事件条数不等于上方点数。"; color: page.colors.muted; font.pixelSize: 12 }
        }
    }
    Rectangle {
        objectName: "grp_report_soe"
        visible: !page.report.summary.stationAutomatic && (page.station || page.preAcceptance || page.report.summary.mode === "master_station_point_match")
        Layout.fillWidth: true
        implicitHeight: soeContent.implicitHeight + 24
        radius: 8; color: page.colors.surface; border.color: page.colors.edge
        ColumnLayout {
            id: soeContent
            anchors.fill: parent; anchors.margins: 12; spacing: 5
            RowLayout {
                Layout.fillWidth: true
                Label { text: "SOE 专项核对"; font.bold: true; color: page.colors.ink; Layout.fillWidth: true }
                Label { objectName: "lbl_report_soe_status"; text: page.report.summary.soeStatus === "PASS" ? "通过" : page.report.summary.soeStatus === "FAILED" ? "未通过" : "未核对"; color: page.report.summary.soeStatus === "PASS" ? "#248360" : page.colors.accent }
                Action { objectName: "btn_report_soe_details"; text: "完整专项证据"; enabled: !page.report.busy; onClicked: {page.report.showSoeDetails();details.open()} }
            }
            Label { objectName: "lbl_report_soe_source"; Layout.fillWidth: true; wrapMode: Text.Wrap; text: "来源批次  " + (page.report.summary.soeSourceKind || "—") + " / " + (page.report.summary.soeSourceRunId || "—") + "    核对轮次  " + (page.report.summary.soeRunId || "—"); color: page.colors.muted }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "实收 SOE " + (page.report.summary.soeMasterCount || 0) + " 条 · 后台日志 " + (page.report.summary.soeHistoryCount || 0) + " 条 · 核对结果 " + (page.report.summary.soeResultCount || 0) + " 条 · 源时标容差 ±" + (page.report.summary.soeToleranceMs || 0) + " ms。"; color: page.colors.muted }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: page.report.summary.soeReason || "核对本批次实收变位与后台日志；本地执行、全动作/复归覆盖及外部主站正式验收分别判断。"; color: page.colors.muted }
            Label { objectName: "lbl_report_backend_log"; visible: page.station && page.report.summary.backendLogRunId > 0; Layout.fillWidth: true; wrapMode: Text.Wrap; text: "普通日志核对 · 轮次 " + page.report.summary.backendLogRunId + " / " + page.report.summary.backendLogState + "：一致 " + page.report.summary.backendPass + "，可疑 " + page.report.summary.backendSuspect + "，未找到/未映射 " + page.report.summary.backendMissing + "。未关联验收批次，完整记录随报告导出，不作严格 SOE 结论。"; color: page.colors.muted }
        }
    }
    Rectangle {
        Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 260; radius: 8; color: page.colors.surface; border.color: page.colors.edge
        ColumnLayout {
            anchors.fill: parent; anchors.margins: 14; spacing: 8
            RowLayout {
                Label { text: page.station ? "逐点验收明细" : "逐点执行明细"; font.bold: true; font.pixelSize: 17; color: page.colors.ink; Layout.fillWidth: true }
                Label { text: "显示 " + page.report.summary.visible + " / " + page.report.summary.count + " 条"; color: page.colors.muted }
            }
            RowLayout {
                Repeater { model: ["全部结果","异常",page.station ? "通过" : "本地成功"]
                    Action { required property int index; required property string modelData; objectName: index === 1 ? "btn_report_filter_failures" : ""; text: modelData; checked: page.resultFilter===index; onClicked: {page.resultFilter=index;page.applyFilter()} }
                }
                Item { Layout.fillWidth: true }
                Ui.Combo { colors: page.colors; id: type; model: ["全部类型","遥信","遥测","遥控","遥调"]; onActivated: page.applyFilter() }
                Ui.Field { colors: page.colors; id: search; objectName: "le_report_search"; placeholderText: "搜索点名 / IOA / 原因"; Layout.fillWidth: true; Layout.minimumWidth: 100; Layout.preferredWidth: 250; onTextEdited: page.applyFilter() }
                Action { objectName: "btn_report_clear"; text: "清除筛选"; onClicked: {page.resultFilter=0;type.currentIndex=0;search.clear();page.applyFilter()} }
            }
            ColumnLayout {
                Layout.fillWidth: true; Layout.fillHeight: true; spacing: 0
                HorizontalHeaderView {
                    syncView: table; Layout.fillWidth: true; clip: true
                    delegate: Rectangle {
                        required property var display
                        implicitHeight: 46; implicitWidth: 180; color: page.colors.themeColor("#123d7a", "#f8fafc", "#181f27"); border.color: page.colors.edge
                        Label { anchors.fill: parent; anchors.margins: 8; text: display; font.pixelSize: 13; color: page.colors.muted; verticalAlignment: Text.AlignVCenter }
                    }
                }
                TableView {
                    id: table; objectName: "tbv_report_results"; Layout.fillWidth: true; Layout.fillHeight: true; clip: true; model: page.report.table
                    columnSpacing: 0; rowSpacing: 0
                    columnWidthProvider: function(column) {return [90,Math.max(200,(table.width-810)/2),80,110,120,110,Math.max(220,(table.width-810)/2),300][column]}
                    rowHeightProvider: function(row) {return 46}
                    ScrollBar.vertical: Ui.ScrollBar { colors: page.colors } ScrollBar.horizontal: Ui.ScrollBar { colors: page.colors }
                    delegate: Rectangle {
                        required property int row
                        required property int column
                        required property var display
                        TapHandler {
                            acceptedButtons: Qt.RightButton
                            onTapped: eventPoint => tableCopyMenu.openModelCell(parent, eventPoint.position, page.report.table, row, column)
                        }
                        implicitHeight: 46; implicitWidth: 180; color: cellHover.hovered ? (page.colors.themeColor("#164b8b", "#e8f3ff", "#1c2b3f")) : row%2 ? (page.colors.themeColor("#1a315f", "#f6f8fb", "#151c23")) : page.colors.surface
                        HoverHandler { id: cellHover }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.colors.edge; opacity: 0.5 }
                        MouseArea { anchors.fill: parent; onDoubleClicked: {page.report.showDetails(row);details.open()} }
                        Label { anchors.fill: parent; anchors.margins: 8; anchors.rightMargin: column === 7 ? 112 : 8; text: display; elide: Text.ElideRight; color: display==="通过" ? "#248360" : display==="异常" || display==="超时" ? "#cc5353" : page.colors.ink; verticalAlignment: Text.AlignVCenter }
                        Action {
                            objectName: column === 7 ? "btn_report_details_" + row : ""
                            visible: column === 7
                            anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                            text: "查看详情"; implicitHeight: 32
                            activeFocusOnTab: true
                            Accessible.name: "查看第 " + (row + 1) + " 条结果详情"
                            Accessible.description: "查看完整问题说明、点位信息及阶段和通道证据"
                            onClicked: {page.report.showDetails(row);details.open()}
                        }
                    }
                    Column {
                        anchors.centerIn: parent; visible: table.rows === 0; spacing: 14
                        Label { anchors.horizontalCenter: parent.horizontalCenter; text: page.report.busy ? "正在读取已保存结果…" : "暂无符合条件的结果"; color: page.colors.ink; font.pixelSize: 16; font.weight: Font.DemiBold }
                        Label { anchors.horizontalCenter: parent.horizontalCenter; text: "调整筛选条件，或在数据模拟工作台执行任务。"; color: page.colors.muted; font.pixelSize: 13 }
                        Action { anchors.horizontalCenter: parent.horizontalCenter; text: "前往数据模拟 →"; enabled: page.workflow.navigation[3].available; onClicked: page.workflow.currentPage = 3 }
                    }
                }
            }
            Label { Layout.fillWidth: true; text: page.report.exportedPath; visible: text.length>0; elide: Text.ElideMiddle; color: page.colors.accent }
        }
    }
    FileDialog { id: excelFile; objectName: "dlg_report_excel"; title: page.preAcceptance ? "导出 Excel 验收报告（请选择新文件名）" : "导出完整 Excel 验收报告（请选择新文件名）"; fileMode: FileDialog.SaveFile; defaultSuffix: "xlsx"; nameFilters: ["Excel 报告 (*.xlsx)"]; onAccepted: page.report.exportReport(selectedFile, page.preAcceptance ? exportScope.currentIndex : 0) }
    FileDialog { id: pdfFile; objectName: "dlg_report_pdf"; title: page.preAcceptance ? "导出 PDF 验收报告（请选择新文件名）" : "导出完整 PDF 验收报告（请选择新文件名）"; fileMode: FileDialog.SaveFile; defaultSuffix: "pdf"; nameFilters: ["PDF 报告 (*.pdf)"]; onAccepted: page.report.exportReport(selectedFile, page.preAcceptance ? exportScope.currentIndex : 0) }
    FileDialog { id: verifyFile; title: "校验已封存报告"; nameFilters: ["验收报告 (*.xlsx *.pdf)"]; onAccepted: page.report.verifyReport(selectedFile) }
    Ui.ThemedDialog {
        id: details; objectName: "dlg_report_details"; colors: page.colors; title: "逐点验收详情"
        parent: Overlay.overlay
        anchors.centerIn: parent; width: Math.min(900,viewport.availableWidth-32); height: Math.min(640,viewport.availableHeight-32)
        modal: true; standardButtons: Dialog.Close
        contentItem: ScrollView {
            objectName: "scv_report_details"
            clip: true; contentWidth: availableWidth
            TextArea { background: Rectangle { color: "transparent" } objectName: "txb_report_details"; text: page.report.detail; readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap; color: page.colors.ink; Accessible.name: "完整验收证据" }
        }
    }
}

}
