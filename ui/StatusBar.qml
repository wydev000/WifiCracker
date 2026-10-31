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
    property bool showOpenDirButton: true

    signal startRequested()
    signal stopRequested()
    signal pauseToggleRequested()
    signal finishRequested()
    signal openOutputRequested()

    palette.window: root.themeManager.surfaceAlt
    implicitHeight: 46

    property alias statusText: statusStageLabel.text

    // 圆角胶囊背景：铺满整个工具栏。
    // ⚠️ 留白不要写在 background 上。Control 框架按工具栏尺寸摆 background，
    // 在这里加 anchors.fill/bottomMargin 只会把**背景**压低，里面的 RowLayout 和按钮
    // 仍按工具栏全高摆放，结果按钮直接溢出胶囊外（实测就是这个问题）。
    // 要"底边空 2px"应该让整个控件上移，见 ui/CrackWorkspace.qml 里 statusBar 的
    // Layout.bottomMargin —— 控件本身仍是 36px，底边空出 2px。
    background: Rectangle {
        radius: root.themeManager.radiusLarge
        color: root.themeManager.surfaceAlt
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
        ModernButton {
            objectName: "finishButton"
            themeManager: root.themeManager
            variant: "secondary"
            implicitHeight: 28
            visible: root.running
            text: qsTr("✅ 完成")
            onClicked: root.finishRequested()
        }
        ModernButton {
            text: qsTr("📂 打开工作目录")
            objectName: "openOutputButton"
            themeManager: root.themeManager
            variant: "secondary"
            implicitHeight: 28
            visible: root.showOpenDirButton
            onClicked: root.openOutputRequested()
        }

        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 1
            visible: root.showOpenDirButton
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
            font.pixelSize: root.themeManager.fontSize(12)
        }
    }
}
