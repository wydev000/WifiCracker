import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import WifiTools

ApplicationWindow {
    id: root
    visible: true
    width: 1024
    height: 700
    minimumWidth: 900
    minimumHeight: 600
    title: qsTr("WifiTools — WiFi 破解工具 v%1").arg(root.appVersion)

    // 应用版本号（来自 CMake 的 project(VERSION)，经 QCoreApplication::applicationVersion
    // 传进来）。回退值刻意用 "dev" 而非某个数字版本：写死数字必然与真源漂移。
    readonly property string appVersion: Qt.application.version || "dev"
    // 更新日志资源（qt_add_resources 打进 wifitools_lib，ALIAS 固定为 :/CHANGELOG.md）
    readonly property string changelogUrl: "qrc:/CHANGELOG.md"

    // ── 主题（Fusion 样式用 palette 定制，无附加属性）──
    palette.window:          themeManager.surface
    palette.windowText:      themeManager.textPrimary
    palette.base:            themeManager.surfaceAlt
    palette.alternateBase:   themeManager.rowEven
    palette.text:            themeManager.textPrimary
    palette.button:          themeManager.surfaceAlt
    palette.buttonText:      themeManager.textPrimary
    palette.highlight:       themeManager.accent
    palette.highlightedText: "#FFFFFF"
    palette.placeholderText: themeManager.textSecondary
    palette.mid:             themeManager.border

    ThemeManager { id: themeManager; themeMode: AppConfig.themeMode }

    // ── 数据模型 ──
    HandshakeListModel { id: handshakeModel }
    WifiListModel { id: wifiModel }
    DictionaryListModel { id: dictionaryModel }
    LogListModel { id: logModel }
    HashcatConfig { id: hashcatConfig }
    // 「跑过文件」与「已破解文件」列表（跑过页面两个分栏共用同一模型类）
    // 路径固定为工作目录/跑过的/ 下，随工作目录变化自动跟绑
    RanApListModel {
        id: ranModel
        filePath: AppConfig.historyFile
    }
    RanApListModel {
        id: crackedModel
        filePath: AppConfig.crackedFile
        ranFilePath: AppConfig.historyFile
    }

    // ── 握手包勾选变化 → 同步 WIFI 列表过滤 ──
    Connections {
        target: handshakeModel
        function onSelectionChanged() {
            wifiModel.updateEnabledState(handshakeModel.enabledFiles())
        }
        // 握手包被删除/清空 → 同步移除 WIFI 列表中已失去来源的记录
        function onRowsRemoved() {
            wifiModel.pruneToSources(handshakeModel.allFiles())
        }
        function onModelReset() {
            wifiModel.pruneToSources(handshakeModel.allFiles())
        }
    }

    // ── 字典列表变化 → 自动保存到配置（启动恢复时跳过）──
    Connections {
        target: dictionaryModel
        function onRowsInserted() { root.saveDictList() }
        function onRowsRemoved() { root.saveDictList() }
        function onRowsMoved() { root.saveDictList() }
        function onModelReset() { root.saveDictList() }
        function onDataChanged() { root.saveDictList() }
    }

    // ── 参数面板任一参数变化 → 快照持久化到配置 ──
    Connections {
        target: hashcatConfig
        function onParamsChanged() {
            AppConfig.hashcatParams = hashcatConfig.toMap()
            AppConfig.saveDefault()
        }
    }

    PipelineRunner {
        id: runner
        onLogMessage: (line) => {
            let level = 0
            if (line.includes("成功")) level = 1
            else if (line.includes("警告")) level = 2
            else if (line.includes("错误")) level = 3
            logModel.append(line, level)
        }
        onProgressChanged: (stage, msg) => {
            footerBar.statusText = msg
        }
        onCrackStatusChanged: (info) => {
            crackProgress.dictName = info.dict
            crackProgress.speedText = info.speed
            crackProgress.progressValue = info.progress
            crackProgress.progressText = info.progressText
            crackProgress.crackedCount = info.cracked
            crackProgress.totalCount = info.total
            crackProgress.statusText = info.status
            crackProgress.etaText = info.eta
        }
        onPausedChanged: (p) => {
            root.paused = p
            footerBar.paused = p
        }
        onCrackedRecordsReady: (infos) => {
            // 已破解文件键集命中的记录（含密码快照）→ WIFI 列表刷绿 + 右上角/状态栏计数
            wifiModel.applyCrackedInfos(infos)
        }
        onCrackedFileUpdated: () => {
            // 实时新破解已并发入 cracked.txt → 重算绿标（幂等；不再整表 reload，
            // 避免「已破解」卡片滚动位置重置——增量行由 crackedLinesAdded 插入）
            refreshWifiStates()
        }
        onCrackedLinesAdded: (lines) => {
            // 管线已把新行写入 cracked.txt → 只增量插入「已破解」列表
            crackedModel.appendCrackedLines(lines)
        }
        onConvertResultReady: (inputFile, message, success, pairsWritten) => {
            // 更新握手包列表状态
            const normInput = root.normalizePath(inputFile)
            for (let i = 0; i < handshakeModel.rowCount(); ++i) {
                if (root.normalizePath(handshakeModel.data(handshakeModel.index(i, 0), 257)) === normInput) { // FilePathRole
                    handshakeModel.setStatus(i, success ? qsTr("已转换") : qsTr("失败"))
                    break
                }
            }
        }
        onRecordsReady: (records) => {
            // 转换出的握手记录进 WIFI 列表（主线程更新模型，含 hc22000 原始行）
            for (const rec of records) {
                wifiModel.addRecord(rec.mac, rec.essid, rec.sourceFile, rec.line)
            }
            // 同步启用状态（新记录默认 enabled=true，需按当前勾选过滤）
            wifiModel.updateEnabledState(handshakeModel.enabledFiles())
            // 转换期间的来源文件可能已被清空/删除：迟到的记录若残留，
            // 会用旧 MAC 去重"吃掉"再次拖入的同 AP 新文件。按当前握手包列表回收。
            wifiModel.pruneToSources(handshakeModel.allFiles())
        }
        onSkippedApKeysReady: (keys) => {
            // 转换阶段标记历史「已跑过」AP → WIFI 列表「已跳过」开关显示/过滤
            wifiModel.setSkipped(keys)
        }
        onMergeStatsReady: (stats) => {
            // 每文件去重统计 → 更新握手包列表状态（如「5/10去重」）
            for (const s of stats) {
                if (s.total <= 0)
                    continue // 转换失败的文件保留「失败」状态
                const normPath = root.normalizePath(s.filePath)
                for (let i = 0; i < handshakeModel.rowCount(); ++i) {
                    if (root.normalizePath(handshakeModel.data(handshakeModel.index(i, 0), 257)) === normPath) { // FilePathRole
                        const dup = s.total - s.kept
                        handshakeModel.setStatus(i, qsTr("去重") + "「" + dup + "/" + s.total + "」")
                        break
                    }
                }
            }
        }
        onFinished: (code) => {
            root.running = false
            root.paused = false
            footerBar.paused = false
            footerBar.statusText = code === 0 ? qsTr("完成") : qsTr("已停止")
            // 自动追加「跑过/已破解」发生在管线末尾，完成后刷新两个列表视图
            ranModel.reload()
            crackedModel.reload()
            refreshWifiStates()
        }
        onErrorOccurred: (msg) => {
            errorDialog.showMessage(msg)
            errorDialog.open()
        }
    }

    property bool running: false
    property bool paused: false

    // 字典列表加载/保存标志，避免恢复时误触发保存
    property bool loadingDicts: false

    // 路径规范化（Windows 下 QUrl::toLocalFile 用正斜杠，filesystem::path 用反斜杠）
    function normalizePath(p) {
        return String(p).replace(/\\/g, "/")
    }

    // ═══════════════════════════════════════════════════════════════════
    // 菜单栏
    // ═══════════════════════════════════════════════════════════════════
    menuBar: MenuBar {
        palette.windowText: themeManager.textPrimary

        Menu {
            title: qsTr("文件")
            Action { text: qsTr("添加握手包"); shortcut: "Ctrl+O"; enabled: !root.running; onTriggered: addHandshakeDialog.openAtSaved() }
            Action { text: qsTr("添加字典"); shortcut: "Ctrl+D"; enabled: !root.running; onTriggered: addDictDialog.openAtSaved() }
            MenuSeparator {}
            Action { text: qsTr("退出"); onTriggered: root.close() }
        }
        Menu {
            title: qsTr("编辑")
            Action { text: qsTr("全选握手包"); enabled: !root.running; onTriggered: handshakeModel.selectAll(true) }
            Action { text: qsTr("清空日志"); shortcut: "Ctrl+L"; onTriggered: logModel.clear() }
        }
        Menu {
            title: qsTr("视图")
            Menu {
                title: qsTr("主题")
                Action {
                    text: qsTr("跟随系统")
                    checkable: true
                    checked: AppConfig.themeMode === 0
                    onTriggered: { AppConfig.themeMode = 0; AppConfig.saveDefault() }
                }
                Action {
                    text: qsTr("亮色")
                    checkable: true
                    checked: AppConfig.themeMode === 1
                    onTriggered: { AppConfig.themeMode = 1; AppConfig.saveDefault() }
                }
                Action {
                    text: qsTr("暗色")
                    checkable: true
                    checked: AppConfig.themeMode === 2
                    onTriggered: { AppConfig.themeMode = 2; AppConfig.saveDefault() }
                }
            }
        }
        Menu {
            title: qsTr("帮助")
            Action { objectName: "changelogMenuAction"; text: qsTr("更新日志"); onTriggered: changelogDialog.open() }
            MenuSeparator {}
            Action { text: qsTr("关于"); onTriggered: aboutDialog.open() }
        }
    }

    // ═══════════════════════════════════════════════════════════════════
    // 主布局
    // ═══════════════════════════════════════════════════════════════════
    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        anchors.topMargin: 2
        anchors.bottomMargin: 8
        spacing: 6

        TabBar {
            id: leftTabBar
            objectName: "leftTabBar"
            Layout.fillWidth: true
            implicitHeight: 32
            spacing: 4
            leftPadding: 3
            rightPadding: 3
            topPadding: 1
            bottomPadding: 1

            background: Rectangle {
                radius: themeManager.radiusLarge
                color: themeManager.surfaceAlt
            }

            // 现代化胶囊分段控件：圆角容器 + 圆角选中胶囊 + 1px 上下留白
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
                        if (parent.checked) return themeManager.accent
                        if (parent.hovered) return themeManager.textPrimary
                        return themeManager.textSecondary
                    }
                }
                background: Rectangle {
                    radius: themeManager.radiusMedium
                    color: {
                        if (parent.down || parent.checked) return themeManager.surfaceHover
                        if (parent.hovered) return Qt.rgba(themeManager.textPrimary.r,
                                                           themeManager.textPrimary.g,
                                                           themeManager.textPrimary.b, 0.06)
                        return "transparent"
                    }
                }
            }

            TabBtn { text: qsTr("握手包") }
            TabBtn { text: qsTr("已跑过") }
            TabBtn { text: qsTr("字典") }
            TabBtn { text: qsTr("参数") }
            TabBtn { text: qsTr("日志") }
        }

        StackLayout {
            id: leftStack
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: leftTabBar.currentIndex

            // ── 页 0: 握手包 + WIFI（进度条挂在页面底部）──
            ColumnLayout {
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 8

                    HandshakePanel {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        handshakeModel: handshakeModel
                        themeManager: themeManager
                        addHandshakeDialog: addHandshakeDialog
                        runner: runner
                        running: root.running
                        onConvertMergeRequested: (files) => root.autoConvertMerge()
                    }

                    WifiPanel {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        wifiModel: wifiModel
                        themeManager: themeManager
                        running: root.running
                        onAddToRanRequested: (line) => root.addToRanFile(line)
                        onAddToCrackedRequested: (line) => root.addToCrackedFile(line)
                        onRemoveFromRanRequested: (mac, essid) => root.removeFromRanFile(mac, essid)
                        onRemoveFromCrackedRequested: (mac, essid) => root.removeFromCrackedFile(mac, essid)
                        onExportCrackedResult: (count, path) => {
                            if (count < 0)
                                logModel.append(qsTr("[错误] 导出已破解失败：") + path, 3)
                            else if (count === 0)
                                logModel.append(qsTr("[信息] 列表中没有已破解的 AP 可导出"), 0)
                            else
                                logModel.append(qsTr("[信息] 已导出 ") + count
                                               + qsTr(" 个已破解 AP 到 ") + path, 0)
                        }
                    }
                }

                CrackProgressPanel {
                    id: crackProgress
                    themeManager: themeManager
                    running: root.running
                }
            }

            // ── 页 1: 跑过/已破解 管理 ──
            RanApPanel {
                ranModel: ranModel
                crackedModel: crackedModel
                themeManager: themeManager
                running: root.running
                onRanHistoryChanged: root.refreshSkipped()
                onCrackedHistoryChanged: root.refreshWifiStates()
            }

            // ── 页 2: 字典管理 ──
            DictionaryPanel {
                dictionaryModel: dictionaryModel
                themeManager: themeManager
                addDictDialog: addDictDialog
                running: root.running
            }

            // ── 页 3: 参数面板 ──
            ParametersPanel {
                hashcatConfig: hashcatConfig
                dictionaryModel: dictionaryModel
                themeManager: themeManager
            }

            // ── 页 4: 运行日志 ──
            LogPanel {
                logModel: logModel
                themeManager: themeManager
            }
        }
    }

    // ═══════════════════════════════════════════════════════════════════
    // 底部状态栏
    // ═══════════════════════════════════════════════════════════════════
    footer: StatusBar {
        id: footerBar
        running: root.running
        paused: root.paused
        wifiModel: wifiModel
        themeManager: themeManager
        onStartRequested: root.startCrack()
        onStopRequested: runner.cancel()
        onPauseToggleRequested: {
            root.paused = !root.paused
            runner.setPaused(root.paused)
        }
        onFinishRequested: runner.requestFinish()
        onOpenOutputRequested: {
            // 打开工作目录（AppConfig.workDir）
            Qt.openUrlExternally("file:///" + AppConfig.workDir)
        }
    }

    // 工作目录变化 → 跑过/已破解文件重新加载 → 重算 WIFI 状态
    Connections {
        target: AppConfig
        function onHistoryFileChanged() {
            Qt.callLater(() => root.refreshWifiStates())
        }
        function onCrackedFileChanged() {
            Qt.callLater(() => root.refreshWifiStates())
        }
    }

    // ═══════════════════════════════════════════════════════════════════
    // 对话框
    // ═══════════════════════════════════════════════════════════════════
    FileDialog {
        id: addHandshakeDialog
        title: qsTr("选择抓包文件")
        fileMode: FileDialog.OpenFiles
        nameFilters: ["抓包文件 (*.pcap *.pcapng *.cap)", "所有文件 (*.*)"]
        // 记住上次打开的目录：Windows 原生对话框不会把导航结果写回 currentFolder，
        // 只能在接受时记录、打开前写回（见 openAtSaved）
        property url lastFolder: {
            const saved = AppConfig.lastDialogDir("handshake")
            return saved.length > 0 ? saved : ("file:///" + AppConfig.workDir)
        }
        function openAtSaved() {
            currentFolder = lastFolder
            open()
        }
        onAccepted: {
            let paths = []
            for (const url of selectedFiles)
                paths.push(url.toString())
            if (paths.length > 0) {
                // 记录选中的目录，下次打开沿用
                const dir = paths[0].slice(0, paths[0].lastIndexOf("/"))
                if (dir.length > 0) {
                    lastFolder = dir
                    AppConfig.setLastDialogDir("handshake", dir)
                    AppConfig.saveDefault()
                }
                handshakeModel.addFiles(paths)
                root.autoConvertMerge()
            }
        }
    }

    FileDialog {
        id: addDictDialog
        // 必须允许选文件夹：hashcat 把「文件夹」当词表时走字典索引缓存，秒开 GPU；
        // 而直接传单个 .txt 文件会每次重新扫描整个字典建索引（21 GiB 字典实测
        // 要 3~9 分钟才启动 GPU）。详见 PathUtils::toNativeSeparators 的说明。
        title: qsTr("选择字典文件或文件夹")
        fileMode: FileDialog.OpenFiles | FileDialog.OpenFolder
        nameFilters: ["字典文件 (*.txt *.dic *.lst)", "所有文件 (*.*)"]
        property url lastFolder: {
            const saved = AppConfig.lastDialogDir("dict")
            return saved.length > 0 ? saved : ("file:///" + AppConfig.workDir)
        }
        function openAtSaved() {
            currentFolder = lastFolder
            open()
        }
        onAccepted: {
            let paths = []
            for (const url of selectedFiles)
                paths.push(url.toString())
            if (paths.length > 0) {
                const dir = paths[0].slice(0, paths[0].lastIndexOf("/"))
                if (dir.length > 0) {
                    lastFolder = dir
                    AppConfig.setLastDialogDir("dict", dir)
                    AppConfig.saveDefault()
                }
                dictionaryModel.addPaths(paths)
            }
        }
    }

    // ═══════════════════════════════════════════════════════════════════
    // 现代对话框通用部件（页内复用）
    // ═══════════════════════════════════════════════════════════════════

    // 圆角胶囊按钮（primary = 品牌色实底，否则透明 + hover 填充）
    component ModernDialogButton: Button {
        property bool primary: false
        implicitWidth: 84
        implicitHeight: 32
        hoverEnabled: true
        font.pixelSize: 13
        font.bold: primary
        background: Rectangle {
            radius: themeManager.radiusMedium
            color: {
                if (parent.down) return primary ? Qt.darker(themeManager.accent, 1.35) : themeManager.surfaceHover
                if (parent.hovered) return primary ? Qt.darker(themeManager.accent, 1.12) : themeManager.surfaceHover
                return primary ? themeManager.accent : "transparent"
            }
        }
        contentItem: Text {
            text: parent.text
            font: parent.font
            color: primary ? "#FFFFFF" : (parent.hovered ? themeManager.textPrimary : themeManager.textSecondary)
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }

    // 对话框头部：语义色圆角徽标 + 加粗标题（左右留白 16 与内容区对齐）
    component DialogHeader: Item {
        implicitHeight: 52
        property string title: ""
        property color badgeColor: themeManager.accent
        property string glyph: "!"

        Row {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            spacing: 10

            Rectangle {
                width: 26
                height: 26
                anchors.verticalCenter: parent.verticalCenter
                radius: themeManager.radiusSmall
                color: badgeColor
                Text {
                    anchors.centerIn: parent
                    text: glyph
                    color: "#FFFFFF"
                    font.bold: true
                    font.pixelSize: 13
                }
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: title
                color: themeManager.textPrimary
                font.bold: true
                font.pixelSize: 15
            }
        }
    }

    // 对话框底部按钮条：右对齐一排按钮（default property 让调用者直接把按钮写进来）
    component DialogFooterBar: Item {
        default property alias content: btnRow.data
        implicitHeight: 60

        RowLayout {
            id: btnRow
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            spacing: 10

            Item { Layout.fillWidth: true }
        }
    }

    // ═══════════════════════════════════════════════════════════════════
    // 对话框
    // ═══════════════════════════════════════════════════════════════════

    Dialog {
        id: errorDialog
        title: qsTr("错误")
        modal: true
        padding: 16
        property alias text: errorLabel.text
        // 不可用字典条目 [{path, state, reason}]：与 message 分开渲染，最多保留前
        // badPathLimit 条，其余只报总数——单条消息里不拼 \n，译文不必带换行符
        property var badPaths: []
        property int badPathTotal: 0
        readonly property int badPathLimit: 8
        readonly property bool hasBadPaths: badPaths.length > 0

        // 普通错误消息（顺带清掉上一次的路径清单）
        function showMessage(msg) {
            errorLabel.text = msg
            badPaths = []
            badPathTotal = 0
        }

        // 勾选的字典不可用：按「缺失 / 不可读 / 路径异常」分状态汇总，逐条列路径
        function showBadPaths(entries) {
            badPathTotal = entries.length
            badPaths = entries.slice(0, badPathLimit)
            let nMissing = 0
            let nUnreadable = 0
            let nPathError = 0
            for (const e of entries) {
                if (e.state === "missing") nMissing++
                else if (e.state === "unreadable") nUnreadable++
                else nPathError++
            }
            const parts = []
            if (nMissing > 0)
                parts.push(qsTr("缺失 %1 个").arg(nMissing))
            if (nUnreadable > 0)
                parts.push(qsTr("无法读取 %1 个").arg(nUnreadable))
            if (nPathError > 0)
                parts.push(qsTr("路径异常 %1 个").arg(nPathError))
            errorLabel.text = parts.length > 0
                ? qsTr("勾选的字典不可用（%1），已全部跳过，请修正后重试").arg(parts.join(qsTr("、")))
                : qsTr("请至少勾选一个字典")
        }

        // Qt 6.11 下 Dialog 不会自动居中（打开后落在窗口左上角），显式对父级居中
        x: Math.max(0, (parent.width - width) / 2)
        y: Math.max(0, (parent.height - height) / 2)
        background: Rectangle {
            radius: themeManager.radiusLarge
            color: themeManager.surfaceAlt
        }
        header: DialogHeader {
            title: qsTr("错误")
            badgeColor: themeManager.error
            glyph: "!"
        }
        // 固定内容列宽：文本在 open 前设置会触发 implicitWidth 绑定循环（Fusion 样式），固定宽度可规避。
        // 高度同样封顶：无论错误信息多长、坏路径多少，页脚「确定」都不会被顶出窗口；
        // 超长内容在 clip 里截断（完整原文在「日志」页）。
        contentItem: Item {
            implicitWidth: 460
            implicitHeight: Math.min(320, errorCol.implicitHeight)
            ColumnLayout {
                id: errorCol
                width: parent.width
                height: parent.height
                clip: true
                spacing: 8
                Label {
                    id: errorLabel
                    Layout.fillWidth: true
                    Layout.maximumHeight: 160
                    color: themeManager.textPrimary
                    wrapMode: Text.WordWrap
                    elide: Text.ElideRight
                }

                // 不可用字典路径：固定高度 + 内部滚动（参照 LogPanel 的列表写法），
                // 行内用只读可框选的 TextEdit，路径能直接复制
                Item {
                    id: errorPathBox
                    Layout.fillWidth: true
                    Layout.preferredHeight: errorDialog.hasBadPaths ? 160 : 0
                    Layout.minimumHeight: errorDialog.hasBadPaths ? 160 : 0
                    clip: true

                    ListView {
                        id: errorPathView
                        objectName: "errorPathList"
                        anchors.fill: parent
                        anchors.rightMargin: 8 // 右侧给滚动条留位
                        clip: true
                        spacing: 6
                        model: errorDialog.badPaths
                        ScrollBar.vertical: ScrollBar {
                            id: errorPathScrollBar
                            parent: errorPathBox
                            anchors.top: errorPathView.top
                            anchors.bottom: errorPathView.bottom
                            anchors.left: errorPathView.right
                            width: 8
                            policy: ScrollBar.AsNeeded
                        }
                        delegate: Item {
                            width: ListView.view.width
                            height: badPathCol.implicitHeight
                            ColumnLayout {
                                id: badPathCol
                                width: parent.width
                                spacing: 1
                                TextEdit {
                                    objectName: "errorPathRowText"
                                    Layout.fillWidth: true
                                    text: modelData.path
                                    readOnly: true
                                    selectByMouse: true
                                    selectByKeyboard: true
                                    persistentSelection: true
                                    wrapMode: TextEdit.NoWrap
                                    color: themeManager.textPrimary
                                    font.family: themeManager.monoFont
                                    font.pixelSize: 11
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.reason
                                    color: modelData.state === "unreadable"
                                           ? themeManager.warning : themeManager.error
                                    font.pixelSize: 11
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }
                    }
                }

                // 超出显示上限时给出总数，避免用户以为「就这几个」
                Label {
                    visible: errorDialog.badPathTotal > errorDialog.badPaths.length
                    text: qsTr("…共 %1 条，此处仅显示前 %2 条；完整列表见「字典」页")
                              .arg(errorDialog.badPathTotal)
                              .arg(errorDialog.badPaths.length)
                    color: themeManager.textSecondary
                    font.pixelSize: 11
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                }
            }
        }
        footer: DialogFooterBar {
            // 复制按钮：Item 包一层固定占位，无路径时宽度归零，不留空档
            Item {
                Layout.preferredWidth: errorDialog.hasBadPaths ? 96 : 0
                Layout.preferredHeight: 32
                ModernDialogButton {
                    objectName: "errorCopyButton"
                    anchors.fill: parent
                    visible: errorDialog.hasBadPaths
                    text: qsTr("复制路径")
                    onClicked: {
                        dictionaryModel.copyBadPaths()
                        footerBar.statusText = qsTr("已复制 %1 条路径到剪贴板")
                                                .arg(errorDialog.badPathTotal)
                    }
                }
            }
            ModernDialogButton {
                objectName: "errorOkButton"
                text: qsTr("确定")
                primary: true
                onClicked: errorDialog.close()
            }
        }
    }

    Dialog {
        id: aboutDialog
        title: qsTr("关于")
        modal: true
        padding: 16
        x: Math.max(0, (parent.width - width) / 2)
        y: Math.max(0, (parent.height - height) / 2)
        background: Rectangle {
            radius: themeManager.radiusLarge
            color: themeManager.surfaceAlt
        }
        header: DialogHeader {
            title: qsTr("关于")
            badgeColor: themeManager.info
            glyph: "i"
        }
        contentItem: Item {
            implicitWidth: 420
            implicitHeight: aboutCol.implicitHeight
            Column {
                id: aboutCol
                width: parent.width
                spacing: 6
                Label {
                    text: qsTr("WifiTools v%1").arg(root.appVersion)
                    width: parent.width
                    font.bold: true
                    font.pixelSize: 16
                    color: themeManager.textPrimary
                }
                Label {
                    text: qsTr("Qt 6.11 + C++23 + QML")
                    width: parent.width
                    color: themeManager.textSecondary
                }
                Label {
                    text: qsTr("WiFi 握手包批量破解工具（hashcat 前端）")
                    width: parent.width
                    color: themeManager.textPrimary
                }
                Label {
                    text: qsTr("仅限合法授权的 WiFi 测试使用")
                    width: parent.width
                    color: themeManager.error
                    font.bold: true
                }
            }
        }
        footer: DialogFooterBar {
            ModernDialogButton {
                objectName: "aboutOkButton"
                text: qsTr("确定")
                primary: true
                onClicked: aboutDialog.close()
            }
        }
    }

    // ═══════════════════════════════════════════════════════════════════
    // 更新日志（帮助 → 更新日志）
    // 正文直接渲染随程序打包的 doc/CHANGELOG.md（资源 :/CHANGELOG.md，
    // 经 AppInfo.changelogMarkdown 读出并裁掉文档自身的一级标题），
    // 与仓库里的文档是同一份，不存在「程序里的说明与文档不同步」。
    // ═══════════════════════════════════════════════════════════════════
    Dialog {
        id: changelogDialog
        objectName: "changelogDialog"
        title: qsTr("更新日志 v%1").arg(root.appVersion)
        modal: true
        padding: 16
        x: Math.max(0, (parent.width - width) / 2)
        y: Math.max(0, (parent.height - height) / 2)
        background: Rectangle {
            radius: themeManager.radiusLarge
            color: themeManager.surfaceAlt
        }
        header: DialogHeader {
            title: changelogDialog.title
            badgeColor: themeManager.accent
            glyph: "≡"
        }
        contentItem: ScrollView {
            id: changelogScroll
            implicitWidth: 660
            // 高度 + 头尾（52 + 60）与内边距要小于主窗口 700，否则底部被挤出窗口
            implicitHeight: 480
            clip: true
            Text {
                id: changelogText
                objectName: "changelogText"
                // 宽度绑 availableWidth 而不是设 contentWidth：文档里的长路径/长命令
                // 会换行，不需要横向滚动条
                width: changelogScroll.availableWidth
                text: AppInfo.changelogMarkdown
                textFormat: Text.MarkdownText
                wrapMode: Text.WordWrap
                color: themeManager.textPrimary
                font.pixelSize: 12
                lineHeight: 1.35
                onLinkActivated: link => Qt.openUrlExternally(link)
            }
        }
        footer: DialogFooterBar {
            ModernDialogButton {
                objectName: "changelogCloseButton"
                text: qsTr("关闭")
                primary: true
                onClicked: changelogDialog.close()
            }
        }
    }

    // ═══════════════════════════════════════════════════════════════════
    // 逻辑函数
    // ═══════════════════════════════════════════════════════════════════
    function autoConvertMerge() {
        const files = handshakeModel.enabledFiles()
        if (files.length === 0)
            return
        runner.setConfigMap({
            workDir: AppConfig.workDir,
            mergedHashFile: AppConfig.convertOutput,
            inputFiles: files,
            dictPaths: [],
            hashcatToolPath: AppConfig.hashcatTool,
            hcxToolPath: AppConfig.hcxTool,
            historyFile: AppConfig.historyFile,
            crackedFile: AppConfig.crackedFile,
            potfilePath: AppConfig.potfilePath,
            outFile: AppConfig.outFile,
            autoAppendRan: AppConfig.autoAppendRan,
            autoExportCracked: AppConfig.autoExportCracked,
            hashcatParams: hashcatConfig.toMap()
        })
        root.running = true
        runner.startConvertMerge()
    }

    function startCrack() {
        if (root.running)
            return // 正在跑包，忽略重复点击
        if (AppConfig.hashcatTool.toString().length === 0) {
            errorDialog.showMessage(qsTr("未找到 hashcat.exe，请确认 tools/hashcat/hashcat.exe 已随程序部署"))
            errorDialog.open()
            return
        }
        if (AppConfig.hcxTool.toString().length === 0) {
            errorDialog.showMessage(qsTr("未找到 hcxpcapngtool.exe，请确认 tools/ 目录已随程序部署"))
            errorDialog.open()
            return
        }
        const files = handshakeModel.enabledFiles()
        if (files.length === 0) {
            errorDialog.showMessage(qsTr("请至少勾选一个握手包"))
            errorDialog.open()
            return
        }
        // 跑包前按当前磁盘实况重探一遍字典可用性：添加时写下的 exists 只是当时的
        // 快照，拔盘/删文件只有重新 stat 才知道，否则会白等一轮才被管线丢掉
        dictionaryModel.refreshExists()
        if (hashcatConfig.attackMode !== 3 && dictionaryModel.enabledPaths().length === 0) {
            // 勾选里可能全是「不可用」的条目：这类字典会让 hashcat 秒退，
            // 白等一轮，必须点名告诉用户是哪一条（按缺失/不可读/路径异常分状态汇总）
            errorDialog.showBadPaths(dictionaryModel.enabledBadEntries())
            errorDialog.open()
            return
        }
        if (hashcatConfig.attackMode === 3 && hashcatConfig.mask.length === 0) {
            errorDialog.showMessage(qsTr("请输入掩码，如 ?d?d?d?d?d?d?d?d"))
            errorDialog.open()
            return
        }

        // WIFI 列表（内存转换结果）即为待跑集合：取其勾选对应的 hc22000 行直接跑包
        const records = wifiModel.enabledLines()
        if (records.length === 0) {
            errorDialog.showMessage(qsTr("WIFI 列表为空，请先添加并勾选握手包"))
            errorDialog.open()
            return
        }

        // 直接开始跑包（potfile 仍由 hashcat 按 --potfile-path 写入，应用侧不再读取
        // 它判绿；password.txt 由管线并入已破解文件驱动绿标）
        root.doStartCrack()
    }

    function doStartCrack() {
        const files = handshakeModel.enabledFiles()
        const records = wifiModel.enabledLines()
        runner.setConfigMap({
            workDir: AppConfig.workDir,
            mergedHashFile: AppConfig.convertOutput,
            inputFiles: files,
            dictPaths: dictionaryModel.enabledPaths(),
            recordsLines: records,
            hashcatToolPath: AppConfig.hashcatTool,
            hcxToolPath: AppConfig.hcxTool,
            historyFile: AppConfig.historyFile,
            crackedFile: AppConfig.crackedFile,
            potfilePath: AppConfig.potfilePath,
            outFile: AppConfig.outFile,
            autoAppendRan: AppConfig.autoAppendRan,
            autoExportCracked: AppConfig.autoExportCracked,
            hashcatParams: hashcatConfig.toMap()
        })
        runner.start()
        root.running = true
    }

    function saveDictList() {
        if (loadingDicts)
            return
        AppConfig.dictionaryEntries = dictionaryModel.allEntries()
        AppConfig.saveDefault()
    }

    /// 任一列表变化后按当前「跑过」「已破解」两个文件整体重算 WIFI 状态：
    /// 「已跑过」标记 = 跑过 ∪ 已破解；「已破解」绿标 = 已破解。
    /// 必须两步都做：只刷跳过标记时，清空已破解后行会残留「已跑过」。
    function refreshWifiStates() {
        refreshSkipped()
        syncCrackedFromCrackedList()
    }

    // 从「已破解」文件收集全部复合键 (MAC+ESSID)，刷新 WIFI 列表「已破解」标记
    // （实时反馈，增删双向；同一 MAC 不同名字视为不同 WiFi）
    function syncCrackedFromCrackedList() {
        wifiModel.syncCrackedFromKeys(crackedModel.allKeys(), crackedModel.allKeyPasswords())
    }

    // 从两个文件模型收集全部复合键 (MAC+ESSID)，刷新 WIFI 列表「已跑过」标记
    function refreshSkipped() {
        let set = new Set()
        for (const k of ranModel.allKeys())
            set.add(k)
        for (const k of crackedModel.allKeys())
            set.add(k)
        wifiModel.setSkipped(Array.from(set))
    }

    /// 把 WIFI 列表里未破解的 AP 记录到「已跑过」中（line 为 null/空时记录全部启用的未破解项）。
    /// 跑过列表的变化→刷新 WIFI 列表「已跑过」标记（实时反馈）
    function addToRanFile(line) {
        const lines = (line && line.length > 0) ? [line] : wifiModel.enabledUncrackedLines()
        if (lines.length === 0) {
            logModel.append("[信息] WIFI 列表没有可加入「已跑过」中的未破解 AP", 0)
            return
        }
        const added = ranModel.appendLines(lines)
        logModel.append("[信息] 已追加 " + added + " 个未破解 AP 到「已跑过」文件中")
        refreshSkipped()
    }

    /// 把 WIFI 列表里已破解的 AP 记录到「已破解」中（line 为 null/空时记录全部启用的已破解项，
    /// 追加时连带密码写入 5 字段清单格式）。追加后同步 WIFI 列表「已破解」标记（实时反馈）。
    function addToCrackedFile(line) {
        let records
        if (line && line.length > 0) {
            const rec = wifiModel.crackedRecordByLine(line)
            records = (rec && rec.line) ? [rec] : [{ line: line, password: "" }]
        } else {
            records = wifiModel.enabledCrackedRecords()
        }
        if (records.length === 0) {
            logModel.append("[信息] WIFI 列表没有可加入「已破解」中的已破解 AP", 0)
            return
        }
        const added = crackedModel.appendCrackedRecords(records)
        logModel.append("[信息] 已追加 " + added + " 个已破解 AP 到「已破解」文件中")
        // I5：仅被「标记为已破解」但无密码的记录（未经历 hashcat 破解）会在追加时得到
        // 空密码行——提醒其密码需通过 password.txt 补齐（下次转换/跑包并入时回填）
        let emptyPwd = 0
        for (const r of records) {
            if (!r.password || r.password.length === 0)
                emptyPwd++
        }
        if (emptyPwd > 0)
            logModel.append("[警告] 有 " + emptyPwd + " 个已破解 AP 无密码记录（仅标记状态，密码待 password.txt 补齐）", 2)
        refreshWifiStates()
    }

    /// 把 WIFI 列表行内减号对应的 AP 从「已破解」文件移除，并刷新「已破解」标记。
    /// 移除后该行绿标消失、恢复加号（可再次记录）。
    function removeFromCrackedFile(mac, essid) {
        if (crackedModel.removeRecord(mac, essid))
            logModel.append("[信息] 已从「已破解」中移除 " + essid + "（" + mac + "）")
        else
            logModel.append("[信息] 「已破解」中未找到 " + essid + "（" + mac + "），无需移除")
        refreshWifiStates()
    }

    /// 把 WIFI 列表行内减号对应的 AP 从「已跑过」文件移除，并刷新「已跑过」标记。
    /// 移除后该行恢复加号（可再次加入）；已破解项不移除（其「跑过」标记来自已破解文件）。
    function removeFromRanFile(mac, essid) {
        if (ranModel.removeRecord(mac, essid))
            logModel.append("[信息] 已从「已跑过」中移除 " + essid + "（" + mac + "）")
        else
            logModel.append("[信息] 「已跑过」中未找到 " + essid + "（" + mac + "），无需移除")
        refreshSkipped()
    }

    Component.onCompleted: {
        // 启动恢复：参数面板 + 「过滤跑过的」开关
        hashcatConfig.applyFromMap(AppConfig.hashcatParams)
        wifiModel.filterSkipped = AppConfig.filterSkipped
        loadingDicts = true
        dictionaryModel.restoreFromEntries(AppConfig.dictionaryEntries)
        loadingDicts = false
        // 启动时按两个文件首算一次：已破解文件里的 AP 标绿、两个文件里的 AP 标跑过
        ranModel.reload()
        crackedModel.reload()
        refreshWifiStates()
        logModel.append(qsTr("WifiTools 已启动"), 0)
    }
}
