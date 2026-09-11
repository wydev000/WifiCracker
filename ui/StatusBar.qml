import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import WifiTools

ToolBar {
    id: root

    required property bool running
    required property bool paused
    required property var wifiModel
    required property var themeManager

    signal startRequested()
    signal stopRequested()
    signal pauseToggleRequested()
    signal finishRequested()
    signal openOutputRequested()

    palette.window: root.themeManager.surfaceAlt
    implicitHeight: 36

    property alias statusText: statusStageLabel.text

    // 与顶部 TabBar 一致的圆角胶囊容器（32px 视觉高度 + 上下 2px 留白）
    background: Rectangle {
        radius: root.themeManager.radiusLarge
        color: root.themeManager.surfaceAlt
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        anchors.topMargin: 2
        anchors.bottomMargin: 2
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        anchors.topMargin: 1
        anchors.bottomMargin: 1
        spacing: 12

        Button {
            objectName: "startStopButton"
            implicitHeight: 30
            text: root.running ? qsTr("⏹ 停止") : qsTr("▶ 开始跑包")
            palette.button: root.running ? root.themeManager.error : root.themeManager.accent
            palette.buttonText: "#FFFFFF"
            onClicked: {
                if (root.running) {
                    root.stopRequested()
                } else {
                    root.startRequested()
                }
            }
        }
        Button {
            objectName: "pauseResumeButton"
            implicitHeight: 30
            visible: root.running
            text: root.paused ? qsTr("▶ 恢复") : qsTr("⏸ 暂停")
            palette.buttonText: root.themeManager.textPrimary
            onClicked: root.pauseToggleRequested()
        }
        Button {
            objectName: "finishButton"
            implicitHeight: 30
            visible: root.running
            text: qsTr("✅ 完成")
            palette.buttonText: root.themeManager.textSecondary
            onClicked: root.finishRequested()
        }
        Button {
            text: qsTr("📂 打开工作目录")
            flat: true
            objectName: "openOutputButton"
            implicitHeight: 30
            palette.buttonText: root.themeManager.textSecondary
            onClicked: root.openOutputRequested()
        }

        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 1
            color: root.themeManager.border
        }

        Item { Layout.fillWidth: true }

        Label {
            id: statusStageLabel
            objectName: "statusLabel"
            text: qsTr("就绪")
            color: root.themeManager.textSecondary
        }

        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 1
            color: root.themeManager.border
        }

        Label {
            objectName: "statsLabel"
            text: qsTr("已破解 ") + root.wifiModel.crackedCount + qsTr(" / 待破解 ") + root.wifiModel.totalCount
            color: root.themeManager.textSecondary
            font.pixelSize: 12
        }
    }
}
