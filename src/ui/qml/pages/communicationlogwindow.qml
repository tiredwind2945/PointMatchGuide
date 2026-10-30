import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls/powercomm"
import "controls" as Ui

ApplicationWindow {
    id: window
    objectName: "window_communication_logs"
    required property QtObject state
    required property QtObject network
    required property QtObject colors
    title: "通信日志"
    width: 1360; height: 940
    minimumWidth: 1000; minimumHeight: 700
    visible: false
    modality: Qt.NonModal
    readonly property bool customChrome: Qt.platform.os === "windows" || Qt.platform.os === "linux"
    readonly property int shadowMargin: customChrome && visibility !== Window.Maximized
                                         && visibility !== Window.FullScreen ? 16 : 0
    flags: Qt.Window | (customChrome ? Qt.FramelessWindowHint | Qt.WindowSystemMenuHint
                                     | Qt.WindowMinimizeButtonHint | Qt.WindowMaximizeButtonHint
                                     | Qt.WindowCloseButtonHint : 0)
    color: customChrome ? "transparent" : Theme.surface
    palette.text: Theme.primaryText
    palette.windowText: Theme.primaryText
    palette.base: Theme.surface
    palette.buttonText: Theme.primaryText
    palette.highlight: Theme.accent
    Binding { target: Theme; property: "mode"; value: window.colors.standard ? "standard" : window.colors.dark ? "dark" : "light" }
    Binding { target: Theme; property: "hostColors"; value: window.colors }
    onClosing: logPanel.closeDialogs()

    QtObject {
        id: chromeColors
        readonly property bool dark: Theme.darkPalette
        readonly property color surface: Theme.surface
        readonly property color ink: Theme.primaryText
        readonly property color edge: Theme.divider
        function themeColor(standardColor, lightColor, darkColor) {
            return window.colors.themeColor(standardColor, lightColor, darkColor)
        }
    }
    Ui.WindowChrome {
        window: window
        colors: chromeColors
        visible: window.customChrome
        parent: window.Overlay.overlay
        z: 1000000
        x: window.shadowMargin
        y: window.shadowMargin
        width: window.width - 2 * window.shadowMargin
        height: window.height - 2 * window.shadowMargin
        cornerRadius: 0
        titleBarRadius: 12
        resizeInset: window.shadowMargin
    }
    Rectangle {
        parent: window.Overlay.overlay
        x: window.shadowMargin
        y: window.shadowMargin
        width: parent.width - 2 * window.shadowMargin
        height: parent.height - 2 * window.shadowMargin
        z: 1000001
        visible: window.customChrome && window.shadowMargin > 0
        color: "transparent"
        radius: 12
        border.color: Theme.border
    }

    Repeater {
        model: window.shadowMargin > 0 ? 8 : 0
        Rectangle {
            required property int index
            readonly property real spread: (index + 1) * 2
            x: window.shadowMargin - spread
            y: window.shadowMargin - spread
            width: window.width - 2 * (window.shadowMargin - spread)
            height: window.height - 2 * (window.shadowMargin - spread)
            radius: 12 + spread
            color: "#0a000000"
        }
    }
    Rectangle {
        objectName: "frm_communication_surface"
        x: window.shadowMargin
        y: window.shadowMargin
        width: window.width - 2 * window.shadowMargin
        height: window.height - 2 * window.shadowMargin
        radius: window.shadowMargin > 0 ? 12 : 0
        color: Theme.surface
    }
    SplitView {
        id: sections
        objectName: "sp_communication_sections"
        anchors.fill: parent
        anchors.margins: window.shadowMargin + 6
        anchors.topMargin: window.shadowMargin + (window.customChrome ? 46 : 0) + 6
        orientation: Qt.Vertical
        handle: Rectangle {
            implicitHeight: 8
            color: Theme.surface
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 1; color: Theme.divider }
            Rectangle {
                anchors.centerIn: parent
                width: 48; height: 3; radius: 1
                color: SplitHandle.hovered || SplitHandle.pressed ? Theme.accent : Theme.border
            }
        }
        CommunicationLogPanel {
            id: logPanel
            objectName: "pnl_communication_logs"
            flat: true
            radius: 0
            SplitView.fillWidth: true
            SplitView.preferredHeight: sections.height * 0.42
            SplitView.minimumHeight: 250
            logController: window.state.log
            active: window.visible
            connectionSummary: window.network.channels.map((c, i) => c.enabled
                ? "通道 " + (i + 1) + " · " + c.ip + " · " + c.status : "").filter(s => s.length).join("\n")
            connectionSummaryDetail: "当前实时 104 状态；日志筛选与排查通道不会改变实际控制目标。"
        }
        Panel {
            objectName: "pnl_communication_triage"
            flat: true
            SplitView.fillWidth: true
            SplitView.fillHeight: true
            SplitView.minimumHeight: 300
            contentPadding: 0
            ColumnLayout {
                anchors.fill: parent
                spacing: 0
                RowLayout {
                    Layout.fillWidth: true
                    Layout.margins: 14
                    Label { text: "问题排查"; color: Theme.primaryText; font.pixelSize: 16; font.bold: true }
                    Item { Layout.fillWidth: true }
                    Label { text: "排查通道"; color: Theme.secondaryText; font.pixelSize: Theme.fontSmall }
                    AppComboBox {
                        objectName: "cmb_triage_channel"
                        Layout.preferredWidth: 250
                        model: window.network.channels.map((c, i) => "通道 " + (i + 1) + " · " + (c.ip || "未配置"))
                        currentIndex: window.state.channel
                        onActivated: { window.state.channel = currentIndex; triage.manualKey = "" }
                    }
                    AppButton {
                        objectName: "btn_triage_copy_conclusion"
                        text: "复制结论"; compact: true; subtle: true
                        onClicked: window.state.copyConclusion(triage.manualKey)
                    }
                }
                Rectangle { Layout.fillWidth: true; height: 1; color: Theme.divider }
                CommunicationTriageView {
                    id: triage
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    controller: window.state
                }
            }
        }
    }
}
