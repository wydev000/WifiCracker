pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import WifiCracker

// 字典拆分面板（PLAN-DICT-TOOLS-PHASE2 §4.5）。
// 按份数 / 按每份大小两种方式（visible 切换）；多文件批量时每个文件独立成套分片。
ColumnLayout {
    id: root
    objectName: "splitPanel"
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

    // 0=按份数 1=按每份大小
    property int mode: 0
    property bool recursive: true
    property bool extFilter: true
    property bool autoToUtf8: true

    signal settingsChanged()

    onAutoToUtf8Changed: settingsChanged()
    onModeChanged: settingsChanged()
    onRecursiveChanged: settingsChanged()
    onExtFilterChanged: settingsChanged()

    function collectSettings() {
        return {
            "autoToUtf8": root.autoToUtf8,
            "outDir": outDirField.text,
            "mode": root.mode,
            "count": countSpin.value,
            "size": sizeSpin.value,
            "recursive": root.recursive,
            "extFilter": root.extFilter
        }
    }

    function applySettings(cfg) {
        if (!cfg) return
        if (cfg.autoToUtf8 !== undefined) root.autoToUtf8 = cfg.autoToUtf8
        if (cfg.outDir !== undefined) outDirField.text = cfg.outDir
        if (cfg.mode !== undefined) root.mode = cfg.mode
        if (cfg.count !== undefined) countSpin.value = cfg.count
        if (cfg.size !== undefined) sizeSpin.value = cfg.size
        if (cfg.recursive !== undefined) root.recursive = cfg.recursive
        if (cfg.extFilter !== undefined) root.extFilter = cfg.extFilter
    }

    property string errorText: ""
    property int fileOpenRequests: 0
    property int folderOpenRequests: 0
    property int outFolderOpenRequests: 0

    ButtonGroup { id: modeGroup }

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
            tool: "split",
            sourcePaths: root.fileModel ? root.fileModel.enabledPaths() : [],
            targetPaths: root.fileModel ? root.fileModel.enabledPaths() : [],
            outputDir: outDirField.text,
            mode: root.mode,
            partCount: countSpin.value,
            partSizeMiB: sizeSpin.value,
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
        if (root.mode === 0 && (countSpin.value < 1 || countSpin.value > 10000))
            return qsTr("份数需在 1–10000 之间")
        if (root.mode === 1 && sizeSpin.value < 1)
            return qsTr("每份大小需大于 0")
        if (outDirField.text.trim() === "")
            return qsTr("输出目录不能为空")
        return ""
    }
    function startSplit() {
        const err = root.validate()
        if (err !== "") {
            root.showError(err)
            return
        }
        if (!root.runner || !root.runner.startSplitFromMap) {
            root.showError(qsTr("执行器未就绪"))
            return
        }
        root.results = []
        const rej = root.runner.startSplitFromMap(root.collectParams())
        if (rej !== undefined && rej !== null && String(rej).length > 0) {
            root.showError(String(rej))
            return
        }
        root.running = true
        root.statusText = qsTr("准备中")
        root.percent = 0
    }
    function stopSplit() {
        if (root.runner && root.runner.cancel)
            root.runner.cancel()
    }
    function statusColor(st) {
        if (st === undefined || st === null) return root.themeManager.textSecondary
        const s = String(st)
        if (s.indexOf("取消") >= 0) return root.themeManager.warning
        if (s.indexOf("失败") >= 0 || s.indexOf("错误") >= 0) return root.themeManager.error
        return root.themeManager.success
    }

    spacing: 8

    component SectionCard: Rectangle {
        radius: root.themeManager.radiusLarge
        color: root.themeManager.surfaceAlt
        border.width: 0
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

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Label {
            objectName: "splitTitleLabel"
            text: qsTr("字典拆分")
            font.pixelSize: root.themeManager.fontSize(16)
            font.bold: true
            color: root.themeManager.textPrimary
        }
    }

    Label {
        objectName: "splitHelpLabel"
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        font.pixelSize: root.themeManager.fontSize(12)
        color: root.themeManager.textSecondary
        text: qsTr("字典拆分：把大字典切成多片。支持一次选多个文件批量拆分（每个文件独立成一套分片，单选即拆一个大文件）。片名形如 big_part001.txt；输出统一为 LF。")
    }

    SplitView {
        Layout.fillWidth: true
        Layout.fillHeight: true
        orientation: Qt.Horizontal
        spacing: 0

        handle: Item {
            implicitWidth: 8
        }

        SectionCard {
            objectName: "splitListCard"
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
                    namePrefix: "split"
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
                    namePrefix: "split"
                    resultNoteObjectName: "splitResultNoteLabel"
                    results: root.results
                    resultsTotal: root.resultsTotal
                    logModel: root.logModel
                    statusColorFn: function (st) { return root.statusColor(st) }
                    resultTitleText: qsTr("结果摘要")
                    logTitleText: qsTr("拆分日志")

                    OptGroup {
                        objectName: "splitModeSelectGroup"
                        Layout.fillWidth: true
                        RowLayout {
                            // Layout.fillWidth: true
                            spacing: 8
                            OptionRow {
                                help: qsTr("按份数拆分：将每个文件平均分成 N 份，每份行数相等；无法整除时片数可能少于填写的份数（9 行填 4 → 得 3 片）。")
                                // Layout.fillWidth: true
                                RadioButton {
                                    objectName: "splitModeCountRadio"
                                    text: qsTr("按份数")
                                    ButtonGroup.group: modeGroup
                                    checked: root.mode === 0
                                    enabled: !root.running
                                    onClicked: { root.mode = 0; root.requestEstimateSoon() }
                                }
                            }
                            OptionRow {
                                help: qsTr("按每份大小拆分：按字节大小切分，保证在行边界断开；单行超过每份大小时独占一片并警告。")
                                // Layout.fillWidth: true
                                RadioButton {
                                    objectName: "splitModeSizeRadio"
                                    text: qsTr("按每份大小")
                                    ButtonGroup.group: modeGroup
                                    checked: root.mode === 1
                                    enabled: !root.running
                                    onClicked: { root.mode = 1; root.requestEstimateSoon() }
                                }
                            }
                        }
                    }

                    OptGroup {
                        objectName: "splitModeGroup"
                        Layout.fillWidth: true
                        OptionRow {
                            id: countRow
                            objectName: "splitCountRow"
                            help: qsTr("份数：每个文件平均分成几份（1–10000）。每份行数相等，无法整除时片数可能少于填写的份数（9 行填 4 → 得 3 片）。")
                            visible: root.mode === 0
                            Layout.fillWidth: true
                            Label {
                                text: qsTr("份数")
                                color: root.themeManager.textSecondary
                                font.pixelSize: root.themeManager.fontSize(13)
                            }
                            ModernSpinBox {
                                id: countSpin
                                objectName: "splitCountSpin"
                                themeManager: root.themeManager
                                from: 1
                                to: 10000
                                value: 4
                                editable: true
                                enabled: !root.running
                                Layout.fillWidth: true
                                onValueChanged: {
                                    root.requestEstimateSoon()
                                    root.settingsChanged()
                                }
                                onValueModified: {
                                    root.requestEstimateSoon()
                                    root.settingsChanged()
                                }
                            }
                        }
                        OptionRow {
                            id: sizeRow
                            objectName: "splitSizeRow"
                            help: qsTr("每份大小（MB）：按字节切分，在行边界断开；单行超限独占一片。实际字节数 = 填写值 × 1 MiB。")
                            visible: root.mode === 1
                            Layout.fillWidth: true
                            Label {
                                text: qsTr("每份")
                                color: root.themeManager.textSecondary
                                font.pixelSize: root.themeManager.fontSize(13)
                            }
                            ModernSpinBox {
                                id: sizeSpin
                                objectName: "splitSizeSpin"
                                themeManager: root.themeManager
                                from: 1
                                to: 1048576
                                value: 200
                                editable: true
                                enabled: !root.running
                                Layout.fillWidth: true
                                onValueChanged: {
                                    root.requestEstimateSoon()
                                    root.settingsChanged()
                                }
                                onValueModified: {
                                    root.requestEstimateSoon()
                                    root.settingsChanged()
                                }
                            }
                            Label {
                                text: qsTr("MB")
                                color: root.themeManager.textSecondary
                                font.pixelSize: root.themeManager.fontSize(13)
                            }
                        }
                    }

                    OptGroup {
                        objectName: "splitProcGroup"
                        Layout.fillWidth: true
                        OptionRow {
                            help: qsTr("目录递归：勾选则遍历处理添加目录下的所有子目录文件；关闭则只处理顶层文件")
                            Layout.fillWidth: true
                            ModernCheck {
                                objectName: "splitRecursiveCheck"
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
                                objectName: "splitExtFilterCheck"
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
                            help: qsTr("自动识别 GBK/ANSI 等编码并统一转为标准 UTF-8；开启后拆分出的所有分片文件编码统一为 UTF-8")
                            Layout.fillWidth: true
                            ModernCheck {
                                objectName: "splitAutoToUtf8Check"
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
                objectName: "splitEstimateLabel"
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
                    objectName: "splitStatusLabel"
                    text: root.statusText + " " + root.percent + "%"
                    font.pixelSize: root.themeManager.fontSize(11)
                    color: root.themeManager.textSecondary
                    Layout.preferredWidth: 160
                    elide: Text.ElideRight
                }
            }
        }
    }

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
                objectName: "splitOutDirField"
                themeManager: root.themeManager
                Layout.fillWidth: true
                enabled: !root.running
                placeholderText: qsTr("选择拆分结果的输出目录（支持拖拽文件夹或文件）")
                ToolTip.text: qsTr("各分片写入该目录（保留相对路径层级），片名形如 big_part001.txt，支持直接拖拽文件夹或文件到此处；建议输出到源目录之外，避免被再次收录")
                ToolTip.visible: outHover.hovered
                ToolTip.delay: 600
                HoverHandler { id: outHover }
                onTextChanged: root.settingsChanged()

                DropArea {
                    id: outDropArea
                    objectName: "splitOutDirDropArea"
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
                objectName: "splitBrowseButton"
                themeManager: root.themeManager
                variant: "secondary"
                text: qsTr("浏览")
                enabled: !root.running
                onClicked: root.openOutFolderDialog()
            }
            ModernButton {
                objectName: "splitOpenOutButton"
                themeManager: root.themeManager
                variant: "secondary"
                text: qsTr("打开")
                enabled: !root.running && outDirField.text.length > 0
                ToolTip.text: qsTr("在资源管理器中打开输出目录")
                ToolTip.visible: hovered
                ToolTip.delay: 600
                onClicked: AppConfig.openFileLocation(outDirField.text)
            }
            ModernButton {
                objectName: "splitStartButton"
                themeManager: root.themeManager
                variant: "primary"
                text: qsTr("开始拆分")
                enabled: !root.running
                onClicked: root.startSplit()
            }
            ModernButton {
                objectName: "splitStopButton"
                themeManager: root.themeManager
                variant: "danger"
                text: qsTr("停止")
                enabled: root.running
                onClicked: root.stopSplit()
            }
        }
    }

    FileDialog {
        id: fileDialog
        objectName: "splitFileDialog"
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
        objectName: "splitFolderDialog"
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
        objectName: "splitOutFolderDialog"
        title: qsTr("选择输出目录")
        onAccepted: {
            outDirField.text = AppConfig.fromFileUrl(String(selectedFolder))
        }
    }

    Dialog {
        id: errorDialog
        objectName: "splitErrorDialog"
        title: qsTr("拆分参数有误")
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
                    objectName: "splitErrorLabel"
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
