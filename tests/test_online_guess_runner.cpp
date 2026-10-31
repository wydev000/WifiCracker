// OnlineGuessRunner 测试：钉住 §5 修补清单里「会误伤用户 / 会丢数据」的几条契约。
//
//   P0-1 取消不吞候选（游标不动、不写已试）
//   P0-2 三态结果：Hit / Rejected / Unresolved（读不到状态 ≠ 密码错）
//   P0-3 成功判定要核对 profile 名（本机已有同名配置时不能算我们连上）
//   P0-4 临时 profile 用唯一名，删的永远是自己那份（不删用户配置）
//   P0-5 不支持的安全类型零 netsh 调用
//   P0-6 身份键是 BSSID，同名 AP 各记各的
//   P1-5 写配置文件失败 → 非 0 退出，且不把候选记成「已试」
//   P1-6 猜中后进度直接到 100%（不能永远差最后几条）
//   P2-1 已猜中结果落盘（5 列 TSV）且重复运行不重复追加

#include "../src/online/OnlineGuessRunner.h"
#include "../src/online/OnlineProgressStore.h"
#include "../src/online/OnlineResultStore.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTextStream>

#include <atomic>
#include <QPair>
#include <QSet>
#include <QThread>
#include <functional>
#include <mutex>

using namespace wifitools;

namespace {

NetshResult okResult(const QString& text = {})
{
    NetshResult r;
    r.ok = true;
    r.stdoutText = text;
    r.exitCode = 0;
    return r;
}

NetshResult failResult()
{
    NetshResult r;
    r.ok = false;
    r.exitCode = 1;
    return r;
}

/// 可编程 fake netsh：把「网卡状态」当成一个可切换的开关。
/// 并行测试会从多个工作线程同时调用，计数用原子、字符串/连接状态用 mu 保护。
struct FakeNetsh {
    std::atomic<int> showCalls{0};
    std::atomic<int> connectCalls{0};
    std::atomic<int> deleteCalls{0};
    std::atomic<int> writeCalls{0};
    std::atomic<int> addCalls{0};
    /// 每次 connect 耗时（毫秒）：并行测试用它制造重叠窗口。
    std::atomic<int> connectDelayMs{0};
    /// 同时在跑的 connect 数 / 历史峰值（验证「真的并行」）。
    std::atomic<int> activeAttempts{0};
    std::atomic<int> maxActiveAttempts{0};

    mutable std::mutex mu;
    QSet<QString> usedIfaces;
    /// 按发生顺序记录 (SSID, 密码)：用来验证「一码扫全网」的轮次顺序。
    QVector<QPair<QString, QString>> attemptLog;
    QString lastConnectProfile;
    QString lastConnectSsid;
    QString lastDeleteProfile;
    QString lastWriteProfile;

    bool showOk = true;
    bool writeOk = true;
    bool addOk = true;
    bool connectOk = true;
    /// connect 成功返回后是否真的连上（false = 认证被拒，接口回到断开）。
    bool hitOnConnect = true;

    bool connected = false;
    QString connProfile;
    QString connSsid;
    QString connState = QStringLiteral("已断开连接");
    QString foreignSsid; // 非空 = 网卡一直连着别人的网络

    std::function<void()> onConnect;
};

OnlineNetshOps makeOps(FakeNetsh& f)
{
    OnlineNetshOps ops;
    ops.disconnect = [&f](const QString&) { return okResult(); };
    ops.deleteProfile = [&f](const QString& profileName, const QString&) {
        ++f.deleteCalls;
        std::scoped_lock lk(f.mu);
        f.lastDeleteProfile = profileName;
        return okResult();
    };
    ops.writeProfile = [&f](const OnlineProfileWriteRequest& req) {
        ++f.writeCalls;
        std::scoped_lock lk(f.mu);
        f.lastWriteProfile = QString::fromStdString(req.profileName);
        f.attemptLog.append({QString::fromStdString(req.ssid),
                             req.password.has_value()
                                 ? QString::fromStdString(*req.password)
                                 : QString()});
        return f.writeOk;
    };
    ops.addProfile = [&f](const QString&, const QString&) {
        ++f.addCalls;
        return f.addOk ? okResult() : failResult();
    };
    ops.connect = [&f](const QString& profileName, const QString& ssid, const QString& iface) {
        ++f.connectCalls;
        const int active = ++f.activeAttempts;
        int prev = f.maxActiveAttempts.load();
        while (active > prev && !f.maxActiveAttempts.compare_exchange_weak(prev, active)) {
        }
        {
            std::scoped_lock lk(f.mu);
            f.usedIfaces.insert(iface);
            f.lastConnectProfile = profileName;
            f.lastConnectSsid = ssid;
        }
        if (const int delay = f.connectDelayMs.load(); delay > 0)
            QThread::msleep(static_cast<unsigned long>(delay));
        if (f.onConnect)
            f.onConnect();
        --f.activeAttempts;
        if (!f.connectOk)
            return failResult();
        if (!f.hitOnConnect) {
            f.connected = false;
            return okResult();
        }
        f.connected = true;
        {
            std::scoped_lock lk(f.mu);
            f.connProfile = profileName;
            f.connSsid = ssid;
            f.connState = QStringLiteral("已连接");
        }
        return okResult();
    };
    ops.showInterfaces = [&f](const QString& iface) {
        ++f.showCalls;
        if (!f.showOk)
            return failResult();
        std::scoped_lock lk(f.mu);
        QString state = QStringLiteral("已断开连接");
        QString ssid;
        QString profile;
        if (!f.foreignSsid.isEmpty()) {
            state = QStringLiteral("已连接");
            ssid = f.foreignSsid;
            profile = QStringLiteral("UserOwnProfile");
        } else if (f.connected) {
            state = f.connState;
            ssid = f.connSsid;
            profile = f.connProfile;
        }
        QString text = QStringLiteral("    Name                   : %1\n"
                                      "    State                  : %2\n")
                           .arg(iface, state);
        if (!ssid.isEmpty())
            text += QStringLiteral("    SSID                   : %1\n").arg(ssid);
        if (!profile.isEmpty())
            text += QStringLiteral("    配置文件            : %1\n").arg(profile);
        return okResult(text);
    };
    return ops;
}

QString writeDict(const QTemporaryDir& dir, const QStringList& lines,
                  const QString& name = QStringLiteral("dict.txt"))
{
    const QString path = dir.filePath(name);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return path;
    QTextStream out(&f);
    out.setEncoding(QStringConverter::Utf8);
    for (const QString& line : lines)
        out << line << '\n';
    return path;
}

OnlineGuessConfig baseConfig(const QTemporaryDir& dir, const QStringList& dict)
{
    OnlineGuessConfig cfg;
    cfg.interfaces.push_back(OnlineGuessNic{"WLAN", "Intel AX200"});
    cfg.targets.push_back(OnlineGuessTarget{"TestNet", "WPA2-Personal", "AES",
                                            "aa:bb:cc:dd:ee:01"});
    cfg.dictPaths.push_back(std::filesystem::path(writeDict(dir, dict).toStdWString()));
    cfg.resultFile = std::filesystem::path(dir.filePath(QStringLiteral("已猜中.txt")).toStdWString());
    cfg.progressFile = std::filesystem::path(dir.filePath(QStringLiteral("进度.json")).toStdWString());
    cfg.tempDir = std::filesystem::path(dir.filePath(QStringLiteral("tmp")).toStdWString());
    cfg.connectTimeoutSec = 1;
    cfg.connectPollMs = 2;
    cfg.disconnectTimeoutSec = 1;
    cfg.disconnectPollMs = 2;
    cfg.intervalMs = 0;
    cfg.retryCount = 0;
    cfg.retryIntervalMs = 0;
    cfg.resumeEnabled = false;
    cfg.rememberAndConnect = false;
    return cfg;
}

/// 一套最小运行环境：临时目录 + fake + runner + 信号记录。
struct Harness {
    QTemporaryDir dir;
    FakeNetsh fake;
    OnlineGuessRunner runner;
    QSignalSpy finished{&runner, &OnlineGuessRunner::finished};
    QSignalSpy cracked{&runner, &OnlineGuessRunner::networkCracked};
    QSignalSpy attempts{&runner, &OnlineGuessRunner::attemptFinished};
    QSignalSpy statuses{&runner, &OnlineGuessRunner::guessStatusChanged};
    QStringList logs;

    Harness()
    {
        QObject::connect(&runner, &OnlineGuessRunner::logMessage, &runner,
                         [this](const QString& line) { logs << line; });
    }

    bool valid() const { return dir.isValid(); }

    /// 跑一轮，返回 finished 的退出码；超时返回 -999。
    int run(const OnlineGuessConfig& cfg)
    {
        finished.clear();
        runner.setConfig(cfg);
        runner.setNetshOps(makeOps(fake));
        runner.start();
        if (!finished.wait(60000))
            return -999;
        return finished.at(0).at(0).toInt();
    }

    OnlineProgressStore progress(const OnlineGuessConfig& cfg) const
    {
        OnlineProgressStore store(cfg.progressFile);
        store.load();
        return store;
    }
};

} // namespace

class TestOnlineGuessRunner : public QObject {
    Q_OBJECT

private slots:
    void formatEtaAndConnectedStates()
    {
        QCOMPARE(OnlineGuessRunner::formatEta(0), QStringLiteral("约 0 秒"));
        QCOMPARE(OnlineGuessRunner::formatEta(45), QStringLiteral("约 45 秒"));
        QCOMPARE(OnlineGuessRunner::formatEta(125), QStringLiteral("约 2 分 5 秒"));
        QCOMPARE(OnlineGuessRunner::formatEta(3725), QStringLiteral("约 1 小时 2 分"));
        QCOMPARE(OnlineGuessRunner::formatEta(90000), QStringLiteral("约 1 天 1 小时"));
        QCOMPARE(OnlineGuessRunner::formatEta(-1), QStringLiteral("—"));
        QVERIFY(OnlineGuessRunner::isConnectedState("connected"));
        QVERIFY(OnlineGuessRunner::isConnectedState("已连接"));
        QVERIFY(OnlineGuessRunner::isConnectedState("已連線"));
        QVERIFY(!OnlineGuessRunner::isConnectedState("已断开连接"));
        QVERIFY(!OnlineGuessRunner::isConnectedState(""));
    }

    /// P0-5：企业级/不支持类型 → 一次 netsh 都不调，直接跳过。
    void unsupportedTargetMakesNoNetshCalls()
    {
        Harness h;
        QVERIFY(h.valid());
        auto cfg = baseConfig(h.dir, {"12345678"});
        cfg.targets = {OnlineGuessTarget{"CorpNet", "WPA2-Enterprise", "AES",
                                         "aa:bb:cc:dd:ee:02"}};
        QCOMPARE(h.run(cfg), 0);
        QCOMPARE(h.fake.showCalls.load(), 0);
        QCOMPARE(h.fake.connectCalls.load(), 0);
        QCOMPARE(h.fake.writeCalls.load(), 0);
        bool sawSkip = false;
        for (const QString& line : h.logs)
            sawSkip = sawSkip || line.contains(QStringLiteral("不会尝试任何密码"));
        QVERIFY(sawSkip);
    }

    /// P0-2/P0-3：连着的 profile 不是我们导入的那份 → 不能判定成功。
    void foreignProfileIsNotAHit()
    {
        Harness h;
        QVERIFY(h.valid());
        auto cfg = baseConfig(h.dir, {"12345678"});
        cfg.retryCount = 0;
        h.fake.foreignSsid = QStringLiteral("TestNet"); // 本机用户自己已有该 SSID 的配置
        QCOMPARE(h.run(cfg), 0);
        QCOMPARE(h.cracked.count(), 0);
        QVERIFY(h.logs.join(QLatin1Char('\n')).contains(QStringLiteral("不能判定")));
        // 不确定 ≠ 已试：下次还要再试，所以游标不能算「这条密码已经判过了」以外的东西。
        const auto store = h.progress(cfg);
        QCOMPARE(store.totalTried(), qint64(0));
        QCOMPARE(store.totalPending(), qint64(1));
    }

    /// P0-6：同名 SSID 不同 BSSID，两个目标各记各的，不能只记一条。
    void bssidIdentitySeparatesSameSsid()
    {
        Harness h;
        QVERIFY(h.valid());
        auto cfg = baseConfig(h.dir, {"pw-11111"});
        cfg.targets = {
            OnlineGuessTarget{"CMCC", "WPA2-Personal", "AES", "aa:aa:aa:aa:aa:01"},
            OnlineGuessTarget{"CMCC", "WPA2-Personal", "AES", "aa:aa:aa:aa:aa:02"},
        };
        // 只有第二个 BSSID 对应的连接会成功：Fake 无法区分 BSSID，改用「第一次失败、
        // 第二次成功」表达，成功记录必须带上第二个目标的 BSSID。
        int n = 0;
        h.fake.onConnect = [&h, &n] { h.fake.hitOnConnect = (++n > 1); };
        h.fake.connected = false;
        QCOMPARE(h.run(cfg), 0);
        QCOMPARE(h.cracked.count(), 1);
        QCOMPARE(h.cracked.at(0).at(0).toString(), QStringLiteral("aa:aa:aa:aa:aa:02"));
        const auto store = h.progress(cfg);
        QCOMPARE(store.targets().size(), std::size_t(2));
    }

    /// P0-1：取消不吞候选——游标不前进，下一轮同一条密码还会再试。
    void cancelDoesNotConsumeCandidate()
    {
        Harness h;
        QVERIFY(h.valid());
        auto cfg = baseConfig(h.dir, {"pw-11111", "pw-22222"});
        h.fake.onConnect = [&h] { h.runner.cancel(); };
        QCOMPARE(h.run(cfg), 1);
        QCOMPARE(h.attempts.count(), 0); // 取消不算一次结论
        const auto store = h.progress(cfg);
        QCOMPARE(store.totalTraversed(), qint64(0));

        // 再跑一轮（这次不取消）：第一条密码必须重新被尝试。
        h.fake.onConnect = nullptr;
        h.fake.connected = false;
        cfg.resumeEnabled = true;
        QCOMPARE(h.run(cfg), 0);
        QCOMPARE(h.fake.lastConnectSsid, QStringLiteral("TestNet"));
        QVERIFY(h.attempts.count() >= 1);
    }

    /// P0-2：读得到状态、结束时仍断开 → Rejected，游标推进且落盘；续跑不再重试。
    void rejectedAdvancesCursorAndResumes()
    {
        Harness h;
        QVERIFY(h.valid());
        auto cfg = baseConfig(h.dir, {"pw-11111", "pw-22222"});
        h.fake.hitOnConnect = false; // 一律「连不上」，模拟密码被拒
        QCOMPARE(h.run(cfg), 0);
        QCOMPARE(h.fake.connectCalls.load(), 2); // 两条字典都试了
        auto store = h.progress(cfg);
        QCOMPARE(store.totalTraversed(), qint64(2));
        QCOMPARE(store.totalTried(), qint64(2));
        QVERIFY(!store.hasResumable()); // 跑完 = 无可续跑

        // 续跑：从头到尾都已遍历，不应该再发连接。
        h.fake.connectCalls = 0;
        cfg.resumeEnabled = true;
        QCOMPARE(h.run(cfg), 0);
        QCOMPARE(h.fake.connectCalls.load(), 0);
    }

    /// P0-2：读不到状态 = 无法判定 → 原地重试后进 pending，且不算「已试」。
    void unresolvedRetriedThenPending()
    {
        Harness h;
        QVERIFY(h.valid());
        auto cfg = baseConfig(h.dir, {"pw-11111"});
        cfg.retryCount = 1; // 首次 + 1 次重试 = 2 次
        h.fake.showOk = false;
        QCOMPARE(h.run(cfg), 0);
        // 主循环 retryCount=1 → 每个候选 2 次；收尾还会把 pending 区间整体再试一遍 → 共 4 次。
        QCOMPARE(h.fake.connectCalls.load(), 4);
        const auto store = h.progress(cfg);
        QCOMPARE(store.totalTried(), qint64(0)); // 不确定不算已试
        QCOMPARE(store.totalPending(), qint64(1));
        QVERIFY(store.hasResumable());
    }

    /// P1-5：写临时配置文件失败 → 非 0 退出，且不把候选当成「已试」。
    void writeProfileFailureStopsRun()
    {
        Harness h;
        QVERIFY(h.valid());
        auto cfg = baseConfig(h.dir, {"pw-11111"});
        h.fake.writeOk = false;
        QCOMPARE(h.run(cfg), 1);
        QCOMPARE(h.fake.connectCalls.load(), 0);
        QCOMPARE(h.fake.addCalls.load(), 0);
        QVERIFY(h.logs.join(QLatin1Char('\n')).contains(QStringLiteral("临时目录不可写")));
        // 失败发生在「写临时配置」这一步，不能把候选算成已试。
        const auto store = h.progress(cfg);
        QCOMPARE(store.totalTraversed(), qint64(0));
        QCOMPARE(store.totalTried(), qint64(0));
    }

    /// 开放网络：单次尝试、无需密码，成功同样写「已猜中」（P1-3：password 为空，encryption 为 open）。
    void openNetworkSucceedsWithoutPassword()
    {
        Harness h;
        QVERIFY(h.valid());
        auto cfg = baseConfig(h.dir, {"unused-1"});
        cfg.targets = {OnlineGuessTarget{"FreeWiFi", "开放式", "无", "aa:bb:cc:dd:ee:03"}};
        QCOMPARE(h.run(cfg), 0);
        QCOMPARE(h.fake.connectCalls.load(), 1);
        QCOMPARE(h.cracked.count(), 1);
        QCOMPARE(h.cracked.at(0).at(0).toString(), QStringLiteral("aa:bb:cc:dd:ee:03"));
        QCOMPARE(h.cracked.at(0).at(2).toString(), QString());
        OnlineResultStore store(cfg.resultFile);
        QCOMPARE(store.count(), 1);
        QCOMPARE(store.records().front().password, std::string(""));
        QCOMPARE(store.records().front().encryption, std::string("open"));
    }

    /// P0-1：已猜中落盘失败时不能推进游标，状态恢复为未猜中。
    void recordCrackedFailureRollsBackCursor()
    {
        Harness h;
        QVERIFY(h.valid());
        auto cfg = baseConfig(h.dir, {"pw-11111"});
        // 将 resultFile 指向只读/不可写目录制造写盘失败
        const QString blocker = h.dir.filePath(QStringLiteral("blocker"));
        QFile f(blocker);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        cfg.resultFile = std::filesystem::path((blocker + QStringLiteral("/sub/result.txt")).toStdWString());

        // 尝试连接时假装成功
        h.fake.hitOnConnect = true;
        // 因为写盘失败，主流程应该中断退出（非0）
        QCOMPARE(h.run(cfg), 1);
        // 游标不能被推进为已猜中
        const auto store = h.progress(cfg);
        const auto* t = store.find("aa:bb:cc:dd:ee:01");
        if (t) {
            QVERIFY(!t->cracked);
        }
    }

    /// P0-4：临时 profile 名必须是唯一名，绝不能等于 SSID（否则会删用户配置）。
    void temporaryProfileNameIsUnique()
    {
        Harness h;
        QVERIFY(h.valid());
        auto cfg = baseConfig(h.dir, {"pw-11111"});
        QCOMPARE(h.run(cfg), 0);
        QCOMPARE(h.fake.writeCalls.load(), 1);
        const QString profile = h.fake.lastWriteProfile;
        QVERIFY(profile.startsWith(QStringLiteral("WiFiCracker-")));
        QVERIFY(profile != QStringLiteral("TestNet"));
        QCOMPARE(h.fake.lastConnectProfile, profile);
        QCOMPARE(h.fake.lastDeleteProfile, profile);
        QCOMPARE(h.fake.lastConnectSsid, QStringLiteral("TestNet"));
    }

    /// 用户诉求：开启 rememberAndConnect 时，猜中后将正式 profile 写入系统并保持连接，临时 profile 安全删除。
    void crackedRemembersProfileAndConnects()
    {
        Harness h;
        QVERIFY(h.valid());
        auto cfg = baseConfig(h.dir, {"pw-11111"});
        cfg.rememberAndConnect = true;
        QCOMPARE(h.run(cfg), 0);
        // 产生 2 次写入：第 1 次是临时 WiFiCracker-xxx，第 2 次是正式 TestNet
        QCOMPARE(h.fake.writeCalls.load(), 2);
        QCOMPARE(h.fake.lastWriteProfile, QStringLiteral("TestNet"));
        QCOMPARE(h.fake.lastConnectProfile, QStringLiteral("TestNet"));
        // 临时 profile 必须被删除
        QVERIFY(h.fake.lastDeleteProfile.startsWith(QStringLiteral("WiFiCracker-")));
        // 正式 profile 绝不能被误删
        QVERIFY(h.fake.lastDeleteProfile != QStringLiteral("TestNet"));
    }

    /// P1-6 + P2-1：猜中即进度到 100%，结果按 BSSID 落盘，二次运行不重复追加。
    void crackedReachesFullProgressAndPersistsOnce()
    {
        Harness h;
        QVERIFY(h.valid());
        auto cfg = baseConfig(h.dir, {"pw-11111", "pw-22222", "pw-33333"});
        QCOMPARE(h.run(cfg), 0);
        QCOMPARE(h.cracked.count(), 1);
        QCOMPARE(h.cracked.at(0).at(1).toString(), QStringLiteral("TestNet"));
        QCOMPARE(h.cracked.at(0).at(2).toString(), QStringLiteral("pw-11111"));

        // 进度必须到 100（不能停在 1/3）。
        QVERIFY(!h.statuses.isEmpty());
        QCOMPARE(h.statuses.last().at(0).toMap().value(QStringLiteral("progress")).toInt(), 100);

        OnlineResultStore store(cfg.resultFile);
        QCOMPARE(store.count(), 1);
        const auto records = store.records();
        QCOMPARE(QString::fromStdString(records.front().bssid), QStringLiteral("aa:bb:cc:dd:ee:01"));
        QCOMPARE(QString::fromStdString(records.front().password), QStringLiteral("pw-11111"));

        // 二次运行：已猜中目标直接跳过，不重复发连接、不重复写结果。
        h.fake.connectCalls = 0;
        cfg.resumeEnabled = true;
        QCOMPARE(h.run(cfg), 0);
        QCOMPARE(h.fake.connectCalls.load(), 0);
        OnlineResultStore again(cfg.resultFile);
        QCOMPARE(again.count(), 1);
    }

    /// P2-18 / P2-9：字典文件夹要展开成文件；不足 8 位（非 64 hex）的候选直接跳过。
    void dictDirectoryExpandsAndShortCandidatesSkipped()
    {
        Harness h;
        QVERIFY(h.valid());
        const QString folder = h.dir.filePath(QStringLiteral("dictdir"));
        QVERIFY(QDir().mkpath(folder));
        {
            QFile f(folder + QStringLiteral("/a.txt"));
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("pw-11111\n1234\n"); // 1234 太短，必然试不中
        }
        {
            QFile f(folder + QStringLiteral("/b.txt"));
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("pw-22222\n");
        }
        auto cfg = baseConfig(h.dir, {});
        cfg.dictPaths = {std::filesystem::path(folder.toStdWString())};
        QCOMPARE(h.run(cfg), 0);
        const QString joined = h.logs.join(QLatin1Char('\n'));
        QVERIFY(joined.contains(QStringLiteral("展开 2 个文件")));
        QVERIFY(joined.contains(QStringLiteral("过短候选")));
        QCOMPARE(h.fake.connectCalls.load(), 1); // 第一条有效候选就猜中
        QCOMPARE(h.cracked.count(), 1);
        QCOMPARE(h.cracked.at(0).at(2).toString(), QStringLiteral("pw-11111"));
    }

    /// P1-1：多网卡并行——N 张网卡 = N 个目标同时跑，不再是「一张卡一张卡轮试」。
    void parallelNicsDriveTargetsConcurrently()
    {
        Harness h;
        QVERIFY(h.valid());
        auto cfg = baseConfig(h.dir, {"pw-11111", "pw-22222"});
        cfg.interfaces = {OnlineGuessNic{"WLAN-A", "NIC A"},
                          OnlineGuessNic{"WLAN-B", "NIC B"}};
        cfg.targets = {
            OnlineGuessTarget{"AP-1", "WPA2-Personal", "AES", "aa:bb:cc:dd:ee:01"},
            OnlineGuessTarget{"AP-2", "WPA2-Personal", "AES", "aa:bb:cc:dd:ee:02"},
        };
        cfg.connectTimeoutSec = 3;
        h.fake.hitOnConnect = false; // 全部判失败 → 4 次真实尝试
        h.fake.connectDelayMs = 120; // 制造重叠窗口
        QCOMPARE(h.run(cfg), 0);
        QCOMPARE(h.fake.connectCalls.load(), 4);
        QVERIFY2(h.fake.maxActiveAttempts.load() >= 2, "两张网卡必须同时在尝试");
        {
            std::scoped_lock lk(h.fake.mu);
            QVERIFY(h.fake.usedIfaces.contains(QStringLiteral("WLAN-A")));
            QVERIFY(h.fake.usedIfaces.contains(QStringLiteral("WLAN-B")));
        }
        const QString joined = h.logs.join(QLatin1Char('\n'));
        QVERIFY(joined.contains(QStringLiteral("多网卡并行")));
        // 诊断文件（P2-10）：跑完就有一份可给人看的现场记录
        const QFileInfo diag(h.dir.filePath(QStringLiteral("最近一次运行.txt")));
        QVERIFY(diag.exists());
    }

    /// P1-1：并行时每个目标各自独立记结果，互不顶替。
    void parallelCracksEachTargetIndependently()
    {
        Harness h;
        QVERIFY(h.valid());
        auto cfg = baseConfig(h.dir, {"pw-11111"});
        cfg.interfaces = {OnlineGuessNic{"WLAN-A", "NIC A"},
                          OnlineGuessNic{"WLAN-B", "NIC B"}};
        cfg.targets = {
            OnlineGuessTarget{"AP-1", "WPA2-Personal", "AES", "aa:bb:cc:dd:ee:01"},
            OnlineGuessTarget{"AP-2", "WPA2-Personal", "AES", "aa:bb:cc:dd:ee:02"},
        };
        QCOMPARE(h.run(cfg), 0);
        QCOMPARE(h.cracked.count(), 2); // 两个目标都猜中
        OnlineResultStore results(cfg.resultFile);
        QCOMPARE(results.status(), OnlineResultStore::LoadStatus::Ok);
        QCOMPARE(results.count(), 2);
        QCOMPARE(results.records().at(0).bssid != results.records().at(1).bssid, true);
    }

    /// 「一码扫全网」并行：同一轮的多个 WiFi 分给各卡同时试，轮次顺序不变。
    void parallelPasswordOuterCoversAllTargetsPerPassword()
    {
        Harness h;
        QVERIFY(h.valid());
        auto cfg = baseConfig(h.dir, {"pw-aaaa111", "pw-bbbb222"});
        cfg.loopOrder = QStringLiteral("passwordOuter");
        cfg.interfaces = {OnlineGuessNic{"WLAN-A", "NIC A"},
                          OnlineGuessNic{"WLAN-B", "NIC B"}};
        cfg.targets = {
            OnlineGuessTarget{"AP-1", "WPA2-Personal", "AES", "aa:bb:cc:dd:ee:01"},
            OnlineGuessTarget{"AP-2", "WPA2-Personal", "AES", "aa:bb:cc:dd:ee:02"},
        };
        cfg.connectTimeoutSec = 3;
        h.fake.hitOnConnect = false;
        h.fake.connectDelayMs = 120;
        QCOMPARE(h.run(cfg), 0);

        QVector<QPair<QString, QString>> log;
        {
            std::scoped_lock lk(h.fake.mu);
            log = h.fake.attemptLog;
        }
        QCOMPARE(log.size(), 4);
        // 前两条必须是同一个密码 + 两个不同 WiFi（这就是「一码扫全网」）
        QCOMPARE(log[0].second, log[1].second);
        QCOMPARE(log[2].second, log[3].second);
        QVERIFY(log[0].second != log[2].second);
        QVERIFY(log[0].first != log[1].first);
        QVERIFY2(h.fake.maxActiveAttempts.load() >= 2, "同一轮的多个 WiFi 必须同时在试");
        QVERIFY(h.logs.join(QLatin1Char('\n')).contains(QStringLiteral("一码扫全网")));
    }

    /// 「一网跑全码」并行：每张卡各自把一个 WiFi 跑完。
    void parallelWifiOuterRunsTargetsIndependently()
    {
        Harness h;
        QVERIFY(h.valid());
        auto cfg = baseConfig(h.dir, {"pw-aaaa111", "pw-bbbb222"});
        cfg.loopOrder = QStringLiteral("wifiOuter");
        cfg.interfaces = {OnlineGuessNic{"WLAN-A", "NIC A"},
                          OnlineGuessNic{"WLAN-B", "NIC B"}};
        cfg.targets = {
            OnlineGuessTarget{"AP-1", "WPA2-Personal", "AES", "aa:bb:cc:dd:ee:01"},
            OnlineGuessTarget{"AP-2", "WPA2-Personal", "AES", "aa:bb:cc:dd:ee:02"},
        };
        cfg.connectTimeoutSec = 3;
        h.fake.hitOnConnect = false;
        h.fake.connectDelayMs = 120;
        QCOMPARE(h.run(cfg), 0);
        QCOMPARE(h.fake.connectCalls.load(), 4);
        QVERIFY2(h.fake.maxActiveAttempts.load() >= 2, "两张网卡必须同时在试");
        QVERIFY(h.logs.join(QLatin1Char('\n')).contains(QStringLiteral("一网跑全码")));
    }

    /// 配置映射：新键（结果/进度/间隔/重试）必须能通过 QML 的 setConfigMap 传进来。
    void configMapParsesNewKeys()
    {
        Harness h;
        QVERIFY(h.valid());
        OnlineGuessRunner runner;
        runner.setConfigMap(QVariantMap{
            {QStringLiteral("resultFile"), h.dir.filePath(QStringLiteral("r.txt"))},
            {QStringLiteral("progressFile"), h.dir.filePath(QStringLiteral("p.json"))},
            {QStringLiteral("legacyPasswordFile"), h.dir.filePath(QStringLiteral("old.json"))},
            {QStringLiteral("legacyAttemptedFile"), h.dir.filePath(QStringLiteral("att.json"))},
            {QStringLiteral("intervalMs"), 1234},
            {QStringLiteral("retryCount"), 5},
            {QStringLiteral("retryIntervalMs"), 678},
            {QStringLiteral("loopOrder"), QStringLiteral("wifiOuter")},
            {QStringLiteral("stopOnFirstSuccess"), true},
            {QStringLiteral("resumeEnabled"), true},
        });
        const auto cfg = runner.config();
        QCOMPARE(QString::fromStdWString(cfg.resultFile.wstring()),
                 h.dir.filePath(QStringLiteral("r.txt")));
        QCOMPARE(QString::fromStdWString(cfg.progressFile.wstring()),
                 h.dir.filePath(QStringLiteral("p.json")));
        QCOMPARE(cfg.intervalMs, 1234);
        QCOMPARE(cfg.retryCount, 5);
        QCOMPARE(cfg.retryIntervalMs, 678);
        QCOMPARE(cfg.loopOrder, QStringLiteral("wifiOuter"));
        QVERIFY(cfg.stopOnFirstSuccess);
        QVERIFY(cfg.resumeEnabled);
    }
};

QTEST_GUILESS_MAIN(TestOnlineGuessRunner)
#include "test_online_guess_runner.moc"
