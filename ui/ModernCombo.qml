import QtQuick
import QtQuick.Controls

/**
 * ModernCombo — 无边框现代下拉框
 * 与输入框同款圆角半透明填充，右侧细勾 chevron 指示符，无描边。
 */
ComboBox {
    id: control
    required property var themeManager

    implicitHeight: 26
    leftPadding: 10
    rightPadding: 10
    font.pixelSize: control.themeManager.fontSize(13)

    background: Rectangle {
        radius: themeManager.radiusSmall
        color: {
            if (!control.enabled) return "transparent"
            return control.down || control.hovered ? themeManager.fieldHover
                                                   : themeManager.fieldFill
        }
    }

    indicator: Item {
        x: control.width - width - rightPadding
        y: control.topPadding + (control.availableHeight - height) / 2
        width: 8
        height: 6
        opacity: control.enabled ? 1 : 0.4

        Rectangle {
            width: parent.width * 0.62
            height: 1.6
            x: 0
            y: 0
            radius: 0.8
            transformOrigin: Item.Center
            rotation: 45
            color: themeManager.textSecondary
        }
        Rectangle {
            width: parent.width * 0.62
            height: 1.6
            x: parent.width * 0.38
            y: 0
            radius: 0.8
            transformOrigin: Item.Center
            rotation: -45
            color: themeManager.textSecondary
        }
    }
}