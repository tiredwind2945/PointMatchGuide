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
    readonly property bool customChrome: Qt.platform.os === "windows" || Qt.platform.os === "linux"
    readonly property int shadowMargin: customChrome && visibility !== Window.Maximized
                                         && visibility !== Window.FullScreen ? 16 : 0
    flags: Qt.Window | (customChrome ? Qt.FramelessWindowHint | Qt.WindowSystemMenuHint
                                     | Qt.WindowMinimizeButtonHint | Qt.WindowMaximizeButtonHint
                                     | Qt.WindowCloseButtonHint : 0)
    color: customChrome ? "transparent" : colors.color
    font.family: Qt.platform.os === "windows" ? "Microsoft YaHei" : "Noto Sans CJK SC"
    font.pixelSize: 15
    palette.window: colors.color
    palette.windowText: colors.ink
    palette.text: colors.ink
    palette.base: colors.surface
    palette.highlight: colors.accent
    palette.highlightedText: "white"
    Ui.WindowChrome {
        window: reader
        colors: reader.colors
        visible: reader.customChrome
        parent: reader.Overlay.overlay
        z: 1000000
        x: reader.shadowMargin; y: reader.shadowMargin
        width: reader.width - 2 * reader.shadowMargin
        height: reader.height - 2 * reader.shadowMargin
        cornerRadius: 0
        titleBarRadius: 12
        resizeInset: reader.shadowMargin
    }
    Rectangle {
        parent: reader.Overlay.overlay
        x: reader.shadowMargin; y: reader.shadowMargin
        width: parent.width - 2 * reader.shadowMargin
        height: parent.height - 2 * reader.shadowMargin
        z: 1000001
        visible: reader.shadowMargin > 0
        color: "transparent"; radius: 12
        border.color: reader.colors.themeColor("#9bb0c8", "#b8c7da", "#526174")
    }
    Repeater {
        model: reader.shadowMargin > 0 ? 8 : 0
        Rectangle {
            required property int index
            readonly property real spread: (index + 1) * 2
            x: reader.shadowMargin - spread; y: reader.shadowMargin - spread
            width: reader.width - 2 * (reader.shadowMargin - spread)
            height: reader.height - 2 * (reader.shadowMargin - spread)
            radius: 12 + spread
            color: "#0a000000"
        }
    }
    Rectangle {
        objectName: "surface_documentation_window"
        x: reader.shadowMargin; y: reader.shadowMargin
        width: reader.width - 2 * reader.shadowMargin
        height: reader.height - 2 * reader.shadowMargin
        radius: reader.shadowMargin > 0 ? 12 : 0
        color: reader.colors.color
    }
    property string findStatus: ""
    property int nextFindPosition: 0
    property string displayedTopic: ""
    property int readingFontSize: 16
    property bool stylePending: false
    property int navigationRevision: 0
    property var globalSearchResults: []
    property string searchedQuery: ""
    property string globalSearchStatus: "输入关键词，搜索八篇内置文档"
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
    function searchAllDocuments() {
        searchedQuery = globalSearchField.text.trim()
        globalSearchResults = state.search(searchedQuery)
        globalSearchStatus = !searchedQuery.length ? "请输入搜索内容"
            : !globalSearchResults.length ? "未找到相关内容"
            : globalSearchResults.length === 100 ? "显示前 100 条结果，可增加关键词缩小范围"
            : "找到 " + globalSearchResults.length + " 条结果"
    }
    function openSearchResult(result) {
        if (!state.openAt(result.topicId, result.position, result.length)) return
        globalSearchDialog.close()
        findField.text = searchedQuery
        nextFindPosition = result.position + result.length
        findStatus = "已定位搜索结果"
    }
    function showSection(topic, heading) {
        globalSearchDialog.close()
        return state.openSection(topic, heading)
    }
    Connections {
        target: reader.state
        function onDocumentChanged() {
            reader.scheduleDocumentStyle()
            if (reader.displayedTopic === reader.state.topicId) return
            ++reader.navigationRevision
            reader.displayedTopic = reader.state.topicId
            findField.clear()
            reader.findStatus = ""
            reader.nextFindPosition = 0
            sectionCombo.currentIndex = -1
            const revision = reader.navigationRevision
            Qt.callLater(() => {
                if (revision !== reader.navigationRevision) return
                body.cursorPosition = 0
                body.deselect()
                documentViewport.contentItem.contentY = 0
                documentViewport.contentItem.contentX = 0
            })
        }
        function onNavigationRequested(position, length) {
            const revision = ++reader.navigationRevision
            // Markdown import, visual formatting and layout all precede scrolling.
            Qt.callLater(() => Qt.callLater(() => {
                if (revision !== reader.navigationRevision) return
                reader.revealSelection(position, position + length)
            }))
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
    Shortcut {
        sequences: [StandardKey.Find]
        onActivated: {
            const field = globalSearchDialog.visible ? globalSearchField : findField
            field.forceActiveFocus()
            field.selectAll()
        }
    }
    Shortcut { sequence: "F3"; enabled: !globalSearchDialog.visible; onActivated: reader.findNext() }
    Shortcut { sequence: "Escape"; enabled: !globalSearchDialog.visible; onActivated: reader.close() }
    Dialog {
        id: globalSearchDialog
        objectName: "dlg_document_global_search"
        parent: reader.Overlay.overlay
        title: "搜索全部文档"
        width: Math.min(800, parent.width - 40)
        height: Math.min(650, parent.height - 40)
        x: (parent.width - width) / 2
        y: (parent.height - height) / 2
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        padding: 20
        onOpened: { globalSearchField.forceActiveFocus(); globalSearchField.selectAll() }
        onClosed: globalSearchButton.forceActiveFocus()
        background: Rectangle { color: reader.colors.surface; border.color: reader.colors.edge; radius: 10 }
        header: Label {
            text: globalSearchDialog.title
            color: reader.colors.ink
            font.pixelSize: 20
            font.weight: Font.DemiBold
            padding: 20
            bottomPadding: 0
        }
        footer: Item {
            implicitHeight: 60
            Ui.Button {
                colors: reader.colors
                text: "关闭"
                anchors.right: parent.right
                anchors.rightMargin: 20
                anchors.verticalCenter: parent.verticalCenter
                onClicked: globalSearchDialog.close()
            }
        }
        contentItem: ColumnLayout {
            spacing: 12
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Ui.Field {
                    id: globalSearchField
                    objectName: "le_document_global_search"
                    colors: reader.colors
                    Layout.fillWidth: true
                    placeholderText: "搜索使用指南与协议参考"
                    Accessible.name: "搜索全部文档"
                    onAccepted: reader.searchAllDocuments()
                    onTextChanged: {
                        reader.globalSearchResults = []
                        reader.globalSearchStatus = text.trim().length ? "按 Enter 或点击搜索" : "输入关键词，搜索八篇内置文档"
                    }
                }
                Ui.Button {
                    objectName: "btn_document_global_search_submit"
                    colors: reader.colors
                    text: "搜索"
                    onClicked: reader.searchAllDocuments()
                }
            }
            Label {
                objectName: "lbl_document_global_search_status"
                Layout.fillWidth: true
                text: reader.globalSearchStatus
                color: reader.colors.muted
                wrapMode: Text.Wrap
                Accessible.role: Accessible.StaticText
            }
            ListView {
                id: searchResultsList
                objectName: "lsv_document_search_results"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 8
                model: reader.globalSearchResults
                ScrollBar.vertical: Ui.ScrollBar {
                    colors: reader.colors
                    parent: searchResultsList
                    anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.right: parent.right
                }
                delegate: Ui.Button {
                    id: searchResult
                    required property var modelData
                    required property int index
                    objectName: "btn_document_search_result_" + index
                    colors: reader.colors
                    width: searchResultsList.width - 12
                    implicitHeight: resultContent.implicitHeight + topPadding + bottomPadding
                    padding: 14
                    flat: true
                    Accessible.name: modelData.topicTitle + "，" + modelData.section + "，" + modelData.snippet
                    onClicked: reader.openSearchResult(modelData)
                    background: Rectangle {
                        radius: 6
                        color: reader.colors.themeColor("#123d7a", "#f8fafc", "#181f27")
                        border.color: searchResult.hovered || searchResult.activeFocus ? reader.colors.accent : reader.colors.edge
                    }
                    contentItem: ColumnLayout {
                        id: resultContent
                        spacing: 6
                        Label {
                            Layout.fillWidth: true
                            text: searchResult.modelData.topicTitle
                            textFormat: Text.PlainText
                            font.weight: Font.DemiBold
                            color: reader.colors.accent
                            wrapMode: Text.Wrap
                        }
                        Label {
                            Layout.fillWidth: true
                            text: searchResult.modelData.section
                            textFormat: Text.PlainText
                            color: reader.colors.muted
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                        }
                        Label {
                            Layout.fillWidth: true
                            text: searchResult.modelData.snippet
                            textFormat: Text.PlainText
                            color: reader.colors.ink
                            wrapMode: Text.Wrap
                            maximumLineCount: 3
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
    }
    RowLayout {
        anchors.fill: parent
        anchors.margins: reader.shadowMargin + 20
        anchors.topMargin: reader.shadowMargin + (reader.customChrome ? 46 : 0) + 20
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
                Ui.Button {
                    id: globalSearchButton
                    objectName: "btn_document_global_search"
                    colors: reader.colors
                    Layout.fillWidth: true
                    text: "搜索全部文档"
                    onClicked: globalSearchDialog.open()
                }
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
                            height: visible ? 30 : 0
                            text: index === 0 ? "开始使用" : index === 1 ? "对点模式" : "协议与排查"
                            color: reader.colors.ink
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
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
                            leftPadding: 20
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
                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.NoButton
                            scrollGestureEnabled: false
                            onWheel: wheel => {
                                // Keep fine-grained trackpad scrolling on Flickable's native path.
                                if (wheel.pixelDelta.x !== 0 || wheel.pixelDelta.y !== 0 || wheel.angleDelta.y === 0) {
                                    wheel.accepted = false
                                    return
                                }
                                // Advance five body lines per notch without inertia slowing repeated input.
                                const step = reader.readingFontSize * 1.5 * 5
                                documentFlickable.cancelFlick()
                                documentFlickable.contentY = Math.max(0, Math.min(
                                    documentFlickable.contentY - wheel.angleDelta.y / 120 * step,
                                    Math.max(0, documentFlickable.contentHeight - documentFlickable.height)))
                                wheel.accepted = true
                            }
                        }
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
