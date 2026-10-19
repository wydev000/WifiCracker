import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import WifiTools

pragma ComponentBehavior: Bound

// 在线猜密码页：TabBar + StackLayout 多页签（对标 CrackWorkspace）。
// 页 0「WiFi」：左（WIFI 列表 + 操作栏 + 进度上下叠）+ 右（网卡/猜测选项上下叠卡）；页 1「字典」；页 2「日志」。
// 猜测选项（超时/循环顺序/首停）收进右侧选项卡片；底部操作栏 + 进度条收进 SplitView 左半部分；
// 右列贯穿整页顶到底。
// objectName 保持 "guessPasswordPage"（tst_MainSmoke 依赖）；workspaceStack count 不变。
// 模型全部自建（OnlineInterfaceModel/OnlineWifiModel/DictionaryListModel/LogListModel
// 新实例），不复用跑包页 Main.dictionaryModel/logModel；OnlineGuessRunner 由 Main.qml
// 常驻持有、经 guessRunner 注入（与 PipelineRunner{id:runner} 同级先例）。
Item {
    id: root
    objectName: "guessPasswordPage"

    required property var themeManager
    property var guessRunner: null
    property bool running: false
    property bool paused: false
    property bool isAdmin: true
    property bool showPasswords: false
    property string progressInfo: qsTr("进度 0/0")
    property string resultInfo: qsTr("已猜中 0 个")

    readonly property alias onlineProgress: onlineProgressArea
    readonly property alias onlineResumeDialog: resumeDialog
    readonly property alias onlineLogModel: onlineLog
    readonly property alias onlineWifiModel: wifiModel
    readonly property alias onlineIfaceModel: ifaceModel
    readonly property alias onlineDictModel: dictModel
    property alias currentIndex: guessTabBar.currentIndex

    OnlineInterfaceModel { id: ifaceModel }
    OnlineWifiModel { id: wifiModel }
    DictionaryListModel { id: dictModel }
    LogListModel { id: onlineLog }

    // 在线字典恢复中标志：恢复时跳过自动保存（与跑包页 loadingDicts 同式）
    property bool loadingOnlineDicts: false

    function saveOnlineDictList() {
        if (loadingOnlineDicts)
            return
        AppConfig.onlineDictionaryEntries = dictModel.allEntries()
        AppConfig.saveDefault()
    }

    // ── 在线字典变化 → 自动保存到配置（启动恢复时跳过，与跑包页字典互不干扰）──
    Connections {
        target: dictModel
        function onRowsInserted() { root.saveOnlineDictList() }
        function onRowsRemoved() { root.saveOnlineDictList() }
        function onRowsMoved() { root.saveOnlineDictList() }
        function onModelReset() { root.saveOnlineDictList() }
        function onDataChanged() { root.saveOnlineDictList() }
    }

    OnlineScanBridge {
        id: scanBridge
        onInterfacesReady: (maps, errorText, locationPermission) => {
            if (locationPermission)
                root.appendLog(qsTr("[警告] 系统位置服务关闭，扫描可能无结果，请前往 ms-settings:privacy-location 开启"), 2)
            if (errorText !== "") {
                root.appendLog(qsTr("[错误] 网卡刷新失败：") + errorText, 3)
                return
            }
            ifaceModel.setInterfaceMaps(maps)
            if (maps.length === 0)
                root.appendLog(qsTr("[警告] 未发现可用无线网卡"), 2)
            else
                root.appendLog(qsTr("发现 ") + maps.length + qsTr(" 个网卡"), 0)
        }
        onNetworksReady: (maps, errorText, locationPermission) => {
            if (locationPermission)
                root.appendLog(qsTr("[警告] 系统位置服务关闭，扫描可能无结果，请前往 ms-settings:privacy-location 开启"), 2)
            if (errorText !== "") {
                root.appendLog(qsTr("[错误] WiFi 扫描失败：") + errorText, 3)
                return
            }
            wifiModel.setNetworkMaps(maps)
            root.appendLog(qsTr("扫描到 ") + maps.length + qsTr(" 个 WiFi"), 0)
        }
    }

    FileDialog {
        id: onlineDictDialog
        // FileDialog.FileMode 没有 OpenFolder：文件走本对话框，文件夹走下方的 FolderDialog。
        title: qsTr("选择字典文件")
        fileMode: FileDialog.OpenFiles
        nameFilters: ["字典文件 (*.txt *.dic *.lst)", "所有文件 (*.*)"]
        function openAtSaved() {
            currentFolder = "file:///" + AppConfig.workDir
            open()
        }
        onAccepted: {
            let paths = []
            for (const url of selectedFiles)
                paths.push(url.toString())
            if (paths.length > 0)
                dictModel.addPaths(paths)
        }
    }

    FolderDialog {
        id: onlineDictFolderDialog
        title: qsTr("选择字典文件夹")
        function openAtSaved() {
            currentFolder = "file:///" + AppConfig.workDir
            open()
        }
        onAccepted: {
            const dir = selectedFolder.toString()
            if (dir.length > 0)
                dictModel.addPaths([dir])
        }
    }

    function appendLog(line, level) {
        onlineLog.append(line, level)
    }

    function markCracked(bssid, ssid, password) {
        wifiModel.setCracked(bssid, ssid, password)
    }

    // 进度/结果概览：进度文件是「每 WiFi 游标」，不是历史累计组合数。
    function refreshProgress() {
        const s = scanBridge.progressSummary(AppConfig.onlineProgressFile)
        root.progressInfo = qsTr("进度 ") + s.traversed + "/" + s.total
        root.resultInfo = qsTr("已猜中 ") + scanBridge.resultCount(AppConfig.onlineResultFile) + qsTr(" 个")
    }

    // 启动时把 已猜中.txt 回灌绿标（按 BSSID，不按 SSID）
    function loadCrackedRecords() {
        wifiModel.applyCrackedRecords(scanBridge.resultRecords(AppConfig.onlineResultFile))
    }

    function setPanelStatus(s) {
        root.onlineProgress.statusText = s
    }

    function startGuess() {
        if (root.running)
            return
        const ifaces = ifaceModel.checkedNames()
        if (ifaces.length === 0) {
            root.setPanelStatus(qsTr("请先勾选网卡"))
            root.appendLog(qsTr("[警告] 未勾选网卡，无法开始"), 2)
            return
        }
        const targets = wifiModel.checkedTargets()
        if (targets.length === 0) {
            root.setPanelStatus(qsTr("请先勾选 WiFi"))
            root.appendLog(qsTr("[警告] 未勾选 WiFi，无法开始"), 2)
            return
        }
        const dicts = dictModel.enabledPaths()
        if (dicts.length === 0) {
            root.setPanelStatus(qsTr("请先添加并勾选字典"))
            root.appendLog(qsTr("[警告] 未勾选字典，无法开始"), 2)
            return
        }
        // 校验通过后才要求 Runner 就绪（Main.qml 常驻注入；缺失只记日志）
        if (!root.guessRunner) {
            root.appendLog(qsTr("[错误] 猜密码任务未就绪"), 3)
            return
        }
        let nicMaps = []
        for (const n of ifaces)
            nicMaps.push({"name": n})
        root.guessRunner.setConfigMap({
            "interfaces": nicMaps,
            "targets": targets,
            "dictPaths": dicts,
            // 结果/进度都在 工作目录/在线猜密码/ 下，与跑包侧零共享
            "resultFile": AppConfig.onlineResultFile,
            "progressFile": AppConfig.onlineProgressFile,
            // 旧版文件只用于一次性迁移 / 停用（不参与新逻辑）
            "legacyPasswordFile": AppConfig.onlinePasswordFile,
            "legacyAttemptedFile": AppConfig.onlineAttemptedFile,
            "tempDir": "",
            "connectTimeoutSec": timeoutSpin.value,
            "disconnectTimeoutSec": discSpin.value,
            "intervalMs": intervalSpin.value * 1000,
            "retryCount": retrySpin.value,
            "loopOrder": loopCombo.currentIndex === 1 ? "wifiOuter" : "passwordOuter",
            "stopOnFirstSuccess": stopCheck.checked
        })
        // 有可续跑进度 → 弹窗询问（保持对话框内，确认后 Runner 侧从进度位置继续）
        if (root.guessRunner.hasResumableProgress()) {
            resumeDialog.infoText = root.guessRunner.resumeInfoText()
            resumeDialog.open()
            return
        }
        root.beginRun(false)
    }

    function beginRun(resume) {
        // 对话框回调与 startGuess 之间 Runner 可能被 Main.qml 卸载：空 guard 保底
        if (!root.guessRunner)
            return
        // 续跑选“否”= 丢弃旧进度从头计；选“是”= Runner 侧从进度位置继续
        if (resume)
            root.guessRunner.setResumeEnabled(true)
        else
            root.guessRunner.discardProgress()
        root.guessRunner.start()
        root.paused = false
        root.running = true
        root.setPanelStatus(qsTr("运行中"))
    }

    function togglePause() {
        if (!root.running || !root.guessRunner)
            return
        // 按方案1：暂停只拦下一次尝试，当前 netsh 走完超时/出结果；
        // 立即给反馈（状态格 + 日志），不干等。
        const toPause = !root.paused
        root.guessRunner.setPaused(toPause)
        root.paused = toPause
        if (toPause) {
            root.setPanelStatus(qsTr("正在暂停（等当前尝试结束）…"))
            root.appendLog(qsTr("已请求暂停：当前尝试结束后停住，可按恢复继续"), 0)
        } else {
            root.appendLog(qsTr("已恢复"), 0)
        }
    }

    function cancelGuess() {
        if (root.guessRunner)
            root.guessRunner.cancel()
    }

    // 续跑确认框：三态——继续上次 / 从头开始 / 取消（不是「是/否」二选一）
    // 旧版把 Esc 与「否」都接到「删断点 + 立刻开跑」，用户想取消反而丢了进度并开始跑。
    Dialog {
        id: resumeDialog
        objectName: "onlineResumeDialog"
        title: qsTr("发现上次进度")
        modal: true
        standardButtons: Dialog.NoButton
        closePolicy: Popup.CloseOnEscape
        property string infoText: ""
        // Qt 6.11 Dialog.contentItem 只能赋 Component/Item：内联 Label 会被整段吞掉；
        // 用 Loader 包一层绑定文案（与 DedupPanel.dedupErrorDialog 同式）。
        contentItem: Loader {
            anchors.fill: parent
            sourceComponent: Label {
                width: parent.width
                wrapMode: Text.WordWrap
                color: root.themeManager.textPrimary
                text: resumeDialog.infoText
            }
        }
        footer: DialogButtonBox {
            Button {
                objectName: "onlineResumeContinueButton"
                text: qsTr("继续上次")
                onClicked: {
                    resumeDialog.close()
                    root.beginRun(true)
                }
            }
            Button {
                objectName: "onlineResumeRestartButton"
                text: qsTr("从头开始")
                onClicked: {
                    resumeDialog.close()
                    root.beginRun(false)
                }
            }
            Button {
                objectName: "onlineResumeCancelButton"
                text: qsTr("取消")
                onClicked: resumeDialog.close()
            }
        }
    }

    // Runner 的每 WiFi 状态直接回填模型（不等刷新列表）；日志/进度在 Main.qml 汇总。
    Connections {
        target: root.guessRunner
        function onTargetStatusChanged(identity, ssid, status, tried, total, note) {
            wifiModel.setTargetStatus(identity, ssid, status, tried, total, note)
        }
        function onAttemptFinished(identity, ssid, outcome, tried, total) {
            wifiModel.setTargetStatus(identity, ssid, "", tried, total, "")
        }
    }

    Component.onCompleted: {
        root.isAdmin = scanBridge.isElevated()
        root.loadCrackedRecords()
        root.refreshProgress()
        scanBridge.refreshInterfaces()
        // 启动恢复：在线字典（路径 + 勾选，与跑包页字典互不干扰）
        root.loadingOnlineDicts = true
        dictModel.restoreFromEntries(AppConfig.onlineDictionaryEntries)
        root.loadingOnlineDicts = false
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 6

        // ── 子页切换（对标 CrackWorkspace.leftTabBar 的胶囊分段样式）──
        TabBar {
            id: guessTabBar
            objectName: "onlineTabBar"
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

            component TabBtn: TabButton {
                id: tabBtn
                implicitHeight: 30
                implicitWidth: 96
                padding: 0
                hoverEnabled: true
                font.pixelSize: 13

                contentItem: Text {
                    text: tabBtn.text
                    font: tabBtn.font
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    color: {
                        if (tabBtn.checked) return root.themeManager.accent
                        if (tabBtn.hovered) return root.themeManager.textPrimary
                        return root.themeManager.textSecondary
                    }
                }
                background: Rectangle {
                    radius: root.themeManager.radiusMedium
                    color: {
                        if (tabBtn.down || tabBtn.checked) return root.themeManager.surfaceHover
                        if (tabBtn.hovered) return Qt.rgba(root.themeManager.textPrimary.r,
                                                           root.themeManager.textPrimary.g,
                                                           root.themeManager.textPrimary.b, 0.06)
                        return "transparent"
                    }
                }
            }

            TabBtn {
                text: qsTr("WiFi")
                ToolTip.text: qsTr("选网卡、扫 WiFi：猜密码的主操作页")
                ToolTip.visible: hovered
                ToolTip.delay: 600
            }
            TabBtn {
                text: qsTr("字典")
                ToolTip.text: qsTr("选密码字典：勾选哪些密码拿去试")
                ToolTip.visible: hovered
                ToolTip.delay: 600
            }
            TabBtn {
                text: qsTr("日志")
                ToolTip.text: qsTr("看运行过程与报错：试到哪、为什么失败都在这")
                ToolTip.visible: hovered
                ToolTip.delay: 600
            }
        }

        // 提示行：灰色说明 + 右侧非管理员徽标（只在 WiFi 页显示；
        // 非管理员徽标仅警告不拦截，只占行尾一小块）
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            visible: guessTabBar.currentIndex === 0
            Label {
                Layout.fillWidth: true
                text: qsTr("在线猜很慢（约数条/分钟），优先离线跑包；一个弱密码先横扫全部勾选 WiFi 再换下一个。")
                color: root.themeManager.textSecondary
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }
            Rectangle {
                visible: !root.isAdmin
                Layout.preferredHeight: 24
                Layout.preferredWidth: adminBadgeLabel.implicitWidth + 20
                Layout.alignment: Qt.AlignVCenter
                radius: root.themeManager.radiusSmall
                color: Qt.rgba(root.themeManager.warning.r, root.themeManager.warning.g,
                               root.themeManager.warning.b, 0.14)
                Label {
                    id: adminBadgeLabel
                    anchors.centerIn: parent
                    text: qsTr("非管理员：连接可能失败")
                    color: root.themeManager.warning
                    font.pixelSize: 12
                    ToolTip.text: qsTr("扫描可用，但连接可能失败；需管理员权限才稳")
                    ToolTip.visible: adminBadgeHover.hovered
                    ToolTip.delay: 600
                    HoverHandler { id: adminBadgeHover }
                }
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: guessTabBar.currentIndex

            // ── 页 0: 左（WiFi + 操作栏 + 进度上下叠）+ 右（网卡/选项上下叠卡顶到底，可拖分隔条调宽）──
            SplitView {
                objectName: "onlineWifiTab"
                orientation: Qt.Horizontal
                spacing: 8

                handle: Item {
                    implicitWidth: 10
                    Rectangle {
                        width: 3
                        radius: 1.5
                        height: parent.height * 0.25
                        anchors.centerIn: parent
                        color: root.themeManager.textDisabled
                        opacity: 0.55
                    }
                }

                // 左：WIFI + 操作栏 + 进度（上下叠放；底部两块收进左半部分）
                ColumnLayout {
                    SplitView.fillWidth: true
                    SplitView.fillHeight: true
                    SplitView.preferredWidth: 500
                    SplitView.minimumWidth: 200
                    spacing: 6

                    // 上：WiFi（过滤框 + 扫描）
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
                                    text: qsTr("WIFI 列表")
                                    font.bold: true
                                    font.pixelSize: 14
                                    color: root.themeManager.textPrimary
                                }
                                Item { Layout.fillWidth: true }
                                Button {
                                    objectName: "onlineScanButton"
                                    text: scanBridge.scanning ? qsTr("扫描中…") : qsTr("扫描")
                                    implicitHeight: 24
                                    enabled: !root.running && !scanBridge.scanning
                                    onClicked: {
                                        const ifs = ifaceModel.checkedNames()
                                        if (ifs.length === 0) {
                                            root.appendLog(qsTr("[警告] 请先勾选网卡再扫描"), 2)
                                            return
                                        }
                                        scanBridge.scanNetworks(ifs)
                                    }
                                    ToolTip.text: qsTr("用已勾选网卡扫描周围 WiFi（需先勾网卡）")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                }
                            }

                            TextField {
                                id: wifiFilter
                                objectName: "onlineWifiFilter"
                                Layout.fillWidth: true
                                implicitHeight: 26
                                placeholderText: qsTr("过滤 SSID…")
                                enabled: !root.running
                                onTextChanged: wifiModel.filterText = text
                                ToolTip.text: qsTr("按名字过滤 WiFi 列表（只隐藏不取消勾选）")
                                ToolTip.visible: hovered
                                ToolTip.delay: 600
                            }

                            ListView {
                                id: wifiView
                                objectName: "onlineWifiListView"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                model: wifiModel
                                delegate: RowLayout {
                                    required property var model
                                    required property int index
                                    // 过滤只隐藏行（visible + 高度归零），不删行、勾选保留
                                    property bool rowShown: wifiFilter.text === ""
                                        || model.ssid.toLowerCase().indexOf(wifiFilter.text.toLowerCase()) >= 0
                                    visible: rowShown
                                    width: wifiView.width
                                    height: visible ? 34 : 0
                                    spacing: 6
                                    ModernCheck {
                                        themeManager: root.themeManager
                                        checked: model.checked
                                        enabled: !root.running
                                        onToggled: wifiModel.setChecked(index, checked)
                                        ToolTip.text: qsTr("勾选此 WiFi 作为猜密码目标（绿点=已连上过）")
                                        ToolTip.visible: hovered
                                        ToolTip.delay: 600
                                    }
                                    Rectangle {
                                        Layout.preferredWidth: 10; Layout.preferredHeight: 10; radius: 5
                                        color: model.cracked ? root.themeManager.success
                                                             : root.themeManager.textDisabled
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 0
                                        Label {
                                            text: model.ssid
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                            font.pixelSize: 12
                                            color: model.cracked ? root.themeManager.success
                                                                 : root.themeManager.textPrimary
                                        }
                                        Label {
                                            // BSSID 是身份键：同名 AP 靠它区分（缺 BSSID 时才退回 SSID）
                                            text: {
                                                let s = (model.bssid === "-" ? qsTr("无 BSSID") : model.bssid)
                                                if (model.tried > 0)
                                                    s += qsTr(" · 已试 ") + model.tried + "/" + model.total
                                                if (model.cracked && model.password !== "")
                                                    s += qsTr(" · ") + (root.showPasswords ? model.password : "••••••")
                                                return s
                                            }
                                            font.pixelSize: 10
                                            color: model.cracked ? root.themeManager.success
                                                                 : root.themeManager.textSecondary
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                        }
                                    }
                                    Label {
                                        text: model.signal + "%"
                                        font.pixelSize: 11
                                        color: root.themeManager.textSecondary
                                    }
                                    Label {
                                        text: model.cracked ? qsTr("已猜中") : model.status
                                        font.pixelSize: 11
                                        color: model.cracked ? root.themeManager.success
                                                             : (model.status === "待重试" ? root.themeManager.warning
                                                                                          : root.themeManager.textSecondary)
                                        Layout.preferredWidth: 52
                                        horizontalAlignment: Text.AlignRight
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                        }
                    }
                    // ── 操作栏：进度/已猜中 + 清进度/打开目录 + 开始/暂停/取消（状态只留进度面板里的「状态」格）──
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Label {
                            objectName: "onlineAttemptedLabel"
                            text: root.progressInfo + qsTr(" · ") + root.resultInfo
                            font.pixelSize: 12
                            color: root.themeManager.textSecondary
                            ToolTip.text: qsTr("进度=已遍历的候选数（按每个 WiFi 各自的游标累计）；已猜中=已猜中.txt 里的条数")
                            ToolTip.visible: attemptedHover.hovered
                            ToolTip.delay: 600
                            HoverHandler { id: attemptedHover }
                        }
                        Button {
                            objectName: "onlineClearAttemptedButton"
                            text: qsTr("清空进度")
                            flat: true
                            implicitHeight: 24
                            enabled: !root.running
                            onClicked: {
                                scanBridge.clearProgress(AppConfig.onlineProgressFile)
                                root.refreshProgress()
                                root.appendLog(qsTr("已清空进度；下次从头开始试（已猜中记录不受影响）"), 0)
                            }
                            ToolTip.text: qsTr("清空每个 WiFi 的断点进度；之后重跑会从第一个密码开始")
                            ToolTip.visible: hovered
                            ToolTip.delay: 600
                        }
                        Button {
                            objectName: "onlineTogglePasswordButton"
                            text: root.showPasswords ? qsTr("隐藏密码") : qsTr("显示密码")
                            flat: true
                            implicitHeight: 24
                            onClicked: root.showPasswords = !root.showPasswords
                            ToolTip.text: qsTr("密码默认打码，点这里才显示明文")
                            ToolTip.visible: hovered
                            ToolTip.delay: 600
                        }
                        Button {
                            objectName: "onlineOpenResultButton"
                            text: qsTr("结果目录")
                            flat: true
                            implicitHeight: 24
                            onClicked: scanBridge.openFolder(AppConfig.workDir + "/在线猜密码")
                            ToolTip.text: qsTr("打开 已猜中.txt 所在目录（与跑包的 cracked.txt 分开存放）")
                            ToolTip.visible: hovered
                            ToolTip.delay: 600
                        }
                        Item { Layout.fillWidth: true }
                        Button {
                            objectName: "onlineStartButton"
                            text: qsTr("开始")
                            implicitHeight: 26
                            enabled: !root.running && !scanBridge.scanning
                            onClicked: root.startGuess()
                            ToolTip.text: qsTr("用已勾选的网卡/WiFi/字典开始猜密码；有上次进度时会先问是否续跑")
                            ToolTip.visible: hovered
                            ToolTip.delay: 600
                        }
                        Button {
                            objectName: "onlinePauseButton"
                            text: root.paused ? qsTr("恢复") : qsTr("暂停")
                            implicitHeight: 26
                            enabled: root.running
                            onClicked: root.togglePause()
                            ToolTip.text: root.paused ? qsTr("从暂停处继续（当前尝试结束后停住，可随时恢复）")
                                                       : qsTr("暂停：当前这次尝试走完就停住，进度不断，可恢复继续")
                            ToolTip.visible: hovered
                            ToolTip.delay: 600
                        }
                        Button {
                            objectName: "onlineCancelButton"
                            text: qsTr("取消")
                            implicitHeight: 26
                            enabled: root.running
                            onClicked: root.cancelGuess()
                            ToolTip.text: qsTr("终止本次任务；进度已落盘，下次开始时可选择从停止位置续跑")
                            ToolTip.visible: hovered
                            ToolTip.delay: 600
                        }
                    }

                    // ── 进度条（左列底部，紧凑模式）──
                    CrackProgressPanel {
                        id: onlineProgressArea
                        objectName: "onlineProgressArea"
                        themeManager: root.themeManager
                        running: root.running
                        compact: true
                        Layout.fillWidth: true
                    }
                }

                // 右：窄列（网卡卡片 + 猜测选项卡片上下并排，共同充满页高；
                // SplitView 右子项：固定 240，用户可拖分隔条加宽）
                ColumnLayout {
                    SplitView.preferredWidth: 320
                    SplitView.minimumWidth: 200
                    SplitView.maximumWidth: 480
                    SplitView.fillHeight: true
                    spacing: 8

                    // 上：网卡（占窄列剩余高度）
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
                                spacing: 4
                                Label {
                                    text: qsTr("网卡")
                                    font.bold: true
                                    font.pixelSize: 14
                                    color: root.themeManager.textPrimary
                                }
                                Item { Layout.fillWidth: true }
                                Button {
                                    text: qsTr("全选")
                                    flat: true
                                    implicitHeight: 22
                                    implicitWidth: 40
                                    leftPadding: 2
                                    rightPadding: 2
                                    topPadding: 2
                                    bottomPadding: 2
                                    font.pixelSize: 11
                                    enabled: !root.running
                                    onClicked: ifaceModel.checkAll(true)
                                    ToolTip.text: qsTr("勾选全部网卡")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                }
                                Button {
                                    text: qsTr("全不选")
                                    flat: true
                                    implicitHeight: 22
                                    implicitWidth: 52
                                    leftPadding: 2
                                    rightPadding: 2
                                    topPadding: 2
                                    bottomPadding: 2
                                    font.pixelSize: 11
                                    enabled: !root.running
                                    onClicked: ifaceModel.checkAll(false)
                                    ToolTip.text: qsTr("取消勾选全部网卡")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                }
                                Button {
                                    objectName: "onlineRefreshIfaceButton"
                                    text: qsTr("刷新")
                                    flat: true
                                    implicitHeight: 22
                                    implicitWidth: 40
                                    leftPadding: 2
                                    rightPadding: 2
                                    topPadding: 2
                                    bottomPadding: 2
                                    font.pixelSize: 11
                                    enabled: !root.running && !scanBridge.scanning
                                    onClicked: scanBridge.refreshInterfaces()
                                    ToolTip.text: qsTr("重新枚举本机无线网卡")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                }
                            }

                            ListView {
                                id: ifaceView
                                objectName: "onlineIfaceListView"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                model: ifaceModel
                                delegate: RowLayout {
                                    required property var model
                                    required property int index
                                    width: ifaceView.width
                                    height: 28
                                    spacing: 6
                                    ModernCheck {
                                        themeManager: root.themeManager
                                        checked: model.checked
                                        enabled: !root.running
                                        onToggled: ifaceModel.setChecked(index, checked)
                                        ToolTip.text: qsTr("勾选此网卡参与猜密码（可多选轮流试）")
                                        ToolTip.visible: hovered
                                        ToolTip.delay: 600
                                    }
                                    Label {
                                        text: model.label
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                        font.pixelSize: 12
                                        color: root.themeManager.textPrimary
                                    }
                                    Label {
                                        text: model.state
                                        font.pixelSize: 11
                                        color: root.themeManager.textSecondary
                                    }
                                }
                            }
                        }
                    }

                    // 下：猜测选项（内容高度，紧贴网卡卡片下方）
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: optionInner.implicitHeight + 24
                        radius: root.themeManager.radiusLarge
                        color: root.themeManager.surfaceAlt

                        ColumnLayout {
                            id: optionInner
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 8

                            Label {
                                text: qsTr("猜测选项")
                                font.bold: true
                                font.pixelSize: 14
                                color: root.themeManager.textPrimary
                            }
                            RowLayout {
                                spacing: 8
                                Label {
                                    text: qsTr("连接超时")
                                    font.pixelSize: 12
                                    color: root.themeManager.textSecondary
                                    Layout.preferredWidth: 56
                                }
                                ModernSpinBox {
                                    id: timeoutSpin
                                    themeManager: root.themeManager
                                    Layout.fillWidth: true
                                    from: 1
                                    to: 120
                                    value: 12
                                    enabled: !root.running
                                    ToolTip.text: qsTr("每次连接等待的最长时间（秒），弱信号可调大；默认 12")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                }
                            }
                            RowLayout {
                                spacing: 8
                                Label {
                                    text: qsTr("断开超时")
                                    font.pixelSize: 12
                                    color: root.themeManager.textSecondary
                                    Layout.preferredWidth: 56
                                }
                                ModernSpinBox {
                                    id: discSpin
                                    themeManager: root.themeManager
                                    Layout.fillWidth: true
                                    from: 1
                                    to: 60
                                    value: 5
                                    enabled: !root.running
                                    ToolTip.text: qsTr("每次断开等待恢复的最长时间（秒）；默认 5")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                }
                            }
                            RowLayout {
                                spacing: 8
                                Label {
                                    text: qsTr("尝试间隔")
                                    font.pixelSize: 12
                                    color: root.themeManager.textSecondary
                                    Layout.preferredWidth: 56
                                }
                                ModernSpinBox {
                                    id: intervalSpin
                                    themeManager: root.themeManager
                                    Layout.fillWidth: true
                                    from: 0
                                    to: 60
                                    value: 3
                                    enabled: !root.running
                                    ToolTip.text: qsTr("两次尝试之间至少间隔多少秒；0=不停顿（太快容易被系统限流）")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                }
                            }
                            RowLayout {
                                spacing: 8
                                Label {
                                    text: qsTr("重试次数")
                                    font.pixelSize: 12
                                    color: root.themeManager.textSecondary
                                    Layout.preferredWidth: 56
                                }
                                ModernSpinBox {
                                    id: retrySpin
                                    themeManager: root.themeManager
                                    Layout.fillWidth: true
                                    from: 0
                                    to: 10
                                    value: 3
                                    enabled: !root.running
                                    ToolTip.text: qsTr("结果无法判定（读不到状态/网卡异常）时同一密码重试几次，仍不确定就留到收尾再试")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                }
                            }
                            ModernCombo {
                                id: loopCombo
                                themeManager: root.themeManager
                                Layout.fillWidth: true
                                model: [qsTr("一码扫全网"), qsTr("一网跑全码")]
                                enabled: !root.running
                                ToolTip.text: qsTr("一码扫全网：一个密码横扫全部 WiFi 再换下一个；一网跑全码：一个 WiFi 跑完字典再换下一个。勾选多张网卡时两种都会并行：一码扫全网 = 同一个密码分给多张卡同时试不同 WiFi；一网跑全码 = 每张卡各自跑完一个 WiFi")
                                ToolTip.visible: hovered
                                ToolTip.delay: 600
                            }
                            ModernCheck {
                                id: stopCheck
                                themeManager: root.themeManager
                                text: qsTr("首个成功即停")
                                checked: false
                                enabled: !root.running
                                ToolTip.text: qsTr("连上任意一个 WiFi 就结束；不勾则扫完所有组合（默认不勾）")
                                ToolTip.visible: hovered
                                ToolTip.delay: 600
                            }
                        }
                    }
                }
            }

            // ── 页 1: 字典（独立实例，不回写跑包页配置）──
            DictionaryPanel {
                objectName: "onlineDictTab"
                dictionaryModel: dictModel
                themeManager: root.themeManager
                addDictDialog: onlineDictDialog
                addDictFolderDialog: onlineDictFolderDialog
                running: root.running
            }

            // ── 页 2: 运行日志 ──
            LogPanel {
                objectName: "onlineLogTab"
                logModel: onlineLog
                themeManager: root.themeManager
            }
        }
    }
}
