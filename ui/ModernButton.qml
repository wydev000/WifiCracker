import QtQuick
import QtQuick.Controls

/**
 * ModernButton — 统一风格现代按钮
 *
 * 样式分类 (variant):
 *   - "primary" / "start" / "scan": 核心主操作（开始、扫描、转换等，主题色实心，醒目直观）
 *   - "danger" / "stop" / "cancel": 危险/终止操作（停止、取消等，错误红实心）
 *   - "warning" / "pause": 状态切换/暂停（暂停、恢复等）
 *   - "outline" / "tool": 工具栏切换辅助（全部展开/折叠、全选等，平时清晰轮廓，悬停主题色边框与文字）
 *   - "clear": 清空/删除工具（清空列表、清空进度等，平时清晰，悬停红边框+红字+微红底）
 *   - "secondary": 次要操作（浏览、打开目录、刷新、复制等，平时清晰，悬停主题色交互）
 *   - "ghost": 无边框轻量按钮（悬停微底色）
 */
Button {
    id: control
    required property var themeManager

    property string variant: "secondary"
    property int customRadius: themeManager.radiusSmall

    // 核心实心操作色：既然前景在亮暗模式下均为 #FFFFFF，背景在亮暗模式下亦保持完全一致
    readonly property color solidDangerColor: "#C62828"
    readonly property color solidDangerHover: "#D32F2F"
    readonly property color solidDangerDown: "#B71C1C"

    readonly property color solidPrimaryColor: {
        let idx = Math.max(0, Math.min(control.themeManager.themeColor, control.themeManager.colorPresets.length - 1));
        return control.themeManager.colorPresets[idx].light;
    }
    readonly property color solidPrimaryHover: Qt.lighter(solidPrimaryColor, 1.15)
    readonly property color solidPrimaryDown: Qt.darker(solidPrimaryColor, 1.20)

    implicitHeight: (variant === "primary" || variant === "start" || variant === "scan" ||
                     variant === "danger" || variant === "stop" || variant === "cancel") ? 26 : 24
    leftPadding: (variant === "outline" || variant === "tool" || variant === "clear") ? 8 : 10
    rightPadding: leftPadding
    topPadding: 0
    bottomPadding: 0

    font.pixelSize: (variant === "primary" || variant === "start" || variant === "scan" ||
                     variant === "danger" || variant === "stop")
                    ? control.themeManager.fontSize(12)
                    : control.themeManager.fontSize(11)
    font.weight: Font.DemiBold

    contentItem: Text {
        text: control.text
        font: control.font
        // 保持 1.0 不透明度，依赖明确的高对比度色值呈现禁用态，避免文字过淡看不清
        opacity: 1.0
        color: {
            if (!control.enabled) {
                // 优化禁用文本的高对比度可读性：亮色模式下使用加深灰 #666666，暗色模式下使用明灰 #A0A0A0
                return control.themeManager.isDark ? "#A0A0A0" : "#666666";
            }
            if (control.variant === "primary" || control.variant === "start" || control.variant === "scan" ||
                control.variant === "danger" || control.variant === "stop" || control.variant === "cancel") {
                return "#FFFFFF";
            }
            if (control.variant === "clear") {
                return control.hovered ? control.themeManager.error : (control.themeManager.isDark ? "#E6E1E5" : "#1C1B1F");
            }
            if (control.variant === "warning" || control.variant === "pause") {
                return control.hovered ? control.themeManager.warning : (control.themeManager.isDark ? "#E6E1E5" : "#1C1B1F");
            }
            if (control.variant === "outline" || control.variant === "tool" || control.variant === "secondary") {
                return control.hovered ? control.themeManager.accent : (control.themeManager.isDark ? "#E6E1E5" : "#1C1B1F");
            }
            return control.hovered ? control.themeManager.accent : (control.themeManager.isDark ? "#E6E1E5" : "#1C1B1F");
        }
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        implicitWidth: 44
        radius: control.customRadius

        color: {
            if (!control.enabled) {
                // 禁用状态一律不应用彩色背景，采用清晰中性灰底保持轮廓可见
                if (control.variant === "ghost")
                    return "transparent";
                return control.themeManager.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06);
            }
            if (control.variant === "primary" || control.variant === "start" || control.variant === "scan") {
                if (control.down)
                    return control.solidPrimaryDown;
                if (control.hovered)
                    return control.solidPrimaryHover;
                return control.solidPrimaryColor;
            }
            if (control.variant === "danger" || control.variant === "stop" || control.variant === "cancel") {
                if (control.down)
                    return control.solidDangerDown;
                if (control.hovered)
                    return control.solidDangerHover;
                return control.solidDangerColor;
            }
            if (control.variant === "warning" || control.variant === "pause") {
                if (control.down)
                    return control.themeManager.surfaceHover;
                if (control.hovered)
                    return control.themeManager.isDark ? Qt.rgba(control.themeManager.warning.r, control.themeManager.warning.g, control.themeManager.warning.b, 0.18)
                                                       : Qt.rgba(control.themeManager.warning.r, control.themeManager.warning.g, control.themeManager.warning.b, 0.15);
                return control.themeManager.surface;
            }
            if (control.variant === "clear") {
                if (control.down)
                    return control.themeManager.surfaceHover;
                if (control.hovered)
                    return Qt.rgba(control.themeManager.error.r, control.themeManager.error.g, control.themeManager.error.b, 0.10);
                return control.themeManager.surface;
            }
            if (control.variant === "outline" || control.variant === "tool") {
                if (control.down)
                    return control.themeManager.surfaceHover;
                if (control.hovered)
                    return Qt.rgba(control.themeManager.accent.r, control.themeManager.accent.g, control.themeManager.accent.b, control.themeManager.isDark ? 0.20 : 0.10);
                return control.themeManager.surface;
            }
            if (control.variant === "ghost") {
                if (control.down)
                    return control.themeManager.surfaceHover;
                if (control.hovered)
                    return Qt.rgba(control.themeManager.textPrimary.r, control.themeManager.textPrimary.g, control.themeManager.textPrimary.b, 0.08);
                return "transparent";
            }
            // default: "secondary"
            if (control.down)
                return control.themeManager.surfaceHover;
            if (control.hovered)
                return control.themeManager.surfaceHover;
            return control.themeManager.surface;
        }

        border.width: {
            if (control.variant === "ghost")
                return 0;
            if (!control.enabled)
                return 1;
            if (control.variant === "primary" || control.variant === "start" || control.variant === "scan" ||
                control.variant === "danger" || control.variant === "stop" || control.variant === "cancel")
                return 0;
            return 1;
        }

        border.color: {
            if (!control.enabled)
                return control.themeManager.isDark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.12);
            if (control.variant === "clear")
                return control.hovered ? control.themeManager.error : (control.themeManager.isDark ? control.themeManager.border : Qt.darker(control.themeManager.border, 1.15));
            if (control.variant === "outline" || control.variant === "tool")
                return control.hovered ? control.themeManager.accent : (control.themeManager.isDark ? control.themeManager.border : Qt.darker(control.themeManager.border, 1.15));
            if (control.variant === "warning" || control.variant === "pause")
                return control.hovered ? control.themeManager.warning : control.themeManager.border;
            return control.hovered ? control.themeManager.accent : (control.themeManager.isDark ? control.themeManager.border : Qt.darker(control.themeManager.border, 1.15));
        }
    }
}
