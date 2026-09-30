import QtQuick
import "controls" as Ui
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: page
    required property QtObject network
    required property QtObject colors
    readonly property var f: network.fields
    readonly property bool edit104: network.canOperate && network.channel104Supported && network.ready && !network.busy && !network.active104 && !network.preview
    readonly property bool editServer: network.canOperate && network.serverSupported && network.ready && !network.busy && !network.activeServer && !network.preview
    readonly property bool wide: page.width >= 1052
    spacing: 10
    component NetInput: Ui.Field { colors: page.colors }
    component NetCombo: Ui.Combo { colors: page.colors }
    component Action: Ui.Button { colors: page.colors }
    component SectionToggle: Ui.Button { colors: page.colors;
        property bool expanded: false
        leftPadding: 0; rightPadding: 0
        Layout.fillWidth: true
        implicitHeight: 60
        padding: 0
        contentItem: RowLayout {
            Label { text: parent.parent.text; color: page.colors.ink; font.bold: true; Layout.fillWidth: true }
            Label { text: parent.parent.expanded ? "⌃" : "⌄"; color: page.colors.ink; font.pixelSize: 18 }
        }
        background: Rectangle { color: "transparent" }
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
                implicitHeight: Math.max(page.width >= 1552 ? 730 : 650, clientColumn.implicitHeight + 48)
                color: page.colors.surface; radius: 10; border.color: page.colors.edge
                ColumnLayout {
                    id: clientColumn
                    anchors.fill: parent
                    anchors.margins: 24; spacing: 8
                    RowLayout {
                        Rectangle { width: 36; height: 36; radius: 8; color: page.colors.dark ? "#294363" : "#e9f0ff"; Label { anchors.centerIn: parent; text: "⇄"; font.pixelSize: 23; color: page.colors.accent } }
                        ColumnLayout {
                            Label { text: "104 主站"; font.pixelSize: 19; font.weight: Font.DemiBold; color: page.colors.ink }
                            Label { text: "连接远动机，接收遥信与遥测"; color: page.colors.muted; font.pixelSize: 12 }
                        }
                    }
                    Divider {}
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
                    Divider {}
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
                            model: 4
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
                    Label { text: page.network.serverSupported ? "当前通道 · 对点与遥控" : "当前通道 · 接收监视与遥控"; color: page.colors.muted }
                    NetCombo {
                        objectName: "cmb_network_active"
                        Layout.maximumWidth: page.network.serverSupported ? page.width : 400
                        Layout.fillWidth: true; enabled: page.edit104
                        model: ["远动机 1", "远动机 2", "远动机 3", "远动机 4"]
                        currentIndex: page.f.activeChannel
                        onActivated: page.network.setField("activeChannel", currentIndex)
                    }
                    Label { text: "切换当前通道前，请先断开连接。"; color: page.colors.muted }
                    Item { Layout.fillHeight: true; Layout.minimumHeight: 12 }
                    Divider {}
                    RowLayout {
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
                implicitHeight: Math.max(page.width >= 1552 ? 730 : 650, serverColumn.implicitHeight + 48)
                color: page.colors.surface; radius: 10; border.color: page.colors.edge
                ColumnLayout {
                    id: serverColumn
                    anchors.fill: parent
                    anchors.margins: 24; spacing: 20
                    RowLayout {
                        Rectangle { width: 36; height: 36; radius: 8; color: page.colors.dark ? "#294363" : "#e9f0ff"; Label { anchors.centerIn: parent; text: "▤"; font.pixelSize: 23; color: page.colors.accent } }
                        ColumnLayout {
                            Label { text: "61850 服务端"; font.pixelSize: 19; font.weight: Font.DemiBold; color: page.colors.ink }
                            Label { text: "模拟 IED，向接收方提供数据"; color: page.colors.muted; font.pixelSize: 12 }
                        }
                    }
                    Divider {}
                    GridLayout {
                        Layout.fillWidth: true
                        id: serverGrid
                        columns: serverCard.width >= 700 ? 3 : 1
                        columnSpacing: 24; rowSpacing: 24
                        ColumnLayout {
                            Layout.fillWidth: true; Layout.preferredWidth: serverCard.width >= 700 ? (serverGrid.width - 49) / 2.1 : 1; Layout.alignment: Qt.AlignTop
                            Layout.maximumWidth: serverCard.width >= 700 ? (serverGrid.width - 49) / 2.1 : -1
                            spacing: 16
                            RowLayout {
                                Label { text: "服务端网络配置"; font.bold: true; color: page.colors.ink; Layout.fillWidth: true }
                                Action { implicitWidth: 48; implicitHeight: 30; leftPadding: 8; rightPadding: 8; text: "单网"; checkable: true; checked: !page.f.dual; enabled: page.editServer; onClicked: page.network.setField("dual", false) }
                                Action { implicitWidth: 48; implicitHeight: 30; leftPadding: 8; rightPadding: 8; text: "双网"; checkable: true; checked: page.f.dual; enabled: page.editServer; onClicked: page.network.setField("dual", true) }
                            }
                            ColumnLayout {
                                visible: page.f.dual || page.f.side !== "B"
                                enabled: page.editServer
                                Label { text: "服务网卡 A"; color: page.colors.muted }
                                CardSelect { field: "netcard" }
                            }
                            ColumnLayout {
                                visible: page.f.dual || page.f.side === "B"
                                enabled: page.editServer
                                Label { text: "服务网卡 B"; color: page.colors.muted }
                                CardSelect { field: "netcardB" }
                            }
                            ToolButton { text: "↻ 刷新网卡"; enabled: page.editServer; onClicked: page.network.refreshInterfaces() }
                            Divider {}
                            SectionToggle {
                                id: details; objectName: "btn_network_ieds"
                                text: "IED 地址与协议参数 · 已选 " + page.f.selectedCount + " / " + page.network.ieds.length
                            }
                            ColumnLayout {
                                visible: details.expanded; enabled: page.editServer
                                Layout.fillWidth: true; spacing: 12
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
                                    ScrollBar.vertical: ScrollBar {}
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
                            Divider {}
                            RowLayout {
                                Label { text: "SNTP 对时"; font.bold: true; color: page.colors.ink }
                                Item { Layout.fillWidth: true }
                                Ui.CheckBox { colors: page.colors; text: "启用"; enabled: page.editServer; checked: page.f.sync; onClicked: page.network.setField("sync", checked) }
                            }
                            GridLayout {
                                Layout.fillWidth: true; columns: 2; columnSpacing: 12
                                enabled: page.editServer && page.f.sync
                                Entry { label: "对时 IP"; field: "sntpIp" }
                                ColumnLayout { Label { text: "对时网卡"; color: page.colors.muted } CardSelect { field: "sntpCard" } }
                            }
                            Label { text: "随服务端启动对时"; color: page.colors.muted }
                            Label { Layout.fillWidth: true; text: page.network.timeSyncStatus; color: page.colors.muted; wrapMode: Text.Wrap }
                        }
                        Rectangle { visible: serverCard.width >= 700; Layout.preferredWidth: 1; Layout.fillHeight: true; color: page.colors.edge }
                        ColumnLayout {
                            Layout.fillWidth: true; Layout.preferredWidth: 1.1; Layout.alignment: Qt.AlignTop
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
                                    implicitHeight: receiverFields.implicitHeight + 32
                                    color: page.colors.dark ? "#1d2e47" : "#f7f9fd"; radius: 7; border.color: page.colors.edge
                                    ColumnLayout {
                                        id: receiverFields
                                        anchors.fill: parent; anchors.margins: 16; spacing: 12
                                        RowLayout {
                                            Ui.CheckBox { colors: page.colors; text: receiver.name; enabled: page.editServer; checked: receiver.enabled; onClicked: page.network.setReceiver(index, "enabled", String(checked)) }
                                            Item { Layout.fillWidth: true }
                                            ToolButton { text: "×"; Accessible.name: "删除接收方"; enabled: page.editServer; onClicked: page.network.removeReceiver(index) }
                                        }
                                        GridLayout {
                                            Layout.fillWidth: true
                                            columns: page.f.dual ? 1 : 2
                                            columnSpacing: 14; rowSpacing: 12
                                            enabled: page.editServer && receiver.enabled
                                            ColumnLayout {
                                                Layout.fillWidth: true; Layout.preferredWidth: 1
                                                Label { text: "角色"; color: page.colors.muted; font.pixelSize: 13 }
                                                NetCombo { Layout.fillWidth: true; implicitWidth: 100; model: ["远动机", "监控后台"]; currentIndex: receiver.role === "backend" ? 1 : 0; onActivated: page.network.setReceiver(index, "role", currentIndex === 0 ? "remote" : "backend") }
                                            }
                                            ColumnLayout {
                                                Layout.fillWidth: true; Layout.preferredWidth: 1
                                                visible: page.f.dual || page.f.side !== "B"
                                                Label { text: page.f.dual ? "源 IP 地址 A" : "源 IP 地址"; color: page.colors.muted; font.pixelSize: 13 }
                                                NetInput {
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
                                                    Layout.fillWidth: true; implicitWidth: 100
                                                    text: receiver.ipB; placeholderText: "源 IP 地址 B"
                                                    onTextEdited: page.network.setReceiver(index, "ipB", text)
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                            Action { objectName: "btn_network_add_receiver"; Layout.fillWidth: true; text: "＋ 添加接收方"; enabled: page.editServer; onClicked: page.network.addReceiver() }
                        }
                    }
                    Item { Layout.fillHeight: true }
                    Divider {}
                    RowLayout {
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
