import QtQuick
import QtQuick.Controls

/**
 * ModernCheck — 无边框现代复选框
 * 未选中为半透明圆角填充，选中为主题色填充 + 白色勾，无描边。
 */
CheckBox {
    id: control
    required property var themeManager

    spacing: 6

    indicator: Rectangle {
        implicitWidth: 18
        implicitHeight: 18
        x: control.leftPadding
        y: control.topPadding + (control.availableHeight - height) / 2
        radius: 5

        color: {
            if (control.checkState === Qt.Checked || control.checkState === Qt.PartiallyChecked)
                return themeManager.accent
            return control.down || control.hovered ? themeManager.fieldHover
                                                   : themeManager.fieldFill
        }

        Text {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: 1
            text: "✓"
            font.pixelSize: control.themeManager.fontSize(12)
            font.bold: true
            color: "#FFFFFF"
            visible: control.checkState === Qt.Checked
                     || (control.checked && control.checkState === undefined)
        }

        Rectangle {
            width: 10
            height: 3
            radius: 1.5
            anchors.centerIn: parent
            color: "#FFFFFF"
            visible: control.checkState === Qt.PartiallyChecked
        }
    }
}