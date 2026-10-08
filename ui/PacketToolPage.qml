pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import WifiTools

// 握手包工具页壳：TabBar（转换/过滤）+ StackLayout，与 DictionaryToolPage 同构。
// objectName 保持 "packetToolPage"（tst_MainSmoke 依赖）。
// 自建 2×PacketFileListModel + PacketListModel + PacketToolRunner + 2×LogListModel，
// 与跑包页零耦合。Runner 同一时刻只跑一个任务，两 Tab 共用一个实例。
Item {
    id: root
    objectName: "packetToolPage"
    required property var themeManager

    PacketFileListModel { id: convertFileModel }
    PacketFileListModel { id: filterFileModel }
    PacketListModel { id: packetModel }
    LogListModel { id: convertLogModel }
    LogListModel { id: filterLogModel }
    PacketToolRunner { id: packetRunner }

    component TabBtn: TabButton {
        id: tabBtn
        implicitHeight: 30
        implicitWidth: 96
        padding: 0
        hoverEnabled: true
        font.pixelSize: 13

        contentItem: Text {
            text: tabBtn.text
            font: tabBtn.font
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            color: {
                if (tabBtn.checked) return root.themeManager.accent
                if (tabBtn.hovered) return root.themeManager.textPrimary
                return root.themeManager.textSecondary
            }
        }
        background: Rectangle {
            radius: root.themeManager.radiusMedium
            color: {
                if (tabBtn.down || tabBtn.checked) return root.themeManager.surfaceHover
                if (tabBtn.hovered) return Qt.rgba(root.themeManager.textPrimary.r,
                root.themeManager.textPrimary.g,
                root.themeManager.textPrimary.b, 0.06)
                return "transparent"
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        TabBar {
            id: packetTabBar
            objectName: "packetToolTabBar"
            Layout.fillWidth: true
            implicitHeight: 32
            spacing: 4
            leftPadding: 3
            rightPadding: 3
            topPadding: 1
            bottomPadding: 1

            background: Rectangle {
                radius: root.themeManager.radiusLarge
                color: root.themeManager.surfaceAlt
            }

            TabBtn { text: qsTr("格式转换") }
            TabBtn { text: qsTr("包过滤") }
        }

        StackLayout {
            id: packetStack
            objectName: "packetToolStack"
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: packetTabBar.currentIndex

            PacketConvertPanel {
                objectName: "packetConvertPanel"
                Layout.fillWidth: true
                Layout.fillHeight: true
                themeManager: root.themeManager
                fileModel: convertFileModel
                logModel: convertLogModel
                runner: packetRunner
            }
            PacketFilterPanel {
                objectName: "packetFilterPanel"
                Layout.fillWidth: true
                Layout.fillHeight: true
                themeManager: root.themeManager
                fileModel: filterFileModel
                packetModel: packetModel
                logModel: filterLogModel
                runner: packetRunner
            }
        }
    }
}
