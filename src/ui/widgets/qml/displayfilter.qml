import QtQuick
import QtQuick.Controls
import QtQuick.Shapes
import "." as Ui

Ui.Button {
    id: control
    property bool exceptionsOnly: false
    property string exceptionActionObjectName: "act_displayfilter_exceptions"
    property string filterDescription: "仅筛选显示，不改变执行、接收或报告"
    readonly property color contentColor: primary ? "white" : colors.accent
    signal exceptionsToggled(bool enabled)
    text: exceptionsOnly ? "筛选·异常" : "筛选"
    outlined: exceptionsOnly
    contentItem: Item {
        implicitWidth: caption.implicitWidth + 10 + chevron.width
        implicitHeight: Math.max(caption.implicitHeight, chevron.height)
        Label {
            id: caption
            x: control.mirrored ? parent.width - width : 0
            anchors.verticalCenter: parent.verticalCenter
            text: control.text
            font: control.font
            color: control.contentColor
            verticalAlignment: Text.AlignVCenter
        }
        Shape {
            id: chevron
            Accessible.ignored: true
            width: 12; height: 8
            x: control.mirrored ? 0 : parent.width - width
            anchors.verticalCenter: parent.verticalCenter
            rotation: filterMenu.visible ? 180 : 0
            ShapePath {
                strokeColor: control.contentColor
                strokeWidth: 1.5
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                fillColor: "transparent"
                startX: 1; startY: 1.5
                PathLine { x: 6; y: 6.5 }
                PathLine { x: 11; y: 1.5 }
            }
        }
    }
    Accessible.name: exceptionsOnly ? "筛选，已启用异常分类" : "筛选"
    Accessible.description: filterDescription
    onClicked: { control.forceActiveFocus(); filterMenu.open() }
    toolTipText: filterMenu.visible ? "" : filterDescription
    Ui.Menu {
        id: filterMenu
        colors: control.colors
        objectName: control.objectName + "_menu"
        x: control.width - width
        y: control.height + 6
        onClosed: if (control.visible && control.enabled) control.forceActiveFocus()
        Ui.MenuItem {
            colors: control.colors
            objectName: control.exceptionActionObjectName
            text: "异常"
            checkable: true
            checked: control.exceptionsOnly
            onTriggered: control.exceptionsToggled(checked)
        }
    }
}
