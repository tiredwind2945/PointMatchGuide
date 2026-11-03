import QtQuick
import QtQuick.Controls
import "controls" as Ui

ApplicationWindow {
    id: window
    required property QtObject imports
    required property QtObject colors
    required property Window ownerWindow
    objectName: "dlg_mapping_maintenance"
    title: "人工映射维护"
    width: 1100
    height: 760
    minimumWidth: 760
    minimumHeight: 520
    visible: false
    transientParent: ownerWindow
    modality: Qt.NonModal
    readonly property bool customChrome: Qt.platform.os === "windows" || Qt.platform.os === "linux"
    readonly property int shadowMargin: customChrome && visibility !== Window.Maximized
                                         && visibility !== Window.FullScreen ? 16 : 0
    flags: Qt.Window | (customChrome ? Qt.FramelessWindowHint | Qt.WindowSystemMenuHint
                                     | Qt.WindowMinimizeButtonHint | Qt.WindowMaximizeButtonHint
                                     | Qt.WindowCloseButtonHint : 0)
    color: customChrome ? "transparent" : colors.color
    font: ownerWindow.font
    palette: ownerWindow.palette

    property string openedProject: ""
    function open() {
        openedProject = imports.projectDirectory
        if (!visible) {
            x = ownerWindow.x + Math.max(0, (ownerWindow.width - width) / 2)
            y = ownerWindow.y + Math.max(0, (ownerWindow.height - height) / 2)
        }
        show()
        if (visibility === Window.Minimized) showNormal()
        raise()
        requestActivate()
    }
    onClosing: panel.closeDialogs()
    Connections {
        target: window.ownerWindow
        function onVisibleChanged() {
            if (!window.ownerWindow.visible) window.close()
        }
    }
    Connections {
        target: window.imports
        function onProjectChanged() {
            if (!window.imports.hasProject || window.imports.projectDirectory !== window.openedProject) window.close()
        }
    }
    Ui.WindowChrome {
        window: window
        colors: window.colors
        visible: window.customChrome
        parent: window.Overlay.overlay
        z: 1000000
        x: window.shadowMargin
        y: window.shadowMargin
        width: window.width - 2 * window.shadowMargin
        height: window.height - 2 * window.shadowMargin
        cornerRadius: 0
        titleBarRadius: 12
        resizeInset: window.shadowMargin
    }
    Rectangle {
        parent: window.Overlay.overlay
        x: window.shadowMargin
        y: window.shadowMargin
        width: parent.width - 2 * window.shadowMargin
        height: parent.height - 2 * window.shadowMargin
        z: 1000001
        visible: window.shadowMargin > 0
        color: "transparent"
        radius: 12
        border.color: window.colors.themeColor("#9bb0c8", "#b8c7da", "#526174")
    }
    Repeater {
        model: window.shadowMargin > 0 ? 8 : 0
        Rectangle {
            required property int index
            readonly property real spread: (index + 1) * 2
            x: window.shadowMargin - spread
            y: window.shadowMargin - spread
            width: window.width - 2 * (window.shadowMargin - spread)
            height: window.height - 2 * (window.shadowMargin - spread)
            radius: 12 + spread
            color: "#0a000000"
        }
    }
    Rectangle {
        x: window.shadowMargin
        y: window.shadowMargin
        width: window.width - 2 * window.shadowMargin
        height: window.height - 2 * window.shadowMargin
        radius: window.shadowMargin > 0 ? 12 : 0
        color: window.colors.color
    }
    Shortcut {
        sequence: "Escape"
        enabled: window.visible && !panel.confirmationOpen
        onActivated: window.close()
    }
    MappingPanel {
        id: panel
        imports: window.imports
        colors: window.colors
        anchors.fill: parent
        anchors.margins: window.shadowMargin + 12
        anchors.topMargin: window.shadowMargin + (window.customChrome ? 46 : 0) + 12
        anchors.bottomMargin: window.shadowMargin + 68
    }
    Ui.Button {
        objectName: "btn_mapping_window_close"
        colors: window.colors
        text: "关闭"
        outlined: true
        anchors.right: parent.right; anchors.rightMargin: window.shadowMargin + 24
        anchors.bottom: parent.bottom; anchors.bottomMargin: window.shadowMargin + 16
        onClicked: window.close()
    }
}
