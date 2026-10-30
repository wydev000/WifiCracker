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
    property real nameColWidth: 400
    /// 第二列（大小）宽度，可拖拽分隔条调整
    property real sizeColWidth: 80

    function formatSize(bytes) {
        if (bytes === undefined || bytes === null || bytes < 0)
            return "";
        if (bytes < 1024)
            return qsTr("%1 B").arg(bytes);
        const kb = bytes / 1024;
        if (kb < 1024)
            return kb.toFixed(1) + " KB";
        const mb = kb / 1024;
        if (mb < 1024)
            return mb.toFixed(1) + " MB";
        return (mb / 1024).toFixed(1) + " GB";
    }

    // ── 表头列宽调节把手组件 (HeaderResizer) ──
    component HeaderResizer: Item {
        id: resizer
        width: 8
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.rightMargin: -4
        z: 50

        property real minVal: 80
        property real maxVal: 600
        property real defaultVal: 240
        property bool invert: false
        property real currentVal: 240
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
                let p = mapToItem(tableHeaderRect, mouse.x, mouse.y);
                startRootX = p.x;
                startWidth = resizer.currentVal;
            }

            onPositionChanged: mouse => {
                if (pressed) {
                    let p = mapToItem(tableHeaderRect, mouse.x, mouse.y);
                    let delta = p.x - startRootX;
                    let target = resizer.invert ? (startWidth - delta) : (startWidth + delta);
                    let clamped = Math.max(resizer.minVal, Math.min(resizer.maxVal, target));
                    resizer.valueChanged(clamped);
                }
            }

            onDoubleClicked: resizer.resetDefault()
        }
    }

    radius: root.themeManager.radiusLarge
    color: root.themeManager.surfaceAlt

    // 面板被切到前台时重探一遍可用性：添加时写下的 exists 只是那一刻的快照，
    // 拔盘 / 删文件 / 之后才补上的字典都只有重新 stat 才知道。
    // 跑包中不探：hashcat 正持着字典句柄，可能被误判成「不可读」（此时按钮也禁用）
    onVisibleChanged: {
        if (visible && !root.running)
            root.dictionaryModel.refreshExists();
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
                    font.pixelSize: root.themeManager.fontSize(14)
                    color: root.themeManager.textPrimary
                }
                Item {
                    Layout.fillWidth: true
                }

                // ── 选择 ──
                Button {
                    text: root.dictionaryModel.allEnabled ? qsTr("全不选") : qsTr("全选")
                    flat: true
                    font.pixelSize: root.themeManager.fontSize(11)
                    leftPadding: 6
                    rightPadding: 6
                    topPadding: 2
                    bottomPadding: 2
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
                    implicitHeight: 20
                    Layout.fillHeight: true
                }

                // ── 编辑 ──
                Button {
                    text: qsTr("+ 文件")
                    flat: true
                    font.pixelSize: root.themeManager.fontSize(11)
                    leftPadding: 6
                    rightPadding: 6
                    topPadding: 2
                    bottomPadding: 2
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
                    font.pixelSize: root.themeManager.fontSize(11)
                    leftPadding: 6
                    rightPadding: 6
                    topPadding: 2
                    bottomPadding: 2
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
                            root.addDictFolderDialog.openAtSaved();
                        else
                            root.addDictFolderDialog.open();
                    }
                }
                Button {
                    text: qsTr("+ 内置")
                    flat: true
                    font.pixelSize: root.themeManager.fontSize(11)
                    leftPadding: 6
                    rightPadding: 6
                    topPadding: 2
                    bottomPadding: 2
                    palette.highlight: root.themeManager.accent
                    objectName: "addDefaultDictButton"
                    Layout.fillHeight: true
                    enabled: !root.running
                    ToolTip.text: qsTr("一键添加软件内置的常用密码字典")
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    onClicked: root.dictionaryModel.addDefaultDictionaries()
                }
                Button {
                    text: qsTr("清空")
                    flat: true
                    font.pixelSize: root.themeManager.fontSize(11)
                    leftPadding: 6
                    rightPadding: 6
                    topPadding: 2
                    bottomPadding: 2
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
                    font.pixelSize: root.themeManager.fontSize(11)
                    leftPadding: 6
                    rightPadding: 6
                    topPadding: 2
                    bottomPadding: 2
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
                    implicitHeight: 20
                    Layout.fillHeight: true
                }

                // ── 顺序 ──
                Button {
                    text: qsTr("▲")
                    flat: true
                    font.pixelSize: root.themeManager.fontSize(11)
                    leftPadding: 4
                    rightPadding: 4
                    topPadding: 2
                    bottomPadding: 2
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
                    font.pixelSize: root.themeManager.fontSize(11)
                    leftPadding: 4
                    rightPadding: 4
                    topPadding: 2
                    bottomPadding: 2
                    objectName: "moveDownDictButton"
                    enabled: !root.running && dictView.currentIndex >= 0 && dictView.currentIndex < root.dictionaryModel.rowCount() - 1
                    ToolTip.text: qsTr("下移所选字典（调整破解顺序）")
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    onClicked: root.dictionaryModel.moveDown(dictView.currentIndex)
                }
            }
        }

        // ── 表头：固定在列表上方，不随列表滚动（包过滤风格，支持列宽调节） ──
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

                // 勾选列（含全选复选框）
                Item {
                    Layout.preferredWidth: 24
                    Layout.fillHeight: true

                    ModernCheck {
                        anchors.centerIn: parent
                        themeManager: root.themeManager
                        checked: root.dictionaryModel.allEnabled
                        enabled: !root.running && dictView.count > 0
                        onToggled: root.dictionaryModel.selectAll(checked)
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("全选 / 全不选字典")
                    }
                }

                // 文件名列
                Item {
                    Layout.preferredWidth: root.nameColWidth
                    Layout.minimumWidth: root.nameColWidth
                    Layout.maximumWidth: root.nameColWidth
                    Layout.fillHeight: true
                    clip: true

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 0
                        anchors.rightMargin: 6

                        Label {
                            Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                            text: qsTr("文件名")
                            font.bold: false
                            font.pixelSize: root.themeManager.fontSize(11)
                            font.weight: Font.Medium
                            color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                        }
                    }

                    HeaderResizer {
                        invert: false
                        minVal: 80
                        maxVal: 600
                        defaultVal: 200
                        currentVal: root.nameColWidth
                        onValueChanged: val => root.nameColWidth = val
                        onResetDefault: root.nameColWidth = 200
                    }
                }

                // 大小列
                Item {
                    Layout.preferredWidth: root.sizeColWidth
                    Layout.minimumWidth: root.sizeColWidth
                    Layout.maximumWidth: root.sizeColWidth
                    Layout.fillHeight: true
                    clip: true

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 4
                        anchors.rightMargin: 6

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

                    HeaderResizer {
                        invert: false
                        minVal: 50
                        maxVal: 200
                        defaultVal: 80
                        currentVal: root.sizeColWidth
                        onValueChanged: val => root.sizeColWidth = val
                        onResetDefault: root.sizeColWidth = 80
                    }
                }

                // 完整路径列
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 4
                        anchors.rightMargin: 0

                        Label {
                            Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                            text: qsTr("完整路径")
                            font.bold: false
                            font.pixelSize: root.themeManager.fontSize(11)
                            font.weight: Font.Medium
                            color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                        }
                    }
                }

                // 操作列占位（对齐行内删除按钮 24）
                Item {
                    Layout.preferredWidth: 24
                    Layout.fillHeight: true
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
                    anchors.rightMargin: 12
                    model: root.dictionaryModel
                    clip: true
                    spacing: 2
                    ScrollBar.vertical: ScrollBar {
                        id: dictScrollBar
                        parent: dictView.parent
                        anchors.top: dictView.top
                        anchors.bottom: dictView.bottom
                        anchors.left: dictView.right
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
                    highlight: Rectangle {
                        radius: root.themeManager.radiusSmall
                        color: root.themeManager.rowSelected
                    }

                    DropArea {
                        anchors.fill: parent
                        enabled: !root.running
                        onEntered: drag => {
                            if (drag.hasUrls)
                                drag.accept(Qt.CopyAction);
                        }
                        onDropped: drop => {
                            let paths = [];
                            for (const url of drop.urls)
                                paths.push(url.toString());
                            if (paths.length > 0)
                                root.dictionaryModel.addPaths(paths);
                        }
                    }

                    delegate: Rectangle {
                        id: dictRow
                        width: ListView.view.width
                        height: 30
                        radius: root.themeManager.radiusSmall
                        color: index === dictView.currentIndex ? root.themeManager.rowSelected : index % 2 === 0 ? root.themeManager.rowEven : root.themeManager.rowOdd
                        // 不可用行的语义色：「存在但打不开」橙色提醒，缺失 / 路径异常（过长、
                        // 盘符不可用）红色；正常行沿用各自原有的深浅层次
                        readonly property color badColor: model.state === "unreadable" ? root.themeManager.warning : root.themeManager.error

                        HoverHandler {
                            id: rowHover
                        }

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

                            Item {
                                Layout.preferredWidth: 24
                                Layout.fillHeight: true

                                ModernCheck {
                                    anchors.centerIn: parent
                                    themeManager: root.themeManager
                                    checked: model.enabled
                                    enabled: !root.running
                                    onCheckedChanged: root.dictionaryModel.setEnabled(index, checked)
                                }
                            }

                            Label {
                                text: model.fileName
                                elide: Text.ElideMiddle
                                Layout.preferredWidth: root.nameColWidth
                                Layout.minimumWidth: root.nameColWidth
                                Layout.maximumWidth: root.nameColWidth
                                color: model.state === "ok" ? root.themeManager.textPrimary : dictRow.badColor
                            }

                            Label {
                                text: {
                                    if (model.isDir)
                                        return qsTr("文件夹");
                                    if (model.size === undefined || model.size === null || model.size <= 0)
                                        return "";
                                    return root.formatSize(model.size);
                                }
                                elide: Text.ElideRight
                                Layout.preferredWidth: root.sizeColWidth
                                Layout.minimumWidth: root.sizeColWidth
                                Layout.maximumWidth: root.sizeColWidth
                                horizontalAlignment: Text.AlignRight
                                rightPadding: 6
                                font.pixelSize: root.themeManager.fontSize(11)
                                color: model.state === "ok" ? root.themeManager.textSecondary : dictRow.badColor
                            }

                            Label {
                                text: model.filePath
                                elide: Text.ElideMiddle
                                Layout.fillWidth: true
                                leftPadding: 4
                                color: model.state === "ok" ? root.themeManager.textSecondary : dictRow.badColor
                                font.pixelSize: root.themeManager.fontSize(11)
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
                                    font.pixelSize: root.themeManager.fontSize(11)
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
            font.pixelSize: root.themeManager.fontSize(11)
            Layout.alignment: Qt.AlignHCenter
        }
    }
}
