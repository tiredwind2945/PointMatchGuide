import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import "controls" as Ui

ColumnLayout {
    id: panel
    required property QtObject network
    required property QtObject colors
    signal refreshInterfacesRequested()
    readonly property var f: network.fields
    readonly property var deviceRows: network.devices
    onDeviceRowsChanged: updateDeviceCards()
    Component.onCompleted: updateDeviceCards()
    ListModel { id: deviceCards; dynamicRoles: true }
    function updateDeviceCards() {
        if (!deviceCards || !deviceRows) return
        // Keep the control receiving the click alive when the previous input commits.
        for (let i = 0; i < deviceRows.length; ++i) {
            const row = deviceRows[i]
            const snapshot = JSON.stringify(row)
            let existing = i
            while (existing < deviceCards.count && deviceCards.get(existing).deviceKey !== row.id)
                ++existing
            if (existing === deviceCards.count) {
                deviceCards.insert(i, {deviceKey: row.id, device: row, snapshot: snapshot})
            } else {
                if (existing !== i) deviceCards.move(existing, i, 1)
                if (deviceCards.get(i).snapshot !== snapshot)
                    deviceCards.set(i, {device: row, snapshot: snapshot})
            }
        }
        if (deviceCards.count > deviceRows.length)
            deviceCards.remove(deviceRows.length, deviceCards.count - deviceRows.length)
    }
    property var validatedInputs: ({})
    function markValidated(key) {
        if (validatedInputs[key]) return
        const next = Object.assign({}, validatedInputs); next[key] = true; validatedInputs = next
    }
    Connections { target: panel.network; function onChanged() { if (!panel.network.ready) panel.validatedInputs = ({}) } }
    readonly property bool canEdit: network.canOperate && network.ready && !network.parametersFrozen
        && !network.busy && !network.startupInProgress && !network.active104 && !network.activeServer && !network.preview
    readonly property bool station: network.projectMode === "station_remote_check"
    readonly property bool master: network.projectMode === "master_station_point_match"
    readonly property bool simulation: network.projectMode === "master_station_simulation"
    readonly property bool server: network.serverSupported
    readonly property bool client: network.channel104Supported
    readonly property string returnRouteTip: "设置模拟 IED 向远动机等接收方发送应答的路径。\n"
        + "勾选：应答经网关返回，适用于需要路由器或三层交换机转发的网络；请填写网关。\n"
        + "不勾选：应答从所选网卡直达接收方，适用于接收方在同一二层网络的情况。\n"
        + "此处只设置本机回程，接收方到本机的路径和网络策略也须允许通信。"
    readonly property var syncDevice: deviceRows.find(device => device.role === "remote" && device.enabled && device.current)
        || deviceRows.find(device => device.role === "remote" && device.enabled) || ({})
    spacing: 10

    function labelForRole(role) {
        return role === "backend" ? "监控后台" : role === "master" ? "主站对点模块" : "远动机"
    }
    function openSettings(tab, field) {
        settings.openDraft()
        if (tab !== undefined) settings.tab = tab
        if (field) Qt.callLater(function() {
            const input = findField(settings.contentItem, field)
            if (input && input.enabled && input.visible) input.forceActiveFocus(Qt.OtherFocusReason)
        })
    }
    function findField(root, name) {
        if (!root || root.objectName === name) return root
        for (const child of root.children || []) {
            const input = findField(child, name)
            if (input) return input
        }
        return null
    }
    function revealAdvancedField(name) {
        if (/^le_network_(shared|uplink)_(mask|gateway)/.test(name))
            networkSection.expanded = true
        const advanced = /^le_network_device_uplink_(mask|gateway)_(\d+)$/.exec(name)
        if (advanced && deviceRows[Number(advanced[2])]) {
            const id = deviceRows[Number(advanced[2])].id
            if (!devicesGrid.advanced104ById[id]) devicesGrid.toggleAdvanced104(id)
        }
    }

    component Input: Ui.Field {
        id: inputControl
        property string fieldKey: ""
        property string deviceId: ""
        property string value: ""
        property string kind: ""
        readonly property string addressKind: kind
        property bool editable: panel.canEdit
        property bool draftPending: false
        property bool validationRequested: !!panel.validatedInputs[deviceId + ":" + fieldKey]
        property bool wasFocused: false
        property int editedLength: -1
        readonly property string validationError: kind.length > 0 && enabled && visible
            && (validationRequested || (!activeFocus && text.length > 0))
            ? panel.network.addressInputError(kind, text) : ""
        readonly property bool requiredValueMissing: kind.length > 0 && kind !== "clientGateway"
            && enabled && visible && text.trim().length === 0
        colors: panel.colors; compact: true; implicitHeight: 38
        enabled: editable
        placeholderText: "请填写"
        maximumLength: kind.length > 0 ? Math.max(15, editedLength >= 0 ? editedLength : value.length) : 32767
        inputMethodHints: kind.length > 0 ? Qt.ImhFormattedNumbersOnly | Qt.ImhNoPredictiveText : Qt.ImhNone
        validator: kind.length > 0 ? addressShape : null
        RegularExpressionValidator { id: addressShape; regularExpression: /[0-9]{0,3}(\.[0-9]{0,3}){0,3}/ }
        onValueChanged: if (!activeFocus) { editedLength = -1; draftPending = false }
        Binding {
            target: inputControl; property: "text"
            value: inputControl.value.substring(0, inputControl.maximumLength)
            when: !inputControl.activeFocus && !inputControl.draftPending
            restoreMode: Binding.RestoreNone
        }
        onActiveFocusChanged: {
            if (activeFocus) {
                wasFocused = true
                if (kind.length > 0 && text.length > 0 && panel.network.addressInputError(kind, text).length > 0) validationRequested = true
            } else if (wasFocused) {
                validationRequested = true
                panel.markValidated(deviceId + ":" + fieldKey)
            }
        }
        onTextEdited: {
            editedLength = text.length; draftPending = true
            if (deviceId) panel.network.setDeviceFieldDraft(deviceId, fieldKey, text)
            else panel.network.setFieldDraft(fieldKey, text)
        }
        onEditingFinished: {
            const commit = draftPending
            const id = deviceId
            const key = fieldKey
            const edited = text
            // Save the draft locally before publishing an update to the bound value.
            if (commit) { validationRequested = true; panel.markValidated(id + ":" + key) }
            draftPending = false; editedLength = -1
            if (commit) {
                if (id) panel.network.setDeviceField(id, key, edited)
                else panel.network.setField(key, edited)
            }
        }
        ToolTip {
            objectName: "tip_" + inputControl.objectName + "_error"
            parent: inputControl
            visible: inputControl.validationError.length > 0 && (inputControl.hovered || inputControl.activeFocus)
            text: inputControl.validationError
            delay: inputControl.activeFocus ? 0 : 300
            width: Math.min(implicitWidth, 360)
        }
        background: Rectangle {
            radius: 6
            color: panel.colors.themeColor("#243044", "#f7f9fc", "#182433")
            border.color: inputControl.validationError ? panel.colors.themeColor("#ff96a6", "#ce334d", "#ff889c")
                : panel.colors.edge
            border.width: 1
        }
    }
    component Card: Ui.Combo {
        property string fieldKey: ""
        property string deviceId: ""
        property string value: ""
        colors: panel.colors; compact: true; implicitHeight: 38
        popupPreferredWidth: Math.max(width, 360)
        enabled: panel.canEdit
        model: panel.network.interfaces
        textRole: "title"; valueRole: "name"
        currentIndex: {
            for (let i = 0; i < model.length; ++i) if (model[i].name === value) return i
            return -1
        }
        displayText: currentIndex < 0 ? (value ? value + " · 网卡未找到" : model.length ? "请选择网卡" : "无可选网卡") : currentText
        onActivated: {
            if (deviceId) panel.network.setDeviceField(deviceId, fieldKey, currentValue)
            else panel.network.setField(fieldKey, currentValue)
        }
    }
    component LabeledInput: ColumnLayout {
        property string title: ""
        property alias fieldKey: input.fieldKey
        property alias deviceId: input.deviceId
        property alias value: input.value
        property alias kind: input.kind
        property alias editable: input.editable
        property alias inputName: input.objectName
        Layout.fillWidth: true; Layout.minimumWidth: 120; spacing: 5
        Label { text: parent.title; color: panel.colors.muted; font.pixelSize: 12; Layout.fillWidth: true; wrapMode: Text.Wrap }
        Input { id: input; Layout.fillWidth: true }
    }
    component LabeledCard: ColumnLayout {
        property string title: ""
        property alias fieldKey: card.fieldKey
        property alias deviceId: card.deviceId
        property alias value: card.value
        property alias inputName: card.objectName
        Layout.fillWidth: true; Layout.minimumWidth: 120; spacing: 5
        Label { text: parent.title; color: panel.colors.muted; font.pixelSize: 12 }
        Card { id: card; Layout.fillWidth: true }
    }
    component Action: Ui.Button { colors: panel.colors }
    component AccessOption: Action {
        id: accessOption
        implicitWidth: contentItem.implicitWidth + 24; implicitHeight: 30
        leftPadding: 12; rightPadding: 12; topPadding: 0; bottomPadding: 0
        font.pixelSize: 12
        contentItem: Label {
            text: accessOption.text; font: accessOption.font
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
            color: accessOption.checked ? panel.colors.accent : panel.colors.ink
        }
        background: Rectangle {
            radius: 4
            color: accessOption.checked || accessOption.hovered
                ? panel.colors.themeColor("#294363", "#e9f0ff", "#263b58") : "transparent"
            border.color: accessOption.focusBorderVisible ? panel.colors.accent : "transparent"
        }
    }
    component AddAction: Action {
        id: addAction
        implicitWidth: contentItem.implicitWidth + 24; implicitHeight: 34
        leftPadding: 12; rightPadding: 12; font.pixelSize: 12
        background: Rectangle {
            radius: 6
            color: addAction.hovered || addAction.down ? panel.colors.surface : "transparent"
            Shape {
                id: addOutline; anchors.fill: parent
                ShapePath {
                    strokeColor: addAction.hovered || addAction.focusBorderVisible ? panel.colors.accent : panel.colors.edge
                    strokeWidth: 1; strokeStyle: ShapePath.DashLine; dashPattern: [4, 3]; fillColor: "transparent"
                    startX: 6.5; startY: 0.5
                    PathLine { x: addOutline.width - 6.5; y: 0.5 }
                    PathQuad { x: addOutline.width - 0.5; y: 6.5; controlX: addOutline.width - 0.5; controlY: 0.5 }
                    PathLine { x: addOutline.width - 0.5; y: addOutline.height - 6.5 }
                    PathQuad { x: addOutline.width - 6.5; y: addOutline.height - 0.5; controlX: addOutline.width - 0.5; controlY: addOutline.height - 0.5 }
                    PathLine { x: 6.5; y: addOutline.height - 0.5 }
                    PathQuad { x: 0.5; y: addOutline.height - 6.5; controlX: 0.5; controlY: addOutline.height - 0.5 }
                    PathLine { x: 0.5; y: 6.5 }
                    PathQuad { x: 6.5; y: 0.5; controlX: 0.5; controlY: 0.5 }
                }
            }
        }
    }
    component SntpPanel: Rectangle {
        Layout.fillWidth: true; implicitHeight: timeContent.implicitHeight + 36
        radius: 10; color: panel.colors.surface; border.color: panel.colors.edge
        ColumnLayout {
            id: timeContent; anchors.fill: parent; anchors.margins: 18; spacing: 14
            RowLayout {
                Layout.fillWidth: true
                Label { text: "SNTP 对时设置"; font.pixelSize: 14; font.bold: true; color: panel.colors.ink }
                Label { visible: !!panel.syncDevice.id; text: panel.labelForRole(panel.syncDevice.role || "remote"); font.pixelSize: 12; color: panel.colors.muted; Layout.fillWidth: true }
                Item { visible: !panel.syncDevice.id; Layout.fillWidth: true }
                Ui.CheckBox { objectName: !panel.syncDevice.id ? "chk_network_sntp_new" : ""; colors: panel.colors; visible: !panel.syncDevice.id; text: "SNTP 对时"; checked: !!panel.f.sync; enabled: panel.canEdit; onClicked: panel.network.setField("sync", checked) }
            }
            GridLayout {
                visible: !!panel.f.sync; Layout.fillWidth: true; columns: width >= 650 ? 3 : 1; columnSpacing: 14; rowSpacing: 10
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 5
                    Label { text: "对时来源"; font.pixelSize: 12; color: panel.colors.muted }
                    Ui.Combo {
                        objectName: "cmb_network_sntp_source"; colors: panel.colors; compact: true; implicitHeight: 34
                        enabled: panel.canEdit; Layout.fillWidth: true
                        model: [{text: "对时 IP", value: "other"}]
                            .concat(panel.client && !panel.master ? [{text: "104 上行", value: "uplink"}] : [])
                            .concat(panel.server ? [{text: "61850 下行（A 网）", value: "downlink"}] : [])
                            .concat(panel.server && panel.f.dual ? [{text: "61850 下行（B 网）", value: "downlinkB"}] : [])
                        textRole: "text"; valueRole: "value"
                        currentIndex: Math.max(0, model.findIndex(item => item.value === panel.f.sntpSide))
                        onActivated: panel.network.setField("sntpSide", currentValue)
                    }
                }
                LabeledInput {
                    title: "对时 IP"; inputName: "le_network_device_sntp_ip"; fieldKey: "sntpIp"
                    editable: panel.canEdit && (!panel.f.sntpSide || panel.f.sntpSide === "other")
                    value: (!panel.f.sntpSide || panel.f.sntpSide === "other") ? (panel.f.sntpIp || "")
                        : ((panel.f.sntpSide === "uplink" ? panel.syncDevice.ip104 : panel.f.sntpSide === "downlinkB" ? panel.syncDevice.ipB : panel.syncDevice.ip) || "")
                    kind: "sntpIp"
                }
                LabeledCard { visible: !panel.f.sntpSide || panel.f.sntpSide === "other"; title: "本机网卡"; fieldKey: "sntpCard"; value: panel.f.sntpCard || "" }
                LabeledInput {
                    visible: !!panel.f.sntpSide && panel.f.sntpSide !== "other"; title: "本机网卡"; editable: false
                    value: (panel.f.directLink ? (panel.f.sntpSide === "uplink" ? panel.syncDevice.clientCard : panel.syncDevice.directInterface) : (panel.server ? panel.f.netcard : panel.f.clientCard)) || ""
                }
            }
            Label { visible: !!panel.f.sync; text: panel.network.timeSyncStatus; color: panel.colors.muted; Layout.fillWidth: true; wrapMode: Text.Wrap }
        }
    }
    ScrollView {
        id: scroll
        objectName: "scv_network_devices"
        Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 0
        contentWidth: availableWidth; contentHeight: content.implicitHeight
        clip: true
        ScrollBar.vertical: Ui.ScrollBar {
            parent: scroll; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.right: parent.right
            colors: panel.colors
        }
        ColumnLayout {
            id: content
            width: scroll.availableWidth; spacing: 12
            ColumnLayout {
                id: networkSection
                Layout.fillWidth: true; spacing: 10
                property bool expanded: false
                RowLayout {
                    Layout.fillWidth: true; spacing: 8
                    Label { text: panel.server ? "接入方式" : "本机网络"; font.pixelSize: 14; font.bold: true; color: panel.colors.ink }
                    Action { objectName: "btn_network_refresh_devices"; text: "↻"; flat: true; implicitWidth: 36; implicitHeight: 36; leftPadding: 4; rightPadding: 4; font.pixelSize: 22; Accessible.name: "刷新网卡"; enabled: panel.canEdit; onClicked: panel.refreshInterfacesRequested(); ToolTip.visible: hovered; ToolTip.text: "刷新网卡"; ToolTip.delay: 400 }
                    Item { Layout.fillWidth: true }
                    Action {
                        id: iedSummary
                        objectName: "btn_network_ied_summary"
                        visible: panel.server; enabled: panel.network.ready; flat: true
                        implicitWidth: contentItem.implicitWidth; implicitHeight: 34
                        leftPadding: 0; rightPadding: 0
                        text: "模拟 IED  " + panel.network.fields.selectedCount + " 台"
                        contentItem: Label {
                            text: iedSummary.text; font.pixelSize: 12
                            color: iedSummary.hovered ? panel.colors.accent : panel.colors.muted
                            verticalAlignment: Text.AlignVCenter
                        }
                        onClicked: panel.openSettings(1)
                    }
                    Action {
                        objectName: "btn_network_settings"
                        implicitWidth: 34; implicitHeight: 34
                        leftPadding: 7; rightPadding: 7; topPadding: 7; bottomPadding: 7
                        display: AbstractButton.IconOnly
                        icon.source: "qrc:/qml/assets/channelsettings.svg"
                        icon.width: 18; icon.height: 18; icon.color: panel.colors.ink
                        Accessible.name: "通道设置"; enabled: panel.network.ready; onClicked: panel.openSettings()
                        ToolTip.visible: hovered; ToolTip.text: "通道设置"; ToolTip.delay: 400
                    }
                    Rectangle {
                        objectName: "sep_network_access_settings"
                        visible: panel.server; implicitWidth: 1; implicitHeight: 24
                        color: panel.colors.edge
                        Accessible.ignored: true
                    }
                    Rectangle {
                        visible: panel.server; implicitWidth: accessOptions.implicitWidth + 6; implicitHeight: accessOptions.implicitHeight + 6
                        radius: 6; color: panel.colors.themeColor("#19273b", "#f0f3f8", "#1c2c43")
                        Row {
                            id: accessOptions; anchors.centerIn: parent; spacing: 0
                            AccessOption { objectName: "btn_network_access_switch_new"; text: "交换机接入"; checkable: true; checked: !panel.f.directLink; enabled: panel.canEdit; onClicked: panel.network.setField("directLink", false) }
                            AccessOption { objectName: "btn_network_access_direct_new"; text: "多网卡直连"; checkable: true; checked: panel.f.directLink; enabled: panel.canEdit && panel.f.directLinkSupported && !panel.f.dual; onClicked: panel.network.setField("directLink", true) }
                        }
                    }
                }
                Rectangle {
                    visible: !panel.server || !panel.f.directLink
                    Layout.fillWidth: true; implicitHeight: sharedLayout.implicitHeight + 32
                    radius: 10; color: panel.colors.themeColor("#202b3c", "#f7f9fc", "#172233"); border.color: panel.colors.edge
                    ColumnLayout {
                        id: sharedLayout; anchors.fill: parent; anchors.margins: 16; spacing: 8
                        GridLayout {
                            Layout.fillWidth: true; columns: width >= 600 ? 2 : 1; columnSpacing: 16; rowSpacing: 10
                            LabeledCard { title: "本机网卡"; inputName: panel.server ? "cmb_network_shared_card" : "cmb_network_uplink_card"; fieldKey: panel.server ? "netcard" : "clientCard"; value: panel.server ? (panel.f.netcard || "") : (panel.f.clientCard || "") }
                            RowLayout {
                                Layout.fillWidth: true; spacing: 10
                                LabeledInput { title: panel.server && panel.f.dual ? "本机 IP A" : "本机 IP"; inputName: panel.server ? "le_network_shared_ip" : "le_network_uplink_ip"; fieldKey: panel.server ? "ip" : "clientIp"; value: panel.server ? (panel.f.ip || "") : (panel.f.clientIp || ""); kind: panel.server ? "ip" : "clientIp" }
                                Ui.CheckBox {
                                    objectName: "chk_network_route_gateway_a"; colors: panel.colors
                                    Layout.alignment: Qt.AlignBottom; Layout.bottomMargin: 7
                                    visible: panel.server; enabled: panel.canEdit; text: "经网关回程"
                                    checked: !!(!panel.f.dual && panel.f.side === "B" ? panel.f.routeViaGatewayB : panel.f.routeViaGatewayA)
                                    onClicked: { if (checked) networkSection.expanded = true; panel.network.setField(!panel.f.dual && panel.f.side === "B" ? "routeViaGatewayB" : "routeViaGatewayA", checked) }
                                    ToolTip.visible: hovered; ToolTip.delay: 400
                                    ToolTip.text: panel.returnRouteTip
                                }
                            }
                            RowLayout {
                                visible: panel.server && panel.f.dual; Layout.fillWidth: true; spacing: 10
                                LabeledInput { title: "本机 IP B"; inputName: "le_network_shared_ip_b"; fieldKey: "ipB"; value: panel.f.ipB || ""; kind: "ip" }
                                Ui.CheckBox {
                                    objectName: "chk_network_route_gateway_b"; colors: panel.colors
                                    Layout.alignment: Qt.AlignBottom; Layout.bottomMargin: 7
                                    enabled: panel.canEdit; text: "经网关回程"; checked: !!panel.f.routeViaGatewayB
                                    onClicked: { if (checked) networkSection.expanded = true; panel.network.setField("routeViaGatewayB", checked) }
                                    ToolTip.visible: hovered; ToolTip.delay: 400
                                    ToolTip.text: panel.returnRouteTip
                                }
                            }
                        }
                        Label { visible: panel.server && panel.f.dual; text: "61850 A、B 网地址共用一条物理链路，不具备链路冗余。"; color: panel.colors.muted; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
                        Action { objectName: "btn_network_shared_advanced"; text: "子网掩码与默认网关  " + (networkSection.expanded ? "⌃" : "⌄"); flat: true; onClicked: networkSection.expanded = !networkSection.expanded }
                        GridLayout {
                            visible: networkSection.expanded; Layout.fillWidth: true; columns: width >= 600 ? 2 : 1; columnSpacing: 16; rowSpacing: 10
                            LabeledInput { title: panel.server && panel.f.dual ? "A 网子网掩码" : "子网掩码"; inputName: panel.server ? "le_network_shared_mask" : "le_network_uplink_mask"; fieldKey: panel.server ? "mask" : "clientMask"; value: panel.server ? (panel.f.mask || "") : (panel.f.clientMask || ""); kind: "mask" }
                            LabeledInput { title: panel.server && panel.f.routeViaGatewayA ? (panel.f.dual ? "A 网网关（必填）" : "默认网关（必填）") : (panel.server && panel.f.dual ? "A 网网关（选填）" : "默认网关（选填）"); inputName: panel.server ? "le_network_shared_gateway" : "le_network_uplink_gateway"; fieldKey: panel.server ? "gateway" : "clientGateway"; value: panel.server ? (panel.f.gateway || "") : (panel.f.clientGateway || ""); kind: "clientGateway" }
                            LabeledInput { visible: panel.server && panel.f.dual; title: "B 网子网掩码"; inputName: "le_network_shared_mask_b"; fieldKey: "maskB"; value: panel.f.maskB || ""; kind: "mask" }
                            LabeledInput { visible: panel.server && panel.f.dual; title: panel.f.routeViaGatewayB ? "B 网网关（必填）" : "B 网网关（选填）"; fieldKey: "gatewayB"; value: panel.f.gatewayB || ""; kind: "clientGateway" }
                        }
                    }
                }
                Label {
                    visible: panel.server && !panel.f.directLink
                    Layout.fillWidth: true
                    text: "分别填写设备的通信地址。"
                    color: panel.colors.muted
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }
            }
            GridLayout {
                id: devicesGrid
                objectName: "grid_network_devices"
                property var advanced104ById: ({})
                function toggleAdvanced104(id) {
                    const states = Object.assign({}, advanced104ById)
                    states[id] = !states[id]
                    advanced104ById = states
                }
                Layout.fillWidth: true
                columns: width > 800 && panel.deviceRows.length > 1 ? 2 : 1
                columnSpacing: 16; rowSpacing: 16
                Repeater {
                    model: deviceCards
                    delegate: Rectangle {
                        id: deviceCard
                        required property var device
                        required property int index
                        readonly property bool has104: panel.client && (device.role === "master" || device.role === "remote" && !panel.master)
                        readonly property bool hasServer: panel.server && device.role !== "master"
                        readonly property int roleCount: panel.deviceRows.filter(item => item.role === device.role).length
                        readonly property bool requiredDevice: (panel.master || panel.station || panel.simulation)
                            && roleCount === 1 && !!device.enabled
                        readonly property bool advanced104: !!devicesGrid.advanced104ById[device.id]
                        readonly property int bottomPadding: panel.station && panel.f.directLink && has104 && !advanced104 ? 8 : 20
                        Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumWidth: 0
                        Layout.preferredWidth: devicesGrid.columns === 1 ? devicesGrid.width
                            : panel.station ? (devicesGrid.width - devicesGrid.columnSpacing) * (index % 2 === 0 ? 1.6 / 2.6 : 1 / 2.6)
                            : (devicesGrid.width - devicesGrid.columnSpacing) / 2
                        implicitHeight: deviceContent.implicitHeight + deviceContent.anchors.margins + bottomPadding
                        radius: 10; color: panel.colors.surface; border.color: panel.colors.edge
                        ColumnLayout {
                            id: deviceContent; anchors.fill: parent; anchors.margins: 20; spacing: 14
                            anchors.bottomMargin: deviceCard.bottomPadding
                            GridLayout {
                                Layout.fillWidth: true; columns: width >= 400 ? 2 : 1
                                columnSpacing: 8; rowSpacing: 8
                                RowLayout {
                                    Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 12
                                    Rectangle {
                                        Layout.preferredWidth: 38; Layout.preferredHeight: 38; radius: 9
                                        color: panel.colors.themeColor("#164b8b", "#eaf2ff", "#1c2b3f")
                                        Accessible.ignored: true
                                        Image {
                                            anchors.centerIn: parent; width: 21; height: 21
                                            source: deviceCard.device.role === "backend"
                                                ? (panel.colors.dark ? "qrc:/qml/assets/networkserverdark.svg" : "qrc:/qml/assets/networkserver.svg")
                                                : (panel.colors.dark ? "qrc:/qml/assets/networktransferdark.svg" : "qrc:/qml/assets/networktransfer.svg")
                                            sourceSize: Qt.size(21, 21)
                                        }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 4
                                        Label {
                                            text: panel.labelForRole(deviceCard.device.role) + (deviceCard.roleCount > 1 ? " "
                                                + panel.deviceRows.slice(0, deviceCard.index + 1).filter(item => item.role === deviceCard.device.role).length : "")
                                            font.pixelSize: 15; font.bold: true; color: panel.colors.ink; Layout.fillWidth: true; elide: Text.ElideRight
                                        }
                                        RowLayout {
                                            spacing: 6
                                            Repeater {
                                                model: (deviceCard.has104 ? ["104"] : []).concat(deviceCard.hasServer ? ["61850"] : [])
                                                delegate: Rectangle {
                                                    required property string modelData
                                                    implicitWidth: protocolLabel.implicitWidth + 12; implicitHeight: 19; radius: 3
                                                    color: panel.colors.themeColor("#164b8b", "#edf2f8", "#1c2b3f")
                                                    Label { id: protocolLabel; anchors.centerIn: parent; text: parent.modelData; font.pixelSize: 11; color: panel.colors.muted }
                                                }
                                            }
                                        }
                                    }
                                }
                                Flow {
                                    Layout.fillWidth: true; Layout.minimumWidth: 0
                                    Layout.preferredHeight: implicitHeight
                                    spacing: 6; layoutDirection: Qt.RightToLeft
                                    Ui.CheckBox { objectName: "chk_network_device_enabled_" + deviceCard.index; colors: panel.colors; visible: !deviceCard.requiredDevice; text: "启用"; checked: !!deviceCard.device.enabled; enabled: panel.canEdit; onClicked: panel.network.setDeviceField(deviceCard.device.id, "enabled", checked) }
                                    Ui.CheckBox { objectName: "chk_network_device_carrier_" + deviceCard.index; colors: panel.colors; visible: panel.server && !panel.client && panel.f.directLink; text: "IED 网卡"; checked: !!deviceCard.device.iedCarrier; enabled: panel.canEdit && deviceCard.device.enabled; onClicked: panel.network.setDeviceField(deviceCard.device.id, "iedCarrier", checked) }
                                    Ui.CheckBox { objectName: deviceCard.device.id === panel.syncDevice.id ? "chk_network_sntp_new" : ""; colors: panel.colors; visible: deviceCard.device.id === panel.syncDevice.id; text: "SNTP 对时"; checked: !!panel.f.sync; enabled: panel.canEdit; onClicked: panel.network.setField("sync", checked) }
                                    Ui.CheckBox {
                                        objectName: "chk_network_device_current_" + deviceCard.index; colors: panel.colors
                                        visible: (deviceCard.has104 || deviceCard.device.role === "remote")
                                            && panel.deviceRows.filter(item => item.role === deviceCard.device.role && item.enabled).length > 1
                                        text: deviceCard.has104 ? "当前对点" : "当前设备"
                                        checked: !!deviceCard.device.current
                                        enabled: panel.canEdit && !!deviceCard.device.enabled
                                        nextCheckState: function() { return checkState }
                                        onClicked: panel.network.setCurrentDevice(deviceCard.device.id)
                                    }
                                    Action { objectName: "btn_network_remove_device_" + deviceCard.index; text: "×"; flat: true; visible: !deviceCard.requiredDevice; enabled: panel.canEdit; onClicked: panel.network.removeDevice(deviceCard.device.id) }
                                }
                            }
                            GridLayout {
                                id: protocolGroups
                                Layout.fillWidth: true
                                columns: deviceCard.has104 && deviceCard.hasServer && width >= 430 ? 2 : 1
                                columnSpacing: 30; rowSpacing: 16
                                ColumnLayout {
                                    visible: deviceCard.has104; enabled: !!deviceCard.device.enabled; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredWidth: protocolGroups.columns === 2 ? (protocolGroups.width - protocolGroups.columnSpacing) / 2 : protocolGroups.width; Layout.alignment: Qt.AlignTop; spacing: 10
                                    RowLayout {
                                        Layout.fillWidth: true; Layout.preferredHeight: 36
                                        Label { text: panel.station ? "104 上行" : "104 连接"; font.bold: true; font.pixelSize: 13; color: panel.colors.ink }
                                        Label { text: panel.master ? "接收主站点位" : "连接远动机"; font.pixelSize: 11; color: panel.colors.muted; Layout.fillWidth: true; elide: Text.ElideRight }
                                    }
                                    LabeledInput { editable: {
                                        const channel = panel.network.channels[deviceCard.device.channelIndex]
                                        return panel.canEdit || (panel.network.editingFailedConfiguration && !panel.network.busy
                                            && !panel.network.startupInProgress && !panel.network.parametersFrozen
                                            && !panel.network.preview && panel.network.canOperate && panel.network.ready
                                            && !!channel && !channel.connected && panel.network.canEditChannel(deviceCard.device.channelIndex))
                                    } title: panel.master ? "主站对点模块 IP" : panel.station ? "远动机上行 IP" : "远动机 IP"; inputName: "le_network_device_104_" + deviceCard.index; deviceId: deviceCard.device.id; fieldKey: "ip104"; value: deviceCard.device.ip104 || ""; kind: "104" }
                                    LabeledCard { visible: panel.f.directLink; title: "本机网卡"; inputName: "cmb_network_device_uplink_card_" + deviceCard.index; deviceId: deviceCard.device.id; fieldKey: "clientCard"; value: deviceCard.device.clientCard || "" }
                                    LabeledInput { visible: panel.f.directLink; title: "本机 IP"; inputName: "le_network_device_uplink_ip_" + deviceCard.index; deviceId: deviceCard.device.id; fieldKey: "clientIp"; value: deviceCard.device.clientIp || ""; kind: "clientIp" }
                                    Action { objectName: "btn_network_device_advanced104_" + deviceCard.index; visible: panel.f.directLink; text: "104 " + (panel.station ? "上行" : "连接") + " · 掩码与网关  " + (deviceCard.advanced104 ? "⌃" : "⌄"); flat: true; onClicked: devicesGrid.toggleAdvanced104(deviceCard.device.id) }
                                    LabeledInput { visible: panel.f.directLink && deviceCard.advanced104; title: "子网掩码"; inputName: "le_network_device_uplink_mask_" + deviceCard.index; deviceId: deviceCard.device.id; fieldKey: "clientMask"; value: deviceCard.device.clientMask || ""; kind: "mask" }
                                    LabeledInput { visible: panel.f.directLink && deviceCard.advanced104; title: "默认网关（选填）"; inputName: "le_network_device_uplink_gateway_" + deviceCard.index; deviceId: deviceCard.device.id; fieldKey: "clientGateway"; value: deviceCard.device.clientGateway || ""; kind: "clientGateway" }
                                }
                                ColumnLayout {
                                    visible: deviceCard.hasServer; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredWidth: protocolGroups.columns === 2 ? (protocolGroups.width - protocolGroups.columnSpacing) / 2 : protocolGroups.width; Layout.alignment: Qt.AlignTop; spacing: 10
                                    RowLayout {
                                        Layout.fillWidth: true; Layout.preferredHeight: 36
                                        Label { text: panel.station && deviceCard.has104 ? "61850 下行" : "61850 接入"; font.bold: true; font.pixelSize: 13; color: panel.colors.ink }
                                        Label { text: "接收模拟 IED 数据"; font.pixelSize: 11; color: panel.colors.muted; Layout.fillWidth: true; elide: Text.ElideRight }
                                        Action { objectName: deviceCard.index === panel.deviceRows.findIndex(item => item.role !== "master") ? "btn_network_single_new" : ""; visible: deviceCard.index === panel.deviceRows.findIndex(item => item.role !== "master"); text: "单网"; flat: true; compact: true; implicitWidth: 48; leftPadding: 6; rightPadding: 6; checkable: true; checked: !panel.f.dual; enabled: panel.canEdit && !panel.f.directLink; onClicked: panel.network.setField("dual", false) }
                                        Action { objectName: deviceCard.index === panel.deviceRows.findIndex(item => item.role !== "master") ? "btn_network_dual_new" : ""; visible: deviceCard.index === panel.deviceRows.findIndex(item => item.role !== "master"); text: "双网"; flat: true; compact: true; implicitWidth: 48; leftPadding: 6; rightPadding: 6; checkable: true; checked: panel.f.dual; enabled: panel.canEdit && !panel.f.directLink; onClicked: panel.network.setField("dual", true) }
                                    }
                                    GridLayout {
                                        enabled: !!deviceCard.device.enabled; Layout.fillWidth: true; columns: panel.f.dual && width >= 260 ? 2 : 1; columnSpacing: 14; rowSpacing: 10
                                        LabeledInput { title: panel.f.dual ? "A 网设备 IP" : (panel.station && deviceCard.has104 ? "远动机下行 IP" : panel.labelForRole(deviceCard.device.role) + " IP"); inputName: "le_network_device_a_" + deviceCard.index; deviceId: deviceCard.device.id; fieldKey: "ip"; value: deviceCard.device.ip || ""; kind: "receiver" }
                                        LabeledInput { visible: panel.f.dual; title: "B 网设备 IP"; inputName: "le_network_device_b_" + deviceCard.index; deviceId: deviceCard.device.id; fieldKey: "ipB"; value: deviceCard.device.ipB || ""; kind: "receiver" }
                                    }
                                    LabeledCard { enabled: !!deviceCard.device.enabled; visible: panel.f.directLink; title: "本机网卡"; inputName: "cmb_network_device_card_" + deviceCard.index; deviceId: deviceCard.device.id; fieldKey: "directInterface"; value: deviceCard.device.directInterface || "" }
                                }
                            }
                            Item { Layout.fillHeight: true }
                        }
                        Rectangle {
                            visible: protocolGroups.columns === 2 && deviceCard.has104 && deviceCard.hasServer
                            x: deviceContent.x + protocolGroups.x + protocolGroups.width / 2
                            y: deviceContent.y + protocolGroups.y
                            width: 1; height: protocolGroups.height; color: panel.colors.edge
                        }
                    }
                }
            }
            SntpPanel { visible: !!panel.f.sync || !panel.syncDevice.id }
            RowLayout {
                visible: !panel.master; Layout.fillWidth: true; spacing: 8
                AddAction { objectName: "btn_network_add_remote"; text: "＋ 添加远动机"; visible: !panel.master; enabled: panel.canEdit; onClicked: panel.network.addDevice("remote") }
                AddAction { objectName: "btn_network_add_backend"; text: "＋ 添加监控后台"; visible: panel.server; enabled: panel.canEdit; onClicked: panel.network.addDevice("backend") }
                Item { Layout.fillWidth: true }
            }
        }
    }
    Dialog {
        id: settings
        objectName: "dlg_network_settings"
        parent: Overlay.overlay; anchors.centerIn: parent
        width: Math.min(680, parent.width - 32); height: Math.min(tab === 1 ? 706 : 466, parent.height - 32)
        modal: true; padding: 0; standardButtons: Dialog.NoButton
        property var draft: ({})
        property var selected: []
        property bool saving: false
        property bool stale: false
        readonly property bool readOnly: !panel.canEdit || stale
        closePolicy: saving ? Popup.NoAutoClose : Popup.CloseOnEscape
        property int tab: 0
        function openDraft() {
            draft = panel.network.configurationDraft()
            selected = (draft.selectedIeds || []).slice()
            tab = panel.client ? 0 : 1; stale = false; search.text = ""
            iedSearchDelay.stop(); panel.network.filterIeds("", panel.f.dual)
            open()
        }
        function setDraft(key, value) {
            let next = Object.assign({}, draft)
            next.fields = Object.assign({}, next.fields)
            next.fields[key] = value
            draft = next
        }
        function toggle(name, checked) {
            let list = selected.filter(item => item !== name)
            if (checked) list.push(name)
            selected = list
        }
        function saveDraft() {
            const f = draft.fields || {}
            if (panel.client && (!(Number(f.port104) >= 1 && Number(f.port104) <= 65535)
                    || !(Number(f.asdu) >= 1 && Number(f.asdu) <= (Number(f.commonAddressSize) === 1 ? 254 : 65535))
                    || !(Number(f.timeout) >= 100 && Number(f.timeout) <= 60000)
                    || (panel.master && (!/^[+-]?[0-9]+$/.test(String(f.receiveIoaOffset))
                        || !(Number(f.receiveIoaOffset) >= -16777215 && Number(f.receiveIoaOffset) <= 16777215))))) {
                settingsResult.showResult("无法保存通道设置", "请检查 104 端口、公共地址、超时和接收 IOA 偏移。", true); return
            }
            if (panel.server && !panel.f.directLink && (panel.network.addressInputError("mask", String(f.mask || ""))
                    || (panel.f.dual && panel.network.addressInputError("mask", String(f.maskB || ""))))) {
                settingsResult.showResult("无法保存通道设置", "请填写有效的 IED 地址子网掩码。", true); return
            }
            const result = Object.assign({}, draft, {selectedIeds: selected})
            if (panel.network.applyConfigurationDraft(result)) saving = true
            else settingsResult.showResult("无法保存通道设置", "无法保存设置，请检查配置或通信状态。", true)
        }
        Connections {
            target: panel.network
            function onSettingsSaveFinished(message, projectChanged) {
                if (!settings.saving) return
                settings.saving = false
                settings.stale = projectChanged
                if (message.length === 0) {
                    settings.close()
                    settingsResult.showResult("通道设置已保存", "保存的设置将在建立通道时生效。", false)
                } else settingsResult.showResult("通道设置保存失败", message, true)
            }
        }
        onClosed: { iedSearchDelay.stop(); panel.network.filterIeds("", panel.f.dual) }
        Timer { id: iedSearchDelay; interval: 120; onTriggered: panel.network.filterIeds(search.text, panel.f.dual) }
        background: Rectangle { radius: 10; color: panel.colors.surface; border.color: panel.colors.edge }
        header: Item {
            implicitHeight: 85
            ColumnLayout {
                anchors.fill: parent; anchors.leftMargin: 24; anchors.rightMargin: 24
                anchors.topMargin: 16; anchors.bottomMargin: 8; spacing: 3
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: "通道设置"; font.pixelSize: 18; font.bold: true; color: panel.colors.ink; Layout.fillWidth: true }
                    Action {
                        text: "×"; Accessible.name: "关闭通道设置"; flat: true; compact: true
                        implicitWidth: 32; font.pixelSize: 22; enabled: !settings.saving
                        onClicked: settings.close()
                    }
                }
                Label { text: settings.readOnly ? "通信运行期间可查看配置" : "配置协议参数与模拟 IED 范围"; font.pixelSize: 12; color: panel.colors.muted; Layout.fillWidth: true }
            }
        }
        component SettingsTab: Button {
            id: tabButton
            property bool selected: false
            checkable: true; checked: selected
            implicitWidth: tabLabel.implicitWidth; implicitHeight: 40
            padding: 0
            contentItem: Label {
                id: tabLabel; text: tabButton.text; verticalAlignment: Text.AlignVCenter
                color: tabButton.selected ? panel.colors.accent : panel.colors.muted
                font.pixelSize: 14; font.bold: tabButton.selected
            }
            background: Item {
                Rectangle {
                    anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                    height: 2; color: tabButton.selected ? panel.colors.accent : "transparent"
                }
            }
        }
        contentItem: ColumnLayout {
            spacing: 0
            RowLayout {
                Layout.fillWidth: true; Layout.leftMargin: 24; Layout.rightMargin: 24; spacing: 24
                SettingsTab { objectName: "btn_network_settings_104"; text: "104 参数"; visible: panel.client; selected: settings.tab === 0; onClicked: settings.tab = 0 }
                SettingsTab { objectName: "btn_network_settings_61850"; text: "61850 与模拟 IED"; visible: panel.server; selected: settings.tab === 1; onClicked: settings.tab = 1 }
                Item { Layout.fillWidth: true }
            }
            Rectangle { Layout.fillWidth: true; height: 1; color: panel.colors.edge }
            ScrollView {
                id: settingsScroll
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.leftMargin: 24; Layout.rightMargin: 24; Layout.topMargin: 16; Layout.bottomMargin: 12
                clip: true; contentWidth: availableWidth
                ScrollBar.vertical: Ui.ScrollBar {
                    parent: settingsScroll; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.right: parent.right
                    colors: panel.colors
                }
                ColumnLayout {
                    width: parent.width; spacing: 12
                    Label { text: settings.tab === 0 ? "104 协议参数" : "61850 协议参数"; font.bold: true; color: panel.colors.ink }
                    GridLayout {
                        visible: settings.tab === 0; Layout.fillWidth: true; columns: width >= 500 ? 2 : 1; columnSpacing: 12; rowSpacing: 10
                        Repeater {
                            model: [{key: "port104", title: "端口"}, {key: "asdu", title: "公共地址"}, {key: "timeout", title: "超时（ms）"}, {key: "receiveIoaOffset", title: "接收 IOA 偏移"}]
                            delegate: ColumnLayout {
                                required property var modelData
                                visible: modelData.key !== "receiveIoaOffset" || panel.master
                                Layout.fillWidth: true
                                Label { text: parent.modelData.title; color: panel.colors.muted }
                                Ui.Field {
                                    id: protocolInput
                                    readonly property string key: parent.modelData.key
                                    readonly property string helpText: key === "asdu"
                                        ? (panel.master ? "公共地址（CA）应与主站对点模块发送的测试数据一致。" : "公共地址（CA）应与对端设备配置一致。")
                                        : key === "receiveIoaOffset" ? "匹配地址 = 报文 IOA + 偏移。点表地址比报文大 1 时填 1。" : ""
                                    objectName: "le_network_settings_" + key; colors: panel.colors; compact: true
                                    Layout.fillWidth: true; enabled: !settings.readOnly
                                    Accessible.description: helpText
                                    text: String((settings.draft.fields || {})[key] ?? "")
                                    inputMethodHints: Qt.ImhFormattedNumbersOnly | Qt.ImhNoPredictiveText
                                    validator: key === "receiveIoaOffset" ? signedShape : null
                                    RegularExpressionValidator { id: signedShape; regularExpression: /[+-]?[0-9]{0,8}/ }
                                    onTextEdited: settings.setDraft(key, text)
                                    ToolTip {
                                        objectName: "tip_" + protocolInput.objectName + "_help"
                                        parent: protocolInput
                                        visible: protocolInput.visible && protocolInput.helpText.length > 0 && (protocolInput.hovered || protocolInput.activeFocus)
                                        text: protocolInput.helpText
                                        delay: protocolInput.activeFocus ? 0 : 350
                                    }
                                }
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Label { text: "公共地址长度"; color: panel.colors.muted }
                            Ui.Combo { objectName: "cmb_network_settings_ca_length"; colors: panel.colors; Layout.fillWidth: true; enabled: !settings.readOnly; model: ["1 字节", "2 字节"]; currentIndex: Number((settings.draft.fields || {}).commonAddressSize) === 1 ? 0 : 1; onActivated: settings.setDraft("commonAddressSize", currentIndex + 1) }
                        }
                        ColumnLayout {
                            visible: panel.client && !panel.master; Layout.fillWidth: true
                            Label { text: "命令格式"; color: panel.colors.muted }
                            Ui.Combo {
                                objectName: "cmb_network_settings_command_format"; colors: panel.colors
                                Layout.fillWidth: true; enabled: !settings.readOnly
                                model: ["标准", "南瑞（标准编码）", "旧私有格式"]
                                currentIndex: Number((settings.draft.fields || {}).format ?? 0)
                                onActivated: settings.setDraft("format", currentIndex)
                            }
                        }
                    }
                    ColumnLayout {
                        visible: settings.tab === 1; Layout.fillWidth: true; spacing: 10
                        Label { text: "模拟服务参数"; color: panel.colors.muted; font.pixelSize: 12 }
                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 5
                            Label { text: "MMS 端口（固定）"; color: panel.colors.muted; font.pixelSize: 12 }
                            Ui.Field { colors: panel.colors; text: "102"; readOnly: true; enabled: false; Layout.preferredWidth: 220 }
                        }
                        Label { visible: !panel.f.directLink; text: "IED 地址掩码"; color: panel.colors.ink; font.bold: true; Layout.topMargin: 8 }
                        Label { visible: !panel.f.directLink; text: "所选 IED 的工程地址配置到本机网卡。"; color: panel.colors.muted; font.pixelSize: 12 }
                        GridLayout {
                            visible: !panel.f.directLink; Layout.fillWidth: true; columns: 2; columnSpacing: 12
                            Repeater {
                                model: panel.f.dual ? ["mask", "maskB"] : ["mask"]
                                delegate: ColumnLayout {
                                    required property string modelData
                                    Layout.fillWidth: true
                                    Label { text: parent.modelData === "maskB" ? "B 网子网掩码" : panel.f.dual ? "A 网子网掩码" : "子网掩码"; color: panel.colors.muted }
                                    Ui.Field {
                                        id: maskInput
                                        property bool validationRequested: false
                                        readonly property string validationError: enabled && visible && (validationRequested || (!activeFocus && text.length > 0))
                                            ? panel.network.addressInputError("mask", text) : ""
                                        objectName: "le_network_settings_" + parent.modelData; colors: panel.colors
                                        compact: true; Layout.fillWidth: true; enabled: !settings.readOnly
                                        text: String((settings.draft.fields || {})[parent.modelData] || "")
                                        maximumLength: Math.max(15, text.length)
                                        validator: RegularExpressionValidator { regularExpression: /[0-9]{0,3}(\.[0-9]{0,3}){0,3}/ }
                                        onTextEdited: settings.setDraft(parent.modelData, text)
                                        onActiveFocusChanged: if (!activeFocus) validationRequested = true
                                        ToolTip {
                                            objectName: "tip_" + maskInput.objectName + "_error"; parent: maskInput
                                            visible: maskInput.validationError.length > 0 && (maskInput.hovered || maskInput.activeFocus)
                                            text: maskInput.validationError; delay: maskInput.activeFocus ? 0 : 300
                                        }
                                    }
                                }
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true; Layout.topMargin: 8
                            Label { text: "模拟 IED"; color: panel.colors.ink; font.bold: true; Layout.fillWidth: true }
                            Label { objectName: "lbl_network_settings_ied_count"; text: "已选 " + settings.selected.length + " / " + panel.network.iedCount; color: panel.colors.muted; font.pixelSize: 12 }
                        }
                        Label { text: "选择本次提供服务的 IED，地址来自工程配置"; color: panel.colors.muted; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
                        RowLayout {
                            Layout.fillWidth: true
                            Ui.CheckBox {
                                objectName: "chk_network_settings_ied_all"; colors: panel.colors; text: "全选"; enabled: !settings.readOnly
                                tristate: true
                                checkState: settings.selected.length === 0 ? Qt.Unchecked
                                    : settings.selected.length === panel.network.iedCount ? Qt.Checked : Qt.PartiallyChecked
                                nextCheckState: function() { return checkState === Qt.Checked ? Qt.Unchecked : Qt.Checked }
                                onClicked: settings.selected = checkState === Qt.Checked ? panel.network.ieds.map(item => item.name) : []
                            }
                            Ui.Field { id: search; objectName: "le_network_settings_ied_search"; colors: panel.colors; Layout.fillWidth: true; placeholderText: "搜索 IED 名称或 IP"; onTextEdited: iedSearchDelay.restart() }
                        }
                        ListView {
                            id: settingsIedList
                            objectName: "lsv_network_settings_ieds"
                            Layout.fillWidth: true; Layout.preferredHeight: Math.min(240, Math.max(44, contentHeight))
                            clip: true; model: panel.network.iedModel
                            ScrollBar.vertical: Ui.ScrollBar {
                                parent: settingsIedList; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.right: parent.right
                                colors: panel.colors
                            }
                            delegate: Ui.CheckBox {
                                required property string iedName
                                required property string ip
                                required property string ipB
                                required property int sourceIndex
                                objectName: "chk_network_settings_ied_" + sourceIndex
                                colors: panel.colors; width: settingsIedList.width; enabled: !settings.readOnly
                                implicitHeight: 44; leftPadding: 12
                                background: Rectangle {
                                    color: "transparent"; border.color: panel.colors.edge
                                    radius: 3
                                }
                                text: iedName + "   " + (ip || "未配置") + (panel.f.dual && ipB ? "  ·  " + ipB : "")
                                checked: settings.selected.includes(iedName)
                                onClicked: settings.toggle(iedName, checked)
                            }
                        }
                    }
                }
            }
            Rectangle { Layout.fillWidth: true; height: 1; color: panel.colors.edge }
            RowLayout {
                Layout.fillWidth: true; Layout.leftMargin: 24; Layout.rightMargin: 24; Layout.topMargin: 12; Layout.bottomMargin: 12
                Label { text: settings.readOnly ? "通信运行期间可查看配置" : "保存后，在建立通道时生效"; color: panel.colors.muted; Layout.fillWidth: true }
                Action { objectName: "btn_network_settings_cancel"; text: settings.readOnly ? "关闭" : "取消"; enabled: !settings.saving; onClicked: settings.close() }
                Action { objectName: "btn_network_settings_save"; visible: !settings.readOnly || settings.saving; enabled: !settings.saving && !settings.stale; primary: true; text: settings.saving ? "保存中…" : "保存设置"; onClicked: settings.saveDraft() }
            }
        }
    }
    Ui.ThemedDialog {
        id: settingsResult; objectName: "dlg_network_settings_result"
        property string message: ""
        function showResult(heading, detail, failed) {
            title = heading; message = detail; tone = failed ? "warning" : "info"; open()
        }
        parent: Overlay.overlay; colors: panel.colors; modal: true
        anchors.centerIn: parent; width: Math.min(560, parent.width - 32)
        tone: "warning"; standardButtons: Dialog.Ok; closePolicy: Popup.CloseOnEscape
        acceptObjectName: "btn_network_settings_result_confirm"
        contentItem: ScrollView {
            implicitHeight: Math.min(settingsResultText.implicitHeight, Math.max(100, settingsResult.parent.height - 250))
            contentWidth: availableWidth; clip: true
            ScrollBar.vertical: Ui.ScrollBar { colors: panel.colors }
            Label {
                id: settingsResultText; objectName: "lbl_network_settings_result"
                width: parent.width; text: settingsResult.message
                textFormat: Text.PlainText; color: panel.colors.ink; wrapMode: Text.WrapAnywhere
            }
        }
    }
}
