import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import WifiTools

Rectangle {
    id: root

    required property var dictionaryModel
    required property var themeManager
    required property var addDictDialog
    // 文件夹选择框（可选）：FileDialog.FileMode 只有 OpenFile/OpenFiles/SaveFile，
    // 不存在 OpenFolder，文件与文件夹必须拆成 FileDialog + FolderDialog 两个对话框
    property var addDictFolderDialog: null
    property bool running: false

    /// 第一列（文件名）宽度，可拖拽分隔条调整
    property int nameColWidth: 240

    radius: root.themeManager.radiusLarge
    color: root.themeManager.surfaceAlt

    // 面板被切到前台时重探一遍可用性：添加时写下的 exists 只是那一刻的快照，
    // 拔盘 / 删文件 / 之后才补上的字典都只有重新 stat 才知道。
    // 跑包中不探：hashcat 正持着字典句柄，可能被误判成「不可读」（此时按钮也禁用）
    onVisibleChanged: {
        if (visible && !root.running)
            root.dictionaryModel.refreshExists()
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        // 工具栏：固定高度 26，绝不被拉伸
        Rectangle {
            id: toolbar
            Layout.fillWidth: true
            Layout.preferredHeight: 26
            Layout.maximumHeight: 26
            Layout.minimumHeight: 26
            height: 26
            color: root.themeManager.surfaceAlt

            RowLayout {
                anchors.fill: parent
                Label {
                    text: qsTr("字典管理")
                    font.bold: true
                    font.pixelSize: 14
                    color: root.themeManager.textPrimary
                }
                Item { Layout.fillWidth: true }

                // ── 选择 ──
                Button {
                    text: root.dictionaryModel.allEnabled ? qsTr("全不选") : qsTr("全选")
                    flat: true
                    implicitWidth: 60
                    implicitHeight: 22
                    padding: 4
                    palette.highlight: root.themeManager.accent
                    objectName: "selectAllDictButton"
                    Layout.fillHeight: true
                    enabled: !root.running
                    ToolTip.text: qsTr("全选 / 取消全选所有字典")
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    onClicked: root.dictionaryModel.selectAll(!root.dictionaryModel.allEnabled)
                }

                ToolSeparator {
                    implicitHeight: 22
                    Layout.fillHeight: true
                }

                // ── 编辑 ──
                Button {
                    text: qsTr("+ 文件")
                    flat: true
                    implicitWidth: 56
                    implicitHeight: 22
                    padding: 4
                    palette.highlight: root.themeManager.accent
                    objectName: "addDictButton"
                    Layout.fillHeight: true
                    enabled: !root.running
                    ToolTip.text: qsTr("添加字典文件（多选）；选文件夹请用旁边的 + 目录")
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    onClicked: root.addDictDialog.openAtSaved()
                }
                Button {
                    text: qsTr("+ 目录")
                    flat: true
                    implicitWidth: 56
                    implicitHeight: 22
                    padding: 4
                    palette.highlight: root.themeManager.accent
                    objectName: "addDictFolderButton"
                    Layout.fillHeight: true
                    enabled: !root.running
                    visible: root.addDictFolderDialog !== null
                    ToolTip.text: qsTr("添加字典文件夹（推荐：hashcat 可直接命中字典索引，秒开 GPU）")
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    onClicked: {
                        if (root.addDictFolderDialog.openAtSaved)
                            root.addDictFolderDialog.openAtSaved()
                        else
                            root.addDictFolderDialog.open()
                    }
                }
                Button {
                    text: qsTr("清空")
                    flat: true
                    implicitWidth: 52
                    implicitHeight: 22
                    padding: 4
                    palette.buttonText: root.themeManager.textSecondary
                    objectName: "clearDictButton"
                    Layout.fillHeight: true
                    enabled: !root.running
                    ToolTip.text: qsTr("清空全部字典")
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    onClicked: root.dictionaryModel.clear()
                }

                // ── 状态刷新（exists 只在添加时算过一次，磁盘变动后需手动/自动重探）──
                Button {
                    text: qsTr("⟳ 刷新")
                    flat: true
                    implicitWidth: 66
                    implicitHeight: 22
                    padding: 4
                    palette.buttonText: root.themeManager.textSecondary
                    objectName: "refreshDictButton"
                    Layout.fillHeight: true
                    enabled: !root.running
                    ToolTip.text: qsTr("重新检查字典是否仍可用（拔盘、删文件后使用）")
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    onClicked: root.dictionaryModel.refreshExists()
                }

                ToolSeparator {
                    implicitHeight: 22
                    Layout.fillHeight: true
                }

                // ── 顺序 ──
                Button {
                    text: qsTr("▲")
                    flat: true
                    implicitWidth: 24
                    implicitHeight: 22
                    padding: 3
                    objectName: "moveUpDictButton"
                    enabled: !root.running && dictView.currentIndex > 0
                    ToolTip.text: qsTr("上移所选字典（调整破解顺序）")
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    onClicked: root.dictionaryModel.moveUp(dictView.currentIndex)
                }
                Button {
                    text: qsTr("▼")
                    flat: true
                    implicitWidth: 24
                    implicitHeight: 22
                    padding: 3
                    objectName: "moveDownDictButton"
                    enabled: !root.running && dictView.currentIndex >= 0 && dictView.currentIndex < root.dictionaryModel.rowCount() - 1
                    ToolTip.text: qsTr("下移所选字典（调整破解顺序）")
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    onClicked: root.dictionaryModel.moveDown(dictView.currentIndex)
                }
            }
        }

        // ── 表头：固定在列表上方，不随列表滚动 ──
        Rectangle {
            id: headerRow
            Layout.fillWidth: true
            Layout.preferredHeight: 22
            Layout.maximumHeight: 22
            Layout.minimumHeight: 22
            color: root.themeManager.isDark
                   ? Qt.lighter(root.themeManager.surfaceAlt, 1.04)
                   : Qt.darker(root.themeManager.surfaceAlt, 1.04)
            radius: root.themeManager.radiusSmall

            RowLayout {
                anchors.fill: parent
                spacing: 8

                Item { Layout.preferredWidth: 24 } // 与数据行 CheckBox 对齐

                Label {
                    text: qsTr("文件名")
                    font.bold: true
                    font.pixelSize: 11
                    color: root.themeManager.textSecondary
                    Layout.preferredWidth: root.nameColWidth
                    Layout.minimumWidth: root.nameColWidth
                    Layout.maximumWidth: root.nameColWidth
                    elide: Text.ElideRight
                }

                Rectangle {
                    id: colSplitter
                    width: 7
                    Layout.preferredWidth: 7
                    Layout.fillHeight: true
                    color: splitterArea.containsMouse ? root.themeManager.textDisabled : "transparent"

                    Rectangle {
                        width: 1
                        anchors.centerIn: parent
                        height: parent.height
                        color: root.themeManager.border
                    }

                    MouseArea {
                        id: splitterArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.SplitHCursor
                        property real startAbsX: 0
                        property int startWidth: 0
                        onPressed: (mouse) => {
                            splitterArea.startAbsX = colSplitter.x + mouse.x
                            splitterArea.startWidth = root.nameColWidth
                        }
                        onPositionChanged: (mouse) => {
                            if (splitterArea.pressed) {
                                const absX = colSplitter.x + mouse.x
                                root.nameColWidth = Math.max(90, Math.min(600,
                                    splitterArea.startWidth + (absX - splitterArea.startAbsX)))
                            }
                        }
                    }
                }

                Label {
                    text: qsTr("完整路径")
                    font.bold: true
                    font.pixelSize: 11
                    color: root.themeManager.textSecondary
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }
            }
        }

        // ── 列表 ──
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 4

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ListView {
                    id: dictView
                    objectName: "dictListView"
                    anchors.fill: parent
                    model: root.dictionaryModel
                    clip: true
                    spacing: 2
                    ScrollBar.vertical: ScrollBar {
                        id: dictScrollBar
                        parent: dictView.parent
                        anchors.top: dictView.top
                        anchors.bottom: dictView.bottom
                        anchors.left: dictView.right
                        width: 8
                        policy: ScrollBar.AsNeeded
                    }
            highlight: Rectangle {
                radius: root.themeManager.radiusSmall
                color: root.themeManager.rowSelected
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
                        root.dictionaryModel.addPaths(paths)
                }
            }

            delegate: Rectangle {
                id: dictRow
                width: ListView.view.width
                height: 30
                radius: root.themeManager.radiusSmall
                color: index === dictView.currentIndex
                       ? root.themeManager.rowSelected
                       : index % 2 === 0 ? root.themeManager.rowEven : root.themeManager.rowOdd
                // 不可用行的语义色：「存在但打不开」橙色提醒，缺失 / 路径异常（过长、
                // 盘符不可用）红色；正常行沿用各自原有的深浅层次
                readonly property color badColor: model.state === "unreadable"
                        ? root.themeManager.warning
                        : root.themeManager.error

                HoverHandler { id: rowHover }

                // 点击行空白区域 → 选中（CheckBox 区域仍由 CheckBox 处理）
                MouseArea {
                    anchors.fill: parent
                    onClicked: dictView.currentIndex = index
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 8
                    ModernCheck {
                        themeManager: root.themeManager
                        checked: model.enabled
                        enabled: !root.running
                        onCheckedChanged: root.dictionaryModel.setEnabled(index, checked)
                    }
                    Label {
                        text: model.fileName
                        elide: Text.ElideMiddle
                        Layout.preferredWidth: root.nameColWidth
                        Layout.minimumWidth: root.nameColWidth
                        Layout.maximumWidth: root.nameColWidth
                        color: model.state === "ok" ? root.themeManager.textPrimary
                                                     : dictRow.badColor
                    }
                    Label {
                        text: model.filePath
                        elide: Text.ElideMiddle
                        Layout.fillWidth: true
                        color: model.state === "ok" ? root.themeManager.textSecondary
                                                     : dictRow.badColor
                        font.pixelSize: 11
                        // 不可用时把原因（缺失 / 不可读 / 路径异常）挂在提示气泡上
                        ToolTip.text: model.reason
                        ToolTip.visible: rowHover.hovered && model.state !== "ok"
                        ToolTip.delay: 500
                    }
                    // 行内删除按钮：固定占位防布局抖动，仅悬停本行时显示
                    Item {
                        Layout.preferredWidth: 24
                        Layout.preferredHeight: 24
                        Layout.alignment: Qt.AlignVCenter
                        Button {
                            anchors.fill: parent
                            visible: rowHover.hovered
                            enabled: !root.running
                            flat: true
                            padding: 0
                            text: "✕"
                            font.pixelSize: 11
                            palette.buttonText: root.themeManager.error
                            objectName: "rowDeleteButton"
                            ToolTip.text: qsTr("删除此项")
                            ToolTip.visible: hovered
                            ToolTip.delay: 400
                            onClicked: root.dictionaryModel.removeAt(index)
                        }
                    }
                }
            }
            }
            }
        }

        Label {
            text: qsTr("拖拽字典文件或文件夹到上方区域")
            color: root.themeManager.textDisabled
            font.pixelSize: 11
            Layout.alignment: Qt.AlignHCenter
        }
    }
}
