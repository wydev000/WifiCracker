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
    font.weight: (variant === "primary" || variant === "start" || variant === "scan" ||
                  variant === "danger" || variant === "stop")
                 ? Font.Bold
                 : Font.Medium

    contentItem: Text {
        text: control.text
        font: control.font
        opacity: control.enabled ? 1.0 : 0.40
        color: {
            if (!control.enabled)
                return control.themeManager.textDisabled;
            if (control.variant === "primary" || control.variant === "start" || control.variant === "scan" ||
                control.variant === "danger" || control.variant === "stop" || control.variant === "cancel") {
                return "#FFFFFF";
            }
            if (control.variant === "clear") {
                return control.hovered ? control.themeManager.error : control.themeManager.textPrimary;
            }
            if (control.variant === "warning" || control.variant === "pause") {
                return control.hovered ? control.themeManager.warning : control.themeManager.textPrimary;
            }
            if (control.variant === "outline" || control.variant === "tool" || control.variant === "secondary") {
                return control.hovered ? control.themeManager.accent : control.themeManager.textPrimary;
            }
            return control.hovered ? control.themeManager.accent : control.themeManager.textPrimary;
        }
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        implicitWidth: 40
        radius: control.customRadius
        opacity: control.enabled ? 1.0 : 0.55

        color: {
            if (control.variant === "primary" || control.variant === "start" || control.variant === "scan") {
                if (control.down)
                    return control.themeManager.isDark ? Qt.darker(control.themeManager.accent, 1.25)
                                                       : Qt.lighter(control.themeManager.accent, 1.15);
                if (control.hovered)
                    return control.themeManager.isDark ? Qt.lighter(control.themeManager.accent, 1.18)
                                                       : Qt.darker(control.themeManager.accent, 1.08);
                return control.themeManager.accent;
            }
            if (control.variant === "danger" || control.variant === "stop" || control.variant === "cancel") {
                if (control.down)
                    return Qt.darker(control.themeManager.error, 1.25);
                if (control.hovered)
                    return Qt.lighter(control.themeManager.error, 1.18);
                return control.themeManager.error;
            }
            if (control.variant === "warning" || control.variant === "pause") {
                if (control.down)
                    return control.themeManager.surfaceHover;
                if (control.hovered)
                    return control.themeManager.isDark ? Qt.rgba(control.themeManager.warning.r, control.themeManager.warning.g, control.themeManager.warning.b, 0.15)
                                                       : Qt.rgba(control.themeManager.warning.r, control.themeManager.warning.g, control.themeManager.warning.b, 0.12);
                return control.themeManager.surface;
            }
            if (control.variant === "clear") {
                if (control.down)
                    return control.themeManager.surfaceHover;
                if (control.hovered)
                    return Qt.rgba(control.themeManager.error.r, control.themeManager.error.g, control.themeManager.error.b, 0.08);
                return control.themeManager.surface;
            }
            if (control.variant === "outline" || control.variant === "tool") {
                if (control.down)
                    return control.themeManager.surfaceHover;
                if (control.hovered)
                    return Qt.rgba(control.themeManager.accent.r, control.themeManager.accent.g, control.themeManager.accent.b, control.themeManager.isDark ? 0.15 : 0.08);
                return control.themeManager.surface;
            }
            if (control.variant === "ghost") {
                if (control.down)
                    return control.themeManager.surfaceHover;
                if (control.hovered)
                    return Qt.rgba(control.themeManager.textPrimary.r, control.themeManager.textPrimary.g, control.themeManager.textPrimary.b, 0.06);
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
            if (control.variant === "primary" || control.variant === "start" || control.variant === "scan" ||
                control.variant === "danger" || control.variant === "stop" || control.variant === "cancel" ||
                control.variant === "ghost")
                return 0;
            return 1;
        }

        border.color: {
            if (control.variant === "clear")
                return control.hovered ? control.themeManager.error : (control.themeManager.isDark ? control.themeManager.border : Qt.darker(control.themeManager.border, 1.05));
            if (control.variant === "outline" || control.variant === "tool")
                return control.hovered ? control.themeManager.accent : (control.themeManager.isDark ? control.themeManager.border : Qt.darker(control.themeManager.border, 1.05));
            if (control.variant === "warning" || control.variant === "pause")
                return control.hovered ? control.themeManager.warning : control.themeManager.border;
            return control.hovered ? control.themeManager.accent : (control.themeManager.isDark ? control.themeManager.border : Qt.darker(control.themeManager.border, 1.05));
        }
    }
}
