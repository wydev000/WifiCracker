import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// 跑包工作区：原 Main.qml 里顶部 TabBar + leftStack 整块原样搬入。
// Main.qml 只负责左右版块切换，这里管跑包版块内的 5 个子页。
Item {
    id: root
    Layout.fillWidth: true
    Layout.fillHeight: true

    required property var handshakeModel
    required property var wifiModel
    required property var crackTargetModel
    required property var dictionaryModel
    required property var logModel
    required property var hashcatConfig
    required property var ranModel
    required property var crackedModel
    required property var themeManager
    required property var addHandshakeDialog
    property var addHandshakeFolderDialog: null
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
    signal ranHistoryChanged
    signal crackedHistoryChanged
    // 底部状态栏动作往 Main 冒泡
    signal startRequested
    signal stopRequested
    signal pauseToggleRequested
    signal finishRequested
    signal openOutputRequested

    readonly property alias crackProgress: crackProgress
    property var statusBar: QtObject {
        property string statusText: ""
    }
    readonly property alias restTimer: restTimerController

    // ── 定时休息控制器 ──
    RestTimerController {
        id: restTimerController
        enabled: AppConfig.restTimerEnabled
        workMinutes: AppConfig.restWorkMinutes
        restMinutes: AppConfig.restRestMinutes
        running: root.running
        paused: root.paused
        onRequestPause: p => {
            if (root.paused !== p) {
                root.pauseToggleRequested();
            }
        }
        onLogMessage: line => {
            root.logModel.append(line, 0);
        }
    }

    // 右栏宽度（支持拖拽调节，默认 260，限制在 220 ~ 380 之间）
    property real rightPaneWidth: 300

    // ── 顶部：标签栏（横贯全宽，顶置舒展，绝不被右侧卡片挤走）──
    TabBar {
        id: leftTabBar
        objectName: "leftTabBar"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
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

        TabBtn {
            text: qsTr("握手包")
        }
        TabBtn {
            text: qsTr("已跑过")
        }
        TabBtn {
            text: qsTr("字典")
        }
        TabBtn {
            text: qsTr("参数")
        }
        TabBtn {
            text: qsTr("日志")
        }
    }

    component TabBtn: TabButton {
        implicitHeight: 30
        implicitWidth: 96
        padding: 0
        hoverEnabled: true
        font.pixelSize: root.themeManager.fontSize(13)

        contentItem: Text {
            text: parent.text
            font: parent.font


            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            color: {
                if (parent.checked)
                    return root.themeManager.isDark ? Qt.lighter(root.themeManager.accent, 1.25) : root.themeManager.accent;
                if (parent.hovered)
                    return root.themeManager.textPrimary;
                return root.themeManager.textSecondary;
            }
        }
        background: Rectangle {
            radius: root.themeManager.radiusMedium
            color: {
                if (parent.checked)
                    return parent.down ? (root.themeManager.isDark ? Qt.rgba(1, 1, 1, 0.12) : "#EAEAEA")
                                       : (root.themeManager.isDark ? Qt.rgba(1, 1, 1, 0.07) : "#FFFFFF");
                if (parent.down)
                    return root.themeManager.surfaceHover;
                if (parent.hovered)
                    return Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.06);
                return "transparent";
            }
        }
    }

    // ── TabBar 下方主内容区：左右分栏垂直充满到底边 ──
    Item {
        id: mainContentArea
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: leftTabBar.bottom
        anchors.topMargin: 6
        anchors.bottom: parent.bottom

        // ── 右栏：所有卡片在 TabBar 下方垂直充满 ──
        Item {
            id: rightOptionPane
            objectName: "crackRightOptionPane"
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: root.rightPaneWidth
            visible: leftTabBar.currentIndex === 0

            Flickable {
                anchors.fill: parent
                contentHeight: Math.max(parent.height, optionCardsColumn.implicitHeight)
                clip: true
                ScrollBar.vertical: ScrollBar {
                    width: 12
                    contentItem: Rectangle {
                        implicitWidth: 10
                        radius: 5
                        color: parent.pressed ? (parent.palette.highlight || "#00639B")
                        : (parent.hovered ? parent.palette.text : parent.palette.mid)
                        opacity: {
                            if (parent.policy === ScrollBar.AlwaysOff || parent.size >= 1.0)
                            return 0.0;
                            if (parent.pressed)
                            return 0.9;
                            if (parent.hovered)
                            return 0.75;
                            if (parent.active)
                            return 0.6;
                            return 0.0;
                    }
                    Behavior on opacity { NumberAnimation { duration: 150 } }
                    Behavior on color { ColorAnimation { duration: 150 } }
                    }
                    policy: ScrollBar.AsNeeded
                }

                ColumnLayout {
                    id: optionCardsColumn
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: Math.max(parent.height, implicitHeight)
                    spacing: 8

                    // ── 卡片 0: 目标统计卡片（紧凑单行指标，不占用多余垂直空间）──
                    CrackStatsCard {
                        id: statsCard
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        themeManager: root.themeManager
                        targetModel: root.crackTargetModel
                    }

                    // ── 下方对齐卡片 1: 显示与过滤选项（4个勾选）──
                    CrackTargetOptionsCard {
                        id: targetOptionsCard
                        Layout.fillWidth: true
                        Layout.fillHeight: false
                        themeManager: root.themeManager
                        targetModel: root.crackTargetModel
                        running: root.running
                    }

                    // ── 下方对齐卡片 2: 定时休息 ──
                    CrackRestCard {
                        id: restCard
                        Layout.fillWidth: true
                        Layout.fillHeight: false
                        themeManager: root.themeManager
                        restTimer: restTimerController
                        running: root.running
                    }

                    // ── 下方对齐卡片 3: 完成后操作 ──
                    CrackPostActionCard {
                        id: postActionCard
                        Layout.fillWidth: true
                        Layout.fillHeight: false
                        themeManager: root.themeManager
                        running: root.running
                    }

                    // ── 下方对齐卡片 4: 快捷操作（开始跑包 + 导出已破解 + 打开工作目录）──
                    CrackActionsCard {
                        id: actionsCard
                        Layout.fillWidth: true
                        Layout.fillHeight: false
                        themeManager: root.themeManager
                        targetModel: root.crackTargetModel
                        running: root.running
                        paused: root.paused
                        onStartRequested: root.startRequested()
                        onStopRequested: root.stopRequested()
                        onPauseToggleRequested: root.pauseToggleRequested()
                        onFinishRequested: root.finishRequested()
                        onExportRequested: {
                            if (leftStack.children[0] && leftStack.children[0].requestExportCracked) {
                                leftStack.children[0].requestExportCracked();
                            }
                        }
                        onOpenOutputRequested: root.openOutputRequested()
                    }
                }
            }
        }

        // 分隔手柄（视觉线隐藏，保留拖拽交互）
        Item {
            id: splitHandle
            anchors.right: rightOptionPane.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 8
            visible: rightOptionPane.visible

            MouseArea {
                id: dragArea
                anchors.fill: parent
                cursorShape: Qt.SizeHorCursor
                hoverEnabled: true
                onPositionChanged: mouse => {
                    if (pressed) {
                        let mouseGlobalX = mapToItem(root, mouse.x, 0).x;
                        let newW = root.width - mouseGlobalX;
                        let maxAllowedRightW = Math.max(220, Math.min(380, mainContentArea.width - 720));
                        root.rightPaneWidth = Math.max(220, Math.min(maxAllowedRightW, newW));
                    }
                }
            }
        }

        // ── 左栏：列表视图/各子页 + 底部进度卡片（向左收窄）──
        Item {
            id: leftMainPane
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.right: rightOptionPane.visible ? splitHandle.left : parent.right

            // ── 视图底部卡片: 进度面板（向左收窄，钉在左栏最底边）──
            CrackProgressPanel {
                id: crackProgress
                objectName: "crackProgress"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                themeManager: root.themeManager
                running: root.running
            }

            // ── 各子页（撑满上方全部剩余高度）──
            StackLayout {
                id: leftStack
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: crackProgress.top
                anchors.bottomMargin: 8
                currentIndex: leftTabBar.currentIndex

                // ── 页 0: 跑包目标多列表格 ──
                CrackTargetTable {
                    id: crackTargetTable
                    objectName: "crackTargetTable"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    targetModel: root.crackTargetModel
                    themeManager: root.themeManager
                    addHandshakeDialog: root.addHandshakeDialog
                    addHandshakeFolderDialog: root.addHandshakeFolderDialog
                    running: root.running
                    onConvertMergeRequested: files => {
                        if (root.handshakeModel)
                            root.handshakeModel.addFiles(files);
                        root.convertMergeRequested(files);
                    }
                    onAddToRanRequested: line => root.addToRanRequested(line)
                    onAddToCrackedRequested: line => root.addToCrackedRequested(line)
                    onRemoveFromRanRequested: (mac, essid) => root.removeFromRanRequested(mac, essid)
                    onRemoveFromCrackedRequested: (mac, essid) => root.removeFromCrackedRequested(mac, essid)
                    onExportCrackedResult: (count, path) => root.exportCrackedResult(count, path)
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
        }
    }
}
