import QtQuick
import QtQuick.Controls
import PointMatch.Window 1.0

Item {
    id: chrome
    required property var window
    required property QtObject colors
    property int cornerRadius: 12
    property int titleBarRadius: 0
    property int resizeInset: 0
    property bool closeEnabled: true
    readonly property bool maximized: window.visibility === Window.Maximized
    function toggleMaximized() {
        if (maximized) window.showNormal()
        else window.showMaximized()
    }
    NativeWindowChrome {
        id: nativeChrome
        objectName: "adapter_window_chrome"
        titleBar: titleBarSurface
        dark: chrome.colors.dark
        cornerRadius: chrome.cornerRadius
        resizeInset: chrome.resizeInset
        onMaximizeClicked: chrome.toggleMaximized()
    }
    Rectangle {
        id: titleBarSurface
        objectName: "frm_window_titlebar"
        width: parent.width
        height: 46
        color: chrome.colors.surface
        radius: chrome.maximized ? 0 : chrome.titleBarRadius
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: parent.height / 2
            color: parent.color
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: chrome.colors.edge }
        MouseArea {
            objectName: "area_window_drag"
            enabled: !nativeChrome.nativeEnabled
            anchors.fill: parent
            anchors.rightMargin: 152
            property point pressPosition
            onPressed: function(mouse) { pressPosition = Qt.point(mouse.x, mouse.y) }
            onPositionChanged: function(mouse) {
                if (pressed && Math.abs(mouse.x - pressPosition.x) + Math.abs(mouse.y - pressPosition.y) >= Qt.styleHints.startDragDistance)
                    chrome.window.startSystemMove()
            }
            onDoubleClicked: chrome.toggleMaximized()
        }
        Image {
            x: 14; anchors.verticalCenter: parent.verticalCenter
            width: 24; height: 24
            source: "qrc:/qml/assets/appicon.svg"
            sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)
            fillMode: Image.PreserveAspectFit
        }
        Text {
            id: windowTitle
            objectName: "lbl_window_title"
            x: 47; anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, parent.width - x - 166)
            text: chrome.window.title
            color: chrome.colors.ink
            font.pixelSize: 15; font.bold: true
            elide: Text.ElideRight
            HoverHandler { id: titleHover }
            ToolTip.visible: (titleHover.hovered || nativeChrome.captionHovered) && windowTitle.truncated
            ToolTip.text: text
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 9
            Repeater {
                model: ["minimize", "maximize", "close"]
                onItemAdded: function(index, item) {
                    if (index === 0) nativeChrome.minimizeButton = item
                    else if (index === 1) nativeChrome.maximizeButton = item
                    else nativeChrome.closeButton = item
                }
                delegate: ToolButton {
                    id: control
                    required property string modelData
                    objectName: "btn_window_" + modelData
                    width: 40; height: 32; padding: 8
                    enabled: modelData !== "close" || chrome.closeEnabled
                    focusPolicy: Qt.NoFocus
                    readonly property bool chromeHovered: hovered || (modelData === "maximize" && nativeChrome.maximizeHovered)
                    down: pressed || (modelData === "maximize" && nativeChrome.maximizePressed && nativeChrome.maximizeHovered)
                    icon.source: "qrc:/qml/assets/window" + (modelData === "maximize" && chrome.maximized ? "restore" : modelData) + ".svg"
                    icon.width: 16; icon.height: 16
                    icon.color: hovered && modelData === "close" ? "white" : chrome.colors.ink
                    text: modelData === "minimize" ? "最小化" : modelData === "close" ? "关闭" : chrome.maximized ? "还原" : "最大化"
                    display: AbstractButton.IconOnly
                    Accessible.name: text + "窗口"
                    ToolTip.visible: control.chromeHovered
                    ToolTip.text: text
                    background: Rectangle {
                        radius: 5
                        color: control.chromeHovered ? (control.modelData === "close" ? (control.down ? "#b82336" : "#df354a") : (chrome.colors.themeColor("#164b8b", "#edf4ff", "#1c2b3f"))) : "transparent"
                    }
                    onClicked: {
                        if (modelData === "minimize") chrome.window.showMinimized()
                        else if (modelData === "maximize") chrome.toggleMaximized()
                        else chrome.window.close()
                    }
                }
            }
        }
    }
    // Only the perimeter accepts input; the workspace remains interactive.
    Repeater {
        model: [Qt.TopEdge, Qt.BottomEdge, Qt.LeftEdge, Qt.RightEdge,
                Qt.TopEdge | Qt.LeftEdge, Qt.TopEdge | Qt.RightEdge,
                Qt.BottomEdge | Qt.LeftEdge, Qt.BottomEdge | Qt.RightEdge]
        delegate: MouseArea {
            required property int modelData
            readonly property bool horizontal: modelData === Qt.TopEdge || modelData === Qt.BottomEdge
            readonly property bool vertical: modelData === Qt.LeftEdge || modelData === Qt.RightEdge
            visible: !nativeChrome.nativeEnabled && !chrome.maximized && chrome.window.visibility !== Window.FullScreen
            x: (modelData & Qt.RightEdge) ? chrome.width - width : horizontal ? 14 : 0
            y: (modelData & Qt.BottomEdge) ? chrome.height - height : vertical ? 14 : 0
            width: horizontal ? chrome.width - 28 : vertical ? 7 : 14
            height: vertical ? chrome.height - 28 : horizontal ? 7 : 14
            cursorShape: horizontal ? Qt.SizeVerCursor : vertical ? Qt.SizeHorCursor :
                         modelData === (Qt.TopEdge | Qt.LeftEdge) || modelData === (Qt.BottomEdge | Qt.RightEdge) ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
            onPressed: chrome.window.startSystemResize(modelData)
        }
    }
}
