// 在线已试记录测试（NeTools 无此概念，是新增的跨次去重）
//
// {SSID:[密码...]} 落盘；开放网络用空串占位；markAttempted 每次全量写盘。

#include "../src/online/OnlineAttemptedStore.h"

#include <QtTest/QtTest>

#include <QTemporaryDir>

using namespace wifitools;

class TestOnlineAttemptedStore : public QObject
{
    Q_OBJECT

private slots:
    void containsEmptyReturnsFalse()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        OnlineAttemptedStore store(dir.filePath("online_attempted.json").toStdWString());
        QVERIFY(!store.contains("TP-LINK_C5BD", "whatever"));
    }

    void markThenContains()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        OnlineAttemptedStore store(dir.filePath("online_attempted.json").toStdWString());
        store.markAttempted("TP-LINK_C5BD", "pw1");
        QVERIFY(store.contains("TP-LINK_C5BD", "pw1"));
        QVERIFY(!store.contains("TP-LINK_C5BD", "pw2"));
        QVERIFY(!store.contains("OtherSsid", "pw1"));
    }

    void reloadPersists()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file =
            std::filesystem::path(dir.path().toStdWString()) / L"online_attempted.json";
        {
            OnlineAttemptedStore store(file);
            store.markAttempted("TP-LINK_C5BD", "pw1");
        }
        OnlineAttemptedStore reloaded(file);
        QVERIFY(reloaded.contains("TP-LINK_C5BD", "pw1"));
    }

    void clearAllEmpties()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file =
            std::filesystem::path(dir.path().toStdWString()) / L"online_attempted.json";
        OnlineAttemptedStore store(file);
        store.markAttempted("TP-LINK_C5BD", "pw1");
        store.clearAll();
        QVERIFY(!store.contains("TP-LINK_C5BD", "pw1"));
        // 落盘也是空的：重载后依然无记录
        OnlineAttemptedStore reloaded(file);
        QVERIFY(!reloaded.contains("TP-LINK_C5BD", "pw1"));
    }

    void openNetworkEmptyStringRoundtrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file =
            std::filesystem::path(dir.path().toStdWString()) / L"online_attempted.json";
        {
            OnlineAttemptedStore store(file);
            store.markAttempted("OpenNet", "");
            QVERIFY(store.contains("OpenNet", ""));
        }
        OnlineAttemptedStore reloaded(file);
        QVERIFY(reloaded.contains("OpenNet", ""));
    }

    void gbkBytesNormalizedToUtf8()
    {
        // GBK 字节入库 → 以 UTF-8 落盘，不丢成 U+FFFD
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file =
            std::filesystem::path(dir.path().toStdWString()) / L"online_attempted.json";
        const std::string gbkPw("\xc3\xdc\xc2\xeb", 4); // "密码" 的 GBK 字节
        {
            OnlineAttemptedStore store(file);
            store.markAttempted("TestNet", gbkPw);
        }
        QFile f(QString::fromStdWString(file.wstring()));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray data = f.readAll();
        QVERIFY(data.contains(QString::fromUtf8("密码").toUtf8()));
        QVERIFY(!data.contains(QByteArray::fromHex("efbfbd")));
    }
};

QTEST_MAIN(TestOnlineAttemptedStore)
#include "test_online_attempted_store.moc"
