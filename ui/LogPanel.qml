pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import WifiTools

Rectangle {
    id: root

    required property var logModel
    required property var themeManager

    // 日志等级 → 语义色（0=信息 1=成功 2=警告 3=错误）
    function levelColor(level) {
        switch (level) {
        case 1: return root.themeManager.success
        case 2: return root.themeManager.warning
        case 3: return root.themeManager.error
        default: return root.themeManager.textPrimary
        }
    }

    radius: root.themeManager.radiusLarge
    color: root.themeManager.surfaceAlt

    // 空行高度基准：与真实行采样一致（font.pixelSize 12 + padding 2），
    // 保证空行占位高度与单行日志逐像素等高
    TextEdit {
        id: rowHeightSample
        visible: false
        text: "X"
        readOnly: true
        wrapMode: TextEdit.WrapAtWordBoundaryOrAnywhere
        font.family: root.themeManager.monoFont
        font.pixelSize: root.themeManager.fontSize(12)
        padding: 2
    }
    // callLater 闭包守卫：面板销毁后（onDestruction 置 false）闭包不再触碰滚动视图
    property bool _panelAlive: true
    property int blankRowHeight: rowHeightSample.implicitHeight

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 0

        RowLayout {
            Label {
                text: qsTr("运行日志")
                font.bold: true
                font.pixelSize: root.themeManager.fontSize(14)
                color: root.themeManager.textPrimary
            }
            Item { Layout.fillWidth: true }
            Button {
                text: qsTr("复制")
                flat: true
                objectName: "copyLogButton"
                palette.buttonText: root.themeManager.textSecondary
                onClicked: root.logModel.copyAll()
                ToolTip.text: qsTr("复制全部日志到剪贴板")
                ToolTip.visible: hovered
                ToolTip.delay: 600
            }
            Button {
                text: qsTr("清空")
                flat: true
                objectName: "clearLogButton"
                palette.buttonText: root.themeManager.textSecondary
                onClicked: root.logModel.clear()
                ToolTip.text: qsTr("清空当前日志显示（不影响已落盘记录）")
                ToolTip.visible: hovered
                ToolTip.delay: 600
            }
        }

        // ListView 外包一层普通 Item：官方 ScrollBar.vertical 用 parent 重挂载
        // 到容器、anchors 挂视图右缘；AsNeeded 暂态自动隐藏（顶层 ColumnLayout
        // 是布局引擎，直接重挂进去会被 geometry 管理覆盖 anchors）
        Item {
            id: logListContainer
            Layout.fillWidth: true
            Layout.fillHeight: true

            ListView {
                id: logView
                objectName: "logListView"
                anchors.fill: parent
                anchors.rightMargin: 12
                clip: true
                spacing: 0
                model: root.logModel
                ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AlwaysOff }
                ScrollBar.vertical: ScrollBar {
                    id: logVerticalScrollBar
                    objectName: "logVerticalScrollBar"
                    parent: logListContainer
                    anchors.top: logView.top
                    anchors.bottom: logView.bottom
                    anchors.left: logView.right
                    anchors.leftMargin: 1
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

                // 是否跟随底部：用户停在真实末尾（atYEnd）时跟随，滚离即停
                property bool followingTail: true
                // 钉底调度去重：rowsInserted / contentHeightChanged 在单次布局周期会
                // 连续触发，只取最后一帧执行一次 positionViewAtEnd
                property bool _followScheduled: false

                // 新内容到达：排队到事件循环末尾（不能用同步调用——在 model 的
                // endInsertRows 信号里同步改滚动状态会破坏 ListView 的实例化/定位），
                // 且仅当用户仍停留在末尾（followingTail）时才真正钉底；闭包内不再
                // 复核 atYEnd——append 后内容长高会把 atYEnd 瞬时顶成 false，若在此
                // 复核会每次漏钉；_panelAlive 守卫销毁竞态
                function scheduleFollow() {
                    if (!logView.followingTail || logView._followScheduled)
                        return
                    logView._followScheduled = true
                    Qt.callLater(function () {
                        logView._followScheduled = false
                        if (root._panelAlive && logView.followingTail)
                            logView.positionViewAtEnd()
                    })
                }

                delegate: Item {
                    required property var model
                    width: ListView.view.width
                    // 空文本是 hashcat 输出之间的分隔空行：占位高度与其他单行一致
                    height: model.text === "" ? root.blankRowHeight : rowContents.implicitHeight

                    RowLayout {
                        id: rowContents
                        visible: model.text !== ""
                        anchors.left: parent.left
                        anchors.right: parent.right
                        // anchors.leftMargin: 8
                        // anchors.rightMargin: 8
                        spacing: 8

                        Label {
                            objectName: "logRowTime"
                            text: model.time
                            color: root.themeManager.textSecondary
                            font.family: root.themeManager.monoFont
                            font.pixelSize: root.themeManager.fontSize(12)
                            padding: 2
                        }
                        // 每条日志用只读编辑框：可逐条框选复制，长行自动换行
                        TextEdit {
                            objectName: "logRowText"
                            Layout.fillWidth: true
                            text: model.text
                            readOnly: true
                            selectByMouse: true
                            selectByKeyboard: true
                            persistentSelection: true
                            wrapMode: TextEdit.WrapAtWordBoundaryOrAnywhere
                            color: root.levelColor(model.level)
                            font.family: root.themeManager.monoFont
                            font.pixelSize: root.themeManager.fontSize(12)
                            padding: 2
                        }
                    }
                }
            }
        }
    }

    // 跟随底部策略：用户停在真实末尾（atYEnd）时才随新日志自动钉底；用户滚上去
    // 读历史时新内容到达不拖动视口。钉底经 Qt.callLater 排到事件循环末尾执行
    // （行插入/内容长高发生在 layout 周期，同步 positionViewAtEnd 会与 ListView
    // 内部实例化状态竞争）；positionViewAtEnd 由 ListView 原生结算真实末尾
    // （含多行换行、懒加载），优于手动 contentHeight - height 的钉法。
    // 三路信号分工，避免 D-QML-4 的「前删/layout 竞序把跟随态锁死为关」：
    //   - rowsInserted / contentHeightChanged → scheduleFollow（排队贴底）
    //   - contentYChanged → 结算用户滚动；但有待执行贴底（_followScheduled）时
    //     忽略，防止前删/贴底回弹的瞬时 atYEnd=false 把 followingTail 误写为关
    //   - atYEndChanged → 用户滚回底部时恢复跟随
    Connections {
        target: root.logModel
        function onRowsInserted() {
            logView.scheduleFollow()
        }
    }
    Connections {
        target: logView
        function onContentHeightChanged() {
            logView.scheduleFollow()
        }
        function onContentYChanged() {
            if (logView._followScheduled)
                return
            logView.followingTail = logView.atYEnd
        }
        function onAtYEndChanged() {
            if (logView.atYEnd)
                logView.followingTail = true
        }
    }

    Component.onCompleted: Qt.callLater(function () {
        if (root._panelAlive)
            logView.positionViewAtEnd()
    })
    // 面板销毁：置活体标志为假，拦截所有已排队的 callLater 闭包
    Component.onDestruction: root._panelAlive = false
}