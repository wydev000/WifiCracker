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
    property string emptyHint: qsTr("尚未添加文件或目录")
    property bool running: false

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
            font.pixelSize: 14
            color: root.themeManager.textPrimary
            elide: Text.ElideRight
            visible: root.title !== ""
        }
        Item { Layout.fillWidth: true }
        Button {
            objectName: root.namePrefix + "AddFileButton"
            text: qsTr("+ 文件")
            flat: true
            font.pixelSize: 11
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
            font.pixelSize: 11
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
            font.pixelSize: 11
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

    // ── 表头：固定在列表上方，不随内容滚动（对照 DictionaryPanel.headerRow；
    // ListView.header 会随内容滚走，不能当固定表头用）
    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 24
        Layout.maximumHeight: 24
        Layout.minimumHeight: 24
        color: "transparent"
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            spacing: 8
            Item { Layout.preferredWidth: 24; visible: root.showCheck }
            Label {
                text: qsTr("文件")
                font.bold: true
                font.pixelSize: 11
                color: root.themeManager.textSecondary
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
            Label {
                text: qsTr("大小")
                font.bold: true
                font.pixelSize: 11
                color: root.themeManager.textSecondary
                visible: root.showSize
                Layout.preferredWidth: 80
                horizontalAlignment: Text.AlignRight
            }
            Item { Layout.preferredWidth: 24 }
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
            model: root.model
            clip: true
            spacing: 2
            ScrollBar.vertical: ScrollBar {
                parent: listView.parent
                anchors.top: listView.top
                anchors.bottom: listView.bottom
                anchors.left: listView.right
                width: 8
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
                        font.pixelSize: 11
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
                        Layout.preferredWidth: 80
                        horizontalAlignment: Text.AlignRight
                        font.pixelSize: 11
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
                            font.pixelSize: 11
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
                font.pixelSize: 11
                // 同清空按钮：用 ListView.count 而非 rowCount() 调用（无通知不刷新）；
                // 空列表时悬浮在视图中央，被 delegate 盖住前一直可见。
                visible: listView.count === 0
            }
        }
    }
}
