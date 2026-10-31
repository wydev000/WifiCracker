import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import WifiCracker

/**
 * CrackStatsCard — 跑包目标统计卡片（位于右栏顶部）
 * 单行紧凑展示握手包数、WIFI目标数、已破解数、待破解数。
 */
Rectangle {
    id: root
    objectName: "crackStatsCard"

    required property var themeManager
    required property var targetModel

    radius: root.themeManager.radiusLarge
    color: root.themeManager.surfaceAlt
    border.width: 1
    border.color: root.themeManager.border
    implicitHeight: mainLayout.implicitHeight + 20

    ColumnLayout {
        id: mainLayout
        anchors.fill: parent
        anchors.margins: 8
        spacing: 8

        ColumnLayout {
            Layout.fillWidth: true
            // ── 标题栏 ──
            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                Label {
                    text: qsTr("📊 目标统计")
                    font.bold: true
                    font.pixelSize: root.themeManager.fontSize(13)
                    color: root.themeManager.textPrimary
                }

                Item {
                    Layout.fillWidth: true
                }

                // 状态徽标（去重收益）
                Rectangle {
                    visible: !!(root.targetModel && root.targetModel.allWifiCount > 0 && root.targetModel.allWifiCount > root.targetModel.totalCount)
                    implicitWidth: dedupRateText.implicitWidth + 8
                    implicitHeight: 18
                    radius: 4
                    color: Qt.rgba(root.themeManager.accent.r, root.themeManager.accent.g, root.themeManager.accent.b, 0.12)

                    Label {
                        id: dedupRateText
                        anchors.centerIn: parent
                        text: {
                            if (!root.targetModel || root.targetModel.allWifiCount === 0)
                                return "";
                            let dup = root.targetModel.allWifiCount - root.targetModel.totalCount;
                            return qsTr("去重 -%1").arg(dup);
                        }
                        font.pixelSize: root.themeManager.fontSize(10)
                        font.bold: true
                        color: root.themeManager.accent
                    }
                }
            }

            // ── 单行指标看板（所有数字排在同一行）──
            RowLayout {
                Layout.fillWidth: true
                spacing: 4

                // 指标 1: 握手包
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 46
                    radius: root.themeManager.radiusSmall
                    color: root.themeManager.surface

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 3
                        spacing: 1

                        Label {
                            text: qsTr("包文件")
                            font.pixelSize: root.themeManager.fontSize(10)
                            horizontalAlignment: Text.AlignHCenter
                            Layout.fillWidth: true
                            color: root.themeManager.textSecondary
                            elide: Text.ElideRight
                        }
                        Label {
                            objectName: "statsHandshakeCount"
                            text: root.targetModel ? root.targetModel.fileCount : 0
                            font.bold: true
                            horizontalAlignment: Text.AlignHCenter
                            Layout.fillWidth: true
                            color: root.themeManager.textPrimary
                        }
                    }
                }

                // 指标 2: 目标
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 46
                    radius: root.themeManager.radiusSmall
                    color: root.themeManager.surface

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 3
                        spacing: 1

                        Label {
                            text: qsTr("握手包")
                            font.pixelSize: root.themeManager.fontSize(10)
                            horizontalAlignment: Text.AlignHCenter
                            Layout.fillWidth: true
                            color: root.themeManager.textSecondary
                            elide: Text.ElideRight
                        }
                        Label {
                            objectName: "statsTargetCount"
                            text: root.targetModel ? root.targetModel.totalCount : 0
                            font.bold: true
                            horizontalAlignment: Text.AlignHCenter
                            Layout.fillWidth: true
                            color: root.themeManager.textPrimary
                        }
                    }
                }

                // 指标 3: 已跑过
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 46
                    radius: root.themeManager.radiusSmall
                    color: root.themeManager.surface

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 3
                        spacing: 1

                        Label {
                            text: qsTr("已跑过")
                            font.pixelSize: root.themeManager.fontSize(10)
                            horizontalAlignment: Text.AlignHCenter
                            Layout.fillWidth: true
                            color: root.themeManager.textSecondary
                            elide: Text.ElideRight
                        }
                        Label {
                            objectName: "statsSkippedCount"
                            text: root.targetModel ? root.targetModel.skippedCount : 0
                            font.bold: true
                            horizontalAlignment: Text.AlignHCenter
                            Layout.fillWidth: true
                            color: (root.targetModel && root.targetModel.skippedCount > 0) ? root.themeManager.textDisabled : root.themeManager.textPrimary
                        }
                    }
                }

                // 指标 4: 已破解
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 46
                    radius: root.themeManager.radiusSmall
                    color: root.themeManager.surface

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 3
                        spacing: 1

                        Label {
                            text: qsTr("已破解")
                            font.pixelSize: root.themeManager.fontSize(10)
                            horizontalAlignment: Text.AlignHCenter
                            Layout.fillWidth: true
                            color: (root.targetModel && root.targetModel.crackedCount > 0) ? root.themeManager.success : root.themeManager.textSecondary
                            elide: Text.ElideRight
                        }
                        Label {
                            objectName: "statsCrackedCount"
                            text: root.targetModel ? root.targetModel.crackedCount : 0
                            font.bold: true
                            horizontalAlignment: Text.AlignHCenter
                            Layout.fillWidth: true
                            color: (root.targetModel && root.targetModel.crackedCount > 0) ? root.themeManager.success : root.themeManager.textPrimary
                        }
                    }
                }

                // 指标 5: 待破解
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 46
                    radius: root.themeManager.radiusSmall
                    color: root.themeManager.surface

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 3
                        spacing: 1

                        Label {
                            text: qsTr("待破解")
                            font.pixelSize: root.themeManager.fontSize(10)
                            horizontalAlignment: Text.AlignHCenter
                            Layout.fillWidth: true
                            color: root.themeManager.textSecondary
                            elide: Text.ElideRight
                        }
                        Label {
                            objectName: "statsRunningCount"
                            text: root.targetModel ? root.targetModel.runningCount : 0
                            font.bold: true
                            horizontalAlignment: Text.AlignHCenter
                            Layout.fillWidth: true
                            color: root.themeManager.accent
                        }
                    }
                }
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }
}
