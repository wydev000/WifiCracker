import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// 握手包工具占位页：具体工具后续再加。
ColumnLayout {
    id: root

    required property var themeManager
    property string toolTitle: ""
    property string toolHint: ""

    spacing: 6

    Rectangle {
        Layout.fillWidth: true
        Layout.fillHeight: true
        radius: root.themeManager.radiusLarge
        color: root.themeManager.surfaceAlt

        ColumnLayout {
            anchors.centerIn: parent
            width: Math.min(parent.width - 48, 420)
            spacing: 8

            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: root.toolTitle
                font.bold: true
                font.pixelSize: root.themeManager.fontSize(15)
                color: root.themeManager.textPrimary
            }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: root.toolHint
                font.pixelSize: root.themeManager.fontSize(12)
                color: root.themeManager.textSecondary
            }
        }
    }
}
