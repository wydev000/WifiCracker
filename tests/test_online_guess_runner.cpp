// OnlineGuessRunner 测试（对标 NeTools ConnectPlanner::run/try_network）
//
// netsh 经 OnlineNetshOps 注入 Fake：connect 行为可编程（第 N 次成功/永不成功），
// 不碰真实网卡。后台线程 + QSignalSpy + QTRY_COMPARE 等 finished。

#include "../src/online/OnlineGuessRunner.h"

#include <QtTest/QtTest>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <map>
#include <mutex>
#include <thread>

using namespace wifitools;

namespace {

QString mkFile(const QTemporaryDir& dir, const QString& rel, const QString& content)
{
    const QString full = dir.path() + QLatin1Char('/') + rel;
    QDir().mkpath(QFileInfo(full).absolutePath());
    QFile f(full);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return {};
    f.write(content.toUtf8());
    f.close();
    return full;
}

std::filesystem::path toFsPath(const QString& s)
{
    return std::filesystem::path(s.toStdWString());
}

/// 可编程 Fake netsh：connect 记录 (password, ssid) 顺序，第 succeedAt 次调用成功。
struct FakeNetsh {
    std::mutex mutex;
    std::map<QString, QString> connected; // iface -> ssid
    QStringList order;                    // "password\x1Fssid"
    std::atomic<int> connectCalls{0};
    int succeedAt = -1; // 1-based；-1 = 永不成功

    int calls() const { return connectCalls.load(); }

    OnlineNetshOps makeOps()
    {
        OnlineNetshOps ops;
        ops.disconnect = [this](const QString& iface) -> NetshResult {
            std::lock_guard<std::mutex> lk(mutex);
            connected.erase(iface);
            NetshResult r;
            r.ok = true;
            r.exitCode = 0;
            return r;
        };
        ops.deleteProfile = [](const QString&, const QString&) -> NetshResult {
            NetshResult r;
            r.ok = true;
            r.exitCode = 0;
            return r;
        };
        ops.writeProfile = [](const std::filesystem::path&, const std::string&, const std::string&,
                              const std::optional<std::string>&, const std::string&,
                              const std::string&) -> bool { return true; };
        ops.addProfile = [](const QString&, const QString&) -> NetshResult {
            NetshResult r;
            r.ok = true;
            r.exitCode = 0;
            return r;
        };
        ops.connect = [this](const QString& ssid, const QString& iface) -> NetshResult {
            const int calls = ++connectCalls; // atomic：runner 线程写、主线程读无竞争
            std::lock_guard<std::mutex> lk(mutex);
            NetshResult r;
            r.ok = true;
            r.exitCode = 0;
            if (calls == succeedAt)
                connected[iface] = ssid;
            return r;
        };
        ops.showInterfaces = [this](const QString& iface) -> NetshResult {
            std::lock_guard<std::mutex> lk(mutex);
            NetshResult r;
            r.ok = true;
            r.exitCode = 0;
            const auto it = connected.find(iface);
            QString text = QStringLiteral("    Name                   : %1\n").arg(iface);
            if (it != connected.end()) {
                text += QStringLiteral("    State                  : connected\n"
                                       "    SSID                   : %1\n")
                            .arg(it->second);
            } else {
                text += QStringLiteral("    State                  : disconnected\n");
            }
            r.stdoutText = text;
            return r;
        };
        return ops;
    }

    // connect 包装：额外记录密码顺序（Runner 的 ops.connect 只有 ssid+iface，
    // 密码顺序改由 Fake 的“第几次调用”反推——调用方按已知顺序断言）。
};

OnlineGuessConfig baseConfig(const QTemporaryDir& dir, const QString& dictContent)
{
    OnlineGuessConfig cfg;
    cfg.interfaces.push_back(OnlineGuessNic{"WLAN", "Test Adapter"});
    cfg.targets.push_back(OnlineGuessTarget{"TestNet", "WPA2-Personal", "AES"});
    const QString dict = mkFile(dir, QStringLiteral("dict/a.txt"), dictContent);
    cfg.dictPaths.push_back(toFsPath(dict));
    cfg.passwordFile = toFsPath(dir.path() + QStringLiteral("/pw.json"));
    cfg.attemptedFile = toFsPath(dir.path() + QStringLiteral("/att.json"));
    cfg.tempDir = toFsPath(dir.path() + QStringLiteral("/temp"));
    cfg.connectTimeoutSec = 2;
    cfg.disconnectTimeoutSec = 1;
    cfg.connectPollMs = 10;
    cfg.disconnectPollMs = 10;
    return cfg;
}

QStringList logTexts(QSignalSpy& spy)
{
    QStringList out;
    for (const auto& args : spy)
        out << args.at(0).toString();
    return out;
}

} // namespace

class TestOnlineGuessRunner : public QObject
{
    Q_OBJECT

private slots:
    void formatEtaChinese()
    {
        QCOMPARE(OnlineGuessRunner::formatEta(0), QStringLiteral("约 0 秒"));
        QCOMPARE(OnlineGuessRunner::formatEta(45), QStringLiteral("约 45 秒"));
        QCOMPARE(OnlineGuessRunner::formatEta(125), QStringLiteral("约 2 分 5 秒"));
        QCOMPARE(OnlineGuessRunner::formatEta(3725), QStringLiteral("约 1 小时 2 分"));
    }

    void connectedStates()
    {
        QVERIFY(OnlineGuessRunner::isConnectedState("connected"));
        QVERIFY(OnlineGuessRunner::isConnectedState("已连接"));
        QVERIFY(OnlineGuessRunner::isConnectedState("已連線"));
        QVERIFY(!OnlineGuessRunner::isConnectedState("disconnected"));
        QVERIFY(!OnlineGuessRunner::isConnectedState(""));
    }

    void rejectsEmptyConfig()
    {
        OnlineGuessRunner runner;
        QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
        OnlineGuessConfig cfg; // 全空
        runner.setConfig(cfg);
        runner.start();
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 5000);
        QCOMPARE(finishedSpy.at(0).at(0).toInt(), 1);
    }

    void rejectsEmptyDictWithoutSaved()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        OnlineGuessRunner runner;
        FakeNetsh fake;
        runner.setNetshOps(fake.makeOps());
        OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral(""));
        QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
        QSignalSpy logSpy(&runner, &OnlineGuessRunner::logMessage);
        runner.setConfig(cfg);
        runner.start();
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 10000);
        QCOMPARE(finishedSpy.at(0).at(0).toInt(), 1);
        QVERIFY(logTexts(logSpy).join(QLatin1Char('\n')).contains(QStringLiteral("没有可用密码")));
    }

    void savedPasswordGoesFirstAndDedups()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // passwordFile 预置已存密码；字典首行与已存相同（应去重只试一次）
        const QString pwFile = dir.path() + QStringLiteral("/pw.json");
        {
            QFile f(pwFile);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("{\"TestNet\": \"savedpw\"}");
            f.close();
        }
        OnlineGuessRunner runner;
        FakeNetsh fake;
        fake.succeedAt = 2; // 第二次 connect 成功 → 第一次是 savedpw 去重后的 d1？
        runner.setNetshOps(fake.makeOps());
        OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral("savedpw\nd1\n"));
        QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
        QSignalSpy crackedSpy(&runner, &OnlineGuessRunner::networkCracked);
        runner.setConfig(cfg);
        runner.start();
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 15000);
        QCOMPARE(finishedSpy.at(0).at(0).toInt(), 0);
        // connect 两次：savedpw 置顶先试，字典去重后只剩 d1 且第二次成功
        QCOMPARE(fake.calls(), 2);
        QCOMPARE(crackedSpy.count(), 1);
        QCOMPARE(crackedSpy.at(0).at(0).toString(), QStringLiteral("TestNet"));
        QCOMPARE(crackedSpy.at(0).at(1).toString(), QStringLiteral("d1"));
    }

    void stopOnFirstSuccessEndsTask()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        OnlineGuessRunner runner;
        FakeNetsh fake;
        fake.succeedAt = 1;
        runner.setNetshOps(fake.makeOps());
        OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral("good\nother\n"));
        cfg.stopOnFirstSuccess = true;
        QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
        runner.setConfig(cfg);
        runner.start();
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 15000);
        QCOMPARE(finishedSpy.at(0).at(0).toInt(), 0);
        QCOMPARE(fake.calls(), 1); // 首个成功即结束，不试 other
    }

    void passwordOuterSweepsAllTargetsPerPassword()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        OnlineGuessRunner runner;
        // 记录每次 connect 的 ssid 顺序
        QStringList ssidOrder;
        FakeNetsh fake;
        OnlineNetshOps ops = fake.makeOps();
        ops.connect = [&fake, &ssidOrder](const QString& ssid,
                                          const QString& iface) -> NetshResult {
            std::lock_guard<std::mutex> lk(fake.mutex);
            ++fake.connectCalls;
            ssidOrder << ssid;
            NetshResult r;
            r.ok = true;
            r.exitCode = 0;
            return r; // 永不成功 → 跑完所有组合
        };
        ops.showInterfaces = [&fake](const QString& iface) -> NetshResult {
            Q_UNUSED(iface);
            NetshResult r;
            r.ok = true;
            r.exitCode = 0;
            r.stdoutText = QStringLiteral("    Name                   : WLAN\n"
                                          "    State                  : disconnected\n");
            return r;
        };
        runner.setNetshOps(ops);
        OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral("p1\np2\n"));
        cfg.targets.push_back(OnlineGuessTarget{"SecondNet", "WPA2-Personal", "AES"});
        cfg.loopOrder = QStringLiteral("passwordOuter");
        cfg.stopOnFirstSuccess = false;
        QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
        runner.setConfig(cfg);
        runner.start();
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000);
        QCOMPARE(finishedSpy.at(0).at(0).toInt(), 0);
        QCOMPARE(fake.calls(), 4);
        // 密码在外：p1 扫完两网 → p2 扫完两网
        QCOMPARE(ssidOrder,
                 QStringList({QStringLiteral("TestNet"), QStringLiteral("SecondNet"),
                              QStringLiteral("TestNet"), QStringLiteral("SecondNet")}));
    }

    void wifiOuterFinishesOneTargetBeforeNext()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        OnlineGuessRunner runner;
        QStringList ssidOrder;
        FakeNetsh fake;
        OnlineNetshOps ops = fake.makeOps();
        ops.connect = [&fake, &ssidOrder](const QString& ssid,
                                          const QString& iface) -> NetshResult {
            std::lock_guard<std::mutex> lk(fake.mutex);
            ++fake.connectCalls;
            ssidOrder << ssid;
            NetshResult r;
            r.ok = true;
            r.exitCode = 0;
            return r;
        };
        ops.showInterfaces = [](const QString&) -> NetshResult {
            NetshResult r;
            r.ok = true;
            r.exitCode = 0;
            r.stdoutText = QStringLiteral("    Name                   : WLAN\n"
                                          "    State                  : disconnected\n");
            return r;
        };
        runner.setNetshOps(ops);
        OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral("p1\np2\n"));
        cfg.targets.push_back(OnlineGuessTarget{"SecondNet", "WPA2-Personal", "AES"});
        cfg.loopOrder = QStringLiteral("wifiOuter");
        cfg.stopOnFirstSuccess = false;
        QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
        runner.setConfig(cfg);
        runner.start();
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000);
        QCOMPARE(finishedSpy.at(0).at(0).toInt(), 0);
        QCOMPARE(fake.calls(), 4);
        // WiFi 在外：TestNet 跑完两密码 → SecondNet 跑完两密码
        QCOMPARE(ssidOrder,
                 QStringList({QStringLiteral("TestNet"), QStringLiteral("TestNet"),
                              QStringLiteral("SecondNet"), QStringLiteral("SecondNet")}));
    }

    void crackedTargetSkippedLater()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        OnlineGuessRunner runner;
        QStringList ssidOrder;
        FakeNetsh fake;
        OnlineNetshOps ops = fake.makeOps();
        // good 让 TestNet 成功、SecondNet 失败：按 (ssid,密码) 决定
        ops.connect = [&fake, &ssidOrder](const QString& ssid,
                                          const QString& iface) -> NetshResult {
            std::lock_guard<std::mutex> lk(fake.mutex);
            ++fake.connectCalls;
            ssidOrder << ssid;
            NetshResult r;
            r.ok = true;
            r.exitCode = 0;
            if (ssid == QStringLiteral("TestNet"))
                fake.connected[iface] = ssid;
            return r;
        };
        runner.setNetshOps(ops);
        OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral("good\nother\n"));
        cfg.targets.push_back(OnlineGuessTarget{"SecondNet", "WPA2-Personal", "AES"});
        cfg.loopOrder = QStringLiteral("passwordOuter");
        cfg.stopOnFirstSuccess = false;
        QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
        QSignalSpy logSpy(&runner, &OnlineGuessRunner::logMessage);
        runner.setConfig(cfg);
        runner.start();
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000);
        QCOMPARE(finishedSpy.at(0).at(0).toInt(), 0);
        // good 轮：TestNet 成功；other 轮：TestNet 已破解跳过，只试 SecondNet
        QCOMPARE(ssidOrder,
                 QStringList({QStringLiteral("TestNet"), QStringLiteral("SecondNet"),
                              QStringLiteral("SecondNet")}));
        QVERIFY(logTexts(logSpy).join(QLatin1Char('\n')).contains(QStringLiteral("已破解，跳过")));
    }

    void attemptedFileDedupsAcrossRuns()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString attFile = dir.path() + QStringLiteral("/att.json");
        // 第一轮：p1 失败 → 落盘
        {
            OnlineGuessRunner runner;
            FakeNetsh fake;
            runner.setNetshOps(fake.makeOps());
            OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral("p1\n"));
            cfg.attemptedFile = toFsPath(attFile);
            QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
            runner.setConfig(cfg);
            runner.start();
            QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 15000);
            QCOMPARE(finishedSpy.at(0).at(0).toInt(), 0);
            QCOMPARE(fake.calls(), 1);
        }
        // 第二轮：同 attemptedFile，p1 应跳过，只试 p2
        {
            OnlineGuessRunner runner;
            FakeNetsh fake;
            runner.setNetshOps(fake.makeOps());
            OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral("p1\np2\n"));
            cfg.attemptedFile = toFsPath(attFile);
            QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
            QSignalSpy logSpy(&runner, &OnlineGuessRunner::logMessage);
            runner.setConfig(cfg);
            runner.start();
            QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 15000);
            QCOMPARE(finishedSpy.at(0).at(0).toInt(), 0);
            QCOMPARE(fake.calls(), 1); // 只有 p2 真连
            QVERIFY(
                logTexts(logSpy).join(QLatin1Char('\n')).contains(QStringLiteral("已尝试过，跳过")));
        }
    }

    void openNetworkSingleAttempt()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        OnlineGuessRunner runner;
        FakeNetsh fake;
        fake.succeedAt = 1;
        runner.setNetshOps(fake.makeOps());
        OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral("p1\np2\n"));
        cfg.targets.clear();
        cfg.targets.push_back(OnlineGuessTarget{"OpenNet", "Open", ""});
        QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
        QSignalSpy attemptSpy(&runner, &OnlineGuessRunner::attemptFinished);
        QSignalSpy crackedSpy(&runner, &OnlineGuessRunner::networkCracked);
        runner.setConfig(cfg);
        runner.start();
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 15000);
        QCOMPARE(finishedSpy.at(0).at(0).toInt(), 0);
        QCOMPARE(fake.calls(), 1); // 开放网络单次尝试，不吃字典
        QCOMPARE(attemptSpy.count(), 1);
        QCOMPARE(crackedSpy.count(), 1); // 成功但不写 passwordFile（open 无密码）
    }

    void cancelInterruptsRun()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        OnlineGuessRunner runner;
        FakeNetsh fake; // 永不成功
        runner.setNetshOps(fake.makeOps());
        OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral("p1\np2\np3\np4\np5\n"));
        cfg.connectTimeoutSec = 30; // 单次很长，靠 cancel 中断
        QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
        QSignalSpy logSpy(&runner, &OnlineGuessRunner::logMessage);
        runner.setConfig(cfg);
        runner.start();
        std::thread canceller([&runner] {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            runner.cancel();
        });
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 15000);
        canceller.join();
        QCOMPARE(finishedSpy.at(0).at(0).toInt(), 1);
        QVERIFY(logTexts(logSpy).join(QLatin1Char('\n')).contains(QStringLiteral("任务已取消")));
        QVERIFY(fake.calls() < 5); // 没跑完
    }

    void statusKeysCompleteAndProgressMonotonic()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        OnlineGuessRunner runner;
        FakeNetsh fake;
        runner.setNetshOps(fake.makeOps());
        OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral("p1\np2\np3\n"));
        cfg.stopOnFirstSuccess = false;
        QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
        QSignalSpy statusSpy(&runner, &OnlineGuessRunner::guessStatusChanged);
        runner.setConfig(cfg);
        runner.start();
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000);
        QVERIFY(statusSpy.count() > 0);
        int lastProgress = -1;
        for (const auto& args : statusSpy) {
            const QVariantMap m = args.at(0).toMap();
            for (const char* key : {"dict", "speed", "progress", "progressText", "cracked",
                                    "total", "status", "eta"})
                QVERIFY2(m.contains(QString::fromLatin1(key)), key);
            const int p = m.value(QStringLiteral("progress")).toInt();
            QVERIFY(p >= lastProgress); // 单调不减
            lastProgress = p;
        }
    }

    void logLinesAvoidSuccessSubstringOnFailure()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        OnlineGuessRunner runner;
        FakeNetsh fake; // 永不成功
        runner.setNetshOps(fake.makeOps());
        OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral("p1\n"));
        cfg.stopOnFirstSuccess = false;
        QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
        QSignalSpy logSpy(&runner, &OnlineGuessRunner::logMessage);
        runner.setConfig(cfg);
        runner.start();
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 15000);
        // 失败收尾行不得含"成功"子串（会被判绿染色）
        const QString all = logTexts(logSpy).join(QLatin1Char('\n'));
        QVERIFY(all.contains(QStringLiteral("均连接失败")));
        QVERIFY(!all.contains(QStringLiteral("均未连接成功")));
    }

    void pauseStopsBetweenCombosAndResumes()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        OnlineGuessRunner runner;
        FakeNetsh fake; // 永不成功
        runner.setNetshOps(fake.makeOps());
        OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral("p1\np2\np3\np4\np5\n"));
        // 单次 2s（base 默认）：够长到“暂停时 in-flight 还在跑”，又够短到全程约 10s 能跑完
        cfg.connectPollMs = 10;
        cfg.disconnectPollMs = 10;
        QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
        QSignalSpy pausedSpy(&runner, &OnlineGuessRunner::pausedChanged);
        runner.setConfig(cfg);
        runner.start();
        // 等第一轮 connect 进场后再暂停（避免停在字典读取阶段）
        QTRY_VERIFY_WITH_TIMEOUT(fake.calls() >= 1, 15000);
        runner.setPaused(true);
        QTRY_COMPARE_WITH_TIMEOUT(pausedSpy.count(), 1, 5000);
        QCOMPARE(pausedSpy.at(0).at(0).toBool(), true);
        QVERIFY(runner.isPaused());
        const int callsAtPause = fake.calls();
        // 暂停期间：in-flight 那次走完后不再发起新组合（只允许多 1 次收尾）
        QTest::qWait(400);
        QVERIFY(fake.calls() <= callsAtPause + 1);
        QCOMPARE(finishedSpy.count(), 0); // 暂停不是结束
        runner.setPaused(false);
        QTRY_COMPARE_WITH_TIMEOUT(pausedSpy.count(), 2, 5000);
        QCOMPARE(pausedSpy.at(1).at(0).toBool(), false);
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 60000);
        QCOMPARE(finishedSpy.at(0).at(0).toInt(), 0); // 恢复后跑完
        QCOMPARE(fake.calls(), 5);
    }

    void progressResumesFromSavedPosition()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString progFile = dir.path() + QStringLiteral("/prog.json");
        // 第一轮：3 密码全失败 → 进度落盘（doneCombos=3）
        {
            OnlineGuessRunner runner;
            FakeNetsh fake;
            runner.setNetshOps(fake.makeOps());
            OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral("p1\np2\np3\n"));
            cfg.progressFile = toFsPath(progFile);
            QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
            runner.setConfig(cfg);
            runner.start();
            QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 15000);
            QCOMPARE(finishedSpy.at(0).at(0).toInt(), 0);
            QCOMPARE(fake.calls(), 3);
        }
        // 正常跑完应清进度：hasResumable 为假
        {
            OnlineGuessRunner runner;
            OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral("p1\np2\np3\n"));
            cfg.progressFile = toFsPath(progFile);
            runner.setConfig(cfg);
            QVERIFY(!runner.hasResumableProgress());
        }
    }

    void resumeSkipsDoneCombos()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString progFile = dir.path() + QStringLiteral("/prog.json");
        const QString attFile1 = dir.path() + QStringLiteral("/att1.json");
        const QString attFile2 = dir.path() + QStringLiteral("/att2.json");
        // 第一轮：cancel 中断 → 进度残留（attempted 用独立文件，避免干扰第二轮断言；
        // 超时用 baseConfig 默认值，保证两轮指纹一致）
        {
            OnlineGuessRunner runner;
            FakeNetsh fake;
            runner.setNetshOps(fake.makeOps());
            OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral("p1\np2\np3\np4\np5\n"));
            cfg.attemptedFile = toFsPath(attFile1);
            cfg.progressFile = toFsPath(progFile);
            QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
            runner.setConfig(cfg);
            runner.start();
            std::thread canceller([&runner, &fake] {
                // 等第 2 次 connect 进场（= 第 1 个组合已落盘 done>=1）再取消，
                // 保证续跑有可跳过的位置；atomic 读无竞争
                for (int i = 0; i < 400 && fake.calls() < 2; ++i)
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                runner.cancel();
            });
            QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000);
            canceller.join();
            QCOMPARE(finishedSpy.at(0).at(0).toInt(), 1);
            QVERIFY(runner.hasResumableProgress()); // 中断后进度残留
        }
        // 第二轮：同配置 + resumeEnabled → 跳过已完成组合，connect 次数更少
        {
            OnlineGuessRunner runner;
            FakeNetsh fake;
            runner.setNetshOps(fake.makeOps());
            OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral("p1\np2\np3\np4\np5\n"));
            cfg.attemptedFile = toFsPath(attFile2); // 空 attempted：只验证进度跳过
            cfg.progressFile = toFsPath(progFile);
            cfg.resumeEnabled = true;
            runner.setConfig(cfg);
            QVERIFY(runner.hasResumableProgress());
            QVERIFY(!runner.resumeInfoText().isEmpty());
            QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
            QSignalSpy logSpy(&runner, &OnlineGuessRunner::logMessage);
            runner.start();
            QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000);
            QCOMPARE(finishedSpy.at(0).at(0).toInt(), 0);
            QVERIFY(logTexts(logSpy).join(QLatin1Char('\n')).contains(QStringLiteral("从上次进度继续")));
            QVERIFY(fake.calls() < 5); // 跳过了已完成组合
            QVERIFY(!runner.hasResumableProgress()); // 跑完清进度
        }
    }

    void progressInvalidatedOnConfigChange()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString progFile = dir.path() + QStringLiteral("/prog.json");
        const QString attFile = dir.path() + QStringLiteral("/att_inv.json");
        // 先跑一轮中断留进度（超时用 baseConfig 默认值，指纹与“换字典”轮仅差字典）
        {
            OnlineGuessRunner runner;
            FakeNetsh fake;
            runner.setNetshOps(fake.makeOps());
            OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral("p1\np2\np3\n"));
            cfg.attemptedFile = toFsPath(attFile);
            cfg.progressFile = toFsPath(progFile);
            QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
            runner.setConfig(cfg);
            runner.start();
            std::thread canceller([&runner, &fake] {
                for (int i = 0; i < 400 && fake.calls() < 2; ++i)
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                runner.cancel();
            });
            QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000);
            canceller.join();
            QCOMPARE(finishedSpy.at(0).at(0).toInt(), 1);
            QVERIFY(runner.hasResumableProgress()); // 中断后确有进度
        }
        // 换字典 → 指纹变化 → 不可续跑
        {
            OnlineGuessRunner runner;
            OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral("DIFFERENT\n"));
            cfg.attemptedFile = toFsPath(attFile);
            cfg.progressFile = toFsPath(progFile);
            runner.setConfig(cfg);
            QVERIFY(!runner.hasResumableProgress());
            QVERIFY(runner.resumeInfoText().isEmpty());
        }
    }

    void gbkDictNormalizedToUtf8()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        OnlineGuessRunner runner;
        FakeNetsh fake;
        OnlineNetshOps ops = fake.makeOps();
        ops.connect = [&fake](const QString&, const QString&) -> NetshResult {
            ++fake.connectCalls;
            NetshResult r;
            r.ok = true;
            r.exitCode = 0;
            return r;
        };
        runner.setNetshOps(ops);
        OnlineGuessConfig cfg = baseConfig(dir, QStringLiteral("placeholder\n"));
        // 用 GBK 字节覆盖字典文件：0xB2E2CAD4 = "测试" 的 GBK 编码
        {
            QFile f(dir.path() + QStringLiteral("/dict/a.txt"));
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write(QByteArray::fromHex("b2e2cad4"));
            f.write("\n");
            f.close();
        }
        QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
        runner.setConfig(cfg);
        runner.start();
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000);
        QCOMPARE(finishedSpy.at(0).at(0).toInt(), 0);
        // attempted 落盘应为 UTF-8 的"测试"（e6b58be8af95），而非 U+FFFD
        QFile att(QString::fromStdWString(cfg.attemptedFile.wstring()));
        QVERIFY(att.open(QIODevice::ReadOnly));
        const QByteArray data = att.readAll();
        QVERIFY(data.contains(QByteArray::fromHex("e6b58be8af95")));
        QVERIFY(!data.contains(QByteArray::fromHex("efbfbd"))); // 无 replacement char
    }

    void dictCappedAtMaxPasswords()
    {
        // kMaxPasswords 上限口径：常量钉死 2M；常规字典不触发截断、全部跑完。
        // （2M 行真造字典太重，此处只钉常量 + 无截断路径；截断分支由代码审查覆盖。
        // 超时压到 0：Fake 永不成功，waitConnected 预算为 0 即刻失败，避免
        // 每组合空等 2s——3000 组合 × 2s 会跑爆测试超时。）
        QCOMPARE(OnlineGuessRunner::kMaxPasswords, static_cast<size_t>(2000000));
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString big;
        for (int i = 0; i < 50; ++i)
            big += QStringLiteral("pw%1\n").arg(i);
        OnlineGuessRunner runner;
        FakeNetsh fake;
        runner.setNetshOps(fake.makeOps());
        OnlineGuessConfig cfg = baseConfig(dir, big);
        cfg.connectTimeoutSec = 0;
        cfg.disconnectTimeoutSec = 0;
        QSignalSpy finishedSpy(&runner, &OnlineGuessRunner::finished);
        QSignalSpy logSpy(&runner, &OnlineGuessRunner::logMessage);
        runner.setConfig(cfg);
        runner.start();
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 120000);
        QCOMPARE(finishedSpy.at(0).at(0).toInt(), 0);
        QCOMPARE(fake.calls(), 50); // 上限远未触发，全部尝试
        QVERIFY(!logTexts(logSpy).join(QLatin1Char('\n')).contains(QStringLiteral("已截断")));
    }
};

QTEST_MAIN(TestOnlineGuessRunner)
#include "test_online_guess_runner.moc"
