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
    property real colWidthCounts: 110
    property real colWidthStatus: 80

    // ── 表头列宽调节把手组件 (HeaderResizer) ──
    component HeaderResizer: Item {
        id: resizer
        width: 8
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.rightMargin: -4
        z: 50

        property real minVal: 40
        property real maxVal: 400
        property real defaultVal: 100
        property bool invert: false
        property real currentVal: 100
        signal valueChanged(real newVal)
        signal resetDefault

        Rectangle {
            anchors.centerIn: parent
            width: resizerMouse.pressed || resizerMouse.containsMouse ? 2 : 1
            height: parent.height - 8
            radius: 1
            color: resizerMouse.pressed || resizerMouse.containsMouse ? root.themeManager.accent : root.themeManager.border
            opacity: resizerMouse.pressed || resizerMouse.containsMouse ? 1.0 : 0.35
        }

        MouseArea {
            id: resizerMouse
            anchors.fill: parent
            cursorShape: Qt.SplitHCursor
            hoverEnabled: true
            preventStealing: true

            property real startRootX: 0
            property real startWidth: 0

            onPressed: mouse => {
                let p = mapToItem(tableHeaderRect, mouse.x, mouse.y)
                startRootX = p.x
                startWidth = resizer.currentVal
            }

            onPositionChanged: mouse => {
                if (pressed) {
                    let p = mapToItem(tableHeaderRect, mouse.x, mouse.y)
                    let delta = p.x - startRootX
                    let target = resizer.invert ? (startWidth - delta) : (startWidth + delta)
                    let clamped = Math.max(resizer.minVal, Math.min(resizer.maxVal, target))
                    resizer.valueChanged(clamped)
                }
            }

            onDoubleClicked: resizer.resetDefault()
        }
    }

    default property alias optionContent: optColumn.data

    component SectionSubTitle: Label {
        font.bold: true
        font.pixelSize: root.themeManager.fontSize(12)
        color: root.themeManager.textSecondary
    }

    // 现代化胶囊分段控件（对照 DedupPanel 右列 TabBtn 几何）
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
                if (parent.checked) return root.themeManager.isDark ? Qt.lighter(root.themeManager.accent, 1.25) : root.themeManager.accent
                if (parent.hovered) return root.themeManager.textPrimary
                return root.themeManager.textSecondary
            }
        }
        background: Rectangle {
            radius: root.themeManager.radiusMedium
            color: {
                if (parent.checked) return parent.down ? (root.themeManager.isDark ? Qt.rgba(1, 1, 1, 0.12) : "#EAEAEA") : (root.themeManager.isDark ? Qt.rgba(1, 1, 1, 0.07) : "#FFFFFF")
                if (parent.down) return root.themeManager.surfaceHover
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
                anchors.rightMargin: 12
                contentHeight: optColumn.implicitHeight
                contentWidth: width
                clip: true
                ScrollBar.vertical: ScrollBar {
                    parent: optScroll.parent
                    anchors.top: optScroll.top
                    anchors.bottom: optScroll.bottom
                    anchors.left: optScroll.right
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
                font.pixelSize: root.themeManager.fontSize(11)
                color: root.themeManager.textSecondary
                elide: Text.ElideMiddle
            }
            Rectangle {
                id: tableHeaderRect
                Layout.fillWidth: true
                implicitHeight: 32
                radius: root.themeManager.radiusSmall
                color: root.themeManager.isDark ? "#201E26" : "#EDE7F1"
                border.width: 1
                border.color: Qt.rgba(root.themeManager.border.r, root.themeManager.border.g, root.themeManager.border.b, 0.45)
                clip: true

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 8

                    // Col 1: 文件
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 0
                            anchors.rightMargin: 6

                            Label {
                                Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                                text: qsTr("文件")
                                font.bold: false
                                font.pixelSize: root.themeManager.fontSize(11)
                                font.weight: Font.Medium
                                color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                            }
                        }

                        HeaderResizer {
                            invert: true
                            minVal: 70
                            maxVal: 240
                            defaultVal: 110
                            currentVal: root.colWidthCounts
                            onValueChanged: val => root.colWidthCounts = val
                            onResetDefault: root.colWidthCounts = 110
                        }
                    }

                    // Col 2: 总行/保留/剔除
                    Item {
                        Layout.preferredWidth: root.colWidthCounts
                        Layout.minimumWidth: root.colWidthCounts
                        Layout.maximumWidth: root.colWidthCounts
                        Layout.fillHeight: true
                        clip: true

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 4
                            anchors.rightMargin: 4

                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignRight
                                text: qsTr("总行/保留/剔除")
                                font.bold: false
                                font.pixelSize: root.themeManager.fontSize(11)
                                font.weight: Font.Medium
                                color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                            }
                        }

                        HeaderResizer {
                            invert: true
                            minVal: 50
                            maxVal: 180
                            defaultVal: 80
                            currentVal: root.colWidthStatus
                            onValueChanged: val => root.colWidthStatus = val
                            onResetDefault: root.colWidthStatus = 80
                        }
                    }

                    // Col 3: 状态
                    Item {
                        Layout.preferredWidth: root.colWidthStatus
                        Layout.minimumWidth: root.colWidthStatus
                        Layout.maximumWidth: root.colWidthStatus
                        Layout.fillHeight: true
                        clip: true

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 4
                            anchors.rightMargin: 0

                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignRight
                                text: qsTr("状态")
                                font.bold: false
                                font.pixelSize: root.themeManager.fontSize(11)
                                font.weight: Font.Medium
                                color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                            }
                        }
                    }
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
                    anchors.rightMargin: 12
                    clip: true
                    model: root.results
                    spacing: 2
                    ScrollBar.vertical: ScrollBar {
                        parent: resultView.parent
                        anchors.top: resultView.top
                        anchors.bottom: resultView.bottom
                        anchors.left: resultView.right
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
                                font.pixelSize: root.themeManager.fontSize(11)
                                color: root.themeManager.textPrimary
                                ToolTip.text: root.tipText(modelData)
                                ToolTip.visible: resNameHover.hovered && root.tipText(modelData).length > 3
                                ToolTip.delay: 500
                                HoverHandler { id: resNameHover }
                            }
                            Label {
                                text: qsTr("%1/%2/%3").arg(modelData.total || 0).arg(modelData.kept || 0).arg(modelData.removed || 0)
                                font.pixelSize: root.themeManager.fontSize(11)
                                color: root.themeManager.textSecondary
                                Layout.preferredWidth: root.colWidthCounts
                                Layout.minimumWidth: root.colWidthCounts
                                Layout.maximumWidth: root.colWidthCounts
                                horizontalAlignment: Text.AlignRight
                                elide: Text.ElideRight
                            }
                            Label {
                                text: modelData.status || ""
                                font.pixelSize: root.themeManager.fontSize(11)
                                color: root.statusColorFn(modelData.status)
                                Layout.preferredWidth: root.colWidthStatus
                                Layout.minimumWidth: root.colWidthStatus
                                Layout.maximumWidth: root.colWidthStatus
                                horizontalAlignment: Text.AlignRight
                                elide: Text.ElideRight
                            }
                        }
                    }
                    Label {
                        anchors.centerIn: parent
                        text: root.emptyResultHint
                        color: root.themeManager.textDisabled
                        font.pixelSize: root.themeManager.fontSize(11)
                        visible: resultView.count === 0
                    }
                }
            }
            Label {
                objectName: root.namePrefix + "ResultTotalLabel"
                Layout.fillWidth: true
                visible: root.resultsTotal !== ""
                text: root.resultsTotal
                font.pixelSize: root.themeManager.fontSize(11)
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
                    anchors.rightMargin: 12
                    clip: true
                    model: root.logModel
                    spacing: 0
                    ScrollBar.vertical: ScrollBar {
                        parent: logView.parent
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
                        font.pixelSize: root.themeManager.fontSize(11)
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
                        font.pixelSize: root.themeManager.fontSize(11)
                        visible: logView.count === 0
                    }
                }
            }
        }
    }
}
