import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// 工具工作区：与跑包工作区同级，内部再分「包处理工具 / 字典工具」两类。
// 当前两类都是占位页，后续往 StackLayout 里加真实工具页即可（Tab 与页按序对应）。
ColumnLayout {
    id: root

    required property var themeManager

    readonly property alias currentIndex: toolTabBar.currentIndex

    spacing: 6

    TabBar {
        id: toolTabBar
        objectName: "toolTabBar"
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

        component TabBtn: TabButton {
            implicitHeight: 30
            implicitWidth: 120
            padding: 0
            hoverEnabled: true
            font.pixelSize: 13

            contentItem: Text {
                text: parent.text
                font: parent.font
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                color: {
                    if (parent.checked) return root.themeManager.accent
                    if (parent.hovered) return root.themeManager.textPrimary
                    return root.themeManager.textSecondary
                }
            }
            background: Rectangle {
                radius: root.themeManager.radiusMedium
                color: {
                    if (parent.down || parent.checked) return root.themeManager.surfaceHover
                    if (parent.hovered) return Qt.rgba(root.themeManager.textPrimary.r,
                                                       root.themeManager.textPrimary.g,
                                                       root.themeManager.textPrimary.b, 0.06)
                    return "transparent"
                }
            }
        }

        TabBtn { text: qsTr("包处理工具") }
        TabBtn { text: qsTr("字典工具") }
    }

    StackLayout {
        id: toolStack
        Layout.fillWidth: true
        Layout.fillHeight: true
        currentIndex: toolTabBar.currentIndex

        ToolPlaceholderPage {
            objectName: "packetToolPage"
            themeManager: root.themeManager
            toolTitle: qsTr("包处理工具")
            toolHint: qsTr("抓包文件的合并、分割、过滤、修复等工具即将上线，敬请期待。")
        }

        ToolPlaceholderPage {
            objectName: "dictToolPage"
            themeManager: root.themeManager
            toolTitle: qsTr("字典工具")
            toolHint: qsTr("字典的去重、合并、清洗等工具即将上线，敬请期待。")
        }
    }
}
