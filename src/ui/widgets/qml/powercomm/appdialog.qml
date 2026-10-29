// Ported from PowerCommTools: src/qml/components/AppDialog.qml
import QtQuick
import QtQuick.Controls
import "."

Dialog {
    id: control
    padding: 20
    font.pixelSize: Theme.fontBody
    palette.windowText: Theme.primaryText
    background: Rectangle {
        radius: Theme.radiusLarge
        color: Theme.surface
        border.color: Theme.border
    }
    header: Label {
        text: control.title
        visible: text.length > 0
        padding: 20
        bottomPadding: 12
        font.pixelSize: Theme.fontHeading
        font.weight: Font.DemiBold
        color: Theme.primaryText
        elide: Text.ElideRight
    }
    // 自定义 footer 按钮的官方可靠写法：弹窗直接覆盖 footer，按钮声明为
    // DialogButtonBox 的直接子对象（子对象自动入盒计数并参与布局）。
    // 不要尝试经包装属性转发按钮数组——列表属性赋值不会建立按钮盒父子
    // 关系，会出现 count=0、footer 整体隐藏、按钮双不可见的问题。
    // footer: DialogButtonBox {
    //     padding: 12; spacing: 8; alignment: Qt.AlignRight
    //     background: Rectangle { color: "transparent" }
    //     AppButton { text: qsTr("取消"); DialogButtonBox.buttonRole: DialogButtonBox.ActionRole ... }
    // }
    footer: DialogButtonBox {
        visible: count > 0
        padding: 12
        spacing: 8
        // 按钮统一靠右下角排列，不再按平台布局拆分左右两组。
        alignment: Qt.AlignRight
        standardButtons: control.standardButtons
        delegate: AppButton {
            primary: DialogButtonBox.buttonRole === DialogButtonBox.AcceptRole
                     || DialogButtonBox.buttonRole === DialogButtonBox.YesRole
        }
        background: Rectangle { color: "transparent" }
    }
}
