import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import PointMatch.Document 1.0
import "controls" as Ui

ApplicationWindow {
    id: reader
    required property QtObject state
    required property QtObject colors
    readonly property QtObject documentation: state
    objectName: "window_documentation"
    title: "文档中心 — " + state.title
    width: 1180
    height: 800
    minimumWidth: 760
    minimumHeight: 520
    visible: false
    modality: Qt.NonModal
    // Keep the reader usable while the main window's project dialog is open.
    transientParent: null
    color: colors.color
    font.family: Qt.platform.os === "windows" ? "Microsoft YaHei" : "Noto Sans CJK SC"
    font.pixelSize: 15
    palette.window: color
    palette.windowText: colors.ink
    palette.text: colors.ink
    palette.base: colors.surface
    palette.highlight: colors.accent
    palette.highlightedText: "white"
    property string findStatus: ""
    property int nextFindPosition: 0
    property string displayedTopic: ""
    property int readingFontSize: 16
    property bool stylePending: false
    readonly property var sections: {
        const entries = []
        const lines = state.markdown.split("\n")
        for (let line of lines) {
            const match = /^(#{2,3})\s+(.+)$/.exec(line)
            if (match) entries.push({title: match[2].replace(/`/g, ""), level: match[1].length})
        }
        return entries
    }
    function scheduleDocumentStyle() {
        if (stylePending) return
        stylePending = true
        // Wait for Markdown import and layout before applying visual formats.
        Qt.callLater(() => {
            stylePending = false
            documentStyle.apply(body.textDocument, colors.ink, colors.muted, colors.accent,
                                colors.surface, colors.edge, readingFontSize,
                                body.width - body.leftPadding - body.rightPadding)
        })
    }
    function revealSelection(start, end) {
        body.cursorPosition = start
        body.select(start, end)
        const viewport = documentViewport.contentItem
        const target = body.positionToRectangle(start).y - 24
        viewport.contentY = Math.max(0, Math.min(target, Math.max(0, viewport.contentHeight - viewport.height)))
    }
    function navigateSection(index) {
        if (index < 0 || index >= sections.length) return false
        const text = body.getText(0, body.length)
        let offset = 0
        let inTable = false
        // Qt exposes table cell/frame boundaries as FDD0/FDD1; a heading before a table
        // ends at FDD0 rather than a paragraph separator. Ignore table cells as targets.
        for (let paragraph of text.split(/[\n\u2029\uFDD0\uFDD1]/)) {
            if (!inTable && paragraph === sections[index].title) {
                revealSelection(offset, offset + paragraph.length)
                return true
            }
            const boundary = text.charAt(offset + paragraph.length)
            if (boundary === "\uFDD0") inTable = true
            else if (boundary === "\uFDD1") inTable = false
            offset += paragraph.length + 1
        }
        return false
    }
    function findNext() {
        const query = findField.text.trim()
        if (!query.length) {
            findStatus = "请输入查找内容"
            return false
        }
        const text = body.getText(0, body.length).toLowerCase()
        const needle = query.toLowerCase()
        let start = text.indexOf(needle, nextFindPosition)
        const wrapped = start < 0 && nextFindPosition > 0
        if (wrapped) start = text.indexOf(needle)
        if (start < 0) {
            findStatus = "未找到"
            body.deselect()
            return false
        }
        revealSelection(start, start + query.length)
        nextFindPosition = start + query.length
        findStatus = wrapped ? "已从头继续查找" : "已找到"
        return true
    }
    Connections {
        target: reader.state
        function onDocumentChanged() {
            reader.scheduleDocumentStyle()
            if (reader.displayedTopic === reader.state.topicId) return
            reader.displayedTopic = reader.state.topicId
            findField.clear()
            reader.findStatus = ""
            reader.nextFindPosition = 0
            sectionCombo.currentIndex = -1
            Qt.callLater(() => {
                body.cursorPosition = 0
                body.deselect()
                documentViewport.contentItem.contentY = 0
                documentViewport.contentItem.contentX = 0
            })
        }
    }
    MarkdownDocumentStyle { id: documentStyle }
    Connections {
        target: reader.colors
        function onInkChanged() { reader.scheduleDocumentStyle() }
        function onMutedChanged() { reader.scheduleDocumentStyle() }
        function onAccentChanged() { reader.scheduleDocumentStyle() }
        function onSurfaceChanged() { reader.scheduleDocumentStyle() }
        function onEdgeChanged() { reader.scheduleDocumentStyle() }
    }
    onReadingFontSizeChanged: scheduleDocumentStyle()
    Component.onCompleted: {
        displayedTopic = state.topicId
        scheduleDocumentStyle()
    }
    Shortcut { sequences: [StandardKey.Find]; onActivated: { findField.forceActiveFocus(); findField.selectAll() } }
    Shortcut { sequence: "F3"; onActivated: reader.findNext() }
    Shortcut { sequence: "Escape"; onActivated: reader.close() }
    RowLayout {
        anchors.fill: parent
        anchors.margins: 20
        spacing: 20
        Rectangle {
            Layout.preferredWidth: reader.width < 900 ? 182 : 228
            Layout.fillHeight: true
            radius: 10
            color: reader.colors.surface
            border.color: reader.colors.edge
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 14
                Label { text: "文档中心"; color: reader.colors.ink; font.weight: Font.DemiBold; font.pixelSize: 21 }
                Label { text: "使用指南与协议参考"; color: reader.colors.muted; font.pixelSize: 12 }
                ListView {
                    id: topicsList
                    objectName: "lsv_document_topics"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 4
                    model: reader.state.topics
                    currentIndex: {
                        for (let index = 0; index < model.length; ++index) {
                            if (model[index].id === reader.state.topicId) return index
                        }
                        return -1
                    }
                    onCurrentIndexChanged: {
                        if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
                    }
                    onHeightChanged: Qt.callLater(() => {
                        if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
                    })
                    ScrollBar.vertical: Ui.ScrollBar {
                        colors: reader.colors
                        parent: topicsList
                        anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.right: parent.right
                    }
                    delegate: Column {
                        required property var modelData
                        required property int index
                        width: topicsList.width
                        spacing: 4
                        Label {
                            visible: index === 0 || index === 1 || index === 5
                            height: visible ? 28 : 0
                            text: index === 0 ? "开始使用" : index === 1 ? "对点模式" : "协议与排查"
                            color: reader.colors.muted
                            font.pixelSize: 12
                            verticalAlignment: Text.AlignBottom
                            leftPadding: 10
                            bottomPadding: 4
                        }
                        Ui.Button {
                            id: topicButton
                            readonly property bool selected: reader.state.topicId === modelData.id
                            colors: reader.colors
                            objectName: "btn_document_" + modelData.id
                            width: topicsList.width
                            height: 50
                            leftPadding: 12
                            rightPadding: 10
                            flat: true
                            onClicked: reader.state.openTopic(modelData.id)
                            Accessible.name: modelData.title
                            background: Rectangle {
                                radius: 6
                                color: topicButton.selected || topicButton.hovered
                                    ? reader.colors.themeColor("#164b8b", "#edf4ff", "#1c2b3f") : "transparent"
                                border.color: topicButton.activeFocus ? reader.colors.accent : "transparent"
                            }
                            contentItem: Label {
                                text: modelData.title
                                color: topicButton.selected ? reader.colors.accent : reader.colors.ink
                                font.pixelSize: 14
                                font.weight: topicButton.selected ? Font.DemiBold : Font.Normal
                                wrapMode: Text.Wrap
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                    }
                }
                Label { Layout.fillWidth: true; text: "离线可用 · 可边查阅边操作"; color: reader.colors.muted; font.pixelSize: 12; wrapMode: Text.Wrap }
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Ui.Combo {
                    id: sectionCombo
                    objectName: "cmb_document_section"
                    colors: reader.colors
                    Layout.fillWidth: true
                    model: reader.sections
                    textRole: "title"
                    currentIndex: -1
                    displayText: currentIndex < 0 ? "跳转到章节…" : currentText
                    onActivated: index => reader.navigateSection(index)
                    Accessible.name: "跳转到章节"
                    delegate: Ui.MenuItem {
                        required property int index
                        colors: reader.colors
                        width: sectionCombo.popup.availableWidth
                        text: reader.sections[index].title
                        leftPadding: reader.sections[index].level === 3 ? 24 : 12
                        font.weight: reader.sections[index].level === 2 ? Font.DemiBold : Font.Normal
                        highlighted: sectionCombo.highlightedIndex === index
                        checkable: true
                        checked: sectionCombo.currentIndex === index
                    }
                }
                Ui.Button {
                    objectName: "btn_document_font_smaller"
                    colors: reader.colors
                    text: "A−"
                    implicitWidth: 42
                    leftPadding: 6
                    rightPadding: 6
                    enabled: reader.readingFontSize > 14
                    onClicked: reader.readingFontSize -= 1
                    Accessible.name: "减小正文字号"
                    ToolTip.visible: hovered
                    ToolTip.text: "减小正文字号"
                }
                Label { text: reader.readingFontSize; color: reader.colors.muted; horizontalAlignment: Text.AlignHCenter; Layout.preferredWidth: 20 }
                Ui.Button {
                    objectName: "btn_document_font_larger"
                    colors: reader.colors
                    text: "A+"
                    implicitWidth: 42
                    leftPadding: 6
                    rightPadding: 6
                    enabled: reader.readingFontSize < 22
                    onClicked: reader.readingFontSize += 1
                    Accessible.name: "增大正文字号"
                    ToolTip.visible: hovered
                    ToolTip.text: "增大正文字号"
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Ui.Field {
                    id: findField
                    objectName: "le_document_find"
                    colors: reader.colors
                    Layout.fillWidth: true
                    placeholderText: "查找当前正文（Ctrl+F）"
                    onTextChanged: { reader.nextFindPosition = 0; reader.findStatus = "" }
                    onAccepted: reader.findNext()
                    Accessible.name: "查找当前正文"
                }
                Ui.Button { colors: reader.colors; objectName: "btn_document_find_next"; text: "下一处"; onClicked: reader.findNext() }
                Ui.Button { colors: reader.colors; objectName: "btn_document_copy"; text: "复制"; enabled: body.selectedText.length > 0; onClicked: body.copy(); ToolTip.visible: hovered; ToolTip.text: "复制选中文字" }
            }
            Label { objectName: "lbl_document_find_status"; Layout.fillWidth: true; visible: text.length > 0; text: reader.findStatus; color: reader.colors.muted }
            Label { objectName: "lbl_document_error"; Layout.fillWidth: true; visible: text.length > 0; text: reader.state.error; color: reader.colors.accent; wrapMode: Text.Wrap }
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: reader.colors.surface
                border.color: reader.colors.edge
                radius: 10
                ScrollView {
                    id: documentViewport
                    objectName: "view_document_body"
                    anchors.fill: parent
                    anchors.margins: 1
                    clip: true
                    ScrollBar.vertical: Ui.ScrollBar {
                        colors: reader.colors; policy: ScrollBar.AsNeeded
                        parent: documentViewport
                        anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.right: parent.right
                    }
                    ScrollBar.horizontal: Ui.ScrollBar {
                        colors: reader.colors; policy: ScrollBar.AsNeeded
                        parent: documentViewport
                        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                    }
                    Flickable {
                        id: documentFlickable
                        objectName: "flick_document_body"
                        contentWidth: width
                        contentHeight: body.height
                        boundsBehavior: Flickable.StopAtBounds
                        TextArea {
                            id: body
                            objectName: "txb_document_body"
                            width: Math.min(900, Math.max(200, documentFlickable.width - 16))
                            x: Math.max(0, (documentFlickable.width - width) / 2)
                            height: Math.max(implicitHeight, documentFlickable.height)
                            padding: reader.width < 900 ? 18 : 28
                            font.pixelSize: reader.readingFontSize
                            font.weight: Font.Normal
                            text: reader.state.markdown
                            textFormat: TextEdit.MarkdownText
                            baseUrl: "qrc:/help/"
                            readOnly: true
                            selectByMouse: true
                            persistentSelection: true
                            wrapMode: TextEdit.Wrap
                            color: reader.colors.ink
                            selectionColor: reader.colors.accent
                            selectedTextColor: "white"
                            background: null
                            onLinkActivated: link => reader.state.openLink(link)
                            onWidthChanged: reader.scheduleDocumentStyle()
                            Accessible.name: reader.state.title + " 正文"
                        }
                    }
                }
            }
        }
    }
}
