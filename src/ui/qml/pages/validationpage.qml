import QtQuick
import QtQuick.Dialogs
import "controls" as Ui
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: viewport
    required property QtObject imports
    required property QtObject colors
    required property QtObject workflow
    contentWidth: availableWidth
    clip: true
    rightPadding: ScrollBar.vertical.visible ? ScrollBar.vertical.width : 0
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: Ui.ScrollBar { colors: viewport.colors }
ColumnLayout {
    id: page
    width: viewport.availableWidth
    // Only very short windows or expanded scope need page scrolling.
    height: Math.max(implicitHeight, viewport.availableHeight)
    readonly property QtObject imports: viewport.imports
    readonly property QtObject colors: viewport.colors
    readonly property QtObject workflow: viewport.workflow
    readonly property QtObject validation: imports.validation
    readonly property string exportTitle: validation.tab === 2 ? "导出一致性校验" : "导出文件校验"
    readonly property bool narrow: width < 1052
    readonly property var loadedFiles: imports.files.filter(file => file.loaded)
    property var columnWidths: []
    function columnWidth(column) {
        const available = Math.max(680, results.width)
        const defaults = [available * 0.22, available * 0.18, 110, available * 0.60 - 220, 110]
        return columnWidths[column] === undefined ? defaults[column] : columnWidths[column]
    }
    function resizeColumn(column, width) {
        const updated = columnWidths.slice()
        updated[column] = Math.max(64, Math.min(2000, width))
        columnWidths = updated
    }
    readonly property real tableWidth: [0, 1, 2, 3, 4].reduce((sum, column) => sum + columnWidth(column), 0)
    FileDialog {id:exportDialog;objectName:"dlg_validation_export";title:page.exportTitle;fileMode:FileDialog.SaveFile;nameFilters:["Excel (*.xlsx)"];onAccepted:page.validation.exportReport(page.validation.tab===2?1:0,selectedFile)}
    Ui.ThemedDialog {id:mappingDialog;colors:page.colors;objectName:"dlg_mapping_maintenance";parent:Overlay.overlay;anchors.centerIn:parent;modal:true;title:"人工映射维护";width:Math.min(1100,parent.width-32);height:Math.min(760,parent.height-112);standardButtons:Dialog.Close;contentItem:MappingPanel{imports:page.imports;colors:page.colors}}
    FileComparisonWindow { id: comparisonDialog; imports: page.imports; colors: page.colors; ownerWindow: viewport.Window.window }
    spacing: 10
    Ui.TableCopyMenu { id: tableCopyMenu; colors: page.colors }
    component ResultText: Label {
        property var copySource: null
        Ui.TableCopyHandler {
            enabled: parent.copySource !== null
            copyMenu: tableCopyMenu; cellText: parent.text
            rowProvider: () => parent.copySource.copyTexts()
        }
        textFormat: Text.PlainText
        elide: Text.ElideRight
        ToolTip.visible: truncated && (hover.hovered || activeFocus)
        ToolTip.text: text
        HoverHandler { id: hover }
    }
    component SummaryCount: RowLayout {
        required property string caption
        required property int count
        required property color valueColor
        readonly property string text: caption + "  " + (page.validation.completed ? count : "—")
        spacing: 4
        Label { text: parent.caption; color: page.colors.muted; font.pixelSize: 13 }
        Label {
            text: page.validation.completed ? parent.count : "—"
            color: parent.valueColor; font.pixelSize: 13; font.bold: true
        }
    }
    Component {
        id: validationSummary
        ColumnLayout {
            objectName: "panel_validation_summary"
            spacing: 3
            Label {
                objectName: "lbl_validation_checked_at"
                text: page.validation.running ? "校验中…"
                    : page.validation.completed && page.validation.checkedAt ? "最近校验：" + page.validation.checkedAt
                    : "最近校验：未完成"
                color: page.colors.muted; font.pixelSize: 13
                Accessible.name: text + "；" + page.validation.status
                ToolTip.visible: summaryHover.hovered
                ToolTip.text: page.validation.status
                HoverHandler { id: summaryHover }
            }
            RowLayout {
                spacing: 12
                SummaryCount {
                    objectName: "lbl_validation_error_count"
                    caption: "文件错误"; count: page.validation.stats.fileErrors || 0
                    valueColor: !page.validation.completed || count === 0 ? page.colors.muted : page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c")
                }
                SummaryCount {
                    objectName: "lbl_validation_point_count"
                    caption: "问题点"; count: page.validation.stats.problemPoints || 0
                    valueColor: !page.validation.completed || count === 0 ? page.colors.muted : page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c")
                }
                SummaryCount {
                    objectName: "lbl_validation_warning_count"
                    caption: "警告"; count: page.validation.stats.warnings || 0
                    valueColor: !page.validation.completed || count === 0 ? page.colors.muted : page.colors.themeColor("#ffd082", "#c77800", "#ffae26")
                }
            }
        }
    }
    Rectangle {
        objectName: "bar_validation_summary"
        Layout.fillWidth: true
        implicitHeight: Math.max(64, sources.implicitHeight + 20)
        color: page.colors.surface; radius: 8; border.color: page.colors.edge
        ColumnLayout {
            id: sources
            anchors.fill: parent; anchors.margins: 12; anchors.topMargin: 10; anchors.bottomMargin: 10; spacing: 10
            RowLayout {
                ColumnLayout {
                    Layout.fillWidth: page.narrow; Layout.minimumWidth: 0
                    Layout.preferredWidth: Math.min(scopeFiles.implicitWidth + 24, page.width * 0.28)
                    spacing: 3
                    Label { objectName: "lbl_validation_scope_title"; text: "本次校验范围"; font.pixelSize: 13; font.bold: true; color: page.colors.ink }
                    Label {
                        id: scopeFiles
                        objectName: "lbl_validation_scope_files"
                        Layout.fillWidth: true; Layout.minimumWidth: 0
                        text: page.loadedFiles.length ? page.loadedFiles.map(file => file.title).join("、") : "尚未导入文件"
                        color: page.colors.muted; font.pixelSize: 13; elide: Text.ElideRight
                    }
                }
                Item {
                    visible: !page.narrow
                    Layout.fillWidth: true
                    Layout.minimumWidth: wideSummary.implicitWidth
                    implicitHeight: wideSummary.implicitHeight
                    Loader {
                        id: wideSummary
                        active: !page.narrow
                        visible: active
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.verticalCenter: parent.verticalCenter
                        sourceComponent: validationSummary
                    }
                }
                Ui.Button {
                    id: scopeToggle
                    objectName: "btn_validation_scope"
                    colors: page.colors
                    checkable: true; checked: false
                    flat: true; implicitHeight: 36
                    text: checked ? "收起范围 ▴" : "展开范围 ▾"
                    Accessible.name: checked ? "收起本次校验范围" : "展开本次校验范围"
                }
                Rectangle {
                    Layout.preferredWidth: 1; Layout.preferredHeight: 24
                    Layout.leftMargin: 6; Layout.rightMargin: 6
                    color: page.colors.edge
                }
                Ui.Button {implicitHeight:36;objectName:"btn_mapping_maintenance";colors:page.colors;text:"映射维护";onClicked:{page.imports.mappings.reload();mappingDialog.open()}}
                Ui.Button {implicitHeight:36;objectName:"btn_file_comparison";colors:page.colors;text:"版本比较";onClicked:{page.imports.fileComparison.reload();comparisonDialog.open()}}
                Rectangle {
                    Layout.preferredWidth: 1; Layout.preferredHeight: 24
                    Layout.leftMargin: 6; Layout.rightMargin: 6
                    color: page.colors.edge
                }
                Ui.Button {
                    colors: page.colors; primary: true; implicitHeight: 36
                    objectName: "btn_validate"
                    text: page.validation.running ? "校验中…" : page.validation.completed ? "重新校验" : "开始校验"
                    enabled: page.validation.canStart
                    onClicked: page.validation.start()
                }
                Ui.Button {implicitHeight:36;objectName:"btn_validation_export";colors:page.colors;text:page.exportTitle;enabled:page.validation.canExport;onClicked:exportDialog.open()}
            }
            Loader {
                active: page.narrow
                visible: active
                Layout.fillWidth: true
                sourceComponent: validationSummary
            }
            RowLayout {
                objectName: "panel_validation_scope_details"
                visible: scopeToggle.checked
                spacing: 12
                Repeater {
                    model: page.imports.files
                    delegate: Rectangle {
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        implicitHeight: 76
                        color: "transparent"
                        Rectangle { width: 2; height: parent.height; color: page.colors.edge }
                        ColumnLayout {
                            anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 8; spacing: 8
                            RowLayout {
                                ResultText { text: modelData.title; font.bold: true; color: page.colors.ink }
                                Item { Layout.fillWidth: true }
                                Label { text: modelData.loaded ? "已导入" : "未导入"; color: modelData.loaded ? page.colors.accent : page.colors.muted }
                            }
                            Label {
                                Layout.fillWidth: true
                                text: modelData.loaded ? modelData.fileName : "尚未选择文件"
                                color: page.colors.muted; elide: Text.ElideMiddle
                                ToolTip.visible: sourceHover.hovered
                                ToolTip.text: modelData.filePath
                                HoverHandler { id: sourceHover }
                            }
                            Label { text: modelData.loaded ? "纳入本轮文件范围" : "本轮不参与校验"; font.pixelSize: 12; color: page.colors.muted }
                        }
                    }
                }
            }
        }
    }
    Rectangle {
        Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: page.validation.tab !== 0 ? resultLayout.implicitHeight + 24 : page.width < 720 ? 260 : 210
        color: page.colors.surface; border.color: page.colors.edge; radius: 8
        ColumnLayout {
            id: resultLayout
            anchors.fill: parent; anchors.margins: 12; spacing: 8
            GridLayout {
                Layout.fillWidth: true
                columns: page.width < 720 ? 1 : 2
                columnSpacing: 16; rowSpacing: 4
                RowLayout {
                    spacing: 0
                    Repeater {
                        model: ["校验总览", "文件校验", "一致性校验"]
                        delegate: Ui.Tab {
                            colors: page.colors
                            focusBorder: false
                            required property int index
                            required property string modelData
                            objectName: "btn_validation_tab_" + index
                            text: modelData
                            checked: page.validation.tab === index
                            onClicked: page.validation.tab = index
                        }
                    }
                }
                RowLayout {
                    visible: page.validation.tab === 0
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    Ui.CheckBox { colors: page.colors;
                        objectName: "chk_validation_issues"
                        text: "仅看问题"; checked: page.validation.onlyIssues
                        onClicked: page.validation.onlyIssues = checked
                    }
                    Ui.Field { colors: page.colors;
                        objectName: "le_validation_search"
                        Layout.preferredWidth: 260
                        placeholderText: "搜索校验项 / 点号 / 引用"
                        text: page.validation.search
                        onTextEdited: page.validation.search = text
                    }
                }
            }
            Loader {
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.minimumHeight: visible && item ? item.implicitHeight : 0
                visible: page.validation.tab === 1
                Component.onCompleted: setSource("qrc:/qml/filecheckpanel.qml", {"colors": page.colors, "validation": page.validation})
            }
            Loader {
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.minimumHeight: visible && item ? item.implicitHeight : 0
                visible: page.validation.tab === 2
                Component.onCompleted: setSource("qrc:/qml/coherencepanel.qml", {"colors": page.colors, "validation": page.validation})
            }
            Rectangle {
                visible: page.validation.tab === 0
                Layout.fillWidth: true; implicitHeight: 34
                color: page.colors.themeColor("#123d7a", "#f8fafc", "#181f27")
                clip: true
                Row {
                    x: -results.contentX
                    Repeater {
                        model: ["校验项目", "数据来源", "结果", "检查说明", "操作"]
                        delegate: Item {
                            id: headerCell
                            required property int index
                            required property string modelData
                            width: page.columnWidth(index); height: 34
                            Label { anchors.fill: parent; leftPadding: 12; rightPadding: 12; verticalAlignment: Text.AlignVCenter; text: headerCell.modelData; elide: Text.ElideRight; color: page.colors.muted }
                            Rectangle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; width: 1; height: 18; color: page.colors.edge }
                            MouseArea {
                                objectName: "drag_validation_column_" + headerCell.index
                                anchors.right: parent.right; width: 10; height: parent.height
                                cursorShape: Qt.SplitHCursor
                                preventStealing: true
                                property real pressX
                                property real originalWidth
                                onPressed: mouse => { pressX = mapToItem(null, mouse.x, mouse.y).x; originalWidth = headerCell.width }
                                onPositionChanged: mouse => {
                                    if (pressed) page.resizeColumn(headerCell.index, originalWidth + mapToItem(null, mouse.x, mouse.y).x - pressX)
                                }
                                onDoubleClicked: { const updated = page.columnWidths.slice(); delete updated[headerCell.index]; page.columnWidths = updated }
                            }
                        }
                    }
                }
            }
            ListView {
                id: results
                visible: page.validation.tab === 0
                objectName: "lsv_validation_results"
                Layout.fillWidth: true; Layout.fillHeight: true
                clip: true
                model: page.validation.rows
                contentWidth: page.tableWidth
                flickableDirection: Flickable.AutoFlickDirection
                ScrollBar.horizontal: Ui.ScrollBar { colors: page.colors }
                ScrollBar.vertical: Ui.ScrollBar { colors: page.colors }
                delegate: Rectangle {
                    id: resultRow
                    required property var modelData
                    function copyTexts() { return [modelData.title, modelData.source, modelData.result, modelData.description] }
                    width: page.tableWidth; height: 46
                    color: modelData.issue ? (page.colors.themeColor("#4b253c", "#fff0f2", "#382029")) : "transparent"
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.colors.edge }
                    Row {
                        anchors.fill: parent
                        ResultText { copySource: resultRow; objectName: "cell_validation_title"; width: page.columnWidth(0); height: parent.height; leftPadding: 12; rightPadding: 12; verticalAlignment: Text.AlignVCenter; text: modelData.title; color: page.colors.ink; font.bold: true }
                        ResultText { copySource: resultRow; width: page.columnWidth(1); height: parent.height; leftPadding: 12; rightPadding: 12; verticalAlignment: Text.AlignVCenter; text: modelData.source; color: page.colors.muted }
                        ResultText { copySource: resultRow; width: page.columnWidth(2); height: parent.height; leftPadding: 12; rightPadding: 12; verticalAlignment: Text.AlignVCenter; text: modelData.result; color: !page.validation.completed ? page.colors.muted : modelData.issue ? (modelData.warning ? "#bd8627" : "#dc6464") : page.colors.accent }
                        ResultText { copySource: resultRow; width: page.columnWidth(3); height: parent.height; leftPadding: 12; rightPadding: 12; verticalAlignment: Text.AlignVCenter; text: modelData.description; color: page.colors.muted }
                        Ui.Button { colors: page.colors;
                            objectName: "btn_validation_detail"
                            Ui.TableCopyHandler { copyMenu: tableCopyMenu; cellText: ""; cellCopyable: false; rowProvider: () => resultRow.copyTexts() }
                            leftPadding: 0; rightPadding: 0
                            flat: true
                            text: modelData.issue ? "查看问题" : "查看详情"
                            width: page.columnWidth(4); height: parent.height
                            enabled: page.validation.completed
                            onClicked: {
                                if (modelData.coherence) { page.validation.tab = 2; return }
                                detail.title = modelData.title
                                detailText.text = modelData.detail
                                detail.open()
                            }
                        }
                    }
                }
                Label {
                    anchors.centerIn: parent
                    visible: results.count === 0
                    text: !page.imports.hasProject ? "请先打开工程并导入文件" : page.validation.tab === 2 && !page.validation.completed ? "完成校验后显示 RCD 逐点结果" : "当前范围或筛选下没有校验项目"
                    color: page.colors.muted
                }
            }
            RowLayout {
                visible: page.validation.tab === 0
                Label { text: "显示 " + page.validation.rows.length + " / " + page.validation.totalRows + " 项"; color: page.colors.muted }
                Item { Layout.fillWidth: true }
            }
        }
    }
    Ui.ThemedDialog {
        id: detail
        colors: page.colors
        title: "校验详情"
        objectName: "dlg_validation_detail"
        anchors.centerIn: parent
        width: Math.min(860, page.width - 24); height: Math.min(560, page.height - 24)
        modal: true
        footer: Ui.DialogFooter {
            colors: page.colors
            Ui.Button {
                colors: page.colors; text: "复制详情"
                objectName: "btn_validation_copy_detail"
                onClicked: { detailText.selectAll(); detailText.copy(); detailText.deselect() }
            }
            Ui.Button { colors: page.colors; text: "关闭"; onClicked: detail.close() }
        }
        contentItem: ScrollView {
            TextArea { id: detailText; objectName: "txt_validation_detail"; textFormat: TextEdit.PlainText; readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap; color: page.colors.ink }
        }
    }
}
}
