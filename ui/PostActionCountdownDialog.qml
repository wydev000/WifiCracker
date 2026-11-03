import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import WifiCracker

/**
 * PostActionCountdownDialog — 任务完成后自动操作 30 秒倒计时确认浮层
 * 悬浮置中，倒计时防误触；提供「立即执行」与「取消」按钮。
 */
Dialog {
    id: root
    objectName: "postActionCountdownDialog"

    required property var themeManager
    property int action: SystemPower.ActionNone
    property int remainingSeconds: 30

    modal: true
    dim: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    parent: Overlay.overlay ? Overlay.overlay : root
    x: Math.round(((parent ? parent.width : root.width) - width) / 2)
    y: Math.round(((parent ? parent.height : root.height) - height) / 2)
    width: 360
    implicitHeight: contentColumn.implicitHeight + 48
    padding: 24

    background: Rectangle {
        radius: root.themeManager.radiusLarge
        color: root.themeManager.surface
        border.color: root.themeManager.windowFrame
        border.width: 1.5
    }

    Timer {
        id: countTimer
        interval: 1000
        repeat: true
        running: false
        onTriggered: {
            if (root.remainingSeconds > 1) {
                root.remainingSeconds--
            } else {
                countTimer.stop()
                root.close()
                SystemPower.executeAction(root.action)
            }
        }
    }

    function startCountdown(act) {
        if (act <= SystemPower.ActionNone)
            return
        root.action = act
        root.remainingSeconds = 30
        root.open()
        countTimer.start()
    }

    function cancelCountdown() {
        countTimer.stop()
        root.close()
    }

    onClosed: {
        countTimer.stop()
    }

    contentItem: ColumnLayout {
        id: contentColumn
        spacing: 16

        // 标题与图标
        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Rectangle {
                width: 36
                height: 36
                radius: 18
                color: Qt.rgba(root.themeManager.warning.r,
                               root.themeManager.warning.g,
                               root.themeManager.warning.b, 0.15)
                Label {
                    anchors.centerIn: parent
                    text: "⏱"
                    font.pixelSize: root.themeManager.fontSize(18)
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Label {
                    text: qsTr("任务已完成")
                    font.bold: true
                    font.pixelSize: root.themeManager.fontSize(17)
                    color: root.themeManager.textPrimary
                }
                Label {
                    text: qsTr("即将执行自动电源操作")
                    font.pixelSize: root.themeManager.fontSize(11)
                    color: root.themeManager.textSecondary
                }
            }

            Button {
                implicitWidth: 32
                implicitHeight: 28
                Layout.alignment: Qt.AlignTop
                hoverEnabled: true
                background: Rectangle {
                    radius: root.themeManager.radiusSmall
                    color: parent.hovered ? "#E81123" : "transparent"
                }
                contentItem: Text {
                    text: "✕"
                    font.pixelSize: root.themeManager.fontSize(12)
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    color: parent.hovered ? "#FFFFFF" : root.themeManager.textSecondary
                }
                onClicked: root.cancelCountdown()
            }
        }

        // 倒计时刻度大字提示
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 70
            radius: root.themeManager.radiusMedium
            color: root.themeManager.surfaceAlt

            ColumnLayout {
                anchors.centerIn: parent
                spacing: 4

                Label {
                    text: qsTr("系统将在 %1 秒后自动 %2").arg(root.remainingSeconds).arg(SystemPower.actionName(root.action))
                    font.bold: true
                    font.pixelSize: root.themeManager.fontSize(13)
                    color: root.themeManager.warning
                    Layout.alignment: Qt.AlignHCenter
                }

                Label {
                    text: qsTr("如需继续使用电脑，请点击「取消」")
                    font.pixelSize: root.themeManager.fontSize(11)
                    color: root.themeManager.textSecondary
                    Layout.alignment: Qt.AlignHCenter
                }
            }
        }

        // 操作按钮行
        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Button {
                id: cancelButton
                objectName: "postActionCancelButton"
                text: qsTr("取消操作")
                Layout.fillWidth: true
                implicitHeight: 32
                onClicked: root.cancelCountdown()
            }

            Button {
                id: executeNowButton
                objectName: "postActionExecuteNowButton"
                text: qsTr("立即 %1").arg(SystemPower.actionName(root.action))
                Layout.fillWidth: true
                implicitHeight: 32
                palette.button: root.themeManager.accent
                palette.buttonText: "#FFFFFF"
                onClicked: {
                    countTimer.stop()
                    root.close()
                    SystemPower.executeAction(root.action)
                }
            }
        }
    }
}
