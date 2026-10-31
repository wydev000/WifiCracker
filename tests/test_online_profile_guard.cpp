// OnlineProfileGuard 测试：唯一 profile 名的格式、RAII 清理、marker 落盘、
// 路径注入防护、以及崩溃残留清理的「保守存活判定」。
//
// ⚠️ 绝不真的调用 netsh：所有 deleteFn 都是只记录参数的 lambda。

#include "../src/online/OnlineProfileGuard.h"

#include <QtTest/QtTest>

#include <QCoreApplication>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace wifitools;

namespace {

std::filesystem::path toPath(const QString& s)
{
#if defined(_WIN32)
    return std::filesystem::path(s.toStdWString()); // Windows 原生宽字符路径，避免窄编码转换
#else
    return std::filesystem::path(s.toStdString());
#endif
}

bool writeText(const std::filesystem::path& p, const std::string& text)
{
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    if (!out.is_open())
        return false;
    out << text;
    return true;
}

std::string readText(const std::filesystem::path& p)
{
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

/// 与 OnlineProfileGuard 的命名约定一致：<name>.xml / <name>.owner.json
std::filesystem::path xmlPath(const std::filesystem::path& dir, const std::string& name)
{
    return dir / (name + ".xml");
}

std::filesystem::path markerPath(const std::filesystem::path& dir, const std::string& name)
{
    return dir / (name + ".owner.json");
}

std::string markerJson(const std::string& name, unsigned long long pid, const std::string& iface)
{
    return "{\"schema\":1,\"name\":\"" + name + "\",\"pid\":" + std::to_string(pid)
           + ",\"iface\":\"" + iface + "\",\"ssid\":\"TestNet\","
             "\"createdAt\":\"2026-10-19T00:00:00.000Z\"}\n";
}

using Calls = std::vector<std::pair<QString, QString>>;

} // namespace

class TestOnlineProfileGuard : public QObject
{
    Q_OBJECT

private slots:
    void profileNameFormat()
    {
        const QRegularExpression re(QStringLiteral("^WiFiCracker-[0-9a-f]{20}$"));
        QVERIFY(re.isValid());
        QSet<QString> seen;
        for (int i = 0; i < 64; ++i) {
            const std::string name = makeProfileName();
            QVERIFY2(re.match(QString::fromStdString(name)).hasMatch(), name.c_str());
            QCOMPARE(name.size(), size_t(32)); // "WiFiCracker-" (12) + 20 hex
            seen.insert(QString::fromStdString(name));
        }
        QCOMPARE(seen.size(), qsizetype(64)); // 80 bit 随机：64 次不该撞
    }

    void destructorCallsDeleteAndRemovesFiles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path base = toPath(dir.path());
        const std::string name = makeProfileName();

        Calls calls;
        QVERIFY(writeText(xmlPath(base, name), "<WLANProfile/>"));
        {
            OnlineProfileGuard guard(base, name, "TestNet", "WLAN",
                                     [&calls](const QString& profileName, const QString& iface) {
                                         calls.emplace_back(profileName, iface);
                                     });
            guard.markAdded();
            QVERIFY(std::filesystem::exists(markerPath(base, name)));
            QCOMPARE(guard.profileName(), name);
            QVERIFY(guard.xmlPath() == xmlPath(base, name));
        }
        // 析构 → 调 deleteFn（profile 名 + 网卡名）→ 删 xml → 删 marker
        QCOMPARE(calls.size(), size_t(1));
        QCOMPARE(calls[0].first, QString::fromStdString(name));
        QCOMPARE(calls[0].second, QStringLiteral("WLAN"));
        QVERIFY(!std::filesystem::exists(xmlPath(base, name)));
        QVERIFY(!std::filesystem::exists(markerPath(base, name)));
    }

    void releaseIsIdempotent()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path base = toPath(dir.path());
        const std::string name = makeProfileName();

        Calls calls;
        {
            OnlineProfileGuard guard(base, name, "TestNet", "WLAN",
                                     [&calls](const QString& profileName, const QString& iface) {
                                         calls.emplace_back(profileName, iface);
                                     });
            guard.markAdded();
            guard.release();
            guard.release(); // 幂等：第二次什么都不做
            QCOMPARE(calls.size(), size_t(1));
            QVERIFY(!std::filesystem::exists(xmlPath(base, name)));
            QVERIFY(!std::filesystem::exists(markerPath(base, name)));
        }
        // 析构再走一遍 release 也不能重复调用 deleteFn
        QCOMPARE(calls.size(), size_t(1));
    }

    void markAddedWritesMarker()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path base = toPath(dir.path());
        const std::string name = makeProfileName();

        Calls calls;
        OnlineProfileGuard guard(base, name, "TestNet", "WLAN",
                                 [&calls](const QString& profileName, const QString& iface) {
                                     calls.emplace_back(profileName, iface);
                                 });
        guard.markAdded();

        const std::filesystem::path marker = markerPath(base, name);
        QVERIFY(std::filesystem::exists(marker));
        const std::string json = readText(marker);
        QVERIFY(json.find("\"schema\":1") != std::string::npos);
        QVERIFY(json.find("\"name\":\"" + name + "\"") != std::string::npos);
        const auto pid = static_cast<unsigned long long>(QCoreApplication::applicationPid());
        QVERIFY(json.find("\"pid\":" + std::to_string(pid)) != std::string::npos);
        QVERIFY(json.find("\"iface\":\"WLAN\"") != std::string::npos);
        QVERIFY(json.find("\"ssid\":\"TestNet\"") != std::string::npos);

        // createdAt 必须是带毫秒、以 Z 结尾的 ISO8601（UTC）
        const std::string key = "\"createdAt\":\"";
        const size_t at = json.find(key);
        QVERIFY(at != std::string::npos);
        const size_t begin = at + key.size();
        const size_t end = json.find('"', begin);
        QVERIFY(end != std::string::npos);
        const std::string createdAt = json.substr(begin, end - begin);
        QCOMPARE(createdAt.size(), size_t(24)); // YYYY-MM-DDTHH:MM:SS.mmmZ
        QCOMPARE(createdAt.back(), 'Z');
        QCOMPARE(createdAt[10], 'T');
    }

    void markerEscapesSsid()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path base = toPath(dir.path());
        const std::string name = makeProfileName();

        Calls calls;
        OnlineProfileGuard guard(base, name, "a\"b\\c", "WLAN",
                                 [&calls](const QString& profileName, const QString& iface) {
                                     calls.emplace_back(profileName, iface);
                                 });
        guard.markAdded();

        // 引号/反斜杠必须转义：marker 是给外部工具/下一轮进程读的，非法 JSON 等于没有 marker
        const std::string json = readText(markerPath(base, name));
        QVERIFY(json.find("\"ssid\":\"a\\\"b\\\\c\"") != std::string::npos);
    }

    void invalidNameNeverTouchesFiles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path base = toPath(dir.path());

        // 目录里放「诱饵」：名字与我们要删的东西长得很像
        const std::filesystem::path victimXml = xmlPath(base, "victim");
        const std::filesystem::path victimMarker = markerPath(base, "victim");
        QVERIFY(writeText(victimXml, "<WLANProfile/>"));
        QVERIFY(writeText(victimMarker, markerJson("victim", 999999, "WLAN")));

        Calls calls;
        const auto del = [&calls](const QString& profileName, const QString& iface) {
            calls.emplace_back(profileName, iface);
        };
        {
            // 路径注入：std::filesystem 的 / 会照拼，若不校验就会删到 dir 之外
            OnlineProfileGuard g1(base, "../victim", "TestNet", "WLAN", del);
            g1.markAdded();
            g1.release();
        }
        {
            // 大小写/长度不合规（只认 20 位小写 hex）
            OnlineProfileGuard g2(base, "WiFiTools-ABCDEF0123456789ABCD", "TestNet", "WLAN", del);
            g2.markAdded();
            g2.release();
        }
        {
            // 合法前缀 + 目录穿越
            OnlineProfileGuard g3(base, "WiFiTools-0123456789abcdef0123/../../x", "TestNet",
                                  "WLAN", del);
            g3.markAdded();
            g3.release();
        }
        {
            // 完全不像我们命名规则的名字
            OnlineProfileGuard g4(base, "victim", "TestNet", "WLAN", del);
            g4.release();
        }

        QVERIFY(calls.empty());
        QVERIFY(std::filesystem::exists(victimXml));
        QVERIFY(std::filesystem::exists(victimMarker));
        QVERIFY(!std::filesystem::exists(xmlPath(base, "WiFiTools-ABCDEF0123456789ABCD")));
    }

    void releaseSurvivesThrowingDeleteFn()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path base = toPath(dir.path());
        const std::string name = makeProfileName();

        QVERIFY(writeText(xmlPath(base, name), "<WLANProfile/>"));
        {
            OnlineProfileGuard guard(base, name, "TestNet", "WLAN",
                                     [](const QString&, const QString&) {
                                         throw std::runtime_error("netsh 炸了");
                                     });
            guard.markAdded();
            guard.release(); // 不能把异常抛出去（析构是 noexcept，抛了就 std::terminate）
            QVERIFY(!std::filesystem::exists(xmlPath(base, name)));
            QVERIFY(!std::filesystem::exists(markerPath(base, name)));
        }
    }

    void cleanupKeepsLiveOwner()
    {
#if !defined(_WIN32)
        QSKIP("非 Windows 无法判断进程存活，cleanupDeadProfiles 恒返回 0");
#else
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path base = toPath(dir.path());
        const std::string name = makeProfileName();
        const auto self = static_cast<unsigned long long>(QCoreApplication::applicationPid());

        QVERIFY(writeText(xmlPath(base, name), "<WLANProfile/>"));
        QVERIFY(writeText(markerPath(base, name), markerJson(name, self, "WLAN")));

        Calls calls;
        const int cleaned =
            OnlineProfileGuard::cleanupDeadProfiles(base, [&calls](const QString& profileName,
                                                                   const QString& iface) {
                calls.emplace_back(profileName, iface);
            });
        // 车主（本进程）还活着 → 一个都不许删
        QCOMPARE(cleaned, 0);
        QVERIFY(calls.empty());
        QVERIFY(std::filesystem::exists(xmlPath(base, name)));
        QVERIFY(std::filesystem::exists(markerPath(base, name)));
#endif
    }

    void cleanupKeepsMarkerWithoutPid()
    {
#if !defined(_WIN32)
        QSKIP("cleanupDeadProfiles 在非 Windows 恒返回 0");
#else
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path base = toPath(dir.path());
        const std::string name = makeProfileName();

        // 没有 pid = 证明不了车主死没死 → 拿不准就不删
        QVERIFY(writeText(xmlPath(base, name), "<WLANProfile/>"));
        QVERIFY(writeText(markerPath(base, name),
                          "{\"schema\":1,\"name\":\"" + name
                              + "\",\"iface\":\"WLAN\",\"ssid\":\"TestNet\"}\n"));

        Calls calls;
        const int cleaned =
            OnlineProfileGuard::cleanupDeadProfiles(base, [&calls](const QString& profileName,
                                                                   const QString& iface) {
                calls.emplace_back(profileName, iface);
            });
        QCOMPARE(cleaned, 0);
        QVERIFY(calls.empty());
        QVERIFY(std::filesystem::exists(xmlPath(base, name)));
        QVERIFY(std::filesystem::exists(markerPath(base, name)));
#endif
    }

    void cleanupRemovesDeadOwner()
    {
#if !defined(_WIN32)
        QSKIP("cleanupDeadProfiles 在非 Windows 恒返回 0");
#else
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path base = toPath(dir.path());
        const std::string name = makeProfileName();

        QVERIFY(writeText(xmlPath(base, name), "<WLANProfile/>"));
        // 999999 这个 pid 在本机必然不存在 → OpenProcess 报 ERROR_INVALID_PARAMETER
        QVERIFY(writeText(markerPath(base, name), markerJson(name, 999999, "WLAN")));

        Calls calls;
        const int cleaned =
            OnlineProfileGuard::cleanupDeadProfiles(base, [&calls](const QString& profileName,
                                                                   const QString& iface) {
                calls.emplace_back(profileName, iface);
            });
        QCOMPARE(cleaned, 1);
        QCOMPARE(calls.size(), size_t(1));
        QCOMPARE(calls[0].first, QString::fromStdString(name));
        QCOMPARE(calls[0].second, QStringLiteral("WLAN"));
        QVERIFY(!std::filesystem::exists(xmlPath(base, name)));
        QVERIFY(!std::filesystem::exists(markerPath(base, name)));
#endif
    }

    void cleanupKeepsTamperedMarker()
    {
#if !defined(_WIN32)
        QSKIP("cleanupDeadProfiles 在非 Windows 恒返回 0");
#else
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path base = toPath(dir.path());
        const std::string name = makeProfileName();
        const std::string other = makeProfileName();

        // 文件名与内容里的 name 不一致 = 被改过/被塞进来的 → 不碰
        QVERIFY(writeText(xmlPath(base, name), "<WLANProfile/>"));
        QVERIFY(writeText(markerPath(base, name), markerJson(other, 999999, "WLAN")));

        Calls calls;
        const int cleaned =
            OnlineProfileGuard::cleanupDeadProfiles(base, [&calls](const QString& profileName,
                                                                   const QString& iface) {
                calls.emplace_back(profileName, iface);
            });
        QCOMPARE(cleaned, 0);
        QVERIFY(calls.empty());
        QVERIFY(std::filesystem::exists(xmlPath(base, name)));
        QVERIFY(std::filesystem::exists(markerPath(base, name)));
#endif
    }

    void cleanupIgnoresForeignFiles()
    {
#if !defined(_WIN32)
        QSKIP("cleanupDeadProfiles 在非 Windows 恒返回 0");
#else
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path base = toPath(dir.path());

        // 名字不合规（大写 / 位数不对 / 后缀不对）的文件一律不认
        const std::vector<std::string> foreign{
            "notes.txt",
            "WiFiTools-ABCDEF0123456789ABCD.owner.json",
            "WiFiTools-0123456789.owner.json",
            "WiFiTools-0123456789abcdef0123.owner.json.bak",
        };
        for (const std::string& fileName : foreign)
            QVERIFY(writeText(base / fileName, "not a marker"));

        Calls calls;
        const int cleaned =
            OnlineProfileGuard::cleanupDeadProfiles(base, [&calls](const QString& profileName,
                                                                   const QString& iface) {
                calls.emplace_back(profileName, iface);
            });
        QCOMPARE(cleaned, 0);
        QVERIFY(calls.empty());
        for (const std::string& fileName : foreign)
            QVERIFY(std::filesystem::exists(base / fileName));
#endif
    }

    void cleanupScanIsBounded()
    {
#if !defined(_WIN32)
        QSKIP("cleanupDeadProfiles 在非 Windows 恒返回 0");
#else
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path base = toPath(dir.path());

        // 上限 1024：多出来的 marker 这一轮不处理（防止临时目录被刷爆后无限慢）
        constexpr int kTotal = 1030;
        for (int i = 0; i < kTotal; ++i) {
            const std::string name = makeProfileName();
            QVERIFY(writeText(markerPath(base, name), markerJson(name, 999999, "WLAN")));
            QVERIFY(writeText(xmlPath(base, name), "<WLANProfile/>"));
        }

        Calls calls;
        const int cleaned =
            OnlineProfileGuard::cleanupDeadProfiles(base, [&calls](const QString& profileName,
                                                                   const QString& iface) {
                calls.emplace_back(profileName, iface);
            });
        QCOMPARE(cleaned, 1024);
        QCOMPARE(calls.size(), size_t(1024));

        int remaining = 0;
        for (const auto& entry : std::filesystem::directory_iterator(base)) {
            if (entry.path().filename().string().ends_with(".owner.json"))
                ++remaining;
        }
        QCOMPARE(remaining, kTotal - 1024);
#endif
    }
};

QTEST_MAIN(TestOnlineProfileGuard)
#include "test_online_profile_guard.moc"
