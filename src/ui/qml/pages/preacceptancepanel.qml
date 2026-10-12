import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls" as Ui

ColumnLayout {
    id: panel
    required property QtObject imports
    required property QtObject workflow
    required property QtObject colors
    readonly property QtObject state: imports.preAcceptance
    Component.onCompleted: state.filter(type.currentIndex + 1, search.text, state.failuresOnly)
    spacing: 8
    RowLayout {
        Ui.Button {
            colors: panel.colors
            objectName: "btn_preacceptance_start"
            text: "开始预验收"
            primary: true
            enabled: panel.state.canStart
            onClicked: panel.state.start()
        }
        Ui.Button {
            colors: panel.colors
            text: panel.state.persistenceFailed ? "重试保存" : "结束本轮"
            enabled: panel.state.active
            onClicked: panel.state.persistenceFailed ? panel.state.retrySave() : endRun.open()
        }
        Ui.Button {
            colors: panel.colors
            text: "刷新基准"
            enabled: !panel.state.busy
            onClicked: panel.state.reload()
        }
        Item {
            Layout.fillWidth: true
        }
        Ui.Button {
            colors: panel.colors
            text: "查看验收报告"
            enabled: panel.workflow.navigation[4].available
            onClicked: panel.workflow.currentPage = 4
        }
    }
    RowLayout {
        visible: panel.state.resumableRuns.length > 0 && !panel.state.active
        Ui.Combo {
            id: resumeRun
            colors: panel.colors
            objectName: "cmb_preacceptance_resume"
            Layout.fillWidth: true
            model: panel.state.resumableRuns
            textRole: "label"
            enabled: !panel.state.busy
        }
        Ui.Button {
            colors: panel.colors
            objectName: "btn_preacceptance_resume"
            text: "继续所选批次"
            enabled: panel.state.canStart && resumeRun.currentIndex >= 0
            onClicked: panel.state.resume(panel.state.resumableRuns[resumeRun.currentIndex].id)
        }
    }
    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: "以工程主站点表为基准。现场人员核对实际装置和后台后人工确认；接收值、命令回执均不自动判为通过。本结果不代表外部调度主站正式验收。"
        color: panel.colors.muted
    }
    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: panel.state.channelSummary
        color: panel.colors.ink
    }
    RowLayout {
        Label { text: "比对时间窗（ms）"; color: panel.colors.muted }
        Ui.SpinBox {
            colors: panel.colors
            from: 10; to: 300000; value: panel.state.comparisonWindowMs; editable: true
            enabled: !panel.state.busy
            onValueModified: panel.state.configureComparison(value, panel.state.ycTolerancePct)
        }
        Label { text: "遥测容差（%）"; color: panel.colors.muted }
        Ui.Field {
            colors: panel.colors
            Layout.preferredWidth: 90
            text: String(panel.state.ycTolerancePct)
            enabled: !panel.state.busy
            onEditingFinished: panel.state.configureComparison(panel.state.comparisonWindowMs, Number(text))
        }
    }
    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: "启用通道均连接后开始；遥信/遥测同时比对，遥控/遥调仅使用当前控制通道。遥测容差以 max(1, 各通道绝对值最大值) 为基准；无协议时标时仅比较接收时间。"
        color: panel.colors.muted
    }
    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: panel.state.alert
        visible: text.length > 0
        color: panel.colors.accent
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        spacing: 8
        Label {
            objectName: "lbl_preacceptance_counts"
            Layout.minimumWidth: 0
            wrapMode: Text.Wrap
            text: panel.state.counts
            color: panel.colors.ink
        }
        Rectangle {
            objectName: "sep_preacceptance_exceptions"
            Layout.preferredWidth: 1; Layout.maximumWidth: 1
            Layout.preferredHeight: 20; Layout.alignment: Qt.AlignVCenter
            Layout.leftMargin: 4; Layout.rightMargin: 4
            color: panel.colors.edge
        }
        Ui.Button {
            id: exceptions
            objectName: "btn_preacceptance_exceptions"
            colors: panel.colors
            text: "异常 " + panel.state.exceptionCount
            flat: true; checkable: true
            checked: panel.state.failuresOnly
            enabled: panel.state.exceptionCount > 0 || panel.state.failuresOnly
            implicitHeight: 28; implicitWidth: contentItem.implicitWidth + 16
            leftPadding: 8; rightPadding: 8; topPadding: 2; bottomPadding: 2
            font.pixelSize: 13
            readonly property color exceptionColor: panel.colors.themeColor("#ff96a6", "#ce334d", "#ff889c")
            palette.buttonText: enabled ? exceptionColor : panel.colors.muted
            background: Rectangle {
                radius: 5
                color: exceptions.checked ? panel.colors.themeColor("#3c2b36", "#fff1f2", "#3c2b36")
                    : exceptions.hovered && exceptions.enabled ? panel.colors.themeColor("#382a35", "#fff7f8", "#382a35") : "transparent"
                border.color: exceptions.checked || exceptions.activeFocus ? exceptions.exceptionColor : "transparent"
                border.width: exceptions.activeFocus ? 2 : 1
            }
            Accessible.name: (type.currentIndex === 0 ? "遥信" : "遥测") + "异常 " + panel.state.exceptionCount
            Accessible.description: "仅筛选显示，不改变验收点表、接收、人工确认与报告；再次点击恢复全部点位"
            Accessible.checkable: true
            Accessible.checked: checked
            onClicked: {
                panel.state.filter(type.currentIndex + 1, search.text, !panel.state.failuresOnly)
                if (!panel.state.failuresOnly && panel.state.exceptionCount === 0) search.forceActiveFocus()
            }
            ToolTip.visible: hovered
            ToolTip.text: (checked ? "再次点击取消异常筛选" : "点击只显示异常点位")
                + "；仅筛选显示，不改变验收点表、接收、人工确认与报告"
        }
        Item { Layout.fillWidth: true }
    }
    Item {
        Layout.fillWidth: true
        implicitHeight: Math.max(type.implicitHeight, search.implicitHeight)
        Ui.Segmented {
            id: type
            colors: panel.colors
            objectName: "tab_preacceptance_type"
            model: ["遥信", "遥测"]
            currentIndex: 0
            anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
            onActivated: index => panel.state.filter(index + 1, search.text, false)
        }
        Ui.Field {
            id: search
            colors: panel.colors
            objectName: "le_preacceptance_search"
            anchors.right: clearDisplay.left; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
            width: 360
            placeholderText: "搜索主站点名、确认人或说明"
            Accessible.name: "搜索主站点名、确认人或说明"
            onTextEdited: panel.state.filter(type.currentIndex + 1, text, panel.state.failuresOnly)
        }
        Ui.Button {
            id: clearDisplay
            colors: panel.colors
            objectName: "btn_preacceptance_clear"
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            text: "清空显示"
            enabled: panel.state.canClearDisplay
            onClicked: panel.state.clearDisplay()
        }
    }
    Ui.ValueTable {
        objectName: "tbv_preacceptance_points"
        colors: panel.colors
        tableModel: panel.state.table
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 180
        widths: [80, 85, 240, 130, 120, 210, 90, 120, 260, 120, 210, 240, 600]
        onRowClicked: function (row, column) {
            panel.state.select(row);
        }
    }
    RowLayout {
        Label {
            Layout.fillWidth: true
            text: panel.state.selection.known ? panel.state.selection.name + " · IOA "
                                                + panel.state.selection.ioa : "请选择基准表中的点"
            elide: Text.ElideRight
            color: panel.colors.ink
        }
        Ui.Combo {
            id: status
            colors: panel.colors
            model: ["通过", "失败", "未测"]
            enabled: panel.state.canConfirm
        }
        Ui.Button {
            colors: panel.colors
            objectName: "btn_preacceptance_confirm"
            text: "保存人工确认"
            enabled: panel.state.canConfirm
            onClicked: panel.state.confirm(["PASS", "FAIL", "UNTESTED"][status.currentIndex], note.text)
        }
    }
    Ui.Field {
        id: note
        colors: panel.colors
        Layout.fillWidth: true
        placeholderText: "填写现场核对说明（通过或失败必填）"
        enabled: panel.state.active && !panel.state.persistenceFailed
    }
    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: panel.state.message
        color: panel.colors.accent
    }
    Ui.PromptDialog {
        id: endRun
        colors: panel.colors
        parent: Overlay.overlay
        anchors.centerIn: parent
        title: "结束本轮预验收"
        modal: true
        tone: "warning"
        iconText: "!"
        message: "结束后保留已接收及人工确认记录，未确认点仍为未测。"
        acceptText: "结束本轮"
        width: Math.min(520, panel.width)
        onAccepted: panel.state.finish()
    }
}
