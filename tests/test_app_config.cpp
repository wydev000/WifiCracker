#include <QTest>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include "../src/config/AppConfig.h"
#include "../src/utils/PathUtils.h"

#include <filesystem>

using namespace wifitools;

class TestAppConfig : public QObject {
    Q_OBJECT

private slots:
    void testDefaults() {
        AppConfig config;
        // 默认值验证
        QVERIFY(!config.workDir().isEmpty());
        QVERIFY(!config.convertOutput().isEmpty());
        QVERIFY(config.filterSkipped());
        QVERIFY(!config.historyFile().isEmpty());
        QVERIFY(!config.crackedFile().isEmpty());
        QCOMPARE(config.autoAppendRan(), false);
        QVERIFY(config.autoExportCracked());
        QCOMPARE(config.restTimerEnabled(), false);
        QCOMPARE(config.restWorkMinutes(), 30);
        QCOMPARE(config.restRestMinutes(), 5);
        QCOMPARE(config.postCrackAction(), 0);
        QCOMPARE(config.useAccentBorder(), true);
    }

    void testSetters() {
        AppConfig config;
        config.setWorkDir("C:/test/work");
        config.setHashcatTool("C:/tools/hashcat.exe");
        config.setFilterSkipped(false);
        config.setThemeMode(2);
        config.setThemeColor(3);
        config.setFontSizeDelta(1);
        config.setUiScale(1.25);
        config.setUseAccentBorder(false);
        config.setHistoryFile("C:/test/work/ran.hc22000");
        config.setCrackedFile("C:/test/work/cracked.txt");
        config.setAutoAppendRan(false);
        config.setAutoExportCracked(false);
        config.setSideRailCollapsed(true);
        config.setRestTimerEnabled(true);
        config.setRestWorkMinutes(45);
        config.setRestRestMinutes(10);
        config.setPostCrackAction(3);

        QCOMPARE(config.workDir(), QString("C:/test/work"));
        QCOMPARE(config.hashcatTool(), QString("C:/tools/hashcat.exe"));
        QCOMPARE(config.filterSkipped(), false);
        QCOMPARE(config.themeMode(), 2);
        QCOMPARE(config.themeColor(), 3);
        QCOMPARE(config.fontSizeDelta(), 1);
        QCOMPARE(config.uiScale(), 1.25);
        QCOMPARE(config.useAccentBorder(), false);
        QCOMPARE(config.historyFile(), QString("C:/test/work/ran.hc22000"));
        QCOMPARE(config.crackedFile(), QString("C:/test/work/cracked.txt"));
        QCOMPARE(config.autoAppendRan(), false);
        QCOMPARE(config.autoExportCracked(), false);
        QCOMPARE(config.sideRailCollapsed(), true);
        QCOMPARE(config.restTimerEnabled(), true);
        QCOMPARE(config.restWorkMinutes(), 45);
        QCOMPARE(config.restRestMinutes(), 10);
        QCOMPARE(config.postCrackAction(), 3);
    }


    void testChineseDirSegmentRoundtrip() {
        // 回归：PipelineRunner 曾用 const char* 字面量 "转换" 拼接 std::filesystem::path，
        // 源文件 UTF-8 字节被按 ANSI 代码页(GBK)误读 → 产出乱码目录名「杞\uE101崲」。
        // 中文路径段必须经 QString→std::wstring（PathUtils::toPath）构造。
        QTemporaryDir dir;
        const QDir base(dir.path());

        const auto workDir = PathUtils::toPath(dir.path());
        const auto convertedDir = workDir / PathUtils::toPath(QStringLiteral("转换")) /
                                  PathUtils::toPath(QStringLiteral(".converted"));
        std::error_code ec;
        std::filesystem::create_directories(convertedDir, ec);
        QVERIFY2(!ec, "create_directories 应成功");

        // 中文目录名能按「转换」直接找到（乱码目录名在此处必然找不到）
        QVERIFY2(base.exists(QStringLiteral("转换") + QLatin1String("/.converted")),
                 "工作目录下应存在中文名目录 转换/.converted，而不是乱码目录");

        // 路径往返保持 UTF-16「转换」，不再带代码页误转码（分隔符风格不敏感比较）
        QCOMPARE(QFileInfo(PathUtils::toQString(convertedDir)).absoluteFilePath(),
                 QDir::cleanPath(QString(dir.path()) +
                                 QStringLiteral("/转换/.converted")));
    }

    void testSaveLoad() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        AppConfig config;
        config.setWorkDir("C:/test/work");
        config.setFilterSkipped(true);
        config.setThemeMode(1);
        config.setThemeColor(4);
        config.setFontSizeDelta(-1);
        config.setUiScale(0.9);
        config.setUseAccentBorder(false);
        config.setAutoAppendRan(false);
        config.setAutoExportCracked(false);
        config.setSideRailCollapsed(true);
        config.setRestTimerEnabled(true);
        config.setRestWorkMinutes(50);
        config.setRestRestMinutes(15);
        config.setPostCrackAction(2);
        QVariantList entries;
        {
            QVariantMap a;
            a["path"] = QString("C:/dicts/rockyou.txt");
            a["enabled"] = false;
            entries.append(a);
        }
        {
            QVariantMap b;
            b["path"] = QString("C:/dicts/password.txt");
            b["enabled"] = true;
            entries.append(b);
        }
        config.setDictionaryEntries(entries);
        // 在线猜密码字典与跑包页字典互不干扰：各自独立存取
        QVariantList onlineEntries;
        {
            QVariantMap a;
            a["path"] = QString("C:/dicts/online.txt");
            a["enabled"] = false;
            onlineEntries.append(a);
        }
        config.setOnlineDictionaryEntries(onlineEntries);

        QString jsonFile = dir.filePath("app_config.json");
        QVERIFY(config.save(jsonFile));

        // 加载到新实例
        AppConfig loaded;
        QVERIFY(loaded.load(jsonFile));
        QCOMPARE(loaded.workDir(), QString("C:/test/work"));
        QCOMPARE(loaded.filterSkipped(), true);
        QCOMPARE(loaded.themeMode(), 1);
        QCOMPARE(loaded.themeColor(), 4);
        QCOMPARE(loaded.fontSizeDelta(), -1);
        QCOMPARE(loaded.uiScale(), 0.9);
        QCOMPARE(loaded.useAccentBorder(), false);
        QCOMPARE(loaded.autoAppendRan(), false);
        QCOMPARE(loaded.autoExportCracked(), false);
        QCOMPARE(loaded.sideRailCollapsed(), true);
        QCOMPARE(loaded.restTimerEnabled(), true);
        QCOMPARE(loaded.restWorkMinutes(), 50);
        QCOMPARE(loaded.restRestMinutes(), 15);
        QCOMPARE(loaded.postCrackAction(), 2);
        QCOMPARE(loaded.dictionaryEntries().size(), 2);

        QCOMPARE(loaded.dictionaryEntries()[0].toMap()["path"].toString(), QString("C:/dicts/rockyou.txt"));
        QCOMPARE(loaded.dictionaryEntries()[0].toMap()["enabled"].toBool(), false);
        QCOMPARE(loaded.dictionaryEntries()[1].toMap()["enabled"].toBool(), true);
        // 在线字典独立往返：同路径不同勾选也不串
        QCOMPARE(loaded.onlineDictionaryEntries().size(), 1);
        QCOMPARE(loaded.onlineDictionaryEntries()[0].toMap()["path"].toString(), QString("C:/dicts/online.txt"));
        QCOMPARE(loaded.onlineDictionaryEntries()[0].toMap()["enabled"].toBool(), false);

        // 路径不持久化：加载后一律按工作目录动态派生
        QCOMPARE(loaded.historyFile(), QString("C:/test/work/跑过的/ran.hc22000"));
        QCOMPARE(loaded.crackedFile(), QString("C:/test/work/跑过的/cracked.txt"));
        QCOMPARE(loaded.convertOutput(), QString("C:/test/work/转换/HB.hc22000"));
        QCOMPARE(loaded.potfilePath(), QString("C:/test/work/输出/hashcat.potfile"));
        QCOMPARE(loaded.outFile(), QString("C:/test/work/输出/password.txt"));

        // 配置 JSON 只含工作目录路径，不含任何其他路径键（绝对路径不入配置）
        QFile f(jsonFile);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString jsonText = QString::fromUtf8(f.readAll());
        for (const QString& key : {QStringLiteral("convertOutput"),
                                   QStringLiteral("hashcatTool"),
                                   QStringLiteral("hcxTool"),
                                   QStringLiteral("dictListFile"),
                                   QStringLiteral("potfilePath"),
                                   QStringLiteral("historyFile"),
                                   QStringLiteral("crackedFile"),
                                   QStringLiteral("outFile")})
            QVERIFY2(!jsonText.contains(QStringLiteral("\"") + key + QStringLiteral("\"")),
                     qPrintable(QStringLiteral("配置中不应出现路径键: ") + key));
    }

    void testHashcatParamsPersist() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        AppConfig config;
        QVariantMap params;
        params["mode"] = 22000;
        params["attackMode"] = QVariant(3);
        params["workload"] = QVariant(2);
        params["devices"] = QString("1,2");
        params["force"] = QVariant(false);
        params["status"] = QVariant(true);
        params["mask"] = QString("?d?d?d?d");
        params["extraArgs"] = QString("--opencl-device-types 1");
        config.setHashcatParams(params);

        QString jsonFile = dir.filePath("app_config.json");
        QVERIFY(config.save(jsonFile));

        AppConfig loaded;
        QVERIFY(loaded.load(jsonFile));
        const auto loadedParams = loaded.hashcatParams();
        QCOMPARE(loadedParams.value("mode").toInt(), 22000);
        QCOMPARE(loadedParams.value("attackMode").toInt(), 3);
        QCOMPARE(loadedParams.value("workload").toInt(), 2);
        QCOMPARE(loadedParams.value("devices").toString(), QString("1,2"));
        QCOMPARE(loadedParams.value("force").toBool(), false);
        QCOMPARE(loadedParams.value("status").toBool(), true);
        QCOMPARE(loadedParams.value("mask").toString(), QString("?d?d?d?d"));
        QCOMPARE(loadedParams.value("extraArgs").toString(),
                 QString("--opencl-device-types 1"));
    }

    void testToolParamsPersist() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        AppConfig config;
        config.setHideEmpty(false);
        config.setHideDuplicates(false);

        QVariantMap dictParams;
        dictParams["tabIndex"] = 1;
        QVariantMap dedup;
        dedup["autoToUtf8"] = false;
        dedup["outDir"] = QString("D:/out");
        dictParams["dedup"] = dedup;
        QVariantMap split;
        split["size"] = 500;
        split["count"] = 8;
        dictParams["split"] = split;
        config.setDictToolParams(dictParams);

        QVariantMap pktParams;
        pktParams["tabIndex"] = 1;
        QVariantMap conv;
        conv["outDir"] = QString("D:/convert_out");
        conv["targetChecked"] = QVariantList{true, false, true, false, false};
        pktParams["convert"] = conv;
        QVariantMap filt;
        filt["outDir"] = QString("D:/filter_out");
        filt["bssid"] = QString("11:22:33:44:55:66");
        filt["minRssiEnabled"] = true;
        filt["minRssi"] = -65;
        filt["hideParent"] = true;
        filt["hideEmpty"] = true;
        pktParams["filter"] = filt;
        config.setPacketToolParams(pktParams);

        QVariantMap guessParams;
        guessParams["connectTimeoutSec"] = 25;
        guessParams["maxRetryCount"] = 5;
        guessParams["loopOrder"] = 1;
        guessParams["stopOnFirstSuccess"] = true;
        guessParams["rememberAndConnect"] = false;
        guessParams["checkedInterfaces"] = QStringList{"WLAN 2", "WLAN 3"};
        config.setOnlineGuessParams(guessParams);

        const QString jsonFile = dir.filePath("app_config.json");
        QVERIFY(config.save(jsonFile));

        AppConfig loaded;
        QVERIFY(loaded.load(jsonFile));
        QCOMPARE(loaded.hideEmpty(), false);
        QCOMPARE(loaded.hideDuplicates(), false);

        QCOMPARE(loaded.dictToolParams().value("tabIndex").toInt(), 1);
        const auto loadedDedup = loaded.dictToolParams().value("dedup").toMap();
        QCOMPARE(loadedDedup.value("autoToUtf8").toBool(), false);
        QCOMPARE(loadedDedup.value("outDir").toString(), QString("D:/out"));
        const auto loadedSplit = loaded.dictToolParams().value("split").toMap();
        QCOMPARE(loadedSplit.value("size").toInt(), 500);
        QCOMPARE(loadedSplit.value("count").toInt(), 8);

        QCOMPARE(loaded.packetToolParams().value("tabIndex").toInt(), 1);
        const auto loadedConv = loaded.packetToolParams().value("convert").toMap();
        QCOMPARE(loadedConv.value("outDir").toString(), QString("D:/convert_out"));
        const auto loadedTargetChecked = loadedConv.value("targetChecked").toList();
        QCOMPARE(loadedTargetChecked.size(), 5);
        QCOMPARE(loadedTargetChecked[0].toBool(), true);
        QCOMPARE(loadedTargetChecked[1].toBool(), false);
        const auto loadedFilt = loaded.packetToolParams().value("filter").toMap();
        QCOMPARE(loadedFilt.value("outDir").toString(), QString("D:/filter_out"));
        QCOMPARE(loadedFilt.value("bssid").toString(), QString("11:22:33:44:55:66"));
        QCOMPARE(loadedFilt.value("minRssiEnabled").toBool(), true);
        QCOMPARE(loadedFilt.value("minRssi").toInt(), -65);
        QCOMPARE(loadedFilt.value("hideParent").toBool(), true);
        QCOMPARE(loadedFilt.value("hideEmpty").toBool(), true);

        QCOMPARE(loaded.onlineGuessParams().value("connectTimeoutSec").toInt(), 25);
        QCOMPARE(loaded.onlineGuessParams().value("maxRetryCount").toInt(), 5);
        QCOMPARE(loaded.onlineGuessParams().value("loopOrder").toInt(), 1);
        QCOMPARE(loaded.onlineGuessParams().value("stopOnFirstSuccess").toBool(), true);
        QCOMPARE(loaded.onlineGuessParams().value("rememberAndConnect").toBool(), false);
        QCOMPARE(loaded.onlineGuessParams().value("checkedInterfaces").toStringList(),
                 (QStringList{"WLAN 2", "WLAN 3"}));
    }

    /// v1 配置（无 schemaVersion，hashcatParams 带旧默认值）升级到 v2。
    /// 旧默认 blockSize=1024 会让 hashcat 开跑前先建 1GB 缓存（2GB 字典跑
    /// 100s 仍未开跑），statusTimer=3 则让状态刷新过密，两者都必须换成新默认。
    void testMigratesV1HashcatDefaults() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString jsonFile = dir.filePath("app_config.json");

        // 手写一份 v1 配置：没有 schemaVersion 字段 = v1
        QVariantMap v1;
        v1["mode"] = QVariant(22000);
        v1["blockSize"] = QVariant(1024);   // 旧默认
        v1["statusTimer"] = QVariant(3);    // 旧默认
        v1["workload"] = QVariant(2);       // 用户自己改的，必须原样保留
        {
            QFile f(jsonFile);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QJsonObject o;
            o["workDir"] = dir.path();
            o["hashcatParams"] = QJsonObject::fromVariantMap(v1);
            f.write(QJsonDocument(o).toJson());
        }

        AppConfig loaded;
        QVERIFY(loaded.load(jsonFile));
        const auto p = loaded.hashcatParams();
        QCOMPARE(p.value("blockSize").toInt(), 32);
        QCOMPARE(p.value("statusTimer").toInt(), 10);
        QCOMPARE(p.value("workload").toInt(), 2);   // 非旧默认值 → 不动
        QCOMPARE(p.value("mode").toInt(), 22000);

        // 存盘后应写成 v2
        QVERIFY(loaded.save(jsonFile));
        QFile f(jsonFile);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        QCOMPARE(o.value("schemaVersion").toInt(), 2);
    }

    /// 迁移只在 v1→v2 发生一次：v2 里的 32/10 是新默认，不该被再次当成旧默认改掉。
    /// 特别地 blockSize=32 绝不能被升回 1024。
    void testDoesNotRemigrateV2() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString jsonFile = dir.filePath("app_config.json");

        AppConfig config;
        QVariantMap p;
        p["blockSize"] = 32;
        p["statusTimer"] = 10;
        config.setHashcatParams(p);
        QVERIFY(config.save(jsonFile));

        AppConfig reloaded;
        QVERIFY(reloaded.load(jsonFile));
        QCOMPARE(reloaded.hashcatParams().value("blockSize").toInt(), 32);
        QCOMPARE(reloaded.hashcatParams().value("statusTimer").toInt(), 10);
    }

    /// 用户主动把 blockSize 设成 1024（非旧默认语义）时，v1 迁移不得动它。
    void testMigrationKeepsNonLegacyValues() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString jsonFile = dir.filePath("app_config.json");

        QVariantMap v1;
        v1["blockSize"] = QVariant(256);    // 用户自己选的，不是旧默认
        v1["statusTimer"] = QVariant(30);   // 同上
        {
            QFile f(jsonFile);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QJsonObject o;
            o["workDir"] = dir.path();
            o["hashcatParams"] = QJsonObject::fromVariantMap(v1);
            f.write(QJsonDocument(o).toJson());
        }

        AppConfig loaded;
        QVERIFY(loaded.load(jsonFile));
        QCOMPARE(loaded.hashcatParams().value("blockSize").toInt(), 256);
        QCOMPARE(loaded.hashcatParams().value("statusTimer").toInt(), 30);
    }

    void testLastDialogDirsPersist() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        AppConfig config;
        QVERIFY(config.lastDialogDir("handshake").isEmpty());
        config.setLastDialogDir("handshake", "file:///C:/captures/抓到");
        config.setLastDialogDir("dict", "file:///C:/dicts/rockyou.txt");
        QVERIFY(config.lastDialogDir("handshake").contains("C:/captures"));
        config.setLastDialogDir("handshake", "");
        QVERIFY(config.lastDialogDir("handshake").isEmpty());

        QString jsonFile = dir.filePath("app_config.json");
        QVERIFY(config.save(jsonFile));

        AppConfig loaded;
        QVERIFY(loaded.load(jsonFile));
        QCOMPARE(loaded.lastDialogDir("dict"), QString("file:///C:/dicts/rockyou.txt"));
        QVERIFY(loaded.lastDialogDir("handshake").isEmpty());
    }

    void testLoadMissingFile() {
        AppConfig config;
        // 不存在的文件 → load 返回 false，保留默认值
        QVERIFY(!config.load("C:/nonexistent/app_config.json"));
        QVERIFY(!config.workDir().isEmpty());
    }

    void testResetDefaults() {
        AppConfig config;
        config.setWorkDir("C:/custom");
        config.resetDefaults();
        // 重置后应恢复默认
        QVERIFY(!config.workDir().isEmpty());
        QVERIFY(config.filterSkipped());
    }

    void testDefaultDirStructure() {
        AppConfig config;
        config.resetDefaults();
        // 新目录结构：转换 / 输出 / 跑过，均相对工作目录
        QVERIFY(config.convertOutput().endsWith("/转换/HB.hc22000"));
        QVERIFY(config.potfilePath().endsWith("/输出/hashcat.potfile"));
        QVERIFY(config.outFile().endsWith("/输出/password.txt"));
        QVERIFY(config.historyFile().endsWith("/跑过的/ran.hc22000"));
        QVERIFY(config.crackedFile().endsWith("/跑过的/cracked.txt"));
        QCOMPARE(config.outputDir(), config.outFile().left(config.outFile().lastIndexOf('/')));
    }

    void testWorkDirCascade() {
        AppConfig config;
        config.setWorkDir("C:/custom");
        QVERIFY(config.convertOutput().startsWith("C:/custom/转换/"));
        QVERIFY(config.potfilePath().startsWith("C:/custom/输出/"));
        QVERIFY(config.outFile().startsWith("C:/custom/输出/"));
        QVERIFY(config.historyFile().startsWith("C:/custom/跑过"));
        QVERIFY(config.crackedFile().startsWith("C:/custom/跑过"));
    }

    void testOnlineDerivedPaths() {
        AppConfig config;
        config.setWorkDir("C:/custom");
        QCOMPARE(config.onlinePasswordFile(), QString("C:/custom/跑过的/online_passwords.json"));
        QCOMPARE(config.onlineAttemptedFile(), QString("C:/custom/跑过的/online_attempted.json"));
        QCOMPARE(config.onlineProgressFile(), QString("C:/custom/在线猜密码/进度.json"));
        QCOMPARE(config.onlineResultFile(), QString("C:/custom/在线猜密码/已猜中.txt"));
    }

    void testOldConfigWithoutOnlineKeysStillLoads() {
        // 旧配置（无在线三键、在线键不进 JSON）：load 后在线路径照样由 workDir 派生
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString jsonFile = dir.filePath("app_config.json");
        {
            QFile f(jsonFile);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QJsonObject o;
            o["workDir"] = QString("C:/old/work");
            f.write(QJsonDocument(o).toJson());
        }
        AppConfig loaded;
        QVERIFY(loaded.load(jsonFile));
        QCOMPARE(loaded.onlinePasswordFile(),
                 QString("C:/old/work/跑过的/online_passwords.json"));
        QCOMPARE(loaded.onlineAttemptedFile(),
                 QString("C:/old/work/跑过的/online_attempted.json"));
        QCOMPARE(loaded.onlineProgressFile(),
                 QString("C:/old/work/在线猜密码/进度.json"));
        QCOMPARE(loaded.onlineResultFile(),
                 QString("C:/old/work/在线猜密码/已猜中.txt"));
    }

    void testFromFileUrl() {
        AppConfig config;
        // file:// URL → 本地路径
        QCOMPARE(config.fromFileUrl("file:///C:/a/b.txt"), QString("C:/a/b.txt"));
        QCOMPARE(config.fromFileUrl("file:///C:/a/%E4%B8%AD.txt"),
                 QString::fromUtf8("C:/a/中.txt"));
        // 已是本地路径（含反斜杠）→ 规范化原样返回
        QCOMPARE(config.fromFileUrl("C:\\a\\b.txt"), QString("C:/a/b.txt"));
        QCOMPARE(config.fromFileUrl("C:/a/b.txt"), QString("C:/a/b.txt"));
        QCOMPARE(config.fromFileUrl("  "), QString());
    }

    void testDirFromUrlAndHelpers() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString dirPath = QDir::fromNativeSeparators(tempDir.path());
        const QString filePath = dirPath + QStringLiteral("/my_dict.txt");

        QFile f(filePath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("test");
        f.close();

        AppConfig config;
        // 1. 拖入目录 URL 或路径 → 返回该目录
        const QString dirUrl = QUrl::fromLocalFile(dirPath).toString();
        QCOMPARE(config.dirFromUrl(dirUrl), dirPath);
        QCOMPARE(config.dirFromUrl(dirPath), dirPath);
        QCOMPARE(config.isFileUrl(dirUrl), false);

        // 2. 拖入文件 URL 或路径 → 返回所在父目录
        const QString fileUrl = QUrl::fromLocalFile(filePath).toString();
        QCOMPARE(config.dirFromUrl(fileUrl), dirPath);
        QCOMPARE(config.dirFromUrl(filePath), dirPath);
        QCOMPARE(config.fileNameFromUrl(fileUrl), QStringLiteral("my_dict.txt"));
        QCOMPARE(config.fileNameFromUrl(filePath), QStringLiteral("my_dict.txt"));
        QCOMPARE(config.isFileUrl(fileUrl), true);
        QCOMPARE(config.isFileUrl(filePath), true);

        // 3. 不存在的路径但有扩展名 → 返回所在父目录
        const QString missingFile = dirPath + QStringLiteral("/not_exist.txt");
        QCOMPARE(config.dirFromUrl(missingFile), dirPath);
        QCOMPARE(config.fileNameFromUrl(missingFile), QStringLiteral("not_exist.txt"));
        QCOMPARE(config.isFileUrl(missingFile), false);

        // 4. 空输入
        QCOMPARE(config.dirFromUrl(""), QString());
        QCOMPARE(config.fileNameFromUrl(""), QString());
        QCOMPARE(config.isFileUrl(""), false);
    }

    void testEnsureOutputDir() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        AppConfig config;
        config.setOutFile(dir.filePath("sub/password.txt"));
        const QString outDir = config.ensureOutputDir();
        QCOMPARE(QDir::cleanPath(outDir),
                 QDir::cleanPath(dir.filePath("sub")));
        QVERIFY(QDir(outDir).exists());
    }
};

QTEST_MAIN(TestAppConfig)
#include "test_app_config.moc"