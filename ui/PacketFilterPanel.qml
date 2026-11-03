pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import WifiCracker

// 包过滤面板（PLAN-PACKET-TOOL §5.3）：条件区 + 包表（含信号列）+ 聚合条 + 输出与日志。
// 输入只收抓包三件套；哈希拖入拒绝并提示"哈希无帧结构，请用转换页"。
// 包表只预览当前首个勾选文件（inspect），过滤运行对全部勾选文件生效。
ColumnLayout {
    id: root
    objectName: "packetFilterPanel"
    required property var themeManager
    property var fileModel: PacketFileListModel {}
    property var packetModel: PacketListModel {}
    property var logModel: LogListModel {}
    property var runner

    property bool running: false
    property int percent: 0
    property string statusText: qsTr("就绪")
    property string estimateText: qsTr("添加抓包文件后显示预计规模")
    property string inspectAgg: qsTr("选择文件后点“预览包表”")
    property var results: []
    property string resultsTotal: ""
    // 已勾选文件数（Start/预览门禁锚点：只看勾选，不看列表总数，经 selectionChanged 刷新）
    property int enabledFileCount: 0
    property int totalFileCount: 0

    property bool suppressSettingsChanged: false
    signal settingsChanged()

    function notifySettingsChanged() {
        if (!root.suppressSettingsChanged)
            root.settingsChanged();
    }

    function collectSettings() {
        return {
            "outDir": outDirField.text,
            "bssid": bssidField.text,
            "name": essidField.text,
            "frameType": frameTypeField.text,
            "channel": channelField.text,
            "minRssiEnabled": dbmCheck.checked,
            "minRssi": dbmSpin.value,
            "onlyHandshake": hsCheck.checked,
            "timeFilterEnabled": timeCheck.checked,
            "timeBegin": beginField.text,
            "timeEnd": endField.text,
            "previewLimit": previewSpin.value,
            "tabIndex": rightTabBar.currentIndex,
            "hideParent": root.hideParent,
            "hideEmpty": root.hideEmpty
        };
    }

    function applySettings(cfg) {
        if (!cfg) return;
        root.suppressSettingsChanged = true;
        try {
            if (cfg.outDir !== undefined && cfg.outDir.length > 0)
                outDirField.text = cfg.outDir;
            if (cfg.bssid !== undefined)
                bssidField.text = cfg.bssid;
            if (cfg.name !== undefined)
                essidField.text = cfg.name;
            if (cfg.frameType !== undefined)
                frameTypeField.text = cfg.frameType;
            if (cfg.channel !== undefined)
                channelField.text = cfg.channel;
            if (cfg.minRssiEnabled !== undefined)
                dbmCheck.checked = !!cfg.minRssiEnabled;
            if (cfg.minRssi !== undefined)
                dbmSpin.value = cfg.minRssi;
            if (cfg.onlyHandshake !== undefined)
                hsCheck.checked = !!cfg.onlyHandshake;
            if (cfg.timeFilterEnabled !== undefined)
                timeCheck.checked = !!cfg.timeFilterEnabled;
            if (cfg.timeBegin !== undefined)
                beginField.text = cfg.timeBegin;
            if (cfg.timeEnd !== undefined)
                endField.text = cfg.timeEnd;
            if (cfg.previewLimit !== undefined)
                previewSpin.value = cfg.previewLimit;
            if (cfg.tabIndex !== undefined && cfg.tabIndex >= 0 && cfg.tabIndex < 3)
                rightTabBar.currentIndex = cfg.tabIndex;
            if (cfg.hideParent !== undefined) {
                root.hideParent = !!cfg.hideParent;
                if (root.packetModel)
                    root.packetModel.hideParent = root.hideParent;
            }
            if (cfg.hideEmpty !== undefined) {
                root.hideEmpty = !!cfg.hideEmpty;
                if (root.packetModel)
                    root.packetModel.hideEmpty = root.hideEmpty;
            }
        } finally {
            root.suppressSettingsChanged = false;
        }
    }

    // ── 数据包表格各列宽度（可拖拽调节与双击复位）──
    property real colWidthIndex: 64
    property real colWidthName: 180
    property real colWidthBssid: 130
    property real colWidthSta: 130
    property real colWidthType: 85
    property real colWidthRssi: 68
    property real colWidthFreq: 95
    readonly property real totalTableWidth: colWidthIndex + colWidthName + colWidthBssid + colWidthSta + colWidthType + colWidthRssi + colWidthFreq + 16

    function refreshFileCounts() {
        let n = 0;
        try {
            if (root.fileModel) {
                if (typeof root.fileModel.rowCount === "function")
                    n = root.fileModel.rowCount();
                else if (root.fileModel.allFiles) {
                    const fs = root.fileModel.allFiles();
                    n = fs ? fs.length : 0;
                }
            }
        } catch (e) {}
        root.totalFileCount = n;
        root.refreshEnabledCount();
        root.refreshInputSuffix();
    }

    function refreshEnabledCount() {
        let n = 0;
        try {
            if (root.fileModel) {
                if (typeof root.fileModel.enabledCount === "number")
                    n = root.fileModel.enabledCount;
                else if (typeof root.fileModel.enabledCount === "function")
                    n = root.fileModel.enabledCount();
                else if (root.fileModel.enabledFiles) {
                    const fs = root.fileModel.enabledFiles();
                    n = fs ? fs.length : 0;
                }
            }
        } catch (e) {}
        root.enabledFileCount = n;
    }

    property string inputSuffix: ""
    property string errorText: ""
    property int fileOpenRequests: 0
    property int outFolderOpenRequests: 0
    property int previewRequests: 0

    property bool hideParent: false
    property bool hideEmpty: false
    property var expandedMap: ({})
    property int activePreviewIndex: 0

    function isFileExpanded(idx) {
        if (root.expandedMap[idx] === undefined)
            return true;
        return !!root.expandedMap[idx];
    }
    function isFileExpandedByName(key) {
        if (!key)
            return true;
        if (root.expandedMap[key] === undefined)
            return true;
        return !!root.expandedMap[key];
    }
    function setFileExpanded(idx, exp) {
        let m = Object.assign({}, root.expandedMap);
        m[idx] = exp;
        root.expandedMap = m;
    }
    function setFileExpandedByName(key, exp) {
        if (!key)
            return;
        let m = Object.assign({}, root.expandedMap);
        m[key] = exp;
        root.expandedMap = m;
    }
    function toggleFileExpanded(idx) {
        root.setFileExpanded(idx, !root.isFileExpanded(idx));
    }
    function toggleFileExpandedByName(key) {
        root.setFileExpandedByName(key, !root.isFileExpandedByName(key));
    }
    function fileIndexByName(fn) {
        if (!fn)
            return -1;
        try {
            if (root.fileModel && typeof root.fileModel.allFiles === "function") {
                const all = root.fileModel.allFiles();
                for (let i = 0; i < all.length; ++i) {
                    if (root.baseName(all[i]) === fn)
                        return i;
                }
            }
        } catch (e) {}
        return -1;
    }
    function expandAll() {
        let m = {};
        const c = root.totalFileCount;
        for (let i = 0; i < c; ++i) {
            m[i] = true;
            let fn = root.getFileNameAt(i);
            if (fn !== "")
                m[fn] = true;
        }
        root.expandedMap = m;
    }
    function collapseAll() {
        let m = {};
        const c = root.totalFileCount;
        for (let i = 0; i < c; ++i) {
            m[i] = false;
            let fn = root.getFileNameAt(i);
            if (fn !== "")
                m[fn] = false;
        }
        root.expandedMap = m;
    }
    function clearAll() {
        root._inspectQueue = [];
        root._currentInspectIndex = -1;
        root.currentTask = "";
        if (root.fileModel && root.fileModel.clear)
            root.fileModel.clear();
        if (root.packetModel && root.packetModel.clear)
            root.packetModel.clear();
        root.results = [];
        root.resultsTotal = "";
        root.inspectAgg = qsTr("选择文件后点“预览包表”");
        root.activePreviewIndex = 0;
        root.refreshFileCounts();
    }

    function suffixOf(p) {
        const s = String(p || "");
        const i = s.lastIndexOf(".");
        if (i < 0)
            return "";
        return s.slice(i + 1).toLowerCase();
    }
    function isHashSuffix(s) {
        return s === "hc22000" || s === "hccapx";
    }
    function isCaptureSuffix(s) {
        return s === "pcap" || s === "pcapng" || s === "cap";
    }
    function baseName(p) {
        return String(p || "").split(/[\\/]/).pop();
    }
    function getFilePathAt(idx) {
        try {
            if (root.fileModel) {
                if (typeof root.fileModel.allFiles === "function") {
                    const all = root.fileModel.allFiles();
                    if (idx >= 0 && idx < all.length) {
                        return String(all[idx] || "");
                    }
                }
            }
        } catch (e) {}
        return "";
    }
    function getFileNameAt(idx) {
        try {
            const p = root.getFilePathAt(idx);
            if (p !== "")
                return root.baseName(p);
        } catch (e) {}
        return "";
    }
    function statusColor(st) {
        if (st === undefined || st === null)
            return root.themeManager.textSecondary;
        const s = String(st);
        if (s === "完成")
            return root.themeManager.success;
        if (s === "失败")
            return root.themeManager.error;
        if (s.indexOf("取消") >= 0 || s.indexOf("跳过") >= 0)
            return root.themeManager.warning;
        return root.themeManager.textSecondary;
    }
    function formatTime(us) {
        if (us === undefined || us === null)
            return "";
        const ms = Math.floor(Number(us) / 1000);
        if (!isFinite(ms))
            return "";
        const d = new Date(ms);
        const p2 = n => (n < 10 ? "0" + n : "" + n);
        return d.getFullYear() + "-" + p2(d.getMonth() + 1) + "-" + p2(d.getDate()) + " " + p2(d.getHours()) + ":" + p2(d.getMinutes()) + ":" + p2(d.getSeconds());
    }
    function parseTimeToUs(s) {
        const t = Date.parse(String(s || "").trim().replace(" ", "T"));
        if (isNaN(t))
            return -1;
        return Math.floor(t * 1000);
    }
    function currentPreviewPath() {
        try {
            const all = root.fileModel ? root.fileModel.allFiles() : [];
            if (root.activePreviewIndex >= 0 && root.activePreviewIndex < all.length) {
                return String(all[root.activePreviewIndex]);
            }
            const fs = root.fileModel ? root.fileModel.enabledFiles() : [];
            if (fs && fs.length > 0)
                return String(fs[0]);
            if (all && all.length > 0)
                return String(all[0]);
        } catch (e) {}
        return "";
    }
    // AP 胶囊纯视图过滤：点中已选 AP = 取消；点别的 = 切换；不碰文件、不碰引擎参数。
    function toggleApFilter(key, shown) {
        if (!root.packetModel)
            return;
        try {
            if (root.packetModel.hasBssidFilter && root.packetModel.bssidFilter === String(shown || "")) {
                root.packetModel.clearBssidFilter();
            } else {
                const n = root.packetModel.applyBssidFilter(String(key || ""));
                if (n === 0 && root.logModel && root.logModel.append)
                    root.logModel.append(qsTr("[信息] 该 AP 在当前预览中无包：") + shown, 0);
            }
        } catch (e) {}
    }
    function clearApFilter() {
        try {
            if (root.packetModel)
                root.packetModel.clearBssidFilter();
        } catch (e) {}
    }

    property var _inspectQueue: []
    property int _currentInspectIndex: -1
    property string currentTask: ""

    function queueInspectAll() {
        if (!root.fileModel)
            return;
        const count = root.totalFileCount;
        for (let i = 0; i < count; ++i) {
            const fn = root.getFileNameAt(i);
            let needed = false;
            if (root.packetModel && typeof root.packetModel.isFilePlaceholder === "function") {
                needed = root.packetModel.isFilePlaceholder(fn);
            } else {
                needed = true;
            }
            if (needed) {
                if (root._inspectQueue.indexOf(i) < 0 && i !== root._currentInspectIndex) {
                    root._inspectQueue.push(i);
                }
            }
        }
        root.processInspectQueue();
    }

    function processInspectQueue() {
        if (root.running)
            return;
        if (root._inspectQueue.length === 0)
            return;
        const nextIdx = root._inspectQueue.shift();
        root._currentInspectIndex = nextIdx;
        root.startPreview(nextIdx);
    }

    // ── runner 同步 ──
    Connections {
        target: root.runner ?? null
        ignoreUnknownSignals: true
        enabled: root.runner !== undefined && root.runner !== null
        function onRunningChanged() {
            if (root.runner && root.runner.running !== undefined)
                root.running = root.runner.running;
        }
        function onProgressChanged(pct, text) {
            root.percent = pct;
            root.statusText = text;
        }
        function onLogLine(line) {
            if (root.logModel && root.logModel.append)
                root.logModel.append(line, 0);
        }
        function onResultsReady(rows) {
            root.onResultsReady(rows);
        }
        function onEstimateReady(text) {
            root.onEstimateReady(text);
        }
        function onFinished(ok, message) {
            root.running = false;
            root.statusText = message;
            const prev = root.currentTask;
            root.currentTask = "";
            root._currentInspectIndex = -1;
            if (root.logModel && root.logModel.append)
                root.logModel.append((ok ? qsTr("[成功] ") : qsTr("[失败] ")) + message, ok ? 1 : 3);
            if (prev === "inspect") {
                Qt.callLater(root.processInspectQueue);
            }
        }
    }

    property bool _estimateScheduled: false
    function requestEstimateSoon() {
        if (root._estimateScheduled)
            return;
        root._estimateScheduled = true;
        Qt.callLater(root.doRequestEstimate);
    }
    function doRequestEstimate() {
        root._estimateScheduled = false;
        if (!root.runner || !root.runner.requestEstimate)
            return;
        try {
            root.runner.requestEstimate(root.collectParams());
        } catch (e) {}
    }
    Connections {
        target: root.fileModel ?? null
        ignoreUnknownSignals: true
        enabled: root.fileModel !== undefined && root.fileModel !== null
        function onRowsInserted() {
            root.refreshFileCounts();
            root.requestEstimateSoon();
        }
        function onRowsRemoved() {
            root.refreshFileCounts();
            root.requestEstimateSoon();
        }
        function onModelReset() {
            root.refreshFileCounts();
            root.requestEstimateSoon();
        }
        function onSelectionChanged() {
            root.refreshFileCounts();
            root.requestEstimateSoon();
        }
    }

    function onResultsReady(rows) {
        if (!rows)
            rows = [];
        if (root.currentTask === "inspect" || (rows.length > 0 && rows[0].bssid !== undefined)) {
            // inspect 包行 → 包表模型（总数/截断不由本分支解析，等随后 estimateReady(agg) 固定文案补齐）
            try {
                let fn = root.getFileNameAt(root.activePreviewIndex);
                if (fn === "")
                    fn = root.baseName(root.currentPreviewPath());
                if (fn === "")
                    fn = qsTr("抓包文件");
                if (root.packetModel && typeof root.packetModel.setFileName === "function")
                    root.packetModel.setFileName(fn);
                else if (root.packetModel)
                    root.packetModel.fileName = fn;
                if (root.packetModel && typeof root.packetModel.setFilePackets === "function")
                    root.packetModel.setFilePackets(fn, rows);
                else
                    root.packetModel.setRows(rows);
            } catch (e) {}
            return;
        }
        root.results = rows;
        let done = 0;
        let keptSum = 0;
        let totalSum = 0;
        let sigSum = 0;
        for (let i = 0; i < root.results.length; ++i) {
            const r = root.results[i] || {};
            if (String(r.status || "") === "完成")
                ++done;
            keptSum += Number(r.kept || 0);
            totalSum += Number(r.total || 0);
            sigSum += Number(r.withSignal || 0);
        }
        root.resultsTotal = root.results.length > 0 ? qsTr("合计：完成 %1 / %2 个输出 · 共 %3 包 / 保留 %4 包 / 有信号 %5 包").arg(done).arg(root.results.length).arg(totalSum).arg(keptSum).arg(sigSum) : "";
    }
    function onEstimateReady(text) {
        const s = String(text || "");
        // inspect 聚合条："共 N 包 / ..."（过滤预估是"共 N 个文件"）
        if (s.indexOf("共 ") === 0 && s.indexOf("包") >= 0 && s.indexOf("个文件") < 0) {
            root.inspectAgg = s;
            try {
                // 截断判定只认完整截断子句（与 runner 固定文案同口径），
                // 总数取首个"共 N 包"，不读包表行数。
                const trunc = /仅预览前\s*\d+\s*包/.test(s);
                let total = root.packetModel.rowCount ? root.packetModel.rowCount() : 0;
                const m = /共\s*(\d+)\s*包/.exec(s);
                if (m)
                    total = Number(m[1]);
                root.packetModel.setMeta(total, trunc);
            } catch (e) {}
            return;
        }
        root.estimateText = s;
    }
    function showError(msg) {
        root.errorText = msg;
        errorDialog.open();
    }
    function savedDialogFolder() {
        try {
            const last = AppConfig.lastDialogDir("packet");
            if (last && last.length > 0)
                return last;
        } catch (e) {}
        return "";
    }
    function openFileDialog() {
        root.fileOpenRequests++;
        const last = root.savedDialogFolder();
        if (last !== "")
            fileDialog.currentFolder = last;
        fileDialog.open();
    }
    function openFolderDialog() {
        root.fileOpenRequests++;
        const last = root.savedDialogFolder();
        if (last !== "")
            folderDialog.currentFolder = last;
        folderDialog.open();
    }
    function openOutFolderDialog() {
        root.outFolderOpenRequests++;
        outFolderDialog.open();
    }
    function refreshInputSuffix() {
        if (!root.fileModel)
            return;
        let files = [];
        try {
            files = root.fileModel.allFiles();
        } catch (e) {}
        root.inputSuffix = files.length > 0 ? root.suffixOf(files[0]) : "";
    }
    function gatePaths(paths) {
        let cur = "";
        try {
            cur = root.fileModel ? String(root.fileModel.suffixKey() || "") : "";
        } catch (e) {}
        if (cur === "" && root.inputSuffix !== "")
            cur = root.inputSuffix;
        let first = cur;
        let ok = [];
        let badHash = [];
        let badMixed = [];
        for (const p of paths) {
            const s = root.suffixOf(p);
            if (root.isHashSuffix(s)) {
                badHash.push(p);
                continue;
            }
            if (!root.isCaptureSuffix(s)) {
                badMixed.push(p);
                continue;
            }
            if (first === "")
                first = s;
            if (s !== first)
                badMixed.push(p);
            else
                ok.push(p);
        }
        // 空列表首批 = 首个抓包后缀为基准，其余不同后缀整批拒绝（mixed=true）；
        // 非空列表（cur 已定）= 逐个判定，不同后缀只记单文件拒绝（mixed=false）。
        const mixedNow = badMixed.length > 0 && (cur === "" ? ok.length > 0 : false);
        return {
            ok: (cur === "" && mixedNow) ? [] : ok,
            badHash: badHash,
            badMixed: badMixed,
            cur: cur,
            mixed: mixedNow
        };
    }
    function addPathsWithGate(paths) {
        if (!paths || paths.length === 0)
            return;
        let exp = paths;
        try {
            if (root.fileModel && typeof root.fileModel.expandDirectories === "function") {
                exp = root.fileModel.expandDirectories(paths);
            }
        } catch (e) {}
        if (!exp || exp.length === 0) {
            root.showError(qsTr("未找到有效的抓包文件 (.pcap/.cap/.pcapng)"));
            return;
        }
        const g = root.gatePaths(exp);
        if (g.badHash.length > 0) {
            root.showError(qsTr("哈希无帧结构，请用转换页"));
            if (g.ok.length === 0)
                return;
        }
        if (g.ok.length > 0 && root.fileModel && root.fileModel.addFiles) {
            try {
                root.fileModel.addFiles(g.ok);
                root.refreshFileCounts();
                if (root.packetModel && typeof root.packetModel.addFiles === "function") {
                    root.packetModel.addFiles(g.ok);
                }
                // 拖拽/添加文件后立即自动开始链式加载，无需用户手动逐个点击
                Qt.callLater(root.queueInspectAll);
            } catch (e) {}
        }
        if (g.badMixed.length > 0) {
            if (g.mixed || g.cur === "")
                root.showError(qsTr("一次只能加入同一种格式，请分批过滤"));
            else
                root.showError(qsTr("当前为 *.%1，如需过滤其他格式请先清空").arg(g.cur));
        }
    }
    function fileFilters() {
        if (root.inputSuffix !== "" && root.isCaptureSuffix(root.inputSuffix)) {
            const s = "*." + root.inputSuffix;
            return [qsTr("当前格式 (%1)").arg(s), s];
        }
        return [qsTr("抓包文件 (*.pcap *.pcapng *.cap)")];
    }

    function collectParams() {
        let bssids = [];
        try {
            const raw = bssidField.text || "";
            const parts = String(raw).split(/[,;\s]+/);
            for (const p of parts) {
                const t = p.trim();
                if (t !== "")
                    bssids.push(t);
            }
        } catch (e) {}
        let tb = 0, te = 0;
        let tw = timeCheck.checked;
        if (tw) {
            tb = root.parseTimeToUs(beginField.text);
            te = root.parseTimeToUs(endField.text);
        }
        return {
            tool: "filter",
            sourcePaths: root.fileModel ? root.fileModel.enabledFiles() : [],
            targetPaths: root.fileModel ? root.fileModel.enabledFiles() : [],
            outputDir: outDirField.text,
            bssids: bssids,
            essidKey: essidField.text || "",
            frameType: frameTypeField ? frameTypeField.text : "",
            channel: channelField ? channelField.text : "",
            useMinDbm: dbmCheck.checked,
            minDbm: dbmSpin.value,
            handshakeOnly: hsCheck.checked,
            timeWindow: tw,
            timeBeginUs: tb < 0 ? 0 : tb,
            timeEndUs: te < 0 ? 0 : te
        };
    }
    function validate() {
        const files = root.fileModel ? root.fileModel.enabledFiles() : [];
        if (files.length === 0)
            return qsTr("请先添加输入文件");
        if (outDirField.text.trim() === "")
            return qsTr("输出目录不能为空");
        if (timeCheck.checked) {
            const tb = root.parseTimeToUs(beginField.text);
            const te = root.parseTimeToUs(endField.text);
            if (tb < 0 || te < 0)
                return qsTr("时间窗口格式有误（示例 2026-10-01 10:00:00）");
            if (tb > te)
                return qsTr("时间窗口起止颠倒");
        }
        return "";
    }
    function startFilter() {
        const err = root.validate();
        if (err !== "") {
            root.showError(err);
            return;
        }
        if (!root.runner || !root.runner.startFilterFromMap) {
            root.showError(qsTr("执行器未就绪"));
            return;
        }
        root.results = [];
        root.resultsTotal = "";
        root.currentTask = "filter";
        root.running = true;
        root.statusText = qsTr("准备中");
        root.percent = 0;
        const rej = root.runner.startFilterFromMap(root.collectParams());
        if (rej !== undefined && rej !== null && String(rej).length > 0) {
            root.running = false;
            root.currentTask = "";
            root.showError(String(rej));
        }
    }
    function stopFilter() {
        if (root.runner && root.runner.cancel)
            root.runner.cancel();
    }
    function startPreview(idx) {
        if (idx !== undefined && idx !== null && typeof idx === "number" && idx >= 0) {
            root.activePreviewIndex = idx;
        }
        const p = root.currentPreviewPath();
        if (p === "")
            return;
        if (!root.runner || !root.runner.inspectPacketsFromMap)
            return;
        if (root.running)
            return;
        let fn = root.baseName(p);
        if (fn === "")
            fn = qsTr("抓包文件");
        if (root.packetModel && typeof root.packetModel.setFileName === "function")
            root.packetModel.setFileName(fn);
        else if (root.packetModel)
            root.packetModel.fileName = fn;
        root.currentTask = "inspect";
        root.previewRequests++;
        root.inspectAgg = qsTr("加载中…");
        root.running = true;
        root.statusText = qsTr("预览加载中");
        const rej = root.runner.inspectPacketsFromMap({
            path: p,
            previewLimit: previewSpin.value
        });
        if (rej !== undefined && rej !== null && String(rej).length > 0) {
            root.running = false;
            root.currentTask = "";
            root.inspectAgg = qsTr("选择文件后点“预览包表”");
            root.showError(String(rej));
        }
    }

    spacing: 8

    component SectionCard: Rectangle {
        radius: root.themeManager.radiusLarge
        color: root.themeManager.surfaceAlt
        border.width: 0
    }
    component OptGroup: Rectangle {
        radius: root.themeManager.radiusMedium
        color: Qt.rgba(root.themeManager.surfaceHover.r, root.themeManager.surfaceHover.g, root.themeManager.surfaceHover.b, 0.4)
        border.width: 0
        default property alias content: inner.data
        implicitHeight: inner.implicitHeight + 16
        ColumnLayout {
            id: inner
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 8
            spacing: 2
        }
    }

    // ── 表头列宽调节把手组件 (HeaderResizer) ──
    // 采用绝对静止参考系（tableHeaderRect）与起始物理坐标基准，消除正反馈跳跃与漂移
    component HeaderResizer: Item {
        id: resizer
        width: 8
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.rightMargin: -4
        z: 50

        property real minVal: 40
        property real maxVal: 600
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

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Label {
            objectName: "packetFilterTitleLabel"
            text: qsTr("包过滤")
            font.pixelSize: root.themeManager.fontSize(16)
            font.bold: true
            color: root.themeManager.textPrimary
        }
        Label {
            objectName: "packetFilterFormatLabel"
            text: root.inputSuffix === "" ? qsTr("只接受抓包三件套 pcap/pcapng/cap") : qsTr("当前格式：*.%1").arg(root.inputSuffix)
            font.pixelSize: root.themeManager.fontSize(12)
            color: root.themeManager.textSecondary
            elide: Text.ElideRight
            Layout.fillWidth: true
        }
    }

    Label {
        objectName: "packetFilterHelpLabel"
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        font.pixelSize: root.themeManager.fontSize(12)
        color: root.themeManager.textSecondary
        text: qsTr("全部条件可关，全关=原样拷贝；包序不变。信号只读 radiotap，无信号包遇阈值默认保留。")
    }

    // ── 主体：左栏（输入列表+包表+进度+输出） + 右栏（选项/结果/日志 Tab 到底，可拖动调节宽度）──
    SplitView {
        id: filterSplitView
        Layout.fillWidth: true
        Layout.fillHeight: true
        orientation: Qt.Horizontal
        spacing: 0

        handle: Item {
            implicitWidth: 8
        }

        // ── 左栏 ──
        ColumnLayout {
            SplitView.fillWidth: true
            SplitView.minimumWidth: 420
            Layout.fillHeight: true
            spacing: 8

            // ── 抓包文件与包明细统一层级表格卡片（合并原输入列表与包表）──
            SectionCard {
                id: unifiedPacketCard
                objectName: "packetFilterTableCard"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 280

                // 兼容性锚点：若测试按 packetFilterListCard 查询，保留此不可见的兼容项
                Item {
                    objectName: "packetFilterListCard"
                    visible: false
                }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 6
                    spacing: 6

                    // ── 顶部操作栏（参考跑包视图）──
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 28
                        spacing: 8

                        // 标题
                        Label {
                            text: qsTr("抓包与包表")
                            font.bold: true
                            font.pixelSize: root.themeManager.fontSize(13)
                            color: root.themeManager.textPrimary
                        }

                        // + 添加抓包 ▾ (支持添加文件与文件夹)
                        Button {
                            id: addPacketBtn
                            text: qsTr("+ 添加抓包 ▾")
                            implicitHeight: 26
                            enabled: !root.running
                            font.pixelSize: root.themeManager.fontSize(12)
                            font.bold: true
                            palette.button: root.themeManager.accent
                            palette.buttonText: "#FFFFFF"
                            onClicked: addPacketMenu.open()

                            Menu {
                                id: addPacketMenu
                                y: parent.height + 4

                                MenuItem {
                                    text: qsTr("📄 添加文件…")
                                    onTriggered: root.openFileDialog()
                                }
                                MenuItem {
                                    objectName: "packetFilterAddFolderItem"
                                    text: qsTr("📁 添加文件夹…")
                                    onTriggered: root.openFolderDialog()
                                }
                            }
                        }

                        // 兼容测试寻找 packetFilterAddFileButton / packetFilterAddDirButton
                        Button {
                            objectName: "packetFilterAddFileButton"
                            visible: false
                            onClicked: root.openFileDialog()
                        }
                        Button {
                            objectName: "packetFilterAddDirButton"
                            visible: false
                            onClicked: root.openFolderDialog()
                        }

                        // 弹簧：将视图勾选与操作按钮推至右侧对齐
                        Item {
                            Layout.fillWidth: true
                        }

                        // ☑ 平铺显示
                        ModernCheck {
                            id: hideParentCheck
                            objectName: "packetFilterHideParentCheck"
                            themeManager: root.themeManager
                            text: qsTr("平铺显示")
                            checked: root.hideParent
                            enabled: !root.running
                            onCheckedChanged: {
                                root.hideParent = checked;
                                if (root.packetModel)
                                    root.packetModel.hideParent = checked;
                                root.notifySettingsChanged();
                            }
                        }

                        // ☑ 隐藏空包
                        ModernCheck {
                            id: hideEmptyCheck
                            objectName: "packetFilterHideEmptyCheck"
                            themeManager: root.themeManager
                            text: qsTr("隐藏空包")
                            checked: root.hideEmpty
                            enabled: !root.running
                            onCheckedChanged: {
                                root.hideEmpty = checked;
                                if (root.packetModel)
                                    root.packetModel.hideEmpty = checked;
                                root.notifySettingsChanged();
                            }
                        }

                        // 勾选与操作按钮之间的分割线
                        Rectangle {
                            Layout.preferredWidth: 1
                            Layout.preferredHeight: 16
                            color: root.themeManager.border
                            opacity: 0.6
                        }

                        // 全部展开 / 全部折叠 合并按钮（靠右与清空放一起）
                        ModernButton {
                            id: toggleAllExpandBtn
                            themeManager: root.themeManager
                            variant: "outline"
                            property bool allExp: true
                            text: allExp ? qsTr("全部折叠") : qsTr("全部展开")
                            implicitHeight: 24
                            enabled: !root.running && !root.hideParent && root.totalFileCount > 0
                            ToolTip.text: allExp ? qsTr("折叠全部抓包文件") : qsTr("展开全部抓包文件")
                            ToolTip.visible: hovered
                            ToolTip.delay: 600
                            onClicked: {
                                if (allExp) {
                                    root.collapseAll();
                                    if (root.packetModel && root.packetModel.collapseAll)
                                        root.packetModel.collapseAll();
                                    allExp = false;
                                } else {
                                    root.expandAll();
                                    if (root.packetModel && root.packetModel.expandAll)
                                        root.packetModel.expandAll();
                                    allExp = true;
                                }
                            }
                        }

                        // 清空按钮
                        ModernButton {
                            objectName: "packetFilterClearButton"
                            themeManager: root.themeManager
                            variant: "clear"
                            text: qsTr("清空")
                            implicitWidth: 44
                            implicitHeight: 24
                            enabled: !root.running && (root.enabledFileCount > 0 || root.totalFileCount > 0)
                            ToolTip.text: qsTr("清空所有抓包文件与预览")
                            ToolTip.visible: hovered
                            ToolTip.delay: 600
                            onClicked: root.clearAll()
                        }

                        // 兼容性不可见锚点
                        Item {
                            objectName: "packetFilterPreviewFileLabel"
                            visible: false
                        }
                    }

                    // ── AP 过滤激活提示条（无过滤时完全隐藏，不占用任何界面高度）──
                    RowLayout {
                        Layout.fillWidth: true
                        visible: root.packetModel ? root.packetModel.hasBssidFilter : false
                        spacing: 8
                        Label {
                            objectName: "packetFilterApFilterLabel"
                            Layout.fillWidth: true
                            text: root.packetModel ? qsTr("只看 %1（%2 包），点击“全部”清除过滤").arg(root.packetModel.bssidFilter).arg(packetView.count) : ""
                            font.pixelSize: root.themeManager.fontSize(11)
                            color: root.themeManager.info
                            elide: Text.ElideRight
                        }
                        ModernButton {
                            objectName: "packetFilterApClearButton"
                            themeManager: root.themeManager
                            variant: "clear"
                            text: qsTr("全部")
                            implicitHeight: 20
                            ToolTip.text: qsTr("清除 AP 视图过滤")
                            ToolTip.visible: hovered
                            ToolTip.delay: 600
                            onClicked: root.clearApFilter()
                        }
                    }

                    // 兼容测试锚点
                    Label {
                        id: aggLabel
                        objectName: "packetFilterAggLabel"
                        visible: false
                        text: root.inspectAgg
                    }

                    // ── 主体表格区域（真实层级树 / 平铺）──
                    Item {
                        id: tableHostItem
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        // 全局 DropArea（支持文件与文件夹拖入）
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
                                    paths.push(String(url));
                                root.addPathsWithGate(paths);
                            }
                        }

                        ColumnLayout {
                            anchors.fill: parent
                            spacing: 2

                            // ── 数据包表头 (置于数据包正上方，横向跟随 packetView.contentX 像素级同步滚动) ──
                            Rectangle {
                                id: tableHeaderRect
                                Layout.fillWidth: true
                                implicitHeight: 32
                                radius: root.themeManager.radiusSmall
                                color: root.themeManager.isDark ? "#201E26" : "#EDE7F1"
                                border.width: 1
                                border.color: Qt.rgba(root.themeManager.border.r, root.themeManager.border.g, root.themeManager.border.b, 0.45)
                                clip: true

                                Item {
                                    id: tableHeaderContent
                                    x: -packetView.contentX
                                    width: Math.max(tableHeaderRect.width, root.totalTableWidth)
                                    height: parent.height

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 8
                                        anchors.rightMargin: 8
                                        spacing: 0

                                        // Col 1: 全选 CheckBox + 序号 (#)
                                        Item {
                                            Layout.preferredWidth: root.colWidthIndex
                                            Layout.minimumWidth: root.colWidthIndex
                                            Layout.maximumWidth: root.colWidthIndex
                                            Layout.fillHeight: true
                                            clip: true

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: 4
                                                anchors.rightMargin: 6
                                                spacing: 6

                                                ModernCheck {
                                                    id: headerSelectAllCheck
                                                    objectName: "packetFilterHeaderSelectAllCheck"
                                                    Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                                                    themeManager: root.themeManager
                                                    checked: root.totalFileCount > 0 && (root.packetModel ? root.packetModel.allEnabled : (root.fileModel ? root.fileModel.allEnabled : false))
                                                    enabled: !root.running && root.totalFileCount > 0
                                                    onToggled: {
                                                        if (root.packetModel && typeof root.packetModel.selectAll === "function")
                                                            root.packetModel.selectAll(checked);
                                                        if (root.fileModel && typeof root.fileModel.selectAll === "function")
                                                            root.fileModel.selectAll(checked);
                                                    }
                                                    ToolTip.visible: hovered
                                                    ToolTip.text: qsTr("全选 / 全不选抓包文件")
                                                }

                                                Label {
                                                    Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                                                    text: qsTr("#")
                                                    font.bold: false
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.weight: Font.Medium
                                                    color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                                                }
                                            }

                                            HeaderResizer {
                                                minVal: 45
                                                maxVal: 150
                                                defaultVal: 64
                                                currentVal: root.colWidthIndex
                                                onValueChanged: val => root.colWidthIndex = val
                                                onResetDefault: root.colWidthIndex = 64
                                            }
                                        }

                                        // Col 2: 名称
                                        Item {
                                            Layout.preferredWidth: root.colWidthName
                                            Layout.minimumWidth: root.colWidthName
                                            Layout.maximumWidth: root.colWidthName
                                            Layout.fillHeight: true
                                            clip: true

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: 8
                                                anchors.rightMargin: 6

                                                Label {
                                                    Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                                                    text: qsTr("名称")
                                                    font.bold: false
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.weight: Font.Medium
                                                    color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                                                }
                                            }

                                            HeaderResizer {
                                                minVal: 80
                                                maxVal: 600
                                                defaultVal: 180
                                                currentVal: root.colWidthName
                                                onValueChanged: val => root.colWidthName = val
                                                onResetDefault: root.colWidthName = 180
                                            }
                                        }

                                        // Col 3: BSSID / 目标
                                        Item {
                                            Layout.preferredWidth: root.colWidthBssid
                                            Layout.minimumWidth: root.colWidthBssid
                                            Layout.maximumWidth: root.colWidthBssid
                                            Layout.fillHeight: true
                                            clip: true

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: 8
                                                anchors.rightMargin: 6
                                                spacing: 4

                                                Label {
                                                    Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                                                    text: qsTr("BSSID / 目标")
                                                    font.bold: false
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.weight: Font.Medium
                                                    color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                                                }
                                            }

                                            HeaderResizer {
                                                minVal: 80
                                                maxVal: 300
                                                defaultVal: 130
                                                currentVal: root.colWidthBssid
                                                onValueChanged: val => root.colWidthBssid = val
                                                onResetDefault: root.colWidthBssid = 130
                                            }
                                        }

                                        // Col 4: STA / 客户端
                                        Item {
                                            Layout.preferredWidth: root.colWidthSta
                                            Layout.minimumWidth: root.colWidthSta
                                            Layout.maximumWidth: root.colWidthSta
                                            Layout.fillHeight: true
                                            clip: true

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: 8
                                                anchors.rightMargin: 6
                                                spacing: 4

                                                Label {
                                                    Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                                                    text: qsTr("STA / 客户端")
                                                    font.bold: false
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.weight: Font.Medium
                                                    color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                                                }
                                            }

                                            HeaderResizer {
                                                minVal: 80
                                                maxVal: 300
                                                defaultVal: 130
                                                currentVal: root.colWidthSta
                                                onValueChanged: val => root.colWidthSta = val
                                                onResetDefault: root.colWidthSta = 130
                                            }
                                        }

                                        // Col 5: 帧类型
                                        Item {
                                            Layout.preferredWidth: root.colWidthType
                                            Layout.minimumWidth: root.colWidthType
                                            Layout.maximumWidth: root.colWidthType
                                            Layout.fillHeight: true
                                            clip: true

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: 8
                                                anchors.rightMargin: 6
                                                spacing: 4

                                                Label {
                                                    Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                                                    text: qsTr("帧类型")
                                                    font.bold: false
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.weight: Font.Medium
                                                    color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                                                }
                                            }

                                            HeaderResizer {
                                                minVal: 50
                                                maxVal: 180
                                                defaultVal: 85
                                                currentVal: root.colWidthType
                                                onValueChanged: val => root.colWidthType = val
                                                onResetDefault: root.colWidthType = 85
                                            }
                                        }

                                        // Col 6: 信号dBm
                                        Item {
                                            Layout.preferredWidth: root.colWidthRssi
                                            Layout.minimumWidth: root.colWidthRssi
                                            Layout.maximumWidth: root.colWidthRssi
                                            Layout.fillHeight: true
                                            clip: true

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: 6
                                                anchors.rightMargin: 8
                                                spacing: 4

                                                Label {
                                                    Layout.fillWidth: true
                                                    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                                                    horizontalAlignment: Text.AlignRight
                                                    text: qsTr("信号dBm")
                                                    font.bold: false
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.weight: Font.Medium
                                                    color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                                                }
                                            }

                                            HeaderResizer {
                                                minVal: 50
                                                maxVal: 150
                                                defaultVal: 68
                                                currentVal: root.colWidthRssi
                                                onValueChanged: val => root.colWidthRssi = val
                                                onResetDefault: root.colWidthRssi = 68
                                            }
                                        }

                                        // Col 7: 频率/信道
                                        Item {
                                            Layout.preferredWidth: root.colWidthFreq
                                            Layout.minimumWidth: root.colWidthFreq
                                            Layout.maximumWidth: root.colWidthFreq
                                            Layout.fillHeight: true
                                            clip: true

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: 8
                                                anchors.rightMargin: 6
                                                spacing: 4

                                                Label {
                                                    Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                                                    text: qsTr("频率/信道")
                                                    font.bold: false
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.weight: Font.Medium
                                                    color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                                                }
                                            }

                                            HeaderResizer {
                                                minVal: 60
                                                maxVal: 200
                                                defaultVal: 95
                                                currentVal: root.colWidthFreq
                                                onValueChanged: val => root.colWidthFreq = val
                                                onResetDefault: root.colWidthFreq = 95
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

                            // ── 数据包明细列表与双向滚动条容器 ──
                            Item {
                                id: packetListContainer
                                Layout.fillWidth: true
                                Layout.fillHeight: true

                                ListView {
                                    id: packetView
                                    objectName: "packetFilterPacketView"
                                    anchors.fill: parent
                                    anchors.rightMargin: 12
                                    anchors.bottomMargin: 12
                                    clip: true
                                    spacing: 2
                                    model: root.packetModel
                                    flickableDirection: root.totalTableWidth > width ? Flickable.AutoFlickIfNeeded : Flickable.VerticalFlick
                                    contentWidth: Math.max(width, root.totalTableWidth)

                                    footer: Item {
                                        width: packetView.contentWidth
                                        height: packetHScroll.visible ? packetHScroll.height + 2 : 2
                                    }

                                    ScrollBar.vertical: ScrollBar {
                                        id: packetVScroll
                                        parent: packetView.parent
                                        anchors.top: packetView.top
                                        anchors.bottom: packetHScroll.visible ? packetHScroll.top : packetView.bottom
                                        anchors.left: packetView.right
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
                                        id: packetHScroll
                                        parent: packetView.parent
                                        anchors.bottom: packetView.bottom
                                        anchors.left: packetView.left
                                        anchors.right: packetView.right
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
                                        policy: root.totalTableWidth > packetView.width ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded
                                    }

                                    delegate: Rectangle {
                                        id: rowItem
                                        required property var model
                                        required property int index
                                        x: isFile ? packetView.contentX : 0
                                        width: isFile ? packetView.width : Math.max(packetView.width, root.totalTableWidth)
                                        height: isFile ? 34 : 26
                                        radius: root.themeManager.radiusSmall
                                        clip: true

                                        readonly property bool isFile: model && model.nodeType === 0

                                        color: {
                                            if (rowHover.hovered)
                                                return root.themeManager.surfaceHover;
                                            if (isFile)
                                                return root.themeManager.isDark ? "#333139" : "#FEF7FF";
                                            return index % 2 === 0 ? root.themeManager.rowEven : root.themeManager.rowOdd;
                                        }
                                        border.width: isFile ? 1 : 0
                                        border.color: isFile ? Qt.rgba(root.themeManager.border.r, root.themeManager.border.g, root.themeManager.border.b, 0.35) : "transparent"

                                        HoverHandler {
                                            id: rowHover
                                        }

                                        // 父项整行点击折叠/展开
                                        MouseArea {
                                            anchors.fill: parent
                                            visible: isFile
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                if (root.packetModel && root.packetModel.toggleExpanded)
                                                    root.packetModel.toggleExpanded(model.fileIndex);
                                            }
                                        }

                                        // 父节点左侧高亮主色指示条（Accent Strip），瞬间锚定文件组
                                        Rectangle {
                                            visible: isFile
                                            anchors.left: parent.left
                                            anchors.top: parent.top
                                            anchors.bottom: parent.bottom
                                            anchors.topMargin: 3
                                            anchors.bottomMargin: 3
                                            anchors.leftMargin: 2
                                            width: 3.5
                                            radius: 1.75
                                            color: root.themeManager.accent
                                        }

                                        // ── 父节点渲染（抓包文件容器行，不分列，固定布局不受列宽与横向滚动影响） ──
                                        RowLayout {
                                            visible: isFile
                                            anchors.fill: parent
                                                anchors.leftMargin: 8
                                                anchors.rightMargin: 8
                                                spacing: 6

                                                // ── 左侧内容（名字左边的东西都靠左） ──
                                                // 折叠/展开指示三角
                                                Rectangle {
                                                    width: 18
                                                    height: 18
                                                    radius: root.themeManager.radiusSmall
                                                    color: "transparent"

                                                    Text {
                                                        anchors.centerIn: parent
                                                        text: model.expanded ? "▼" : "▶"
                                                        font.pixelSize: root.themeManager.fontSize(10)
                                                        color: rowHover.hovered ? root.themeManager.textPrimary : root.themeManager.textSecondary
                                                    }

                                                    MouseArea {
                                                        anchors.fill: parent
                                                        cursorShape: Qt.PointingHandCursor
                                                        onClicked: {
                                                            if (root.packetModel && root.packetModel.toggleExpanded)
                                                                root.packetModel.toggleExpanded(model.fileIndex);
                                                        }
                                                    }
                                                }

                                                // 勾选框
                                                ModernCheck {
                                                    objectName: "packetFilterRowCheck"
                                                    themeManager: root.themeManager
                                                    checked: model.enabled
                                                    enabled: !root.running
                                                    onCheckedChanged: {
                                                        if (root.packetModel && root.packetModel.setFileEnabled)
                                                            root.packetModel.setFileEnabled(model.fileIndex, checked);
                                                        if (root.fileModel && root.fileModel.setEnabled)
                                                            root.fileModel.setEnabled(model.fileIndex, checked);
                                                    }
                                                }

                                                // 抓包文件徽章
                                                Row {
                                                    spacing: 4
                                                    Layout.alignment: Qt.AlignVCenter

                                                    Text {
                                                        anchors.verticalCenter: parent.verticalCenter
                                                        text: "📁"
                                                        font.pixelSize: root.themeManager.fontSize(13)
                                                    }

                                                    Rectangle {
                                                        anchors.verticalCenter: parent.verticalCenter
                                                        implicitWidth: secBadge.implicitWidth + 8
                                                        implicitHeight: 18
                                                        radius: root.themeManager.radiusSmall
                                                        color: Qt.rgba(root.themeManager.accent.r, root.themeManager.accent.g, root.themeManager.accent.b, 0.12)

                                                        Text {
                                                            id: secBadge
                                                            anchors.centerIn: parent
                                                            text: qsTr("抓包")
                                                            font.pixelSize: root.themeManager.fontSize(10)
                                                            font.bold: true
                                                            color: root.themeManager.accent
                                                        }
                                                    }
                                                }

                                                // 文件名（核心标识，加粗突显，撑满中间全部剩余空间）
                                                Label {
                                                    objectName: "packetFilterFileNameLabel"
                                                    text: model.fileName || ""
                                                    font.bold: true
                                                    font.pixelSize: root.themeManager.fontSize(12)
                                                    color: root.themeManager.textPrimary
                                                    elide: Text.ElideMiddle
                                                    Layout.fillWidth: true
                                                    ToolTip.text: model.filePath || model.fileName || ""
                                                    ToolTip.visible: fileHov.hovered
                                                    ToolTip.delay: 500
                                                    HoverHandler {
                                                        id: fileHov
                                                    }
                                                }

                                                // ── 右侧内容（右边的其他东西都靠右，固定布局不受列宽影响） ──
                                                // 状态 / 规模信息（底层 PacketListModel 已在 status 中提供如“X 帧”等规模信息）
                                                Label {
                                                    text: model.status || qsTr("就绪")
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    color: root.themeManager.textSecondary
                                                    elide: Text.ElideRight
                                                    horizontalAlignment: Text.AlignRight
                                                }

                                                // 自动加载状态提示（拖入即自动加载，无需手动点击）
                                                Label {
                                                    visible: model.isPlaceholder
                                                    text: root._currentInspectIndex === model.fileIndex ? qsTr("加载中…") : qsTr("等待加载…")
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    color: root.themeManager.accent
                                                    horizontalAlignment: Text.AlignRight
                                                }

                                                // 删除按钮
                                                Item {
                                                    Layout.preferredWidth: 20
                                                    Layout.preferredHeight: 20
                                                    Button {
                                                        anchors.fill: parent
                                                        objectName: "packetFilterRowDeleteButton"
                                                        visible: rowHover.hovered
                                                        enabled: !root.running
                                                        flat: true
                                                        padding: 0
                                                        text: "✕"
                                                        font.pixelSize: root.themeManager.fontSize(11)
                                                        palette.buttonText: root.themeManager.error
                                                        onClicked: {
                                                            let idx = model.fileIndex;
                                                            if (root.packetModel && root.packetModel.removeFile)
                                                                root.packetModel.removeFile(idx);
                                                            if (root.fileModel && root.fileModel.removeAt)
                                                                root.fileModel.removeAt(idx);
                                                            root.refreshFileCounts();
                                                        }
                                                    }
                                                }
                                            }

                                        // ── 子节点渲染（数据包 7 列真实数据，完全对齐表头） ──
                                        RowLayout {
                                            visible: !isFile
                                            anchors.fill: parent
                                            anchors.leftMargin: 8
                                            anchors.rightMargin: 8
                                            spacing: 0

                                            // Col 1: 树状引导线 + 序号 (#)
                                            Item {
                                                Layout.preferredWidth: root.colWidthIndex
                                                Layout.minimumWidth: root.colWidthIndex
                                                Layout.maximumWidth: root.colWidthIndex
                                                Layout.fillHeight: true
                                                clip: true

                                                RowLayout {
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 2
                                                    anchors.rightMargin: 4
                                                    spacing: 2

                                                    // 树状分支导向线（平铺模式收起，树状展开时展示 └─）
                                                    Item {
                                                        visible: !root.hideParent
                                                        Layout.preferredWidth: visible ? 20 : 0
                                                        Layout.fillHeight: true

                                                        // 垂直导向线
                                                        Rectangle {
                                                            x: 8
                                                            y: 0
                                                            width: 1
                                                            height: parent.height / 2
                                                            color: root.themeManager.border
                                                            opacity: 0.6
                                                        }

                                                        // 水平转角线
                                                        Rectangle {
                                                            x: 8
                                                            y: Math.floor(parent.height / 2)
                                                            width: 10
                                                            height: 1
                                                            color: root.themeManager.border
                                                            opacity: 0.6
                                                        }
                                                    }

                                                    Label {
                                                        objectName: "packetIndexCell"
                                                        text: model.pktIndex
                                                        font.pixelSize: root.themeManager.fontSize(11)
                                                        font.family: root.themeManager.monoFont
                                                        color: root.themeManager.textSecondary
                                                        Layout.fillWidth: true
                                                        elide: Text.ElideRight
                                                        verticalAlignment: Text.AlignVCenter
                                                    }
                                                }
                                            }

                                            // Col 2: 名字（若无 SSID 则留空，不显示文件名）
                                            Item {
                                                Layout.preferredWidth: root.colWidthName
                                                Layout.minimumWidth: root.colWidthName
                                                Layout.maximumWidth: root.colWidthName
                                                Layout.fillHeight: true
                                                clip: true

                                                Label {
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 8
                                                    anchors.rightMargin: 6
                                                    verticalAlignment: Text.AlignVCenter
                                                    text: model.name || model.essid || ""
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.bold: !!(model.name || model.essid)
                                                    color: (model.name || model.essid) ? root.themeManager.textPrimary : root.themeManager.textSecondary
                                                    elide: Text.ElideRight
                                                    ToolTip.text: text
                                                    ToolTip.visible: nameHov.hovered && text !== ""
                                                    ToolTip.delay: 500
                                                    HoverHandler {
                                                        id: nameHov
                                                    }
                                                }
                                            }

                                            // Col 3: BSSID / 目标
                                            Item {
                                                Layout.preferredWidth: root.colWidthBssid
                                                Layout.minimumWidth: root.colWidthBssid
                                                Layout.maximumWidth: root.colWidthBssid
                                                Layout.fillHeight: true
                                                clip: true

                                                Label {
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 8
                                                    anchors.rightMargin: 6
                                                    verticalAlignment: Text.AlignVCenter
                                                    text: model.bssid || "—"
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.family: root.themeManager.monoFont
                                                    color: root.themeManager.textPrimary
                                                    elide: Text.ElideRight

                                                    MouseArea {
                                                        anchors.fill: parent
                                                        cursorShape: Qt.PointingHandCursor
                                                        ToolTip.text: qsTr("点击填入过滤条件 BSSID")
                                                        ToolTip.visible: bssidCellHover.hovered
                                                        ToolTip.delay: 500
                                                        HoverHandler {
                                                            id: bssidCellHover
                                                        }
                                                        onClicked: {
                                                            if (model.bssid)
                                                                bssidField.text = model.bssid;
                                                        }
                                                    }
                                                }
                                            }

                                            // Col 4: STA / 客户端
                                            Item {
                                                Layout.preferredWidth: root.colWidthSta
                                                Layout.minimumWidth: root.colWidthSta
                                                Layout.maximumWidth: root.colWidthSta
                                                Layout.fillHeight: true
                                                clip: true

                                                Label {
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 8
                                                    anchors.rightMargin: 6
                                                    verticalAlignment: Text.AlignVCenter
                                                    text: model.sta || "—"
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.family: root.themeManager.monoFont
                                                    color: root.themeManager.textPrimary
                                                    elide: Text.ElideRight
                                                }
                                            }

                                            // Col 5: 帧类型
                                            Item {
                                                Layout.preferredWidth: root.colWidthType
                                                Layout.minimumWidth: root.colWidthType
                                                Layout.maximumWidth: root.colWidthType
                                                Layout.fillHeight: true
                                                clip: true

                                                Label {
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 8
                                                    anchors.rightMargin: 6
                                                    verticalAlignment: Text.AlignVCenter
                                                    text: model.frameType || "Unknown"
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    color: root.themeManager.textPrimary
                                                    elide: Text.ElideRight
                                                }
                                            }

                                            // Col 6: 信号dBm
                                            Item {
                                                Layout.preferredWidth: root.colWidthRssi
                                                Layout.minimumWidth: root.colWidthRssi
                                                Layout.maximumWidth: root.colWidthRssi
                                                Layout.fillHeight: true
                                                clip: true

                                                Label {
                                                    objectName: "packetRssiCell"
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 6
                                                    anchors.rightMargin: 8
                                                    verticalAlignment: Text.AlignVCenter
                                                    horizontalAlignment: Text.AlignRight
                                                    text: model.hasSignal ? model.rssi : "—"
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    font.family: root.themeManager.monoFont
                                                    color: !model.hasSignal ? root.themeManager.textDisabled : model.rssi >= -50 ? root.themeManager.success : model.rssi >= -70 ? root.themeManager.textPrimary : root.themeManager.warning
                                                }
                                            }

                                            // Col 7: 频率/信道
                                            Item {
                                                Layout.preferredWidth: root.colWidthFreq
                                                Layout.minimumWidth: root.colWidthFreq
                                                Layout.maximumWidth: root.colWidthFreq
                                                Layout.fillHeight: true
                                                clip: true

                                                Label {
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 8
                                                    anchors.rightMargin: 6
                                                    verticalAlignment: Text.AlignVCenter
                                                    text: (model.freqMhz > 0 && model.channel > 0) ? (model.freqMhz + " / " + model.channel) : (model.freqMhz > 0 ? String(model.freqMhz) : (model.channel > 0 ? String(model.channel) : "—"))
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    color: root.themeManager.textSecondary
                                                    elide: Text.ElideRight
                                                }
                                            }

                                            // 末尾弹性空白，填充剩余宽度以对齐表头
                                            Item {
                                                Layout.fillWidth: true
                                                Layout.fillHeight: true
                                            }
                                        }
                                    }
                                }

                                // 空状态提示
                                Item {
                                    anchors.centerIn: parent
                                    visible: root.totalFileCount === 0 || packetView.count === 0

                                    ColumnLayout {
                                        anchors.centerIn: parent
                                        spacing: 8

                                        RowLayout {
                                            Layout.alignment: Qt.AlignHCenter
                                            spacing: 6
                                            visible: root.totalFileCount > 0

                                            Text {
                                                text: "📁"
                                                font.pixelSize: root.themeManager.fontSize(15)
                                            }

                                            Label {
                                                objectName: "packetFilterFileNameLabel"
                                                text: root.getFileNameAt(root.activePreviewIndex) || qsTr("抓包文件")
                                                font.bold: true
                                                font.pixelSize: root.themeManager.fontSize(12)
                                                color: root.themeManager.textPrimary
                                            }
                                        }

                                        Label {
                                            Layout.alignment: Qt.AlignHCenter
                                            text: {
                                                if (root.totalFileCount === 0)
                                                    return qsTr("尚未添加抓包文件（可直接拖拽文件或文件夹）");
                                                if (packetView.count === 0)
                                                    return qsTr("正在自动加载包表明细…");
                                                return "";
                                            }
                                            color: root.themeManager.textDisabled
                                            font.pixelSize: root.themeManager.fontSize(11)
                                        }

                                        Button {
                                            Layout.alignment: Qt.AlignHCenter
                                            visible: root.totalFileCount > 0 && packetView.count === 0
                                            text: qsTr("重新加载包表")
                                            palette.button: root.themeManager.accent
                                            palette.buttonText: "#FFFFFF"
                                            font.pixelSize: root.themeManager.fontSize(11)
                                            font.bold: true
                                            implicitHeight: 26
                                            enabled: !root.running
                                            onClicked: root.queueInspectAll()
                                        }
                                    }
                                }
                            }

                            // 截断提示条
                            Label {
                                objectName: "packetFilterTruncLabel"
                                Layout.fillWidth: true
                                visible: /仅预览前\s*\d+\s*包/.test(root.inspectAgg)
                                text: {
                                    const m = /仅预览前\s*(\d+)\s*包/.exec(root.inspectAgg);
                                    const n = m ? m[1] : "";
                                    return qsTr("仅预览前 %1 包，完整结果以运行输出为准").arg(n);
                                }
                                font.pixelSize: root.themeManager.fontSize(11)
                                color: root.themeManager.warning
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
            }

            // ── 预估 + 进度 ──
            Rectangle {
                Layout.fillWidth: true
                radius: root.themeManager.radiusMedium
                color: root.themeManager.surfaceAlt
                border.width: 0
                implicitHeight: filtProgressInner.implicitHeight + 16
                ColumnLayout {
                    id: filtProgressInner
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 8
                    spacing: 4
                    Label {
                        objectName: "packetFilterEstimateLabel"
                        Layout.fillWidth: true
                        text: root.estimateText
                        font.pixelSize: root.themeManager.fontSize(11)
                        color: root.themeManager.textDisabled
                        elide: Text.ElideRight
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        ModernProgress {
                            Layout.fillWidth: true
                            themeManager: root.themeManager
                            from: 0
                            to: 100
                            value: root.percent
                        }
                        Label {
                            objectName: "packetFilterStatusLabel"
                            text: root.statusText + " " + root.percent + "%"
                            font.pixelSize: root.themeManager.fontSize(11)
                            color: root.themeManager.textSecondary
                            Layout.preferredWidth: 170
                            elide: Text.ElideRight
                        }
                    }
                }
            }

            // ── 底栏：输出设置 ──
            Rectangle {
                Layout.fillWidth: true
                radius: root.themeManager.radiusMedium
                color: root.themeManager.surfaceAlt
                border.width: 0
                implicitHeight: outRow.implicitHeight + 16
                RowLayout {
                    id: outRow
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.margins: 8
                    spacing: 6
                    Label {
                        text: qsTr("输出目录")
                        color: root.themeManager.textSecondary
                        font.pixelSize: root.themeManager.fontSize(13)
                    }
                    ModernField {
                        id: outDirField
                        objectName: "packetFilterOutDirField"
                        themeManager: root.themeManager
                        Layout.fillWidth: true
                        enabled: !root.running
                        placeholderText: qsTr("选择过滤结果的输出目录")
                        onTextChanged: root.notifySettingsChanged()

                        DropArea {
                            id: outDropArea
                            objectName: "packetFilterOutDirDropArea"
                            anchors.fill: parent
                            enabled: outDirField.enabled
                            onEntered: drag => { if (drag.hasUrls) drag.accept(Qt.CopyAction) }
                            onDropped: drop => {
                                if (drop.urls && drop.urls.length > 0) {
                                    const u = String(drop.urls[0])
                                    outDirField.text = AppConfig.dirFromUrl(u)
                                }
                            }
                            Rectangle {
                                anchors.fill: parent
                                radius: root.themeManager.radiusSmall
                                color: "transparent"
                                border.width: outDropArea.containsDrag ? 2 : 0
                                border.color: root.themeManager.accent
                                visible: outDropArea.containsDrag
                            }
                        }
                    }
                    ModernButton {
                        objectName: "packetFilterBrowseButton"
                        themeManager: root.themeManager
                        variant: "secondary"
                        text: qsTr("浏览")
                        enabled: !root.running
                        onClicked: root.openOutFolderDialog()
                    }
                    ModernButton {
                        objectName: "packetFilterOpenOutButton"
                        themeManager: root.themeManager
                        variant: "secondary"
                        text: qsTr("打开")
                        enabled: !root.running && outDirField.text.length > 0
                        onClicked: AppConfig.openFileLocation(outDirField.text)
                    }
                    ModernButton {
                        objectName: "packetFilterStartButton"
                        themeManager: root.themeManager
                        variant: "primary"
                        text: qsTr("开始过滤")
                        enabled: !root.running && root.enabledFileCount > 0
                        onClicked: root.startFilter()
                    }
                    ModernButton {
                        objectName: "packetFilterStopButton"
                        themeManager: root.themeManager
                        variant: "danger"
                        text: qsTr("停止")
                        enabled: root.running
                        onClicked: root.stopFilter()
                    }
                }
            }
        }

        // ── 右栏：选项 / 结果 / 日志 Tab 到底 ──
        SectionCard {
            SplitView.preferredWidth: 330
            SplitView.minimumWidth: 280
            SplitView.maximumWidth: 650
            Layout.fillHeight: true
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8

                TabBar {
                    id: rightTabBar
                    objectName: "packetFilterBottomTabs"
                    Layout.fillWidth: true
                    implicitHeight: 32
                    spacing: 4
                    leftPadding: 3
                    rightPadding: 3
                    topPadding: 1
                    bottomPadding: 1
                    onCurrentIndexChanged: root.notifySettingsChanged()

                    background: Rectangle {
                        radius: root.themeManager.radiusLarge
                        color: root.themeManager.surfaceAlt
                    }

                    TabBtn {
                        objectName: "packetFilterOptTab"
                        text: qsTr("选项")
                    }
                    TabBtn {
                        objectName: "packetFilterResultTab"
                        text: qsTr("结果")
                    }
                    TabBtn {
                        objectName: "packetFilterLogTab"
                        text: qsTr("日志")
                    }
                }

                StackLayout {
                    id: rightStack
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    currentIndex: rightTabBar.currentIndex

                    // ── 页 0：选项 ──
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Flickable {
                            id: optScroll
                            anchors.fill: parent
                            anchors.rightMargin: 12
                            contentHeight: condCol.implicitHeight
                            contentWidth: width
                            clip: true
                            ScrollBar.vertical: ScrollBar {
                                parent: optScroll.parent
                                anchors.top: optScroll.top
                                anchors.bottom: optScroll.bottom
                                anchors.left: optScroll.right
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
                                id: condCol
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                spacing: 8
                                OptGroup {
                                    objectName: "packetFilterCondsGroup"
                                    Layout.fillWidth: true
                                    OptionRow {
                                        help: qsTr("BSSID 白名单（多 MAC 逗号/空格分隔，大小写/冒号不敏感；空=不过滤）。")
                                        Layout.fillWidth: true
                                        ModernField {
                                            id: bssidField
                                            objectName: "packetFilterBssidField"
                                            themeManager: root.themeManager
                                            Layout.fillWidth: true
                                            enabled: !root.running
                                            placeholderText: qsTr("BSSID 白名单（逗号/空格分隔，空=不过滤）")
                                            onTextChanged: {
                                                if (root.packetModel)
                                                    root.packetModel.bssidFilter = text.trim();
                                                root.requestEstimateSoon();
                                                root.notifySettingsChanged();
                                            }
                                        }
                                    }
                                    OptionRow {
                                        help: qsTr("WiFi 名称 / SSID 过滤（支持模糊子串匹配，大小写不敏感；空=不过滤）。")
                                        Layout.fillWidth: true
                                        ModernField {
                                            id: essidField
                                            objectName: "packetFilterEssidField"
                                            themeManager: root.themeManager
                                            Layout.fillWidth: true
                                            enabled: !root.running
                                            placeholderText: qsTr("WiFi 名称 / SSID 过滤（空=不过滤）")
                                            onTextChanged: {
                                                if (root.packetModel)
                                                    root.packetModel.nameFilter = text.trim();
                                                root.requestEstimateSoon();
                                                root.notifySettingsChanged();
                                            }
                                        }
                                    }
                                    OptionRow {
                                        help: qsTr("帧类型白名单（逗号分隔，如 Beacon, EAPOL, Probe, Data；空=不过滤）。")
                                        Layout.fillWidth: true
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 4

                                            ModernField {
                                                id: frameTypeField
                                                objectName: "packetFilterFrameTypeField"
                                                themeManager: root.themeManager
                                                Layout.fillWidth: true
                                                enabled: !root.running
                                                placeholderText: qsTr("帧类型过滤（如 Beacon, EAPOL，空=不过滤）")
                                                onTextChanged: {
                                                    if (root.packetModel)
                                                        root.packetModel.frameTypeFilter = text.trim();
                                                    root.requestEstimateSoon();
                                                    root.notifySettingsChanged();
                                                }
                                            }

                                            Flow {
                                                spacing: 4
                                                Layout.fillWidth: true

                                                Label {
                                                    text: qsTr("快捷:")
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    color: root.themeManager.textSecondary
                                                    height: 20
                                                    verticalAlignment: Text.AlignVCenter
                                                }

                                                Repeater {
                                                    model: ["Beacon", "EAPOL", "Probe", "Data"]
                                                    delegate: Button {
                                                        required property string modelData
                                                        text: modelData
                                                        flat: true
                                                        font.pixelSize: root.themeManager.fontSize(10)
                                                        implicitHeight: 20
                                                        implicitWidth: contentItem.implicitWidth + 12
                                                        leftPadding: 4
                                                        rightPadding: 4
                                                        topPadding: 1
                                                        bottomPadding: 1
                                                        padding: 0
                                                        enabled: !root.running
                                                        palette.buttonText: root.themeManager.accent
                                                        background: Rectangle {
                                                            implicitWidth: 0
                                                            implicitHeight: 0
                                                            radius: root.themeManager.radiusSmall
                                                            color: parent.down ? root.themeManager.surfaceHover : (parent.hovered ? Qt.rgba(root.themeManager.accent.r, root.themeManager.accent.g, root.themeManager.accent.b, 0.08) : "transparent")
                                                        }
                                                        onClicked: {
                                                            let cur = frameTypeField.text.trim();
                                                            if (cur.length === 0) {
                                                                frameTypeField.text = modelData;
                                                            } else {
                                                                let list = cur.split(",").map(function (s) {
                                                                    return s.trim();
                                                                });
                                                                if (list.indexOf(modelData) < 0) {
                                                                    frameTypeField.text = cur + ", " + modelData;
                                                                }
                                                            }
                                                        }
                                                    }
                                                }

                                                Button {
                                                    text: qsTr("清除")
                                                    visible: frameTypeField.text.length > 0
                                                    flat: true
                                                    font.pixelSize: root.themeManager.fontSize(10)
                                                    implicitHeight: 20
                                                    implicitWidth: contentItem.implicitWidth + 10
                                                    leftPadding: 4
                                                    rightPadding: 4
                                                    topPadding: 1
                                                    bottomPadding: 1
                                                    padding: 0
                                                    palette.buttonText: root.themeManager.textSecondary
                                                    background: Rectangle {
                                                        implicitWidth: 0
                                                        implicitHeight: 0
                                                        radius: root.themeManager.radiusSmall
                                                        color: parent.down ? root.themeManager.surfaceHover : (parent.hovered ? Qt.rgba(root.themeManager.textSecondary.r, root.themeManager.textSecondary.g, root.themeManager.textSecondary.b, 0.08) : "transparent")
                                                    }
                                                    onClicked: frameTypeField.text = ""
                                                }
                                            }
                                        }
                                    }
                                    OptionRow {
                                        help: qsTr("信道过滤（逗号/空格分隔，如 1, 6, 11，支持 2.4G 及 5G 信道；空=不过滤）。")
                                        Layout.fillWidth: true
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 4

                                            ModernField {
                                                id: channelField
                                                objectName: "packetFilterChannelField"
                                                themeManager: root.themeManager
                                                Layout.fillWidth: true
                                                enabled: !root.running
                                                placeholderText: qsTr("信道过滤（如 1, 6, 11，空=不过滤）")
                                                onTextChanged: {
                                                    if (root.packetModel)
                                                        root.packetModel.channelFilter = text.trim();
                                                    root.requestEstimateSoon();
                                                    root.notifySettingsChanged();
                                                }
                                            }

                                            Flow {
                                                spacing: 4
                                                Layout.fillWidth: true

                                                Label {
                                                    text: qsTr("常用信道:")
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    color: root.themeManager.textSecondary
                                                    height: 20
                                                    verticalAlignment: Text.AlignVCenter
                                                }

                                                Repeater {
                                                    model: ["1", "6", "11", "36", "149"]
                                                    delegate: Button {
                                                        required property string modelData
                                                        text: modelData
                                                        flat: true
                                                        font.pixelSize: root.themeManager.fontSize(10)
                                                        implicitHeight: 20
                                                        implicitWidth: Math.max(22, contentItem.implicitWidth + 8)
                                                        leftPadding: 3
                                                        rightPadding: 3
                                                        topPadding: 1
                                                        bottomPadding: 1
                                                        padding: 0
                                                        enabled: !root.running
                                                        palette.buttonText: root.themeManager.accent
                                                        background: Rectangle {
                                                            implicitWidth: 0
                                                            implicitHeight: 0
                                                            radius: root.themeManager.radiusSmall
                                                            color: parent.down ? root.themeManager.surfaceHover : (parent.hovered ? Qt.rgba(root.themeManager.accent.r, root.themeManager.accent.g, root.themeManager.accent.b, 0.08) : "transparent")
                                                        }
                                                        onClicked: {
                                                            let cur = channelField.text.trim();
                                                            if (cur.length === 0) {
                                                                channelField.text = modelData;
                                                            } else {
                                                                let list = cur.split(/[,;\s]+/).map(function (s) {
                                                                    return s.trim();
                                                                });
                                                                if (list.indexOf(modelData) < 0) {
                                                                    channelField.text = cur + ", " + modelData;
                                                                }
                                                            }
                                                        }
                                                    }
                                                }

                                                Button {
                                                    text: qsTr("清除")
                                                    visible: channelField.text.length > 0
                                                    flat: true
                                                    font.pixelSize: root.themeManager.fontSize(10)
                                                    implicitHeight: 20
                                                    implicitWidth: contentItem.implicitWidth + 10
                                                    leftPadding: 4
                                                    rightPadding: 4
                                                    topPadding: 1
                                                    bottomPadding: 1
                                                    padding: 0
                                                    palette.buttonText: root.themeManager.textSecondary
                                                    background: Rectangle {
                                                        implicitWidth: 0
                                                        implicitHeight: 0
                                                        radius: root.themeManager.radiusSmall
                                                        color: parent.down ? root.themeManager.surfaceHover : (parent.hovered ? Qt.rgba(root.themeManager.textSecondary.r, root.themeManager.textSecondary.g, root.themeManager.textSecondary.b, 0.08) : "transparent")
                                                    }
                                                    onClicked: channelField.text = ""
                                                }
                                            }
                                        }
                                    }
                                    OptionRow {
                                        help: qsTr("最小信号强度 dBm：只保留大于等于该阈值的包；无信号帧默认保留。")
                                        Layout.fillWidth: true
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 6
                                            ModernCheck {
                                                id: dbmCheck
                                                objectName: "packetFilterDbmCheck"
                                                themeManager: root.themeManager
                                                text: qsTr("信号强度过滤")
                                                checked: false
                                                enabled: !root.running
                                                onCheckedChanged: {
                                                    if (root.packetModel)
                                                        root.packetModel.minRssiFilterEnabled = checked;
                                                    root.requestEstimateSoon();
                                                    root.notifySettingsChanged();
                                                }
                                            }
                                            ModernSpinBox {
                                                id: dbmSpin
                                                objectName: "packetFilterDbmSpin"
                                                themeManager: root.themeManager
                                                Layout.preferredWidth: 110
                                                from: -100
                                                to: 0
                                                value: -70
                                                enabled: !root.running && dbmCheck.checked
                                                onValueChanged: {
                                                    if (root.packetModel)
                                                        root.packetModel.minRssiFilter = value;
                                                    root.requestEstimateSoon();
                                                    root.notifySettingsChanged();
                                                }
                                            }
                                            Label {
                                                text: qsTr("dBm")
                                                color: root.themeManager.textSecondary
                                                font.pixelSize: root.themeManager.fontSize(12)
                                            }
                                        }
                                    }
                                    OptionRow {
                                        help: qsTr("只留握手相关帧（EAPOL + beacon/probe，默认关）。")
                                        Layout.fillWidth: true
                                        ModernCheck {
                                            id: hsCheck
                                            objectName: "packetFilterHsCheck"
                                            themeManager: root.themeManager
                                            text: qsTr("只留握手相关帧")
                                            checked: false
                                            enabled: !root.running
                                            onCheckedChanged: {
                                                root.requestEstimateSoon();
                                                root.notifySettingsChanged();
                                            }
                                        }
                                    }
                                    OptionRow {
                                        help: qsTr("时间窗口（含端点；格式示例 2026-10-01 10:00:00）。")
                                        Layout.fillWidth: true
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            ModernCheck {
                                                id: timeCheck
                                                objectName: "packetFilterTimeCheck"
                                                themeManager: root.themeManager
                                                text: qsTr("时间窗口")
                                                checked: false
                                                enabled: !root.running
                                                onCheckedChanged: {
                                                    root.requestEstimateSoon();
                                                    root.notifySettingsChanged();
                                                }
                                            }
                                            ModernField {
                                                id: beginField
                                                objectName: "packetFilterTimeBeginField"
                                                themeManager: root.themeManager
                                                Layout.fillWidth: true
                                                enabled: !root.running && timeCheck.checked
                                                placeholderText: qsTr("开始（2026-10-01 10:00:00）")
                                                onTextChanged: {
                                                    root.requestEstimateSoon();
                                                    root.notifySettingsChanged();
                                                }
                                            }
                                            ModernField {
                                                id: endField
                                                objectName: "packetFilterTimeEndField"
                                                themeManager: root.themeManager
                                                Layout.fillWidth: true
                                                enabled: !root.running && timeCheck.checked
                                                placeholderText: qsTr("结束（2026-10-01 12:00:00）")
                                                onTextChanged: {
                                                    root.requestEstimateSoon();
                                                    root.notifySettingsChanged();
                                                }
                                            }
                                        }
                                    }
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Label {
                                        text: qsTr("预览")
                                        color: root.themeManager.textSecondary
                                        font.pixelSize: root.themeManager.fontSize(12)
                                    }
                                    ModernSpinBox {
                                        id: previewSpin
                                        objectName: "packetFilterPreviewSpin"
                                        themeManager: root.themeManager
                                        Layout.preferredWidth: 120
                                        from: 0
                                        to: 100000
                                        value: 5000
                                        enabled: !root.running
                                        onValueChanged: root.notifySettingsChanged()
                                        ToolTip.text: qsTr("预览包数（0=全部，大文件会卡）")
                                        ToolTip.visible: hovered
                                        ToolTip.delay: 600
                                    }
                                    Button {
                                        objectName: "packetFilterPreviewButton"
                                        text: qsTr("预览包表")
                                        enabled: !root.running && root.enabledFileCount > 0
                                        onClicked: root.startPreview()
                                    }
                                }
                            }
                        }
                    }

                    // ── 页 1：结果 ──
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 8
                        Label {
                            text: qsTr("结果（源文件 → 输出文件）")
                            font.bold: true
                            font.pixelSize: root.themeManager.fontSize(12)
                            color: root.themeManager.textSecondary
                        }
                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.minimumHeight: 60
                            ListView {
                                id: filtResultView
                                objectName: "packetFilterResultListView"
                                anchors.fill: parent
                                anchors.rightMargin: 12
                                clip: true
                                model: root.results
                                spacing: 2
                                ScrollBar.vertical: ScrollBar {
                                    parent: filtResultView.parent
                                    anchors.top: filtResultView.top
                                    anchors.bottom: filtResultView.bottom
                                    anchors.left: filtResultView.right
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
                                delegate: Rectangle {
                                    required property int index
                                    required property var modelData
                                    width: ListView.view.width
                                    height: 30
                                    radius: root.themeManager.radiusSmall
                                    color: index % 2 === 0 ? root.themeManager.rowEven : root.themeManager.rowOdd
                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 8
                                        anchors.rightMargin: 8
                                        spacing: 8
                                        Label {
                                            text: root.baseName(modelData.sourcePath) + " → " + root.baseName(modelData.outputPath)
                                            Layout.fillWidth: true
                                            elide: Text.ElideMiddle
                                            font.pixelSize: root.themeManager.fontSize(11)
                                            color: root.themeManager.textPrimary
                                            ToolTip.text: (modelData.sourcePath || "") + " → " + (modelData.outputPath || "") + "\n" + qsTr("共 %1 包 / 保留 %2 包 / 有信号 %3 包").arg(Number(modelData.total || 0)).arg(Number(modelData.kept || 0)).arg(Number(modelData.withSignal || 0)) + ((modelData.note || "") !== "" ? "\n" + modelData.note : "")
                                            ToolTip.visible: filtResHover.hovered
                                            ToolTip.delay: 500
                                            HoverHandler {
                                                id: filtResHover
                                            }
                                        }
                                        Label {
                                            text: modelData.status || ""
                                            font.pixelSize: root.themeManager.fontSize(11)
                                            color: root.statusColor(modelData.status)
                                            Layout.preferredWidth: 48
                                            horizontalAlignment: Text.AlignRight
                                        }
                                    }
                                }
                                Label {
                                    anchors.centerIn: parent
                                    text: qsTr("暂无结果")
                                    color: root.themeManager.textDisabled
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    visible: filtResultView.count === 0
                                }
                            }
                        }
                        Label {
                            objectName: "packetFilterResultTotalLabel"
                            Layout.fillWidth: true
                            visible: root.resultsTotal !== ""
                            text: root.resultsTotal
                            font.pixelSize: root.themeManager.fontSize(11)
                            font.bold: true
                            color: root.themeManager.textSecondary
                            horizontalAlignment: Text.AlignRight
                            elide: Text.ElideRight
                        }
                    }

                    // ── 页 2：日志 ──
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 8
                        Label {
                            text: qsTr("过滤日志")
                            font.bold: true
                            font.pixelSize: root.themeManager.fontSize(12)
                            color: root.themeManager.textSecondary
                        }
                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.minimumHeight: 60
                            ListView {
                                id: filtLogView
                                objectName: "packetFilterLogView"
                                anchors.fill: parent
                                anchors.rightMargin: 12
                                clip: true
                                model: root.logModel
                                spacing: 0
                                ScrollBar.vertical: ScrollBar {
                                    parent: filtLogView.parent
                                    anchors.top: filtLogView.top
                                    anchors.bottom: filtLogView.bottom
                                    anchors.left: filtLogView.right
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
                                Connections {
                                    target: root.logModel
                                    ignoreUnknownSignals: true
                                    function onRowsInserted() {
                                        Qt.callLater(function () {
                                            filtLogView.positionViewAtEnd();
                                        });
                                    }
                                }
                                delegate: Label {
                                    required property var model
                                    width: ListView.view.width
                                    text: (model.time ? model.time + " " : "") + (model.text || "")
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    font.family: root.themeManager.monoFont
                                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                    color: {
                                        if (model.level === 1)
                                            return root.themeManager.success;
                                        if (model.level === 2)
                                            return root.themeManager.warning;
                                        if (model.level === 3)
                                            return root.themeManager.error;
                                        return root.themeManager.textPrimary;
                                    }
                                }
                                Label {
                                    anchors.centerIn: parent
                                    text: qsTr("暂无日志")
                                    color: root.themeManager.textDisabled
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    visible: filtLogView.count === 0
                                }
                            }
                        }
                    }
                }
            }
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

    FileDialog {
        id: fileDialog
        objectName: "packetFilterFileDialog"
        title: qsTr("选择抓包文件")
        fileMode: FileDialog.OpenFiles
        nameFilters: root.fileFilters()
        Component.onCompleted: {
            const last = root.savedDialogFolder();
            if (last !== "")
                currentFolder = last;
        }
        onAccepted: {
            let paths = [];
            for (const f of selectedFiles)
                paths.push(String(f));
            root.addPathsWithGate(paths);
            if (selectedFiles.length > 0) {
                AppConfig.setLastDialogDir("packet", String(selectedFiles[0]));
                AppConfig.saveDefault();
            }
        }
    }
    FolderDialog {
        id: folderDialog
        objectName: "packetFilterFolderDialog"
        title: qsTr("选择包含抓包文件的文件夹")
        Component.onCompleted: {
            const last = root.savedDialogFolder();
            if (last !== "")
                currentFolder = last;
        }
        onAccepted: {
            let p = String(selectedFolder || "");
            let paths = [p];
            root.addPathsWithGate(paths);
            if (p !== "") {
                AppConfig.setLastDialogDir("packet", p);
                AppConfig.saveDefault();
            }
        }
    }
    FolderDialog {
        id: outFolderDialog
        objectName: "packetFilterOutFolderDialog"
        title: qsTr("选择输出目录")
        onAccepted: {
            outDirField.text = AppConfig.fromFileUrl(String(selectedFolder));
        }
    }
    Dialog {
        id: errorDialog
        objectName: "packetFilterErrorDialog"
        title: qsTr("过滤参数有误")
        modal: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        parent: Overlay.overlay ? Overlay.overlay : root
        x: Math.round(((parent ? parent.width : root.width) - width) / 2)
        y: Math.round(((parent ? parent.height : root.height) - height) / 2)
        width: Math.round(440 * root.themeManager.uiScale)
        padding: 0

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
                anchors.leftMargin: Math.round(18 * root.themeManager.uiScale)
                anchors.rightMargin: Math.round(10 * root.themeManager.uiScale)
                spacing: Math.round(12 * root.themeManager.uiScale)

                Rectangle {
                    Layout.preferredWidth: Math.round(28 * root.themeManager.uiScale)
                    Layout.preferredHeight: Math.round(28 * root.themeManager.uiScale)
                    Layout.alignment: Qt.AlignVCenter
                    radius: Math.round(root.themeManager.radiusSmall * root.themeManager.uiScale)
                    color: root.themeManager.error
                    Text {
                        anchors.centerIn: parent
                        text: "!"
                        color: "#FFFFFF"
                        font.bold: true
                        font.pixelSize: Math.round(root.themeManager.fontSize(14) * root.themeManager.uiScale)
                    }
                }

                Label {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                    text: errorDialog.title
                    color: root.themeManager.textPrimary
                    font.bold: true
                    font.pixelSize: Math.round(root.themeManager.fontSize(17) * root.themeManager.uiScale)
                    elide: Text.ElideRight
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
                    onClicked: errorDialog.close()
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

        contentItem: Loader {
            sourceComponent: Item {
                implicitWidth: Math.round(400 * root.themeManager.uiScale)
                implicitHeight: errorLabel.implicitHeight + Math.round(36 * root.themeManager.uiScale)

                Label {
                    id: errorLabel
                    objectName: "packetFilterErrorLabel"
                    anchors.fill: parent
                    anchors.leftMargin: Math.round(20 * root.themeManager.uiScale)
                    anchors.rightMargin: Math.round(20 * root.themeManager.uiScale)
                    anchors.topMargin: Math.round(18 * root.themeManager.uiScale)
                    anchors.bottomMargin: Math.round(18 * root.themeManager.uiScale)
                    wrapMode: Text.WordWrap
                    lineHeight: 1.4
                    font.pixelSize: Math.round(root.themeManager.fontSize(13) * root.themeManager.uiScale)
                    color: root.themeManager.textPrimary
                    text: root.errorText
                }
            }
        }

        footer: Item {
            implicitHeight: Math.round(52 * root.themeManager.uiScale)
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Math.round(20 * root.themeManager.uiScale)
                anchors.rightMargin: Math.round(20 * root.themeManager.uiScale)
                Item { Layout.fillWidth: true }
                ModernButton {
                    themeManager: root.themeManager
                    variant: "primary"
                    text: qsTr("确定")
                    onClicked: errorDialog.close()
                }
            }
        }
    }

    Component.onCompleted: {
        if (outDirField.text === "") {
            try {
                const d = AppConfig.workDir + "/过滤";
                if (d && d.length > 0)
                    outDirField.text = d;
            } catch (e) {}
        }
        root.refreshFileCounts();
        root.requestEstimateSoon();
    }
    onFileModelChanged: {
        root.refreshFileCounts();
        root.requestEstimateSoon();
    }
}
