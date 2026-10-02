import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// 左侧版块导航：跑包 / 猜密码 / 工具，可折叠图标轨。
// 受控组件：currentIndex 由外部 workspaceStack 驱动，collapsed 由外部持久化状态驱动，
// 点击只发信号，不在内部自改，避免绑定回路。
// 展开：图标 + 文字（宽 92）；折叠：仅图标（宽 48）+ 左上角「☰」切换按钮保留。
Rectangle {
    id: root

    required property var themeManager
    property int currentIndex: 0
    property bool collapsed: false

    signal indexRequested(int index)
    signal toggleCollapsedRequested()

    radius: root.themeManager.radiusLarge
    color: root.themeManager.surfaceAlt

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 4
        spacing: 4

        // 左上角切换按钮：☰ / ✕ 常驻，折叠后依然可见
        Button {
            id: collapseBtn
            objectName: "railCollapseButton"
            Layout.fillWidth: true
            implicitHeight: 36
            padding: 0
            hoverEnabled: true
            ToolTip.visible: hovered
            ToolTip.text: root.collapsed ? qsTr("展开侧边栏") : qsTr("折叠侧边栏")
            contentItem: Text {
                // 展开态用 ◀（向左收起）而不用 ✕：✕ 会被误读成"关闭窗口"
                text: root.collapsed ? qsTr("☰") : qsTr("◀")
                font.pixelSize: 16
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                color: collapseBtn.hovered ? root.themeManager.textPrimary
                                           : root.themeManager.textSecondary
            }
            background: Rectangle {
                radius: root.themeManager.radiusMedium
                color: collapseBtn.hovered ? root.themeManager.surfaceHover : "transparent"
            }
            onClicked: root.toggleCollapsedRequested()
        }

        // 现代图标轨按钮：选中态左侧 3px 强调条 + 圆角胶囊背景
        component RailBtn: Button {
            id: railBtn
            property bool active: false
            property string glyph: ""
            property string caption: ""
            implicitHeight: root.collapsed ? 48 : 52
            Layout.fillWidth: true
            padding: 0
            hoverEnabled: true
            font.pixelSize: 13

            ToolTip.visible: hovered && root.collapsed
            ToolTip.text: railBtn.caption

            contentItem: ColumnLayout {
                spacing: 2
                Text {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: railBtn.glyph
                    font.pixelSize: 20
                    color: {
                        if (railBtn.active) return root.themeManager.accent
                        if (railBtn.hovered) return root.themeManager.textPrimary
                        return root.themeManager.textSecondary
                    }
                }
                Text {
                    Layout.fillWidth: true
                    visible: !root.collapsed
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    text: railBtn.caption
                    font: railBtn.font
                    color: {
                        if (railBtn.active) return root.themeManager.accent
                        if (railBtn.hovered) return root.themeManager.textPrimary
                        return root.themeManager.textSecondary
                    }
                }
            }
            background: Rectangle {
                radius: root.themeManager.radiusMedium
                color: {
                    if (railBtn.active) return root.themeManager.surfaceHover
                    if (railBtn.hovered) return Qt.rgba(root.themeManager.textPrimary.r,
                                                       root.themeManager.textPrimary.g,
                                                       root.themeManager.textPrimary.b, 0.06)
                    return "transparent"
                }
                // 选中强调条：左侧 3px 品牌色竖条
                Rectangle {
                    visible: railBtn.active
                    width: 3
                    anchors.left: parent.left
                    anchors.leftMargin: 4
                    anchors.top: parent.top
                    anchors.topMargin: 10
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 10
                    radius: 1.5
                    color: root.themeManager.accent
                }
            }
        }

        RailBtn {
            objectName: "railCrackButton"
            glyph: "⚡"
            caption: qsTr("跑包")
            active: root.currentIndex === 0
            onClicked: root.indexRequested(0)
        }
        RailBtn {
            objectName: "railGuessButton"
            glyph: "🔮"
            caption: qsTr("猜密码")
            active: root.currentIndex === 1
            onClicked: root.indexRequested(1)
        }
        RailBtn {
            objectName: "railToolButton"
            glyph: "🧰"
            caption: qsTr("工具")
            active: root.currentIndex === 2
            onClicked: root.indexRequested(2)
        }

        Item { Layout.fillHeight: true }
    }
}
