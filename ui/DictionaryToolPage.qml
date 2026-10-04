import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import WifiTools

// 字典工具页面壳（§5.3）：objectName 保持 "dictToolPage"（tst_MainSmoke 依赖）。
// 自建 3×DictionaryListModel + DictToolRunner + LogListModel，不使用 Main.qml 的
// dictionaryModel —— 与跑包页零耦合、勾选互不干扰、不被 saveDictList 回写进配置。
// 将来加入过滤/合并/拆分时在此壳内插入子 TabBar，本页结构不变。
Item {
    id: root
    objectName: "dictToolPage"
    required property var themeManager

    DictionaryListModel { id: dictModel }
    DictionaryListModel { id: refModel }
    DictionaryListModel { id: tgtModel }
    LogListModel { id: dedupLogModel }
    DictToolRunner { id: dedupRunner }

    ColumnLayout {
        anchors.fill: parent
        // anchors.margins: 12
        spacing: 8

        DedupPanel {
            objectName: "dedupPanel"
            Layout.fillWidth: true
            Layout.fillHeight: true
            themeManager: root.themeManager
            dictModel: dictModel
            refModel: refModel
            tgtModel: tgtModel
            logModel: dedupLogModel
            runner: dedupRunner
        }
    }
}
