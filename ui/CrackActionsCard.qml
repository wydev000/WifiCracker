import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import WifiTools

/**
 * CrackActionsCard — 跑包快捷操作卡片（位于右下角）
 * 集中管理「导出已破解」与「打开工作目录」两个常用操作。
 */
Rectangle {
    id: root
    objectName: "crackActionsCard"

    required property var themeManager
    required property var targetModel
    property bool running: false
    property bool paused: false

    signal startRequested
    signal stopRequested
    signal pauseToggleRequested
    signal finishRequested
    signal exportRequested
    signal openOutputRequested

    radius: root.themeManager.radiusLarge
    color: root.themeManager.surfaceAlt
    border.width: 1
    border.color: root.themeManager.border
    implicitHeight: mainLayout.implicitHeight + 20

    ColumnLayout {
        id: mainLayout
        anchors.fill: parent
        anchors.margins: 10
        spacing: 8

        // ── 标题 ──
        Label {
            text: qsTr("快捷操作")
            font.bold: true
            font.pixelSize: root.themeManager.fontSize(13)
            color: root.themeManager.textPrimary
        }

        // ── 按钮 1: 导出已破解 ──
        Button {
            id: exportButton
            objectName: "exportCrackedButton"
            Layout.fillWidth: true
            implicitHeight: 30
            enabled: !root.running
            font.pixelSize: root.themeManager.fontSize(12)
            palette.button: root.themeManager.surface
            palette.buttonText: (root.targetModel && root.targetModel.crackedCount > 0) ? root.themeManager.success : root.themeManager.textSecondary

            contentItem: RowLayout {
                spacing: 6
                Item {
                    Layout.fillWidth: true
                }
                Label {
                    text: qsTr("📤 导出已破解")
                    font.pixelSize: root.themeManager.fontSize(12)
                    color: exportButton.palette.buttonText
                }
                Rectangle {
                    visible: (root.targetModel ? root.targetModel.crackedCount : 0) > 0
                    implicitWidth: Math.max(16, badgeText.implicitWidth + 8)
                    implicitHeight: 16
                    radius: 8
                    color: root.themeManager.success

                    Label {
                        id: badgeText
                        anchors.centerIn: parent
                        text: (root.targetModel ? root.targetModel.crackedCount : 0)
                        font.pixelSize: root.themeManager.fontSize(10)
                        font.bold: true
                        color: "#FFFFFF"
                    }
                }
                Item {
                    Layout.fillWidth: true
                }
            }

            onClicked: root.exportRequested()
            ToolTip.visible: hovered
            ToolTip.text: qsTr("将列表中已破解的 WIFI (名字 + 密码) 导出为文本文件")
            ToolTip.delay: 500
        }

        // ── 按钮 2: 打开工作目录 ──
        Button {
            id: openDirButton
            objectName: "openOutputButton"
            Layout.fillWidth: true
            implicitHeight: 30
            font.pixelSize: root.themeManager.fontSize(12)
            palette.button: root.themeManager.surface
            palette.buttonText: root.themeManager.textPrimary
            text: qsTr("📂 打开工作目录")
            onClicked: root.openOutputRequested()
            ToolTip.visible: hovered
            ToolTip.text: qsTr("在系统文件管理器中打开当前工作目录")
            ToolTip.delay: 500
        }

        // 跑包辅助控制：暂停/恢复 + 完成（仅在 running 时显示）
        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            // ── 主操作：开始跑包 / 停止跑包 ──
            Button {
                id: startStopButton
                objectName: "startStopButton"
                Layout.fillWidth: true
                implicitHeight: 34
                font.pixelSize: root.themeManager.fontSize(13)
                font.bold: true
                text: root.running ? qsTr("⏹ 停止跑包") : ((root.targetModel && root.targetModel.loading) ? qsTr("⏳ 加载中…") : qsTr("▶ 开始跑包"))
                enabled: !root.running && (!root.targetModel || !root.targetModel.loading)
                palette.button: root.running ? root.themeManager.error : root.themeManager.accent
                palette.buttonText: "#FFFFFF"
                onClicked: {
                    if (root.running) {
                        root.stopRequested();
                    } else {
                        root.startRequested();
                    }
                }
            }

            Button {
                id: pauseResumeBtn
                objectName: "pauseResumeButton"
                visible: root.running
                Layout.fillWidth: true
                implicitHeight: 28
                font.pixelSize: root.themeManager.fontSize(11)
                text: root.paused ? qsTr("▶ 恢复") : qsTr("⏸ 暂停")
                palette.buttonText: root.themeManager.textPrimary
                onClicked: root.pauseToggleRequested()
            }

            Button {
                id: finishBtn
                objectName: "finishButton"
                visible: root.running
                Layout.fillWidth: true
                implicitHeight: 28
                font.pixelSize: root.themeManager.fontSize(11)
                text: qsTr("✅ 完成")
                palette.buttonText: root.themeManager.textSecondary
                onClicked: root.finishRequested()
            }
        }
    }
}
