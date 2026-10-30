import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import WifiTools

ColumnLayout {
    id: root

    required property var targetModel
    required property var themeManager
    property bool running: false
    property var addHandshakeDialog: null
    property var addHandshakeFolderDialog: null

    // 名字掩码全局开关（表头小眼睛 👁 切换，隐藏后半部分防泄露）
    property bool maskNames: false

    // 密码掩码全局开关（表头小眼睛 👁 切换）
    property bool maskPasswords: false

    // MAC 掩码全局开关（表头小眼睛 👁 切换）
    property bool maskMacs: false

    // ── 多列列宽动态可调管理（像素值，带最小/最大限制，支持表头手柄平滑拖拽与双击复位） ──
    property real colNameWidth: 320
    property bool userAdjustedColName: false
    property real colMacWidth: 135
    property real colPasswordWidth: 140
    property real colRssiWidth: 90
    property real colChannelWidth: 80
    property real colStatusWidth: 50
    property real colActionWidth: 30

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

    // 针对抓包文件名脱敏（保留扩展名）
    function maskedFileName(name) {
        if (!name)
            return "";
        let dotIdx = name.lastIndexOf('.');
        if (dotIdx > 0) {
            let base = name.substring(0, dotIdx);
            let ext = name.substring(dotIdx);
            return maskedName(base) + ext;
        }
        return maskedName(name);
    }

    // 脱敏 MAC 地址展示（隐藏前面全部字母，保留末尾两位用于区分，防硬件泄露）
    function maskedMac(mac) {
        if (!mac || mac.length < 17)
            return "••:••:••:••:••:••";
        return "••:••:••:••:••:" + mac.substring(15);
    }

    // 自动根据容器宽度撑满 Col 1（仅当用户尚未手动拖拽固定 Col 1 时自适应）
    function autoFitColName() {
        let remain = root.width - 24 - 16 - (colMacWidth + colRssiWidth + colChannelWidth + colPasswordWidth + colStatusWidth + colActionWidth);
        colNameWidth = Math.max(140, Math.floor(remain));
    }

    onWidthChanged: {
        if (!userAdjustedColName) {
            autoFitColName();
        } else {
            let remain = root.width - 24 - 16 - (colMacWidth + colRssiWidth + colChannelWidth + colPasswordWidth + colStatusWidth + colActionWidth);
            if (colNameWidth > remain) {
                colNameWidth = Math.max(140, Math.floor(remain));
            }
        }
    }
    Component.onCompleted: {
        autoFitColName();
    }

    // 冒泡信号
    signal convertMergeRequested(var files)
    signal addToRanRequested(string line)
    signal addToCrackedRequested(string line)
    signal removeFromRanRequested(string mac, string essid)
    signal removeFromCrackedRequested(string mac, string essid)
    signal exportCrackedResult(int count, string path)

    /// 导出/复制等全局弹出式提示
    function showExportHint(msg, ok) {
        toastPopup.show(msg, ok);
    }

    /// 响应外部（如右侧卡片）的导出已破解请求
    function requestExportCracked() {
        if (root.targetModel.crackedCount <= 0) {
            root.showExportHint(qsTr("没有已破解的 AP 可导出"), false);
            root.exportCrackedResult(0, "");
            return;
        }
        exportCrackedDialog.openAtSaved();
    }

    spacing: 8

    // ── 外部卡片容器 ──
    Rectangle {
        Layout.fillWidth: true
        Layout.fillHeight: true
        radius: root.themeManager.radiusLarge
        color: root.themeManager.surfaceAlt
        clip: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 8

            // ── 顶部操作栏 Row 1：添加按钮（左侧）+ 辅助操作 / 状态过滤 / 搜索框（靠右对齐）──
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                // 左侧主操作: + 添加握手包 (支持添加文件与文件夹)
                Button {
                    id: addHandshakeButton
                    objectName: "addHandshakeButton"
                    text: root.addHandshakeFolderDialog ? qsTr("+ 添加握手包 ▾") : qsTr("+ 添加握手包")
                    implicitHeight: 28
                    enabled: !root.running
                    font.pixelSize: root.themeManager.fontSize(12)
                    font.bold: true
                    palette.button: root.themeManager.accent
                    palette.buttonText: "#FFFFFF"
                    onClicked: {
                        if (root.addHandshakeFolderDialog) {
                            addHandshakeMenu.open();
                        } else if (root.addHandshakeDialog) {
                            root.addHandshakeDialog.openAtSaved();
                        }
                    }

                    Menu {
                        id: addHandshakeMenu
                        y: parent.height + 4

                        MenuItem {
                            text: qsTr("📄 添加文件…")
                            onTriggered: {
                                if (root.addHandshakeDialog)
                                    root.addHandshakeDialog.openAtSaved();
                            }
                        }
                        MenuItem {
                            text: qsTr("📁 添加文件夹…")
                            onTriggered: {
                                if (root.addHandshakeFolderDialog)
                                    root.addHandshakeFolderDialog.openAtSaved();
                            }
                        }
                    }
                }

                // 分割条 1: 隔开辅助操作与状态过滤
                Rectangle {
                    Layout.preferredWidth: 1
                    Layout.preferredHeight: 18
                    color: root.themeManager.border
                }

                // 筛选切片胶囊组 (Filter Chips)：靠右与搜索框相邻
                RowLayout {
                    spacing: 4

                    ChipButton {
                        chipKey: "all"
                        chipText: qsTr("全部")
                        chipCount: root.targetModel.totalCount
                    }
                    ChipButton {
                        chipKey: "pending"
                        chipText: qsTr("待跑")
                        chipCount: root.targetModel.pendingCount
                        chipColor: root.themeManager.info
                    }
                    ChipButton {
                        chipKey: "running"
                        chipText: qsTr("正在跑")
                        chipCount: root.targetModel.runningCount
                        chipColor: root.themeManager.accent
                    }
                    ChipButton {
                        chipKey: "cracked"
                        chipText: qsTr("已破解")
                        chipCount: root.targetModel.crackedCount
                        chipColor: root.themeManager.success
                    }
                    ChipButton {
                        chipKey: "ran"
                        chipText: qsTr("已跑过")
                        chipCount: root.targetModel.ranCount
                        chipColor: root.themeManager.warning
                    }
                    ChipButton {
                        chipKey: "skipped"
                        chipText: qsTr("已排除")
                        chipCount: root.targetModel.skippedCount
                        chipColor: root.themeManager.textDisabled
                    }
                }

                // 中间弹性占位：将右侧全部控件推至靠右对齐
                Item {
                    Layout.fillWidth: true
                }

                RowLayout {
                    spacing: 4
                    // 右侧靠右操作 0: 全部记录到跑过（自适应文字宽度，低调精致微圆角样式）
                    Button {
                        id: addAllToRanButton
                        objectName: "tableAddToRanButton"
                        implicitHeight: 26
                        padding: 0
                        leftPadding: 8
                        rightPadding: 8
                        hoverEnabled: true
                        enabled: !root.running
                        implicitWidth: addAllToRanContent.implicitWidth + 16

                        contentItem: Text {
                            id: addAllToRanContent
                            text: qsTr("全部记到跑过")
                            font.pixelSize: root.themeManager.fontSize(11)
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            color: !addAllToRanButton.enabled ? root.themeManager.textDisabled : (addAllToRanButton.hovered ? root.themeManager.textPrimary : root.themeManager.textSecondary)
                        }

                        background: Rectangle {
                            radius: root.themeManager.radiusSmall
                            color: addAllToRanButton.down ? root.themeManager.surfaceHover : (addAllToRanButton.hovered ? Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.06) : root.themeManager.surface)
                            border.width: 1
                            border.color: addAllToRanButton.hovered ? root.themeManager.accent : root.themeManager.border
                        }

                        ToolTip.visible: hovered
                        ToolTip.delay: 500
                        ToolTip.text: qsTr("把当前列表中未破解的 AP 全部记录到「已跑过」中")

                        onClicked: root.addToRanRequested("")
                    }

                    // 右侧靠右操作 1: 全部折叠（始终可见，自适应文字宽度，低调精致微圆角样式）
                    Button {
                        id: toggleCollapseButton
                        objectName: "toggleCollapseButton"
                        implicitHeight: 26
                        padding: 0
                        leftPadding: 8
                        rightPadding: 8
                        hoverEnabled: true
                        implicitWidth: collapseContent.implicitWidth + 16
                        property bool allFolded: false

                        contentItem: Text {
                            id: collapseContent
                            text: toggleCollapseButton.allFolded ? qsTr("全部展开") : qsTr("全部折叠")
                            font.pixelSize: root.themeManager.fontSize(11)
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            color: toggleCollapseButton.hovered ? root.themeManager.textPrimary : root.themeManager.textSecondary
                        }

                        background: Rectangle {
                            radius: root.themeManager.radiusSmall
                            color: toggleCollapseButton.down ? root.themeManager.surfaceHover : (toggleCollapseButton.hovered ? Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.06) : root.themeManager.surface)
                            border.width: 1
                            border.color: toggleCollapseButton.hovered ? root.themeManager.accent : root.themeManager.border
                        }

                        onClicked: {
                            if (root.targetModel.hideParent) {
                                root.targetModel.hideParent = false;
                            }
                            if (allFolded) {
                                root.targetModel.expandAll();
                                allFolded = false;
                            } else {
                                root.targetModel.collapseAll();
                                allFolded = true;
                            }
                        }
                    }

                    // 右侧靠右操作 2: 清空（自适应文字宽度，低调精致微圆角样式）
                    Button {
                        id: clearAllButton
                        objectName: "clearAllButton"
                        implicitHeight: 26
                        padding: 0
                        leftPadding: 8
                        rightPadding: 8
                        hoverEnabled: true
                        enabled: !root.running
                        implicitWidth: clearContent.implicitWidth + 16

                        contentItem: Text {
                            id: clearContent
                            text: qsTr("清空")
                            font.pixelSize: root.themeManager.fontSize(11)
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            color: !clearAllButton.enabled ? root.themeManager.textDisabled : (clearAllButton.hovered ? root.themeManager.error : root.themeManager.textSecondary)
                        }

                        background: Rectangle {
                            radius: root.themeManager.radiusSmall
                            color: clearAllButton.down ? root.themeManager.surfaceHover : (clearAllButton.hovered ? Qt.rgba(root.themeManager.error.r, root.themeManager.error.g, root.themeManager.error.b, 0.08) : root.themeManager.surface)
                            border.width: 1
                            border.color: clearAllButton.hovered ? root.themeManager.error : root.themeManager.border
                        }

                        onClicked: root.targetModel.clear()
                    }
                }

                // 分割条 1: 隔开辅助操作与状态过滤
                Rectangle {
                    Layout.preferredWidth: 1
                    Layout.preferredHeight: 18
                    color: root.themeManager.border
                }
                // 搜索框（默认只显示 🔍 图标，靠右显示，点击后向左展开并悬浮在上层，点击外部自动收起）
                Item {
                    id: searchAnchor
                    Layout.preferredWidth: 26
                    Layout.preferredHeight: 26
                    z: 50 // 保证悬浮在最上层

                    // 默认状态：靠右的 26x26 搜索图标按钮
                    Rectangle {
                        id: searchIconBtn
                        anchors.fill: parent
                        radius: root.themeManager.radiusSmall
                        color: searchPopup.opened ? root.themeManager.surfaceHover : (searchBtnHover.hovered ? root.themeManager.surfaceHover : root.themeManager.surface)
                        border.width: 1
                        border.color: (searchInput.text.length > 0 || searchPopup.opened) ? root.themeManager.accent : (searchBtnHover.hovered ? root.themeManager.accent : root.themeManager.border)

                        HoverHandler {
                            id: searchBtnHover
                        }

                        Text {
                            anchors.centerIn: parent
                            text: "🔍"
                            font.pixelSize: root.themeManager.fontSize(11)
                            color: (searchInput.text.length > 0 || searchPopup.opened || searchBtnHover.hovered) ? root.themeManager.accent : root.themeManager.textSecondary
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse && !searchPopup.opened
                            ToolTip.text: searchInput.text.length > 0 ? qsTr("搜索中：%1（点击查看）").arg(searchInput.text) : qsTr("搜索 WIFI / MAC…")
                            ToolTip.delay: 300
                            onClicked: {
                                if (searchPopup.opened)
                                    searchPopup.close();
                                else
                                    searchPopup.open();
                            }
                        }
                    }

                    // 悬浮在上层的搜索弹出层（点击外部任何地方自动平滑收起）
                    Popup {
                        id: searchPopup
                        x: -184 // 向左延伸，184 + 26 = 210px 宽
                        y: 0
                        width: 210
                        height: 26
                        padding: 0
                        margins: 0
                        modal: false
                        focus: true
                        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

                        background: Rectangle {
                            radius: root.themeManager.radiusSmall
                            color: root.themeManager.surface
                            border.width: 1
                            border.color: root.themeManager.accent

                            // 立体投影
                            Rectangle {
                                z: -1
                                anchors.fill: parent
                                anchors.margins: -1
                                radius: parent.radius
                                color: Qt.rgba(0, 0, 0, root.themeManager.isDark ? 0.45 : 0.12)
                            }
                        }

                        onOpened: {
                            searchInput.forceActiveFocus();
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 6
                            anchors.rightMargin: 6
                            spacing: 4

                            Text {
                                text: "🔍"
                                font.pixelSize: root.themeManager.fontSize(11)
                                Layout.alignment: Qt.AlignVCenter
                                color: root.themeManager.accent
                            }

                            TextInput {
                                id: searchInput
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                verticalAlignment: TextInput.AlignVCenter
                                font.pixelSize: root.themeManager.fontSize(11)
                                color: root.themeManager.textPrimary
                                selectByMouse: true
                                onTextChanged: root.targetModel.searchKeyword = text

                                Keys.onEscapePressed: {
                                    searchPopup.close();
                                }

                                Text {
                                    anchors.fill: parent
                                    verticalAlignment: Text.AlignVCenter
                                    text: qsTr("输入 WIFI名称 / MAC 过滤显示…")
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    elide: Text.ElideRight
                                    color: root.themeManager.textDisabled
                                    visible: !searchInput.text
                                }
                            }

                            Button {
                                visible: searchInput.text.length > 0
                                flat: true
                                implicitWidth: 14
                                implicitHeight: 14
                                padding: 0
                                text: "✕"
                                font.pixelSize: root.themeManager.fontSize(10)
                                palette.buttonText: root.themeManager.textSecondary
                                onClicked: {
                                    searchInput.text = "";
                                    root.targetModel.searchKeyword = "";
                                    searchInput.forceActiveFocus();
                                }
                            }
                        }
                    }
                }
            }

            // ── 表头 (Table Header，各列支持右侧拖拽调节宽度、双击复位) ──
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
                    spacing: 0

                    // Col 1: WIFI 名称 / 文件（可调节宽度，右边界手柄平滑向右扩展）
                    Item {
                        Layout.preferredWidth: root.colNameWidth
                        Layout.minimumWidth: 140
                        Layout.maximumWidth: 800
                        Layout.fillHeight: true
                        clip: true

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 4
                            anchors.rightMargin: 6
                            spacing: 6

                            ModernCheck {
                                Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                                themeManager: root.themeManager
                                checked: root.targetModel.allEnabled
                                enabled: !root.running
                                onToggled: root.targetModel.selectAll(checked)
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("全选/全不选")
                            }

                            Label {
                                Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                                text: qsTr("文件/WIFI 名称")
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

                        // Col 1 右边缘把手：向右拉增加名称列宽，双击自适应复位
                        HeaderResizer {
                            invert: false
                            minVal: 140
                            maxVal: 800
                            defaultVal: 320
                            currentVal: root.colNameWidth
                            onValueChanged: val => {
                                root.userAdjustedColName = true;
                                root.colNameWidth = val;
                            }
                            onResetDefault: {
                                root.userAdjustedColName = false;
                                root.autoFitColName();
                            }
                        }
                    }

                    // Col 2: 密码 (可调节宽度，含小眼睛 👁 切换掩码)
                    Item {
                        Layout.preferredWidth: root.colPasswordWidth
                        Layout.minimumWidth: root.colPasswordWidth
                        Layout.maximumWidth: root.colPasswordWidth
                        Layout.fillHeight: true

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 6
                            anchors.rightMargin: 6
                            spacing: 4

                            Label {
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
                            invert: false
                            minVal: 90
                            maxVal: 360
                            defaultVal: 140
                            currentVal: root.colPasswordWidth
                            onValueChanged: val => root.colPasswordWidth = val
                            onResetDefault: root.colPasswordWidth = 140
                        }
                    }

                    // Col 3: 路由器 MAC (含小眼睛 👁 / 🙈 脱敏切换按钮，右边缘把手平滑调节)
                    Item {
                        Layout.preferredWidth: root.colMacWidth
                        Layout.minimumWidth: root.colMacWidth
                        Layout.maximumWidth: root.colMacWidth
                        Layout.fillHeight: true

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 6
                            anchors.rightMargin: 6
                            spacing: 4

                            Label {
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

                        // Col 3 右边缘把手：向右拉增大 MAC 列宽，双击复位
                        HeaderResizer {
                            invert: false
                            minVal: 100
                            maxVal: 300
                            defaultVal: 160
                            currentVal: root.colMacWidth
                            onValueChanged: val => root.colMacWidth = val
                            onResetDefault: root.colMacWidth = 160
                        }
                    }

                    // Col 4: 信号强度 (dBm) (可调节宽度，支持双击复位)
                    Item {
                        Layout.preferredWidth: root.colRssiWidth
                        Layout.minimumWidth: root.colRssiWidth
                        Layout.maximumWidth: root.colRssiWidth
                        Layout.fillHeight: true

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 6
                            anchors.rightMargin: 6
                            spacing: 4

                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: qsTr("信号强度dBm")
                                font.bold: false
                                font.pixelSize: root.themeManager.fontSize(11)
                                font.weight: Font.Medium
                                color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                            }
                        }

                        HeaderResizer {
                            invert: false
                            minVal: 55
                            maxVal: 150
                            defaultVal: 72
                            currentVal: root.colRssiWidth
                            onValueChanged: val => root.colRssiWidth = val
                            onResetDefault: root.colRssiWidth = 72
                        }
                    }

                    // Col 5: 信道 (可调节宽度，支持双击复位)
                    Item {
                        Layout.preferredWidth: root.colChannelWidth
                        Layout.minimumWidth: root.colChannelWidth
                        Layout.maximumWidth: root.colChannelWidth
                        Layout.fillHeight: true

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 6
                            anchors.rightMargin: 6
                            spacing: 4

                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignLeft
                                text: qsTr("频率/信道")
                                font.bold: false
                                font.pixelSize: root.themeManager.fontSize(11)
                                font.weight: Font.Medium
                                color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                            }
                        }

                        HeaderResizer {
                            invert: false
                            minVal: 55
                            maxVal: 160
                            defaultVal: 80
                            currentVal: root.colChannelWidth
                            onValueChanged: val => root.colChannelWidth = val
                            onResetDefault: root.colChannelWidth = 80
                        }
                    }

                    // Col 6: 状态 (可调节宽度)
                    Item {
                        Layout.preferredWidth: root.colStatusWidth
                        Layout.minimumWidth: root.colStatusWidth
                        Layout.maximumWidth: root.colStatusWidth
                        Layout.fillHeight: true

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 4
                            anchors.rightMargin: 4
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
                            invert: false
                            minVal: 55
                            maxVal: 180
                            defaultVal: 78
                            currentVal: root.colStatusWidth
                            onValueChanged: val => root.colStatusWidth = val
                            onResetDefault: root.colStatusWidth = 78
                        }
                    }

                    // Col 7: 操作 (固定宽度)
                    Item {
                        Layout.preferredWidth: root.colActionWidth
                        Layout.minimumWidth: root.colActionWidth
                        Layout.maximumWidth: root.colActionWidth
                        Layout.fillHeight: true

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 4
                            anchors.rightMargin: 4
                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: qsTr("操作")
                                font.bold: false
                                font.pixelSize: root.themeManager.fontSize(11)
                                font.weight: Font.Medium
                                color: Qt.rgba(root.themeManager.textPrimary.r, root.themeManager.textPrimary.g, root.themeManager.textPrimary.b, 0.85)
                            }
                        }
                    }

                    // 弹性空白吸收项：将左侧各列按固定/首选宽度自然从左至右排布，右侧多余空间由它吸收
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                    }
                }
            }

            // ── 表格主体 (ListView 扁平呈现层级树，父子级视觉强烈分明) ──
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ListView {
                    id: targetListView
                    objectName: "crackTargetListView"
                    anchors.fill: parent
                    anchors.rightMargin: 12
                    model: root.targetModel
                    clip: true
                    spacing: 2

                    // ── 保持视图滚动位置（避免切换选项、过滤、折叠时视图猛然跳回顶部） ──
                    property real savedContentY: 0
                    property int savedTopIndex: 0
                    property bool needRestoreScroll: false

                    Connections {
                        target: root.targetModel
                        function onModelAboutToBeReset() {
                            targetListView.savedContentY = targetListView.contentY;
                            let idx = targetListView.indexAt(20, targetListView.contentY + 8);
                            targetListView.savedTopIndex = idx >= 0 ? idx : 0;
                            targetListView.needRestoreScroll = (targetListView.savedContentY > 5);
                        }
                        function onModelReset() {
                            if (!targetListView.needRestoreScroll)
                                return;
                            let prevY = targetListView.savedContentY;
                            let prevIdx = targetListView.savedTopIndex;
                            Qt.callLater(() => {
                                if (targetListView.count <= 0) {
                                    targetListView.needRestoreScroll = false;
                                    return;
                                }
                                let maxY = Math.max(0, targetListView.contentHeight - targetListView.height);
                                if (maxY > 0 && prevY <= maxY) {
                                    targetListView.contentY = prevY;
                                } else if (prevIdx >= 0 && prevIdx < targetListView.count) {
                                    targetListView.positionViewAtIndex(prevIdx, ListView.Beginning);
                                } else if (maxY > 0) {
                                    targetListView.contentY = maxY;
                                }
                                targetListView.needRestoreScroll = false;
                            });
                        }
                    }

                    onContentHeightChanged: {
                        if (needRestoreScroll && contentHeight > height) {
                            let maxY = Math.max(0, contentHeight - height);
                            contentY = Math.min(maxY, savedContentY);
                            needRestoreScroll = false;
                        }
                    }

                    ScrollBar.vertical: ScrollBar {
                        parent: targetListView.parent
                        anchors.top: targetListView.top
                        anchors.bottom: targetListView.bottom
                        anchors.left: targetListView.right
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

                    // 拖拽放入抓包文件或目录
                    DropArea {
                        anchors.fill: parent
                        enabled: !root.running
                        onEntered: drag => {
                            if (drag.hasUrls)
                                drag.accept(Qt.CopyAction);
                        }
                        onDropped: drop => {
                            let urls = [];
                            for (const url of drop.urls) {
                                urls.push(url.toString());
                            }
                            if (urls.length > 0) {
                                let newPackets = root.targetModel.addPaths(urls);
                                if (newPackets.length > 0) {
                                    root.convertMergeRequested(newPackets);
                                    root.showExportHint(qsTr("已加载 %1 个抓包/哈希文件").arg(newPackets.length), true);
                                } else {
                                    root.showExportHint(qsTr("未找到有效的抓包或哈希文件 (.pcap/.cap/.pcapng/.hccapx/.hc22000)"), false);
                                }
                            }
                        }
                    }

                    // 列表空白处右键菜单
                    MouseArea {
                        anchors.fill: parent
                        z: -1
                        acceptedButtons: Qt.RightButton
                        onClicked: tableContextMenu.popup()
                    }

                    delegate: Rectangle {
                        id: rowItem
                        width: ListView.view.width
                        // 父节点高度 34px，子节点高度 30px（更紧凑舒适）
                        height: isFile ? 34 : 30
                        radius: root.themeManager.radiusSmall
                        clip: true

                        readonly property bool isFile: model.nodeType === 0
                        readonly property bool isDuplicate: !isFile && model.duplicate
                        readonly property bool isSkipped: !isFile && (model.skipped || model.cracked)
                        readonly property bool dimmed: root.targetModel.filterSkipped && isSkipped

                        // 行内右键快捷菜单 + 父项整行点击折叠/展开
                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            cursorShape: isFile ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: mouse => {
                                if (mouse.button === Qt.RightButton) {
                                    if (isFile) {
                                        fileContextMenu.showMenu(model.fileIndex, model.filePath, model.fileName, model.isDir);
                                    } else {
                                        wifiContextMenu.showMenu(model.fileIndex, model.wifiIndex, model.essid, model.macFormatted, model.password, model.cracked, model.skipped, model.line, model.filePath, model.fileName, model.enabled);
                                    }
                                } else if (mouse.button === Qt.LeftButton) {
                                    if (isFile) {
                                        root.targetModel.toggleExpanded(model.fileIndex);
                                    }
                                }
                            }
                        }

                        // ── 背景色设计：父项采用实体色，子项统一透明底色（去掉颜色交错斑马纹，悬停时高亮） ──
                        color: {
                            if (rowHover.hovered)
                                return root.themeManager.surfaceHover;
                            if (isFile) {
                                return root.themeManager.isDark ? "#333139" : "#FEF7FF";
                            }
                            return "transparent";
                        }
                        border.width: isFile ? 1 : 0
                        border.color: isFile ? Qt.rgba(root.themeManager.border.r, root.themeManager.border.g, root.themeManager.border.b, 0.35) : "transparent"
                        opacity: isDuplicate ? 0.52 : (dimmed ? 0.7 : 1.0)

                        HoverHandler {
                            id: rowHover
                        }

                        // ── 父节点左侧高亮主色指示条（Accent Strip），瞬间锚定文件组 ──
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

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            spacing: 0

                            // ═════════════════════════════════════════════════
                            // Col 1: WIFI 名称 / 文件 (根据 isFile 区分树状排版)
                            // ═════════════════════════════════════════════════
                            Item {
                                Layout.preferredWidth: root.colNameWidth
                                Layout.minimumWidth: 140
                                Layout.maximumWidth: 800
                                Layout.fillHeight: true
                                clip: true

                                // ── 父节点渲染（抓包文件容器行）──
                                RowLayout {
                                    visible: isFile
                                    anchors.fill: parent
                                    anchors.leftMargin: 4
                                    anchors.rightMargin: 6
                                    spacing: 6

                                    // 折叠/展开指示三角
                                    Rectangle {
                                        width: 20
                                        height: 20
                                        radius: root.themeManager.radiusSmall
                                        color: "transparent"

                                        Text {
                                            anchors.centerIn: parent
                                            text: model.expanded ? "▼" : "▶"
                                            font.pixelSize: root.themeManager.fontSize(10)
                                            color: rowHover.hovered ? root.themeManager.textPrimary : root.themeManager.textSecondary
                                        }
                                    }

                                    ModernCheck {
                                        themeManager: root.themeManager
                                        checkState: model.partiallyChecked ? Qt.PartiallyChecked : (model.enabled ? Qt.Checked : Qt.Unchecked)
                                        enabled: !root.running
                                        onToggled: root.targetModel.setFileEnabled(model.fileIndex, checked)
                                    }

                                    // 文件夹图标与握手包徽章
                                    Row {
                                        spacing: 4
                                        Layout.alignment: Qt.AlignVCenter
                                        ToolTip.visible: fileBadgeHover.hovered
                                        ToolTip.delay: 200
                                        ToolTip.text: model.isDir ? qsTr("目录：%1\n包含抓包：%2 个\n包含 WIFI 目标：%3 个\n转换状态：%4\n路径：%5").arg(model.fileName).arg(model.packetCount).arg(model.wifiCount).arg(model.status).arg(model.filePath) : qsTr("抓包文件：%1\n包含 WIFI 目标：%2 个\n转换状态：%3\n路径：%4").arg(model.fileName).arg(model.wifiCount).arg(model.status).arg(model.filePath)

                                        HoverHandler {
                                            id: fileBadgeHover
                                            cursorShape: Qt.PointingHandCursor
                                        }

                                        Text {
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: "📁"
                                            font.pixelSize: root.themeManager.fontSize(14)
                                        }

                                        Rectangle {
                                            anchors.verticalCenter: parent.verticalCenter
                                            implicitWidth: fileBadgeText.implicitWidth + 8
                                            implicitHeight: 18
                                            radius: root.themeManager.radiusSmall
                                            color: Qt.rgba(root.themeManager.accent.r, root.themeManager.accent.g, root.themeManager.accent.b, 0.12)

                                            Text {
                                                id: fileBadgeText
                                                anchors.centerIn: parent
                                                text: model.isDir ? qsTr("目录") : qsTr("握手包")
                                                font.pixelSize: root.themeManager.fontSize(10)
                                                font.bold: true
                                                color: root.themeManager.accent
                                            }
                                        }
                                    }

                                    // 文件名（加粗突显）
                                    Label {
                                        Layout.fillWidth: true
                                        text: root.maskNames ? root.maskedFileName(model.fileName) : model.fileName
                                        font.bold: true
                                        font.pixelSize: root.themeManager.fontSize(12)
                                        elide: Text.ElideRight
                                        color: root.themeManager.textPrimary
                                        ToolTip.visible: fileHover.hovered
                                        ToolTip.text: model.filePath
                                        ToolTip.delay: 400
                                        HoverHandler {
                                            id: fileHover
                                        }
                                    }
                                }

                                // ── 子节点渲染（WiFi 目标行：带经典的 └─ 树形引导线）──
                                RowLayout {
                                    visible: !isFile
                                    anchors.fill: parent
                                    anchors.leftMargin: root.targetModel.hideParent ? 4 : 0
                                    anchors.rightMargin: 6
                                    spacing: 6

                                    // 树状分支连接区 (36px 宽，在隐藏父项时收起)
                                    Item {
                                        visible: !root.targetModel.hideParent
                                        Layout.preferredWidth: visible ? 36 : 0
                                        Layout.fillHeight: true

                                        // 垂直导向线（从顶部延伸至行中）
                                        Rectangle {
                                            x: 18
                                            y: 0
                                            width: 1
                                            height: parent.height / 2
                                            color: root.themeManager.border
                                            opacity: 0.6
                                        }

                                        // 水平转角线（延伸至复选框）
                                        Rectangle {
                                            x: 18
                                            y: Math.floor(parent.height / 2)
                                            width: 16
                                            height: 1
                                            color: root.themeManager.border
                                            opacity: 0.6
                                        }
                                    }

                                    ModernCheck {
                                        themeManager: root.themeManager
                                        checked: model.enabled
                                        enabled: !root.running
                                        onToggled: root.targetModel.setWifiEnabled(model.fileIndex, model.wifiIndex, checked)
                                    }

                                    // 状态点与 WiFi 质量图标（鼠标悬停直观展示握手质量评分）
                                    Row {
                                        spacing: 4
                                        Layout.alignment: Qt.AlignVCenter
                                        ToolTip.visible: qualityHover.hovered
                                        ToolTip.delay: 200
                                        ToolTip.text: {
                                            let s = model.qualityScore;
                                            let t = model.handshakeType;
                                            let lines = [];
                                            if (t === "PMKID" || s >= 50) {
                                                lines.push(qsTr("握手质量：⭐ 极高 (PMKID · %1 分)").arg(s));
                                                lines.push(qsTr("免客户端无感握手包，碰撞成功率最高且无网络丢包风险"));
                                            } else if (s >= 30) {
                                                lines.push(qsTr("握手质量：⭐ 优良 (EAPOL 四次握手 · %1 分)").arg(s));
                                                lines.push(qsTr("包含完整的客户端关联与四次握手认证帧，校验可靠"));
                                            } else if (s >= 10) {
                                                lines.push(qsTr("握手质量：良 (EAPOL 握手 · %1 分)").arg(s));
                                                lines.push(qsTr("抓包数据完整可用，包含密码验证 MIC"));
                                            } else {
                                                lines.push(qsTr("握手质量：有效握手 (EAPOL M1+M2 核心帧 · %1 分)").arg(s));
                                                lines.push(qsTr("捕获到 AP 与客户端的核心握手帧与 MIC，完全可用于离线破解"));
                                                lines.push(qsTr("（注：0 分为算法相对授权握手的基准权重，非损坏坏包）"));
                                            }

                                            if (model.duplicate) {
                                                lines.push(qsTr("⚠️ 次优重复项：同 AP 已自动优选更优质的握手记录参与跑包"));
                                            }
                                            return lines.join("\n");
                                        }

                                        HoverHandler {
                                            id: qualityHover
                                            cursorShape: Qt.PointingHandCursor
                                        }

                                        // 状态小圆点
                                        Rectangle {
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: 8
                                            height: 8
                                            radius: 4
                                            color: {
                                                if (model.cracked)
                                                    return root.themeManager.success;
                                                if (model.statusCode === 1)
                                                    return root.themeManager.accent; // 正在跑
                                                if (model.statusCode === 6)
                                                    return root.themeManager.info;   // 加载中
                                                if (model.duplicate)
                                                    return root.themeManager.textDisabled;
                                                return root.themeManager.border;
                                            }
                                        }

                                        // WiFi 信号图标
                                        Text {
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: "📶"
                                            font.pixelSize: root.themeManager.fontSize(11)
                                            color: model.cracked ? root.themeManager.success : root.themeManager.textSecondary
                                            opacity: model.duplicate ? 0.6 : 1.0
                                        }
                                    }

                                    // SSID 名称
                                    Label {
                                        text: root.maskNames ? root.maskedName(model.essid) : model.essid
                                        font.pixelSize: root.themeManager.fontSize(12)
                                        font.bold: model.statusCode === 1
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                        color: {
                                            if (model.cracked)
                                                return root.themeManager.success;
                                            if (model.statusCode === 1)
                                                return root.themeManager.accent;
                                            if (model.duplicate)
                                                return root.themeManager.textDisabled;
                                            if (dimmed)
                                                return root.themeManager.textDisabled;
                                            return root.themeManager.textPrimary;
                                        }
                                    }

                                    // 仅当为免客户端的特殊 PMKID 握手时显示醒目徽章（普通 EAPOL 为标准握手，不贴冗余标签）
                                    Rectangle {
                                        visible: model.handshakeType === "PMKID"
                                        implicitWidth: handshakeTypeText.implicitWidth + 8
                                        implicitHeight: 18
                                        radius: root.themeManager.radiusSmall
                                        color: Qt.rgba(root.themeManager.accent.r, root.themeManager.accent.g, root.themeManager.accent.b, 0.15)

                                        Text {
                                            id: handshakeTypeText
                                            anchors.centerIn: parent
                                            text: "PMKID"
                                            font.pixelSize: root.themeManager.fontSize(10)
                                            font.bold: true
                                            color: root.themeManager.accent
                                        }
                                    }

                                    // 若为次优重复项，追加醒目的 [重复] 标签
                                    Rectangle {
                                        visible: model.duplicate
                                        implicitWidth: dupTagText.implicitWidth + 6
                                        implicitHeight: 18
                                        radius: root.themeManager.radiusSmall
                                        color: Qt.rgba(root.themeManager.textDisabled.r, root.themeManager.textDisabled.g, root.themeManager.textDisabled.b, 0.15)

                                        Text {
                                            id: dupTagText
                                            anchors.centerIn: parent
                                            text: qsTr("重复")
                                            font.pixelSize: root.themeManager.fontSize(9)
                                            color: root.themeManager.textDisabled
                                        }
                                    }
                                }
                            }

                            // ═════════════════════════════════════════════════
                            // Col 2: 密码 (未破解显示 "-"，已破解绿色明文，支持掩码与复制)
                            // ═════════════════════════════════════════════════
                            Item {
                                Layout.preferredWidth: root.colPasswordWidth
                                Layout.minimumWidth: root.colPasswordWidth
                                Layout.maximumWidth: root.colPasswordWidth
                                Layout.fillHeight: true

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 6
                                    anchors.rightMargin: 6
                                    visible: !isFile
                                    spacing: 4

                                    Label {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        font.pixelSize: root.themeManager.fontSize(12)
                                        font.bold: model.cracked
                                        elide: Text.ElideRight
                                        text: {
                                            if (!model.cracked)
                                                return "-";
                                            if (root.maskPasswords)
                                                return "••••••••";
                                            return model.password.length > 0 ? model.password : qsTr("(已破无密)");
                                        }
                                        color: model.cracked ? root.themeManager.success : root.themeManager.textDisabled
                                    }

                                    // 复制按钮（仅在有明文密码时悬停显示）
                                    Button {
                                        visible: model.cracked && model.password.length > 0 && rowHover.hovered
                                        flat: true
                                        implicitWidth: 20
                                        implicitHeight: 20
                                        padding: 0
                                        text: "📋"
                                        font.pixelSize: root.themeManager.fontSize(11)
                                        ToolTip.visible: hovered
                                        ToolTip.text: qsTr("复制密码")
                                        onClicked: {
                                            root.targetModel.copyToClipboard(model.password);
                                            root.showExportHint(qsTr("已复制密码：%1").arg(model.password), true);
                                        }
                                    }
                                }
                            }

                            // ═════════════════════════════════════════════════
                            // Col 3: 路由器 MAC (等宽) / 文件目标数统计胶囊
                            // ═════════════════════════════════════════════════
                            Item {
                                Layout.preferredWidth: root.colMacWidth
                                Layout.minimumWidth: root.colMacWidth
                                Layout.maximumWidth: root.colMacWidth
                                Layout.fillHeight: true

                                // 子行：MAC 地址（支持小眼睛全局脱敏打码防截屏，右侧省略）
                                Label {
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.leftMargin: 6
                                    anchors.rightMargin: 6
                                    visible: !isFile
                                    text: root.maskMacs ? root.maskedMac(model.macFormatted) : model.macFormatted
                                    font.family: root.themeManager.monoFont
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    elide: Text.ElideRight
                                    color: {
                                        if (model.cracked)
                                            return root.themeManager.success;
                                        if (model.duplicate || dimmed)
                                            return root.themeManager.textDisabled;
                                        return root.themeManager.textPrimary;
                                    }
                                }
                            }

                            // ═════════════════════════════════════════════════
                            // Col 4: 信号强度 (dBm) (父行留空，子行显示并着色)
                            // ═════════════════════════════════════════════════
                            Item {
                                Layout.preferredWidth: root.colRssiWidth
                                Layout.minimumWidth: root.colRssiWidth
                                Layout.maximumWidth: root.colRssiWidth
                                Layout.fillHeight: true

                                Label {
                                    anchors.centerIn: parent
                                    visible: !isFile
                                    text: model.rssiText !== undefined ? model.rssiText : "—"
                                    font.family: root.themeManager.monoFont
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    font.bold: model.hasSignal && model.rssi >= -65
                                    color: {
                                        if (!model.hasSignal)
                                            return root.themeManager.textDisabled;
                                        if (model.rssi >= -55)
                                            return root.themeManager.success; // 强信号 绿
                                        if (model.rssi >= -70)
                                            return root.themeManager.textPrimary; // 中等信号
                                        return root.themeManager.warning; // 弱信号 警示色
                                    }
                                }
                            }

                            // ═════════════════════════════════════════════════
                            // Col 5: 信道 (父行留空，子行显示信道与频段)
                            // ═════════════════════════════════════════════════
                            Item {
                                Layout.preferredWidth: root.colChannelWidth
                                Layout.minimumWidth: root.colChannelWidth
                                Layout.maximumWidth: root.colChannelWidth
                                Layout.fillHeight: true

                                Label {
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.left: parent.left
                                    anchors.leftMargin: 6
                                    visible: !isFile
                                    text: model.channelText !== undefined ? model.channelText : "—"
                                    font.family: root.themeManager.monoFont
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    color: {
                                        if (!model.channel || model.channel <= 0)
                                            return root.themeManager.textDisabled;
                                        if (model.duplicate || dimmed)
                                            return root.themeManager.textDisabled;
                                        return root.themeManager.textSecondary;
                                    }
                                }
                            }

                            // ═════════════════════════════════════════════════
                            // Col 4: 状态 (彩色胶囊徽标)
                            // ═════════════════════════════════════════════════
                            Item {
                                Layout.preferredWidth: root.colStatusWidth
                                Layout.minimumWidth: root.colStatusWidth
                                Layout.maximumWidth: root.colStatusWidth
                                Layout.fillHeight: true

                                Rectangle {
                                    anchors.centerIn: parent
                                    width: Math.min(parent.width - 4, statusTextItem.implicitWidth + 12)
                                    implicitWidth: statusTextItem.implicitWidth + 12
                                    implicitHeight: 20
                                    radius: root.themeManager.radiusSmall
                                    clip: true
                                    color: {
                                        if (isFile) {
                                            if (model.status && (model.status.includes(qsTr("有效包")) || model.status === qsTr("已转换")))
                                                return Qt.rgba(root.themeManager.success.r, root.themeManager.success.g, root.themeManager.success.b, 0.15);
                                            if (model.status && (model.status.includes(qsTr("去重")) || model.status.includes(qsTr("加载中"))))
                                                return Qt.rgba(root.themeManager.info.r, root.themeManager.info.g, root.themeManager.info.b, 0.15);
                                            if (model.status === qsTr("无握手包"))
                                                return Qt.rgba(root.themeManager.warning.r, root.themeManager.warning.g, root.themeManager.warning.b, 0.15);
                                            if (model.status === qsTr("失败"))
                                                return Qt.rgba(root.themeManager.error.r, root.themeManager.error.g, root.themeManager.error.b, 0.15);
                                            return Qt.rgba(root.themeManager.textSecondary.r, root.themeManager.textSecondary.g, root.themeManager.textSecondary.b, 0.12);
                                        }
                                        // WiFi 状态
                                        switch (model.statusCode) {
                                        case 2: // 已破解
                                            return Qt.rgba(root.themeManager.success.r, root.themeManager.success.g, root.themeManager.success.b, 0.18);
                                        case 1: // 正在跑
                                            return Qt.rgba(root.themeManager.accent.r, root.themeManager.accent.g, root.themeManager.accent.b, 0.18);
                                        case 6: // 加载中
                                            return Qt.rgba(root.themeManager.info.r, root.themeManager.info.g, root.themeManager.info.b, 0.15);
                                        case 4: // 重复
                                        case 3: // 已跑过
                                        default:
                                            return "transparent";
                                        }
                                    }

                                    Text {
                                        id: statusTextItem
                                        anchors.centerIn: parent
                                        text: model.status
                                        font.pixelSize: root.themeManager.fontSize(11)
                                        font.bold: model.statusCode === 1 || model.statusCode === 2
                                        elide: Text.ElideRight
                                        width: Math.min(parent.width - 4, implicitWidth)
                                        horizontalAlignment: Text.AlignHCenter
                                        color: {
                                            if (isFile) {
                                                if (model.status && (model.status.includes(qsTr("有效包")) || model.status === qsTr("已转换")))
                                                    return root.themeManager.success;
                                                if (model.status && (model.status.includes(qsTr("去重")) || model.status.includes(qsTr("加载中"))))
                                                    return root.themeManager.info;
                                                if (model.status === qsTr("无握手包"))
                                                    return root.themeManager.warning;
                                                if (model.status === qsTr("失败"))
                                                    return root.themeManager.error;
                                                return root.themeManager.textSecondary;
                                            }
                                            switch (model.statusCode) {
                                            case 2:
                                                return root.themeManager.success;   // 🟢已破解
                                            case 1:
                                                return root.themeManager.accent;    // 🔵正在跑
                                            case 6:
                                                return root.themeManager.info;      // 🔵加载中
                                            case 4:
                                                return root.themeManager.textDisabled; // ⚪重复
                                            case 3:
                                                return root.themeManager.textSecondary; // ⚪已跑过
                                            case 5:
                                                return root.themeManager.textDisabled; // ⚪未勾选
                                            default:
                                                return root.themeManager.textSecondary; // ⚪待跑
                                            }
                                        }
                                    }
                                }
                            }

                            // ═════════════════════════════════════════════════
                            // Col 5: 操作 (父行删除 ✕；子行 ＋/－)
                            // ═════════════════════════════════════════════════
                            Item {
                                Layout.preferredWidth: root.colActionWidth
                                Layout.minimumWidth: root.colActionWidth
                                Layout.maximumWidth: root.colActionWidth
                                Layout.fillHeight: true

                                // 父行删除文件按钮 ✕
                                Button {
                                    anchors.centerIn: parent
                                    visible: isFile && rowHover.hovered
                                    enabled: !root.running
                                    flat: true
                                    padding: 0
                                    implicitWidth: 22
                                    implicitHeight: 22
                                    text: "✕"
                                    font.pixelSize: root.themeManager.fontSize(12)
                                    palette.buttonText: root.themeManager.error
                                    ToolTip.text: qsTr("删除此抓包文件")
                                    ToolTip.visible: hovered
                                    onClicked: root.targetModel.removeFile(model.fileIndex)
                                }

                                // 子行加入/移出已跑过或已破解 ＋/－
                                Button {
                                    anchors.centerIn: parent
                                    visible: !isFile
                                    enabled: !root.running
                                    flat: true
                                    implicitWidth: 22
                                    implicitHeight: 22
                                    readonly property bool inRan: model.skipped && !model.cracked
                                    readonly property bool inCracked: model.cracked && model.skipped
                                    readonly property bool removeMode: inRan || inCracked
                                    text: removeMode ? "－" : "＋"
                                    font.pixelSize: root.themeManager.fontSize(12)
                                    palette.buttonText: removeMode ? root.themeManager.error : root.themeManager.textPrimary
                                    ToolTip.visible: hovered
                                    ToolTip.text: inCracked ? qsTr("从「已破解」中移除") : (inRan ? qsTr("从「已跑过」中移除") : (model.cracked ? qsTr("记录到「已破解」") : qsTr("记录到「已跑过」")))
                                    onClicked: {
                                        if (inCracked)
                                            root.removeFromCrackedRequested(model.mac, model.essid);
                                        else if (inRan)
                                            root.removeFromRanRequested(model.mac, model.essid);
                                        else if (model.cracked)
                                            root.addToCrackedRequested(model.line);
                                        else
                                            root.addToRanRequested(model.line);
                                    }
                                }
                            }

                            // 末尾弹性空白吸收项：与表头严格对齐
                            Item {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                            }
                        }
                    }
                }
            }

            // 底部拖拽说明
            Label {
                text: qsTr("拖拽握手包文件或文件夹到视图中即可自动解析与质量优选")
                color: root.themeManager.textDisabled
                font.pixelSize: root.themeManager.fontSize(11)
                Layout.alignment: Qt.AlignHCenter
            }
        }
    }

    component ChipButton: Button {
        id: chipBtn
        property string chipKey: "all"
        property string chipText: ""
        property int chipCount: 0
        property color chipColor: root.themeManager.textPrimary

        implicitHeight: 26
        checkable: true
        checked: root.targetModel.filterChip === chipKey
        font.pixelSize: root.themeManager.fontSize(11)
        hoverEnabled: true

        contentItem: RowLayout {
            spacing: 4
            Rectangle {
                width: 6
                height: 6
                radius: 3
                color: chipBtn.chipColor
                visible: chipBtn.chipKey !== "all"
            }
            Text {
                text: chipBtn.chipText + " " + chipBtn.chipCount
                font.pixelSize: root.themeManager.fontSize(11)
                font.bold: chipBtn.checked
                color: chipBtn.checked ? "#FFFFFF" : (chipBtn.hovered ? root.themeManager.textPrimary : root.themeManager.textSecondary)
            }
        }

        background: Rectangle {
            radius: root.themeManager.radiusMedium
            color: {
                if (chipBtn.checked)
                    return root.themeManager.accent;
                if (chipBtn.hovered)
                    return root.themeManager.surfaceHover;
                return "transparent";
            }
            border.width: chipBtn.checked ? 0 : 1
            border.color: root.themeManager.border
        }

        onClicked: root.targetModel.filterChip = chipKey
    }

    // ── 表头列宽调节把手组件 (HeaderResizer) ──
    // 采用绝对静止参考系（tableHeaderRect）与起始物理坐标基准，彻底消除正反馈跳跃与漂移
    component HeaderResizer: Item {
        id: resizer
        width: 8
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.rightMargin: -4
        z: 50

        property real minVal: 70
        property real maxVal: 400
        property real defaultVal: 150
        property bool invert: false
        property real currentVal: 150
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
            interval: 4500
            onTriggered: toastPopup.close()
        }

        function show(msg, ok) {
            messageText = msg;
            isSuccess = (ok !== false);
            toastPopup.open();
            toastAutoCloseTimer.restart();
        }
    }

    // 导出文件对话框
    FileDialog {
        id: exportCrackedDialog
        objectName: "exportCrackedDialog"
        title: qsTr("导出已破解到")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "txt"
        nameFilters: ["文本文件 (*.txt)", "所有文件 (*.*)"]
        property url lastFile: {
            const saved = AppConfig.lastDialogDir("export");
            return saved.length > 0 ? saved : ("file:///" + AppConfig.ensureOutputDir() + "/破解结果.txt");
        }
        function openAtSaved() {
            currentFile = lastFile;
            open();
        }
        onAccepted: {
            const raw = (selectedFile && selectedFile.toString().length > 0) ? selectedFile : currentFile;
            if (raw && raw.toString().length > 0) {
                lastFile = raw;
                AppConfig.setLastDialogDir("export", raw.toString());
                AppConfig.saveDefault();
            }
            const p = AppConfig.fromFileUrl(raw.toString());
            const n = root.targetModel.exportCracked(p, AppConfig.outFile, AppConfig.crackedFile);
            if (n < 0)
                root.showExportHint(qsTr("导出失败，请检查路径"), false);
            else if (n === 0)
                root.showExportHint(qsTr("没有已破解的 AP 可导出"), false);
            else
                root.showExportHint(qsTr("已导出 %1 个已破解 AP").arg(n), true);
            root.exportCrackedResult(n, p);
        }
    }

    // ═════════════════════════════════════════════════════════════════
    // 右键上下文菜单 (Context Menus)
    // ═════════════════════════════════════════════════════════════════

    // 1. WIFI 目标行右键菜单
    Menu {
        id: wifiContextMenu

        property int targetFileIndex: -1
        property int targetWifiIndex: -1
        property string targetEssid: ""
        property string targetMac: ""
        property string targetPassword: ""
        property bool targetCracked: false
        property bool targetSkipped: false
        property string targetLine: ""
        property string targetFilePath: ""
        property string targetFileName: ""
        property bool targetEnabled: false

        function showMenu(fIdx, wIdx, essid, mac, pwd, cracked, skipped, line, filePath, fileName, enabled) {
            targetFileIndex = fIdx;
            targetWifiIndex = wIdx;
            targetEssid = essid;
            targetMac = mac;
            targetPassword = pwd;
            targetCracked = cracked;
            targetSkipped = skipped;
            targetLine = line;
            targetFilePath = filePath;
            targetFileName = fileName;
            targetEnabled = enabled;
            popup();
        }

        MenuItem {
            text: qsTr("复制 WIFI 名称")
            onTriggered: {
                root.targetModel.copyToClipboard(wifiContextMenu.targetEssid);
                root.showExportHint(qsTr("已复制 WIFI 名称：%1").arg(wifiContextMenu.targetEssid), true);
            }
        }
        MenuItem {
            text: qsTr("复制 MAC 地址")
            onTriggered: {
                root.targetModel.copyToClipboard(wifiContextMenu.targetMac);
                root.showExportHint(qsTr("已复制 MAC 地址：%1").arg(wifiContextMenu.targetMac), true);
            }
        }
        MenuItem {
            text: qsTr("复制密码")
            enabled: wifiContextMenu.targetCracked && wifiContextMenu.targetPassword.length > 0
            onTriggered: {
                root.targetModel.copyToClipboard(wifiContextMenu.targetPassword);
                root.showExportHint(qsTr("已复制密码：%1").arg(wifiContextMenu.targetPassword), true);
            }
        }
        MenuItem {
            text: qsTr("复制完整记录 (名称 + MAC + 密码)")
            onTriggered: {
                let info = wifiContextMenu.targetEssid + "\t" + wifiContextMenu.targetMac;
                if (wifiContextMenu.targetCracked && wifiContextMenu.targetPassword.length > 0) {
                    info += "\t" + wifiContextMenu.targetPassword;
                }
                root.targetModel.copyToClipboard(info);
                root.showExportHint(qsTr("已复制完整记录"), true);
            }
        }

        MenuSeparator {}

        MenuItem {
            text: wifiContextMenu.targetSkipped ? qsTr("移出「已跑过」历史") : qsTr("手动标记为「已跑过」")
            onTriggered: {
                if (wifiContextMenu.targetSkipped) {
                    if (wifiContextMenu.targetCracked) {
                        root.removeFromCrackedRequested(wifiContextMenu.targetMac, wifiContextMenu.targetEssid);
                    } else {
                        root.removeFromRanRequested(wifiContextMenu.targetMac, wifiContextMenu.targetEssid);
                    }
                } else {
                    root.addToRanRequested(wifiContextMenu.targetLine);
                }
            }
        }

        MenuItem {
            text: qsTr("打开来源抓包文件位置")
            visible: wifiContextMenu.targetFilePath.length > 0
            onTriggered: AppConfig.openFileLocation(wifiContextMenu.targetFilePath)
        }

        MenuItem {
            text: qsTr("从列表中移除所属抓包文件 (%1)").arg(wifiContextMenu.targetFileName)
            visible: wifiContextMenu.targetFileIndex >= 0
            enabled: !root.running
            onTriggered: {
                let name = wifiContextMenu.targetFileName;
                root.targetModel.removeFile(wifiContextMenu.targetFileIndex);
                root.showExportHint(qsTr("已从列表中移除文件：%1").arg(name), true);
            }
        }

        MenuSeparator {}

        MenuItem {
            text: wifiContextMenu.targetEnabled ? qsTr("取消勾选此 WIFI") : qsTr("勾选此 WIFI")
            onTriggered: {
                root.targetModel.setWifiEnabled(wifiContextMenu.targetFileIndex, wifiContextMenu.targetWifiIndex, !wifiContextMenu.targetEnabled);
            }
        }
    }

    // 2. 抓包文件/目录父行右键菜单
    Menu {
        id: fileContextMenu

        property int targetFileIndex: -1
        property string targetFilePath: ""
        property string targetFileName: ""
        property bool targetIsDir: false

        function showMenu(fIdx, path, name, isDir) {
            targetFileIndex = fIdx;
            targetFilePath = path;
            targetFileName = name;
            targetIsDir = isDir || false;
            popup();
        }

        MenuItem {
            text: qsTr("打开所在文件夹")
            onTriggered: AppConfig.openFileLocation(fileContextMenu.targetFilePath)
        }
        MenuItem {
            text: fileContextMenu.targetIsDir ? qsTr("复制完整目录路径") : qsTr("复制完整文件路径")
            onTriggered: {
                root.targetModel.copyToClipboard(fileContextMenu.targetFilePath);
                root.showExportHint(fileContextMenu.targetIsDir ? qsTr("已复制目录路径") : qsTr("已复制文件路径"), true);
            }
        }
        MenuItem {
            text: fileContextMenu.targetIsDir ? qsTr("重新转换此目录") : qsTr("重新转换此文件")
            enabled: !root.running
            onTriggered: {
                let files = root.targetModel.packetFilesForIndex(fileContextMenu.targetFileIndex);
                if (files.length > 0)
                    root.convertMergeRequested(files);
                else
                    root.convertMergeRequested([fileContextMenu.targetFilePath]);
            }
        }

        MenuSeparator {}

        MenuItem {
            text: fileContextMenu.targetIsDir ? qsTr("全选此目录下的 WIFI") : qsTr("全选此文件下的 WIFI")
            enabled: !root.running
            onTriggered: root.targetModel.setFileEnabled(fileContextMenu.targetFileIndex, true)
        }
        MenuItem {
            text: fileContextMenu.targetIsDir ? qsTr("取消全选此目录下的 WIFI") : qsTr("取消全选此文件下的 WIFI")
            enabled: !root.running
            onTriggered: root.targetModel.setFileEnabled(fileContextMenu.targetFileIndex, false)
        }

        MenuSeparator {}

        MenuItem {
            text: fileContextMenu.targetIsDir ? qsTr("从列表中移除此目录") : qsTr("从列表中移除此文件")
            enabled: !root.running
            onTriggered: root.targetModel.removeFile(fileContextMenu.targetFileIndex)
        }
    }

    // 3. 表格空白区域右键菜单
    Menu {
        id: tableContextMenu

        MenuItem {
            text: qsTr("添加握手包文件…")
            enabled: !root.running
            onTriggered: {
                if (root.addHandshakeDialog)
                    root.addHandshakeDialog.openAtSaved();
            }
        }
        MenuItem {
            text: qsTr("添加握手包文件夹…")
            enabled: !root.running && root.addHandshakeFolderDialog !== null
            visible: root.addHandshakeFolderDialog !== null
            onTriggered: {
                if (root.addHandshakeFolderDialog)
                    root.addHandshakeFolderDialog.openAtSaved();
            }
        }

        MenuSeparator {}

        MenuItem {
            text: qsTr("全选所有目标")
            enabled: !root.running
            onTriggered: root.targetModel.selectAll(true)
        }
        MenuItem {
            text: qsTr("全不选")
            enabled: !root.running
            onTriggered: root.targetModel.selectAll(false)
        }
        MenuItem {
            text: qsTr("反选")
            enabled: !root.running
            onTriggered: root.targetModel.invertSelection()
        }

        MenuSeparator {}

        MenuItem {
            text: qsTr("清空所有抓包文件")
            enabled: !root.running && root.targetModel.fileCount > 0
            onTriggered: root.targetModel.clear()
        }
    }
}
