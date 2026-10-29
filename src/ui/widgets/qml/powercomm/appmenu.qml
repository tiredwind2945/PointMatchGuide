// Ported from PowerCommTools: src/qml/components/AppMenu.qml
import QtQuick
import QtQuick.Controls
import "."

Menu {
    // 主窗口是自定义无边框窗口（WindowChrome 修改 WM_NCCALCSIZE 移除非客户区）。
    // Qt 6.8+ 的 Menu 默认使用 Popup.Window（独立弹出窗口），其全局坐标
    // 会按窗口残余边框几何映射，导致菜单相对鼠标错位；改回场景内渲染。
    popupType: Popup.Item
    padding: 6
    font.pixelSize: Theme.fontBody
    palette.text: Theme.primaryText
    palette.highlight: Theme.accentSoft
    palette.highlightedText: Theme.accentDark
    background: Rectangle {
        implicitWidth: 224
        radius: Theme.radius
        color: Theme.surface
        border.color: Theme.border
    }
    delegate: AppMenuItem {}
}
