import QtQuick
import "controls" as Ui
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes

ColumnLayout {
    id: page
    readonly property bool masterMatch: network.projectMode === "master_station_point_match"
    readonly property string remoteRole: masterMatch ? "主站对点模块" : "通信网关机 / 远动机"
    readonly property string channelRole: masterMatch ? "主站对点模块" : "104 通道"
    required property QtObject network
    required property QtObject colors
    required property var modes
    property real previewTopMargin: 16
    property string networkFailureDetail: ""
    Label { objectName: "lbl_windows_demo_network"; visible: Qt.platform.os === "windows"; Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; text: "Windows 演示版：网络配置、系统对时和真实通信不可用。" }
    readonly property var currentMode: modes.find(mode => mode.key === network.projectMode) || ({})
    signal communicationLogActivated()
    signal communicationLogDeactivated()
    property bool communicationLogActive: true
    readonly property bool communicationLogVisible: channelDetails.visible && channelTabs.currentIndex === 1
    onCommunicationLogVisibleChanged: if (communicationLogVisible) communicationLogActivated(); else communicationLogDeactivated()
    Connections {
        target: page.Window.window
        function onActiveChanged() {
            if (page.Window.window.active && page.communicationLogVisible) page.communicationLogActivated()
        }
    }
    readonly property var f: network.fields
    readonly property var receiverRows: network.receivers
    readonly property var interfaceRows: network.interfaces
    readonly property var interfaceIndices: {
        const indices = Object.create(null)
        const cards = page.interfaceRows
        for (let i = 0; i < cards.length; ++i)
            indices[cards[i].name] = i
        return indices
    }
    function interfaceIndex(name) {
        const index = page.interfaceIndices[name]
        return index === undefined ? -1 : index
    }
    readonly property bool dualNetwork: f.dual
    onDualNetworkChanged: if (iedSearch) {
        iedSearchDelay.stop()
        network.filterIeds(iedSearch.text, dualNetwork)
    }
    readonly property bool edit104: network.canOperate && network.channel104Supported && network.ready && !network.parametersFrozen && !network.busy && !network.startupInProgress && !network.active104 && !network.preview
    readonly property bool editServer: network.canOperate && network.serverSupported && network.ready && !network.parametersFrozen && !network.busy && !network.startupInProgress && !network.activeServer && !network.preview
    readonly property bool wide: page.width >= 1052
    readonly property var enabledChannels: network.channels.slice(0, network.max104Channels).filter(channel => channel.enabled)
    readonly property var channelDiagnostics: network.channelDiagnostics || []
    readonly property string detailsProjectMode: network.projectMode
    readonly property bool configurationReady: network.ready
    onConfigurationReadyChanged: if (configurationReady && sntpSettings)
        sntpSettings.expanded = network.projectMode === "station_remote_check"
    function diagnosticText(value) {
        return value === undefined || value === null || String(value).length === 0 ? "—" : String(value)
    }
    function closeConnectionDetails() {
        if (modePreviewDelay) modePreviewDelay.stop()
        if (modePreviewClose) modePreviewClose.stop()
        if (modePreview) modePreview.close()
        if (channelDetails) channelDetails.close()
    }
    onVisibleChanged: if (!visible) closeConnectionDetails()
    onDetailsProjectModeChanged: closeConnectionDetails()
    function revealInput(input) {
        if (!input) return
        if (input.objectName === "le_network_mask" || input.objectName === "le_network_maskB") serverProtocol.expanded = true
        if (input.objectName === "le_network_sntpIp") sntpSettings.expanded = true
        if (["le_network_clientMask", "le_network_clientGateway"].includes(input.objectName)) clientAdvanced.expanded = true
        if (["le_network_port104", "le_network_asdu", "le_network_timeout", "le_network_receive_ioa_offset"].includes(input.objectName)) protocol.expanded = true
        if (input.validationRequested !== undefined) input.validationRequested = true
        Qt.callLater(function() {
            input.forceActiveFocus(Qt.OtherFocusReason)
            for (let ancestor = input.parent; ancestor; ancestor = ancestor.parent) {
                if (ancestor.contentY === undefined || ancestor.contentHeight === undefined || !ancestor.mapFromItem) continue
                const top = ancestor.mapFromItem(input, 0, 0).y + ancestor.contentY
                ancestor.contentY = Math.max(0, Math.min(top - 8, ancestor.contentHeight - ancestor.height))
            }
        })
    }
    function findInput(root, name) {
        if (root.objectName === name) return root
        const children = root.children || []
        for (let i = 0; i < children.length; ++i) {
            const found = findInput(children[i], name)
            if (found) return found
        }
        return null
    }
    function directCardInput() {
        for (let i = 0; i < page.receiverRows.length; ++i) {
            if (page.receiverRows[i].enabled)
                return findInput(page, "cmb_network_receiver_card_" + i)
        }
        return findInput(page, "btn_network_add_receiver")
    }
    function revealConfigurationError(serverSection) {
        const message = serverSection ? network.serverMessage : network.clientMessage
        if (message.includes("IED") || message.includes("掩码") || message.includes("协议")
                || message.includes("公共地址") || message.includes("端口") || message.includes("超时")) {
            devicePanel.openSettings(serverSection ? 1 : 0)
            return
        }
        let target = null
        if (serverSection && !f.directLink) {
            if (network.addressInputError("ip", String(f.ip || "")))
                target = findInput(page, "le_network_shared_ip")
            else if (f.dual && network.addressInputError("ip", String(f.ipB || "")))
                target = findInput(page, "le_network_shared_ip_b")
            else target = findInput(page, "cmb_network_shared_card")
        }
        if (!serverSection) {
            const devices = network.devices
            const channels = network.channels
            for (let i = 0; i < devices.length; ++i) {
                const channel = devices[i].channelIndex
                if (channel >= 0 && channels[channel] && !channels[channel].connected && network.canEditChannel(channel)) {
                    target = findInput(page, "le_network_device_104_" + i)
                    break
                }
            }
        }
        if (!target || !target.visible) target = findInput(page, "le_network_device_a_0")
        if (target) revealInput(target)
    }
    Component.onCompleted: {
        network.filterIeds(iedSearch.text, dualNetwork)
        network.refreshRecovery()
    }
    Timer {
        id: iedSearchDelay
        interval: 120
        onTriggered: page.network.filterIeds(iedSearch.text, page.dualNetwork)
    }
    spacing: 10
    component NetInput: Ui.Field {
        id: fieldControl
        property bool onCard: false
        property string addressKind: ""
        property bool signedIntegerInput: false
        property string helpText: ""
        property bool requiredInput: addressKind.length > 0
        property string configuredAddress: ""
        property int editedLength: -1
        property bool draftPending: false
        property bool validationRequested: false
        property bool wasFocused: false
        readonly property string validationError: addressKind.length > 0 && enabled && visible
            && (validationRequested || (!activeFocus && text.length > 0))
            ? page.network.addressInputError(addressKind, text) : ""
        readonly property bool requiredValueMissing: requiredInput && enabled && visible && !readOnly && text.trim().length === 0
        colors: page.colors
        compact: true; implicitHeight: 34
        placeholderTextColor: validationError.length > 0 && text.length === 0
            ? page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c") : page.colors.muted
        Accessible.description: validationError.length > 0 ? validationError : helpText
        // Keep a loaded overlong value visible until the user repairs it.
        maximumLength: addressKind.length > 0
            ? Math.max(15, editedLength >= 0 ? editedLength : configuredAddress.length) : 32767
        inputMethodHints: addressKind.length > 0 ? Qt.ImhFormattedNumbersOnly | Qt.ImhNoPredictiveText : Qt.ImhNone
        validator: signedIntegerInput ? signedIntegerShape : addressKind.length > 0 ? addressShape : null
        RegularExpressionValidator {
            id: addressShape
            regularExpression: /[0-9]{0,3}(\.[0-9]{0,3}){0,3}/
        }
        RegularExpressionValidator {
            id: signedIntegerShape
            regularExpression: /[+-]?[0-9]{0,8}/
        }
        onActiveFocusChanged: {
            if (activeFocus) {
                wasFocused = true
                if (addressKind.length > 0 && text.length > 0
                    && page.network.addressInputError(addressKind, text).length > 0) validationRequested = true
            }
            else if (wasFocused) validationRequested = true
        }
        onConfiguredAddressChanged: if (!activeFocus) { editedLength = -1; draftPending = false }
        Binding {
            target: fieldControl
            property: "text"
            value: fieldControl.configuredAddress.substring(0, fieldControl.maximumLength)
            when: !fieldControl.activeFocus && !fieldControl.draftPending
            restoreMode: Binding.RestoreNone
        }
        Connections {
            target: fieldControl
            function onTextEdited() {
                fieldControl.editedLength = fieldControl.text.length
                fieldControl.draftPending = true
            }
        }
        ToolTip {
            objectName: "tip_" + fieldControl.objectName + "_error"
            parent: fieldControl
            visible: fieldControl.validationError.length > 0 && (fieldControl.hovered || fieldControl.activeFocus)
            text: fieldControl.validationError
            delay: fieldControl.activeFocus ? 0 : 300
            width: Math.min(implicitWidth, 360)
        }
        ToolTip {
            id: helpTip
            objectName: "tip_" + fieldControl.objectName + "_help"
            parent: fieldControl
            visible: fieldControl.visible && fieldControl.enabled && fieldControl.helpText.length > 0 && fieldControl.validationError.length === 0
                && (fieldControl.hovered || fieldControl.activeFocus)
            text: fieldControl.helpText
            delay: fieldControl.activeFocus ? 0 : 350
            width: Math.min(implicitWidth, 360)
            contentItem: Label { text: helpTip.text; color: helpTip.palette.toolTipText; wrapMode: Text.Wrap }
        }
        background: Rectangle {
            radius: 6
            color: fieldControl.requiredValueMissing && fieldControl.validationError.length === 0
                ? page.colors.themeColor("#34394d", "#fff8e8", "#342c20")
                : fieldControl.onCard ? page.colors.surface : page.colors.themeColor("#0d2b63", "#f7f9fc", "#151c23")
            border.color: fieldControl.validationError.length > 0
                ? page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c")
                : fieldControl.requiredValueMissing ? page.colors.themeColor("#efbd63", "#b7791f", "#e2ad5b") : page.colors.edge
            border.width: fieldControl.requiredValueMissing ? 2 : 1
        }
    }
    component NetCombo: Ui.Combo {
        id: fieldControl
        property bool onCard: false
        property bool requiredSelection: false
        readonly property bool requiredValueMissing: requiredSelection && enabled && visible && currentIndex < 0
        colors: page.colors
        compact: true; implicitHeight: 34
        background: Rectangle {
            radius: 6
            color: fieldControl.requiredValueMissing ? page.colors.themeColor("#34394d", "#fff8e8", "#342c20")
                : fieldControl.onCard ? page.colors.surface : page.colors.themeColor("#0d2b63", "#f7f9fc", "#151c23")
            border.color: fieldControl.requiredValueMissing ? page.colors.themeColor("#efbd63", "#b7791f", "#e2ad5b") : page.colors.edge
            border.width: fieldControl.requiredValueMissing ? 2 : 1
        }
    }
    component InterfaceCombo: NetCombo {
        id: interfaceCombo
        property string selectedName: ""
        readonly property int targetIndex: page.interfaceIndex(selectedName)
        model: page.interfaceRows; textRole: "title"; valueRole: "name"
        currentIndex: -1
        // ComboBox can reset its index while replacing the model; apply the selection afterwards.
        onModelChanged: syncInterfaceIndex.restart()
        onTargetIndexChanged: syncInterfaceIndex.restart()
        Timer {
            id: syncInterfaceIndex
            interval: 0
            onTriggered: interfaceCombo.currentIndex = interfaceCombo.targetIndex
        }
    }
    component Action: Ui.Button { colors: page.colors }
    component ToolbarAction: Action { implicitHeight: 36 }
    component SectionHeading: Item {
        id: heading
        property string title
        property bool collapsible: false
        property bool expanded: false
        default property alias actions: headingRow.data
        signal clicked()
        Layout.fillWidth: true
        Layout.minimumHeight: implicitHeight; Layout.preferredHeight: implicitHeight; Layout.maximumHeight: implicitHeight
        implicitHeight: Math.max(34, headingRow.implicitHeight)
        onClicked: if (collapsible) expanded = !expanded
        RowLayout {
            id: headingRow
            anchors.fill: parent; spacing: 8
            Label {
                text: heading.title
                font.pixelSize: 16; font.bold: true; color: page.colors.ink
                Layout.fillWidth: true
            }
            Image {
                visible: heading.collapsible
                source: page.colors.dark ? "qrc:/qml/assets/chevrondowndark.svg" : "qrc:/qml/assets/chevrondown.svg"
                Layout.preferredWidth: 12; Layout.preferredHeight: 8
                sourceSize: Qt.size(24, 16); rotation: heading.expanded ? 180 : 0
            }
        }
        Action {
            anchors.fill: parent
            visible: heading.collapsible
            text: heading.title
            Accessible.name: text
            contentItem: Item {}
            background: Rectangle {
                color: "transparent"; radius: 4
            }
            onClicked: heading.clicked()
        }
    }
    component PanelHeader: Item {
        id: panelHeader
        property string title
        property string subtitle
        property url imageSource
        property alias actions: headerActions.data
        Layout.fillWidth: true
        implicitHeight: Math.max(92, headerText.implicitHeight + 48)
        RowLayout {
            anchors.fill: parent; anchors.margins: 24; spacing: 14
            Rectangle {
                Layout.preferredWidth: 36; Layout.preferredHeight: 36
                radius: 8; color: page.colors.themeColor("#164b8b", "#eaf2ff", "#1c2b3f")
                Image { anchors.centerIn: parent; width: 23; height: 23; source: panelHeader.imageSource; sourceSize: Qt.size(23 * Screen.devicePixelRatio, 23 * Screen.devicePixelRatio) }
            }
            ColumnLayout {
                id: headerText
                Layout.fillWidth: true; spacing: 4
                Label { text: panelHeader.title; font.pixelSize: 19; font.weight: Font.DemiBold; color: page.colors.ink }
                Label { text: panelHeader.subtitle; font.pixelSize: 12; color: page.colors.muted; Layout.fillWidth: true; wrapMode: Text.Wrap }
            }
            RowLayout { id: headerActions; spacing: 4 }
        }
    }
    component AddAction: Action {
        id: addAction
        Layout.fillWidth: true
        icon.source: "qrc:/qml/assets/plus.svg"
        icon.width: 14; icon.height: 14
        background: Rectangle {
            radius: 6; color: addAction.hovered ? (page.colors.themeColor("#164b8b", "#edf4ff", "#1c2b3f")) : "transparent"
            Shape {
                anchors.fill: parent
                ShapePath {
                    strokeColor: page.colors.edge
                    strokeWidth: 1; strokeStyle: ShapePath.DashLine; dashPattern: [4, 3]
                    fillColor: "transparent"
                    startX: 1; startY: 1
                    PathLine { x: addAction.width - 1; y: 1 }
                    PathLine { x: addAction.width - 1; y: addAction.height - 1 }
                    PathLine { x: 1; y: addAction.height - 1 }
                    PathLine { x: 1; y: 1 }
                }
            }
        }
    }
    component SectionToggle: Ui.Button {
        id: sectionToggle
        colors: page.colors
        property bool expanded: false
        property bool secondary: false
        leftPadding: 0; rightPadding: 0; padding: 0
        Layout.fillWidth: true; implicitHeight: Math.max(secondary ? 24 : 28, contentItem.implicitHeight)
        contentItem: RowLayout {
            Label { text: sectionToggle.text; color: sectionToggle.secondary ? page.colors.muted : page.colors.ink; font.bold: !sectionToggle.secondary; font.pixelSize: sectionToggle.secondary ? 13 : 16; Layout.fillWidth: true; wrapMode: Text.Wrap }
            Image { source: page.colors.dark ? "qrc:/qml/assets/chevrondowndark.svg" : "qrc:/qml/assets/chevrondown.svg"; Layout.preferredWidth: 12; Layout.preferredHeight: 8; sourceSize: Qt.size(24, 16); rotation: sectionToggle.expanded ? 180 : 0 }
        }
        background: Item {}
        onClicked: expanded = !expanded
    }
    component Entry: ColumnLayout {
        id: entry
        property string label
        property string field
        property bool numeric: false
        property bool optional: false
        property string helpText: ""
        Layout.fillWidth: true
        Label { Layout.fillWidth: true; Layout.minimumWidth: 0; text: parent.label; color: page.colors.muted; wrapMode: Text.Wrap }
        NetInput {
            id: entryInput
            objectName: entry.field === "receiveIoaOffset" ? "le_network_receive_ioa_offset" : "le_network_" + entry.field
            Layout.fillWidth: true
            requiredInput: !entry.optional
            helpText: entry.helpText
            signedIntegerInput: entry.field === "receiveIoaOffset"
            placeholderText: "填写" + entry.label
            addressKind: entry.field === "mask" || entry.field === "maskB" || entry.field === "clientMask" ? "mask"
                : entry.field === "clientIp" ? "clientIp"
                : entry.field === "clientGateway" ? "clientGateway"
                : entry.field === "ip" || entry.field === "ipB" ? "ip"
                : entry.field === "sntpIp" ? "sntpIp" : ""
            configuredAddress: String(page.f[entry.field] ?? "")
            inputMethodHints: signedIntegerInput ? Qt.ImhFormattedNumbersOnly | Qt.ImhNoPredictiveText
                : entry.numeric ? Qt.ImhDigitsOnly
                : addressKind.length > 0 ? Qt.ImhFormattedNumbersOnly | Qt.ImhNoPredictiveText : Qt.ImhNone
            selectByMouse: true
            onTextEdited: if (addressKind.length > 0 || entry.field === "receiveIoaOffset") page.network.setFieldDraft(entry.field, text)
            onEditingFinished: {
                if (draftPending) page.network.setField(entry.field, text)
                draftPending = false; editedLength = -1
            }
        }
    }
    component CardSelect: InterfaceCombo {
        property string field
        Layout.fillWidth: true
        // An empty time-sync interface falls back to the service network's carrier.
        requiredSelection: field !== "sntpCard"
        selectedName: page.f[field] || ""
        displayText: currentIndex >= 0 ? currentText : (page.f[field] || "请选择网卡")
        onActivated: page.network.setField(field, currentValue)
    }
    component Divider: Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: page.colors.edge }
    component DiagnosticCaption: Label { color: page.colors.muted; font.pixelSize: 12 }
    component DiagnosticValue: Label {
        property var value
        Layout.fillWidth: true; Layout.minimumWidth: 0
        text: page.diagnosticText(value); textFormat: Text.PlainText
        color: page.colors.ink; font.pixelSize: 12; wrapMode: Text.WrapAnywhere
    }
    Label {
        visible: !page.network.channel104Supported && !page.network.serverSupported
        text: "当前没有可配置的通道，请先打开支持的工程模式。"
        color: page.colors.muted
    }
    Rectangle {
        objectName: "bar_network_startup"
        Layout.fillWidth: true; implicitHeight: Math.max(64, startupLayout.implicitHeight + 20)
        visible: page.network.channel104Supported || page.network.serverSupported
        color: page.colors.surface; radius: 8; border.color: page.colors.edge
        GridLayout {
            id: startupLayout
            anchors.fill: parent; anchors.margins: 12; anchors.topMargin: 10; anchors.bottomMargin: 10
            columns: page.wide ? 3 : page.width >= 700 ? 2 : 1; columnSpacing: 24; rowSpacing: 10
            ColumnLayout {
                Layout.fillWidth: true; Layout.preferredWidth: 2
                Layout.columnSpan: !page.wide && page.width >= 700 ? 2 : 1
                spacing: 3
                Label { objectName: "lbl_network_startup_title"; Layout.fillWidth: true; visible: page.networkFailureDetail.length === 0; text: page.network.startupStatus; color: page.network.startupFailed ? page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c") : page.colors.ink; font.pixelSize: 15; font.bold: true; wrapMode: Text.Wrap }
                Label {
                    objectName: "lbl_network_startup_detail"; Layout.fillWidth: true
                    text: page.network.startupDetail
                    visible: page.networkFailureDetail.length === 0 && !page.network.startupInProgress
                    color: page.colors.muted; font.pixelSize: 12; wrapMode: Text.Wrap
                }
                ToolbarAction {
                    objectName: "btn_network_edit_failed"
                    flat: true; text: "修改失败配置"; padding: 0
                    visible: page.network.startupFailed && !page.network.startupInProgress && !page.network.editingFailedConfiguration
                    enabled: page.network.canOperate && !page.network.busy && !page.network.parametersFrozen && !page.network.preview
                    onClicked: {
                        page.network.editFailedConfiguration()
                        page.revealConfigurationError(page.network.serverMessage.length > 0)
                    }
                }
            }
            Rectangle {
                objectName: "grp_network_protocol_status"
                Layout.fillWidth: !page.wide
                Layout.minimumWidth: protocolStatuses.implicitWidth + 28
                implicitWidth: protocolStatuses.implicitWidth + 28
                implicitHeight: protocolStatuses.implicitHeight + 8
                radius: 6; color: "transparent"; border.width: 1; border.color: page.colors.edge
                RowLayout {
                    id: protocolStatuses
                    anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14; anchors.topMargin: 4; anchors.bottomMargin: 4
                    spacing: 16
                    ToolbarAction {
                        id: modePreviewButton
                        objectName: "btn_network_data_flow"
                        text: "数据流向"; flat: true; implicitHeight: 36
                        implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
                        leftPadding: 2; rightPadding: 2; font.pixelSize: 12
                        enabled: !!page.currentMode.key
                        Accessible.description: "悬停查看当前模式的数据流向，点击固定展开，按 Esc 关闭"
                        onHoveredChanged: {
                            if (hovered) {
                                modePreviewClose.stop()
                                if (!modePreview.visible) modePreviewDelay.restart()
                            } else {
                                modePreviewDelay.stop()
                                modePreview.scheduleClose()
                            }
                        }
                        onClicked: {
                            modePreviewDelay.stop()
                            modePreviewClose.stop()
                            if (modePreview.visible && modePreview.pinned) modePreview.close()
                            else {
                                modePreview.pinned = true
                                modePreview.open()
                                modePreview.forceActiveFocus()
                            }
                        }
                    }
                    Rectangle {
                        objectName: "sep_network_data_flow"
                        Layout.preferredWidth: 16; Layout.preferredHeight: 1
                        color: page.colors.edge
                        Accessible.ignored: true
                    }
                    RowLayout {
                        id: clientStatusGroup
                        objectName: "grp_network_104_status"
                        readonly property int connectedCount: page.enabledChannels.filter(channel => channel.connected).length
                        readonly property int failedCount: page.enabledChannels.filter(channel => channel.failed).length
                        readonly property color statusColor: failedCount > 0 ? page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c")
                            : connectedCount > 0 && connectedCount === page.enabledChannels.length ? page.colors.themeColor("#4ce3a0", "#117d5c", "#69d9a1")
                            : page.network.startupInProgress ? page.colors.accent : page.colors.muted
                        visible: page.network.channel104Supported; spacing: 10
                        Label { text: "104"; color: page.colors.ink; font.pixelSize: 13; font.bold: true }
                        RowLayout {
                            spacing: 6
                            Rectangle { Layout.preferredWidth: 6; Layout.preferredHeight: 6; radius: 3; color: clientStatusGroup.statusColor; Accessible.ignored: true }
                            Label {
                                objectName: "lbl_network_104_status"
                                text: clientStatusGroup.connectedCount + " / " + page.enabledChannels.length + " 已连接"
                                    + (clientStatusGroup.failedCount > 0 ? " · " + clientStatusGroup.failedCount + " 失败" : "")
                                color: clientStatusGroup.statusColor; font.pixelSize: 12
                            }
                        }
                        ToolbarAction {
                            id: channelDetailsButton; objectName: "btn_network_104_details"
                            property int returnFocusReason: Qt.OtherFocusReason
                            text: "连接详情"; flat: true; implicitHeight: 36
                            implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
                            leftPadding: 2; rightPadding: 2; font.pixelSize: 12
                            onClicked: { returnFocusReason = focusReason; channelDetails.open() }
                            // Clicking an already focused control does not produce a new FocusIn event.
                            TapHandler { onPressedChanged: if (pressed) channelDetailsButton.focusReason = Qt.MouseFocusReason }
                            Accessible.description: "查看各启用通道的地址、连接状态、报文统计和连接提示"
                            ToolTip.visible: hovered || activeFocus
                            ToolTip.text: Accessible.description
                        }
                    }
                    Rectangle {
                        objectName: "sep_network_protocol_status"
                        visible: page.network.channel104Supported && page.network.serverSupported
                        Layout.preferredWidth: 1; Layout.preferredHeight: 24; color: page.colors.edge
                    }
                    RowLayout {
                        id: serverStatusGroup
                        objectName: "grp_network_61850_status"
                        readonly property color statusColor: page.networkFailureDetail.length > 0 && !page.network.activeServer ? page.colors.muted
                            : page.network.activeServer && page.network.serverConnectionPhase !== "pending" && page.network.serverConnectionPhase !== "failed" ? page.colors.themeColor("#4ce3a0", "#117d5c", "#69d9a1")
                            : page.network.serverConnectionPhase === "failed" ? page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c")
                            : page.network.serverStarting ? page.colors.accent : page.colors.muted
                        visible: page.network.serverSupported; spacing: 10
                        Label { text: "61850"; color: page.colors.ink; font.pixelSize: 13; font.bold: true }
                        RowLayout {
                            spacing: 6
                            Rectangle { Layout.preferredWidth: 6; Layout.preferredHeight: 6; radius: 3; color: serverStatusGroup.statusColor; Accessible.ignored: true }
                            Label { objectName: "lbl_network_server_status"; text: page.networkFailureDetail.length > 0 && !page.network.activeServer ? "未启动" : page.network.serverStatus; color: serverStatusGroup.statusColor; font.pixelSize: 12 }
                        }
                        ToolbarAction {
                            id: sessionsButton; objectName: "btn_network_sessions"
                            property int returnFocusReason: Qt.OtherFocusReason
                            text: "接入详情"; flat: true; implicitHeight: 36
                            implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
                            leftPadding: 2; rightPadding: 2; font.pixelSize: 12
                            onClicked: { returnFocusReason = focusReason; page.network.showMmsDiagnostics() }
                            TapHandler { onPressedChanged: if (pressed) sessionsButton.focusReason = Qt.MouseFocusReason }
                            Accessible.description: "查看接收设备、IED、MMS 会话和报告订阅状态"
                            ToolTip.visible: hovered || activeFocus
                            ToolTip.text: Accessible.description
                        }
                    }
                    Item { visible: !page.wide; Layout.fillWidth: true }
                }
            }
            RowLayout {
                Layout.fillWidth: !page.wide && page.width < 700; Layout.alignment: Qt.AlignRight; spacing: 12
                ToolbarAction {
                    objectName: "btn_network_retry_failed"
                    text: "重试失败项"; flat: true
                    visible: page.network.startupFailed && (page.network.active104 || page.network.activeServer)
                    enabled: page.network.canOperate && page.network.ready && !page.network.busy && !page.network.startupInProgress && !page.network.cancelingStartup && !page.network.stoppingServices && !page.network.parametersFrozen && !page.network.preview
                    onClicked: page.network.establishChannels()
                }
                ToolbarAction {
                    id: establishButton; objectName: "btn_network_establish"
                    primary: true; Layout.fillWidth: !page.wide && page.width < 700; Layout.minimumWidth: 164
                    text: page.network.cancelingStartup ? "正在取消…" : page.network.stoppingServices ? "正在断开…"
                        : page.network.startupInProgress ? "取消建立"
                        : (page.network.active104 || page.network.activeServer) ? "断开全部通道"
                        : page.network.busy ? "正在处理…" : "建立通道"
                    enabled: page.network.canOperate && !page.network.cancelingStartup && !page.network.stoppingServices
                        && (page.network.startupInProgress ? !page.network.preview
                            : (page.network.active104 || page.network.activeServer) ? page.network.canStopServices
                            : page.network.ready && !page.network.busy && !page.network.parametersFrozen && !page.network.preview)
                    onClicked: {
                        if (page.network.startupInProgress) page.network.cancelEstablishChannels()
                        else if (page.network.active104 || page.network.activeServer) {
                            if (page.network.parametersFrozen) stopConfirmation.open()
                            else page.network.stopAllServices()
                        } else page.network.establishChannels()
                    }
                }
            }
        }
    }
    Rectangle {
        objectName: "grp_network_configuration"
        Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 0
        visible: page.network.channel104Supported || page.network.serverSupported
        color: page.colors.surface; border.color: page.colors.edge; radius: 8
        NetworkDevicePanel {
            id: devicePanel
            anchors.fill: parent; anchors.margins: 12
            network: page.network; colors: page.colors
        }
    }
    ScrollView {
        id: channelScroll
        visible: false
        objectName: "scv_network_page"
        implicitWidth: 0; implicitHeight: 0
        Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 0
        contentWidth: availableWidth; contentHeight: channelGrid.height
        clip: true
        ScrollBar.vertical: Ui.ScrollBar { colors: page.colors }
        GridLayout {
            id: channelGrid
            width: channelScroll.availableWidth
            height: Math.max(implicitHeight, channelScroll.availableHeight)
            columns: page.wide && page.network.channel104Supported && page.network.serverSupported ? 2 : 1
            columnSpacing: 22; rowSpacing: 10
            Rectangle {
                objectName: "card_network_104"
                visible: page.network.channel104Supported
                Layout.fillWidth: !page.network.serverSupported || !page.wide
                Layout.preferredWidth: page.network.serverSupported && page.wide ? Math.max(300, (page.width - 22) / 3.75) : page.width
                Layout.fillHeight: true
                Layout.minimumHeight: Math.max(page.wide ? 0 : 260, clientColumn.implicitHeight); Layout.preferredHeight: 1
                color: page.colors.surface; radius: 10; border.color: page.colors.edge
                ColumnLayout {
                    id: clientColumn
                    anchors.fill: parent
                    spacing: 0
                    PanelHeader {
                        id: clientHeader; objectName: "grp_network_104_header"
                        Layout.preferredHeight: page.f.directLink && page.wide && page.network.serverSupported
                            ? Math.max(implicitHeight, serverHeader.implicitHeight) : implicitHeight
                        title: page.masterMatch ? "104 主站对点接收" : "104 主站"; subtitle: page.masterMatch ? "连接主站对点模块，接收初始化和测试点位" : "连接通信网关机 / 远动机，接收遥信与遥测"; imageSource: page.colors.dark ? "qrc:/qml/assets/networktransferdark.svg" : "qrc:/qml/assets/networktransfer.svg"
                        z: protocol.expanded ? 2 : 0
                        actions: [
                            Action {
                                id: clientCleanup
                                objectName: "btn_network_cleanup_104"
                                visible: !page.network.serverSupported && page.network.recoveryPending
                                enabled: page.network.canOperate && page.network.ready && !page.network.busy
                                    && !page.network.activeServer && !page.network.active104 && !page.network.preview
                                Layout.preferredWidth: visible ? 34 : 0; Layout.preferredHeight: 34
                                implicitWidth: 34; implicitHeight: 34
                                leftPadding: 5; rightPadding: 5; topPadding: 5; bottomPadding: 5
                                flat: true; display: AbstractButton.IconOnly
                                icon.source: "qrc:/qml/assets/networkcleanup.svg"
                                icon.width: 18; icon.height: 18
                                Accessible.name: "清理临时网络配置"
                                ToolTip.visible: hovered; ToolTip.text: Accessible.name; ToolTip.delay: 350
                                onClicked: page.network.restoreNetwork()
                            },
                            Action {
                                id: protocol
                                objectName: "btn_network_protocol"
                                property bool expanded: false
                                Layout.preferredWidth: 34; Layout.preferredHeight: 34
                                implicitWidth: 34; implicitHeight: 34
                                leftPadding: 5; rightPadding: 5; topPadding: 5; bottomPadding: 5
                                display: AbstractButton.IconOnly
                                icon.source: "qrc:/qml/assets/settings.svg"
                                icon.width: 19; icon.height: 19
                                Accessible.name: "104 协议配置"
                                ToolTip.visible: hovered
                                ToolTip.text: "协议配置"
                                ToolTip.delay: 350
                                onClicked: expanded = !expanded
                                background: Rectangle {
                                    radius: 6
                                    color: protocol.hovered || protocol.expanded ? page.colors.themeColor("#164b8b", "#edf4ff", "#1c2b3f") : "transparent"
                                }
                            }
                        ]
                        Rectangle {
                            objectName: "popup_network_104_protocol"
                            anchors.top: parent.bottom
                            anchors.topMargin: -8
                            anchors.right: parent.right
                            anchors.rightMargin: 20
                            width: Math.min(400, clientHeader.width - 24)
                            height: protocolContent.implicitHeight + 32
                            visible: protocol.expanded
                            color: page.colors.surface; radius: 8; border.color: page.colors.edge
                            ColumnLayout {
                                id: protocolContent
                                anchors.fill: parent; anchors.margins: 16; spacing: 12
                                Label { text: "协议配置"; font.pixelSize: 16; font.bold: true; color: page.colors.ink }
                                GridLayout {
                                    enabled: page.edit104
                                    Layout.fillWidth: true
                                    columns: 2; columnSpacing: 12; rowSpacing: 12
                                    Entry { objectName: "grp_network_104_port"; label: page.masterMatch ? "主站对点模块端口" : "104 服务端口"; field: "port104"; numeric: true }
                                    Entry {
                                        objectName: "grp_network_104_asdu"
                                        label: "公共地址（CA）"; field: "asdu"; numeric: true
                                        helpText: page.masterMatch ? "公共地址（CA）应与主站对点模块发送的测试数据一致。" : "公共地址（CA）应与对端设备配置一致。"
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Label { text: "公共地址（CA）长度"; color: page.colors.muted }
                                        NetCombo {
                                            objectName: "cmb_network_ca_length"
                                            Layout.fillWidth: true
                                            model: ["1 字节", "2 字节"]
                                            currentIndex: page.f.commonAddressSize - 1
                                            Accessible.name: "公共地址（CA）长度"
                                            ToolTip.visible: hovered || activeFocus
                                            ToolTip.text: "应与对端一致；1 字节时公共地址为 1–254。"
                                            ToolTip.delay: 350
                                            onActivated: page.network.setField("commonAddressSize", currentIndex + 1)
                                        }
                                    }
                                    Entry {
                                        objectName: "grp_network_104_ioa_offset"
                                        visible: page.masterMatch
                                        label: "接收 IOA 偏移"; field: "receiveIoaOffset"
                                        helpText: "匹配地址 = 报文 IOA + 偏移。点表地址比报文大 1 时填 1。"
                                    }
                                    Entry { objectName: "grp_network_104_timeout"; visible: !page.masterMatch; label: "命令确认超时（ms）"; field: "timeout"; numeric: true }
                                    ColumnLayout {
                                        visible: !page.masterMatch
                                        Label { text: "命令格式"; color: page.colors.muted }
                                        NetCombo {
                                            Layout.fillWidth: true
                                            model: ["标准", "南瑞", "旧私有格式"]
                                            currentIndex: page.f.format
                                            onActivated: page.network.setField("format", currentIndex)
                                        }
                                    }
                                    Label {
                                        objectName: "lbl_network_104_timeout_help"
                                        visible: !page.masterMatch
                                        Layout.columnSpan: 2; Layout.fillWidth: true
                                        text: "仅用于遥控/遥调的命令确认，不影响连接或点值转发。"
                                        color: page.colors.muted; wrapMode: Text.Wrap
                                    }
                                    Label { Layout.columnSpan: 2; text: "传送原因长度：2 字节"; color: page.colors.muted }
                                }
                            }
                        }
                        Shortcut {
                            sequence: "Escape"
                            enabled: page.visible && protocol.expanded
                            onActivated: protocol.expanded = false
                        }
                    }
                    Divider {}
                    ScrollView {
                        id: clientScroll
                        objectName: "scv_network_client"
                        implicitWidth: 0; implicitHeight: 0
                        Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 0
                        contentWidth: availableWidth; contentHeight: clientBody.height
                        clip: true
                        ScrollBar.vertical: Ui.ScrollBar { colors: page.colors }
                        ColumnLayout {
                            id: clientBody
                            width: clientScroll.availableWidth
                            height: Math.max(implicitHeight, clientScroll.availableHeight)
                            spacing: 0
                            ColumnLayout {
                                Layout.fillWidth: true; Layout.leftMargin: 24; Layout.rightMargin: 24
                                Layout.topMargin: 18; spacing: 10
                                enabled: page.edit104
                                Label { text: "网络设置"; font.pixelSize: 16; font.bold: true; color: page.colors.ink }
                                GridLayout {
                                    Layout.fillWidth: true; columns: 2; columnSpacing: 12; rowSpacing: 8
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Label { text: "本机网卡"; color: page.colors.muted }
                                        CardSelect { objectName: "cmb_network_client_card"; field: "clientCard" }
                                    }
                                    Entry { label: "本机 IP"; field: "clientIp" }
                                }
                                SectionToggle { id: clientAdvanced; objectName: "btn_network_client_advanced"; text: "子网掩码与网关"; secondary: true }
                                GridLayout {
                                    visible: clientAdvanced.expanded
                                    Layout.fillWidth: true; columns: 2; columnSpacing: 12; rowSpacing: 8
                                    Entry { label: "子网掩码"; field: "clientMask" }
                                    Entry { label: "默认网关（选填）"; field: "clientGateway"; optional: true }
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true; Layout.margins: 24; spacing: 8
                                Layout.topMargin: 18
                                RowLayout {
                                    Label { objectName: "lbl_network_104_addresses"; text: page.remoteRole + "地址"; font.pixelSize: 16; font.bold: true; color: page.colors.ink }
                                    Item { Layout.fillWidth: true }
                                }
                                GridLayout {
                                    objectName: "grid_network_channels"
                                    Layout.fillWidth: true
                                    columns: page.network.serverSupported ? 1 : page.width >= 1100 ? 4 : page.width >= 650 ? 2 : 1
                                    columnSpacing: 20; rowSpacing: page.width >= 1552 ? 23 : 18
                                    Repeater {
                                        model: page.network.channelCount
                                        delegate: ColumnLayout {
                                            required property int index
                                            readonly property var channel: page.network.channels[index]
                                            visible: page.network.max104Channels === 1 || channel.enabled
                                            Layout.fillWidth: true; spacing: 4
                                            RowLayout {
                                                Ui.CheckBox { colors: page.colors;
                                                    objectName: "chk_network_104_" + index
                                                    implicitHeight: 30
                                                    text: page.channelRole + " " + (index + 1)
                                                    enabled: page.edit104
                                                    checked: channel.enabled
                                                    onClicked: page.network.setChannel(index, checked, channel.ip)
                                                }
                                                Item { Layout.fillWidth: true }
                                                Label { text: channel.status; color: channel.status === "已连接" ? page.colors.accent : page.colors.muted }
                                                Action {
                                                    id: removeChannel
                                                    objectName: "btn_network_remove_channel_" + index
                                                    visible: page.network.max104Channels > 1
                                                    enabled: page.edit104 && !page.network.activeServer && page.network.channelCount > 1
                                                    Layout.preferredWidth: 28; Layout.preferredHeight: 28
                                                    implicitWidth: 28; implicitHeight: 28
                                                    leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                                                    display: AbstractButton.IconOnly
                                                    icon.source: "qrc:/qml/assets/windowclose.svg"
                                                    icon.width: 18; icon.height: 18
                                                    icon.color: page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c")
                                                    Accessible.name: "删除" + page.channelRole + " " + (index + 1)
                                                    ToolTip.visible: hovered
                                                    ToolTip.text: page.network.channelCount > 1 ? Accessible.name : "至少保留 1 个 104 通道"
                                                    ToolTip.delay: 350
                                                    onClicked: page.network.removeChannel(index)
                                                    background: Rectangle {
                                                        radius: 5
                                                        color: removeChannel.down ? page.colors.themeColor("#4b3d37", "#fbe7e9", "#432934") : removeChannel.hovered ? page.colors.themeColor("#4b253c", "#fff0f2", "#382029") : "transparent"
                                                    }
                                                }
                                            }
                                            NetInput {
                                                id: channelInput
                                                objectName: "le_network_104_" + index
                                                Layout.fillWidth: true
                                                // Observable guards keep the state-layer decision current after loading, locking, and retrying.
                                                enabled: page.network.ready && page.network.canOperate && !page.network.busy
                                                    && !page.network.parametersFrozen && !page.network.startupInProgress && !page.network.preview
                                                    && channel.enabled && (page.edit104 || page.network.editingFailedConfiguration)
                                                    && page.network.canEditChannel(index)
                                                addressKind: "104"
                                                configuredAddress: channel.ip
                                                placeholderText: page.masterMatch ? "填写主站对点模块 IP 地址" : "填写对端 104 服务 IP"
                                                selectByMouse: true
                                                onTextEdited: page.network.setChannelDraft(index, channel.enabled, text)
                                                onEditingFinished: {
                                                    if (draftPending) page.network.setChannel(index, channel.enabled, text)
                                                    draftPending = false; editedLength = -1
                                                }
                                            }
                                        }
                                    }
                                }
                                AddAction {
                                    objectName: "btn_network_add_channel"
                                    visible: page.network.max104Channels > 1 && page.network.channels.slice(0, page.network.max104Channels).some(channel => !channel.enabled)
                                    text: "添加 104 通道"
                                    enabled: page.edit104 && page.network.max104Channels > 1 && page.enabledChannels.length < page.network.max104Channels
                                    onClicked: page.network.addChannel()
                                }
                                ColumnLayout {
                                    objectName: "grp_network_active"
                                    Layout.fillWidth: true; spacing: 8
                                    visible: page.network.max104Channels > 1 && page.enabledChannels.length > 1
                                    Label {
                                        objectName: "lbl_network_active_role"
                                        Layout.fillWidth: true
                                        text: "当前对点通道"
                                        color: page.colors.muted; wrapMode: Text.Wrap
                                    }
                                    NetCombo {
                                        objectName: "cmb_network_active"
                                        requiredSelection: true
                                        Layout.maximumWidth: page.network.serverSupported ? page.width : 400
                                        Layout.fillWidth: true; enabled: page.edit104
                                        model: page.network.channels.slice(0, page.network.max104Channels).map((channel, i) => ({title: page.channelRole + " " + (i + 1), channel: i, enabled: channel.enabled})).filter(channel => channel.enabled)
                                        textRole: "title"; valueRole: "channel"
                                        currentIndex: model.findIndex(channel => channel.channel === page.f.activeChannel)
                                        onActivated: page.network.setField("activeChannel", currentValue)
                                    }
                                }
                                Label {
                                    objectName: "lbl_network_104_channel_scope"
                                    Layout.fillWidth: true
                                    text: "填写" + page.remoteRole + "的 IP。"
                                    color: page.colors.muted; wrapMode: Text.Wrap
                                }
                            }
                            Item { Layout.fillHeight: true; Layout.minimumHeight: 12 }
                        }
                    }

                }
            }
            Rectangle {
                id: serverCard
                objectName: "card_network_server"
                visible: page.network.serverSupported
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.minimumHeight: Math.max(page.wide ? 0 : 260, serverColumn.implicitHeight); Layout.preferredHeight: 1
                color: page.colors.surface; radius: 10; border.color: page.colors.edge
                ColumnLayout {
                    id: serverColumn
                    anchors.fill: parent
                    spacing: 0
                    PanelHeader {
                        id: serverHeader
                        Layout.preferredHeight: page.f.directLink && page.wide && page.network.channel104Supported
                            ? Math.max(implicitHeight, clientHeader.implicitHeight) : implicitHeight
                        title: "61850 服务端"; subtitle: "模拟 IED，向接收设备提供数据"; imageSource: page.colors.dark ? "qrc:/qml/assets/networkserverdark.svg" : "qrc:/qml/assets/networkserver.svg"
                    }
                    Divider {}
                    ScrollView {
                        id: serverScroll
                        objectName: "scv_network_server"
                        implicitWidth: 0; implicitHeight: 0
                        Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 0
                        contentWidth: availableWidth; contentHeight: serverGrid.height
                        clip: true
                        ScrollBar.vertical: Ui.ScrollBar { colors: page.colors }
                        GridLayout {
                            width: serverScroll.availableWidth
                            height: Math.max(implicitHeight, serverScroll.availableHeight)
                            id: serverGrid
                            columns: serverCard.width >= 700 ? 3 : 1
                            columnSpacing: 0; rowSpacing: 0
                            ColumnLayout {
                                Layout.fillWidth: true; Layout.fillHeight: true
                                Layout.preferredWidth: serverCard.width >= 700 ? (serverGrid.width - 1) / 2.1 : serverGrid.width
                                Layout.maximumWidth: serverCard.width >= 700 ? (serverGrid.width - 1) / 2.1 : -1
                                spacing: 0
                                ColumnLayout {
                                    Layout.fillWidth: true; Layout.fillHeight: false; Layout.margins: 24
                                    Layout.topMargin: 16; Layout.bottomMargin: 16; spacing: 8
                                    Layout.alignment: Qt.AlignTop
                                    SectionHeading {
                                        objectName: "grp_network_local_heading"
                                        visible: !page.f.directLink
                                        title: "本机网络"
                                        Rectangle {
                                            implicitWidth: 102; implicitHeight: 34; radius: 6
                                            color: page.colors.themeColor("#1a315f", "#f7f9fc", "#151c23")
                                            Row {
                                                anchors.centerIn: parent
                                                Action { objectName: "btn_network_single"; implicitWidth: 48; implicitHeight: 28; leftPadding: 6; rightPadding: 6; topPadding: 4; bottomPadding: 4; text: "单网"; flat: true; checkable: true; checked: !page.f.dual; enabled: page.editServer; onClicked: page.network.setField("dual", false) }
                                                Action { objectName: "btn_network_dual"; implicitWidth: 48; implicitHeight: 28; leftPadding: 6; rightPadding: 6; topPadding: 4; bottomPadding: 4; text: "双网"; flat: true; checkable: true; checked: page.f.dual; enabled: page.editServer && !page.f.directLink; onClicked: page.network.setField("dual", true) }
                                            }
                                        }
                                    }
                                    GridLayout {
                                        visible: !page.f.directLink
                                        Layout.fillWidth: true; columns: serverCard.width >= 700 ? 2 : 1; columnSpacing: 14; rowSpacing: 12
                                        ColumnLayout {
                                            Layout.fillWidth: true; Layout.preferredWidth: 1; enabled: page.editServer
                                            Label { text: "服务网卡 A"; color: page.colors.muted }
                                            CardSelect { objectName: "cmb_network_card_a"; field: "netcard"; implicitWidth: 100 }
                                        }
                                        Entry { enabled: page.editServer; label: "服务 IP A"; field: "ip"; Layout.preferredWidth: 1 }
                                        ColumnLayout {
                                            Layout.fillWidth: true; Layout.preferredWidth: 1; visible: page.f.dual; enabled: page.editServer
                                            Label { text: "服务网卡 B"; color: page.colors.muted }
                                            CardSelect { objectName: "cmb_network_card_b"; field: "netcardB"; implicitWidth: 100 }
                                        }
                                        Entry { visible: page.f.dual; enabled: page.editServer; label: "服务 IP B"; field: "ipB"; Layout.preferredWidth: 1 }
                                    }
                                    Label { visible: !page.f.directLink; Layout.fillWidth: true; text: "选择 61850 专用网卡并填写服务 IP；不得与 104 使用同一网卡。"; color: page.colors.muted; wrapMode: Text.Wrap }
                                    Divider { visible: !page.f.directLink }
                                    RowLayout {
                                        Layout.fillWidth: true; Layout.topMargin: page.f.directLink ? 0 : 4
                                        SectionToggle {
                                            id: details; objectName: "btn_network_ieds"
                                            implicitHeight: page.f.directLink ? 34 : Math.max(28, contentItem.implicitHeight)
                                            Binding { target: details; property: "topPadding"; value: 0; when: page.f.directLink }
                                            Binding { target: details; property: "bottomPadding"; value: 0; when: page.f.directLink }
                                            text: "模拟 IED · " + (page.f.dual ? "双网" : "单网")
                                            contentItem: RowLayout {
                                                spacing: 8
                                                Label {
                                                    text: details.text; color: page.colors.ink
                                                    font.pixelSize: 16; font.bold: true
                                                    Layout.minimumWidth: 0; elide: Text.ElideRight
                                                }
                                                Label {
                                                    id: iedCount; objectName: "lbl_network_ied_count"
                                                    text: page.f.selectedCount + " 台"
                                                    color: page.colors.muted; font.pixelSize: 13
                                                    Accessible.description: "已选 " + page.f.selectedCount + " / " + page.network.iedCount + " 台 IED"
                                                    ToolTip.visible: iedCountHover.hovered
                                                    ToolTip.text: Accessible.description
                                                    HoverHandler { id: iedCountHover }
                                                }
                                                Item { Layout.fillWidth: true }
                                                Image {
                                                    source: page.colors.dark ? "qrc:/qml/assets/chevrondowndark.svg" : "qrc:/qml/assets/chevrondown.svg"
                                                    Layout.preferredWidth: 12; Layout.preferredHeight: 8
                                                    sourceSize: Qt.size(24, 16); rotation: details.expanded ? 180 : 0
                                                }
                                            }
                                        }
                                        Action {
                                            id: restoreIeds; objectName: "btn_network_restore_ieds"
                                            text: "恢复工程范围"; flat: true; implicitHeight: 32; font.pixelSize: 12
                                            visible: page.f.selectedCount === 0 && page.network.iedCount > 0
                                            enabled: page.editServer
                                            onClicked: page.network.toggleAllIeds()
                                        }
                                    }
                                    ColumnLayout {
                                        visible: details.expanded
                                        Layout.fillWidth: true; spacing: 8
                                        RowLayout {
                                            NetInput {
                                                id: iedSearch; objectName: "le_network_ied_search"
                                                onTextChanged: iedSearchDelay.restart()
                                                Layout.fillWidth: true; placeholderText: "搜索 IED 或 IP"
                                            }
                                            Ui.CheckBox {
                                                objectName: "btn_network_ied_all"
                                                colors: page.colors
                                                Layout.preferredWidth: 34; Layout.preferredHeight: 34
                                                implicitWidth: 34; implicitHeight: 34; padding: 7
                                                enabled: page.editServer && page.network.iedCount > 0
                                                checkState: page.f.selectedCount === 0 ? Qt.Unchecked
                                                    : page.f.selectedCount === page.network.iedCount ? Qt.Checked : Qt.PartiallyChecked
                                                nextCheckState: function() { return checkState === Qt.Checked ? Qt.Unchecked : Qt.Checked }
                                                Accessible.name: checkState === Qt.Checked ? "取消全部 IED" : "全选 IED"
                                                Accessible.description: "对全部已导入 IED 操作，不受搜索筛选影响"
                                                ToolTip.visible: hovered; ToolTip.text: Accessible.name; ToolTip.delay: 350
                                                contentItem: Item {}
                                                background: Rectangle {
                                                    radius: 6
                                                    color: parent.down || parent.hovered ? (page.colors.themeColor("#164b8b", "#edf4ff", "#1c2b3f")) : "transparent"
                                                }
                                                onClicked: page.network.toggleAllIeds()
                                            }
                                        }
                                        RowLayout {
                                            visible: page.f.dual
                                            Layout.fillWidth: true; Layout.leftMargin: 4; Layout.rightMargin: 20
                                            spacing: 8
                                            Item { Layout.preferredWidth: 28 }
                                            Label { Layout.preferredWidth: iedList.nameColumnWidth; text: "IED"; color: page.colors.muted; font.pixelSize: 13; font.bold: true }
                                            Label { Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.minimumWidth: 0; text: "A 网地址"; color: page.colors.muted; font.pixelSize: 13; font.bold: true }
                                            Label { Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.minimumWidth: 0; text: "B 网地址"; color: page.colors.muted; font.pixelSize: 13; font.bold: true }
                                        }
                                        ListView {
                                            id: iedList; objectName: "lsv_network_ieds"
                                            readonly property real nameColumnWidth: Math.min(page.f.dual ? 88 : 104,
                                                Math.max(0, width - 16) * (page.f.dual ? 0.18 : 0.24))
                                            Layout.fillWidth: true; Layout.preferredHeight: Math.min(240, contentHeight); clip: true
                                            visible: count > 0
                                            model: page.network.iedModel
                                            ScrollBar.vertical: Ui.ScrollBar { colors: page.colors }
                                            delegate: Ui.CheckBox {
                                                id: iedControl
                                                colors: page.colors
                                                required property string iedName
                                                required property string ip
                                                required property string ipB
                                                required property bool selected
                                                required property int sourceIndex
                                                objectName: "chk_network_ied_" + sourceIndex
                                                width: Math.max(0, ListView.view.width - 16)
                                                enabled: page.editServer
                                                text: iedName + " A 网 " + (ip || "—") + (page.f.dual ? " B 网 " + (ipB || "—") : "")
                                                checked: selected
                                                onClicked: page.network.selectIed(iedName, checked)
                                                contentItem: RowLayout {
                                                    spacing: 8
                                                    Item { Layout.preferredWidth: iedControl.indicator.width + iedControl.spacing }
                                                    Label {
                                                        Layout.preferredWidth: iedList.nameColumnWidth
                                                        Layout.minimumWidth: 0
                                                        text: iedControl.iedName; textFormat: Text.PlainText
                                                        color: page.colors.ink; font.pixelSize: 13; wrapMode: Text.WrapAnywhere
                                                    }
                                                    Label {
                                                        objectName: "lbl_network_ied_a_" + iedControl.sourceIndex
                                                        Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.minimumWidth: 0
                                                        text: page.f.dual ? (iedControl.ip || "—") : "A 网 " + (iedControl.ip || "—")
                                                        color: page.colors.muted; font.pixelSize: page.f.dual ? 13 : 12; wrapMode: Text.WrapAnywhere
                                                    }
                                                    Label {
                                                        objectName: "lbl_network_ied_b_" + iedControl.sourceIndex
                                                        Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.minimumWidth: 0
                                                        visible: page.f.dual; text: iedControl.ipB || "—"
                                                        color: page.colors.muted; font.pixelSize: 13; wrapMode: Text.WrapAnywhere
                                                    }
                                                }
                                            }
                                        }
                                        Label {
                                            objectName: "lbl_network_ied_empty"
                                            Layout.fillWidth: true; visible: iedList.count === 0
                                            text: page.network.iedCount === 0 ? "当前工程没有 IED，请先导入 SCD。" : "没有匹配的 IED，请调整搜索条件。"
                                            color: page.colors.muted; wrapMode: Text.Wrap
                                        }
                                    }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true; Layout.margins: 24; Layout.topMargin: 0; Layout.bottomMargin: 16; spacing: 8
                                    SectionToggle { id: serverProtocol; objectName: "btn_network_server_protocol"; text: "协议参数 · MMS 102" }
                                    GridLayout {
                                        visible: serverProtocol.expanded
                                        Layout.fillWidth: true; columns: serverCard.width >= 700 ? 2 : 1; columnSpacing: 12
                                        ColumnLayout {
                                            Layout.fillWidth: true; Layout.preferredWidth: 1
                                            Label { text: "MMS 端口（固定）"; color: page.colors.muted }
                                            Ui.Field {
                                                objectName: "le_network_port"; colors: page.colors
                                                compact: true; implicitHeight: 34
                                                Layout.fillWidth: true; text: String(page.f.port)
                                                readOnly: true
                                            }
                                        }
                                        Entry { visible: !page.f.directLink; label: "子网掩码 A"; field: "mask"; enabled: page.editServer; Layout.preferredWidth: 1 }
                                        Entry { visible: page.f.dual; label: "子网掩码 B"; field: "maskB"; enabled: page.editServer; Layout.preferredWidth: 1 }
                                    }
                                }
                                Divider { visible: !page.f.directLink }
                                ColumnLayout {
                                    objectName: "grp_network_sntp"
                                    visible: !page.f.directLink
                                    Layout.fillWidth: true; Layout.fillHeight: false; Layout.margins: 24
                                    Layout.topMargin: 16; Layout.bottomMargin: 16; spacing: 8
                                    SectionToggle {
                                        id: sntpSettings; objectName: "btn_network_sntp"
                                        expanded: page.network.projectMode === "station_remote_check"
                                        text: "对时设置 · " + (page.f.sync ? (page.f.sntpIp || "待填写地址") : "未启用")
                                    }
                                    ColumnLayout {
                                        objectName: "grp_network_sntp_details"
                                        Layout.fillWidth: true; spacing: 8
                                        visible: sntpSettings.expanded
                                        RowLayout {
                                            Label { text: "随服务端启动对时"; color: page.colors.muted }
                                            Item { Layout.fillWidth: true }
                                            Ui.CheckBox { objectName: "chk_network_sntp"; colors: page.colors; text: "启用"; enabled: page.editServer; checked: page.f.sync; onClicked: page.network.setField("sync", checked) }
                                        }
                                        GridLayout {
                                            Layout.fillWidth: true; columns: 2; columnSpacing: 12
                                            enabled: page.editServer && page.f.sync
                                            Entry { Layout.preferredWidth: 1; Layout.alignment: Qt.AlignTop; label: "对时 IP"; field: "sntpIp" }
                                            ColumnLayout { Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.alignment: Qt.AlignTop; Label { text: "对时网卡"; color: page.colors.muted } CardSelect { field: "sntpCard" } }
                                        }
                                        Label { Layout.fillWidth: true; text: page.network.timeSyncStatus; color: page.colors.muted; wrapMode: Text.Wrap }
                                    }
                                }
                                Item { Layout.fillHeight: true }
                            }
                            Rectangle { visible: serverCard.width >= 700; Layout.preferredWidth: 1; Layout.fillHeight: true; color: page.colors.edge }
                            ColumnLayout {
                                Layout.fillWidth: true; Layout.preferredWidth: serverCard.width >= 700 ? (serverGrid.width - 1) * 1.1 / 2.1 - 48 : serverGrid.width - 48; Layout.alignment: Qt.AlignTop; Layout.margins: 24; Layout.minimumWidth: 0
                                Layout.topMargin: 16; spacing: 8
                                SectionHeading {
                                    title: "接入方案配置"
                                    Label { text: page.receiverRows.length + " 台"; font.pixelSize: 13; color: page.colors.muted }
                                }
                                GridLayout {
                                    objectName: "grp_network_access_heading"
                                    Layout.fillWidth: true
                                    columns: width >= 350 ? 2 : 1
                                    columnSpacing: 0; rowSpacing: 4
                                    RowLayout {
                                        Layout.fillWidth: true; Layout.alignment: Qt.AlignVCenter
                                        Label { text: "接入方式"; color: page.colors.muted; font.pixelSize: 13 }
                                        Action {
                                            id: refreshCards
                                            objectName: "btn_network_refresh"
                                            Layout.preferredWidth: 34; Layout.preferredHeight: 34
                                            implicitWidth: 34; implicitHeight: 34
                                            leftPadding: 5; rightPadding: 5; topPadding: 7; bottomPadding: 3
                                            flat: true; display: AbstractButton.IconOnly
                                            icon.width: 20; icon.height: 20
                                            icon.source: "qrc:/qml/assets/networkrefresh.svg"
                                            Accessible.name: "刷新网卡"
                                            ToolTip.visible: hovered; ToolTip.text: Accessible.name; ToolTip.delay: 350
                                            enabled: page.editServer
                                            onClicked: page.network.refreshInterfaces()
                                            background: Rectangle {
                                                radius: 6
                                                color: refreshCards.down || refreshCards.hovered
                                                    ? (page.colors.themeColor("#164b8b", "#edf4ff", "#1c2b3f")) : "transparent"
                                            }
                                        }
                                        Action {
                                            id: cleanupNetwork
                                            objectName: "btn_network_cleanup"
                                            visible: page.network.recoveryPending
                                            Layout.preferredWidth: 34; Layout.preferredHeight: 34
                                            implicitWidth: 34; implicitHeight: 34
                                            leftPadding: 5; rightPadding: 5; topPadding: 5; bottomPadding: 5
                                            flat: true; display: AbstractButton.IconOnly
                                            icon.source: "qrc:/qml/assets/networkcleanup.svg"
                                            icon.width: 20; icon.height: 20
                                            Accessible.name: "清理临时网络配置"
                                            ToolTip.visible: hovered; ToolTip.text: Accessible.name; ToolTip.delay: 350
                                            enabled: page.network.canOperate && page.network.ready && !page.network.busy
                                                && !page.network.activeServer && !page.network.active104 && !page.network.preview
                                            onClicked: page.network.restoreNetwork()
                                            background: Rectangle {
                                                radius: 6
                                                color: cleanupNetwork.down || cleanupNetwork.hovered
                                                    ? (page.colors.themeColor("#164b8b", "#edf4ff", "#1c2b3f")) : "transparent"
                                            }
                                        }
                                        Item { Layout.fillWidth: true }
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true; Layout.alignment: Qt.AlignVCenter
                                        visible: page.f.directLinkSupported && (!page.f.dual || page.f.directLink)
                                        Item { Layout.fillWidth: true }
                                        Action {
                                            objectName: "btn_network_access_switch"
                                            text: "交换机接入"; flat: true; checkable: true
                                            checked: !page.f.directLink; enabled: page.editServer
                                            onClicked: page.network.setField("directLink", false)
                                        }
                                        Action {
                                            objectName: "btn_network_access_direct"
                                            text: "多网卡直连"; flat: true; checkable: true
                                            checked: page.f.directLink; enabled: page.editServer && !page.f.dual
                                            onClicked: page.network.setField("directLink", true)
                                        }
                                    }
                                }
                                Label {
                                    visible: page.f.directLink
                                    Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.muted; font.pixelSize: 12
                                    text: "每台启用设备使用不同网卡，并填写该网卡的本机 IP 和子网掩码；第一个启用设备的网卡承载 IED 服务地址。直连时不启用 SNTP；若需双网，请先切回交换机接入。"
                                }
                                Repeater {
                                    model: page.receiverRows.length
                                    delegate: Rectangle {
                                        required property int index
                                        readonly property var receiver: page.receiverRows[index]
                                        Layout.fillWidth: true
                                        implicitHeight: receiverFields.implicitHeight + 20
                                        color: page.colors.themeColor("#1a315f", "#f6f8fb", "#151c23"); radius: 7; border.color: page.colors.edge
                                        ColumnLayout {
                                            id: receiverFields
                                            anchors.fill: parent; anchors.margins: 10; spacing: 6
                                            RowLayout {
                                                Ui.CheckBox { colors: page.colors; text: "设备 " + (index + 1); enabled: page.editServer; checked: receiver.enabled; onClicked: page.network.setReceiver(index, "enabled", String(checked)) }
                                                Item { Layout.fillWidth: true }
                                                Action {
                                                    id: removeReceiver
                                                    objectName: "btn_network_remove_receiver_" + index
                                                    Layout.preferredWidth: 28; Layout.preferredHeight: 28
                                                    implicitWidth: 28; implicitHeight: 28; padding: 0
                                                    Accessible.name: "删除接收设备 " + (index + 1)
                                                    ToolTip.visible: hovered; ToolTip.text: Accessible.name
                                                    enabled: page.editServer
                                                    onClicked: page.network.removeReceiver(index)
                                                    contentItem: Item {
                                                        Shape {
                                                            anchors.centerIn: parent; width: 18; height: 18
                                                            ShapePath {
                                                                strokeColor: page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c")
                                                                strokeWidth: 1.8; capStyle: ShapePath.RoundCap; fillColor: "transparent"
                                                                startX: 4; startY: 4
                                                                PathLine { x: 14; y: 14 }
                                                                PathMove { x: 14; y: 4 }
                                                                PathLine { x: 4; y: 14 }
                                                            }
                                                        }
                                                    }
                                                    background: Rectangle {
                                                        radius: 5
                                                        color: removeReceiver.down ? (page.colors.themeColor("#4b3d37", "#fbe7e9", "#432934")) : removeReceiver.hovered ? (page.colors.themeColor("#4b253c", "#fff0f2", "#382029")) : "transparent"
                                                    }
                                                }
                                            }
                                            GridLayout {
                                                Layout.fillWidth: true
                                                columns: 2
                                                columnSpacing: 12; rowSpacing: 6
                                                enabled: page.editServer && receiver.enabled
                                                ColumnLayout {
                                                    Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.columnSpan: page.f.dual ? 2 : 1
                                                    Label { text: "设备类型"; color: page.colors.muted; font.pixelSize: 13 }
                                                    NetCombo { objectName: "cmb_network_receiver_type_" + index; onCard: true; Layout.fillWidth: true; implicitWidth: 100; model: ["通信网关机 / 远动机", "监控后台"]; currentIndex: receiver.role === "backend" ? 1 : 0; onActivated: function(selectedIndex) { page.network.setReceiver(index, "role", selectedIndex === 0 ? "remote" : "backend") } }
                                                }
                                                ColumnLayout {
                                                    Layout.fillWidth: true; Layout.preferredWidth: 1
                                                    Label { text: page.f.dual ? "A 网设备 IP" : "设备 IP"; color: page.colors.muted; font.pixelSize: 13 }
                                                    NetInput {
                                                        id: receiverInputA
                                                        objectName: "le_network_receiver_a_" + index
                                                        onCard: true
                                                        Layout.fillWidth: true; implicitWidth: 100
                                                        addressKind: "receiver"
                                                        configuredAddress: receiver.ip
                                                        placeholderText: "填写接收设备 IP"
                                                        onTextEdited: page.network.setReceiverDraft(index, "ip", text)
                                                        onEditingFinished: {
                                                            if (draftPending) page.network.setReceiver(index, "ip", text)
                                                            draftPending = false; editedLength = -1
                                                        }
                                                    }
                                                }
                                                ColumnLayout {
                                                    Layout.fillWidth: true; Layout.preferredWidth: 1
                                                    visible: page.f.dual
                                                    Label { text: "B 网设备 IP"; color: page.colors.muted; font.pixelSize: 13 }
                                                    NetInput {
                                                        id: receiverInputB
                                                        objectName: "le_network_receiver_b_" + index
                                                        onCard: true
                                                        Layout.fillWidth: true; implicitWidth: 100
                                                        addressKind: "receiver"
                                                        configuredAddress: receiver.ipB
                                                        placeholderText: "填写 B 网设备 IP"
                                                        onTextEdited: page.network.setReceiverDraft(index, "ipB", text)
                                                        onEditingFinished: {
                                                            if (draftPending) page.network.setReceiver(index, "ipB", text)
                                                            draftPending = false; editedLength = -1
                                                        }
                                                    }
                                                }
                                                ColumnLayout {
                                                    Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.columnSpan: 2
                                                    visible: page.f.directLink && page.f.directLinkSupported
                                                    Label { text: "直连网卡"; color: page.colors.muted; font.pixelSize: 13 }
                                                    InterfaceCombo {
                                                        objectName: "cmb_network_receiver_card_" + index
                                                        onCard: true; Layout.fillWidth: true; implicitWidth: 100
                                                        requiredSelection: true
                                                        selectedName: receiver.directInterface || ""
                                                        displayText: currentIndex >= 0 ? currentText : (receiver.directInterface || "请选择网卡")
                                                        onActivated: function(selectedIndex) {
                                                            const cards = page.interfaceRows
                                                            if (selectedIndex >= 0 && selectedIndex < cards.length)
                                                                page.network.setReceiver(index, "directInterface", cards[selectedIndex].name)
                                                        }
                                                    }
                                                }
                                                ColumnLayout {
                                                    Layout.fillWidth: true; Layout.preferredWidth: 1
                                                    visible: page.f.directLink && page.f.directLinkSupported
                                                    Label { text: "本机 IP"; color: page.colors.muted; font.pixelSize: 13 }
                                                    NetInput {
                                                        objectName: "le_network_receiver_localIp_" + index
                                                        onCard: true; Layout.fillWidth: true; implicitWidth: 100
                                                        addressKind: "ip"; configuredAddress: receiver.localIp || ""
                                                        placeholderText: "填写本机 IP"
                                                        onTextEdited: page.network.setReceiverDraft(index, "localIp", text)
                                                        onEditingFinished: {
                                                            if (draftPending) page.network.setReceiver(index, "localIp", text)
                                                            draftPending = false; editedLength = -1
                                                        }
                                                    }
                                                }
                                                ColumnLayout {
                                                    Layout.fillWidth: true; Layout.preferredWidth: 1
                                                    visible: page.f.directLink && page.f.directLinkSupported
                                                    Label { text: "子网掩码"; color: page.colors.muted; font.pixelSize: 13 }
                                                    NetInput {
                                                        objectName: "le_network_receiver_localMask_" + index
                                                        onCard: true; Layout.fillWidth: true; implicitWidth: 100
                                                        addressKind: "mask"; configuredAddress: receiver.localMask || ""
                                                        placeholderText: "填写子网掩码"
                                                        onTextEdited: page.network.setReceiverDraft(index, "localMask", text)
                                                        onEditingFinished: {
                                                            if (draftPending) page.network.setReceiver(index, "localMask", text)
                                                            draftPending = false; editedLength = -1
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                                AddAction { objectName: "btn_network_add_receiver"; text: "添加接收设备"; enabled: page.editServer; onClicked: page.network.addReceiver() }
                            }
                        }
                    }

                }
            }
        }
    }
    Timer {
        id: modePreviewDelay
        interval: 300
        onTriggered: if (page.visible && modePreviewButton.hovered && modePreviewButton.enabled) modePreview.open()
    }
    Timer {
        id: modePreviewClose
        interval: 250
        onTriggered: if (!modePreview.pinned && !modePreviewButton.hovered && !modePreviewHover.hovered) modePreview.close()
    }
    Shortcut {
        sequence: "Esc"
        enabled: page.visible && modePreview.visible
        onActivated: modePreview.close()
    }
    Popup {
        id: modePreview
        objectName: "popup_network_data_flow"
        property bool pinned: false
        property real availableBelow: 0
        property real availableAbove: 0
        readonly property bool opensAbove: availableAbove > availableBelow
        parent: modePreviewButton
        modal: false; focus: pinned
        padding: 12; margins: 16; topMargin: page.previewTopMargin
        // Open on the side with enough space when the window is resized.
        width: Math.min(1000, Overlay.overlay.width - 32,
                        Math.max(0, (opensAbove ? availableAbove : availableBelow) - 52) * 1.5)
        height: width * 2 / 3 + 52
        x: 0; y: opensAbove ? -height - 8 : modePreviewButton.height + 8
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        function scheduleClose() {
            if (!pinned && !modePreviewButton.hovered && !modePreviewHover.hovered) modePreviewClose.restart()
        }
        function updateAvailableSpace() {
            const top = modePreviewButton.mapToItem(Overlay.overlay, 0, 0).y
            availableAbove = top - topMargin - 8
            availableBelow = Overlay.overlay.height - top - modePreviewButton.height - margins - 8
        }
        onAboutToShow: {
            updateAvailableSpace()
            modeDiagram.setSource("qrc:/qml/projectmodediagram.qml", {"mode": page.currentMode, "colors": page.colors})
        }
        Connections {
            target: page
            function onWidthChanged() { if (modePreview.visible) Qt.callLater(modePreview.updateAvailableSpace) }
            function onHeightChanged() { if (modePreview.visible) Qt.callLater(modePreview.updateAvailableSpace) }
        }
        onClosed: {
            modePreviewDelay.stop()
            modePreviewClose.stop()
            if (pinned && page.visible) modePreviewButton.forceActiveFocus(Qt.OtherFocusReason)
            pinned = false
        }
        background: Rectangle {
            radius: 10; color: page.colors.surface; border.color: page.colors.edge
            HoverHandler {
                id: modePreviewHover
                onHoveredChanged: if (hovered) modePreviewClose.stop(); else modePreview.scheduleClose()
            }
        }
        contentItem: ColumnLayout {
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                Label {
                    objectName: "lbl_network_data_flow_title"
                    Layout.fillWidth: true
                    text: (page.currentMode.name || "") + " · 数据流向"
                    color: page.colors.ink; font.pixelSize: 14; font.bold: true
                }
                Label {
                    text: modePreview.pinned ? "已固定 · Esc 关闭" : "点击标签可固定"
                    color: page.colors.muted; font.pixelSize: 12
                }
            }
            Loader {
                id: modeDiagram
                objectName: "grp_network_data_flow_diagram"
                Layout.fillWidth: true; Layout.fillHeight: true
                active: modePreview.visible
            }
        }
    }
    Ui.ThemedDialog {
        id: channelDetails; objectName: "dlg_network_104_details"; title: "104 连接详情"
        header: null
        parent: Overlay.overlay
        colors: page.colors; modal: true
        anchors.centerIn: parent; width: Math.min(1360, parent.width - 32); height: Math.min(850, parent.height - 32)
        standardButtons: Dialog.Close
        acceptObjectName: "btn_network_104_details_close"
        onAboutToShow: channelTabs.currentIndex = 0
        onClosed: if (page.visible && channelDetailsButton.visible) channelDetailsButton.forceActiveFocus(channelDetailsButton.returnFocusReason)
        contentItem: ColumnLayout {
            spacing: 8
            TabBar {
                id: channelTabs
                objectName: "tab_network_104_details"
                Layout.fillWidth: true
                Layout.topMargin: 16
                Layout.maximumWidth: 228
                implicitWidth: 228
                implicitHeight: 40
                padding: 3
                spacing: 2
                background: Rectangle {
                    radius: 8
                    color: page.colors.themeColor("#153463", "#f4f7fc", "#18212c")
                }
                Repeater {
                    model: ["连接详情", "通信日志"]
                    TabButton {
                        id: channelTab
                        required property int index
                        required property string modelData
                        objectName: index === 0 ? "btn_network_104_details_tab" : "btn_network_104_log_tab"
                        text: modelData
                        width: (channelTabs.availableWidth - channelTabs.spacing) / 2
                        height: channelTabs.availableHeight
                        hoverEnabled: true
                        background: Rectangle {
                            radius: 6
                            color: channelTab.checked ? page.colors.surface
                                : channelTab.hovered ? page.colors.themeColor("#1b4175", "#eaf1fc", "#243143") : "transparent"
                            border.color: channelTab.checked ? page.colors.themeColor("#2f6498", "#d5e4ff", "#3b5575") : "transparent"
                        }
                        contentItem: Text {
                            text: channelTab.text
                            color: channelTab.checked ? page.colors.accent : page.colors.muted
                            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                            font.pixelSize: 13; font.bold: channelTab.checked
                            elide: Text.ElideRight; textFormat: Text.PlainText
                        }
                    }
                }
            }
            StackLayout {
                Layout.fillWidth: true; Layout.fillHeight: true
                currentIndex: channelTabs.currentIndex
                ScrollView {
                    id: channelDetailsScroll
                    objectName: "grp_network_104_details"
                    contentWidth: availableWidth; clip: true
                    ScrollBar.vertical: Ui.ScrollBar {
                        colors: page.colors; parent: channelDetailsScroll
                        x: channelDetailsScroll.mirrored ? 0 : channelDetailsScroll.width - width
                        y: channelDetailsScroll.topPadding; height: channelDetailsScroll.availableHeight
                    }
                    ColumnLayout {
                        width: parent.width; spacing: 14
                        Label {
                            objectName: "lbl_network_104_details_scope"
                            Layout.fillWidth: true; wrapMode: Text.Wrap
                            text: page.network.projectMode === "master_station_simulation"
                                ? "接收记录覆盖全部启用通道；“当前控制”用于遥控与遥调。"
                                : "查看当前模式的启用通道；“当前对点”表示当前选定的通道。"
                            color: page.colors.muted; font.pixelSize: 13
                        }
                        Label {
                            objectName: "lbl_network_104_details_summary"
                            Layout.fillWidth: true
                            text: "已连接 " + page.channelDiagnostics.filter(channel => channel.connected).length + " / " + page.channelDiagnostics.length
                                + "　连接失败 " + page.channelDiagnostics.filter(channel => channel.failed).length
                            color: page.colors.ink; font.pixelSize: 13
                        }
                        Label {
                            objectName: "lbl_network_104_details_explanation"
                            Layout.fillWidth: true; wrapMode: Text.Wrap
                            text: "“已连接”表示 STARTDT 握手完成，不代表总召完成或业务数据正常。收发统计包含握手和链路维护报文，不等同于点数据；断开后帧数归零，最近收发时间清空。"
                            color: page.colors.muted; font.pixelSize: 12
                        }
                        Label {
                            objectName: "lbl_network_104_details_log_hint"
                            Layout.fillWidth: true; wrapMode: Text.Wrap
                            text: "查看单通道日志会重置共享日志筛选；可在日志页选择“全部通道”。"
                            color: page.colors.muted; font.pixelSize: 12
                        }
                        Label {
                            objectName: "lbl_network_104_details_empty"
                            Layout.fillWidth: true; visible: page.channelDiagnostics.length === 0
                            text: "尚未启用 104 通道。"; color: page.colors.muted; font.pixelSize: 13
                        }
                        Repeater {
                            objectName: "grp_network_104_detail_entries"
                            model: page.channelDiagnostics
                            Rectangle {
                                id: channelCard
                                required property var modelData
                                readonly property var channel: modelData
                                objectName: "grp_network_104_detail_" + channel.index
                                Layout.fillWidth: true
                                implicitHeight: channelCardContent.implicitHeight + 32
                                color: page.colors.surface; radius: 6; border.width: 1; border.color: page.colors.edge
                                ColumnLayout {
                                    id: channelCardContent
                                    anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 16
                                    spacing: 12
                                    RowLayout {
                                        Layout.fillWidth: true; spacing: 10
                                        Label {
                                            objectName: "lbl_network_104_detail_title_" + channelCard.channel.index
                                            text: page.channelRole + (page.network.max104Channels > 1 ? " " + (Number(channelCard.channel.index) + 1) : "")
                                            color: page.colors.ink; font.pixelSize: 14; font.bold: true
                                        }
                                        Rectangle {
                                            visible: channelCard.channel.current
                                            implicitWidth: currentChannelLabel.implicitWidth + 12; implicitHeight: currentChannelLabel.implicitHeight + 6
                                            radius: 3; color: page.colors.themeColor("#164b8b", "#edf4ff", "#1c2b3f")
                                            Label {
                                                id: currentChannelLabel
                                                objectName: "lbl_network_104_detail_current_" + channelCard.channel.index
                                                anchors.centerIn: parent
                                                text: page.network.projectMode === "master_station_simulation" ? "当前控制" : "当前对点"
                                                color: page.colors.accent; font.pixelSize: 11
                                            }
                                        }
                                        Item { Layout.fillWidth: true }
                                        Label {
                                            objectName: "lbl_network_104_detail_status_" + channelCard.channel.index
                                            text: page.diagnosticText(channelCard.channel.status); textFormat: Text.PlainText
                                            color: channelCard.channel.failed ? page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c")
                                                : channelCard.channel.connected ? page.colors.themeColor("#4ce3a0", "#117d5c", "#69d9a1") : page.colors.muted
                                            font.pixelSize: 12
                                        }
                                        Action {
                                            objectName: "btn_network_104_channel_log_" + channelCard.channel.index
                                            text: "查看该通道日志"; flat: true; implicitHeight: 32; font.pixelSize: 12
                                            Accessible.description: "重置共享日志筛选并查看该通道日志"
                                            onClicked: {
                                                channelTabs.currentIndex = 1
                                                channelLogPanel.resetFilters()
                                                page.network.communication.log.channelFilter = "104-" + (Number(channelCard.channel.index) + 1)
                                            }
                                        }
                                    }
                                    GridLayout {
                                        Layout.fillWidth: true; columns: 4; columnSpacing: 14; rowSpacing: 10
                                        DiagnosticCaption { Layout.preferredWidth: 80; text: "目标 IP" }
                                        DiagnosticValue { Layout.preferredWidth: 1; objectName: "lbl_network_104_detail_ip_" + channelCard.channel.index; value: channelCard.channel.ip }
                                        DiagnosticCaption { Layout.preferredWidth: 80; text: "端口" }
                                        DiagnosticValue { Layout.preferredWidth: 1; objectName: "lbl_network_104_detail_port_" + channelCard.channel.index; value: channelCard.channel.port }
                                        DiagnosticCaption { Layout.preferredWidth: 80; text: "公共地址 CA" }
                                        DiagnosticValue { Layout.preferredWidth: 1; objectName: "lbl_network_104_detail_asdu_" + channelCard.channel.index; value: channelCard.channel.asdu }
                                        DiagnosticCaption { Layout.preferredWidth: 80; text: "建立时间" }
                                        DiagnosticValue { Layout.preferredWidth: 1; objectName: "lbl_network_104_detail_connected_at_" + channelCard.channel.index; value: channelCard.channel.connectedAt }
                                        DiagnosticCaption { Layout.preferredWidth: 80; text: "发送帧数" }
                                        DiagnosticValue { Layout.preferredWidth: 1; objectName: "lbl_network_104_detail_tx_count_" + channelCard.channel.index; value: channelCard.channel.txCount }
                                        DiagnosticCaption { Layout.preferredWidth: 80; text: "接收帧数" }
                                        DiagnosticValue { Layout.preferredWidth: 1; objectName: "lbl_network_104_detail_rx_count_" + channelCard.channel.index; value: channelCard.channel.rxCount }
                                        DiagnosticCaption { Layout.preferredWidth: 80; text: "最近发送" }
                                        DiagnosticValue { Layout.preferredWidth: 1; objectName: "lbl_network_104_detail_last_tx_" + channelCard.channel.index; value: channelCard.channel.lastTx }
                                        DiagnosticCaption { Layout.preferredWidth: 80; text: "最近接收" }
                                        DiagnosticValue { Layout.preferredWidth: 1; objectName: "lbl_network_104_detail_last_rx_" + channelCard.channel.index; value: channelCard.channel.lastRx }
                                    }
                                    Divider {}
                                    RowLayout {
                                        Layout.fillWidth: true; spacing: 14
                                        DiagnosticCaption { text: "连接提示" }
                                        DiagnosticValue {
                                            objectName: "lbl_network_104_detail_error_" + channelCard.channel.index
                                            value: channelCard.channel.error
                                            color: channelCard.channel.error ? page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c") : page.colors.muted
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                CommunicationLogPanel {
                    id: channelLogPanel
                    objectName: "pnl_network_104_logs"
                    flat: true; radius: 0
                    logController: page.network.communication.log
                    active: page.communicationLogVisible && page.communicationLogActive
                    connectionSummary: page.network.channels.map((c, i) => c.enabled
                        ? "通道 " + (i + 1) + " · " + c.ip + " · " + c.status : "").filter(s => s.length).join("\n")
                    connectionSummaryDetail: "当前实时 104 状态；日志筛选不会改变实际控制目标。"
                }
            }
        }
    }
    Dialog {
        id: preview
        objectName: "dlg_network_preview"
        function escapePreviewText(value) {
            return String(value).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
        }
        function previewMarkup() {
            const lines = page.network.preview.split("\n").filter(line => line.trim().length > 0)
            let markup = "<html><body>"
            let notesStarted = false
            for (let i = 0; i < lines.length; ++i) {
                const line = lines[i]
                const content = escapePreviewText(line.trim())
                if (page.network.recoveryPreview) {
                    if (i === 0 || line.startsWith("待清理/恢复"))
                        markup += "<p style='margin:0 0 12px 0'><b>" + content + "</b></p>"
                    else
                        markup += "<p style='margin:0 0 12px 0'>" + content + "</p>"
                } else if (i === 0) {
                    markup += "<p style='font-size:16px; margin:0 0 16px 0'><b>" + content + "</b></p>"
                } else if (line.startsWith("模拟 IED：")) {
                    markup += "<p style='margin:0 0 12px 0'><b>" + content + "</b></p>"
                } else if (line.includes(" 网：承载网卡 ")) {
                    markup += "<p style='margin:0 0 8px 0'><b>" + content + "</b></p>"
                } else if (line.startsWith("  ")) {
                    markup += "<p style='margin:0 0 8px 16px'>" + content + "</p>"
                } else {
                    if (!notesStarted) {
                        markup += "<p style='margin:20px 0 10px 0'><b>为什么需要这些网络配置</b></p>"
                        markup += "<p style='margin:0 0 16px 0'>本工具在本机模拟所选 IED 的 MMS 服务。接收方会按 SCD 中的 IED 服务 IP 连接，因此本机需要在对应网卡上提供这些地址；接收方跨网段时，还需回程路由，让应答从正确网卡返回。</p>"
                        markup += "<p style='margin:20px 0 10px 0'><b>应用说明</b></p>"
                        notesStarted = true
                    }
                    markup += "<p style='margin:0 0 12px 0'>• " + content + "</p>"
                }
            }
            return markup + "</body></html>"
        }
        anchors.centerIn: parent
        title: page.network.recoveryPreview ? "清理临时网络配置" : "确认网络方案并建立通道"
        width: Math.min(page.network.recoveryPreview ? 680 : 800, page.width - 32)
        height: Math.min(Math.max(page.network.recoveryPreview ? 440 : 640,
                                  page.network.preview.split("\n").length * 34 + 230),
                         720, page.height - 32)
        modal: true
        padding: 0
        background: Rectangle {
            radius: 10
            color: page.colors.surface
            border.color: page.colors.edge
        }
        header: Item {
            implicitHeight: 92
            ColumnLayout {
                anchors.fill: parent
                anchors.leftMargin: 24; anchors.rightMargin: 24
                spacing: 4
                Label {
                    Layout.fillWidth: true
                    text: preview.title
                    font.pixelSize: 19; font.weight: Font.DemiBold
                    color: page.colors.ink
                }
                Label {
                    Layout.fillWidth: true
                    text: page.network.recoveryPreview
                        ? "请核对待清理项目，确认后将恢复本工具管理的临时配置。"
                        : "请核对网卡、服务地址与回程路由，确认后应用配置并启动服务。"
                    font.pixelSize: 12
                    color: page.colors.muted
                    wrapMode: Text.Wrap
                }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.colors.edge }
        }
        onAccepted: {
            page.network.confirmNetwork(true)
            if (page.network.preview.length > 0) Qt.callLater(function() { preview.open() })
        }
        onRejected: page.network.confirmNetwork(false)
        contentItem: ColumnLayout {
            spacing: 10
            Label {
                Layout.fillWidth: true
                Layout.leftMargin: 24; Layout.rightMargin: 24; Layout.topMargin: 16
                text: page.network.recoveryPreview ? "清理范围" : "方案明细"
                font.pixelSize: 13; font.bold: true
                color: page.colors.ink
            }
            Rectangle {
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.leftMargin: 24; Layout.rightMargin: 24; Layout.bottomMargin: 18
                radius: 7
                color: page.colors.themeColor("#0d2b63", "#f7f9fc", "#151c23")
                border.color: page.colors.edge
                ScrollView {
                    anchors.fill: parent
                    anchors.margins: 1
                    clip: true
                    TextArea {
                        objectName: "txb_network_preview"
                        text: preview.previewMarkup()
                        textFormat: TextEdit.RichText
                        readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap
                        leftPadding: 18; rightPadding: 18; topPadding: 16; bottomPadding: 16
                        font.pixelSize: 14
                        color: page.colors.ink
                        background: Item {}
                    }
                }
            }
        }
        footer: Item {
            implicitHeight: 72
            Rectangle { width: parent.width; height: 1; color: page.colors.edge }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 24; anchors.rightMargin: 24
                spacing: 10
                Item { Layout.fillWidth: true }
                Action {
                    objectName: "btn_network_preview_cancel"
                    Layout.minimumWidth: 96
                    text: "取消"
                    onClicked: preview.reject()
                }
                Action {
                    objectName: "btn_network_preview_confirm"
                    Layout.minimumWidth: 112
                    primary: true
                    text: page.network.recoveryPreview ? "确认清理" : "确认并建立通道"
                    onClicked: preview.accept()
                }
            }
        }
    }
    Ui.ThemedDialog {
        id: stopConfirmation; objectName: "dlg_network_stop_confirmation"
        parent: Overlay.overlay; colors: page.colors; modal: true
        anchors.centerIn: parent; width: Math.min(500, parent.width - 32)
        title: "断开全部通道"; tone: "warning"; standardButtons: Dialog.Ok | Dialog.Cancel
        onAccepted: page.network.stopAllServices()
        contentItem: Label { text: "断开通道将中断正在进行的任务。任务记录和在途操作处理完成后，通信才会停止。"; color: page.colors.ink; wrapMode: Text.Wrap }
    }
    Ui.ThemedDialog {
        id: invalidConfiguration; objectName: "dlg_network_invalid_configuration"
        property bool serverSection: false
        property string message: ""
        parent: Overlay.overlay; colors: page.colors; modal: true
        anchors.centerIn: parent; width: Math.min(500, parent.width - 32)
        title: "无法建立通道"; tone: "warning"; standardButtons: Dialog.Ok
        onClosed: page.revealConfigurationError(serverSection)
        contentItem: Label { objectName: "lbl_network_invalid_configuration"; text: invalidConfiguration.message; color: page.colors.ink; wrapMode: Text.Wrap }
    }
    Ui.ThemedDialog {
        id: networkOperationFailure; objectName: "dlg_network_operation_failure"
        property string message: ""
        parent: Overlay.overlay; colors: page.colors; modal: true
        anchors.centerIn: parent; width: Math.min(560, parent.width - 32)
        tone: "warning"; standardButtons: Dialog.Ok; closePolicy: Popup.CloseOnEscape
        acceptObjectName: "btn_network_operation_failure_confirm"
        contentItem: ScrollView {
            implicitHeight: Math.min(failureText.implicitHeight, Math.max(100, networkOperationFailure.parent.height - 250))
            contentWidth: availableWidth; clip: true
            ScrollBar.vertical: Ui.ScrollBar { colors: page.colors }
            Label {
                id: failureText; objectName: "lbl_network_operation_failure"
                width: parent.width; text: networkOperationFailure.message
                textFormat: Text.PlainText; color: page.colors.ink; wrapMode: Text.WrapAnywhere
            }
        }
    }
    Connections {
        target: page.network
        function onConfigurationInvalid(serverSection) {
            invalidConfiguration.serverSection = serverSection
            invalidConfiguration.message = serverSection ? page.network.serverMessage : page.network.clientMessage
            page.networkFailureDetail = invalidConfiguration.message
            invalidConfiguration.open()
        }
        function onNetworkOperationFailed(title, message) {
            networkOperationFailure.title = title
            networkOperationFailure.message = message.length > 0 ? message : "请检查网络配置后重试。"
            page.networkFailureDetail = networkOperationFailure.message
            networkOperationFailure.open()
        }
        function onChanged() {
            if (!page.network.ready && page.network.message.length === 0) {
                page.networkFailureDetail = ""
                networkOperationFailure.close()
            } else if (page.network.busy || page.network.startupInProgress) {
                page.networkFailureDetail = ""
            }
            if (page.network.preview.length > 0 && !preview.opened) preview.open()
            else if (page.network.preview.length === 0 && preview.opened) preview.close()
        }
    }
}
