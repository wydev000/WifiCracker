import QtQuick
import QtTest
import WifiCracker

// Task 9：在线猜密码 QML/集成测试（tst_*.qml 自动发现，无需改 tests/CMakeLists.txt）。
// 改本文件不用重编 exe，直接重跑 WifiCrackerTest 即可。
Item {
    id: root
    width: 1024
    height: 700

    function loadComponent(url, props) {
        let comp = Qt.createComponent(url)
        if (comp.status !== Component.Ready) {
            console.log("loadComponent failed: " + url + " error: " + comp.errorString())
            return null
        }
        let obj = comp.createObject(root, props)
        comp.destroy()
        return obj
    }

    function makeTheme() {
        return Qt.createQmlObject('import WifiCracker; ThemeManager {}', root)
    }

    function findByName(obj, name) {
        if (!obj) return null
        if (obj.objectName === name) return obj
        for (let i = 0; i < (obj.children ? obj.children.length : 0); i++) {
            let found = findByName(obj.children[i], name)
            if (found) return found
        }
        return null
    }

    function dyeLevel(line) {
        // 与 Main.qml onLogMessage 染色口径逐字一致（顺序不得调换）
        if (line.includes("成功")) return 1
        if (line.includes("警告")) return 2
        if (line.includes("错误")) return 3
        return 0
    }

    // findDialog 已不再使用：续跑对话框改走 onlineResumeDialog 别名直接取。
    TestCase {
        name: "OnlineModelTests"
        when: windowShown

        function test_ifaceCheckedNamesAndDefaultFirst() {
            let m = Qt.createQmlObject('import WifiCracker; OnlineInterfaceModel {}', root)
            verify(!!m, "OnlineInterfaceModel exists")
            m.setInterfaceMaps([
                {"name": "WLAN", "description": "WiFi 1", "state": "connected"},
                {"name": "WLAN 2", "description": "WiFi 2", "state": "disconnected"}
            ])
            compare(m.rowCount(), 2)
            // 首次填充默认只勾首个
            compare(m.checkedNames().length, 1)
            compare(m.checkedNames()[0], "WLAN")
            compare(m.checkedInterfaces().length, 1)
            compare(m.checkedInterfaces()[0].name, "WLAN")
            compare(m.checkedInterfaces()[0].description, "WiFi 1")
            // 刷新保留勾选
            m.setChecked(1, true)
            m.setInterfaceMaps([
                {"name": "WLAN", "description": "WiFi 1", "state": "connected"},
                {"name": "WLAN 2", "description": "WiFi 2", "state": "disconnected"}
            ])
            compare(m.checkedNames().length, 2)
            compare(m.checkedInterfaces().length, 2)
        }

        function test_wifiFilterReducesRowCount() {
            let m = Qt.createQmlObject('import WifiCracker; OnlineWifiModel {}', root)
            m.setNetworkMaps([
                {"ssid": "HomeNetwork", "signal": 80, "authentication": "WPA2", "encryption": "AES", "bssids": []},
                {"ssid": "OfficeWiFi", "signal": 60, "authentication": "WPA2", "encryption": "AES", "bssids": []}
            ])
            compare(m.rowCount(), 2)
            m.filterText = "home"
            compare(m.rowCount(), 1)
            compare(m.data(m.index(0, 0), 257), "HomeNetwork")
            m.filterText = ""
            compare(m.rowCount(), 2)
        }

        function test_wifiSetNetworksKeepsChecked() {
            let m = Qt.createQmlObject('import WifiCracker; OnlineWifiModel {}', root)
            verify(!!m, "OnlineWifiModel exists")
            m.setNetworkMaps([
                {"ssid": "A", "signal": 80, "authentication": "WPA2", "encryption": "AES", "bssids": []},
                {"ssid": "B", "signal": 60, "authentication": "WPA2", "encryption": "AES", "bssids": []}
            ])
            compare(m.rowCount(), 2)
            m.setChecked(0, true)
            // 第二次刷新保留勾选
            m.setNetworkMaps([
                {"ssid": "A", "signal": 70, "authentication": "WPA2", "encryption": "AES", "bssids": []},
                {"ssid": "B", "signal": 60, "authentication": "WPA2", "encryption": "AES", "bssids": []}
            ])
            let tg = m.checkedTargets()
            compare(tg.length, 1)
            compare(tg[0].ssid, "A")
        }

        function test_wifiCrackedRoundTrip() {
            let m = Qt.createQmlObject('import WifiCracker; OnlineWifiModel {}', root)
            m.setNetworkMaps([
                {"ssid": "A", "signal": 80, "authentication": "WPA2", "encryption": "AES", "bssids": []}
            ])
            verify(!m.cracked("A"), "not cracked initially")
            m.setCracked("A", "pw123456")
            verify(m.cracked("A"), "cracked after setCracked")
        }

        function test_failLinesNeverDyedGreen() {
            // 染色回归：失败行措辞不得含"成功"子串
            compare(dyeLevel("连接失败：TestNet 未确认连接"), 0)
            compare(dyeLevel("所有选中 WiFi 均连接失败。"), 0)
            compare(dyeLevel("WiFi 尝试结束，连接失败：TestNet"), 0)
            compare(dyeLevel("连接成功：TestNet / WLAN"), 1)
            compare(dyeLevel("[警告] 未勾选网卡，无法开始"), 2)
            compare(dyeLevel("[错误] 扫描失败：xxx"), 3)
        }
    }

    TestCase {
        name: "OnlineGuessPageTests"
        when: windowShown

        function test_pageLoadsWithRequiredObjects() {
            let theme = makeTheme()
            let page = loadComponent(
                        "qrc:/qt/qml/WifiCracker/ui/OnlineGuessPage.qml",
                        {"themeManager": theme, "width": 1024, "height": 700})
            verify(!!page, "OnlineGuessPage loads")
            compare(page.objectName, "guessPasswordPage")
            verify(!!findByName(page, "onlineProgressArea"), "progress panel exists")
            let tabBar = findByName(page, "onlineTabBar")
            verify(!!tabBar, "tab bar exists")
            compare(tabBar.count, 3)
            compare(page.currentIndex, 0)
            verify(!!findByName(page, "onlineIfaceListView"), "iface list exists")
            verify(!!findByName(page, "onlineWifiListView"), "wifi list exists")
            verify(!!findByName(page, "onlineWifiFilter"), "wifi filter exists")
            verify(!!findByName(page, "onlineStartButton"), "start button exists")
            verify(!!findByName(page, "onlinePauseButton"), "pause button exists")
            verify(!!findByName(page, "onlineCancelButton"), "cancel button exists")
            verify(!!page.onlineResumeDialog, "resume dialog exists")
            verify(!!findByName(page, "onlineAttemptedLabel"), "attempted label exists")
            verify(!!findByName(page, "onlineClearAttemptedButton"), "clear attempted button exists")
            // 多页签结构：WiFi / 字典 / 日志；猜测选项横排常驻在进度条上方
            verify(!!findByName(page, "onlineWifiTab"), "wifi tab exists")
            verify(!!findByName(page, "onlineDictTab"), "dict tab exists")
            verify(!!findByName(page, "onlineLogTab"), "log tab exists")
            verify(!!findByName(page, "onlineAttemptedLabel"), "attempted label persists across tabs")
            page.currentIndex = 2
            verify(!!findByName(page, "onlineLogTab"), "log tab reachable")
            page.currentIndex = 0
            page.destroy()
            theme.destroy()
        }

        function test_pageOwnsIndependentModels() {
            let theme = makeTheme()
            let page = loadComponent(
                        "qrc:/qt/qml/WifiCracker/ui/OnlineGuessPage.qml",
                        {"themeManager": theme, "width": 1024, "height": 700})
            verify(!!page, "OnlineGuessPage loads")
            // 页面自建独立模型实例（与跑包页零耦合）
            verify(!!page.onlineWifiModel, "page owns wifi model")
            verify(!!page.onlineIfaceModel, "page owns iface model")
            verify(!!page.onlineDictModel, "page owns dict model")
            verify(!!page.onlineLogModel, "page owns log model")
            page.onlineWifiModel.setNetworkMaps([
                {"ssid": "PageNet", "signal": 77, "authentication": "WPA2", "encryption": "AES", "bssids": []}
            ])
            compare(page.onlineWifiModel.rowCount(), 1)
            page.destroy()
            theme.destroy()
        }

        function test_wifiFilterKeepsCheckViaDelegate() {
            let theme = makeTheme()
            let page = loadComponent(
                        "qrc:/qt/qml/WifiCracker/ui/OnlineGuessPage.qml",
                        {"themeManager": theme, "width": 1024, "height": 700})
            verify(!!page, "OnlineGuessPage loads")
            page.onlineWifiModel.setNetworkMaps([
                {"ssid": "AlphaNet", "signal": 80, "authentication": "WPA2", "encryption": "AES", "bssids": []},
                {"ssid": "BetaNet", "signal": 60, "authentication": "WPA2", "encryption": "AES", "bssids": []}
            ])
            page.onlineWifiModel.setChecked(0, true)
            let list = findByName(page, "onlineWifiListView")
            verify(!!list, "wifi list found")
            let filter = findByName(page, "onlineWifiFilter")
            verify(!!filter, "filter found")
            // delegate 经 itemAtIndex 取（findByName 不穿透虚代理）；
            // 布局完成后代理才实例化，先轮询等待
            tryVerify(function() {
                return !!list.itemAtIndex(0)
            }, 2000, "delegate 0 exists")
            filter.text = "Beta"
            tryVerify(function() {
                let dd = list.itemAtIndex(0)
                return dd && dd.visible && list.count === 1
            }, 1000, "filtered delegate visible")
            compare(page.onlineWifiModel.checkedTargets().length, 1)
            compare(page.onlineWifiModel.checkedTargets()[0].ssid, "AlphaNet")
            page.destroy()
            theme.destroy()
        }

        function test_startValidationLogsWarning() {
            let theme = makeTheme()
            let page = loadComponent(
                        "qrc:/qt/qml/WifiCracker/ui/OnlineGuessPage.qml",
                        {"themeManager": theme, "width": 1024, "height": 700})
            verify(!!page, "OnlineGuessPage loads")
            // 三空启动：行内提示进进度面板状态格 + 警告日志，不弹模态
            page.startGuess()
            compare(page.onlineProgress.statusText, "请先勾选网卡")
            verify(page.onlineLogModel.rowCount() > 0, "warning logged")
            page.destroy()
            theme.destroy()
        }

        function test_pauseButtonTogglesLabel() {
            let theme = makeTheme()
            let page = loadComponent(
                        "qrc:/qt/qml/WifiCracker/ui/OnlineGuessPage.qml",
                        {"themeManager": theme, "width": 1024, "height": 700})
            verify(!!page, "OnlineGuessPage loads")
            let btn = findByName(page, "onlinePauseButton")
            verify(!!btn, "pause button exists")
            compare(btn.enabled, false, "pause disabled when idle")
            page.running = true
            page.paused = false
            compare(btn.text, "暂停", "idle-running shows pause")
            page.paused = true
            compare(btn.text, "恢复", "paused shows resume")
            page.destroy()
            theme.destroy()
        }

        function test_resumeDialogBindingAndOpen() {
            let theme = makeTheme()
            let page = loadComponent(
                        "qrc:/qt/qml/WifiCracker/ui/OnlineGuessPage.qml",
                        {"themeManager": theme, "width": 1024, "height": 700})
            verify(!!page, "OnlineGuessPage loads")
            let dlg = page.onlineResumeDialog
            verify(!!dlg, "resume dialog alias exists")
            // 对话框初始关闭；infoText 绑定后续由 startGuess 写入
            compare(dlg.visible, false, "resume dialog hidden initially")
            // 三态：不是「是/否」二选一，取消必须只是关窗（旧版会把 Esc 当「删断点并开跑」）
            compare(dlg.standardButtons, 0, "dialog has no standard yes/no buttons")
            dlg.infoText = "上次已完成 3 个组合，是否从停止位置继续？"
            dlg.open()
            compare(dlg.visible, true, "resume dialog opens on demand")
            verify(dlg.infoText.length > 0, "info text bound")
            verify(!!dlg.footer, "custom footer exists")
            compare(dlg.footer.contentChildren.length, 3, "three choices: continue / restart / cancel")
            dlg.close()
            page.destroy()
            theme.destroy()
        }

        function test_onlineDictPersistsToConfig() {
            // 在线字典改动落盘 AppConfig.onlineDictionaryEntries（含勾选），与跑包页互不干扰
            let theme = makeTheme()
            let page = loadComponent(
                        "qrc:/qt/qml/WifiCracker/ui/OnlineGuessPage.qml",
                        {"themeManager": theme, "width": 1024, "height": 700})
            verify(!!page, "OnlineGuessPage loads")
            const savedOnline = AppConfig.onlineDictionaryEntries
            const savedOffline = AppConfig.dictionaryEntries
            AppConfig.onlineDictionaryEntries = []
            try {
                page.onlineDictModel.clear()
                page.onlineDictModel.addPaths(["C:/dicts/online_keep.txt", "C:/dicts/online_skip.txt"])
                page.onlineDictModel.setEnabled(1, false)
                tryVerify(function() {
                    return AppConfig.onlineDictionaryEntries.length === 2
                }, 1000, "online dict entries saved to config")
                compare(AppConfig.onlineDictionaryEntries[0].path, "C:/dicts/online_keep.txt")
                compare(AppConfig.onlineDictionaryEntries[0].enabled, true)
                compare(AppConfig.onlineDictionaryEntries[1].path, "C:/dicts/online_skip.txt")
                compare(AppConfig.onlineDictionaryEntries[1].enabled, false)
                // 恢复链路：配置条目能原样装回模型（深拷贝快照：clear 会触发
                // 自动保存把配置置空，浅拷贝快照会被连带清空）
                const entries = JSON.parse(JSON.stringify(AppConfig.onlineDictionaryEntries))
                page.onlineDictModel.clear()
                page.onlineDictModel.restoreFromEntries(entries)
                compare(page.onlineDictModel.rowCount(), 2)
            } finally {
                AppConfig.onlineDictionaryEntries = savedOnline
                AppConfig.dictionaryEntries = savedOffline
                page.destroy()
                theme.destroy()
            }
        }
    }
}
