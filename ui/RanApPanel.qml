import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import WifiTools

ColumnLayout {
    id: root

    required property var ranModel
    required property var crackedModel
    required property var themeManager
    property bool running: false

    /// 「已跑过」列表内容变化（追加/删除/清空/加载）→ 主界面实时刷新 WIFI 列表「已跑过」标记
    signal ranHistoryChanged()
    /// 「已破解」列表内容变化 → 不实时反馈 WIFI 列表（已破解状态以跑包结果为准）
    signal crackedHistoryChanged()

    spacing: 12

    // ── 左右分栏：左「跑过文件」右「已破解文件」（同 握手包 页面布局）──
    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 8

        RanApListCard {
            Layout.fillWidth: true
            Layout.fillHeight: true
            title: qsTr("已跑过")
            modelObj: root.ranModel
            themeManager: root.themeManager
            running: root.running
            objectName: "ranListCard"
            showAutoCheck: true
            autoCheckObjectName: "autoAppendRanCheck"
            autoCheckText: qsTr("自动记录已跑过")
            autoCheckHelp: qsTr("跑包结束自动把当前已跑的WIFI列表记录到「已跑过」中")
            autoCheckChecked: AppConfig.autoAppendRan
            onAutoCheckToggled: (checked) => {
                AppConfig.autoAppendRan = checked
                AppConfig.saveDefault()
            }
            onHistoryChanged: root.ranHistoryChanged()
        }

        RanApListCard {
            Layout.fillWidth: true
            Layout.fillHeight: true
            title: qsTr("已破解")
            modelObj: root.crackedModel
            themeManager: root.themeManager
            running: root.running
            objectName: "crackedListCard"
            crackedFormat: true
            showAutoCheck: true
            autoCheckObjectName: "autoExportCrackedCheck"
            autoCheckText: qsTr("自动记录已破解")
            autoCheckHelp: qsTr("跑包结束自动把已破解WIFI记录到「已破解」中")
            autoCheckChecked: AppConfig.autoExportCracked
            onAutoCheckToggled: (checked) => {
                AppConfig.autoExportCracked = checked
                AppConfig.saveDefault()
            }
            onHistoryChanged: root.crackedHistoryChanged()
        }
    }

    component RanApListCard: Rectangle {
        id: card
        required property string title
        required property var modelObj
        required property var themeManager
        property bool running: false
        property bool showAutoCheck: false
        property bool crackedFormat: false
        property string autoCheckObjectName
        property string autoCheckText
        property string autoCheckHelp
        property bool autoCheckChecked: false
        /// 已破解卡多列表头：MAC 列宽 / ESSID 列宽，可拖拽分隔条调整（密码列吃剩余空间）
        property int macColWidth: 110
        property int essidColWidth: 150
        /// 拖动文件进来时的瞬态反馈（无路径 / 无新增 时提示原因，3 秒后隐藏）
        property string dropHint: ""
        property bool showHint: false
        signal autoCheckToggled(bool checked)
        signal historyChanged()

        Timer {
            id: hintTimer
            interval: 15000
            onTriggered: card.showHint = false
        }

        radius: card.themeManager.radiusLarge
        color: card.themeManager.surfaceAlt

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 8

            RowLayout {
                Label {
                    text: card.title
                    font.bold: true
                    font.pixelSize: root.themeManager.fontSize(14)
                    color: card.themeManager.textPrimary
                }
                Label {
                    text: card.modelObj.count
                    font.pixelSize: root.themeManager.fontSize(12)
                    color: card.themeManager.textSecondary
                }
                Item { Layout.fillWidth: true }
                ModernCheck {
                    themeManager: card.themeManager
                    visible: card.showAutoCheck
                    objectName: card.autoCheckObjectName
                    text: card.autoCheckText
                    checked: card.autoCheckChecked
                    enabled: !card.running
                    font.pixelSize: root.themeManager.fontSize(11)
                    onToggled: card.autoCheckToggled(checked)
                    ToolTip.visible: hovered
                    ToolTip.text: card.autoCheckHelp
                }
                Button {
                    text: qsTr("刷新")
                    flat: true
                    objectName: card.objectName + "Refresh"
                    font.pixelSize: root.themeManager.fontSize(11)
                    implicitWidth: 52
                    leftPadding: 6
                    rightPadding: 6
                    enabled: !card.running
                    palette.buttonText: card.themeManager.textSecondary
                    onClicked: { card.modelObj.reload(); card.historyChanged() }
                }
                Button {
                    text: qsTr("清空")
                    flat: true
                    objectName: card.objectName + "Clear"
                    font.pixelSize: root.themeManager.fontSize(11)
                    implicitWidth: 52
                    leftPadding: 6
                    rightPadding: 6
                    enabled: !card.running
                    palette.buttonText: card.themeManager.error
                    onClicked: { card.modelObj.clear(); card.historyChanged() }
                }
            }

            // ── 已破解表头（多列可调列宽，同 字典管理 列表的拖拽分隔条模式）──
            Rectangle {
                id: crackedHeader
                visible: card.crackedFormat
                Layout.fillWidth: true
                Layout.preferredHeight: 22
                Layout.maximumHeight: 22
                Layout.minimumHeight: 22
                color: card.themeManager.isDark
                       ? Qt.lighter(card.themeManager.surfaceAlt, 1.04)
                       : Qt.darker(card.themeManager.surfaceAlt, 1.04)
                radius: card.themeManager.radiusSmall

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 4
                    // spacing: 0 —— 分隔条(8px)替代数据行的列间距(8px)，
                    // 保证表头各列与数据行各列精确对齐（含 密码 与 ✕ 区）
                    spacing: 0

                    Label {
                        objectName: card.crackedFormat ? "crackedHeaderMac" : ""
                        text: qsTr("MAC")
                        font.bold: true
                        font.pixelSize: root.themeManager.fontSize(11)
                        color: card.themeManager.textSecondary
                        Layout.preferredWidth: card.macColWidth
                        Layout.minimumWidth: card.macColWidth
                        Layout.maximumWidth: card.macColWidth
                    }

                    Rectangle {
                        id: macSplitter
                        width: 8
                        Layout.preferredWidth: 8
                        Layout.fillHeight: true
                        color: macSplitterArea.containsMouse
                               ? card.themeManager.textDisabled : "transparent"
                        opacity: 0.9

                        Rectangle {
                            width: 1
                            anchors.centerIn: parent
                            height: parent.height
                            color: card.themeManager.border
                        }

                        MouseArea {
                            id: macSplitterArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.SplitHCursor
                            property real startAbsX: 0
                            property int startWidth: 0
                            onPressed: (mouse) => {
                                macSplitterArea.startAbsX = macSplitter.x + mouse.x
                                macSplitterArea.startWidth = card.macColWidth
                            }
                            onPositionChanged: (mouse) => {
                                if (macSplitterArea.pressed) {
                                    const absX = macSplitter.x + mouse.x
                                    card.macColWidth = Math.max(80, Math.min(320,
                                        macSplitterArea.startWidth + (absX - macSplitterArea.startAbsX)))
                                }
                            }
                        }
                    }

                    Label {
                        objectName: card.crackedFormat ? "crackedHeaderEssid" : ""
                        text: qsTr("ESSID")
                        font.bold: true
                        font.pixelSize: root.themeManager.fontSize(11)
                        color: card.themeManager.textSecondary
                        Layout.preferredWidth: card.essidColWidth
                        Layout.minimumWidth: card.essidColWidth
                        Layout.maximumWidth: card.essidColWidth
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        id: essidSplitter
                        width: 8
                        Layout.preferredWidth: 8
                        Layout.fillHeight: true
                        color: essidSplitterArea.containsMouse
                               ? card.themeManager.textDisabled : "transparent"
                        opacity: 0.9

                        Rectangle {
                            width: 1
                            anchors.centerIn: parent
                            height: parent.height
                            color: card.themeManager.border
                        }

                        MouseArea {
                            id: essidSplitterArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.SplitHCursor
                            property real startAbsX: 0
                            property int startWidth: 0
                            onPressed: (mouse) => {
                                essidSplitterArea.startAbsX = essidSplitter.x + mouse.x
                                essidSplitterArea.startWidth = card.essidColWidth
                            }
                            onPositionChanged: (mouse) => {
                                if (essidSplitterArea.pressed) {
                                    const absX = essidSplitter.x + mouse.x
                                    card.essidColWidth = Math.max(80, Math.min(560,
                                        essidSplitterArea.startWidth + (absX - essidSplitterArea.startAbsX)))
                                }
                            }
                        }
                    }

                    Label {
                        objectName: card.crackedFormat ? "crackedHeaderPassword" : ""
                        text: qsTr("密码")
                        font.bold: true
                        font.pixelSize: root.themeManager.fontSize(11)
                        color: card.themeManager.textSecondary
                        Layout.fillWidth: true
                        Layout.minimumWidth: 110
                        elide: Text.ElideRight
                    }

                    // 对齐数据行末尾：间距 + ✕ 固定占位
                    Item { Layout.preferredWidth: 8 }
                    Item { Layout.preferredWidth: 22 }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 4

                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    ListView {
                        id: list
                        objectName: card.crackedFormat ? "crackedListView" : "ranListView"
                        anchors.fill: parent
                        anchors.rightMargin: 12
                        model: card.modelObj
                        clip: true
                        spacing: 0
                        ScrollBar.vertical: ScrollBar {
                            id: listScrollBar
                            parent: list.parent
                            anchors.top: list.top
                            anchors.bottom: list.bottom
                            anchors.left: list.right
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
                            enabled: !card.running
                            onEntered: (drag) => { if (drag.hasUrls) drag.accept(Qt.CopyAction) }
                            onDropped: (drop) => {
                                let paths = []
                                let rejectedHc = false
                                for (const url of drop.urls) {
                                    const p = url.toString()
                                    if (card.crackedFormat) {
                                        // 「已破解」卡：password.txt / potfile 可导入；
                                        // .hc22000（无密码）一律拒绝
                                        if (!p.endsWith(".hc22000"))
                                            paths.push(p)
                                        else
                                            rejectedHc = true
                                    } else if (p.endsWith(".hc22000")) {
                                        paths.push(p)
                                    }
                                }
                                let hint = ""
                                if (paths.length === 0) {
                                    // 拖入的文件全被格式过滤（或无文件 URL）→ 明示原因
                                    if (drop.urls.length > 0 && rejectedHc)
                                        hint = qsTr("已拒绝 .hc22000（无密码，不能加入已破解清单）")
                                    else
                                        hint = card.crackedFormat
                                              ? qsTr("没有可导入的文件：仅支持 password.txt / hashcat.potfile")
                                              : qsTr("没有可导入的文件：仅支持 .hc22000")
                                } else {
                                    const added = card.crackedFormat
                                                  ? card.modelObj.appendCrackedFiles(paths)
                                                  : card.modelObj.appendFiles(paths)
                                    if (added > 0) {
                                        card.historyChanged()
                                        hint = qsTr("已添加 ") + added + qsTr(" 条")
                                    } else {
                                        // 有路径但 0 新增：全部重复 / 内容为空 / 匹配不到记录
                                        hint = card.crackedFormat
                                               ? qsTr("未添加任何记录：格式不支持、内容为空或与现有记录重复（potfile 需先有「已跑过」记录）")
                                               : qsTr("未添加任何记录：重复、内容为空或格式不完整")
                                    }
                                }
                                card.dropHint = hint
                                card.showHint = true
                                hintTimer.restart()
                            }
                        }

                        delegate: Rectangle {
                            width: ListView.view.width
                            height: 30
                            radius: card.themeManager.radiusSmall
                            color: index % 2 === 0 ? card.themeManager.rowEven : card.themeManager.rowOdd

                            HoverHandler { id: rowHover }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 4
                                spacing: 8

                                Label {
                                    text: model.mac
                                    objectName: card.crackedFormat ? "crackedRowMac" : ""
                                    font.family: card.themeManager.monoFont
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    color: card.themeManager.textPrimary
                                    // 已破解卡：列宽与表头联动；已跑过卡：-1 即「用隐式宽度」
                                    Layout.preferredWidth: card.crackedFormat ? card.macColWidth : -1
                                    Layout.minimumWidth: card.crackedFormat ? card.macColWidth : -1
                                    Layout.maximumWidth: card.crackedFormat ? card.macColWidth : -1
                                }
                                Label {
                                    text: model.essid
                                    objectName: card.crackedFormat ? "crackedRowEssid" : ""
                                    elide: Text.ElideMiddle
                                    Layout.fillWidth: !card.crackedFormat
                                    Layout.preferredWidth: card.crackedFormat ? card.essidColWidth : -1
                                    Layout.minimumWidth: card.crackedFormat ? card.essidColWidth : -1
                                    Layout.maximumWidth: card.crackedFormat ? card.essidColWidth : -1
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    color: card.themeManager.textSecondary
                                }
                                Label {
                                    text: model.password
                                    objectName: card.crackedFormat ? "crackedRowPassword" : ""
                                    elide: Text.ElideRight
                                    visible: card.crackedFormat
                                    verticalAlignment: Text.AlignVCenter
                                    Layout.fillWidth: card.crackedFormat
                                    Layout.minimumWidth: card.crackedFormat ? 110 : -1
                                    font.family: card.themeManager.monoFont
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    color: card.themeManager.accent

                                    HoverHandler { id: passwordHover }
                                    ToolTip.visible: passwordHover.hovered
                                    ToolTip.text: model.password
                                    ToolTip.delay: 400
                                }
                                // 行内删除按钮：固定占位防布局抖动，仅悬停本行时显示
                                Item {
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22
                                    Layout.alignment: Qt.AlignVCenter
                                    Button {
                                        anchors.fill: parent
                                        visible: rowHover.hovered
                                        enabled: !card.running
                                        flat: true
                                        padding: 0
                                        text: "✕"
                                        font.pixelSize: root.themeManager.fontSize(11)
                                        palette.buttonText: card.themeManager.error
                                        ToolTip.text: qsTr("删除此项")
                                        ToolTip.visible: hovered
                                        ToolTip.delay: 400
                                        onClicked: {
                                            card.modelObj.removeRow(index)
                                            card.historyChanged()
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Label {
                text: card.dropHint
                visible: card.showHint
                color: card.themeManager.warning
                font.pixelSize: root.themeManager.fontSize(11)
                font.bold: true
                Layout.alignment: Qt.AlignHCenter
                wrapMode: Text.WordWrap
                Layout.maximumWidth: card.width
            }

            Label {
                text: card.crackedFormat
                      ? qsTr("拖拽 password.txt / hashcat.potfile 到上方区域可追加（不支持 hc22000）")
                      : qsTr("拖拽 .hc22000 文件到上方区域可追加（跑过文件）")
                color: card.themeManager.textDisabled
                font.pixelSize: root.themeManager.fontSize(11)
                Layout.alignment: Qt.AlignHCenter
                wrapMode: Text.WordWrap
                Layout.maximumWidth: card.width
            }
        }
    }
}