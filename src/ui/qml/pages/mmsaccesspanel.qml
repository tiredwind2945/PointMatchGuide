import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls" as Ui

Item {
    id: page
    required property QtObject network
    required property QtObject colors
    property bool logViewActive: true
    readonly property bool eventsVisible: sessionTabs.currentIndex === 1
    readonly property bool dialogsOpen: logPanel.dialogsOpen
    signal eventsActivated()
    function showEvents() { sessionTabs.currentIndex = 1 }
    function reset() { sessionTabs.currentIndex = 0; sessions.filter = "全部"; sessionSearch.text = ""; sessions.selectedIed = ""; sessions.selectedSession = ""; sessions.manualSelection = false }
    function closeDialogs() { logPanel.closeDialogs() }
    function diagnosticText(value) { return value === undefined || value === null || String(value).length === 0 ? "—" : String(value) }
    component Action: Ui.Button { colors: page.colors }
    component DiagnosticCaption: Label { color: page.colors.muted; font.pixelSize: 12 }
    Item {
        id: sessions
        objectName: "pnl_network_sessions"
        anchors.fill: parent
        property string selectedIed: ""
        property string selectedSession: ""
        property string filter: "全部"
        property bool manualSelection: false
        readonly property var ieds: visible ? (page.network.accessIeds || []) : []
        readonly property string serviceState: page.network.accessServiceState
        readonly property bool running: serviceState === "running"
        readonly property var filteredIeds: {
            const q = sessionSearch.text.trim().toLowerCase()
            return ieds.filter(ied => {
                const state = iedState(ied)
                if (filter !== "全部" && state !== filter) return false
                const fields = [ied.name]
                for (const leg of ied.legs) {
                    fields.push(leg.ip || "")
                    if (running) for (const session of leg.sessions) fields.push(session.remoteIp || "")
                }
                return fields.some(field => String(field).toLowerCase().includes(q))
            })
        }
        property var iedKeys: []
        onFilteredIedsChanged: {
            const keys = filteredIeds.map(ied => ied.name)
            if (JSON.stringify(keys) !== JSON.stringify(iedKeys)) iedKeys = keys
            searchChanged()
        }
        readonly property var currentIed: filteredIeds.find(ied => ied.name === selectedIed) || (filteredIeds.length === 1 ? filteredIeds[0] : null)
        readonly property var currentSession: running && currentIed
            ? (currentIed.sessions.find(session => String(session.id) === selectedSession) || (currentIed.sessions.length === 1 ? currentIed.sessions[0] : null)) : null
        readonly property int connectedCount: ieds.filter(ied => ied.connected).length
        readonly property int waitingCount: ieds.filter(ied => iedState(ied) === "等待接入").length
        readonly property int sessionCount: ieds.reduce((total, ied) => total + ied.sessions.length, 0)
        function serviceText() {
            switch (serviceState) {
            case "running": return "运行中"
            case "starting": return "启动中"
            case "stopping": return "停止中"
            case "failed": return "启动失败"
            default: return "未启动"
            }
        }
        function iedState(ied) {
            if (!running) return serviceText()
            if (ied.connected) return "已接入"
            return ied.legs.some(leg => leg.enabled) ? "等待接入" : "无有效绑定"
        }
        function legState(leg) {
            if (!leg.configured) return "未启用"
            if (!leg.enabled) return "无服务 IP"
            if (!running) return serviceText()
            return leg.sessions.length ? "已接入" : "等待接入"
        }
        function selectIed(ied) {
            manualSelection = true
            selectedIed = ied.name
            selectedSession = ied.sessions.length === 1 ? String(ied.sessions[0].id) : ""
        }
        function searchChanged() {
            const q = sessionSearch.text.trim().toLowerCase()
            if (!q || !running || manualSelection) return
            for (const ied of filteredIeds) {
                for (const session of ied.sessions) {
                    if (String(session.remoteIp || "").toLowerCase().includes(q)) {
                        selectedIed = ied.name
                        selectedSession = String(session.id)
                        return
                    }
                }
            }
        }
        onRunningChanged: if (!running) filter = "全部"
        ColumnLayout {
            anchors.fill: parent
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 16; Layout.rightMargin: 14; Layout.topMargin: 8
                spacing: 12
                TabBar {
                    id: sessionTabs
                    onCurrentIndexChanged: if (currentIndex === 1) page.eventsActivated()
                    objectName: "tab_network_sessions"
                    Layout.fillWidth: true
                    Layout.maximumWidth: 228
                    implicitWidth: 228; implicitHeight: 40
                    padding: 3; spacing: 2
                    background: Rectangle {
                        radius: 8
                        color: page.colors.themeColor("#153463", "#f4f7fc", "#18212c")
                    }
                    Repeater {
                        model: ["接入详情", "通信事件"]
                        TabButton {
                            id: sessionTab
                            required property int index
                            required property string modelData
                            objectName: index === 0 ? "btn_network_sessions_details_tab" : "btn_network_sessions_events_tab"
                            text: modelData
                            width: (sessionTabs.availableWidth - sessionTabs.spacing) / 2
                            height: sessionTabs.availableHeight
                            hoverEnabled: true
                            background: Rectangle {
                                radius: 6
                                color: sessionTab.checked ? page.colors.surface
                                    : sessionTab.hovered ? page.colors.themeColor("#1b4175", "#eaf1fc", "#243143") : "transparent"
                                border.color: sessionTab.visualFocus ? page.colors.accent
                                    : sessionTab.checked ? page.colors.themeColor("#2f6498", "#d5e4ff", "#3b5575") : "transparent"
                            }
                            contentItem: Text {
                                text: sessionTab.text
                                color: sessionTab.checked ? page.colors.accent : page.colors.muted
                                horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                                font.pixelSize: 13; font.bold: sessionTab.checked
                                elide: Text.ElideRight; textFormat: Text.PlainText
                            }
                        }
                    }
                }
                Label {
                    objectName: "lbl_network_sessions_summary"
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    visible: sessionTabs.currentIndex === 0
                    horizontalAlignment: Text.AlignRight; elide: Text.ElideRight
                    text: "模拟服务 " + sessions.serviceText() + "    模拟 IED " + sessions.ieds.length
                        + (sessions.running ? "    已接入 " + sessions.connectedCount + "    等待接入 " + sessions.waitingCount + "    会话 " + sessions.sessionCount : "")
                    color: page.colors.muted; font.pixelSize: 12
                }
            }
            StackLayout {
                Layout.fillWidth: true; Layout.fillHeight: true
                currentIndex: sessionTabs.currentIndex
                ColumnLayout {
                    spacing: 0
                    RowLayout {
                        Layout.fillWidth: true; Layout.fillHeight: true
                        spacing: 0
                        ColumnLayout {
                            Layout.preferredWidth: Math.max(220, sessions.width * 0.3)
                            Layout.fillHeight: true
                            Layout.leftMargin: 14; Layout.rightMargin: 14; Layout.topMargin: 12; Layout.bottomMargin: 12
                            spacing: 8
                            Label { text: "模拟 IED"; color: page.colors.ink; font.pixelSize: 13; font.bold: true }
                            Ui.Field {
                                id: sessionSearch
                                objectName: "le_network_sessions_search"
                                colors: page.colors
                                Layout.fillWidth: true
                                placeholderText: "搜索 IED 或 IP"
                                Accessible.name: "搜索 IED 或 IP"
                                onTextChanged: { sessions.manualSelection = false; sessions.searchChanged() }
                            }
                            RowLayout {
                                spacing: 3
                                Repeater {
                                    model: ["全部", "已接入", "等待接入"]
                                    Action {
                                        required property string modelData
                                        objectName: "btn_network_sessions_filter_" + (modelData === "全部" ? "all" : modelData === "已接入" ? "connected" : "waiting")
                                        text: modelData; flat: sessions.filter !== modelData
                                        enabled: sessions.running || modelData === "全部"
                                        font.pixelSize: 12; implicitHeight: 30
                                        onClicked: sessions.filter = modelData
                                        Accessible.checkable: true
                                        Accessible.checked: sessions.filter === modelData
                                    }
                                }
                            }
                            ListView {
                                id: sessionIedList
                                objectName: "lsv_network_sessions_ieds"
                                Layout.fillWidth: true; Layout.fillHeight: true
                                clip: true; spacing: 3
                                model: sessions.iedKeys
                                ScrollBar.vertical: Ui.ScrollBar { colors: page.colors }
                                delegate: Action {
                                    id: iedEntry
                                    required property string modelData
                                    required property int index
                                    readonly property var ied: sessions.ieds.find(item => item.name === modelData) || ({name: modelData, legs: [], sessions: [], connected: false})
                                    objectName: "btn_network_sessions_ied_" + index
                                    width: sessionIedList.width; height: 54
                                    flat: !sessions.currentIed || sessions.currentIed.name !== modelData
                                    Accessible.name: modelData + "，" + sessions.iedState(ied)
                                    onClicked: sessions.selectIed(ied)
                                    contentItem: ColumnLayout {
                                        spacing: 3
                                        RowLayout {
                                            Layout.fillWidth: true
                                            Label { Layout.fillWidth: true; text: iedEntry.ied.name; elide: Text.ElideRight; color: page.colors.ink; font.pixelSize: 12; font.bold: true }
                                            Label { text: sessions.iedState(iedEntry.ied); color: iedEntry.ied.connected && sessions.running ? page.colors.accent : page.colors.muted; font.pixelSize: 12 }
                                        }
                                        Label { text: sessions.running ? iedEntry.ied.sessions.length + " 个当前会话" : "服务" + sessions.serviceText(); color: page.colors.muted; font.pixelSize: 12 }
                                    }
                                }
                                Label {
                                    objectName: "lbl_network_sessions_empty"
                                    visible: sessionIedList.count === 0
                                    anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right
                                    text: sessions.ieds.length ? "没有匹配的 IED" : "暂无模拟 IED"
                                    color: page.colors.muted; font.pixelSize: 12; wrapMode: Text.Wrap
                                }
                            }
                        }
                        Rectangle { Layout.fillHeight: true; Layout.preferredWidth: 1; color: page.colors.edge }
                        ScrollView {
                            id: sessionDetailScroll
                            Layout.fillWidth: true; Layout.fillHeight: true
                            Layout.margins: 14
                            contentWidth: availableWidth; clip: true
                            ScrollBar.vertical: Ui.ScrollBar { colors: page.colors }
                            ColumnLayout {
                                width: sessionDetailScroll.availableWidth; spacing: 10
                                Label { text: "会话详情"; color: page.colors.ink; font.pixelSize: 13; font.bold: true }
                                Label { visible: !sessions.currentIed; text: sessions.filteredIeds.length > 1 ? "请选择 IED 查看会话详情" : "暂无会话详情"; color: page.colors.muted; font.pixelSize: 12 }
                                RowLayout {
                                    Layout.fillWidth: true; spacing: 10
                                    visible: !!sessions.currentIed
                                    Repeater {
                                        model: ["A", "B"]
                                        Rectangle {
                                            id: legCard
                                            required property string modelData
                                            readonly property var leg: sessions.currentIed ? (sessions.currentIed.legs.find(item => item.leg === modelData) || ({leg: modelData, configured: false, enabled: false, ip: "", sessions: []})) : ({leg: modelData, configured: false, enabled: false, ip: "", sessions: []})
                                            property var sessionKeys: []
                                            function syncSessions() {
                                                const keys = sessions.running && leg.sessions ? leg.sessions.map(item => String(item.id)) : []
                                                if (JSON.stringify(keys) !== JSON.stringify(sessionKeys)) sessionKeys = keys
                                            }
                                            onLegChanged: syncSessions()
                                            Connections { target: sessions; function onRunningChanged() { legCard.syncSessions() } }
                                            Component.onCompleted: syncSessions()
                                            objectName: "grp_network_sessions_network_" + modelData.toLowerCase()
                                            Layout.fillWidth: true; Layout.alignment: Qt.AlignTop
                                            implicitHeight: legContent.implicitHeight + 20
                                            color: page.colors.themeColor("#0d2b63", "#f7f9fc", "#151c23")
                                            border.color: page.colors.edge; radius: 5
                                            ColumnLayout {
                                                id: legContent
                                                anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 10
                                                spacing: 5
                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    Label { text: legCard.leg.leg + " 网"; color: page.colors.ink; font.pixelSize: 12; font.bold: true }
                                                    Label { text: sessions.legState(legCard.leg); color: legCard.leg.sessions.length && sessions.running ? page.colors.accent : page.colors.muted; font.pixelSize: 12 }
                                                }
                                                Label { Layout.fillWidth: true; text: page.diagnosticText(legCard.leg.ip); color: page.colors.muted; font.pixelSize: 12; elide: Text.ElideRight; Accessible.name: "IED 服务 IP " + text }
                                                Label {
                                                    visible: !sessions.running || legCard.leg.sessions.length === 0
                                                    Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; font.pixelSize: 12
                                                    text: !legCard.leg.configured ? "此网未启用" : !legCard.leg.enabled ? "未配置服务地址" : sessions.running ? "当前没有接收方会话" : "服务" + sessions.serviceText() + "，无当前会话"
                                                }
                                                Repeater {
                                                    model: legCard.sessionKeys
                                                    Action {
                                                        id: sessionEntry
                                                        required property string modelData
                                                        readonly property var session: legCard.leg.sessions ? (legCard.leg.sessions.find(item => String(item.id) === modelData) || ({})) : ({})
                                                        objectName: "btn_network_sessions_session_" + modelData
                                                        Layout.fillWidth: true; implicitHeight: 55
                                                        flat: !sessions.currentSession || String(sessions.currentSession.id) !== modelData
                                                        Accessible.name: "接收方 " + session.remoteIp + "，会话 " + modelData
                                                        onClicked: { sessions.manualSelection = true; sessions.selectedSession = modelData }
                                                        contentItem: ColumnLayout {
                                                            spacing: 3
                                                            Label { Layout.fillWidth: true; text: "接收方 " + sessionEntry.session.remoteIp; color: page.colors.ink; font.pixelSize: 12; font.bold: true; elide: Text.ElideRight }
                                                            Label { Layout.fillWidth: true; text: "会话 #" + sessionEntry.session.id + " · 接入点 " + sessionEntry.session.accessPoint; color: page.colors.muted; font.pixelSize: 12; elide: Text.ElideRight }
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                                Label {
                                    visible: !!sessions.currentIed && !sessions.currentSession
                                    Layout.fillWidth: true; wrapMode: Text.Wrap
                                    text: sessions.running ? (sessions.currentIed && sessions.currentIed.sessions.length > 1 ? "请选择具体会话查看 RCB 状态。" : "当前没有接收方会话，暂无 RCB 状态。") : "服务" + sessions.serviceText() + "，暂无会话与 RCB 状态。"
                                    color: page.colors.muted; font.pixelSize: 12
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 8
                                    visible: !!sessions.currentSession
                                    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: page.colors.edge }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        ColumnLayout {
                                            Layout.fillWidth: true; spacing: 4
                                            DiagnosticCaption {
                                                text: "本会话已提交"
                                                HoverHandler { id: submittedHover }
                                                Accessible.description: "Report 已提交给本地协议栈，不代表接收方实收或处理。"
                                                ToolTip.visible: submittedHover.hovered
                                                ToolTip.text: Accessible.description
                                            }
                                            Label { objectName: "lbl_network_sessions_report_count"; text: sessions.currentSession ? sessions.currentSession.submitted + " 次" : "—"; color: page.colors.ink; font.pixelSize: 12 }
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true; spacing: 4
                                            DiagnosticCaption { text: "最近提交" }
                                            Label { objectName: "lbl_network_sessions_report_last"; text: sessions.currentSession && sessions.currentSession.lastAt ? sessions.currentSession.lastAt : "暂无"; color: page.colors.ink; font.pixelSize: 12 }
                                        }
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { Layout.fillWidth: true; text: "RCB 报告使能"; color: page.colors.ink; font.pixelSize: 12; font.bold: true }
                                        Label { text: sessions.currentSession && sessions.currentSession.rcbs.length ? "已观察到启用 " + sessions.currentSession.enabledRcbCount + " 个" : "暂无状态"; color: page.colors.muted; font.pixelSize: 12 }
                                    }
                                    RowLayout {
                                        visible: !!sessions.currentSession && sessions.currentSession.rcbs.length > 0
                                        Layout.fillWidth: true
                                        DiagnosticCaption { Layout.fillWidth: true; text: "RCB 引用" }
                                        DiagnosticCaption { Layout.preferredWidth: 100; text: "RptEna" }
                                    }
                                    Repeater {
                                        objectName: "grp_network_sessions_rcbs"
                                        model: sessions.currentSession ? sessions.currentSession.rcbs : []
                                        RowLayout {
                                            required property var modelData
                                            required property int index
                                            Layout.fillWidth: true
                                            Label { objectName: "lbl_network_sessions_rcb_reference_" + index; Layout.fillWidth: true; text: modelData.reference; wrapMode: Text.WrapAnywhere; color: page.colors.ink; font.pixelSize: 12 }
                                            Label { objectName: "lbl_network_sessions_rcb_state_" + index; Layout.preferredWidth: 100; text: modelData.enabled ? "已启用 · 1" : "已停用 · 0"; color: page.colors.ink; font.pixelSize: 12 }
                                        }
                                    }
                                    Label { objectName: "lbl_network_sessions_rcb_empty"; visible: !!sessions.currentSession && sessions.currentSession.rcbs.length === 0; text: "暂无已观察到的 RCB 状态"; color: page.colors.muted; font.pixelSize: 12 }
                                    Label { Layout.fillWidth: true; text: "仅显示当前会话观察到的 RCB；断开后不保留。"; wrapMode: Text.Wrap; color: page.colors.muted; font.pixelSize: 12 }
                                }
                            }
                        }
                    }
                }
                ColumnLayout {
                    spacing: 8
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.leftMargin: 14; Layout.rightMargin: 14
                        implicitHeight: mmsLogHint.implicitHeight + 20
                        radius: 6
                        color: page.colors.themeColor("#153463", "#edf4ff", "#1c2b3f")
                        Label {
                            id: mmsLogHint
                            objectName: "lbl_network_61850_events_hint"
                            anchors.left: parent.left; anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter; anchors.margins: 10
                            text: "仅记录通信事件，不提供完整 MMS 报文。Report 已提交仅表示进入本地协议栈发送路径，不代表对端已收到。"
                            color: page.colors.ink; font.pixelSize: 12; wrapMode: Text.Wrap
                        }
                    }
                    CommunicationLogPanel {
                        id: logPanel
                        objectName: "pnl_network_61850_events"
                        Layout.fillWidth: true; Layout.fillHeight: true
                        flat: true; radius: 0; eventsOnly: true
                        logController: page.network.mmsLogs
                        active: page.visible && page.logViewActive && page.eventsVisible
                    }
                }
            }
        }
    }
}
