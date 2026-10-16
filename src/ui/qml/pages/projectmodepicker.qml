import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls" as Ui

ColumnLayout {
    id: picker
    required property var modes
    required property QtObject colors
    property int currentIndex: 0
    readonly property var currentMode: modes[currentIndex] || ({})
    signal activated()
    objectName: "grp_new_project_modes"
    spacing: 18

    function showDiagram(index) {
        diagram.mode = picker.modes[index]
        diagram.setSource("qrc:/qml/projectmodediagram.qml", {"mode": diagram.mode, "colors": picker.colors})
        communication.open()
    }
    function moveMode(offset) {
        currentIndex = Math.max(0, Math.min(modes.length - 1, currentIndex + offset))
        modeCards.itemAt(currentIndex).forceActiveFocus()
    }

    ScrollView {
        id: cardScroll
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        clip: true
        ScrollBar.vertical: Ui.ScrollBar {
            colors: picker.colors
            parent: cardScroll
            x: cardScroll.width - width
            height: cardScroll.availableHeight
        }
        ColumnLayout {
            width: Math.min(cardScroll.availableWidth, 1256)
            x: Math.max(0, (cardScroll.availableWidth - width) / 2)
            spacing: 20
            Label { text: "选择工作模式"; font.pixelSize: 28; font.bold: true; color: picker.colors.ink }
            Label { Layout.fillWidth: true; text: "从现场任务出发，选择适合的发点与核对方式。"; wrapMode: Text.Wrap; color: picker.colors.muted }
            GridLayout {
                id: modeGrid
                Layout.fillWidth: true
                columns: width < 700 ? 1 : 2
                columnSpacing: 20
                rowSpacing: 20
                Repeater {
                    id: modeCards
                    model: picker.modes
                    AbstractButton {
                        id: card
                        required property var modelData
                        required property int index
                        objectName: "rdo_project_mode_" + index
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        implicitHeight: cardContent.implicitHeight + topPadding + bottomPadding
                        leftPadding: 23
                        rightPadding: 23
                        topPadding: 22
                        bottomPadding: 16
                        checkable: true
                        autoExclusive: true
                        checked: picker.currentIndex === index
                        hoverEnabled: true
                        focusPolicy: Qt.StrongFocus
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.name
                        Accessible.description: modelData.description
                        onClicked: picker.currentIndex = index
                        Keys.onReturnPressed: { picker.currentIndex = index; picker.activated() }
                        Keys.onLeftPressed: picker.moveMode(-1)
                        Keys.onRightPressed: picker.moveMode(1)
                        Keys.onUpPressed: picker.moveMode(-modeGrid.columns)
                        Keys.onDownPressed: picker.moveMode(modeGrid.columns)
                        background: Rectangle {
                            radius: 14
                            color: card.hovered ? picker.colors.themeColor("#103365", "#fbfcff", "#151f2b") : picker.colors.surface
                            border.width: card.checked || card.activeFocus ? 2 : 1
                            border.color: card.checked || card.activeFocus ? picker.colors.accent : picker.colors.edge
                        }
                        contentItem: ColumnLayout {
                            id: cardContent
                            spacing: 16
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 14
                                Rectangle {
                                    Layout.preferredWidth: 46
                                    Layout.preferredHeight: 46
                                    radius: 12
                                    color: picker.colors.themeColor("#173e67", ["#edf4ff", "#edf8f5", "#f1effa", "#fcf6eb"][card.index], "#243246")
                                    Image {
                                        anchors.centerIn: parent
                                        source: card.modelData.icon
                                        sourceSize: Qt.size(46, 46)
                                        width: 23; height: 23
                                        Accessible.ignored: true
                                    }
                                }
                                Label { Layout.fillWidth: true; text: card.modelData.name; wrapMode: Text.Wrap; font.pixelSize: 21; font.weight: Font.DemiBold; color: picker.colors.ink }
                                Rectangle {
                                    Layout.preferredWidth: 17; Layout.preferredHeight: 17
                                    radius: 9
                                    color: "transparent"
                                    border.color: card.checked ? picker.colors.accent : picker.colors.muted
                                    Rectangle { anchors.centerIn: parent; width: 9; height: 9; radius: 5; color: picker.colors.accent; visible: card.checked }
                                }
                            }
                            Label { Layout.fillWidth: true; Layout.minimumHeight: 48; text: card.modelData.description; wrapMode: Text.Wrap; font.pixelSize: 14; lineHeight: 1.5; color: picker.colors.muted }
                            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: picker.colors.edge }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 12
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Label { text: "开始工作前必需"; font.pixelSize: 12; color: picker.colors.muted }
                                    Flow {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        Repeater {
                                            model: card.modelData.requiredFiles
                                            Rectangle {
                                                required property string modelData
                                                implicitWidth: chip.implicitWidth + 14
                                                implicitHeight: 24
                                                radius: 4
                                                color: picker.colors.themeColor("#173e67", "#eef3f9", "#223246")
                                                Label { id: chip; anchors.centerIn: parent; text: parent.modelData; font.pixelSize: 12; color: picker.colors.ink }
                                            }
                                        }
                                    }
                                    Label { Layout.fillWidth: true; text: card.modelData.preparationNote; wrapMode: Text.Wrap; font.pixelSize: 12; color: picker.colors.muted }
                                }
                                Ui.Button {
                                    objectName: "btn_project_mode_diagram_" + card.index
                                    colors: picker.colors
                                    text: "通信示意"
                                    flat: true
                                    font.pixelSize: 12
                                    leftPadding: 4; rightPadding: 4
                                    icon.source: "qrc:/qml/assets/eye.svg"
                                    icon.width: 14; icon.height: 14
                                    onClicked: picker.showDiagram(card.index)
                                }
                            }
                        }
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                text: "资料可分步准备：创建时导入 SCD，其他必需资料在创建后补齐。主站模拟可无 SCD 创建，CIME 均为可选。"
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: picker.colors.muted
                Layout.bottomMargin: 12
            }
        }
    }

    Ui.ThemedDialog {
        id: communication
        objectName: "dlg_project_mode_diagram"
        colors: picker.colors
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(1120, parent.width - 48)
        height: Math.min(parent.height - 64, width * 2 / 3 + 160)
        title: diagram.mode.name || "通信示意"
        subtitle: diagram.mode.description || ""
        standardButtons: Dialog.Close
        acceptObjectName: "btn_close_project_mode_diagram"
        modal: true
        closePolicy: Popup.CloseOnEscape
        contentItem: Loader {
            id: diagram
            objectName: "grp_project_mode_preview"
            property var mode: ({})
            active: communication.visible
        }
    }
}
