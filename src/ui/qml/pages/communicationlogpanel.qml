// Shared communication log panel; the owning page supplies the controller and scope.
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "controls/powercomm"

Panel {
    id: root
    required property QtObject logController
    // 同一日志控制器可能被多个页面展示。只有当前可交互的面板可以
    // 自动滚动、确认新增计数或响应控制器发出的定位请求。
    property bool active: true
    // Some protocols expose events without a reliable packet capture.
    property bool eventsOnly: false
    property int currentTab: 0
    property bool autoScroll: true
    property bool detailsExpanded: false
    property Item eventDetailHost: null
    property bool searchExpanded: false
    property bool eventFollowSuspended: false
    property bool frameFollowSuspended: false
    property bool hexWrapEnabled: true
    property bool expansionEnabled: false
    // 日志面板占满页面：只改变布局，不隐藏日志本身，也不改变通信与筛选状态。
    property bool expanded: false
    // 「问题排查」入口只在提供排查结论的协议页面上出现；浮层由页面持有。
    property bool triageEnabled: false
    property bool triageOpen: false
    signal triageRequested()
    // 协议页面提供实时摘要；公共日志面板不推断协议状态，也不随历史筛选改写摘要。
    property string connectionSummary: ""
    property string connectionSummaryDetail: ""
    property string emptyFrameHint: ""
    readonly property bool channelScopeAvailable: logController.channelOptions.length > 1
        || logController.channelFilter.length > 0
    readonly property bool sessionScopeAvailable: logController.sessionOptions.length > 1
        || logController.sessionFilter.length > 0
    readonly property bool groupScopeAvailable: logController.sessionGroupOptions.length > 0
        || logController.sessionGroupFilter.length > 0
    readonly property bool serviceContextAvailable: eventsOnly && (logController.channelFilter !== ""
        || logController.sessionFilter !== "" || logController.eventConnectionChangesOnly)
    readonly property bool searchesDiffer: !eventsOnly && logController.eventSearchText !== logController.frameSearchText
    readonly property bool frameFiltersActive: logController.frameSearchText !== ""
        || logController.frameDirectionFilter !== ""
        || logController.frameLayerFilter !== ""
        || logController.frameFunctionFilter !== ""
    readonly property bool compact: height < 520
    // Keep the compact toolbar at the combined window's minimum width, including its slimmer margins.
    readonly property bool sideBySide: width >= 1024
    readonly property bool narrowSearch: width < 900 && searchExpanded
    readonly property bool inlineDetails: !compact && detailsExpanded
    readonly property bool showSourcePerRow:
        (logController.channelOptions.length > 1 && logController.channelFilter === "")
        || (logController.sessionOptions.length > 1 && logController.sessionFilter === "")
    readonly property int baseRowHeight: compact ? 30 : 37
    readonly property int rowHeight: baseRowHeight + (showSourcePerRow ? 16 : 0)
    readonly property int gutter: compact ? 12 : 22
    readonly property int tableGutter: compact ? 12 : 32
    readonly property int bodySize: compact ? Theme.fontSmall : Theme.fontBody
    readonly property int toolbarControlHeight: compact ? 28 : 34
    readonly property int timeWidth: compact ? 100 : 132
    readonly property int directionWidth: compact ? 44 : 103
    readonly property int categoryWidth: compact ? 68 : 113
    readonly property int functionWidth: compact ? 90 : 184
    readonly property color ink: Theme.primaryText
    readonly property color ruleColor: Theme.divider
    property int exportTab: 0
    property var preparedExportNameFilters: []
    signal exportRequested(string recordKind)
    // Keep controls and separators visually distinct from the rounded panel outline.
    contentPadding: 8
    radius: Theme.radius
    clip: true
    function selectEvent(row, modifiers) {
        currentTab = 0;
        logController.selectEventRow(row, selectionMode(modifiers));
        // Only enter linked-frame mode when the adapter supplied an explicit association.
        // Otherwise selecting an event must not hide otherwise useful protocol frames.
        if (logController.frameViewScope === "all" || logController.frameViewScope === "related")
            logController.followSelectedEvent = logController.selectedEventHasRelatedFrames;
        detailsExpanded = true;
        eventFollowSuspended = true;
        revealEventDetails();
    }
    function revealEventDetails() {
        Qt.callLater(function() {
            if (root.active && root.eventDetailHost && root.detailsExpanded) {
                eventList.forceLayout();
                eventList.positionViewAtIndex(root.eventDetailHost.index, ListView.Beginning);
            }
        });
    }
    function selectionMode(modifiers) { return modifiers & Qt.ShiftModifier ? 2 : modifiers & Qt.ControlModifier ? 1 : 0; }
    function showDetails(tab) {
        currentTab = tab;
        if (tab === 0 || !compact) detailsExpanded = true;
        else detailDialog.open();
        if (tab === 0) { eventFollowSuspended = true; revealEventDetails(); }
    }
    function beginExport(tab) {
        if (!logController.prepareExport(tab === 0 ? "events" : "frames")) return;
        exportRequested(tab === 0 ? "events" : "frames");
        retryPreparedExport();
    }
    function retryPreparedExport() {
        if (!logController.preparedExportAvailable || logController.exporting) return;
        exportTab = logController.preparedExportKind === "events" ? 0 : 1;
        const filters = exportDialog.textFilters.slice();
        if (exportTab === 1) {
            if (logController.preparedExportPcapExportAvailable) filters.push(qsTr("PCAP 文件 (*.pcap)"));
            if (logController.preparedExportCaptureExportAvailable) filters.push(qsTr("PCAPNG 文件 (*.pcapng)"));
        }
        preparedExportNameFilters = filters;
        applyExportDirectory(exportDialog);
        exportDialog.open();
    }
    function beginSnapshot() {
        if (logController.captureSnapshot()) snapshotDialog.open();
    }
    // 导出对话框从上次实际保存位置开始；未设置时沿用系统默认目录。
    function applyExportDirectory(dialog) {
        const directory = root.logController.exportDirectory;
        if (directory.toString().length > 0) dialog.currentFolder = directory;
    }
    function openLogSettings() {
        logSettingsDialog.open();
    }
    function scrollToLatest() {
        if (!active) return;
        const events = eventList.visible;
        const frames = frameList.visible;
        if (events) {
            eventList.forceLayout();
            eventList.positionViewAtEnd();
            eventFollowSuspended = false;
        }
        if (frames) {
            frameList.forceLayout();
            frameList.positionViewAtEnd();
            frameFollowSuspended = false;
        }
        logController.acknowledgePendingCounts(events && logController.pendingEventCount === 0,
                                              frames && logController.pendingFrameCount === 0);
    }
    function resumeLiveFollow() {
        autoScroll = true;
        eventFollowSuspended = false;
        frameFollowSuspended = false;
        scrollToLatest();
    }
    function followStatusText() {
        if (logController.offline) return qsTr("离线日志");
        if (logController.paused) return qsTr("显示已暂停");
        if (!autoScroll) return qsTr("跟随已关闭");
        if (eventFollowSuspended || frameFollowSuspended) return qsTr("查看历史");
        return qsTr("实时跟随");
    }
    function statusDetailText() {
        const parts = [];
        if (logController.recordingFailed)
            parts.push(qsTr("录制失败：%1").arg(logController.recordingError));
        if (logController.errorMessage && logController.errorMessage !== logController.recordingError)
            parts.push(logController.errorMessage);
        const pending = logController.pendingEventCount + logController.pendingFrameCount;
        const unread = logController.newEventCount + logController.newFrameCount;
        if (logController.paused && pending > 0)
            parts.push(qsTr("待刷新 %1").arg(pending));
        else if ((!autoScroll || eventFollowSuspended || frameFollowSuspended) && unread > 0)
            parts.push(qsTr("未查看 %1").arg(unread));
        if (logController.queueOmittedCount > 0)
            parts.push(qsTr("队列丢弃 %1").arg(logController.queueOmittedCount));
        if (logController.cacheEvictedCount > 0)
            parts.push(qsTr("缓存淘汰 %1").arg(logController.cacheEvictedCount));
        if (parts.length === 0 && logController.statusMessage)
            parts.push(logController.statusMessage);
        if (parts.length === 0)
            parts.push(eventsOnly ? qsTr("通信事件 · 不代表对端实收") : qsTr("协议日志 · 不代表网络交付"));
        return parts.join(" · ");
    }
    function followLatestIfActive() {
        Qt.callLater(followVisibleLists);
    }
    function followVisibleLists() {
        if (!active || !autoScroll || logController.paused) return;
        // 延迟布局期间视图可能被隐藏、暂停或继续入队，只确认当前实际跟随且已追平的列表。
        const events = eventList.visible && !eventFollowSuspended;
        const frames = frameList.visible && !frameFollowSuspended;
        if (events) {
            eventList.forceLayout();
            eventList.positionViewAtEnd();
        }
        if (frames) {
            frameList.forceLayout();
            frameList.positionViewAtEnd();
        }
        logController.acknowledgePendingCounts(events && logController.pendingEventCount === 0,
                                              frames && logController.pendingFrameCount === 0);
    }
    function resetFilters() { searchDelay.stop(); logController.resetFilters(); }
    function locateLatestAnomaly() {
        searchDelay.stop();
        if (logController.selectLatestAnomaly()) showDetails(0);
    }
    function frameEmptyMessage() {
        if (logController.frameViewScope === "session")
            return logController.selectedEventEvidence.sessionAvailable
                ? qsTr("当前筛选下暂无同会话报文") : qsTr("会话身份未记录，无法查看上下文");
        if (logController.followSelectedEvent)
            return logController.selectedEventSummary
                ? logController.selectedEventHasRelatedFrames ? qsTr("当前筛选下暂无关联报文") : qsTr("此事件未提供关联信息，可切换全部报文")
                : qsTr("选择左侧事件，或切换全部报文");
        if (logController.pendingFrameCount > 0)
            return qsTr("还有 %1 条报文待刷新；暂停显示不会停止采集").arg(logController.pendingFrameCount);
        if (logController.frameTotalCount > 0 || frameFiltersActive)
            return qsTr("当前筛选下没有匹配报文，请检查筛选条件");
        return emptyFrameHint || qsTr("当前缓存没有协议报文，请查看通信事件确认连接或采集状态");
    }
    function frameFilterDescription() {
        const filters = [];
        if (logController.frameSearchText)
            filters.push(qsTr("搜索：%1").arg(logController.frameSearchText));
        if (logController.frameDirectionFilter)
            filters.push(qsTr("方向：%1").arg(directionText(logController.frameDirectionFilter.toLowerCase())));
        if (logController.frameLayerFilter)
            filters.push(qsTr("层级：%1").arg(logController.frameLayerLabels[logController.frameLayerFilter] || logController.frameLayerFilter));
        if (logController.frameFunctionFilter)
            filters.push(qsTr("功能：%1").arg(logController.frameFunctionLabels[logController.frameFunctionFilter] || logController.frameFunctionFilter));
        return filters.join(" · ");
    }
    function severityText(value) { return ({"info": qsTr("信息"), "warning": qsTr("警告"), "error": qsTr("错误"), "debug": qsTr("调试")})[value] || value; }
    function directionText(value) { return value === "tx" ? qsTr("发送") : value === "rx" ? qsTr("接收") : value; }
    function scopeDescription() {
        // 协议与角色由所属页面表达，单一来源时通道也是页面隐含事实；这里只提示真正收窄了
        // 记录范围的生效条件，避免与下方“通信对象”选择器重复同一状态。
        // 连接组标签自带“组/尝试”说明，直接使用；会话给出编号而不是冗长标签，
        // 否则 104 客户端的“组 N · 尝试 N · 会话 N · 端点”会在标题里重复“会话”字样。
        const parts = [];
        if (logController.channelFilter)
            parts.push(eventsOnly ? logController.channelFilter : qsTr("通道 %1").arg(logController.channelFilter));
        if (logController.sessionGroupFilter)
            parts.push(logController.sessionGroupLabels[logController.sessionGroupFilter]
                       || logController.sessionGroupFilter);
        if (logController.sessionFilter)
            parts.push(qsTr("会话 %1").arg(logController.sessionFilter));
        return parts.join(" · ");
    }
    function sourceDescription(channelId, sessionId, remoteEndpoint) {
        const channel = logController.channelOptions.length > 1
            ? (eventsOnly ? qsTr("%1 · ") : qsTr("通道 %1 · ")).arg(channelId || qsTr("未记录")) : "";
        return channel + qsTr("对端 %1 · 会话 %2")
            .arg(remoteEndpoint || qsTr("未记录")).arg(sessionId || qsTr("未记录"));
    }
    function intervalText() {
        var micros = root.logController.selectedFrameIntervalUs;
        return micros < 0 ? "—" : qsTr("%1 ms").arg((micros / 1000).toFixed(2));
    }
    EventDetails {
        id: eventDetailsPanel
        objectName: "grp_communicationlog_eventevidence"
        parent: root.eventDetailHost || root
        visible: root.eventDetailHost !== null && root.detailsExpanded
        x: root.tableGutter
        y: root.rowHeight + 10
        width: Math.max(0, parent.width - root.tableGutter * 2)
        height: Math.min(preferredContentHeight, Math.max(80, eventList.height - root.rowHeight - 20))
    }

    component Cell: Label {
        Layout.minimumWidth: 0
        elide: Text.ElideRight
        color: root.ink
        font.pixelSize: root.bodySize
    }
    component Rule: Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: root.ruleColor }
    component Action: Button {
        id: actionControl
        property bool outlined: false
        property bool accent: false
        // 次级强调：常显浅色底 + 强调文字，用于需要在一排文字里立住的功能入口。
        property bool filled: false
        // 纯图标按钮没有可见文字，必须靠它给出可读名称与悬浮说明。
        property string hint: ""
        implicitHeight: root.toolbarControlHeight
        leftPadding: 10; rightPadding: 10
        font.pixelSize: root.bodySize
        Accessible.name: hint.length > 0 ? hint : text
        ToolTip.visible: hovered && hint.length > 0
        ToolTip.text: hint
        contentItem: Text {
            text: actionControl.text
            color: actionControl.accent ? Theme.accent
                 : actionControl.filled ? Theme.accentDark : root.ink
            opacity: actionControl.enabled ? 1 : 0.4
            font: actionControl.font
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
        }
        background: Rectangle {
            radius: Theme.radiusSmall
            // 描边按钮沿用浅底高亮；填充按钮常态即有底色，靠略深的同色底给悬停反馈。
            color: !actionControl.filled
                   ? (actionControl.down || actionControl.hovered ? Theme.accentSoft : "transparent")
                   : actionControl.down ? Qt.darker(Theme.accentSoft, 1.12)
                     : actionControl.hovered ? Qt.darker(Theme.accentSoft, 1.06)
                     : Theme.accentSoft
            border.width: actionControl.outlined ? 1 : 0
            border.color: actionControl.accent ? Theme.accent : root.ruleColor
        }
    }
    component LimitSpinBox: SpinBox {
        id: limitControl
        contentItem: TextInput {
            text: limitControl.displayText
            clip: width < implicitWidth
            padding: 6
            font: limitControl.font
            color: limitControl.palette.text
            selectionColor: limitControl.palette.highlight
            selectedTextColor: limitControl.palette.highlightedText
            horizontalAlignment: Qt.AlignHCenter
            verticalAlignment: Qt.AlignVCenter
            readOnly: !limitControl.editable
            validator: limitControl.validator
            inputMethodHints: limitControl.inputMethodHints
        }
    }
    component FilterBox: AppComboBox {
        id: filterControl
        property string caption
        property var choices: []
        property var labels: ({})
        property string filterValue: ""
        property bool severityLabels: false
        signal chosen(string value)
        implicitHeight: root.toolbarControlHeight
        implicitWidth: 150
        model: [caption].concat(choices.map(value => severityLabels ? root.severityText(value) : (labels[value] || value)))
        currentIndex: Math.max(0, choices.indexOf(filterValue) + 1)
        onActivated: chosen(currentIndex === 0 ? "" : choices[currentIndex - 1])
        font.pixelSize: root.bodySize
        Accessible.name: caption
        background: Rectangle {
            implicitHeight: Theme.controlHeight
            radius: Theme.radiusSmall
            color: filterControl.enabled ? Theme.surfaceMuted : Theme.surface
            border.width: filterControl.hovered || filterControl.popup.visible ? 1 : 0
            border.color: Theme.accent
        }
    }
    component MenuRule: MenuSeparator {
        implicitHeight: 7
        leftPadding: 5
        rightPadding: 5
        topPadding: 3
        bottomPadding: 3
        contentItem: Rectangle { implicitHeight: 1; color: Theme.divider }
        background: Item {}
    }
    component Toggle: AppCheckBox {
        implicitHeight: root.toolbarControlHeight
        font.pixelSize: root.bodySize
    }
    component EmptyHint: Label {
        anchors.centerIn: parent
        width: Math.max(0, parent.width - 32)
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        color: Theme.secondaryText
        font.pixelSize: root.bodySize
    }
    component DetailRows: ScrollView {
        id: detailRows
        property var rows: []
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: detailRows.availableWidth
            spacing: 4
            Repeater {
                model: detailRows.rows
                RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    spacing: 12
                    Cell { text: modelData[0]; Layout.preferredWidth: 150; Layout.alignment: Qt.AlignTop; wrapMode: Text.Wrap; elide: Text.ElideNone }
                    TextEdit {
                        Layout.fillWidth: true
                        text: modelData[1] || "—"
                        readOnly: true; selectByMouse: true
                        wrapMode: TextEdit.Wrap
                        font.pixelSize: root.bodySize
                        color: root.ink
                    }
                }
            }
        }
    }
    component EventDetails: ColumnLayout {
        id: eventDetails
        readonly property var record: root.logController.selectedEventData
        readonly property var evidence: root.logController.selectedEventEvidence
        readonly property var contextFields: {
            const fields = (evidence.contextFields || []).slice();
            if (!root.eventsOnly) return fields;
            const metadata = record.metadata || {};
            const identityFields = [["ied", qsTr("IED"), metadata.ied], ["networkLeg", qsTr("网络"), metadata.networkLeg],
                                    ["accessPoint", qsTr("AP"), metadata.accessPoint], ["associationId", qsTr("会话编号"), metadata.associationId]];
            for (const [key, label, value] of identityFields) {
                if (value !== undefined && value !== null && String(value).length > 0
                        && !(key === "associationId" && String(value) === "0"))
                    fields.push({key: key, label: label, value: String(value)});
            }
            return fields;
        }
        readonly property real preferredContentHeight: evidenceContent.implicitHeight + (actionRow.visible ? actionRow.implicitHeight + spacing : 0)
        spacing: 6
        ScrollView {
            id: evidenceScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            clip: true
            contentWidth: availableWidth
            ColumnLayout {
                id: evidenceContent
                width: evidenceScroll.availableWidth
                spacing: 7
                Label {
                    Layout.fillWidth: true
                    text: eventDetails.record.summary || qsTr("事件详情")
                    wrapMode: Text.Wrap
                    color: root.ink
                    font.pixelSize: root.bodySize
                }
                Label {
                    objectName: "lbl_communicationlog_eventtime"
                    Layout.fillWidth: true
                    visible: root.eventsOnly
                    text: qsTr("时间：%1 · 时间来源：%2").arg(eventDetails.record.fullTimestamp || qsTr("未记录"))
                        .arg(eventDetails.record.timestampSource || qsTr("未记录"))
                    wrapMode: Text.WrapAnywhere
                    color: Theme.secondaryText
                    font.pixelSize: Theme.fontSmall
                }
                Label {
                    Layout.fillWidth: true
                    text: root.eventsOnly ? qsTr("会话：%1").arg(eventDetails.record.session || qsTr("未记录"))
                        : qsTr("请求 / 关联号：%1    会话：%2").arg(eventDetails.record.correlationId || qsTr("未记录")).arg(eventDetails.record.session || qsTr("未记录"))
                    wrapMode: Text.WrapAnywhere
                    color: Theme.secondaryText
                    font.pixelSize: Theme.fontSmall
                }
                GridLayout {
                    Layout.fillWidth: true
                    columns: !root.eventsOnly && eventDetails.width >= 560 ? 2 : 1
                    columnSpacing: 20
                    rowSpacing: 10
                    Repeater {
                        model: root.eventsOnly ? [eventDetails.contextFields] : [eventDetails.contextFields, eventDetails.evidence.diagnosticFields || []]
                        ColumnLayout {
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            Layout.minimumWidth: 0
                            Layout.alignment: Qt.AlignTop
                            spacing: 6
                            Label {
                                text: index === 0 ? qsTr("事件上下文") : qsTr("通信证据")
                                color: Theme.secondaryText
                                font.pixelSize: Theme.fontSmall
                            }
                            Rectangle { Layout.fillWidth: true; height: 1; color: root.ruleColor }
                            Repeater {
                                model: modelData
                                RowLayout {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    spacing: 10
                                    Label {
                                        objectName: modelData.key ? "lbl_communicationlog_event_context_" + modelData.key : ""
                                        text: modelData.label
                                        Layout.preferredWidth: 62
                                        Layout.alignment: Qt.AlignTop
                                        color: Theme.secondaryText
                                        font.pixelSize: Theme.fontSmall
                                    }
                                    TextEdit {
                                        objectName: modelData.key ? "txb_communicationlog_event_context_" + modelData.key : ""
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        text: modelData.value
                                        readOnly: true
                                        selectByMouse: true
                                        wrapMode: TextEdit.WrapAnywhere
                                        color: root.ink
                                        font.pixelSize: Theme.fontSmall
                                    }
                                }
                            }
                        }
                    }
                }
                Label {
                    Layout.fillWidth: true
                    visible: !root.eventsOnly
                    text: qsTr("协议 TX 记录不等于链路已发送；关联 RX 不等于业务应答成功。")
                    wrapMode: Text.Wrap
                    color: Theme.secondaryText
                    font.pixelSize: Theme.fontSmall
                }
                TextEdit {
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: eventDetails.record.detail && eventDetails.record.detail !== eventDetails.record.summary
                        ? eventDetails.record.detail : ""
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    color: root.ink
                    font.pixelSize: root.bodySize
                }
                Label {
                    Layout.fillWidth: true
                    visible: eventDetails.evidence.retentionLimited === true || eventDetails.evidence.pending > 0
                    text: (eventDetails.evidence.retentionLimited ? qsTr("部分日志已省略或裁剪") : "")
                        + (eventDetails.evidence.pending > 0 ? qsTr("  待刷新 %1 条").arg(eventDetails.evidence.pending) : "")
                    wrapMode: Text.Wrap
                    color: Theme.warningText
                    font.pixelSize: Theme.fontSmall
                }
            }
        }
        RowLayout {
            id: actionRow
            Layout.fillWidth: true
            visible: !!eventDetails.record.sequence
            spacing: 8
            Action { objectName: "btn_communicationlog_copyeventdetails"; text: qsTr("复制完整详情"); implicitHeight: 24; onClicked: root.logController.copySelectedEventDetails() }
            Action { objectName: "btn_communicationlog_showrelated"; text: qsTr("查看关联报文"); visible: !root.eventsOnly && root.logController.selectedEventHasRelatedFrames && eventDetails.evidence.sessionAvailable === true; enabled: visible; accent: true; outlined: root.logController.frameViewScope === "related"; implicitHeight: 24; onClicked: { searchDelay.stop(); root.logController.showRelatedFrames(); } }
            Action { objectName: "btn_communicationlog_showsession"; text: qsTr("同会话上下文"); visible: !root.eventsOnly && eventDetails.evidence.sessionAvailable === true; enabled: visible; accent: true; outlined: root.logController.frameViewScope === "session"; implicitHeight: 24; onClicked: { searchDelay.stop(); root.logController.showSessionFrames(); } }
            Item { Layout.fillWidth: true }
        }
    }
    component FrameDetails: ColumnLayout {
        id: frameDetails
        readonly property var record: root.logController.selectedFrameData
        property int selectedTab: 0
        spacing: 0
        TabBar {
            Layout.fillWidth: true
            implicitHeight: 40
            currentIndex: frameDetails.selectedTab
            background: Rectangle { color: Theme.surface; Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: root.ruleColor } }
            Repeater {
                model: [qsTr("摘要"), qsTr("原始报文"), qsTr("上下文")]
                TabButton {
                    required property int index
                    required property string modelData
                    width: index === 0 ? 84 : 112
                    height: 40
                    text: modelData
                    onClicked: frameDetails.selectedTab = index
                    contentItem: Text { text: modelData; color: frameDetails.selectedTab === index ? Theme.accent : Theme.secondaryText; font.pixelSize: 15; verticalAlignment: Text.AlignVCenter; horizontalAlignment: Text.AlignHCenter }
                    background: Rectangle { color: "transparent"; Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 2; color: Theme.accent; visible: frameDetails.selectedTab === index } }
                }
            }
        }
        StackLayout {
            Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 0
            Layout.topMargin: 12; Layout.leftMargin: root.gutter; Layout.rightMargin: root.gutter
            currentIndex: frameDetails.selectedTab
            DetailRows {
                rows: root.logController.selectedFrameSummary ? [
                    [qsTr("方向："), root.directionText(frameDetails.record.direction)],
                    [qsTr("对端地址："), frameDetails.record.remoteEndpoint],
                    [qsTr("本端地址："), frameDetails.record.localEndpoint],
                    [qsTr("功能："), frameDetails.record.function],
                    [qsTr("说明："), frameDetails.record.summary],
                    [qsTr("时间："), frameDetails.record.timestamp],
                    [qsTr("时间来源："), frameDetails.record.timestampSource],
                    [qsTr("与上一条可见报文间隔："), root.intervalText()],
                    [qsTr("间隔计时来源："), root.logController.selectedFrameIntervalSource],
                    [qsTr("原始长度："), qsTr("%1 字节").arg(frameDetails.record.byteCount)],
                    [qsTr("解析状态："), root.logController.selectedFrameParseState === "parsed" ? qsTr("已解析") : root.logController.selectedFrameParseState === "error" ? qsTr("解析失败") : qsTr("尚无解析结果")]
                ] : [[qsTr("报文详情："), qsTr("请选择一条报文")]]
            }
            ColumnLayout {
                spacing: 4
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Cell {
                        visible: !root.logController.selectedFrameFullDataAvailable
                        text: qsTr("仅显示已捕获的 %1 字节，原始报文 %2 字节")
                                  .arg(root.logController.selectedFrameCapturedBytes)
                                  .arg(root.logController.selectedFrameByteCount)
                        color: Theme.warningText
                        Layout.fillWidth: true
                    }
                    Item { Layout.fillWidth: true; visible: root.logController.selectedFrameFullDataAvailable }
                    Toggle {
                        objectName: "chk_communicationlog_hexwrap"
                        text: qsTr("自动换行")
                        checked: true
                        onToggled: root.hexWrapEnabled = checked
                        implicitHeight: root.compact ? 24 : 28
                    }
                }
                ScrollView {
                    Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 0
                    clip: true
                    TextArea { readOnly: true; selectByMouse: true; wrapMode: root.hexWrapEnabled ? TextEdit.WrapAnywhere : TextEdit.NoWrap; font.family: "Consolas"; font.pixelSize: root.bodySize; color: root.ink; text: root.logController.selectedFrameHex; placeholderText: qsTr("原始报文不可用"); background: Rectangle { color: Theme.surface } }
                }
            }
            ColumnLayout {
                ScrollView {
                    Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 0
                    TextArea {
                        readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap; font.pixelSize: root.bodySize; color: root.ink
                        text: root.logController.selectedFrameContext + (root.logController.selectedFrameParseError ? "\n" + root.logController.selectedFrameParseError : "")
                              + (root.logController.selectedFrameAscii ? "\nASCII  " + root.logController.selectedFrameAscii : "")
                        background: Rectangle { color: Theme.surface }
                    }
                }
                ListView {
                    objectName: "lsv_communicationlog_fields"
                    Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 0
                    clip: true
                    model: root.logController.fieldModel
                    ScrollBar.vertical: AppScrollBar {}
                    delegate: RowLayout {
                        required property string name
                        required property string value
                        required property string description
                        required property int depth
                        required property bool valid
                        width: ListView.view.width; height: 28
                        Cell { text: name; Layout.leftMargin: depth * 12; Layout.preferredWidth: 140; color: valid ? root.ink : Theme.danger }
                        Cell { text: value; Layout.preferredWidth: 100 }
                        Cell { text: description; Layout.fillWidth: true }
                    }
                }
            }
        }
    }

    Timer {
        id: searchDelay
        interval: 200
        onTriggered: root.commitSearch()
    }
    function commitSearch() {
        const searchText = globalSearch.text;
        root.logController.eventSearchText = searchText;
        if (!root.eventsOnly) root.logController.frameSearchText = searchText;
    }
    Connections {
        target: root.logController
        enabled: root.active
        function onCountsChanged() {
            // 已经跟随到最新记录：确认新增计数。向上滚动或暂停显示时保留计数用于提示“有 N 条新消息”。
            root.followLatestIfActive();
        }
        function onPausedChanged() { root.followLatestIfActive(); }
        function onPreparedExportChanged() {
            if (!root.logController.preparedExportAvailable) root.preparedExportNameFilters = [];
        }
        function onViewRequested(tabIndex) { if (!root.sideBySide) root.currentTab = tabIndex; }
        function onFrameRowRequested(visibleRow) {
            root.frameFollowSuspended = true;
            frameList.currentIndex = visibleRow;
            Qt.callLater(function() {
                if (root.active && visibleRow >= 0 && visibleRow < frameList.count)
                    frameList.positionViewAtIndex(visibleRow, ListView.Center);
            });
        }
        function onEventRowRequested(visibleRow) {
            root.eventFollowSuspended = true;
            eventList.currentIndex = visibleRow;
            Qt.callLater(function() {
                if (root.active && visibleRow >= 0 && visibleRow < eventList.count)
                    eventList.positionViewAtIndex(visibleRow, ListView.Center);
            });
        }
    }
    readonly property bool dialogsOpen: exportDialog.visible || snapshotDialog.visible || snapshotFileDialog.visible
        || connectionStatusDialog.visible || logSettingsDialog.visible || exportDirectoryDialog.visible
        || detailDialog.visible || eventFilters.visible || frameFiltersDialog.visible || exportMenu.visible || moreMenu.visible
    function closeDialogs() {
        exportDialog.close(); snapshotDialog.close(); snapshotFileDialog.close();
        connectionStatusDialog.close(); logSettingsDialog.close(); exportDirectoryDialog.close();
        detailDialog.close(); eventFilters.close(); frameFiltersDialog.close();
        exportMenu.close(); moreMenu.close();
    }
    onActiveChanged: {
        if (!active) {
            // Preserve a typed search when control moves to another panel, without
            // allowing this panel's delayed write to overwrite that panel later.
            if (searchDelay.running) {
                searchDelay.stop();
                commitSearch();
            }
            closeDialogs();
        }
        if (active)
            followLatestIfActive();
    }
    onCurrentTabChanged: followLatestIfActive()
    onSideBySideChanged: followLatestIfActive()
    FileDialog {
        id: exportDialog
        objectName: "dlg_communicationlog_export"
        fileMode: FileDialog.SaveFile
        // 明确导出范围：当前筛选结果，而不是整个缓冲区或持久化日志。
        title: root.exportTab === 0 ? qsTr("导出当前筛选结果：通信事件") : qsTr("导出当前筛选结果：协议报文")
        readonly property var textFilters: [qsTr("文本文件 (*.txt)"), qsTr("JSON 文件 (*.json)")]
        // 抓包格式只在当前可见报文都带完整原始帧和有效链路类型时提供，避免给出必然失败的入口。
        readonly property var captureFilters: {
            var filters = [];
            if (root.logController.framePcapExportAvailable)
                filters.push(qsTr("PCAP 文件 (*.pcap)"));
            if (root.logController.frameCaptureExportAvailable)
                filters.push(qsTr("PCAPNG 文件 (*.pcapng)"));
            return filters;
        }
        nameFilters: root.preparedExportNameFilters.length > 0 ? root.preparedExportNameFilters
            : root.exportTab === 0 ? textFilters : textFilters.concat(captureFilters)
        onAccepted: {
            var filter = selectedNameFilter.name.toLowerCase();
            var format = filter.indexOf("pcapng") >= 0 ? "pcapng" : filter.indexOf("pcap") >= 0 ? "pcap" : filter.indexOf("json") >= 0 ? "json" : "txt";
            root.logController.exportPrepared(selectedFile, format);
        }
        onRejected: { root.logController.discardPreparedExport(); root.preparedExportNameFilters = []; }
    }
    AppDialog {
        id: snapshotDialog
        objectName: "dlg_communicationlog_snapshot"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(520, parent ? parent.width - 32 : 520)
        title: qsTr("保存现场快照")
        modal: true
        standardButtons: Dialog.Save | Dialog.Cancel
        onAccepted: {
            root.applyExportDirectory(snapshotFileDialog);
            snapshotFileDialog.open();
        }
        onRejected: root.logController.discardSnapshot()
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                objectName: "lbl_communicationlog_snapshot"
                Layout.fillWidth: true
                text: root.logController.snapshotSummary
                wrapMode: Text.Wrap
                color: root.ink
                font.pixelSize: root.bodySize
            }
            Label {
                objectName: "lbl_communicationlog_snapshotlimit"
                visible: root.eventsOnly
                Layout.fillWidth: true
                text: qsTr("此页面仅采集通信事件，快照不包含完整 MMS 报文。")
                wrapMode: Text.Wrap
                color: Theme.secondaryText
                font.pixelSize: Theme.fontSmall
            }
        }
    }
    FileDialog {
        id: snapshotFileDialog
        objectName: "dlg_communicationlog_snapshotsave"
        fileMode: FileDialog.SaveFile
        title: root.eventsOnly ? qsTr("保存现场快照：全部缓存与待刷新事件")
                               : qsTr("保存现场快照：全部缓存与待刷新事件、报文")
        nameFilters: [qsTr("JSON 文件 (*.json)")]
        defaultSuffix: "json"
        onAccepted: root.logController.exportSnapshot(selectedFile)
        onRejected: root.logController.discardSnapshot()
    }
    AppDialog {
        id: connectionStatusDialog
        objectName: "dlg_communicationlog_connectionstatus"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(600, parent ? parent.width - 32 : 600)
        title: qsTr("当前连接状态")
        modal: true
        standardButtons: Dialog.Close
        contentItem: ScrollView {
            id: connectionStatusScroll
            implicitHeight: Math.min(240, connectionStatusText.implicitHeight)
            contentWidth: availableWidth
            clip: true
            TextArea {
                id: connectionStatusText
                objectName: "txb_communicationlog_connectionstatus"
                width: connectionStatusScroll.availableWidth
                text: root.connectionSummary + (root.connectionSummaryDetail ? "\n\n" + root.connectionSummaryDetail : "")
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                padding: 0
                color: root.ink
                font.pixelSize: root.bodySize
                background: null
            }
        }
    }
    AppDialog {
        id: logSettingsDialog
        objectName: "dlg_communicationlog_logsettings"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(460, parent ? parent.width - 32 : 460)
        title: qsTr("日志设置")
        modal: true
        standardButtons: Dialog.Save | Dialog.Cancel
        onOpened: {
            eventLimitBox.value = root.logController.retainedEventLimit;
            frameLimitBox.value = root.logController.retainedFrameLimit;
        }
        onAccepted: {
            root.logController.retainedEventLimit = eventLimitBox.value;
            root.logController.retainedFrameLimit = frameLimitBox.value;
        }
        contentItem: ColumnLayout {
            spacing: 10
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 12
                rowSpacing: 8
                Label {
                    text: qsTr("事件保留条数")
                    color: root.ink
                    font.pixelSize: root.bodySize
                }
                LimitSpinBox {
                    id: eventLimitBox
                    objectName: "spb_communicationlog_eventlimit"
                    from: 200
                    to: 20000
                    stepSize: 100
                    editable: true
                    Layout.fillWidth: true
                    Accessible.name: qsTr("事件保留条数")
                }
                Label {
                    text: qsTr("报文保留条数")
                    color: root.ink
                    font.pixelSize: root.bodySize
                }
                LimitSpinBox {
                    id: frameLimitBox
                    objectName: "spb_communicationlog_framelimit"
                    from: 200
                    to: 20000
                    stepSize: 100
                    editable: true
                    Layout.fillWidth: true
                    Accessible.name: qsTr("报文保留条数")
                }
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("降低保留条数会立即裁剪已缓存的记录；只影响界面缓存，不改变已导出的日志。")
                wrapMode: Text.WordWrap
                color: Theme.secondaryText
                font.pixelSize: Theme.fontSmall
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                color: Theme.divider
            }
            Label {
                text: qsTr("导出默认目录")
                color: Theme.secondaryText
                font.pixelSize: Theme.fontSmall
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Label {
                    objectName: "lbl_communicationlog_exportdir"
                    Layout.fillWidth: true
                    text: root.logController.exportDirectoryText.length > 0
                          ? root.logController.exportDirectoryText
                          : qsTr("未设置（使用系统默认目录）")
                    elide: Text.ElideMiddle
                    color: root.ink
                    font.pixelSize: root.bodySize
                }
                AppButton {
                    objectName: "btn_communicationlog_choosedir"
                    text: qsTr("选择…")
                    iconName: "folder"
                    onClicked: exportDirectoryDialog.open()
                }
                AppButton {
                    objectName: "btn_communicationlog_cleardir"
                    text: qsTr("清除")
                    iconName: "close"
                    enabled: root.logController.exportDirectory.toString().length > 0
                    onClicked: root.logController.setExportDirectory("")
                }
            }
        }
    }
    FolderDialog {
        id: exportDirectoryDialog
        objectName: "dlg_communicationlog_exportdir"
        title: qsTr("选择导出默认目录")
        onAccepted: root.logController.setExportDirectory(selectedFolder)
    }
    AppDialog {
        id: detailDialog
        objectName: "dlg_communicationlog_details"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(900, parent ? parent.width - 32 : 900)
        height: Math.min(540, parent ? parent.height - 32 : 540)
        modal: true
        title: root.currentTab === 0 ? qsTr("事件详情") : qsTr("报文详情")
        standardButtons: Dialog.Close
        contentItem: StackLayout {
            currentIndex: root.currentTab
            EventDetails {}
            FrameDetails {}
        }
    }
    AppMenu {
        id: exportMenu
        AppMenuItem { text: qsTr("导出事件…"); iconName: "download"; enabled: root.logController.eventCount > 0 && !root.logController.exporting; onTriggered: root.beginExport(0) }
        AppMenuItem { text: qsTr("导出报文…"); visible: !root.eventsOnly; iconName: "download"; enabled: root.logController.frameCount > 0 && !root.logController.exporting; onTriggered: root.beginExport(1) }
        AppMenuItem { objectName: "btn_communicationlog_retryexport"; text: qsTr("重试上次导出…"); iconName: "refresh"; enabled: root.logController.preparedExportAvailable && !root.logController.exporting; onTriggered: root.retryPreparedExport() }
        MenuRule {}
        AppMenuItem {
            objectName: "btn_communicationlog_eventsnapshot"
            visible: root.eventsOnly
            text: qsTr("保存现场快照…")
            iconName: "save"
            enabled: !root.logController.exporting && (root.logController.eventTotalCount + root.logController.pendingEventCount > 0)
            onTriggered: root.beginSnapshot()
        }
        AppMenuItem { objectName: "btn_communicationlog_resavesnapshot"; text: qsTr("再次保存现场快照…"); iconName: "save"; enabled: root.logController.snapshotAvailable && !root.logController.exporting; onTriggered: snapshotDialog.open() }
    }
    AppMenu {
        id: moreMenu
        AppMenuItem {
            objectName: "btn_communicationlog_connectionstatus"
            text: qsTr("当前连接状态…")
            iconName: "link"
            visible: root.connectionSummary.length > 0
            onTriggered: connectionStatusDialog.open()
        }
        MenuRule {}
        AppMenuItem { text: qsTr("重置所有筛选"); iconName: "refresh"; onTriggered: root.resetFilters() }
        AppMenuItem { text: qsTr("定位关联事件"); visible: !root.eventsOnly; iconName: "link"; enabled: root.logController.selectedFrameCorrelationId.length > 0; onTriggered: root.logController.showRelatedEvents() }
        AppMenuItem { text: qsTr("收起详情"); iconName: "chevron"; visible: root.inlineDetails; onTriggered: root.detailsExpanded = false }
        MenuRule { visible: !root.eventsOnly }
        AppMenuItem { objectName: "btn_communicationlog_logsettings"; text: qsTr("日志设置…"); iconName: "settings"; visible: !root.eventsOnly && !root.logController.offline; onTriggered: root.openLogSettings() }
        MenuRule {}
        AppMenuItem { text: qsTr("清空全部事件"); iconName: "trash"; destructive: true; visible: !root.logController.offline; onTriggered: root.logController.clearEvents() }
        AppMenuItem { text: qsTr("清空全部报文"); iconName: "trash"; destructive: true; visible: !root.eventsOnly && !root.logController.offline; onTriggered: root.logController.clearFrames() }
    }
    Popup {
        id: eventFilters
        objectName: "dlg_communicationlog_eventfilters"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 320; padding: 18; modal: true
        contentItem: ColumnLayout {
            Cell { text: qsTr("事件筛选"); font.bold: true }
            FilterBox { objectName: "cmb_communicationlog_severity"; Layout.fillWidth: true; caption: qsTr("全部级别"); severityLabels: true; choices: root.logController.eventSeverityOptions; filterValue: root.logController.eventSeverityFilter; onChosen: value => root.logController.eventSeverityFilter = value }
            FilterBox { objectName: "cmb_communicationlog_category"; Layout.fillWidth: true; caption: qsTr("全部分类"); choices: root.logController.eventCategoryOptions; labels: root.logController.eventCategoryLabels; filterValue: root.logController.eventCategoryFilter; onChosen: value => root.logController.eventCategoryFilter = value }
            Action { text: qsTr("完成"); Layout.alignment: Qt.AlignRight; onClicked: eventFilters.close() }
        }
    }
    Popup {
        id: frameFiltersDialog
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 320; padding: 18; modal: true
        contentItem: ColumnLayout {
            Cell { text: qsTr("报文筛选"); font.bold: true }
            FilterBox { objectName: "cmb_communicationlog_direction"; Layout.fillWidth: true; caption: qsTr("全部方向"); choices: ["TX", "RX"]; labels: ({"TX": qsTr("发送"), "RX": qsTr("接收")}); filterValue: root.logController.frameDirectionFilter; onChosen: value => root.logController.frameDirectionFilter = value }
            FilterBox { Layout.fillWidth: true; caption: qsTr("全部层级"); choices: root.logController.frameLayerOptions; labels: root.logController.frameLayerLabels; filterValue: root.logController.frameLayerFilter; onChosen: value => root.logController.frameLayerFilter = value }
            FilterBox { Layout.fillWidth: true; caption: qsTr("全部功能"); choices: root.logController.frameFunctionOptions; labels: root.logController.frameFunctionLabels; filterValue: root.logController.frameFunctionFilter; onChosen: value => root.logController.frameFunctionFilter = value }
            Action { text: qsTr("完成"); Layout.alignment: Qt.AlignRight; onClicked: frameFiltersDialog.close() }
        }
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: root.compact ? 32 : 46
            color: Theme.surface
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: root.gutter; anchors.rightMargin: root.gutter
                spacing: root.compact ? 8 : 12
                // 标题与展开按钮算同一组：间距收紧，避免图标漂在标题右远处。
                RowLayout {
                    spacing: 4
                    Cell { text: root.eventsOnly ? qsTr("通信事件") : qsTr("通信日志"); font.pixelSize: root.compact ? Theme.fontSection : 16; font.weight: Font.Bold }
                    // 只负责版面：占满页面 / 恢复原高度，不牵动日志内容与筛选。
                    Action {
                        objectName: "btn_communicationlog_maximize"
                        visible: root.expansionEnabled
                        implicitWidth: 24
                        // 纯图标按钮：内边距会压掉内容区，图标将按剩余宽度等比缩小；
                        // 这里不给内边距，箭头按 16px 正常绘制。
                        leftPadding: 0; rightPadding: 0
                        hint: root.expanded ? qsTr("恢复面板大小") : qsTr("全屏日志")
                        onClicked: root.expanded = !root.expanded
                        contentItem: ModernIcon {
                            // 收起时箭头向上（面板将向上占满），展开时向下（还原高度）。
                            name: root.expanded ? "chevron-down" : "chevron-up"
                            iconSize: 16
                            iconColor: root.expanded ? Theme.accent : root.ink
                        }
                    }
                }
                FilterBox {
                    id: sessionFilterBox
                    objectName: "cmb_communicationlog_session"
                    caption: qsTr("全部会话"); choices: root.logController.sessionOptions; labels: root.logController.sessionLabels
                    filterValue: root.logController.sessionFilter
                    visible: root.sessionScopeAvailable && !root.narrowSearch
                    Layout.preferredWidth: root.compact ? 176 : 214
                    Layout.minimumWidth: 120
                    onChosen: value => root.logController.sessionFilter = value
                }
                Cell {
                    objectName: "lbl_communicationlog_scope"
                    visible: text !== "" && !root.narrowSearch
                    // Four-channel sessions use UUIDs; keep the original toolbar usable at minimum width.
                    Layout.maximumWidth: root.width * (root.sideBySide ? 0.24 : 0.12)
                    text: root.scopeDescription()
                    color: Theme.secondaryText
                    font.pixelSize: Theme.fontSmall
                    Accessible.name: text
                    HoverHandler { id: scopeHover }
                    ToolTip.visible: scopeHover.hovered
                    ToolTip.text: text
                }
                Item { Layout.fillWidth: true }
                // 排查结论在浮层里给出，日志保持可见可筛，便于边看边核对。
                Action {
                    id: triageAction
                    objectName: "btn_communicationlog_triage"
                    visible: root.triageEnabled
                    filled: true
                    accent: root.triageOpen
                    outlined: root.triageOpen
                    text: qsTr("问题排查")
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("查看排查结论，日志保持可用")
                    onClicked: root.triageRequested()
                    contentItem: RowLayout {
                        spacing: 6
                        ModernIcon {
                            name: "alert"
                            iconSize: 15
                            iconColor: root.triageOpen ? Theme.accent : Theme.accentDark
                        }
                        Text {
                            text: triageAction.text
                            color: root.triageOpen ? Theme.accent : Theme.accentDark
                            font: triageAction.font
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
                Rectangle {
                    visible: root.triageEnabled
                    width: 1; height: root.compact ? 18 : 22
                    color: root.ruleColor
                }
                Action {
                    id: searchToggle
                    objectName: "btn_communicationlog_search"
                    implicitWidth: 30
                    visible: !root.searchExpanded
                    outlined: hovered
                    Accessible.name: qsTr("搜索")
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("显示搜索框")
                    onClicked: {
                        root.searchExpanded = !root.searchExpanded;
                        if (root.searchExpanded) Qt.callLater(() => globalSearch.forceActiveFocus());
                    }
                    contentItem: ModernIcon { name: "search"; iconSize: 18; iconColor: root.searchExpanded ? Theme.accent : root.ink }
                }
                AppTextField {
                    id: globalSearch
                    objectName: "le_communicationlog_search"
                    visible: root.searchExpanded
                    Layout.preferredWidth: root.sideBySide ? 320 : 200
                    Layout.minimumWidth: root.sideBySide ? 320 : 120
                    Layout.maximumWidth: root.sideBySide ? 320 : 200
                    implicitHeight: root.toolbarControlHeight
                    leftPadding: 36
                    font.pixelSize: root.bodySize
                    color: root.ink; placeholderTextColor: Theme.mutedText
                    selectByMouse: true
                    text: root.searchesDiffer ? "" : root.logController.eventSearchText
                    placeholderText: root.eventsOnly ? qsTr("搜索通信事件") : root.searchesDiffer ? qsTr("两侧搜索不同，输入可同时替换") : qsTr("同时搜索事件和报文")
                    onTextEdited: searchDelay.restart()
                    ModernIcon { name: "search"; iconColor: Theme.secondaryText; iconSize: 18; anchors.left: parent.left; anchors.leftMargin: 10; anchors.verticalCenter: parent.verticalCenter }
                    background: Rectangle {
                        color: globalSearch.hovered ? Theme.surface : Theme.surfaceMuted
                        radius: Theme.radiusSmall
                        border.width: globalSearch.hovered ? 1 : 0
                        border.color: Theme.accent
                    }
                }
                AppToolButton {
                    id: searchCollapse
                    objectName: "btn_communicationlog_search_close"
                    visible: root.searchExpanded
                    implicitWidth: 28
                    implicitHeight: 28
                    Accessible.name: qsTr("隐藏搜索框")
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("隐藏搜索框")
                    onClicked: root.searchExpanded = false
                    contentItem: ModernIcon { name: "close"; iconSize: 13; iconColor: searchCollapse.hovered ? Theme.accentDark : Theme.mutedText }
                    background: Rectangle {
                        radius: width / 2
                        color: searchCollapse.hovered ? Theme.accentSoft : "transparent"
                    }
                }
                Rectangle { width: 1; height: root.compact ? 18 : 22; color: root.ruleColor }
                Toggle {
                    objectName: "btn_communicationlog_pause"
                    text: qsTr("暂停显示"); checked: root.logController.paused
                    onClicked: root.logController.paused = !root.logController.paused
                    ToolTip.visible: hovered; ToolTip.text: qsTr("暂停显示不会停止协议采集")
                }
                Toggle { objectName: "chk_communicationlog_autoscroll"; text: qsTr("自动跟随"); checked: root.autoScroll; onClicked: { if (root.autoScroll) root.autoScroll = false; else root.resumeLiveFollow(); } }
                Action {
                    id: exportAction
                    objectName: "btn_communicationlog_export"
                    outlined: false
                    text: qsTr("导出…")
                    implicitWidth: root.compact ? 72 : 92
                    rightPadding: 26
                    onClicked: exportMenu.popup(exportAction, 0, exportAction.height)
                    ModernIcon { name: "chevron"; rotation: 90; iconSize: 12; iconColor: root.ink; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter }
                }
                Action {
                    objectName: "btn_communicationlog_snapshot"
                    visible: !root.eventsOnly
                    text: root.sideBySide ? qsTr("现场快照…") : ""
                    implicitWidth: root.sideBySide ? 104 : 32
                    Accessible.name: qsTr("保存现场快照")
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("冻结当前缓存与待刷新记录，通信继续")
                    enabled: !root.logController.exporting
                        && (root.logController.eventTotalCount + root.logController.frameTotalCount
                            + root.logController.pendingEventCount + root.logController.pendingFrameCount > 0)
                    onClicked: root.beginSnapshot()
                    ModernIcon { anchors.centerIn: parent; name: "save"; iconSize: 18; iconColor: root.ink; visible: !root.sideBySide }
                }
                Rectangle { width: 1; height: 22; color: root.ruleColor }
                Action {
                    id: moreAction
                    objectName: "btn_communicationlog_more"
                    implicitWidth: 30
                    Accessible.name: qsTr("更多操作")
                    onClicked: moreMenu.popup(moreAction, 0, moreAction.height)
                    contentItem: ModernIcon { name: "more"; iconSize: 20; iconColor: root.ink; rotation: 90 }
                }
            }
        }
        Rectangle {
            id: scopeFilterRow
            objectName: "pnl_communicationlog_scopefilters"
            Layout.fillWidth: true
            Layout.minimumHeight: 0
            Layout.preferredHeight: visible ? (root.compact ? 32 : 42) : 0
            color: Theme.surface
            visible: root.channelScopeAvailable || root.groupScopeAvailable || (root.narrowSearch && root.sessionScopeAvailable)
                || root.serviceContextAvailable
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: root.gutter; anchors.rightMargin: root.gutter; spacing: root.compact ? 8 : 12
                Cell { visible: !root.compact; text: qsTr("通信对象"); font.weight: Font.Medium }
                FilterBox {
                    objectName: "cmb_communicationlog_session_compact"
                    visible: root.narrowSearch && root.sessionScopeAvailable
                    caption: qsTr("全部会话"); choices: root.logController.sessionOptions; labels: root.logController.sessionLabels
                    filterValue: root.logController.sessionFilter
                    Layout.preferredWidth: 176; Layout.minimumWidth: 120
                    onChosen: value => root.logController.sessionFilter = value
                }
                FilterBox {
                    id: channelFilterBox
                    objectName: "cmb_communicationlog_channel"
                    visible: root.channelScopeAvailable
                    caption: root.eventsOnly ? qsTr("全部 IED / 网络") : qsTr("全部通道"); choices: root.logController.channelOptions; filterValue: root.logController.channelFilter
                    Layout.preferredWidth: 140
                    onChosen: value => root.logController.channelFilter = value
                }
                FilterBox {
                    objectName: "cmb_communicationlog_sessiongroup"
                    visible: root.groupScopeAvailable
                    caption: qsTr("全部连接组"); choices: root.logController.sessionGroupOptions
                    labels: root.logController.sessionGroupLabels; filterValue: root.logController.sessionGroupFilter
                    Layout.preferredWidth: root.compact ? 170 : 230
                    Layout.minimumWidth: 120
                    onChosen: value => root.logController.sessionGroupFilter = value
                }
                Toggle {
                    objectName: "chk_communicationlog_serviceevents"
                    visible: root.serviceContextAvailable
                    text: qsTr("包含服务事件")
                    checked: root.logController.includeServiceEvents
                    onClicked: root.logController.includeServiceEvents = !root.logController.includeServiceEvents
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("同时显示服务级事件；仍受搜索、级别和分类等筛选约束")
                }
                Item { Layout.fillWidth: true }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: root.ruleColor }
        }
        RowLayout {
            visible: !root.eventsOnly && !root.sideBySide
            Layout.fillWidth: true
            Action { text: qsTr("通信事件"); accent: root.currentTab === 0; onClicked: root.currentTab = 0 }
            Action { text: qsTr("协议报文"); accent: root.currentTab === 1; onClicked: root.currentTab = 1 }
            Item { Layout.fillWidth: true }
        }
        SplitView {
            id: panes
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.minimumHeight: 70
            orientation: Qt.Horizontal
            clip: true
            handle: Rectangle {
                implicitWidth: root.compact ? 6 : 12
                color: SplitHandle.hovered ? Theme.accentSoft : Theme.surface
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 2
                    height: parent.height
                    color: SplitHandle.hovered ? Theme.accent : Theme.border
                }
            }
            ColumnLayout {
                id: eventPane
                visible: root.eventsOnly || root.sideBySide || root.currentTab === 0
                SplitView.fillWidth: root.eventsOnly
                SplitView.preferredWidth: root.eventsOnly ? panes.width : panes.width * 0.493
                SplitView.minimumWidth: root.sideBySide ? 440 : 0
                SplitView.fillHeight: true
                spacing: 0
                Rectangle {
                    Layout.fillWidth: true; Layout.preferredHeight: root.compact ? 32 : 38
                    color: Theme.surface
                    RowLayout {
                        anchors.fill: parent; anchors.leftMargin: root.gutter; anchors.rightMargin: 12; spacing: 12
                        Cell { text: (root.logController.relatedEventsOnly ? qsTr("关联事件  %1") : qsTr("通信事件  %1")).arg(root.logController.eventCount); font.pixelSize: root.compact ? Theme.fontSmall : Theme.fontSection; font.weight: Font.Bold; color: Theme.primaryText; Layout.fillWidth: true }
                        Toggle {
                            objectName: "chk_communicationlog_connectionchanges"
                            visible: root.eventsOnly
                            text: qsTr("连接变化")
                            checked: root.logController.eventConnectionChangesOnly
                            onClicked: root.logController.eventConnectionChangesOnly = !root.logController.eventConnectionChangesOnly
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("显示接入、拒绝、本端中止请求和断开等事件；勾选包含服务事件时也显示服务级事件。断开不一定表示故障。")
                        }
                        Toggle {
                            objectName: "chk_communicationlog_anomalies"
                            text: qsTr("仅看异常")
                            checked: root.logController.eventAnomaliesOnly
                            onClicked: root.logController.eventAnomaliesOnly = !root.logController.eventAnomaliesOnly
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("显示当前筛选范围内的警告和错误")
                        }
                        Action {
                            objectName: "btn_communicationlog_latestanomaly"
                            text: qsTr("最近异常")
                            accent: true
                            onClicked: root.locateLatestAnomaly()
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("定位当前通道/会话缓存中的最近异常，并清除事件的搜索、级别、分类和关联筛选")
                        }
                        Action { objectName: "btn_communicationlog_eventfilters"; text: qsTr("筛选…"); onClicked: eventFilters.open() }
                    }
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: root.ruleColor }
                }
                RowLayout {
                    objectName: "grp_communicationlog_eventfilter"
                    Layout.fillWidth: true
                    Layout.leftMargin: root.gutter
                    Layout.rightMargin: root.gutter
                    visible: root.logController.eventSearchText !== ""
                        || root.logController.eventSeverityFilter !== ""
                        || root.logController.eventAnomaliesOnly
                        || (root.eventsOnly && root.logController.eventConnectionChangesOnly)
                        || root.logController.eventCategoryFilter !== ""
                        || root.logController.channelFilter !== ""
                        || root.logController.sessionFilter !== ""
                        || root.logController.sessionGroupFilter !== ""
                        || root.logController.relatedEventsOnly
                    Cell {
                        objectName: "lbl_communicationlog_eventfilters"
                        text: (root.logController.eventSearchText ? qsTr("搜索：%1 · ").arg(root.logController.eventSearchText) : "")
                            + (root.logController.eventAnomaliesOnly ? qsTr("仅看异常（警告和错误） · ") : "")
                            + (root.eventsOnly && root.logController.eventConnectionChangesOnly ? qsTr("连接变化 · ") : "")
                            + (root.serviceContextAvailable
                               ? (root.logController.includeServiceEvents ? qsTr("包含服务事件 · ") : qsTr("不含服务事件 · ")) : "")
                            + (root.logController.eventSeverityFilter ? qsTr("级别：%1 · ").arg(root.severityText(root.logController.eventSeverityFilter)) : "")
                            + (root.logController.eventCategoryFilter ? qsTr("分类：%1 · ").arg(root.logController.eventCategoryLabels[root.logController.eventCategoryFilter] || root.logController.eventCategoryFilter) : "")
                            + qsTr("已筛选 %1 / %2 条").arg(root.logController.eventCount).arg(root.logController.eventTotalCount)
                        Layout.fillWidth: true
                        color: Theme.secondaryText
                        wrapMode: Text.WrapAnywhere
                        maximumLineCount: 2
                        elide: Text.ElideRight
                        HoverHandler { id: eventConditionsHover }
                        ToolTip.visible: eventConditionsHover.hovered
                        ToolTip.text: text
                    }
                    Action { objectName: "btn_communicationlog_cleareventfilters"; text: qsTr("清除事件筛选"); implicitHeight: 26; onClicked: { searchDelay.stop(); root.logController.resetEventFilters(); } }
                }
                Cell {
                    objectName: "lbl_communicationlog_retainedrange"
                    visible: root.active && root.eventsOnly && root.logController.retainedEventTimeRange !== ""
                    Layout.fillWidth: true
                    Layout.leftMargin: root.gutter
                    Layout.rightMargin: root.gutter
                    Layout.preferredHeight: visible ? 24 : 0
                    text: root.active && root.eventsOnly
                        ? qsTr("已保留事件范围：%1（不含待刷新和已淘汰记录）").arg(root.logController.retainedEventTimeRange) : ""
                    color: Theme.secondaryText
                    font.pixelSize: Theme.fontSmall
                    ToolTip.visible: retainedRangeHover.hovered
                    ToolTip.text: text
                    HoverHandler { id: retainedRangeHover }
                }
                Rectangle {
                    visible: !root.compact
                    Layout.fillWidth: true; Layout.preferredHeight: 32
                    color: Theme.surfaceMuted
                    RowLayout {
                        anchors.fill: parent; anchors.leftMargin: root.tableGutter; anchors.rightMargin: root.tableGutter; spacing: 8
                        Cell { text: qsTr("时间"); Layout.preferredWidth: root.timeWidth; font.weight: Font.DemiBold }
                        Cell { text: qsTr("级别"); Layout.preferredWidth: root.directionWidth; font.weight: Font.DemiBold }
                        Cell { text: qsTr("分类"); Layout.preferredWidth: root.categoryWidth; font.weight: Font.DemiBold }
                        Cell { text: qsTr("事件内容"); Layout.fillWidth: true; font.weight: Font.DemiBold }
                    }
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: root.ruleColor }
                }
ListView {
                    id: eventList
                    objectName: "lsv_communicationlog_events"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: 0
                    clip: true
                    model: root.logController.eventModel
                    keyNavigationEnabled: true
                    activeFocusOnTab: true
                    Keys.onUpPressed: { currentIndex = Math.max(0, currentIndex - 1); root.selectEvent(currentIndex, 0); }
                    Keys.onDownPressed: { currentIndex = Math.min(count - 1, currentIndex + 1); root.selectEvent(currentIndex, 0); }
                    Keys.onReturnPressed: root.showDetails(0)
                    ScrollBar.vertical: AppScrollBar {}
                    onMovementStarted: root.eventFollowSuspended = true
                    onHeightChanged: root.revealEventDetails()
                    EmptyHint { visible: eventList.count === 0; text: root.logController.eventTotalCount ? qsTr("无匹配事件，请调整筛选") : qsTr("暂无通信事件") }
                    delegate: Rectangle {
                        id: eventDelegate
                        required property int index
                        required property var sequence
                        required property string timestampText
                        required property string severity
                        required property string categoryLabel
                        required property string summary
                        required property string channelId
                        required property string sessionId
                        required property string remoteEndpoint
                        required property bool selected
                        readonly property bool focusedEvent: String(sequence) === String(root.logController.selectedEventData.sequence || "")
                        readonly property bool expanded: focusedEvent && root.detailsExpanded
                        onFocusedEventChanged: {
                            if (focusedEvent) root.eventDetailHost = eventDelegate;
                            else if (root.eventDetailHost === eventDelegate) root.eventDetailHost = null;
                        }
                        Component.onCompleted: { if (focusedEvent) root.eventDetailHost = eventDelegate; }
                        Component.onDestruction: { if (root.eventDetailHost === eventDelegate) root.eventDetailHost = null; }
                        width: eventList.width
                        height: root.rowHeight + (expanded ? eventDetailsPanel.height + 20 : 0)
                        color: expanded ? Theme.surfaceMuted : (index % 2 ? Theme.tableZebra : Theme.surface)
                        Rectangle { width: parent.width; height: root.rowHeight; color: selected ? Theme.accentSoft : "transparent" }
 Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: root.ruleColor }
 Rectangle { visible: selected; width: 3; height: parent.height; color: Theme.accent }
                        RowLayout {
                            width: parent.width - root.tableGutter * 2; x: root.tableGutter; height: root.baseRowHeight; spacing: 8
                            Cell { text: timestampText; Layout.preferredWidth: root.timeWidth; color: Theme.secondaryText; font.pixelSize: root.compact ? 10 : root.bodySize }
                            Cell { text: root.severityText(severity); Layout.preferredWidth: root.directionWidth; color: severity === "error" ? Theme.danger : severity === "warning" ? Theme.warningText : (severity === "info" ? Theme.accent : root.ink) }
                            Cell { text: categoryLabel; Layout.preferredWidth: root.categoryWidth; color: Theme.secondaryText }
                            Cell { text: summary; Layout.fillWidth: true; color: Theme.secondaryText }
                            Action {
                                id: expandEventButton
                                objectName: eventDelegate.focusedEvent ? "btn_communicationlog_eventdetails" : ""
                                text: eventDelegate.expanded ? qsTr("收起 −") : qsTr("详情 +")
                                implicitHeight: 24
                                onClicked: {
                                    if (!eventDelegate.focusedEvent) root.selectEvent(index, 0);
                                    else { root.detailsExpanded = !root.detailsExpanded; root.revealEventDetails(); }
                                }
                            }
                        }
                        Cell {
                            objectName: "lbl_communicationlog_eventsource"
                            visible: root.showSourcePerRow
                            x: root.tableGutter; y: root.baseRowHeight - 3
                            width: parent.width - root.tableGutter * 2; height: 16
                            text: root.sourceDescription(channelId, sessionId, remoteEndpoint)
                            color: Theme.secondaryText; font.pixelSize: Theme.fontSmall
                        }
                        MouseArea {
                            width: parent.width - root.tableGutter - expandEventButton.width
                            height: root.rowHeight
                            onClicked: mouse => { eventList.forceActiveFocus(); eventList.currentIndex = index; root.selectEvent(index, mouse.modifiers); }
                            onDoubleClicked: root.showDetails(0)
                        }
                    }
                }
            }
            ColumnLayout {
                visible: !root.eventsOnly && (root.sideBySide || root.currentTab === 1)
                SplitView.fillWidth: true; SplitView.fillHeight: true
                SplitView.minimumWidth: root.sideBySide ? 440 : 0
                spacing: 0
                Rectangle {
                    Layout.fillWidth: true; Layout.preferredHeight: root.compact ? 32 : 38
                    color: Theme.surface
                    RowLayout {
                        anchors.fill: parent; anchors.leftMargin: root.gutter; anchors.rightMargin: root.gutter; spacing: 24
                        Cell { text: (root.logController.followSelectedEvent ? qsTr("关联报文  %1") : qsTr("协议报文  %1")).arg(root.logController.frameCount); font.pixelSize: root.compact ? Theme.fontSmall : Theme.fontSection; font.weight: Font.Bold; color: Theme.primaryText; Layout.preferredWidth: root.compact ? 104 : 164 }
                        FilterBox {
                            objectName: "cmb_communicationlog_framescope"
                            caption: qsTr("全部报文")
                            choices: ["related", "session"]
                            labels: ({"related": qsTr("关联请求 / 事件"), "session": qsTr("同会话上下文")})
                            filterValue: root.logController.frameViewScope === "all" ? "" : root.logController.frameViewScope
                            Layout.preferredWidth: 160
                            onChosen: value => {
                                searchDelay.stop();
                                if (value === "related") root.logController.showRelatedFrames();
                                else if (value === "session") root.logController.showSessionFrames();
                                else root.logController.frameViewScope = "all";
                            }
                        }
                        Item { Layout.fillWidth: true }
                        Action { objectName: "btn_communicationlog_framefilters"; text: qsTr("筛选…"); onClicked: frameFiltersDialog.open() }
                    }
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: root.ruleColor }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: root.gutter
                    Layout.rightMargin: root.gutter
                    visible: root.logController.frameViewScope !== "all"
                    Cell {
                    objectName: "lbl_communicationlog_framescope"
                    Layout.fillWidth: true
                    Layout.preferredHeight: visible ? 22 : 0
                    font.pixelSize: Theme.fontSmall
                    color: Theme.secondaryText
                    text: root.logController.frameViewScope === "session"
                            ? qsTr("同会话上下文 · %1").arg(root.logController.selectedEventData.session || qsTr("未记录"))
                            : qsTr("关联报文 · %1").arg(root.logController.selectedEventData.correlationId || qsTr("所选事件"))
                    }
                    Action { objectName: "btn_communicationlog_allframes"; text: qsTr("× 返回全部"); implicitHeight: 26; onClicked: { searchDelay.stop(); root.logController.frameViewScope = "all"; } }
                }
                RowLayout {
                    objectName: "grp_communicationlog_framefilters"
                    Layout.fillWidth: true
                    Layout.leftMargin: root.gutter
                    Layout.rightMargin: root.gutter
                    visible: root.frameFiltersActive
                    Cell {
                        objectName: "lbl_communicationlog_framefilters"
                        text: root.frameFilterDescription() + qsTr(" · 已筛选 %1 / %2 条")
                            .arg(root.logController.frameCount).arg(root.logController.frameTotalCount)
                        Layout.fillWidth: true
                        color: Theme.secondaryText
                        wrapMode: Text.WrapAnywhere
                        maximumLineCount: 2
                        elide: Text.ElideRight
                        HoverHandler { id: frameConditionsHover }
                        ToolTip.visible: frameConditionsHover.hovered
                        ToolTip.text: text
                    }
                    Action {
                        objectName: "btn_communicationlog_clearframefilters"
                        text: qsTr("清除报文筛选")
                        implicitHeight: 26
                        onClicked: { searchDelay.stop(); root.logController.resetFrameFilters(); }
                    }
                }
                Rectangle {
                    visible: !root.compact
                    Layout.fillWidth: true; Layout.preferredHeight: 32
                    color: Theme.surfaceMuted
                    RowLayout {
                        anchors.fill: parent; anchors.leftMargin: root.tableGutter; anchors.rightMargin: root.tableGutter; spacing: 8
                        Cell { text: qsTr("时间"); Layout.preferredWidth: root.timeWidth; font.weight: Font.DemiBold }
                        Cell { text: qsTr("方向"); Layout.preferredWidth: root.directionWidth; font.weight: Font.DemiBold }
                        Cell { text: qsTr("功能"); Layout.preferredWidth: root.functionWidth; font.weight: Font.DemiBold }
                        Cell { text: qsTr("说明"); Layout.fillWidth: true; font.weight: Font.DemiBold }
                    }
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: root.ruleColor }
                }
ListView {
                    id: frameList
                    objectName: "lsv_communicationlog_frames"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: 0
                    model: root.logController.frameModel
                    keyNavigationEnabled: true
                    activeFocusOnTab: true
                    Keys.onUpPressed: { currentIndex = Math.max(0, currentIndex - 1); root.logController.selectFrameRow(currentIndex); }
                    Keys.onDownPressed: { currentIndex = Math.min(count - 1, currentIndex + 1); root.logController.selectFrameRow(currentIndex); }
                    Keys.onReturnPressed: root.showDetails(1)
                    clip: true
                    ScrollBar.vertical: AppScrollBar {}
                    onMovementStarted: root.frameFollowSuspended = true
                    EmptyHint {
                        objectName: "lbl_communicationlog_frameempty"
                        visible: frameList.count === 0
                        text: root.frameEmptyMessage()
                    }
                    delegate: Rectangle {
                        required property int index
                        required property string timestampText
                        required property string direction
                        required property string functionLabel
                        required property string summary
                        required property int originalByteCount
                        required property string channelId
                        required property string sessionId
                        required property string remoteEndpoint
                        required property bool selected
                        width: frameList.width
                        height: root.rowHeight
                        color: selected ? Theme.accentSoft : (index % 2 ? Theme.tableZebra : Theme.surface)
 Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: root.ruleColor }
 Rectangle { visible: selected; width: 3; height: parent.height; color: Theme.accent }
                        RowLayout {
                            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
                            anchors.leftMargin: root.tableGutter; anchors.rightMargin: root.tableGutter
                            height: root.baseRowHeight; spacing: 8
                            Cell { text: timestampText; Layout.preferredWidth: root.timeWidth; color: Theme.secondaryText; font.pixelSize: root.compact ? 10 : root.bodySize }
                            Cell { text: direction.toLowerCase() === "tx" ? qsTr("发送") : direction.toLowerCase() === "rx" ? qsTr("接收") : direction; Layout.preferredWidth: root.directionWidth; color: direction.toLowerCase() === "tx" ? Theme.accent : Theme.successText }
                            Cell { text: functionLabel; Layout.preferredWidth: root.functionWidth; font.family: "Consolas" }
                            Cell { text: summary; Layout.fillWidth: true; color: Theme.secondaryText }

                        }
                        Cell {
                            objectName: "lbl_communicationlog_framesource"
                            visible: root.showSourcePerRow
                            x: root.tableGutter; y: root.baseRowHeight - 3
                            width: parent.width - root.tableGutter * 2; height: 16
                            text: root.sourceDescription(channelId, sessionId, remoteEndpoint)
                            color: Theme.secondaryText; font.pixelSize: Theme.fontSmall
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: mouse => { frameList.forceActiveFocus(); frameList.currentIndex = index; root.currentTab = 1; root.logController.selectFrameRow(index, root.selectionMode(mouse.modifiers)); }
                            onDoubleClicked: root.showDetails(1)
                        }
                    }
                }
                Rule { visible: root.inlineDetails && root.currentTab === 1 }
                FrameDetails {
                    visible: root.inlineDetails && root.currentTab === 1
                    Layout.fillWidth: true
                    Layout.minimumHeight: 0
                    Layout.preferredHeight: Math.min(278, root.height * 0.386)
                    Layout.maximumHeight: Math.min(278, root.height * 0.386)
                    Layout.bottomMargin: 10
                }
            }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: root.compact ? 32 : 38
            color: Theme.surface
            Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: root.ruleColor }
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: root.gutter; anchors.rightMargin: root.gutter; spacing: 8
                Cell {
                    objectName: "lbl_communicationlog_counts"
                    Layout.preferredWidth: root.compact ? 170 : 210
                    Layout.maximumWidth: root.compact ? 170 : 210
                    text: root.eventsOnly ? qsTr("事件 %1/%2").arg(root.logController.eventCount).arg(root.logController.eventTotalCount) : root.logController.followSelectedEvent ? qsTr("当前关联条件：所选事件") : root.logController.relatedEventsOnly ? qsTr("当前关联条件：所选报文") : qsTr("事件 %1/%2 · 报文 %3/%4").arg(root.logController.eventCount).arg(root.logController.eventTotalCount).arg(root.logController.frameCount).arg(root.logController.frameTotalCount)
                    color: Theme.secondaryText
                    ToolTip.visible: countsHover.hovered
                    ToolTip.text: text
                    HoverHandler { id: countsHover }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 4
                    Cell {
                        objectName: "lbl_communicationlog_recording"
                        visible: root.logController.recording
                        Layout.maximumWidth: 140
                        text: qsTr("● 录制中 %1 条").arg(root.logController.recordingLineCount)
                              + (root.logController.recordingDroppedCount > 0
                                 ? qsTr(" · 丢弃 %1").arg(root.logController.recordingDroppedCount) : "")
                        color: root.logController.recordingDroppedCount > 0 ? Theme.danger : Theme.accent
                        font.pixelSize: Theme.fontSmall
                        ToolTip.visible: recordingHover.hovered
                        ToolTip.text: text + " · " + root.logController.recordingDirectory
                        HoverHandler { id: recordingHover }
                    }
                    Cell {
                        objectName: "lbl_communicationlog_statusdetail"
                        Layout.fillWidth: true
                        text: root.statusDetailText()
                        color: root.logController.recordingFailed || root.logController.errorMessage.length > 0
                               || root.logController.queueOmittedCount > 0 ? Theme.danger : Theme.secondaryText
                        ToolTip.visible: statusDetailHover.hovered && text.length > 0
                        ToolTip.text: text
                        Accessible.name: text
                        HoverHandler { id: statusDetailHover }
                    }
                    Action {
                        visible: root.logController.errorMessage.length > 0
                        implicitWidth: 26
                        leftPadding: 0; rightPadding: 0
                        text: "×"
                        hint: qsTr("关闭错误提示")
                        onClicked: root.logController.dismissErrorMessage()
                    }
                }
                Item {
                    Layout.preferredWidth: 100
                    Layout.minimumWidth: 100
                    Layout.maximumWidth: 100
                    Layout.fillHeight: true
                    Action {
                        objectName: "btn_communicationlog_resumefollow"
                        anchors.fill: parent
                        visible: !root.logController.offline && (!root.autoScroll || root.eventFollowSuspended || root.frameFollowSuspended)
                        text: qsTr("恢复跟随")
                        accent: true
                        hint: root.eventsOnly ? qsTr("恢复事件的自动跟随；暂停显示时仍需恢复显示") : qsTr("恢复事件和报文的自动跟随；暂停显示时仍需恢复显示")
                        onClicked: root.resumeLiveFollow()
                    }
                }
                Cell {
                    objectName: "lbl_communicationlog_followstatus"
                    Layout.preferredWidth: 86
                    Layout.minimumWidth: 86
                    Layout.maximumWidth: 86
                    text: root.followStatusText()
                    color: Theme.secondaryText
                }
            }
        }
    }
}
