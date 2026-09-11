import QtQuick
import QtQuick.Controls

/**
 * ModernProgress — 无边框现代进度条
 * 圆角半透明轨道 + 主题色圆角填充，无描边。
 */
ProgressBar {
    id: control
    objectName: "progressBar"
    required property var themeManager

    implicitHeight: 8

    background: Rectangle {
        implicitHeight: 8
        radius: height / 2
        color: themeManager.track
    }

    contentItem: Item {
        implicitHeight: 8

        Rectangle {
            // Qt 6 已无 visualProgress（Qt 5 遗留属性，值为 undefined 会让填充永远 0 宽），
            // 用 position（from..to 归一化后的 0..1 位置）
            width: control.position * parent.width
            height: parent.height
            radius: height / 2
            color: themeManager.accent
        }
    }
}