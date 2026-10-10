import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls" as Ui

Rectangle {
    id: panel
    required property QtObject state
    required property QtObject colors
    readonly property var entry: state.selected
    readonly property bool hasEntry: Object.keys(entry).length > 0
    color: colors.surface
    border.color: colors.edge
    ColumnLayout {
        anchors.fill: parent; anchors.margins: 16; spacing: 12
        RowLayout {
            Label { text: "日志详情"; font.pixelSize: 15; font.bold: true; color: panel.colors.ink; Layout.fillWidth: true }
            Ui.Button { colors: panel.colors; text: "复制"; flat: true; implicitHeight: 30; font.pixelSize: 12; enabled: panel.hasEntry; onClicked: panel.state.copySelected() }
        }
        Label { visible: !panel.hasEntry; Layout.fillWidth: true; text: "选择一条日志查看完整内容"; color: panel.colors.muted; wrapMode: Text.Wrap }
        ScrollView {
            id: scroll
            visible: panel.hasEntry
            Layout.fillWidth: true; Layout.fillHeight: true; clip: true
            contentWidth: availableWidth
            ScrollBar.vertical: Ui.ScrollBar { colors: panel.colors }
            ColumnLayout {
                width: scroll.availableWidth; spacing: 12
                Label {
                    Layout.fillWidth: true
                    text: panel.hasEntry ? panel.entry.typeName + " · " + ["Debug", "Info", "Warning", "Error"][panel.entry.severity] : ""
                    color: panel.entry.severity >= 2 ? panel.colors.themeColor("#ffd179", "#885510", "#ffd179") : panel.colors.accent
                    font.pixelSize: 13; font.bold: true
                }
                Label { Layout.fillWidth: true; text: panel.entry.category || ""; textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere; color: panel.colors.ink; font.pixelSize: 13 }
                Label { text: panel.entry.recordedAt || ""; color: panel.colors.muted; font.pixelSize: 12 }
                Label {
                    visible: panel.entry.kind === 1; Layout.fillWidth: true; wrapMode: Text.Wrap
                    text: (panel.entry.protocol || "协议未提供") + " · " + (panel.entry.direction === "TX" ? "发送 TX" : panel.entry.direction === "RX" ? "接收 RX" : "方向未提供")
                        + " · " + (panel.entry.byteCount >= 0 ? panel.entry.byteCount + " 字节" : "长度未提供")
                    color: panel.colors.ink; font.pixelSize: 13
                }
                Label { visible: panel.entry.kind === 1; Layout.fillWidth: true; text: "通道 / 端点：" + (panel.entry.channel || "未提供"); textFormat: Text.PlainText; wrapMode: Text.Wrap; color: panel.colors.muted; font.pixelSize: 12 }
                Flow {
                    visible: panel.entry.kind === 2; Layout.fillWidth: true
                    spacing: 6
                    Repeater {
                        model: panel.entry.metrics || []
                        Rectangle {
                            required property var modelData
                            width: Math.min(260, Math.max(140, metric.implicitWidth + 20)); height: 56; radius: 5
                            color: panel.colors.color; border.color: panel.colors.edge
                            Column {
                                id: metric; anchors.centerIn: parent; spacing: 4; width: parent.width - 20
                                Label { width: parent.width; text: modelData.label; elide: Text.ElideRight; color: panel.colors.muted; font.pixelSize: 11; textFormat: Text.PlainText }
                                Label { width: parent.width; text: modelData.value; elide: Text.ElideRight; color: panel.colors.ink; font.pixelSize: 14; textFormat: Text.PlainText }
                            }
                        }
                    }
                }
                Label { text: panel.entry.kind === 2 ? "完整 JSON / 原始内容" : "完整内容"; color: panel.colors.muted; font.pixelSize: 12 }
                TextArea {
                    id: fullText
                    objectName: "txb_log_detail"
                    Layout.fillWidth: true; readOnly: true; selectByMouse: true
                    text: panel.entry.message || ""; textFormat: TextEdit.PlainText; wrapMode: TextEdit.WrapAnywhere
                    color: panel.colors.ink; font.pixelSize: 14; padding: 10
                    background: Rectangle { color: panel.colors.color; radius: 5; border.color: panel.colors.edge }
                }
                Label { visible: panel.entry.truncated === true; Layout.fillWidth: true; wrapMode: Text.Wrap; text: "此记录超过通知长度上限，界面内容已截断。可打包落盘文件查看。"; color: panel.colors.muted; font.pixelSize: 12 }
                Label { visible: panel.entry.kind === 1 && !!panel.entry.hex; text: "原始 HEX"; color: panel.colors.muted; font.pixelSize: 12 }
                TextArea {
                    visible: panel.entry.kind === 1 && !!panel.entry.hex
                    Layout.fillWidth: true; readOnly: true; selectByMouse: true
                    text: panel.entry.hex || ""; textFormat: TextEdit.PlainText; wrapMode: TextEdit.WrapAnywhere
                    color: panel.colors.ink; font.family: "monospace"; font.pixelSize: 13; padding: 10
                    background: Rectangle { color: panel.colors.color; radius: 5; border.color: panel.colors.edge }
                }
                Ui.Button { id: metadata; colors: panel.colors; text: checked ? "▾ 收起元数据" : "▸ 展开元数据"; flat: true; checkable: true; implicitHeight: 32; font.pixelSize: 12 }
                Label { visible: metadata.checked; Layout.fillWidth: true; text: "记录 ID：" + (panel.entry.recordId || "") + "\n来源：" + (panel.entry.category || ""); textFormat: Text.PlainText; wrapMode: Text.Wrap; color: panel.colors.muted; font.pixelSize: 12 }
            }
        }
        Label { visible: panel.hasEntry; text: "已固定此记录 · 新日志不会切换详情"; color: panel.colors.muted; font.pixelSize: 12; Layout.fillWidth: true; wrapMode: Text.Wrap }
    }
    Connections {
        target: panel.state
        function onSelectionChanged() { if (scroll.contentItem) scroll.contentItem.contentY = 0; metadata.checked = false }
    }
}
