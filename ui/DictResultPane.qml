pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// 字典工具右列复用组件（PLAN-DICT-TOOLS-PHASE2 §4.2）：
// TabBar（选项 / 结果预览 / 日志）+ StackLayout + 各页独立滚动。
// 选项页内容由调用方以子项形式注入（default property alias），结果与日志由属性驱动。
// SectionSubTitle / TabBtn 在本文件内重写一份（DedupPanel.qml 一行不改）。
ColumnLayout {
    id: root
    required property var themeManager
    property var results: []
    property var logModel
    property string emptyResultHint: qsTr("暂无结果")
    property var statusColorFn: function (st) { return root.themeManager.textSecondary }
    // 结果表上方的固定说明行（合并页放「合并输出 → 路径」）
    property string resultsHeaderNote: ""
    // 表尾合计行（计划 §4.2 resultsTotal）：调用方在 resultsReady 里拼好传入，
    // 为空则不显示；各面板共用同一格式「合计：总行 X / 保留 Y / 剔除 Z」。
    property string resultsTotal: ""
    property string resultNoteObjectName: ""
    // 对象名前缀：filter / merge / split（见 PLAN §4.6）
    property string namePrefix: "rp"
    property string logTitleText: qsTr("日志")
    property string resultTitleText: qsTr("结果摘要")

    default property alias optionContent: optColumn.data

    component SectionSubTitle: Label {
        font.bold: true
        font.pixelSize: 12
        color: root.themeManager.textSecondary
    }

    // 现代化胶囊分段控件（对照 DedupPanel 右列 TabBtn 几何）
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

    // 拆分结果按分片逐行：分片名含 _partNNN（数字后缀）时显示分片名，否则显示源文件名
    function displayName(m) {
        if (!m)
            return ""
        const out = m.outputPath || ""
        if (/_part\d+/.test(String(out)))
            return String(out).split(/[\\/]/).pop()
        const src = m.sourcePath || ""
        return String(src).split(/[\\/]/).pop()
    }

    function tipText(m) {
        if (!m)
            return ""
        return (m.sourcePath || "") + " → " + (m.outputPath || "")
    }

    TabBar {
        id: rightTabBar
        objectName: root.namePrefix + "TabBar"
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

        TabBtn { objectName: root.namePrefix + "OptTab"; text: qsTr("选项") }
        TabBtn { objectName: root.namePrefix + "ResultTab"; text: qsTr("结果预览") }
        TabBtn { objectName: root.namePrefix + "LogTab"; text: qsTr("日志") }
    }

    StackLayout {
        id: rightStack
        objectName: root.namePrefix + "Stack"
        Layout.fillWidth: true
        Layout.fillHeight: true
        currentIndex: rightTabBar.currentIndex

        // ── 页 0：选项（调用方注入，超高时页内滚动）──
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Flickable {
                id: optScroll
                objectName: root.namePrefix + "OptScroll"
                anchors.fill: parent
                contentHeight: optColumn.implicitHeight
                contentWidth: width
                clip: true
                ScrollBar.vertical: ScrollBar {
                    parent: optScroll.parent
                    anchors.top: optScroll.top
                    anchors.bottom: optScroll.bottom
                    anchors.left: optScroll.right
                    width: 8
                    policy: ScrollBar.AsNeeded
                }
                ColumnLayout {
                    id: optColumn
                    objectName: root.namePrefix + "OptColumn"
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    spacing: 12
                }
            }
        }

        // ── 页 1：结果预览 ──
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8
            SectionSubTitle { text: root.resultTitleText }
            Label {
                objectName: root.resultNoteObjectName !== "" ? root.resultNoteObjectName : root.namePrefix + "ResultNoteLabel"
                Layout.fillWidth: true
                visible: root.resultsHeaderNote !== ""
                text: root.resultsHeaderNote
                font.pixelSize: 11
                color: root.themeManager.textSecondary
                elide: Text.ElideMiddle
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Label {
                    text: qsTr("文件")
                    font.bold: true
                    font.pixelSize: 11
                    color: root.themeManager.textSecondary
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }
                Label {
                    text: qsTr("总行/保留/剔除")
                    font.bold: true
                    font.pixelSize: 11
                    color: root.themeManager.textSecondary
                    Layout.preferredWidth: 110
                    horizontalAlignment: Text.AlignRight
                    elide: Text.ElideRight
                }
                Label {
                    text: qsTr("状态")
                    font.bold: true
                    font.pixelSize: 11
                    color: root.themeManager.textSecondary
                    Layout.preferredWidth: 80
                    horizontalAlignment: Text.AlignRight
                }
            }
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 60
                ListView {
                    id: resultView
                    objectName: root.namePrefix + "ResultListView"
                    anchors.fill: parent
                    clip: true
                    model: root.results
                    spacing: 2
                    ScrollBar.vertical: ScrollBar {
                        parent: resultView.parent
                        anchors.top: resultView.top
                        anchors.bottom: resultView.bottom
                        anchors.left: resultView.right
                        width: 8
                        policy: ScrollBar.AsNeeded
                    }
                    delegate: Rectangle {
                        required property int index
                        required property var modelData
                        width: ListView.view.width
                        height: 30
                        radius: 4
                        color: index % 2 === 0 ? root.themeManager.rowEven : root.themeManager.rowOdd
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            spacing: 8
                            Label {
                                text: root.displayName(modelData)
                                Layout.fillWidth: true
                                elide: Text.ElideMiddle
                                font.pixelSize: 11
                                color: root.themeManager.textPrimary
                                ToolTip.text: root.tipText(modelData)
                                ToolTip.visible: resNameHover.hovered && root.tipText(modelData).length > 3
                                ToolTip.delay: 500
                                HoverHandler { id: resNameHover }
                            }
                            Label {
                                text: qsTr("%1/%2/%3").arg(modelData.total || 0).arg(modelData.kept || 0).arg(modelData.removed || 0)
                                font.pixelSize: 11
                                color: root.themeManager.textSecondary
                                Layout.preferredWidth: 110
                                horizontalAlignment: Text.AlignRight
                                elide: Text.ElideRight
                            }
                            Label {
                                text: modelData.status || ""
                                font.pixelSize: 11
                                color: root.statusColorFn(modelData.status)
                                Layout.preferredWidth: 80
                                horizontalAlignment: Text.AlignRight
                                elide: Text.ElideRight
                            }
                        }
                    }
                    Label {
                        anchors.centerIn: parent
                        text: root.emptyResultHint
                        color: root.themeManager.textDisabled
                        font.pixelSize: 11
                        visible: resultView.count === 0
                    }
                }
            }
            Label {
                objectName: root.namePrefix + "ResultTotalLabel"
                Layout.fillWidth: true
                visible: root.resultsTotal !== ""
                text: root.resultsTotal
                font.pixelSize: 11
                font.bold: true
                color: root.themeManager.textSecondary
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideRight
            }
        }

        // ── 页 2：日志 ──
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8
            SectionSubTitle {
                objectName: root.namePrefix + "LogTitle"
                text: root.logTitleText
            }
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 60
                ListView {
                    id: logView
                    objectName: root.namePrefix + "LogView"
                    anchors.fill: parent
                    clip: true
                    model: root.logModel
                    spacing: 0
                    ScrollBar.vertical: ScrollBar {
                        parent: logView.parent
                        anchors.top: logView.top
                        anchors.bottom: logView.bottom
                        anchors.left: logView.right
                        width: 8
                        policy: ScrollBar.AsNeeded
                    }
                    property bool followingTail: true
                    property bool _followScheduled: false
                    function scheduleFollow() {
                        if (!logView.followingTail || logView._followScheduled)
                            return
                        logView._followScheduled = true
                        Qt.callLater(function () {
                            logView._followScheduled = false
                            if (logView.followingTail)
                                logView.positionViewAtEnd()
                        })
                    }
                    Connections {
                        target: root.logModel
                        ignoreUnknownSignals: true
                        function onRowsInserted() { logView.scheduleFollow() }
                    }
                    Connections {
                        target: logView
                        function onContentHeightChanged() { logView.scheduleFollow() }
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
                        logView.positionViewAtEnd()
                    })
                    delegate: Label {
                        required property var model
                        width: ListView.view.width
                        text: (model.time ? model.time + " " : "") + (model.text || "")
                        font.pixelSize: 11
                        font.family: root.themeManager.monoFont
                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                        color: {
                            if (model.level === 1) return root.themeManager.success
                            if (model.level === 2) return root.themeManager.warning
                            if (model.level === 3) return root.themeManager.error
                            return root.themeManager.textPrimary
                        }
                    }
                    Label {
                        anchors.centerIn: parent
                        text: qsTr("暂无日志")
                        color: root.themeManager.textDisabled
                        font.pixelSize: 11
                        visible: logView.count === 0
                    }
                }
            }
        }
    }
}
