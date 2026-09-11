import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import WifiTools

ColumnLayout {
    id: root
    objectName: "progressArea"

    required property var themeManager
    property bool running: false
    property string dictName: "—"
    property string speedText: "—"
    property double progressValue: 0          // 0..100
    property string progressText: "—"
    property int crackedCount: 0
    property int totalCount: 0
    property string statusText: "—"
    property string etaText: "—"
    // 状态格固定宽度（保持各列对齐）
    property int cellWidth: 160

    Layout.fillWidth: true
    spacing: 0

    // 单条状态词组（标签 + 值），固定格宽，Flow 自动换行
    component StatusItem: RowLayout {
        spacing: 6
        property string label: ""
        property string val: ""
        property color valueColor: root.themeManager.textPrimary

        Label {
            text: parent.label + qsTr(": ")
            color: root.themeManager.textSecondary
            font.pixelSize: 11
        }
        Label {
            text: parent.val
            color: parent.valueColor
            font.pixelSize: 11
            elide: Text.ElideMiddle
            Layout.fillWidth: true
            Layout.minimumWidth: 0
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 62
        radius: root.themeManager.radiusMedium
        color: root.themeManager.surfaceAlt

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 10
            anchors.topMargin: 8
            anchors.bottomMargin: 8
            spacing: 8

            // 固定格宽的 Flow：各列对齐 + 放不下自动换行
            Flow {
                Layout.fillWidth: true
                spacing: 20

                StatusItem {
                    label: qsTr("状态")
                    val: root.statusText
                    Layout.preferredWidth: root.cellWidth
                    Layout.maximumWidth: root.cellWidth
                    Layout.minimumWidth: root.cellWidth
                }
                StatusItem {
                    label: qsTr("进度")
                    val: root.progressText
                    Layout.preferredWidth: root.cellWidth
                    Layout.maximumWidth: root.cellWidth
                    Layout.minimumWidth: root.cellWidth
                }
                StatusItem {
                    label: qsTr("速度")
                    val: root.speedText
                    Layout.preferredWidth: root.cellWidth
                    Layout.maximumWidth: root.cellWidth
                    Layout.minimumWidth: root.cellWidth
                }
                StatusItem {
                    label: qsTr("已破解")
                    val: root.crackedCount + "/" + root.totalCount
                    valueColor: root.themeManager.success
                    Layout.preferredWidth: root.cellWidth
                    Layout.maximumWidth: root.cellWidth
                    Layout.minimumWidth: root.cellWidth
                }
                StatusItem {
                    label: qsTr("剩余")
                    val: root.etaText
                    Layout.preferredWidth: root.cellWidth
                    Layout.maximumWidth: root.cellWidth
                    Layout.minimumWidth: root.cellWidth
                }
                StatusItem {
                    label: qsTr("字典")
                    val: root.dictName
                    Layout.preferredWidth: root.cellWidth
                    Layout.maximumWidth: root.cellWidth
                    Layout.minimumWidth: root.cellWidth
                }
            }

            // 进度条 + 百分比叠加
            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: 16

                ModernProgress {
                    id: bar
                    themeManager: root.themeManager
                    anchors.fill: parent
                    value: root.progressValue / 100
                }

                Label {
                    text: root.progressValue.toFixed(1) + "%"
                    anchors.centerIn: parent
                    color: root.themeManager.textPrimary
                    font.pixelSize: 10
                    font.bold: true
                }
            }
        }
    }
}