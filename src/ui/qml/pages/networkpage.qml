import QtQuick
import "controls" as Ui
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes

ColumnLayout {
    id: page
    readonly property bool masterMatch: network.projectMode === "master_station_point_match"
    readonly property string remoteRole: masterMatch ? "主站对点模块" : "远动机"
    required property QtObject network
    required property QtObject colors
    signal helpRequested()
    readonly property var f: network.fields
    readonly property bool edit104: network.canOperate && network.channel104Supported && network.ready && !network.parametersFrozen && !network.busy && !network.startupInProgress && !network.active104 && !network.preview
    readonly property bool editServer: network.canOperate && network.serverSupported && network.ready && !network.parametersFrozen && !network.busy && !network.startupInProgress && !network.activeServer && !network.preview
    readonly property bool wide: page.width >= 1052
    readonly property var enabledChannels: network.channels.slice(0, network.max104Channels).filter(channel => channel.enabled)
    function revealInput(input) {
        if (!input) return
        if (input.objectName === "le_network_mask" || input.objectName === "le_network_maskB") serverProtocol.expanded = true
        if (input.objectName === "le_network_sntpIp") sntpSettings.expanded = true
        if (["le_network_port104", "le_network_asdu", "le_network_timeout"].includes(input.objectName)) protocol.expanded = true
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
    function revealConfigurationError(serverSection) {
        if (!serverSection) {
            const channels = page.network.channels
            const used = []
            for (let i = 0; i < page.network.max104Channels; ++i) {
                if (!channels[i].enabled) continue
                if (page.network.addressInputError("104", channels[i].ip) || used.includes(channels[i].ip)) {
                    revealInput(findInput(page, "le_network_104_" + i)); return
                }
                used.push(channels[i].ip)
            }
            for (const entry of [["port104", 1, 65535], ["asdu", 1, 65535], ["timeout", 100, 60000]]) {
                if (page.f[entry[0]] < entry[1] || page.f[entry[0]] > entry[2]) {
                    revealInput(findInput(page, "le_network_" + entry[0])); return
                }
            }
            revealInput(findInput(page, used.length > 0 ? "cmb_network_active" : page.network.max104Channels === 1 ? "chk_network_104_0" : "btn_network_add_channel"))
            return
        }
        if (!page.f.netcard) { revealInput(findInput(page, "cmb_network_card_a")); return }
        if (page.f.dual && (!page.f.netcardB || page.f.netcard === page.f.netcardB)) { revealInput(findInput(page, "cmb_network_card_b")); return }
        if (page.f.selectedCount === 0 || page.network.serverMessage.includes("IED")) {
            details.expanded = true; revealInput(findInput(page, "btn_network_ied_all")); return
        }
        const names = ["ip", "mask"].concat(page.f.dual ? ["ipB", "maskB"] : []).concat(page.f.sync ? ["sntpIp"] : [])
        for (const name of names) {
            const kind = name.startsWith("mask") ? "mask" : name === "sntpIp" ? "sntpIp" : "ip"
            if (page.network.addressInputError(kind, String(page.f[name] || ""))) {
                revealInput(findInput(page, "le_network_" + name)); return
            }
        }
        const receivers = page.network.receivers
        for (let i = 0; i < receivers.length; ++i) {
            if (!receivers[i].enabled) continue
            for (const side of page.f.dual ? ["a", "b"] : ["a"]) {
                if (page.network.addressInputError("receiver", receivers[i][side === "a" ? "ip" : "ipB"])) {
                    revealInput(findInput(page, "le_network_receiver_" + side + "_" + i)); return
                }
            }
        }
    }
    Component.onCompleted: network.refreshRecovery()
    spacing: 10
    component NetInput: Ui.Field {
        id: fieldControl
        property bool onCard: false
        property string addressKind: ""
        property string configuredAddress: ""
        property int editedLength: -1
        property bool draftPending: false
        property bool validationRequested: false
        property bool wasFocused: false
        readonly property string validationError: addressKind.length > 0 && enabled && visible
            && (validationRequested || (!activeFocus && text.length > 0))
            ? page.network.addressInputError(addressKind, text) : ""
        colors: page.colors
        // Keep a loaded overlong value visible until the user repairs it.
        maximumLength: addressKind.length > 0
            ? Math.max(15, editedLength >= 0 ? editedLength : configuredAddress.length) : 32767
        inputMethodHints: addressKind.length > 0 ? Qt.ImhFormattedNumbersOnly | Qt.ImhNoPredictiveText : Qt.ImhNone
        validator: addressKind.length > 0 ? addressShape : null
        RegularExpressionValidator {
            id: addressShape
            regularExpression: /[0-9]{0,3}(\.[0-9]{0,3}){0,3}/
        }
        onActiveFocusChanged: {
            if (activeFocus) wasFocused = true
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
        background: Rectangle {
            radius: 6
            color: fieldControl.onCard ? page.colors.surface : page.colors.themeColor("#0d2b63", "#f7f9fc", "#151c23")
            border.color: fieldControl.validationError.length > 0
                ? page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c")
                : fieldControl.activeFocus ? page.colors.accent : page.colors.edge
            border.width: fieldControl.activeFocus ? 2 : 1
        }
    }
    component AddressError: Label {
        property var input
        objectName: "lbl_" + input.objectName + "_error"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 0
        visible: text.length > 0
        text: input.validationError
        color: page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c")
        font.pixelSize: 12
        wrapMode: Text.Wrap
    }
    component NetCombo: Ui.Combo {
        id: fieldControl
        property bool onCard: false
        colors: page.colors
        background: Rectangle {
            radius: 6
            color: fieldControl.onCard ? page.colors.surface : page.colors.themeColor("#0d2b63", "#f7f9fc", "#151c23")
            border.color: fieldControl.activeFocus ? page.colors.accent : page.colors.edge
            border.width: fieldControl.activeFocus ? 2 : 1
        }
    }
    component Action: Ui.Button { colors: page.colors }
    component SectionHeading: Item {
        id: heading
        property string title
        property bool collapsible: false
        property bool expanded: false
        default property alias actions: headingRow.data
        signal clicked()
        Layout.fillWidth: true
        Layout.minimumHeight: 34; Layout.preferredHeight: 34; Layout.maximumHeight: 34
        implicitHeight: 34
        onClicked: if (collapsible) expanded = !expanded
        RowLayout {
            id: headingRow
            anchors.fill: parent; spacing: 8
            Label {
                text: heading.title
                font.pixelSize: 13; font.bold: true; color: page.colors.ink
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
                border.width: parent.visualFocus ? 1 : 0
                border.color: page.colors.accent
            }
            onClicked: heading.clicked()
        }
    }
    component PanelHeader: Item {
        id: panelHeader
        property string title
        property string subtitle
        property url imageSource
        Layout.fillWidth: true
        implicitHeight: 92
        RowLayout {
            anchors.fill: parent; anchors.margins: 24; spacing: 14
            Rectangle {
                Layout.preferredWidth: 36; Layout.preferredHeight: 36
                radius: 8; color: page.colors.themeColor("#164b8b", "#eaf2ff", "#1c2b3f")
                Image { anchors.centerIn: parent; width: 23; height: 23; source: panelHeader.imageSource; sourceSize: Qt.size(23 * Screen.devicePixelRatio, 23 * Screen.devicePixelRatio) }
            }
            ColumnLayout {
                Layout.fillWidth: true; spacing: 4
                Label { text: panelHeader.title; font.pixelSize: 19; font.weight: Font.DemiBold; color: page.colors.ink }
                Label { text: panelHeader.subtitle; font.pixelSize: 12; color: page.colors.muted; Layout.fillWidth: true; elide: Text.ElideRight }
            }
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
                    strokeColor: addAction.activeFocus ? page.colors.accent : page.colors.edge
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
        Layout.fillWidth: true; implicitHeight: secondary ? 24 : 60
        contentItem: RowLayout {
            Label { text: sectionToggle.text; color: sectionToggle.secondary ? page.colors.muted : page.colors.ink; font.bold: !sectionToggle.secondary; font.pixelSize: 13; Layout.fillWidth: true; wrapMode: Text.Wrap }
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
        Layout.fillWidth: true
        Label { Layout.fillWidth: true; Layout.minimumWidth: 0; text: parent.label; color: page.colors.muted; wrapMode: Text.Wrap }
        NetInput {
            id: entryInput
            objectName: "le_network_" + entry.field
            Layout.fillWidth: true
            addressKind: entry.field === "mask" || entry.field === "maskB" ? "mask"
                : entry.field === "ip" || entry.field === "ipB" ? "ip"
                : entry.field === "sntpIp" ? "sntpIp" : ""
            configuredAddress: String(page.f[entry.field] ?? "")
            inputMethodHints: entry.numeric ? Qt.ImhDigitsOnly
                : addressKind.length > 0 ? Qt.ImhFormattedNumbersOnly | Qt.ImhNoPredictiveText : Qt.ImhNone
            selectByMouse: true
            onTextEdited: if (addressKind.length > 0) page.network.setFieldDraft(entry.field, text)
            onEditingFinished: { page.network.setField(entry.field, text); draftPending = false; editedLength = -1 }
        }
        AddressError { input: entryInput }
    }
    component CardSelect: NetCombo {
        property string field
        Layout.fillWidth: true
        model: page.network.interfaces
        textRole: "title"
        valueRole: "name"
        currentIndex: {
            const cards = page.network.interfaces
            for (let i = 0; i < cards.length; ++i) if (cards[i].name === page.f[field]) return i
            return -1
        }
        displayText: currentIndex >= 0 ? currentText : (page.f[field] || "请选择网卡")
        onActivated: page.network.setField(field, currentValue)
    }
    component Divider: Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: page.colors.edge }
    Label {
        visible: !page.network.channel104Supported && !page.network.serverSupported
        text: "当前没有可配置的通道，请先打开支持的工程模式。"
        color: page.colors.muted
    }
    RowLayout {
        Layout.fillWidth: true
        visible: page.network.channel104Supported || page.network.serverSupported
        Label {
            objectName: "lbl_network_service_scope"; Layout.fillWidth: true
            text: "本模式需要 " + [page.network.channel104Supported ? "104" : "", page.network.serverSupported ? "61850" : ""].filter(name => name).join(" + ")
            color: page.colors.muted; font.pixelSize: 13
        }
        Ui.Button {
            objectName: "btn_network_help"; colors: page.colors
            text: "本页帮助"; flat: true; implicitHeight: 32; font.pixelSize: 12
            Accessible.name: "本页帮助（F1）"
            onClicked: page.helpRequested()
        }
    }
    ScrollView {
        id: channelScroll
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
                    PanelHeader { objectName: "grp_network_104_header"; title: page.masterMatch ? "104 主站对点接收" : "104 主站"; subtitle: page.masterMatch ? "连接主站对点模块，接收初始化和测试点位" : "连接远动机，接收遥信与遥测"; imageSource: page.colors.dark ? "qrc:/qml/assets/networktransferdark.svg" : "qrc:/qml/assets/networktransfer.svg" }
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
                                Layout.fillWidth: true; Layout.leftMargin: 24; Layout.rightMargin: 24; spacing: 0
                                Layout.fillHeight: false; Layout.alignment: Qt.AlignTop
                                Layout.topMargin: 16
                                SectionHeading {
                                    id: protocol; objectName: "btn_network_protocol"
                                    title: "协议配置"; collapsible: true
                                }
                                GridLayout {
                                    visible: protocol.expanded
                                    enabled: page.edit104
                                    Layout.topMargin: 12; Layout.bottomMargin: 12
                                    columns: 2; columnSpacing: 12; rowSpacing: 12
                                    Label {
                                        objectName: "lbl_network_104_shared"
                                        visible: page.network.max104Channels > 1
                                        Layout.columnSpan: 2; Layout.fillWidth: true
                                        text: "以下协议参数由全部 104 通道共用。"
                                        color: page.colors.muted; wrapMode: Text.Wrap
                                    }
                                    Entry { objectName: "grp_network_104_port"; label: page.remoteRole + "端口"; field: "port104"; numeric: true }
                                    Entry { objectName: "grp_network_104_asdu"; label: "公共地址（CA）"; field: "asdu"; numeric: true }
                                    Label {
                                        objectName: "lbl_network_104_asdu_help"
                                        Layout.columnSpan: 2; Layout.fillWidth: true
                                        text: page.masterMatch ? "公共地址（CA）应与主站对点模块发送的测试数据一致。" : "公共地址（CA）应与远动机配置一致。"
                                        color: page.colors.muted; wrapMode: Text.Wrap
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
                            Divider { visible: protocol.expanded }
                            ColumnLayout {
                                Layout.fillWidth: true; Layout.margins: 24; spacing: 16
                                Layout.topMargin: 12
                                RowLayout {
                                    Label { text: page.remoteRole + "地址"; font.bold: true; color: page.colors.ink }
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
                                                    text: page.remoteRole + " " + (index + 1)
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
                                                    Accessible.name: "删除" + page.remoteRole + " " + (index + 1)
                                                    ToolTip.visible: hovered
                                                    ToolTip.text: page.network.channelCount > 1 ? Accessible.name : "至少保留 1 个 104 模块"
                                                    ToolTip.delay: 350
                                                    onClicked: page.network.removeChannel(index)
                                                    background: Rectangle {
                                                        radius: 5
                                                        color: removeChannel.down ? page.colors.themeColor("#4b3d37", "#fbe7e9", "#432934") : removeChannel.hovered ? page.colors.themeColor("#4b253c", "#fff0f2", "#382029") : "transparent"
                                                        border.color: removeChannel.visualFocus ? page.colors.accent : "transparent"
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
                                                placeholderText: "填写" + page.remoteRole + " IP 地址"
                                                selectByMouse: true
                                                onTextEdited: page.network.setChannelDraft(index, channel.enabled, text)
                                                onEditingFinished: { page.network.setChannel(index, channel.enabled, text); draftPending = false; editedLength = -1 }
                                            }
                                            AddressError { input: channelInput }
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
                                    Layout.fillWidth: true; spacing: 16
                                    visible: page.network.max104Channels > 1 && page.enabledChannels.length > 1
                                    Label {
                                        objectName: "lbl_network_active_role"
                                        Layout.fillWidth: true
                                        text: "当前对点通道"
                                        color: page.colors.muted; wrapMode: Text.Wrap
                                    }
                                    NetCombo {
                                        objectName: "cmb_network_active"
                                        Layout.maximumWidth: page.network.serverSupported ? page.width : 400
                                        Layout.fillWidth: true; enabled: page.edit104
                                        model: page.network.channels.slice(0, page.network.max104Channels).map((channel, i) => ({title: page.remoteRole + " " + (i + 1), channel: i, enabled: channel.enabled})).filter(channel => channel.enabled)
                                        textRole: "title"; valueRole: "channel"
                                        currentIndex: model.findIndex(channel => channel.channel === page.f.activeChannel)
                                        onActivated: page.network.setField("activeChannel", currentValue)
                                    }
                                }
                                Label {
                                    objectName: "lbl_network_104_channel_scope"
                                    Layout.fillWidth: true
                                    text: "填写" + page.remoteRole + "的 IP。本机出口由系统自动选择。"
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
                    PanelHeader { title: "61850 服务端"; subtitle: "模拟 IED，向接收设备提供数据"; imageSource: page.colors.dark ? "qrc:/qml/assets/networkserverdark.svg" : "qrc:/qml/assets/networkserver.svg" }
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
                                    Layout.topMargin: 16; spacing: 12
                                    Layout.alignment: Qt.AlignTop
                                    SectionHeading {
                                        title: "本机网络"
                                        Action {
                                            id: refreshCards
                                            objectName: "btn_network_refresh"
                                            Layout.preferredWidth: 34; Layout.preferredHeight: 34
                                            implicitWidth: 34; implicitHeight: 34
                                            leftPadding: 5; rightPadding: 5; topPadding: 5; bottomPadding: 5
                                            flat: true; display: AbstractButton.IconOnly
                                            icon.width: 20; icon.height: 20
                                            icon.source: "qrc:/qml/assets/networkrefresh.svg"
                                            Accessible.name: "刷新网卡"
                                            ToolTip.visible: hovered; ToolTip.text: Accessible.name; ToolTip.delay: 350
                                            enabled: page.editServer
                                            onClicked: page.network.refreshInterfaces()
                                            background: Rectangle {
                                                radius: 6
                                                color: refreshCards.down || refreshCards.hovered || refreshCards.visualFocus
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
                                                color: cleanupNetwork.down || cleanupNetwork.hovered || cleanupNetwork.visualFocus
                                                    ? (page.colors.themeColor("#164b8b", "#edf4ff", "#1c2b3f")) : "transparent"
                                            }
                                        }
                                        Rectangle {
                                            implicitWidth: 102; implicitHeight: 34; radius: 6
                                            color: page.colors.themeColor("#1a315f", "#f7f9fc", "#151c23")
                                            Row {
                                                anchors.centerIn: parent
                                                Action { objectName: "btn_network_single"; implicitWidth: 48; implicitHeight: 28; leftPadding: 6; rightPadding: 6; topPadding: 4; bottomPadding: 4; text: "单网"; flat: true; checkable: true; checked: !page.f.dual; enabled: page.editServer; onClicked: page.network.setField("dual", false) }
                                                Action { objectName: "btn_network_dual"; implicitWidth: 48; implicitHeight: 28; leftPadding: 6; rightPadding: 6; topPadding: 4; bottomPadding: 4; text: "双网"; flat: true; checkable: true; checked: page.f.dual; enabled: page.editServer; onClicked: page.network.setField("dual", true) }
                                            }
                                        }
                                    }
                                    GridLayout {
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
                                    Label { Layout.fillWidth: true; text: "选择本机用于提供 61850 服务的网卡与地址。"; color: page.colors.muted; wrapMode: Text.Wrap }
                                    Divider {}
                                    SectionToggle {
                                        id: details; objectName: "btn_network_ieds"
                                        text: "模拟 IED · " + (page.f.dual ? "双网" : "单网") + " · 已选 " + page.f.selectedCount + " / " + page.network.ieds.length
                                    }
                                    ColumnLayout {
                                        visible: details.expanded; enabled: page.editServer
                                        Layout.fillWidth: true; spacing: 12
                                        RowLayout {
                                            NetInput { id: iedSearch; objectName: "le_network_ied_search"; Layout.fillWidth: true; placeholderText: "搜索 IED 或 IP" }
                                            Ui.CheckBox {
                                                objectName: "btn_network_ied_all"
                                                colors: page.colors
                                                Layout.preferredWidth: 42; Layout.preferredHeight: 42
                                                implicitWidth: 42; implicitHeight: 42; padding: 11
                                                enabled: page.editServer && page.network.ieds.length > 0
                                                checkState: page.f.selectedCount === 0 ? Qt.Unchecked
                                                    : page.f.selectedCount === page.network.ieds.length ? Qt.Checked : Qt.PartiallyChecked
                                                nextCheckState: function() { return checkState === Qt.Checked ? Qt.Unchecked : Qt.Checked }
                                                Accessible.name: checkState === Qt.Checked ? "取消全部 IED" : "全选 IED"
                                                ToolTip.visible: hovered; ToolTip.text: Accessible.name; ToolTip.delay: 350
                                                contentItem: Item {}
                                                background: Rectangle {
                                                    radius: 6
                                                    color: parent.down || parent.hovered ? (page.colors.themeColor("#164b8b", "#edf4ff", "#1c2b3f")) : "transparent"
                                                }
                                                onClicked: page.network.toggleAllIeds()
                                            }
                                        }
                                        ListView {
                                            Layout.fillWidth: true; Layout.preferredHeight: 180; clip: true
                                            model: page.network.ieds.length
                                            ScrollBar.vertical: Ui.ScrollBar { colors: page.colors }
                                            delegate: Ui.CheckBox {
                                                id: iedControl
                                                colors: page.colors; required property int index
                                                readonly property var ied: page.network.ieds[index]
                                                objectName: "chk_network_ied_" + index
                                                width: ListView.view.width
                                                visible: (ied.name + " " + (ied.ip || "") + (page.f.dual ? " " + (ied.ipB || "") : "")).toLowerCase().includes(iedSearch.text.trim().toLowerCase())
                                                height: visible ? implicitHeight : 0
                                                text: ied.name + " A 网 " + (ied.ip || "—") + (page.f.dual ? " B 网 " + (ied.ipB || "—") : "")
                                                checked: ied.selected
                                                onClicked: page.network.selectIed(ied.name, checked)
                                                contentItem: RowLayout {
                                                    spacing: 8
                                                    Item { Layout.preferredWidth: iedControl.indicator.width + iedControl.spacing }
                                                    Label { Layout.fillWidth: true; Layout.minimumWidth: 0; text: iedControl.ied.name; color: page.colors.ink; font.pixelSize: 13; wrapMode: Text.WrapAnywhere }
                                                    ColumnLayout {
                                                        spacing: 2
                                                        Label { objectName: "lbl_network_ied_a_" + iedControl.index; text: "A 网 " + (iedControl.ied.ip || "—"); color: page.colors.muted; font.pixelSize: 12 }
                                                        Label { objectName: "lbl_network_ied_b_" + iedControl.index; visible: page.f.dual; text: "B 网 " + (iedControl.ied.ipB || "—"); color: page.colors.muted; font.pixelSize: 12 }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true; Layout.margins: 24; Layout.topMargin: 0; spacing: 12
                                    SectionToggle { id: serverProtocol; objectName: "btn_network_server_protocol"; text: "协议参数 · MMS 102"; implicitHeight: 34 }
                                    GridLayout {
                                        visible: serverProtocol.expanded
                                        Layout.fillWidth: true; columns: serverCard.width >= 700 ? 2 : 1; columnSpacing: 12
                                        ColumnLayout {
                                            Layout.fillWidth: true; Layout.preferredWidth: 1
                                            Label { text: "MMS 端口（固定）"; color: page.colors.muted }
                                            Ui.Field {
                                                objectName: "le_network_port"; colors: page.colors
                                                Layout.fillWidth: true; text: String(page.f.port)
                                                readOnly: true
                                            }
                                        }
                                        Entry { label: "子网掩码 A"; field: "mask"; enabled: page.editServer; Layout.preferredWidth: 1 }
                                        Entry { visible: page.f.dual; label: "子网掩码 B"; field: "maskB"; enabled: page.editServer; Layout.preferredWidth: 1 }
                                    }
                                }
                                Divider {}
                                ColumnLayout {
                                    Layout.fillWidth: true; Layout.fillHeight: false; Layout.margins: 24; spacing: 14
                                    SectionToggle {
                                        id: sntpSettings; objectName: "btn_network_sntp"
                                        text: "对时设置 · " + (page.f.sync ? (page.f.sntpIp || "待填写地址") : "未启用"); implicitHeight: 34
                                    }
                                    ColumnLayout {
                                        objectName: "grp_network_sntp_details"
                                        Layout.fillWidth: true; spacing: 14
                                        visible: sntpSettings.expanded
                                        RowLayout {
                                            Label { text: "随服务端启动对时"; color: page.colors.muted }
                                            Item { Layout.fillWidth: true }
                                            Ui.CheckBox { colors: page.colors; text: "启用"; enabled: page.editServer; checked: page.f.sync; onClicked: page.network.setField("sync", checked) }
                                        }
                                        GridLayout {
                                            Layout.fillWidth: true; columns: 2; columnSpacing: 12
                                            enabled: page.editServer && page.f.sync
                                            Entry { Layout.preferredWidth: 1; label: "对时 IP"; field: "sntpIp" }
                                            ColumnLayout { Layout.fillWidth: true; Layout.preferredWidth: 1; Label { text: "对时网卡"; color: page.colors.muted } CardSelect { field: "sntpCard" } }
                                        }
                                        Label { Layout.fillWidth: true; text: page.network.timeSyncStatus; color: page.colors.muted; wrapMode: Text.Wrap }
                                    }
                                }
                                Item { Layout.fillHeight: true }
                            }
                            Rectangle { visible: serverCard.width >= 700; Layout.preferredWidth: 1; Layout.fillHeight: true; color: page.colors.edge }
                            ColumnLayout {
                                Layout.fillWidth: true; Layout.preferredWidth: serverCard.width >= 700 ? (serverGrid.width - 1) * 1.1 / 2.1 - 48 : serverGrid.width - 48; Layout.alignment: Qt.AlignTop; Layout.margins: 24; Layout.minimumWidth: 0
                                Layout.topMargin: 16; spacing: 12
                                SectionHeading {
                                    title: "接入方案配置"
                                    Label { text: page.network.receivers.length + " 台"; font.pixelSize: 13; color: page.colors.muted }
                                }
                                Label {
                                    objectName: "lbl_network_receiver_hint"
                                    Layout.fillWidth: true; text: page.network.projectMode === "station_remote_check"
                                        ? "填写接收 61850 数据的设备 IP；同一台远动机也使用 104 时，可与左侧地址一致。"
                                        : "填写接收 61850 数据的设备 IP。"
                                    color: page.colors.muted; wrapMode: Text.Wrap
                                }
                                Repeater {
                                    model: page.network.receivers.length
                                    delegate: Rectangle {
                                        required property int index
                                        readonly property var receiver: page.network.receivers[index]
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
                                                        border.color: removeReceiver.visualFocus ? page.colors.accent : "transparent"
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
                                                    NetCombo { onCard: true; implicitHeight: 34; Layout.fillWidth: true; implicitWidth: 100; model: ["远动机", "监控后台"]; currentIndex: receiver.role === "backend" ? 1 : 0; onActivated: page.network.setReceiver(index, "role", currentIndex === 0 ? "remote" : "backend") }
                                                }
                                                ColumnLayout {
                                                    Layout.fillWidth: true; Layout.preferredWidth: 1
                                                    Label { text: page.f.dual ? "A 网设备 IP" : "设备 IP"; color: page.colors.muted; font.pixelSize: 13 }
                                                    NetInput {
                                                        id: receiverInputA
                                                        objectName: "le_network_receiver_a_" + index
                                                        onCard: true; implicitHeight: 34
                                                        Layout.fillWidth: true; implicitWidth: 100
                                                        addressKind: "receiver"
                                                        configuredAddress: receiver.ip
                                                        placeholderText: "填写接收设备 IP"
                                                        onTextEdited: page.network.setReceiverDraft(index, "ip", text)
                                                        onEditingFinished: { page.network.setReceiver(index, "ip", text); draftPending = false; editedLength = -1 }
                                                    }
                                                    AddressError { input: receiverInputA }
                                                }
                                                ColumnLayout {
                                                    Layout.fillWidth: true; Layout.preferredWidth: 1
                                                    visible: page.f.dual
                                                    Label { text: "B 网设备 IP"; color: page.colors.muted; font.pixelSize: 13 }
                                                    NetInput {
                                                        id: receiverInputB
                                                        objectName: "le_network_receiver_b_" + index
                                                        onCard: true; implicitHeight: 34
                                                        Layout.fillWidth: true; implicitWidth: 100
                                                        addressKind: "receiver"
                                                        configuredAddress: receiver.ipB
                                                        placeholderText: "填写 B 网设备 IP"
                                                        onTextEdited: page.network.setReceiverDraft(index, "ipB", text)
                                                        onEditingFinished: { page.network.setReceiver(index, "ipB", text); draftPending = false; editedLength = -1 }
                                                    }
                                                    AddressError { input: receiverInputB }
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
    Rectangle {
        objectName: "bar_network_startup"
        Layout.fillWidth: true; implicitHeight: startupLayout.implicitHeight + 28
        visible: page.network.channel104Supported || page.network.serverSupported
        color: page.colors.surface
        Rectangle { width: parent.width; height: 1; color: page.colors.edge }
        GridLayout {
            id: startupLayout
            anchors.fill: parent; anchors.margins: 14
            columns: page.wide ? 3 : 1; columnSpacing: 24; rowSpacing: 10
            ColumnLayout {
                Layout.fillWidth: true; Layout.preferredWidth: 2; spacing: 3
                Label { objectName: "lbl_network_startup_title"; Layout.fillWidth: true; text: page.network.startupStatus; color: page.network.startupFailed ? page.colors.themeColor("#ff96a6", "#ce334d", "#ff889c") : page.colors.ink; font.pixelSize: 15; font.bold: true; wrapMode: Text.Wrap }
                Label { objectName: "lbl_network_startup_detail"; Layout.fillWidth: true; text: page.network.startupDetail; color: page.colors.muted; font.pixelSize: 12; wrapMode: Text.Wrap }
                Action {
                    objectName: "btn_network_edit_failed"
                    flat: true; text: "修改失败配置"; padding: 0
                    visible: page.network.startupFailed && !page.network.startupInProgress && !page.network.editingFailedConfiguration
                    enabled: page.network.canOperate && !page.network.busy && !page.network.parametersFrozen && !page.network.preview
                    onClicked: {
                        page.network.editFailedConfiguration()
                        const channels = page.network.channels
                        for (let i = 0; i < page.network.max104Channels; ++i) {
                            if (channels[i].enabled && !channels[i].connected) { revealInput(findInput(page, "le_network_104_" + i)); return }
                        }
                        revealInput(findInput(page, "le_network_ip"))
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true; Layout.preferredWidth: 1; spacing: 22
                ColumnLayout {
                    visible: page.network.channel104Supported; spacing: 2
                    Label { text: "104"; color: page.colors.ink; font.pixelSize: 12; font.bold: true }
                    Label { objectName: "lbl_network_104_status"; text: page.enabledChannels.filter(channel => channel.connected).length + " / " + page.enabledChannels.length + " 已连接"; color: page.colors.muted; font.pixelSize: 12 }
                }
                ColumnLayout {
                    visible: page.network.serverSupported; spacing: 2
                    Label { text: "61850"; color: page.colors.ink; font.pixelSize: 12; font.bold: true }
                    Label { objectName: "lbl_network_server_status"; text: page.network.serverStatus; color: page.colors.muted; font.pixelSize: 12 }
                }
                Item { Layout.fillWidth: true }
            }
            RowLayout {
                Layout.fillWidth: !page.wide; Layout.alignment: Qt.AlignRight; spacing: 12
                Action {
                    id: moreOperations; objectName: "btn_network_more"
                    text: "更多操作"
                    visible: page.network.active104 || page.network.activeServer
                    enabled: !page.network.busy && !page.network.startupInProgress && !page.network.parametersFrozen && !page.network.preview
                    onClicked: operations.popup(moreOperations, 0, -operations.height)
                    Ui.Menu {
                        id: operations; objectName: "menu_network_operations"; colors: page.colors
                        onClosed: (moreOperations.visible ? moreOperations : establishButton).forceActiveFocus(Qt.OtherFocusReason)
                        Ui.MenuItem { colors: page.colors; objectName: "btn_network_connect104"; visible: page.network.projectMode === "station_remote_check" && page.network.active104; text: "断开 104"; onTriggered: page.network.disconnect104() }
                        Ui.MenuItem { colors: page.colors; objectName: "btn_network_start_server"; visible: page.network.projectMode === "station_remote_check" && page.network.activeServer; text: "停止 61850"; onTriggered: page.network.stopServer() }
                        Ui.MenuItem { colors: page.colors; objectName: "btn_network_stop_all"; text: page.network.channel104Supported && page.network.serverSupported ? "停止全部通信" : page.network.channel104Supported ? "断开 104" : "停止 61850"; onTriggered: page.network.stopAllServices() }
                    }
                }
                Action {
                    id: establishButton; objectName: "btn_network_establish"
                    primary: true; Layout.fillWidth: !page.wide; Layout.minimumWidth: 164
                    text: page.network.startupInProgress || page.network.busy ? "正在建立…" : page.network.servicesReady ? "进入数据模拟" : page.network.startupFailed ? "重试失败项" : "建立通道"
                    enabled: page.network.canOperate && page.network.ready && !page.network.busy && !page.network.startupInProgress && !page.network.parametersFrozen && !page.network.preview
                    onClicked: page.network.establishChannels()
                }
            }
        }
    }
    Ui.Button { colors: page.colors; visible: false; text: "MMS 会话诊断（" + page.network.sessions.length + "）"; onClicked: sessions.open() }
    Ui.ThemedDialog {
        id: sessions; title: "Association、RptEna 与 Report 提交"
        colors: page.colors
        anchors.centerIn: parent; width: Math.min(900,page.width-32); height: Math.min(500,page.height-32)
        standardButtons: Dialog.Close
        contentItem: ScrollView {
            ColumnLayout {
                width: parent.width; spacing: 12
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "Report 提交计数表示已交给本地协议栈，实收和业务处理请在接收系统核对。"; color: page.colors.muted }
                Label { visible: page.network.sessions.length === 0; text: "当前没有 MMS Association"; color: page.colors.muted }
                Repeater {
                    model: page.network.sessions
                    Label {
                        required property var modelData
                        Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.colors.ink
                        text: "Association " + modelData.id + " · " + modelData.ied + " / " + modelData.accessPoint + " · " + modelData.leg + " 网 · " + modelData.remoteIp
                            + "\n已提交 " + modelData.submitted + " · 最近 " + modelData.last + " · 启用 RCB " + modelData.enabledReports + "\n" + (modelData.controls || "暂无 RCB 状态")
                    }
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
    Connections {
        target: page.network
        function onConfigurationInvalid(serverSection) { page.revealConfigurationError(serverSection) }
        function onChanged() {
            if (page.network.preview.length > 0 && !preview.opened) preview.open()
            else if (page.network.preview.length === 0 && preview.opened) preview.close()
        }
    }
}
