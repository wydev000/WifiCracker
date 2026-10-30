pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import WifiTools

// 可复用列表卡：标题行（左标题 + 右 [+ 文件] [+ 目录] [清空]）+ 表头 + ListView（行高 28）。
// 行：ModernCheck + 文件名（ElideMiddle、目录带 📁 文件夹标记）+ 大小 + 行内 ✕。
// 语义色沿用 DictionaryPanel（unreadable→warning，其余异常→error）与 Tooltip 原因文案。
// 可见性变化时 refreshExists()；running 时禁用全部交互。
// 所有可交互元素带 objectName（namePrefix + "AddFileButton" 等）供测试定位。
ColumnLayout {
    id: root
    required property var themeManager
    required property var model
    property string title: ""
    property string namePrefix: "dict"
    property bool showCheck: true
    property bool showSize: true
    property real colWidthSize: 90
    property string emptyHint: qsTr("尚未添加文件或目录")
    property bool running: false

    // ── 表头列宽调节把手组件 (HeaderResizer) ──
    component HeaderResizer: Item {
        id: resizer
        width: 8
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.rightMargin: -4
        z: 50

        property real minVal: 50
        property real maxVal: 260
        property real defaultVal: 90
        property bool invert: true
        property real currentVal: 90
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

    signal addFile()
    signal addDir()
    signal clearAll()
    signal removeAt(int idx)

    // 大小列格式化：B / KB / MB / GB（目录由调用处先判 isDir，不进这里）
    function formatSize(bytes) {
        if (bytes < 1024)
            return qsTr("%1 B").arg(bytes)
        const kb = bytes / 1024
        if (kb < 1024)
            return kb.toFixed(1) + " KB"
        const mb = kb / 1024
        if (mb < 1024)
            return mb.toFixed(1) + " MB"
        return (mb / 1024).toFixed(1) + " GB"
    }

    // 切到前台时重探一遍可用性：添加时写下的状态只是那一刻的快照。
    // 跑去重中不探：引擎正持着文件句柄，可能被误判成「不可读」。
    onVisibleChanged: {
        if (visible && !root.running && root.model && root.model.refreshExists)
            root.model.refreshExists()
    }

    // 标题行：左标题 + 右操作按钮（靠右）
    RowLayout {
        id: toolbar
        Layout.fillWidth: true
        Layout.preferredHeight: 26
        Layout.maximumHeight: 26
        Layout.minimumHeight: 26
        spacing: 4

        Label {
            text: root.title
            font.bold: true
            font.pixelSize: root.themeManager.fontSize(14)
            color: root.themeManager.textPrimary
            elide: Text.ElideRight
            visible: root.title !== ""
        }
        Item { Layout.fillWidth: true }
        Button {
            objectName: root.namePrefix + "AddFileButton"
            text: qsTr("+ 文件")
            flat: true
            font.pixelSize: root.themeManager.fontSize(11)
            implicitWidth: 44
            implicitHeight: 20
            leftPadding: 2
            rightPadding: 2
            Layout.fillHeight: true
            enabled: !root.running
            ToolTip.text: qsTr("添加字典文件")
            ToolTip.visible: hovered
            ToolTip.delay: 600
            onClicked: root.addFile()
        }
        Button {
            objectName: root.namePrefix + "AddDirButton"
            text: qsTr("+ 目录")
            flat: true
            font.pixelSize: root.themeManager.fontSize(11)
            implicitWidth: 44
            implicitHeight: 20
            leftPadding: 2
            rightPadding: 2
            Layout.fillHeight: true
            enabled: !root.running
            ToolTip.text: qsTr("添加整个目录（按选项递归与扩展名过滤）")
            ToolTip.visible: hovered
            ToolTip.delay: 600
            onClicked: root.addDir()
        }
        Button {
            objectName: root.namePrefix + "ClearButton"
            text: qsTr("清空")
            flat: true
            font.pixelSize: root.themeManager.fontSize(11)
            implicitWidth: 40
            implicitHeight: 20
            leftPadding: 2
            rightPadding: 2
            Layout.fillHeight: true
            // 用 ListView.count（NOTIFY 属性）而非 model.rowCount() 函数调用：
            // 后者无变更通知，绑定只求值一次，增删行后按钮状态永远不刷新。
            enabled: !root.running && listView.count > 0
            ToolTip.text: qsTr("清空本列表")
            ToolTip.visible: hovered
            ToolTip.delay: 600
            onClicked: root.clearAll()
        }
    }

    // ── 表头：固定在列表上方，不随内容滚动（包过滤风格，支持列宽调节） ──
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

            // 勾选列
            Item {
                Layout.preferredWidth: 24
                Layout.fillHeight: true
                visible: root.showCheck

                ModernCheck {
                    anchors.centerIn: parent
                    themeManager: root.themeManager
                    checked: root.model && root.model.allEnabled !== undefined ? root.model.allEnabled : false
                    enabled: !root.running && listView.count > 0
                    visible: root.model && typeof root.model.selectAll === "function"
                    onToggled: {
                        if (root.model && typeof root.model.selectAll === "function")
                            root.model.selectAll(checked)
                    }
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("全选 / 全不选字典")
                }
            }

            // 文件名列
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
                    visible: root.showSize
                    invert: true
                    minVal: 50
                    maxVal: 260
                    defaultVal: 90
                    currentVal: root.colWidthSize
                    onValueChanged: val => root.colWidthSize = val
                    onResetDefault: root.colWidthSize = 90
                }
            }

            // 大小列
            Item {
                Layout.preferredWidth: root.colWidthSize
                Layout.minimumWidth: root.colWidthSize
                Layout.maximumWidth: root.colWidthSize
                Layout.fillHeight: true
                visible: root.showSize
                clip: true

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 4
                    anchors.rightMargin: 0

                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignRight
                        text: qsTr("大小")
                        font.bold: false
                        font.pixelSize: root.themeManager.fontSize(11)
                        font.weight: Font.Medium
                        color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                    }
                }
            }

            // 删除按钮占位
            Item {
                Layout.preferredWidth: 24
                Layout.fillHeight: true
            }
        }
    }

    // 无边框：列表直接落在父卡片底色上，不再套描边容器
    Item {
        Layout.fillWidth: true
        Layout.fillHeight: true

        ListView {
            id: listView
            objectName: root.namePrefix + "ListView"
            anchors.fill: parent
            anchors.margins: 1
            anchors.rightMargin: 12
            model: root.model
            clip: true
            spacing: 2
            ScrollBar.vertical: ScrollBar {
                parent: listView.parent
                anchors.top: listView.top
                anchors.bottom: listView.bottom
                anchors.left: listView.right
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

            DropArea {
                anchors.fill: parent
                enabled: !root.running
                onEntered: (drag) => { if (drag.hasUrls) drag.accept(Qt.CopyAction) }
                onDropped: (drop) => {
                    let paths = []
                    for (const url of drop.urls)
                        paths.push(url.toString())
                    if (paths.length > 0)
                        root.model.addPaths(paths)
                }
            }

            delegate: Rectangle {
                id: fileRow
                // Bound 下 delegate 的 model/index 经 required 取用，外层
                // root.model.root.model 同名遮蔽是大坑：这里只取行级成员。
                required property var model
                required property int index
                width: ListView.view.width
                height: 28
                radius: root.themeManager.radiusSmall
                color: index % 2 === 0 ? root.themeManager.rowEven : root.themeManager.rowOdd
                // 不可用行的语义色：「存在但打不开」橙色提醒，缺失 / 路径异常红色
                readonly property color badColor: model.state === "unreadable"
                        ? root.themeManager.warning
                        : root.themeManager.error

                HoverHandler { id: rowHover }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 8
                    ModernCheck {
                        objectName: root.namePrefix + "RowCheck"
                        themeManager: root.themeManager
                        visible: root.showCheck
                        checked: model.enabled
                        enabled: !root.running
                        onCheckedChanged: root.model.setEnabled(index, checked)
                    }
                    Label {
                        text: model.isDir ? "📁 " + model.fileName : model.fileName
                        Layout.fillWidth: true
                        elide: Text.ElideMiddle
                        font.pixelSize: root.themeManager.fontSize(11)
                        color: model.state === "ok" ? root.themeManager.textPrimary
                                                   : fileRow.badColor
                        ToolTip.text: model.filePath + (model.state !== "ok" && model.reason
                                                       ? "\n" + model.reason : "")
                        // 文件名提示只在悬停文件名本身时出现：
                        // 之前用行级 rowHover，悬停大小列/删除列也会弹出路径。
                        ToolTip.visible: fileNameHover.hovered
                        ToolTip.delay: 500
                        HoverHandler { id: fileNameHover }
                    }
                    Label {
                        text: {
                            if (!root.showSize)
                                return ""
                            if (model.isDir)
                                return qsTr("文件夹")
                            if (model.size === undefined || model.size === null)
                                return ""
                            return root.formatSize(model.size)
                        }
                        visible: root.showSize
                        Layout.preferredWidth: root.colWidthSize
                        Layout.minimumWidth: root.colWidthSize
                        Layout.maximumWidth: root.colWidthSize
                        horizontalAlignment: Text.AlignRight
                        font.pixelSize: root.themeManager.fontSize(11)
                        color: model.state === "ok" ? root.themeManager.textSecondary
                                                   : fileRow.badColor
                    }
                    // 行内删除按钮：固定占位防布局抖动，仅悬停本行时显示
                    // （可见性仍用行级 rowHover：按钮出现后 hover 目标不能消失，
                    // 否则按钮在鼠标下闪烁。上面文件名 Tooltip 已改用自己的 Hover。）
                    Item {
                        Layout.preferredWidth: 24
                        Layout.preferredHeight: 24
                        Layout.alignment: Qt.AlignVCenter
                        Button {
                            anchors.fill: parent
                            objectName: root.namePrefix + "RowDeleteButton"
                            visible: rowHover.hovered
                            enabled: !root.running
                            flat: true
                            padding: 0
                            text: "✕"
                            font.pixelSize: root.themeManager.fontSize(11)
                            palette.buttonText: root.themeManager.error
                            ToolTip.text: qsTr("删除此项")
                            ToolTip.visible: hovered
                            ToolTip.delay: 400
                            onClicked: root.removeAt(index)
                        }
                    }
                }
            }

            Label {
                anchors.centerIn: parent
                text: root.emptyHint
                color: root.themeManager.textDisabled
                font.pixelSize: root.themeManager.fontSize(11)
                // 同清空按钮：用 ListView.count 而非 rowCount() 调用（无通知不刷新）；
                // 空列表时悬浮在视图中央，被 delegate 盖住前一直可见。
                visible: listView.count === 0
            }
        }
    }
}
