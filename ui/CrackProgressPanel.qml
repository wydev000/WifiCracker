import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import WifiCracker

ColumnLayout {
    id: root
    objectName: "progressArea"
    implicitHeight: cardRect.implicitHeight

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
    // 紧凑模式（在线猜密码页）：压薄卡片高度、收紧边距，给上方双卡让空间；
    // 跑包页默认 false 保持原样。
    property bool compact: false

    Layout.fillWidth: true
    spacing: 0

    // 单条状态词组（标签 + 值），网格中均分列宽
    component StatusItem: RowLayout {
        spacing: 6
        property string label: ""
        property string val: ""
        property color valueColor: root.themeManager.textPrimary
        Layout.fillWidth: true
        Layout.preferredWidth: 1

        Label {
            text: parent.label + qsTr(": ")
            color: root.themeManager.textSecondary
            font.pixelSize: root.themeManager.fontSize(11)
        }
        Label {
            text: parent.val
            color: parent.valueColor
            font.pixelSize: root.themeManager.fontSize(11)
            elide: Text.ElideMiddle
            Layout.fillWidth: true
            Layout.minimumWidth: 0
        }
    }

    Rectangle {
        id: cardRect
        Layout.fillWidth: true
        implicitHeight: root.compact ? 66 : 78
        Layout.preferredHeight: implicitHeight
        radius: root.themeManager.radiusMedium
        color: root.themeManager.surfaceAlt

        ColumnLayout {
            anchors.fill: parent
            anchors.leftMargin: root.compact ? 8 : 12
            anchors.rightMargin: root.compact ? 8 : 12
            anchors.topMargin: root.compact ? 6 : 8
            anchors.bottomMargin: root.compact ? 6 : 8
            spacing: root.compact ? 6 : 8

            // 网格布局：两行三列均分
            GridLayout {
                Layout.fillWidth: true
                columns: 3
                rows: 2
                columnSpacing: root.compact ? 12 : 16
                rowSpacing: root.compact ? 3 : 5

                StatusItem {
                    label: qsTr("状态")
                    val: root.statusText
                }
                StatusItem {
                    label: qsTr("进度")
                    val: root.progressText
                }
                StatusItem {
                    label: qsTr("速度")
                    val: root.speedText
                }
                StatusItem {
                    label: qsTr("已破解")
                    val: root.crackedCount + "/" + root.totalCount
                    valueColor: root.themeManager.success
                }
                StatusItem {
                    label: qsTr("剩余")
                    val: (root.etaText && root.etaText.length > 0) ? root.etaText : "—"
                }
                StatusItem {
                    label: qsTr("字典")
                    val: root.dictName
                }
            }

            // 进度条 + 百分比叠加
            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: root.compact ? 12 : 16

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
                    font.pixelSize: root.themeManager.fontSize(10)
                    font.bold: true
                }
            }
        }
    }
}