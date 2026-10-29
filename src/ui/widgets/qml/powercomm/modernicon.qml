// Ported from PowerCommTools: src/qml/components/ModernIcon.qml
import QtQuick
import QtQuick.Shapes
import "."

// Tabler Icons v3.34.1 (MIT); extracted path data, see 3rdparty/tablericons.
// 窗口控制与主题切换按钮的路径数据取自 PointMatchGuide 的 theme/*.svg 资源，
// 按各图标原始 viewBox 直接绘制，不依赖平台图标字体。
Item {
    id: root
    required property string name
    property color iconColor: Theme.accent
    property int iconSize: 20
    implicitWidth: iconSize
    implicitHeight: iconSize
    readonly property var paths: ({
            "more": "M12 5m-1 0a1 1 0 1 0 2 0a1 1 0 1 0 -2 0 M12 12m-1 0a1 1 0 1 0 2 0a1 1 0 1 0 -2 0 M12 19m-1 0a1 1 0 1 0 2 0a1 1 0 1 0 -2 0",
            "settings": "M14 6m-2 0a2 2 0 1 0 4 0a2 2 0 1 0 -4 0 M4 6l8 0 M16 6l4 0 M8 12m-2 0a2 2 0 1 0 4 0a2 2 0 1 0 -4 0 M4 12l2 0 M10 12l10 0 M17 18m-2 0a2 2 0 1 0 4 0a2 2 0 1 0 -4 0 M4 18l11 0 M19 18l1 0",
            "report": "M3 13a1 1 0 0 1 1 -1h4a1 1 0 0 1 1 1v6a1 1 0 0 1 -1 1h-4a1 1 0 0 1 -1 -1z M15 9a1 1 0 0 1 1 -1h4a1 1 0 0 1 1 1v10a1 1 0 0 1 -1 1h-4a1 1 0 0 1 -1 -1z M9 5a1 1 0 0 1 1 -1h4a1 1 0 0 1 1 1v14a1 1 0 0 1 -1 1h-4a1 1 0 0 1 -1 -1z M4 20h14",
            "document": "M14 3v4a1 1 0 0 0 1 1h4 M17 21h-10a2 2 0 0 1 -2 -2v-14a2 2 0 0 1 2 -2h7l5 5v11a2 2 0 0 1 -2 2z M9 9l1 0 M9 13l6 0 M9 17l6 0",
            "cube": "M12 4l-8 4l8 4l8 -4l-8 -4 M4 12l8 4l8 -4 M4 16l8 4l8 -4",
            "layers": "M12 4l-8 4l8 4l8 -4l-8 -4 M4 12l8 4l8 -4 M4 16l8 4l8 -4",
            "play": "M7 4v16l13 -8z",
            "stop": "M5 5m0 2a2 2 0 0 1 2 -2h10a2 2 0 0 1 2 2v10a2 2 0 0 1 -2 2h-10a2 2 0 0 1 -2 -2z",
            "trash": "M4 7l16 0 M10 11l0 6 M14 11l0 6 M5 7l1 12a2 2 0 0 0 2 2h8a2 2 0 0 0 2 -2l1 -12 M9 7v-3a1 1 0 0 1 1 -1h4a1 1 0 0 1 1 1v3",
            "check": "M5 12l5 5l10 -10",
            "alert": "M12 9l0 4 M12 17l0 .01 M12 3a9 9 0 1 1 0 18a9 9 0 0 1 0 -18",
            "chevron": "M9 6l6 6l-6 6",
            // 面板展开/收起：上下箭头表示面板向上占满或向下还原。
            "chevron-up": "M6 15l6 -6l6 6",
            "chevron-down": "M6 9l6 6l6 -6",
            "computer": "M3 5a1 1 0 0 1 1 -1h16a1 1 0 0 1 1 1v10a1 1 0 0 1 -1 1h-16a1 1 0 0 1 -1 -1v-10z M7 20h10 M9 16v4 M15 16v4",
            "link": "M7 12l5 5l-1.5 1.5a3.536 3.536 0 1 1 -5 -5l1.5 -1.5z M17 12l-5 -5l1.5 -1.5a3.536 3.536 0 1 1 5 5l-1.5 1.5z M3 21l2.5 -2.5 M18.5 5.5l2.5 -2.5 M10 11l-2 2 M13 14l-2 2",
            "network": "M3 12h4l3 8l4 -16l3 8h4",
            "terminal": "M3 12h4l3 8l4 -16l3 8h4",
            "pulse": "M3 12h4l3 8l4 -16l3 8h4",
            "copy": "M7 7m0 2.667a2.667 2.667 0 0 1 2.667 -2.667h8.666a2.667 2.667 0 0 1 2.667 2.667v8.666a2.667 2.667 0 0 1 -2.667 2.667h-8.666a2.667 2.667 0 0 1 -2.667 -2.667z M4.012 16.737a2.005 2.005 0 0 1 -1.012 -1.737v-10c0 -1.1 .9 -2 2 -2h10c.75 0 1.158 .385 1.5 1",
            "save": "M6 4h10l4 4v10a2 2 0 0 1 -2 2h-12a2 2 0 0 1 -2 -2v-12a2 2 0 0 1 2 -2 M12 14m-2 0a2 2 0 1 0 4 0a2 2 0 1 0 -4 0 M14 4l0 4l-6 0l0 -4",
            "download": "M4 17v2a2 2 0 0 0 2 2h12a2 2 0 0 0 2 -2v-2 M7 11l5 5l5 -5 M12 4l0 12",
            "folder": "M5 4h4l2 3h8a2 2 0 0 1 2 2v8a3 3 0 0 1 -3 3h-12a3 3 0 0 1 -3 -3v-10a3 3 0 0 1 2 -3",
            // 选择/更换文件：文件夹+ 表示"还没有文件可换"，双箭头表示"换掉当前文件"。
            "folder-plus": "M12 19h-7a2 2 0 0 1 -2 -2v-10a2 2 0 0 1 2 -2h4l3 3h7a2 2 0 0 1 2 2v3 M16 19h6 M19 16v6",
            "swap": "M7 10h14l-4 -4 M17 14h-14l4 4",
            "search": "M10 10m-7 0a7 7 0 1 0 14 0a7 7 0 1 0 -14 0 M21 21l-6 -6",
            "eye": "M10 12a2 2 0 1 0 4 0a2 2 0 0 0 -4 0 M21 12c-2.4 4 -5.4 6 -9 6c-3.6 0 -6.6 -2 -9 -6c2.4 -4 5.4 -6 9 -6c3.6 0 6.6 2 9 6",
            "eye-off": "M10.585 10.587a2 2 0 0 0 2.829 2.828 M16.681 16.673a8.717 8.717 0 0 1 -4.681 1.327c-3.6 0 -6.6 -2 -9 -6c1.272 -2.12 2.712 -3.678 4.32 -4.674m2.86 -1.146a9.055 9.055 0 0 1 1.82 -.18c3.6 0 6.6 2 9 6c-.666 1.11 -1.379 2.067 -2.138 2.87 M3 3l18 18",
            "refresh": "M20 11a8.1 8.1 0 0 0 -15.5 -2m-.5 -4v4h4 M4 13a8.1 8.1 0 0 0 15.5 2m.5 4v-4h-4",
            "database": "M4 6c0 -1.657 3.582 -3 8 -3s8 1.343 8 3s-3.582 3 -8 3s-8 -1.343 -8 -3 M4 6v6c0 1.657 3.582 3 8 3s8 -1.343 8 -3v-6 M4 12v6c0 1.657 3.582 3 8 3s8 -1.343 8 -3v-6",
            "plus": "M12 5l0 14 M5 12l14 0",
            "palette": "M10 3a7 7 0 1 0 0 14h1a1.8 1.8 0 0 0 1.3-3l-.4-.5a1 1 0 0 1 .7-1.6h2.2A2.3 2.3 0 0 0 17 9.5C17 5.9 14 3 10 3Z M23 8l3 3l3 -3",
            "sun": "M12 12m-4 0a4 4 0 1 0 8 0a4 4 0 1 0 -8 0 M12 2v2m0 16v2M2 12h2m16 0h2M4.9 4.9l1.4 1.4m11.4 11.4 1.4 1.4M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4",
            "moon": "M20.5 14.7A8.5 8.5 0 0 1 9.3 3.5a8.5 8.5 0 1 0 11.2 11.2Z",
            "palettemenu": "M12 2.5a9.5 9.5 0 1 0 0 19h1.5a2 2 0 0 0 1.4-3.4l-.6-.6a1.5 1.5 0 0 1 1.1-2.5H18a3.5 3.5 0 0 0 3.5-3.5c0-5-4.2-9-9.5-9Z",
            "minimize": "M5 12.5h14",
            "maximize": "M6.8 6H17.2A0.8 0.8 0 0 1 18 6.8V17.2A0.8 0.8 0 0 1 17.2 18H6.8A0.8 0.8 0 0 1 6 17.2V6.8A0.8 0.8 0 0 1 6.8 6z",
            "restore": "M8 8V6h10v10h-2 M6 8h10v10H6z",
            "close": "M7 7l10 10 M17 7L7 17"
        })
    readonly property var strokeWidths: ({
            // 主题与窗口控制图标沿用 PointMatchGuide SVG 中声明的线宽。
            "palette": 1.5,
            "palettemenu": 1.7,
            "sun": 1.7,
            "moon": 1.7,
            // 小尺寸内嵌图标：字段内 12px 渲染，线宽再细一档才不会显得粗重。
            "swap": 1.5,
            "folder-plus": 1.5,
            "minimize": 1.6,
            "maximize": 1.5,
            "restore": 1.5,
            "close": 1.6
        })
    // 非 24×24 画布的图标在此声明原始 viewBox，否则会按方形拉伸。
    readonly property var viewBoxes: ({
            "palette": [30, 20]
        })
    // 含填充色块的图标（调色板的颜料点）单独声明，避免以描边方式画实心点。
    readonly property var filledPaths: ({
            "palette": "M6.3 8m-1 0a1 1 0 1 0 2 0a1 1 0 1 0 -2 0 M9.5 6.5m-1 0a1 1 0 1 0 2 0a1 1 0 1 0 -2 0 M13 8m-1 0a1 1 0 1 0 2 0a1 1 0 1 0 -2 0",
            "palettemenu": "M7 10m-1.2 0a1.2 1.2 0 1 0 2.4 0a1.2 1.2 0 1 0 -2.4 0 M9.5 6.8m-1.2 0a1.2 1.2 0 1 0 2.4 0a1.2 1.2 0 1 0 -2.4 0 M14 6.8m-1.2 0a1.2 1.2 0 1 0 2.4 0a1.2 1.2 0 1 0 -2.4 0 M17 10m-1.2 0a1.2 1.2 0 1 0 2.4 0a1.2 1.2 0 1 0 -2.4 0"
        })
    readonly property real artboardWidth: (viewBoxes[root.name] || [24, 24])[0]
    readonly property real artboardHeight: (viewBoxes[root.name] || [24, 24])[1]
    readonly property real artboardScale:
        Math.min(root.width / artboardWidth, root.height / artboardHeight)
    // SVG 声明的线宽是 1:1 显示时的线宽。图标被缩小显示时按比例补偿（上限 1.35），
    // 否则 1.7 单位的细描边会被抗锯齿摊薄成一层灰边，看起来发虚、细节糊在一起。
    readonly property real scaledStrokeWidth: {
        const declared = root.strokeWidths[root.name]
        if (declared === undefined)
            return 1.8
        return declared * Math.min(1 / Math.max(root.artboardScale, 0.05), 1.35)
    }
    Text {
        anchors.centerIn: parent
        visible: !root.paths[root.name]
        text: "•"
        font.pixelSize: root.iconSize
        color: root.iconColor
    }
    Item {
        width: root.artboardWidth
        height: root.artboardHeight
        anchors.centerIn: parent
        scale: root.artboardScale
        visible: !!root.paths[root.name]
        Shape {
            // 显式要求曲线渲染器：它按设备像素重建几何，
            // 不会像几何渲染器那样因固定细分精度在小尺寸下把细描边和短曲线画毛。
            preferredRendererType: Shape.CurveRenderer
            antialiasing: true
            anchors.fill: parent
            ShapePath {
                strokeColor: root.iconColor
                strokeWidth: root.scaledStrokeWidth
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                PathSvg {
                    path: root.paths[root.name] || ""
                }
            }
            ShapePath {
                strokeColor: "transparent"
                fillColor: root.iconColor
                PathSvg {
                    path: root.filledPaths[root.name] || ""
                }
            }
        }
    }
}
