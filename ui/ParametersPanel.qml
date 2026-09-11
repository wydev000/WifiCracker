import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import WifiTools

Rectangle {
    id: root

    required property var hashcatConfig
    required property var dictionaryModel
    required property var themeManager

    // 字典勾选状态变化时自增，触发命令预览重算
    // （enabledPaths() 是 C++ 方法，QML 无法自动跟踪其内部变化）
    property int dictStamp: 0

    Connections {
        target: root.dictionaryModel
        function onSelectionChanged() {
            root.dictStamp++
        }
    }

    function buildPreview() {
        const config = root.hashcatConfig
        // commandPreview() 读的是 C++ 成员变量，QML 无法追踪；这里显式读取
        // 全部影响预览的属性来注册绑定依赖，任一变化即重算预览
        const deps = [
            config.mode, config.attackMode, config.workload, config.devices,
            config.deviceIds, config.blockSize, config.force, config.status,
            config.statusTimer, config.rules.join("\u0001"), config.mask,
            config.session, config.restore, config.extraArgs, root.dictStamp
        ]
        const dicts = root.dictionaryModel.enabledPaths()
        const dict = dicts.length > 0 ? dicts[0] : "<字典>"
        return deps && config.commandPreview(AppConfig.convertOutput, dict)
    }

    /// 设置工作目录并持久化（派生路径由 AppConfig.setWorkDir 自动跟随）
    function applyWorkDir(path) {
        const p = AppConfig.fromFileUrl(path).toString().trim()
        if (p.length === 0)
            return
        AppConfig.workDir = p
        AppConfig.saveDefault()
    }

    /// 配置值 → 下拉索引（供 currentIndex 绑定，随配置恢复自动回位）
    function modeIndex() {
        return root.hashcatConfig.mode === 22000 ? 1 : root.hashcatConfig.mode === 2500 ? 2 : 0
    }
    function attackIndex() {
        return root.hashcatConfig.attackMode === 3 ? 1 : 0
    }
    function deviceIndex() {
        const d = root.hashcatConfig.devices
        return d === "1" ? 0 : d === "2" ? 1 : d === "1,2" ? 2 : 3
    }

    radius: root.themeManager.radiusLarge
    color: root.themeManager.surfaceAlt

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        anchors.topMargin: 0
        spacing: 0

        Label {
            text: qsTr("参数面板")
            font.bold: true
            font.pixelSize: 14
            color: root.themeManager.textPrimary
            padding: 6
            Layout.fillHeight: false
        }

        // Flickable 外包一层普通 Item：官方 ScrollBar.vertical 用 parent 重挂载
        // 到容器、anchors 挂视图右缘；AsNeeded 暂态自动隐藏
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Flickable {
                id: paramScroll
                anchors.fill: parent
                contentHeight: paramColumn.implicitHeight
                clip: true
                ScrollBar.vertical: ScrollBar {
                    id: paramScrollBar
                    parent: paramScroll.parent
                    anchors.top: paramScroll.top
                    anchors.bottom: paramScroll.bottom
                    anchors.left: paramScroll.right
                    width: 8
                    policy: ScrollBar.AsNeeded
                }

                ColumnLayout {
                    id: paramColumn
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.margins: 12
                    spacing: 12

                    // ── 工作目录（可覆盖默认值，派生路径自动跟随）──
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label { text: qsTr("工作目录"); color: root.themeManager.textPrimary; font.pixelSize: 12 }
                        Label {
                            text: qsTr("默认 我的文档/WifiTools。修改后 转换/、输出/、跑过/ 等子目录自动跟随")
                            color: root.themeManager.textSecondary
                            font.pixelSize: 10
                            opacity: 0.7
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            ModernField {
                                id: workDirField
                                themeManager: root.themeManager
                                objectName: "workDirField"
                                Layout.fillWidth: true
                                text: AppConfig.workDir
                                onAccepted: root.applyWorkDir(text)
                                onEditingFinished: root.applyWorkDir(text)
                            }
                            Button {
                                text: qsTr("浏览…")
                                onClicked: {
                                    // 必须设置 currentFolder（对话框「显示」的目录），
                                    // 只设 selectedFolder 时 Windows 原生对话框显示的不是当前工作目录
                                    workDirDialog.currentFolder = AppConfig.exists(AppConfig.workDir)
                                        ? ("file:///" + AppConfig.workDir) : ""
                                    workDirDialog.selectedFolder = workDirDialog.currentFolder
                                    workDirDialog.open()
                                }
                            }
                            Button {
                                text: qsTr("默认")
                                flat: true
                                onClicked: root.applyWorkDir(AppConfig.defaultWorkDir())
                            }
                        }
                        FolderDialog {
                            id: workDirDialog
                            title: qsTr("选择工作目录")
                            onAccepted: root.applyWorkDir(
                                AppConfig.fromFileUrl(workDirDialog.selectedFolder.toString()))
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label { text: qsTr("哈希模式"); color: root.themeManager.textPrimary; font.pixelSize: 12 }
                        Label { text: qsTr("自动根据握手包格式选择 hashcat 内核"); color: root.themeManager.textSecondary; font.pixelSize: 10; opacity: 0.7 }
                        ModernCombo {
                            themeManager: root.themeManager
                            objectName: "modeCombo"
                            Layout.fillWidth: true
                            model: ["自动识别", "22000 (WPA-PBKDF2)", "2500 (WPA-EAPOL)"]
                            currentIndex: root.modeIndex()
                            onCurrentIndexChanged: root.hashcatConfig.mode = currentIndex === 0 ? 0 : (currentIndex === 1 ? 22000 : 2500)
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label { text: qsTr("攻击模式"); color: root.themeManager.textPrimary; font.pixelSize: 12 }
                        Label { text: qsTr("字典攻击逐条尝试密码，掩码攻击按规则穷举"); color: root.themeManager.textSecondary; font.pixelSize: 10; opacity: 0.7 }
                        ModernCombo {
                            themeManager: root.themeManager
                            objectName: "attackCombo"
                            Layout.fillWidth: true
                            model: ["字典 (0)", "掩码 (3)"]
                            currentIndex: root.attackIndex()
                            onCurrentIndexChanged: root.hashcatConfig.attackMode = currentIndex === 0 ? 0 : 3
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label { text: qsTr("工作负载"); color: root.themeManager.textPrimary; font.pixelSize: 12 }
                        Label { text: qsTr("越高越快但会影响系统响应，建议选\"疯狂\""); color: root.themeManager.textSecondary; font.pixelSize: 10; opacity: 0.7 }
                        ModernCombo {
                            themeManager: root.themeManager
                            objectName: "workloadCombo"
                            Layout.fillWidth: true
                            model: ["低 (1)", "默认 (2)", "高 (3)", "疯狂 (4)"]
                            currentIndex: root.hashcatConfig.workload - 1
                            onCurrentIndexChanged: root.hashcatConfig.workload = currentIndex + 1
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label { text: qsTr("设备类型"); color: root.themeManager.textPrimary; font.pixelSize: 12 }
                        Label { text: qsTr("选择用于破解的硬件，多设备可并行加速"); color: root.themeManager.textSecondary; font.pixelSize: 10; opacity: 0.7 }
                        ModernCombo {
                            themeManager: root.themeManager
                            objectName: "deviceCombo"
                            Layout.fillWidth: true
                            model: ["CPU (1)", "GPU (2)", "CPU+GPU (1,2)", "CPU+GPU+FPGA (1,2,3)"]
                            currentIndex: root.deviceIndex()
                            onCurrentIndexChanged: root.hashcatConfig.devices = currentIndex === 0 ? "1" : (currentIndex === 1 ? "2" : (currentIndex === 2 ? "1,2" : "1,2,3"))
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label { text: qsTr("掩码"); color: root.themeManager.textPrimary; font.pixelSize: 12 }
                        Label { text: qsTr("?d=数字 ?l=小写 ?u=大写 ?s=特殊，如 ?d?d?d?d?d?d?d?d = 8位纯数字"); color: root.themeManager.textSecondary; font.pixelSize: 10; opacity: 0.7 }
                        ModernField {
                            themeManager: root.themeManager
                            objectName: "maskField"
                            placeholderText: "?d?d?d?d?d?d?d?d"
                            Layout.fillWidth: true
                            text: root.hashcatConfig.mask
                            onTextChanged: root.hashcatConfig.mask = text
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label { text: qsTr("附加参数"); color: root.themeManager.textPrimary; font.pixelSize: 12 }
                        Label { text: qsTr("传递给 hashcat 的额外命令行参数"); color: root.themeManager.textSecondary; font.pixelSize: 10; opacity: 0.7 }
                        ModernField {
                            themeManager: root.themeManager
                            objectName: "extraArgsField"
                            placeholderText: "--opencl-device-types 1"
                            Layout.fillWidth: true
                            text: root.hashcatConfig.extraArgs
                            onTextChanged: root.hashcatConfig.extraArgs = text
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        ModernCheck {
                            themeManager: root.themeManager
                            text: qsTr("强制运行")
                            objectName: "forceCheckBox"
                            checked: root.hashcatConfig.force
                            onCheckedChanged: root.hashcatConfig.force = checked
                        }
                        ModernCheck {
                            themeManager: root.themeManager
                            text: qsTr("显示状态")
                            objectName: "statusCheckBox"
                            checked: root.hashcatConfig.status
                            onCheckedChanged: root.hashcatConfig.status = checked
                        }
                        Item { Layout.fillWidth: true }
                        Button {
                            text: qsTr("恢复默认")
                            flat: true
                            objectName: "resetDefaultsButton"
                            palette.buttonText: root.themeManager.textSecondary
                            onClicked: root.hashcatConfig.resetDefaults()
                        }
                    }
                }
            }
        }


        ColumnLayout {
            Layout.fillWidth: true
            // 预览面板不随容器拉伸：ColumnLayout 默认每子项都纵向延伸（fillHeight
            // 默认 true），此前被拉到最大高度上限（140）撑出一片空档；锁为非填充
            // 后贴着内容高度排布（额外空间全给上方参数滚动区）
            spacing: 2
            Label {
                text: qsTr("命令行预览")
                font.pixelSize: 12
                color: root.themeManager.textPrimary
                padding: 4
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: cmdPreview.implicitHeight + 12
                radius: root.themeManager.radiusLarge
                color: root.themeManager.surface
                clip: true
                Label {
                    id: cmdPreview
                    anchors.fill: parent
                    anchors.margins: 6
                    objectName: "cmdPreview"
                    text: root.buildPreview()
                    color: root.themeManager.textSecondary
                    font.family: root.themeManager.monoFont
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                }
            }
        }
    }
}
