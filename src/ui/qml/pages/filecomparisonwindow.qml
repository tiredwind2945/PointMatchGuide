import QtQuick
import QtQuick.Controls
import "controls" as Ui

ApplicationWindow {
    id: window
    required property QtObject imports
    required property QtObject colors
    required property Window ownerWindow
    objectName: "dlg_file_comparison"
    title: "工程文件版本比较"
    width: 1100
    height: 760
    minimumWidth: 760
    minimumHeight: 520
    visible: false
    transientParent: ownerWindow
    modality: Qt.NonModal
    readonly property bool customChrome: Qt.platform.os === "windows" || Qt.platform.os === "linux"
    flags: Qt.Window | (customChrome ? Qt.FramelessWindowHint | Qt.WindowSystemMenuHint
                                     | Qt.WindowMinimizeButtonHint | Qt.WindowMaximizeButtonHint
                                     | Qt.WindowCloseButtonHint : 0)
    color: colors.color
    font: ownerWindow.font
    palette: ownerWindow.palette

    function open() {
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
            if (!window.imports.hasProject) window.close()
        }
    }
    Ui.WindowChrome {
        window: window
        colors: window.colors
        visible: window.customChrome
        parent: window.Overlay.overlay
        z: 1000000
        width: window.width
        height: window.height
    }
    FileComparisonPanel {
        id: panel
        imports: window.imports
        colors: window.colors
        anchors.fill: parent
        anchors.margins: 12
        anchors.topMargin: (window.customChrome ? 46 : 0) + 12
    }
}
