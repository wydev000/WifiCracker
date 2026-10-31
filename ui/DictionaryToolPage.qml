pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import WifiCracker

// 字典工具页面壳（§5.3）：objectName 保持 "dictToolPage"（tst_MainSmoke 依赖）。
// 自建 3×DictionaryListModel + DictToolRunner + LogListModel，不使用 Main.qml 的
// dictionaryModel —— 与跑包页零耦合、勾选互不干扰、不被 saveDictList 回写进配置。
// Phase2：顶部 TabBar（去重/过滤/合并/拆分）+ StackLayout；四个面板共享同一个
// DictToolRunner；过滤/合并/拆分共用 toolLogModel，去重保留自己的 dedupLogModel。
Item {
    id: root
    objectName: "dictToolPage"
    required property var themeManager

    DictionaryListModel { id: dictModel }
    DictionaryListModel { id: refModel }
    DictionaryListModel { id: tgtModel }
    DictionaryListModel { id: filterModel }
    DictionaryListModel { id: mergeModel }
    DictionaryListModel { id: splitModel }
    LogListModel { id: dedupLogModel }
    LogListModel { id: toolLogModel }
    DictToolRunner { id: toolRunner }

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

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        TabBar {
            id: toolTabBar
            objectName: "dictToolTabBar"
            Layout.fillWidth: true
            implicitHeight: 32
            spacing: 4
            leftPadding: 3
            rightPadding: 3
            topPadding: 1
            bottomPadding: 1
            onCurrentIndexChanged: root.saveSettingsSoon()

            background: Rectangle {
                radius: root.themeManager.radiusLarge
                color: root.themeManager.surfaceAlt
            }

            TabBtn { text: qsTr("字典去重") }
            TabBtn { text: qsTr("字典过滤") }
            TabBtn { text: qsTr("字典合并") }
            TabBtn { text: qsTr("字典拆分") }
        }

        StackLayout {
            id: toolStack
            objectName: "dictToolStack"
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: toolTabBar.currentIndex

            DedupPanel {
                id: dedupPanel
                objectName: "dedupPanel"
                Layout.fillWidth: true
                Layout.fillHeight: true
                themeManager: root.themeManager
                dictModel: dictModel
                refModel: refModel
                tgtModel: tgtModel
                logModel: dedupLogModel
                runner: toolRunner
                onSettingsChanged: root.saveSettingsSoon()
            }
            FilterPanel {
                id: filterPanel
                objectName: "filterPanel"
                Layout.fillWidth: true
                Layout.fillHeight: true
                themeManager: root.themeManager
                fileModel: filterModel
                logModel: toolLogModel
                runner: toolRunner
                onSettingsChanged: root.saveSettingsSoon()
            }
            MergePanel {
                id: mergePanel
                objectName: "mergePanel"
                Layout.fillWidth: true
                Layout.fillHeight: true
                themeManager: root.themeManager
                fileModel: mergeModel
                logModel: toolLogModel
                runner: toolRunner
                onSettingsChanged: root.saveSettingsSoon()
            }
            SplitPanel {
                id: splitPanel
                objectName: "splitPanel"
                Layout.fillWidth: true
                Layout.fillHeight: true
                themeManager: root.themeManager
                fileModel: splitModel
                logModel: toolLogModel
                runner: toolRunner
                onSettingsChanged: root.saveSettingsSoon()
            }
        }
    }

    property bool initialized: false

    Timer {
        id: saveTimer
        interval: 50
        repeat: false
        onTriggered: root.saveSettings()
    }

    function saveSettingsSoon() {
        if (!root.initialized) return
        saveTimer.restart()
    }

    Component.onDestruction: {
        if (saveTimer.running) {
            saveTimer.stop()
            root.saveSettings()
        }
    }

    function saveSettings() {
        let p = Object.assign({}, AppConfig.dictToolParams)
        p.tabIndex = toolTabBar.currentIndex
        p.dedup = dedupPanel.collectSettings()
        p.filter = filterPanel.collectSettings()
        p.merge = mergePanel.collectSettings()
        p.split = splitPanel.collectSettings()
        AppConfig.dictToolParams = p
        AppConfig.saveDefault()
    }

    function restoreSettings() {
        const p = AppConfig.dictToolParams
        if (!p) {
            root.initialized = true
            return
        }
        if (p.tabIndex !== undefined && p.tabIndex >= 0 && p.tabIndex < 4) {
            toolTabBar.currentIndex = p.tabIndex
        }
        if (p.dedup) dedupPanel.applySettings(p.dedup)
        if (p.filter) filterPanel.applySettings(p.filter)
        if (p.merge) mergePanel.applySettings(p.merge)
        if (p.split) splitPanel.applySettings(p.split)
        root.initialized = true
    }

    Component.onCompleted: root.restoreSettings()
}
