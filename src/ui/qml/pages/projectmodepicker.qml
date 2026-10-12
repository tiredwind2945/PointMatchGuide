import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls" as Ui

ColumnLayout {
    id: picker
    required property var modes
    required property QtObject colors
    property alias currentIndex: carousel.currentIndex
    signal activated()
    spacing: 18
    Label { text: "选择工作模式"; font.pixelSize: 28; font.bold: true; color: picker.colors.ink; Layout.alignment: Qt.AlignHCenter }
    Label { text: picker.modes[picker.currentIndex]?.creationRequiresScd === false ? "确认模式后填写工程信息；SCD 可选，创建后导入主站点表" : "切换查看模式架构，确认后导入 SCD 并读取工程信息"; color: picker.colors.muted; Layout.alignment: Qt.AlignHCenter }
    PathView {
        id: carousel
        objectName: "swp_new_project_mode"
        Layout.fillWidth: true; Layout.fillHeight: true
        clip: true; model: picker.modes; pathItemCount: 3
        preferredHighlightBegin: 0.5; preferredHighlightEnd: 0.5
        highlightRangeMode: PathView.StrictlyEnforceRange
        snapMode: PathView.SnapOneItem; dragMargin: width
        focus: true
        Keys.onLeftPressed: decrementCurrentIndex()
        Keys.onRightPressed: incrementCurrentIndex()
        Keys.onReturnPressed: picker.activated()
        path: Path {
            startX: -carousel.width * 0.15; startY: carousel.height / 2
            PathAttribute { name: "cardScale"; value: 0.72 }
            PathAttribute { name: "cardOpacity"; value: 0.40 }
            PathLine { x: carousel.width / 2; y: carousel.height / 2 }
            PathAttribute { name: "cardScale"; value: 1 }
            PathAttribute { name: "cardOpacity"; value: 1 }
            PathLine { x: carousel.width * 1.15; y: carousel.height / 2 }
            PathAttribute { name: "cardScale"; value: 0.72 }
            PathAttribute { name: "cardOpacity"; value: 0.40 }
        }
        delegate: Rectangle {
            id: card
            required property var modelData
            required property int index
            width: Math.min(980, carousel.width * 0.76); height: carousel.height - 8
            scale: PathView.cardScale === undefined ? 1 : PathView.cardScale
            opacity: PathView.cardOpacity === undefined ? 1 : PathView.cardOpacity
            z: PathView.isCurrentItem ? 2 : 1
            radius: 12; color: picker.colors.surface; border.color: picker.colors.edge
            ColumnLayout {
                anchors.fill: parent; anchors.margins: 18; spacing: 12
                Image { source: card.modelData.image; Layout.fillWidth: true; Layout.fillHeight: true; fillMode: Image.PreserveAspectFit; smooth: true }
                Label { text: card.modelData.name; Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; font.pixelSize: 23; font.bold: true; color: picker.colors.ink }
                Label { text: card.modelData.description; Layout.fillWidth: true; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter; color: picker.colors.muted }
            }
            TapHandler { onTapped: { if (carousel.currentIndex === card.index) picker.activated(); else carousel.currentIndex = card.index } }
        }
    }
    RowLayout {
        Layout.alignment: Qt.AlignHCenter; spacing: 24
        Ui.Button { colors: picker.colors; objectName: "btn_mode_previous"; text: "上一个模式"; onClicked: carousel.decrementCurrentIndex() }
        PageIndicator {
            count: picker.modes.length; currentIndex: carousel.currentIndex; interactive: true
            onCurrentIndexChanged: carousel.currentIndex = currentIndex
            delegate: Rectangle {
                required property int index
                implicitWidth: 8; implicitHeight: 8; radius: 4
                color: index === carousel.currentIndex ? picker.colors.accent : picker.colors.muted
                opacity: index === carousel.currentIndex ? 1 : 0.55
            }
        }
        Ui.Button { colors: picker.colors; objectName: "btn_mode_next"; text: "下一个模式"; onClicked: carousel.incrementCurrentIndex() }
    }
}
