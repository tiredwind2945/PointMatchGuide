import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs as FileDialogs
import "controls" as Ui

ApplicationWindow {
    id: dialog
    required property QtObject state
    required property QtObject colors
    required property Window ownerWindow
    property var file: ({})
    property var widths: []
    property var hiddenColumns: ({})
    property int selectedRow: -1
    property var selectedPoint: ({})
    property bool detailExpanded: false
    readonly property bool hasFilters: search.text.trim().length > 0 || typeFilter.currentIndex > 0 || iedFilter.currentIndex > 0
    readonly property int visibleColumnCount: state.headers.length - Object.keys(hiddenColumns).length
    readonly property real tableWidth: state.headers.reduce((sum, header, index) => sum + columnWidth(index), 0)
    readonly property string selectedIdentity: {
        const cells = selectedPoint.cells || []
        if (!cells.length) return ""
        const identity = state.headers.indexOf(file.fileType === 1 ? "IED" : "点号")
        const name = state.headers.indexOf(file.fileType === 1 ? "Reference" : "名称")
        return [cells[Math.max(0, identity)], name >= 0 ? cells[name] : ""].filter(value => value).join(" · ")
    }
    Ui.TableCopyMenu { id: tableCopyMenu; colors: dialog.colors }
    objectName: "dlg_import_file"
    title: (file.title || "") + " · 文件点位"
    width: 1400
    height: 820
    minimumWidth: 1112
    minimumHeight: 792
    visible: false
    transientParent: ownerWindow
    modality: Qt.NonModal
    readonly property bool customChrome: Qt.platform.os === "windows" || Qt.platform.os === "linux"
    readonly property int shadowMargin: customChrome && visibility !== Window.Maximized
                                         && visibility !== Window.FullScreen ? 16 : 0
    flags: Qt.Window | (customChrome ? Qt.FramelessWindowHint | Qt.WindowSystemMenuHint
                                     | Qt.WindowMinimizeButtonHint | Qt.WindowMaximizeButtonHint
                                     | Qt.WindowCloseButtonHint : 0)
    color: customChrome ? "transparent" : colors.color
    font: ownerWindow.font
    palette: ownerWindow.palette
    onClosing: function(event) {
        if (state.exporting) event.accepted = false
        else state.clear()
    }
    Connections {
        target: dialog.ownerWindow
        function onVisibleChanged() {
            if (!dialog.ownerWindow.visible) dialog.close()
        }
    }
    Ui.WindowChrome {
        window: dialog
        colors: dialog.colors
        visible: dialog.customChrome
        closeEnabled: !dialog.state.exporting
        parent: dialog.Overlay.overlay
        z: 1000000
        x: dialog.shadowMargin; y: dialog.shadowMargin
        width: dialog.width - 2 * dialog.shadowMargin
        height: dialog.height - 2 * dialog.shadowMargin
        cornerRadius: 0
        titleBarRadius: 12
        resizeInset: dialog.shadowMargin
    }
    Rectangle {
        parent: dialog.Overlay.overlay
        x: dialog.shadowMargin; y: dialog.shadowMargin
        width: parent.width - 2 * dialog.shadowMargin
        height: parent.height - 2 * dialog.shadowMargin
        z: 1000001
        visible: dialog.shadowMargin > 0
        color: "transparent"; radius: 12
        border.color: dialog.colors.themeColor("#9bb0c8", "#b8c7da", "#526174")
    }
    Repeater {
        model: dialog.shadowMargin > 0 ? 8 : 0
        Rectangle {
            required property int index
            readonly property real spread: (index + 1) * 2
            x: dialog.shadowMargin - spread; y: dialog.shadowMargin - spread
            width: dialog.width - 2 * (dialog.shadowMargin - spread)
            height: dialog.height - 2 * (dialog.shadowMargin - spread)
            radius: 12 + spread
            color: "#0a000000"
        }
    }
    Rectangle {
        x: dialog.shadowMargin; y: dialog.shadowMargin
        width: dialog.width - 2 * dialog.shadowMargin
        height: dialog.height - 2 * dialog.shadowMargin
        radius: dialog.shadowMargin > 0 ? 12 : 0
        color: dialog.colors.surface
    }
    Rectangle {
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        anchors.leftMargin: dialog.shadowMargin; anchors.rightMargin: dialog.shadowMargin
        anchors.bottomMargin: dialog.shadowMargin
        height: 60; color: dialog.colors.surface
        Ui.Button {
            colors: dialog.colors
            objectName: "btn_file_content_export"
            text: dialog.state.exporting ? "正在导出…" : "导出当前筛选点表（" + dialog.state.model.count + "）"
            enabled: dialog.state.canExport
            toolTipText: enabled ? "导出当前筛选的 " + dialog.state.model.count + " 条点位，包含所有数据列。" : dialog.state.exportUnavailableReason
            Accessible.description: toolTipText
            anchors.left: parent.left; anchors.leftMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            onClicked: saveFile.open()
        }
        Ui.Button {
            colors: dialog.colors
            objectName: "btn_file_content_close"
            text: "关闭"; outlined: true
            enabled: !dialog.state.exporting
            anchors.right: parent.right; anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            onClicked: dialog.close()
        }
    }
    function showFile(selectedFile) {
        if (state.exporting) return
        if (!visible) {
            x = ownerWindow.x + Math.max(0, (ownerWindow.width - width) / 2)
            y = ownerWindow.y + Math.max(0, (ownerWindow.height - height) / 2)
        }
        file = selectedFile
        clearFilters()
        fileInformation.checked = false
        state.openFile(file.fileType)
        show()
        if (visibility === Window.Minimized) showNormal()
        raise()
        requestActivate()
        Qt.callLater(() => search.forceActiveFocus())
    }
    function clearSelection() {
        selectedRow = -1
        selectedPoint = ({})
        detailExpanded = false
        points.currentIndex = -1
    }
    function applyFilter() {
        if (!search || !typeFilter || !iedFilter || !points) return
        clearSelection()
        state.filter(search.text, typeFilter.currentIndex, iedFilter.currentIndex)
    }
    function clearFilters() {
        search.text = ""
        typeFilter.currentIndex = 0
        iedFilter.currentIndex = 0
        applyFilter()
    }
    function selectPoint(row) {
        const point = state.model.pointAt(row)
        if (!point.cells || !point.cells.length) return
        selectedRow = row
        selectedPoint = point
        points.currentIndex = row
        detailExpanded = true
        points.positionViewAtIndex(row, ListView.Contain)
    }
    function defaultColumnWidth(header) {
        if (["点号", "类型", "FC", "负序", "带时标", "子信号数", "IOA", "ASDU", "变比", "P", "Q", "I"].includes(header)) return 80
        if (["LD", "LN", "DO", "DA", "电压等级"].includes(header)) return 100
        if (header === "原始合成表达式") return 380
        if (["Reference", "路径"].includes(header)) return 360
        if (header === "描述") return 280
        if (["IED", "mRID", "名称", "间隔", "厂站"].includes(header)) return 200
        if (header === "别名") return 140
        return 180
    }
    function resetColumns() {
        widths = state.headers.map(header => defaultColumnWidth(header))
        hiddenColumns = ({})
        if (tableScroll.contentItem) tableScroll.contentItem.contentX = 0
    }
    function resetColumnWidths() {
        widths = state.headers.map(header => defaultColumnWidth(header))
        clampHorizontalPosition()
    }
    function columnWidth(index) { return hiddenColumns[index] ? 0 : (widths[index] || 180) }
    function clampHorizontalPosition() {
        Qt.callLater(function() {
            const content = tableScroll.contentItem
            if (content) content.contentX = Math.min(content.contentX, Math.max(0, tableWidth - tableScroll.availableWidth))
        })
    }
    function resizeColumn(index, value) {
        if (index < 0 || index >= state.headers.length || !isFinite(value)) return
        const next = widths.slice()
        next[index] = Math.max(64, Math.min(1000, value))
        widths = next
        clampHorizontalPosition()
    }
    function toggleColumn(index) {
        if (index < 0 || index >= state.headers.length || (!hiddenColumns[index] && visibleColumnCount <= 1)) return
        const next = Object.assign({}, hiddenColumns)
        if (next[index]) delete next[index]; else next[index] = true
        hiddenColumns = next
        clampHorizontalPosition()
    }
    Connections {
        target: dialog.state
        function onContentsChanged() {
            dialog.clearSelection()
            dialog.resetColumns()
            if (!dialog.state.loading) dialog.applyFilter()
        }
    }
    Connections {
        target: dialog.state.model
        function onModelReset() { dialog.clearSelection() }
    }
    Shortcut {
        sequence: "Ctrl+F"
        context: Qt.WindowShortcut
        enabled: dialog.visible
        onActivated: { search.forceActiveFocus(); search.selectAll() }
    }
    FileDialogs.FileDialog {
        id: saveFile
        objectName: "dlg_file_content_export"
        title: "导出当前筛选点表"
        fileMode: FileDialogs.FileDialog.SaveFile
        nameFilters: ["Excel (*.xlsx)"]
        onAccepted: dialog.state.exportReport(selectedFile)
    }
    Ui.Menu {
        id: columnMenu
        objectName: "menu_file_content_columns"
        colors: dialog.colors
        title: "显示列"
        Instantiator {
            model: dialog.state.headers
            delegate: Ui.MenuItem {
                required property int index
                required property string modelData
                objectName: "menu_file_content_column_" + index
                colors: dialog.colors
                text: modelData
                checkable: true
                checked: !dialog.hiddenColumns[index]
                enabled: dialog.hiddenColumns[index] === true || dialog.visibleColumnCount > 1
                onTriggered: dialog.toggleColumn(index)
            }
            onObjectAdded: (index, object) => columnMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => columnMenu.removeItem(object)
        }
        Ui.MenuSeparator { colors: dialog.colors }
        Ui.MenuItem {
            colors: dialog.colors
            objectName: "menu_file_content_columns_all"
            text: "显示全部列"
            onTriggered: { dialog.hiddenColumns = ({}); dialog.clampHorizontalPosition() }
        }
        Ui.MenuItem {
            colors: dialog.colors
            objectName: "menu_file_content_columns_reset"
            text: "恢复默认列宽"
            onTriggered: dialog.resetColumnWidths()
        }
    }
    Shortcut {
        sequence: "Escape"
        context: Qt.WindowShortcut
        enabled: dialog.visible && !dialog.state.exporting
        onActivated: dialog.close()
    }
    ColumnLayout {
        anchors.left: parent.left; anchors.right: parent.right
        anchors.top: parent.top; anchors.bottom: parent.bottom
        anchors.leftMargin: dialog.shadowMargin + 20
        anchors.rightMargin: dialog.shadowMargin + 20
        anchors.topMargin: dialog.shadowMargin + (dialog.customChrome ? 46 : 0) + 4
        anchors.bottomMargin: dialog.shadowMargin + 64
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true; Layout.minimumWidth: 100
                text: dialog.state.currentFile.file_name || dialog.file.fileName || ""
                elide: Text.ElideMiddle; color: dialog.colors.ink; textFormat: Text.PlainText
                font.bold: true
                HoverHandler { id: fileNameHover }
                ToolTip.visible: fileNameHover.hovered && truncated
                ToolTip.text: text
            }
            Label {
                text: "版本：" + (dialog.state.currentFile.version || dialog.file.version || "—")
                color: dialog.colors.muted; textFormat: Text.PlainText
            }
            Label {
                text: "导入时间：" + (dialog.state.currentFile.create_time || dialog.file.importTime || "—")
                color: dialog.colors.muted; textFormat: Text.PlainText
            }
            Ui.Button {
                id: fileInformation
                objectName: "btn_file_content_information"
                colors: dialog.colors
                text: checked ? "收起文件信息" : "文件信息"
                flat: true; checkable: true; implicitHeight: 32
            }
        }
        ScrollView {
            id: informationScroll
            objectName: "grp_file_content_information"
            readonly property int panelHeight: dialog.file.fileType === 1 ? 100 : 44
            visible: fileInformation.checked
            Layout.fillWidth: true
            Layout.minimumHeight: panelHeight; Layout.preferredHeight: panelHeight; Layout.maximumHeight: panelHeight
            clip: true; contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical: Ui.ScrollBar { colors: dialog.colors }
            ColumnLayout {
                width: informationScroll.availableWidth
                TextField {
                    objectName: "txt_import_file_path"
                    Layout.fillWidth: true
                    text: dialog.state.currentFile.file_path || dialog.file.filePath || ""
                    readOnly: true; selectByMouse: true
                    Accessible.name: "已导入文件路径"
                    color: dialog.colors.muted
                    background: Rectangle { color: "transparent" }
                }
                TextArea {
                    background: Rectangle { color: "transparent" }
                    objectName: "txb_file_content_ied_metadata"
                    Layout.fillWidth: true
                    visible: dialog.file.fileType === 1 && dialog.state.iedMetadata.length > 0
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
        }
        RowLayout {
            Layout.fillWidth: true
            Ui.Combo {
                id: iedFilter
                objectName: "cmb_file_content_ied"
                colors: dialog.colors
                visible: dialog.file.fileType === 1
                Layout.preferredWidth: 220
                model: dialog.state.ieds
                Accessible.name: "IED 筛选"
                onCurrentIndexChanged: dialog.applyFilter()
            }
            Ui.Combo {
                id: typeFilter
                objectName: "cmb_file_content_type"
                colors: dialog.colors
                Layout.preferredWidth: 120
                model: dialog.state.types
                Accessible.name: "点位类型筛选"
                onCurrentIndexChanged: dialog.applyFilter()
            }
            Ui.Field {
                id: search
                objectName: "le_file_content_search"
                colors: dialog.colors
                Layout.fillWidth: true; Layout.minimumWidth: 180
                placeholderText: "搜索点号、名称、描述、Reference 或参与量"
                Accessible.name: "点位关键字搜索"
                onTextChanged: dialog.applyFilter()
                Keys.onDownPressed: {
                    if (points.count > 0) { dialog.selectPoint(0); points.forceActiveFocus() }
                }
            }
            Ui.Button {
                objectName: "btn_file_content_clear_filters"
                colors: dialog.colors
                text: "清空筛选"
                enabled: dialog.hasFilters
                onClicked: dialog.clearFilters()
            }
            Ui.Button {
                id: columnsButton
                objectName: "btn_file_content_columns"
                colors: dialog.colors
                text: "显示列"
                onClicked: columnMenu.popup(columnsButton, 0, columnsButton.height)
            }
        }
        Label {
            objectName: "lbl_file_content_expression_status"
            Layout.fillWidth: true; visible: text.length > 0
            text: dialog.state.expressionStatus
            color: dialog.colors.muted; elide: Text.ElideRight; textFormat: Text.PlainText
            HoverHandler { id: expressionHover }
            ToolTip.visible: expressionHover.hovered && truncated
            ToolTip.text: text
        }
        Label {
            objectName: "lbl_file_content_export_status"
            Layout.fillWidth: true; visible: text.length > 0
            text: dialog.state.exportMessage
            color: dialog.colors.accent; elide: Text.ElideRight; textFormat: Text.PlainText
            HoverHandler { id: exportHover }
            ToolTip.visible: exportHover.hovered && truncated
            ToolTip.text: text
        }
        RowLayout {
            Layout.fillWidth: true
            Label {
                objectName: "lbl_file_content_count"
                text: dialog.state.loading ? "正在读取已导入的点位…" : "符合 " + dialog.state.model.count + " / 总计 " + dialog.state.total
                color: dialog.colors.muted
            }
            Label {
                Layout.fillWidth: true
                text: "点击行查看详情 · 表头拖动调宽 · Ctrl+F 搜索"
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideRight; font.pixelSize: 12; color: dialog.colors.muted
            }
        }
        RowLayout {
            visible: dialog.selectedRow >= 0
            Layout.fillWidth: true
            Label {
                objectName: "lbl_file_content_detail_title"
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: "点位详情 · " + dialog.selectedIdentity
                color: dialog.colors.ink; font.bold: true; elide: Text.ElideMiddle; textFormat: Text.PlainText
            }
            Ui.Button {
                objectName: "btn_file_content_detail_toggle"
                colors: dialog.colors
                text: dialog.detailExpanded ? "收起详情" : "展开详情"
                flat: true; implicitHeight: 32
                onClicked: dialog.detailExpanded = !dialog.detailExpanded
            }
        }
        SplitView {
            Layout.fillWidth: true; Layout.fillHeight: true
            orientation: Qt.Vertical
            handle: Rectangle {
                objectName: "sp_file_content_handle"
                implicitHeight: 8
                color: SplitHandle.hovered || SplitHandle.pressed ? dialog.colors.accent : dialog.colors.edge
            }
            ScrollView {
                id: tableScroll
                objectName: "grp_file_content_table"
                SplitView.fillHeight: true
                SplitView.minimumHeight: 168
                clip: true
                rightPadding: pointsBar.visible ? pointsBar.width : 0
                bottomPadding: horizontalBar.height
                contentWidth: dialog.tableWidth
                contentHeight: availableHeight
                ScrollBar.vertical.policy: ScrollBar.AlwaysOff
                ScrollBar.horizontal: Ui.ScrollBar {
                    id: horizontalBar
                    objectName: "scb_file_content_horizontal"
                    colors: dialog.colors
                    parent: tableScroll
                    x: tableScroll.leftPadding
                    y: tableScroll.height - height
                    width: tableScroll.availableWidth
                    policy: ScrollBar.AlwaysOn
                }
                ColumnLayout {
                    width: Math.max(tableScroll.availableWidth, dialog.tableWidth)
                    height: tableScroll.availableHeight
                    spacing: 0
                    Row {
                        id: tableHeader
                        Layout.fillWidth: true
                        Repeater {
                            model: dialog.state.headers
                            delegate: Rectangle {
                                id: headerCell
                                required property int index
                                required property string modelData
                                visible: !dialog.hiddenColumns[index]
                                width: dialog.columnWidth(index); height: 38
                                color: dialog.colors.themeColor("#123d7a", "#f8fafc", "#181f27")
                                Label {
                                    anchors.fill: parent; anchors.margins: 8
                                    text: headerCell.modelData; color: dialog.colors.ink; font.bold: true
                                    elide: Text.ElideRight; textFormat: Text.PlainText
                                }
                                Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: dialog.colors.edge }
                                MouseArea {
                                    objectName: "drag_file_content_column_" + headerCell.index
                                    anchors.right: parent.right; width: 10; height: parent.height
                                    hoverEnabled: true; cursorShape: Qt.SplitHCursor; preventStealing: true
                                    property real startX
                                    property real startWidth
                                    ToolTip.visible: containsMouse && !pressed
                                    ToolTip.text: "左右拖动调整列宽"
                                    onPressed: mouse => { startX = mapToItem(null, mouse.x, mouse.y).x; startWidth = headerCell.width }
                                    onPositionChanged: mouse => {
                                        if (pressed) dialog.resizeColumn(headerCell.index, startWidth + mapToItem(null, mouse.x, mouse.y).x - startX)
                                    }
                                }
                            }
                        }
                    }
                    ListView {
                        id: points
                        objectName: "lsv_file_content_points"
                        Layout.fillWidth: true; Layout.fillHeight: true
                        clip: true
                        model: dialog.state.model
                        currentIndex: -1
                        keyNavigationEnabled: false
                        activeFocusOnTab: true
                        Accessible.name: "文件点位列表"
                        Keys.onDownPressed: dialog.selectPoint(Math.min(count - 1, dialog.selectedRow + 1))
                        Keys.onUpPressed: dialog.selectPoint(Math.max(0, dialog.selectedRow - 1))
                        Keys.onReturnPressed: dialog.selectPoint(dialog.selectedRow >= 0 ? dialog.selectedRow : 0)
                        Keys.onEnterPressed: dialog.selectPoint(dialog.selectedRow >= 0 ? dialog.selectedRow : 0)
                        ScrollBar.vertical: Ui.ScrollBar {
                            id: pointsBar
                            objectName: "scb_file_content_vertical"
                            colors: dialog.colors
                            // Keep the row scrollbar at the viewport edge for wide tables.
                            parent: tableScroll
                            anchors.right: parent.right
                            y: tableScroll.topPadding + tableHeader.height
                            height: points.height
                            z: 1
                        }
                        delegate: Rectangle {
                            id: pointRow
                            required property int index
                            required property var cells
                            required property string details
                            width: points.width; height: 38
                            color: dialog.selectedRow === index ? dialog.colors.themeColor("#164b8b", "#eaf3ff", "#1c2b3f")
                                : index % 2 ? dialog.colors.themeColor("#123d7a", "#f7f9fc", "#181f27") : dialog.colors.surface
                            Row {
                                Repeater {
                                    model: pointRow.cells
                                    delegate: Label {
                                        required property int index
                                        required property string modelData
                                        visible: !dialog.hiddenColumns[index]
                                        width: dialog.columnWidth(index); height: 38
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
                                onTapped: { dialog.selectPoint(pointRow.index); points.forceActiveFocus() }
                            }
                        }
                    }
                }
                ColumnLayout {
                    parent: tableScroll
                    anchors.centerIn: parent
                    width: Math.min(parent.availableWidth - 32, 500)
                    visible: dialog.state.loading || !!dialog.state.error.length || points.count === 0
                    z: 2; spacing: 10
                    BusyIndicator { Layout.alignment: Qt.AlignHCenter; visible: dialog.state.loading; running: visible }
                    Label {
                        objectName: "lbl_file_content_empty"
                        Layout.fillWidth: true
                        text: dialog.state.loading ? "正在读取点位…" : dialog.state.error.length ? "点表读取失败"
                            : dialog.state.total === 0 ? "当前文件没有点位记录" : "没有符合当前筛选条件的点位"
                        wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
                        color: dialog.colors.ink; textFormat: Text.PlainText
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: !dialog.state.loading && (!!dialog.state.error.length || dialog.hasFilters)
                        text: dialog.state.error.length ? dialog.state.error
                            : "筛选：" + typeFilter.displayText + (dialog.file.fileType === 1 ? " · " + iedFilter.displayText : "")
                                + (search.text.trim().length ? " · 关键字：" + search.text.trim() : "")
                        wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
                        color: dialog.colors.muted; textFormat: Text.PlainText
                    }
                    Ui.Button {
                        objectName: "btn_file_content_empty_clear"
                        Layout.alignment: Qt.AlignHCenter
                        colors: dialog.colors
                        visible: !dialog.state.loading && !dialog.state.error.length && dialog.hasFilters
                        text: "清空筛选"
                        onClicked: dialog.clearFilters()
                    }
                    Ui.Button {
                        objectName: "btn_file_content_retry"
                        Layout.alignment: Qt.AlignHCenter
                        colors: dialog.colors
                        visible: !dialog.state.loading && dialog.state.error.length > 0
                        text: "重新读取"
                        onClicked: dialog.showFile(dialog.file)
                    }
                }
            }
            ScrollView {
                id: detailScroll
                objectName: "grp_file_content_detail"
                visible: dialog.selectedRow >= 0 && dialog.detailExpanded
                SplitView.minimumHeight: 110
                SplitView.preferredHeight: fileInformation.checked ? 110 : 188
                SplitView.maximumHeight: 360
                clip: true; contentWidth: availableWidth; rightPadding: 8
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ScrollBar.vertical: Ui.ScrollBar {
                    objectName: "scb_file_content_detail_vertical"
                    colors: dialog.colors
                    parent: detailScroll
                    anchors.right: parent.right
                    y: detailScroll.topPadding
                    height: detailScroll.availableHeight
                    z: 1
                }
                TextArea {
                    background: Rectangle { color: "transparent" }
                    objectName: "txb_file_content_detail"
                    width: detailScroll.availableWidth
                    readOnly: true; selectByMouse: true
                    wrapMode: TextEdit.WrapAnywhere; textFormat: TextEdit.PlainText
                    color: dialog.colors.ink
                    Accessible.name: "所选点位完整详情"
                    text: {
                        const cells = dialog.selectedPoint.cells || []
                        const lines = cells.map((cell, index) => dialog.state.headers[index] + "：" + cell)
                        if (dialog.selectedPoint.details) lines.push(dialog.selectedPoint.details)
                        return lines.join("\n")
                    }
                }
            }
        }
    }
}
