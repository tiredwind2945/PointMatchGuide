import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

ApplicationWindow {
    id: root
    visible: true
    width: 400
    height: 700
    title: "IEC 104 Mobile"

    property var eventLog: []

    SwipeView {
        id: swipeView
        anchors.fill: parent
        currentIndex: tabBar.currentIndex

        // ---- 第1页：连接 ----
        Page {
            ScrollView {
                anchors.fill: parent
                contentWidth: parent.width

                ColumnLayout {
                    width: parent.width
                    spacing: 12

                    // 状态指示
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.margins: 16
                        height: 60
                        radius: 8
                        color: iec104.connected ? "#4CAF50" : "#F44336"

                        RowLayout {
                            anchors.centerIn: parent
                            spacing: 8
                            Label {
                                text: iec104.connected ? "\u25CF" : "\u25CB"
                                color: "white"
                                font.pixelSize: 24
                            }
                            Label {
                                text: iec104.stateText
                                color: "white"
                                font.pixelSize: 18
                                font.bold: true
                            }
                        }
                    }

                    // 连接配置
                    GroupBox {
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        title: "连接配置"

                        ColumnLayout {
                            anchors.fill: parent
                            spacing: 8

                            RowLayout {
                                Label { text: "IP:"; Layout.preferredWidth: 60 }
                                TextField {
                                    id: ipField
                                    Layout.fillWidth: true
                                    placeholderText: "192.168.1.100"
                                    text: iec104.remoteIp
                                    onTextChanged: iec104.remoteIp = text
                                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                                }
                            }
                            RowLayout {
                                Label { text: "端口:"; Layout.preferredWidth: 60 }
                                TextField {
                                    id: portField
                                    Layout.fillWidth: true
                                    placeholderText: "2404"
                                    text: iec104.remotePort
                                    onTextChanged: iec104.remotePort = parseInt(text) || 2404
                                    inputMethodHints: Qt.ImhDigitsOnly
                                }
                            }
                            RowLayout {
                                Label { text: "ASDU:"; Layout.preferredWidth: 60 }
                                TextField {
                                    id: asduField
                                    Layout.fillWidth: true
                                    placeholderText: "1"
                                    text: iec104.asduAddr
                                    onTextChanged: iec104.asduAddr = parseInt(text) || 1
                                    inputMethodHints: Qt.ImhDigitsOnly
                                }
                            }
                            RowLayout {
                                Label { text: "命令格式:"; Layout.preferredWidth: 60 }
                                ComboBox {
                                    id: cmdFmtCombo
                                    Layout.fillWidth: true
                                    model: ["国标标准", "南网扩展(NARI)"]
                                    currentIndex: iec104.commandFormat
                                    onCurrentIndexChanged: iec104.commandFormat = currentIndex
                                }
                            }
                        }
                    }

                    // 连接按钮
                    Button {
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        text: iec104.connected ? "断开" : "连接"
                        font.pixelSize: 16
                        highlighted: true
                        onClicked: {
                            if (iec104.connected)
                                iec104.disconnect();
                            else
                                iec104.connectTo();
                        }
                    }

                    // 统计
                    GroupBox {
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        title: "统计"

                        Grid {
                            columns: 2
                            spacing: 8
                            columnSpacing: 20
                            Label { text: "发送帧: " + iec104.txCount }
                            Label { text: "接收帧: " + iec104.rxCount }
                            Label { text: "在线: " + iec104.onlineSeconds + "s" }
                            Label { text: "命令忙: " + (iec104.commandBusy ? "是" : "否") }
                        }
                    }

                    Item { Layout.fillHeight: true }
                }
            }
        }

        // ---- 第2页：数据 ----
        Page {
            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                TabBar {
                    id: dataTabBar
                    Layout.fillWidth: true
                    TabButton { text: "遥信 (" + iec104.yxModel.count + ")" }
                    TabButton { text: "遥测 (" + iec104.ycModel.count + ")" }
                }

                StackLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    currentIndex: dataTabBar.currentIndex

                    // 遥信列表
                    ListView {
                        id: yxList
                        model: iec104.yxModel
                        clip: true

                        header: Row {
                            width: yxList.width
                            padding: 8
                            Label { width: parent.width * 0.3; text: "IOA"; font.bold: true }
                            Label { width: parent.width * 0.3; text: "值"; font.bold: true }
                            Label { width: parent.width * 0.4; text: "时标"; font.bold: true }
                        }

                        delegate: ItemDelegate {
                            width: yxList.width
                            contentItem: Row {
                                padding: 4
                                Label { width: parent.width * 0.3; text: model.ioa }
                                Label {
                                    width: parent.width * 0.3
                                    text: model.value ? "合" : "分"
                                    color: model.value ? "#4CAF50" : "#F44336"
                                    font.bold: true
                                }
                                Label {
                                    width: parent.width * 0.4
                                    text: model.timestamp ? Qt.formatDateTime(model.timestamp, "hh:mm:ss") : "-"
                                    font.pointSize: 9
                                    color: "#888"
                                }
                            }
                        }
                    }

                    // 遥测列表
                    ListView {
                        id: ycList
                        model: iec104.ycModel
                        clip: true

                        header: Row {
                            width: ycList.width
                            padding: 8
                            Label { width: parent.width * 0.3; text: "IOA"; font.bold: true }
                            Label { width: parent.width * 0.3; text: "值"; font.bold: true }
                            Label { width: parent.width * 0.4; text: "时标"; font.bold: true }
                        }

                        delegate: ItemDelegate {
                            width: ycList.width
                            contentItem: Row {
                                padding: 4
                                Label { width: parent.width * 0.3; text: model.ioa }
                                Label {
                                    width: parent.width * 0.3
                                    text: typeof model.value === "number"
                                          ? model.value.toFixed(3)
                                          : model.value
                                }
                                Label {
                                    width: parent.width * 0.4
                                    text: model.timestamp ? Qt.formatDateTime(model.timestamp, "hh:mm:ss") : "-"
                                    font.pointSize: 9
                                    color: "#888"
                                }
                            }
                        }
                    }
                }

                Button {
                    Layout.fillWidth: true
                    text: "清空数据"
                    onClicked: {
                        iec104.yxModel.clear();
                        iec104.ycModel.clear();
                    }
                }
            }
        }

        // ---- 第3页：命令 ----
        Page {
            ScrollView {
                anchors.fill: parent
                contentWidth: parent.width

                ColumnLayout {
                    width: parent.width
                    spacing: 12

                    // 操作命令
                    GroupBox {
                        Layout.fillWidth: true
                        Layout.margins: 16
                        title: "操作命令"

                        GridLayout {
                            anchors.fill: parent
                            columns: 2
                            columnSpacing: 8
                            rowSpacing: 8

                            Button {
                                Layout.fillWidth: true
                                text: "总召"
                                enabled: iec104.connected
                                onClicked: iec104.sendGeneralInterrogation()
                            }
                            Button {
                                Layout.fillWidth: true
                                text: "对时"
                                enabled: iec104.connected
                                onClicked: iec104.sendClockSync()
                            }
                            Button {
                                Layout.fillWidth: true
                                text: "测试帧"
                                enabled: iec104.connected
                                onClicked: iec104.sendTestFrame()
                            }
                        }
                    }

                    // 遥控
                    GroupBox {
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        title: "遥控"

                        ColumnLayout {
                            anchors.fill: parent
                            spacing: 8

                            RowLayout {
                                Label { text: "IOA:" }
                                TextField {
                                    id: rcIoaField
                                    Layout.fillWidth: true
                                    placeholderText: "信息体地址"
                                    inputMethodHints: Qt.ImhDigitsOnly
                                }
                            }
                            RowLayout {
                                spacing: 8
                                Button {
                                    Layout.fillWidth: true
                                    text: "控分"
                                    enabled: iec104.connected
                                    onClicked: iec104.sendRemoteControl(parseInt(rcIoaField.text) || 0, false)
                                }
                                Button {
                                    Layout.fillWidth: true
                                    text: "控合"
                                    enabled: iec104.connected
                                    onClicked: iec104.sendRemoteControl(parseInt(rcIoaField.text) || 0, true)
                                }
                            }
                        }
                    }

                    // 遥调
                    GroupBox {
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        title: "遥调"

                        ColumnLayout {
                            anchors.fill: parent
                            spacing: 8

                            RowLayout {
                                Label { text: "IOA:" }
                                TextField {
                                    id: spIoaField
                                    Layout.fillWidth: true
                                    placeholderText: "信息体地址"
                                    inputMethodHints: Qt.ImhDigitsOnly
                                }
                            }
                            RowLayout {
                                Label { text: "值:" }
                                TextField {
                                    id: spValField
                                    Layout.fillWidth: true
                                    placeholderText: "设定值"
                                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                                }
                            }
                            Button {
                                Layout.fillWidth: true
                                text: "发送设定"
                                enabled: iec104.connected
                                onClicked: iec104.sendSetpoint(
                                    parseInt(spIoaField.text) || 0,
                                    parseFloat(spValField.text) || 0.0
                                )
                            }
                        }
                    }

                    // 命令结果
                    Connections {
                        target: iec104
                        function onCommandResult(type, ioa, ok, desc) {
                            root.eventLog.push(
                                (ok ? "[OK] " : "[FAIL] ") +
                                "命令TI=" + type + " IOA=" + ioa + " " + desc
                            );
                        }
                    }

                    Item { Layout.fillHeight: true }
                }
            }
        }

        // ---- 第4页：日志 ----
        Page {
            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                ListView {
                    id: logView
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: root.eventLog.length

                    delegate: ItemDelegate {
                        width: logView.width
                        contentItem: Label {
                            text: root.eventLog[index] || ""
                            wrapMode: Text.Wrap
                            font.pointSize: 10
                        }
                    }

                    Connections {
                        target: iec104
                        function onEventOccurred(event) {
                            root.eventLog.push(Qt.formatDateTime(new Date(), "hh:mm:ss") + " " + event);
                            logView.positionViewAtEnd();
                        }
                        function onCommandResult(type, ioa, ok, desc) {
                            logView.positionViewAtEnd();
                        }
                    }
                }

                Button {
                    Layout.fillWidth: true
                    text: "清空日志"
                    onClicked: {
                        root.eventLog = [];
                        logView.model = 0;
                        logView.model = root.eventLog.length;
                    }
                }
            }
        }
    }

    // 底部导航栏
    footer: TabBar {
        id: tabBar
        currentIndex: swipeView.currentIndex

        TabButton { text: "连接" }
        TabButton { text: "数据" }
        TabButton { text: "命令" }
        TabButton { text: "日志" }
    }
}
