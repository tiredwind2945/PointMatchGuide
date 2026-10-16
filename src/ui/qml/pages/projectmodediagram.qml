import QtQuick
import QtQuick.Shapes
import "projectmodediagrams.js" as Drawings

Rectangle {
    id: diagram
    required property QtObject colors
    required property var mode
    objectName: "grp_project_mode_communication"
    implicitWidth: 1024
    implicitHeight: 683
    radius: 10
    color: colors.themeColor("#183553", "#f2f5f8", "#223043")
    border.color: colors.edge
    readonly property color diagramInk: colors.themeColor("#e0e9f2", "#2e4055", "#e0e9f2")
    readonly property color diagramMuted: colors.themeColor("#b7c5d5", "#576b80", "#b7c5d5")
    readonly property color diagramAccent: colors.themeColor("#b4cde4", "#456f96", "#b4cde4")
    readonly property color wireColor: colors.themeColor("#92b5d3", "#648bae", "#92b5d3")
    readonly property color returnColor: colors.themeColor("#a4b5c6", "#7c91a7", "#a4b5c6")
    // All coordinates use the same 1536 × 1024 illustration canvas.
    readonly property string modeKey: mode.key || ""
    readonly property var drawing: Drawings.drawings[modeKey] || ({hardware: [], labels: [], wires: [], panels: []})

    Item {
        id: canvas
        width: 1536; height: 1024
        scale: Math.min(diagram.width / width, diagram.height / height)
        transformOrigin: Item.TopLeft
        x: (diagram.width - width * scale) / 2
        y: (diagram.height - height * scale) / 2
        Repeater {
            model: diagram.drawing.hardware
            Item {
                required property var modelData
                x: modelData[4]; y: modelData[5]
                width: modelData[2]; height: modelData[3]
                scale: modelData[6] / modelData[2]
                transformOrigin: Item.TopLeft
                clip: true
                Image {
                    objectName: "img_project_mode_device"
                    x: -parent.modelData[0]; y: -parent.modelData[1]
                    width: 1536; height: 1024
                    source: diagram.mode.image
                    smooth: true
                }
            }
        }
        Repeater {
            model: diagram.drawing.panels
            Rectangle {
                required property var modelData
                x: modelData.x; y: modelData.y
                width: modelData.width; height: modelData.height; radius: modelData.radius
                color: modelData.selected ? diagram.colors.themeColor("#34516c", "#e1ecf5", "#34516c")
                                          : diagram.colors.themeColor("#26384c", "#f2f5f8", "#26384c")
                border.color: modelData.selected ? "transparent" : diagram.colors.themeColor("#52677c", "#cbd6e1", "#52677c")
                border.width: 1.5
            }
        }
        Repeater {
            model: diagram.drawing.wires
            Item {
                id: wire
                required property var modelData
                width: 1536; height: 1024
                readonly property color stroke: modelData.returned ? diagram.returnColor : diagram.wireColor
                Shape {
                    anchors.fill: parent
                    ShapePath {
                        strokeColor: wire.stroke; strokeWidth: 4
                        fillColor: "transparent"
                        capStyle: ShapePath.RoundCap
                        joinStyle: ShapePath.RoundJoin
                        strokeStyle: wire.modelData.offline ? ShapePath.DashLine : ShapePath.SolidLine
                        dashPattern: [2.5, 2.5]
                        PathSvg { path: wire.modelData.path }
                    }
                }
                Shape {
                    x: wire.modelData.endX - 18; y: wire.modelData.endY - 10
                    width: 20; height: 20
                    transform: Rotation { origin.x: 18; origin.y: 10; angle: wire.modelData.angle }
                    ShapePath {
                        strokeColor: "transparent"; fillColor: wire.stroke
                        PathSvg { path: "M0 1L18 10L0 19Z" }
                    }
                }
            }
        }
        Repeater {
            model: diagram.drawing.labels
            Text {
                required property var modelData
                readonly property bool leftAligned: modelData.kind === "title" || modelData.kind === "note"
                x: modelData.x - (leftAligned ? 0 : width / 2)
                y: modelData.y - baselineOffset
                text: modelData.text
                font.pixelSize: modelData.kind === "title" ? 56 : modelData.kind === "device" ? 32 : modelData.kind === "protocol" ? 30 : 24
                font.weight: modelData.kind === "title" || modelData.kind === "device" || modelData.kind === "protocol" ? Font.DemiBold : Font.Normal
                color: modelData.kind === "protocol" ? diagram.diagramAccent
                    : modelData.kind === "note" || modelData.kind === "detail" ? diagram.diagramMuted : diagram.diagramInk
            }
        }
    }
}
