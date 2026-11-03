pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import WifiCracker

// 字典过滤面板（PLAN-DICT-TOOLS-PHASE2 §4.3）。
// 左列字典列表 + 右列 DictResultPane（选项/结果预览/日志）；底栏与去重页同构。
ColumnLayout {
    id: root
    objectName: "filterPanel"
    required property var themeManager
    property var fileModel: DictionaryListModel {}
    property var logModel: LogListModel {}
    property var runner

    property bool running: false
    property int percent: 0
    property string statusText: qsTr("就绪")
    property string estimateText: qsTr("添加字典后显示预计规模与自动选型")
    property var results: []
    property string resultsTotal: ""

    // 0=输出目录 1=覆盖原文件；汉字策略 0=不限 1=只保留 2=排除
    property int writeTarget: 0
    property int cjkPolicy: 0
    property bool lengthFilter: false
    property bool recursive: true
    property bool extFilter: true
    property bool autoToUtf8: true

    signal settingsChanged()

    onAutoToUtf8Changed: settingsChanged()
    onWriteTargetChanged: settingsChanged()
    onLengthFilterChanged: settingsChanged()
    onCjkPolicyChanged: settingsChanged()
    onRecursiveChanged: settingsChanged()
    onExtFilterChanged: settingsChanged()

    function collectSettings() {
        return {
            "autoToUtf8": root.autoToUtf8,
            "outDir": outDirField.text,
            "writeTarget": root.writeTarget,
            "lengthFilter": root.lengthFilter,
            "minLen": minSpin.value,
            "maxLen": maxSpin.value,
            "cjkPolicy": root.cjkPolicy,
            "contains": containsField.text,
            "excludes": excludesField.text,
            "recursive": root.recursive,
            "extFilter": root.extFilter
        }
    }

    function applySettings(cfg) {
        if (!cfg) return
        if (cfg.autoToUtf8 !== undefined) root.autoToUtf8 = cfg.autoToUtf8
        if (cfg.outDir !== undefined) outDirField.text = cfg.outDir
        if (cfg.writeTarget !== undefined) root.writeTarget = cfg.writeTarget
        if (cfg.lengthFilter !== undefined) root.lengthFilter = cfg.lengthFilter
        if (cfg.minLen !== undefined) minSpin.value = cfg.minLen
        if (cfg.maxLen !== undefined) maxSpin.value = cfg.maxLen
        if (cfg.cjkPolicy !== undefined) root.cjkPolicy = cfg.cjkPolicy
        if (cfg.contains !== undefined) containsField.text = cfg.contains
        if (cfg.excludes !== undefined) excludesField.text = cfg.excludes
        if (cfg.recursive !== undefined) root.recursive = cfg.recursive
        if (cfg.extFilter !== undefined) root.extFilter = cfg.extFilter
    }

    property string errorText: ""
    property int fileOpenRequests: 0
    property int folderOpenRequests: 0
    property int outFolderOpenRequests: 0

    ButtonGroup { id: writeTargetGroup }

    // ── runner 同步（fake runner 缺信号也不崩） ──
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
        function onSelectionChanged() { root.requestEstimateSoon() }
    }

    function onResultsReady(rows) {
        root.results = rows || []
        let t = 0, k = 0, r = 0
        for (let i = 0; i < root.results.length; ++i) {
            t += Number(root.results[i].total || 0)
            k += Number(root.results[i].kept || 0)
            r += Number(root.results[i].removed || 0)
        }
        root.resultsTotal = root.results.length > 0
            ? qsTr("合计：总行 %1 / 保留 %2 / 剔除 %3").arg(t).arg(k).arg(r)
            : ""
    }
    function onEstimateReady(text) {
        root.estimateText = text
    }
    function showError(msg) {
        root.errorText = msg
        errorDialog.open()
    }
    function savedDialogFolder() {
        try {
            const last = AppConfig.lastDialogDir("dicttool")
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
            tool: "filter",
            targetPaths: root.fileModel ? root.fileModel.enabledPaths() : [],
            outputDir: outDirField.text,
            writeTarget: root.writeTarget,
            lengthFilter: lenCheck.checked,
            minLength: minSpin.value,
            maxLength: maxSpin.value,
            cjkPolicy: cjkCombo.currentIndex,
            containsText: containsField.text,
            excludesText: excludesField.text,
            recursive: root.recursive,
            extensionFilter: root.extFilter,
            autoToUtf8: root.autoToUtf8
        }
    }
    function validate() {
        const ok = root.fileModel ? root.fileModel.enabledPaths() : []
        if (ok.length === 0) {
            const bad = root.fileModel ? root.fileModel.enabledBadEntries() : []
            if (bad.length > 0)
                return qsTr("勾选的字典不可用，请修正路径后重试（%1 个）").arg(bad.length)
            return qsTr("请至少添加并勾选一个字典")
        }
        if (lenCheck.checked && (minSpin.value < 0 || maxSpin.value < 0))
            return qsTr("长度不能为负")
        if (lenCheck.checked && minSpin.value > maxSpin.value)
            return qsTr("最小长度不能大于最大长度")
        if (root.writeTarget === 0 && outDirField.text.trim() === "")
            return qsTr("输出目录不能为空")
        return ""
    }
    function startFilter() {
        const err = root.validate()
        if (err !== "") {
            root.showError(err)
            return
        }
        if (!root.runner || !root.runner.startFilterFromMap) {
            root.showError(qsTr("执行器未就绪"))
            return
        }
        root.results = []
        const rej = root.runner.startFilterFromMap(root.collectParams())
        if (rej !== undefined && rej !== null && String(rej).length > 0) {
            root.showError(String(rej))
            return
        }
        root.running = true
        root.statusText = qsTr("准备中")
        root.percent = 0
    }
    function stopFilter() {
        if (root.runner && root.runner.cancel)
            root.runner.cancel()
    }
    function statusColor(st) {
        if (st === undefined || st === null) return root.themeManager.textSecondary
        const s = String(st)
        if (s.indexOf("取消") >= 0) return root.themeManager.warning
        if (s.indexOf("失败") >= 0 || s.indexOf("错误") >= 0) return root.themeManager.error
        if (root.writeTarget === 1) return root.themeManager.info
        return root.themeManager.success
    }

    spacing: 8

    component SectionCard: Rectangle {
        radius: root.themeManager.radiusLarge
        color: root.themeManager.surfaceAlt
        border.width: 0
    }
    component SectionSubTitle: Label {
        font.bold: true
        font.pixelSize: root.themeManager.fontSize(12)
        color: root.themeManager.textSecondary
    }
    component OptGroup: Rectangle {
        radius: root.themeManager.radiusMedium
        // 选项组底：surfaceHover 半透明，与 SectionCard 只拉开一点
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

    // ── 首行：标题 ──
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Label {
            objectName: "filterTitleLabel"
            text: qsTr("字典过滤")
            font.pixelSize: root.themeManager.fontSize(16)
            font.bold: true
            color: root.themeManager.textPrimary
        }
    }

    // ── 功能说明 ──
    Label {
        objectName: "filterHelpLabel"
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        font.pixelSize: root.themeManager.fontSize(12)
        color: root.themeManager.textSecondary
        text: qsTr("字典过滤：按长度 / 汉字 / 包含 / 排除文本筛选行。不去重、行序不变（结果是源文件的子序列）；四个条件全关等价于按行复制（换行统一为 LF）。覆盖原文件模式经临时文件原子替换，失败不留半截文件。")
    }

    // ── 中部：左列列表 + 右列选项 ──
    SplitView {
        Layout.fillWidth: true
        Layout.fillHeight: true
        orientation: Qt.Horizontal
        spacing: 0

        handle: Item {
            implicitWidth: 8
        }

        SectionCard {
            objectName: "filterListCard"
            SplitView.fillWidth: true
            SplitView.minimumWidth: 320
            SplitView.fillHeight: true
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8
                DictFileList {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    themeManager: root.themeManager
                    model: root.fileModel
                    title: qsTr("字典列表")
                    namePrefix: "filter"
                    emptyHint: qsTr("尚未添加字典文件或目录")
                    running: root.running
                    onAddFile: root.openFileDialog()
                    onAddDir: root.openFolderDialog()
                    onClearAll: root.fileModel.clear()
                    onRemoveAt: (idx) => root.fileModel.removeAt(idx)
                }
            }
        }

        SectionCard {
            SplitView.preferredWidth: 330
            SplitView.minimumWidth: 280
            SplitView.maximumWidth: 650
            SplitView.fillHeight: true
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8
                DictResultPane {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    themeManager: root.themeManager
                    namePrefix: "filter"
                    resultNoteObjectName: "filterResultNoteLabel"
                    results: root.results
                    resultsTotal: root.resultsTotal
                    logModel: root.logModel
                    statusColorFn: function (st) { return root.statusColor(st) }
                    resultTitleText: qsTr("结果摘要")
                    logTitleText: qsTr("过滤日志")

                    OptGroup {
                        objectName: "filterLenGroup"
                        Layout.fillWidth: true
                        OptionRow {
                            help: qsTr("启用长度过滤：只保留字符数在最小~最大之间（含端点）的行；关闭则不过滤长度。长度按 UTF-8 字符数计，非法字节按 1 个字符计。")
                            Layout.fillWidth: true
                            ModernCheck {
                                id: lenCheck
                                objectName: "filterLenCheck"
                                themeManager: root.themeManager
                                text: qsTr("启用长度过滤")
                                checked: root.lengthFilter
                                enabled: !root.running
                                onCheckedChanged: {
                                    if (checked !== root.lengthFilter)
                                        root.lengthFilter = checked
                                    root.requestEstimateSoon()
                                }
                            }
                        }
                        OptionRow {
                            help: qsTr("最小 / 最大长度：字符数区间含端点；最小大于最大时点开始会报错（最小长度不能大于最大长度）。")
                            Layout.fillWidth: true
                            Label {
                                text: qsTr("最小")
                                color: root.themeManager.textSecondary
                                font.pixelSize: root.themeManager.fontSize(13)
                            }
                            ModernSpinBox {
                                id: minSpin
                                objectName: "filterMinSpin"
                                themeManager: root.themeManager
                                from: 0
                                to: 65536
                                value: 0
                                editable: true
                                enabled: !root.running && root.lengthFilter
                                Layout.preferredWidth: 90
                                onValueChanged: {
                                    root.requestEstimateSoon()
                                    root.settingsChanged()
                                }
                            }
                            Label {
                                text: qsTr("最大")
                                color: root.themeManager.textSecondary
                                font.pixelSize: root.themeManager.fontSize(13)
                            }
                            ModernSpinBox {
                                id: maxSpin
                                objectName: "filterMaxSpin"
                                themeManager: root.themeManager
                                from: 0
                                to: 65536
                                value: 20
                                editable: true
                                enabled: !root.running && root.lengthFilter
                                Layout.preferredWidth: 90
                                onValueChanged: {
                                    root.requestEstimateSoon()
                                    root.settingsChanged()
                                }
                            }
                        }
                    }

                    OptGroup {
                        objectName: "filterCjkGroup"
                        Layout.fillWidth: true
                        OptionRow {
                            help: qsTr("汉字条件：不限不过滤；只保留含汉字的行；排除含汉字的行。汉字指常用汉字区间的码点，不含全半角标点。")
                            Layout.fillWidth: true
                            Label {
                                text: qsTr("汉字")
                                color: root.themeManager.textSecondary
                                font.pixelSize: root.themeManager.fontSize(13)
                            }
                            ModernCombo {
                                id: cjkCombo
                                objectName: "filterCjkCombo"
                                themeManager: root.themeManager
                                enabled: !root.running
                                Layout.fillWidth: true
                                model: [qsTr("不限"), qsTr("只保留含汉字的行"), qsTr("排除含汉字的行")]
                                currentIndex: root.cjkPolicy
                                onCurrentIndexChanged: {
                                    if (currentIndex === root.cjkPolicy)
                                        return
                                    root.cjkPolicy = currentIndex
                                    currentIndex = Qt.binding(() => root.cjkPolicy)
                                    root.requestEstimateSoon()
                                }
                            }
                        }
                    }

                    OptGroup {
                        objectName: "filterTextGroup"
                        Layout.fillWidth: true
                        OptionRow {
                            help: qsTr("包含文本：非空时只保留含该子串的行（按 UTF-8 字节子串匹配）；为空不过滤。含与排除同时命中时以排除为准。")
                            Layout.fillWidth: true
                            Label {
                                text: qsTr("包含")
                                color: root.themeManager.textSecondary
                                font.pixelSize: root.themeManager.fontSize(13)
                            }
                            ModernField {
                                id: containsField
                                objectName: "filterContainsField"
                                themeManager: root.themeManager
                                Layout.fillWidth: true
                                enabled: !root.running
                                placeholderText: qsTr("包含文本（空=不过滤）")
                                onTextChanged: {
                                    root.requestEstimateSoon()
                                    root.settingsChanged()
                                }
                            }
                        }
                        OptionRow {
                            help: qsTr("排除文本：非空时剔除含该子串的行；为空不过滤。排除优先于包含。")
                            Layout.fillWidth: true
                            Label {
                                text: qsTr("排除")
                                color: root.themeManager.textSecondary
                                font.pixelSize: root.themeManager.fontSize(13)
                            }
                            ModernField {
                                id: excludesField
                                objectName: "filterExcludesField"
                                themeManager: root.themeManager
                                Layout.fillWidth: true
                                enabled: !root.running
                                placeholderText: qsTr("排除文本（空=不过滤）")
                                onTextChanged: {
                                    root.requestEstimateSoon()
                                    root.settingsChanged()
                                }
                            }
                        }
                    }

                    OptGroup {
                        objectName: "filterWriteGroup"
                        Layout.fillWidth: true
                        OptionRow {
                            help: qsTr("输出到目录：结果写入新目录，原文件一个字节都不动（默认）")
                            Layout.fillWidth: true
                            RadioButton {
                                objectName: "filterWriteOutputRadio"
                                text: qsTr("输出到目录（默认，不改原文件）")
                                ButtonGroup.group: writeTargetGroup
                                checked: root.writeTarget === 0
                                enabled: !root.running
                                onClicked: root.writeTarget = 0
                            }
                        }
                        OptionRow {
                            help: qsTr("覆盖原文件：经临时文件原子替换原文件，失败不留半截文件；覆盖模式下不使用输出目录")
                            Layout.fillWidth: true
                            RadioButton {
                                objectName: "filterWriteInPlaceRadio"
                                text: qsTr("覆盖原文件")
                                ButtonGroup.group: writeTargetGroup
                                checked: root.writeTarget === 1
                                enabled: !root.running
                                onClicked: root.writeTarget = 1
                            }
                        }
                    }

                    OptGroup {
                        objectName: "filterProcGroup"
                        Layout.fillWidth: true
                        OptionRow {
                            help: qsTr("目录递归：勾选则遍历处理添加目录下的所有子目录文件；关闭则只处理顶层文件")
                            Layout.fillWidth: true
                            ModernCheck {
                                objectName: "filterRecursiveCheck"
                                themeManager: root.themeManager
                                text: qsTr("目录递归子目录")
                                checked: root.recursive
                                enabled: !root.running
                                onCheckedChanged: {
                                    if (checked !== root.recursive)
                                        root.recursive = checked
                                    root.requestEstimateSoon()
                                }
                            }
                        }
                        OptionRow {
                            help: qsTr("仅常见扩展名：只处理 .txt, .dic, .dict, .wordlist 等常见字典格式；关闭则处理全部扩展名文件")
                            Layout.fillWidth: true
                            ModernCheck {
                                objectName: "filterExtFilterCheck"
                                themeManager: root.themeManager
                                text: qsTr("仅常见字典扩展名")
                                checked: root.extFilter
                                enabled: !root.running
                                onCheckedChanged: {
                                    if (checked !== root.extFilter)
                                        root.extFilter = checked
                                    root.requestEstimateSoon()
                                }
                            }
                        }
                        OptionRow {
                            help: qsTr("自动识别 GBK/ANSI 等编码并统一转为标准 UTF-8；开启后汉字判定/子串匹配按 UTF-8 正确执行，且写出的文件统一为 UTF-8")
                            Layout.fillWidth: true
                            ModernCheck {
                                objectName: "filterAutoToUtf8Check"
                                themeManager: root.themeManager
                                text: qsTr("自动识别编码并统一转为 UTF-8")
                                checked: root.autoToUtf8
                                enabled: !root.running
                                onCheckedChanged: {
                                    if (checked !== root.autoToUtf8)
                                        root.autoToUtf8 = checked
                                    root.requestEstimateSoon()
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ── 进度 ──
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
                objectName: "filterEstimateLabel"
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
                    objectName: "filterStatusLabel"
                    text: root.statusText + " " + root.percent + "%"
                    font.pixelSize: root.themeManager.fontSize(11)
                    color: root.themeManager.textSecondary
                    Layout.preferredWidth: 160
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
                objectName: "filterOutDirField"
                themeManager: root.themeManager
                Layout.fillWidth: true
                enabled: !root.running && root.writeTarget === 0
                placeholderText: qsTr("选择过滤结果的输出目录（支持拖拽文件夹或文件）")
                ToolTip.text: root.writeTarget === 1
                    ? qsTr("覆盖原文件模式下直接改写源文件，不使用输出目录")
                    : qsTr("过滤结果写入该目录（保留相对路径结构），支持直接拖拽文件夹或文件到此处；建议输出到源目录之外，避免被再次收录")
                ToolTip.visible: outHover.hovered
                ToolTip.delay: 600
                HoverHandler { id: outHover }
                onTextChanged: root.settingsChanged()

                DropArea {
                    id: outDropArea
                    objectName: "filterOutDirDropArea"
                    anchors.fill: parent
                    enabled: outDirField.enabled
                    onEntered: drag => { if (drag.hasUrls) drag.accept(Qt.CopyAction) }
                    onDropped: drop => {
                        if (drop.urls && drop.urls.length > 0) {
                            outDirField.text = AppConfig.dirFromUrl(String(drop.urls[0]))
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
                objectName: "filterBrowseButton"
                themeManager: root.themeManager
                variant: "secondary"
                text: qsTr("浏览")
                enabled: !root.running && root.writeTarget === 0
                onClicked: root.openOutFolderDialog()
            }
            ModernButton {
                objectName: "filterOpenOutButton"
                themeManager: root.themeManager
                variant: "secondary"
                text: qsTr("打开")
                enabled: !root.running && outDirField.text.length > 0 && root.writeTarget === 0
                ToolTip.text: qsTr("在资源管理器中打开输出目录")
                ToolTip.visible: hovered
                ToolTip.delay: 600
                onClicked: AppConfig.openFileLocation(outDirField.text)
            }
            ModernButton {
                objectName: "filterStartButton"
                themeManager: root.themeManager
                variant: "primary"
                text: qsTr("开始过滤")
                enabled: !root.running
                onClicked: root.startFilter()
            }
            ModernButton {
                objectName: "filterStopButton"
                themeManager: root.themeManager
                variant: "danger"
                text: qsTr("停止")
                enabled: root.running
                onClicked: root.stopFilter()
            }
        }
    }

    // ── 对话框 ──
    FileDialog {
        id: fileDialog
        objectName: "filterFileDialog"
        title: qsTr("选择字典文件")
        fileMode: FileDialog.OpenFiles
        Component.onCompleted: {
            const last = root.savedDialogFolder()
            if (last !== "")
                currentFolder = last
        }
        onAccepted: {
            let paths = []
            for (const f of selectedFiles)
                paths.push(String(f))
            if (paths.length > 0)
                root.fileModel.addPaths(paths)
            if (selectedFiles.length > 0) {
                AppConfig.setLastDialogDir("dicttool", String(selectedFiles[0]))
                AppConfig.saveDefault()
            }
        }
    }
    FolderDialog {
        id: folderDialog
        objectName: "filterFolderDialog"
        title: qsTr("选择字典目录")
        Component.onCompleted: {
            const last = root.savedDialogFolder()
            if (last !== "")
                currentFolder = last
        }
        onAccepted: {
            root.fileModel.addPaths([String(selectedFolder)])
            AppConfig.setLastDialogDir("dicttool", String(selectedFolder))
            AppConfig.saveDefault()
        }
    }
    FolderDialog {
        id: outFolderDialog
        objectName: "filterOutFolderDialog"
        title: qsTr("选择输出目录")
        onAccepted: {
            outDirField.text = AppConfig.fromFileUrl(String(selectedFolder))
        }
    }

    Dialog {
        id: errorDialog
        objectName: "filterErrorDialog"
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
                    objectName: "filterErrorLabel"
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
                const d = AppConfig.outputDir()
                if (d && d.length > 0)
                    outDirField.text = d
            } catch (e) {}
        }
        root.requestEstimateSoon()
    }
}
