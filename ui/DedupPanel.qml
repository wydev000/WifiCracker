pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import WifiCracker

// 字典去重表单本体（§5.4）。
// 与跑包页零耦合：三个 DictionaryListModel + LogListModel 由 DictionaryToolPage
// 自建后注入；runner 为 DictToolRunner（测试可注入 fake 对象，只需提供
// running/percent/statusText/startDedupFromMap/cancel + finished/resultsReady/
// logLine/progressChanged 信号中的子集）。
ColumnLayout {
    id: root
    required property var themeManager
    property var dictModel: DictionaryListModel {}
    property var refModel: DictionaryListModel {}
    property var tgtModel: DictionaryListModel {}
    property var logModel: LogListModel {}
    property var runner

    property bool running: false
    property int percent: 0
    property string statusText: qsTr("就绪")
    property string estimateText: qsTr("添加字典后显示预计规模与自动选型")
    property var results: []

    // 0=多文件去重 1=参考去重；0=输出目录 1=覆盖原文件
    property int mode: 0
    property int writeTarget: 0
    property int keepPolicy: 0
    property int strategy: 0
    property bool mergeToSingle: false
    property bool skipEmpty: true
    property bool autoToUtf8: true
    property bool lowerCase: false
    property bool trimBlank: false
    property bool extFilter: true
    property bool recursive: true

    signal settingsChanged()

    onAutoToUtf8Changed: settingsChanged()
    onWriteTargetChanged: settingsChanged()
    onKeepPolicyChanged: settingsChanged()
    onMergeToSingleChanged: settingsChanged()
    onSkipEmptyChanged: settingsChanged()
    onLowerCaseChanged: settingsChanged()
    onTrimBlankChanged: settingsChanged()

    function collectSettings() {
        return {
            "autoToUtf8": root.autoToUtf8,
            "outDir": outDirField.text,
            "writeTarget": root.writeTarget,
            "mode": root.mode,
            "keepPolicy": root.keepPolicy,
            "strategy": root.strategy,
            "mergeToSingle": root.mergeToSingle,
            "mergeName": mergeNameField.text,
            "skipEmpty": root.skipEmpty,
            "lowerCase": root.lowerCase,
            "trimBlank": root.trimBlank,
            "recursive": root.recursive,
            "extFilter": root.extFilter
        }
    }

    function applySettings(cfg) {
        if (!cfg) return
        if (cfg.autoToUtf8 !== undefined) root.autoToUtf8 = cfg.autoToUtf8
        if (cfg.outDir !== undefined) outDirField.text = cfg.outDir
        if (cfg.writeTarget !== undefined) root.writeTarget = cfg.writeTarget
        if (cfg.mode !== undefined) root.mode = cfg.mode
        if (cfg.keepPolicy !== undefined) root.keepPolicy = cfg.keepPolicy
        if (cfg.strategy !== undefined) root.strategy = cfg.strategy
        if (cfg.mergeToSingle !== undefined) root.mergeToSingle = cfg.mergeToSingle
        if (cfg.mergeName !== undefined) mergeNameField.text = cfg.mergeName
        if (cfg.skipEmpty !== undefined) root.skipEmpty = cfg.skipEmpty
        if (cfg.lowerCase !== undefined) root.lowerCase = cfg.lowerCase
        if (cfg.trimBlank !== undefined) root.trimBlank = cfg.trimBlank
        if (cfg.recursive !== undefined) root.recursive = cfg.recursive
        if (cfg.extFilter !== undefined) root.extFilter = cfg.extFilter
    }

    // 文件对话框当前服务对象：0=字典列表 1=参考 2=目标
    property int dialogTarget: 0
    // 错误文案（Dialog contentItem 懒创建：直接设 Label 文本在创建前会丢，
    // 此处存一份到属性并由 Label 绑定，保证 open 后创建也能显示）
    property string errorText: ""
    // 对话框打开请求计数（offscreen 下原生 FileDialog.open() 不置 opened，
    // 测试用计数验证按钮接线，人工验证仍看真实弹窗）
    property int fileOpenRequests: 0
    property int folderOpenRequests: 0
    property int outFolderOpenRequests: 0
    property real colWidthCounts: 110
    property real colWidthStatus: 80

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

    // Q-D1：三组 RadioButton 互斥由 ButtonGroup 保证；选中态 checked 为单向绑定
    // （model→view），回写只走 onClicked（view→model），避免 checked↔属性
    // 双向绑定抖动。勿改回 onToggled（程序化 checked 变化也会触发，回写成环）。
    ButtonGroup { id: modeGroup }
    ButtonGroup { id: writeTargetGroup }
    ButtonGroup { id: keepPolicyGroup }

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

    // ── 预估触发链（防抖：多行增删/勾选只合并不超过一次 C++ 采样） ──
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
    // 三个字典模型的勾选/增删/清空都会发 selectionChanged：统一防抖刷新预估
    Connections {
        target: root.dictModel ?? null
        ignoreUnknownSignals: true
        enabled: root.dictModel !== undefined && root.dictModel !== null
        function onSelectionChanged() { root.requestEstimateSoon() }
    }
    Connections {
        target: root.refModel ?? null
        ignoreUnknownSignals: true
        enabled: root.refModel !== undefined && root.refModel !== null
        function onSelectionChanged() { root.requestEstimateSoon() }
    }
    Connections {
        target: root.tgtModel ?? null
        ignoreUnknownSignals: true
        enabled: root.tgtModel !== undefined && root.tgtModel !== null
        function onSelectionChanged() { root.requestEstimateSoon() }
    }
    // 模式/策略/处理选项变化同样影响预估（采样按 collectParams 展开目录）。
    // 注意：QML 同一对象只允许一个 Component.onCompleted（写两个后者吞掉前者），
    // 启动触发统一放在文件末尾唯一的 onCompleted 里，这里只留属性变化触发。
    // 跳过空行/大小写/空白只影响去重规则，不影响行数采样与选型，不触发预估。
    onModeChanged: { root.requestEstimateSoon(); root.settingsChanged() }
    onStrategyChanged: { root.requestEstimateSoon(); root.settingsChanged() }
    onRecursiveChanged: { root.requestEstimateSoon(); root.settingsChanged() }
    onExtFilterChanged: { root.requestEstimateSoon(); root.settingsChanged() }

    function onResultsReady(rows) {
        root.results = rows || []
    }

    // 预估行：C++ requestEstimate() 同步采样后经 estimateReady 回写；
    // 空输入也回默认提示，保证预估行永远有内容（测试可直接注入验证文案更新）
    function onEstimateReady(text) {
        root.estimateText = text
    }

    function targetModel() {
        if (root.dialogTarget === 1) return root.refModel
        if (root.dialogTarget === 2) return root.tgtModel
        return root.dictModel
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

    function openFileDialog(target) {
        root.dialogTarget = target
        root.fileOpenRequests++
        const last = root.savedDialogFolder()
        if (last !== "")
            fileDialog.currentFolder = last
        fileDialog.open()
    }

    function openFolderDialog(target) {
        root.dialogTarget = target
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
        let targets = root.mode === 0
            ? (root.dictModel ? root.dictModel.enabledPaths() : [])
            : (root.tgtModel ? root.tgtModel.enabledPaths() : [])
        let refs = root.mode === 1 && root.refModel ? root.refModel.enabledPaths() : []
        return {
            targetPaths: targets,
            referencePaths: refs,
            outputDir: outDirField.text,
            mergedFileName: mergeNameField.text.length > 0 ? mergeNameField.text : "合并去重.txt",
            mode: root.mode,
            keepPolicy: root.keepPolicy,
            strategy: root.strategy,
            writeTarget: root.writeTarget,
            recursive: root.recursive,
            extensionFilter: root.extFilter,
            skipEmptyLines: root.skipEmpty,
            autoToUtf8: root.autoToUtf8,
            trimBlank: root.trimBlank,
            lowerCase: root.lowerCase,
            mergeToSingle: root.mergeToSingle && root.writeTarget === 0
        }
    }

    function validate() {
        if (root.mode === 0) {
            const bad = root.dictModel ? root.dictModel.enabledBadEntries() : []
            const ok = root.dictModel ? root.dictModel.enabledPaths() : []
            if (ok.length === 0) {
                if (bad.length > 0)
                    return qsTr("勾选的字典不可用，请修正路径后重试（%1 个）").arg(bad.length)
                return qsTr("请至少添加并勾选一个字典")
            }
        } else {
            const refOk = root.refModel ? root.refModel.enabledPaths() : []
            const tgtOk = root.tgtModel ? root.tgtModel.enabledPaths() : []
            if (refOk.length === 0)
                return qsTr("参考去重需要至少一个可用参考来源")
            if (tgtOk.length === 0)
                return qsTr("参考去重需要至少一个可用目标字典")
        }
        if (root.writeTarget === 0 && outDirField.text.trim() === "")
            return qsTr("输出目录为空，请先选择输出目录")
        if (root.mergeToSingle && root.writeTarget === 0 && mergeNameField.text.trim() === "")
            return qsTr("合并文件名为空，请输入合并文件名")
        return ""
    }

    function startDedup() {
        const err = root.validate()
        if (err !== "") {
            root.showError(err)
            return
        }
        if (!root.runner || !root.runner.startDedupFromMap) {
            root.showError(qsTr("执行器未就绪"))
            return
        }
        root.results = []
        const params = root.collectParams()
        const rej = root.runner.startDedupFromMap(params)
        if (rej !== undefined && rej !== null && String(rej).length > 0) {
            root.showError(String(rej))
            return
        }
        root.running = true
        root.statusText = qsTr("准备中")
        root.percent = 0
    }

    function stopDedup() {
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

    // ── 现代无边框分区卡（替代 GroupBox 的老式描边框）──
    // 全局规范（见 Main.qml windowSurface 注释）：浅色下 1px 描边像一圈白边，
    // 圆角本身已交代边界，卡片一律 surfaceAlt + 大圆角 + 不描边，分区靠小标题区分。
    component SectionCard: Rectangle {
        radius: root.themeManager.radiusLarge
        color: root.themeManager.surfaceAlt
        // 必须显式写 0：Rectangle.border.width 默认就是 1，只删绑定等于留一条黑边
        border.width: 0
    }
    component SectionTitle: Label {
        font.bold: true
        font.pixelSize: root.themeManager.fontSize(14)
        color: root.themeManager.textPrimary
    }
    component SectionSubTitle: Label {
        font.bold: true
        font.pixelSize: root.themeManager.fontSize(12)
        color: root.themeManager.textSecondary
    }
    // 选项页分组容器：无标题，纯背景区分（surfaceHover 加半透明，在 surfaceAlt 卡底上只深一点）。
    // 组内行距 2、组间 12（见 optColumn.spacing），层次只靠间距 + 背景拉开。
    // 高度跟随可见行：inner 是 ColumnLayout，对隐藏行不占位，有几行就显示几行的高。
    component OptGroup: Rectangle {
        radius: root.themeManager.radiusMedium
        color: Qt.rgba(root.themeManager.surfaceHover.r, root.themeManager.surfaceHover.g,
                       root.themeManager.surfaceHover.b, 0.4)
        border.width: 0
        default property alias content: inner.data
        implicitHeight: inner.implicitHeight + 16
        ColumnLayout {
            id: inner
            objectName: "optGroupInner"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 8
            spacing: 2
        }
    }

    // ── 首行：标题（左）+ 模式/处理策略（右） ──
    RowLayout {
        Layout.fillWidth: true
        spacing: 50
        Label {
            objectName: "dedupTitleLabel"
            text: qsTr("字典去重工具")
            font.pixelSize: root.themeManager.fontSize(16)
            font.bold: true
            color: root.themeManager.textPrimary
        }
        // Item { Layout.fillWidth: true }
        RowLayout {
            spacing: 8
            Label {
                text: qsTr("模式")
                color: root.themeManager.textSecondary
                font.pixelSize: root.themeManager.fontSize(13)
            }
            OptionRow {
                help: qsTr("将指定字典去重，支持多文件或目录，同一密码在所有文件中只保留第一次出现的；结果顺序与原字典保持一致（结果是原文件的子序列）")
                RadioButton {
                    objectName: "modeARadio"
                    text: qsTr("字典自去重")
                    ButtonGroup.group: modeGroup
                    checked: root.mode === 0
                    enabled: !root.running
                    onClicked: root.mode = 0
                }
            }
            OptionRow {
                help: qsTr("将指定字典去重，支持多文件或目录，并且同时以参考字典为黑名单进行剔除，参考字典不会被修改；结果顺序与原字典保持一致")
                RadioButton {
                    objectName: "modeBRadio"
                    text: qsTr("参考去重")
                    ButtonGroup.group: modeGroup
                    checked: root.mode === 1
                    enabled: !root.running
                    onClicked: root.mode = 1
                }
            }
        }
        OptionRow {
            help: qsTr("自动按内存预算选择内存去重或磁盘排序去重；也可手动强制。强制内存超限会中止并提示改用磁盘排序")
            Label {
                text: qsTr("处理策略")
                color: root.themeManager.textSecondary
                font.pixelSize: root.themeManager.fontSize(13)
            }
            ModernCombo {
                objectName: "strategyCombo"
                themeManager: root.themeManager
                enabled: !root.running
                implicitWidth: 140
                model: [qsTr("自动"), qsTr("内存去重"), qsTr("磁盘排序去重")]
                currentIndex: root.strategy
                onCurrentIndexChanged: {
                    if (currentIndex === root.strategy)
                        return
                    root.strategy = currentIndex
                    currentIndex = Qt.binding(() => root.strategy)
                }
            }
        }
    }

    // ── 第二行：功能说明（标题下方，字号略突出） ──
    Label {
        objectName: "functionHelpLabel"
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        font.pixelSize: root.themeManager.fontSize(12)
        color: root.themeManager.textSecondary
        text: root.mode === 0
            ? (root.writeTarget === 1
                ? qsTr("字典自去重：将指定字典去重，支持多文件或目录，同一密码在所有文件中只保留第一次出现的；结果顺序与原文件一致（结果是原文件的子序列）")
                : qsTr("字典自去重：将指定字典去重，支持多文件或目录，同一密码在所有文件中只保留第一次出现的；结果顺序与原文件一致（结果是原文件的子序列）"))
            : qsTr("参考去重：将指定字典去重，支持多文件或目录，并且同时以参考字典为黑名单进行剔除，参考字典不会被修改；结果顺序与原字典一致")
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

        ColumnLayout {
            SplitView.fillWidth: true
            SplitView.minimumWidth: 320
            SplitView.fillHeight: true
            spacing: 8

            // 模式A：字典列表
            SectionCard {
                objectName: "dictSection"
                // visible 与 mode 绑定（测试 test_modeSwitchTogglesSections 依赖）
                property string title: qsTr("字典列表")
                visible: root.mode === 0
                Layout.fillWidth: true
                Layout.fillHeight: true
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8
                    DictFileList {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        themeManager: root.themeManager
                        model: root.dictModel
                        title: qsTr("字典列表")
                        namePrefix: "dict"
                        emptyHint: qsTr("尚未添加字典文件或目录")
                        running: root.running
                        onAddFile: root.openFileDialog(0)
                        onAddDir: root.openFolderDialog(0)
                        onClearAll: root.dictModel.clear()
                        onRemoveAt: (idx) => root.dictModel.removeAt(idx)
                    }
                }
            }

            // 模式B：参考来源 + 目标字典
            SectionCard {
                objectName: "refSection"
                property string title: qsTr("参考来源（只读比对，不输出）")
                visible: root.mode === 1
                Layout.fillWidth: true
                Layout.fillHeight: true
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8
                    DictFileList {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        themeManager: root.themeManager
                        model: root.refModel
                        title: qsTr("参考来源（只读比对，不输出）")
                        namePrefix: "ref"
                        emptyHint: qsTr("尚未添加参考文件或目录")
                        running: root.running
                        onAddFile: root.openFileDialog(1)
                        onAddDir: root.openFolderDialog(1)
                        onClearAll: root.refModel.clear()
                        onRemoveAt: (idx) => root.refModel.removeAt(idx)
                    }
                }
            }
            SectionCard {
                objectName: "tgtSection"
                property string title: qsTr("目标字典（去重输出）")
                visible: root.mode === 1
                Layout.fillWidth: true
                Layout.fillHeight: true
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8
                    DictFileList {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        themeManager: root.themeManager
                        model: root.tgtModel
                        title: qsTr("目标字典（去重输出）")
                        namePrefix: "tgt"
                        emptyHint: qsTr("尚未添加目标文件或目录")
                        running: root.running
                        onAddFile: root.openFileDialog(2)
                        onAddDir: root.openFolderDialog(2)
                        onClearAll: root.tgtModel.clear()
                        onRemoveAt: (idx) => root.tgtModel.removeAt(idx)
                    }
                }
            }
        }

        // 右列固定 330：选项 / 结果预览 / 日志三段改用分段标签页切换
        // （TabBar 胶囊样式对照 CrackWorkspace.leftTabBar），替代之前的纵向
        // 堆叠 + 整卡 Flickable（选项+结果+日志总高溢出，曾把“日志”小标题
        // 挤出压住底栏进度条）。各页独立滚动，互不挤占。
        SectionCard {
            SplitView.preferredWidth: 330
            SplitView.minimumWidth: 280
            SplitView.maximumWidth: 650
            SplitView.fillHeight: true
            // 不在卡片上 clip：滚动条挂在视口右缘外侧 8px，卡片裁剪会把它吃掉；
            // 内容裁剪由各页自己的 Flickable/ListView clip 负责。
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8

                TabBar {
                    id: rightTabBar
                    objectName: "dedupRightTabBar"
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
                    // （对照 CrackWorkspace.TabBtn；右列卡片底色就是 surfaceAlt，
                    // 选中胶囊用更深的 surfaceHover，保证选中态看得出来）
                    component TabBtn: TabButton {
                        implicitHeight: 30
                        implicitWidth: 96
                        padding: 0
                        hoverEnabled: true
                        font.pixelSize: root.themeManager.fontSize(13)

                        contentItem: Text {
                            text: parent.text
                            font: parent.font

                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                            color: {
                                if (parent.checked) return root.themeManager.isDark ? Qt.lighter(root.themeManager.accent, 1.25) : root.themeManager.accent
                                if (parent.hovered) return root.themeManager.textPrimary
                                return root.themeManager.textSecondary
                            }
                        }
                        background: Rectangle {
                            radius: root.themeManager.radiusMedium
                            color: {
                                if (parent.checked) return parent.down ? (root.themeManager.isDark ? Qt.rgba(1, 1, 1, 0.12) : "#EAEAEA") : (root.themeManager.isDark ? Qt.rgba(1, 1, 1, 0.07) : "#FFFFFF")
                                if (parent.down) return root.themeManager.surfaceHover
                                if (parent.hovered) return Qt.rgba(root.themeManager.textPrimary.r,
                                root.themeManager.textPrimary.g,
                                root.themeManager.textPrimary.b, 0.06)
                                return "transparent"
                            }
                        }
                    }

                    TabBtn { objectName: "dedupOptTab"; text: qsTr("选项") }
                    TabBtn { objectName: "dedupResultTab"; text: qsTr("结果预览") }
                    TabBtn { objectName: "dedupLogTab"; text: qsTr("日志") }
                }

                StackLayout {
                    id: rightStack
                    objectName: "dedupRightStack"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    currentIndex: rightTabBar.currentIndex

                    // ── 页 0：选项（内容超高时页内滚动）──
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        // Flickable 外包普通 Item，ScrollBar.vertical 用 parent
                        // 重挂载到容器右缘（对照 ParametersPanel.paramScroll：
                        // 直接挂进布局会被 geometry 管理覆盖 anchors）
                        Flickable {
                            id: optScroll
                            objectName: "dedupOptScroll"
                            anchors.fill: parent
                            anchors.rightMargin: 12
                            contentHeight: optColumn.implicitHeight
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
                                id: optColumn
                                objectName: "optColumn"
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                // 内容超高时靠隐含高度撑开走内部滚动：不再用 height
                                // 顶满 optScroll，否则内容不足一屏时各组被纵向拉开。
                                // 组盒自带 implicitHeight（inner + 边距），足够撑开列高。
                                spacing: 12

                                // 组 1：写入方式（背景区分，无标题）
                                OptGroup {
                                    objectName: "optGroupWrite"
                                    Layout.fillWidth: true
                                    OptionRow {
                                        help: qsTr("输出到目录：结果写入新目录，原文件一个字节都不动（默认）")
                                        Layout.fillWidth: true
                                        RadioButton {
                                            objectName: "writeOutputRadio"
                                            text: qsTr("输出到目录（默认，不改原文件）")
                                            ButtonGroup.group: writeTargetGroup
                                            checked: root.writeTarget === 0
                                            enabled: !root.running
                                            onClicked: root.writeTarget = 0
                                        }
                                    }
                                    OptionRow {
                                        help: qsTr("覆盖原文件：经临时文件原子替换原文件，失败不留半截文件；覆盖模式下合并输出不可用")
                                        Layout.fillWidth: true
                                        RadioButton {
                                            objectName: "writeInPlaceRadio"
                                            text: qsTr("覆盖原文件")
                                            ButtonGroup.group: writeTargetGroup
                                            checked: root.writeTarget === 1
                                            enabled: !root.running
                                            onClicked: {
                                                root.writeTarget = 1
                                                root.mergeToSingle = false
                                            }
                                        }
                                    }
                                }
                                // 组 2：重复归属（背景区分，无标题）
                                OptGroup {
                                    objectName: "optGroupKeep"
                                    Layout.fillWidth: true
                                    OptionRow {
                                        help: qsTr("同一密码出现在多个文件时归属保留给最大的文件，其余文件中的重复行被剔除；大小相同时按勾选顺序")
                                        Layout.fillWidth: true
                                        RadioButton {
                                            objectName: "keepLargerRadio"
                                            text: qsTr("优先保留大文件")
                                            ButtonGroup.group: keepPolicyGroup
                                            checked: root.keepPolicy === 0
                                            enabled: !root.running
                                            onClicked: root.keepPolicy = 0
                                        }
                                    }
                                    OptionRow {
                                        help: qsTr("同一密码出现在多个文件时归属保留给最小的文件，其余文件中的重复行被剔除；大小相同时按勾选顺序")
                                        Layout.fillWidth: true
                                        RadioButton {
                                            objectName: "keepSmallerRadio"
                                            text: qsTr("优先保留小文件")
                                            ButtonGroup.group: keepPolicyGroup
                                            checked: root.keepPolicy === 1
                                            enabled: !root.running
                                            onClicked: root.keepPolicy = 1
                                        }
                                    }
                                }
                                // 组 3：合并输出（背景区分，无标题）
                                OptGroup {
                                    objectName: "optGroupMerge"
                                    Layout.fillWidth: true
                                    OptionRow {
                                        help: qsTr("把全部结果按处理顺序拼成单个文件；覆盖原文件模式下不可用")
                                        Layout.fillWidth: true
                                        ModernCheck {
                                            objectName: "mergeCheck"
                                            themeManager: root.themeManager
                                            text: qsTr("合并输出为单个文件")
                                            checked: root.mergeToSingle
                                            enabled: !root.running && root.writeTarget === 0
                                            onCheckedChanged: if (checked !== root.mergeToSingle) root.mergeToSingle = checked
                                        }
                                    }
                                    OptionRow {
                                        objectName: "mergeNameRow"
                                        help: qsTr("合并输出的文件名，默认“合并去重.txt”")
                                        Layout.fillWidth: true
                                        visible: root.mergeToSingle && root.writeTarget === 0
                                        Label {
                                            objectName: "mergeNameLabel"
                                            text: qsTr("文件名")
                                            color: root.themeManager.textSecondary
                                            font.pixelSize: root.themeManager.fontSize(13)
                                        }
                                        ModernField {
                                            id: mergeNameField
                                            objectName: "mergeNameField"
                                            themeManager: root.themeManager
                                            Layout.fillWidth: true
                                            enabled: !root.running
                                            text: "合并去重.txt"
                                            onTextChanged: root.settingsChanged()

                                            DropArea {
                                                id: mergeNameDropArea
                                                objectName: "dedupMergeNameDropArea"
                                                anchors.fill: parent
                                                enabled: mergeNameField.enabled
                                                onEntered: drag => { if (drag.hasUrls) drag.accept(Qt.CopyAction) }
                                                onDropped: drop => {
                                                    if (drop.urls && drop.urls.length > 0) {
                                                        const u = String(drop.urls[0])
                                                        const fn = AppConfig.fileNameFromUrl(u)
                                                        if (fn.length > 0)
                                                            mergeNameField.text = fn
                                                    }
                                                }
                                                Rectangle {
                                                    anchors.fill: parent
                                                    radius: root.themeManager.radiusSmall
                                                    color: "transparent"
                                                    border.width: mergeNameDropArea.containsDrag ? 2 : 0
                                                    border.color: root.themeManager.accent
                                                    visible: mergeNameDropArea.containsDrag
                                                }
                                            }
                                        }
                                    }
                                }
                                // 组 4：处理选项（背景区分，无标题）
                                OptGroup {
                                    objectName: "optGroupProc"
                                    Layout.fillWidth: true
                                    OptionRow {
                                        Layout.fillWidth: true
                                        help: qsTr("空行不计入去重统计，直接丢弃；关闭则空行视为一条有效记录参与去重")
                                            ModernCheck {
                                                objectName: "skipEmptyCheck"
                                                themeManager: root.themeManager
                                                text: qsTr("跳过空行")
                                                checked: root.skipEmpty
                                                enabled: !root.running
                                                onCheckedChanged: if (checked !== root.skipEmpty) root.skipEmpty = checked
                                            }
                                        }
                                        OptionRow {
                                            Layout.fillWidth: true
                                            help: qsTr("自动识别 GBK/ANSI 等编码并统一转为标准 UTF-8；开启后不同编码的相同密码可正确去重，且写出的文件统一为 UTF-8")
                                            ModernCheck {
                                                objectName: "autoToUtf8Check"
                                                themeManager: root.themeManager
                                                text: qsTr("自动识别编码并统一转为 UTF-8")
                                                checked: root.autoToUtf8
                                                enabled: !root.running
                                                onCheckedChanged: if (checked !== root.autoToUtf8) root.autoToUtf8 = checked
                                            }
                                        }
                                        OptionRow {
                                            Layout.fillWidth: true
                                            help: qsTr("Abc 与 abc 视为同一行；关闭则按字节精确区分大小写")
                                            ModernCheck {
                                                objectName: "lowerCaseCheck"
                                                themeManager: root.themeManager
                                                text: qsTr("忽略大小写")
                                                checked: root.lowerCase
                                                enabled: !root.running
                                                onCheckedChanged: if (checked !== root.lowerCase) root.lowerCase = checked
                                            }
                                        }
                                        OptionRow {
                                            Layout.fillWidth: true
                                            help: qsTr("“ x ”与“x”视为同一行；关闭则按字节原样比对首尾空白")
                                            ModernCheck {
                                                objectName: "trimBlankCheck"
                                                themeManager: root.themeManager
                                                text: qsTr("去首尾空白")
                                                checked: root.trimBlank
                                                enabled: !root.running
                                                onCheckedChanged: if (checked !== root.trimBlank) root.trimBlank = checked
                                            }
                                        }
                                        OptionRow {
                                            Layout.fillWidth: true
                                            help: qsTr("目录展开时只收录常见字典扩展名；关闭则收录目录下全部文件")
                                            ModernCheck {
                                                objectName: "extFilterCheck"
                                                themeManager: root.themeManager
                                                text: qsTr("目录仅常见字典扩展名")
                                                checked: root.extFilter
                                                enabled: !root.running
                                                onCheckedChanged: if (checked !== root.extFilter) root.extFilter = checked
                                            }
                                        }
                                        OptionRow {
                                            Layout.fillWidth: true
                                            help: qsTr("目录展开时是否进入子目录；关闭则只收录顶层文件")
                                            ModernCheck {
                                                objectName: "recursiveCheck"
                                                themeManager: root.themeManager
                                                text: qsTr("目录递归子目录")
                                                checked: root.recursive
                                                enabled: !root.running
                                                onCheckedChanged: if (checked !== root.recursive) root.recursive = checked
                                            }
                                        }
                                }
                            } // optColumn
                        } // optScroll
                    } // 页 0：选项

                    // ── 页 1：结果预览 ──
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 8

                        // 结果摘要表：表头 + 列表（高度由 Layout 保证，不再套框）
                        SectionSubTitle { text: qsTr("结果摘要") }
                        // 表头固定在列表上方（ListView.header 会随内容滚走，不能当表头用）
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

                                // Col 1: 文件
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
                                        minVal: 70
                                        maxVal: 240
                                        defaultVal: 110
                                        currentVal: root.colWidthCounts
                                        onValueChanged: val => root.colWidthCounts = val
                                        onResetDefault: root.colWidthCounts = 110
                                    }
                                }

                                // Col 2: 总行/保留/剔除
                                Item {
                                    Layout.preferredWidth: root.colWidthCounts
                                    Layout.minimumWidth: root.colWidthCounts
                                    Layout.maximumWidth: root.colWidthCounts
                                    Layout.fillHeight: true
                                    clip: true

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 4
                                        anchors.rightMargin: 4

                                        Label {
                                            Layout.fillWidth: true
                                            horizontalAlignment: Text.AlignRight
                                            text: qsTr("总行/保留/剔除")
                                            font.bold: false
                                            font.pixelSize: root.themeManager.fontSize(11)
                                            font.weight: Font.Medium
                                            color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                                            ToolTip.text: qsTr("总行数 / 去重后保留 / 被剔除的重复行")
                                            ToolTip.visible: resHeaderHover.hovered
                                            ToolTip.delay: 500
                                            HoverHandler { id: resHeaderHover }
                                        }
                                    }

                                    HeaderResizer {
                                        invert: true
                                        minVal: 50
                                        maxVal: 180
                                        defaultVal: 80
                                        currentVal: root.colWidthStatus
                                        onValueChanged: val => root.colWidthStatus = val
                                        onResetDefault: root.colWidthStatus = 80
                                    }
                                }

                                // Col 3: 状态
                                Item {
                                    Layout.preferredWidth: root.colWidthStatus
                                    Layout.minimumWidth: root.colWidthStatus
                                    Layout.maximumWidth: root.colWidthStatus
                                    Layout.fillHeight: true
                                    clip: true

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 4
                                        anchors.rightMargin: 0

                                        Label {
                                            Layout.fillWidth: true
                                            horizontalAlignment: Text.AlignRight
                                            text: qsTr("状态")
                                            font.bold: false
                                            font.pixelSize: root.themeManager.fontSize(11)
                                            font.weight: Font.Medium
                                            color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                                        }
                                    }
                                }
                            }
                        }
                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.minimumHeight: 60
                            ListView {
                                id: resultView
                                objectName: "resultListView"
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
                                    radius: 4
                                    color: index % 2 === 0 ? root.themeManager.rowEven : root.themeManager.rowOdd
                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 8
                                        anchors.rightMargin: 8
                                        spacing: 8
                                        Label {
                                            text: modelData.sourcePath !== undefined
                                            ? String(modelData.sourcePath).split(/[\\/]/).pop()
                                            : ""
                                            Layout.fillWidth: true
                                            elide: Text.ElideMiddle
                                            font.pixelSize: root.themeManager.fontSize(11)
                                            color: root.themeManager.textPrimary
                                            ToolTip.text: (modelData.sourcePath || "") + " → " + (modelData.outputPath || "")
                                            // Tooltip 挂在文件名 Label 自己的 HoverHandler 上：
                                            // 之前挂在行尾 resHover 上，悬停状态列也会弹出文件路径。
                                            ToolTip.visible: resNameHover.hovered
                                            ToolTip.delay: 500
                                            HoverHandler { id: resNameHover }
                                        }
                                        Label {
                                            text: qsTr("%1/%2/%3").arg(modelData.total || 0).arg(modelData.kept || 0).arg(modelData.removed || 0)
                                            font.pixelSize: root.themeManager.fontSize(11)
                                            color: root.themeManager.textSecondary
                                            Layout.preferredWidth: root.colWidthCounts
                                            Layout.minimumWidth: root.colWidthCounts
                                            Layout.maximumWidth: root.colWidthCounts
                                            horizontalAlignment: Text.AlignRight
                                            elide: Text.ElideRight
                                            ToolTip.text: qsTr("总行数 / 去重后保留 / 被剔除的重复行")
                                            ToolTip.visible: resCountHover.hovered
                                            ToolTip.delay: 500
                                            HoverHandler { id: resCountHover }
                                        }
                                        Label {
                                            text: modelData.status || ""
                                            font.pixelSize: root.themeManager.fontSize(11)
                                            color: root.statusColor(modelData.status)
                                            Layout.preferredWidth: root.colWidthStatus
                                            Layout.minimumWidth: root.colWidthStatus
                                            Layout.maximumWidth: root.colWidthStatus
                                            horizontalAlignment: Text.AlignRight
                                            elide: Text.ElideRight
                                            ToolTip.text: modelData.status || ""
                                            ToolTip.visible: resStatusHover.hovered && (modelData.status || "").length > 0
                                            ToolTip.delay: 500
                                            HoverHandler { id: resStatusHover }
                                        }
                                    }
                                }
                                Label {
                                    anchors.centerIn: parent
                                    text: qsTr("暂无结果")
                                    color: root.themeManager.textDisabled
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    // ListView.count 有 NOTIFY，root.results.length 是 JS 数组长度，
                                    // 注入后绑定不刷新，空提示关不掉。
                                    visible: resultView.count === 0
                                }
                            }
                        }

                    } // 页 1：结果预览

                    // ── 页 2：去重日志（占满整页，原固定 140 高）──
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 8
                        // objectName 供回归测试定位日志页
                        SectionSubTitle {
                            objectName: "dedupLogTitle"
                            text: qsTr("日志")
                        }
                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.minimumHeight: 60
                            ListView {
                                id: dedupLogView
                                objectName: "dedupLogView"
                                anchors.fill: parent
                                anchors.rightMargin: 12
                                clip: true
                                model: root.logModel
                                spacing: 0
                                ScrollBar.vertical: ScrollBar {
                                    parent: dedupLogView.parent
                                    anchors.top: dedupLogView.top
                                    anchors.bottom: dedupLogView.bottom
                                    anchors.left: dedupLogView.right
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
                                // 新内容到达自动钉底（对照 LogPanel.scheduleFollow：rowsInserted
                                // 里同步 positionViewAtEnd 会撞 ListView 实例化，排到事件循环末尾；
                                // 前删/贴底回弹的瞬时 atYEnd=false 不能把跟随态误写为关）
                                property bool followingTail: true
                                property bool _followScheduled: false
                                function scheduleFollow() {
                                    if (!dedupLogView.followingTail || dedupLogView._followScheduled)
                                    return
                                    dedupLogView._followScheduled = true
                                    Qt.callLater(function () {
                                        dedupLogView._followScheduled = false
                                        if (dedupLogView.followingTail)
                                        dedupLogView.positionViewAtEnd()
                                    })
                                }
                                Connections {
                                    // root.logModel 是外部注入的 var：target 换实例时旧连接自动解开
                                    target: root.logModel
                                    ignoreUnknownSignals: true
                                    function onRowsInserted() { dedupLogView.scheduleFollow() }
                                }
                                Connections {
                                    target: dedupLogView
                                    function onContentHeightChanged() { dedupLogView.scheduleFollow() }
                                    function onContentYChanged() {
                                        if (dedupLogView._followScheduled)
                                        return
                                        dedupLogView.followingTail = dedupLogView.atYEnd
                                    }
                                    function onAtYEndChanged() {
                                        if (dedupLogView.atYEnd)
                                        dedupLogView.followingTail = true
                                    }
                                }
                                Component.onCompleted: Qt.callLater(function () {
                                    dedupLogView.positionViewAtEnd()
                                })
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
                                // 空提示与列表同级：ListView 有 model 时可视子项只有 delegate，
                                // “暂无日志”不再是 contentItem，不占行；count===0 才显示。
                                Label {
                                    anchors.centerIn: parent
                                    text: qsTr("暂无日志")
                                    color: root.themeManager.textDisabled
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    visible: dedupLogView.count === 0
                                }
                            }
                        } // 日志列表容器
                    } // 页 2：去重日志
                } // rightStack
            } // 右列 ColumnLayout（含 TabBar + 三页）
        } // 右列 SectionCard
    } // 中部 RowLayout

    // ── 进度（输出设置上方）：背景块区分 ──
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
                objectName: "estimateLabel"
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
                    objectName: "statusLabel"
                    text: root.statusText + " " + root.percent + "%"
                    font.pixelSize: root.themeManager.fontSize(11)
                    color: root.themeManager.textSecondary
                    Layout.preferredWidth: 160
                    elide: Text.ElideRight
                }
            }
        }
    }

    // ── 底栏：输出设置（背景块区分） ──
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
                objectName: "outDirField"
                themeManager: root.themeManager
                Layout.fillWidth: true
                enabled: !root.running && root.writeTarget === 0
                placeholderText: qsTr("选择去重结果的输出目录（支持拖拽文件夹或文件）")
                ToolTip.text: root.writeTarget === 1
                    ? qsTr("覆盖原文件模式下直接改写源文件，不使用输出目录")
                    : qsTr("去重结果写入该目录（保留相对路径结构），支持直接拖拽文件夹或文件到此处")
                ToolTip.visible: outHover.hovered
                ToolTip.delay: 600
                HoverHandler { id: outHover }
                onTextChanged: root.settingsChanged()

                DropArea {
                    id: outDropArea
                    objectName: "dedupOutDirDropArea"
                    anchors.fill: parent
                    enabled: outDirField.enabled
                    onEntered: drag => { if (drag.hasUrls) drag.accept(Qt.CopyAction) }
                    onDropped: drop => {
                        if (drop.urls && drop.urls.length > 0) {
                            const u = String(drop.urls[0])
                            outDirField.text = AppConfig.dirFromUrl(u)
                            if (root.mergeToSingle && AppConfig.isFileUrl(u)) {
                                const fn = AppConfig.fileNameFromUrl(u)
                                if (fn.length > 0)
                                    mergeNameField.text = fn
                            }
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
                objectName: "browseButton"
                themeManager: root.themeManager
                variant: "secondary"
                text: qsTr("浏览")
                enabled: !root.running && root.writeTarget === 0
                onClicked: root.openOutFolderDialog()
            }
            ModernButton {
                objectName: "openOutButton"
                themeManager: root.themeManager
                variant: "secondary"
                text: qsTr("打开")
                // Q-D4：InPlace（覆盖原文件）模式无输出目录可打开，必须禁用；
                // 否则打开按钮会指向陈旧目录
                enabled: outDirField.text.length > 0 && root.writeTarget === 0
                ToolTip.text: qsTr("在资源管理器中打开输出目录")
                ToolTip.visible: hovered
                ToolTip.delay: 600
                // Q-D4：AppConfig.openFileLocation 对非 ASCII 路径做原生处理
                // （fromNativeSeparators/toNativeSeparators + /select 定位），
                // 比手工拼 "file:///" 再经 openUrlExternally 转码可靠
                onClicked: AppConfig.openFileLocation(outDirField.text)
            }
            ModernButton {
                objectName: "startButton"
                themeManager: root.themeManager
                variant: "primary"
                text: qsTr("开始去重")
                enabled: !root.running
                onClicked: root.startDedup()
            }
            ModernButton {
                objectName: "stopButton"
                themeManager: root.themeManager
                variant: "danger"
                text: qsTr("停止")
                enabled: root.running
                onClicked: root.stopDedup()
            }
        }
    }

    // ── 对话框 ──
    FileDialog {
        id: fileDialog
        objectName: "fileDialog"
        title: qsTr("选择字典文件")
        fileMode: FileDialog.OpenFiles
        // 初始绑定在组件创建时求值一次即可；之后每次打开前由 openFileDialog()
        // 按需回填上次目录。直接在 QML 里写 currentFolder: { ... undefined }
        // 会每次求值都报 Unable to assign [undefined] to QUrl。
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
                root.targetModel().addPaths(paths)
            if (selectedFiles.length > 0) {
                AppConfig.setLastDialogDir("dicttool", String(selectedFiles[0]))
                AppConfig.saveDefault()
            }
        }
    }
    FolderDialog {
        id: folderDialog
        objectName: "folderDialog"
        title: qsTr("选择字典目录")
        Component.onCompleted: {
            const last = root.savedDialogFolder()
            if (last !== "")
                currentFolder = last
        }
        onAccepted: {
            root.targetModel().addPaths([String(selectedFolder)])
            AppConfig.setLastDialogDir("dicttool", String(selectedFolder))
            AppConfig.saveDefault()
        }
    }
    FolderDialog {
        id: outFolderDialog
        objectName: "outFolderDialog"
        title: qsTr("选择输出目录")
        onAccepted: {
            outDirField.text = AppConfig.fromFileUrl(String(selectedFolder))
        }
    }

    Dialog {
        id: errorDialog
        objectName: "dedupErrorDialog"
        title: qsTr("去重参数有误")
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
                    objectName: "dedupErrorLabel"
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
        // 顶部的 Component.onCompleted 会被本处的同名处理器吞掉（QML 同一对象
        // 只保留一个 onCompleted），启动预估触发统一放在这里。
        root.requestEstimateSoon()
    }
}
