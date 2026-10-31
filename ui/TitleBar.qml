import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// 无边框窗口自绘标题栏：最左侧程序图标 + 菜单（放标题栏上）+ 居中标题 + 右侧窗口按钮。
// 现代化风格：菜单为透明胶囊 hover 项、标题居中加粗、窗口按钮悬停高亮（关闭为红色）。
//
// 尺寸刻意压薄（高 34、字号 12）：旧版 40px 的标题栏比下方内容高出一截、显得笨重，
// 34px 接近系统原生标题栏高度，菜单/图标/按钮同步缩到 12px 一档，整体才协调。
// 顶部两角的圆角由 Main.qml 的 windowSurface 裁出来，这里画方角即可。
//
// 职责边界：拖拽 / 双击缩放 / 最小化 / 最大化 / 关闭直接操作 `window`；
// 跑包等业务一律经信号外抛，由 Main.qml 接到已有模型/对话框/AppConfig 上。
// `running` 为 true 时与跑包冲突的菜单项置灰；`themeMode` 由外部 AppConfig.themeMode
// 驱动（只读传入，切换经 themeModeRequested 回调，避免组件直写全局配置难测）。
Rectangle {
    id: root

    required property var themeManager
    // Main.qml 的 ApplicationWindow（需要 Window 上的 startSystemMove/showMaximized 等）。
    // 用 var 而非 Window 类型：Qt 6 里 QtQuick 已含 Window 类型，无需另导 QtQuick.Window。
    required property var window
    property string windowTitle: ""
    property bool running: false
    property int themeMode: 0
    property int themeColor: 0
    property int fontSizeDelta: 0
    property real uiScale: 1.0

    signal addHandshakeRequested()
    signal addHandshakeFolderRequested()
    signal addDictRequested()
    signal selectAllRequested()
    signal clearLogRequested()
    signal themeModeRequested(int mode)
    signal themeColorRequested(int colorIndex)
    signal fontSizeDeltaRequested(int delta)
    signal uiScaleRequested(real scale)
    signal openThemeSettingsRequested()
    signal openChangelogRequested()
    signal openAboutRequested()

    implicitHeight: 34
    color: themeManager.surfaceAlt

    // 顶部两角必须自己画圆角，不能指望外层 windowSurface 的 clip：
    // Qt Quick 的 Item.clip 只按**矩形**边界裁剪，不理会父 Rectangle 的 radius
    // （实测：clip 开着但标题栏顶部两角仍是方的，把容器的圆角盖成方角）。
    // 所以这里显式指定顶部圆角；最大化时归零，避免屏幕四角出现缺口。
    readonly property int cornerRadius: root.window.visibility === Window.Maximized
                                        ? 0 : Math.max(0, themeManager.radiusLarge - 1)
    topLeftRadius: cornerRadius
    topRightRadius: cornerRadius

    function toggleMaximized() {
        // 必须用 Window.Maximized（=4）：QML 的 Qt 命名空间里那个 Qt.WindowMaximized
        // 是别的枚举（实测值 2），拿它比 visibility 永远不成立 —— 最大化后按钮不会变「还原」。
        if (root.window.visibility === Window.Maximized)
            root.window.showNormal()
        else
            root.window.showMaximized()
    }

    // ── 拖拽层（最底层：菜单/按钮在上层先收事件，空白处落到这里拖窗口）──
    MouseArea {
        id: dragArea
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton
        onPressed: (mouse) => {
            if (mouse.button === Qt.LeftButton)
                root.window.startSystemMove()
        }
        onDoubleClicked: root.toggleMaximized()
    }

    // ── 左：程序图标 + 菜单 ──
    RowLayout {
        id: leftRow
        anchors.left: parent.left
        anchors.leftMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2

        Image {
            objectName: "appIcon"
            // 必须写 qrc: 前缀，不能写 :/app.ico —— QML 的相对 URL 以「本文件所在目录」
            // 为基准解析，QML 文件从磁盘加载时 :/app.ico 会被当成相对路径
            // （实测解析成 file:///<目录>/:/app.ico，Image.status 恒为 Null、图标空白）；
            // qrc: 形式则稳定命中 qt_add_resources 注册的 :/app.ico。
            source: "qrc:/app.ico"
            sourceSize.width: 18
            sourceSize.height: 18
            Layout.preferredWidth: 18
            Layout.preferredHeight: 18
            smooth: true
            Layout.alignment: Qt.AlignVCenter
        }

        MenuBar {
            id: menuBar
            objectName: "titleMenuBar"
            Layout.alignment: Qt.AlignVCenter
            background: Item {}

            // 透明胶囊菜单项：默认次级文本色，悬停/展开时品牌底 + 主文本色
            delegate: MenuBarItem {
                id: menuBarItem
                implicitHeight: 24
                contentItem: Text {
                    text: menuBarItem.text
                    font.pixelSize: root.themeManager.fontSize(12)
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    color: {
                        if (!menuBarItem.enabled) return root.themeManager.textDisabled
                        if (menuBarItem.highlighted) return root.themeManager.textPrimary
                        return root.themeManager.textSecondary
                    }
                }
                background: Rectangle {
                    radius: root.themeManager.radiusSmall
                    color: menuBarItem.highlighted ? root.themeManager.surfaceHover : "transparent"
                }
            }

            Menu {
                title: qsTr("文件")
                Action {
                    objectName: "addHandshakeAction"
                    text: qsTr("添加握手包文件…")
                    shortcut: "Ctrl+O"
                    enabled: !root.running
                    onTriggered: root.addHandshakeRequested()
                }
                Action {
                    objectName: "addHandshakeFolderAction"
                    text: qsTr("添加握手包文件夹…")
                    shortcut: "Ctrl+Shift+O"
                    enabled: !root.running
                    onTriggered: root.addHandshakeFolderRequested()
                }
                Action {
                    objectName: "addDictAction"
                    text: qsTr("添加字典")
                    shortcut: "Ctrl+D"
                    enabled: !root.running
                    onTriggered: root.addDictRequested()
                }
                MenuSeparator {}
                Action {
                    objectName: "quitAction"
                    text: qsTr("退出")
                    onTriggered: root.window.close()
                }
            }
            Menu {
                title: qsTr("编辑")
                Action {
                    objectName: "selectAllAction"
                    text: qsTr("全选握手包")
                    enabled: !root.running
                    onTriggered: root.selectAllRequested()
                }
                Action {
                    objectName: "clearLogAction"
                    text: qsTr("清空日志")
                    shortcut: "Ctrl+L"
                    onTriggered: root.clearLogRequested()
                }
            }
            Menu {
                title: qsTr("视图")
                Menu {
                    title: qsTr("主题模式")
                    Action {
                        objectName: "themeFollowAction"
                        text: qsTr("跟随系统")
                        checkable: true
                        checked: root.themeMode === 0
                        onTriggered: root.themeModeRequested(0)
                    }
                    Action {
                        objectName: "themeLightAction"
                        text: qsTr("亮色")
                        checkable: true
                        checked: root.themeMode === 1
                        onTriggered: root.themeModeRequested(1)
                    }
                    Action {
                        objectName: "themeDarkAction"
                        text: qsTr("暗色")
                        checkable: true
                        checked: root.themeMode === 2
                        onTriggered: root.themeModeRequested(2)
                    }
                }
                Menu {
                    title: qsTr("主题颜色")
                    Action {
                        objectName: "themeColorBlueAction"
                        text: qsTr("极光蓝 (默认)")
                        checkable: true
                        checked: root.themeColor === 0
                        onTriggered: root.themeColorRequested(0)
                    }
                    Action {
                        objectName: "themeColorIrisAction"
                        text: qsTr("经典紫")
                        checkable: true
                        checked: root.themeColor === 1
                        onTriggered: root.themeColorRequested(1)
                    }
                    Action {
                        objectName: "themeColorGreenAction"
                        text: qsTr("翡翠绿")
                        checkable: true
                        checked: root.themeColor === 2
                        onTriggered: root.themeColorRequested(2)
                    }
                    Action {
                        objectName: "themeColorOrangeAction"
                        text: qsTr("活力橙")
                        checkable: true
                        checked: root.themeColor === 3
                        onTriggered: root.themeColorRequested(3)
                    }
                    Action {
                        objectName: "themeColorRoseAction"
                        text: qsTr("胭脂红")
                        checkable: true
                        checked: root.themeColor === 4
                        onTriggered: root.themeColorRequested(4)
                    }
                    Action {
                        objectName: "themeColorTealAction"
                        text: qsTr("极客青")
                        checkable: true
                        checked: root.themeColor === 5
                        onTriggered: root.themeColorRequested(5)
                    }
                    Action {
                        objectName: "themeColorGoldAction"
                        text: qsTr("琥珀金")
                        checkable: true
                        checked: root.themeColor === 6
                        onTriggered: root.themeColorRequested(6)
                    }
                }
                MenuSeparator {}
                Menu {
                    title: qsTr("字体大小")
                    Action {
                        objectName: "fontTinyAction"
                        text: qsTr("极小 (-2px)")
                        checkable: true
                        checked: root.fontSizeDelta === -2
                        onTriggered: root.fontSizeDeltaRequested(-2)
                    }
                    Action {
                        objectName: "fontSmallAction"
                        text: qsTr("较小 (-1px)")
                        checkable: true
                        checked: root.fontSizeDelta === -1
                        onTriggered: root.fontSizeDeltaRequested(-1)
                    }
                    Action {
                        objectName: "fontNormalAction"
                        text: qsTr("标准 (默认)")
                        checkable: true
                        checked: root.fontSizeDelta === 0
                        onTriggered: root.fontSizeDeltaRequested(0)
                    }
                    Action {
                        objectName: "fontMediumAction"
                        text: qsTr("较大 (+1px)")
                        checkable: true
                        checked: root.fontSizeDelta === 1
                        onTriggered: root.fontSizeDeltaRequested(1)
                    }
                    Action {
                        objectName: "fontLargeAction"
                        text: qsTr("特大 (+2px)")
                        checkable: true
                        checked: root.fontSizeDelta === 2
                        onTriggered: root.fontSizeDeltaRequested(2)
                    }
                    Action {
                        objectName: "fontHugeAction"
                        text: qsTr("超大 (+3px)")
                        checkable: true
                        checked: root.fontSizeDelta === 3
                        onTriggered: root.fontSizeDeltaRequested(3)
                    }
                }
                Menu {
                    title: qsTr("界面缩放")
                    Action {
                        objectName: "scale80Action"
                        text: qsTr("80%")
                        checkable: true
                        checked: Math.abs(root.uiScale - 0.8) < 0.01
                        onTriggered: root.uiScaleRequested(0.8)
                    }
                    Action {
                        objectName: "scale90Action"
                        text: qsTr("90%")
                        checkable: true
                        checked: Math.abs(root.uiScale - 0.9) < 0.01
                        onTriggered: root.uiScaleRequested(0.9)
                    }
                    Action {
                        objectName: "scale100Action"
                        text: qsTr("100% (默认)")
                        checkable: true
                        checked: Math.abs(root.uiScale - 1.0) < 0.01
                        onTriggered: root.uiScaleRequested(1.0)
                    }
                    Action {
                        objectName: "scale110Action"
                        text: qsTr("110%")
                        checkable: true
                        checked: Math.abs(root.uiScale - 1.1) < 0.01
                        onTriggered: root.uiScaleRequested(1.1)
                    }
                    Action {
                        objectName: "scale125Action"
                        text: qsTr("125%")
                        checkable: true
                        checked: Math.abs(root.uiScale - 1.25) < 0.01
                        onTriggered: root.uiScaleRequested(1.25)
                    }
                    Action {
                        objectName: "scale150Action"
                        text: qsTr("150%")
                        checkable: true
                        checked: Math.abs(root.uiScale - 1.5) < 0.01
                        onTriggered: root.uiScaleRequested(1.5)
                    }
                    Action {
                        objectName: "scale175Action"
                        text: qsTr("175%")
                        checkable: true
                        checked: Math.abs(root.uiScale - 1.75) < 0.01
                        onTriggered: root.uiScaleRequested(1.75)
                    }
                    Action {
                        objectName: "scale200Action"
                        text: qsTr("200%")
                        checkable: true
                        checked: Math.abs(root.uiScale - 2.0) < 0.01
                        onTriggered: root.uiScaleRequested(2.0)
                    }
                    MenuSeparator {}
                    Action {
                        objectName: "zoomInAction"
                        text: qsTr("放大 (Ctrl++)")
                        shortcut: "Ctrl+="
                        onTriggered: root.themeManager.zoomIn()
                    }
                    Action {
                        objectName: "zoomOutAction"
                        text: qsTr("缩小 (Ctrl+-)")
                        shortcut: "Ctrl+-"
                        onTriggered: root.themeManager.zoomOut()
                    }
                    Action {
                        objectName: "resetZoomAction"
                        text: qsTr("重置缩放 (Ctrl+0)")
                        shortcut: "Ctrl+0"
                        onTriggered: root.themeManager.resetZoom()
                    }
                }
                MenuSeparator {}
                Action {
                    objectName: "openThemeSettingsAction"
                    text: qsTr("显示与主题设置…")
                    onTriggered: root.openThemeSettingsRequested()
                }
            }
            Menu {
                title: qsTr("帮助")
                Action {
                    objectName: "changelogMenuAction"
                    text: qsTr("更新日志")
                    onTriggered: root.openChangelogRequested()
                }
                MenuSeparator {}
                Action {
                    objectName: "aboutAction"
                    text: qsTr("关于")
                    onTriggered: root.openAboutRequested()
                }
            }
        }
    }

    // ── 中：居中标题（锚定中心，不随左右宽度差偏移；超长省略）──
    Text {
        objectName: "titleLabel"
        anchors.centerIn: parent
        width: Math.min(implicitWidth, Math.max(0, parent.width - leftRow.width - rightRow.width - 40))
        text: root.windowTitle
        font.pixelSize: root.themeManager.fontSize(12)
        font.bold: true
        color: root.themeManager.textPrimary
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    // ── 右：窗口按钮 ──
    RowLayout {
        id: rightRow
        objectName: "windowButtonRow"
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        spacing: 0

        component WinBtn: Button {
            id: winBtn
            property string glyph: ""
            property color hoverColor: root.themeManager.surfaceHover
            property color hoverText: root.themeManager.textPrimary
            implicitWidth: 40
            implicitHeight: 28
            padding: 0
            hoverEnabled: true
            contentItem: Text {
                text: winBtn.glyph
                font.pixelSize: root.themeManager.fontSize(12)
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                color: winBtn.hovered ? winBtn.hoverText : root.themeManager.textSecondary
            }
            background: Rectangle {
                color: winBtn.hovered ? winBtn.hoverColor : "transparent"
            }
        }

        WinBtn {
            id: themeSettingsBtn
            objectName: "themeSettingsButton"
            glyph: "🎨"
            ToolTip.visible: hovered
            ToolTip.text: qsTr("显示与主题设置")
            onClicked: root.openThemeSettingsRequested()
        }
        WinBtn {
            id: themeToggleBtn
            objectName: "themeToggleButton"
            glyph: root.themeMode === 0 ? "🖥" : (root.themeManager.isDark ? "☾" : "☀")
            ToolTip.visible: hovered
            ToolTip.text: qsTr("外观模式（点击选择）")
            onClicked: themeMenu.open()

            Menu {
                id: themeMenu
                y: themeToggleBtn.height
                Action {
                    objectName: "themeFollowMenuAction"
                    text: qsTr("🖥 跟随系统")
                    checkable: true
                    checked: root.themeMode === 0
                    onTriggered: root.themeModeRequested(0)
                }
                Action {
                    objectName: "themeLightMenuAction"
                    text: qsTr("☀ 亮色模式")
                    checkable: true
                    checked: root.themeMode === 1
                    onTriggered: root.themeModeRequested(1)
                }
                Action {
                    objectName: "themeDarkMenuAction"
                    text: qsTr("☾ 暗色模式")
                    checkable: true
                    checked: root.themeMode === 2
                    onTriggered: root.themeModeRequested(2)
                }
            }
        }
        WinBtn {
            objectName: "minimizeButton"
            glyph: "─"
            ToolTip.visible: hovered
            ToolTip.text: qsTr("最小化")
            onClicked: root.window.showMinimized()
        }
        WinBtn {
            objectName: "maximizeButton"
            glyph: root.window.visibility === Window.Maximized ? "❐" : "□"
            ToolTip.visible: hovered
            ToolTip.text: root.window.visibility === Window.Maximized ? qsTr("还原") : qsTr("最大化")
            onClicked: root.toggleMaximized()
        }
        WinBtn {
            objectName: "closeButton"
            glyph: "✕"
            hoverColor: "#E81123"
            hoverText: "#FFFFFF"
            ToolTip.visible: hovered
            ToolTip.text: qsTr("关闭")
            onClicked: root.window.close()
        }
    }
}
