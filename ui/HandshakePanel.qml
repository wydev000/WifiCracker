import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import WifiTools

ColumnLayout {
    id: root

    required property var handshakeModel
    required property var themeManager
    required property var addHandshakeDialog
    property var addHandshakeFolderDialog: null
    required property var runner
    property bool running: false

    signal convertMergeRequested(var files)

    spacing: 12

    Rectangle {
        Layout.fillWidth: true
        Layout.fillHeight: true
        radius: root.themeManager.radiusLarge
        color: root.themeManager.surfaceAlt

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 8

            RowLayout {
                Label {
                    text: qsTr("握手包管理")
                    font.bold: true
                    font.pixelSize: root.themeManager.fontSize(14)
                    color: root.themeManager.textPrimary
                }
                Item { Layout.fillWidth: true }
                Button {
                    text: root.handshakeModel.allEnabled ? qsTr("全不选") : qsTr("全选")
                    flat: true
                    Layout.preferredWidth: 56
                    padding: 2
                    palette.highlight: root.themeManager.accent
                    objectName: "toggleSelectAllButton"
                    enabled: !root.running
                    onClicked: root.handshakeModel.selectAll(!root.handshakeModel.allEnabled)
                }
                Button {
                    id: addHandshakeButton
                    text: root.addHandshakeFolderDialog ? qsTr("+ 添加 ▾") : qsTr("+ 添加")
                    flat: true
                    Layout.preferredWidth: root.addHandshakeFolderDialog ? 68 : 56
                    padding: 2
                    palette.highlight: root.themeManager.accent
                    objectName: "addHandshakeButton"
                    enabled: !root.running
                    onClicked: {
                        if (root.addHandshakeFolderDialog) {
                            addHandshakeMenu.open();
                        } else if (root.addHandshakeDialog) {
                            root.addHandshakeDialog.openAtSaved();
                        }
                    }

                    Menu {
                        id: addHandshakeMenu
                        y: parent.height + 4

                        MenuItem {
                            text: qsTr("📄 添加文件…")
                            onTriggered: {
                                if (root.addHandshakeDialog)
                                    root.addHandshakeDialog.openAtSaved();
                            }
                        }
                        MenuItem {
                            text: qsTr("📁 添加文件夹…")
                            onTriggered: {
                                if (root.addHandshakeFolderDialog)
                                    root.addHandshakeFolderDialog.openAtSaved();
                            }
                        }
                    }
                }
                Button {
                    text: qsTr("清空")
                    flat: true
                    Layout.preferredWidth: 52
                    padding: 2
                    palette.buttonText: root.themeManager.textSecondary
                    objectName: "clearHandshakeButton"
                    enabled: !root.running
                    onClicked: root.handshakeModel.clear()
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 4

                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    ListView {
                        id: handshakeView
                        objectName: "handshakeListView"
                        anchors.fill: parent
                        anchors.rightMargin: 12
                        model: root.handshakeModel
                        clip: true
                        spacing: 2
                        ScrollBar.vertical: ScrollBar {
                            id: handshakeScrollBar
                            parent: handshakeView.parent
                            anchors.top: handshakeView.top
                            anchors.bottom: handshakeView.bottom
                            anchors.left: handshakeView.right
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
                        for (const url of drop.urls) {
                            paths.push(url.toString())
                        }
                        if (paths.length > 0) {
                            root.handshakeModel.addFiles(paths)
                            root.convertMergeRequested(paths)
                        }
                    }
                }

                delegate: Rectangle {
                    width: ListView.view.width
                    height: 32
                    radius: root.themeManager.radiusSmall
                    color: index % 2 === 0 ? root.themeManager.rowEven : root.themeManager.rowOdd

                    HoverHandler { id: rowHover }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: 8

                        ModernCheck {
                            themeManager: root.themeManager
                            checked: model.enabled
                            enabled: !root.running
                            onCheckedChanged: root.handshakeModel.setEnabled(index, checked)
                        }
                        Label {
                            text: model.fileName
                            elide: Text.ElideMiddle
                            Layout.fillWidth: true
                            color: root.themeManager.textPrimary
                        }
                        Label {
                            objectName: "handshakeStatusLabel"
                            text: model.status
                            color: model.status === qsTr("已转换")
                                   ? root.themeManager.success
                                   : model.status === qsTr("无握手包")
                                     ? root.themeManager.warning
                                     : model.status === qsTr("失败")
                                       ? root.themeManager.error
                                       : (model.status.includes(qsTr("去重")) || model.status.includes(qsTr("加载中")))
                                         ? root.themeManager.info
                                         : root.themeManager.textSecondary
                            font.pixelSize: root.themeManager.fontSize(11)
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
                                onClicked: root.handshakeModel.removeAt(index)
                            }
                        }
                    }
                }
                }
            }
            }

            Label {
                text: qsTr("拖拽握手包文件或文件夹到上方区域")
                color: root.themeManager.textDisabled
                font.pixelSize: root.themeManager.fontSize(11)
                Layout.alignment: Qt.AlignHCenter
            }
        }
    }
}
