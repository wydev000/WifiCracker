import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import WifiCracker

/**
 * CrackRestCard — 定时休息功能卡片
 * 包含启用开关、持续时间参数、休息时间参数及运行倒计时状态。
 */
Rectangle {
    id: root
    objectName: "crackRestCard"

    required property var themeManager
    required property var restTimer
    property bool running: false

    radius: root.themeManager.radiusLarge
    color: root.themeManager.surfaceAlt
    implicitHeight: mainLayout.implicitHeight + 24

    ColumnLayout {
        id: mainLayout
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        // ── 标题行：名称 + 启用开关 ──
        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Label {
                text: qsTr("定时休息")
                font.bold: true
                font.pixelSize: root.themeManager.fontSize(13)
                color: root.themeManager.textPrimary
            }

            Item { Layout.fillWidth: true }

            ModernSwitch {
                id: enableSwitch
                objectName: "restTimerEnableCheck"
                themeManager: root.themeManager
                checked: AppConfig.restTimerEnabled
                onToggled: {
                    AppConfig.restTimerEnabled = checked
                    AppConfig.saveDefault()
                }
                ToolTip.text: qsTr("开启定时休息，硬件将在持续工作后自动暂停冷却")
                ToolTip.visible: hovered
                ToolTip.delay: 600
            }
        }

        // ── 状态展示胶囊 ──
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 24
            radius: root.themeManager.radiusSmall
            color: {
                if (!AppConfig.restTimerEnabled)
                    return Qt.rgba(root.themeManager.textDisabled.r,
                                   root.themeManager.textDisabled.g,
                                   root.themeManager.textDisabled.b, 0.08)
                if (root.restTimer.isResting)
                    return Qt.rgba(root.themeManager.warning.r,
                                   root.themeManager.warning.g,
                                   root.themeManager.warning.b, 0.15)
                if (root.running)
                    return Qt.rgba(root.themeManager.accent.r,
                                   root.themeManager.accent.g,
                                   root.themeManager.accent.b, 0.12)
                return Qt.rgba(root.themeManager.textSecondary.r,
                               root.themeManager.textSecondary.g,
                               root.themeManager.textSecondary.b, 0.08)
            }

            RowLayout {
                anchors.centerIn: parent
                spacing: 6

                Rectangle {
                    width: 7
                    height: 7
                    radius: 3.5
                    color: {
                        if (!AppConfig.restTimerEnabled)
                            return root.themeManager.textDisabled
                        if (root.restTimer.isResting)
                            return root.themeManager.warning
                        if (root.running)
                            return root.themeManager.accent
                        return root.themeManager.textSecondary
                    }
                }

                Label {
                    text: root.restTimer.statusText
                    font.pixelSize: root.themeManager.fontSize(11)
                    font.bold: root.running && AppConfig.restTimerEnabled
                    color: {
                        if (!AppConfig.restTimerEnabled)
                            return root.themeManager.textDisabled
                        if (root.restTimer.isResting)
                            return root.themeManager.warning
                        if (root.running)
                            return root.themeManager.accent
                        return root.themeManager.textSecondary
                    }
                }
            }
        }

        // ── 参数 1：持续时间 ──
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            enabled: AppConfig.restTimerEnabled

            Label {
                text: qsTr("持续时间")
                font.pixelSize: root.themeManager.fontSize(12)
                color: AppConfig.restTimerEnabled ? root.themeManager.textPrimary : root.themeManager.textDisabled
                Layout.preferredWidth: 60
            }

            ModernSpinBox {
                id: workSpin
                objectName: "restWorkMinutesSpin"
                themeManager: root.themeManager
                Layout.fillWidth: true
                enabled: AppConfig.restTimerEnabled
                from: 1
                to: 720
                stepSize: 5
                value: AppConfig.restWorkMinutes
                textFromValue: function(value) { return value + qsTr(" 分钟") }
                valueFromText: function(text) { return parseInt(text) || 1 }
                onValueModified: {
                    AppConfig.restWorkMinutes = value
                    AppConfig.saveDefault()
                }
                ToolTip.text: qsTr("每次连续跑包的工作时长，达到后自动进入休息")
                ToolTip.visible: hovered
                ToolTip.delay: 600
            }
        }

        // ── 参数 2：休息时间 ──
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            enabled: AppConfig.restTimerEnabled

            Label {
                text: qsTr("休息时间")
                font.pixelSize: root.themeManager.fontSize(12)
                color: AppConfig.restTimerEnabled ? root.themeManager.textPrimary : root.themeManager.textDisabled
                Layout.preferredWidth: 60
            }

            ModernSpinBox {
                id: restSpin
                objectName: "restRestMinutesSpin"
                themeManager: root.themeManager
                Layout.fillWidth: true
                enabled: AppConfig.restTimerEnabled
                from: 1
                to: 120
                stepSize: 1
                value: AppConfig.restRestMinutes
                textFromValue: function(value) { return value + qsTr(" 分钟") }
                valueFromText: function(text) { return parseInt(text) || 1 }
                onValueModified: {
                    AppConfig.restRestMinutes = value
                    AppConfig.saveDefault()
                }
                ToolTip.text: qsTr("每次暂停降温的时长，休息结束后自动恢复跑包")
                ToolTip.visible: hovered
                ToolTip.delay: 600
            }
        }

        // 说明文字
        Label {
            text: qsTr("交替运行与暂停，让硬件冷却降温")
            color: AppConfig.restTimerEnabled ? root.themeManager.textSecondary : root.themeManager.textDisabled
            font.pixelSize: root.themeManager.fontSize(10)
            opacity: AppConfig.restTimerEnabled ? 0.75 : 0.4
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
    }
}
