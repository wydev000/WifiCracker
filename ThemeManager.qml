import QtQuick

/**
 * ThemeManager — 全局主题管理器
 *
 * 主题模式 (themeMode):
 *   0 = 跟随系统 (Qt.styleHints.colorScheme)
 *   1 = 亮色
 *   2 = 暗色
 *
 * 主题颜色 (themeColor):
 *   0 = 经典紫 (Classic Iris)
 *   1 = 极光蓝 (Ocean Blue)
 *   2 = 翡翠绿 (Emerald Green)
 *   3 = 活力橙 (Sunset Orange)
 *   4 = 胭脂红 (Rose Red)
 *   5 = 极客青 (Teal Cyan)
 *   6 = 琥珀金 (Amber Gold)
 *
 * 字体增量 (fontSizeDelta):
 *   -2 ~ +3 (0 为标准默认)
 *
 * 整体缩放 (uiScale):
 *   0.75 ~ 2.0 (1.0 为 100%)
 */
QtObject {
    id: manager

    property int themeMode: 0
    property int themeColor: 0
    property int fontSizeDelta: 0
    property real uiScale: 1.0
    property bool useAccentBorder: true

    // ---- 主题色预设清单（极光蓝为默认主题色）----
    readonly property var colorPresets: [
        {
            name: qsTr("极光蓝"),
            preview: "#00639B",
            light: "#00639B", dark: "#005A9E",
            lightHover: "#D3E3FD", darkHover: "#28354A",
            lightSelect: "#D3E3FD", darkSelect: "#33435C"
        },
        {
            name: qsTr("经典紫"),
            preview: "#6750A4",
            light: "#6750A4", dark: "#5B4397",
            lightHover: "#E8DEF8", darkHover: "#3A3840",
            lightSelect: "#E8DEF8", darkSelect: "#4A4458"
        },
        {
            name: qsTr("翡翠绿"),
            preview: "#006C4C",
            light: "#006C4C", dark: "#00583E",
            lightHover: "#D1E7DD", darkHover: "#233E32",
            lightSelect: "#D1E7DD", darkSelect: "#2E5242"
        },
        {
            name: qsTr("活力橙"),
            preview: "#B85000",
            light: "#B85000", dark: "#943900",
            lightHover: "#FFE5DB", darkHover: "#472E27",
            lightSelect: "#FFE5DB", darkSelect: "#5C3A31"
        },
        {
            name: qsTr("胭脂红"),
            preview: "#B81D5B",
            light: "#B81D5B", dark: "#961448",
            lightHover: "#FFD8E4", darkHover: "#442934",
            lightSelect: "#FFD8E4", darkSelect: "#593644"
        },
        {
            name: qsTr("极客青"),
            preview: "#006874",
            light: "#006874", dark: "#00525C",
            lightHover: "#E0F7FA", darkHover: "#23393E",
            lightSelect: "#E0F7FA", darkSelect: "#2E4950"
        },
        {
            name: qsTr("琥珀金"),
            preview: "#855300",
            light: "#855300", dark: "#704400",
            lightHover: "#FFF3E0", darkHover: "#423425",
            lightSelect: "#FFF3E0", darkSelect: "#574431"
        }
    ]

    readonly property var currentColorPreset: colorPresets[Math.max(0, Math.min(themeColor, colorPresets.length - 1))]

    // ---- 有效主题 ----
    readonly property bool isDark: {
        if (themeMode === 1) return false
        if (themeMode === 2) return true
        return Qt.styleHints.colorScheme === Qt.Dark
    }

    // ---- 品牌强调色 (Material 3 自适应当前主题色) ----
    readonly property color accent:  isDark ? colorPresets[Math.max(0, Math.min(themeColor, colorPresets.length - 1))].dark : colorPresets[Math.max(0, Math.min(themeColor, colorPresets.length - 1))].light
    readonly property color primary: accent

    // ---- 语义色 ----
    readonly property color success: isDark ? "#81C995" : "#2E7D32"
    readonly property color warning: isDark ? "#FDD663" : "#B26A00"
    readonly property color error:   isDark ? "#F28B82" : "#C62828"
    readonly property color info:    isDark ? "#8AB4F8" : "#1565C0"

    // ---- 文本 ----
    readonly property color textPrimary:   isDark ? "#E6E1E5" : "#1C1B1F"
    readonly property color textSecondary: isDark ? "#9E9E9E" : "#757575"
    readonly property color textDisabled:  isDark ? "#6E6E6E" : "#9E9E9E"

    // ---- 表面 ----
    readonly property color surface:      isDark ? "#121114" : "#FEF7FF"
    readonly property color surfaceAlt:   isDark ? "#1E1D22" : "#F3EDF7"
    readonly property color surfaceHover: isDark ? colorPresets[Math.max(0, Math.min(themeColor, colorPresets.length - 1))].darkHover : colorPresets[Math.max(0, Math.min(themeColor, colorPresets.length - 1))].lightHover

    // ---- 边框（仅极细分隔线/把手使用，控件本体一律无描边）----
    readonly property color border: isDark ? "#36343C" : "#CAC4D0"

    // ---- 默认窗口轮廓线（非主题色时的中性轮廓）----
    readonly property color defaultWindowFrame: isDark ? Qt.rgba(1, 1, 1, 0.05)
                                                       : Qt.rgba(28, 27, 31, 0.30)

    // ---- 窗口轮廓线（无边框窗口外圈描边：由 useAccentBorder 控制）----
    readonly property color windowFrame: useAccentBorder ? accent : defaultWindowFrame

    // ---- 窗口阴影（windowSurface 的 MultiEffect 用，叠在 DWM 系统阴影之上）----
    readonly property color windowShadowColor: "#000000"
    readonly property real windowShadowOpacity: isDark ? 0.35 : 0.45
    readonly property real windowShadowBlur: 0.8

    // ---- 输入控件填充（无边框，用半透明填充 + 深浅区分状态）----
    readonly property color fieldFill:   isDark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(0, 0, 0, 0.05)
    readonly property color fieldHover:  isDark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.09)

    // ---- 进度条轨道 ----
    readonly property color track: isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.07)

    // ---- 列表行 ----
    readonly property color rowEven:     isDark ? "#1A191E" : "#F7F2FA"
    readonly property color rowOdd:      "transparent"
    readonly property color rowSelected: isDark ? currentColorPreset.darkSelect : currentColorPreset.lightSelect

    // ---- 字体与字号调整 ----
    readonly property string monoFont: "Consolas"

    function fontSize(base) {
        return Math.max(8, Math.round(base + fontSizeDelta))
    }

    readonly property int fontTiny:        fontSize(10)
    readonly property int fontCaption:     fontSize(11)
    readonly property int fontBody:        fontSize(12)
    readonly property int fontSubhead:     fontSize(13)
    readonly property int fontTitle:       fontSize(14)
    readonly property int fontHeader:      fontSize(16)
    readonly property int fontLargeHeader: fontSize(18)

    // 字体尺寸选项列表（范围扩大为 -3px ~ +6px）
    readonly property var fontSizeOptions: [
        { delta: -3, name: "-3px" },
        { delta: -2, name: "-2px" },
        { delta: -1, name: "-1px" },
        { delta:  0, name: "标准 (0px)" },
        { delta:  1, name: "+1px" },
        { delta:  2, name: "+2px" },
        { delta:  3, name: "+3px" },
        { delta:  4, name: "+4px" },
        { delta:  5, name: "+5px" },
        { delta:  6, name: "+6px" }
    ]

    // ---- 整体缩放控制（步长细化为 5%，范围 75% ~ 200%）----
    readonly property var uiScaleOptions: [
        { scale: 0.75, name: "75%" },
        { scale: 0.80, name: "80%" },
        { scale: 0.85, name: "85%" },
        { scale: 0.90, name: "90%" },
        { scale: 0.95, name: "95%" },
        { scale: 1.00, name: "100%" },
        { scale: 1.05, name: "105%" },
        { scale: 1.10, name: "110%" },
        { scale: 1.15, name: "115%" },
        { scale: 1.20, name: "120%" },
        { scale: 1.25, name: "125%" },
        { scale: 1.30, name: "130%" },
        { scale: 1.35, name: "135%" },
        { scale: 1.40, name: "140%" },
        { scale: 1.45, name: "145%" },
        { scale: 1.50, name: "150%" },
        { scale: 1.55, name: "155%" },
        { scale: 1.60, name: "160%" },
        { scale: 1.65, name: "165%" },
        { scale: 1.70, name: "170%" },
        { scale: 1.75, name: "175%" },
        { scale: 1.80, name: "180%" },
        { scale: 1.85, name: "185%" },
        { scale: 1.90, name: "190%" },
        { scale: 1.95, name: "195%" },
        { scale: 2.00, name: "200%" }
    ]

    function zoomIn() {
        var s = Math.min(2.00, Math.round((uiScale + 0.05) * 100) / 100);
        uiScale = s;
    }

    function zoomOut() {
        var s = Math.max(0.75, Math.round((uiScale - 0.05) * 100) / 100);
        uiScale = s;
    }

    function resetZoom() {
        uiScale = 1.0;
    }

    // ---- 圆角 ----
    readonly property int radiusSmall:  4
    readonly property int radiusMedium: 8
    readonly property int radiusLarge: 12
}
