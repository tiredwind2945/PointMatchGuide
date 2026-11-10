import QtQuick
import QtQuick.Shapes
import "controls" as Ui
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

ColumnLayout {
    id: page
    required property QtObject imports
    required property QtObject colors
    property int selectedFileType: 3
    spacing: 16
    Connections {
        target: page.imports
        function onProjectChanged() { details.close() }
        function onPreviewChanged() {
            if (page.imports.awaitingConfirmation) preparation.open()
            else preparation.close()
        }
    }

    Label {
        objectName: "lbl_import_error"
        Layout.fillWidth: true
        visible: text.length > 0
        text: page.imports.error
        color: page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c")
        wrapMode: Text.Wrap
    }
    Label { Layout.fillWidth: true; visible: text.length>0; text: page.imports.projects.historyError; color: page.colors.accent; wrapMode: Text.Wrap }
    ScrollView {
        id: fileViewport
        objectName: "view_import_files"
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        clip: true
        ColumnLayout {
            width: fileViewport.availableWidth
            height: Math.max(implicitHeight, fileViewport.availableHeight)
            spacing: 0
            Repeater {
                model: page.imports.files
                delegate: Rectangle {
                    id: card
                    required property var modelData
                    required property int index
                    readonly property bool compact: page.width < 1052
                    readonly property int visualIndex: modelData.visualIndex
                    readonly property color fileColor: ["#1677ff", "#00b982", "#f5a623", "#7950e8"][visualIndex]
                    objectName: "card_import_file_" + visualIndex
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: implicitHeight
                    Layout.preferredHeight: 1
                    implicitHeight: compact ? 266 : 144
                    color: page.colors.surface
                    topLeftRadius: index === 0 ? 10 : 0
                    topRightRadius: index === 0 ? 10 : 0
                    bottomLeftRadius: index === 3 ? 10 : 0
                    bottomRightRadius: index === 3 ? 10 : 0
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.colors.edge }
                    GridLayout {
                        id: importGrid
                        readonly property real unitWidth: (width - 3 * columnSpacing - 124) / 3.07
                        anchors.fill: parent
                        anchors.leftMargin: 26
                        anchors.rightMargin: card.compact ? 26 : parent.width * 0.06
                        anchors.topMargin: 24
                        anchors.bottomMargin: 24
                        columns: card.compact ? 2 : 4
                        columnSpacing: card.compact ? 24 : Math.max(26, Math.min(88, page.width * 0.045))
                        rowSpacing: 18
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.preferredWidth: card.compact ? 280 : importGrid.unitWidth
                            Layout.maximumWidth: card.compact ? -1 : importGrid.unitWidth
                            spacing: 28
                            Rectangle {
                                Layout.preferredWidth: 72
                                Layout.preferredHeight: 72
                                radius: 17
                                color: page.colors.themeColor(["#153d73", "#124851", "#4b3d37", "#343969"][card.visualIndex], ["#eef5ff", "#ebfaf5", "#fdf8ee", "#f6f2ff"][card.visualIndex], "#181f27")
                                Image {
                                    anchors.centerIn: parent
                                    width: 56; height: 56
                                    objectName: "img_import_file_" + card.modelData.fileType
                                    source: "qrc:/qml/assets/" + ["document.svg", "documentrcd.svg", "locationgold.svg", "documentcime.svg"][card.visualIndex]
                                    // Rasterize the original SVG geometry at display resolution, including HiDPI.
                                    sourceSize.width: Math.ceil(width * Screen.devicePixelRatio)
                                    sourceSize.height: Math.ceil(height * Screen.devicePixelRatio)
                                    fillMode: Image.PreserveAspectFit
                                }
                                Rectangle {
                                    visible: card.modelData.fileType !== 4
                                    anchors.right: parent.right; anchors.rightMargin: 10
                                    anchors.bottom: parent.bottom; anchors.bottomMargin: 10
                                    width: extension.implicitWidth + 6; height: 19; radius: 3
                                    color: card.fileColor; border.color: "white"
                                    Text { id: extension; anchors.centerIn: parent; text: card.modelData.title; color: "white"; font.pixelSize: 10; font.bold: true }
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                RowLayout {
                                    spacing: 8
                                    Label { text: card.modelData.fileType === 4 ? card.modelData.title : card.modelData.title.toLowerCase(); font.pixelSize: 21; font.weight: Font.DemiBold; color: page.colors.ink }
                                    ToolButton {
                                        objectName: "btn_import_help_" + card.modelData.fileType
                                        icon.source: "qrc:/qml/assets/info.svg"; icon.color: page.colors.muted; icon.width: 16; icon.height: 16
                                        implicitWidth: 24; implicitHeight: 24
                                        background: Rectangle { color: "transparent" }
                                        Accessible.name: card.modelData.title + " 文件说明"
                                        onClicked: { fileHelp.title = card.modelData.title + " 文件说明"; fileHelp.message = (card.modelData.required ? "本模式必需。" : "本模式可选。") + card.modelData.purpose + "。\n\n" + card.modelData.help; fileHelp.open() }
                                    }
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Label {
                                        objectName: "lbl_import_requirement_" + card.modelData.fileType
                                        text: card.modelData.required ? "必需" : "可选"
                                        font.pixelSize: 12
                                        color: card.modelData.required ? page.colors.accent : page.colors.muted
                                        leftPadding: 5; rightPadding: 5; topPadding: 2; bottomPadding: 2
                                        background: Rectangle { radius: 3; color: "transparent"; border.color: page.colors.edge }
                                    }
                                    Label {
                                        objectName: "lbl_import_purpose_" + card.modelData.fileType
                                        Layout.fillWidth: true
                                        text: card.modelData.purpose
                                        elide: Text.ElideRight
                                        color: page.colors.muted; font.pixelSize: 14
                                        ToolTip.visible: purposeHover.hovered
                                        ToolTip.text: text + "。" + page.imports.importGuidance
                                        HoverHandler { id: purposeHover }
                                    }
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: card.modelData.fileName || "尚未选择文件"
                                    elide: Text.ElideMiddle
                                    color: page.colors.muted
                                    font.pixelSize: 13
                                    ToolTip.visible: fileHover.hovered
                                    ToolTip.text: card.modelData.filePath
                                    HoverHandler { id: fileHover }
                                }
                            }
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredWidth: card.compact ? 290 : importGrid.unitWidth * 1.12
                            Layout.maximumWidth: card.compact ? -1 : importGrid.unitWidth * 1.12
                            implicitHeight: 96
                            radius: 7
                            color: "transparent"
                            Shape {
                                id: statisticsOutline
                                anchors.fill: parent
                                ShapePath {
                                    strokeColor: page.colors.edge
                                    strokeWidth: 1
                                    strokeStyle: ShapePath.DashLine
                                    dashPattern: [4, 3]
                                    fillColor: "transparent"
                                    startX: 7.5; startY: 0.5
                                    PathLine { x: statisticsOutline.width - 7.5; y: 0.5 }
                                    PathQuad { x: statisticsOutline.width - 0.5; y: 7.5; controlX: statisticsOutline.width - 0.5; controlY: 0.5 }
                                    PathLine { x: statisticsOutline.width - 0.5; y: statisticsOutline.height - 7.5 }
                                    PathQuad { x: statisticsOutline.width - 7.5; y: statisticsOutline.height - 0.5; controlX: statisticsOutline.width - 0.5; controlY: statisticsOutline.height - 0.5 }
                                    PathLine { x: 7.5; y: statisticsOutline.height - 0.5 }
                                    PathQuad { x: 0.5; y: statisticsOutline.height - 7.5; controlX: 0.5; controlY: statisticsOutline.height - 0.5 }
                                    PathLine { x: 0.5; y: 7.5 }
                                    PathQuad { x: 7.5; y: 0.5; controlX: 0.5; controlY: 0.5 }
                                }
                            }
                            GridLayout {
                                anchors.fill: parent; anchors.margins: 7
                                columns: 2; columnSpacing: 4; rowSpacing: 4
                                visible: card.modelData.loaded
                                Repeater {
                                    model: ["遥信", "遥测", "遥控", "遥调"]
                                    delegate: Rectangle {
                                        required property string modelData
                                        required property int index
                                        Layout.fillWidth: true; Layout.fillHeight: true
                                        Layout.preferredWidth: 1
                                        radius: 5; color: page.colors.surface; border.color: page.colors.edge
                                        RowLayout {
                                            anchors.fill: parent; anchors.leftMargin: 8; anchors.rightMargin: 8; anchors.topMargin: 4; anchors.bottomMargin: 4; spacing: 12
                                            Rectangle { width: 16; height: 16; radius: 8; color: page.colors.themeColor("#164b8b", "#eef5ff", "#1c2b3f")
                                                Rectangle { anchors.centerIn: parent; width: 8; height: 8; radius: 4; color: ["#1677ff", "#00b982", "#f5a623", "#7950e8"][index] }
                                            }
                                            Label { text: modelData; font.pixelSize: 13; color: page.colors.muted }
                                            Label {
                                                objectName: "lbl_import_count_" + card.modelData.fileType + "_" + index
                                                Layout.fillWidth: true
                                                text: String(card.modelData.counts[modelData] ?? 0)
                                                horizontalAlignment: Text.AlignRight
                                                elide: Text.ElideRight
                                                font.pixelSize: 18; font.weight: Font.DemiBold; color: page.colors.ink
                                            }
                                        }
                                    }
                                }
                            }
                            RowLayout {
                                visible: !card.modelData.loaded
                                anchors.centerIn: parent; spacing: 16
                                Image { source: "qrc:/qml/assets/chartcolumnmuted.svg"; Layout.preferredWidth: 40; Layout.preferredHeight: 40; sourceSize: Qt.size(40 * Screen.devicePixelRatio, 40 * Screen.devicePixelRatio); fillMode: Image.PreserveAspectFit }
                                Column { spacing: 12
                                    Label { text: "导入后显示点位数量"; color: page.colors.muted; font.pixelSize: 13 }
                                    Label { text: "遥信 / 遥测 / 遥控 / 遥调"; color: page.colors.muted; font.pixelSize: 12 }
                                }
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.preferredWidth: card.compact ? 210 : importGrid.unitWidth * 0.95
                            spacing: 8
                            Rectangle {
                                implicitWidth: statusLabel.implicitWidth + 36; implicitHeight: 30; radius: 15
                                color: card.modelData.loaded ? (page.colors.themeColor("#104b48", "#e5f7ee", "#153128")) : (page.colors.themeColor("#4b3d2c", "#fff4e3", "#392a14"))
                                Label { id: statusLabel; anchors.centerIn: parent; text: card.modelData.loaded ? "已导入" : "待导入"; font.pixelSize: 15; color: card.modelData.loaded ? (page.colors.themeColor("#62e7b2", "#008a3d", "#58e58c")) : (page.colors.themeColor("#ffd082", "#c77800", "#ffae26")) }
                            }
                            Label { text: card.modelData.importTime || "尚未选择文件"; color: page.colors.muted; font.pixelSize: 13 }
                            Label { visible: card.modelData.loaded; text: card.modelData.generatedMaster ? (card.modelData.generatedMasterStale ? "RCD 已更新，临时点表基于旧版本" : "RCD 生成的临时点表") : "当前工程文件"; color: page.colors.ink; font.pixelSize: 13 }
                        }
                        ColumnLayout {
                            Layout.preferredWidth: 124
                            Layout.maximumWidth: card.compact ? 300 : 124
                            Layout.fillWidth: card.compact
                            spacing: 10
                            Ui.Button {
                                id: importButton
                                readonly property bool offerGeneratedMaster: card.modelData.fileType === 4
                                    && card.modelData.required && !card.modelData.loaded && card.modelData.hasRcd && enabled
                                colors: page.colors
                                Layout.fillWidth: true
                                implicitHeight: 42
                                objectName: "btn_import_file_" + card.modelData.fileType
                                text: card.modelData.loaded ? "重新导入" : "导入"
                                outlined: !card.modelData.loaded
                                icon.source: "qrc:/qml/assets/upload.svg"
                                enabled: page.imports.accounts.canOperate && page.imports.hasProject && !page.imports.busy && (card.modelData.fileType === 1 || (card.modelData.fileType === 3 ? page.imports.canImportCime : page.imports.canImportPointTable))
                                toolTipText: offerGeneratedMaster ? "" : !page.imports.accounts.canOperate ? "当前账号无操作权限，请使用有操作权限的账号。"
                                    : page.imports.busy ? "任务执行中，请等待完成或取消导入确认。"
                                    : card.modelData.importHint + "\n" + page.imports.importGuidance
                                Accessible.description: offerGeneratedMaster ? "可按下方向键选择基于 RCD 生成临时点表。" : toolTipText
                                onHoveredChanged: {
                                    if (hovered && offerGeneratedMaster) { generatedClose.stop(); generatedDelay.restart() }
                                    else { generatedDelay.stop(); generatedPopup.scheduleClose() }
                                }
                                onVisualFocusChanged: {
                                    if (visualFocus && offerGeneratedMaster) generatedPopup.open()
                                    else generatedPopup.scheduleClose()
                                }
                                onOfferGeneratedMasterChanged: if (!offerGeneratedMaster) generatedPopup.close()
                                Keys.onDownPressed: event => {
                                    if (offerGeneratedMaster) { generatedPopup.open(); generateButton.forceActiveFocus(); event.accepted = true }
                                }
                                onClicked: { generatedPopup.close(); page.selectedFileType = card.modelData.fileType; fileDialog.currentFolder = page.imports.importFolder; fileDialog.open() }
                                Timer { id: generatedDelay; interval: 500; onTriggered: if (importButton.hovered && importButton.offerGeneratedMaster) generatedPopup.open() }
                                Timer { id: generatedClose; interval: 400; onTriggered: if (!importButton.hovered && !generatedHover.hovered && !generatedPopup.activeFocus && !importButton.visualFocus) generatedPopup.close() }
                                Popup {
                                    id: generatedPopup
                                    objectName: "popup_generate_master_from_rcd"
                                    parent: importButton
                                    x: importButton.width - width; y: importButton.height + 4
                                    width: 296; padding: 16
                                    modal: false
                                    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                                    function scheduleClose() { generatedClose.restart() }
                                    onClosed: { generatedDelay.stop(); generatedClose.stop() }
                                    background: Rectangle {
                                        radius: 10
                                        color: page.colors.surface
                                        border.color: page.colors.edge
                                    }
                                    contentItem: ColumnLayout {
                                        spacing: 10
                                        HoverHandler {
                                            id: generatedHover
                                            onHoveredChanged: if (hovered) generatedClose.stop(); else generatedPopup.scheduleClose()
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 8
                                            Rectangle {
                                                Layout.preferredWidth: 20; Layout.preferredHeight: 20
                                                radius: 10
                                                color: page.colors.themeColor("#164b8b", "#eaf3ff", "#1c2b3f")
                                                Label {
                                                    anchors.centerIn: parent
                                                    text: "i"; font.pixelSize: 12; font.bold: true
                                                    color: page.colors.accent
                                                }
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: "缺少主站点表"
                                                color: page.colors.ink; font.pixelSize: 14; font.weight: Font.DemiBold
                                            }
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            wrapMode: Text.Wrap
                                            text: "可基于已导入的 RCD 生成临时点表，并自动导入工程。"
                                            color: page.colors.muted; font.pixelSize: 13
                                            lineHeight: 1.25
                                        }
                                        Ui.Button {
                                            id: generateButton
                                            objectName: "btn_generate_master_from_rcd"
                                            Layout.alignment: Qt.AlignRight
                                            colors: page.colors; text: "生成临时点表"
                                            primary: true; compact: true
                                            enabled: importButton.offerGeneratedMaster
                                            onClicked: { generatedPopup.close(); page.imports.prepareGeneratedMaster() }
                                        }
                                    }
                                }
                            }
                            Ui.Button {
                                colors: page.colors
                                Layout.fillWidth: true
                                implicitHeight: 42
                                objectName: "btn_file_details_" + card.visualIndex
                                text: "查看"
                                outlined: true
                                icon.source: "qrc:/qml/assets/eye.svg"
                                enabled: card.modelData.loaded && !page.imports.busy
                                onClicked: details.showFile(card.modelData)
                            }
                        }
                    }
                }
            }
        }
    }
    Ui.PromptDialog {
        id: fileHelp
        objectName: "dlg_import_file_help"
        colors: page.colors
        iconText: "i"
        showCancel: false
        acceptText: "知道了"
        anchors.centerIn: parent
        width: Math.min(520, page.width - 32)
        modal: true
    }
    FileDialog {
        id: fileDialog
        title: "选择导入文件"
        fileMode: FileDialog.OpenFile
        nameFilters: page.selectedFileType === 1 ? ["SCD 文件 (*.scd *.SCD)"]
                     : page.selectedFileType === 2 ? ["RCD 文件 (*.rcd *.RCD)"]
                     : page.selectedFileType === 4 ? ["Excel 工作簿 (*.xlsx *.XLSX *.xls *.XLS)"]
                     : ["CIME 文件 (*.cime *.CIME *.e *.E *.txt *.TXT)", "所有文件 (*)"]
        onAccepted: {
            if (page.selectedFileType === 3) confirmation.open()
            else page.imports.prepareImport(page.selectedFileType, selectedFile)
        }
    }
    Ui.ThemedDialog {
        id: confirmation
        colors: page.colors
        iconText: "!"
        tone: "warning"
        acceptText: "确认导入"
        title: "导入 CIME"
        readonly property var currentFile: page.imports.files.find(file => file.fileType === 3) || {}
        anchors.centerIn: parent
        width: Math.min(560, Math.max(320, page.width - 32))
        modal: true
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAccepted: page.imports.importCime(fileDialog.selectedFile)
        contentItem: ColumnLayout {
            spacing: 10
            Label { objectName: "lbl_cime_current"; Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.ink
                text: confirmation.currentFile.loaded
                    ? "当前：" + confirmation.currentFile.fileName + "（版本 " + confirmation.currentFile.version + "），已登记 " + confirmation.currentFile.countsText + "。"
                    : "当前尚未导入 CIME。" }
            Label { Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: page.colors.ink
                text: "本次：" + decodeURIComponent(String(fileDialog.selectedFile).split("/").pop()) + "。新记录数需解析后才能确定。" }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted
                text: "确认后将替换当前 CIME 数据并保留历史文件版本；解析或写入失败时保留原数据。" }
        }
    }
    Ui.ThemedDialog {
        id: preparation
        colors: page.colors
        objectName: "dlg_import_preparation"
        property var selectedIeds: []
        property var offsetValues: []
        title: page.imports.pendingType === 1 ? "选择导入的 IED" : page.imports.generatedMasterPreview ? "确认生成临时主站点表" : "确认点表偏移"
        anchors.centerIn: parent
        width: Math.min(820, Math.max(500, page.width - 32))
        height: Math.min(620, Math.max(440, page.height - 24))
        modal: true
        closePolicy: Popup.CloseOnEscape
        onOpened: {
            selectedIeds = page.imports.iedChoices.map((item, index) => index)
            offsetValues = page.imports.offsetRows.map(item => String(item.offset))
            iedSearch.text = ""
        }
        onRejected: page.imports.cancelImport()
        footer: Ui.DialogFooter {
            colors: page.colors
            Ui.Button { colors: page.colors; text: "取消"; onClicked: preparation.reject() }
            Ui.Button { colors: page.colors;
                objectName: "btn_confirm_import"
                text: "确认导入"
                enabled: page.imports.awaitingConfirmation && (page.imports.pendingType !== 1 || preparation.selectedIeds.length > 0)
                onClicked: page.imports.confirmImport(preparation.selectedIeds, preparation.offsetValues)
            }
        }
        contentItem: ColumnLayout {
            spacing: 12
            Label {
                Layout.fillWidth: true
                text: page.imports.importImpact.replacing
                    ? "当前：" + page.imports.importImpact.previousFileName
                      + "（版本 " + page.imports.importImpact.previousVersion + "），已保存 "
                      + page.imports.importImpact.previousCount + " 个点。"
                    : "当前尚未导入此类文件。"
                color: page.colors.ink
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                readonly property int selectedPointCount: preparation.selectedIeds.reduce((total, index) => total + Number(page.imports.iedChoices[index]?.count || 0), 0)
                text: "本次：" + page.imports.importImpact.sourceFileName + "，将保存 "
                      + (page.imports.pendingType === 1 ? selectedPointCount : page.imports.importImpact.parsedCount)
                      + " 个点" + (page.imports.pendingType === 1 ? "（按当前勾选的 IED 计算）" : "") + "。"
                color: page.colors.ink
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                visible: page.imports.importImpact.replacing
                text: "重新导入将替换当前" + (page.imports.pendingType === 1 ? " SCD" : page.imports.pendingType === 2 ? " RCD" : "主站点表")
                      + "并生成新版本；关联映射可能变化，已通过点可能生成待重验任务。导入后可在版本比较页查看确切清单。点数变化不是校验结论。"
                color: page.colors.muted
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                text: page.imports.pendingType === 1
                    ? "将替换原 IED、SCD 点位并重建映射；其他文件数据保留。"
                    : "偏移量与点表数据将一起提交，并重建映射；失败时保留原数据。"
                color: page.colors.muted
                wrapMode: Text.Wrap
            }
            RowLayout {
                visible: page.imports.pendingType === 1
                Layout.fillWidth: true
                Ui.Field { colors: page.colors; id: iedSearch; Layout.fillWidth: true; placeholderText: "搜索 IED 名称或描述" }
                Label { text: preparation.selectedIeds.length + " / " + page.imports.iedChoices.length; color: page.colors.muted }
                Ui.Button { colors: page.colors;
                    objectName: "btn_toggle_ieds"
                    text: preparation.selectedIeds.length === page.imports.iedChoices.length ? "全不选" : "全选"
                    onClicked: preparation.selectedIeds = preparation.selectedIeds.length === page.imports.iedChoices.length
                        ? [] : page.imports.iedChoices.map((item, index) => index)
                }
            }
            ScrollView {
                visible: page.imports.pendingType === 1
                Layout.fillWidth: true
                Layout.preferredHeight: 85
                TextArea {
                    background: Rectangle { color: "transparent" }
                    text: page.imports.recognitionSummary
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    color: page.colors.muted
                }
            }
            ListView {
                visible: page.imports.pendingType === 1
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: page.imports.iedChoices
                ScrollBar.vertical: Ui.ScrollBar { colors: page.colors }
                delegate: Ui.CheckBox { colors: page.colors;
                    required property int index
                    required property var modelData
                    width: ListView.view.width
                    visible: (modelData.name + modelData.description).toLowerCase().includes(iedSearch.text.toLowerCase())
                    height: visible ? implicitHeight : 0
                    text: modelData.name + " · " + modelData.count + " 点  " + modelData.addresses
                    checked: preparation.selectedIeds.indexOf(index) >= 0
                    ToolTip.visible: hovered
                    ToolTip.text: modelData.description
                    onClicked: {
                        let selected = preparation.selectedIeds.slice()
                        const position = selected.indexOf(index)
                        if (position < 0) selected.push(index)
                        else selected.splice(position, 1)
                        preparation.selectedIeds = selected
                    }
                }
            }
            ColumnLayout {
                visible: page.imports.pendingType !== 1
                Layout.fillWidth: true
                Ui.TableCopyMenu { id: offsetCopyMenu; colors: page.colors }
                RowLayout {
                    Label { text: "类型 / 数量"; Layout.preferredWidth: 120; color: page.colors.muted }
                    Label { text: "原始最小点号"; Layout.preferredWidth: 140; color: page.colors.muted }
                    Label { text: "偏移量（可为负数）"; Layout.preferredWidth: 160; color: page.colors.muted }
                    Label { text: "导入后最小点号"; color: page.colors.muted }
                }
                Repeater {
                    model: page.imports.offsetRows
                    delegate: RowLayout {
                        id: offsetRow
                        required property int index
                        required property var modelData
                        function copyTexts() { return [offsetTitle.text, offsetMinimum.text, offsetInput.text, offsetResult.text] }
                        Label { id: offsetTitle; text: modelData.title + " / " + modelData.count; Layout.preferredWidth: 120; Layout.fillHeight: true; verticalAlignment: Text.AlignVCenter; color: page.colors.ink
                            Ui.TableCopyHandler { copyMenu: offsetCopyMenu; cellText: parent.text; rowProvider: () => offsetRow.copyTexts() }
                        }
                        Label { id: offsetMinimum; text: modelData.count ? modelData.minimum : "—"; Layout.preferredWidth: 140; Layout.fillHeight: true; verticalAlignment: Text.AlignVCenter; color: page.colors.ink
                            Ui.TableCopyHandler { copyMenu: offsetCopyMenu; cellText: parent.text; rowProvider: () => offsetRow.copyTexts() }
                        }
                        Ui.Field { colors: page.colors;
                            id: offsetInput
                            enabled: !page.imports.generatedMasterPreview
                            Ui.TableCopyHandler { copyMenu: offsetCopyMenu; cellText: parent.text; rowProvider: () => offsetRow.copyTexts() }
                            objectName: "le_import_offset_" + index
                            Layout.preferredWidth: 160
                            text: preparation.offsetValues[index] || "0"
                            validator: IntValidator { bottom: -2147483648; top: 2147483647 }
                            selectByMouse: true
                            onTextEdited: {
                                let values = preparation.offsetValues.slice()
                                values[index] = text
                                preparation.offsetValues = values
                            }
                        }
                        Label {
                            id: offsetResult
                            Ui.TableCopyHandler { copyMenu: offsetCopyMenu; cellText: parent.text; rowProvider: () => offsetRow.copyTexts() }
                            text: {
                                const value = preparation.offsetValues[index]
                                const offset = Number(value)
                                return modelData.count && value !== undefined && String(value).trim().length > 0 && Number.isInteger(offset)
                                    ? modelData.minimum + offset : "—"
                            }
                            color: page.colors.ink
                        }
                    }
                }
            }
            ScrollView {
                visible: page.imports.pendingType !== 1
                Layout.fillWidth: true
                Layout.fillHeight: true
                TextArea {
                    background: Rectangle { color: "transparent" }
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    text: page.imports.recognitionSummary || "偏移只修改点号，RCD 类型内转发顺序保持不变。"
                    color: page.colors.muted
                }
            }
            Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: page.imports.error
                color: page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c")
                wrapMode: Text.Wrap
            }
        }
    }
    FileContentWindow {
        id: details
        state: page.imports.fileContent
        colors: page.colors
        ownerWindow: page.Window.window
    }
}
