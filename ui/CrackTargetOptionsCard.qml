import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import WifiCracker

/**
 * CrackTargetOptionsCard — 跑包目标显示与过滤选项卡片
 * 集中管理列表视图的 4 个勾选过滤项与 1 个导出已破解按钮。
 */
Rectangle {
    id: root
    objectName: "crackTargetOptionsCard"

    required property var themeManager
    required property var targetModel
    property bool running: false

    radius: root.themeManager.radiusLarge
    color: root.themeManager.surfaceAlt
    border.width: 1
    border.color: root.themeManager.border
    implicitHeight: mainLayout.implicitHeight + 20

    ColumnLayout {
        id: mainLayout
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        // ── 标题行 ──
        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Label {
                text: qsTr("显示与过滤")
                font.bold: true
                font.pixelSize: root.themeManager.fontSize(13)
                color: root.themeManager.textPrimary
            }

            Item {
                Layout.fillWidth: true
            }
        }

        // ── 4 个功能勾选框 ──
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            rowSpacing: 0

            // 1. 平铺显示
            ModernCheck {
                id: hideParentCheck
                objectName: "hideParentCheck"
                themeManager: root.themeManager
                text: qsTr("平铺显示")
                font.pixelSize: root.themeManager.fontSize(12)
                checked: root.targetModel ? root.targetModel.hideParent : AppConfig.hideParent
                onToggled: {
                    if (root.targetModel)
                        root.targetModel.hideParent = checked;
                    if (AppConfig.hideParent !== checked) {
                        AppConfig.hideParent = checked;
                        AppConfig.saveDefault();
                    }
                }
                ToolTip.visible: hovered
                ToolTip.text: qsTr("勾选：隐藏抓包文件父行，直接平铺显示全部 WIFI 目标；取消勾选：保留抓包文件层级与树状引导线")
                ToolTip.delay: 500
            }

            // 4. 过滤跑过的
            ModernCheck {
                id: filterSkippedCheck
                objectName: "filterSkippedCheck"
                themeManager: root.themeManager
                text: qsTr("过滤跑过的")
                font.pixelSize: root.themeManager.fontSize(12)
                checked: root.targetModel ? root.targetModel.filterSkipped : AppConfig.filterSkipped
                onToggled: {
                    if (root.targetModel)
                        root.targetModel.filterSkipped = checked;
                    if (AppConfig.filterSkipped !== checked) {
                        AppConfig.filterSkipped = checked;
                        AppConfig.saveDefault();
                    }
                }
                ToolTip.visible: hovered
                ToolTip.text: qsTr("勾选：开始跑包时跳过已跑过和已破解的 AP；取消：全部重新参与跑包")
                ToolTip.delay: 500
            }

            // 2. 隐藏空包
            ModernCheck {
                id: hideEmptyCheck
                objectName: "hideEmptyCheck"
                themeManager: root.themeManager
                text: qsTr("隐藏空包")
                font.pixelSize: root.themeManager.fontSize(12)
                checked: root.targetModel ? root.targetModel.hideEmpty : AppConfig.hideEmpty
                onToggled: {
                    if (root.targetModel)
                        root.targetModel.hideEmpty = checked;
                    if (AppConfig.hideEmpty !== checked) {
                        AppConfig.hideEmpty = checked;
                        AppConfig.saveDefault();
                    }
                }
                ToolTip.visible: hovered
                ToolTip.text: qsTr("勾选：隐藏未提取出有效握手包的空文件；取消勾选：显示所有抓包文件")
                ToolTip.delay: 500
            }

            // 3. 隐藏重复项
            ModernCheck {
                id: hideDuplicatesCheck
                objectName: "hideDuplicatesCheck"
                themeManager: root.themeManager
                text: qsTr("隐藏重复项")
                font.pixelSize: root.themeManager.fontSize(12)
                checked: root.targetModel ? root.targetModel.hideDuplicates : AppConfig.hideDuplicates
                onToggled: {
                    if (root.targetModel)
                        root.targetModel.hideDuplicates = checked;
                    if (AppConfig.hideDuplicates !== checked) {
                        AppConfig.hideDuplicates = checked;
                        AppConfig.saveDefault();
                    }
                }
                ToolTip.visible: hovered
                ToolTip.text: qsTr("勾选：隐藏同 AP 次优的重复记录，保持列表极致清爽；取消勾选：展开所有抓包内的重复项")
                ToolTip.delay: 500
            }
        }
    }
}
