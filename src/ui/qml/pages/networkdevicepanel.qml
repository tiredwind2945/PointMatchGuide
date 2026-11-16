import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls" as Ui

ColumnLayout {
    id: panel
    required property QtObject network
    required property QtObject colors
    readonly property var f: network.fields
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
    readonly property var syncDevice: network.devices.find(device => device.role === "remote" && device.enabled && device.current)
        || network.devices.find(device => device.role === "remote" && device.enabled) || ({})
    spacing: 10

    function labelForRole(role) {
        return role === "backend" ? "监控后台" : role === "master" ? "主站对点模块" : "远动机"
    }
    function openSettings(tab) { settings.openDraft(); if (tab !== undefined) settings.tab = tab }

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
        colors: panel.colors; compact: true; implicitHeight: 34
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
            // Publishing a device change can replace this delegate immediately.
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
            color: inputControl.requiredValueMissing && !inputControl.validationError
                ? panel.colors.themeColor("#34394d", "#fff8e8", "#342c20") : panel.colors.surface
            border.color: inputControl.validationError ? panel.colors.themeColor("#ff96a6", "#ce334d", "#ff889c")
                : inputControl.requiredValueMissing ? panel.colors.themeColor("#efbd63", "#b7791f", "#e2ad5b") : panel.colors.edge
            border.width: inputControl.requiredValueMissing ? 2 : 1
        }
    }
    component Card: Ui.Combo {
        property string fieldKey: ""
        property string deviceId: ""
        property string value: ""
        colors: panel.colors; compact: true; implicitHeight: 34
        enabled: panel.canEdit
        model: panel.network.interfaces; textRole: "title"; valueRole: "name"
        currentIndex: {
            for (let i = 0; i < model.length; ++i) if (model[i].name === value) return i
            return -1
        }
        displayText: currentIndex < 0 ? (value || "请选择网卡") : currentText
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
    component SntpPanel: Rectangle {
                Layout.fillWidth: true; implicitHeight: timeContent.implicitHeight + 16
                radius: 8; color: panel.colors.surface; border.color: panel.colors.edge
                ColumnLayout {
                    id: timeContent; anchors.fill: parent; anchors.margins: 8; spacing: 8
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: "SNTP 对时设置"; font.bold: true; color: panel.colors.ink; Layout.fillWidth: true }
                        Ui.CheckBox { objectName: "chk_network_sntp_new"; colors: panel.colors; text: "启用"; checked: !!panel.f.sync; enabled: panel.canEdit; onClicked: panel.network.setField("sync", checked) }
                    }
                    RowLayout {
                        visible: panel.f.sync; Layout.fillWidth: true
                        Label { text: "对时来源"; color: panel.colors.muted }
                        Ui.Combo {
                            objectName: "cmb_network_sntp_source"; colors: panel.colors; enabled: panel.canEdit; Layout.fillWidth: true
                            model: [{text: "手填", value: "other"}]
                                .concat(panel.client && !panel.master ? [{text: "当前远动机上行", value: "uplink"}] : [])
                                .concat(panel.server ? [{text: "当前远动机下行 A", value: "downlink"}] : [])
                                .concat(panel.server && panel.f.dual ? [{text: "当前远动机下行 B", value: "downlinkB"}] : [])
                            textRole: "text"; valueRole: "value"
                            currentIndex: Math.max(0, model.findIndex(item => item.value === panel.f.sntpSide))
                            onActivated: panel.network.setField("sntpSide", currentValue)
                        }
                    }
                    GridLayout {
                        visible: panel.f.sync && (!panel.f.sntpSide || panel.f.sntpSide === "other"); Layout.fillWidth: true; columns: width >= 600 ? 2 : 1; columnSpacing: 12
                        LabeledInput { title: "对时 IP"; inputName: "le_network_device_sntp_ip"; fieldKey: "sntpIp"; value: panel.f.sntpIp || ""; kind: "sntpIp" }
                        LabeledCard { title: "对时网卡"; fieldKey: "sntpCard"; value: panel.f.sntpCard || "" }
                    }
                    Label {
                        visible: panel.f.sync && panel.f.sntpSide && panel.f.sntpSide !== "other"
                        Layout.fillWidth: true; color: panel.colors.muted; wrapMode: Text.Wrap
                        text: "远动机 IP：" + ((panel.f.sntpSide === "uplink" ? panel.syncDevice.ip104 : panel.f.sntpSide === "downlinkB" ? panel.syncDevice.ipB : panel.syncDevice.ip) || "—")
                            + "    本机网卡：" + ((panel.f.directLink ? (panel.f.sntpSide === "uplink" ? panel.syncDevice.clientCard : panel.syncDevice.directInterface) : (panel.server ? panel.f.netcard : panel.f.clientCard)) || "—")
                    }
                    Label { visible: panel.f.sync; text: panel.network.timeSyncStatus; color: panel.colors.muted; Layout.fillWidth: true; wrapMode: Text.Wrap }
                }
            }
    RowLayout {
        Layout.fillWidth: true
        Label { text: "设备连接"; font.pixelSize: 19; font.bold: true; color: panel.colors.ink }
        Label { text: "按设备填写地址与本机网络"; color: panel.colors.muted; Layout.fillWidth: true; elide: Text.ElideRight }
        Action { objectName: "btn_network_refresh_devices"; text: "刷新网卡"; flat: true; enabled: panel.canEdit; onClicked: panel.network.refreshInterfaces() }
        Action { objectName: "btn_network_settings"; text: "通道设置"; enabled: panel.network.ready; onClicked: panel.openSettings() }
        Action { objectName: "btn_network_cleanup_devices"; visible: panel.network.recoveryPending; text: "清理临时网络"; enabled: panel.canEdit; onClicked: panel.network.restoreNetwork() }
    }
    Label {
        objectName: "lbl_network_configuration_message"
        visible: panel.network.message.length > 0
        Layout.fillWidth: true; text: panel.network.message; color: panel.colors.muted; wrapMode: Text.Wrap
    }
    ScrollView {
        id: scroll
        objectName: "scv_network_devices"
        Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 0
        contentWidth: availableWidth; contentHeight: content.implicitHeight
        clip: true
        ScrollBar.vertical: Ui.ScrollBar { colors: panel.colors }
        ColumnLayout {
            id: content
            width: scroll.availableWidth; spacing: 12
            Rectangle {
                visible: panel.server
                Layout.fillWidth: true; implicitHeight: networkLayout.implicitHeight + 28
                radius: 8; color: panel.colors.surface; border.color: panel.colors.edge
                ColumnLayout {
                    id: networkLayout; anchors.fill: parent; anchors.margins: 14; spacing: 10
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: "接入方式"; font.bold: true; color: panel.colors.ink; Layout.fillWidth: true }
                        Action { objectName: "btn_network_access_switch_new"; text: "交换机接入"; checkable: true; checked: !panel.f.directLink; enabled: panel.canEdit; onClicked: panel.network.setField("directLink", false) }
                        Action { objectName: "btn_network_access_direct_new"; text: "多网卡直连"; checkable: true; checked: panel.f.directLink; enabled: panel.canEdit && panel.f.directLinkSupported && !panel.f.dual; onClicked: panel.network.setField("directLink", true) }
                    }
                    RowLayout {
                        visible: !panel.f.directLink; Layout.fillWidth: true
                        Label { text: "网络"; color: panel.colors.muted; Layout.fillWidth: true }
                        Action { objectName: "btn_network_single_new"; text: "单网"; checkable: true; checked: !panel.f.dual; enabled: panel.canEdit; onClicked: panel.network.setField("dual", false) }
                        Action { objectName: "btn_network_dual_new"; text: "双网"; checkable: true; checked: panel.f.dual; enabled: panel.canEdit; onClicked: panel.network.setField("dual", true) }
                    }
                    GridLayout {
                        visible: !panel.f.directLink; Layout.fillWidth: true; columns: width >= 600 ? 3 : 1; columnSpacing: 12; rowSpacing: 10
                        LabeledCard { title: "共享本机网卡"; inputName: "cmb_network_shared_card"; fieldKey: "netcard"; value: panel.f.netcard || "" }
                        LabeledInput { title: panel.f.dual ? "本机 IP A" : "本机 IP"; inputName: "le_network_shared_ip"; fieldKey: "ip"; value: panel.f.ip || ""; kind: "ip" }
                        LabeledInput { visible: panel.f.dual; title: "本机 IP B"; inputName: "le_network_shared_ip_b"; fieldKey: "ipB"; value: panel.f.ipB || ""; kind: "ip" }
                        LabeledInput { title: panel.f.dual ? "A 网网关（选填）" : "默认网关（选填）"; fieldKey: "gateway"; value: panel.f.gateway || ""; kind: "clientGateway" }
                        LabeledInput { visible: panel.f.dual; title: "B 网网关（选填）"; fieldKey: "gatewayB"; value: panel.f.gatewayB || ""; kind: "clientGateway" }
                    }
                    Label { visible: !panel.f.directLink && panel.f.dual; Layout.fillWidth: true; text: "A、B 网地址共用一条物理链路，不具备链路冗余。"; color: panel.colors.muted; wrapMode: Text.Wrap }
                    Label { visible: panel.f.directLink; Layout.fillWidth: true; text: "每台设备选择网卡并填写本机地址。"; color: panel.colors.muted; wrapMode: Text.Wrap }
                }
            }
            Rectangle {
                visible: panel.client && !panel.server
                Layout.fillWidth: true; implicitHeight: uplink.implicitHeight + 28
                radius: 8; color: panel.colors.surface; border.color: panel.colors.edge
                ColumnLayout {
                    id: uplink; anchors.fill: parent; anchors.margins: 14; spacing: 10
                    Label { text: "104 本机网络"; font.bold: true; color: panel.colors.ink }
                    GridLayout {
                        Layout.fillWidth: true; columns: width >= 600 ? 4 : 2; columnSpacing: 12; rowSpacing: 10
                        LabeledCard { title: "本机网卡"; inputName: "cmb_network_uplink_card"; fieldKey: "clientCard"; value: panel.f.clientCard || "" }
                        LabeledInput { title: "本机 IP"; inputName: "le_network_uplink_ip"; fieldKey: "clientIp"; value: panel.f.clientIp || ""; kind: "clientIp" }
                        LabeledInput { title: "子网掩码"; inputName: "le_network_uplink_mask"; fieldKey: "clientMask"; value: panel.f.clientMask || ""; kind: "mask" }
                        LabeledInput { title: "默认网关（选填）"; inputName: "le_network_uplink_gateway"; fieldKey: "clientGateway"; value: panel.f.clientGateway || ""; kind: "clientGateway" }
                    }
                }
            }
            GridLayout {
                id: devicesGrid
                objectName: "grid_network_devices"
                Layout.fillWidth: true; columns: width >= 950 && panel.network.devices.length > 1 ? 2 : 1
                columnSpacing: 12; rowSpacing: 12
                Repeater {
                model: panel.network.devices
                delegate: Rectangle {
                    id: deviceCard
                    required property var modelData
                    required property int index
                    readonly property var device: modelData
                    readonly property bool has104: panel.client && (device.role === "master" || device.role === "remote" && !panel.master)
                    readonly property bool hasServer: panel.server && device.role !== "master"
                    Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.alignment: Qt.AlignTop
                    Layout.preferredWidth: devicesGrid.columns === 1 ? devicesGrid.width
                        : panel.station ? (devicesGrid.width - devicesGrid.columnSpacing) * (index % 2 === 0 ? 1.6 / 2.6 : 1 / 2.6)
                        : (devicesGrid.width - devicesGrid.columnSpacing) / 2
                    implicitHeight: deviceContent.implicitHeight + 28
                    radius: 8; color: panel.colors.surface; border.color: panel.colors.edge
                    ColumnLayout {
                        id: deviceContent; anchors.fill: parent; anchors.margins: 14; spacing: 10
                        RowLayout {
                            Layout.fillWidth: true
                            Rectangle {
                                Layout.preferredWidth: 36; Layout.preferredHeight: 36; radius: 8
                                color: panel.colors.themeColor("#164b8b", "#eaf2ff", "#1c2b3f")
                                Accessible.ignored: true
                                Image {
                                    anchors.centerIn: parent; width: 22; height: 22
                                    source: deviceCard.device.role === "backend"
                                        ? (panel.colors.dark ? "qrc:/qml/assets/networkserverdark.svg" : "qrc:/qml/assets/networkserver.svg")
                                        : (panel.colors.dark ? "qrc:/qml/assets/networktransferdark.svg" : "qrc:/qml/assets/networktransfer.svg")
                                    sourceSize: Qt.size(22, 22)
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 3
                                Label {
                                    text: panel.labelForRole(deviceCard.device.role) + " "
                                        + panel.network.devices.slice(0, deviceCard.index + 1).filter(item => item.role === deviceCard.device.role).length
                                    font.bold: true; color: panel.colors.ink; Layout.fillWidth: true; elide: Text.ElideRight
                                }
                                RowLayout {
                                    spacing: 4
                                    Repeater {
                                        model: (deviceCard.has104 ? ["104"] : []).concat(deviceCard.hasServer ? ["61850"] : [])
                                        delegate: Rectangle {
                                            required property string modelData
                                            implicitWidth: protocolLabel.implicitWidth + 12; implicitHeight: 19; radius: 4
                                            color: panel.colors.themeColor("#164b8b", "#edf2f8", "#1c2b3f")
                                            Label { id: protocolLabel; anchors.centerIn: parent; text: parent.modelData; font.pixelSize: 11; color: panel.colors.muted }
                                        }
                                    }
                                }
                            }
                            Ui.CheckBox { objectName: "chk_network_device_enabled_" + deviceCard.index; colors: panel.colors; text: "启用"; checked: !!deviceCard.device.enabled; enabled: panel.canEdit; onClicked: panel.network.setDeviceField(deviceCard.device.id, "enabled", checked) }
                            Ui.CheckBox { objectName: "chk_network_device_carrier_" + deviceCard.index; colors: panel.colors; visible: panel.server && !panel.client && panel.f.directLink; text: "IED 承载网卡"; checked: !!deviceCard.device.iedCarrier; enabled: panel.canEdit && deviceCard.device.enabled; onClicked: panel.network.setDeviceField(deviceCard.device.id, "iedCarrier", checked) }
                            Ui.CheckBox { objectName: "chk_network_device_current_" + deviceCard.index; colors: panel.colors; visible: deviceCard.has104; text: "当前对点"; checked: !!deviceCard.device.current; enabled: panel.network.canOperate && !panel.network.startupInProgress && !panel.network.busy && !panel.network.parametersFrozen; onClicked: panel.network.setCurrentDevice(deviceCard.device.id) }
                            Action { objectName: "btn_network_remove_device_" + deviceCard.index; text: "删除"; flat: true; visible: !panel.master; enabled: panel.canEdit; onClicked: panel.network.removeDevice(deviceCard.device.id) }
                        }
                        GridLayout {
                            Layout.fillWidth: true; enabled: !!deviceCard.device.enabled
                            columns: width >= 600 ? 3 : 1; columnSpacing: 12; rowSpacing: 10
                            LabeledInput { visible: deviceCard.has104; editable: {
                                const channel = panel.network.channels[deviceCard.device.channelIndex]
                                return panel.canEdit || (panel.network.editingFailedConfiguration && !panel.network.busy
                                    && !panel.network.startupInProgress && !panel.network.parametersFrozen
                                    && !panel.network.preview && panel.network.canOperate && panel.network.ready
                                    && channel && !channel.connected && panel.network.canEditChannel(deviceCard.device.channelIndex))
                            } title: "104 远端 IP"; inputName: "le_network_device_104_" + deviceCard.index; deviceId: deviceCard.device.id; fieldKey: "ip104"; value: deviceCard.device.ip104 || ""; kind: "104" }
                            LabeledInput { visible: deviceCard.hasServer; title: panel.f.dual ? "61850 接收 IP A" : "61850 接收 IP"; inputName: "le_network_device_a_" + deviceCard.index; deviceId: deviceCard.device.id; fieldKey: "ip"; value: deviceCard.device.ip || ""; kind: "receiver" }
                            LabeledInput { visible: deviceCard.hasServer && panel.f.dual; title: "61850 接收 IP B"; inputName: "le_network_device_b_" + deviceCard.index; deviceId: deviceCard.device.id; fieldKey: "ipB"; value: deviceCard.device.ipB || ""; kind: "receiver" }
                            LabeledCard { visible: deviceCard.hasServer && panel.f.directLink; title: "61850 本机网卡"; inputName: "cmb_network_device_card_" + deviceCard.index; deviceId: deviceCard.device.id; fieldKey: "directInterface"; value: deviceCard.device.directInterface || "" }
                            LabeledInput { visible: deviceCard.hasServer && panel.f.directLink; title: "61850 本机 IP"; inputName: "le_network_device_local_ip_" + deviceCard.index; deviceId: deviceCard.device.id; fieldKey: "localIp"; value: deviceCard.device.localIp || ""; kind: "ip" }
                            LabeledInput { visible: deviceCard.hasServer && panel.f.directLink; title: "61850 子网掩码"; inputName: "le_network_device_local_mask_" + deviceCard.index; deviceId: deviceCard.device.id; fieldKey: "localMask"; value: deviceCard.device.localMask || ""; kind: "mask" }
                            LabeledInput { visible: deviceCard.hasServer && panel.f.directLink; title: "61850 默认网关（选填）"; deviceId: deviceCard.device.id; fieldKey: "gateway"; value: deviceCard.device.gateway || ""; kind: "clientGateway" }
                            LabeledCard { visible: (panel.station || panel.master) && panel.f.directLink && deviceCard.has104; title: "104 本机网卡"; inputName: "cmb_network_device_uplink_card_" + deviceCard.index; deviceId: deviceCard.device.id; fieldKey: "clientCard"; value: deviceCard.device.clientCard || "" }
                            LabeledInput { visible: (panel.station || panel.master) && panel.f.directLink && deviceCard.has104; title: "104 本机 IP"; inputName: "le_network_device_uplink_ip_" + deviceCard.index; deviceId: deviceCard.device.id; fieldKey: "clientIp"; value: deviceCard.device.clientIp || ""; kind: "clientIp" }
                            LabeledInput { visible: (panel.station || panel.master) && panel.f.directLink && deviceCard.has104; title: "104 子网掩码"; inputName: "le_network_device_uplink_mask_" + deviceCard.index; deviceId: deviceCard.device.id; fieldKey: "clientMask"; value: deviceCard.device.clientMask || ""; kind: "mask" }
                            LabeledInput { visible: (panel.station || panel.master) && panel.f.directLink && deviceCard.has104; title: "104 默认网关（选填）"; inputName: "le_network_device_uplink_gateway_" + deviceCard.index; deviceId: deviceCard.device.id; fieldKey: "clientGateway"; value: deviceCard.device.clientGateway || ""; kind: "clientGateway" }
                        }
                        SntpPanel { visible: deviceCard.device.id === panel.syncDevice.id }
                    }
                }
                }
            }
            RowLayout {
                visible: !panel.master; Layout.fillWidth: true
                Action { objectName: "btn_network_add_remote"; text: "＋ 添加远动机"; visible: !panel.master; Layout.fillWidth: true; enabled: panel.canEdit; onClicked: panel.network.addDevice("remote") }
                Action { objectName: "btn_network_add_backend"; text: "＋ 添加监控后台"; visible: panel.server; Layout.fillWidth: true; enabled: panel.canEdit; onClicked: panel.network.addDevice("backend") }
            }
            SntpPanel { visible: !panel.syncDevice.id }

        }
    }
    Dialog {
        id: settings
        objectName: "dlg_network_settings"
        parent: Overlay.overlay; anchors.centerIn: parent
        width: Math.min(700, parent.width - 32); height: Math.min(640, parent.height - 32)
        modal: true; title: "通道设置"; standardButtons: Dialog.NoButton
        property var draft: ({})
        property var selected: []
        property bool saving: false
        property bool stale: false
        readonly property bool readOnly: !panel.canEdit || stale
        closePolicy: saving ? Popup.NoAutoClose : Popup.CloseOnEscape
        property int tab: 0
        property string error: ""
        function openDraft() {
            draft = panel.network.configurationDraft()
            selected = (draft.selectedIeds || []).slice()
            tab = panel.client ? 0 : 1; error = ""; stale = false; search.text = ""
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
                error = "请检查 104 端口、公共地址、超时和接收 IOA 偏移。"; return
            }
            if (panel.server && !panel.f.directLink && (panel.network.addressInputError("mask", String(f.mask || ""))
                    || (panel.f.dual && panel.network.addressInputError("mask", String(f.maskB || ""))))) {
                error = "请填写有效的 IED 地址子网掩码。"; return
            }
            const result = Object.assign({}, draft, {selectedIeds: selected})
            if (panel.network.applyConfigurationDraft(result)) { saving = true; error = "" }
            else error = "无法保存设置，请检查配置或通信状态。"
        }
        Connections {
            target: panel.network
            function onSettingsSaveFinished(message, projectChanged) {
                if (!settings.saving) return
                settings.saving = false
                settings.stale = projectChanged
                if (message.length === 0) settings.close()
                else settings.error = message
            }
        }
        onClosed: { iedSearchDelay.stop(); panel.network.filterIeds("", panel.f.dual) }
        Timer { id: iedSearchDelay; interval: 120; onTriggered: panel.network.filterIeds(search.text, panel.f.dual) }
        background: Rectangle { radius: 10; color: panel.colors.surface; border.color: panel.colors.edge }
        contentItem: ColumnLayout {
            spacing: 10
            Label { text: settings.readOnly ? "通信运行期间可查看配置" : "配置协议参数与模拟 IED 范围"; color: panel.colors.muted; Layout.fillWidth: true }
            RowLayout {
                Action { objectName: "btn_network_settings_104"; text: "104 参数"; visible: panel.client; checkable: true; checked: settings.tab === 0; onClicked: settings.tab = 0 }
                Action { objectName: "btn_network_settings_61850"; text: "61850 与模拟 IED"; visible: panel.server; checkable: true; checked: settings.tab === 1; onClicked: settings.tab = 1 }
                Item { Layout.fillWidth: true }
            }
            ScrollView {
                Layout.fillWidth: true; Layout.fillHeight: true; clip: true; contentWidth: availableWidth
                ScrollBar.vertical: Ui.ScrollBar { colors: panel.colors }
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
                    }
                    ColumnLayout {
                        visible: settings.tab === 1; Layout.fillWidth: true; spacing: 10
                        Label { text: "MMS 端口：102（固定）"; color: panel.colors.muted }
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
                        Label { objectName: "lbl_network_settings_ied_count"; text: "模拟 IED · 已选 " + settings.selected.length + " / " + panel.network.iedCount; color: panel.colors.ink; font.bold: true }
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
                            ScrollBar.vertical: Ui.ScrollBar { colors: panel.colors }
                            delegate: Ui.CheckBox {
                                required property string iedName
                                required property string ip
                                required property string ipB
                                required property int sourceIndex
                                objectName: "chk_network_settings_ied_" + sourceIndex
                                colors: panel.colors; width: settingsIedList.width; enabled: !settings.readOnly
                                text: iedName + "   " + (ip || "未配置") + (panel.f.dual && ipB ? "  ·  " + ipB : "")
                                checked: settings.selected.includes(iedName)
                                onClicked: settings.toggle(iedName, checked)
                            }
                        }
                    }
                }
            }
            Label { visible: settings.error.length > 0; text: settings.error; color: panel.colors.themeColor("#ff96a6", "#ce334d", "#ff889c"); Layout.fillWidth: true; wrapMode: Text.Wrap }
            RowLayout {
                Layout.fillWidth: true
                Label { text: settings.readOnly ? "通信运行期间可查看配置" : "保存后，在建立通道时生效"; color: panel.colors.muted; Layout.fillWidth: true }
                Action { objectName: "btn_network_settings_cancel"; text: settings.readOnly ? "关闭" : "取消"; enabled: !settings.saving; onClicked: settings.close() }
                Action { objectName: "btn_network_settings_save"; visible: !settings.readOnly || settings.saving; enabled: !settings.saving && !settings.stale; primary: true; text: settings.saving ? "保存中…" : "保存设置"; onClicked: settings.saveDraft() }
            }
        }
    }
}
