import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import WifiCracker

ColumnLayout {
    id: root

    required property var wifiModel
    required property var themeManager
    property bool running: false

    /// 导出后在按钮旁显示短暂提示（ok=true 用成功色，否则警告色）
    function showExportHint(msg, ok) {
        wifiExportHint.text = msg;
        wifiExportHint.color = ok ? root.themeManager.success : root.themeManager.warning;
        exportHintTimer.restart();
    }

    /// line 为空时按批次记录全部启用的未破解项，非空时记录该行对应的单个 AP
    signal addToRanRequested(string line)
    /// 行内「＋」点击时把该行对应的单个已破解 AP 记录到「已破解」文件中
    signal addToCrackedRequested(string line)
    /// 把已处于「已跑过」列表中的单个 AP 移除（mac 原始格式、essid 文本）
    signal removeFromRanRequested(string mac, string essid)
    /// 把已处于「已破解」列表中的单个 AP 移除（mac 原始格式、essid 文本）
    signal removeFromCrackedRequested(string mac, string essid)
    /// 导出「已破解」（WIFI名字+密码）完成后回传：count=-1 失败，0 无可导，>0 成功条数
    signal exportCrackedResult(int count, string path)

    spacing: 12

    Rectangle {
        Layout.fillWidth: true
        Layout.fillHeight: true
        radius: root.themeManager.radiusLarge
        color: root.themeManager.surfaceAlt

        ColumnLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            anchors.topMargin: 12
            anchors.bottomMargin: 8
            spacing: 8

            RowLayout {
                Label {
                    text: qsTr("WIFI 列表")
                    font.bold: true
                    font.pixelSize: root.themeManager.fontSize(14)
                    color: root.themeManager.textPrimary
                }
                Item {
                    Layout.fillWidth: true
                }
                Button {
                    objectName: "wifiAddToRanButton"
                    text: qsTr("记录到跑过")
                    font.pixelSize: root.themeManager.fontSize(11)
                    enabled: !root.running
                    implicitHeight: 24
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("把当前列表中未破解的 AP 记录到「已跑过」中")
                    onClicked: root.addToRanRequested("")
                }
                ModernCheck {
                    themeManager: root.themeManager
                    objectName: "wifiFilterSkipped"
                    text: qsTr("过滤跑过的")
                    font.pixelSize: root.themeManager.fontSize(12)
                    checked: root.wifiModel.filterSkipped
                    onToggled: {
                        root.wifiModel.filterSkipped = checked;
                        if (AppConfig.filterSkipped !== checked) {
                            AppConfig.filterSkipped = checked;
                            AppConfig.saveDefault();
                        }
                    }
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("勾选：开始跑包时跳过已跑过和已破解的 AP；取消：全部重新参与跑包（列表保持完整显示）")
                }
                Label {
                    objectName: "wifiCountLabel"
                    text: wifiModel.crackedCount + " / " + wifiModel.totalCount
                    font.pixelSize: root.themeManager.fontSize(12)
                    color: root.themeManager.success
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
                        id: wifiView
                        objectName: "wifiListView"
                        anchors.fill: parent
                        anchors.rightMargin: 12
                        model: root.wifiModel
                        clip: true
                        spacing: 0
                        ScrollBar.vertical: ScrollBar {
                            id: wifiScrollBar
                            parent: wifiView.parent
                            anchors.top: wifiView.top
                            anchors.bottom: wifiView.bottom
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

                        delegate: Rectangle {
                            property bool shown: model.enabled
                            readonly property bool isSkipped: model.skipped || model.cracked
                            // 勾选「过滤跑过的」时，已经跑过的行换颜色弱化显示
                            readonly property bool dimmed: root.wifiModel.filterSkipped && isSkipped
                            width: ListView.view.width
                            height: shown ? 34 : 0
                            visible: shown
                            radius: root.themeManager.radiusSmall
                            color: index % 2 === 0 ? root.themeManager.rowEven : root.themeManager.rowOdd
                            opacity: dimmed ? (model.cracked ? 0.8 : 0.6) : 1.0

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                spacing: 8

                                Rectangle {
                                    width: 10
                                    height: 10
                                    radius: 5
                                    color: model.cracked ? root.themeManager.success : root.themeManager.textDisabled
                                }
                                Label {
                                    objectName: "wifiRowMacLabel"
                                    text: model.mac
                                    font.family: root.themeManager.monoFont
                                    font.pixelSize: root.themeManager.fontSize(12)
                                    color: model.cracked ? root.themeManager.success : ((root.wifiModel.filterSkipped && model.skipped) ? root.themeManager.textDisabled : root.themeManager.textPrimary)
                                }
                                Label {
                                    text: model.essid
                                    elide: Text.ElideMiddle
                                    Layout.fillWidth: true
                                    color: model.cracked ? root.themeManager.success : ((root.wifiModel.filterSkipped && model.skipped) ? root.themeManager.textDisabled : root.themeManager.textPrimary)
                                }
                                Label {
                                    text: qsTr("已跑过")
                                    color: (root.wifiModel.filterSkipped && model.skipped) ? root.themeManager.textDisabled : root.themeManager.textSecondary
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    visible: model.skipped && !model.cracked
                                }
                                Label {
                                    text: model.cracked ? qsTr("已破解") : ""
                                    color: root.themeManager.success
                                    font.pixelSize: root.themeManager.fontSize(11)
                                    visible: model.cracked
                                }
                                Button {
                                    objectName: "wifiRowRecordButton"
                                    // 在「已跑过」（未破解）/「已破解」列表中 → 减号，点击从对应列表移除；
                                    // 未在任何列表中 → 加号，点击加入对应列表
                                    readonly property bool inRan: model.skipped && !model.cracked
                                    readonly property bool inCracked: model.cracked && model.skipped
                                    readonly property bool removeMode: inRan || inCracked
                                    text: removeMode ? "－" : "＋"
                                    flat: true
                                    font.pixelSize: root.themeManager.fontSize(12)
                                    implicitWidth: 22
                                    implicitHeight: 22
                                    enabled: !root.running
                                    palette.buttonText: removeMode ? root.themeManager.error : root.themeManager.textPrimary
                                    ToolTip.visible: hovered
                                    ToolTip.text: inCracked ? qsTr("把这个 AP 从「已破解」中移除") : (inRan ? qsTr("把这个 AP 从「已跑过」中移除") : (model.cracked ? qsTr("把这个 AP 记录到「已破解」文件中") : qsTr("把这个 AP 记录到「已跑过」文件中")))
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
                        }
                    }
                }
            }

            // ── 底部：右下角导出已破解 ──
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 24
                spacing: 8
                Item {
                    Layout.fillWidth: true
                }
                Label {
                    id: wifiExportHint
                    objectName: "wifiExportHint"
                    text: ""
                    color: root.themeManager.warning
                    font.pixelSize: root.themeManager.fontSize(11)
                    visible: text.length > 0
                }
                Button {
                    objectName: "wifiExportCrackedButton"
                    text: qsTr("导出已破解")
                    font.pixelSize: root.themeManager.fontSize(11)
                    implicitHeight: 24
                    enabled: !root.running
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("把列表中已破解的 WIFI（名字+密码）导出为文本文件")
                    onClicked: {
                        // 没有可导出的（含已破解项被「过滤跑过的」全部滤掉）也要有可见反馈
                        if (root.wifiModel.crackedCount <= 0) {
                            root.showExportHint(qsTr("没有已破解的 AP 可导出"), false);
                            root.exportCrackedResult(0, "");
                            return;
                        }
                        exportCrackedDialog.openAtSaved();
                    }
                }
            }
        }
    }

    // 导出提示自动消失
    Timer {
        id: exportHintTimer
        interval: 4500
        onTriggered: wifiExportHint.text = ""
    }

    // 导出目标位置选择
    FileDialog {
        id: exportCrackedDialog
        objectName: "wifiExportCrackedDialog"
        title: qsTr("导出已破解到")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "txt"
        nameFilters: ["文本文件 (*.txt)", "所有文件 (*.*)"]
        // 记住上次导出位置；同样在打开前写回（见 openAtSaved）
        property url lastFile: {
            const saved = AppConfig.lastDialogDir("export");
            return saved.length > 0 ? saved : ("file:///" + AppConfig.ensureOutputDir() + "/破解结果.txt");
        }
        function openAtSaved() {
            currentFile = lastFile;
            open();
        }
        onAccepted: {
            // 原生对话框在部分平台上 selectedFile 可能为空，回退到 currentFile
            const raw = (selectedFile && selectedFile.toString().length > 0) ? selectedFile : currentFile;
            if (raw && raw.toString().length > 0) {
                lastFile = raw;
                AppConfig.setLastDialogDir("export", raw.toString());
                AppConfig.saveDefault();
            }
            const p = AppConfig.fromFileUrl(raw.toString());
            // 传 password.txt + cracked.txt：绿标来自「已破解文件」时借 5 字段清单补密码
            const n = root.wifiModel.exportCracked(p, AppConfig.outFile, AppConfig.crackedFile);
            if (n < 0)
                root.showExportHint(qsTr("导出失败，请检查路径"), false);
            else if (n === 0)
                root.showExportHint(qsTr("没有已破解的 AP 可导出"), false);
            else
                root.showExportHint(qsTr("已导出 ") + n + qsTr(" 个已破解 AP"), true);
            root.exportCrackedResult(n, p);
        }
    }
}
