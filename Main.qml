import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Dialogs
import WifiCracker

ApplicationWindow {
    id: root
    visible: true
    // 窗口尺寸使用纯 QML 声明式响应式绑定：随缩放比例自动等比缩放
    width: Math.round(1200 * themeManager.uiScale)
    height: Math.round(790 * themeManager.uiScale)
    minimumWidth: Math.round(1160 * themeManager.uiScale)
    minimumHeight: Math.round(620 * themeManager.uiScale)
    // 无边框窗口：标题栏/菜单/窗口按钮全部自绘（ui/TitleBar.qml），拖拽与边缘缩放
    // 走 startSystemMove/startSystemResize（原生系统行为，不断帧、不丢阴影逻辑）。
    font.pixelSize: themeManager.fontSize(12)
    flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowMinimizeButtonHint | Qt.WindowMaximizeButtonHint
    // 透明底色：圆角由下方的 windowSurface 画出，四角透出桌面（见下方说明）
    color: "transparent"
    title: qsTr("WifiCracker — Wifi 破解者 v%1").arg(root.appVersion)

    onClosing: {
        AppConfig.saveDefault();
    }

    // 应用版本号（来自 CMake 的 project(VERSION)，经 QCoreApplication::applicationVersion
    // 传进来）。回退值刻意用 "dev" 而非某个数字版本：写死数字必然与真源漂移。
    readonly property string appVersion: Qt.application.version || "dev"
    // 更新日志资源（qt_add_resources 打进 wificracker_lib，ALIAS 固定为 :/CHANGELOG.md）
    readonly property string changelogUrl: "qrc:/CHANGELOG.md"

    // ── 主题（Fusion 样式用 palette 定制，无附加属性）──
    palette.window: themeManager.surface
    palette.windowText: themeManager.textPrimary
    palette.base: themeManager.surfaceAlt
    palette.alternateBase: themeManager.rowEven
    palette.text: themeManager.textPrimary
    palette.button: themeManager.surfaceAlt
    palette.buttonText: themeManager.textPrimary
    palette.highlight: themeManager.accent
    palette.highlightedText: "#FFFFFF"
    palette.placeholderText: themeManager.textSecondary
    palette.mid: themeManager.border

    ThemeManager {
        id: themeManager
        themeMode: AppConfig.themeMode
        themeColor: AppConfig.themeColor
        fontSizeDelta: AppConfig.fontSizeDelta
        uiScale: AppConfig.uiScale
        useAccentBorder: AppConfig.useAccentBorder
        onUiScaleChanged: {
            if (AppConfig.uiScale !== uiScale) {
                AppConfig.uiScale = uiScale;
                AppConfig.saveDefault();
            }
        }
    }

    Connections {
        target: AppConfig
        function onUiScaleChanged() {
            if (themeManager.uiScale !== AppConfig.uiScale) {
                themeManager.uiScale = AppConfig.uiScale;
            }
        }
        function onUseAccentBorderChanged() {
            if (themeManager.useAccentBorder !== AppConfig.useAccentBorder) {
                themeManager.useAccentBorder = AppConfig.useAccentBorder;
            }
        }
    }

    // 独立可移动非模态主题设置窗口（不遮挡主窗口）
    ThemeWindow {
        id: themeWindow
        themeManager: themeManager
        mainWindow: root
    }

    // 全局缩放快捷键：Ctrl++ 放大，Ctrl+- 缩小，Ctrl+0 重置
    Shortcut {
        sequence: "Ctrl+="
        onActivated: {
            themeManager.zoomIn();
            AppConfig.uiScale = themeManager.uiScale;
            AppConfig.saveDefault();
        }
    }
    Shortcut {
        sequence: "Ctrl++"
        onActivated: {
            themeManager.zoomIn();
            AppConfig.uiScale = themeManager.uiScale;
            AppConfig.saveDefault();
        }
    }
    Shortcut {
        sequence: "Ctrl+-"
        onActivated: {
            themeManager.zoomOut();
            AppConfig.uiScale = themeManager.uiScale;
            AppConfig.saveDefault();
        }
    }
    Shortcut {
        sequence: "Ctrl+0"
        onActivated: {
            themeManager.resetZoom();
            AppConfig.uiScale = themeManager.uiScale;
            AppConfig.saveDefault();
        }
    }

    // ── 数据模型 ──
    HandshakeListModel {
        id: handshakeModel
    }
    WifiListModel {
        id: wifiModel
    }
    CrackTargetTreeModel {
        id: crackTargetModel
        running: root.running
        filterSkipped: AppConfig.filterSkipped
        hideParent: AppConfig.hideParent
        hideEmpty: AppConfig.hideEmpty
        hideDuplicates: AppConfig.hideDuplicates
    }
    DictionaryListModel {
        id: dictionaryModel
    }
    LogListModel {
        id: logModel
    }
    HashcatConfig {
        id: hashcatConfig
    }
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
            wifiModel.updateEnabledState(handshakeModel.enabledFiles());
        }
        // 握手包被删除/清空 → 同步移除 WIFI 列表中已失去来源的记录
        function onRowsRemoved() {
            wifiModel.pruneToSources(handshakeModel.allFiles());
        }
        function onModelReset() {
            wifiModel.pruneToSources(handshakeModel.allFiles());
        }
    }

    // ── 字典列表变化 → 自动保存到配置（启动恢复时跳过）──
    Connections {
        target: dictionaryModel
        function onRowsInserted() {
            root.saveDictList();
        }
        function onRowsRemoved() {
            root.saveDictList();
        }
        function onRowsMoved() {
            root.saveDictList();
        }
        function onModelReset() {
            root.saveDictList();
        }
        function onDataChanged() {
            root.saveDictList();
        }
    }

    // ── 参数面板任一参数变化 → 快照持久化到配置 ──
    Connections {
        target: hashcatConfig
        function onParamsChanged() {
            AppConfig.hashcatParams = hashcatConfig.toMap();
            AppConfig.saveDefault();
        }
    }

    PipelineRunner {
        id: runner
        onLogMessage: line => {
            let level = 0;
            if (line.includes("成功"))
                level = 1;
            else if (line.includes("警告"))
                level = 2;
            else if (line.includes("错误"))
                level = 3;
            logModel.append(line, level);
        }
        onProgressChanged: (stage, msg) => {
            crackWorkspace.statusBar.statusText = msg;
        }
        onCrackStatusChanged: info => {
            crackWorkspace.crackProgress.dictName = info.dict;
            crackWorkspace.crackProgress.speedText = info.speed;
            crackWorkspace.crackProgress.progressValue = info.progress;
            crackWorkspace.crackProgress.progressText = info.progressText;
            crackWorkspace.crackProgress.crackedCount = info.cracked;
            crackWorkspace.crackProgress.totalCount = info.total;
            crackWorkspace.crackProgress.statusText = info.status;
            crackWorkspace.crackProgress.etaText = info.eta;
        }
        onPausedChanged: p => {
            root.paused = p;
        }
        onCrackedRecordsReady: infos => {
            // 已破解文件键集命中的记录（含密码快照）→ 刷绿 + 右上角/状态栏计数
            wifiModel.applyCrackedInfos(infos);
            crackTargetModel.applyCrackedInfos(infos);
        }
        onCrackedFileUpdated: () => {
            // 实时新破解已并发入 cracked.txt → 重算绿标
            refreshWifiStates();
        }
        onCrackedLinesAdded: lines => {
            // 管线已把新行写入 cracked.txt → 只增量插入「已破解」列表
            crackedModel.appendCrackedLines(lines);
        }
        onConvertResultReady: (inputFile, message, success, pairsWritten, exitCode) => {
            // 更新握手包与层级树模型状态
            crackTargetModel.setFileStatusByResult(inputFile, message, success, pairsWritten, exitCode);
            const normInput = root.normalizePath(inputFile);
            for (let i = 0; i < handshakeModel.rowCount(); ++i) {
                if (root.normalizePath(handshakeModel.data(handshakeModel.index(i, 0), 257)) === normInput) { // FilePathRole
                    let st = qsTr("失败");
                    if (success) {
                        st = qsTr("已转换");
                    } else if (exitCode === 0 && pairsWritten === 0) {
                        st = qsTr("无握手包");
                    }
                    handshakeModel.setStatus(i, st);
                    break;
                }
            }
        }
        onRecordsReady: records => {
            // 转换出的握手记录进 WIFI 模型与层级树模型（主线程更新，含 hc22000 原始行与质量评估）
            for (const rec of records) {
                wifiModel.addRecord(rec.mac, rec.essid, rec.sourceFile, rec.line);
                crackTargetModel.addRecord(rec.mac, rec.essid, rec.sourceFile, rec.line, rec.rssi, rec.channel, rec.freqMhz);
            }
            // 同步启用状态
            wifiModel.updateEnabledState(handshakeModel.enabledFiles());
            wifiModel.pruneToSources(handshakeModel.allFiles());
            crackTargetModel.pruneToSources(crackTargetModel.allFiles());
        }
        onSkippedApKeysReady: keys => {
            // 转换阶段标记历史「已跑过」AP
            wifiModel.setSkipped(keys);
            crackTargetModel.setSkipped(keys);
        }
        onMergeStatsReady: stats => {
            // 每文件去重统计 → 更新握手包列表与层级树状态
            for (const s of stats) {
                if (s.total <= 0)
                    continue;
                crackTargetModel.setFileMergeStats(s.filePath, s.kept, s.total);
                const normPath = root.normalizePath(s.filePath);
                for (let i = 0; i < handshakeModel.rowCount(); ++i) {
                    if (root.normalizePath(handshakeModel.data(handshakeModel.index(i, 0), 257)) === normPath) {
                        const dup = s.total - s.kept;
                        handshakeModel.setStatus(i, qsTr("去重") + "「" + dup + "/" + s.total + "」");
                        break;
                    }
                }
            }
        }
        onFinished: code => {
            if (root.converting) {
                root.converting = false;
                crackTargetModel.loading = false;
                crackWorkspace.statusBar.statusText = code === 0 ? qsTr("加载完成") : qsTr("加载已取消");
                return;
            }
            root.running = false;
            root.paused = false;
            crackTargetModel.running = false;
            crackWorkspace.statusBar.statusText = code === 0 ? qsTr("完成") : qsTr("已停止");
            // 自动追加「跑过/已破解」发生在管线末尾，完成后刷新两个列表视图
            ranModel.reload();
            crackedModel.reload();
            refreshWifiStates();
            // 若成功完成且配置了完成后操作，启动倒计时确认弹窗
            if (code === 0 && AppConfig.postCrackAction > 0) {
                postActionCountdownDialog.startCountdown(AppConfig.postCrackAction);
            }
        }
        onErrorOccurred: msg => {
            if (root.converting) {
                root.converting = false;
                crackTargetModel.loading = false;
            }
            errorDialog.showMessage(msg);
            errorDialog.open();
        }
    }

    // ── 在线猜密码 Runner（与 PipelineRunner 同级常驻单例，QML 引擎托管生命期）──
    OnlineGuessRunner {
        id: guessRunner
        onLogMessage: line => {
            // 在线猜密码按行首标记分级（P2-23）：与跑包侧「包含成功」的宽松口径分开，
            // 避免「连接成功：xxx」这类正常行被当成失败、也避免警告被吞。
            let level = 0;
            if (line.startsWith("[错误]"))
                level = 3;
            else if (line.startsWith("[警告]"))
                level = 2;
            else if (line.includes("成功"))
                level = 1;
            else if (line.startsWith("[信息]"))
                level = 0;
            onlineGuessPage.appendLog(line, level);
        }
        onProgressChanged: msg => {
            // 短状态进进度面板的「状态」格（按钮行不再设状态文字，状态只留一处）
            onlineGuessPage.setPanelStatus(msg);
        }
        onGuessStatusChanged: info => {
            onlineGuessPage.onlineProgress.dictName = info.dict;
            onlineGuessPage.onlineProgress.speedText = info.speed;
            onlineGuessPage.onlineProgress.progressValue = info.progress;
            onlineGuessPage.onlineProgress.progressText = info.progressText;
            onlineGuessPage.onlineProgress.crackedCount = info.cracked;
            onlineGuessPage.onlineProgress.totalCount = info.total;
            onlineGuessPage.onlineProgress.statusText = info.status;
            onlineGuessPage.onlineProgress.etaText = info.eta;
        }
        onNetworkCracked: (bssid, ssid, password) => {
            onlineGuessPage.markCracked(bssid, ssid, password);
        }
        onFinished: code => {
            onlineGuessPage.running = false;
            onlineGuessPage.paused = false;
            onlineGuessPage.setPanelStatus(code === 0 ? qsTr("完成") : qsTr("已停止"));
            onlineGuessPage.refreshProgress();
        }
    }

    property bool running: false
    property bool converting: false
    property bool paused: false

    // 字典列表加载/保存标志，避免恢复时误触发保存
    property bool loadingDicts: false

    // 路径规范化（Windows 下 QUrl::toLocalFile 用正斜杠，filesystem::path 用反斜杠）
    function normalizePath(p) {
        return String(p).replace(/\\/g, "/");
    }

    // ═══════════════════════════════════════════════════════════════════
    // 无边框窗口框架：整窗一张圆角卡片（windowSurface）+ 自绘标题栏 + 边缘缩放 + 主布局
    // 原生 menuBar 已并入标题栏（无边框下系统菜单栏不再可用）：原 Action 的 objectName
    // 与触发逻辑原样搬入 ui/TitleBar.qml，这里的信号槽即原来 menuBar 回调的落点。
    //
    // 窗口本身 color 设为透明：真正的圆角由 windowSurface 画出来，四个角透出桌面。
    // 若窗口用不透明底色，方角内容会盖住系统（DWM）自己的圆角，出现"圆角里塞着方块"。
    // 最大化时 radius 归零，避免屏幕四角露出透明缺口。
    // ═══════════════════════════════════════════════════════════════════
    Rectangle {
        id: windowSurface
        objectName: "windowSurface"
        anchors.fill: parent
        radius: root.visibility === Window.Maximized ? 0 : themeManager.radiusLarge
        color: themeManager.surface
        // 外框描边：与设置窗口 ThemeWindow 一致，采用 1.5px 主题突出色。
        // 内部 contentWrapper 设置 margins: 1 向内缩进 1 像素，避免顶边与侧边被遮挡。
        // 最大化时描边归零。
        border.width: root.visibility === Window.Maximized ? 0 : 1.5
        border.color: themeManager.windowFrame
        // ⚠️ Item.clip 只按**矩形**边界裁剪，不按本矩形的 radius 裁圆角：
        // 顶部两角由 TitleBar 自己的 topLeftRadius/topRightRadius 画，
        // 底部两角由贴边卡片（SideRail 等）自带的 radius 画。
        clip: true
        // QML 自绘阴影（叠在 DWM 系统阴影之上）：系统阴影浓度不可调，
        // 无边框窗口那层太淡。RectangularShadow 跟着容器的圆角走，
        // 最大化时隐藏（全屏不需要阴影）。边距/模糊走 themeManager。
        layer.enabled: root.visibility !== Window.Maximized
        layer.effect: MultiEffect {
            shadowEnabled: root.visibility !== Window.Maximized
            shadowColor: themeManager.windowShadowColor
            shadowOpacity: themeManager.windowShadowOpacity
            shadowBlur: themeManager.windowShadowBlur
            shadowScale: 1.0
        }

        Item {
            id: contentWrapper
            anchors.fill: parent
            anchors.margins: root.visibility === Window.Maximized ? 0 : 1

            Item {
                id: scaledContent
                width: parent.width / themeManager.uiScale
                height: parent.height / themeManager.uiScale
                scale: themeManager.uiScale
                transformOrigin: Item.TopLeft

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0

                    TitleBar {
                id: titleBar
                objectName: "titleBar"
                Layout.fillWidth: true
                Layout.preferredHeight: 34
                window: root
                themeManager: themeManager
                windowTitle: root.title
                running: root.running
                themeMode: AppConfig.themeMode
                themeColor: AppConfig.themeColor
                fontSizeDelta: AppConfig.fontSizeDelta
                uiScale: AppConfig.uiScale
                onAddHandshakeRequested: addHandshakeDialog.openAtSaved()
                onAddHandshakeFolderRequested: addHandshakeFolderDialog.openAtSaved()
                onAddDictRequested: addDictDialog.openAtSaved()
                onSelectAllRequested: {
                    handshakeModel.selectAll(true);
                    crackTargetModel.selectAll(true);
                }
                onClearLogRequested: logModel.clear()
                onThemeModeRequested: mode => {
                    AppConfig.themeMode = mode;
                    AppConfig.saveDefault();
                }
                onThemeColorRequested: colorIdx => {
                    AppConfig.themeColor = colorIdx;
                    AppConfig.saveDefault();
                }
                onFontSizeDeltaRequested: delta => {
                    AppConfig.fontSizeDelta = delta;
                    AppConfig.saveDefault();
                }
                onUiScaleRequested: scale => {
                    AppConfig.uiScale = scale;
                    AppConfig.saveDefault();
                }
                onOpenThemeSettingsRequested: themeWindow.toggleFloating(root)
                onOpenChangelogRequested: changelogDialog.open()
                onOpenAboutRequested: aboutDialog.open()
            }

            // ── 主内容：左侧版块导航 + 右侧版块栈 ──
            // 顶边留 4px：内容不贴着标题栏，圆角才有"窗口"的样子。
            // 底部不留白：窗口下沿的 2px 间隙交给跑包页的状态栏（见 ui/StatusBar.qml），
            // 只在该页内部留，整体仍然贴到窗口边。
            // 左右留白为 0：外圈那层底色边（旧版的 8px margin）在圆角容器里像个多余的框，
            // 卡片直接贴到窗口边即可，边距由各卡片自身的 padding 负责。
            RowLayout {
                objectName: "contentArea"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.topMargin: 4
                spacing: 6

                SideRail {
                    id: sideRail
                    objectName: "sideRail"
                    Layout.preferredWidth: sideRail.collapsed ? 56 : 100
                    Layout.fillHeight: true
                    themeManager: themeManager
                    currentIndex: workspaceStack.currentIndex
                    collapsed: AppConfig.sideRailCollapsed
                    onIndexRequested: index => {
                        workspaceStack.currentIndex = index;
                    }
                    onToggleCollapsedRequested: {
                        AppConfig.sideRailCollapsed = !AppConfig.sideRailCollapsed;
                        AppConfig.saveDefault();
                    }
                }

                StackLayout {
                    id: workspaceStack
                    objectName: "workspaceStack"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.rightMargin: 2
                    Layout.bottomMargin: 2
                    currentIndex: 0

                    // ── 版块 0: 跑包（原顶部 TabBar + leftStack 整块搬入 CrackWorkspace）──
                    CrackWorkspace {
                        id: crackWorkspace
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        handshakeModel: handshakeModel
                        wifiModel: wifiModel
                        crackTargetModel: crackTargetModel
                        dictionaryModel: dictionaryModel
                        logModel: logModel
                        hashcatConfig: hashcatConfig
                        ranModel: ranModel
                        crackedModel: crackedModel
                        themeManager: themeManager
                        addHandshakeDialog: addHandshakeDialog
                        addHandshakeFolderDialog: addHandshakeFolderDialog
                        addDictDialog: addDictDialog
                        addDictFolderDialog: addDictFolderDialog
                        runner: runner
                        running: root.running
                        paused: root.paused
                        onConvertMergeRequested: files => root.autoConvertMerge()
                        onAddToRanRequested: line => root.addToRanFile(line)
                        onAddToCrackedRequested: line => root.addToCrackedFile(line)
                        onRemoveFromRanRequested: (mac, essid) => root.removeFromRanFile(mac, essid)
                        onRemoveFromCrackedRequested: (mac, essid) => root.removeFromCrackedFile(mac, essid)
                        onExportCrackedResult: (count, path) => {
                            if (count < 0)
                                logModel.append(qsTr("[错误] 导出已破解失败：") + path, 3);
                            else if (count === 0)
                                logModel.append(qsTr("[信息] 列表中没有已破解的 AP 可导出"), 0);
                            else
                                logModel.append(qsTr("[信息] 已导出 ") + count + qsTr(" 个已破解 AP 到 ") + path, 0);
                        }
                        onRanHistoryChanged: root.refreshSkipped()
                        onCrackedHistoryChanged: root.refreshWifiStates()
                        onStartRequested: root.startCrack()
                        onStopRequested: runner.cancel()
                        onPauseToggleRequested: {
                            root.paused = !root.paused;
                            runner.setPaused(root.paused);
                        }
                        onFinishRequested: runner.requestFinish()
                        onOpenOutputRequested: {
                            // 打开工作目录（AppConfig.workDir）
                            Qt.openUrlExternally("file:///" + AppConfig.workDir);
                        }
                    }

                    // ── 版块 1: 猜密码（在线猜密码真实页）──
                    OnlineGuessPage {
                        id: onlineGuessPage
                        objectName: "guessPasswordPage"
                        themeManager: themeManager
                        guessRunner: guessRunner
                        running: false
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                    }

                    // ── 版块 2: 握手包工具（转换/过滤真实页，PLAN-PACKET-TOOL）──
                    PacketToolPage {
                        objectName: "packetToolPage"
                        themeManager: themeManager
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                    }

                    // ── 版块 3: 字典工具 ──
                    DictionaryToolPage {
                        objectName: "dictToolPage"
                        themeManager: themeManager
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                    }

                }
            } // RowLayout（主内容）
                } // ColumnLayout（标题栏 + 主内容）
            } // scaledContent
        } // contentWrapper

        EdgeZone {
            objectName: "edgeLeft"
            edge: Qt.LeftEdge
            width: 5
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            visible: root.visibility !== Window.Maximized
        }
        // 右边沿：从标题栏（34px）下方起算，上方留给窗口按钮
        EdgeZone {
            objectName: "edgeRight"
            edge: Qt.RightEdge
            width: 5
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.topMargin: titleBar.height * themeManager.uiScale
            anchors.bottom: parent.bottom
            visible: root.visibility !== Window.Maximized
        }
        // 顶边沿：右端在窗口按钮区前截断，避免盖住按钮点击
        EdgeZone {
            objectName: "edgeTop"
            edge: Qt.TopEdge
            height: 5
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.rightMargin: 200 * themeManager.uiScale
            visible: root.visibility !== Window.Maximized
        }
        EdgeZone {
            objectName: "edgeBottom"
            edge: Qt.BottomEdge
            height: 5
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            visible: root.visibility !== Window.Maximized
        }
        EdgeZone {
            objectName: "cornerLT"
            edge: Qt.LeftEdge | Qt.TopEdge
            width: 14
            height: 14
            anchors.left: parent.left
            anchors.top: parent.top
            visible: root.visibility !== Window.Maximized
        }
        EdgeZone {
            objectName: "cornerRT"
            edge: Qt.RightEdge | Qt.TopEdge
            width: 14
            height: 14
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.topMargin: titleBar.height * themeManager.uiScale
            visible: root.visibility !== Window.Maximized
        }
        EdgeZone {
            objectName: "cornerLB"
            edge: Qt.LeftEdge | Qt.BottomEdge
            width: 14
            height: 14
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            visible: root.visibility !== Window.Maximized
        }
        EdgeZone {
            objectName: "cornerRB"
            edge: Qt.RightEdge | Qt.BottomEdge
            width: 14
            height: 14
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            visible: root.visibility !== Window.Maximized
        }
    } // windowSurface（圆角卡片）

    // ── 无边框边缘/四角缩放（全部 8 个方向，原生 startSystemResize 手感）──
    // 放在 windowSurface 内（clip 已开）：热区被裁到圆角以内，不会溢出到圆角之外。
    // 右侧/顶部避开标题栏窗口按钮区，避免盖住最小化/最大化/关闭的点击：
    // 右边沿从标题栏下方起算，顶边沿右端在按钮区前截断。
    // 四角热区取 14px：容器 radius 是 12，圆角会切掉最外的一小圈，
    // 热区做大些，保证圆角处仍然好抓。最大化时整组隐藏（边缘行为交回系统）。
    component EdgeZone: MouseArea {
        property int edge: 0
        hoverEnabled: true
        cursorShape: {
            if (edge === (Qt.LeftEdge | Qt.TopEdge) || edge === (Qt.RightEdge | Qt.BottomEdge))
                return Qt.SizeFDiagCursor;
            if (edge === (Qt.RightEdge | Qt.TopEdge) || edge === (Qt.LeftEdge | Qt.BottomEdge))
                return Qt.SizeBDiagCursor;
            if (edge === Qt.LeftEdge || edge === Qt.RightEdge)
                return Qt.SizeHorCursor;
            return Qt.SizeVerCursor;
        }
        onPressed: mouse => {
            if (mouse.button === Qt.LeftButton)
                root.startSystemResize(edge);
        }
    }

    // ── 窗口轮廓线顶层覆盖（与设置窗口一致使用 1.5px 主题突出色）──
    // 透明填充 + 1.5px 描边，与 windowSurface 同圆角、最大化时同步归零。
    // 本层无 MouseArea，不拦截点击/缩放（事件透传给下方的 EdgeZone 与内容）。
    Rectangle {
        id: windowFrame
        objectName: "windowFrame"
        anchors.fill: parent
        radius: root.visibility === Window.Maximized ? 0 : themeManager.radiusLarge
        color: "transparent"
        border.width: root.visibility === Window.Maximized ? 0 : 1.5
        border.color: themeManager.windowFrame
        z: 999
    }

    // 工作目录变化 → 跑过/已破解文件重新加载 → 重算 WIFI 状态
    Connections {
        target: AppConfig
        function onHistoryFileChanged() {
            Qt.callLater(() => root.refreshWifiStates());
        }
        function onCrackedFileChanged() {
            Qt.callLater(() => root.refreshWifiStates());
        }
    }

    // ═══════════════════════════════════════════════════════════════════
    // 对话框
    // ═══════════════════════════════════════════════════════════════════
    FileDialog {
        id: addHandshakeDialog
        title: qsTr("选择抓包或哈希文件")
        fileMode: FileDialog.OpenFiles
        nameFilters: [
            qsTr("所有支持的格式 (*.pcap *.pcapng *.cap *.hccapx *.hc22000 *.22000)"),
            qsTr("抓包文件 (*.pcap *.pcapng *.cap)"),
            qsTr("哈希文件 (*.hccapx *.hc22000 *.22000)"),
            qsTr("所有文件 (*.*)")
        ]
        // 记住上次打开的目录：Windows 原生对话框不会把导航结果写回 currentFolder，
        // 只能在接受时记录、打开前写回（见 openAtSaved）
        property url lastFolder: {
            const saved = AppConfig.lastDialogDir("handshake");
            return saved.length > 0 ? saved : ("file:///" + AppConfig.workDir);
        }
        function openAtSaved() {
            currentFolder = lastFolder;
            open();
        }
        onAccepted: {
            let paths = [];
            for (const url of selectedFiles)
                paths.push(url.toString());
            if (paths.length > 0) {
                // 记录选中的目录，下次打开沿用
                const dir = paths[0].slice(0, paths[0].lastIndexOf("/"));
                if (dir.length > 0) {
                    lastFolder = dir;
                    AppConfig.setLastDialogDir("handshake", dir);
                    AppConfig.saveDefault();
                }
                handshakeModel.addFiles(paths);
                crackTargetModel.addFiles(paths);
                root.autoConvertMerge();
            }
        }
    }

    FolderDialog {
        id: addHandshakeFolderDialog
        title: qsTr("选择包含握手包的文件夹")
        property url lastFolder: {
            const saved = AppConfig.lastDialogDir("handshake");
            return saved.length > 0 ? saved : ("file:///" + AppConfig.workDir);
        }
        function openAtSaved() {
            currentFolder = lastFolder;
            open();
        }
        onAccepted: {
            const dir = selectedFolder.toString();
            if (dir.length > 0) {
                lastFolder = dir;
                AppConfig.setLastDialogDir("handshake", dir);
                AppConfig.saveDefault();
                const paths = [dir];
                handshakeModel.addFiles(paths);
                const newPackets = crackTargetModel.addPaths(paths);
                if (newPackets.length > 0) {
                    root.autoConvertMerge();
                }
            }
        }
    }

    FileDialog {
        id: addDictDialog
        // FileDialog.FileMode 只有 OpenFile/OpenFiles/SaveFile，没有 OpenFolder：
        // 文件走本对话框多选，文件夹走下面的 addDictFolderDialog（FolderDialog）。
        // 文件夹当词表时 hashcat 走字典索引缓存秒开 GPU；直接传单个 .txt 会每次
        // 重新扫描整个字典建索引（21 GiB 实测 3~9 分钟才启动 GPU）。
        // 详见 PathUtils::toNativeSeparators 的说明。
        title: qsTr("选择字典文件")
        fileMode: FileDialog.OpenFiles
        nameFilters: ["字典文件 (*.txt *.dic *.lst)", "所有文件 (*.*)"]
        property url lastFolder: {
            const saved = AppConfig.lastDialogDir("dict");
            return saved.length > 0 ? saved : ("file:///" + AppConfig.workDir);
        }
        function openAtSaved() {
            currentFolder = lastFolder;
            open();
        }
        onAccepted: {
            let paths = [];
            for (const url of selectedFiles)
                paths.push(url.toString());
            if (paths.length > 0) {
                const dir = paths[0].slice(0, paths[0].lastIndexOf("/"));
                if (dir.length > 0) {
                    lastFolder = dir;
                    AppConfig.setLastDialogDir("dict", dir);
                    AppConfig.saveDefault();
                }
                dictionaryModel.addPaths(paths);
            }
        }
    }

    FolderDialog {
        id: addDictFolderDialog
        title: qsTr("选择字典文件夹")
        function openAtSaved() {
            const saved = AppConfig.lastDialogDir("dict");
            currentFolder = saved.length > 0 ? saved : ("file:///" + AppConfig.workDir);
            open();
        }
        onAccepted: {
            const dir = selectedFolder.toString();
            if (dir.length > 0) {
                AppConfig.setLastDialogDir("dict", dir);
                AppConfig.saveDefault();
                dictionaryModel.addPaths([dir]);
            }
        }
    }

    // ═══════════════════════════════════════════════════════════════════
    // 现代对话框通用部件（页内复用）
    // ═══════════════════════════════════════════════════════════════════

    // 圆角胶囊按钮（primary = 品牌色实底，否则透明 + hover 填充）
    component ModernDialogButton: Button {
        property bool primary: false
        implicitWidth: Math.round(84 * themeManager.uiScale)
        implicitHeight: Math.round(32 * themeManager.uiScale)
        hoverEnabled: true
        font.pixelSize: Math.round(themeManager.fontSize(13) * themeManager.uiScale)
        font.bold: primary
        background: Rectangle {
            radius: Math.round(themeManager.radiusMedium * themeManager.uiScale)
            color: {
                if (parent.down)
                    return primary ? Qt.darker(themeManager.accent, 1.35) : themeManager.surfaceHover;
                if (parent.hovered)
                    return primary ? Qt.darker(themeManager.accent, 1.12) : themeManager.surfaceHover;
                return primary ? themeManager.accent : "transparent";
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

    // 对话框头部：语义色圆角徽标 + 大字号加粗标题 + 右上角关闭按钮 + 底部分割线
    component DialogHeader: Item {
        id: headerRoot
        implicitHeight: Math.round(56 * themeManager.uiScale)
        property string title: ""
        property color badgeColor: themeManager.accent
        property string glyph: "!"
        property var targetDialog: null
        signal closeClicked()

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: Math.round(16 * themeManager.uiScale)
            anchors.rightMargin: Math.round(10 * themeManager.uiScale)
            spacing: Math.round(12 * themeManager.uiScale)

            Rectangle {
                Layout.preferredWidth: Math.round(28 * themeManager.uiScale)
                Layout.preferredHeight: Math.round(28 * themeManager.uiScale)
                Layout.alignment: Qt.AlignVCenter
                radius: Math.round(themeManager.radiusSmall * themeManager.uiScale)
                color: headerRoot.badgeColor
                Text {
                    anchors.centerIn: parent
                    text: headerRoot.glyph
                    color: "#FFFFFF"
                    font.bold: true
                    font.pixelSize: Math.round(themeManager.fontSize(14) * themeManager.uiScale)
                }
            }
            Label {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                text: headerRoot.title
                color: themeManager.textPrimary
                font.bold: true
                font.pixelSize: Math.round(themeManager.fontSize(17) * themeManager.uiScale)
                elide: Text.ElideRight
            }
            Button {
                Layout.preferredWidth: Math.round(32 * themeManager.uiScale)
                Layout.preferredHeight: Math.round(28 * themeManager.uiScale)
                Layout.alignment: Qt.AlignVCenter
                hoverEnabled: true
                background: Rectangle {
                    radius: Math.round(themeManager.radiusSmall * themeManager.uiScale)
                    color: parent.hovered ? "#E81123" : "transparent"
                }
                contentItem: Text {
                    text: "✕"
                    font.pixelSize: Math.round(themeManager.fontSize(12) * themeManager.uiScale)
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    color: parent.hovered ? "#FFFFFF" : themeManager.textSecondary
                }
                onClicked: {
                    headerRoot.closeClicked();
                    if (headerRoot.targetDialog) {
                        headerRoot.targetDialog.close();
                    }
                }
            }
        }

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: themeManager.border
            opacity: 0.35
        }
    }

    // 对话框底部按钮条：右对齐一排按钮（default property 让调用者直接把按钮写进来）
    component DialogFooterBar: Item {
        default property alias content: btnRow.data
        implicitHeight: Math.round(60 * themeManager.uiScale)

        RowLayout {
            id: btnRow
            anchors.fill: parent
            anchors.leftMargin: Math.round(16 * themeManager.uiScale)
            anchors.rightMargin: Math.round(16 * themeManager.uiScale)
            spacing: Math.round(10 * themeManager.uiScale)

            Item {
                Layout.fillWidth: true
            }
        }
    }

    // ═══════════════════════════════════════════════════════════════════
    // 对话框
    // ═══════════════════════════════════════════════════════════════════

    Dialog {
        id: errorDialog
        title: qsTr("错误")
        modal: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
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
            errorLabel.text = msg;
            badPaths = [];
            badPathTotal = 0;
        }

        // 勾选的字典不可用：按「缺失 / 不可读 / 路径异常」分状态汇总，逐条列路径
        function showBadPaths(entries) {
            badPathTotal = entries.length;
            badPaths = entries.slice(0, badPathLimit);
            let nMissing = 0;
            let nUnreadable = 0;
            let nPathError = 0;
            for (const e of entries) {
                if (e.state === "missing")
                    nMissing++;
                else if (e.state === "unreadable")
                    nUnreadable++;
                else
                    nPathError++;
            }
            const parts = [];
            if (nMissing > 0)
                parts.push(qsTr("缺失 %1 个").arg(nMissing));
            if (nUnreadable > 0)
                parts.push(qsTr("无法读取 %1 个").arg(nUnreadable));
            if (nPathError > 0)
                parts.push(qsTr("路径异常 %1 个").arg(nPathError));
            errorLabel.text = parts.length > 0 ? qsTr("勾选的字典不可用（%1），已全部跳过，请修正后重试").arg(parts.join(qsTr("、"))) : qsTr("请至少勾选一个字典");
        }

        // 显式挂载到 Overlay 并居中，避免在顶层 Window 中因 parent.width 为 NaN 导致弹窗落在左上角
        parent: Overlay.overlay ? Overlay.overlay : root
        x: Math.round(((parent ? parent.width : root.width) - width) / 2)
        y: Math.round(((parent ? parent.height : root.height) - height) / 2)
        background: Rectangle {
            radius: Math.round(themeManager.radiusLarge * themeManager.uiScale)
            color: themeManager.surfaceAlt
            border.color: themeManager.windowFrame
            border.width: 1.5
        }
        header: DialogHeader {
            title: qsTr("错误")
            badgeColor: themeManager.error
            glyph: "!"
            targetDialog: errorDialog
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
                        anchors.rightMargin: 12 // 右侧给滚动条留位
                        clip: true
                        spacing: 6
                        model: errorDialog.badPaths
                        ScrollBar.vertical: ScrollBar {
                            id: errorPathScrollBar
                            parent: errorPathBox
                            anchors.top: errorPathView.top
                            anchors.bottom: errorPathView.bottom
                            anchors.left: errorPathView.right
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
                                    font.pixelSize: themeManager.fontSize(11)
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.reason
                                    color: modelData.state === "unreadable" ? themeManager.warning : themeManager.error
                                    font.pixelSize: themeManager.fontSize(11)
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }
                    }
                }

                // 超出显示上限时给出总数，避免用户以为「就这几个」
                Label {
                    visible: errorDialog.badPathTotal > errorDialog.badPaths.length
                    text: qsTr("…共 %1 条，此处仅显示前 %2 条；完整列表见「字典」页").arg(errorDialog.badPathTotal).arg(errorDialog.badPaths.length)
                    color: themeManager.textSecondary
                    font.pixelSize: themeManager.fontSize(11)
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
                        dictionaryModel.copyBadPaths();
                        crackWorkspace.statusBar.statusText = qsTr("已复制 %1 条路径到剪贴板").arg(errorDialog.badPathTotal);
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

    PostActionCountdownDialog {
        id: postActionCountdownDialog
        themeManager: themeManager
    }

    Dialog {
        id: aboutDialog
        title: qsTr("关于")
        modal: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        padding: Math.round(16 * themeManager.uiScale)
        parent: Overlay.overlay ? Overlay.overlay : root
        x: Math.round(((parent ? parent.width : root.width) - width) / 2)
        y: Math.round(((parent ? parent.height : root.height) - height) / 2)
        background: Rectangle {
            radius: Math.round(themeManager.radiusLarge * themeManager.uiScale)
            color: themeManager.surfaceAlt
            border.color: themeManager.windowFrame
            border.width: 1.5
        }
        header: DialogHeader {
            title: qsTr("关于")
            badgeColor: themeManager.info
            glyph: "i"
            targetDialog: aboutDialog
        }
        contentItem: Item {
            implicitWidth: Math.round(420 * themeManager.uiScale)
            implicitHeight: aboutCol.implicitHeight
            Column {
                id: aboutCol
                width: parent.width
                spacing: Math.round(6 * themeManager.uiScale)
                Label {
                    text: qsTr("WifiCracker v%1").arg(root.appVersion)
                    width: parent.width
                    font.bold: true
                    font.pixelSize: Math.round(themeManager.fontSize(16) * themeManager.uiScale)
                    color: themeManager.textPrimary
                }
                Label {
                    text: qsTr("Qt 6.11 + C++23 + QML")
                    width: parent.width
                    font.pixelSize: Math.round(themeManager.fontSize(12) * themeManager.uiScale)
                    color: themeManager.textSecondary
                }
                Label {
                    text: qsTr("Wifi 破解者（hashcat 前端）")
                    width: parent.width
                    font.pixelSize: Math.round(themeManager.fontSize(12) * themeManager.uiScale)
                    color: themeManager.textPrimary
                }
                Label {
                    text: qsTr("仅限合法授权的 WiFi 测试使用")
                    width: parent.width
                    color: themeManager.error
                    font.bold: true
                    font.pixelSize: Math.round(themeManager.fontSize(12) * themeManager.uiScale)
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
    Dialog {
        id: changelogDialog
        objectName: "changelogDialog"
        title: qsTr("更新日志")
        modal: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        width: Math.round(root.width * 0.8)
        height: Math.round(root.height * 0.8)
        x: Math.round((root.width - width) / 2)
        y: Math.round((root.height - height) / 2)
        padding: Math.round(16 * themeManager.uiScale)
        background: Rectangle {
            radius: Math.round(themeManager.radiusLarge * themeManager.uiScale)
            color: themeManager.surfaceAlt
            border.color: themeManager.windowFrame
            border.width: 1.5
        }
        header: DialogHeader {
            title: changelogDialog.title
            badgeColor: themeManager.accent
            glyph: "≡"
            targetDialog: changelogDialog
        }
        contentItem: ScrollView {
            id: changelogScroll
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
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
                font.pixelSize: Math.round(themeManager.fontSize(12) * themeManager.uiScale)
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

        onAboutToShow: {
            width = Math.round(root.width * 0.8);
            height = Math.round(root.height * 0.8);
            x = Math.round((root.width - width) / 2);
            y = Math.round((root.height - height) / 2);
        }

        Connections {
            target: themeManager
            function onUiScaleChanged() {
                changelogDialog.width = Math.round(root.width * 0.8);
                changelogDialog.height = Math.round(root.height * 0.8);
                changelogDialog.x = Math.round((root.width - changelogDialog.width) / 2);
                changelogDialog.y = Math.round((root.height - changelogDialog.height) / 2);
            }
        }

        Connections {
            target: root
            function onWidthChanged() {
                changelogDialog.width = Math.round(root.width * 0.8);
                changelogDialog.x = Math.round((root.width - changelogDialog.width) / 2);
            }
            function onHeightChanged() {
                changelogDialog.height = Math.round(root.height * 0.8);
                changelogDialog.y = Math.round((root.height - changelogDialog.height) / 2);
            }
        }
    }

    // ═══════════════════════════════════════════════════════════════════
    // 逻辑函数
    // ═══════════════════════════════════════════════════════════════════
    function autoConvertMerge() {
        const files = crackTargetModel.enabledFiles().length > 0 ? crackTargetModel.enabledFiles() : handshakeModel.enabledFiles();
        if (files.length === 0)
            return;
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
        });
        root.converting = true;
        crackTargetModel.loading = true;
        runner.startConvertMerge();
    }

    function startCrack() {
        if (root.running || root.converting)
            // 正在跑包或加载中，忽略重复点击
            return;
        if (AppConfig.hashcatTool.toString().length === 0) {
            errorDialog.showMessage(qsTr("未找到 hashcat.exe，请确认 tools/hashcat/hashcat.exe 已随程序部署"));
            errorDialog.open();
            return;
        }
        if (AppConfig.hcxTool.toString().length === 0) {
            errorDialog.showMessage(qsTr("未找到 hcxpcapngtool.exe，请确认 tools/ 目录已随程序部署"));
            errorDialog.open();
            return;
        }
        const files = crackTargetModel.enabledFiles().length > 0 ? crackTargetModel.enabledFiles() : handshakeModel.enabledFiles();
        if (files.length === 0) {
            errorDialog.showMessage(qsTr("请至少勾选一个握手包"));
            errorDialog.open();
            return;
        }
        // 跑包前按当前磁盘实况重探一遍字典可用性
        dictionaryModel.refreshExists();
        if (hashcatConfig.attackMode !== 3 && dictionaryModel.enabledPaths().length === 0) {
            errorDialog.showBadPaths(dictionaryModel.enabledBadEntries());
            errorDialog.open();
            return;
        }
        if (hashcatConfig.attackMode === 3 && hashcatConfig.mask.length === 0) {
            errorDialog.showMessage(qsTr("请输入掩码，如 ?d?d?d?d?d?d?d?d"));
            errorDialog.open();
            return;
        }

        // 跑包目标集合：取层级树模型过滤次优重复项后的 hc22000 待跑行
        const records = crackTargetModel.enabledLines();
        if (records.length === 0) {
            if (crackTargetModel.totalCount > 0 && crackTargetModel.filterSkipped) {
                errorDialog.showMessage(qsTr("所有 WIFI 均已跑过或已破解，无可跑项（可取消勾选「过滤跑过的」重新跑包）"));
            } else {
                errorDialog.showMessage(qsTr("WIFI 列表为空，请先添加并勾选握手包"));
            }
            errorDialog.open();
            return;
        }

        // 打印本轮待跑目标清单（名称 + MAC）到日志首行
        const summaries = crackTargetModel.activeTargetSummaries();
        logModel.append(qsTr("[信息] 开始跑包，本轮待跑 %1 个目标：").arg(summaries.length), 0);
        for (const s of summaries) {
            logModel.append(qsTr("  • ") + s, 0);
        }

        root.doStartCrack();
    }

    function doStartCrack() {
        const files = crackTargetModel.enabledFiles().length > 0 ? crackTargetModel.enabledFiles() : handshakeModel.enabledFiles();
        const records = crackTargetModel.enabledLines();
        crackTargetModel.running = true;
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
        });
        runner.start();
        root.running = true;
    }

    function saveDictList() {
        if (loadingDicts)
            return;
        AppConfig.dictionaryEntries = dictionaryModel.allEntries();
        AppConfig.saveDefault();
    }

    /// 任一列表变化后按当前「跑过」「已破解」两个文件整体重算 WIFI 状态：
    /// 「已跑过」标记 = 跑过 ∪ 已破解；「已破解」绿标 = 已破解。
    /// 必须两步都做：只刷跳过标记时，清空已破解后行会残留「已跑过」。
    function refreshWifiStates() {
        refreshSkipped();
        syncCrackedFromCrackedList();
    }

    // 从「已破解」文件收集全部复合键 (MAC+ESSID)，刷新 WIFI 列表与层级树「已破解」标记
    function syncCrackedFromCrackedList() {
        wifiModel.syncCrackedFromKeys(crackedModel.allKeys(), crackedModel.allKeyPasswords());
        crackTargetModel.syncCrackedFromKeys(crackedModel.allKeys(), crackedModel.allKeyPasswords());
    }

    // 从两个文件模型收集全部复合键 (MAC+ESSID)，刷新 WIFI 列表与层级树「已跑过」标记
    function refreshSkipped() {
        let set = new Set();
        for (const k of ranModel.allKeys())
            set.add(k);
        for (const k of crackedModel.allKeys())
            set.add(k);
        const arr = Array.from(set);
        wifiModel.setSkipped(arr);
        crackTargetModel.setSkipped(arr);
    }

    /// 把 WIFI 列表里未破解的 AP 记录到「已跑过」中
    function addToRanFile(line) {
        const lines = (line && line.length > 0) ? [line] : (crackTargetModel.enabledUncrackedLines().length > 0 ? crackTargetModel.enabledUncrackedLines() : wifiModel.enabledUncrackedLines());
        if (lines.length === 0) {
            logModel.append("[信息] 没有可加入「已跑过」中的未破解 AP", 0);
            return;
        }
        const added = ranModel.appendLines(lines);
        if (added > 0) {
            logModel.append("[信息] 已追加 " + added + " 个未破解 AP 到「已跑过」文件中");
        } else {
            logModel.append("[信息] 所选未破解 AP 已全部处于「已跑过」列表中", 0);
        }
        refreshSkipped();
    }

    /// 把行内加号对应的单个已破解 AP 记录到「已破解」中
    function addToCrackedFile(line) {
        if (!line || line.length === 0)
            return;
        let rec = crackTargetModel.crackedRecordByLine(line);
        if (!rec || !rec.line)
            rec = wifiModel.crackedRecordByLine(line);
        const records = (rec && rec.line) ? [rec] : [
            {
                line: line,
                password: ""
            }
        ];
        const added = crackedModel.appendCrackedRecords(records);
        logModel.append("[信息] 已追加 " + added + " 个已破解 AP 到「已破解」文件中");
        if (!records[0].password || records[0].password.length === 0)
            logModel.append("[警告] 有 1 个已破解 AP 无密码记录（仅标记状态，密码待 password.txt 补齐）", 2);
        refreshWifiStates();
    }

    /// 把 WIFI 列表行内减号对应的 AP 从「已破解」文件移除，并刷新「已破解」标记。
    /// 移除后该行绿标消失、恢复加号（可再次记录）。
    function removeFromCrackedFile(mac, essid) {
        if (crackedModel.removeRecord(mac, essid))
            logModel.append("[信息] 已从「已破解」中移除 " + essid + "（" + mac + "）");
        else
            logModel.append("[信息] 「已破解」中未找到 " + essid + "（" + mac + "），无需移除");
        refreshWifiStates();
    }

    /// 把 WIFI 列表行内减号对应的 AP 从「已跑过」文件移除，并刷新「已跑过」标记。
    /// 移除后该行恢复加号（可再次加入）；已破解项不移除（其「跑过」标记来自已破解文件）。
    function removeFromRanFile(mac, essid) {
        if (ranModel.removeRecord(mac, essid))
            logModel.append("[信息] 已从「已跑过」中移除 " + essid + "（" + mac + "）");
        else
            logModel.append("[信息] 「已跑过」中未找到 " + essid + "（" + mac + "），无需移除");
        refreshSkipped();
    }

    Component.onCompleted: {
        // 启动恢复：参数面板 + 「过滤跑过的」开关
        hashcatConfig.applyFromMap(AppConfig.hashcatParams);
        wifiModel.filterSkipped = AppConfig.filterSkipped;
        crackTargetModel.filterSkipped = AppConfig.filterSkipped;
        loadingDicts = true;
        dictionaryModel.restoreFromEntries(AppConfig.dictionaryEntries);
        loadingDicts = false;
        // 启动时按两个文件首算一次：已破解文件里的 AP 标绿、两个文件里的 AP 标跑过
        ranModel.reload();
        crackedModel.reload();
        refreshWifiStates();
        logModel.append(qsTr("WifiCracker 已启动"), 0);
    }
}
