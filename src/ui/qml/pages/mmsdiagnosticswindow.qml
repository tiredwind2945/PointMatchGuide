import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls/powercomm"
import "controls" as Ui

ApplicationWindow {
    id: window
    objectName: "window_mms_diagnostics"
    required property QtObject network
    required property QtObject colors
    title: "IEC 61850 通信诊断"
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
    onClosing: { accessPanel.closeDialogs(); if (returnFocusItem) Qt.callLater(function() { if (returnFocusItem) returnFocusItem.forceActiveFocus() }) }
    property var returnFocusItem: null
    Shortcut {
        sequence: "Escape"
        context: Qt.WindowShortcut
        enabled: !accessPanel.dialogsOpen && !iedChoice.popup.visible && !legChoice.popup.visible
            && !sessionChoice.popup.visible && !sceneChoice.popup.visible
        onActivated: window.close()
    }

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
        objectName: "frm_mms_diagnostics_surface"
        x: window.shadowMargin
        y: window.shadowMargin
        width: window.width - 2 * window.shadowMargin
        height: window.height - 2 * window.shadowMargin
        radius: window.shadowMargin > 0 ? 12 : 0
        color: Theme.surface
    }
    property string selectedIed: ""
    property string selectedLeg: ""
    property string selectedSession: ""
    property string selectedScene: "auto"
    property string evidenceNotice: ""
    onSelectedIedChanged: evidenceNotice = ""
    onSelectedLegChanged: evidenceNotice = ""
    onSelectedSessionChanged: evidenceNotice = ""
    onSelectedSceneChanged: evidenceNotice = ""
    function reset() {
        selectedIed = ""; selectedLeg = ""; selectedSession = ""; selectedScene = "auto"; evidenceNotice = ""
        accessPanel.reset()
        // Auto-select only on opening. Later observations must not replace a user's selection.
        if (ieds.length !== 1) return
        selectedIed = ieds[0].name
        const legs = (ieds[0].legs || []).filter(leg => leg.enabled)
        if (legs.length !== 1) return
        selectedLeg = legs[0].leg
        const current = diagnosticSessions.filter(s => s.active && s.ied === selectedIed && s.leg === selectedLeg)
        if (current.length === 1) selectedSession = String(current[0].logSession)
    }
    readonly property var ieds: visible ? (network.accessIeds || []) : []
    readonly property var diagnosticSessions: visible ? (network.mmsDiagnosticSessions || []) : []
    readonly property var matchingSessions: diagnosticSessions.filter(s =>
        selectedIed && selectedLeg && s.ied === selectedIed && s.leg === selectedLeg)
    readonly property var selectedDiagnosticSession: matchingSessions.find(s => String(s.logSession) === selectedSession) || null
    onMatchingSessionsChanged: if (selectedSession && !matchingSessions.some(s => String(s.logSession) === selectedSession)) selectedSession = ""
    onIedsChanged: if (selectedIed && !ieds.some(i => i.name === selectedIed)) chooseIed("")
    readonly property var verdict: {
        if (!visible) return ({})
        // These properties notify the binding when current observations change.
        const observations = network.mmsDiagnosticSessions
        const serviceState = network.accessServiceState
        const access = network.accessIeds
        return network.mmsTriage(selectedIed, selectedLeg, selectedSession, selectedScene) || ({})
    }
    function field(name) { const value = verdict[name]; return value === undefined || value === null ? "" : value }
    function chooseIed(value) { selectedIed = value; selectedLeg = ""; selectedSession = "" }
    function chooseLeg(value) { selectedLeg = value; selectedSession = "" }

    SplitView {
        id: sections
        objectName: "sp_mms_diagnostics_sections"
        anchors.fill: parent
        anchors.margins: window.shadowMargin + 6
        anchors.topMargin: window.shadowMargin + (window.customChrome ? 46 : 0) + 6
        orientation: Qt.Vertical
        handle: Rectangle {
            implicitHeight: 8; color: Theme.surface
            Rectangle { anchors.centerIn: parent; width: 48; height: 3; radius: 1; color: SplitHandle.hovered || SplitHandle.pressed ? Theme.accent : Theme.border }
        }
        MmsAccessPanel {
            id: accessPanel
            objectName: "pnl_mms_access"
            network: window.network; colors: window.colors
            logViewActive: window.visible
            SplitView.fillWidth: true; SplitView.preferredHeight: sections.height * 0.48; SplitView.minimumHeight: 250
        }
        Panel {
            objectName: "pnl_mms_triage"
            flat: true; contentPadding: 0
            SplitView.fillWidth: true; SplitView.fillHeight: true; SplitView.minimumHeight: 300
            ColumnLayout {
                anchors.fill: parent; anchors.margins: 12; spacing: 8
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: "问题排查"; color: Theme.primaryText; font.pixelSize: 16; font.bold: true }
                    Item { Layout.fillWidth: true }
                    AppButton {
                        objectName: "btn_mms_related_events"; text: "查看相关事件"; compact: true; subtle: true
                        onClicked: {
                            accessPanel.showEvents()
                            const found = window.field("sceneKey") === "access" && !window.selectedSession && window.selectedIed && window.selectedLeg
                                ? window.network.navigateMmsRejection(window.selectedIed, window.selectedLeg)
                                : window.network.navigateMmsEvidence(window.selectedSession, String(window.field("sceneKey")))
                            window.evidenceNotice = found ? "已定位最近的相关事件；它不一定是本结论的直接证据，服务事件可能属于此前的启动。" : "无法定位相关事件：记录可能尚未刷新、已清空或已淘汰。"
                        }
                    }
                    AppButton { objectName: "btn_mms_copy_conclusion"; text: "复制结论"; compact: true; subtle: true; onClicked: window.network.copyMmsConclusion(window.selectedIed, window.selectedLeg, window.selectedSession, window.selectedScene) }
                }
                RowLayout {
                    Layout.fillWidth: true; spacing: 8
                    Label { text: "IED"; color: Theme.secondaryText }
                    AppComboBox {
                        id: iedChoice
                        objectName: "cmb_mms_ied"; Layout.fillWidth: true
                        model: ["服务总览"].concat(window.ieds.map(i => i.name))
                        currentIndex: Math.max(0, model.indexOf(window.selectedIed))
                        onActivated: window.chooseIed(currentIndex === 0 ? "" : model[currentIndex])
                    }
                    Label { text: "网络"; color: Theme.secondaryText }
                    AppComboBox {
                        id: legChoice
                        objectName: "cmb_mms_leg"; Layout.preferredWidth: 120
                        enabled: window.selectedIed.length > 0
                        model: ["全部网络", "A 网", "B 网"]
                        currentIndex: window.selectedLeg === "A" ? 1 : window.selectedLeg === "B" ? 2 : 0
                        onActivated: window.chooseLeg(currentIndex === 1 ? "A" : currentIndex === 2 ? "B" : "")
                    }
                    Label { text: "会话"; color: Theme.secondaryText }
                    AppComboBox {
                        id: sessionChoice
                        objectName: "cmb_mms_session"; Layout.fillWidth: true; enabled: window.selectedIed.length > 0 && window.selectedLeg.length > 0
                        model: ["未选择会话"].concat(window.matchingSessions.map(s => s.remoteIp + " · 会话 " + s.id
                            + " · 接入 " + (s.connectedAt || "未知") + " · 标识 " + String(s.logSession).slice(0, 8)
                            + (s.active ? " · 当前" : s.disconnectObserved ? " · 已观察断开" : " · 已结束（未观察到具体断开）")))
                        currentIndex: Math.max(0, window.matchingSessions.findIndex(s => String(s.logSession) === window.selectedSession) + 1)
                        onActivated: window.selectedSession = currentIndex === 0 ? "" : String(window.matchingSessions[currentIndex - 1].logSession)
                    }
                    Label { text: "场景"; color: Theme.secondaryText }
                    AppComboBox {
                        id: sceneChoice
                        objectName: "cmb_mms_scene"; Layout.preferredWidth: 210
                        model: window.network.mmsTriageScenes.map(s => s.title)
                        currentIndex: Math.max(0, window.network.mmsTriageScenes.findIndex(s => s.key === window.selectedScene))
                        onActivated: window.selectedScene = window.network.mmsTriageScenes[currentIndex].key
                    }
                }
                Label { objectName: "lbl_mms_evidence_notice"; visible: window.evidenceNotice.length > 0; Layout.fillWidth: true; text: window.evidenceNotice; color: Theme.secondaryText; wrapMode: Text.Wrap }
                Rectangle { Layout.fillWidth: true; height: 1; color: Theme.divider }
                ScrollView {
                    Layout.fillWidth: true; Layout.fillHeight: true; clip: true
                    ColumnLayout {
                        width: parent.width; spacing: 8
                        Label { objectName: "lbl_mms_triage_applicability"; Layout.fillWidth: true; text: (window.selectedScene === "auto" ? "自动判定 · " : "所选场景 · ") + (window.field("applicability") === "holds" ? "成立" : window.field("applicability") === "doesNotHold" ? "不成立" : "证据不足"); color: Theme.secondaryText; wrapMode: Text.Wrap }
                        Label { objectName: "lbl_mms_triage_headline"; Layout.fillWidth: true; text: String(window.field("headline")); color: Theme.primaryText; font.bold: true; font.pixelSize: 15; wrapMode: Text.Wrap }
                        Label { Layout.fillWidth: true; text: String(window.field("reason")); color: Theme.secondaryText; wrapMode: Text.Wrap }
                        Label {
                            visible: !!window.selectedDiagnosticSession; Layout.fillWidth: true; color: Theme.secondaryText; wrapMode: Text.Wrap
                            text: window.selectedDiagnosticSession ? "会话 " + window.selectedDiagnosticSession.id + " · 对端 " + window.selectedDiagnosticSession.remoteIp + " · 接入 " + (window.selectedDiagnosticSession.connectedAt || "未知") + (window.selectedDiagnosticSession.active ? " · 当前会话" : (window.selectedDiagnosticSession.disconnectObserved ? " · 已观察断开 " : " · 不再显示，时间 ") + (window.selectedDiagnosticSession.disconnectedAt || "未知")) : ""
                        }
                        Label { visible: !!window.selectedDiagnosticSession; Layout.fillWidth: true; color: Theme.secondaryText; text: window.selectedDiagnosticSession && !window.selectedDiagnosticSession.active ? "以下 RCB 为会话结束前的最后观察，不能作为当前状态。" : "以下仅列出本会话已观察到的 RCB，并非完整清单。"; wrapMode: Text.Wrap }
                        Repeater {
                            model: window.selectedDiagnosticSession ? window.selectedDiagnosticSession.rcbs : []
                            Label { required property var modelData; Layout.fillWidth: true; color: Theme.secondaryText; text: "RCB " + modelData.reference + " · " + (modelData.enabled ? "已启用" : "已停用"); wrapMode: Text.WrapAnywhere }
                        }
                        Label { Layout.fillWidth: true; text: "检查步骤"; color: Theme.primaryText; font.bold: true }
                        Repeater {
                            model: window.field("steps") || []
                            Label { required property var modelData; Layout.fillWidth: true; text: (modelData.state === "observed" ? "已观察到" : "未知") + " · " + (modelData.text || ""); color: Theme.secondaryText; wrapMode: Text.Wrap }
                        }
                        Label { Layout.fillWidth: true; text: "建议"; color: Theme.primaryText; font.bold: true }
                        Repeater { model: window.field("actions") || []; Label { required property var modelData; Layout.fillWidth: true; text: "• " + modelData; color: Theme.secondaryText; wrapMode: Text.Wrap } }
                        Label { objectName: "lbl_mms_triage_boundary"; Layout.fillWidth: true; text: String(window.field("boundary")); color: Theme.secondaryText; wrapMode: Text.Wrap }
                        Label { Layout.fillWidth: true; text: "仅记录通信事件，不提供完整 MMS 报文；缓存可能淘汰事件。本地 Report 提交不代表对端收到。"; color: Theme.secondaryText; wrapMode: Text.Wrap }
                        Label { Layout.fillWidth: true; text: "所选会话或服务最近事实时间（不代表全部步骤的时间）：" + (window.field("updatedAt") || "未知"); color: Theme.secondaryText; wrapMode: Text.Wrap }
                    }
                }
            }
        }
    }
}
