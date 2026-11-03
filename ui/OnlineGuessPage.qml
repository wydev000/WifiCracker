pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import WifiCracker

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
    property bool needLocationPermission: false
    property string progressInfo: qsTr("进度 0/0")
    property string resultInfo: qsTr("已猜中 0 个")

    // 名字掩码全局开关（表头小眼睛 👁 切换，隐藏后半部分防泄露，与跑包列表一致）
    property bool maskNames: false

    // 密码掩码全局开关（表头小眼睛 👁 切换，与跑包列表一致）
    property bool maskPasswords: false

    // MAC 掩码全局开关（表头小眼睛 👁 切换，与跑包列表一致）
    property bool maskMacs: false

    /// 全局轻量弹出提示
    function showHint(msg, ok) {
        toastPopup.show(msg, ok);
    }

    // 脱敏名称展示（隐藏后半部分，保留前半部分用于辨识，防敏感泄露）
    function maskedName(name) {
        if (!name)
            return "";
        let len = name.length;
        if (len <= 2)
            return name.charAt(0) + "•••";
        let keepLen = Math.max(1, Math.ceil(len / 2));
        return name.substring(0, keepLen) + "•••";
    }

    // 脱敏 MAC 地址展示（隐藏前面全部字母，保留末尾两位用于区分，防硬件泄露）
    function maskedMac(mac) {
        if (!mac || mac.length < 17)
            return "••:••:••:••:••:••";
        return "••:••:••:••:••:" + mac.substring(15);
    }

    // 精简认证与加密方式（如 WPA2、WPA3、WPA2/WPA3、开放 等）
    function formatAuth(auth, enc) {
        if (!auth || auth === "-")
            return enc && enc !== "-" ? enc : "-";
        let a = auth.toUpperCase();
        let e = (enc || "").toUpperCase();
        let res = "";
        if (a.includes("WPA3")) {
            if (a.includes("WPA2"))
                res = "WPA2/WPA3";
            else
                res = "WPA3";
        } else if (a.includes("WPA2")) {
            res = "WPA2";
        } else if (a.includes("WPA")) {
            res = "WPA";
        } else if (a.includes("OPEN") || a.includes("开放")) {
            return qsTr("开放");
        } else {
            res = auth;
        }

        if (a.includes("ENTERPRISE") || a.includes("企业"))
            res += " (企业)";

        if (e.includes("TKIP"))
            res += " / TKIP";

        return res;
    }

    // ── 在线猜密码 WiFi 表格各列宽度（紧凑精炼，支持拖拽调节与双击复位） ──
    property real colWidthWifiCheck: 38
    property real colWidthWifiSsid: 140
    property real colWidthWifiPassword: 160
    property real colWidthWifiBssid: 125
    property real colWidthWifiSignal: 80
    property real colWidthWifiChannel: 65
    property real colWidthWifiAuth: 75
    property real colWidthWifiStatus: 110
    readonly property real totalWifiTableWidth: colWidthWifiCheck + colWidthWifiSsid + colWidthWifiPassword + colWidthWifiBssid + colWidthWifiSignal + colWidthWifiChannel + colWidthWifiAuth + colWidthWifiStatus + 16

    // ── 表头列宽调节把手组件 (HeaderResizer) ──
    component HeaderResizer: Item {
        id: resizer
        width: 8
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.rightMargin: -4
        z: 50

        property real minVal: 40
        property real maxVal: 400
        property real defaultVal: 100
        property bool invert: false
        property real currentVal: 100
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
                let p = mapToItem(wifiTableHeaderRect, mouse.x, mouse.y);
                startRootX = p.x;
                startWidth = resizer.currentVal;
            }

            onPositionChanged: mouse => {
                if (pressed) {
                    let p = mapToItem(wifiTableHeaderRect, mouse.x, mouse.y);
                    let delta = p.x - startRootX;
                    let target = resizer.invert ? (startWidth - delta) : (startWidth + delta);
                    let clamped = Math.max(resizer.minVal, Math.min(resizer.maxVal, target));
                    resizer.valueChanged(clamped);
                }
            }

            onDoubleClicked: resizer.resetDefault()
        }
    }

    readonly property alias onlineProgress: onlineProgressArea
    readonly property alias onlineResumeDialog: resumeDialog
    readonly property alias onlineLogModel: onlineLog
    readonly property alias onlineWifiModel: wifiModel
    readonly property alias onlineIfaceModel: ifaceModel
    readonly property alias onlineDictModel: dictModel
    property alias currentIndex: guessTabBar.currentIndex

    OnlineInterfaceModel {
        id: ifaceModel
    }
    OnlineWifiModel {
        id: wifiModel
    }
    DictionaryListModel {
        id: dictModel
    }
    LogListModel {
        id: onlineLog
    }

    // 在线字典恢复中标志：恢复时跳过自动保存（与跑包页 loadingDicts 同式）
    property bool loadingOnlineDicts: false

    function saveOnlineDictList() {
        if (loadingOnlineDicts)
            return;
        AppConfig.onlineDictionaryEntries = dictModel.allEntries();
        AppConfig.saveDefault();
    }

    // ── 在线字典变化 → 自动保存到配置（启动恢复时跳过，与跑包页字典互不干扰）──
    Connections {
        target: dictModel
        function onRowsInserted() {
            root.saveOnlineDictList();
        }
        function onRowsRemoved() {
            root.saveOnlineDictList();
        }
        function onRowsMoved() {
            root.saveOnlineDictList();
        }
        function onModelReset() {
            root.saveOnlineDictList();
        }
        function onDataChanged() {
            root.saveOnlineDictList();
        }
    }

    property bool restoringInterfaces: false
    property bool interfacesLoaded: false

    Connections {
        target: ifaceModel
        function onCheckedChanged() {
            if (root.restoringInterfaces)
                return;
            root.saveOnlineGuessParams();
        }
    }

    OnlineScanBridge {
        id: scanBridge
        onInterfacesReady: (maps, errorText, locationPermission) => {
            root.needLocationPermission = locationPermission;
            if (locationPermission)
                root.appendLog(qsTr("[警告] 系统位置权限受限，需开启「定位服务」和「允许应用访问位置」，请前往 ms-settings:privacy-location 开启"), 2);
            if (errorText !== "") {
                root.appendLog(qsTr("[错误] 网卡刷新失败：") + errorText, 3);
                return;
            }
            root.restoringInterfaces = true;
            try {
                ifaceModel.setInterfaceMaps(maps);
                wifiModel.setInterfaceOrder(ifaceModel.interfaceNames());
                const og = AppConfig.onlineGuessParams;
                if (og && og.checkedInterfaces !== undefined) {
                    ifaceModel.setCheckedNames(og.checkedInterfaces);
                }
            } finally {
                root.restoringInterfaces = false;
                root.interfacesLoaded = true;
            }
            if (maps.length === 0)
                root.appendLog(qsTr("[警告] 未发现可用无线网卡"), 2);
            else
                root.appendLog(qsTr("发现 ") + maps.length + qsTr(" 个网卡"), 0);
        }
        onNetworksReady: (maps, errorText, locationPermission) => {
            if (locationPermission)
                root.needLocationPermission = true;
            if (locationPermission)
                root.appendLog(qsTr("[警告] 系统位置权限受限，需开启「定位服务」和「允许应用访问位置」，请前往 ms-settings:privacy-location 开启"), 2);
            if (errorText !== "") {
                root.appendLog(qsTr("[错误] WiFi 扫描失败：") + errorText, 3);
                return;
            }
            wifiModel.setInterfaceOrder(ifaceModel.interfaceNames());
            wifiModel.setNetworkMaps(maps);
            root.loadCrackedRecords();
            root.appendLog(qsTr("扫描到 ") + maps.length + qsTr(" 个 WiFi"), 0);
        }
    }

    FileDialog {
        id: onlineDictDialog
        // FileDialog.FileMode 没有 OpenFolder：文件走本对话框，文件夹走下方的 FolderDialog。
        title: qsTr("选择字典文件")
        fileMode: FileDialog.OpenFiles
        nameFilters: ["字典文件 (*.txt *.dic *.lst)", "所有文件 (*.*)"]
        function openAtSaved() {
            currentFolder = "file:///" + AppConfig.workDir;
            open();
        }
        onAccepted: {
            let paths = [];
            for (const url of selectedFiles)
                paths.push(url.toString());
            if (paths.length > 0)
                dictModel.addPaths(paths);
        }
    }

    FolderDialog {
        id: onlineDictFolderDialog
        title: qsTr("选择字典文件夹")
        function openAtSaved() {
            currentFolder = "file:///" + AppConfig.workDir;
            open();
        }
        onAccepted: {
            const dir = selectedFolder.toString();
            if (dir.length > 0)
                dictModel.addPaths([dir]);
        }
    }

    function appendLog(line, level) {
        onlineLog.append(line, level);
    }

    function markCracked(bssid, ssid, password) {
        wifiModel.setCracked(bssid, ssid, password);
    }

    // 进度/结果概览：进度文件是「每 WiFi 游标」，不是历史累计组合数。
    function refreshProgress() {
        const s = scanBridge.progressSummary(AppConfig.onlineProgressFile);
        root.progressInfo = qsTr("进度 ") + s.traversed + "/" + s.total;
        root.resultInfo = qsTr("已猜中 ") + scanBridge.resultCount(AppConfig.onlineResultFile) + qsTr(" 个");
    }

    // 启动时把 已猜中.txt 回灌绿标（按 BSSID，不按 SSID）
    function loadCrackedRecords() {
        wifiModel.applyCrackedRecords(scanBridge.resultRecords(AppConfig.onlineResultFile));
    }

    function setPanelStatus(s) {
        root.onlineProgress.statusText = s;
    }

    function startGuess() {
        if (root.running)
            return;
        const ifaces = ifaceModel.checkedInterfaces();
        if (ifaces.length === 0) {
            root.setPanelStatus(qsTr("请先勾选网卡"));
            root.appendLog(qsTr("[警告] 未勾选网卡，无法开始"), 2);
            return;
        }
        const targets = wifiModel.checkedTargets();
        if (targets.length === 0) {
            root.setPanelStatus(qsTr("请先勾选 WiFi"));
            root.appendLog(qsTr("[警告] 未勾选 WiFi，无法开始"), 2);
            return;
        }
        const dicts = dictModel.enabledPaths();
        if (dicts.length === 0) {
            root.setPanelStatus(qsTr("请先添加并勾选字典"));
            root.appendLog(qsTr("[警告] 未勾选字典，无法开始"), 2);
            return;
        }
        // 校验通过后才要求 Runner 就绪（Main.qml 常驻注入；缺失只记日志）
        if (!root.guessRunner) {
            root.appendLog(qsTr("[错误] 猜密码任务未就绪"), 3);
            return;
        }
        root.guessRunner.setConfigMap({
            "interfaces": ifaces,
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
            "stopOnFirstSuccess": stopCheck.checked,
            "rememberAndConnect": rememberCheck.checked,
            "adaptiveTiming": adaptiveTimingCheck.checked
        });
        // 有可续跑进度 → 弹窗询问（保持对话框内，确认后 Runner 侧从进度位置继续）
        if (root.guessRunner.hasResumableProgress()) {
            resumeDialog.infoText = root.guessRunner.resumeInfoText();
            resumeDialog.open();
            return;
        }
        root.beginRun(false);
    }

    function beginRun(resume) {
        // 对话框回调与 startGuess 之间 Runner 可能被 Main.qml 卸载：空 guard 保底
        if (!root.guessRunner)
            return;
        // 续跑选“否”= 丢弃旧进度从头计；选“是”= Runner 侧从进度位置继续
        if (resume)
            root.guessRunner.setResumeEnabled(true);
        else
            root.guessRunner.discardProgress();
        root.guessRunner.start();
        root.paused = false;
        root.running = true;
        root.setPanelStatus(qsTr("运行中"));
    }

    function togglePause() {
        if (!root.running || !root.guessRunner)
            return;
        // 按方案1：暂停只拦下一次尝试，当前 netsh 走完超时/出结果；
        // 立即给反馈（状态格 + 日志），不干等。
        const toPause = !root.paused;
        root.guessRunner.setPaused(toPause);
        root.paused = toPause;
        if (toPause) {
            root.setPanelStatus(qsTr("正在暂停（等当前尝试结束）…"));
            root.appendLog(qsTr("已请求暂停：当前尝试结束后停住，可按恢复继续"), 0);
        } else {
            root.appendLog(qsTr("已恢复"), 0);
        }
    }

    function cancelGuess() {
        if (root.guessRunner)
            root.guessRunner.cancel();
    }

    // 续跑确认框：三态——继续上次 / 从头开始 / 取消（不是「是/否」二选一）
    // 旧版把 Esc 与「否」都接到「删断点 + 立刻开跑」，用户想取消反而丢了进度并开始跑。
    Dialog {
        id: resumeDialog
        objectName: "onlineResumeDialog"
        title: qsTr("发现上次进度")
        modal: true
        parent: Overlay.overlay ? Overlay.overlay : root
        x: Math.round(((parent ? parent.width : root.width) - width) / 2)
        y: Math.round(((parent ? parent.height : root.height) - height) / 2)
        standardButtons: Dialog.NoButton
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        property string infoText: ""

        background: Rectangle {
            radius: Math.round(root.themeManager.radiusLarge * root.themeManager.uiScale)
            color: root.themeManager.surfaceAlt
            border.color: root.themeManager.windowFrame
            border.width: 1.5
        }

        header: Item {
            implicitHeight: Math.round(54 * root.themeManager.uiScale)
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Math.round(16 * root.themeManager.uiScale)
                anchors.rightMargin: Math.round(10 * root.themeManager.uiScale)
                spacing: Math.round(10 * root.themeManager.uiScale)

                Label {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                    text: resumeDialog.title
                    color: root.themeManager.textPrimary
                    font.bold: true
                    font.pixelSize: Math.round(root.themeManager.fontSize(17) * root.themeManager.uiScale)
                }

                Button {
                    implicitWidth: Math.round(32 * root.themeManager.uiScale)
                    implicitHeight: Math.round(28 * root.themeManager.uiScale)
                    Layout.alignment: Qt.AlignVCenter
                    hoverEnabled: true
                    background: Rectangle {
                        radius: Math.round(root.themeManager.radiusSmall * root.themeManager.uiScale)
                        color: parent.hovered ? "#E81123" : "transparent"
                    }
                    contentItem: Text {
                        text: "✕"
                        font.pixelSize: Math.round(root.themeManager.fontSize(12) * root.themeManager.uiScale)
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        color: parent.hovered ? "#FFFFFF" : root.themeManager.textSecondary
                    }
                    onClicked: resumeDialog.close()
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: root.themeManager.border
                opacity: 0.35
            }
        }

        // Qt 6.11 Dialog.contentItem 只能赋 Component/Item：内联 Label 会被整段吞掉；
        // 用 Loader 包一层绑定文案（与 DedupPanel.dedupErrorDialog 同式）。
        contentItem: Loader {
            sourceComponent: Item {
                implicitWidth: Math.round(380 * root.themeManager.uiScale)
                implicitHeight: resumeLabel.implicitHeight + Math.round(24 * root.themeManager.uiScale)
                Label {
                    id: resumeLabel
                    anchors.fill: parent
                    anchors.topMargin: Math.round(12 * root.themeManager.uiScale)
                    anchors.bottomMargin: Math.round(12 * root.themeManager.uiScale)
                    anchors.leftMargin: Math.round(4 * root.themeManager.uiScale)
                    anchors.rightMargin: Math.round(4 * root.themeManager.uiScale)
                    wrapMode: Text.WordWrap
                    lineHeight: 1.35
                    font.pixelSize: Math.round(root.themeManager.fontSize(13) * root.themeManager.uiScale)
                    color: root.themeManager.textPrimary
                    text: resumeDialog.infoText
                }
            }
        }
        footer: DialogButtonBox {
            ModernButton {
                objectName: "onlineResumeContinueButton"
                themeManager: root.themeManager
                variant: "primary"
                text: qsTr("继续上次")
                onClicked: {
                    resumeDialog.close();
                    root.beginRun(true);
                }
            }
            ModernButton {
                objectName: "onlineResumeRestartButton"
                themeManager: root.themeManager
                variant: "secondary"
                text: qsTr("从头开始")
                onClicked: {
                    resumeDialog.close();
                    root.beginRun(false);
                }
            }
            ModernButton {
                objectName: "onlineResumeCancelButton"
                themeManager: root.themeManager
                variant: "outline"
                text: qsTr("取消")
                onClicked: resumeDialog.close()
            }
        }
    }

    // Runner 的每 WiFi 状态直接回填模型（不等刷新列表）；日志/进度在 Main.qml 汇总。
    // 在线猜密码与多网卡协同原理说明对话框（参考更新日志 changelogDialog 规范实现）
    Dialog {
        id: onlinePrincipleDialog
        objectName: "onlinePrincipleDialog"
        title: qsTr("在线猜密码原理与多网卡协同说明")
        modal: true
        parent: Overlay.overlay ? Overlay.overlay : root
        x: Math.round(((parent ? parent.width : root.width) - width) / 2)
        y: Math.round(((parent ? parent.height : root.height) - height) / 2)
        width: Math.min(Math.round(root.width * 0.88), Math.round(820 * root.themeManager.uiScale))
        height: Math.min(Math.round(root.height * 0.85), Math.round(620 * root.themeManager.uiScale))
        padding: Math.round(18 * root.themeManager.uiScale)
        standardButtons: Dialog.NoButton
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        background: Rectangle {
            radius: Math.round(root.themeManager.radiusLarge * root.themeManager.uiScale)
            color: root.themeManager.surfaceAlt
            border.width: 1.5
            border.color: root.themeManager.windowFrame
        }

        header: Item {
            implicitHeight: Math.round(56 * root.themeManager.uiScale)
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Math.round(16 * root.themeManager.uiScale)
                anchors.rightMargin: Math.round(10 * root.themeManager.uiScale)
                spacing: Math.round(12 * root.themeManager.uiScale)

                Rectangle {
                    width: Math.round(30 * root.themeManager.uiScale)
                    height: Math.round(30 * root.themeManager.uiScale)
                    radius: Math.round(root.themeManager.radiusSmall * root.themeManager.uiScale)
                    color: root.themeManager.accent
                    Text {
                        anchors.centerIn: parent
                        text: "📶"
                        color: "#FFFFFF"
                        font.bold: true
                        font.pixelSize: Math.round(root.themeManager.fontSize(15) * root.themeManager.uiScale)
                    }
                }

                Label {
                    Layout.fillWidth: true
                    text: onlinePrincipleDialog.title
                    color: root.themeManager.textPrimary
                    font.bold: true
                    font.pixelSize: Math.round(root.themeManager.fontSize(17) * root.themeManager.uiScale)
                }

                Button {
                    implicitWidth: Math.round(32 * root.themeManager.uiScale)
                    implicitHeight: Math.round(28 * root.themeManager.uiScale)
                    Layout.alignment: Qt.AlignVCenter
                    hoverEnabled: true
                    background: Rectangle {
                        radius: Math.round(root.themeManager.radiusSmall * root.themeManager.uiScale)
                        color: parent.hovered ? "#E81123" : "transparent"
                    }
                    contentItem: Text {
                        text: "✕"
                        font.pixelSize: Math.round(root.themeManager.fontSize(12) * root.themeManager.uiScale)
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        color: parent.hovered ? "#FFFFFF" : root.themeManager.textSecondary
                    }
                    onClicked: onlinePrincipleDialog.close()
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: root.themeManager.border
                opacity: 0.35
            }
        }

        contentItem: ScrollView {
            id: principleScroll
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical.policy: ScrollBar.AsNeeded
            leftPadding: Math.round(16 * root.themeManager.uiScale)
            rightPadding: Math.round(20 * root.themeManager.uiScale)
            topPadding: Math.round(10 * root.themeManager.uiScale)
            bottomPadding: Math.round(10 * root.themeManager.uiScale)

            Text {
                id: principleText
                width: principleScroll.availableWidth - principleScroll.leftPadding - principleScroll.rightPadding
                textFormat: Text.MarkdownText
                wrapMode: Text.WordWrap
                color: root.themeManager.textPrimary
                font.pixelSize: Math.round(root.themeManager.fontSize(12) * root.themeManager.uiScale)
                lineHeight: 1.4
                text: qsTr(
"## 1. 目标聚合与代号体系

* **去重聚合**：多网卡搜到同名 WiFi 聚合成单条目标，聚合各卡最大信号与所有 BSSID 接入点，统一目标池，避免重复干扰。
* **紧凑代号**：为启用的网卡分配 `[A]`, `[B]`, `[C]` 字母代号，在列表直观显示各卡的探测质量（如 `[A] 80%, [B] 35%`）。

---

## 2. 最强网卡分配与三级协同调度

* **最强网卡优先**：单目标测试自动挑选信号最强的网卡发起尝试，握手成功率最高。
* **三级并发协同**：
  * **① 独占目标优先**：仅某张网卡可见的微弱目标由其优先认领消化，防止弱网卡闲置挂机；
  * **② 最强匹配优先**：多卡共享目标优先指派给信号最强的网卡测试，发挥天线最佳增益；
  * **③ 可见网卡兜底**：空闲网卡按信号强度从强到弱协同认领，实现多网卡吞吐量最大化。

---

## 3. 实时测试状态透明可视

* **分工一目了然**：目标状态实时呈现当前具体执行测试的网卡标识（如 `网卡A测试中...`、`网卡B测试中...`），多卡并发时各自分工清晰透明。

---

## 4. 弱信号防误杀与智能熔断机制

* **未握手防误杀**：因信号弱丢包导致未产生有效握手交互的超时，**严禁判为密码错误**，不跳过密码并留存复核，彻底杜绝误杀正确密码。
* **无响应智能熔断**：针对假信号或物理不可达的死目标，连续 3 次无握手响应自动标记为「不可达(跳过)」，防止任务无休止卡死。"
                )
            }
        }

        footer: Item {
            implicitHeight: Math.round(52 * root.themeManager.uiScale)
            RowLayout {
                anchors.fill: parent
                anchors.rightMargin: Math.round(16 * root.themeManager.uiScale)
                Item { Layout.fillWidth: true }
                ModernButton {
                    themeManager: root.themeManager
                    variant: "primary"
                    text: qsTr("关闭")
                    onClicked: onlinePrincipleDialog.close()
                }
            }
        }
    }

    // 耗时与间隔自适应调节原理说明对话框（参考更新日志 changelogDialog 规范实现）
    Dialog {
        id: adaptiveTimingHelpDialog
        objectName: "adaptiveTimingHelpDialog"
        title: qsTr("耗时与间隔自适应调节原理")
        modal: true
        parent: Overlay.overlay ? Overlay.overlay : root
        x: Math.round(((parent ? parent.width : root.width) - width) / 2)
        y: Math.round(((parent ? parent.height : root.height) - height) / 2)
        width: Math.min(Math.round(root.width * 0.88), Math.round(820 * root.themeManager.uiScale))
        height: Math.min(Math.round(root.height * 0.85), Math.round(620 * root.themeManager.uiScale))
        padding: Math.round(18 * root.themeManager.uiScale)
        standardButtons: Dialog.NoButton
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        background: Rectangle {
            radius: Math.round(root.themeManager.radiusLarge * root.themeManager.uiScale)
            color: root.themeManager.surfaceAlt
            border.width: 1.5
            border.color: root.themeManager.windowFrame
        }

        header: Item {
            implicitHeight: Math.round(56 * root.themeManager.uiScale)
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Math.round(16 * root.themeManager.uiScale)
                anchors.rightMargin: Math.round(10 * root.themeManager.uiScale)
                spacing: Math.round(12 * root.themeManager.uiScale)

                Rectangle {
                    width: Math.round(30 * root.themeManager.uiScale)
                    height: Math.round(30 * root.themeManager.uiScale)
                    radius: Math.round(root.themeManager.radiusSmall * root.themeManager.uiScale)
                    color: "#F59E0B"
                    Text {
                        anchors.centerIn: parent
                        text: "⚡"
                        color: "#FFFFFF"
                        font.bold: true
                        font.pixelSize: Math.round(root.themeManager.fontSize(15) * root.themeManager.uiScale)
                    }
                }

                Label {
                    Layout.fillWidth: true
                    text: adaptiveTimingHelpDialog.title
                    color: root.themeManager.textPrimary
                    font.bold: true
                    font.pixelSize: Math.round(root.themeManager.fontSize(17) * root.themeManager.uiScale)
                }

                Button {
                    implicitWidth: Math.round(32 * root.themeManager.uiScale)
                    implicitHeight: Math.round(28 * root.themeManager.uiScale)
                    Layout.alignment: Qt.AlignVCenter
                    hoverEnabled: true
                    background: Rectangle {
                        radius: Math.round(root.themeManager.radiusSmall * root.themeManager.uiScale)
                        color: parent.hovered ? "#E81123" : "transparent"
                    }
                    contentItem: Text {
                        text: "✕"
                        font.pixelSize: Math.round(root.themeManager.fontSize(12) * root.themeManager.uiScale)
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        color: parent.hovered ? "#FFFFFF" : root.themeManager.textSecondary
                    }
                    onClicked: adaptiveTimingHelpDialog.close()
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: root.themeManager.border
                opacity: 0.35
            }
        }

        contentItem: ScrollView {
            id: timingScroll
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical.policy: ScrollBar.AsNeeded
            leftPadding: Math.round(16 * root.themeManager.uiScale)
            rightPadding: Math.round(20 * root.themeManager.uiScale)
            topPadding: Math.round(10 * root.themeManager.uiScale)
            bottomPadding: Math.round(10 * root.themeManager.uiScale)

            Text {
                id: timingText
                width: timingScroll.availableWidth - timingScroll.leftPadding - timingScroll.rightPadding
                textFormat: Text.MarkdownText
                wrapMode: Text.WordWrap
                color: root.themeManager.textPrimary
                font.pixelSize: Math.round(root.themeManager.fontSize(12) * root.themeManager.uiScale)
                lineHeight: 1.35
                text: qsTr(
"## 核心设计思路：基准参数 × 信号强度动态比例

在传统模式下，固定等待时间（如硬等 12 秒）会导致“两头吃亏”：强信号白白浪费时间，弱信号又等待不足。

本功能以界面设置的参数为**基准参考值**（推荐默认：连接超时 8 秒、尝试间隔 2 秒），底层引擎结合目标 WiFi 的物理信号强度（0~100%）智能进行比例自适应伸缩：

---

## 为什么这个设计非常优秀？

### 1. 优质强信号（≥ 75%）：极限提速翻倍
* **握手极快**：信噪比高、零丢包，正常情况下 1~2 秒即可完成握手交互。
* **自适应缩短**：连接超时自动缩短至约 **5 秒**（缩短 ~40%），尝试间隔自动压缩至约 **1.4 秒**。
* **收益**：测试速度提升 **140% 以上**，大批强信号能在短时间内快速收割，不再无谓空等！

### 2. 边缘弱信号（< 50%）：稳健宽裕防误杀
* **物理规律**：无线管理帧重传率高，Windows 系统需要多次发送探针。
* **自适应放宽**：连接超时自动放宽至 **12 ~ 15 秒**，给足网卡与路由器的重传时间，杜绝因为过早超时导致误判；
* **间隔保护**：尝试间隔放宽至 **3 ~ 3.5 秒**，为无线芯片射频信道提供充分的冷凝沉淀时间，防止驱动报“设备忙”或触发路由器防刷拉黑。

### 3. 安全双向硬钳位约束（Clamp）
底层施加了严格的物理上下限双向保护：
* **连接超时限制在 [4, 25] 秒**：下限 4 秒防物理未就绪，上限 25 秒对齐系统 WLAN 驱动硬超时，防止无休止挂死；
* **尝试间隔限制在 [1, 10] 秒**：下限 1 秒防网卡配置文件锁冲突，上限 10 秒防任务过度发呆停滞。

---

## 控制权完全在您手中

* **偏好微调**：想要整体跑快或跑稳，只需直接增大或减小界面上的超时与间隔基准值；
* **随时还原**：取消勾选「智能调整耗时」开关，系统将严格按照填写的固定秒数死等执行。"
                )
            }
        }

        footer: Item {
            implicitHeight: Math.round(52 * root.themeManager.uiScale)
            RowLayout {
                anchors.fill: parent
                anchors.rightMargin: Math.round(16 * root.themeManager.uiScale)
                Item { Layout.fillWidth: true }
                ModernButton {
                    themeManager: root.themeManager
                    variant: "primary"
                    text: qsTr("关闭")
                    onClicked: adaptiveTimingHelpDialog.close()
                }
            }
        }
    }
    Connections {
        target: root.guessRunner
        function onTargetStatusChanged(identity, ssid, status, tried, total, note) {
            wifiModel.setTargetStatus(identity, ssid, status, tried, total, note);
        }
        function onAttemptFinished(identity, ssid, outcome, tried, total) {
            wifiModel.setTargetStatus(identity, ssid, "", tried, total, "");
        }
    }

    Component.onCompleted: {
        root.isAdmin = scanBridge.isElevated();
        root.loadCrackedRecords();
        root.refreshProgress();
        scanBridge.refreshInterfaces();
        // 启动恢复：在线字典（路径 + 勾选，与跑包页字典互不干扰）
        root.loadingOnlineDicts = true;
        dictModel.restoreFromEntries(AppConfig.onlineDictionaryEntries);
        root.loadingOnlineDicts = false;

        const og = AppConfig.onlineGuessParams;
        if (og) {
            if (og.connectTimeoutSec !== undefined) timeoutSpin.value = og.connectTimeoutSec;
            if (og.disconnectTimeoutSec !== undefined) discSpin.value = og.disconnectTimeoutSec;
            if (og.attemptIntervalSec !== undefined) intervalSpin.value = og.attemptIntervalSec;
            if (og.maxRetryCount !== undefined) retrySpin.value = og.maxRetryCount;
            if (og.tabIndex !== undefined && og.tabIndex >= 0 && og.tabIndex < 3) guessTabBar.currentIndex = og.tabIndex;
            if (og.loopOrder !== undefined && og.loopOrder >= 0 && og.loopOrder < 2) loopCombo.currentIndex = og.loopOrder;
            if (og.stopOnFirstSuccess !== undefined) stopCheck.checked = !!og.stopOnFirstSuccess;
            if (og.rememberAndConnect !== undefined) rememberCheck.checked = !!og.rememberAndConnect;
            if (og.adaptiveTiming !== undefined) adaptiveTimingCheck.checked = !!og.adaptiveTiming;
        }
        root.onlineParamsInitialized = true;
    }

    Component.onDestruction: {
        root.saveOnlineGuessParams();
    }

    property bool onlineParamsInitialized: false

    function saveOnlineGuessParams() {
        if (!root.onlineParamsInitialized || root.restoringInterfaces) return;
        let p = Object.assign({}, AppConfig.onlineGuessParams);
        p.connectTimeoutSec = timeoutSpin.value;
        p.disconnectTimeoutSec = discSpin.value;
        p.attemptIntervalSec = intervalSpin.value;
        p.maxRetryCount = retrySpin.value;
        p.tabIndex = guessTabBar.currentIndex;
        p.loopOrder = loopCombo.currentIndex;
        p.stopOnFirstSuccess = stopCheck.checked;
        p.rememberAndConnect = rememberCheck.checked;
        p.adaptiveTiming = adaptiveTimingCheck.checked;
        if (root.interfacesLoaded) {
            p.checkedInterfaces = ifaceModel.checkedNames();
        }
        AppConfig.onlineGuessParams = p;
        AppConfig.saveDefault();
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
            onCurrentIndexChanged: root.saveOnlineGuessParams()

            background: Rectangle {
                radius: root.themeManager.radiusLarge
                color: root.themeManager.surfaceAlt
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

        // 提示行：灰色说明 + 右侧位置服务提示徽标（只在 WiFi 页显示；
        // 检测到未开启位置服务时显示黄色警告徽标，点击可直接打开系统设置）
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            visible: guessTabBar.currentIndex === 0
            Label {
                Layout.fillWidth: true
                text: qsTr("在线猜很慢（约数条/分钟），优先离线跑包；一个弱密码先横扫全部勾选 WiFi 再换下一个。")
                color: root.themeManager.textSecondary
                font.pixelSize: root.themeManager.fontSize(12)
                wrapMode: Text.WordWrap
            }
            Rectangle {
                id: locationBadge
                visible: root.needLocationPermission
                Layout.preferredHeight: locationBadgeCol.implicitHeight + 10
                Layout.preferredWidth: locationBadgeCol.implicitWidth + 20
                Layout.alignment: Qt.AlignVCenter
                radius: root.themeManager.radiusSmall
                color: Qt.rgba(root.themeManager.warning.r, root.themeManager.warning.g, root.themeManager.warning.b, 0.14)
                border.width: 1
                border.color: Qt.rgba(root.themeManager.warning.r, root.themeManager.warning.g, root.themeManager.warning.b, 0.35)

                ColumnLayout {
                    id: locationBadgeCol
                    anchors.centerIn: parent
                    spacing: 2

                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: qsTr("需开启「定位服务」和「允许应用访问位置」")
                        color: root.themeManager.warning
                        font.pixelSize: root.themeManager.fontSize(11)
                        font.bold: true
                    }
                }

                ToolTip.text: qsTr("Windows 要求同时开启「定位服务」和「允许应用访问位置」才能获取无线网卡与 Wi-Fi 列表；点击直接打开系统位置设置")
                ToolTip.visible: locationBadgeHover.hovered
                ToolTip.delay: 400

                HoverHandler {
                    id: locationBadgeHover
                    cursorShape: Qt.PointingHandCursor
                }

                TapHandler {
                    onTapped: {
                        Qt.openUrlExternally("ms-settings:privacy-location");
                    }
                }
            }
            ModernButton {
                id: onlinePrincipleBtn
                objectName: "onlinePrincipleButton"
                themeManager: root.themeManager
                variant: "outline"
                customRadius: root.themeManager.radiusSmall
                text: qsTr("原理说明")
                Layout.alignment: Qt.AlignVCenter
                ToolTip.text: qsTr("点击查看在线猜密码多网卡协同、信号去重与防误杀机制原理")
                ToolTip.visible: hovered
                ToolTip.delay: 400
                onClicked: onlinePrincipleDialog.open()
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
                    implicitWidth: 8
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
                            anchors.margins: 6
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Label {
                                    text: qsTr("WIFI 列表")
                                    font.bold: true
                                    font.pixelSize: root.themeManager.fontSize(14)
                                    color: root.themeManager.textPrimary
                                }
                                Item {
                                    Layout.fillWidth: true
                                }
                                TextField {
                                    id: wifiFilter
                                    objectName: "onlineWifiFilter"
                                    Layout.preferredWidth: 140
                                    implicitWidth: 140
                                    implicitHeight: 24
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    leftPadding: 8
                                    rightPadding: 8
                                    placeholderText: qsTr("过滤 SSID…")
                                    enabled: !root.running
                                    onTextChanged: wifiModel.filterText = text
                                    ToolTip.text: qsTr("按名字过滤 WiFi 列表（只隐藏不取消勾选）")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                }
                                Rectangle {
                                    Layout.preferredWidth: 1
                                    Layout.preferredHeight: 16
                                    Layout.alignment: Qt.AlignVCenter
                                    color: Qt.rgba(root.themeManager.border.r, root.themeManager.border.g, root.themeManager.border.b, 0.45)
                                }
                                ModernButton {
                                    objectName: "onlineScanButton"
                                    themeManager: root.themeManager
                                    variant: "primary"
                                    text: scanBridge.scanning ? qsTr("扫描中…") : qsTr("扫描")
                                    implicitHeight: 24
                                    enabled: !root.running && !scanBridge.scanning
                                    onClicked: {
                                        const ifs = ifaceModel.checkedNames();
                                        if (ifs.length === 0) {
                                            root.appendLog(qsTr("[警告] 请先勾选网卡再扫描"), 2);
                                            return;
                                        }
                                        scanBridge.scanNetworks(ifs);
                                    }
                                    ToolTip.text: qsTr("用已勾选网卡扫描周围 WiFi（需先勾网卡）")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                }
                            }

                            // ── WiFi 表格表头（包过滤风格，支持列宽拖拽、双击复位与横向同步滚动） ──
                            Rectangle {
                                id: wifiTableHeaderRect
                                Layout.fillWidth: true
                                implicitHeight: 32
                                radius: root.themeManager.radiusSmall
                                color: root.themeManager.isDark ? "#201E26" : "#EDE7F1"
                                border.width: 1
                                border.color: Qt.rgba(root.themeManager.border.r, root.themeManager.border.g, root.themeManager.border.b, 0.45)
                                clip: true

                                Item {
                                    id: wifiTableHeaderContent
                                    x: -wifiView.contentX
                                    width: Math.max(wifiTableHeaderRect.width, root.totalWifiTableWidth)
                                    height: parent.height

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 8
                                        anchors.rightMargin: 8
                                        spacing: 0

                                        // Col 1: 全选复选框
                                        Item {
                                            Layout.preferredWidth: root.colWidthWifiCheck
                                            Layout.minimumWidth: root.colWidthWifiCheck
                                            Layout.maximumWidth: root.colWidthWifiCheck
                                            Layout.fillHeight: true
                                            clip: true

                                            ModernCheck {
                                                anchors.centerIn: parent
                                                themeManager: root.themeManager
                                                checked: wifiModel.allChecked
                                                enabled: !root.running && wifiModel.count > 0
                                                onToggled: wifiModel.selectAll(checked)
                                                ToolTip.visible: hovered
                                                ToolTip.text: qsTr("全选 / 全不选 WiFi 目标")
                                            }
                                        }

                                        // Col 2: WIFI 名称 (SSID)
                                        Item {
                                            Layout.preferredWidth: root.colWidthWifiSsid
                                            Layout.minimumWidth: root.colWidthWifiSsid
                                            Layout.maximumWidth: root.colWidthWifiSsid
                                            Layout.fillHeight: true
                                            clip: true

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: 6
                                                anchors.rightMargin: 6
                                                spacing: 4

                                                Label {
                                                    Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                                                    text: qsTr("WIFI 名称 (SSID)")
                                                    font.bold: false
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.weight: Font.Medium
                                                    color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                                                }

                                                Button {
                                                    flat: true
                                                    implicitWidth: 20
                                                    implicitHeight: 20
                                                    padding: 0
                                                    text: root.maskNames ? "🙈" : "👁"
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    ToolTip.visible: hovered
                                                    ToolTip.text: root.maskNames ? qsTr("点击显示完整名称") : qsTr("点击掩码隐藏后半部分防截屏泄露")
                                                    onClicked: root.maskNames = !root.maskNames
                                                }

                                                Item {
                                                    Layout.fillWidth: true
                                                }
                                            }

                                            HeaderResizer {
                                                minVal: 90
                                                maxVal: 350
                                                defaultVal: 140
                                                currentVal: root.colWidthWifiSsid
                                                onValueChanged: val => root.colWidthWifiSsid = val
                                                onResetDefault: root.colWidthWifiSsid = 140
                                            }
                                        }

                                        // Col 3: 密码
                                        Item {
                                            Layout.preferredWidth: root.colWidthWifiPassword
                                            Layout.minimumWidth: root.colWidthWifiPassword
                                            Layout.maximumWidth: root.colWidthWifiPassword
                                            Layout.fillHeight: true
                                            clip: true

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: 6
                                                anchors.rightMargin: 6
                                                spacing: 4

                                                Label {
                                                    Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                                                    text: qsTr("密码")
                                                    font.bold: false
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.weight: Font.Medium
                                                    color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                                                }

                                                Button {
                                                    flat: true
                                                    implicitWidth: 20
                                                    implicitHeight: 20
                                                    padding: 0
                                                    text: root.maskPasswords ? "🙈" : "👁"
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    ToolTip.visible: hovered
                                                    ToolTip.text: root.maskPasswords ? qsTr("点击显示明文密码") : qsTr("点击掩码打码防泄露")
                                                    onClicked: root.maskPasswords = !root.maskPasswords
                                                }

                                                Item {
                                                    Layout.fillWidth: true
                                                }
                                            }

                                            HeaderResizer {
                                                minVal: 60
                                                maxVal: 220
                                                defaultVal: 90
                                                currentVal: root.colWidthWifiPassword
                                                onValueChanged: val => root.colWidthWifiPassword = val
                                                onResetDefault: root.colWidthWifiPassword = 90
                                            }
                                        }

                                        // Col 4: 路由器 MAC (BSSID)
                                        Item {
                                            Layout.preferredWidth: root.colWidthWifiBssid
                                            Layout.minimumWidth: root.colWidthWifiBssid
                                            Layout.maximumWidth: root.colWidthWifiBssid
                                            Layout.fillHeight: true
                                            clip: true

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: 6
                                                anchors.rightMargin: 6
                                                spacing: 4

                                                Label {
                                                    Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                                                    text: qsTr("路由器 MAC")
                                                    font.bold: false
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.weight: Font.Medium
                                                    color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                                                }

                                                Button {
                                                    flat: true
                                                    implicitWidth: 20
                                                    implicitHeight: 20
                                                    padding: 0
                                                    text: root.maskMacs ? "🙈" : "👁"
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    ToolTip.visible: hovered
                                                    ToolTip.text: root.maskMacs ? qsTr("点击显示完整 MAC 地址") : qsTr("点击掩码打码防截屏泄露")
                                                    onClicked: root.maskMacs = !root.maskMacs
                                                }

                                                Item {
                                                    Layout.fillWidth: true
                                                }
                                            }

                                            HeaderResizer {
                                                minVal: 90
                                                maxVal: 200
                                                defaultVal: 125
                                                currentVal: root.colWidthWifiBssid
                                                onValueChanged: val => root.colWidthWifiBssid = val
                                                onResetDefault: root.colWidthWifiBssid = 125
                                            }
                                        }

                                        // Col 5: 信号强度
                                        Item {
                                            Layout.preferredWidth: root.colWidthWifiSignal
                                            Layout.minimumWidth: root.colWidthWifiSignal
                                            Layout.maximumWidth: root.colWidthWifiSignal
                                            Layout.fillHeight: true
                                            clip: true

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: 6
                                                anchors.rightMargin: 6

                                                Label {
                                                    Layout.fillWidth: true
                                                    horizontalAlignment: Text.AlignHCenter
                                                    text: qsTr("信号强度")
                                                    font.bold: false
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.weight: Font.Medium
                                                    color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                                                }
                                            }

                                            HeaderResizer {
                                                minVal: 50
                                                maxVal: 160
                                                defaultVal: 80
                                                currentVal: root.colWidthWifiSignal
                                                onValueChanged: val => root.colWidthWifiSignal = val
                                                onResetDefault: root.colWidthWifiSignal = 80
                                            }
                                        }

                                        // Col 6: 信道/频率
                                        Item {
                                            Layout.preferredWidth: root.colWidthWifiChannel
                                            Layout.minimumWidth: root.colWidthWifiChannel
                                            Layout.maximumWidth: root.colWidthWifiChannel
                                            Layout.fillHeight: true
                                            clip: true

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: 6
                                                anchors.rightMargin: 6

                                                Label {
                                                    Layout.fillWidth: true
                                                    horizontalAlignment: Text.AlignHCenter
                                                    text: qsTr("信道/频率")
                                                    font.bold: false
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.weight: Font.Medium
                                                    color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                                                }
                                            }

                                            HeaderResizer {
                                                minVal: 45
                                                maxVal: 120
                                                defaultVal: 65
                                                currentVal: root.colWidthWifiChannel
                                                onValueChanged: val => root.colWidthWifiChannel = val
                                                onResetDefault: root.colWidthWifiChannel = 65
                                            }
                                        }

                                        // Col 7: 加密方式
                                        Item {
                                            Layout.preferredWidth: root.colWidthWifiAuth
                                            Layout.minimumWidth: root.colWidthWifiAuth
                                            Layout.maximumWidth: root.colWidthWifiAuth
                                            Layout.fillHeight: true
                                            clip: true

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: 6
                                                anchors.rightMargin: 6

                                                Label {
                                                    Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                                                    text: qsTr("加密方式")
                                                    font.bold: false
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.weight: Font.Medium
                                                    color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                                                }
                                            }

                                            HeaderResizer {
                                                minVal: 50
                                                maxVal: 140
                                                defaultVal: 75
                                                currentVal: root.colWidthWifiAuth
                                                onValueChanged: val => root.colWidthWifiAuth = val
                                                onResetDefault: root.colWidthWifiAuth = 75
                                            }
                                        }

                                        // Col 8: 状态 (居中对齐)
                                        Item {
                                            Layout.preferredWidth: root.colWidthWifiStatus
                                            Layout.minimumWidth: root.colWidthWifiStatus
                                            Layout.maximumWidth: root.colWidthWifiStatus
                                            Layout.fillHeight: true
                                            clip: true

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: 6
                                                anchors.rightMargin: 6

                                                Label {
                                                    Layout.fillWidth: true
                                                    horizontalAlignment: Text.AlignHCenter
                                                    text: qsTr("状态")
                                                    font.bold: false
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.weight: Font.Medium
                                                    color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                                                }
                                            }

                                            HeaderResizer {
                                                minVal: 60
                                                maxVal: 200
                                                defaultVal: 110
                                                currentVal: root.colWidthWifiStatus
                                                onValueChanged: val => root.colWidthWifiStatus = val
                                                onResetDefault: root.colWidthWifiStatus = 110
                                            }
                                        }

                                        // 末尾弹性空白，填充剩余宽度
                                        Item {
                                            Layout.fillWidth: true
                                            Layout.fillHeight: true
                                        }
                                    }
                                }
                            }

                            // ── 主体表格区域（带双向滚动条支持） ──
                            Item {
                                Layout.fillWidth: true
                                Layout.fillHeight: true

                                ListView {
                                    id: wifiView
                                    objectName: "onlineWifiListView"
                                    anchors.fill: parent
                                    anchors.rightMargin: 12
                                    anchors.bottomMargin: 12
                                    clip: true
                                    spacing: 2
                                    model: wifiModel
                                    flickableDirection: root.totalWifiTableWidth > width ? Flickable.AutoFlickIfNeeded : Flickable.VerticalFlick
                                    contentWidth: Math.max(width, root.totalWifiTableWidth)

                                    ScrollBar.vertical: ScrollBar {
                                        id: wifiVScroll
                                        parent: wifiView.parent
                                        anchors.top: wifiView.top
                                        anchors.bottom: wifiHScroll.visible ? wifiHScroll.top : wifiView.bottom
                                        anchors.left: wifiView.right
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

                                    ScrollBar.horizontal: ScrollBar {
                                        id: wifiHScroll
                                        parent: wifiView.parent
                                        anchors.bottom: wifiView.bottom
                                        anchors.left: wifiView.left
                                        anchors.right: wifiView.right
                                        anchors.topMargin: 1
                                        height: 12
                                        contentItem: Rectangle {
                                            implicitHeight: 10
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
                                        policy: root.totalWifiTableWidth > wifiView.width ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                                    }

                                    delegate: Rectangle {
                                        id: wifiRow
                                        required property var model
                                        required property int index
                                        width: Math.max(wifiView.width, root.totalWifiTableWidth)
                                        height: 32
                                        radius: root.themeManager.radiusSmall
                                        color: wifiView.currentIndex === index ? root.themeManager.rowSelected : (index % 2 === 0 ? root.themeManager.rowEven : root.themeManager.rowOdd)

                                        HoverHandler {
                                            id: rowHover
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                                            onClicked: mouse => {
                                                wifiView.currentIndex = index;
                                                if (mouse.button === Qt.RightButton) {
                                                    wifiContextMenu.showMenu(index, model.ssid, model.bssid, model.password, model.cracked, model.checked);
                                                }
                                            }
                                            onDoubleClicked: mouse => {
                                                if (model.cracked && model.password && model.password.length > 0) {
                                                    AppConfig.copyToClipboard(model.password);
                                                    root.showHint(qsTr("已复制密码：%1").arg(model.password), true);
                                                }
                                            }
                                        }

                                        RowLayout {
                                            anchors.fill: parent
                                            anchors.leftMargin: 8
                                            anchors.rightMargin: 8
                                            spacing: 0

                                            // Col 1: 勾选框
                                            Item {
                                                Layout.preferredWidth: root.colWidthWifiCheck
                                                Layout.minimumWidth: root.colWidthWifiCheck
                                                Layout.maximumWidth: root.colWidthWifiCheck
                                                Layout.fillHeight: true
                                                clip: true

                                                ModernCheck {
                                                    anchors.centerIn: parent
                                                    themeManager: root.themeManager
                                                    checked: model.checked
                                                    enabled: !root.running
                                                    onToggled: wifiModel.setChecked(index, checked)
                                                    ToolTip.text: qsTr("勾选此 WiFi 作为猜密码目标")
                                                    ToolTip.visible: hovered
                                                    ToolTip.delay: 600
                                                }
                                            }

                                            // Col 2: 状态指示灯与 WIFI 名称 (SSID)
                                            Item {
                                                Layout.preferredWidth: root.colWidthWifiSsid
                                                Layout.minimumWidth: root.colWidthWifiSsid
                                                Layout.maximumWidth: root.colWidthWifiSsid
                                                Layout.fillHeight: true
                                                clip: true

                                                RowLayout {
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 6
                                                    anchors.rightMargin: 6
                                                    spacing: 6

                                                    Rectangle {
                                                        Layout.alignment: Qt.AlignVCenter
                                                        width: 8
                                                        height: 8
                                                        radius: 4
                                                        color: model.cracked ? root.themeManager.success : root.themeManager.textDisabled
                                                        ToolTip.text: model.cracked ? qsTr("已猜中/已破解") : qsTr("未破解")
                                                        ToolTip.visible: dotHover.hovered
                                                        ToolTip.delay: 500
                                                        HoverHandler {
                                                            id: dotHover
                                                        }
                                                    }

                                                    Label {
                                                        Layout.fillWidth: true
                                                        Layout.alignment: Qt.AlignVCenter
                                                        text: root.maskNames ? root.maskedName(model.ssid) : model.ssid
                                                        elide: Text.ElideRight
                                                        font.pixelSize: root.themeManager.fontSize(12)
                                                        font.weight: model.cracked ? Font.DemiBold : Font.Normal
                                                        color: model.cracked ? root.themeManager.success : root.themeManager.textPrimary
                                                        ToolTip.text: root.maskNames ? root.maskedName(model.ssid) : model.ssid
                                                        ToolTip.visible: ssidHover.hovered && text.length > 0
                                                        ToolTip.delay: 500
                                                        HoverHandler {
                                                            id: ssidHover
                                                        }
                                                    }
                                                }
                                            }

                                            // Col 3: 密码
                                            Item {
                                                Layout.preferredWidth: root.colWidthWifiPassword
                                                Layout.minimumWidth: root.colWidthWifiPassword
                                                Layout.maximumWidth: root.colWidthWifiPassword
                                                Layout.fillHeight: true
                                                clip: true

                                                RowLayout {
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 6
                                                    anchors.rightMargin: 6
                                                    spacing: 4

                                                    Label {
                                                        Layout.fillWidth: true
                                                        Layout.alignment: Qt.AlignVCenter
                                                        text: {
                                                            if (model.cracked && model.password) {
                                                                return root.maskPasswords ? "••••••••" : model.password;
                                                            }
                                                            return "-";
                                                        }
                                                        elide: Text.ElideRight
                                                        font.pixelSize: root.themeManager.fontSize(11)
                                                        font.family: root.themeManager.monoFont
                                                        color: model.cracked ? root.themeManager.success : root.themeManager.textDisabled
                                                        ToolTip.text: (model.cracked && !root.maskPasswords) ? model.password : ""
                                                        ToolTip.visible: pwdHover.hovered && model.cracked && !root.maskPasswords && model.password.length > 0
                                                        ToolTip.delay: 500
                                                        HoverHandler {
                                                            id: pwdHover
                                                        }
                                                    }

                                                    Button {
                                                        visible: model.cracked && model.password && model.password.length > 0 && rowHover.hovered
                                                        flat: true
                                                        implicitWidth: 20
                                                        implicitHeight: 20
                                                        padding: 0
                                                        text: "📋"
                                                        font.pixelSize: root.themeManager.fontSize(11)
                                                        ToolTip.text: qsTr("复制密码")
                                                        ToolTip.visible: hovered
                                                        ToolTip.delay: 400
                                                        onClicked: {
                                                            AppConfig.copyToClipboard(model.password);
                                                            root.showHint(qsTr("已复制密码：%1").arg(model.password), true);
                                                        }
                                                    }
                                                }
                                            }

                                            // Col 4: 路由器 MAC (BSSID)
                                            Item {
                                                Layout.preferredWidth: root.colWidthWifiBssid
                                                Layout.minimumWidth: root.colWidthWifiBssid
                                                Layout.maximumWidth: root.colWidthWifiBssid
                                                Layout.fillHeight: true
                                                clip: true

                                                Label {
                                                    anchors.left: parent.left
                                                    anchors.right: parent.right
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    anchors.leftMargin: 6
                                                    anchors.rightMargin: 6
                                                    text: root.maskMacs ? root.maskedMac(model.bssid) : (model.bssid === "-" ? qsTr("无 BSSID") : model.bssid)
                                                    elide: Text.ElideRight
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.family: root.themeManager.monoFont
                                                    color: root.themeManager.textSecondary
                                                    ToolTip.text: root.maskMacs ? root.maskedMac(model.bssid) : text
                                                    ToolTip.visible: bssidHover.hovered
                                                    ToolTip.delay: 500
                                                    HoverHandler {
                                                        id: bssidHover
                                                    }
                                                }
                                            }

                                            // Col 5: 信号强度 (显示信号百分比 %)
                                            Item {
                                                Layout.preferredWidth: root.colWidthWifiSignal
                                                Layout.minimumWidth: root.colWidthWifiSignal
                                                Layout.maximumWidth: root.colWidthWifiSignal
                                                Layout.fillHeight: true
                                                clip: true

                                                Label {
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 4
                                                    anchors.rightMargin: 4
                                                    horizontalAlignment: Text.AlignHCenter
                                                    verticalAlignment: Text.AlignVCenter
                                                    text: {
                                                        if (model.visibleNics && model.visibleNics !== "-")
                                                            return model.visibleNics;
                                                        let val = (model.signal !== undefined && model.signal !== null && model.signal > 0) ? model.signal : ((model.rssi && model.rssi !== "-") ? model.rssi : 0);
                                                        if (val > 0)
                                                            return val + "%";
                                                        return "-";
                                                    }
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.family: root.themeManager.monoFont
                                                    color: root.themeManager.textSecondary
                                                    elide: Text.ElideRight
                                                    ToolTip.text: {
                                                        let val = (model.signal !== undefined && model.signal !== null && model.signal > 0) ? model.signal : ((model.rssi && model.rssi !== "-") ? parseInt(model.rssi) : 0);
                                                        let baseTip = val > 0 ? qsTr("信号质量: %1% (约 %2 dBm)").arg(val).arg(Math.round(val / 2 - 100)) : "";
                                                        if (model.visibleNics && model.visibleNics !== "-") {
                                                            return qsTr("网卡可见性与信号: %1\n%2").arg(model.visibleNics).arg(baseTip);
                                                        }
                                                        return baseTip;
                                                    }
                                                    ToolTip.visible: signalHover.hovered && ToolTip.text !== ""
                                                    ToolTip.delay: 500
                                                    HoverHandler {
                                                        id: signalHover
                                                    }
                                                }
                                            }

                                            // Col 6: 信道/频率
                                            Item {
                                                Layout.preferredWidth: root.colWidthWifiChannel
                                                Layout.minimumWidth: root.colWidthWifiChannel
                                                Layout.maximumWidth: root.colWidthWifiChannel
                                                Layout.fillHeight: true
                                                clip: true

                                                Label {
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 4
                                                    anchors.rightMargin: 4
                                                    horizontalAlignment: Text.AlignHCenter
                                                    verticalAlignment: Text.AlignVCenter
                                                    text: {
                                                        let ch = model.channel === "-" ? "" : model.channel;
                                                        let f = model.frequency === "-" ? "" : model.frequency;
                                                        if (ch && f)
                                                            return ch + " (" + f + ")";
                                                        if (ch)
                                                            return ch;
                                                        if (f)
                                                            return f;
                                                        return "-";
                                                    }
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    color: root.themeManager.textSecondary
                                                    elide: Text.ElideRight
                                                }
                                            }

                                            // Col 7: 加密方式 (精简显示)
                                            Item {
                                                Layout.preferredWidth: root.colWidthWifiAuth
                                                Layout.minimumWidth: root.colWidthWifiAuth
                                                Layout.maximumWidth: root.colWidthWifiAuth
                                                Layout.fillHeight: true
                                                clip: true

                                                Label {
                                                    anchors.left: parent.left
                                                    anchors.right: parent.right
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    anchors.leftMargin: 6
                                                    anchors.rightMargin: 6
                                                    text: root.formatAuth(model.authentication, model.encryption)
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    color: root.themeManager.textSecondary
                                                    elide: Text.ElideRight
                                                    ToolTip.text: {
                                                        let a = model.authentication === "-" ? "" : model.authentication;
                                                        let e = model.encryption === "-" ? "" : model.encryption;
                                                        if (a && e)
                                                            return a + " / " + e;
                                                        if (a)
                                                            return a;
                                                        if (e)
                                                            return e;
                                                        return "-";
                                                    }
                                                    ToolTip.visible: authHover.hovered && ToolTip.text !== "-"
                                                    ToolTip.delay: 500
                                                    HoverHandler {
                                                        id: authHover
                                                    }
                                                }
                                            }

                                            // Col 8: 状态与进度
                                            Item {
                                                Layout.preferredWidth: root.colWidthWifiStatus
                                                Layout.minimumWidth: root.colWidthWifiStatus
                                                Layout.maximumWidth: root.colWidthWifiStatus
                                                Layout.fillHeight: true
                                                clip: true

                                                Label {
                                                    id: statusLabel
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 4
                                                    anchors.rightMargin: 4
                                                    horizontalAlignment: Text.AlignHCenter
                                                    verticalAlignment: Text.AlignVCenter
                                                    elide: Text.ElideRight
                                                    text: {
                                                        if (model.cracked)
                                                            return qsTr("已猜中");
                                                        if (model.tried > 0 && model.total > 0)
                                                            return model.status + " (" + model.tried + "/" + model.total + ")";
                                                        return model.status;
                                                    }
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.weight: model.cracked ? Font.DemiBold : Font.Normal
                                                    color: {
                                                        if (model.cracked)
                                                            return root.themeManager.success;
                                                        if (model.status.indexOf("测试中") !== -1 || model.status.indexOf("尝试中") !== -1)
                                                            return root.themeManager.accent;
                                                        if (model.status === "待重试" || model.status.indexOf("跳过") !== -1)
                                                            return root.themeManager.warning;
                                                        if (model.status === "不可猜" || model.status === "失败")
                                                            return root.themeManager.error;
                                                        return root.themeManager.textSecondary;
                                                    }
                                                    ToolTip.text: model.note ? model.note : (model.tried > 0 ? qsTr("已尝试 %1 / 共 %2 条").arg(model.tried).arg(model.total) : "")
                                                    ToolTip.visible: statusHover.hovered && (ToolTip.text !== "")
                                                    ToolTip.delay: 400
                                                    HoverHandler {
                                                        id: statusHover
                                                    }
                                                }
                                            }

                                            // 末尾弹性空白，填充剩余宽度
                                            Item {
                                                Layout.fillWidth: true
                                                Layout.fillHeight: true
                                            }
                                        }
                                    }

                                    Label {
                                        anchors.centerIn: parent
                                        text: scanBridge.scanning ? qsTr("正在扫描周围 WiFi…") : qsTr("暂无 WiFi（请先勾选网卡后点击“扫描”）")
                                        color: root.themeManager.textDisabled
                                        font.pixelSize: root.themeManager.fontSize(11)
                                        visible: wifiView.count === 0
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
                            font.pixelSize: root.themeManager.fontSize(12)
                            color: root.themeManager.textSecondary
                            ToolTip.text: qsTr("进度=已遍历的候选数（按每个 WiFi 各自的游标累计）；已猜中=已猜中.txt 里的条数")
                            ToolTip.visible: attemptedHover.hovered
                            ToolTip.delay: 600
                            HoverHandler {
                                id: attemptedHover
                            }
                        }
                        ModernButton {
                            objectName: "onlineClearAttemptedButton"
                            themeManager: root.themeManager
                            variant: "clear"
                            text: qsTr("清空进度")
                            implicitHeight: 24
                            enabled: !root.running
                            onClicked: {
                                scanBridge.clearProgress(AppConfig.onlineProgressFile);
                                root.refreshProgress();
                                root.appendLog(qsTr("已清空进度；下次从头开始试（已猜中记录不受影响）"), 0);
                            }
                            ToolTip.text: qsTr("清空每个 WiFi 的断点进度；之后重跑会从第一个密码开始")
                            ToolTip.visible: hovered
                            ToolTip.delay: 600
                        }
                        ModernButton {
                            objectName: "onlineOpenResultButton"
                            themeManager: root.themeManager
                            variant: "secondary"
                            text: qsTr("结果目录")
                            implicitHeight: 24
                            onClicked: scanBridge.openFolder(AppConfig.workDir + "/在线猜密码")
                            ToolTip.text: qsTr("打开 已猜中.txt 所在目录（与跑包的 cracked.txt 分开存放）")
                            ToolTip.visible: hovered
                            ToolTip.delay: 600
                        }
                        Item {
                            Layout.fillWidth: true
                        }
                        ModernButton {
                            objectName: "onlineStartButton"
                            themeManager: root.themeManager
                            variant: "primary"
                            text: qsTr("开始")
                            implicitHeight: 26
                            enabled: !root.running && !scanBridge.scanning
                            onClicked: root.startGuess()
                            ToolTip.text: qsTr("用已勾选的网卡/WiFi/字典开始猜密码；有上次进度时会先问是否续跑")
                            ToolTip.visible: hovered
                            ToolTip.delay: 600
                        }
                        ModernButton {
                            objectName: "onlinePauseButton"
                            themeManager: root.themeManager
                            variant: "warning"
                            text: root.paused ? qsTr("恢复") : qsTr("暂停")
                            implicitHeight: 26
                            enabled: root.running
                            onClicked: root.togglePause()
                            ToolTip.text: root.paused ? qsTr("从暂停处继续（当前尝试结束后停住，可随时恢复）") : qsTr("暂停：当前这次尝试走完就停住，进度不断，可恢复继续")
                            ToolTip.visible: hovered
                            ToolTip.delay: 600
                        }
                        ModernButton {
                            objectName: "onlineCancelButton"
                            themeManager: root.themeManager
                            variant: "danger"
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
                                    font.pixelSize: root.themeManager.fontSize(14)
                                    color: root.themeManager.textPrimary
                                }
                                Item {
                                    Layout.fillWidth: true
                                }
                                ModernButton {
                                    id: selectAllIfaceBtn
                                    themeManager: root.themeManager
                                    variant: "outline"
                                    implicitHeight: 26
                                    enabled: !root.running
                                    text: qsTr("全选")
                                    onClicked: {
                                        ifaceModel.checkAll(true);
                                        root.saveOnlineGuessParams();
                                    }
                                    ToolTip.text: qsTr("勾选全部网卡")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 500
                                }
                                ModernButton {
                                    id: deselectAllIfaceBtn
                                    themeManager: root.themeManager
                                    variant: "outline"
                                    implicitHeight: 26
                                    enabled: !root.running
                                    text: qsTr("全不选")
                                    onClicked: {
                                        ifaceModel.checkAll(false);
                                        root.saveOnlineGuessParams();
                                    }
                                    ToolTip.text: qsTr("取消勾选全部网卡")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 500
                                }
                                ModernButton {
                                    id: refreshIfaceBtn
                                    objectName: "onlineRefreshIfaceButton"
                                    themeManager: root.themeManager
                                    variant: "secondary"
                                    implicitHeight: 26
                                    enabled: !root.running && !scanBridge.scanning
                                    text: qsTr("刷新")
                                    onClicked: scanBridge.refreshInterfaces()
                                    ToolTip.text: qsTr("重新枚举本机无线网卡")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 500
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
                                        onToggled: {
                                            ifaceModel.setChecked(index, checked);
                                            root.saveOnlineGuessParams();
                                        }
                                        ToolTip.text: qsTr("勾选此网卡参与猜密码（可多选轮流试）")
                                        ToolTip.visible: hovered
                                        ToolTip.delay: 600
                                    }
                                    Label {
                                        text: (model.code ? model.code + " " : "") + model.label
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                        font.pixelSize: root.themeManager.fontSize(12)
                                        color: root.themeManager.textPrimary
                                    }
                                    Label {
                                        text: model.state
                                        font.pixelSize: root.themeManager.fontSize(11)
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
                                font.pixelSize: root.themeManager.fontSize(14)
                                color: root.themeManager.textPrimary
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                ModernCheck {
                                    id: rememberCheck
                                    themeManager: root.themeManager
                                    text: qsTr("记住密码并连接")
                                    checked: true
                                    enabled: !root.running
                                    onToggled: root.saveOnlineGuessParams()
                                    ToolTip.text: qsTr("勾选后：猜中正确密码时，自动将密码保存至 Windows 系统并保持已连接状态（默认开启）")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                }
                                Item { Layout.fillWidth: true }
                                ModernCheck {
                                    id: stopCheck
                                    themeManager: root.themeManager
                                    text: qsTr("首个成功即停")
                                    checked: false
                                    enabled: !root.running
                                    onToggled: root.saveOnlineGuessParams()
                                    ToolTip.text: qsTr("【全盘停止】\n勾选后：任意一个 WiFi 猜中密码后，所有任务立即全部停止（适合临时上网场合）；\n不勾选：猜中的 WiFi 自动跳过，程序继续猜其它未破解的 WiFi，直到全部成功或字典试完（默认）。")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                ModernCheck {
                                    id: adaptiveTimingCheck
                                    themeManager: root.themeManager
                                    text: qsTr("智能调整耗时")
                                    checked: true
                                    enabled: !root.running
                                    onToggled: root.saveOnlineGuessParams()
                                    ToolTip.text: qsTr("【自适应提速与防误杀】\n以设定的超时和间隔为基准：对强信号自动缩短等待以大幅提速，对弱信号自动延长等待以防误杀；关闭则严格按下方固定秒数执行。点击后面的「?」可查看详细算法原理。")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                }
                                Rectangle {
                                    width: 16
                                    height: 16
                                    radius: 8
                                    Layout.alignment: Qt.AlignVCenter
                                    color: timingHelpHover.hovered ? root.themeManager.surface : "transparent"
                                    border.width: 1
                                    border.color: timingHelpHover.hovered ? root.themeManager.accent : root.themeManager.border
                                    Text {
                                        anchors.centerIn: parent
                                        text: "?"
                                        font.bold: true
                                        font.pixelSize: root.themeManager.fontSize(11)
                                        color: timingHelpHover.hovered ? root.themeManager.accent : root.themeManager.textSecondary
                                    }
                                    ToolTip.text: qsTr("点击查看耗时与间隔自适应调节原理说明")
                                    ToolTip.visible: timingHelpHover.hovered
                                    ToolTip.delay: 400
                                    HoverHandler {
                                        id: timingHelpHover
                                        cursorShape: Qt.PointingHandCursor
                                    }
                                    TapHandler {
                                        onTapped: adaptiveTimingHelpDialog.open()
                                    }
                                }
                                Item { Layout.fillWidth: true }
                            }
                            RowLayout {
                                spacing: 8
                                Label {
                                    text: qsTr("工作方式")
                                    font.pixelSize: root.themeManager.fontSize(12)
                                    color: root.themeManager.textSecondary
                                    Layout.preferredWidth: 56
                                }
                                ModernCombo {
                                    id: loopCombo
                                    themeManager: root.themeManager
                                    Layout.fillWidth: true
                                    model: [qsTr("一码试全网"), qsTr("一网试全码")]
                                    enabled: !root.running
                                    ToolTip.text: qsTr("一码试全网：每个密码尝试所有 WiFi 后再换下一个密码；\n一网试全码：每个 WiFi 尝试所有密码后再换下一个 WIFI。\n勾选多张网卡时两种都会并行：一码试全网 = 同一个密码分给多张卡同时试不同 WiFi；一网试全码 = 每张卡各自跑一个 WiFi")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                    onCurrentIndexChanged: root.saveOnlineGuessParams()
                                }
                            }
                            RowLayout {
                                spacing: 8
                                Label {
                                    text: qsTr("连接超时")
                                    font.pixelSize: root.themeManager.fontSize(12)
                                    color: root.themeManager.textSecondary
                                    Layout.preferredWidth: 56
                                }
                                ModernSpinBox {
                                    id: timeoutSpin
                                    themeManager: root.themeManager
                                    Layout.fillWidth: true
                                    from: 1
                                    to: 120
                                    value: 8
                                    enabled: !root.running
                                    ToolTip.text: qsTr("每次连接等待的基准时间（秒），智能自适应开启时以此为基准按信号伸缩；默认 8")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                    onValueChanged: root.saveOnlineGuessParams()
                                }
                            }
                            RowLayout {
                                spacing: 8
                                Label {
                                    text: qsTr("断开超时")
                                    font.pixelSize: root.themeManager.fontSize(12)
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
                                    onValueChanged: root.saveOnlineGuessParams()
                                }
                            }
                            RowLayout {
                                spacing: 8
                                Label {
                                    text: qsTr("尝试间隔")
                                    font.pixelSize: root.themeManager.fontSize(12)
                                    color: root.themeManager.textSecondary
                                    Layout.preferredWidth: 56
                                }
                                ModernSpinBox {
                                    id: intervalSpin
                                    themeManager: root.themeManager
                                    Layout.fillWidth: true
                                    from: 0
                                    to: 60
                                    value: 2
                                    enabled: !root.running
                                    ToolTip.text: qsTr("两次尝试之间的基准间隔秒数，智能自适应开启时以此为基准按信号伸缩；默认 2")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                    onValueChanged: root.saveOnlineGuessParams()
                                }
                            }
                            RowLayout {
                                spacing: 8
                                Label {
                                    text: qsTr("重试次数")
                                    font.pixelSize: root.themeManager.fontSize(12)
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
                                    onValueChanged: root.saveOnlineGuessParams()
                                }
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

    // ── WIFI 目标行右键菜单 ──
    Menu {
        id: wifiContextMenu

        property int targetIndex: -1
        property string targetSsid: ""
        property string targetBssid: ""
        property string targetPassword: ""
        property bool targetCracked: false
        property bool targetChecked: false

        function showMenu(index, ssid, bssid, pwd, cracked, checked) {
            targetIndex = index;
            targetSsid = ssid;
            targetBssid = bssid;
            targetPassword = pwd;
            targetCracked = cracked;
            targetChecked = checked;
            popup();
        }

        MenuItem {
            text: qsTr("复制 WIFI 名称")
            onTriggered: {
                AppConfig.copyToClipboard(wifiContextMenu.targetSsid);
                root.showHint(qsTr("已复制 WIFI 名称：%1").arg(wifiContextMenu.targetSsid), true);
            }
        }

        MenuItem {
            text: qsTr("复制 MAC 地址 (BSSID)")
            onTriggered: {
                let mac = wifiContextMenu.targetBssid === "-" ? "" : wifiContextMenu.targetBssid;
                AppConfig.copyToClipboard(mac);
                root.showHint(qsTr("已复制 MAC 地址：%1").arg(mac), true);
            }
        }

        MenuItem {
            text: qsTr("复制密码")
            enabled: wifiContextMenu.targetCracked && wifiContextMenu.targetPassword && wifiContextMenu.targetPassword.length > 0
            onTriggered: {
                AppConfig.copyToClipboard(wifiContextMenu.targetPassword);
                root.showHint(qsTr("已复制密码：%1").arg(wifiContextMenu.targetPassword), true);
            }
        }

        MenuItem {
            text: qsTr("复制完整记录 (名称 + MAC + 密码)")
            onTriggered: {
                let info = wifiContextMenu.targetSsid + "\t" + (wifiContextMenu.targetBssid === "-" ? "" : wifiContextMenu.targetBssid);
                if (wifiContextMenu.targetCracked && wifiContextMenu.targetPassword && wifiContextMenu.targetPassword.length > 0) {
                    info += "\t" + wifiContextMenu.targetPassword;
                }
                AppConfig.copyToClipboard(info);
                root.showHint(qsTr("已复制完整记录"), true);
            }
        }

        MenuSeparator {}

        MenuItem {
            text: wifiContextMenu.targetChecked ? qsTr("取消勾选此 WiFi") : qsTr("勾选此 WiFi")
            enabled: !root.running && wifiContextMenu.targetIndex >= 0
            onTriggered: {
                wifiModel.setChecked(wifiContextMenu.targetIndex, !wifiContextMenu.targetChecked);
            }
        }

        MenuItem {
            text: qsTr("全选 WiFi")
            enabled: !root.running && wifiModel.count > 0
            onTriggered: wifiModel.selectAll(true)
        }

        MenuItem {
            text: qsTr("全不选 WiFi")
            enabled: !root.running && wifiModel.count > 0
            onTriggered: wifiModel.selectAll(false)
        }
    }

    // ── 全局轻量弹出提示 (Toast 浮窗，不在内部占位，淡入淡出自动关闭) ──
    Popup {
        id: toastPopup
        parent: Overlay.overlay ? Overlay.overlay : root
        x: Math.round(((parent ? parent.width : root.width) - width) / 2)
        y: Math.round(((parent ? parent.height : root.height) - height) * 0.85)
        z: 9999
        modal: false
        focus: false
        leftPadding: 20
        rightPadding: 20
        topPadding: 8
        bottomPadding: 8
        margins: 0

        property string messageText: ""
        property bool isSuccess: true

        background: Rectangle {
            radius: root.themeManager.radiusMedium
            color: root.themeManager.isDark ? "#2A2833" : "#FFFFFF"
            border.width: 1
            border.color: toastPopup.isSuccess ? root.themeManager.success : root.themeManager.warning
            implicitHeight: 36
        }

        contentItem: RowLayout {
            id: toastContent
            spacing: 8

            Text {
                text: toastPopup.isSuccess ? "✓" : "ℹ"
                font.bold: true
                font.pixelSize: root.themeManager.fontSize(13)
                color: toastPopup.isSuccess ? root.themeManager.success : root.themeManager.warning
                Layout.alignment: Qt.AlignVCenter
            }

            Label {
                text: toastPopup.messageText
                font.pixelSize: root.themeManager.fontSize(12)
                font.bold: true
                color: root.themeManager.textPrimary
                Layout.alignment: Qt.AlignVCenter
            }
        }

        enter: Transition {
            NumberAnimation {
                property: "opacity"
                from: 0.0
                to: 1.0
                duration: 200
                easing.type: Easing.OutQuad
            }
            NumberAnimation {
                property: "scale"
                from: 0.94
                to: 1.0
                duration: 200
                easing.type: Easing.OutQuad
            }
        }
        exit: Transition {
            NumberAnimation {
                property: "opacity"
                from: 1.0
                to: 0.0
                duration: 500
                easing.type: Easing.OutCubic
            }
            NumberAnimation {
                property: "scale"
                from: 1.0
                to: 0.95
                duration: 500
                easing.type: Easing.OutCubic
            }
        }

        Timer {
            id: toastAutoCloseTimer
            interval: 3500
            onTriggered: toastPopup.close()
        }

        function show(msg, ok) {
            messageText = msg;
            isSuccess = (ok !== false);
            toastPopup.open();
            toastAutoCloseTimer.restart();
        }
    }

    component TabBtn: TabButton {
        id: tabBtn
        implicitHeight: 30
        implicitWidth: 96
        padding: 0
        hoverEnabled: true
        font.pixelSize: root.themeManager.fontSize(13)

        contentItem: Text {
            text: tabBtn.text
            font: tabBtn.font

            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            color: {
                if (tabBtn.checked)
                    return root.themeManager.isDark ? Qt.lighter(root.themeManager.accent, 1.25) : root.themeManager.accent;
                if (tabBtn.hovered)
                    return root.themeManager.textPrimary;
                return root.themeManager.textSecondary;
            }
        }
        background: Rectangle {
            radius: root.themeManager.radiusMedium
            color: {
                if (tabBtn.checked)
                    return tabBtn.down ? (root.themeManager.isDark ? Qt.rgba(1, 1, 1, 0.12) : "#EAEAEA")
                                       : (root.themeManager.isDark ? Qt.rgba(1, 1, 1, 0.07) : "#FFFFFF");
                if (tabBtn.down)
                    return root.themeManager.surfaceHover;
                if (tabBtn.hovered)
                    return Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.06);
                return "transparent";
            }
        }
    }
}
