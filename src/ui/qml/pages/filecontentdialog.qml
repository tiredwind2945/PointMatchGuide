import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs as FileDialogs
import "controls" as Ui

Ui.ThemedDialog {
    id: dialog
    required property QtObject state
    property var file: ({})
    Ui.TableCopyMenu { id: tableCopyMenu; colors: dialog.colors }
    objectName: "dlg_import_file"
    title: (file.title || "") + " · 文件点位"
    modal: true
    closePolicy: state.exporting ? Popup.NoAutoClose : Popup.CloseOnEscape
    anchors.centerIn: parent
    width: Math.min(1400, parent.width - 32)
    height: Math.min(820, parent.height - 100)
    footer: Rectangle {
        height: 60; color: dialog.colors.surface
        Ui.Button {
            colors: dialog.colors
            objectName: "btn_file_content_export"
            text: dialog.state.exporting ? "正在导出…" : "导出当前筛选点表"
            enabled: dialog.state.canExport
            anchors.left: parent.left; anchors.leftMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            onClicked: saveFile.open()
        }
        Ui.Button {
            colors: dialog.colors
            text: "关闭"; outlined: true
            enabled: !dialog.state.exporting
            anchors.right: parent.right; anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            onClicked: dialog.close()
        }
    }
    function showFile(selectedFile) {
        if (state.exporting) return
        file = selectedFile
        search.text = ""
        pointDetails.text = ""
        typeFilter.currentIndex = 0
        iedFilter.currentIndex = 0
        state.openFile(file.fileType)
        open()
    }
    function applyFilter() {
        if (!search || !typeFilter || !iedFilter || !pointDetails) return
        state.filter(search.text, typeFilter.currentIndex, iedFilter.currentIndex)
        pointDetails.text = ""
    }
    Connections {
        target: dialog.state
        function onChanged() { if (!dialog.state.loading) dialog.applyFilter() }
    }
    FileDialogs.FileDialog {
        id: saveFile
        objectName: "dlg_file_content_export"
        title: "导出当前筛选点表"
        fileMode: FileDialogs.FileDialog.SaveFile
        nameFilters: ["Excel (*.xlsx)"]
        onAccepted: dialog.state.exportReport(selectedFile)
    }
    onClosed: state.clear()
    contentItem: ColumnLayout {
        spacing: 12
        Label {
            Layout.fillWidth: true
            text: (dialog.state.currentFile.file_name || dialog.file.fileName || "")
                + "    版本：" + (dialog.state.currentFile.version || dialog.file.version || "")
                + "    导入时间：" + (dialog.state.currentFile.create_time || dialog.file.importTime || "")
            elide: Text.ElideMiddle; color: dialog.colors.ink; textFormat: Text.PlainText
        }
        TextField {
            objectName: "txt_import_file_path"
            Layout.fillWidth: true
            text: dialog.state.currentFile.file_path || dialog.file.filePath || ""
            readOnly: true; selectByMouse: true
            color: dialog.colors.muted
            background: Rectangle { color: "transparent" }
        }
        RowLayout {
            Layout.fillWidth: true
            Ui.Combo {
                id: iedFilter
                objectName: "cmb_file_content_ied"
                colors: dialog.colors
                visible: dialog.file.fileType === 1
                Layout.preferredWidth: Math.min(260, dialog.width * 0.28)
                model: dialog.state.ieds
                onCurrentIndexChanged: dialog.applyFilter()
            }
            Ui.Combo {
                id: typeFilter
                objectName: "cmb_file_content_type"
                colors: dialog.colors
                Layout.preferredWidth: 160
                model: dialog.state.types
                onCurrentIndexChanged: dialog.applyFilter()
            }
            Ui.Field {
                id: search
                objectName: "le_file_content_search"
                colors: dialog.colors
                Layout.fillWidth: true
                placeholderText: "搜索点号、名称、描述或 Reference"
                onTextChanged: dialog.applyFilter()
            }
        }
        ScrollView {
            Layout.fillWidth: true; Layout.preferredHeight: 100
            visible: dialog.file.fileType === 1 && dialog.state.iedMetadata.length > 0
            TextArea {
                objectName: "txb_file_content_ied_metadata"
                readOnly: true; selectByMouse: true; textFormat: TextEdit.PlainText
                wrapMode: TextEdit.WrapAnywhere; color: dialog.colors.ink
                text: {
                    const selected = iedFilter.currentIndex > 0 ? dialog.state.ieds[iedFilter.currentIndex] : ""
                    return dialog.state.iedMetadata.filter(ied => !selected || ied.name === selected).map(ied =>
                        "IED：" + ied.name + "  ·  厂商：" + (ied.manufacturer || "—")
                        + "  ·  描述：" + (ied.description || "—")
                        + "\nAccessPoint：" + (ied.access_point || "—")
                        + "  ·  A 网 IP：" + (ied.ip || "—") + "  ·  B 网 IP：" + (ied.ip_b || "—")
                    ).join("\n\n")
                }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            text: dialog.state.error
            color: "#c65050"; wrapMode: Text.Wrap; textFormat: Text.PlainText
        }
        Label {
            objectName: "lbl_file_content_expression_status"
            Layout.fillWidth: true; visible: text.length > 0
            text: dialog.state.expressionStatus
            color: dialog.colors.muted; wrapMode: Text.Wrap; textFormat: Text.PlainText
        }
        Label {
            objectName: "lbl_file_content_export_status"
            Layout.fillWidth: true; visible: text.length > 0
            text: dialog.state.exportMessage
            color: dialog.colors.accent; wrapMode: Text.Wrap; textFormat: Text.PlainText
        }
        Label {
            text: dialog.state.loading ? "正在读取已导入的点位…" : "符合 " + dialog.state.model.count + " / 总计 " + dialog.state.total
            color: dialog.colors.muted
        }
        ScrollView {
            id: tableScroll
            Layout.fillWidth: true; Layout.fillHeight: true
            clip: true
            contentWidth: Math.max(availableWidth, dialog.state.headers.length * 180)
            contentHeight: availableHeight
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOn
            ColumnLayout {
                width: tableScroll.contentWidth; height: tableScroll.availableHeight
                spacing: 0
                Row {
                    Layout.fillWidth: true
                    Repeater {
                        model: dialog.state.headers
                        delegate: Rectangle {
                            required property string modelData
                            width: tableScroll.contentWidth / Math.max(1, dialog.state.headers.length); height: 38
                            color: dialog.colors.themeColor("#123d7a", "#f8fafc", "#181f27")
                            Label { anchors.fill: parent; anchors.margins: 8; text: modelData; color: dialog.colors.ink; font.bold: true }
                        }
                    }
                }
                ListView {
                    id: points
                    objectName: "lsv_file_content_points"
                    Layout.fillWidth: true; Layout.fillHeight: true
                    clip: true
                    model: dialog.state.model
                    ScrollBar.vertical: Ui.ScrollBar { colors: dialog.colors }
                    delegate: Rectangle {
                        id: pointRow
                        required property int index
                        required property var cells
                        required property string details
                        width: points.width; height: 38
                        color: index % 2 ? (dialog.colors.themeColor("#123d7a", "#f7f9fc", "#181f27")) : dialog.colors.surface
                        Row {
                            Repeater {
                                model: pointRow.cells
                                delegate: Label {
                                    required property string modelData
                                    width: tableScroll.contentWidth / Math.max(1, dialog.state.headers.length); height: 38
                                    leftPadding: 8; rightPadding: 8
                                    verticalAlignment: Text.AlignVCenter
                                    text: modelData; textFormat: Text.PlainText
                                    elide: Text.ElideRight; color: dialog.colors.ink
                                    HoverHandler { id: cellHover }
                                    ToolTip.visible: cellHover.hovered && truncated
                                    ToolTip.text: text
                                    Ui.TableCopyHandler { copyMenu: tableCopyMenu; cellText: parent.text; rowProvider: () => pointRow.cells }
                                }
                            }
                        }
                        TapHandler {
                            onTapped: {
                                let lines = []
                                for (let i = 0; i < pointRow.cells.length; ++i)
                                    lines.push(dialog.state.headers[i] + "：" + pointRow.cells[i])
                                if (pointRow.details.length) lines.push(pointRow.details)
                                pointDetails.text = lines.join("\n")
                            }
                        }
                    }
                    Label {
                        anchors.centerIn: parent
                        visible: !dialog.state.loading && !dialog.state.error.length && dialog.state.model.count === 0
                        text: "没有符合条件的点位记录"; color: dialog.colors.muted
                    }
                }
            }
        }
        ScrollView {
            Layout.fillWidth: true; Layout.preferredHeight: 90
            visible: pointDetails.text.length > 0
            TextArea { id: pointDetails; readOnly: true; selectByMouse: true; wrapMode: TextEdit.WrapAnywhere; textFormat: TextEdit.PlainText; color: dialog.colors.ink }
        }
    }
}
