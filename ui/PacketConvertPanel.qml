pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import WifiCracker

// 握手包格式转换面板（PLAN-PACKET-TOOL §4–§5.2）。
// 输入免选（后缀主规则自动推导）+ 同批单格式门禁 + 输出五复选动态矩阵 + 有损三处明示。
// 自带 PacketFileListModel（fileModel）+ LogListModel（logModel）+ PacketToolRunner（runner 由页壳注入）。
ColumnLayout {
    id: root
    objectName: "packetConvertPanel"
    required property var themeManager
    property var fileModel: PacketFileListModel {}
    property var logModel: LogListModel {}
    property var runner

    property bool running: false
    property int percent: 0
    property string statusText: qsTr("就绪")
    property string estimateText: qsTr("添加抓包/哈希文件后显示预计规模")
    property var results: []
    property string resultsTotal: ""

    // 输入格式（capture::CaptureFormat 数值：1=pcap 2=pcapng 3=cap 4=hc22000 5=hccapx；-1=无输入）
    property int inputFormat: -1
    property string inputSuffix: ""
    property var targetChecked: [false, false, false, false, false]
    property real colWidthSize: 90

    signal settingsChanged()

    onTargetCheckedChanged: settingsChanged()

    function collectSettings() {
        return {
            "outDir": outDirField.text,
            "targetChecked": root.targetChecked
        }
    }

    function applySettings(cfg) {
        if (!cfg) return
        if (cfg.outDir !== undefined && cfg.outDir.length > 0)
            outDirField.text = cfg.outDir
        if (cfg.targetChecked !== undefined && Array.isArray(cfg.targetChecked)) {
            root.targetChecked = cfg.targetChecked
            root.targetCheckedChanged()
            root.refreshEnabledCount()
            root.requestEstimateSoon()
        }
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

        property real minVal: 50
        property real maxVal: 260
        property real defaultVal: 90
        property bool invert: true
        property real currentVal: 90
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
                let p = mapToItem(tableHeaderRect, mouse.x, mouse.y)
                startRootX = p.x
                startWidth = resizer.currentVal
            }

            onPositionChanged: mouse => {
                if (pressed) {
                    let p = mapToItem(tableHeaderRect, mouse.x, mouse.y)
                    let delta = p.x - startRootX
                    let target = resizer.invert ? (startWidth - delta) : (startWidth + delta)
                    let clamped = Math.max(resizer.minVal, Math.min(resizer.maxVal, target))
                    resizer.valueChanged(clamped)
                }
            }

            onDoubleClicked: resizer.resetDefault()
        }
    }

    property string errorText: ""
    property int fileOpenRequests: 0
    property int folderOpenRequests: 0
    property int outFolderOpenRequests: 0
    // 已勾选文件数（Start 门禁锚点：只看勾选，不看列表总数，经 selectionChanged 刷新）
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

    function targetCount() {
        let n = 0
        for (let i = 0; i < 5; ++i)
            if (root.targetChecked[i])
                ++n
        return n
    }
    function targetList() {
        let a = []
        for (let i = 0; i < 5; ++i)
            if (root.targetChecked[i])
                a.push(i)
        return a
    }
    function targetLabel(t) {
        return ["pcap", "pcapng", "cap", "hc22000", "hccapx"][t]
    }
    function targetAllowed(t) {
        if (root.inputFormat < 0 || !root.runner || !root.runner.convertAllowed)
            return false
        try {
            return root.runner.convertAllowed(root.inputFormat, t)
        } catch (e) { return false }
    }
    function targetLossy(t) {
        if (root.inputFormat < 0 || !root.runner || !root.runner.convertLossy)
            return false
        try {
            return root.runner.convertLossy(root.inputFormat, t)
        } catch (e) { return false }
    }
    function targetNote(t) {
        if (root.inputFormat < 0 || !root.runner || !root.runner.lossyNote)
            return ""
        try {
            return String(root.runner.lossyNote(root.inputFormat, t) || "")
        } catch (e) { return "" }
    }
    function estimateIsLossy() {
        return root.estimateText.indexOf("有损") >= 0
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
        if (root._estimateScheduled)
            return
        root._estimateScheduled = true
        Qt.callLater(root.doRequestEstimate)
    }
    function doRequestEstimate() {
        root._estimateScheduled = false
        if (!root.runner || !root.runner.requestEstimate)
            return
        try {
            root.runner.requestEstimate(root.collectParams())
        } catch (e) {}
    }
    Connections {
        target: root.fileModel ?? null
        ignoreUnknownSignals: true
        enabled: root.fileModel !== undefined && root.fileModel !== null
        function onSelectionChanged() {
            root.refreshInputFormat()
            root.refreshEnabledCount()
            root.requestEstimateSoon()
        }
    }

    function onResultsReady(rows) {
        // 只收转换/过滤运行结果（inspect 包行带 bssid，不归本页）
        if (rows && rows.length > 0 && rows[0].bssid !== undefined)
            return
        root.results = rows || []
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
            ? qsTr("合计：完成 %1 / %2 个输出 · 共 %3 包/行 / 写出 %4 包/行 / 有信号 %5 包")
                .arg(done).arg(root.results.length).arg(totalSum).arg(keptSum).arg(sigSum)
            : ""
    }
    function onEstimateReady(text) {
        // inspect 聚合条含"共 N 包 /"，不是转换预估，不收
        if (String(text || "").indexOf("共 ") === 0 && String(text || "").indexOf("包") >= 0
                && String(text || "").indexOf("输入") < 0)
            return
        root.estimateText = text
    }
    function showError(msg) {
        root.errorText = msg
        errorDialog.open()
    }
    function statusColor(st) {
        if (st === undefined || st === null) return root.themeManager.textSecondary
        const s = String(st)
        if (s === "完成") return root.themeManager.success
        if (s === "失败") return root.themeManager.error
        if (s.indexOf("取消") >= 0 || s.indexOf("跳过") >= 0) return root.themeManager.warning
        return root.themeManager.textSecondary
    }
    function baseName(p) {
        return String(p || "").split(/[\\/]/).pop()
    }

    // ── 输入格式推导 + 单格式门禁（PLAN §5.1）──
    function suffixOf(p) {
        const s = String(p || "")
        const i = s.lastIndexOf(".")
        if (i < 0) return ""
        return s.slice(i + 1).toLowerCase()
    }
    function refreshInputFormat() {
        if (!root.fileModel)
            return
        let files = []
        try { files = root.fileModel.allFiles() } catch (e) {}
        if (files.length === 0) {
            root.inputFormat = -1
            root.inputSuffix = ""
        } else {
            root.inputSuffix = root.suffixOf(files[0])
            let fmt = -1
            try { fmt = root.runner ? root.runner.detectFormat(files[0]) : -1 } catch (e) {}
            root.inputFormat = fmt
        }
        // 输入切换：禁用的输出自动取消勾选并记日志（PLAN §4.1）
        let changed = false
        let cur = root.targetChecked.slice()
        for (let t = 0; t < 5; ++t) {
            if (cur[t] && !root.targetAllowed(t)) {
                cur[t] = false
                changed = true
            }
        }
        if (changed) {
            root.targetChecked = cur
            if (root.logModel && root.logModel.append)
                root.logModel.append(qsTr("[信息] 输入格式变化，不支持的输出已自动取消勾选"), 0)
        }
        root.targetCheckedChanged()
    }
    function gatePaths(paths) {
        // 返回 {ok:[], rejected:[]}；QML 先拦，引擎再拦一次
        let cur = ""
        try { cur = root.fileModel ? String(root.fileModel.suffixKey() || "") : "" } catch (e) {}
        if (cur === "" && root.inputSuffix !== "")
            cur = root.inputSuffix
        let first = cur
        let ok = []
        let bad = []
        for (const p of paths) {
            const s = root.suffixOf(p)
            if (first === "")
                first = s
            if (s === "" || s !== first)
                bad.push(p)
            else
                ok.push(p)
        }
        // 空列表首批内部混格式 → 整批拒绝
        if (cur === "" && bad.length > 0)
            return { ok: [], rejected: paths.slice(), mixed: true }
        return { ok: ok, rejected: bad, mixed: false }
    }
    function addPathsWithGate(paths) {
        if (!paths || paths.length === 0)
            return
        let exp = paths
        try {
            if (root.fileModel && typeof root.fileModel.expandDirectories === "function") {
                exp = root.fileModel.expandDirectories(paths)
            }
        } catch (e) {}
        if (!exp || exp.length === 0) {
            root.showError(qsTr("未找到有效的抓包或哈希文件 (.pcap/.cap/.pcapng/.hccapx/.hc22000)"))
            return
        }
        const g = root.gatePaths(exp)
        if (g.ok.length > 0 && root.fileModel && root.fileModel.addFiles) {
            try { root.fileModel.addFiles(g.ok) } catch (e) {}
        }
        if (g.rejected.length > 0) {
            let cur = ""
            try { cur = root.fileModel ? String(root.fileModel.suffixKey() || "") : "" } catch (e) {}
            if (g.mixed)
                root.showError(qsTr("一次只能加入同一种格式，请分批转换"))
            else
                root.showError(qsTr("当前为 *.%1，如需转换其他格式请先清空").arg(cur))
        }
    }
    function fileFilters() {
        if (root.inputSuffix !== "") {
            const s = "*." + root.inputSuffix
            return [qsTr("当前格式 (%1)").arg(s), s]
        }
        return [qsTr("抓包/哈希文件 (*.pcap *.pcapng *.cap *.hc22000 *.hccapx)"),
                qsTr("抓包文件 (*.pcap *.pcapng *.cap)"),
                qsTr("哈希文件 (*.hc22000 *.hccapx)")]
    }
    function savedDialogFolder() {
        try {
            const last = AppConfig.lastDialogDir("packet")
            if (last && last.length > 0)
                return last
        } catch (e) {}
        return ""
    }
    function openFileDialog() {
        root.fileOpenRequests++
        const last = root.savedDialogFolder()
        if (last !== "")
            fileDialog.currentFolder = last
        fileDialog.open()
    }
    function openFolderDialog() {
        root.folderOpenRequests++
        const last = root.savedDialogFolder()
        if (last !== "")
            folderDialog.currentFolder = last
        folderDialog.open()
    }
    function openOutFolderDialog() {
        root.outFolderOpenRequests++
        outFolderDialog.open()
    }

    function collectParams() {
        return {
            tool: "convert",
            sourcePaths: root.fileModel ? root.fileModel.enabledFiles() : [],
            targetPaths: root.fileModel ? root.fileModel.enabledFiles() : [],
            outputDir: outDirField.text,
            targets: root.targetList()
        }
    }
    function validate() {
        const files = root.fileModel ? root.fileModel.enabledFiles() : []
        if (files.length === 0)
            return qsTr("请先添加输入文件")
        if (root.targetCount() === 0)
            return qsTr("至少选择一种输出格式")
        if (outDirField.text.trim() === "")
            return qsTr("输出目录不能为空")
        return ""
    }
    function startConvert() {
        const err = root.validate()
        if (err !== "") {
            root.showError(err)
            return
        }
        if (!root.runner || !root.runner.startConvertFromMap) {
            root.showError(qsTr("执行器未就绪"))
            return
        }
        root.results = []
        root.resultsTotal = ""
        root.running = true
        root.statusText = qsTr("准备中")
        root.percent = 0
        const rej = root.runner.startConvertFromMap(root.collectParams())
        if (rej !== undefined && rej !== null && String(rej).length > 0) {
            root.running = false
            root.showError(String(rej))
        }
    }
    function stopConvert() {
        if (root.runner && root.runner.cancel)
            root.runner.cancel()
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

    // ── 首行：标题 + 当前格式 ──
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Label {
            objectName: "packetConvertTitleLabel"
            text: qsTr("格式转换")
            font.pixelSize: root.themeManager.fontSize(16)
            font.bold: true
            color: root.themeManager.textPrimary
        }
        Label {
            objectName: "packetConvertFormatLabel"
            text: root.inputSuffix === ""
                ? qsTr("请先添加同一种格式的输入文件")
                : qsTr("当前格式：*.%1").arg(root.inputSuffix)
            font.pixelSize: root.themeManager.fontSize(12)
            color: root.themeManager.textSecondary
            elide: Text.ElideRight
            Layout.fillWidth: true
        }
    }

    Label {
        objectName: "packetConvertHelpLabel"
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        font.pixelSize: root.themeManager.fontSize(12)
        color: root.themeManager.textSecondary
        text: qsTr("输入类型不用选（按后缀自动识别）；一次只能转换同一种格式，可一次勾选多种输出（每源 × 每输出一份结果）。哈希无链路层帧，不可还原 pcap/pcapng，请用 cap。")
    }

    // ── 中部：左列输入列表 + 右列输出选项/结果/日志 ──
    SplitView {
        Layout.fillWidth: true
        Layout.fillHeight: true
        orientation: Qt.Horizontal
        spacing: 0

        handle: Item {
            implicitWidth: 8
        }

        SectionCard {
            objectName: "packetConvertListCard"
            SplitView.fillWidth: true
            SplitView.minimumWidth: 320
            SplitView.fillHeight: true
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8
                // 工具条：固定 26 高（对照 DictFileList.toolbar）
                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 26
                    Layout.maximumHeight: 26
                    Layout.minimumHeight: 26
                    spacing: 4
                    Label {
                        text: qsTr("输入列表")
                        font.bold: true
                        font.pixelSize: root.themeManager.fontSize(14)
                        color: root.themeManager.textPrimary
                    }
                    Item { Layout.fillWidth: true }
                    ModernButton {
                        objectName: "packetConvertAddFileButton"
                        themeManager: root.themeManager
                        variant: "outline"
                        text: qsTr("+ 文件")
                        Layout.fillHeight: true
                        enabled: !root.running
                        ToolTip.text: qsTr("添加抓包/哈希文件")
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        onClicked: root.openFileDialog()
                    }
                    ModernButton {
                        objectName: "packetConvertAddDirButton"
                        themeManager: root.themeManager
                        variant: "outline"
                        text: qsTr("+ 目录")
                        Layout.fillHeight: true
                        enabled: !root.running
                        ToolTip.text: qsTr("添加包含抓包/哈希文件的目录")
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        onClicked: root.openFolderDialog()
                    }
                    ModernButton {
                        objectName: "packetConvertClearButton"
                        themeManager: root.themeManager
                        variant: "clear"
                        text: qsTr("清空")
                        Layout.fillHeight: true
                        enabled: !root.running && convertListView.count > 0
                        ToolTip.text: qsTr("清空本列表")
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        onClicked: root.fileModel.clear()
                    }
                }
                // 表头：固定在列表上方，不随内容滚动（包过滤风格，支持列宽调节）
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
                                checked: root.fileModel ? root.fileModel.allEnabled : false
                                enabled: !root.running && convertListView.count > 0
                                onToggled: {
                                    if (root.fileModel && typeof root.fileModel.selectAll === "function")
                                        root.fileModel.selectAll(checked)
                                }
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("全选 / 全不选抓包文件")
                            }
                        }

                        // 文件列
                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 0
                                anchors.rightMargin: 6

                                Label {
                                    Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                                    text: qsTr("文件")
                                    font.bold: false
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    font.weight: Font.Medium
                                    color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                                }
                            }

                            HeaderResizer {
                                invert: true
                                minVal: 50
                                maxVal: 260
                                defaultVal: 90
                                currentVal: root.colWidthSize
                                onValueChanged: val => root.colWidthSize = val
                                onResetDefault: root.colWidthSize = 90
                            }
                        }

                        // 大小列
                        Item {
                            Layout.preferredWidth: root.colWidthSize
                            Layout.minimumWidth: root.colWidthSize
                            Layout.maximumWidth: root.colWidthSize
                            Layout.fillHeight: true
                            clip: true

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 4
                                anchors.rightMargin: 0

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
                        }

                        // 操作列占位
                        Item {
                            Layout.preferredWidth: 24
                            Layout.fillHeight: true
                        }
                    }
                }
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    ListView {
                        id: convertListView
                        objectName: "packetConvertListView"
                        anchors.fill: parent
                        anchors.margins: 1
                        anchors.rightMargin: 12
                        clip: true
                        spacing: 2
                        model: root.fileModel
                        ScrollBar.vertical: ScrollBar {
                            parent: convertListView.parent
                            anchors.top: convertListView.top
                            anchors.bottom: convertListView.bottom
                            anchors.left: convertListView.right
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
                                for (const url of drop.urls)
                                    paths.push(String(url))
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
                            HoverHandler { id: convRowHover }
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                spacing: 8
                                ModernCheck {
                                    objectName: "packetConvertRowCheck"
                                    themeManager: root.themeManager
                                    checked: model.enabled
                                    enabled: !root.running
                                    onCheckedChanged: root.fileModel.setEnabled(index, checked)
                                }
                                Label {
                                    text: model.fileName
                                    Layout.fillWidth: true
                                    elide: Text.ElideMiddle
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    color: root.themeManager.textPrimary
                                    ToolTip.text: model.filePath
                                    ToolTip.visible: convNameHover.hovered
                                    ToolTip.delay: 500
                                    HoverHandler { id: convNameHover }
                                }
                                Label {
                                    text: {
                                        const s = model.fileSize
                                        if (s === undefined || s === null) return ""
                                        if (s < 1024) return qsTr("%1 B").arg(s)
                                        const kb = s / 1024
                                        if (kb < 1024) return kb.toFixed(1) + " KB"
                                        const mb = kb / 1024
                                        if (mb < 1024) return mb.toFixed(1) + " MB"
                                        return (mb / 1024).toFixed(1) + " GB"
                                    }
                                    Layout.preferredWidth: root.colWidthSize
                                    Layout.minimumWidth: root.colWidthSize
                                    Layout.maximumWidth: root.colWidthSize
                                    horizontalAlignment: Text.AlignRight
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    color: root.themeManager.textSecondary
                                    elide: Text.ElideRight
                                }
                                Item {
                                    Layout.preferredWidth: 24
                                    Layout.preferredHeight: 24
                                    Layout.alignment: Qt.AlignVCenter
                                    Button {
                                        anchors.fill: parent
                                        objectName: "packetConvertRowDeleteButton"
                                        visible: convRowHover.hovered
                                        enabled: !root.running
                                        flat: true
                                        padding: 0
                                        text: "✕"
                                        font.pixelSize: root.themeManager.fontSize(11)
                                        palette.buttonText: root.themeManager.error
                                        ToolTip.text: qsTr("删除此项")
                                        ToolTip.visible: hovered
                                        ToolTip.delay: 400
                                        onClicked: root.fileModel.removeAt(index)
                                    }
                                }
                            }
                        }
                        Label {
                            anchors.centerIn: parent
                            text: qsTr("尚未添加抓包/哈希文件（可拖拽文件/目录，或点击 +文件/+目录）")
                            color: root.themeManager.textDisabled
                            font.pixelSize: root.themeManager.fontSize(11)
                            visible: convertListView.count === 0
                        }
                    }
                }
            }
        }

        SectionCard {
            objectName: "packetConvertResultCard"
            SplitView.preferredWidth: 360
            SplitView.minimumWidth: 280
            SplitView.maximumWidth: 650
            SplitView.fillHeight: true
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8

                TabBar {
                    id: rightTabBar
                    objectName: "packetConvertTabBar"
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
                    // （对照 DedupPanel 右列 TabBtn；右列卡片底色就是 surfaceAlt，
                    // 选中胶囊用更深的 surfaceHover，保证选中态看得出来）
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
                                if (tabBtn.checked) return root.themeManager.isDark ? Qt.lighter(root.themeManager.accent, 1.25) : root.themeManager.accent
                                if (tabBtn.hovered) return root.themeManager.textPrimary
                                return root.themeManager.textSecondary
                            }
                        }
                        background: Rectangle {
                            radius: root.themeManager.radiusMedium
                            color: {
                                if (tabBtn.checked) return tabBtn.down ? (root.themeManager.isDark ? Qt.rgba(1, 1, 1, 0.12) : "#EAEAEA") : (root.themeManager.isDark ? Qt.rgba(1, 1, 1, 0.07) : "#FFFFFF")
                                if (tabBtn.down) return root.themeManager.surfaceHover
                                if (tabBtn.hovered) return Qt.rgba(root.themeManager.textPrimary.r,
                                root.themeManager.textPrimary.g,
                                root.themeManager.textPrimary.b, 0.06)
                                return "transparent"
                            }
                        }
                    }
                    TabBtn {
                        objectName: "packetConvertOptTab"
                        text: qsTr("选项")
                    }
                    TabBtn {
                        objectName: "packetConvertResultTab"
                        text: qsTr("结果")
                    }
                    TabBtn {
                        objectName: "packetConvertLogTab"
                        text: qsTr("日志")
                    }
                }
                StackLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    currentIndex: rightTabBar.currentIndex

                    // ── 选项页：五个输出复选 + 有损副标题 ──
                    Flickable {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        contentHeight: optCol.implicitHeight
                        contentWidth: width
                        clip: true
                        ColumnLayout {
                            id: optCol
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            spacing: 10
                            OptGroup {
                                objectName: "packetConvertTargetsGroup"
                                Layout.fillWidth: true
                                OptionRow {
                                    help: root.targetNote(0) !== "" ? root.targetNote(0)
                                        : qsTr("输出 pcap（libpcap 容器）。")
                                    Layout.fillWidth: true
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        ModernCheck {
                                            objectName: "packetConvertOutPcapCheck"
                                            themeManager: root.themeManager
                                            text: qsTr("输出 pcap")
                                            checked: root.targetChecked[0]
                                            enabled: !root.running && root.targetAllowed(0)
                                            onCheckedChanged: {
                                                let c = root.targetChecked.slice()
                                                c[0] = checked
                                                root.targetChecked = c
                                                root.requestEstimateSoon()
                                            }
                                        }
                                        Rectangle {
                                            id: noteBoxPcap
                                            visible: root.inputFormat >= 0 && root.targetAllowed(0)
                                                && root.targetNote(0) !== ""
                                            Layout.leftMargin: 24
                                            Layout.fillWidth: true
                                            implicitHeight: noteLayoutPcap.implicitHeight + 6
                                            radius: root.themeManager.radiusSmall
                                            color: root.targetLossy(0)
                                                ? Qt.rgba(root.themeManager.warning.r, root.themeManager.warning.g, root.themeManager.warning.b, 0.10)
                                                : Qt.rgba(root.themeManager.info.r, root.themeManager.info.g, root.themeManager.info.b, 0.08)

                                            RowLayout {
                                                id: noteLayoutPcap
                                                anchors.fill: parent
                                                anchors.leftMargin: 6
                                                anchors.rightMargin: 6
                                                spacing: 4
                                                Text {
                                                    text: root.targetLossy(0) ? "⚠" : "ℹ"
                                                    font.pixelSize: root.themeManager.fontSize(10)
                                                    color: root.targetLossy(0) ? root.themeManager.warning : root.themeManager.info
                                                }
                                                Label {
                                                    objectName: "packetConvertOutPcapNote"
                                                    text: root.targetNote(0)
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    wrapMode: Text.WordWrap
                                                    Layout.fillWidth: true
                                                    color: root.targetLossy(0) ? root.themeManager.warning : root.themeManager.textSecondary
                                                }
                                            }
                                        }
                                    }
                                }
                                OptionRow {
                                    help: root.targetNote(1) !== "" ? root.targetNote(1)
                                        : qsTr("输出 pcapng。")
                                    Layout.fillWidth: true
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        ModernCheck {
                                            objectName: "packetConvertOutPcapngCheck"
                                            themeManager: root.themeManager
                                            text: qsTr("输出 pcapng")
                                            checked: root.targetChecked[1]
                                            enabled: !root.running && root.targetAllowed(1)
                                            onCheckedChanged: {
                                                let c = root.targetChecked.slice()
                                                c[1] = checked
                                                root.targetChecked = c
                                                root.requestEstimateSoon()
                                            }
                                        }
                                        Rectangle {
                                            id: noteBoxPcapng
                                            visible: root.inputFormat >= 0 && root.targetAllowed(1)
                                                && root.targetNote(1) !== ""
                                            Layout.leftMargin: 24
                                            Layout.fillWidth: true
                                            implicitHeight: noteLayoutPcapng.implicitHeight + 6
                                            radius: root.themeManager.radiusSmall
                                            color: root.targetLossy(1)
                                                ? Qt.rgba(root.themeManager.warning.r, root.themeManager.warning.g, root.themeManager.warning.b, 0.10)
                                                : Qt.rgba(root.themeManager.info.r, root.themeManager.info.g, root.themeManager.info.b, 0.08)

                                            RowLayout {
                                                id: noteLayoutPcapng
                                                anchors.fill: parent
                                                anchors.leftMargin: 6
                                                anchors.rightMargin: 6
                                                spacing: 4
                                                Text {
                                                    text: root.targetLossy(1) ? "⚠" : "ℹ"
                                                    font.pixelSize: root.themeManager.fontSize(10)
                                                    color: root.targetLossy(1) ? root.themeManager.warning : root.themeManager.info
                                                }
                                                Label {
                                                    objectName: "packetConvertOutPcapngNote"
                                                    text: root.targetNote(1)
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    wrapMode: Text.WordWrap
                                                    Layout.fillWidth: true
                                                    color: root.targetLossy(1) ? root.themeManager.warning : root.themeManager.textSecondary
                                                }
                                            }
                                        }
                                    }
                                }
                                OptionRow {
                                    help: root.targetNote(2) !== "" ? root.targetNote(2)
                                        : qsTr("输出 cap（与 pcap 同容器，仅后缀不同）。")
                                    Layout.fillWidth: true
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        ModernCheck {
                                            objectName: "packetConvertOutCapCheck"
                                            themeManager: root.themeManager
                                            text: qsTr("输出 cap")
                                            checked: root.targetChecked[2]
                                            enabled: !root.running && root.targetAllowed(2)
                                            onCheckedChanged: {
                                                let c = root.targetChecked.slice()
                                                c[2] = checked
                                                root.targetChecked = c
                                                root.requestEstimateSoon()
                                            }
                                        }
                                        Rectangle {
                                            id: noteBoxCap
                                            visible: root.inputFormat >= 0 && root.targetAllowed(2)
                                                && root.targetNote(2) !== ""
                                            Layout.leftMargin: 24
                                            Layout.fillWidth: true
                                            implicitHeight: noteLayoutCap.implicitHeight + 6
                                            radius: root.themeManager.radiusSmall
                                            color: root.targetLossy(2)
                                                ? Qt.rgba(root.themeManager.warning.r, root.themeManager.warning.g, root.themeManager.warning.b, 0.10)
                                                : Qt.rgba(root.themeManager.info.r, root.themeManager.info.g, root.themeManager.info.b, 0.08)

                                            RowLayout {
                                                id: noteLayoutCap
                                                anchors.fill: parent
                                                anchors.leftMargin: 6
                                                anchors.rightMargin: 6
                                                spacing: 4
                                                Text {
                                                    text: root.targetLossy(2) ? "⚠" : "ℹ"
                                                    font.pixelSize: root.themeManager.fontSize(10)
                                                    color: root.targetLossy(2) ? root.themeManager.warning : root.themeManager.info
                                                }
                                                Label {
                                                    objectName: "packetConvertOutCapNote"
                                                    text: root.targetNote(2)
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    wrapMode: Text.WordWrap
                                                    Layout.fillWidth: true
                                                    color: root.targetLossy(2) ? root.themeManager.warning : root.themeManager.textSecondary
                                                }
                                            }
                                        }
                                    }
                                }
                                OptionRow {
                                    help: root.targetNote(3) !== "" ? root.targetNote(3)
                                        : qsTr("输出 hc22000（hashcat 可跑哈希）。")
                                    Layout.fillWidth: true
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        ModernCheck {
                                            objectName: "packetConvertOutHc22000Check"
                                            themeManager: root.themeManager
                                            text: qsTr("输出 hc22000")
                                            checked: root.targetChecked[3]
                                            enabled: !root.running && root.targetAllowed(3)
                                            onCheckedChanged: {
                                                let c = root.targetChecked.slice()
                                                c[3] = checked
                                                root.targetChecked = c
                                                root.requestEstimateSoon()
                                            }
                                        }
                                        Rectangle {
                                            id: noteBoxHc22000
                                            visible: root.inputFormat >= 0 && root.targetAllowed(3)
                                                && root.targetNote(3) !== ""
                                            Layout.leftMargin: 24
                                            Layout.fillWidth: true
                                            implicitHeight: noteLayoutHc22000.implicitHeight + 6
                                            radius: root.themeManager.radiusSmall
                                            color: root.targetLossy(3)
                                                ? Qt.rgba(root.themeManager.warning.r, root.themeManager.warning.g, root.themeManager.warning.b, 0.10)
                                                : Qt.rgba(root.themeManager.info.r, root.themeManager.info.g, root.themeManager.info.b, 0.08)

                                            RowLayout {
                                                id: noteLayoutHc22000
                                                anchors.fill: parent
                                                anchors.leftMargin: 6
                                                anchors.rightMargin: 6
                                                spacing: 4
                                                Text {
                                                    text: root.targetLossy(3) ? "⚠" : "ℹ"
                                                    font.pixelSize: root.themeManager.fontSize(10)
                                                    color: root.targetLossy(3) ? root.themeManager.warning : root.themeManager.info
                                                }
                                                Label {
                                                    objectName: "packetConvertOutHc22000Note"
                                                    text: root.targetNote(3)
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    wrapMode: Text.WordWrap
                                                    Layout.fillWidth: true
                                                    color: root.targetLossy(3) ? root.themeManager.warning : root.themeManager.textSecondary
                                                }
                                            }
                                        }
                                    }
                                }
                                OptionRow {
                                    help: root.targetNote(4) !== "" ? root.targetNote(4)
                                        : qsTr("输出 hccapx（已废弃，仅兼容旧工具链）。")
                                    Layout.fillWidth: true
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        ModernCheck {
                                            objectName: "packetConvertOutHccapxCheck"
                                            themeManager: root.themeManager
                                            text: qsTr("输出 hccapx")
                                            checked: root.targetChecked[4]
                                            enabled: !root.running && root.targetAllowed(4)
                                            onCheckedChanged: {
                                                let c = root.targetChecked.slice()
                                                c[4] = checked
                                                root.targetChecked = c
                                                root.requestEstimateSoon()
                                            }
                                        }
                                        Rectangle {
                                            id: noteBoxHccapx
                                            visible: root.inputFormat >= 0 && root.targetAllowed(4)
                                                && root.targetNote(4) !== ""
                                            Layout.leftMargin: 24
                                            Layout.fillWidth: true
                                            implicitHeight: noteLayoutHccapx.implicitHeight + 6
                                            radius: root.themeManager.radiusSmall
                                            color: root.targetLossy(4)
                                                ? Qt.rgba(root.themeManager.warning.r, root.themeManager.warning.g, root.themeManager.warning.b, 0.10)
                                                : Qt.rgba(root.themeManager.info.r, root.themeManager.info.g, root.themeManager.info.b, 0.08)

                                            RowLayout {
                                                id: noteLayoutHccapx
                                                anchors.fill: parent
                                                anchors.leftMargin: 6
                                                anchors.rightMargin: 6
                                                spacing: 4
                                                Text {
                                                    text: root.targetLossy(4) ? "⚠" : "ℹ"
                                                    font.pixelSize: root.themeManager.fontSize(10)
                                                    color: root.targetLossy(4) ? root.themeManager.warning : root.themeManager.info
                                                }
                                                Label {
                                                    objectName: "packetConvertOutHccapxNote"
                                                    text: root.targetNote(4)
                                                    font.pixelSize: root.themeManager.fontSize(11)
                                                    wrapMode: Text.WordWrap
                                                    Layout.fillWidth: true
                                                    color: root.targetLossy(4) ? root.themeManager.warning : root.themeManager.textSecondary
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                            Label {
                                objectName: "packetConvertTargetsHint"
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                font.pixelSize: root.themeManager.fontSize(11)
                                color: root.themeManager.textDisabled
                                text: root.inputSuffix === ""
                                    ? qsTr("请先添加同一种格式的输入文件")
                                    : qsTr("哈希无链路层帧，不可还原 pcap/pcapng，请用 cap。")
                            }
                        }
                    }

                    // ── 结果页 ──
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
                                id: resultView
                                objectName: "packetConvertResultListView"
                                anchors.fill: parent
                                anchors.rightMargin: 12
                                clip: true
                                model: root.results
                                spacing: 2
                                ScrollBar.vertical: ScrollBar {
                                    parent: resultView.parent
                                    anchors.top: resultView.top
                                    anchors.bottom: resultView.bottom
                                    anchors.left: resultView.right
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
                                            text: root.baseName(modelData.sourcePath) + " → "
                                                + root.baseName(modelData.outputPath)
                                            Layout.fillWidth: true
                                            elide: Text.ElideMiddle
                                            font.pixelSize: root.themeManager.fontSize(11)
                                            color: root.themeManager.textPrimary
                                            ToolTip.text: (modelData.sourcePath || "") + " → "
                                                + (modelData.outputPath || "")
                                                + "\n" + qsTr("共 %1 包/行 / 写出 %2 包/行 / 有信号 %3 包")
                                                    .arg(Number(modelData.total || 0))
                                                    .arg(Number(modelData.kept || 0))
                                                    .arg(Number(modelData.withSignal || 0))
                                                + ((modelData.note || "") !== "" ? "\n" + modelData.note : "")
                                            ToolTip.visible: convResHover.hovered
                                            ToolTip.delay: 500
                                            HoverHandler { id: convResHover }
                                        }
                                        Label {
                                            text: modelData.status || ""
                                            font.pixelSize: root.themeManager.fontSize(11)
                                            color: root.statusColor(modelData.status)
                                            Layout.preferredWidth: 48
                                            horizontalAlignment: Text.AlignRight
                                            elide: Text.ElideRight
                                        }
                                    }
                                }
                                Label {
                                    anchors.centerIn: parent
                                    text: qsTr("暂无结果")
                                    color: root.themeManager.textDisabled
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    visible: resultView.count === 0
                                }
                            }
                        }
                        Label {
                            objectName: "packetConvertResultTotalLabel"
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

                    // ── 日志页 ──
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 8
                        Label {
                            text: qsTr("转换日志")
                            font.bold: true
                            font.pixelSize: root.themeManager.fontSize(12)
                            color: root.themeManager.textSecondary
                        }
                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.minimumHeight: 60
                            ListView {
                                id: logView
                                objectName: "packetConvertLogView"
                                anchors.fill: parent
                                anchors.rightMargin: 12
                                clip: true
                                model: root.logModel
                                spacing: 0
                                ScrollBar.vertical: ScrollBar {
                                    parent: logView.parent
                                    anchors.top: logView.top
                                    anchors.bottom: logView.bottom
                                    anchors.left: logView.right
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
                                delegate: Label {
                                    required property var model
                                    width: ListView.view.width
                                    text: (model.time ? model.time + " " : "") + (model.text || "")
                                    font.pixelSize: root.themeManager.fontSize(11)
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
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    visible: logView.count === 0
                                }
                            }
                        }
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
        implicitHeight: progressInner.implicitHeight + 16
        ColumnLayout {
            id: progressInner
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 8
            spacing: 4
            Label {
                objectName: "packetConvertEstimateLabel"
                Layout.fillWidth: true
                text: root.estimateText
                font.pixelSize: root.themeManager.fontSize(11)
                color: root.estimateIsLossy() ? root.themeManager.warning
                                             : root.themeManager.textDisabled
                elide: Text.ElideRight
                ToolTip.text: root.estimateText
                ToolTip.visible: estHover.hovered
                ToolTip.delay: 600
                HoverHandler { id: estHover }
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
                    objectName: "packetConvertStatusLabel"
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
                objectName: "packetConvertOutDirField"
                themeManager: root.themeManager
                Layout.fillWidth: true
                enabled: !root.running
                placeholderText: qsTr("选择转换结果的输出目录")
                ToolTip.text: qsTr("每源 × 每输出一份结果（笛卡尔积展开），默认 工作目录/转换/")
                ToolTip.visible: outHover.hovered
                ToolTip.delay: 600
                HoverHandler { id: outHover }
                onTextChanged: root.settingsChanged()

                DropArea {
                    id: outDropArea
                    objectName: "packetConvertOutDirDropArea"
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
                objectName: "packetConvertBrowseButton"
                themeManager: root.themeManager
                variant: "secondary"
                text: qsTr("浏览")
                enabled: !root.running
                onClicked: root.openOutFolderDialog()
            }
            ModernButton {
                objectName: "packetConvertOpenOutButton"
                themeManager: root.themeManager
                variant: "secondary"
                text: qsTr("打开")
                enabled: !root.running && outDirField.text.length > 0
                onClicked: AppConfig.openFileLocation(outDirField.text)
            }
            ModernButton {
                objectName: "packetConvertStartButton"
                themeManager: root.themeManager
                variant: "primary"
                text: qsTr("开始转换")
                enabled: !root.running && root.targetCount() > 0
                         && root.enabledFileCount > 0
                ToolTip.text: root.targetCount() === 0 ? qsTr("至少选择一种输出格式") : ""
                ToolTip.visible: hovered && root.targetCount() === 0
                ToolTip.delay: 400
                onClicked: root.startConvert()
            }
            ModernButton {
                objectName: "packetConvertStopButton"
                themeManager: root.themeManager
                variant: "danger"
                text: qsTr("停止")
                enabled: root.running
                onClicked: root.stopConvert()
            }
        }
    }

    // ── 对话框 ──
    FileDialog {
        id: fileDialog
        objectName: "packetConvertFileDialog"
        title: qsTr("选择抓包/哈希文件")
        fileMode: FileDialog.OpenFiles
        nameFilters: root.fileFilters()
        Component.onCompleted: {
            const last = root.savedDialogFolder()
            if (last !== "")
                currentFolder = last
        }
        onAccepted: {
            let paths = []
            for (const f of selectedFiles)
                paths.push(String(f))
            root.addPathsWithGate(paths)
            if (selectedFiles.length > 0) {
                AppConfig.setLastDialogDir("packet", String(selectedFiles[0]))
                AppConfig.saveDefault()
            }
        }
    }
    FolderDialog {
        id: folderDialog
        objectName: "packetConvertFolderDialog"
        title: qsTr("选择包含抓包/哈希文件的文件夹")
        Component.onCompleted: {
            const last = root.savedDialogFolder()
            if (last !== "")
                currentFolder = last
        }
        onAccepted: {
            let p = String(selectedFolder || "")
            let paths = [p]
            root.addPathsWithGate(paths)
            if (p !== "") {
                AppConfig.setLastDialogDir("packet", p)
                AppConfig.saveDefault()
            }
        }
    }
    FolderDialog {
        id: outFolderDialog
        objectName: "packetConvertOutFolderDialog"
        title: qsTr("选择输出目录")
        onAccepted: {
            outDirField.text = AppConfig.fromFileUrl(String(selectedFolder))
        }
    }

    Dialog {
        id: errorDialog
        objectName: "packetConvertErrorDialog"
        title: qsTr("转换参数有误")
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
                    objectName: "packetConvertErrorLabel"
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
                const d = AppConfig.workDir + "/转换"
                if (d && d.length > 0)
                    outDirField.text = d
            } catch (e) {}
        }
        root.refreshInputFormat()
        root.refreshEnabledCount()
        root.requestEstimateSoon()
    }
    onFileModelChanged: {
        root.refreshInputFormat()
        root.refreshEnabledCount()
        root.requestEstimateSoon()
    }
}
