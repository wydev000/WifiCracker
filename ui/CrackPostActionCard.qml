import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import WifiCracker

/**
 * CrackPostActionCard — 完成后操作功能卡片
 * 选择跑包任务全部完成后的系统动作：无操作、睡眠、休眠、关机。
 */
Rectangle {
    id: root
    objectName: "crackPostActionCard"

    required property var themeManager
    property bool running: false

    radius: root.themeManager.radiusLarge
    color: root.themeManager.surfaceAlt
    implicitHeight: mainLayout.implicitHeight + 24

    ColumnLayout {
        id: mainLayout
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        // ── 标题行 ──
        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Label {
                text: qsTr("完成后操作")
                font.bold: true
                font.pixelSize: root.themeManager.fontSize(13)
                color: root.themeManager.textPrimary
            }

            Item { Layout.fillWidth: true }
        }

        // ── 下拉框 ──
        ModernCombo {
            id: actionCombo
            objectName: "postActionCombo"
            themeManager: root.themeManager
            Layout.fillWidth: true
            model: [qsTr("无操作"), qsTr("睡眠"), qsTr("休眠"), qsTr("关机")]
            currentIndex: AppConfig.postCrackAction
            onActivated: (index) => {
                AppConfig.postCrackAction = index
                AppConfig.saveDefault()
            }
            ToolTip.text: qsTr("选择全部待跑任务完成后的电脑电源操作")
            ToolTip.visible: hovered
            ToolTip.delay: 600
        }

        // ── 动作提示 ──
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 22
            radius: root.themeManager.radiusSmall
            visible: AppConfig.postCrackAction > 0
            color: Qt.rgba(root.themeManager.warning.r,
                           root.themeManager.warning.g,
                           root.themeManager.warning.b, 0.12)

            RowLayout {
                anchors.centerIn: parent
                spacing: 4

                Label {
                    text: qsTr("执行前将提供 30 秒倒计时防误触")
                    font.pixelSize: root.themeManager.fontSize(10)
                    color: root.themeManager.warning
                }
            }
        }

        // 说明文字
        Label {
            text: qsTr("全部任务跑完后自动执行系统电源操作")
            color: root.themeManager.textSecondary
            font.pixelSize: root.themeManager.fontSize(10)
            opacity: 0.75
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
    }
}
