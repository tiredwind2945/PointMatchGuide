pragma Singleton
import QtQuick

// 移植控件保留语义状态色；基础色由宿主窗口注入，随主程序主题实时更新。
QtObject {
    property string mode: "light"
    property QtObject hostColors: null

    readonly property var palettes: ({
        "standard": {
            // 电光钴蓝：明亮、饱和的钴蓝层级，突出深色界面的未来科技感。
            "windowBackground": "#172f5d",
            "navigationBackground": "#1c3d73",
            "surface": "#244c86",
            "surfaceMuted": "#203f70",
            "surfaceBlue": "#2d5fa0",
            "border": "#4778b6",
            "divider": "#345f9a",
            "primaryText": "#f0f5ff",
            "secondaryText": "#bacbed",
            "mutedText": "#8fadd7",
            "titleText": "#ffffff",
            "headingText": "#f4f7ff",
            "bodyText": "#d5e1f5",
            "neutralText": "#bacbed",
            "neutralMuted": "#9fb3d2",
            "accent": "#61a5ff",
            "accentDark": "#92c4ff",
            "accentSoft": "#2d5fa0",
            "accentHover": "#7bb5ff",
            "success": "#35d69b",
            "successSoft": "#1c5c4c",
            "successBorder": "#31806a",
            "successText": "#6be4b9",
            "warning": "#ffbd4a",
            "warningSoft": "#644817",
            "warningBorder": "#99702c",
            "warningText": "#ffd073",
            "danger": "#ff7187",
            "dangerSoft": "#682f48",
            "dangerBorder": "#a04a61",
            "purple": "#a48aff",
            "purpleSoft": "#4b3f86",
            "orange": "#ff9a50",
            "orangeSoft": "#694323",
            "pink": "#ff7ca7",
            "pinkSoft": "#693249",
            "controlBorder": "#5b83bd",
            "controlBorderHover": "#7fa8e2",
            "scrollbarIdle": "#4f6f9f",
            "scrollbarHover": "#7fa8e2",
            "chipBorder": "#598bd0",
            "interactivePressed": "#365f99",
            "tableZebra": "#203f75",
            "windowBorder": "#355f98",
            "logBackground": "#112449",
            "logText": "#e2edff"
        },
        "light": {
            "windowBackground": "#f3f8ff",
            "navigationBackground": "#fbfdff",
            "surface": "#ffffff",
            "surfaceMuted": "#f7faff",
            "surfaceBlue": "#edf6ff",
            "border": "#dce8f7",
            "divider": "#e8f0fa",
            "primaryText": "#0b2d67",
            "secondaryText": "#5a739d",
            "mutedText": "#8ea3c4",
            "titleText": "#0845a2",
            "headingText": "#243247",
            "bodyText": "#3e4b5e",
            "neutralText": "#596579",
            "neutralMuted": "#697589",
            "accent": "#1677ff",
            "accentDark": "#0e56c8",
            "accentSoft": "#e8f3ff",
            "accentHover": "#2c86ff",
            "success": "#12b981",
            "successSoft": "#e8fbf4",
            "successBorder": "#c9f3e4",
            "successText": "#08785a",
            "warning": "#f59e0b",
            "warningSoft": "#fff7e8",
            "warningBorder": "#ffd9b8",
            "warningText": "#9a5a00",
            "danger": "#f43f5e",
            "dangerSoft": "#fff0f3",
            "dangerBorder": "#ffc7d1",
            "purple": "#7657f6",
            "purpleSoft": "#f0ebff",
            "orange": "#ff7a1a",
            "orangeSoft": "#fff1e7",
            "pink": "#ec3e73",
            "pinkSoft": "#ffe9f0",
            "controlBorder": "#bdcbdc",
            "controlBorderHover": "#8faed4",
            "scrollbarIdle": "#b4c4d9",
            "scrollbarHover": "#7f9cc2",
            "chipBorder": "#c9e2ff",
            "interactivePressed": "#dcecff",
            "tableZebra": "#fbfdff",
            "windowBorder": "#c9dcf3",
            "logBackground": "#19232e",
            "logText": "#e4edf7"
        },
        "dark": {
            "windowBackground": "#10161f",
            "navigationBackground": "#151d29",
            "surface": "#1b2433",
            "surfaceMuted": "#212c3d",
            "surfaceBlue": "#243449",
            "border": "#2c3a4f",
            "divider": "#27354a",
            "primaryText": "#dbe7f8",
            "secondaryText": "#8ea3c4",
            "mutedText": "#64758f",
            "titleText": "#a8c6f0",
            "headingText": "#e6eefb",
            "bodyText": "#c3cfe6",
            "neutralText": "#8ea3c4",
            "neutralMuted": "#74849e",
            "accent": "#1677ff",
            "accentDark": "#4d94ff",
            "accentSoft": "#1c2f4d",
            "accentHover": "#3d8bff",
            "success": "#12b981",
            "successSoft": "#12332a",
            "successBorder": "#1c4a3b",
            "successText": "#2fc9a5",
            "warning": "#f5a623",
            "warningSoft": "#3a2d12",
            "warningBorder": "#665420",
            "warningText": "#f5b54a",
            "danger": "#f4516a",
            "dangerSoft": "#3d1b23",
            "dangerBorder": "#5c2a35",
            "purple": "#8b74ff",
            "purpleSoft": "#2a2350",
            "orange": "#ff8a3d",
            "orangeSoft": "#3d2413",
            "pink": "#f0618c",
            "pinkSoft": "#3b1b26",
            "controlBorder": "#3d4e66",
            "controlBorderHover": "#56719c",
            "scrollbarIdle": "#3a4a63",
            "scrollbarHover": "#56719c",
            "chipBorder": "#2c4a73",
            "interactivePressed": "#2b3d55",
            "tableZebra": "#20293a",
            "windowBorder": "#2b3a4f",
            "logBackground": "#10161f",
            "logText": "#d8e2f2"
        }
    })

    readonly property var palette: {
        const base = palettes[mode] || palettes.light
        if (!hostColors) return base
        const mutedSurface = hostColors.themeColor("#123d7a", "#f8fafc", "#181f27")
        const hoverSurface = hostColors.themeColor("#164b8b", "#edf4ff", "#1c2b3f")
        return Object.assign({}, base, {
            windowBackground: hostColors.surface,
            navigationBackground: hostColors.surface,
            surface: hostColors.surface,
            surfaceMuted: mutedSurface,
            surfaceBlue: hoverSurface,
            border: hostColors.edge,
            divider: hostColors.edge,
            primaryText: hostColors.ink,
            secondaryText: hostColors.muted,
            mutedText: hostColors.muted,
            titleText: hostColors.ink,
            headingText: hostColors.ink,
            bodyText: hostColors.ink,
            neutralText: hostColors.muted,
            neutralMuted: hostColors.muted,
            accent: hostColors.accent,
            accentDark: hostColors.accent,
            accentSoft: hoverSurface,
            accentHover: hostColors.accent,
            controlBorder: hostColors.edge,
            controlBorderHover: hostColors.accent,
            scrollbarIdle: hostColors.edge,
            scrollbarHover: hostColors.muted,
            chipBorder: hostColors.edge,
            interactivePressed: hoverSurface,
            tableZebra: mutedSurface,
            windowBorder: hostColors.edge
        })
    }

    // 深底色模式：标准（科技蓝）与深色均为深色底，窗口外壳据此决定
    // DWM 深色边框、阴影与 Mica 材质，避免深底窗口出现浅色描边。
    readonly property var darkPaletteModes: ["standard", "dark"]
    readonly property bool darkPalette: darkPaletteModes.indexOf(mode) >= 0

    readonly property color windowBackground: palette.windowBackground
    readonly property color navigationBackground: palette.navigationBackground
    readonly property color surface: palette.surface
    readonly property color surfaceMuted: palette.surfaceMuted
    readonly property color surfaceBlue: palette.surfaceBlue
    readonly property color border: palette.border
    readonly property color divider: palette.divider
    readonly property color primaryText: palette.primaryText
    readonly property color secondaryText: palette.secondaryText
    readonly property color mutedText: palette.mutedText
    readonly property color titleText: palette.titleText
    readonly property color headingText: palette.headingText
    readonly property color bodyText: palette.bodyText
    readonly property color neutralText: palette.neutralText
    readonly property color neutralMuted: palette.neutralMuted
    readonly property color accent: palette.accent
    readonly property color accentDark: palette.accentDark
    readonly property color accentSoft: palette.accentSoft
    readonly property color accentHover: palette.accentHover
    readonly property color success: palette.success
    readonly property color successSoft: palette.successSoft
    readonly property color successBorder: palette.successBorder
    readonly property color successText: palette.successText
    readonly property color warning: palette.warning
    readonly property color warningSoft: palette.warningSoft
    readonly property color warningBorder: palette.warningBorder
    readonly property color warningText: palette.warningText
    readonly property color danger: palette.danger
    readonly property color dangerSoft: palette.dangerSoft
    readonly property color dangerBorder: palette.dangerBorder
    readonly property color purple: palette.purple
    readonly property color purpleSoft: palette.purpleSoft
    readonly property color orange: palette.orange
    readonly property color orangeSoft: palette.orangeSoft
    readonly property color pink: palette.pink
    readonly property color pinkSoft: palette.pinkSoft
    readonly property color controlBorder: palette.controlBorder
    readonly property color controlBorderHover: palette.controlBorderHover
    readonly property color scrollbarIdle: palette.scrollbarIdle
    readonly property color scrollbarHover: palette.scrollbarHover
    readonly property color chipBorder: palette.chipBorder
    readonly property color interactivePressed: palette.interactivePressed
    readonly property color tableZebra: palette.tableZebra
    readonly property color windowBorder: palette.windowBorder
    readonly property color logBackground: palette.logBackground
    readonly property color logText: palette.logText

    readonly property int radiusSmall: 6
    readonly property int radius: 10
    readonly property int radiusLarge: 14
    readonly property int fontSmall: 11
    readonly property int fontBody: 13
    readonly property int fontSection: 14
    readonly property int fontHeading: 19
    readonly property int iconSmall: 14
    readonly property int iconControl: 16
    readonly property int iconPage: 24
    readonly property int controlHeight: 34
    readonly property int buttonHeight: 36
    readonly property int tableHeaderHeight: 34
    readonly property int tableRowHeight: 36
}
