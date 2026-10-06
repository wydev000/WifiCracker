pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import WifiTools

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
                objectName: "dedupPanel"
                Layout.fillWidth: true
                Layout.fillHeight: true
                themeManager: root.themeManager
                dictModel: dictModel
                refModel: refModel
                tgtModel: tgtModel
                logModel: dedupLogModel
                runner: toolRunner
            }
            FilterPanel {
                objectName: "filterPanel"
                Layout.fillWidth: true
                Layout.fillHeight: true
                themeManager: root.themeManager
                fileModel: filterModel
                logModel: toolLogModel
                runner: toolRunner
            }
            MergePanel {
                objectName: "mergePanel"
                Layout.fillWidth: true
                Layout.fillHeight: true
                themeManager: root.themeManager
                fileModel: mergeModel
                logModel: toolLogModel
                runner: toolRunner
            }
            SplitPanel {
                objectName: "splitPanel"
                Layout.fillWidth: true
                Layout.fillHeight: true
                themeManager: root.themeManager
                fileModel: splitModel
                logModel: toolLogModel
                runner: toolRunner
            }
        }
    }
}
