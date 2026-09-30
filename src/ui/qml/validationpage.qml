import QtQuick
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
ColumnLayout {
    id: page
    width: viewport.availableWidth
    height: Math.max(880, viewport.availableHeight)
    readonly property QtObject imports: viewport.imports
    readonly property QtObject colors: viewport.colors
    readonly property QtObject workflow: viewport.workflow
    readonly property QtObject validation: imports.validation
    spacing: 18
    RowLayout {
        Layout.fillWidth: true
        ColumnLayout {
            spacing: 4
            Label { text: "静态校验"; font.pixelSize: 19; font.bold: true; color: page.colors.ink }
            Label { text: "检查工程文件与点表关联，为后续通信及动态验证做好准备。"; color: page.colors.muted }
        }
        Item { Layout.fillWidth: true }
        Ui.Button { colors: page.colors; text: "管理工程文件"; onClicked: page.workflow.currentPage = 0 }
        Ui.Button { colors: page.colors;
            objectName: "btn_validate"
            text: page.validation.running ? "校验中…" : page.validation.completed ? "重新校验" : "开始校验"
            enabled: page.validation.canStart
            onClicked: page.validation.start()
            padding: 12
            contentItem: Text { text: parent.text; color: "white"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
            background: Rectangle { radius: 6; color: parent.enabled ? page.colors.accent : page.colors.muted }
        }
    }
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: sources.implicitHeight + 40
        color: page.colors.surface; radius: 8; border.color: page.colors.edge
        ColumnLayout {
            id: sources
            anchors.fill: parent; anchors.margins: 20; spacing: 16
            RowLayout {
                Label { text: "本次校验范围"; font.bold: true; color: page.colors.ink }
                Item { Layout.fillWidth: true }
                Label { text: "基于当前已导入文件"; color: page.colors.muted }
            }
            RowLayout {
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
                                Label { text: modelData.title; font.bold: true; color: page.colors.ink }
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
    RowLayout {
        spacing: 18
        Repeater {
            model: [
                {title: "已校验文件", value: page.validation.completed ? page.validation.stats.files : "—", color: page.colors.ink},
                {title: "错误 / 问题点", value: page.validation.completed ? page.validation.stats.errors : "—", color: "#dc6464"},
                {title: "警告", value: page.validation.completed ? page.validation.stats.warnings : "—", color: "#bd8627"},
                {title: "已校验 RCD 点", value: page.validation.completed ? page.validation.stats.points : "—", color: page.colors.accent}]
            delegate: Rectangle {
                required property var modelData
                Layout.fillWidth: true; Layout.preferredWidth: 1
                implicitHeight: 100
                color: page.colors.surface; border.color: page.colors.edge; radius: 8
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 20; spacing: 8
                    Label { text: modelData.title; color: page.colors.muted }
                    Label { text: String(modelData.value); font.pixelSize: 25; font.bold: true; color: modelData.color }
                }
            }
        }
    }
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: conclusionRow.implicitHeight + 36
        color: page.validation.stats.errors > 0 ? (page.colors.dark ? "#3c2b2d" : "#fff5e9") : (page.colors.dark ? "#213854" : "#eaf1fc")
        border.color: "transparent"
        radius: 8
        RowLayout {
            id: conclusionRow
            anchors.fill: parent; anchors.margins: 18; spacing: 12
            BusyIndicator { visible: page.validation.running; running: visible; Layout.preferredWidth: 30; Layout.preferredHeight: 30 }
            ColumnLayout {
                Layout.fillWidth: true; spacing: 4
                Label { text: page.validation.conclusion; font.bold: true; color: page.colors.ink }
                Label { Layout.fillWidth: true; text: page.validation.status || "完成工程文件导入后，开始校验。"; color: page.colors.muted; wrapMode: Text.Wrap }
            }
            Ui.Button { colors: page.colors;
                objectName: "btn_validation_issues"
                visible: page.validation.completed && (page.validation.stats.errors > 0 || page.validation.stats.warnings > 0)
                text: "定位问题 →"
                onClicked: page.validation.locateIssues()
            }
        }
    }
    Rectangle {
        Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 310
        color: page.colors.surface; border.color: page.colors.edge; radius: 8
        ColumnLayout {
            anchors.fill: parent; anchors.margins: 12; spacing: 8
            RowLayout {
                RowLayout {
                    spacing: 0
                    Repeater {
                        model: ["校验总览", "文件校验", "一致性校验"]
                        delegate: Ui.Tab {
                            colors: page.colors
                            required property int index
                            required property string modelData
                            objectName: "btn_validation_tab_" + index
                            text: modelData
                            checked: page.validation.tab === index
                            onClicked: page.validation.tab = index
                        }
                    }
                }
                Item { Layout.fillWidth: true }
                Label { text: page.validation.checkedAt ? "最近校验：" + page.validation.checkedAt : "未校验"; color: page.colors.muted }
            }
            RowLayout {
                Label { text: ["校验总览", "文件校验", "一致性校验"][page.validation.tab]; font.bold: true; color: page.colors.ink }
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
            Rectangle {
                Layout.fillWidth: true; implicitHeight: 46
                color: page.colors.dark ? "#233852" : "#f4f7fb"
                RowLayout {
                    anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 12; spacing: 12
                    Label { text: "校验项目"; Layout.preferredWidth: results.width * 0.22; color: page.colors.muted }
                    Label { text: "数据来源"; Layout.preferredWidth: results.width * 0.18; color: page.colors.muted }
                    Label { text: "结果"; Layout.preferredWidth: 100; color: page.colors.muted }
                    Label { text: "检查说明"; Layout.fillWidth: true; color: page.colors.muted }
                    Label { text: "操作"; Layout.preferredWidth: 100; color: page.colors.muted }
                }
            }
            ListView {
                id: results
                objectName: "lsv_validation_results"
                Layout.fillWidth: true; Layout.fillHeight: true
                clip: true
                model: page.validation.rows
                ScrollBar.vertical: ScrollBar {}
                delegate: Rectangle {
                    required property var modelData
                    width: results.width; height: 58
                    color: modelData.issue ? (page.colors.dark ? "#382d38" : "#fff8f5") : "transparent"
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.colors.edge }
                    RowLayout {
                        anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 12; spacing: 12
                        Label { text: modelData.title; Layout.preferredWidth: results.width * 0.22; elide: Text.ElideRight; color: page.colors.ink; font.bold: true }
                        Label { text: modelData.source; Layout.preferredWidth: results.width * 0.18; elide: Text.ElideRight; color: page.colors.muted }
                        Label { text: modelData.result; Layout.preferredWidth: 100; elide: Text.ElideRight; color: !page.validation.completed ? page.colors.muted : modelData.issue ? (modelData.warning ? "#bd8627" : "#dc6464") : page.colors.accent }
                        Label { text: modelData.description; Layout.fillWidth: true; elide: Text.ElideRight; color: page.colors.muted }
                        Ui.Button { colors: page.colors;
                            objectName: "btn_validation_detail"
                            leftPadding: 0; rightPadding: 0
                            flat: true
                            text: modelData.issue ? "查看问题" : "查看详情"
                            Layout.preferredWidth: 100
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
                Label { text: "显示 " + page.validation.rows.length + " / " + page.validation.totalRows + " 项"; color: page.colors.muted }
                Item { Layout.fillWidth: true }
                Label { text: "更换工程文件后需重新校验"; color: page.colors.muted }
            }
        }
    }
    RowLayout {
        Label { Layout.fillWidth: true; text: "静态校验检查文件与映射；通信和动态响应在后续工作台验证。"; color: page.colors.muted; wrapMode: Text.Wrap }
        Ui.Button { colors: page.colors; text: "前往通道建立 →"; onClicked: page.workflow.currentPage = 2 }
    }
    Dialog {
        id: detail
        objectName: "dlg_validation_detail"
        anchors.centerIn: parent
        width: Math.min(860, page.width - 24); height: Math.min(560, page.height - 24)
        modal: true; standardButtons: Dialog.Close
        contentItem: ScrollView {
            TextArea { id: detailText; readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap; color: page.colors.ink }
        }
    }
}

}
