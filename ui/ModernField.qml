import QtQuick
import QtQuick.Controls

/**
 * ModernField — 无边框现代输入框
 * 圆角半透明填充，聚焦时染主题色，无任何描边。
 */
TextField {
    id: control
    required property var themeManager

    implicitHeight: 26
    leftPadding: 10
    rightPadding: 10
    font.pixelSize: control.themeManager.fontSize(13)
    verticalAlignment: TextInput.AlignVCenter

    color: themeManager.textPrimary
    placeholderTextColor: themeManager.textDisabled
    selectionColor: themeManager.accent
    selectedTextColor: "#FFFFFF"

    background: Rectangle {
        radius: themeManager.radiusSmall
        color: {
            if (!control.enabled) return "transparent"
            if (control.activeFocus)
                return Qt.rgba(themeManager.accent.r, themeManager.accent.g,
                               themeManager.accent.b, themeManager.isDark ? 0.22 : 0.10)
            return control.hovered ? themeManager.fieldHover : themeManager.fieldFill
        }
    }
}