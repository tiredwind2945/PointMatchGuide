import QtQuick
import "controls" as Ui
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes

ColumnLayout {
    id: page
    required property QtObject network
    required property QtObject colors
    readonly property var f: network.fields
    readonly property bool edit104: network.canOperate && network.channel104Supported && network.ready && !network.busy && !network.active104 && !network.preview
    readonly property bool editServer: network.canOperate && network.serverSupported && network.ready && !network.busy && !network.activeServer && !network.preview
    readonly property bool wide: page.width >= 1052
    spacing: 10
    component NetInput: Ui.Field {
        id: fieldControl
        property bool onCard: false
        colors: page.colors
        background: Rectangle {
            radius: 6
            color: page.colors.dark ? "#19273b" : fieldControl.onCard ? page.colors.surface : "#f6f8fc"
            border.color: fieldControl.activeFocus ? page.colors.accent : page.colors.edge
            border.width: fieldControl.activeFocus ? 2 : 1
        }
    }
    component NetCombo: Ui.Combo {
        id: fieldControl
        property bool onCard: false
        colors: page.colors
        background: Rectangle {
            radius: 6
            color: page.colors.dark ? "#19273b" : fieldControl.onCard ? page.colors.surface : "#f6f8fc"
            border.color: fieldControl.activeFocus ? page.colors.accent : page.colors.edge
            border.width: fieldControl.activeFocus ? 2 : 1
        }
    }
    component Action: Ui.Button { colors: page.colors }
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
                radius: 8; color: page.colors.dark ? "#294363" : "#e9f0ff"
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
            radius: 6; color: addAction.hovered ? (page.colors.dark ? "#294363" : "#edf3ff") : "transparent"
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
        property string label
        property string field
        property bool numeric: false
        Layout.fillWidth: true
        Label { text: parent.label; color: page.colors.muted }
        NetInput {
            Layout.fillWidth: true
            text: String(page.f[parent.field] ?? "")
            inputMethodHints: parent.numeric ? Qt.ImhDigitsOnly : Qt.ImhNone
            selectByMouse: true
            onEditingFinished: page.network.setField(parent.field, text)
        }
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
    ScrollView {
        Layout.fillWidth: true; Layout.fillHeight: true
        contentWidth: availableWidth
        clip: true
        GridLayout {
            width: parent.width
            columns: page.wide ? 2 : 1
            columnSpacing: 22
            rowSpacing: 22
            Rectangle {
                objectName: "card_network_104"
                visible: page.network.channel104Supported
                Layout.fillWidth: !page.network.serverSupported || !page.wide
                Layout.preferredWidth: page.network.serverSupported && page.wide ? Math.max(300, (page.width - 22) / 3.75) : page.width
                Layout.fillHeight: true
                implicitHeight: Math.max(page.width >= 1552 ? 730 : 650, clientColumn.implicitHeight)
                color: page.colors.surface; radius: 10; border.color: page.colors.edge
                ColumnLayout {
                    id: clientColumn
                    anchors.fill: parent
                    spacing: 0
                    PanelHeader { title: "104 主站"; subtitle: "连接远动机，接收遥信与遥测"; imageSource: page.colors.dark ? "qrc:/qml/assets/networktransferdark.svg" : "qrc:/qml/assets/networktransfer.svg" }
                    Divider {}
                    ColumnLayout {
                        Layout.fillWidth: true; Layout.leftMargin: 20; Layout.rightMargin: 20; spacing: 0
                        SectionToggle { id: protocol; objectName: "btn_network_protocol"; text: "协议配置" }
                        GridLayout {
                            visible: protocol.expanded
                            enabled: page.edit104
                            columns: 2; columnSpacing: 12; rowSpacing: 12
                            Entry { label: "端口"; field: "port104"; numeric: true }
                            Entry { label: "公共地址"; field: "asdu"; numeric: true }
                            Entry { label: "超时（ms）"; field: "timeout"; numeric: true }
                            ColumnLayout {
                                Label { text: "命令格式"; color: page.colors.muted }
                                NetCombo {
                                    Layout.fillWidth: true
                                    model: ["标准", "南瑞", "旧私有格式"]
                                    currentIndex: page.f.format
                                    onActivated: page.network.setField("format", currentIndex)
                                }
                            }
                            Label { Layout.columnSpan: 2; text: "传送原因长度：2 字节"; color: page.colors.muted }
                        }
                    }
                    Divider {}
                    ColumnLayout {
                        Layout.fillWidth: true; Layout.margins: 20; spacing: 16
                        RowLayout {
                            Label { text: "通道配置"; font.bold: true; color: page.colors.ink }
                            Item { Layout.fillWidth: true }
                            Label { text: page.network.channels.filter(c => c.enabled).length + " / 4 已启用"; color: page.colors.muted }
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
                                    Layout.fillWidth: true; spacing: 4
                                    RowLayout {
                                        Ui.CheckBox { colors: page.colors;
                                            implicitHeight: 30
                                            text: "远动机 " + (index + 1)
                                            enabled: page.edit104
                                            checked: channel.enabled
                                            onClicked: page.network.setChannel(index, checked, channel.ip)
                                        }
                                        Item { Layout.fillWidth: true }
                                        Label { text: channel.status; color: channel.status === "已连接" ? page.colors.accent : page.colors.muted }
                                    }
                                    NetInput {
                                        objectName: "le_network_104_" + index
                                        Layout.fillWidth: true
                                        enabled: page.edit104 && channel.enabled
                                        text: channel.ip
                                        placeholderText: "填写远动机 IP 地址"
                                        selectByMouse: true
                                        onTextEdited: page.network.setChannel(index, channel.enabled, text)
                                    }
                                }
                            }
                        }
                        AddAction {
                            objectName: "btn_network_add_channel"
                            text: page.network.channelCount < 4 ? "添加远动机" : "已达 4 个远动机上限"
                            enabled: page.edit104 && page.network.channelCount < 4
                            onClicked: page.network.addChannel()
                        }
                        Label { text: page.network.serverSupported ? "当前通道 · 对点与遥控" : "当前通道 · 接收监视与遥控"; color: page.colors.muted }
                        NetCombo {
                            objectName: "cmb_network_active"
                            Layout.maximumWidth: page.network.serverSupported ? page.width : 400
                            Layout.fillWidth: true; enabled: page.edit104
                            model: Array.from({length: page.network.channelCount}, (_, i) => "远动机 " + (i + 1))
                            currentIndex: page.f.activeChannel
                            onActivated: page.network.setField("activeChannel", currentIndex)
                        }
                        Label { text: "切换当前通道前，请先断开连接。"; color: page.colors.muted }
                    }
                    Item { Layout.fillHeight: true; Layout.minimumHeight: 12 }
                    Divider {}
                    RowLayout {
                        Layout.margins: 20
                        Label { Layout.fillWidth: true; text: "本机出口由系统自动选择"; color: page.colors.muted; font.pixelSize: 12; wrapMode: Text.Wrap }
                        Action {
                            objectName: "btn_network_connect104"
                            primary: true
                            Layout.alignment: Qt.AlignRight
                            text: page.network.active104 ? "断开全部通道" : "保存并连接"
                            enabled: (page.network.canOperate || page.network.active104 || page.network.activeServer) && page.network.ready && !page.network.busy
                            onClicked: page.network.active104 ? page.network.disconnect104() : page.network.connect104()
                        }
                    }
                }
            }
            Rectangle {
                id: serverCard
                objectName: "card_network_server"
                visible: page.network.serverSupported
                Layout.fillWidth: true; Layout.fillHeight: true
                implicitHeight: Math.max(page.width >= 1552 ? 730 : 650, serverColumn.implicitHeight)
                color: page.colors.surface; radius: 10; border.color: page.colors.edge
                ColumnLayout {
                    id: serverColumn
                    anchors.fill: parent
                    spacing: 0
                    PanelHeader { title: "61850 服务端"; subtitle: "模拟 IED，向接收方提供数据"; imageSource: page.colors.dark ? "qrc:/qml/assets/networkserverdark.svg" : "qrc:/qml/assets/networkserver.svg" }
                    Divider {}
                    GridLayout {
                        Layout.fillWidth: true; Layout.fillHeight: true
                        id: serverGrid
                        columns: serverCard.width >= 700 ? 3 : 1
                        columnSpacing: 0; rowSpacing: 0
                        ColumnLayout {
                            Layout.fillWidth: true; Layout.fillHeight: true
                            Layout.preferredWidth: serverCard.width >= 700 ? (serverGrid.width - 1) / 2.1 : serverGrid.width
                            Layout.maximumWidth: serverCard.width >= 700 ? (serverGrid.width - 1) / 2.1 : -1
                            spacing: 0
                            ColumnLayout {
                                Layout.fillWidth: true; Layout.fillHeight: false; Layout.margins: 24; spacing: 18
                                RowLayout {
                                    Label { text: "服务端网络配置"; font.bold: true; color: page.colors.ink; Layout.fillWidth: true }
                                    Rectangle {
                                        implicitWidth: 102; implicitHeight: 34; radius: 6
                                        color: page.colors.dark ? "#19273b" : "#f6f8fc"
                                        Row {
                                            anchors.centerIn: parent
                                            Action { objectName: "btn_network_single"; implicitWidth: 48; implicitHeight: 28; leftPadding: 6; rightPadding: 6; topPadding: 4; bottomPadding: 4; text: "单网"; flat: true; checkable: true; checked: !page.f.dual; enabled: page.editServer; onClicked: page.network.setField("dual", false) }
                                            Action { objectName: "btn_network_dual"; implicitWidth: 48; implicitHeight: 28; leftPadding: 6; rightPadding: 6; topPadding: 4; bottomPadding: 4; text: "双网"; flat: true; checkable: true; checked: page.f.dual; enabled: page.editServer; onClicked: page.network.setField("dual", true) }
                                        }
                                    }
                                }
                                GridLayout {
                                    Layout.fillWidth: true; columns: 2; columnSpacing: 14
                                    ColumnLayout {
                                        Layout.fillWidth: true; Layout.preferredWidth: 1
                                        visible: page.f.dual || page.f.side !== "B"; enabled: page.editServer
                                        Label { text: "服务网卡 A"; color: page.colors.muted }
                                        CardSelect { objectName: "cmb_network_card_a"; field: "netcard"; implicitWidth: 100 }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true; Layout.preferredWidth: 1
                                        visible: page.f.dual || page.f.side === "B"; enabled: page.editServer
                                        Label { text: "服务网卡 B"; color: page.colors.muted }
                                        CardSelect { objectName: "cmb_network_card_b"; field: "netcardB"; implicitWidth: 100 }
                                    }
                                    Item { visible: !page.f.dual; Layout.fillWidth: true; Layout.preferredWidth: 1 }
                                }
                                Divider {}
                                SectionToggle {
                                    id: details; objectName: "btn_network_ieds"; secondary: true
                                    text: "IED 地址与协议参数 · 已选 " + page.f.selectedCount + " / " + page.network.ieds.length
                                }
                                ColumnLayout {
                                    visible: details.expanded; enabled: page.editServer
                                    Layout.fillWidth: true; spacing: 12
                                    Action { text: "刷新网卡"; flat: true; enabled: page.editServer; onClicked: page.network.refreshInterfaces() }
                                    RowLayout {
                                        visible: !page.f.dual
                                        Label { text: "单网侧"; color: page.colors.muted }
                                        NetCombo { model: ["A", "B"]; currentIndex: page.f.side === "B" ? 1 : 0; onActivated: page.network.setField("side", currentText) }
                                    }
                                    GridLayout {
                                        columns: 2; columnSpacing: 12
                                        Entry { visible: page.f.dual || page.f.side !== "B"; label: "服务地址 A"; field: "ip" }
                                        Entry { visible: page.f.dual || page.f.side !== "B"; label: "子网掩码 A"; field: "mask" }
                                        Entry { visible: page.f.dual || page.f.side === "B"; label: "服务地址 B"; field: "ipB" }
                                        Entry { visible: page.f.dual || page.f.side === "B"; label: "子网掩码 B"; field: "maskB" }
                                        Entry { label: "MMS 端口"; field: "port"; numeric: true }
                                    }
                                    RowLayout {
                                        NetInput { id: iedSearch; Layout.fillWidth: true; placeholderText: "搜索 SCD 中的 IED" }
                                        ToolButton {
                                            objectName: "btn_network_ied_all"
                                            text: page.f.selectedCount === page.network.ieds.length ? "☑" : "☐"
                                            Accessible.name: page.f.selectedCount === page.network.ieds.length ? "全不选" : "全选"
                                            ToolTip.visible: hovered; ToolTip.text: Accessible.name
                                            onClicked: page.network.toggleAllIeds()
                                        }
                                    }
                                    ListView {
                                        Layout.fillWidth: true; Layout.preferredHeight: 180; clip: true
                                        model: page.network.ieds.length
                                        ScrollBar.vertical: Ui.ScrollBar { colors: page.colors }
                                        delegate: Ui.CheckBox { colors: page.colors;
                                            required property int index
                                            readonly property var ied: page.network.ieds[index]
                                            width: ListView.view.width
                                            visible: ied.name.toLowerCase().includes(iedSearch.text.toLowerCase())
                                            height: visible ? implicitHeight : 0
                                            text: ied.name + "   A: " + (ied.ip || "—") + (page.f.dual || page.f.side === "B" ? "   B: " + (ied.ipB || "—") : "")
                                            checked: ied.selected
                                            onClicked: page.network.selectIed(ied.name, checked)
                                        }
                                    }
                                }
                            }
                            Divider {}
                            ColumnLayout {
                                Layout.fillWidth: true; Layout.fillHeight: false; Layout.margins: 24; spacing: 14
                                RowLayout {
                                    Label { text: "SNTP 对时"; font.bold: true; color: page.colors.ink }
                                    Item { Layout.fillWidth: true }
                                    Ui.CheckBox { colors: page.colors; text: "启用"; enabled: page.editServer; checked: page.f.sync; onClicked: page.network.setField("sync", checked) }
                                }
                                GridLayout {
                                    Layout.fillWidth: true; columns: 2; columnSpacing: 12
                                    enabled: page.editServer && page.f.sync
                                    Entry { Layout.preferredWidth: 1; label: "对时 IP"; field: "sntpIp" }
                                    ColumnLayout { Layout.fillWidth: true; Layout.preferredWidth: 1; Label { text: "对时网卡"; color: page.colors.muted } CardSelect { field: "sntpCard" } }
                                }
                                Label { text: "随服务端启动对时"; color: page.colors.muted }
                                Label { Layout.fillWidth: true; text: page.network.timeSyncStatus; color: page.colors.muted; wrapMode: Text.Wrap }
                            }
                            Item { Layout.fillHeight: true }
                        }
                        Rectangle { visible: serverCard.width >= 700; Layout.preferredWidth: 1; Layout.fillHeight: true; color: page.colors.edge }
                        ColumnLayout {
                            Layout.fillWidth: true; Layout.preferredWidth: serverCard.width >= 700 ? (serverGrid.width - 1) * 1.1 / 2.1 - 48 : serverGrid.width - 48; Layout.alignment: Qt.AlignTop; Layout.margins: 24; Layout.minimumWidth: 0
                            spacing: 14
                            RowLayout {
                                Label { text: "接入方案配置"; font.bold: true; color: page.colors.ink }
                                Item { Layout.fillWidth: true }
                                Label { text: page.network.receivers.length + " 个接收方"; color: page.colors.muted }
                            }
                            RowLayout {
                                Label { text: "交换机接入"; color: page.colors.ink }
                                Item { Layout.fillWidth: true }
                                Label { text: "共用同一台交换机"; font.pixelSize: 12; color: page.colors.muted }
                            }
                            Label { Layout.fillWidth: true; text: "本机 ↔ 交换机 ↔ 各接收方（可处于不同网段）"; wrapMode: Text.Wrap; color: page.colors.muted }
                            Repeater {
                                model: page.network.receivers.length
                                delegate: Rectangle {
                                    required property int index
                                    readonly property var receiver: page.network.receivers[index]
                                    Layout.fillWidth: true
                                    implicitHeight: receiverFields.implicitHeight + 20
                                    color: page.colors.dark ? "#1d2e47" : "#f7f9fd"; radius: 7; border.color: page.colors.edge
                                    ColumnLayout {
                                        id: receiverFields
                                        anchors.fill: parent; anchors.margins: 10; spacing: 6
                                        RowLayout {
                                            Ui.CheckBox { colors: page.colors; text: receiver.name; enabled: page.editServer; checked: receiver.enabled; onClicked: page.network.setReceiver(index, "enabled", String(checked)) }
                                            Item { Layout.fillWidth: true }
                                            Action {
                                                id: removeReceiver
                                                objectName: "btn_network_remove_receiver_" + index
                                                Layout.preferredWidth: 28; Layout.preferredHeight: 28
                                                implicitWidth: 28; implicitHeight: 28; padding: 0
                                                Accessible.name: "删除接收方"
                                                ToolTip.visible: hovered; ToolTip.text: Accessible.name
                                                enabled: page.editServer
                                                onClicked: page.network.removeReceiver(index)
                                                contentItem: Item {
                                                    Shape {
                                                        anchors.centerIn: parent; width: 18; height: 18
                                                        ShapePath {
                                                            strokeColor: removeReceiver.hovered ? "#df5262" : page.colors.muted
                                                            strokeWidth: 1.4; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin; fillColor: "transparent"
                                                            startX: 3; startY: 5
                                                            PathLine { x: 15; y: 5 }
                                                            PathMove { x: 7; y: 5 }
                                                            PathLine { x: 7; y: 2.5 }
                                                            PathLine { x: 11; y: 2.5 }
                                                            PathLine { x: 11; y: 5 }
                                                            PathMove { x: 4.5; y: 7 }
                                                            PathLine { x: 5.5; y: 15.5 }
                                                            PathLine { x: 12.5; y: 15.5 }
                                                            PathLine { x: 13.5; y: 7 }
                                                            PathMove { x: 7.5; y: 8 }
                                                            PathLine { x: 7.8; y: 12.5 }
                                                            PathMove { x: 10.5; y: 8 }
                                                            PathLine { x: 10.2; y: 12.5 }
                                                        }
                                                    }
                                                }
                                                background: Rectangle {
                                                    radius: 5
                                                    color: removeReceiver.down ? (page.colors.dark ? "#603141" : "#ffdce2") : removeReceiver.hovered ? (page.colors.dark ? "#422b3b" : "#fff0f3") : "transparent"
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
                                                Label { text: "角色"; color: page.colors.muted; font.pixelSize: 13 }
                                                NetCombo { onCard: true; implicitHeight: 34; Layout.fillWidth: true; implicitWidth: 100; model: ["远动机", "监控后台"]; currentIndex: receiver.role === "backend" ? 1 : 0; onActivated: page.network.setReceiver(index, "role", currentIndex === 0 ? "remote" : "backend") }
                                            }
                                            ColumnLayout {
                                                Layout.fillWidth: true; Layout.preferredWidth: 1
                                                visible: page.f.dual || page.f.side !== "B"
                                                Label { text: page.f.dual ? "源 IP 地址 A" : "源 IP 地址"; color: page.colors.muted; font.pixelSize: 13 }
                                                NetInput {
                                                    onCard: true; implicitHeight: 34
                                                    Layout.fillWidth: true; implicitWidth: 100
                                                    text: receiver.ip; placeholderText: "源 IP 地址 A"
                                                    onTextEdited: page.network.setReceiver(index, "ip", text)
                                                }
                                            }
                                            ColumnLayout {
                                                Layout.fillWidth: true; Layout.preferredWidth: 1
                                                visible: page.f.dual || page.f.side === "B"
                                                Label { text: page.f.dual ? "源 IP 地址 B" : "源 IP 地址"; color: page.colors.muted; font.pixelSize: 13 }
                                                NetInput {
                                                    onCard: true; implicitHeight: 34
                                                    Layout.fillWidth: true; implicitWidth: 100
                                                    text: receiver.ipB; placeholderText: "源 IP 地址 B"
                                                    onTextEdited: page.network.setReceiver(index, "ipB", text)
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                            AddAction { objectName: "btn_network_add_receiver"; text: "添加接收方"; enabled: page.editServer; onClicked: page.network.addReceiver() }
                        }
                    }
                    Divider {}
                    RowLayout {
                        Layout.margins: 20
                        Label { Layout.fillWidth: true; text: page.network.serverStatus; wrapMode: Text.Wrap; color: page.colors.muted }
                        Action { text: "恢复临时网络"; enabled: page.network.canOperate && !page.network.busy && !page.network.activeServer && !page.network.active104 && !page.network.preview; onClicked: page.network.restoreNetwork() }
                        Action {
                            objectName: "btn_network_start_server"
                            primary: true
                            text: page.network.activeServer ? "停止服务" : "保存并启动"
                            enabled: (page.network.canOperate || page.network.active104 || page.network.activeServer) && page.network.ready && !page.network.busy && !page.network.preview
                            onClicked: page.network.activeServer ? page.network.stopServer() : page.network.startServer()
                        }
                    }
                }
            }
        }
    }
    Label {
        Layout.fillWidth: true
        visible: text.length > 0
        text: page.network.message
        color: page.colors.accent
        wrapMode: Text.Wrap
    }
    Dialog {
        id: preview
        objectName: "dlg_network_preview"
        anchors.centerIn: parent
        title: "应用网络方案"
        width: Math.min(800, page.width - 32); height: Math.min(560, page.height - 32)
        modal: true; standardButtons: Dialog.Ok | Dialog.Cancel
        onAccepted: page.network.confirmNetwork(true)
        onRejected: page.network.confirmNetwork(false)
        contentItem: ScrollView { TextArea { text: page.network.preview; readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap; color: page.colors.ink } }
    }
    Connections {
        target: page.network
        function onChanged() {
            if (page.network.preview.length > 0 && !preview.opened) preview.open()
            else if (page.network.preview.length === 0 && preview.opened) preview.close()
        }
    }
}
