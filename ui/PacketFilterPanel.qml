pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import WifiTools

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
    function refreshEnabledCount() {
        let n = 0
        try {
            if (root.fileModel) {
                if (typeof root.fileModel.enabledCount === "number")
                    n = root.fileModel.enabledCount
                else if (typeof root.fileModel.enabledCount === "function")
                    n = root.fileModel.enabledCount()
                else if (root.fileModel.enabledFiles) {
                    const fs = root.fileModel.enabledFiles()
                    n = fs ? fs.length : 0
                }
            }
        } catch (e) {}
        root.enabledFileCount = n
    }

    property string inputSuffix: ""
    property string errorText: ""
    property int fileOpenRequests: 0
    property int outFolderOpenRequests: 0
    property int previewRequests: 0

    function suffixOf(p) {
        const s = String(p || "")
        const i = s.lastIndexOf(".")
        if (i < 0) return ""
        return s.slice(i + 1).toLowerCase()
    }
    function isHashSuffix(s) {
        return s === "hc22000" || s === "hccapx"
    }
    function isCaptureSuffix(s) {
        return s === "pcap" || s === "pcapng" || s === "cap"
    }
    function baseName(p) {
        return String(p || "").split(/[\\/]/).pop()
    }
    function statusColor(st) {
        if (st === undefined || st === null) return root.themeManager.textSecondary
        const s = String(st)
        if (s === "完成") return root.themeManager.success
        if (s === "失败") return root.themeManager.error
        if (s.indexOf("取消") >= 0 || s.indexOf("跳过") >= 0) return root.themeManager.warning
        return root.themeManager.textSecondary
    }
    function formatTime(us) {
        if (us === undefined || us === null) return ""
        const ms = Math.floor(Number(us) / 1000)
        if (!isFinite(ms)) return ""
        const d = new Date(ms)
        const p2 = (n) => (n < 10 ? "0" + n : "" + n)
        return d.getFullYear() + "-" + p2(d.getMonth() + 1) + "-" + p2(d.getDate())
            + " " + p2(d.getHours()) + ":" + p2(d.getMinutes()) + ":" + p2(d.getSeconds())
    }
    function parseTimeToUs(s) {
        const t = Date.parse(String(s || "").trim().replace(" ", "T"))
        if (isNaN(t)) return -1
        return Math.floor(t * 1000)
    }
    function currentPreviewPath() {
        try {
            const fs = root.fileModel ? root.fileModel.enabledFiles() : []
            if (fs && fs.length > 0) return String(fs[0])
            const all = root.fileModel ? root.fileModel.allFiles() : []
            if (all && all.length > 0) return String(all[0])
        } catch (e) {}
        return ""
    }
    // AP 胶囊纯视图过滤：点中已选 AP = 取消；点别的 = 切换；不碰文件、不碰引擎参数。
    function toggleApFilter(key, shown) {
        if (!root.packetModel) return
        try {
            if (root.packetModel.hasBssidFilter
                    && root.packetModel.bssidFilter === String(shown || "")) {
                root.packetModel.clearBssidFilter()
            } else {
                const n = root.packetModel.applyBssidFilter(String(key || ""))
                if (n === 0 && root.logModel && root.logModel.append)
                    root.logModel.append(qsTr("[信息] 该 AP 在当前预览中无包：") + shown, 0)
            }
        } catch (e) {}
    }
    function clearApFilter() {
        try { if (root.packetModel) root.packetModel.clearBssidFilter() } catch (e) {}
    }

    // ── runner 同步 ──
    Connections {
        target: root.runner ?? null
        ignoreUnknownSignals: true
        enabled: root.runner !== undefined && root.runner !== null
        function onRunningChanged() {
            if (root.runner && root.runner.running !== undefined)
                root.running = root.runner.running
        }
        function onProgressChanged(pct, text) {
            root.percent = pct
            root.statusText = text
        }
        function onLogLine(line) {
            if (root.logModel && root.logModel.append)
                root.logModel.append(line, 0)
        }
        function onResultsReady(rows) { root.onResultsReady(rows) }
        function onEstimateReady(text) { root.onEstimateReady(text) }
        function onFinished(ok, message) {
            root.running = false
            root.statusText = message
            if (root.logModel && root.logModel.append)
                root.logModel.append((ok ? qsTr("[成功] ") : qsTr("[失败] ")) + message, ok ? 1 : 3)
        }
    }

    property bool _estimateScheduled: false
    function requestEstimateSoon() {
        if (root._estimateScheduled) return
        root._estimateScheduled = true
        Qt.callLater(root.doRequestEstimate)
    }
    function doRequestEstimate() {
        root._estimateScheduled = false
        if (!root.runner || !root.runner.requestEstimate) return
        try { root.runner.requestEstimate(root.collectParams()) } catch (e) {}
    }
    Connections {
        target: root.fileModel ?? null
        ignoreUnknownSignals: true
        enabled: root.fileModel !== undefined && root.fileModel !== null
        function onSelectionChanged() {
            root.refreshInputSuffix()
            root.refreshEnabledCount()
            root.requestEstimateSoon()
        }
    }

    function onResultsReady(rows) {
        if (!rows) rows = []
        if (rows.length > 0 && rows[0].bssid !== undefined) {
            // inspect 包行 → 包表模型（总数/截断不由本分支解析，等随后 estimateReady(agg) 固定文案补齐）
            try {
                root.packetModel.setRows(rows)
            } catch (e) {}
            return
        }
        root.results = rows
        let done = 0
        let keptSum = 0
        let totalSum = 0
        let sigSum = 0
        for (let i = 0; i < root.results.length; ++i) {
            const r = root.results[i] || {}
            if (String(r.status || "") === "完成") ++done
            keptSum += Number(r.kept || 0)
            totalSum += Number(r.total || 0)
            sigSum += Number(r.withSignal || 0)
        }
        root.resultsTotal = root.results.length > 0
            ? qsTr("合计：完成 %1 / %2 个输出 · 共 %3 包 / 保留 %4 包 / 有信号 %5 包")
                .arg(done).arg(root.results.length).arg(totalSum).arg(keptSum).arg(sigSum) : ""
    }
    function onEstimateReady(text) {
        const s = String(text || "")
        // inspect 聚合条："共 N 包 / ..."（过滤预估是"共 N 个文件"）
        if (s.indexOf("共 ") === 0 && s.indexOf("包") >= 0 && s.indexOf("个文件") < 0) {
            root.inspectAgg = s
            try {
                // 截断判定只认完整截断子句（与 runner 固定文案同口径），
                // 总数取首个"共 N 包"，不读包表行数。
                const trunc = /仅预览前\s*\d+\s*包/.test(s)
                let total = root.packetModel.rowCount ? root.packetModel.rowCount() : 0
                const m = /共\s*(\d+)\s*包/.exec(s)
                if (m) total = Number(m[1])
                root.packetModel.setMeta(total, trunc)
            } catch (e) {}
            return
        }
        root.estimateText = s
    }
    function showError(msg) {
        root.errorText = msg
        errorDialog.open()
    }
    function savedDialogFolder() {
        try {
            const last = AppConfig.lastDialogDir("packet")
            if (last && last.length > 0) return last
        } catch (e) {}
        return ""
    }
    function openFileDialog() {
        root.fileOpenRequests++
        const last = root.savedDialogFolder()
        if (last !== "") fileDialog.currentFolder = last
        fileDialog.open()
    }
    function openOutFolderDialog() {
        root.outFolderOpenRequests++
        outFolderDialog.open()
    }
    function refreshInputSuffix() {
        if (!root.fileModel) return
        let files = []
        try { files = root.fileModel.allFiles() } catch (e) {}
        root.inputSuffix = files.length > 0 ? root.suffixOf(files[0]) : ""
    }
    function gatePaths(paths) {
        let cur = ""
        try { cur = root.fileModel ? String(root.fileModel.suffixKey() || "") : "" } catch (e) {}
        if (cur === "" && root.inputSuffix !== "") cur = root.inputSuffix
        let first = cur
        let ok = []
        let badHash = []
        let badMixed = []
        for (const p of paths) {
            const s = root.suffixOf(p)
            if (root.isHashSuffix(s)) { badHash.push(p); continue }
            if (!root.isCaptureSuffix(s)) { badMixed.push(p); continue }
            if (first === "") first = s
            if (s !== first) badMixed.push(p)
            else ok.push(p)
        }
        // 空列表首批 = 首个抓包后缀为基准，其余不同后缀整批拒绝（mixed=true）；
        // 非空列表（cur 已定）= 逐个判定，不同后缀只记单文件拒绝（mixed=false）。
        const mixedNow = badMixed.length > 0
            && (cur === "" ? ok.length > 0 : false)
        return { ok: (cur === "" && mixedNow) ? [] : ok,
                 badHash: badHash, badMixed: badMixed, cur: cur, mixed: mixedNow }
    }
    function addPathsWithGate(paths) {
        if (!paths || paths.length === 0) return
        const g = root.gatePaths(paths)
        if (g.badHash.length > 0) {
            root.showError(qsTr("哈希无帧结构，请用转换页"))
            if (g.ok.length === 0) return
        }
        if (g.ok.length > 0 && root.fileModel && root.fileModel.addFiles) {
            try { root.fileModel.addFiles(g.ok) } catch (e) {}
        }
        if (g.badMixed.length > 0) {
            if (g.mixed || g.cur === "")
                root.showError(qsTr("一次只能加入同一种格式，请分批过滤"))
            else
                root.showError(qsTr("当前为 *.%1，如需过滤其他格式请先清空").arg(g.cur))
        }
    }
    function fileFilters() {
        if (root.inputSuffix !== "" && root.isCaptureSuffix(root.inputSuffix)) {
            const s = "*." + root.inputSuffix
            return [qsTr("当前格式 (%1)").arg(s), s]
        }
        return [qsTr("抓包文件 (*.pcap *.pcapng *.cap)")]
    }

    function collectParams() {
        let bssids = []
        try {
            const raw = bssidField.text || ""
            const parts = String(raw).split(/[,;\s]+/)
            for (const p of parts) {
                const t = p.trim()
                if (t !== "") bssids.push(t)
            }
        } catch (e) {}
        let tb = 0, te = 0
        let tw = timeCheck.checked
        if (tw) {
            tb = root.parseTimeToUs(beginField.text)
            te = root.parseTimeToUs(endField.text)
        }
        return {
            tool: "filter",
            sourcePaths: root.fileModel ? root.fileModel.enabledFiles() : [],
            targetPaths: root.fileModel ? root.fileModel.enabledFiles() : [],
            outputDir: outDirField.text,
            bssids: bssids,
            essidKey: essidField.text || "",
            useMinDbm: dbmCheck.checked,
            minDbm: dbmSpin.value,
            handshakeOnly: hsCheck.checked,
            timeWindow: tw,
            timeBeginUs: tb < 0 ? 0 : tb,
            timeEndUs: te < 0 ? 0 : te
        }
    }
    function validate() {
        const files = root.fileModel ? root.fileModel.enabledFiles() : []
        if (files.length === 0) return qsTr("请先添加输入文件")
        if (outDirField.text.trim() === "") return qsTr("输出目录不能为空")
        if (timeCheck.checked) {
            const tb = root.parseTimeToUs(beginField.text)
            const te = root.parseTimeToUs(endField.text)
            if (tb < 0 || te < 0) return qsTr("时间窗口格式有误（示例 2026-10-01 10:00:00）")
            if (tb > te) return qsTr("时间窗口起止颠倒")
        }
        return ""
    }
    function startFilter() {
        const err = root.validate()
        if (err !== "") { root.showError(err); return }
        if (!root.runner || !root.runner.startFilterFromMap) {
            root.showError(qsTr("执行器未就绪")); return
        }
        root.results = []
        root.resultsTotal = ""
        root.running = true
        root.statusText = qsTr("准备中")
        root.percent = 0
        const rej = root.runner.startFilterFromMap(root.collectParams())
        if (rej !== undefined && rej !== null && String(rej).length > 0) {
            root.running = false
            root.showError(String(rej))
        }
    }
    function stopFilter() {
        if (root.runner && root.runner.cancel) root.runner.cancel()
    }
    function startPreview() {
        const p = root.currentPreviewPath()
        if (p === "") { root.showError(qsTr("请先添加输入文件")); return }
        if (!root.runner || !root.runner.inspectPacketsFromMap) {
            root.showError(qsTr("执行器未就绪")); return
        }
        if (root.running) { root.showError(qsTr("任务正在运行中，请等待完成或取消后再试")); return }
        root.previewRequests++
        root.inspectAgg = qsTr("加载中…")
        root.running = true
        root.statusText = qsTr("预览加载中")
        const rej = root.runner.inspectPacketsFromMap({ path: p, previewLimit: previewSpin.value })
        if (rej !== undefined && rej !== null && String(rej).length > 0) {
            root.running = false
            root.inspectAgg = qsTr("选择文件后点“预览包表”")
            root.showError(String(rej))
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
        color: Qt.rgba(root.themeManager.surfaceHover.r, root.themeManager.surfaceHover.g,
                       root.themeManager.surfaceHover.b, 0.4)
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

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Label {
            objectName: "packetFilterTitleLabel"
            text: qsTr("包过滤")
            font.pixelSize: 16
            font.bold: true
            color: root.themeManager.textPrimary
        }
        Label {
            objectName: "packetFilterFormatLabel"
            text: root.inputSuffix === ""
                ? qsTr("只接受抓包三件套 pcap/pcapng/cap")
                : qsTr("当前格式：*.%1").arg(root.inputSuffix)
            font.pixelSize: 12
            color: root.themeManager.textSecondary
            elide: Text.ElideRight
            Layout.fillWidth: true
        }
    }

    Label {
        objectName: "packetFilterHelpLabel"
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        font.pixelSize: 12
        color: root.themeManager.textSecondary
        text: qsTr("全部条件可关，全关=原样拷贝；包序不变。信号只读 radiotap，无信号包遇阈值默认保留。")
    }

    // ── 中部：左输入列表 + 右条件 ──
    RowLayout {
        Layout.fillWidth: true
        Layout.preferredHeight: 300
        Layout.minimumHeight: 220
        spacing: 8

        SectionCard {
            objectName: "packetFilterListCard"
            Layout.fillWidth: true
            Layout.fillHeight: true
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8
                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 26
                    Layout.maximumHeight: 26
                    Layout.minimumHeight: 26
                    spacing: 4
                    Label {
                        text: qsTr("输入列表")
                        font.bold: true
                        font.pixelSize: 14
                        color: root.themeManager.textPrimary
                    }
                    Item { Layout.fillWidth: true }
                    Button {
                        objectName: "packetFilterAddFileButton"
                        text: qsTr("+ 文件")
                        flat: true
                        font.pixelSize: 11
                        implicitWidth: 44
                        implicitHeight: 20
                        leftPadding: 2
                        rightPadding: 2
                        Layout.fillHeight: true
                        enabled: !root.running
                        ToolTip.text: qsTr("添加抓包文件")
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        onClicked: root.openFileDialog()
                    }
                    Button {
                        objectName: "packetFilterClearButton"
                        text: qsTr("清空")
                        flat: true
                        font.pixelSize: 11
                        implicitWidth: 40
                        implicitHeight: 20
                        leftPadding: 2
                        rightPadding: 2
                        Layout.fillHeight: true
                        enabled: !root.running && filterListView.count > 0
                        ToolTip.text: qsTr("清空本列表")
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        // 清空看列表总数（全去勾时仍可一键清空），Start/预览门禁用 enabledFileCount
                        onClicked: root.fileModel.clear()
                    }
                }
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    ListView {
                        id: filterListView
                        objectName: "packetFilterListView"
                        anchors.fill: parent
                        anchors.margins: 1
                        clip: true
                        spacing: 2
                        model: root.fileModel
                        ScrollBar.vertical: ScrollBar {
                            parent: filterListView.parent
                            anchors.top: filterListView.top
                            anchors.bottom: filterListView.bottom
                            anchors.left: filterListView.right
                            width: 8
                            policy: ScrollBar.AsNeeded
                        }
                        DropArea {
                            anchors.fill: parent
                            enabled: !root.running
                            onEntered: (drag) => { if (drag.hasUrls) drag.accept(Qt.CopyAction) }
                            onDropped: (drop) => {
                                let paths = []
                                for (const url of drop.urls) paths.push(String(url))
                                root.addPathsWithGate(paths)
                            }
                        }
                        delegate: Rectangle {
                            required property var model
                            required property int index
                            width: ListView.view.width
                            height: 28
                            radius: root.themeManager.radiusSmall
                            color: index % 2 === 0 ? root.themeManager.rowEven : root.themeManager.rowOdd
                            HoverHandler { id: filtRowHover }
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                spacing: 8
                                ModernCheck {
                                    objectName: "packetFilterRowCheck"
                                    themeManager: root.themeManager
                                    checked: model.enabled
                                    enabled: !root.running
                                    onCheckedChanged: root.fileModel.setEnabled(index, checked)
                                }
                                Label {
                                    text: model.fileName
                                    Layout.fillWidth: true
                                    elide: Text.ElideMiddle
                                    font.pixelSize: 11
                                    color: root.themeManager.textPrimary
                                    ToolTip.text: model.filePath
                                    ToolTip.visible: filtNameHover.hovered
                                    ToolTip.delay: 500
                                    HoverHandler { id: filtNameHover }
                                }
                                Item {
                                    Layout.preferredWidth: 24
                                    Layout.preferredHeight: 24
                                    Layout.alignment: Qt.AlignVCenter
                                    Button {
                                        anchors.fill: parent
                                        objectName: "packetFilterRowDeleteButton"
                                        visible: filtRowHover.hovered
                                        enabled: !root.running
                                        flat: true
                                        padding: 0
                                        text: "✕"
                                        font.pixelSize: 11
                                        palette.buttonText: root.themeManager.error
                                        onClicked: root.fileModel.removeAt(index)
                                    }
                                }
                            }
                        }
                        Label {
                            anchors.centerIn: parent
                            text: qsTr("尚未添加抓包文件（拖拽或 + 文件）")
                            color: root.themeManager.textDisabled
                            font.pixelSize: 11
                            visible: filterListView.count === 0
                        }
                    }
                }
            }
        }

        SectionCard {
            Layout.preferredWidth: 360
            Layout.maximumWidth: 360
            Layout.fillHeight: true
            Flickable {
                anchors.fill: parent
                anchors.margins: 12
                contentHeight: condCol.implicitHeight
                contentWidth: width
                clip: true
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
                                onTextChanged: root.requestEstimateSoon()
                            }
                        }
                        OptionRow {
                            help: qsTr("ESSID 关键字（大小写敏感子串；建不出映射的包默认保留并计数）。")
                            Layout.fillWidth: true
                            ModernField {
                                id: essidField
                                objectName: "packetFilterEssidField"
                                themeManager: root.themeManager
                                Layout.fillWidth: true
                                enabled: !root.running
                                placeholderText: qsTr("ESSID 关键字（空=不过滤）")
                                onTextChanged: root.requestEstimateSoon()
                            }
                        }
                        OptionRow {
                            help: qsTr("最小信号 dBm：只丢有信号且弱于阈值的包，无信号包保留并在日志说明。")
                            Layout.fillWidth: true
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                ModernCheck {
                                    id: dbmCheck
                                    objectName: "packetFilterDbmCheck"
                                    themeManager: root.themeManager
                                    text: qsTr("最小信号")
                                    checked: false
                                    enabled: !root.running
                                    onCheckedChanged: root.requestEstimateSoon()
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
                                    onValueChanged: root.requestEstimateSoon()
                                }
                                Label {
                                    text: qsTr("dBm")
                                    color: root.themeManager.textSecondary
                                    font.pixelSize: 12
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
                                onCheckedChanged: root.requestEstimateSoon()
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
                                    onCheckedChanged: root.requestEstimateSoon()
                                }
                                ModernField {
                                    id: beginField
                                    objectName: "packetFilterTimeBeginField"
                                    themeManager: root.themeManager
                                    Layout.fillWidth: true
                                    enabled: !root.running && timeCheck.checked
                                    placeholderText: qsTr("开始（2026-10-01 10:00:00）")
                                    onTextChanged: root.requestEstimateSoon()
                                }
                                ModernField {
                                    id: endField
                                    objectName: "packetFilterTimeEndField"
                                    themeManager: root.themeManager
                                    Layout.fillWidth: true
                                    enabled: !root.running && timeCheck.checked
                                    placeholderText: qsTr("结束（2026-10-01 12:00:00）")
                                    onTextChanged: root.requestEstimateSoon()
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
                            font.pixelSize: 12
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
    }

    // ── 聚合条：AP 胶囊（PLAN §5.3 点击 AP 聚合行过滤包表，纯视图过滤，不改文件）──
    Rectangle {
        Layout.fillWidth: true
        radius: root.themeManager.radiusMedium
        color: root.themeManager.surfaceAlt
        border.width: 0
        implicitHeight: aggInner.implicitHeight + 16
        visible: root.packetModel && root.packetModel.apSummary
                  ? root.packetModel.apSummary.length > 0 : false
        ColumnLayout {
            id: aggInner
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 8
            spacing: 6
            Label {
                id: aggLabel
                objectName: "packetFilterAggLabel"
                Layout.fillWidth: true
                text: root.inspectAgg
                font.pixelSize: 11
                color: root.inspectAgg.indexOf("无信号") >= 0 ? root.themeManager.warning
                                                              : root.themeManager.textSecondary
                elide: Text.ElideRight
                ToolTip.text: root.inspectAgg
                ToolTip.visible: aggHover.hovered
                ToolTip.delay: 600
                HoverHandler { id: aggHover }
            }
            Flow {
                Layout.fillWidth: true
                spacing: 6
                Repeater {
                    model: root.packetModel ? root.packetModel.apSummary : []
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        property bool selected: root.packetModel
                            && root.packetModel.hasBssidFilter
                            && root.packetModel.bssidFilter === (modelData.bssid || "")
                        radius: root.themeManager.radiusSmall
                        color: selected ? root.themeManager.rowSelected : root.themeManager.surfaceHover
                        border.width: 0
                        implicitWidth: apText.implicitWidth + 16
                        implicitHeight: apText.implicitHeight + 8
                        Label {
                            id: apText
                            anchors.centerIn: parent
                            text: (modelData.bssid || "—") + " × " + modelData.count
                            font.pixelSize: 11
                            font.family: root.themeManager.monoFont
                            color: parent.selected ? root.themeManager.textPrimary
                                                   : root.themeManager.textSecondary
                            elide: Text.ElideRight
                        }
                        ToolTip.text: qsTr("点击只看该 AP（纯视图过滤，不改文件）；再点一次取消")
                        ToolTip.visible: apHover.hovered
                        ToolTip.delay: 600
                        HoverHandler { id: apHover }
                        TapHandler {
                            acceptedButtons: Qt.LeftButton
                            onTapped: root.toggleApFilter(modelData.key || "", modelData.bssid || "")
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: (modelData.bssid || "—") + " × " + modelData.count
                    }
                }
            }
            Label {
                objectName: "packetFilterApFilterLabel"
                Layout.fillWidth: true
                visible: root.packetModel ? root.packetModel.hasBssidFilter : false
                text: root.packetModel
                      ? qsTr("只看 %1（%2 包），点击上方胶囊切换、“全部”清除")
                            .arg(root.packetModel.bssidFilter).arg(packetView.count)
                      : ""
                font.pixelSize: 11
                color: root.themeManager.info
                elide: Text.ElideRight
            }
            Button {
                objectName: "packetFilterApClearButton"
                text: qsTr("全部")
                flat: true
                font.pixelSize: 11
                visible: root.packetModel ? root.packetModel.hasBssidFilter : false
                Layout.alignment: Qt.AlignRight
                ToolTip.text: qsTr("清除 AP 视图过滤")
                ToolTip.visible: hovered
                ToolTip.delay: 600
                onClicked: root.clearApFilter()
            }
        }
    }

    // ── 包表 ──
    SectionCard {
        objectName: "packetFilterTableCard"
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 160
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 6
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Label {
                    text: qsTr("包表")
                    font.bold: true
                    font.pixelSize: 13
                    color: root.themeManager.textPrimary
                }
                Label {
                    objectName: "packetFilterPreviewFileLabel"
                    text: root.currentPreviewPath() !== "" ? root.baseName(root.currentPreviewPath()) : ""
                    font.pixelSize: 11
                    color: root.themeManager.textDisabled
                    elide: Text.ElideMiddle
                    Layout.fillWidth: true
                }
            }
            // 表头
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Label { text: qsTr("#"); font.bold: true; font.pixelSize: 11; color: root.themeManager.textSecondary; Layout.preferredWidth: 44 }
                Label { text: qsTr("BSSID"); font.bold: true; font.pixelSize: 11; color: root.themeManager.textSecondary; Layout.preferredWidth: 130 }
                Label { text: qsTr("STA"); font.bold: true; font.pixelSize: 11; color: root.themeManager.textSecondary; Layout.preferredWidth: 130 }
                Label { text: qsTr("帧类型"); font.bold: true; font.pixelSize: 11; color: root.themeManager.textSecondary; Layout.preferredWidth: 80 }
                Label { text: qsTr("信号dBm"); font.bold: true; font.pixelSize: 11; color: root.themeManager.textSecondary; Layout.preferredWidth: 64; horizontalAlignment: Text.AlignRight }
                Label { text: qsTr("信道-频率"); font.bold: true; font.pixelSize: 11; color: root.themeManager.textSecondary; Layout.preferredWidth: 90 }
                Label { text: qsTr("时间"); font.bold: true; font.pixelSize: 11; color: root.themeManager.textSecondary; Layout.fillWidth: true }
                Label { text: qsTr("长度"); font.bold: true; font.pixelSize: 11; color: root.themeManager.textSecondary; Layout.preferredWidth: 56; horizontalAlignment: Text.AlignRight }
            }
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                ListView {
                    id: packetView
                    objectName: "packetFilterPacketView"
                    anchors.fill: parent
                    clip: true
                    spacing: 1
                    model: root.packetModel
                    ScrollBar.vertical: ScrollBar {
                        parent: packetView.parent
                        anchors.top: packetView.top
                        anchors.bottom: packetView.bottom
                        anchors.left: packetView.right
                        width: 8
                        policy: ScrollBar.AsNeeded
                    }
                    delegate: Rectangle {
                        required property var model
                        required property int index
                        width: ListView.view.width
                        height: 24
                        radius: root.themeManager.radiusSmall
                        color: index % 2 === 0 ? root.themeManager.rowEven : root.themeManager.rowOdd
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 6
                            anchors.rightMargin: 6
                            spacing: 8
                            Label {
                                objectName: "packetIndexCell"
                                text: model.pktIndex; font.pixelSize: 11; font.family: root.themeManager.monoFont; color: root.themeManager.textSecondary; Layout.preferredWidth: 44; elide: Text.ElideRight }
                            Label { text: model.bssid || "—"; font.pixelSize: 11; font.family: root.themeManager.monoFont; color: root.themeManager.textPrimary; Layout.preferredWidth: 130; elide: Text.ElideRight }
                            Label { text: model.sta || "—"; font.pixelSize: 11; font.family: root.themeManager.monoFont; color: root.themeManager.textPrimary; Layout.preferredWidth: 130; elide: Text.ElideRight }
                            Label { text: model.frameType || "Unknown"; font.pixelSize: 11; color: root.themeManager.textPrimary; Layout.preferredWidth: 80; elide: Text.ElideRight }
                            Label {
                                objectName: "packetRssiCell"
                                text: model.hasSignal ? model.rssi : "—"
                                font.pixelSize: 11
                                font.family: root.themeManager.monoFont
                                color: !model.hasSignal ? root.themeManager.textDisabled
                                    : model.rssi >= -50 ? root.themeManager.success
                                    : model.rssi >= -70 ? root.themeManager.textPrimary
                                    : root.themeManager.warning
                                Layout.preferredWidth: 64
                                horizontalAlignment: Text.AlignRight
                            }
                            Label {
                                text: model.channel > 0 ? (model.channel + " / " + model.freqMhz) : (model.freqMhz > 0 ? String(model.freqMhz) : "—")
                                font.pixelSize: 11
                                color: root.themeManager.textSecondary
                                Layout.preferredWidth: 90
                                elide: Text.ElideRight
                            }
                            Label { text: root.formatTime(model.timestampUs); font.pixelSize: 11; font.family: root.themeManager.monoFont; color: root.themeManager.textSecondary; Layout.fillWidth: true; elide: Text.ElideRight }
                            Label { text: model.pktLen; font.pixelSize: 11; font.family: root.themeManager.monoFont; color: root.themeManager.textSecondary; Layout.preferredWidth: 56; horizontalAlignment: Text.AlignRight }
                        }
                    }
                    Label {
                        anchors.centerIn: parent
                        text: qsTr("暂无包（添加文件后点“预览包表”）")
                        color: root.themeManager.textDisabled
                        font.pixelSize: 11
                        visible: packetView.count === 0
                    }
                }
            }
            Label {
                objectName: "packetFilterTruncLabel"
                Layout.fillWidth: true
                visible: /仅预览前\s*\d+\s*包/.test(root.inspectAgg)
                // 预览数取 agg 截断子句里的"前 N 包"，不跟随 previewSpin 实时值
                text: {
                    const m = /仅预览前\s*(\d+)\s*包/.exec(root.inspectAgg)
                    const n = m ? m[1] : ""
                    return qsTr("仅预览前 %1 包，完整结果以运行输出为准").arg(n)
                }
                font.pixelSize: 11
                color: root.themeManager.warning
                elide: Text.ElideRight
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
                font.pixelSize: 11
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
                    font.pixelSize: 11
                    color: root.themeManager.textSecondary
                    Layout.preferredWidth: 170
                    elide: Text.ElideRight
                }
            }
        }
    }

    // ── 底栏：输出设置 + 结果/日志二 Tab ──
    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 190
        Layout.minimumHeight: 150
        radius: root.themeManager.radiusMedium
        color: root.themeManager.surfaceAlt
        border.width: 0
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 8
            spacing: 6
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Label { text: qsTr("输出目录"); color: root.themeManager.textSecondary; font.pixelSize: 13 }
                ModernField {
                    id: outDirField
                    objectName: "packetFilterOutDirField"
                    themeManager: root.themeManager
                    Layout.fillWidth: true
                    enabled: !root.running
                    placeholderText: qsTr("选择过滤结果的输出目录")
                }
                Button {
                    objectName: "packetFilterBrowseButton"
                    text: qsTr("浏览")
                    enabled: !root.running
                    onClicked: root.openOutFolderDialog()
                }
                Button {
                    objectName: "packetFilterOpenOutButton"
                    text: qsTr("打开")
                    flat: true
                    enabled: !root.running && outDirField.text.length > 0
                    onClicked: AppConfig.openFileLocation(outDirField.text)
                }
                Button {
                    objectName: "packetFilterStartButton"
                    text: qsTr("开始过滤")
                    enabled: !root.running && root.enabledFileCount > 0
                    onClicked: root.startFilter()
                }
                Button {
                    objectName: "packetFilterStopButton"
                    text: qsTr("停止")
                    enabled: root.running
                    onClicked: root.stopFilter()
                }
            }
            TabBar {
                id: bottomTabs
                objectName: "packetFilterBottomTabs"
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

                // 现代化胶囊分段控件：圆角容器 + 圆角选中胶囊 + 1px 上下留白
                // （对照 DedupPanel 右列 TabBtn；底栏卡片底色就是 surfaceAlt，
                // 选中胶囊用更深的 surfaceHover，保证选中态看得出来）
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
                TabBtn { objectName: "packetFilterResultTab"; text: qsTr("结果") }
                TabBtn { objectName: "packetFilterLogTab"; text: qsTr("日志") }
            }
            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: bottomTabs.currentIndex
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    ListView {
                        id: filtResultView
                        objectName: "packetFilterResultListView"
                        anchors.fill: parent
                        clip: true
                        model: root.results
                        spacing: 2
                        ScrollBar.vertical: ScrollBar {
                            parent: filtResultView.parent
                            anchors.top: filtResultView.top
                            anchors.bottom: filtResultView.bottom
                            anchors.left: filtResultView.right
                            width: 8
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
                                    font.pixelSize: 11
                                    color: root.themeManager.textPrimary
                                    ToolTip.text: (modelData.sourcePath || "") + " → " + (modelData.outputPath || "")
                                        + "\n" + qsTr("共 %1 包 / 保留 %2 包 / 有信号 %3 包")
                                            .arg(Number(modelData.total || 0))
                                            .arg(Number(modelData.kept || 0))
                                            .arg(Number(modelData.withSignal || 0))
                                        + ((modelData.note || "") !== "" ? "\n" + modelData.note : "")
                                    ToolTip.visible: filtResHover.hovered
                                    ToolTip.delay: 500
                                    HoverHandler { id: filtResHover }
                                }
                                Label {
                                    text: modelData.status || ""
                                    font.pixelSize: 11
                                    color: root.statusColor(modelData.status)
                                    Layout.preferredWidth: 48
                                    horizontalAlignment: Text.AlignRight
                                }
                            }
                        }
                        Label {
                            anchors.centerIn: parent
                            text: root.resultsTotal !== "" ? root.resultsTotal : qsTr("暂无结果")
                            color: root.resultsTotal !== "" ? root.themeManager.textSecondary : root.themeManager.textDisabled
                            font.pixelSize: 11
                            visible: filtResultView.count === 0
                        }
                    }
                }
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    ListView {
                        id: filtLogView
                        objectName: "packetFilterLogView"
                        anchors.fill: parent
                        clip: true
                        model: root.logModel
                        spacing: 0
                        ScrollBar.vertical: ScrollBar {
                            parent: filtLogView.parent
                            anchors.top: filtLogView.top
                            anchors.bottom: filtLogView.bottom
                            anchors.left: filtLogView.right
                            width: 8
                            policy: ScrollBar.AsNeeded
                        }
                        delegate: Label {
                            required property var model
                            width: ListView.view.width
                            text: (model.time ? model.time + " " : "") + (model.text || "")
                            font.pixelSize: 11
                            font.family: root.themeManager.monoFont
                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            color: {
                                if (model.level === 1) return root.themeManager.success
                                if (model.level === 2) return root.themeManager.warning
                                if (model.level === 3) return root.themeManager.error
                                return root.themeManager.textPrimary
                            }
                        }
                        Label {
                            anchors.centerIn: parent
                            text: qsTr("暂无日志")
                            color: root.themeManager.textDisabled
                            font.pixelSize: 11
                            visible: filtLogView.count === 0
                        }
                    }
                }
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
            const last = root.savedDialogFolder()
            if (last !== "") currentFolder = last
        }
        onAccepted: {
            let paths = []
            for (const f of selectedFiles) paths.push(String(f))
            root.addPathsWithGate(paths)
            if (selectedFiles.length > 0) {
                AppConfig.setLastDialogDir("packet", String(selectedFiles[0]))
                AppConfig.saveDefault()
            }
        }
    }
    FolderDialog {
        id: outFolderDialog
        objectName: "packetFilterOutFolderDialog"
        title: qsTr("选择输出目录")
        onAccepted: { outDirField.text = AppConfig.fromFileUrl(String(selectedFolder)) }
    }
    Dialog {
        id: errorDialog
        objectName: "packetFilterErrorDialog"
        title: qsTr("过滤参数有误")
        modal: true
        x: Math.max(0, (parent.width - width) / 2)
        y: Math.max(0, (parent.height - height) / 2)
        width: 440
        standardButtons: Dialog.Ok
        contentItem: Loader {
            anchors.fill: parent
            sourceComponent: Label {
                objectName: "packetFilterErrorLabel"
                width: parent.width
                wrapMode: Text.WordWrap
                color: root.themeManager.textPrimary
                text: root.errorText
            }
        }
    }

    Component.onCompleted: {
        if (outDirField.text === "") {
            try {
                const d = AppConfig.workDir + "/过滤"
                if (d && d.length > 0) outDirField.text = d
            } catch (e) {}
        }
        root.refreshInputSuffix()
        root.refreshEnabledCount()
        root.requestEstimateSoon()
    }
    onFileModelChanged: {
        root.refreshInputSuffix()
        root.refreshEnabledCount()
        root.requestEstimateSoon()
    }
}
