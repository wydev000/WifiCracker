import QtQuick
import QtQuick.Controls

/**
 * ModernSwitch — 现代胶囊滑动开关
 * 轨道关闭时为半透明圆角填充，开启时为主题色，圆形滑块平滑滑动。
 */
Switch {
    id: control
    required property var themeManager

    implicitWidth: 36
    implicitHeight: 20
    padding: 0

    indicator: Rectangle {
        id: track
        width: control.implicitWidth
        height: control.implicitHeight
        x: control.leftPadding
        y: control.topPadding + (control.availableHeight - height) / 2
        radius: height / 2

        color: {
            if (!control.enabled)
                return Qt.rgba(control.themeManager.textDisabled.r,
                               control.themeManager.textDisabled.g,
                               control.themeManager.textDisabled.b, 0.12)
            if (control.checked)
                return control.down ? Qt.darker(control.themeManager.accent, 1.1)
                                    : control.themeManager.accent
            return control.down || control.hovered
                    ? (control.themeManager.isDark ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(0, 0, 0, 0.16))
                    : (control.themeManager.isDark ? Qt.rgba(1, 1, 1, 0.15) : Qt.rgba(0, 0, 0, 0.10))
        }

        Behavior on color {
            ColorAnimation { duration: 150 }
        }

        Rectangle {
            id: thumb
            width: 14
            height: 14
            radius: 7
            y: (parent.height - height) / 2
            x: control.checked ? (parent.width - width - 3) : 3

            color: {
                if (!control.enabled)
                    return Qt.rgba(control.themeManager.textDisabled.r,
                                   control.themeManager.textDisabled.g,
                                   control.themeManager.textDisabled.b, 0.6)
                if (control.checked)
                    return "#FFFFFF"
                return control.themeManager.isDark ? "#E0E0E0" : "#FFFFFF"
            }

            border.width: control.checked ? 0 : 1
            border.color: control.checked ? "transparent"
                                          : (control.themeManager.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.12))

            Behavior on x {
                NumberAnimation { duration: 150; easing.type: Easing.OutQuad }
            }
        }
    }
}
