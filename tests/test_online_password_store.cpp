// 在线密码存储测试（对标 NeTools PasswordManager，去掉 import/export_json）
//
// set 每次全量写盘；get 缺失返回 nullopt；中文 SSID/密码 UTF-8 原样往返
//（对齐 ensure_ascii=False）。

#include "../src/online/OnlinePasswordStore.h"

#include <QtTest/QtTest>

#include <QTemporaryDir>

using namespace wifitools;

class TestOnlinePasswordStore : public QObject
{
    Q_OBJECT

private slots:
    void getMissingReturnsNullopt()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        OnlinePasswordStore store(dir.filePath("online_passwords.json").toStdWString());
        QVERIFY(!store.get("NoSuchSsid").has_value());
    }

    void setThenReloadPersists()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file =
            std::filesystem::path(dir.path().toStdWString()) / L"online_passwords.json";
        {
            OnlinePasswordStore store(file);
            store.set("TP-LINK_C5BD", "correct horse");
            QCOMPARE(store.get("TP-LINK_C5BD").value_or(""), std::string("correct horse"));
        }
        {
            OnlinePasswordStore reloaded(file);
            QCOMPARE(reloaded.get("TP-LINK_C5BD").value_or(""), std::string("correct horse"));
        }
    }

    void chineseRoundtrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file =
            std::filesystem::path(dir.path().toStdWString()) / L"online_passwords.json";
        {
            OnlinePasswordStore store(file);
            store.set("测试网络", "密码123");
        }
        OnlinePasswordStore reloaded(file);
        QCOMPARE(reloaded.get("测试网络").value_or(""), std::string("密码123"));
    }

    void gbkBytesNormalizedToUtf8()
    {
        // GBK 字节入库 → 以 UTF-8 落盘（e6b58be8af95 = "测试"），不丢成 U+FFFD
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file =
            std::filesystem::path(dir.path().toStdWString()) / L"online_passwords.json";
        const std::string gbkSsid("\xb2\xe2\xca\xd4", 4); // "测试" 的 GBK 字节
        {
            OnlinePasswordStore store(file);
            store.set(gbkSsid, "pw");
        }
        QFile f(QString::fromStdWString(file.wstring()));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray data = f.readAll();
        QVERIFY(data.contains(QByteArray::fromHex("e6b58be8af95")));
        QVERIFY(!data.contains(QByteArray::fromHex("efbfbd")));
    }
};

QTEST_MAIN(TestOnlinePasswordStore)
#include "test_online_password_store.moc"
