import QtQuick

/**
 * ThemeManager — 全局主题管理器
 *
 * themeMode:
 *   0 = 跟随系统 (Qt.styleHints.colorScheme)
 *   1 = 亮色
 *   2 = 暗色
 *
 * 使用方法：在 Main.qml 中实例化，通过 isDark 绑定主题。
 * 注意：Fusion 样式没有附加属性（Fusion.theme 等是 Material 专属），
 *       主题切换通过 palette + 语义色实现。
 */
QtObject {
    id: manager

    property int themeMode: 0

    // ---- 有效主题 ----
    readonly property bool isDark: {
        if (themeMode === 1) return false
        if (themeMode === 2) return true
        return Qt.styleHints.colorScheme === Qt.Dark
    }

    // ---- 品牌色 (Material 3) ----
    readonly property color accent:  "#6750A4"
    readonly property color primary: "#6750A4"

    // ---- 语义色 ----
    readonly property color success: isDark ? "#81C995" : "#2E7D32"
    readonly property color warning: isDark ? "#FDD663" : "#F9A825"
    readonly property color error:   isDark ? "#F28B82" : "#C62828"
    readonly property color info:    isDark ? "#8AB4F8" : "#1565C0"

    // ---- 文本 ----
    readonly property color textPrimary:   isDark ? "#E6E1E5" : "#1C1B1F"
    readonly property color textSecondary: isDark ? "#9E9E9E" : "#757575"
    readonly property color textDisabled:  isDark ? "#6E6E6E" : "#9E9E9E"

    // ---- 表面 ----
    readonly property color surface:      isDark ? "#1C1B1F" : "#FEF7FF"
    readonly property color surfaceAlt:   isDark ? "#2B2930" : "#F3EDF7"
    readonly property color surfaceHover: isDark ? "#3A3840" : "#E8DEF8"

    // ---- 边框（仅极细分隔线/把手使用，控件本体一律无描边）----
    readonly property color border: isDark ? "#49454F" : "#CAC4D0"

    // ---- 窗口轮廓线（无边框窗口外圈 1px 描边，Main.qml 的 windowFrame 覆盖层使用）----
    // 不复用 border：border 在浅色下太浅（#CAC4D0），贴着窗口轮廓像一圈"白边"。
    // 这里用半透明深色（亮色主题）/浅色（暗色主题），在两种底色上都可见。
    readonly property color windowFrame: isDark ? Qt.rgba(1, 1, 1, 0.20)
                                                : Qt.rgba(28, 27, 31, 0.30)

    // ---- 窗口阴影（windowSurface 的 MultiEffect 用，叠在 DWM 系统阴影之上）----
    // 系统阴影浓度不可调、无边框下太淡，这里自绘一层加深。颜色纯黑走不透明度，
    // 亮/暗主题分开给：暗色底上阴影要更透，否则四周一圈黑。
    readonly property color windowShadowColor: "#000000"
    readonly property real windowShadowOpacity: isDark ? 0.35 : 0.45
    readonly property real windowShadowBlur: 0.8

    // ---- 输入控件填充（无边框，用半透明填充 + 深浅区分状态）----
    readonly property color fieldFill:   isDark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(0, 0, 0, 0.05)
    readonly property color fieldHover:  isDark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.09)

    // ---- 进度条轨道 ----
    readonly property color track: isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.07)

    // ---- 列表行 ----
    readonly property color rowEven:     isDark ? "#242228" : "#F7F2FA"
    readonly property color rowOdd:      "transparent"
    readonly property color rowSelected: isDark ? "#4A4458" : "#E8DEF8"

    // ---- 字体 ----
    readonly property string monoFont: "Consolas"

    // ---- 圆角 ----
    readonly property int radiusSmall:  4
    readonly property int radiusMedium: 8
    readonly property int radiusLarge: 12
}
