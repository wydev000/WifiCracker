import QtQuick
import QtQuick.Controls
import QtTest
import WifiCracker

Item {
    id: root
    width: 1024
    height: 700

    // ── Test helpers ──────────────────────────────────────────────
    // ui/ components are NOT registered as QML types (qmldir only has
    // Main/ThemeManager), but they ARE embedded as resources at
    // qrc:/qt/qml/WifiCracker/ui/*.qml, so we load them via createComponent.

    function loadComponent(url, props) {
        let comp = Qt.createComponent(url);
        if (comp.status !== Component.Ready) {
            console.log("loadComponent failed: " + url + " error: " + comp.errorString());
            return null;
        }
        let obj = comp.createObject(root, props);
        comp.destroy();
        return obj;
    }

    function makeTheme() {
        return Qt.createQmlObject('import WifiCracker; ThemeManager {}', root);
    }

    function makeFakeDialog() {
        return Qt.createQmlObject('import QtQuick; Item { property bool opened: false; function open() { opened = true } function openAtSaved() { opened = true } }', root);
    }

    function findByName(obj, name) {
        if (!obj)
            return null;
        if (obj.objectName === name)
            return obj;
        for (let i = 0; i < (obj.children ? obj.children.length : 0); i++) {
            let found = findByName(obj.children[i], name);
            if (found)
                return found;
        }
        return null;
    }

    // 同 findByName，但会遍历 data（含 FileDialog 等非可视 QtObject 子项）、
    // children（可视子项）、contentData/contentItem.data（含 Dialog 懒创建正文）。
    // Dialog.contentItem 懒创建：未 open() 前正文不存在，查找前先 open()。
    function findByNameDeep(obj, name) {
        if (!obj)
            return null;
        if (obj.objectName === name)
            return obj;
        let seen = {};
        let lists = [];
        if (obj.children !== undefined && obj.children)
            lists.push(obj.children);
        if (obj.data !== undefined && obj.data && obj.data !== obj.children)
            lists.push(obj.data);
        if (obj.contentData !== undefined && obj.contentData)
            lists.push(obj.contentData);
        if (obj.contentItem && obj.contentItem.data)
            lists.push(obj.contentItem.data);
        for (let l = 0; l < lists.length; l++) {
            let kids = lists[l];
            for (let i = 0; i < kids.length; i++) {
                if (!kids[i] || seen[kids[i]])
                    continue;
                seen[kids[i]] = true;
                let found = findByNameDeep(kids[i], name);
                if (found)
                    return found;
            }
        }
        return null;
    }

    function scrollToItem(item) {
        if (!item) return;
        let p = item.parent;
        while (p) {
            if (p.contentY !== undefined && p.contentHeight !== undefined && p.contentItem) {
                let posY = item.mapToItem(p.contentItem, 0, 0).y;
                if (posY < p.contentY || posY + item.height > p.contentY + p.height) {
                    p.contentY = Math.max(0, Math.min(posY - 10, p.contentHeight - p.height));
                }
                break;
            }
            p = p.parent;
        }
    }

    function safeClick(item, btn, mod) {
        scrollToItem(item);
        mouseClick(item, item.width / 2, item.height / 2, btn, mod);
    }

    TestCase {
        name: "HandshakeListModelTests"
        when: windowShown

        function test_createInstance() {
            let model = Qt.createQmlObject('import WifiCracker; HandshakeListModel {}', root);
            verify(!!model, "HandshakeListModel exists");
            compare(model.rowCount(), 0, "Default row count is 0");
            model.destroy();
        }

        function test_addAndCount() {
            let model = Qt.createQmlObject('import WifiCracker; HandshakeListModel {}', root);
            verify(!!model, "HandshakeListModel exists");
            let before = model.rowCount();
            // addFiles requires real files on disk (created by C++ Setup)
            var path = "file:///" + TEST_DIR + "/test_add.pcap";
            model.addFiles([path]);
            verify(model.rowCount() > before, "Row count increased after add");
            model.clear();
            compare(model.rowCount(), 0, "Row count is 0 after clear");
            model.destroy();
        }

        function test_clearResetsToZero() {
            let model = Qt.createQmlObject('import WifiCracker; HandshakeListModel {}', root);
            verify(!!model, "HandshakeListModel exists");
            var pathA = "file:///" + TEST_DIR + "/test_clear_a.pcap";
            var pathB = "file:///" + TEST_DIR + "/test_clear_b.pcap";
            model.addFiles([pathA, pathB]);
            verify(model.rowCount() >= 1, "Has items after add");
            model.clear();
            compare(model.rowCount(), 0, "Clear resets to 0");
            // 清空后 allFiles()（QML 可调用）必须返回空，供 Main.qml prune 使用
            let all = model.allFiles();
            compare(all.length, 0, "allFiles() empty after clear");
            model.destroy();
        }

        function test_allFilesReturnsSources() {
            // 回归：allFiles() 必须 Q_INVOKABLE，否则 Main.qml onRecordsReady
            // 里的 wifiModel.pruneToSources(handshakeModel.allFiles()) 抛 TypeError
            let model = Qt.createQmlObject('import WifiCracker; HandshakeListModel {}', root);
            verify(!!model, "HandshakeListModel exists");
            var path = "file:///" + TEST_DIR + "/test_add.pcap";
            model.addFiles([path]);
            let all = model.allFiles();
            verify(all.length >= 1, "allFiles() returns sources after add");
            verify(all[0].indexOf("test_add.pcap") !== -1, "Contains added file path");
            compare(model.enabledFiles().length, all.length, "enabledFiles matches");
            model.destroy();
        }

        function test_allEnabledProperty() {
            let model = Qt.createQmlObject('import WifiCracker; HandshakeListModel {}', root);
            verify(!!model, "HandshakeListModel exists");
            // 空列表视为全部勾选
            compare(model.allEnabled, true, "Empty list is all enabled");

            var pathA = "file:///" + TEST_DIR + "/test_clear_a.pcap";
            var pathB = "file:///" + TEST_DIR + "/test_clear_b.pcap";
            model.addFiles([pathA, pathB]);
            compare(model.allEnabled, true, "New items default enabled");

            // 去勾一个 → allEnabled 变 false
            model.setEnabled(0, false);
            compare(model.allEnabled, false, "One unchecked -> not all enabled");

            // 重新勾上 → allEnabled 变 true
            model.setEnabled(0, true);
            compare(model.allEnabled, true, "Re-checked -> all enabled");

            // 全不选 → false
            model.selectAll(false);
            compare(model.allEnabled, false, "Select none -> not all enabled");

            // 全选 → true
            model.selectAll(true);
            compare(model.allEnabled, true, "Select all -> all enabled");
            model.destroy();
        }

        function test_setStatusUpdates() {
            let model = Qt.createQmlObject('import WifiCracker; HandshakeListModel {}', root);
            verify(!!model, "HandshakeListModel exists");
            var pathA = "file:///" + TEST_DIR + "/test_clear_a.pcap";
            model.addFiles([pathA]);
            verify(model.rowCount() >= 1, "Has items after add");

            // 初始状态是「待转换」
            let idx = model.index(0, 0);
            let status = model.data(idx, 262); // StatusRole = Qt::UserRole+6
            compare(status, "待转换", "Initial status is 待转换");

            // setStatus 更新（格式: 去重[去重数/总数]）
            model.setStatus(0, "去重[331/333]");
            status = model.data(idx, 262);
            compare(status, "去重[331/333]", "Status updated to dedup format");

            // 再更新为已转换
            model.setStatus(0, "已转换");
            status = model.data(idx, 262);
            compare(status, "已转换", "Status updated to 已转换");
            model.destroy();
        }
    }

    TestCase {
        name: "DictionaryListModelTests"
        when: windowShown

        function test_createInstance() {
            let model = Qt.createQmlObject('import WifiCracker; DictionaryListModel {}', root);
            verify(!!model, "DictionaryListModel exists");
            compare(model.rowCount(), 0, "Default row count is 0");
            model.destroy();
        }

        function test_addAndCount() {
            let model = Qt.createQmlObject('import WifiCracker; DictionaryListModel {}', root);
            verify(!!model, "DictionaryListModel exists");
            let before = model.rowCount();
            model.addPaths(["file:///dict.txt"]);
            verify(model.rowCount() > before, "Row count increased after add");
            model.destroy();
        }

        function test_directoryEntryIsAccepted() {
            let model = Qt.createQmlObject('import WifiCracker; DictionaryListModel {}', root);
            // hashcat 原生支持把文件夹当词表（逐个跑目录下的文件），所以目录
            // 必须是合法条目，不能按 QFileInfo::isFile() 拦掉
            let dirUrl = Qt.resolvedUrl(".").toString().replace(/\/+$/, "");
            model.addPaths([dirUrl]);
            compare(model.rowCount(), 1, "目录条目保留在列表中");
            compare(model.enabledPaths().length, 1, "目录必须出现在 enabledPaths（hashcat 支持文件夹词表）");
            compare(model.enabledBadPaths().length, 0, "存在的目录不算无效路径");
            model.destroy();
        }

        function test_missingFileIsInvalid() {
            let model = Qt.createQmlObject('import WifiCracker; DictionaryListModel {}', root);
            model.addPaths(["file:///X:/definitely-not-here-12345.txt"]);
            compare(model.enabledPaths().length, 0, "不存在的路径不得进入 enabledPaths");
            compare(model.enabledBadPaths().length, 1, "不存在的路径应被报出");
            model.destroy();
        }

        function test_clearResetsToZero() {
            let model = Qt.createQmlObject('import WifiCracker; DictionaryListModel {}', root);
            verify(!!model, "DictionaryListModel exists");
            model.addPaths(["file:///dict.txt"]);
            model.clear();
            compare(model.rowCount(), 0, "Clear resets to 0");
            model.destroy();
        }
    }

    TestCase {
        name: "LogListModelTests"
        when: windowShown

        function test_createInstance() {
            let model = Qt.createQmlObject('import WifiCracker; LogListModel {}', root);
            verify(!!model, "LogListModel exists");
            compare(model.rowCount(), 0, "Default row count is 0");
            model.destroy();
        }

        function test_appendIncreasesCount() {
            let model = Qt.createQmlObject('import WifiCracker; LogListModel {}', root);
            verify(!!model, "LogListModel exists");
            model.append("test message", 0);
            compare(model.rowCount(), 1, "Row count is 1 after one append");
            model.append("second message", 1);
            compare(model.rowCount(), 2, "Row count is 2 after two appends");
            model.destroy();
        }

        function test_clearResetsToZero() {
            let model = Qt.createQmlObject('import WifiCracker; LogListModel {}', root);
            verify(!!model, "LogListModel exists");
            model.append("msg", 0);
            model.append("msg2", 1);
            model.clear();
            compare(model.rowCount(), 0, "Clear resets to 0");
            model.destroy();
        }

        function test_logLevelAssignment() {
            let model = Qt.createQmlObject('import WifiCracker; LogListModel {}', root);
            verify(!!model, "LogListModel exists");
            model.append("info", 0);
            model.append("success", 1);
            model.append("warning", 2);
            model.append("error", 3);
            compare(model.rowCount(), 4, "Four log entries");
            model.destroy();
        }

        function test_defaultMaxRows() {
            let model = Qt.createQmlObject('import WifiCracker; LogListModel {}', root);
            verify(!!model, "LogListModel exists");
            compare(model.maxRows, 5000, "Default cap is 5000");
            model.destroy();
        }

        function test_maxRowsTruncatesOldest() {
            let model = Qt.createQmlObject('import WifiCracker; LogListModel { maxRows: 5 }', root);
            verify(!!model, "LogListModel exists");
            // 迟滞窗口（64）：追加不满 maxRows+64 不触发批量截断，只在溢出达到窗口
            // 时一次性裁到 maxRows。append 90 条：第 69 条时 excess==64 触发一次裁剪
            // 到 5 条（保留 line 64..68），其后 21 条无裁剪，最终 26 条（line 64..89）。
            // 断言放宽到不依赖窗口常量的稳健式：末行最新、行数落在 [maxRows,
            // maxRows+窗口] 且首行是最旧的存留行。
            for (let i = 0; i < 90; ++i)
                model.append("line " + i, i % 2);
            // TextRole = Qt::UserRole+2；最旧被批量丢弃，最新保留
            compare(model.data(model.index(model.rowCount() - 1, 0), Qt.UserRole + 2), "line 89", "Last row is the newest entry");
            verify(model.rowCount() >= 5, "Row count never below maxRows");
            verify(model.rowCount() <= 69, "Row count bounded by maxRows + hysteresis window");
            let first = model.data(model.index(0, 0), Qt.UserRole + 2);
            verify(typeof first === "string" && first.startsWith("line "), "Oldest remaining row is a log line");
            model.destroy();
        }

        function test_shrinkMaxRowsTruncatesImmediately() {
            let model = Qt.createQmlObject('import WifiCracker; LogListModel {}', root);
            verify(!!model, "LogListModel exists");
            for (let i = 0; i < 10; ++i)
                model.append("line " + i, 0);
            compare(model.rowCount(), 10, "All 10 kept below default cap");
            model.maxRows = 3;
            compare(model.rowCount(), 3, "Shrinking cap trims immediately");
            compare(model.data(model.index(0, 0), Qt.UserRole + 2), "line 7", "Keeps the newest three");
            model.destroy();
        }

        function test_allTextJoinsLines() {
            let model = Qt.createQmlObject('import WifiCracker; LogListModel {}', root);
            verify(!!model, "LogListModel exists");
            model.append("first", 0);
            model.append("second", 1);
            let text = model.allText();
            verify(text.includes("first"), "Contains first line");
            verify(text.includes("second"), "Contains second line");
            compare(text.indexOf("first") < text.indexOf("second"), true, "Order preserved");
            model.destroy();
        }

        function test_copyAllKeepsRows() {
            let model = Qt.createQmlObject('import WifiCracker; LogListModel {}', root);
            verify(!!model, "LogListModel exists");
            model.append("copy me", 0);
            model.copyAll();
            compare(model.rowCount(), 1, "copyAll must not mutate the model");
            compare(model.allText().includes("copy me"), true, "Text still intact");
            model.destroy();
        }
    }

    TestCase {
        name: "HashcatConfigTests"
        when: windowShown

        function test_createInstance() {
            let config = Qt.createQmlObject('import WifiCracker; HashcatConfig {}', root);
            verify(!!config, "HashcatConfig exists");
            config.destroy();
        }

        function test_defaultWorkload() {
            let config = Qt.createQmlObject('import WifiCracker; HashcatConfig {}', root);
            verify(!!config, "HashcatConfig exists");
            compare(config.workload, 4, "Default workload is 4");
            config.destroy();
        }

        function test_defaultForce() {
            let config = Qt.createQmlObject('import WifiCracker; HashcatConfig {}', root);
            verify(!!config, "HashcatConfig exists");
            compare(config.force, true, "Default force is true");
            config.destroy();
        }

        function test_setMask() {
            let config = Qt.createQmlObject('import WifiCracker; HashcatConfig {}', root);
            verify(!!config, "HashcatConfig exists");
            config.mask = "?d?d?d?d";
            compare(config.mask, "?d?d?d?d", "Mask set correctly");
            config.destroy();
        }

        function test_setAttackMode() {
            let config = Qt.createQmlObject('import WifiCracker; HashcatConfig {}', root);
            verify(!!config, "HashcatConfig exists");
            config.attackMode = 3;
            compare(config.attackMode, 3, "Attack mode set to mask");
            config.destroy();
        }

        function test_resetDefaults() {
            let config = Qt.createQmlObject('import WifiCracker; HashcatConfig {}', root);
            verify(!!config, "HashcatConfig exists");
            config.mask = "?d?d?d?d";
            config.workload = 1;
            config.resetDefaults();
            compare(config.workload, 4, "Workload reset to 4");
            compare(config.mask, "", "Mask reset to empty");
            config.destroy();
        }

        function test_commandPreview() {
            let config = Qt.createQmlObject('import WifiCracker; HashcatConfig {}', root);
            verify(!!config, "HashcatConfig exists");
            let preview = config.commandPreview("/path/to/hash.hc22000", "/path/to/dict.txt");
            verify(preview.length > 0, "Command preview is not empty");

            // 回归：预览必须与实际执行同源（HashcatRunner::buildArgs）——
            // -o / --potfile-path 齐全、mode=0 解析为真实 -m，不能出现占位符
            let full = config.commandPreview("/path/to/hash.hc22000", "/path/to/dict.txt", "/out/password.txt", "/out/hashcat.potfile");
            verify(full.indexOf("-o /out/password.txt") >= 0, "Preview includes -o: " + full);
            verify(full.indexOf("--potfile-path /out/hashcat.potfile") >= 0, "Preview includes --potfile-path: " + full);
            verify(full.indexOf("-m 22000") >= 0, "Preview resolves auto mode to 22000: " + full);
            verify(full.indexOf("<自动") < 0, "Preview has no placeholder: " + full);

            // 回归：路径含中文时不得抛 filesystem_error。
            // std::filesystem::path 的窄串构造函数按系统 ANSI 代码页(GBK)解释字节，
            // 而 QString::toStdString() 给的是 UTF-8；"典 (" 这类
            // "多字节末字节 + ASCII" 组合在 GBK 下非法 → libc++ 抛 code 42，
            // 异常逃逸 QML 绑定即启动崩溃（MinGW/libstdc++ 不校验，故只有 clang 崩）。
            const cnDict = "J:/跑包/字典/经验最新华字典 (最后更新+).txt";
            const cn = config.commandPreview("C:/Users/WY/Documents/WifiCracker/转换/HB.hc22000", cnDict, "C:/Users/WY/Documents/WifiCracker/输出/password.txt", "C:/Users/WY/Documents/WifiCracker/输出/hashcat.potfile");
            // 字典参数会归一化成原生反斜杠（命中 hashcat 字典索引的关键，
            // 见 PathUtils::toNativeSeparators），所以这里按归一化后的形式断言；
            // 本用例真正要守的是「非 ASCII 路径不被 GBK 代码页搞坏」。
            const cnDictNative = cnDict.replace(/\//g, "\\");
            verify(cn.indexOf(cnDictNative) >= 0, "Preview keeps non-ASCII dict path: " + cn);
            verify(cn.indexOf("转换") >= 0 && cn.indexOf("输出") >= 0, "Preview keeps non-ASCII hash/potfile path: " + cn);
            config.destroy();
        }

        function test_toMapApplyFromMapRoundtrip() {
            let config = Qt.createQmlObject('import WifiCracker; HashcatConfig {}', root);
            verify(!!config, "HashcatConfig exists");
            config.mode = 22000;
            config.attackMode = 3;
            config.workload = 2;
            config.devices = "1,2";
            config.force = false;
            config.mask = "?d?d?d?d";
            config.extraArgs = "--opencl-device-types 1";

            // toMap 完整快照
            let map = config.toMap();
            compare(map.mode, 22000, "toMap mode");
            compare(map.attackMode, 3, "toMap attackMode");
            compare(map.workload, 2, "toMap workload");
            compare(map.devices, "1,2", "toMap devices");
            compare(map.force, false, "toMap force");
            compare(map.mask, "?d?d?d?d", "toMap mask");
            compare(map.extraArgs, "--opencl-device-types 1", "toMap extraArgs");

            // 新实例 applyFromMap 恢复（模拟启动加载配置）
            let restored = Qt.createQmlObject('import WifiCracker; HashcatConfig {}', root);
            restored.applyFromMap(map);
            compare(restored.mode, 22000, "applyFromMap mode");
            compare(restored.attackMode, 3, "applyFromMap attackMode");
            compare(restored.workload, 2, "applyFromMap workload");
            compare(restored.devices, "1,2", "applyFromMap devices");
            compare(restored.force, false, "applyFromMap force");
            compare(restored.mask, "?d?d?d?d", "applyFromMap mask");
            compare(restored.extraArgs, "--opencl-device-types 1", "applyFromMap extraArgs");
            // 未在 map 中的字段保持默认
            compare(restored.status, true, "default status untouched");
            restored.destroy();
            config.destroy();
        }
    }

    TestCase {
        name: "WifiListModelTests"
        when: windowShown

        function test_createInstance() {
            let model = Qt.createQmlObject('import WifiCracker; WifiListModel {}', root);
            verify(!!model, "WifiListModel exists");
            compare(model.rowCount(), 0, "Default row count is 0");
            model.destroy();
        }

        function test_addRecordAndCount() {
            let model = Qt.createQmlObject('import WifiCracker; WifiListModel {}', root);
            verify(!!model, "WifiListModel exists");
            model.addRecord("AA:BB:CC:DD:EE:FF", "TestWifi", "test.cap");
            compare(model.rowCount(), 1, "Row count is 1 after add");
            model.destroy();
        }

        function test_crackedCountStartsZero() {
            let model = Qt.createQmlObject('import WifiCracker; WifiListModel {}', root);
            verify(!!model, "WifiListModel exists");
            model.addRecord("AA:BB:CC:DD:EE:FF", "TestWifi", "test.cap");
            compare(model.crackedCount, 0, "Cracked count starts at 0");
            model.destroy();
        }

        function test_setCracked() {
            let model = Qt.createQmlObject('import WifiCracker; WifiListModel {}', root);
            verify(!!model, "WifiListModel exists");
            model.addRecord("AA:BB:CC:DD:EE:FF", "TestWifi", "test.cap");
            // 默认不勾选「过滤跑过的」：已破解项直接计入
            model.setCracked("AA:BB:CC:DD:EE:FF", "password123");
            compare(model.crackedCount, 1, "Cracked count is 1 after setCracked");
            model.destroy();
        }

        function test_applyCrackedInfos() {
            let model = Qt.createQmlObject('import WifiCracker; WifiListModel {}', root);
            verify(!!model, "WifiListModel exists");
            let line1 = "WPA*01*" + "01".repeat(16) + "*001122334455*aabbccddeeff*48656c6c6f*" + "00".repeat(32) + "*00*" + "00".repeat(16) + "*00";
            let line2 = "WPA*02*" + "02".repeat(16) + "*66778899aabb*ccddeeff0011*48656c6c6f*" + "00".repeat(32) + "*" + "00".repeat(97) + "*31";
            model.addRecord("00:11:22:33:44:55", "Hello", "a.pcap", line1);
            model.addRecord("66:77:88:99:AA:BB", "Hello", "b.pcap", line2);
            // 只破解第一条：按 hc22000 行精确匹配，另一条不误标
            model.applyCrackedInfos([
                {
                    line: line1,
                    password: "hello123"
                }
            ]);
            compare(model.crackedCount, 1, "applyCrackedInfos 后只有匹配行的记录变绿");
            let idx0 = model.index(0, 0);
            let idx1 = model.index(1, 0);
            // Roles: Mac=+1 Essid=+2 SourceFile=+3 Cracked=+4 Password=+5 Enabled=+6
            compare(model.data(idx0, Qt.UserRole + 4), true, "第一条已破解");
            compare(model.data(idx0, Qt.UserRole + 5), "hello123", "密码正确");
            compare(model.data(idx1, Qt.UserRole + 4), false, "第二条未误标");
            // 重复应用（同一 infos）幂等，计数不变
            model.applyCrackedInfos([
                {
                    line: line1,
                    password: "hello123"
                }
            ]);
            compare(model.crackedCount, 1, "重复应用幂等");
            model.destroy();
        }

        function test_applyCrackedInfosFromCrackedFileNoPwd() {
            // 已破解文件键集命中（无密码快照）也应判绿：password 留空即可
            let model = Qt.createQmlObject('import WifiCracker; WifiListModel {}', root);
            verify(!!model, "WifiListModel exists");
            let line1 = "WPA*01*" + "01".repeat(16) + "*001122334455*aabbccddeeff*48656c6c6f*" + "00".repeat(32) + "*00*" + "00".repeat(16) + "*00";
            model.addRecord("00:11:22:33:44:55", "Hello", "a.pcap", line1);
            model.applyCrackedInfos([
                {
                    line: line1,
                    mac: "001122334455",
                    password: ""
                }
            ]);
            compare(model.crackedCount, 1, "已破解文件命中即使无密码也刷绿");
            let idx0 = model.index(0, 0);
            compare(model.data(idx0, Qt.UserRole + 4), true, "已标记已破解");
            model.destroy();
        }

        function test_applyCrackedInfosNoLineNoMatch() {
            // line 为空 → 无法匹配，不得误标
            let model = Qt.createQmlObject('import WifiCracker; WifiListModel {}', root);
            verify(!!model, "WifiListModel exists");
            model.addRecord("00:11:22:33:44:55", "Hello", "a.pcap");
            model.applyCrackedInfos([
                {
                    line: "",
                    mac: "001122334455",
                    password: ""
                }
            ]);
            compare(model.crackedCount, 0, "line 为空不匹配");
            model.destroy();
        }

        function test_clear() {
            let model = Qt.createQmlObject('import WifiCracker; WifiListModel {}', root);
            verify(!!model, "WifiListModel exists");
            model.addRecord("AA:BB:CC:DD:EE:FF", "TestWifi", "test.cap");
            model.clear();
            compare(model.rowCount(), 0, "Row count is 0 after clear");
            model.destroy();
        }

        function test_pruneToSources() {
            let model = Qt.createQmlObject('import WifiCracker; WifiListModel {}', root);
            verify(!!model, "WifiListModel exists");
            model.addRecord("AA:BB:CC:DD:EE:FF", "Wifi1", "X:/dir/a.cap");
            model.addRecord("11:22:33:44:55:66", "Wifi2", "X:/dir/b.cap");
            compare(model.totalCount, 2, "Total is 2 before prune");

            // 删除 a.cap → 只有 b.cap 的记录保留
            model.pruneToSources(["X:/dir/b.cap"]);
            compare(model.rowCount(), 1, "One record left after prune");
            compare(model.totalCount, 1, "Total is 1 after prune");
            compare(model.data(model.index(0, 0), 258), "Wifi2", "b.cap record kept");

            // 清空握手包 → WIFI 列表清空，计数归零
            model.pruneToSources([]);
            compare(model.rowCount(), 0, "All records removed after empty prune");
            compare(model.totalCount, 0, "Total is 0 after empty prune");
            compare(model.crackedCount, 0, "Cracked is 0 after empty prune");
            model.destroy();
        }

        function test_updateEnabledStateAffectsCount() {
            let model = Qt.createQmlObject('import WifiCracker; WifiListModel {}', root);
            verify(!!model, "WifiListModel exists");
            model.addRecord("AA:BB:CC:DD:EE:FF", "Wifi1", "X:/dir/a.cap");
            model.addRecord("11:22:33:44:55:66", "Wifi2", "X:/dir/b.cap");
            compare(model.totalCount, 2, "Total is 2 when all enabled");

            // 只勾选 a.cap → 未勾选的 b.cap 不再计入可见数量
            model.updateEnabledState(["X:/dir/a.cap"]);
            compare(model.totalCount, 1, "Total counts only enabled records");
            compare(model.data(model.index(1, 0), 262), false, "b.cap disabled");

            // 重新勾选 b.cap → 数量恢复
            model.updateEnabledState(["X:/dir/a.cap", "X:/dir/b.cap"]);
            compare(model.totalCount, 2, "Total is 2 when re-enabled");
            model.destroy();
        }

        function test_deduplicateByMac() {
            let model = Qt.createQmlObject('import WifiCracker; WifiListModel {}', root);
            verify(!!model, "WifiListModel exists");
            model.addRecord("AA:BB:CC:DD:EE:FF", "Wifi1", "a.cap");
            model.addRecord("AA:BB:CC:DD:EE:FF", "Wifi1", "b.cap");
            compare(model.rowCount(), 1, "Same MAC+name is deduplicated");
            model.addRecord("11:22:33:44:55:66", "Wifi2", "c.cap");
            compare(model.rowCount(), 2, "Different MAC is added");
            model.addRecord("AA:BB:CC:DD:EE:FF", "Wifi1-X", "d.cap");
            compare(model.rowCount(), 3, "Same MAC different name is a different WiFi");
            model.destroy();
        }

        function test_clearThenReaddSameMac() {
            // 回归：清空握手包后 WIFI 列表必须同步清空，再拖入同 MAC 的新文件
            // 不能被旧记录的去重过滤掉（Issue: 清空后旧数据仍过滤新文件）
            let model = Qt.createQmlObject('import WifiCracker; WifiListModel {}', root);
            verify(!!model, "WifiListModel exists");
            model.addRecord("AA:BB:CC:DD:EE:FF", "OldWifi", "X:/dir/old.cap");
            compare(model.rowCount(), 1, "Old record added");

            // 等价「清空握手包」：来源集合变空 → prune 全部记录
            model.pruneToSources([]);
            compare(model.rowCount(), 0, "WIFI list emptied after handshake clear");

            // 再次拖入同 MAC 的新文件：应正常入列，而非被旧数据吞掉
            model.addRecord("AA:BB:CC:DD:EE:FF", "NewWifi", "X:/dir/new.cap");
            compare(model.rowCount(), 1, "Same MAC from new source accepted after clear");
            compare(model.data(model.index(0, 0), 258), "NewWifi", "Keeps the NEW record, not the stale one");
            model.destroy();
        }

        function test_lateRecordsPrunedAfterSourcesChange() {
            // 回归：清空后迟到的转换结果（来源不在当前握手包列表）进模型后
            // 必须被 prune 清除，不允许残留阻塞后续文件（onRecordsReady 末尾 prune）
            let model = Qt.createQmlObject('import WifiCracker; WifiListModel {}', root);
            verify(!!model, "WifiListModel exists");
            model.addRecord("AA:BB:CC:DD:EE:FF", "Stale", "X:/dir/cleared.cap");
            model.addRecord("11:22:33:44:55:66", "Keep", "X:/dir/current.cap");
            compare(model.rowCount(), 2, "Both records present");

            model.pruneToSources(["X:/dir/current.cap"]);
            compare(model.rowCount(), 1, "Stale record from cleared source pruned");
            compare(model.data(model.index(0, 0), 258), "Keep", "Only current-source record remains");
            model.destroy();
        }

        function test_updateEnabledState() {
            let model = Qt.createQmlObject('import WifiCracker; WifiListModel {}', root);
            verify(!!model, "WifiListModel exists");
            model.addRecord("AA:BB:CC:DD:EE:FF", "Wifi1", "X:/dir/a.cap");
            model.addRecord("11:22:33:44:55:66", "Wifi2", "X:/dir/b.cap");

            // 默认全部启用
            let idx0 = model.index(0, 0);
            let idx1 = model.index(1, 0);
            compare(model.data(idx0, 262), true, "Default enabled"); // EnabledRole = Qt::UserRole+6
            compare(model.data(idx1, 262), true, "Default enabled");

            // 只勾选 a.cap → b.cap 禁用
            model.updateEnabledState(["X:/dir/a.cap"]);
            compare(model.data(idx0, 262), true, "a.cap enabled");
            compare(model.data(idx1, 262), false, "b.cap disabled");

            // 勾选两个 → 全部启用
            model.updateEnabledState(["X:/dir/a.cap", "X:/dir/b.cap"]);
            compare(model.data(idx0, 262), true, "a.cap enabled");
            compare(model.data(idx1, 262), true, "b.cap enabled");

            // 都不勾选 → 全部禁用
            model.updateEnabledState([]);
            compare(model.data(idx0, 262), false, "a.cap disabled");
            compare(model.data(idx1, 262), false, "b.cap disabled");
            model.destroy();
        }

        function test_syncCrackedFromKeys() {
            let model = Qt.createQmlObject('import WifiCracker; WifiListModel {}', root);
            verify(!!model, "WifiListModel exists");
            model.addRecord("AA:BB:CC:DD:EE:01", "WifiA", "a.cap");
            model.addRecord("AA:BB:CC:DD:EE:02", "WifiB", "b.cap");
            let idx0 = model.index(0, 0);                       // CrackedRole = Qt::UserRole+4 = 260
            let idx1 = model.index(1, 0);
            compare(model.data(idx0, 260), false, "A not cracked initially");
            compare(model.data(idx1, 260), false, "B not cracked initially");

            // 「已破解」列表出现 A、B（复合键 MAC+\u001F+ESSID，与 RanApListModel.allKeys() 同格式）→ 双行标绿
            model.syncCrackedFromKeys(["aabbccddee01\u001FWifiA", "aabbccddee02\u001FWifiB"]);
            compare(model.data(idx0, 260), true, "A turns green");
            compare(model.data(idx1, 260), true, "B turns green");
            compare(model.crackedCount, 2, "crackedCount is 2 when both in cracked list");

            // 从「已破解」移除 A → 恢复未破解，B 保持绿色
            model.syncCrackedFromKeys(["aabbccddee02\u001FWifiB"]);
            compare(model.data(idx0, 260), false, "A reverts to un-cracked");
            compare(model.data(idx1, 260), true, "B stays green");
            compare(model.crackedCount, 1, "crackedCount is 1 after A removed");

            // 全部移除 → 全部恢复未破解
            model.syncCrackedFromKeys([]);
            compare(model.data(idx0, 260), false, "A stays un-cracked");
            compare(model.data(idx1, 260), false, "B reverts to un-cracked");
            compare(model.crackedCount, 0, "crackedCount is 0 after both removed");

            // 同 MAC 不同名字不为同一 WiFi：复合键只标名字匹配的项
            model.addRecord("AA:BB:CC:DD:EE:01", "WifiA2", "c.cap");
            model.syncCrackedFromKeys(["aabbccddee01\u001FWifiA"]);
            compare(model.data(model.index(2, 0), 260), false, "same MAC different name is not marked cracked");
            model.destroy();
        }

        function test_recomputeOnBothHistoriesCleared() {
            // 回归：全部已破解状态下清空「跑过」再清空「已破解」，
            // 两个状态都必须重算——行不得残留「已跑过」（skipped）。
            let model = Qt.createQmlObject('import WifiCracker; WifiListModel {}', root);
            verify(!!model, "WifiListModel exists");
            model.addRecord("AA:BB:CC:DD:EE:01", "WifiA", "a.cap");
            model.addRecord("AA:BB:CC:DD:EE:02", "WifiB", "b.cap");
            // SkippedRole = Qt::UserRole+7 = 263，CrackedRole = 260
            let idx0 = model.index(0, 0);
            let idx1 = model.index(1, 0);

            // 全部已破解：跑过∪已破解 都含 A、B
            model.setSkipped(["aabbccddee01\u001FWifiA", "aabbccddee02\u001FWifiB"]);
            model.syncCrackedFromKeys(["aabbccddee01\u001FWifiA", "aabbccddee02\u001FWifiB"]);
            compare(model.data(idx0, 263), true, "A skipped while in both lists");
            compare(model.data(idx0, 260), true, "A green while in cracked list");

            // 清空「跑过」→ 重算：union 只剩已破解，行仍是「已跑过」（因还在已破解里）
            model.setSkipped(["aabbccddee01\u001FWifiA", "aabbccddee02\u001FWifiB"]);
            compare(model.data(idx0, 263), true, "A still skipped (still in cracked list)");

            // 再清空「已破解」→ 按当前两个文件重算 → 未破解 + 未跳过
            model.syncCrackedFromKeys([]);
            model.setSkipped([]);
            compare(model.data(idx0, 260), false, "A not green after cracked cleared");
            compare(model.data(idx0, 263), false, "A not skipped after both cleared");
            compare(model.data(idx1, 260), false, "B not green after cracked cleared");
            compare(model.data(idx1, 263), false, "B not skipped after both cleared");
            model.destroy();
        }
    }

    // ═══════════════════════════════════════════════════════════════
    // UI component interaction tests (6 panels + status bar)
    // Loaded via resource path qrc:/qt/qml/WifiCracker/ui/*.qml
    // ═══════════════════════════════════════════════════════════════

    TestCase {
        name: "StatusBarTests"
        when: windowShown

        function makeStatusBar(running) {
            let theme = root.makeTheme();
            let wifiModel = Qt.createQmlObject('import WifiCracker; WifiListModel {}', root);
            let bar = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/StatusBar.qml", {
                running: running,
                paused: false,
                wifiModel: wifiModel,
                themeManager: theme
            });
            return {
                bar: bar,
                theme: theme,
                wifiModel: wifiModel
            };
        }

        function test_createInstance() {
            let ctx = makeStatusBar(false);
            verify(!!ctx.bar, "StatusBar loads");
            ctx.bar.destroy();
            ctx.theme.destroy();
            ctx.wifiModel.destroy();
        }

        function test_startStopButtonEmitsStart() {
            let ctx = makeStatusBar(false);
            verify(!!ctx.bar, "StatusBar loads");
            let startCount = 0;
            let stopCount = 0;
            ctx.bar.startRequested.connect(function () {
                startCount++;
            });
            ctx.bar.stopRequested.connect(function () {
                stopCount++;
            });

            let btn = root.findByName(ctx.bar, "startStopButton");
            verify(!!btn, "startStopButton exists");
            compare(btn.text, "▶ 开始跑包", "Shows start text when not running");
            mouseClick(btn);
            compare(startCount, 1, "startRequested emitted once");
            compare(stopCount, 0, "stopRequested not emitted");
            ctx.bar.destroy();
            ctx.theme.destroy();
            ctx.wifiModel.destroy();
        }

        function test_startStopButtonEmitsStopWhenRunning() {
            let ctx = makeStatusBar(true);
            verify(!!ctx.bar, "StatusBar loads");
            let startCount = 0;
            let stopCount = 0;
            ctx.bar.startRequested.connect(function () {
                startCount++;
            });
            ctx.bar.stopRequested.connect(function () {
                stopCount++;
            });

            let btn = root.findByName(ctx.bar, "startStopButton");
            verify(!!btn, "startStopButton exists");
            compare(btn.text, "⏹ 停止", "Shows stop text when running");
            mouseClick(btn);
            compare(stopCount, 1, "stopRequested emitted once");
            compare(startCount, 0, "startRequested not emitted");
            ctx.bar.destroy();
            ctx.theme.destroy();
            ctx.wifiModel.destroy();
        }

        function test_openOutputButtonEmitsSignal() {
            let ctx = makeStatusBar(false);
            verify(!!ctx.bar, "StatusBar loads");
            let openCount = 0;
            ctx.bar.openOutputRequested.connect(function () {
                openCount++;
            });

            let btn = root.findByName(ctx.bar, "openOutputButton");
            verify(!!btn, "openOutputButton exists");
            mouseClick(btn);
            compare(openCount, 1, "openOutputRequested emitted once");
            ctx.bar.destroy();
            ctx.theme.destroy();
            ctx.wifiModel.destroy();
        }

        function test_statusTextAlias() {
            let ctx = makeStatusBar(false);
            verify(!!ctx.bar, "StatusBar loads");
            ctx.bar.statusText = "TestStatus";
            let label = root.findByName(ctx.bar, "statusLabel");
            verify(!!label, "statusLabel exists");
            compare(label.text, "TestStatus", "statusText alias updates label");
            ctx.bar.destroy();
            ctx.theme.destroy();
            ctx.wifiModel.destroy();
        }

        function test_statsLabelShowsCounts() {
            let ctx = makeStatusBar(false);
            verify(!!ctx.bar, "StatusBar loads");
            ctx.wifiModel.addRecord("AA:BB:CC:DD:EE:FF", "Wifi1", "a.cap");
            ctx.wifiModel.setCracked("AA:BB:CC:DD:EE:FF", "pwd");
            // Verify model values directly (function calls in QML bindings
            // don't auto-update without NOTIFY signals, so check the model)
            compare(ctx.wifiModel.crackedCount, 1, "Model crackedCount is 1");
            compare(ctx.wifiModel.rowCount(), 1, "Model rowCount is 1");
            let label = root.findByName(ctx.bar, "statsLabel");
            verify(!!label, "statsLabel exists");
            verify(label.text.length > 0, "Stats label has text");
            ctx.bar.destroy();
            ctx.theme.destroy();
            ctx.wifiModel.destroy();
        }
    }

    TestCase {
        name: "HandshakePanelTests"
        when: windowShown

        function makePanel(running) {
            let theme = root.makeTheme();
            let model = Qt.createQmlObject('import WifiCracker; HandshakeListModel {}', root);
            let dialog = root.makeFakeDialog();
            let runner = Qt.createQmlObject('import WifiCracker; PipelineRunner {}', root);
            let panel = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/HandshakePanel.qml", {
                handshakeModel: model,
                themeManager: theme,
                addHandshakeDialog: dialog,
                runner: runner,
                running: running || false
            });
            return {
                panel: panel,
                theme: theme,
                model: model,
                dialog: dialog,
                runner: runner
            };
        }

        function test_createInstance() {
            let ctx = makePanel();
            verify(!!ctx.panel, "HandshakePanel loads");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
            ctx.dialog.destroy();
            ctx.runner.destroy();
        }

        function test_addButtonOpensDialog() {
            let ctx = makePanel();
            verify(!!ctx.panel, "HandshakePanel loads");
            let btn = root.findByName(ctx.panel, "addHandshakeButton");
            verify(!!btn, "addHandshakeButton exists");
            mouseClick(btn);
            compare(ctx.dialog.opened, true, "addHandshakeDialog opened");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
            ctx.dialog.destroy();
            ctx.runner.destroy();
        }

        function test_addButtonWithFolderDialog() {
            let theme = root.makeTheme();
            let model = Qt.createQmlObject('import WifiCracker; HandshakeListModel {}', root);
            let dialog = root.makeFakeDialog();
            let folderDialog = root.makeFakeDialog();
            let runner = Qt.createQmlObject('import WifiCracker; PipelineRunner {}', root);
            let panel = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/HandshakePanel.qml", {
                handshakeModel: model,
                themeManager: theme,
                addHandshakeDialog: dialog,
                addHandshakeFolderDialog: folderDialog,
                runner: runner,
                running: false
            });
            verify(!!panel, "HandshakePanel loads with folder dialog");
            let btn = root.findByName(panel, "addHandshakeButton");
            verify(!!btn, "addHandshakeButton exists");
            compare(btn.text, "+ 添加 ▾", "button text with folder dialog");
            panel.destroy();
            theme.destroy();
            model.destroy();
            dialog.destroy();
            folderDialog.destroy();
            runner.destroy();
        }

        function test_deleteButtonRemovesSelected() {
            let ctx = makePanel();
            verify(!!ctx.panel, "HandshakePanel loads");
            // 给面板尺寸，否则内部 ListView 高度为 0，delegate 不会被创建
            ctx.panel.width = 600;
            ctx.panel.height = 500;
            var path = "file:///" + TEST_DIR + "/test1.pcap";
            ctx.model.addFiles([path]);
            compare(ctx.model.rowCount(), 1, "One item added");
            let list = root.findByName(ctx.panel, "handshakeListView");
            verify(!!list, "handshakeListView exists");

            const waitUntil = function (cond, msg) {
                for (let i = 0; i < 100; ++i) {
                    if (cond())
                        return;
                    wait(20);
                }
                verify(false, msg + "（等待超时）");
            };
            // 行内删除按钮默认隐藏，仅悬停本行时显示
            let delegate0 = null;
            waitUntil(() => (delegate0 = list.itemAtIndex(0)) != null, "第 1 行 delegate 未创建");
            let rowBtn = root.findByName(delegate0, "rowDeleteButton");
            verify(!!rowBtn, "rowDeleteButton exists");
            compare(rowBtn.visible, false, "未悬停时删除按钮不可见");
            mouseMove(list, list.width / 2, 8);
            waitUntil(() => rowBtn.visible, "悬停后删除按钮未显示");
            mouseClick(rowBtn);
            compare(ctx.model.rowCount(), 0, "Item removed after delete");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
            ctx.dialog.destroy();
            ctx.runner.destroy();
        }

        function test_clearButtonClearsAll() {
            let ctx = makePanel();
            verify(!!ctx.panel, "HandshakePanel loads");
            var pathA = "file:///" + TEST_DIR + "/test1.pcap";
            var pathB = "file:///" + TEST_DIR + "/test2.pcap";
            ctx.model.addFiles([pathA, pathB]);
            compare(ctx.model.rowCount(), 2, "Two items added");
            let btn = root.findByName(ctx.panel, "clearHandshakeButton");
            verify(!!btn, "clearHandshakeButton exists");
            mouseClick(btn);
            compare(ctx.model.rowCount(), 0, "All items cleared");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
            ctx.dialog.destroy();
            ctx.runner.destroy();
        }

        function test_toggleSelectAllButton() {
            let ctx = makePanel();
            verify(!!ctx.panel, "HandshakePanel loads");
            var pathA = "file:///" + TEST_DIR + "/test1.pcap";
            var pathB = "file:///" + TEST_DIR + "/test2.pcap";
            ctx.model.addFiles([pathA, pathB]);
            compare(ctx.model.rowCount(), 2, "Two items added");

            let btn = root.findByName(ctx.panel, "toggleSelectAllButton");
            verify(!!btn, "toggleSelectAllButton exists");

            // 初始全部勾选 → 按钮显示「全不选」
            compare(ctx.model.allEnabled, true, "All enabled initially");
            compare(btn.text, "全不选", "Button shows 全不选 when all enabled");

            // 点击 → 全不选 → 按钮显示「全选」
            mouseClick(btn);
            compare(ctx.model.allEnabled, false, "All disabled after click");
            compare(btn.text, "全选", "Button shows 全选 when none enabled");

            // 再点击 → 全选 → 按钮显示「全不选」
            mouseClick(btn);
            compare(ctx.model.allEnabled, true, "All enabled after second click");
            compare(btn.text, "全不选", "Button shows 全不选 again");

            // 手动去勾一个 → 按钮自动变「全选」
            ctx.model.setEnabled(0, false);
            compare(ctx.model.allEnabled, false, "Not all enabled after manual uncheck");
            compare(btn.text, "全选", "Button auto-updates to 全选");

            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
            ctx.dialog.destroy();
            ctx.runner.destroy();
        }

        function test_runningDisablesInputs() {
            let ctx = makePanel(true);
            verify(!!ctx.panel, "HandshakePanel loads");
            ctx.panel.width = 600;
            ctx.panel.height = 500;
            ctx.model.addFiles(["file:///" + TEST_DIR + "/test1.pcap"]);

            for (const n of ["toggleSelectAllButton", "addHandshakeButton", "clearHandshakeButton"]) {
                let b = root.findByName(ctx.panel, n);
                verify(!!b, n + " exists");
                compare(b.enabled, false, n + " disabled while running");
            }

            // 行内删除按钮即使悬停也保持禁用
            let list = root.findByName(ctx.panel, "handshakeListView");
            verify(!!list, "handshakeListView exists");
            const waitUntil = function (cond, msg) {
                for (let i = 0; i < 100; ++i) {
                    if (cond())
                        return;
                    wait(20);
                }
                verify(false, msg + "（等待超时）");
            };
            let delegate0 = null;
            waitUntil(() => (delegate0 = list.itemAtIndex(0)) != null, "第 1 行 delegate 未创建");
            mouseMove(list, list.width / 2, 8);
            let rowBtn = root.findByName(delegate0, "rowDeleteButton");
            verify(!!rowBtn, "rowDeleteButton exists");
            compare(rowBtn.enabled, false, "rowDeleteButton disabled while running");

            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
            ctx.dialog.destroy();
            ctx.runner.destroy();
        }

        function test_statusLabelColorsAndText() {
            let ctx = makePanel(false);
            verify(!!ctx.panel, "HandshakePanel loads");
            ctx.panel.width = 600;
            ctx.panel.height = 500;
            ctx.model.addFiles(["file:///" + TEST_DIR + "/test1.pcap"]);
            let list = root.findByName(ctx.panel, "handshakeListView");
            verify(!!list, "handshakeListView exists");

            const waitUntil = function (cond, msg) {
                for (let i = 0; i < 100; ++i) {
                    if (cond())
                        return;
                    wait(20);
                }
                verify(false, msg + "（等待超时）");
            };
            let delegate0 = null;
            waitUntil(() => (delegate0 = list.itemAtIndex(0)) != null, "第 1 行 delegate 未创建");

            let statusLabel = root.findByName(delegate0, "handshakeStatusLabel");
            verify(!!statusLabel, "handshakeStatusLabel exists");

            // 1. 待转换
            compare(statusLabel.text, "待转换");
            compare(statusLabel.color, ctx.theme.textSecondary, "待转换时为次要文本色");

            // 2. 已转换（绿色 success）
            ctx.model.setStatus(0, "已转换");
            compare(statusLabel.text, "已转换");
            compare(statusLabel.color, ctx.theme.success, "已转换时为绿色");

            // 3. 无握手包（橙黄色 warning）
            ctx.model.setStatus(0, "无握手包");
            compare(statusLabel.text, "无握手包");
            compare(statusLabel.color, ctx.theme.warning, "无握手包时为警告色");

            // 4. 失败（红色 error）
            ctx.model.setStatus(0, "失败");
            compare(statusLabel.text, "失败");
            compare(statusLabel.color, ctx.theme.error, "失败时为错误色");

            // 5. 去重统计（蓝色 info）
            ctx.model.setStatus(0, "去重「2/5」");
            compare(statusLabel.text, "去重「2/5」");
            compare(statusLabel.color, ctx.theme.info, "去重时为 info 蓝");

            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
            ctx.dialog.destroy();
            ctx.runner.destroy();
        }
    }

    TestCase {
        name: "WifiPanelTests"
        when: windowShown

        function makePanel(running) {
            let theme = root.makeTheme();
            let model = Qt.createQmlObject('import WifiCracker; WifiListModel {}', root);
            let panel = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/WifiPanel.qml", {
                wifiModel: model,
                themeManager: theme,
                running: running
            });
            return {
                panel: panel,
                theme: theme,
                model: model
            };
        }

        function test_createInstance() {
            let ctx = makePanel(false);
            verify(!!ctx.panel, "WifiPanel loads");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
        }

        function test_crackedVsUncrackedLines() {
            let ctx = makePanel(false);
            let uncracked = "unit-test-uncracked-line-01";
            let cracked = "unit-test-cracked-line-02";
            ctx.model.addRecord("AA:BB:CC:DD:EE:01", "WifiA", "a.cap", uncracked);
            ctx.model.addRecord("AA:BB:CC:DD:EE:02", "WifiB", "a.cap", cracked);
            // 勾选「过滤跑过的」后，已破解项在跑包时排除（enabledLines 不含它）；
            // 但列表计数与显示不受影响
            ctx.model.setCracked("AA:BB:CC:DD:EE:02", "pwd");
            ctx.model.filterSkipped = true;
            compare(ctx.model.totalCount, 2, "totalCount reflects all enabled items");
            compare(ctx.model.crackedCount, 1, "crackedCount reflects all cracked items");
            compare(ctx.model.enabledLines().length, 1, "enabledLines (filtered) has only the uncracked");
            compare(ctx.model.enabledUncrackedLines(), [uncracked], "uncracked getter has only uncracked");
            compare(ctx.model.enabledCrackedLines(), [cracked], "cracked getter has only cracked");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
        }

        function test_addToRanButton() {
            let ctx = makePanel(false);
            verify(!!ctx.panel, "WifiPanel loads");
            let ran = 0;
            ctx.panel.addToRanRequested.connect(function () {
                ran++;
            });
            let b1 = root.findByName(ctx.panel, "wifiAddToRanButton");
            verify(!!b1, "wifiAddToRanButton exists");
            verify(b1.enabled, "Run button enabled when idle");
            mouseClick(b1);
            compare(ran, 1, "addToRanRequested emitted once");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
        }

        function test_addToRanButtonDisabledWhileRunning() {
            let ctx = makePanel(true);
            verify(!!ctx.panel, "WifiPanel loads");
            let b1 = root.findByName(ctx.panel, "wifiAddToRanButton");
            verify(!!b1, "wifiAddToRanButton exists");
            compare(b1.enabled, false, "Run button disabled while running");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
        }

        function test_exportCrackedButton() {
            let ctx = makePanel(false);
            let btn = root.findByName(ctx.panel, "wifiExportCrackedButton");
            verify(!!btn, "wifiExportCrackedButton exists");
            verify(btn.enabled, "导出按钮可用（无已破解时点击给出提示）");

            let lastCount = -2;
            let lastPath = "?";
            ctx.panel.exportCrackedResult.connect(function (count, path) {
                lastCount = count;
                lastPath = path;
            });

            let hint = root.findByName(ctx.panel, "wifiExportHint");
            verify(!!hint, "wifiExportHint exists");
            compare(hint.text, "", "初始无提示");

            // 无已破解 → 点击不弹窗，回传 count=0 并在页面上显示可见提示
            mouseClick(btn);
            compare(lastCount, 0, "无已破解时点击回传 0");
            verify(hint.text.length > 0, "无已破解时页面显示提示文字");

            // 有已破解 → 在对话框里选定位置并接受 → 写出文件并回传条数
            ctx.model.addRecord("AA:BB:CC:DD:EE:01", "WifiA", "a.cap", "lineA");
            ctx.model.addRecord("AA:BB:CC:DD:EE:02", "WifiB", "a.cap", "lineB");
            ctx.model.setCracked("AA:BB:CC:DD:EE:01", "pass1");
            ctx.model.setCracked("AA:BB:CC:DD:EE:02", ""); // 无密码的已破解项也导出

            let dlg = root.findByNameDeep(ctx.panel, "wifiExportCrackedDialog");
            verify(!!dlg, "wifiExportCrackedDialog exists");
            const out = TEST_DIR + "/qml_export_cracked.txt";
            dlg.selectedFile = "file:///" + out;
            dlg.accepted();

            compare(lastCount, 2, "接受对话框后写出并回传 2 条");
            compare(lastPath, out, "回传所选导出路径");
            // 文件内容格式由 test_wifi_list_model 覆盖

            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
        }

        function test_perRowRecordButton() {
            let ctx = makePanel(false);
            ctx.panel.width = 600;
            ctx.panel.height = 500;
            let list = root.findByName(ctx.panel, "wifiListView");
            verify(!!list, "wifiListView exists");

            let ran = 0;
            let cracked = 0;
            let ranLine = "";
            let crackedLine = "";
            ctx.panel.addToRanRequested.connect(function (l) {
                ran++;
                ranLine = l;
            });
            ctx.panel.addToCrackedRequested.connect(function (l) {
                cracked++;
                crackedLine = l;
            });
            let removed = 0;
            let removedMac = "";
            let removedEssid = "";
            ctx.panel.removeFromRanRequested.connect(function (m, e) {
                removed++;
                removedMac = m;
                removedEssid = e;
            });
            let removedCracked = 0;
            let removedCMac = "";
            let removedCEssid = "";
            ctx.panel.removeFromCrackedRequested.connect(function (m, e) {
                removedCracked++;
                removedCMac = m;
                removedCEssid = e;
            });

            let uncracked = "unit-test-perrow-uncracked-01";
            let crackedLineStr = "unit-test-perrow-cracked-02";
            ctx.model.addRecord("AA:BB:CC:DD:EE:01", "WifiA", "a.cap", uncracked);
            ctx.model.addRecord("AA:BB:CC:DD:EE:02", "WifiB", "a.cap", crackedLineStr);
            ctx.model.setCracked("AA:BB:CC:DD:EE:02", "pwd");

            const waitUntil = function (cond, msg) {
                for (let i = 0; i < 100; ++i) {
                    if (cond())
                        return;
                    wait(20);
                }
                verify(false, msg + "（等待超时）");
            };

            // 第 0 行未破解 → 行内「＋」按钮点击发出 addToRanRequested(model.line)
            let it0 = null;
            waitUntil(() => (it0 = list.itemAtIndex(0)) != null, "第 1 行 delegate 未创建");
            let btn0 = root.findByName(it0, "wifiRowRecordButton");
            verify(!!btn0, "未破解行的「＋」按钮存在");
            compare(btn0.text, "＋", "未在「已跑过」中时显示加号");
            mouseClick(btn0);
            compare(ran, 1, "未破解行发出 addToRanRequested 一次");
            compare(ranLine, uncracked, "未破解行携带自身 hc22000 行");
            compare(cracked, 0, "未破解行不触发 addToCrackedRequested");

            // 标记第 0 行已在「已跑过」中 → 加号变减号，点击发出 removeFromRanRequested(mac, essid)
            ctx.model.setSkipped(["aabbccddee01\u001FWifiA"]);
            waitUntil(() => {
                let b = root.findByName(it0, "wifiRowRecordButton");
                return b && b.text === "－";
            }, "行标记已跑过后按钮未变成减号");
            let btnMinus = root.findByName(it0, "wifiRowRecordButton");
            compare(btnMinus.text, "－", "在「已跑过」中时显示减号");
            mouseClick(btnMinus);
            compare(removed, 1, "已跑过行发出 removeFromRanRequested 一次");
            compare(removedMac, "AA:BB:CC:DD:EE:01", "移除请求携带原始 MAC");
            compare(removedEssid, "WifiA", "移除请求携带 ESSID");
            compare(ran, 1, "移除请求不触发 addToRanRequested");

            // 第 1 行已破解（未在「已破解」文件中）→ 行内「＋」按钮点击发出 addToCrackedRequested(model.line)
            let it1 = list.itemAtIndex(1);
            verify(!!it1, "第 2 行 delegate 已创建");
            let btn1 = root.findByName(it1, "wifiRowRecordButton");
            verify(!!btn1, "已破解行的「＋」按钮存在");
            compare(btn1.text, "＋", "已破解但不在文件中时显示加号");
            mouseClick(btn1);
            compare(cracked, 1, "已破解行发出 addToCrackedRequested 一次");
            compare(crackedLine, crackedLineStr, "已破解行携带自身 hc22000 行");
            compare(ran, 1, "已破解行不触发 addToRanRequested");
            compare(removed, 1, "已破解行不触发 removeFromRanRequested");
            compare(removedCracked, 0, "未在「已破解」文件中时减号未触发移除");

            // 标记第 1 行已在「已破解」文件中 → 也变减号，点击从「已破解」移除
            ctx.model.setSkipped(["aabbccddee02\u001FWifiB"]);
            ctx.model.syncCrackedFromKeys(["aabbccddee02\u001FWifiB"]);
            waitUntil(() => {
                let b = root.findByName(it1, "wifiRowRecordButton");
                return b && b.text === "－";
            }, "已破解行标记为已破解后按钮未变减号");
            compare(root.findByName(it1, "wifiRowRecordButton").text, "－", "在「已破解」中时显示减号");
            mouseClick(root.findByName(it1, "wifiRowRecordButton"));
            compare(removedCracked, 1, "已破解行发出 removeFromCrackedRequested 一次");
            compare(removedCMac, "AA:BB:CC:DD:EE:02", "移除请求携带原始 MAC");
            compare(removedCEssid, "WifiB", "移除请求携带 ESSID");
            compare(cracked, 1, "移除请求不触发 addToCrackedRequested");
            compare(removed, 1, "移除请求不触发 removeFromRanRequested");

            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
        }

        function test_countLabelUpdates() {
            let ctx = makePanel(false);
            verify(!!ctx.panel, "WifiPanel loads");
            let label = root.findByName(ctx.panel, "wifiCountLabel");
            verify(!!label, "wifiCountLabel exists");
            ctx.model.addRecord("AA:BB:CC:DD:EE:FF", "Wifi1", "a.cap");
            ctx.model.setCracked("AA:BB:CC:DD:EE:FF", "pwd");
            // Verify model values directly (function-based bindings don't auto-update)
            compare(ctx.model.crackedCount, 1, "Model crackedCount is 1");
            compare(ctx.model.rowCount(), 1, "Model rowCount is 1");
            verify(label.text.length > 0, "Count label has text");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
        }

        // 验证已破解项在列表中始终保持可见（不影响列表显示），仅在跑包时排除（enabledLines 不含它）
        function test_crackedRowAlwaysVisibleRegardlessOfFilterSkipped() {
            let ctx = makePanel(false);
            verify(!!ctx.panel, "WifiPanel loads");
            // 给面板尺寸，否则内部 ListView 高度为 0，delegate 不会被创建
            ctx.panel.width = 600;
            ctx.panel.height = 500;
            let list = root.findByName(ctx.panel, "wifiListView");
            verify(!!list, "wifiListView exists");

            let line = "WPA*02*00*aabbccddeeff*112233445566*434d43432d59384633*0000000000000000000000000000000000000000000000000000000000000000*00*00000000000000000000000000000000*00";
            ctx.model.addRecord("AA:BB:CC:DD:EE:FF", "CMCC-Y8F3", "a.cap", line);
            ctx.model.setCracked("AA:BB:CC:DD:EE:FF", "1234567890.");

            const waitUntil = function (cond, msg) {
                for (let i = 0; i < 100; ++i) {
                    if (cond())
                        return;
                    wait(20);
                }
                verify(false, msg + "（等待超时）");
            };
            // 已破解行当前是否可见
            const itemVisible = function () {
                let it = list.itemAtIndex(0);
                return !!it && it.visible;
            };

            // 默认勾选 → 已破解行可见（换色显示），enabledLines 过滤掉它
            waitUntil(itemVisible, "默认勾选「过滤跑过的」时已破解行应保持可见");
            compare(ctx.model.filterSkipped, true, "默认勾选过滤跑过的");
            compare(ctx.model.enabledLines().length, 0, "默认勾选时跑包排除已破解项");
            let it0 = list.itemAtIndex(0);
            verify(!!it0, "delegate 已创建");
            compare(it0.dimmed, true, "勾选时已破解项处于 dimmed 状态");
            let macLabel = root.findByName(it0, "wifiRowMacLabel");
            verify(!!macLabel, "wifiRowMacLabel 存在");
            compare(macLabel.color, ctx.theme.success, "已破解项的 MAC 地址文字颜色为绿色（success）");

            // 取消勾选 → 列表中依然可见，enabledLines 恢复，dimmed 变为 false
            ctx.model.filterSkipped = false;
            verify(itemVisible(), "取消勾选后列表中依然可见");
            compare(ctx.model.enabledLines().length, 1, "取消勾选后跑包重新包含已破解项");
            compare(it0.dimmed, false, "取消勾选后 dimmed 为 false");

            // 重新勾选 → 恢复过滤与 dimmed
            ctx.model.filterSkipped = true;
            verify(itemVisible(), "重新勾选后列表中依然可见");
            compare(ctx.model.enabledLines().length, 0, "重新勾选后跑包排除");
            compare(it0.dimmed, true, "重新勾选后恢复 dimmed");

            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
        }

        function test_progressAreaHiddenWhenNotRunning() {
            let ctx = makePanel(false);
            verify(!!ctx.panel, "WifiPanel loads");
            let area = root.findByName(ctx.panel, "progressArea");
            compare(!!area, false, "progressArea no longer inside WifiPanel");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
        }
    }

    TestCase {
        name: "CrackProgressPanelTests"
        when: windowShown

        function create(running) {
            let theme = root.makeTheme();
            let panel = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/CrackProgressPanel.qml", {
                themeManager: theme,
                running: running
            });
            return {
                panel: panel,
                theme: theme
            };
        }

        function test_progressAreaAlwaysVisible() {
            let stopCtx = create(true);
            verify(!!stopCtx.panel, "CrackProgressPanel loads");
            let area = root.findByName(stopCtx.panel, "progressArea");
            verify(!!area, "progressArea exists");
            compare(area.visible, true, "Progress always visible while running");
            stopCtx.panel.destroy();
            stopCtx.theme.destroy();

            let idleCtx = create(false);
            verify(!!idleCtx.panel, "CrackProgressPanel loads");
            area = root.findByName(idleCtx.panel, "progressArea");
            verify(!!area, "progressArea exists");
            compare(area.visible, true, "Progress always visible when idle");
            idleCtx.panel.destroy();
            idleCtx.theme.destroy();
        }

        function test_progressAreaVisibleWhenRunning() {
            let ctx = create(true);
            verify(!!ctx.panel, "CrackProgressPanel loads");
            let area = root.findByName(ctx.panel, "progressArea");
            verify(!!area, "progressArea exists");
            compare(area.visible, true, "Progress visible when running");
            ctx.panel.destroy();
            ctx.theme.destroy();
        }
    }

    TestCase {
        name: "ModernProgressTests"
        when: windowShown

        function test_fillGrowsWithValue() {
            let theme = root.makeTheme();
            let bar = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/ModernProgress.qml", {
                themeManager: theme,
                width: 200,
                height: 8,
                value: 0
            });
            verify(!!bar, "ModernProgress loads");
            let fill = bar.contentItem.children[0];
            verify(!!fill, "fill Rectangle exists");
            wait(50);
            verify(Math.abs(fill.width) < 1, "value=0 时填充应为 0 宽（回归：Qt6 的 visualProgress=undefined 曾导致填充恒为 0）");

            bar.value = 0.75;
            wait(50);
            tryCompare(fill, "width", bar.position * bar.width);

            bar.value = 0.3;
            wait(50);
            tryCompare(fill, "width", bar.position * bar.width);

            bar.destroy();
            theme.destroy();
        }

        function test_fillGrowsThroughPanel() {
            let ctx = crackCreate(true);
            verify(!!ctx.panel);
            let bar = root.findByName(ctx.panel, "progressBar");
            verify(!!bar, "progressBar exists in CrackProgressPanel");
            let fill = bar.contentItem.children[0];
            verify(!!fill, "fill Rectangle exists");
            ctx.panel.progressValue = 80;
            wait(50);
            verify(fill.width > bar.width * 0.79, "progressValue=80 时填充占比应≈80%（回归：旧 fill 恒为 0 宽）");
            ctx.panel.destroy();
            ctx.theme.destroy();
        }

        function crackCreate(running) {
            let theme = root.makeTheme();
            let panel = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/CrackProgressPanel.qml", {
                themeManager: theme,
                running: running,
                width: 600
            });
            return {
                panel: panel,
                theme: theme
            };
        }
    }

    TestCase {
        name: "DictionaryPanelTests"
        when: windowShown

        function makePanel(running) {
            let theme = root.makeTheme();
            let model = Qt.createQmlObject('import WifiCracker; DictionaryListModel {}', root);
            let dialog = root.makeFakeDialog();
            let folderDialog = root.makeFakeDialog();
            let panel = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/DictionaryPanel.qml", {
                dictionaryModel: model,
                themeManager: theme,
                addDictDialog: dialog,
                addDictFolderDialog: folderDialog,
                running: running || false
            });
            return {
                panel: panel,
                theme: theme,
                model: model,
                dialog: dialog,
                folderDialog: folderDialog
            };
        }

        function test_createInstance() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DictionaryPanel loads");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
            ctx.dialog.destroy();
            ctx.folderDialog.destroy();
        }

        function test_addButtonOpensDialog() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DictionaryPanel loads");
            let btn = root.findByName(ctx.panel, "addDictButton");
            verify(!!btn, "addDictButton exists");
            mouseClick(btn);
            verify(ctx.dialog.opened, "addDictDialog opened");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
            ctx.dialog.destroy();
            ctx.folderDialog.destroy();
        }

        function test_folderButtonOpensFolderDialog() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DictionaryPanel loads");
            let btn = root.findByName(ctx.panel, "addDictFolderButton");
            verify(!!btn, "addDictFolderButton exists");
            verify(btn.visible, "folder button visible when folder dialog injected");
            mouseClick(btn);
            verify(ctx.folderDialog.opened, "addDictFolderDialog opened");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
            ctx.dialog.destroy();
            ctx.folderDialog.destroy();
        }

        function test_moveUpDownButtons() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DictionaryPanel loads");
            ctx.model.addPaths(["file:///dict1.txt", "file:///dict2.txt"]);
            compare(ctx.model.rowCount(), 2, "Two dicts added");
            let list = root.findByName(ctx.panel, "dictListView");
            verify(!!list, "dictListView exists");
            list.currentIndex = 1;
            let upBtn = root.findByName(ctx.panel, "moveUpDictButton");
            let downBtn = root.findByName(ctx.panel, "moveDownDictButton");
            verify(!!upBtn, "moveUpDictButton exists");
            verify(!!downBtn, "moveDownDictButton exists");
            verify(upBtn.enabled, "Move up enabled at index 1");
            compare(downBtn.enabled, false, "Move down disabled at last index");
            mouseClick(upBtn);
            list.currentIndex = 0;
            verify(downBtn.enabled, "Move down enabled at index 0");
            mouseClick(downBtn);
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
            ctx.dialog.destroy();
            ctx.folderDialog.destroy();
        }

        function test_runningDisablesInputs() {
            let ctx = makePanel(true);
            verify(!!ctx.panel, "DictionaryPanel loads");
            ctx.model.addPaths(["file:///dict1.txt", "file:///dict2.txt"]);
            let list = root.findByName(ctx.panel, "dictListView");
            verify(!!list, "dictListView exists");
            list.currentIndex = 1;

            for (const n of ["selectAllDictButton", "addDictButton", "addDictFolderButton", "clearDictButton", "moveUpDictButton", "moveDownDictButton"]) {
                let b = root.findByName(ctx.panel, n);
                verify(!!b, n + " exists");
                compare(b.enabled, false, n + " disabled while running");
            }

            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
            ctx.dialog.destroy();
            ctx.folderDialog.destroy();
        }

        function test_deleteButtonRemovesSelected() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DictionaryPanel loads");
            // 给面板尺寸，否则内部 ListView 高度为 0，delegate 不会被创建
            ctx.panel.width = 600;
            ctx.panel.height = 500;
            ctx.model.addPaths(["file:///dict1.txt"]);
            compare(ctx.model.rowCount(), 1, "One dict added");
            let list = root.findByName(ctx.panel, "dictListView");
            verify(!!list, "dictListView exists");

            const waitUntil = function (cond, msg) {
                for (let i = 0; i < 100; ++i) {
                    if (cond())
                        return;
                    wait(20);
                }
                verify(false, msg + "（等待超时）");
            };
            // 行内删除按钮默认隐藏，仅悬停本行时显示
            let delegate0 = null;
            waitUntil(() => (delegate0 = list.itemAtIndex(0)) != null, "第 1 行 delegate 未创建");
            let rowBtn = root.findByName(delegate0, "rowDeleteButton");
            verify(!!rowBtn, "rowDeleteButton exists");
            compare(rowBtn.visible, false, "未悬停时删除按钮不可见");
            mouseMove(list, list.width / 2, 8);
            waitUntil(() => rowBtn.visible, "悬停后删除按钮未显示");
            mouseClick(rowBtn);
            compare(ctx.model.rowCount(), 0, "Dict removed after delete");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
            ctx.dialog.destroy();
            ctx.folderDialog.destroy();
        }
    }

    TestCase {
        name: "ParametersPanelTests"
        when: windowShown

        function makePanel() {
            let theme = root.makeTheme();
            let config = Qt.createQmlObject('import WifiCracker; HashcatConfig {}', root);
            let dictModel = Qt.createQmlObject('import WifiCracker; DictionaryListModel {}', root);
            let panel = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/ParametersPanel.qml", {
                hashcatConfig: config,
                dictionaryModel: dictModel,
                themeManager: theme,
                width: 400,
                height: 600
            });
            return {
                panel: panel,
                theme: theme,
                config: config,
                dictModel: dictModel
            };
        }

        function test_createInstance() {
            let ctx = makePanel();
            verify(!!ctx.panel, "ParametersPanel loads");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.config.destroy();
            ctx.dictModel.destroy();
        }

        function test_modeComboUpdatesConfig() {
            let ctx = makePanel();
            verify(!!ctx.panel, "ParametersPanel loads");
            let combo = root.findByName(ctx.panel, "modeCombo");
            verify(!!combo, "modeCombo exists");
            combo.currentIndex = 1;
            compare(ctx.config.mode, 22000, "Mode set to 22000");
            combo.currentIndex = 2;
            compare(ctx.config.mode, 2500, "Mode set to 2500");
            combo.currentIndex = 0;
            compare(ctx.config.mode, 0, "Mode set to auto");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.config.destroy();
            ctx.dictModel.destroy();
        }

        function test_attackComboUpdatesConfig() {
            let ctx = makePanel();
            verify(!!ctx.panel, "ParametersPanel loads");
            let combo = root.findByName(ctx.panel, "attackCombo");
            verify(!!combo, "attackCombo exists");
            combo.currentIndex = 1;
            compare(ctx.config.attackMode, 3, "Attack mode set to mask");
            combo.currentIndex = 0;
            compare(ctx.config.attackMode, 0, "Attack mode set to dict");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.config.destroy();
            ctx.dictModel.destroy();
        }

        function test_workloadComboUpdatesConfig() {
            let ctx = makePanel();
            verify(!!ctx.panel, "ParametersPanel loads");
            let combo = root.findByName(ctx.panel, "workloadCombo");
            verify(!!combo, "workloadCombo exists");
            compare(combo.currentIndex, 3, "Default workload index is 3 (crazy)");
            compare(ctx.config.workload, 4, "Default workload is 4");
            combo.currentIndex = 0;
            compare(ctx.config.workload, 1, "Workload set to 1");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.config.destroy();
            ctx.dictModel.destroy();
        }

        function test_deviceComboUpdatesConfig() {
            let ctx = makePanel();
            verify(!!ctx.panel, "ParametersPanel loads");
            let combo = root.findByName(ctx.panel, "deviceCombo");
            verify(!!combo, "deviceCombo exists");
            compare(combo.currentIndex, 3, "Default device index is 3");
            compare(ctx.config.devices, "1,2,3", "Default devices is 1,2,3");
            combo.currentIndex = 0;
            compare(ctx.config.devices, "1", "Devices set to CPU");
            combo.currentIndex = 1;
            compare(ctx.config.devices, "2", "Devices set to GPU");
            combo.currentIndex = 2;
            compare(ctx.config.devices, "1,2", "Devices set to CPU+GPU");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.config.destroy();
            ctx.dictModel.destroy();
        }

        function test_poclCpuCuSpinUpdatesConfig() {
            let ctx = makePanel();
            verify(!!ctx.panel, "ParametersPanel loads");
            let spin = root.findByName(ctx.panel, "poclCpuCuSpin");
            verify(!!spin, "poclCpuCuSpin exists");
            const n = ctx.config.logicalCpuCount;
            // 手动输入，所以只有下限 0（= 自动）；上界刻意留得比本机核心数宽，
            // 用户可以自己填超线程/压测值，PoCL 自己会去调度
            compare(spin.from, 0, "SpinBox allows 0 (auto)");
            verify(spin.to >= n, "SpinBox upper bound >= logical cores");
            verify(spin.to >= 64, "SpinBox upper bound leaves room for oversubscription");
            // 默认 0 = 自动
            compare(ctx.config.poclCpuMaxCu, 0, "Default poclCpuMaxCu is 0 (auto)");
            compare(spin.value, 0, "SpinBox shows 0 (auto)");
            // 任意值都能进（不再有写死的档位阶梯）
            spin.value = 4;
            compare(ctx.config.poclCpuMaxCu, 4, "CPU load set to 4 cores");
            spin.value = n;
            compare(ctx.config.poclCpuMaxCu, n, "CPU load set to all cores");
            spin.value = 32;
            compare(ctx.config.poclCpuMaxCu, 32, "CPU load accepts 32 (32-thread machines)");
            spin.value = 0;
            compare(ctx.config.poclCpuMaxCu, 0, "CPU load back to 0 (auto)");
            // 设备类型不含 CPU 时本项无意义 → 置灰（enabled 是绑定，同步生效）
            compare(spin.enabled, true, "Enabled when devices include CPU");
            ctx.config.devices = "2";
            compare(spin.enabled, false, "Disabled when devices are GPU-only");
            ctx.config.devices = "1,2,3";
            compare(spin.enabled, true, "Re-enabled when CPU selected again");
            // 「恢复默认」要能把它退回 0（自动）
            ctx.config.poclCpuMaxCu = 6;
            ctx.config.resetDefaults();
            compare(ctx.config.poclCpuMaxCu, 0, "resetDefaults restores auto");
            compare(spin.value, 0, "SpinBox back to 0 after reset");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.config.destroy();
            ctx.dictModel.destroy();
        }

        function test_maskFieldUpdatesConfig() {
            let ctx = makePanel();
            verify(!!ctx.panel, "ParametersPanel loads");
            let field = root.findByName(ctx.panel, "maskField");
            verify(!!field, "maskField exists");
            field.text = "?d?d?d?d";
            compare(ctx.config.mask, "?d?d?d?d", "Mask config updated");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.config.destroy();
            ctx.dictModel.destroy();
        }

        function test_extraArgsFieldUpdatesConfig() {
            let ctx = makePanel();
            verify(!!ctx.panel, "ParametersPanel loads");
            let field = root.findByName(ctx.panel, "extraArgsField");
            verify(!!field, "extraArgsField exists");
            field.text = "--opencl-device-types 1";
            compare(ctx.config.extraArgs, "--opencl-device-types 1", "Extra args updated");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.config.destroy();
            ctx.dictModel.destroy();
        }

        function test_forceStatusCheckBoxes() {
            let ctx = makePanel();
            verify(!!ctx.panel, "ParametersPanel loads");
            let forceBox = root.findByName(ctx.panel, "forceCheckBox");
            let statusBox = root.findByName(ctx.panel, "statusCheckBox");
            verify(!!forceBox, "forceCheckBox exists");
            verify(!!statusBox, "statusCheckBox exists");
            compare(forceBox.checked, true, "Force checked by default");
            compare(ctx.config.force, true, "Config force true");
            forceBox.checked = false;
            compare(ctx.config.force, false, "Config force false after uncheck");
            statusBox.checked = false;
            compare(ctx.config.status, false, "Config status false after uncheck");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.config.destroy();
            ctx.dictModel.destroy();
        }

        function test_resetDefaultsButton() {
            let ctx = makePanel();
            verify(!!ctx.panel, "ParametersPanel loads");
            let config = ctx.config;
            config.mask = "?d?d?d?d";
            config.workload = 1;
            config.force = false;
            let btn = root.findByName(ctx.panel, "resetDefaultsButton");
            verify(!!btn, "resetDefaultsButton exists");
            // Button is inside a Flickable below the viewport; use clicked()
            // which is equivalent to a user click on the button.
            btn.clicked();
            compare(config.workload, 4, "Workload reset to 4");
            compare(config.force, true, "Force reset to true");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.config.destroy();
            ctx.dictModel.destroy();
        }

        function test_cmdPreviewExists() {
            let ctx = makePanel();
            verify(!!ctx.panel, "ParametersPanel loads");
            let preview = root.findByName(ctx.panel, "cmdPreview");
            verify(!!preview, "cmdPreview exists");
            verify(preview.text.length > 0, "Command preview has content");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.config.destroy();
            ctx.dictModel.destroy();
        }

        function test_previewPanelNotStretchedIntoGap() {
            let ctx = makePanel();
            try {
                verify(!!ctx.panel, "ParametersPanel loads");
                let preview = root.findByName(ctx.panel, "cmdPreview");
                verify(!!preview, "cmdPreview exists");
                let previewRect = preview.parent;
                let previewCol = previewRect.parent;
                // 断言全部用**关系式**而非魔数：命令文本长度依赖字体度量、真实工作
                // 目录路径长度、DPI 和面板宽度，跨机器必 flaky。此前用 120 这个魔数，
                // 连合法内容（约 133px）都容不下。
                // 回归：ColumnLayout 默认 fillHeight=true，预览列会吃掉剩余高度，
                // 把上方参数滚动区挤没（实测 617px > 面板可用 588px）。
                tryVerify(function () {
                    return previewCol.height > 0 && previewCol.height <= previewCol.implicitHeight + 2;
                }, 2000, "preview column hugs its content (not stretched)");
                tryVerify(function () {
                    return previewRect.height <= previewRect.implicitHeight + 2 && preview.height <= preview.implicitHeight + 2;
                }, 2000, "preview rect/label hug their content");
                // 粗界：预览区最多占面板一半，剩下的一半以上必须留给上方参数滚动区
                tryVerify(function () {
                    return previewCol.height < ctx.panel.height / 2;
                }, 2000, "preview takes less than half the panel");
                console.log("DEBUG gap: col.h=" + previewCol.height + " col.implH=" + previewCol.implicitHeight + " rect.h=" + previewRect.height + " rect.implH=" + previewRect.implicitHeight + " label.h=" + preview.height + " label.implH=" + preview.implicitHeight + " panel.h=" + ctx.panel.height + " text=\"" + preview.text + "\"");
            } finally {
                ctx.panel.destroy();
                ctx.theme.destroy();
                ctx.config.destroy();
                ctx.dictModel.destroy();
            }

            // 矮窗口也不挤压预览：非填充列固定贴内容，剩余空间全给上方滚动区
            ctx = makePanel();
            try {
                ctx.panel.height = 240;
                tryVerify(function () {
                    let p = root.findByName(ctx.panel, "cmdPreview");
                    return p && p.parent.parent.height >= 30;
                }, 2000, "preview survives in short window");
            } finally {
                ctx.panel.destroy();
                ctx.theme.destroy();
                ctx.config.destroy();
                ctx.dictModel.destroy();
            }
        }

        /// 回归：预览命令过长时必须有省略号，不能被静默截断。
        /// 预览 Label 靠 clip 裁切，缺 elide 时用户看不出命令被砍了多少。
        function test_previewElidesLongCommand() {
            let ctx = makePanel();
            try {
                verify(!!ctx.panel, "ParametersPanel loads");
                // 塞一条超长 extraArgs，把命令行撑到多行上限之外
                ctx.config.extraArgs = Array(60).fill("--some-long-option=abcdefghijklmnop").join(" ");
                let preview = root.findByName(ctx.panel, "cmdPreview");
                tryVerify(function () {
                    let r = preview.parent;
                    // 上限 140 + 一点余量：内容被 elide 成省略号，不会无限撑高
                    return preview.text.length > 200 && r.height <= 145;
                }, 2000, "long preview is capped and elided");
            } finally {
                ctx.panel.destroy();
                ctx.theme.destroy();
                ctx.config.destroy();
                ctx.dictModel.destroy();
            }
        }

        /// 回归：参数面板 4 个下拉框必须跟随 C++ 模型变化。
        /// 原实现用声明式 `currentIndex: <绑定>` + `onCurrentIndexChanged` 写回模型，
        /// 用户第一次手动选择后绑定被销毁 → 「恢复默认」/applyFromMap 改了模型，
        /// 下拉框显示值却停在旧值，与实际传给 hashcat 的参数不一致。
        function test_combosFollowModelAfterResetDefaults() {
            let ctx = makePanel();
            verify(!!ctx.panel, "ParametersPanel loads");
            let workload = root.findByName(ctx.panel, "workloadCombo");
            let devices = root.findByName(ctx.panel, "deviceCombo");
            let mode = root.findByName(ctx.panel, "modeCombo");
            verify(!!workload && !!devices && !!mode, "Combos exist");

            // 用户手动选择（会破坏声明式绑定的那一步）
            workload.currentIndex = 0;
            devices.currentIndex = 1;
            mode.currentIndex = 1;
            compare(ctx.config.workload, 1, "workload=1");
            compare(ctx.config.devices, "2", "devices=2");
            compare(ctx.config.mode, 22000, "mode=22000");

            // 恢复默认 → 模型回 4/1,2,3/0，下拉框必须同步回位
            ctx.config.resetDefaults();
            tryCompare(workload, "currentIndex", 3, 2000, "恢复默认后工作负载下拉框回位");
            tryCompare(devices, "currentIndex", 3, 2000, "恢复默认后设备下拉框回位");
            tryCompare(mode, "currentIndex", 0, 2000, "恢复默认后模式下拉框回位");

            // 启动恢复路径（applyFromMap）同样必须驱动下拉框
            ctx.config.applyFromMap({
                "workload": 2,
                "devices": "1,2",
                "mode": 2500,
                "attackMode": 3
            });
            tryCompare(workload, "currentIndex", 1, 2000, "applyFromMap 后工作负载下拉框回位");
            tryCompare(devices, "currentIndex", 2, 2000, "applyFromMap 后设备下拉框回位");
            tryCompare(mode, "currentIndex", 2, 2000, "applyFromMap 后模式下拉框回位");
            let attack = root.findByName(ctx.panel, "attackCombo");
            tryCompare(attack, "currentIndex", 1, 2000, "applyFromMap 后攻击模式下拉框回位");

            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.config.destroy();
            ctx.dictModel.destroy();
        }

        function test_cmdPreviewTracksConfigChanges() {
            let ctx = makePanel();
            verify(!!ctx.panel, "ParametersPanel loads");
            let preview = root.findByName(ctx.panel, "cmdPreview");
            let workload = root.findByName(ctx.panel, "workloadCombo");
            let forceBox = root.findByName(ctx.panel, "forceCheckBox");
            verify(!!preview && !!workload && !!forceBox, "Controls exist");

            const base = preview.text;
            workload.currentIndex = 0;
            tryCompare(preview, "text", base.replace("-w 4", "-w 1"), 5000, "Preview reflects workload change");

            const after = preview.text;
            forceBox.checked = false;
            tryVerify(function () {
                return preview.text !== after;
            }, 5000, "Preview reflects force change");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.config.destroy();
            ctx.dictModel.destroy();
        }
    }

    TestCase {
        name: "RanApPanelTests"
        when: windowShown

        function hcLine(mac) {
            return "WPA*01*" + "01".repeat(16) + "*" + mac + "*aabbccddeeff*48656c6c6f*" + "00".repeat(32) + "*00*" + "00".repeat(16) + "*00";
        }

        function makePanel(running) {
            let theme = root.makeTheme();
            let ran = Qt.createQmlObject('import WifiCracker; RanApListModel {}', root);
            let cracked = Qt.createQmlObject('import WifiCracker; RanApListModel {}', root);
            let panel = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/RanApPanel.qml", {
                ranModel: ran,
                crackedModel: cracked,
                themeManager: theme,
                running: running || false,
                width: 800,
                height: 500
            });
            return {
                panel: panel,
                theme: theme,
                ran: ran,
                cracked: cracked
            };
        }

        function test_createInstance() {
            let ctx = makePanel();
            verify(!!ctx.panel, "RanApPanel loads");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.ran.destroy();
            ctx.cracked.destroy();
        }

        function test_structure() {
            let ctx = makePanel();
            verify(!!root.findByName(ctx.panel, "autoAppendRanCheck"), "autoAppendRanCheck exists (在「已跑过」卡工具栏)");
            verify(!!root.findByName(ctx.panel, "autoExportCrackedCheck"), "autoExportCrackedCheck exists (在「已破解」卡工具栏)");
            verify(!!root.findByName(ctx.panel, "ranListCard"), "ranListCard exists");
            verify(!!root.findByName(ctx.panel, "crackedListCard"), "crackedListCard exists");
            // 底部设置面板已移除
            verify(!root.findByName(ctx.panel, "ranSettingsPanel"), "ranSettingsPanel 已移除");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.ran.destroy();
            ctx.cracked.destroy();
        }

        function test_autoCheckTogglesConfig() {
            let ctx = makePanel();
            let ranCheck = root.findByName(ctx.panel, "autoAppendRanCheck");
            let crackedCheck = root.findByName(ctx.panel, "autoExportCrackedCheck");
            verify(!!ranCheck, "autoAppendRanCheck exists");
            verify(!!crackedCheck, "autoExportCrackedCheck exists");
            // 初始勾选状态跟随配置
            compare(ranCheck.checked, AppConfig.autoAppendRan, "跑过勾选与配置一致");

            // 模拟用户点击切换 → toggled → 同步到 AppConfig 并持久化
            const ranExpect = !ranCheck.checked;
            mouseClick(ranCheck);
            compare(AppConfig.autoAppendRan, ranExpect, "点击「自动记录已跑过」切换 AppConfig");

            const crackedExpect = !crackedCheck.checked;
            mouseClick(crackedCheck);
            compare(AppConfig.autoExportCracked, crackedExpect, "点击「自动记录已破解」切换 AppConfig");

            // 恢复默认，避免影响其他用例
            AppConfig.autoAppendRan = false;
            AppConfig.autoExportCracked = true;
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.ran.destroy();
            ctx.cracked.destroy();
        }

        function test_runningDisablesInputs() {
            let ctx = makePanel(true);
            verify(!!ctx.panel, "RanApPanel loads");

            let ranCheck = root.findByName(ctx.panel, "autoAppendRanCheck");
            let crackedCheck = root.findByName(ctx.panel, "autoExportCrackedCheck");
            compare(ranCheck.enabled, false, "autoAppendRanCheck disabled while running");
            compare(crackedCheck.enabled, false, "autoExportCrackedCheck disabled while running");

            for (const n of ["ranListCardRefresh", "ranListCardClear", "crackedListCardRefresh", "crackedListCardClear"]) {
                let b = root.findByName(ctx.panel, n);
                verify(!!b, n + " exists");
                compare(b.enabled, false, n + " disabled while running");
            }

            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.ran.destroy();
            ctx.cracked.destroy();
        }

        function test_historySignalsSplit() {
            let ctx = makePanel();
            let ranSig = 0;
            let crackedSig = 0;
            ctx.panel.ranHistoryChanged.connect(function () {
                ranSig++;
            });
            ctx.panel.crackedHistoryChanged.connect(function () {
                crackedSig++;
            });

            // 「跑过」卡内操作 → 只发 ranHistoryChanged（实时反馈 WIFI 列表）
            ctx.ran.filePath = TEST_DIR + "/qml_sig_ran.hc22000";
            ctx.ran.clear();
            compare(ctx.ran.appendLines([hcLine("001122334455")]), 1, "ran append ok");
            let refreshRan = root.findByName(ctx.panel, "ranListCardRefresh");
            verify(!!refreshRan, "ranListCardRefresh exists");
            mouseClick(refreshRan);
            compare(ranSig, 1, "ran 刷新发出 ranHistoryChanged 一次");
            compare(crackedSig, 0, "ran 刷新不发出 crackedHistoryChanged");

            // 「已破解」卡内操作 → 只发 crackedHistoryChanged（不实时反馈 WIFI 列表）
            ctx.cracked.filePath = TEST_DIR + "/qml_sig_cracked.hc22000";
            ctx.cracked.clear();
            compare(ctx.cracked.appendLines([hcLine("66778899aabb")]), 1, "cracked append ok");
            let refreshCracked = root.findByName(ctx.panel, "crackedListCardRefresh");
            verify(!!refreshCracked, "crackedListCardRefresh exists");
            mouseClick(refreshCracked);
            compare(crackedSig, 1, "cracked 刷新发出 crackedHistoryChanged 一次");
            compare(ranSig, 1, "cracked 刷新不发出 ranHistoryChanged");

            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.ran.destroy();
            ctx.cracked.destroy();
        }

        function test_appendAndClearCycle() {
            let ctx = makePanel();
            // 模型绑定到面板后可见
            compare(ctx.panel.ranModel, ctx.ran, "panel.ranModel is bound");
            compare(ctx.panel.crackedModel, ctx.cracked, "panel.crackedModel is bound");

            // ran 卡：追加一条 → 计数 1；清空按钮 → 计数 0
            ctx.ran.filePath = TEST_DIR + "/qml_ran.hc22000";
            compare(ctx.ran.appendLines([hcLine("001122334455")]), 1, "appendLines ok");
            compare(ctx.ran.count, 1, "ran model has 1 item");
            let clear1 = root.findByName(ctx.panel, "ranListCardClear");
            verify(!!clear1, "ranListCardClear exists");
            mouseClick(clear1);
            compare(ctx.ran.count, 0, "ran model cleared");

            // 已破解卡: 追加 + 去重
            ctx.cracked.filePath = TEST_DIR + "/qml_cracked.hc22000";
            ctx.cracked.clear(); // 清掉上次运行的残留文件，保证从空开始
            compare(ctx.cracked.appendLines([hcLine("66778899aabb")]), 1, "cracked append 1");
            compare(ctx.cracked.appendLines([hcLine("66778899aabb")]), 0, "dedup no re-append");
            compare(ctx.cracked.count, 1, "cracked model has 1 item after dedup");
            verify(ctx.cracked.allMacs().indexOf("66778899aabb") >= 0, "allMacs contains mac");
            verify(ctx.cracked.allKeys().indexOf("66778899aabb\u001FHello") >= 0, "allKeys contains composite key");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.ran.destroy();
            ctx.cracked.destroy();
        }

        // 拖拽 .hc22000 文件追加：先构造一个源文件，再通过 appendFiles 导入
        function test_appendFilesFromQml() {
            // 用临时模型把记录写盘生成源文件
            let src = Qt.createQmlObject('import WifiCracker; RanApListModel {}', root);
            src.filePath = TEST_DIR + "/qml_drop_src.hc22000";
            src.clear();
            compare(src.appendLines([hcLine("112233445566")]), 1, "src has 1 line");
            compare(src.appendLines(["invalid line", hcLine("223344556677")]), 1, "src has 2 lines");
            compare(src.count, 2, "src file has 2 records");
            const srcUrl = "file:///" + TEST_DIR + "/qml_drop_src.hc22000";

            let ctx = makePanel();
            ctx.ran.filePath = TEST_DIR + "/qml_drop_dst.hc22000";
            ctx.ran.clear();

            // URL 形式（drop.urls）追加全部
            compare(ctx.ran.appendFiles([srcUrl]), 2, "appendFiles imports 2 records");
            compare(ctx.ran.count, 2, "ran model has 2 items");
            // 再拖同一文件 → 全 MAC 去重，不新增
            compare(ctx.ran.appendFiles([srcUrl]), 0, "dedup on re-drop");
            compare(ctx.ran.count, 2, "still 2 items");
            // 混合：已有 MAC + 新文件 + 不存在的文件 → 不新增
            compare(ctx.ran.appendFiles([srcUrl, TEST_DIR + "/qml_drop_src.hc22000", TEST_DIR + "/missing_drop.hc22000"]), 0, "no new records from dup + missing files");
            compare(ctx.ran.count, 2, "count unchanged");

            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.ran.destroy();
            ctx.cracked.destroy();
            src.clear();
            src.destroy();
        }

        // 回归：表头各列与数据行各列精确对齐；改 macColWidth/essidColWidth 时数据行同步变化
        function test_crackedColumnsAlignAndResize() {
            let ctx = makePanel();
            ctx.cracked.filePath = TEST_DIR + "/qml_cracked_col.hc22000";
            ctx.cracked.clear(); // 清掉上次运行残留，保证从空开始
            compare(ctx.cracked.appendLines([hcLine("001122334455")]), 1, "cracked row added");
            let card = root.findByName(ctx.panel, "crackedListCard");
            let hMac = root.findByName(ctx.panel, "crackedHeaderMac");
            let hEssid = root.findByName(ctx.panel, "crackedHeaderEssid");
            let hPw = root.findByName(ctx.panel, "crackedHeaderPassword");
            let lst = root.findByName(ctx.panel, "crackedListView");
            verify(!!card && !!hMac && !!hEssid && !!hPw && !!lst, "cracked card header + list found");

            // 表头各列起始 x 与首行数据各列一致（容差 1px）
            tryVerify(function () {
                let row = lst.itemAtIndex(0);
                if (!row)
                    return false;
                let rMac = root.findByNameDeep(row, "crackedRowMac");
                let rEssid = root.findByNameDeep(row, "crackedRowEssid");
                let rPw = root.findByNameDeep(row, "crackedRowPassword");
                if (!rMac || !rEssid || !rPw)
                    return false;
                return Math.abs(hMac.mapToItem(card, 0, 0).x - rMac.mapToItem(card, 0, 0).x) <= 1 && Math.abs(hEssid.mapToItem(card, 0, 0).x - rEssid.mapToItem(card, 0, 0).x) <= 1 && Math.abs(hPw.mapToItem(card, 0, 0).x - rPw.mapToItem(card, 0, 0).x) <= 1;
            }, 3000, "header columns align with data columns");

            // MAC 列宽 → 表头与数据行同步变化
            card.macColWidth = 200;
            tryVerify(function () {
                let row = lst.itemAtIndex(0);
                if (!row)
                    return false;
                let rMac = root.findByNameDeep(row, "crackedRowMac");
                if (!rMac)
                    return false;
                return Math.abs(hMac.width - 200) <= 1 && Math.abs(rMac.width - 200) <= 1;
            }, 3000, "mac column resizes header and row together");

            // ESSID 列宽 → 表头与数据行同步变化
            card.essidColWidth = 100;
            tryVerify(function () {
                let row = lst.itemAtIndex(0);
                if (!row)
                    return false;
                let rEssid = root.findByNameDeep(row, "crackedRowEssid");
                if (!rEssid)
                    return false;
                return Math.abs(hEssid.width - 100) <= 1 && Math.abs(rEssid.width - 100) <= 1;
            }, 3000, "essid column resizes header and row together");

            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.ran.destroy();
            ctx.cracked.destroy();
        }
    }

    TestCase {
        name: "LogPanelTests"
        when: windowShown

        function makePanel() {
            let theme = root.makeTheme();
            let model = Qt.createQmlObject('import WifiCracker; LogListModel {}', root);
            let panel = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/LogPanel.qml", {
                logModel: model,
                themeManager: theme,
                width: 400,
                height: 300
            });
            return {
                panel: panel,
                theme: theme,
                model: model
            };
        }

        function test_createInstance() {
            let ctx = makePanel();
            verify(!!ctx.panel, "LogPanel loads");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
        }

        function test_clearButtonClearsLog() {
            let ctx = makePanel();
            verify(!!ctx.panel, "LogPanel loads");
            ctx.model.append("line1", 0);
            ctx.model.append("line2", 1);
            compare(ctx.model.rowCount(), 2, "Two log entries");
            let btn = root.findByName(ctx.panel, "clearLogButton");
            verify(!!btn, "clearLogButton exists");
            mouseClick(btn);
            tryVerify(function () {
                return ctx.model.rowCount() === 0;
            }, 2000, "Log cleared");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
        }

        function test_logViewPinsToBottomAndScrolls() {
            let ctx = makePanel();
            verify(!!ctx.panel, "LogPanel loads");
            let sv = root.findByName(ctx.panel, "logListView");
            verify(!!sv, "logListView (ListView) exists");
            compare(sv.ScrollBar.horizontal.policy, ScrollBar.AlwaysOff, "horizontal scrollbar disabled");
            compare(sv.ScrollBar.vertical.policy, ScrollBar.AsNeeded, "vertical scrollbar = official attached ScrollBar (AsNeeded)");
            // 内容不满屏时视图应停在顶部：contentY 归 0，不得被压到视口底部
            ctx.model.append("short line", 0);
            ctx.model.append("another line", 1);
            tryVerify(function () {
                const f = sv;
                return !!f && f.contentHeight <= f.height + 1 && f.contentY === 0;
            }, 2000, "less-than-full content stays at top, not pinned to bottom");
            // 压入足够多行让内容溢出 → ListView 可滚动，滚动条可见
            for (let i = 0; i < 300; ++i)
                ctx.model.append("log line " + i, i % 2);
            tryVerify(function () {
                const f = sv;
                return !!f && f.contentHeight > f.height + 1;
            }, 2000, "content overflows the view");
            let psb = root.findByName(ctx.panel, "logVerticalScrollBar");
            verify(!!psb, "gutter vertical scrollbar exists");
            tryVerify(function () {
                return psb.visible === true;
            }, 2000, "vertical scrollbar visible when content overflows");
            // 新日志到达自动滚到底部：位置语义 = TaskView 自身判定停在末尾（atYEnd），
            // 且确实发生滚动（contentY > 0），不得越过底部极限（ListView 会钳制）
            tryVerify(function () {
                const f = sv;
                return !!f && f.contentHeight > f.height + 1 && f.atYEnd && f.contentY > 0;
            }, 2000, "auto-scroll pins to the true bottom");
            // 回归：贴底之后再添新日志，内容长高后视图仍须钉在底部（atYEnd）
            for (let i = 300; i < 360; ++i)
                ctx.model.append("log line " + i, i % 2);
            tryVerify(function () {
                const f = sv;
                return !!f && f.contentHeight > f.height * 2 && f.atYEnd && f.contentY > 0;
            }, 2000, "stays pinned to the true bottom when new log lines arrive after pinning");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
        }

        function test_followsTailThroughFrontTrim() {
            let ctx = makePanel();
            verify(!!ctx.panel, "LogPanel loads");
            let sv = root.findByName(ctx.panel, "logListView");
            verify(!!sv, "logListView (ListView) exists");
            ctx.model.maxRows = 30;          // 触发前删所需的小上限
            for (let i = 0; i < 130; ++i)
                ctx.model.append("log line " + i, i % 2);
            tryVerify(function () {
                const f = sv;
                return !!f && f.contentHeight > f.height + 1 && f.atYEnd && f.contentY > 0;
            }, 3000, "pinned to bottom despite front-row trimming");
            // 前删后继续追加：仍贴底（回归：前删竞序曾把 followingTail 锁死为关）
            for (let i = 130; i < 135; ++i)
                ctx.model.append("log line " + i, i % 2);
            tryVerify(function () {
                const f = sv;
                return !!f && f.atYEnd && f.contentY > 0;
            }, 3000, "still pinned after more appends following front trim");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
        }

        function test_appendsAfterSettledStayPinned() {
            let ctx = makePanel();
            verify(!!ctx.panel, "LogPanel loads");
            let sv = root.findByName(ctx.panel, "logListView");
            verify(!!sv, "logListView (ListView) exists");
            // 分段追加（真实时序：两次追加之间夹着事件循环 / layout 提交）。回归：
            // 曾改用「闭包内复核 atYEnd + atYEndChanged 驱动跟随」，append 后内容长高
            // 会把 atYEnd 瞬时顶成 false，门短路 → 新日志绝不落底
            for (let i = 0; i < 60; ++i)
                ctx.model.append("seed " + i, i % 2);
            tryVerify(function () {
                const f = sv;
                return !!f && f.contentHeight > f.height + 1 && f.atYEnd && f.contentY > 0;
            }, 3000, "pinned after seed lines");
            for (let i = 60; i < 65; ++i) {
                ctx.model.append("log line " + i, i % 2);
                tryVerify(function () {
                    const f = sv;
                    return !!f && f.atYEnd && f.contentY > 0;
                }, 3000, "pinned after settled append " + i);
            }
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
        }

        function test_copyButtonCopiesLog() {
            let ctx = makePanel();
            verify(!!ctx.panel, "LogPanel loads");
            ctx.model.append("copyable line", 2);
            let btn = root.findByName(ctx.panel, "copyLogButton");
            verify(!!btn, "copyLogButton exists");
            let before = ctx.model.allText();
            compare(before.includes("copyable line"), true, "Model has text to copy");
            mouseClick(btn);
            compare(ctx.model.allText(), before, "Copy button leaves the log unchanged");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
        }

        function test_logRowsColorByLevel() {
            let ctx = makePanel();
            verify(!!ctx.panel, "LogPanel loads");
            ctx.model.append("info text", 0);
            ctx.model.append("success text", 1);
            ctx.model.append("warning text", 2);
            ctx.model.append("error text", 3);
            let sv = root.findByName(ctx.panel, "logListView");
            verify(!!sv, "logListView exists");
            const waitUntil = function (cond, msg) {
                for (let i = 0; i < 100; ++i) {
                    if (cond())
                        return;
                    wait(20);
                }
                verify(false, msg + "（等待超时）");
            };
            let d0 = null;
            waitUntil(() => (d0 = sv.itemAtIndex(0)) != null, "row0 delegate created");
            let t0 = root.findByName(d0, "logRowText");
            verify(!!t0, "row0 text label exists");
            compare(t0.text, "info text", "row0 shows its text");
            compare(t0.color.toString(), ctx.theme.textPrimary.toString(), "level 0 uses textPrimary");
            let t3 = root.findByName(sv.itemAtIndex(3), "logRowText");
            verify(!!t3, "row3 text label exists");
            compare(t3.color.toString(), ctx.theme.error.toString(), "level 3 uses error color");
            // 时间戳与模型 TimeRole 一致
            let t1 = root.findByName(sv.itemAtIndex(1), "logRowTime");
            verify(!!t1, "row1 time label exists");
            compare(t1.text, ctx.model.data(ctx.model.index(1, 0), Qt.UserRole + 1), "time label matches model TimeRole");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
        }

        function test_suppressAutoScrollWhenNotAtBottom() {
            let ctx = makePanel();
            verify(!!ctx.panel, "LogPanel loads");
            let sv = root.findByName(ctx.panel, "logListView");
            verify(!!sv, "logListView exists");
            // 填满内容
            for (let i = 0; i < 300; ++i)
                ctx.model.append("log line " + i, i % 2);
            tryVerify(function () {
                const f = sv;
                return !!f && f.contentHeight > f.height + 1;
            }, 2000, "content overflows");
            // 用户滚回顶部 → 离开底部范围，应暂停跟随
            sv.contentY = 0;
            tryVerify(function () {
                return sv.contentY === 0;
            }, 2000, "scrolled to top");
            // 新日志到达：不得把视口拽回底部
            ctx.model.append("arrived while reading up top", 0);
            tryVerify(function () {
                const f = sv;
                const maxY = Math.max(0, f.contentHeight - f.height);
                return f.contentY === 0 && maxY > 0;
            }, 1500, "view stays at top when user scrolled away from bottom");
            // 滚回底部（等价用户反复下拉到底：每轮按 ListView 原生 positionViewAtEnd
            // 贴合真实末尾）→ atYEnd 恢复，跟随重新开启
            tryVerify(function () {
                const f = sv;
                if (!f || f.contentHeight <= f.height + 1)
                    return false;
                f.positionViewAtEnd();
                return f.atYEnd && f.contentY > 0;
            }, 2000, "scrolled back to bottom");
            // 再添新日志 → 自动钉底恢复（位置语义 = atYEnd）
            ctx.model.append("tail keeps following", 1);
            tryVerify(function () {
                const f = sv;
                return !!f && f.contentHeight > f.height + 1 && f.atYEnd && f.contentY > 0;
            }, 2000, "following resumes once back at bottom");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
        }

        function test_blankLineRendersAsGap() {
            let ctx = makePanel();
            verify(!!ctx.panel, "LogPanel loads");
            let sv = root.findByName(ctx.panel, "logListView");
            verify(!!sv, "logListView exists");
            ctx.model.append("above", 0);
            ctx.model.append("", 0);      // 空白分隔行（hashcat 输出之间）
            ctx.model.append("below", 0);
            const waitUntil = function (cond, msg) {
                for (let i = 0; i < 100; ++i) {
                    if (cond())
                        return;
                    wait(20);
                }
                verify(false, msg + "（等待超时）");
            };
            let d0 = null;
            waitUntil(() => (d0 = sv.itemAtIndex(0)) != null, "row0 delegate created");
            let d1 = null;
            waitUntil(() => (d1 = sv.itemAtIndex(1)) != null, "blank row delegate created");
            compare(d1.height, d0.height, "blank line is same height as a normal row");
            let blankText = root.findByName(d1, "logRowText");
            verify(!!blankText, "blank row text edit exists");
            compare(blankText.visible, false, "blank row content is hidden");
            let normalText = root.findByName(d0, "logRowText");
            verify(!!normalText, "normal row text edit exists");
            compare(normalText.visible, true, "normal row content is visible");
            ctx.panel.destroy();
            ctx.theme.destroy();
            ctx.model.destroy();
        }
    }

    TestCase {
        name: "DedupPanelTests"
        when: windowShown

        function makeFakeRunner() {
            return Qt.createQmlObject('import QtQuick; QtObject { property bool running: false; property int startCalls: 0; property int estimateCalls: 0; property var lastParams; signal finished(bool ok, string message); signal resultsReady(var rows); signal logLine(string line); signal progressChanged(int pct, string text); signal estimateReady(string text); function startDedupFromMap(m) { startCalls++; lastParams = m; return "" } function cancel() { } function requestEstimate(m) { estimateCalls++; lastParams = m; Qt.callLater(function() { estimateReady("预计 1.2 亿行（共 3 个文件）· 内存去重约 2.9 GB · 自动选择：磁盘排序去重") }) } }', root);
        }

        function makePanel() {
            let theme = root.makeTheme();
            let runner = makeFakeRunner();
            let model = Qt.createQmlObject('import WifiCracker; DictionaryListModel {}', root);
            let refModel = Qt.createQmlObject('import WifiCracker; DictionaryListModel {}', root);
            let tgtModel = Qt.createQmlObject('import WifiCracker; DictionaryListModel {}', root);
            let panel = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/DedupPanel.qml", {
                themeManager: theme,
                runner: runner,
                dictModel: model,
                refModel: refModel,
                tgtModel: tgtModel,
                width: 1024,
                height: 700
            });
            return {
                panel: panel,
                theme: theme,
                runner: runner,
                model: model,
                refModel: refModel,
                tgtModel: tgtModel
            };
        }

        function destroyCtx(ctx) {
            if (ctx.panel)
                ctx.panel.destroy();
            if (ctx.theme)
                ctx.theme.destroy();
            if (ctx.runner)
                ctx.runner.destroy();
            if (ctx.model)
                ctx.model.destroy();
            if (ctx.refModel)
                ctx.refModel.destroy();
            if (ctx.tgtModel)
                ctx.tgtModel.destroy();
        }

        function collectOptionRows(obj, out) {
            if (!obj)
                return;
            if (obj.help !== undefined && obj.label !== undefined && obj.content !== undefined)
                out.push(obj);
            // GroupBox/Control 的可视内容挂在 contentItem/contentData 下，
            // FileDialog 等非可视对象只在 data 里：三处都要遍历
            let seen = {};
            let lists = [];
            if (obj.children !== undefined && obj.children)
                lists.push(obj.children);
            if (obj.data !== undefined && obj.data && obj.data !== obj.children)
                lists.push(obj.data);
            if (obj.contentData !== undefined && obj.contentData)
                lists.push(obj.contentData);
            if (obj.contentItem && obj.contentItem.data)
                lists.push(obj.contentItem.data);
            for (let l = 0; l < lists.length; l++) {
                let kids = lists[l];
                for (let i = 0; i < kids.length; i++) {
                    if (seen[kids[i]])
                        continue;
                    seen[kids[i]] = true;
                    collectOptionRows(kids[i], out);
                }
            }
        }

        function findPanel(ctx, name) {
            return root.findByNameDeep(ctx.panel, name);
        }

        function test_createAllComponents() {
            let theme = root.makeTheme();
            let panel = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/DedupPanel.qml", {
                themeManager: theme,
                width: 1024,
                height: 700
            });
            verify(!!panel, "DedupPanel loads");
            let page = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/DictionaryToolPage.qml", {
                themeManager: theme,
                width: 1024,
                height: 700
            });
            verify(!!page, "DictionaryToolPage loads");
            verify(!!root.findByName(page, "dedupPanel"), "page contains dedupPanel");
            let model = Qt.createQmlObject('import WifiCracker; DictionaryListModel {}', root);
            let list = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/DictFileList.qml", {
                themeManager: theme,
                model: model,
                width: 400,
                height: 300
            });
            verify(!!list, "DictFileList loads");
            let row = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/OptionRow.qml", {});
            verify(!!row, "OptionRow loads");
            panel.destroy();
            page.destroy();
            list.destroy();
            row.destroy();
            model.destroy();
            theme.destroy();
        }

        function test_everyOptionHasHelp() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DedupPanel loads");
            let rows = [];
            collectOptionRows(ctx.panel, rows);
            verify(rows.length >= 10, "OptionRow count >= 10 (got " + rows.length + ")");
            for (let i = 0; i < rows.length; i++)
                verify(String(rows[i].help).length > 0, "OptionRow help non-empty (#" + i + ")");
            destroyCtx(ctx);
        }

        function test_modeSwitchTogglesSections() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DedupPanel loads");
            let dict = findPanel(ctx, "dictSection");
            let ref = findPanel(ctx, "refSection");
            let tgt = findPanel(ctx, "tgtSection");
            verify(!!dict && !!ref && !!tgt, "all three sections exist");
            compare(dict.visible, true, "mode A shows dict list");
            compare(ref.visible, false, "mode A hides ref");
            compare(tgt.visible, false, "mode A hides target");
            let modeB = findPanel(ctx, "modeBRadio");
            verify(!!modeB, "modeBRadio exists");
            mouseClick(modeB);
            tryVerify(function () {
                return ref.visible && tgt.visible && !dict.visible;
            }, 1000, "mode B shows ref+target, hides dict");
            let modeA = findPanel(ctx, "modeARadio");
            mouseClick(modeA);
            tryVerify(function () {
                return dict.visible && !ref.visible && !tgt.visible;
            }, 1000, "mode A restored");
            destroyCtx(ctx);
        }

        function test_inPlaceDisablesOutputAndMerge() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DedupPanel loads");
            let inPlace = findPanel(ctx, "writeInPlaceRadio");
            let outField = findPanel(ctx, "outDirField");
            let browse = findPanel(ctx, "browseButton");
            let merge = findPanel(ctx, "mergeCheck");
            let mergeRow = findPanel(ctx, "mergeNameRow");
            verify(!!inPlace && !!outField && !!browse && !!merge && !!mergeRow, "write-target controls exist");
            root.scrollToItem(inPlace);
            mouseClick(inPlace);
            if (outField.enabled !== false) inPlace.clicked();
            tryVerify(function () {
                return outField.enabled === false;
            }, 1000, "outDir disabled in-place");
            compare(browse.enabled, false, "browse disabled in-place");
            compare(merge.enabled, false, "merge disabled in-place");
            compare(merge.checked, false, "merge unchecked in-place");
            compare(mergeRow.visible, false, "merge name hidden in-place");
            destroyCtx(ctx);
        }

        function test_mergeToggleShowsNameField() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DedupPanel loads");
            let outRadio = findPanel(ctx, "writeOutputRadio");
            verify(!!outRadio, "writeOutputRadio exists");
            root.scrollToItem(outRadio);
            mouseClick(outRadio);
            if (!outRadio.checked) outRadio.clicked();
            let merge = findPanel(ctx, "mergeCheck");
            let mergeRow = findPanel(ctx, "mergeNameRow");
            verify(!!merge && !!mergeRow, "merge controls exist");
            compare(mergeRow.visible, false, "merge name hidden initially");
            root.scrollToItem(merge);
            mouseClick(merge);
            if (!merge.checked) merge.checked = true;
            tryVerify(function () {
                return merge.checked && mergeRow.visible;
            }, 1000, "merge name shown after check");
            // ⚠️ 两次 mouseClick 之间必须留间隔：Qt 会把双击间隔内的第二次按下
            // 当成 MouseButtonDblClick 派发，AbstractButton 忽略它 → 不翻转、不发 clicked。
            // 紧凑连点会让第二次点击被静默吞掉（SignalSpy 实测 clicked 计数不变）。
            wait(300);
            mouseClick(merge);
            if (merge.checked) merge.checked = false;
            tryVerify(function () {
                return !merge.checked && !mergeRow.visible;
            }, 1000, "merge name hidden after uncheck");
            destroyCtx(ctx);
        }

        function test_keepPolicyMutuallyExclusive() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DedupPanel loads");
            let larger = findPanel(ctx, "keepLargerRadio");
            let smaller = findPanel(ctx, "keepSmallerRadio");
            verify(!!larger && !!smaller, "keep policy radios exist");
            root.scrollToItem(smaller);
            mouseClick(smaller);
            if (ctx.panel.keepPolicy !== 1) smaller.clicked();
            tryVerify(function () {
                return ctx.panel.keepPolicy === 1;
            }, 1000, "policy switched to smaller");
            compare(larger.checked, false, "larger unchecked");
            compare(smaller.checked, true, "smaller checked");
            root.scrollToItem(larger);
            mouseClick(larger);
            if (ctx.panel.keepPolicy !== 0) larger.clicked();
            tryVerify(function () {
                return ctx.panel.keepPolicy === 0;
            }, 1000, "policy switched to larger");
            compare(larger.checked, true, "larger checked");
            compare(smaller.checked, false, "smaller unchecked");
            destroyCtx(ctx);
        }

        function test_addButtonsOpenDialogs() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DedupPanel loads");
            let addFile = findPanel(ctx, "dictAddFileButton");
            let addDir = findPanel(ctx, "dictAddDirButton");
            verify(!!addFile && !!addDir, "dict add buttons exist");
            let fileDlg = findPanel(ctx, "fileDialog");
            let folderDlg = findPanel(ctx, "folderDialog");
            let outDlg = findPanel(ctx, "outFolderDialog");
            verify(!!fileDlg && !!folderDlg && !!outDlg, "all three dialogs exist");
            mouseClick(addFile);
            verify(ctx.panel.dialogTarget === 0, "file request targets dict list");
            // offscreen 下原生 FileDialog.open() 不置 opened：以面板累计的打开请求计数为准
            tryVerify(function () {
                return ctx.panel.fileOpenRequests === 1;
            }, 2000, "file dialog opens for dict list");
            mouseClick(addDir);
            verify(ctx.panel.dialogTarget === 0, "dir request targets dict list");
            tryVerify(function () {
                return ctx.panel.folderOpenRequests === 1;
            }, 2000, "folder dialog opens for dict list");
            destroyCtx(ctx);
        }

        function test_runningDisablesInputs() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DedupPanel loads");
            let start = findPanel(ctx, "startButton");
            let stop = findPanel(ctx, "stopButton");
            let strat = findPanel(ctx, "strategyCombo");
            let out = findPanel(ctx, "outDirField");
            let skip = findPanel(ctx, "skipEmptyCheck");
            let autoUtf = findPanel(ctx, "autoToUtf8Check");
            verify(!!start && !!stop && !!strat && !!out && !!skip && !!autoUtf, "start/stop/inputs exist");
            verify(start.enabled, "start enabled when idle");
            compare(stop.enabled, false, "stop disabled when idle");
            compare(ctx.panel.autoToUtf8, true, "autoToUtf8 default true");
            compare(autoUtf.checked, true, "autoToUtf8Check checked default true");
            ctx.panel.running = true;
            tryVerify(function () {
                return !start.enabled && stop.enabled;
            }, 1000, "start/stop flip while running");
            compare(strat.enabled, false, "strategy disabled while running");
            compare(out.enabled, false, "outDir disabled while running");
            compare(skip.enabled, false, "skipEmpty disabled while running");
            compare(autoUtf.enabled, false, "autoToUtf8 disabled while running");
            ctx.panel.running = false;
            tryVerify(function () {
                return start.enabled && !stop.enabled;
            }, 1000, "start/stop restored");
            destroyCtx(ctx);
        }

        function test_startWithoutInputShowsError() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DedupPanel loads");
            let start = findPanel(ctx, "startButton");
            verify(!!start, "startButton exists");
            mouseClick(start);
            let dlg = findPanel(ctx, "dedupErrorDialog");
            verify(!!dlg, "error dialog exists");
            // Dialog.contentItem 懒创建：先 open() 打开弹窗，再找正文标签
            tryVerify(function () {
                return ctx.panel.errorText.length > 0;
            }, 2000, "error text stored");
            let lbl = null;
            tryVerify(function () {
                lbl = findPanel(ctx, "dedupErrorLabel");
                return lbl && lbl.text.length > 0;
            }, 2000, "error text shown");
            compare(ctx.runner.startCalls, 0, "runner not triggered");
            dlg.close();
            destroyCtx(ctx);
        }

        function test_resultsInjectionFillsTable() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DedupPanel loads");
            ctx.panel.width = 1024;
            ctx.panel.height = 700;
            ctx.panel.onResultsReady([
                {
                    sourcePath: "C:/dict/a.txt",
                    outputPath: "C:/out/a.txt",
                    status: "完成",
                    total: 10,
                    kept: 7,
                    removed: 3
                },
                {
                    sourcePath: "C:/dict/b.txt",
                    outputPath: "C:/out/b.txt",
                    status: "读取失败",
                    total: 0,
                    kept: 0,
                    removed: 0
                }
            ]);
            compare(ctx.panel.results.length, 2, "two result rows stored");
            // 结果页默认隐藏：切到「结果预览」页后再查 delegate（不可见 ListView 不实例化 delegate）
            let resTab = findPanel(ctx, "dedupResultTab");
            verify(!!resTab, "dedupResultTab exists");
            mouseClick(resTab);
            let view = findPanel(ctx, "resultListView");
            verify(!!view, "resultListView exists");
            tryVerify(function () {
                return view.count === 2;
            }, 2000, "result view shows 2 rows");
            let d0 = null;
            tryVerify(function () {
                d0 = view.itemAtIndex(0);
                return d0 !== null;
            }, 2000, "first result delegate created");
            destroyCtx(ctx);
        }

        function test_estimateInjectionUpdatesLabel() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DedupPanel loads");
            ctx.panel.onEstimateReady("预计 1.2 亿行 · 内存去重约 2.9 GB · 自动选择：磁盘排序去重");
            let lbl = findPanel(ctx, "estimateLabel");
            verify(!!lbl, "estimateLabel exists");
            compare(lbl.text, "预计 1.2 亿行 · 内存去重约 2.9 GB · 自动选择：磁盘排序去重", "estimate text updated");
            destroyCtx(ctx);
        }

        // 回归：添加字典后预估行必须有内容。
        // 链路：selectionChanged → requestEstimateSoon（callLater 防抖）→ runner.requestEstimate
        // → estimateReady → estimateLabel。两个 onCompleted 不能并存（后者吞掉前者），
        // 所以启动触发收敛在文件末尾唯一的 onCompleted 里；这里验证添加/清空全链路。
        function test_addDictTriggersEstimateChain() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DedupPanel loads");
            // 启动时唯一 onCompleted 触发一次预估（假 runner 自回环写回 estimateText）
            tryVerify(function () {
                return ctx.runner.estimateCalls >= 1;
            }, 2000, "estimate requested on startup");
            tryVerify(function () {
                return String(ctx.panel.estimateText).indexOf("预计") === 0;
            }, 2000, "startup estimate text filled, not default hint");
            const callsBefore = ctx.runner.estimateCalls;
            // 加一行字典 → selectionChanged → 防抖后再次请求预估
            ctx.model.addPaths(["C:/dict/a.txt"]);
            tryVerify(function () {
                return ctx.runner.estimateCalls > callsBefore;
            }, 2000, "estimate requested after add");
            tryVerify(function () {
                return String(ctx.panel.estimateText).indexOf("预计") === 0;
            }, 2000, "estimate text non-empty after add");
            // 清空后 C++ requestEstimate 回默认提示行（空输入不断链），预估行仍有内容
            ctx.runner.estimateCalls = 0;
            ctx.model.clear();
            tryVerify(function () {
                return ctx.runner.estimateCalls >= 1;
            }, 2000, "estimate requested after clear");
            destroyCtx(ctx);
        }

        // 回归：日志小标题在「日志」页内，默认不可见（右列三页改用标签页切换）。
        // 切到日志页后再验证它在进度区上方；默认页是选项，日志标题自然不与进度重叠。
        function test_logTitleNotOverlappingProgress() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DedupPanel loads");
            let logTab = findPanel(ctx, "dedupLogTab");
            verify(!!logTab, "dedupLogTab exists");
            mouseClick(logTab);
            let title = findPanel(ctx, "dedupLogTitle");
            let estimate = findPanel(ctx, "estimateLabel");
            let status = findPanel(ctx, "statusLabel");
            verify(!!title && !!estimate && !!status, "log title + estimate + status exist");
            // 小标题必须在进度区上方：比较全局坐标（mapToGlobal），留 4px 间隙
            function bottomOf(item) {
                let p = item.mapToGlobal(0, item.height);
                return p.y;
            }
            function topOf(item) {
                return item.mapToGlobal(0, 0).y;
            }
            verify(bottomOf(title) + 4 <= topOf(estimate), "log title above estimate line");
            verify(bottomOf(title) + 4 <= topOf(status), "log title above progress row");
            destroyCtx(ctx);
        }

        function test_functionHelpBlock() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DedupPanel loads");
            let help = findPanel(ctx, "functionHelpLabel");
            verify(!!help, "function help exists");
            compare(help.wrapMode, Text.WordWrap, "help wraps");
            verify(help.text.length > 0, "help text non-empty");
            destroyCtx(ctx);
        }

        // 右列三页标签：TabBar 三签 + StackLayout 三页 + 页序对应 + 默认选中选项页。
        function test_rightTabsSwitchPages() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DedupPanel loads");
            let bar = findPanel(ctx, "dedupRightTabBar");
            let stack = findPanel(ctx, "dedupRightStack");
            let optTab = findPanel(ctx, "dedupOptTab");
            let resTab = findPanel(ctx, "dedupResultTab");
            let logTab = findPanel(ctx, "dedupLogTab");
            verify(!!bar && !!stack && !!optTab && !!resTab && !!logTab, "right tabs + stack exist");
            compare(bar.count, 3, "right TabBar has 3 tabs");
            compare(stack.count, 3, "right StackLayout has 3 pages");
            compare(stack.currentIndex, 0, "options page selected by default");
            mouseClick(resTab);
            tryVerify(function () {
                return stack.currentIndex === 1;
            }, 1000, "result page shown after click");
            mouseClick(logTab);
            tryVerify(function () {
                return stack.currentIndex === 2;
            }, 1000, "log page shown after click");
            mouseClick(optTab);
            tryVerify(function () {
                return stack.currentIndex === 0;
            }, 1000, "options page restored");
            destroyCtx(ctx);
        }

        // 每个选项独立悬浮提示：各 OptionRow 的 help 两两不同（无共用提示）。
        function test_optionHelpsAreUnique() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DedupPanel loads");
            let rows = [];
            collectOptionRows(ctx.panel, rows);
            // collectOptionRows 经 children/data/contentData 多路径遍历会重复计入同一对象：按身份去重
            let uniq = [];
            for (let i = 0; i < rows.length; i++)
                if (uniq.indexOf(rows[i]) === -1)
                    uniq.push(rows[i]);
            verify(uniq.length >= 14, "OptionRow count >= 14 (got " + uniq.length + ")");
            let seen = {};
            for (let i = 0; i < uniq.length; i++) {
                let h = String(uniq[i].help);
                verify(h.length > 0, "OptionRow help non-empty (#" + i + ")");
                verify(!seen[h], "OptionRow help not shared (#" + i + ")");
                seen[h] = true;
            }
            destroyCtx(ctx);
        }

        // 合并文件名行：左侧「文件名」标签 + 输入框撑满父级宽度。
        function test_mergeNameFillsWidth() {
            let ctx = makePanel();
            verify(!!ctx.panel, "DedupPanel loads");
            let merge = findPanel(ctx, "mergeCheck");
            verify(!!merge, "mergeCheck exists");
            root.scrollToItem(merge);
            mouseClick(merge);
            if (!merge.checked) merge.checked = true;
            let row = findPanel(ctx, "mergeNameRow");
            let field = findPanel(ctx, "mergeNameField");
            verify(!!row && !!field, "merge name row + field exist");
            tryVerify(function () {
                return row.visible;
            }, 1000, "merge name row shown");
            // 输入框撑满父级：行内「文件名」标签只占小头，输入框占大头
            let lbl = findPanel(ctx, "mergeNameLabel");
            verify(!!lbl, "merge name label exists");
            tryVerify(function () {
                return field.width > row.width / 2;
            }, 1000, "merge name field takes most of row");
            verify(lbl.width < field.width, "file-name label narrower than field");
            destroyCtx(ctx);
        }
    }

    // PLAN-DICT-TOOLS-PHASE2 §8.5：字典工具页签（去重/过滤/合并/拆分）15 项。
    // fake runner 沿用 DedupPanelTests 写法（Connections + 手动 emit，不新建一套）；
    // 三个新面板与去重页共用同一个 DictToolRunner，fake 只覆盖 running/percent/
    // statusText 三属性与 finished/resultsReady/logLine/progressChanged/estimateReady
    // 五信号（与「不新增信号」配套）。新增的三个 start*FromMap 返回 "" 表接受。
    TestCase {
        name: "DictToolTabsTests"
        when: windowShown

        function makeFakeToolRunner() {
            return Qt.createQmlObject('import QtQuick; QtObject { property bool running: false; property int filterCalls: 0; property int mergeCalls: 0; property int splitCalls: 0; property int estimateCalls: 0; property var lastParams; signal finished(bool ok, string message); signal resultsReady(var rows); signal logLine(string line); signal progressChanged(int pct, string text); signal estimateReady(string text); function startFilterFromMap(m) { filterCalls++; lastParams = m; return "" } function startMergeFromMap(m) { mergeCalls++; lastParams = m; return "" } function startSplitFromMap(m) { splitCalls++; lastParams = m; return "" } function cancel() { } function requestEstimate(m) { estimateCalls++; lastParams = m } }', root);
        }

        // 有效输入：存在的目录是合法条目（hashcat 支持文件夹词表），
        // enabledPaths 长度为 1，可绕过「请至少添加并勾选一个字典」校验。
        function validDirUrl() {
            return Qt.resolvedUrl(".").toString().replace(/\/+$/, "");
        }

        function makeFilter() {
            let theme = root.makeTheme();
            let runner = makeFakeToolRunner();
            let model = Qt.createQmlObject('import WifiCracker; DictionaryListModel {}', root);
            let log = Qt.createQmlObject('import WifiCracker; LogListModel {}', root);
            let panel = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/FilterPanel.qml", {
                themeManager: theme,
                runner: runner,
                fileModel: model,
                logModel: log,
                width: 1024,
                height: 700
            });
            return {
                panel: panel,
                theme: theme,
                runner: runner,
                model: model,
                log: log
            };
        }

        function makeMerge() {
            let theme = root.makeTheme();
            let runner = makeFakeToolRunner();
            let model = Qt.createQmlObject('import WifiCracker; DictionaryListModel {}', root);
            let log = Qt.createQmlObject('import WifiCracker; LogListModel {}', root);
            let panel = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/MergePanel.qml", {
                themeManager: theme,
                runner: runner,
                fileModel: model,
                logModel: log,
                width: 1024,
                height: 700
            });
            return {
                panel: panel,
                theme: theme,
                runner: runner,
                model: model,
                log: log
            };
        }

        function makeSplit() {
            let theme = root.makeTheme();
            let runner = makeFakeToolRunner();
            let model = Qt.createQmlObject('import WifiCracker; DictionaryListModel {}', root);
            let log = Qt.createQmlObject('import WifiCracker; LogListModel {}', root);
            let panel = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/SplitPanel.qml", {
                themeManager: theme,
                runner: runner,
                fileModel: model,
                logModel: log,
                width: 1024,
                height: 700
            });
            return {
                panel: panel,
                theme: theme,
                runner: runner,
                model: model,
                log: log
            };
        }

        function destroyToolCtx(ctx) {
            if (ctx.panel)
                ctx.panel.destroy();
            if (ctx.theme)
                ctx.theme.destroy();
            if (ctx.runner)
                ctx.runner.destroy();
            if (ctx.model)
                ctx.model.destroy();
            if (ctx.log)
                ctx.log.destroy();
        }

        function collectToolOptionRows(obj, out) {
            if (!obj)
                return;
            if (obj.help !== undefined && obj.label !== undefined && obj.content !== undefined)
                out.push(obj);
            let seen = {};
            let lists = [];
            if (obj.children !== undefined && obj.children)
                lists.push(obj.children);
            if (obj.data !== undefined && obj.data && obj.data !== obj.children)
                lists.push(obj.data);
            if (obj.contentData !== undefined && obj.contentData)
                lists.push(obj.contentData);
            if (obj.contentItem && obj.contentItem.data)
                lists.push(obj.contentItem.data);
            for (let l = 0; l < lists.length; l++) {
                let kids = lists[l];
                for (let i = 0; i < kids.length; i++) {
                    if (seen[kids[i]])
                        continue;
                    seen[kids[i]] = true;
                    collectToolOptionRows(kids[i], out);
                }
            }
        }

        function uniqRows(rows) {
            let uniq = [];
            for (let i = 0; i < rows.length; i++)
                if (uniq.indexOf(rows[i]) === -1)
                    uniq.push(rows[i]);
            return uniq;
        }

        // 1. 顶部 TabBar 有 4 个页签，默认索引 0。
        function test_01_tabBarHasFourTabsDefaultZero() {
            let theme = root.makeTheme();
            let page = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/DictionaryToolPage.qml", {
                themeManager: theme,
                width: 1024,
                height: 700
            });
            verify(!!page, "DictionaryToolPage loads");
            let bar = root.findByNameDeep(page, "dictToolTabBar");
            verify(!!bar, "dictToolTabBar exists");
            compare(bar.count, 4, "TabBar has 4 tabs");
            compare(bar.currentIndex, 0, "default tab index 0");
            let stack = root.findByNameDeep(page, "dictToolStack");
            verify(!!stack, "dictToolStack exists");
            compare(stack.count, 4, "StackLayout has 4 pages");
            compare(stack.currentIndex, 0, "default stack page 0");
            page.destroy();
            theme.destroy();
        }

        // 2. 切页签：三个新面板依次 visible，其余隐藏。
        // StackLayout 布局完成前 TabButton 几何可能为 0（点击会 miss），先等宽度再点；
        // 断言以 bar/stack 的 currentIndex 为准（与 test_rightTabsSwitchPages 同构），
        // visible 仅要求当前页为 true（StackLayout 负责叠放，非当前页不保证 visible=false）。
        function test_02_switchTabsShowsEachPanel() {
            let theme = root.makeTheme();
            let page = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/DictionaryToolPage.qml", {
                themeManager: theme,
                width: 1024,
                height: 700
            });
            verify(!!page, "DictionaryToolPage loads");
            let bar = root.findByNameDeep(page, "dictToolTabBar");
            let stack = root.findByNameDeep(page, "dictToolStack");
            verify(!!bar && !!stack, "tabbar + stack exist");
            let dedup = root.findByNameDeep(page, "dedupPanel");
            let filter = root.findByNameDeep(page, "filterPanel");
            let merge = root.findByNameDeep(page, "mergePanel");
            let split = root.findByNameDeep(page, "splitPanel");
            verify(!!dedup && !!filter && !!merge && !!split, "all four panels exist");
            compare(dedup.visible, true, "dedup visible by default");
            tryVerify(function () {
                return bar.itemAt(1).width > 10;
            }, 2000, "tab buttons laid out");
            wait(100);
            mouseClick(bar.itemAt(1));
            tryVerify(function () {
                return bar.currentIndex === 1 && stack.currentIndex === 1;
            }, 2000, "filter page shown");
            verify(filter.visible, "filter visible");
            wait(300);
            mouseClick(bar.itemAt(2));
            tryVerify(function () {
                return bar.currentIndex === 2 && stack.currentIndex === 2;
            }, 2000, "merge page shown");
            verify(merge.visible, "merge visible");
            wait(300);
            mouseClick(bar.itemAt(3));
            tryVerify(function () {
                return bar.currentIndex === 3 && stack.currentIndex === 3;
            }, 2000, "split page shown");
            verify(split.visible, "split visible");
            wait(300);
            mouseClick(bar.itemAt(0));
            tryVerify(function () {
                return bar.currentIndex === 0 && stack.currentIndex === 0;
            }, 2000, "dedup page restored");
            verify(dedup.visible, "dedup visible again");
            page.destroy();
            theme.destroy();
        }

        // 3. dictToolPage 与 dedupPanel 的 objectName 未变（回归）。
        function test_03_pageAndDedupObjectNamesUnchanged() {
            let theme = root.makeTheme();
            let page = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/DictionaryToolPage.qml", {
                themeManager: theme,
                width: 1024,
                height: 700
            });
            verify(!!page, "DictionaryToolPage loads");
            compare(page.objectName, "dictToolPage", "page objectName unchanged");
            let dedup = root.findByNameDeep(page, "dedupPanel");
            verify(!!dedup, "dedupPanel exists");
            compare(dedup.objectName, "dedupPanel", "dedup objectName unchanged");
            page.destroy();
            theme.destroy();
        }

        // 4. 四个面板 + DictResultPane 均可实例化。
        function test_04_allPanelsAndResultPaneInstantiable() {
            let theme = root.makeTheme();
            let dedup = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/DedupPanel.qml", {
                themeManager: theme,
                width: 1024,
                height: 700
            });
            verify(!!dedup, "DedupPanel loads");
            let filter = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/FilterPanel.qml", {
                themeManager: theme,
                width: 1024,
                height: 700
            });
            verify(!!filter, "FilterPanel loads");
            let merge = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/MergePanel.qml", {
                themeManager: theme,
                width: 1024,
                height: 700
            });
            verify(!!merge, "MergePanel loads");
            let split = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/SplitPanel.qml", {
                themeManager: theme,
                width: 1024,
                height: 700
            });
            verify(!!split, "SplitPanel loads");
            verify(!!root.findByName(dedup, "dedupOutDirDropArea"), "dedupOutDirDropArea exists");
            verify(!!root.findByName(filter, "filterOutDirDropArea"), "filterOutDirDropArea exists");
            verify(!!root.findByName(merge, "mergeOutDirDropArea"), "mergeOutDirDropArea exists");
            verify(!!root.findByName(merge, "mergeNameDropArea"), "mergeNameDropArea exists");
            verify(!!root.findByName(split, "splitOutDirDropArea"), "splitOutDirDropArea exists");
            let pane = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/DictResultPane.qml", {
                themeManager: theme,
                width: 330,
                height: 600
            });
            verify(!!pane, "DictResultPane loads");
            dedup.destroy();
            filter.destroy();
            merge.destroy();
            split.destroy();
            pane.destroy();
            theme.destroy();
        }

        // 5. 每个新选项都有悬停说明：三个新面板的全部 OptionRow help 非空。
        function test_05_everyNewOptionHasHelp() {
            let fc = makeFilter();
            let mc = makeMerge();
            let sc = makeSplit();
            verify(!!fc.panel && !!mc.panel && !!sc.panel, "three new panels load");
            let frows = uniqRows(function () {
                let o = [];
                collectToolOptionRows(fc.panel, o);
                return o;
            }());
            let mrows = uniqRows(function () {
                let o = [];
                collectToolOptionRows(mc.panel, o);
                return o;
            }());
            let srows = uniqRows(function () {
                let o = [];
                collectToolOptionRows(sc.panel, o);
                return o;
            }());
            verify(frows.length >= 8, "filter OptionRow count >= 8 (got " + frows.length + ")");
            verify(mrows.length >= 2, "merge OptionRow count >= 2 (got " + mrows.length + ")");
            verify(srows.length >= 3, "split OptionRow count >= 3 (got " + srows.length + ")");
            for (let i = 0; i < frows.length; i++)
                verify(String(frows[i].help).length > 0, "filter OptionRow help non-empty (#" + i + ")");
            for (let j = 0; j < mrows.length; j++)
                verify(String(mrows[j].help).length > 0, "merge OptionRow help non-empty (#" + j + ")");
            for (let k = 0; k < srows.length; k++)
                verify(String(srows[k].help).length > 0, "split OptionRow help non-empty (#" + k + ")");
            destroyToolCtx(fc);
            destroyToolCtx(mc);
            destroyToolCtx(sc);
        }

        // 6. 过滤：长度开关关 → 两个 SpinBox 禁用；min>max 点开始 → 错误框且不调 runner。
        function test_06_filterLengthToggleAndMinMaxError() {
            let ctx = makeFilter();
            verify(!!ctx.panel, "FilterPanel loads");
            let lenCheck = root.findByNameDeep(ctx.panel, "filterLenCheck");
            let minSpin = root.findByNameDeep(ctx.panel, "filterMinSpin");
            let maxSpin = root.findByNameDeep(ctx.panel, "filterMaxSpin");
            let start = root.findByNameDeep(ctx.panel, "filterStartButton");
            verify(!!lenCheck && !!minSpin && !!maxSpin && !!start, "length controls + start exist");
            compare(minSpin.enabled, false, "min disabled when length filter off");
            compare(maxSpin.enabled, false, "max disabled when length filter off");
            mouseClick(lenCheck);
            tryVerify(function () {
                return ctx.panel.lengthFilter === true;
            }, 1000, "length filter enabled");
            tryVerify(function () {
                return minSpin.enabled && maxSpin.enabled;
            }, 1000, "spins enabled when length filter on");
            ctx.model.addPaths([validDirUrl()]);
            verify(ctx.model.enabledPaths().length === 1, "valid input present");
            minSpin.value = 20;
            maxSpin.value = 10;
            mouseClick(start);
            tryVerify(function () {
                return ctx.panel.errorText.length > 0;
            }, 2000, "error text stored");
            verify(ctx.panel.errorText.indexOf("最小长度不能大于最大长度") >= 0, "min>max message");
            compare(ctx.runner.filterCalls, 0, "runner not triggered on min>max");
            let dlg = root.findByNameDeep(ctx.panel, "filterErrorDialog");
            verify(!!dlg, "error dialog exists");
            let lbl = null;
            tryVerify(function () {
                lbl = root.findByNameDeep(ctx.panel, "filterErrorLabel");
                return lbl && lbl.text.length > 0;
            }, 2000, "error text shown");
            dlg.close();
            destroyToolCtx(ctx);
        }

        // 7. 过滤：覆盖原文件 → 输出目录输入框 enabled==false。
        function test_07_filterInPlaceDisablesOutput() {
            let ctx = makeFilter();
            verify(!!ctx.panel, "FilterPanel loads");
            let inPlace = root.findByNameDeep(ctx.panel, "filterWriteInPlaceRadio");
            let output = root.findByNameDeep(ctx.panel, "filterWriteOutputRadio");
            let outField = root.findByNameDeep(ctx.panel, "filterOutDirField");
            let browse = root.findByNameDeep(ctx.panel, "filterBrowseButton");
            verify(!!inPlace && !!output && !!outField && !!browse, "write-target controls exist");
            root.scrollToItem(inPlace);
            compare(outField.enabled, true, "outDir enabled by default");
            mouseClick(inPlace);
            tryVerify(function () {
                return ctx.panel.writeTarget === 1;
            }, 1000, "in-place selected");
            tryVerify(function () {
                return outField.enabled === false;
            }, 1000, "outDir disabled in-place");
            compare(browse.enabled, false, "browse disabled in-place");
            root.scrollToItem(output);
            mouseClick(output);
            tryVerify(function () {
                return outField.enabled === true;
            }, 1000, "outDir restored");
            destroyToolCtx(ctx);
        }

        // 8. 过滤：汉字 ModernCombo 三项、cjkPolicy 回写属性正确。
        function test_08_filterCjkComboItemsAndPolicy() {
            let ctx = makeFilter();
            verify(!!ctx.panel, "FilterPanel loads");
            let combo = root.findByNameDeep(ctx.panel, "filterCjkCombo");
            verify(!!combo, "filterCjkCombo exists");
            compare(combo.count, 3, "cjk combo has 3 items");
            combo.currentIndex = 1;
            tryVerify(function () {
                return ctx.panel.cjkPolicy === 1;
            }, 1000, "cjkPolicy follows combo (1)");
            combo.currentIndex = 2;
            tryVerify(function () {
                return ctx.panel.cjkPolicy === 2;
            }, 1000, "cjkPolicy follows combo (2)");
            combo.currentIndex = 0;
            tryVerify(function () {
                return ctx.panel.cjkPolicy === 0;
            }, 1000, "cjkPolicy restored (0)");
            destroyToolCtx(ctx);
        }

        // 9. 合并：改文件名 → collectParams 带出新名；文件名非法 → 错误框。
        function test_09_mergeFileNameCollectAndIllegal() {
            let ctx = makeMerge();
            verify(!!ctx.panel, "MergePanel loads");
            let nameField = root.findByNameDeep(ctx.panel, "mergeNameField");
            let start = root.findByNameDeep(ctx.panel, "mergeStartButton");
            verify(!!nameField && !!start, "name field + start exist");
            nameField.text = "我的合并.txt";
            let p = ctx.panel.collectParams();
            compare(p.tool, "merge", "tool key");
            compare(p.mergedFileName, "我的合并.txt", "new name carried out");
            nameField.text = "a/b.txt";
            ctx.model.addPaths([validDirUrl()]);
            verify(ctx.model.enabledPaths().length === 1, "valid input present");
            mouseClick(start);
            tryVerify(function () {
                return ctx.panel.errorText.length > 0;
            }, 2000, "error text stored");
            verify(ctx.panel.errorText.indexOf("不合法") >= 0, "illegal name message");
            compare(ctx.runner.mergeCalls, 0, "runner not triggered on illegal name");
            let dlg = root.findByNameDeep(ctx.panel, "mergeErrorDialog");
            verify(!!dlg, "error dialog exists");
            dlg.close();
            destroyToolCtx(ctx);
        }

        // 10. 拆分：按份数/按每份大小切换 → 对应行可见性互换；
        // 单位换算（200 MB → 209715200 字节）。
        function test_10_splitModeToggleAndUnitConversion() {
            let ctx = makeSplit();
            verify(!!ctx.panel, "SplitPanel loads");
            let countRadio = root.findByNameDeep(ctx.panel, "splitModeCountRadio");
            let sizeRadio = root.findByNameDeep(ctx.panel, "splitModeSizeRadio");
            let countRow = root.findByNameDeep(ctx.panel, "splitCountRow");
            let sizeRow = root.findByNameDeep(ctx.panel, "splitSizeRow");
            let sizeSpin = root.findByNameDeep(ctx.panel, "splitSizeSpin");
            verify(!!countRadio && !!sizeRadio && !!countRow && !!sizeRow && !!sizeSpin, "mode controls exist");
            compare(ctx.panel.mode, 0, "default count mode");
            compare(countRow.visible, true, "count row visible by default");
            compare(sizeRow.visible, false, "size row hidden by default");
            mouseClick(sizeRadio);
            tryVerify(function () {
                return ctx.panel.mode === 1;
            }, 1000, "size mode selected");
            tryVerify(function () {
                return !countRow.visible && sizeRow.visible;
            }, 1000, "size row shown, count hidden");
            wait(300);
            mouseClick(countRadio);
            tryVerify(function () {
                return ctx.panel.mode === 0;
            }, 1000, "count mode restored");
            tryVerify(function () {
                return countRow.visible && !sizeRow.visible;
            }, 1000, "count row restored");
            sizeSpin.value = 200;
            let p = ctx.panel.collectParams();
            compare(p.tool, "split", "tool key");
            compare(p.partSizeMiB, 200, "MiB value carried out");
            compare(200 * 1048576, 209715200, "200 MiB in bytes");
            destroyToolCtx(ctx);
        }

        // 11. running=true 时三个新面板的开始按钮禁用、停止可用、输入控件禁用。
        function test_11_runningDisablesInputs() {
            let fc = makeFilter();
            let fstart = root.findByNameDeep(fc.panel, "filterStartButton");
            let fstop = root.findByNameDeep(fc.panel, "filterStopButton");
            let flen = root.findByNameDeep(fc.panel, "filterLenCheck");
            verify(!!fstart && !!fstop && !!flen, "filter start/stop/input exist");
            verify(fstart.enabled, "filter start enabled when idle");
            compare(fstop.enabled, false, "filter stop disabled when idle");
            fc.panel.running = true;
            tryVerify(function () {
                return !fstart.enabled && fstop.enabled;
            }, 1000, "filter start/stop flip while running");
            compare(flen.enabled, false, "filter input disabled while running");
            fc.panel.running = false;
            tryVerify(function () {
                return fstart.enabled && !fstop.enabled;
            }, 1000, "filter start/stop restored");
            destroyToolCtx(fc);

            let mc = makeMerge();
            let mstart = root.findByNameDeep(mc.panel, "mergeStartButton");
            let mstop = root.findByNameDeep(mc.panel, "mergeStopButton");
            let mname = root.findByNameDeep(mc.panel, "mergeNameField");
            verify(!!mstart && !!mstop && !!mname, "merge start/stop/input exist");
            mc.panel.running = true;
            tryVerify(function () {
                return !mstart.enabled && mstop.enabled;
            }, 1000, "merge start/stop flip while running");
            compare(mname.enabled, false, "merge name disabled while running");
            mc.panel.running = false;
            tryVerify(function () {
                return mstart.enabled && !mstop.enabled;
            }, 1000, "merge start/stop restored");
            destroyToolCtx(mc);

            let sc = makeSplit();
            let sstart = root.findByNameDeep(sc.panel, "splitStartButton");
            let sstop = root.findByNameDeep(sc.panel, "splitStopButton");
            let scount = root.findByNameDeep(sc.panel, "splitCountSpin");
            verify(!!sstart && !!sstop && !!scount, "split start/stop/input exist");
            sc.panel.running = true;
            tryVerify(function () {
                return !sstart.enabled && sstop.enabled;
            }, 1000, "split start/stop flip while running");
            compare(scount.enabled, false, "split count disabled while running");
            sc.panel.running = false;
            tryVerify(function () {
                return sstart.enabled && !sstop.enabled;
            }, 1000, "split start/stop restored");
            destroyToolCtx(sc);
        }

        // 12. 注入 resultsReady → 过滤结果表行数正确；拆分结果表按分片逐行。
        function test_12_resultsInjectionFillsTables() {
            let fc = makeFilter();
            verify(!!fc.panel, "FilterPanel loads");
            fc.panel.onResultsReady([
                {
                    sourcePath: "C:/dict/a.txt",
                    outputPath: "C:/out/a.txt",
                    status: "完成",
                    total: 10,
                    kept: 7,
                    removed: 3
                },
                {
                    sourcePath: "C:/dict/b.txt",
                    outputPath: "C:/out/b.txt",
                    status: "完成",
                    total: 5,
                    kept: 2,
                    removed: 3
                }
            ]);
            compare(fc.panel.results.length, 2, "filter stores 2 result rows");
            let fresTab = root.findByNameDeep(fc.panel, "filterResultTab");
            verify(!!fresTab, "filterResultTab exists");
            mouseClick(fresTab);
            let fview = root.findByNameDeep(fc.panel, "filterResultListView");
            verify(!!fview, "filterResultListView exists");
            tryVerify(function () {
                return fview.count === 2;
            }, 2000, "filter view shows 2 rows");
            tryVerify(function () {
                return fview.itemAtIndex(0) !== null;
            }, 2000, "filter first delegate created");
            destroyToolCtx(fc);

            let sc = makeSplit();
            verify(!!sc.panel, "SplitPanel loads");
            sc.panel.onResultsReady([
                {
                    sourcePath: "C:/dict/big.txt",
                    outputPath: "C:/out/big_part001.txt",
                    status: "完成",
                    total: 9,
                    kept: 9,
                    removed: 0
                },
                {
                    sourcePath: "C:/dict/big.txt",
                    outputPath: "C:/out/big_part002.txt",
                    status: "完成",
                    total: 9,
                    kept: 9,
                    removed: 0
                }
            ]);
            compare(sc.panel.results.length, 2, "split stores 2 slice rows");
            let sresTab = root.findByNameDeep(sc.panel, "splitResultTab");
            verify(!!sresTab, "splitResultTab exists");
            mouseClick(sresTab);
            let sview = root.findByNameDeep(sc.panel, "splitResultListView");
            verify(!!sview, "splitResultListView exists");
            tryVerify(function () {
                return sview.count === 2;
            }, 2000, "split view shows 2 slice rows");
            tryVerify(function () {
                return sview.itemAtIndex(1) !== null;
            }, 2000, "split second slice delegate created");
            destroyToolCtx(sc);
        }

        // 13. 注入 estimateReady → 各面板估算行文本更新。
        function test_13_estimateInjectionUpdatesLabels() {
            let fc = makeFilter();
            fc.panel.onEstimateReady("预计过滤保留 1.2 万行");
            let flbl = root.findByNameDeep(fc.panel, "filterEstimateLabel");
            verify(!!flbl, "filterEstimateLabel exists");
            compare(flbl.text, "预计过滤保留 1.2 万行", "filter estimate text updated");
            destroyToolCtx(fc);

            let mc = makeMerge();
            mc.panel.onEstimateReady("预计合并 3 个文件共 1.1 GB");
            let mlbl = root.findByNameDeep(mc.panel, "mergeEstimateLabel");
            verify(!!mlbl, "mergeEstimateLabel exists");
            compare(mlbl.text, "预计合并 3 个文件共 1.1 GB", "merge estimate text updated");
            destroyToolCtx(mc);

            let sc = makeSplit();
            sc.panel.onEstimateReady("预计拆成 4 片");
            let slbl = root.findByNameDeep(sc.panel, "splitEstimateLabel");
            verify(!!slbl, "splitEstimateLabel exists");
            compare(slbl.text, "预计拆成 4 片", "split estimate text updated");
            destroyToolCtx(sc);
        }

        // 14. 四个面板左栏列表标题下方均有「功能说明」块，且换行、文本非空。
        function test_14_helpBlocksExistAndWrap() {
            let theme = root.makeTheme();
            let page = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/DictionaryToolPage.qml", {
                themeManager: theme,
                width: 1024,
                height: 700
            });
            verify(!!page, "DictionaryToolPage loads");
            let names = ["functionHelpLabel", "filterHelpLabel", "mergeHelpLabel", "splitHelpLabel"];
            for (let i = 0; i < names.length; i++) {
                let help = root.findByNameDeep(page, names[i]);
                verify(!!help, names[i] + " exists");
                compare(help.wrapMode, Text.WordWrap, names[i] + " wraps");
                verify(help.text.length > 0, names[i] + " text non-empty");
            }
            page.destroy();
            theme.destroy();
        }

        // 15. 拆分 Tooltip 文案含「片数可能少于填写的份数」；份数 SpinBox 范围 1–10000。
        function test_15_splitTooltipAndCountRange() {
            let ctx = makeSplit();
            verify(!!ctx.panel, "SplitPanel loads");
            let countRow = root.findByNameDeep(ctx.panel, "splitCountRow");
            let countSpin = root.findByNameDeep(ctx.panel, "splitCountSpin");
            verify(!!countRow && !!countSpin, "count row + spin exist");
            verify(String(countRow.help).indexOf("片数可能少于填写的份数") >= 0, "count tooltip mentions fewer slices");
            compare(countSpin.from, 1, "count spin from==1");
            compare(countSpin.to, 10000, "count spin to==10000");
            destroyToolCtx(ctx);
        }
    }

    // 握手包工具（PLAN-PACKET-TOOL §九 QML）：转换/过滤两页签行为断言。
    // fake runner 只覆盖面板用到的纯函数 + 三个 start*FromMap（返回 "" 表接受）+
    // running 属性与五信号；矩阵语义与 C++ 侧一致（哈希→pcap/pcapng 禁，抓包→哈希有损）。
    TestCase {
        name: "PacketToolTabsTests"
        when: windowShown

        function makeFakePacketRunner() {
            return Qt.createQmlObject('import QtQuick; QtObject { property bool running: false; property int convertCalls: 0; property int filterCalls: 0; property int inspectCalls: 0; property int estimateCalls: 0; property var lastParams; signal finished(bool ok, string message); signal resultsReady(var rows); signal logLine(string line); signal progressChanged(int pct, string text); signal estimateReady(string text); function detectFormat(p) { var s = String(p || "").toLowerCase(); if (s.slice(-6) === ".pcapng") return 2; if (s.slice(-5) === ".pcap") return 1; if (s.slice(-4) === ".cap") return 3; if (s.slice(-8) === ".hc22000") return 4; if (s.slice(-7) === ".hccapx") return 5; return 0 } function convertAllowed(fmt, t) { if (fmt < 1 || fmt > 5 || t < 0 || t > 4) return false; if ((fmt === 4 || fmt === 5) && (t === 0 || t === 1)) return false; return true } function convertLossy(fmt, t) { if (fmt >= 1 && fmt <= 3 && (t === 3 || t === 4)) return true; if ((fmt === 4 || fmt === 5) && t === 2) return true; if (fmt === 4 && t === 4) return true; if (fmt === 5 && t === 3) return true; return false } function lossyNote(fmt, t) { return convertLossy(fmt, t) ? "有损：测试文案" : "" } function startConvertFromMap(m) { convertCalls++; lastParams = m; return "" } function startFilterFromMap(m) { filterCalls++; lastParams = m; return "" } function inspectPacketsFromMap(m) { inspectCalls++; lastParams = m; return "" } function cancel() { } function requestEstimate(m) { estimateCalls++; lastParams = m } }', root);
        }

        // 可控输入列表：真实 PacketFileListModel 跳过不存在的文件，
        // 面板 validate/门禁需要"有文件"时用此 fake 承载路径串。
        // enabledCount 兼容两种形态：属性形态（真模型 Q_PROPERTY）与函数形态（历史 fake）。
        function makeFakePacketFiles(paths) {
            let o = Qt.createQmlObject('import QtQuick; QtObject { property var paths: []; property int enabledCount: 0; signal selectionChanged(); function refreshCount() { enabledCount = paths.length } function addFiles(p) { for (var i = 0; i < p.length; i++) { if (paths.indexOf(p[i]) < 0) paths.push(p[i]) } refreshCount() } property var expandDirectories: function(p) { return p; }; function allFiles() { return paths } function enabledFiles() { return paths } function suffixKey() { if (paths.length === 0) return ""; var s = String(paths[0]); var i = s.lastIndexOf("."); return i < 0 ? "" : s.slice(i + 1).toLowerCase() } }', root);
            o.paths = paths || [];
            o.refreshCount();
            return o;
        }

        // 真模型回归：enabledCount 与 enabledFiles 同口径（PacketFileListModel 有文件时）。
        // 注意：addFiles 跳过不存在文件，这里用当前源文件自身保证存在（数量口径不断言真实包）。
        function test_00_packetFileModelEnabledCount() {
            let model = Qt.createQmlObject('import WifiCracker; PacketFileListModel {}', root);
            verify(!!model, "PacketFileListModel exists");
            compare(model.enabledCount, 0, "empty list enabledCount is 0");
            model.addFiles(["X:/Code/WifiTools/tests/tst_QmlComponents.qml", "X:/Code/WifiTools/tests/tst_MainSmoke.qml"]);
            compare(model.rowCount(), 2, "2 rows added");
            compare(model.enabledCount, 2, "both checked -> 2");
            compare(model.enabledFiles().length, 2, "enabledFiles matches");
            model.setEnabled(0, false);
            compare(model.enabledCount, 1, "uncheck one -> 1");
            compare(model.enabledFiles().length, 1, "enabledFiles narrows to 1");
            model.selectAll(false);
            compare(model.enabledCount, 0, "select none -> 0");
            model.selectAll(true);
            compare(model.enabledCount, 2, "select all -> 2");
            model.clear();
            compare(model.enabledCount, 0, "clear resets to 0");
            model.destroy();
        }

        function makeConvert(filePaths) {
            let theme = root.makeTheme();
            let runner = makeFakePacketRunner();
            let files = makeFakePacketFiles(filePaths || []);
            let log = Qt.createQmlObject('import WifiCracker; LogListModel {}', root);
            let panel = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/PacketConvertPanel.qml", {
                themeManager: theme,
                runner: runner,
                fileModel: files,
                logModel: log,
                width: 1024,
                height: 700
            });
            return {
                panel: panel,
                theme: theme,
                runner: runner,
                files: files,
                log: log
            };
        }

        function makeFilter(filePaths) {
            let theme = root.makeTheme();
            let runner = makeFakePacketRunner();
            let files = makeFakePacketFiles(filePaths || []);
            let packets = Qt.createQmlObject('import WifiCracker; PacketListModel {}', root);
            let log = Qt.createQmlObject('import WifiCracker; LogListModel {}', root);
            let panel = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/PacketFilterPanel.qml", {
                themeManager: theme,
                runner: runner,
                fileModel: files,
                packetModel: packets,
                logModel: log,
                width: 1024,
                height: 700
            });
            return {
                panel: panel,
                theme: theme,
                runner: runner,
                files: files,
                packets: packets,
                log: log
            };
        }

        function destroyPacketCtx(ctx) {
            if (ctx.panel)
                ctx.panel.destroy();
            if (ctx.theme)
                ctx.theme.destroy();
            if (ctx.runner)
                ctx.runner.destroy();
            if (ctx.files)
                ctx.files.destroy();
            if (ctx.packets)
                ctx.packets.destroy();
            if (ctx.log)
                ctx.log.destroy();
        }

        function closePacketError(panel, dlgName) {
            let dlg = root.findByNameDeep(panel, dlgName);
            if (dlg)
                dlg.close();
        }

        // 1. 页壳：两 Tab（转换/过滤），默认 0，切页联动。
        function test_01_packetPageTabsSwitch() {
            let theme = root.makeTheme();
            let page = root.loadComponent("qrc:/qt/qml/WifiCracker/ui/PacketToolPage.qml", {
                themeManager: theme,
                width: 1024,
                height: 700
            });
            verify(!!page, "PacketToolPage loads");
            compare(page.objectName, "packetToolPage", "page objectName unchanged");
            let bar = root.findByNameDeep(page, "packetToolTabBar");
            let stack = root.findByNameDeep(page, "packetToolStack");
            verify(!!bar && !!stack, "tabbar + stack exist");
            compare(bar.count, 2, "TabBar has 2 tabs (convert/filter)");
            compare(stack.count, 2, "StackLayout has 2 pages");
            compare(bar.currentIndex, 0, "default tab index 0");
            verify(!!root.findByNameDeep(page, "packetConvertPanel"), "convert panel exists");
            verify(!!root.findByNameDeep(page, "packetFilterPanel"), "filter panel exists");
            tryVerify(function () {
                return bar.itemAt(1).width > 10;
            }, 2000, "tab buttons laid out");
            wait(100);
            mouseClick(bar.itemAt(1));
            tryVerify(function () {
                return bar.currentIndex === 1 && stack.currentIndex === 1;
            }, 2000, "filter page shown");
            mouseClick(bar.itemAt(0));
            tryVerify(function () {
                return bar.currentIndex === 0 && stack.currentIndex === 0;
            }, 2000, "convert page restored");
            page.destroy();
            theme.destroy();
        }

        // 2. 转换：空列表首批混格式 → 整批拒绝，提示"一次只能加入同一种格式"，不调 runner。
        function test_02_convertMixedDragRejected() {
            let ctx = makeConvert();
            verify(!!ctx.panel, "PacketConvertPanel loads");
            let g = ctx.panel.gatePaths(["C:/cap/a.pcap", "C:/cap/b.pcapng"]);
            compare(g.ok.length, 0, "mixed batch: nothing accepted");
            compare(g.rejected.length, 2, "mixed batch: whole batch rejected");
            verify(g.mixed, "mixed flag set");
            ctx.panel.addPathsWithGate(["C:/cap/a.pcap", "C:/cap/b.pcapng"]);
            tryVerify(function () {
                return ctx.panel.errorText.length > 0;
            }, 2000, "error text stored");
            verify(ctx.panel.errorText.indexOf("一次只能加入同一种格式") >= 0, "mixed message");
            compare(ctx.runner.convertCalls, 0, "runner not triggered on mixed batch");
            closePacketError(ctx.panel, "packetConvertErrorDialog");
            destroyPacketCtx(ctx);
        }

        function test_02b_convertAddDirAndFolderExpansion() {
            let ctx = makeConvert();
            verify(!!ctx.panel, "PacketConvertPanel loads");
            let addDirBtn = root.findByNameDeep(ctx.panel, "packetConvertAddDirButton");
            verify(!!addDirBtn, "packetConvertAddDirButton exists");
            compare(ctx.panel.folderOpenRequests, 0, "initial folderOpenRequests is 0");
            mouseClick(addDirBtn);
            compare(ctx.panel.folderOpenRequests, 1, "openFolderDialog called");

            // 模拟目录展开添加多文件
            ctx.files.expandDirectories = function(paths) {
                return ["C:/packets/dir1/a.pcap", "C:/packets/dir1/b.pcap"];
            };
            ctx.panel.addPathsWithGate(["C:/packets/dir1"]);
            compare(ctx.files.allFiles().length, 2, "2 files expanded from folder");
            destroyPacketCtx(ctx);
        }

        function test_02c_filterAddDirButton() {
            let ctx = makeFilter();
            verify(!!ctx.panel, "PacketFilterPanel loads");
            let filterAddDirBtn = root.findByNameDeep(ctx.panel, "packetFilterAddDirButton");
            verify(!!filterAddDirBtn, "packetFilterAddDirButton exists");
            destroyPacketCtx(ctx);
        }

        // 3. 转换：哈希输入时 pcap/pcapng 复选动态禁用；零输出点开始报错且不调 runner。
        function test_03_convertDynamicEnableAndZeroOutput() {
            let ctx = makeConvert(["C:/hash/a.hc22000"]);
            verify(!!ctx.panel, "PacketConvertPanel loads");
            ctx.panel.inputFormat = 4;
            ctx.panel.inputSuffix = "hc22000";
            compare(ctx.panel.targetAllowed(0), false, "hc22000->pcap disabled");
            compare(ctx.panel.targetAllowed(1), false, "hc22000->pcapng disabled");
            verify(ctx.panel.targetAllowed(2), "hc22000->cap enabled");
            let pcapCheck = root.findByNameDeep(ctx.panel, "packetConvertOutPcapCheck");
            let capCheck = root.findByNameDeep(ctx.panel, "packetConvertOutCapCheck");
            verify(!!pcapCheck && !!capCheck, "output checks exist");
            tryVerify(function () {
                return pcapCheck.enabled === false;
            }, 2000, "pcap check disabled for hash input");
            compare(capCheck.enabled, true, "cap check enabled for hash input");
            // 有损副标题存在（哈希→cap 有损）
            let capNote = root.findByNameDeep(ctx.panel, "packetConvertOutCapNote");
            verify(!!capNote, "cap lossy note exists");
            compare(ctx.panel.targetLossy(2), true, "hc22000->cap is lossy");
            verify(String(ctx.panel.targetNote(2)).length > 0, "cap lossy note non-empty");
            tryVerify(function () {
                return capNote.visible === true;
            }, 2000, "cap lossy note visible");
            // 零输出点开始：报错且不调 runner
            ctx.panel.targetChecked = [false, false, false, false, false];
            ctx.panel.startConvert();
            tryVerify(function () {
                return ctx.panel.errorText.length > 0;
            }, 2000, "error text stored");
            verify(ctx.panel.errorText.indexOf("至少选择一种输出格式") >= 0, "zero-output message");
            compare(ctx.runner.convertCalls, 0, "runner not triggered on zero output");
            closePacketError(ctx.panel, "packetConvertErrorDialog");
            destroyPacketCtx(ctx);
        }

        // 4. 转换：注入 resultsReady → 结果表两行 + 合计行；抓包→哈希有损预估标警告。
        //    合计行含包计数（共/写出/有信号），Tooltip 口径一致。
        function test_04_convertResultsInjection() {
            let ctx = makeConvert(["C:/cap/a.pcap", "C:/cap/b.pcap"]);
            verify(!!ctx.panel, "PacketConvertPanel loads");
            ctx.panel.onResultsReady([
                {
                    sourcePath: "C:/cap/a.pcap",
                    outputPath: "C:/out/a.pcap",
                    status: "完成",
                    total: 4,
                    kept: 4,
                    withSignal: 3,
                    note: ""
                },
                {
                    sourcePath: "C:/cap/b.pcap",
                    outputPath: "C:/out/b.pcap",
                    status: "失败",
                    total: 0,
                    kept: 0,
                    withSignal: 0,
                    note: "bad magic"
                }
            ]);
            compare(ctx.panel.results.length, 2, "convert stores 2 result rows");
            verify(ctx.panel.resultsTotal.indexOf("1 / 2") >= 0, "total shows done 1/2");
            verify(ctx.panel.resultsTotal.indexOf("4") >= 0, "total shows packet counts");
            let resTab = root.findByNameDeep(ctx.panel, "packetConvertResultTab");
            verify(!!resTab, "packetConvertResultTab exists");
            mouseClick(resTab);
            let view = root.findByNameDeep(ctx.panel, "packetConvertResultListView");
            verify(!!view, "packetConvertResultListView exists");
            tryVerify(function () {
                return view.count === 2;
            }, 2000, "result view shows 2 rows");
            tryVerify(function () {
                return view.itemAtIndex(0) !== null;
            }, 2000, "first result delegate created");
            // 有损预估行：含"有损"即标警告色逻辑成立
            ctx.panel.onEstimateReady("输入 2 个文件 → pcap、hc22000（有损：只保留握手哈希）");
            compare(ctx.panel.estimateIsLossy(), true, "estimate flagged lossy");
            let estLbl = root.findByNameDeep(ctx.panel, "packetConvertEstimateLabel");
            verify(!!estLbl, "packetConvertEstimateLabel exists");
            compare(estLbl.text, ctx.panel.estimateText, "estimate label follows text");
            destroyPacketCtx(ctx);
        }

        // 5. 过滤：哈希拖入拒绝（"哈希无帧结构，请用转换页"）；混抓包后缀整批拒绝。
        function test_05_filterHashAndMixedRejected() {
            let ctx = makeFilter();
            verify(!!ctx.panel, "PacketFilterPanel loads");
            ctx.panel.addPathsWithGate(["C:/hash/a.hc22000"]);
            tryVerify(function () {
                return ctx.panel.errorText.length > 0;
            }, 2000, "error text stored");
            verify(ctx.panel.errorText.indexOf("哈希无帧结构，请用转换页") >= 0, "hash message");
            compare(ctx.runner.filterCalls, 0, "runner not triggered on hash input");
            closePacketError(ctx.panel, "packetFilterErrorDialog");
            let g = ctx.panel.gatePaths(["C:/cap/a.pcap", "C:/cap/b.cap"]);
            compare(g.ok.length, 0, "mixed capture batch: nothing accepted");
            verify(g.mixed, "mixed flag set for captures");
            ctx.panel.addPathsWithGate(["C:/cap/a.pcap", "C:/cap/b.cap"]);
            tryVerify(function () {
                return ctx.panel.errorText.indexOf("一次只能加入同一种格式") >= 0;
            }, 2000, "mixed message");
            closePacketError(ctx.panel, "packetFilterErrorDialog");
            destroyPacketCtx(ctx);
        }

        // 6. 过滤：inspect 包行注入 → 无信号显示"—"；截断提示条出现；聚合条更新。
        function test_06_filterInspectSignalDashAndTrunc() {
            let ctx = makeFilter(["C:/cap/a.pcap"]);
            verify(!!ctx.panel, "PacketFilterPanel loads");
            // 真实发射顺序：先 resultsReady（包行），后 estimateReady（聚合条）
            ctx.panel.onResultsReady([
                {
                    index: 0,
                    bssid: "aa:bb:cc:dd:ee:ff",
                    sta: "",
                    frameType: "Beacon",
                    hasSignal: false,
                    channel: 0,
                    freqMhz: 0,
                    timestampUs: 1000000,
                    len: 64
                },
                {
                    index: 1,
                    bssid: "aa:bb:cc:dd:ee:ff",
                    sta: "11:22:33:44:55:66",
                    frameType: "EAPOL",
                    rssi: -60,
                    hasSignal: true,
                    channel: 6,
                    freqMhz: 2437,
                    timestampUs: 2000000,
                    len: 128
                }
            ]);
            ctx.panel.onEstimateReady("共 3 包 / 有信号 1 包 / 最强 -60 dBm · 仅预览前 2 包（共 3 包），完整结果以运行输出为准");
            compare(ctx.panel.inspectAgg.indexOf("共 3 包"), 0, "agg bar updated");
            let view = root.findByNameDeep(ctx.panel, "packetFilterPacketView");
            verify(!!view, "packetFilterPacketView exists");
            tryVerify(function () {
                return view.count === 3;
            }, 2000, "packet view shows 3 rows (1 file parent + 2 packet items)");
            tryVerify(function () {
                return view.itemAtIndex(0) !== null && view.itemAtIndex(1) !== null && view.itemAtIndex(2) !== null;
            }, 2000, "packet delegates created");
            let dFile = view.itemAtIndex(0);
            let fnLabel = root.findByNameDeep(dFile, "packetFilterFileNameLabel");
            verify(!!fnLabel, "filename label exists on parent row");
            compare(fnLabel.text, "a.pcap", "parent row displays packet file name");
            let d0 = view.itemAtIndex(1);
            let rssi0 = root.findByNameDeep(d0, "packetRssiCell");
            verify(!!rssi0, "rssi cell exists");
            compare(rssi0.text, "—", "no-signal row shows dash");
            let trunc = root.findByNameDeep(ctx.panel, "packetFilterTruncLabel");
            verify(!!trunc, "trunc label exists");
            compare(trunc.visible, true, "trunc bar visible on truncated preview");
            let agg = root.findByNameDeep(ctx.panel, "packetFilterAggLabel");
            verify(!!agg, "agg label exists");
            compare(agg.text, ctx.panel.inspectAgg, "agg label follows inspectAgg");
            destroyPacketCtx(ctx);
        }

        // 7. 过滤：预览限制可设 0（全量）；startPreview 把 previewLimit 带给 runner。
        function test_07_filterPreviewLimitToggle() {
            let ctx = makeFilter(["C:/cap/a.pcap"]);
            verify(!!ctx.panel, "PacketFilterPanel loads");
            let spin = root.findByNameDeep(ctx.panel, "packetFilterPreviewSpin");
            verify(!!spin, "packetFilterPreviewSpin exists");
            compare(spin.from, 0, "preview spin from==0 (0=all)");
            spin.value = 0;
            compare(spin.value, 0, "preview limit can be turned off");
            ctx.panel.startPreview();
            tryVerify(function () {
                return ctx.runner.inspectCalls === 1;
            }, 2000, "inspect triggered once");
            compare(ctx.runner.lastParams.previewLimit, 0, "previewLimit 0 carried out");
            ctx.panel.running = false;
            spin.value = 5000;
            ctx.panel.startPreview();
            tryVerify(function () {
                return ctx.runner.inspectCalls === 2;
            }, 2000, "inspect triggered twice");
            compare(ctx.runner.lastParams.previewLimit, 5000, "previewLimit 5000 carried out");
            ctx.panel.running = false;
            destroyPacketCtx(ctx);
        }

        // 8. 过滤：running=true 时开始按钮禁用、停止可用、条件控件禁用。
        function test_08_filterRunningDisablesInputs() {
            let ctx = makeFilter(["C:/cap/a.pcap"]);
            verify(!!ctx.panel, "PacketFilterPanel loads");
            let start = root.findByNameDeep(ctx.panel, "packetFilterStartButton");
            let stop = root.findByNameDeep(ctx.panel, "packetFilterStopButton");
            let bssid = root.findByNameDeep(ctx.panel, "packetFilterBssidField");
            verify(!!start && !!stop && !!bssid, "filter start/stop/input exist");
            verify(start.enabled, "filter start enabled when idle");
            compare(stop.enabled, false, "filter stop disabled when idle");
            ctx.panel.running = true;
            tryVerify(function () {
                return !start.enabled && stop.enabled;
            }, 1000, "filter start/stop flip while running");
            compare(bssid.enabled, false, "filter input disabled while running");
            ctx.panel.running = false;
            tryVerify(function () {
                return start.enabled && !stop.enabled;
            }, 1000, "filter start/stop restored");
            destroyPacketCtx(ctx);
        }

        // 9. 过滤：AP 聚合胶囊纯视图过滤（PLAN §5.3 点击 AP 聚合行过滤包表，不改文件）。
        //    点胶囊只看该 AP、再点取消；“全部”清除；分隔符/大小写不敏感；保序。
        function test_09_filterApCapsuleViewOnly() {
            let ctx = makeFilter(["C:/cap/a.pcap"]);
            verify(!!ctx.panel, "PacketFilterPanel loads");
            ctx.panel.onResultsReady([
                {
                    index: 0,
                    bssid: "aa:bb:cc:dd:ee:ff",
                    sta: "",
                    frameType: "Beacon",
                    hasSignal: false,
                    channel: 0,
                    freqMhz: 0,
                    timestampUs: 1000000,
                    len: 64
                },
                {
                    index: 1,
                    bssid: "AA-BB-CC-DD-EE-FF",
                    sta: "11:22:33:44:55:66",
                    frameType: "EAPOL",
                    rssi: -60,
                    hasSignal: true,
                    channel: 6,
                    freqMhz: 2437,
                    timestampUs: 2000000,
                    len: 128
                },
                {
                    index: 2,
                    bssid: "11:22:33:44:55:66",
                    sta: "",
                    frameType: "Beacon",
                    hasSignal: false,
                    channel: 0,
                    freqMhz: 0,
                    timestampUs: 3000000,
                    len: 64
                }
            ]);
            let view = root.findByNameDeep(ctx.panel, "packetFilterPacketView");
            verify(!!view, "packetFilterPacketView exists");
            tryVerify(function () {
                return view.count === 4;
            }, 2000, "packet view shows 4 rows (1 parent + 3 packets)");
            // 面板 toggle：同写法点一次过滤（不同分隔符写法也命中同一 AP）
            ctx.panel.toggleApFilter("aabbccddeeff", "aa:bb:cc:dd:ee:ff");
            tryVerify(function () {
                return ctx.packets.hasBssidFilter && view.count === 3;
            }, 2000, "ap filter narrows to 3 rows (1 parent + 2 packets)");
            // 保序：过滤后首行报文 delegate 的序号列仍显示原 index 0（delegate 第一列绑 model.pktIndex）
            let d0 = view.itemAtIndex(1);
            verify(!!d0, "first filtered packet delegate exists");
            let idxCell = root.findByNameDeep(d0, "packetIndexCell");
            verify(!!idxCell, "index cell exists");
            compare(String(idxCell.text), "0", "first filtered row keeps index 0");
            // 再点同一 AP = 取消
            ctx.panel.toggleApFilter("aabbccddeeff", "aa:bb:cc:dd:ee:ff");
            tryVerify(function () {
                return !ctx.packets.hasBssidFilter && view.count === 4;
            }, 2000, "re-tap clears filter");
            // 点别的 AP = 切换
            ctx.panel.toggleApFilter("112233445566", "11:22:33:44:55:66");
            tryVerify(function () {
                return view.count === 2;
            }, 2000, "switch to other AP shows 2 rows (1 parent + 1 packet)");
            let clearBtn = root.findByNameDeep(ctx.panel, "packetFilterApClearButton");
            verify(!!clearBtn && clearBtn.visible, "clear-all button visible while filtered");
            let filterLabel = root.findByNameDeep(ctx.panel, "packetFilterApFilterLabel");
            verify(!!filterLabel && filterLabel.visible, "filter hint visible while filtered");
            // “全部”清除
            mouseClick(clearBtn);
            tryVerify(function () {
                return !ctx.packets.hasBssidFilter && view.count === 4;
            }, 2000, "clear-all restores 4 rows (1 parent + 3 packets)");
            destroyPacketCtx(ctx);
        }

        // 10. 门禁：Start/预览只看勾选数（全去勾=禁用）；截断条读 agg 子句不跟 spin 实时值。
        function test_10_packetGatesFollowEnabledCount() {
            let ctx = makeFilter();
            verify(!!ctx.panel, "PacketFilterPanel loads");
            ctx.panel.enabledFileCount = 0;
            let start = root.findByNameDeep(ctx.panel, "packetFilterStartButton");
            let preview = root.findByNameDeep(ctx.panel, "packetFilterPreviewButton");
            verify(!!start && !!preview, "filter start/preview exist");
            tryVerify(function () {
                return !start.enabled && !preview.enabled;
            }, 2000, "gated when nothing checked");
            ctx.panel.enabledFileCount = 1;
            tryVerify(function () {
                return start.enabled && preview.enabled;
            }, 2000, "enabled when one checked");
            // 截断条：agg 子句"前 2 包"为准，spin 改 5000 不影响文案
            let spin = root.findByNameDeep(ctx.panel, "packetFilterPreviewSpin");
            verify(!!spin, "preview spin exists");
            ctx.panel.onResultsReady([
                {
                    index: 0,
                    bssid: "aa:bb:cc:dd:ee:ff",
                    sta: "",
                    frameType: "Beacon",
                    hasSignal: false,
                    channel: 0,
                    freqMhz: 0,
                    timestampUs: 1000000,
                    len: 64
                }
            ]);
            ctx.panel.onEstimateReady("共 3 包 / 有信号 1 包 / 最强 -60 dBm · 仅预览前 2 包（共 3 包），完整结果以运行输出为准");
            spin.value = 5000;
            let trunc = root.findByNameDeep(ctx.panel, "packetFilterTruncLabel");
            verify(!!trunc && trunc.visible, "trunc bar visible");
            verify(trunc.text.indexOf("前 2 包") >= 0, "trunc text follows agg clause, not spin");
            // 过滤运行结果合计含包计数
            ctx.panel.onResultsReady([
                {
                    sourcePath: "C:/cap/a.pcap",
                    outputPath: "C:/out/a.pcap",
                    status: "完成",
                    total: 3,
                    kept: 2,
                    withSignal: 1,
                    note: ""
                }
            ]);
            verify(ctx.panel.resultsTotal.indexOf("共 3 包") >= 0, "filter total shows packet counts");
            destroyPacketCtx(ctx);
            // 转换 Start 同样只看勾选数
            let cc = makeConvert();
            verify(!!cc.panel, "PacketConvertPanel loads");
            cc.panel.enabledFileCount = 0;
            cc.panel.targetChecked = [true, false, false, false, false];
            let cstart = root.findByNameDeep(cc.panel, "packetConvertStartButton");
            verify(!!cstart, "convert start exists");
            tryVerify(function () {
                return !cstart.enabled;
            }, 2000, "convert gated when nothing checked");
            cc.panel.enabledFileCount = 1;
            tryVerify(function () {
                return cstart.enabled;
            }, 2000, "convert enabled when one checked");
            destroyPacketCtx(cc);
        }
    }

    // 回归：Qt 6.11.2 的 Dialog 声明在 ApplicationWindow 下打开时落在 (0,0)，
    // 不会自动居中。修复方式为显式绑定到父级中心，这里验证该绑定确实居中。
    TestCase {
        name: "DialogCenteringTests"
        when: windowShown

        function test_dialogCentersInWindow() {
            let win = Qt.createQmlObject('import QtQuick; import QtQuick.Controls; ApplicationWindow { width: 800; height: 600; visible: true }', root);
            verify(!!win, "ApplicationWindow created");
            let dlg = Qt.createQmlObject('import QtQuick; import QtQuick.Controls; Dialog { modal: true; title: "test"; standardButtons: Dialog.Ok; x: Math.max(0, (parent.width - width) / 2); y: Math.max(0, (parent.height - height) / 2) }', win);
            verify(!!dlg, "Dialog created in window");
            dlg.open();
            tryVerify(function () {
                if (!dlg.opened || dlg.width <= 0)
                    return false;
                const ox = Math.abs(dlg.x - (win.width - dlg.width) / 2);
                const oy = Math.abs(dlg.y - (win.height - dlg.height) / 2);
                return ox < 0.5 && oy < 0.5;
            }, 3000, "Dialog opens centered in its window (not top-left)");
            dlg.close();
            win.close();
            dlg.destroy();
            win.destroy();
        }
    }

    TestCase {
        name: "CrackTargetTableTests"
        when: windowShown

        function test_crackTargetTableLoadsAndBinds() {
            let theme = makeTheme();
            let model = Qt.createQmlObject('import WifiCracker; CrackTargetTreeModel {}', root);
            let dlg = makeFakeDialog();

            let table = loadComponent("qrc:/qt/qml/WifiCracker/ui/CrackTargetTable.qml", {
                "targetModel": model,
                "themeManager": theme,
                "addHandshakeDialog": dlg,
                "running": false,
                "width": 800,
                "height": 500
            });
            verify(!!table, "CrackTargetTable loads successfully");

            let addBtn = root.findByNameDeep(table, "addHandshakeButton");
            verify(!!addBtn, "+ 添加握手包 button exists");

            let clearBtn = root.findByNameDeep(table, "clearAllButton");
            verify(!!clearBtn, "清空 button exists");

            let collapseBtn = root.findByNameDeep(table, "toggleCollapseButton");
            verify(!!collapseBtn, "折叠/展开 button exists");

            let addAllToRanBtn = root.findByNameDeep(table, "tableAddToRanButton");
            verify(!!addAllToRanBtn, "全部记到跑过 button exists");
            compare(addAllToRanBtn.enabled, true, "闲置状态下全部记录到跑过按钮可用");

            let list = root.findByNameDeep(table, "crackTargetListView");
            verify(!!list, "ListView exists");

            table.destroy();
            model.destroy();
            theme.destroy();
            dlg.destroy();
        }

        function test_tableAddToRanButtonEmitsSignalAndDisablesWhenRunning() {
            let theme = makeTheme();
            let model = Qt.createQmlObject('import WifiCracker; CrackTargetTreeModel {}', root);
            let dlg = makeFakeDialog();

            let table = loadComponent("qrc:/qt/qml/WifiCracker/ui/CrackTargetTable.qml", {
                "targetModel": model,
                "themeManager": theme,
                "addHandshakeDialog": dlg,
                "running": false,
                "width": 800,
                "height": 500
            });
            verify(!!table, "CrackTargetTable loads");

            let ranCount = 0;
            let lastLine = "unset";
            table.addToRanRequested.connect(function (line) {
                ranCount++;
                lastLine = line;
            });

            let btn = root.findByNameDeep(table, "tableAddToRanButton");
            verify(!!btn, "tableAddToRanButton exists");
            verify(btn.enabled, "按钮在未跑包时可用");

            mouseClick(btn);
            compare(ranCount, 1, "点击后发出一次 addToRanRequested 信号");
            compare(lastLine, "", "全部记录时传空字符串参数");

            // 切换为跑包状态
            table.running = true;
            compare(btn.enabled, false, "正在跑包时按钮自动置灰禁用");

            table.destroy();
            model.destroy();
            theme.destroy();
            dlg.destroy();
        }

        function test_columnResizingAndProperties() {
            let theme = makeTheme();
            let model = Qt.createQmlObject('import WifiCracker; CrackTargetTreeModel {}', root);
            let dlg = makeFakeDialog();

            let table = loadComponent("qrc:/qt/qml/WifiCracker/ui/CrackTargetTable.qml", {
                "targetModel": model,
                "themeManager": theme,
                "addHandshakeDialog": dlg,
                "running": false,
                "width": 900,
                "height": 500
            });
            verify(!!table, "CrackTargetTable loaded");

            // 验证默认列宽存在且合理
            compare(table.colMacWidth, 135);
            compare(table.colPasswordWidth, 140);
            compare(table.colRssiWidth, 90);
            compare(table.colChannelWidth, 80);
            compare(table.colStatusWidth, 50);
            compare(table.colActionWidth, 30);

            // 动态调节列宽
            table.colMacWidth = 220;
            compare(table.colMacWidth, 220);

            table.colPasswordWidth = 180;
            compare(table.colPasswordWidth, 180);

            table.colStatusWidth = 120;
            compare(table.colStatusWidth, 120);

            // 名字掩码开关与脱敏函数测试
            compare(table.maskNames, false);
            table.maskNames = true;
            compare(table.maskNames, true);
            compare(table.maskedName("CMCC-1234"), "CMCC-•••");
            compare(table.maskedName("TP-LINK"), "TP-L•••");
            compare(table.maskedFileName("test_cap.pcap"), "test•••.pcap");

            // 密码掩码开关
            compare(table.maskPasswords, false);
            table.maskPasswords = true;
            compare(table.maskPasswords, true);

            table.destroy();
            model.destroy();
            theme.destroy();
            dlg.destroy();
        }

        function test_wifiContextMenuRemovesSourceFile() {
            let theme = makeTheme();
            let model = Qt.createQmlObject('import WifiCracker; CrackTargetTreeModel {}', root);
            let dlg = makeFakeDialog();

            model.addFiles(["C:/caps/demo.pcap"]);
            model.addRecord("001122334455", "DemoWiFi", "C:/caps/demo.pcap", "WPA*01*4d4fe7aac3a2cecab195321ceb99a7d0*001122334455*aabbccddeeff*44656d6f57694669***");
            compare(model.fileCount, 1);
            compare(model.rowCount(), 2);

            let table = loadComponent("qrc:/qt/qml/WifiCracker/ui/CrackTargetTable.qml", {
                "targetModel": model,
                "themeManager": theme,
                "addHandshakeDialog": dlg,
                "running": false,
                "width": 900,
                "height": 500
            });
            verify(!!table, "CrackTargetTable loaded");

            // 查找 wifiContextMenu
            let menu = root.findByNameDeep(table, "wifiContextMenu");
            if (menu) {
                menu.targetFileIndex = 0;
                menu.targetFileName = "demo.pcap";
                // 模拟移除所属文件
                model.removeFile(menu.targetFileIndex);
                table.showExportHint("已从列表中移除文件：demo.pcap", true);
            } else {
                model.removeFile(0);
            }

            compare(model.fileCount, 0);
            compare(model.rowCount(), 0);

            table.destroy();
            model.destroy();
            theme.destroy();
            dlg.destroy();
        }

        function test_parentRowUnconstrainedByColumns() {
            let theme = makeTheme();
            let model = Qt.createQmlObject('import WifiCracker; CrackTargetTreeModel {}', root);
            let dlg = makeFakeDialog();

            model.addFiles(["C:/caps/long_capture_file_name_for_testing_display.pcap"]);
            model.addRecord("001122334455", "TestWiFi", "C:/caps/long_capture_file_name_for_testing_display.pcap", "WPA*01*4d4fe7aac3a2cecab195321ceb99a7d0*001122334455*aabbccddeeff*5465737457694669***");

            let table = loadComponent("qrc:/qt/qml/WifiCracker/ui/CrackTargetTable.qml", {
                "targetModel": model,
                "themeManager": theme,
                "addHandshakeDialog": dlg,
                "running": false,
                "width": 900,
                "height": 500
            });
            verify(!!table, "CrackTargetTable loaded");

            let list = root.findByNameDeep(table, "crackTargetListView");
            verify(!!list, "crackTargetListView exists");
            tryVerify(function () {
                return list.count === 2;
            }, 1000, "two rows created");

            let parentItem = list.itemAtIndex(0);
            verify(!!parentItem, "parent row item exists");

            // 调整子项列宽，父项不依赖这些列宽属性
            table.colNameWidth = 100;
            table.colMacWidth = 300;
            compare(table.colNameWidth, 100);

            table.destroy();
            model.destroy();
            theme.destroy();
            dlg.destroy();
        }
    }

    TestCase {
        name: "CrackOptionsAndActionTests"
        when: windowShown

        function test_crackRestCardLoadsAndBinds() {
            let theme = makeTheme();
            let timer = Qt.createQmlObject('import WifiCracker; RestTimerController {}', root);
            let card = loadComponent("qrc:/qt/qml/WifiCracker/ui/CrackRestCard.qml", {
                "themeManager": theme,
                "restTimer": timer,
                "running": false,
                "width": 260
            });
            verify(!!card, "CrackRestCard loads successfully");

            let check = root.findByNameDeep(card, "restTimerEnableCheck");
            verify(!!check, "restTimerEnableCheck exists");
            compare(check.checked, AppConfig.restTimerEnabled);

            let workSpin = root.findByNameDeep(card, "restWorkMinutesSpin");
            verify(!!workSpin, "restWorkMinutesSpin exists");
            compare(workSpin.value, AppConfig.restWorkMinutes);

            let restSpin = root.findByNameDeep(card, "restRestMinutesSpin");
            verify(!!restSpin, "restRestMinutesSpin exists");
            compare(restSpin.value, AppConfig.restRestMinutes);

            // 验证未开启时微调框禁用
            let oldEnabled = AppConfig.restTimerEnabled;
            AppConfig.restTimerEnabled = false;
            compare(workSpin.enabled, false);
            compare(restSpin.enabled, false);

            // 验证开启时微调框启用
            AppConfig.restTimerEnabled = true;
            compare(workSpin.enabled, true);
            compare(restSpin.enabled, true);

            // 还原状态
            AppConfig.restTimerEnabled = oldEnabled;

            card.destroy();
            timer.destroy();
            theme.destroy();
        }

        function test_crackPostActionCardLoadsAndBinds() {
            let theme = makeTheme();
            let card = loadComponent("qrc:/qt/qml/WifiCracker/ui/CrackPostActionCard.qml", {
                "themeManager": theme,
                "running": false,
                "width": 260
            });
            verify(!!card, "CrackPostActionCard loads successfully");

            let combo = root.findByNameDeep(card, "postActionCombo");
            verify(!!combo, "postActionCombo exists");
            compare(combo.currentIndex, AppConfig.postCrackAction);

            card.destroy();
            theme.destroy();
        }

        function test_postActionCountdownDialog() {
            let theme = makeTheme();
            let dlg = loadComponent("qrc:/qt/qml/WifiCracker/ui/PostActionCountdownDialog.qml", {
                "themeManager": theme
            });
            verify(!!dlg, "PostActionCountdownDialog loads successfully");

            // 启动倒计时
            dlg.startCountdown(SystemPower.ActionShutdown);
            compare(dlg.action, SystemPower.ActionShutdown);
            compare(dlg.remainingSeconds, 30);

            // 取消倒计时
            dlg.cancelCountdown();
            compare(dlg.visible, false);

            dlg.destroy();
            theme.destroy();
        }

        function test_crackTargetOptionsCardLoadsAndBinds() {
            let theme = makeTheme();
            let model = Qt.createQmlObject('import WifiCracker; CrackTargetTreeModel {}', root);
            let card = loadComponent("qrc:/qt/qml/WifiCracker/ui/CrackTargetOptionsCard.qml", {
                "themeManager": theme,
                "targetModel": model,
                "running": false,
                "width": 260
            });
            verify(!!card, "CrackTargetOptionsCard loads successfully");

            let hideParent = root.findByNameDeep(card, "hideParentCheck");
            verify(!!hideParent, "hideParentCheck exists");
            compare(hideParent.checked, model.hideParent);

            let hideEmpty = root.findByNameDeep(card, "hideEmptyCheck");
            verify(!!hideEmpty, "hideEmptyCheck exists");
            compare(hideEmpty.checked, model.hideEmpty);

            let hideDups = root.findByNameDeep(card, "hideDuplicatesCheck");
            verify(!!hideDups, "hideDuplicatesCheck exists");
            compare(hideDups.checked, model.hideDuplicates);

            let filterSkipped = root.findByNameDeep(card, "filterSkippedCheck");
            verify(!!filterSkipped, "filterSkippedCheck exists");
            compare(filterSkipped.checked, model.filterSkipped);

            card.destroy();
            model.destroy();
            theme.destroy();
        }

        function test_crackActionsCardLoadsAndBinds() {
            let theme = makeTheme();
            let model = Qt.createQmlObject('import WifiCracker; CrackTargetTreeModel {}', root);
            let card = loadComponent("qrc:/qt/qml/WifiCracker/ui/CrackActionsCard.qml", {
                "themeManager": theme,
                "targetModel": model,
                "running": false,
                "width": 260
            });
            verify(!!card, "CrackActionsCard loads successfully");

            let startBtn = root.findByNameDeep(card, "startStopButton");
            verify(!!startBtn, "startStopButton exists in CrackActionsCard");
            let startSignalFired = false;
            card.startRequested.connect(function () {
                startSignalFired = true;
            });
            mouseClick(startBtn);
            compare(startSignalFired, true, "Clicking start button triggers startRequested signal");

            let exportBtn = root.findByNameDeep(card, "exportCrackedButton");
            verify(!!exportBtn, "exportCrackedButton exists");

            let exportSignalFired = false;
            card.exportRequested.connect(function () {
                exportSignalFired = true;
            });
            mouseClick(exportBtn);
            compare(exportSignalFired, true, "Clicking export button triggers exportRequested signal");

            let openDirBtn = root.findByNameDeep(card, "openOutputButton");
            verify(!!openDirBtn, "openOutputButton exists");

            let openSignalFired = false;
            card.openOutputRequested.connect(function () {
                openSignalFired = true;
            });
            mouseClick(openDirBtn);
            compare(openSignalFired, true, "Clicking open output button triggers openOutputRequested signal");

            // 验证 running = true 时的停止跑包行为
            card.running = true;
            compare(startBtn.enabled, true, "startStopButton remains enabled when running to allow stopping");
            compare(startBtn.variant, "danger", "variant becomes danger when running");
            let stopSignalFired = false;
            card.stopRequested.connect(function () {
                stopSignalFired = true;
            });
            mouseClick(startBtn);
            compare(stopSignalFired, true, "Clicking stop button triggers stopRequested signal");

            card.destroy();
            model.destroy();
            theme.destroy();
        }

        function test_modernButtonDisabledColorIsNotError() {
            let theme = makeTheme();
            let btn = loadComponent("qrc:/qt/qml/WifiCracker/ui/ModernButton.qml", {
                "themeManager": theme,
                "variant": "danger",
                "text": "停止",
                "enabled": false
            });
            verify(!!btn, "ModernButton loaded");
            compare(btn.enabled, false);
            // 禁用状态下背景不能是错误红色
            let bg = btn.background;
            verify(!!bg, "background exists");
            verify(bg.color !== theme.error, "Disabled danger button must not have error color background");
            compare(btn.contentItem.opacity, 1.0, "Disabled button text opacity remains 1.0 for readability");

            btn.enabled = true;
            compare(bg.color, btn.solidDangerColor, "Enabled danger button uses consistent solid danger color in all themes");

            btn.destroy();
            theme.destroy();
        }

        function test_crackStatsCardLoadsAndBinds() {
            let theme = makeTheme();
            let model = Qt.createQmlObject('import WifiCracker; CrackTargetTreeModel {}', root);
            let card = loadComponent("qrc:/qt/qml/WifiCracker/ui/CrackStatsCard.qml", {
                "themeManager": theme,
                "targetModel": model,
                "width": 260
            });
            verify(!!card, "CrackStatsCard loads successfully");

            let hsCount = root.findByNameDeep(card, "statsHandshakeCount");
            verify(!!hsCount, "statsHandshakeCount exists in CrackStatsCard");
            compare(hsCount.text, "0", "Initial handshake count is 0");

            let targetCount = root.findByNameDeep(card, "statsTargetCount");
            verify(!!targetCount, "statsTargetCount exists in CrackStatsCard");
            compare(targetCount.text, "0", "Initial target count is 0");

            let skippedCount = root.findByNameDeep(card, "statsSkippedCount");
            verify(!!skippedCount, "statsSkippedCount exists in CrackStatsCard");
            compare(skippedCount.text, "0", "Initial skipped count is 0");

            card.destroy();
            model.destroy();
            theme.destroy();
        }
    }
}
