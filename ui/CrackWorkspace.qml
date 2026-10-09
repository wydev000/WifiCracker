import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// 跑包工作区：原 Main.qml 里顶部 TabBar + leftStack 整块原样搬入。
// Main.qml 只负责左右版块切换，这里管跑包版块内的 5 个子页。
ColumnLayout {
    id: root

    required property var handshakeModel
    required property var wifiModel
    required property var dictionaryModel
    required property var logModel
    required property var hashcatConfig
    required property var ranModel
    required property var crackedModel
    required property var themeManager
    required property var addHandshakeDialog
    required property var addDictDialog
    property var addDictFolderDialog: null
    required property var runner
    property bool running: false
    property bool paused: false

    // 子页往 Main 冒泡的信号（Main 已有同名函数的实现，直接透传）
    signal convertMergeRequested(var files)
    signal addToRanRequested(string line)
    signal addToCrackedRequested(string line)
    signal removeFromRanRequested(string mac, string essid)
    signal removeFromCrackedRequested(string mac, string essid)
    signal exportCrackedResult(int count, string path)
    signal ranHistoryChanged()
    signal crackedHistoryChanged()
    // 底部状态栏动作往 Main 冒泡
    signal startRequested()
    signal stopRequested()
    signal pauseToggleRequested()
    signal finishRequested()
    signal openOutputRequested()

    readonly property alias crackProgress: crackProgress
    readonly property alias statusBar: statusBar
    readonly property alias currentIndex: leftTabBar.currentIndex

    spacing: 6

    TabBar {
        id: leftTabBar
        objectName: "leftTabBar"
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

        // 现代化胶囊分段控件：圆角容器 + 圆角选中胶囊 + 1px 上下留白
        component TabBtn: TabButton {
            implicitHeight: 30
            implicitWidth: 96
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

        TabBtn { text: qsTr("握手包") }
        TabBtn { text: qsTr("已跑过") }
        TabBtn { text: qsTr("字典") }
        TabBtn { text: qsTr("参数") }
        TabBtn { text: qsTr("日志") }
    }

    StackLayout {
        id: leftStack
        Layout.fillWidth: true
        Layout.fillHeight: true
        currentIndex: leftTabBar.currentIndex

        // ── 页 0: 握手包 + WIFI（进度条挂在页面底部）──
        ColumnLayout {
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 8

                HandshakePanel {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    handshakeModel: root.handshakeModel
                    themeManager: root.themeManager
                    addHandshakeDialog: root.addHandshakeDialog
                    runner: root.runner
                    running: root.running
                    onConvertMergeRequested: (files) => root.convertMergeRequested(files)
                }

                WifiPanel {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    wifiModel: root.wifiModel
                    themeManager: root.themeManager
                    running: root.running
                    onAddToRanRequested: (line) => root.addToRanRequested(line)
                    onAddToCrackedRequested: (line) => root.addToCrackedRequested(line)
                    onRemoveFromRanRequested: (mac, essid) => root.removeFromRanRequested(mac, essid)
                    onRemoveFromCrackedRequested: (mac, essid) => root.removeFromCrackedRequested(mac, essid)
                    onExportCrackedResult: (count, path) => root.exportCrackedResult(count, path)
                }
            }

            CrackProgressPanel {
                id: crackProgress
                themeManager: root.themeManager
                running: root.running
            }
        }

        // ── 页 1: 跑过/已破解 管理 ──
        RanApPanel {
            ranModel: root.ranModel
            crackedModel: root.crackedModel
            themeManager: root.themeManager
            running: root.running
            onRanHistoryChanged: root.ranHistoryChanged()
            onCrackedHistoryChanged: root.crackedHistoryChanged()
        }

        // ── 页 2: 字典管理 ──
        DictionaryPanel {
            dictionaryModel: root.dictionaryModel
            themeManager: root.themeManager
            addDictDialog: root.addDictDialog
            addDictFolderDialog: root.addDictFolderDialog
            running: root.running
        }

        // ── 页 3: 参数面板 ──
        ParametersPanel {
            hashcatConfig: root.hashcatConfig
            dictionaryModel: root.dictionaryModel
            themeManager: root.themeManager
        }

        // ── 页 4: 运行日志 ──
        LogPanel {
            logModel: root.logModel
            themeManager: root.themeManager
        }
    }

    // ── 跑包模块底部工具栏：开始/暂停/停止/完成 + 工作目录 + 状态统计 ──
    StatusBar {
        id: statusBar
        objectName: "crackStatusBar"
        Layout.fillWidth: true
        // 底边空 2px，不贴住窗口下沿。
        // 必须加在**控件**上而不是 ui/StatusBar.qml 的 background 上：background 由 Control
        // 框架按控件尺寸摆放，在 background 里留白只会压低背景、按钮照旧按全高摆 → 溢出胶囊。
        running: root.running
        paused: root.paused
        wifiModel: root.wifiModel
        themeManager: root.themeManager
        onStartRequested: root.startRequested()
        onStopRequested: root.stopRequested()
        onPauseToggleRequested: root.pauseToggleRequested()
        onFinishRequested: root.finishRequested()
        onOpenOutputRequested: root.openOutputRequested()
    }
}
