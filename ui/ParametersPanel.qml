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
        // 全部影响预览的属性来注册绑定依赖，任一变化即重算预览。
        // 用逗号表达式强制求值（不新建数组、不做 join 字符串拼接）——
        // 依赖是靠"求值期间真的读过该属性"记录的，不靠数组本身。
        // 顺带：数组/字符串的中间产物会让每次按键都多几次堆分配。
        const dicts = root.dictionaryModel.enabledPaths()
        const dict = dicts.length > 0 ? dicts[0] : "<字典>"
        return (config.mode, config.attackMode, config.workload, config.devices,
                config.deviceIds, config.blockSize, config.force, config.status,
                config.statusTimer, config.rules, config.mask, config.session,
                config.restore, config.extraArgs, root.dictStamp,
                AppConfig.convertOutput, AppConfig.outFile, AppConfig.potfilePath,
                config.commandPreview(AppConfig.convertOutput, dict,
                                       AppConfig.outFile, AppConfig.potfilePath))
    }

    /// 设置工作目录并持久化（派生路径由 AppConfig.setWorkDir 自动跟随）
    function applyWorkDir(path) {
        const p = AppConfig.fromFileUrl(path).toString().trim()
        if (p.length === 0)
            return
        AppConfig.workDir = p
        AppConfig.saveDefault()
    }

    /// 下拉框 ↔ 模型 双向同步说明（见各 ComboBox 内的 currentIndex 绑定）
    /// 模型（HashcatConfigModel）是唯一真相源：currentIndex 由配置值绑定，下拉框变化
    /// 时写回模型。QML 的规则是「任何对属性的命令式赋值都会销毁其声明式绑定」，
    /// 而 ComboBox 打开弹层选中会命令式改写 currentIndex —— 绑定一旦丢失，
    /// 「恢复默认」/启动 applyFromMap 改了模型，下拉框显示值却停在旧值，
    /// 与实际传给 hashcat 的参数不一致（表现为下拉框"改了没用"）。
    /// 对策：currentIndex 变化时立刻用 Qt.binding() 重建绑定，绑定永不丢失。
    /// 写回模型前先过守卫 `currentIndex === root.xxxIndex()`：相等说明本次变化来自
    /// 模型→视图方向（绑定重算 / applyFromMap / 恢复默认），此时写回就会把模型里
    /// 下拉框表达不了的合法值静默改掉，并经 paramsChanged → saveDefault() 落盘。

    /// 配置值 → 下拉索引（供 currentIndex 绑定使用）
    function modeIndex() {
        return root.hashcatConfig.mode === 22000 ? 1 : root.hashcatConfig.mode === 2500 ? 2 : 0
    }
    /// 配置值 → 下拉索引（供 currentIndex 绑定使用）。
    /// 模型支持但下拉框表达不了的合法值（attackMode 6/7、devices="1,3" 等）
    /// 一律返回 -1（显示空白）而不是用 catch-all 映射到某个已有项：
    /// 显示成"字典 (0)"会让用户以为参数被改过了，实际命令行却是 -a 6。
    function attackIndex() {
        const a = root.hashcatConfig.attackMode
        return a === 0 ? 0 : a === 3 ? 1 : -1
    }
    function deviceIndex() {
        const d = root.hashcatConfig.devices
        return d === "1" ? 0 : d === "2" ? 1 : d === "1,2" ? 2 : d === "1,2,3" ? 3 : -1
    }
    /// 工作负载 → 下拉索引（-1 = 配置值越界，显示空白且不回写）
    function workloadIndex() {
        const w = root.hashcatConfig.workload
        return (w >= 1 && w <= 4) ? w - 1 : -1
    }
    /// 设备类型是否含 CPU（-D 里的 "1"）。纯 GPU 时 PoCL 不会被加载，
    /// 「CPU 负载」无意义 → 置灰。
    function cpuDeviceSelected() {
        return root.hashcatConfig.devices.indexOf("1") >= 0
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
            font.pixelSize: root.themeManager.fontSize(14)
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
                anchors.rightMargin: 12
                contentHeight: paramColumn.implicitHeight
                clip: true
                ScrollBar.vertical: ScrollBar {
                    id: paramScrollBar
                    parent: paramScroll.parent
                    anchors.top: paramScroll.top
                    anchors.bottom: paramScroll.bottom
                    anchors.left: paramScroll.right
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
                    id: paramColumn
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.margins: 12
                    spacing: 12

                    // ── 工作目录（可覆盖默认值，派生路径自动跟随）──
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label { text: qsTr("工作目录"); color: root.themeManager.textPrimary; font.pixelSize: root.themeManager.fontSize(12) }
                        Label {
                            text: qsTr("默认 我的文档/WifiTools。修改后 转换/、输出/、跑过/ 等子目录自动跟随")
                            color: root.themeManager.textSecondary
                            font.pixelSize: root.themeManager.fontSize(10)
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
                        Label { text: qsTr("哈希模式"); color: root.themeManager.textPrimary; font.pixelSize: root.themeManager.fontSize(12) }
                        Label { text: qsTr("自动根据握手包格式选择 hashcat 内核"); color: root.themeManager.textSecondary; font.pixelSize: root.themeManager.fontSize(10); opacity: 0.7 }
                        ModernCombo {
                            themeManager: root.themeManager
                            objectName: "modeCombo"
                            Layout.fillWidth: true
                            model: ["自动识别", "22000 (WPA-PBKDF2)", "2500 (WPA-EAPOL)"]
                            currentIndex: root.modeIndex()
                            onCurrentIndexChanged: {
                                // 守卫：索引已等于「模型值映射出的索引」→ 本次变化来自
                                // 模型→视图方向（绑定重算 / applyFromMap），不能再写模型。
                                // 否则模型里合法但下拉框表达不了的 mode 会被静默改写，
                                // 并经 paramsChanged → saveDefault() 落盘覆盖用户配置。
                                if (currentIndex === root.modeIndex())
                                    return
                                root.hashcatConfig.mode = currentIndex === 0 ? 0 : (currentIndex === 1 ? 22000 : 2500)
                                // 重建被本次赋值销毁的绑定（见文件头双向同步说明）
                                currentIndex = Qt.binding(() => root.modeIndex())
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label { text: qsTr("攻击模式"); color: root.themeManager.textPrimary; font.pixelSize: root.themeManager.fontSize(12) }
                        Label { text: qsTr("字典攻击逐条尝试密码，掩码攻击按规则穷举"); color: root.themeManager.textSecondary; font.pixelSize: root.themeManager.fontSize(10); opacity: 0.7 }
                        ModernCombo {
                            themeManager: root.themeManager
                            objectName: "attackCombo"
                            Layout.fillWidth: true
                            model: ["字典 (0)", "掩码 (3)"]
                            currentIndex: root.attackIndex()
                            onCurrentIndexChanged: {
                                if (currentIndex === root.attackIndex())
                                    return
                                root.hashcatConfig.attackMode = currentIndex === 0 ? 0 : 3
                                currentIndex = Qt.binding(() => root.attackIndex())
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label { text: qsTr("设备类型"); color: root.themeManager.textPrimary; font.pixelSize: root.themeManager.fontSize(12) }
                        Label { text: qsTr("选择用于破解的硬件，多设备可并行加速"); color: root.themeManager.textSecondary; font.pixelSize: root.themeManager.fontSize(10); opacity: 0.7 }
                        ModernCombo {
                            themeManager: root.themeManager
                            objectName: "deviceCombo"
                            Layout.fillWidth: true
                            model: ["CPU (1)", "GPU (2)", "CPU+GPU (1,2)", "CPU+GPU+FPGA (1,2,3)"]
                            currentIndex: root.deviceIndex()
                            onCurrentIndexChanged: {
                                if (currentIndex === root.deviceIndex())
                                    return
                                root.hashcatConfig.devices = currentIndex === 0 ? "1" : (currentIndex === 1 ? "2" : (currentIndex === 2 ? "1,2" : "1,2,3"))
                                currentIndex = Qt.binding(() => root.deviceIndex())
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label { text: qsTr("工作负载"); color: root.themeManager.textPrimary; font.pixelSize: root.themeManager.fontSize(12) }
                        Label {
                            // 说清它对谁生效：-w 是 hashcat 的内核启动档位，对**所有**被选中的
                            // OpenCL/CUDA 设备都生效（含 CPU 后端，实测 Accel 随之变化），
                            // 不是 GPU 专属；别让它和下面的「CPU 线程数」看起来像二选一。
                            text: qsTr("hashcat 内核启动档位，GPU 与 CPU 后端都生效。越高越快但更影响系统响应")
                            color: root.themeManager.textSecondary
                            font.pixelSize: root.themeManager.fontSize(10)
                            opacity: 0.7
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }
                        ModernCombo {
                            themeManager: root.themeManager
                            objectName: "workloadCombo"
                            Layout.fillWidth: true
                            model: ["低 (1)", "默认 (2)", "高 (3)", "疯狂 (4)"]
                            // 必须 clamp：配置里越界的 workload（如 5）会算出越界
                            // currentIndex → ComboBox 置 -1 → 若在下面写回就得到
                            // workload=0，绑定重算仍是 -1，于是稳定在 "-w 0"
                            // （hashcat 非法值）且下拉框空白。越界只影响显示，不改配置。
                            currentIndex: root.workloadIndex()
                            onCurrentIndexChanged: {
                                if (currentIndex === root.workloadIndex())
                                    return
                                if (currentIndex < 0)
                                    return
                                root.hashcatConfig.workload = currentIndex + 1
                                currentIndex = Qt.binding(() => root.workloadIndex())
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label { text: qsTr("CPU 线程数"); color: root.themeManager.textPrimary; font.pixelSize: root.themeManager.fontSize(12) }
                        Label {
                            // 0 = 自动（用满全部逻辑线程）。写成手动输入而不是档位下拉：
                            // 写死过 [-1,2,4,6,8,12,16,0]，32 线程机器选不到 20/24 以上，
                            // 4 线程机器上又冒出 6/8/12/16 这些超核心数的档位。
                            text: root.cpuDeviceSelected()
                                  ? qsTr("CPU占用的核心数。0 = 自动（用满全部逻辑核心线程，本机 %1）。并不是所有情况开了CPU都会快，请自行测试！若速度变慢，请调整上面设备类型禁用CPU！").arg(root.hashcatConfig.logicalCpuCount)
                                  : qsTr("当前设备类型不含 CPU，本项不生效")
                            color: root.themeManager.textSecondary
                            font.pixelSize: root.themeManager.fontSize(10)
                            opacity: 0.7
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }
                        ModernSpinBox {
                            themeManager: root.themeManager
                            objectName: "poclCpuCuSpin"
                            Layout.fillWidth: true
                            enabled: root.cpuDeviceSelected()
                            from: 0
                            // 手动输入没有"档位"概念，只给个宽松上界防手滑/溢出。
                            // 刻意不设成逻辑核心数：超线程/压测填超额值是合法用法，
                            // PoCL 自己会调度，且 C++ 侧对任意正值原样透传。
                            to: 1024
                            stepSize: 1
                            // 用 onValueChanged 而非 onValueModified：后者只由用户交互触发，
                            // 程序化改 value（外部改配置、「恢复默认」）就回写不去了。
                            // 写回后 model 变化会让本绑定重算成同一个值，不会成环。
                            value: root.hashcatConfig.poclCpuMaxCu
                            onValueChanged: root.hashcatConfig.poclCpuMaxCu = value
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label { text: qsTr("掩码"); color: root.themeManager.textPrimary; font.pixelSize: root.themeManager.fontSize(12) }
                        Label { text: qsTr("?d=数字 ?l=小写 ?u=大写 ?s=特殊，如 ?d?d?d?d?d?d?d?d = 8位纯数字"); color: root.themeManager.textSecondary; font.pixelSize: root.themeManager.fontSize(10); opacity: 0.7 }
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
                        Label { text: qsTr("附加参数"); color: root.themeManager.textPrimary; font.pixelSize: root.themeManager.fontSize(12) }
                        Label { text: qsTr("传递给 hashcat 的额外命令行参数"); color: root.themeManager.textSecondary; font.pixelSize: root.themeManager.fontSize(10); opacity: 0.7 }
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
            // 默认 true），不锁成非填充就会吃掉剩余高度，把上方参数滚动区挤没。
            // 缺这一行时预览块会一路撑到面板高度上限，命令越长挤得越狠。
            Layout.fillHeight: false
            spacing: 2
            Label {
                text: qsTr("命令行预览")
                font.pixelSize: root.themeManager.fontSize(12)
                color: root.themeManager.textPrimary
                padding: 4
            }
            Rectangle {
                Layout.fillWidth: true
                // 高度只跟内容走（不再被 fillHeight 拉伸），并给一个上限，
                // 命令特别长时不至于把上方参数区顶没
                implicitHeight: Math.min(cmdPreview.implicitHeight + 12, 140)
                Layout.maximumHeight: 140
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
                    font.pixelSize: root.themeManager.fontSize(11)
                    wrapMode: Text.Wrap
                    // 超出上限时省略号收尾（clip 只是裁掉，不能让用户以为命令就这么长）。
                    // 行数上限只由**常量**上限与字号决定，绝不能读 height/implicitHeight：
                    // 那会让「行数 ← 高度 ← 内容高度 ← 行数」形成几何环（Qt 报
                    // "possible QQuickItem::polish() loop"）。
                    maximumLineCount: Math.floor((140 - 12) / (font.pixelSize * 1.4))
                    elide: Text.ElideRight
                }
            }
        }
    }
}
