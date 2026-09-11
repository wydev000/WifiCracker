#include <QtTest>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QVariantMap>

#include "../src/crypto/CryptoUtils.h"
#include "../src/ui/WifiListModel.h"

using namespace wifitools;

namespace {
struct PmkidFixture {
    QString pmkHex;
    QString essidHex;
};

PmkidFixture pmkidFixture()
{
    const char* essidHex = "48656c6c6f576f726c64";
    const char* macAp = "001122334455";
    const char* macSta = "aabbccddeeff";
    CryptoUtils::ByteVec pmk(32, 0x41);
    const auto pmkid = CryptoUtils::calcPmkid(
        pmk, CryptoUtils::hexToBytes(macAp), CryptoUtils::hexToBytes(macSta));
    return {
        QString::fromLatin1(
            QByteArray(reinterpret_cast<const char*>(pmk.data()), int(pmk.size()))
                .toHex()),
        QString::fromLatin1(essidHex)};
}

QString pmkidRecordLine()
{
    const PmkidFixture fx = pmkidFixture();
    const char* macAp = "001122334455";
    const char* macSta = "aabbccddeeff";
    CryptoUtils::ByteVec pmk(32, 0x41);
    const auto pmkid = CryptoUtils::calcPmkid(
        pmk, CryptoUtils::hexToBytes(macAp), CryptoUtils::hexToBytes(macSta));
    const auto pmkidHex =
        QByteArray(reinterpret_cast<const char*>(pmkid.data()), int(pmkid.size()))
            .toHex();
    return QString("WPA*01*%1*%2*%3*%4*%5*00*%6*00")
        .arg(QString::fromLatin1(pmkidHex), macAp, macSta, fx.essidHex,
             QString(64, QLatin1Char('0')), QString(32, QLatin1Char('0')));
}

/// password.txt 同款 5 字段行：field1=pmkid:macAp:macSta:essid:password
/// （ESSID 为可打印 ASCII 不含 ':'，按文本写入；与 CrackedListParser 序列化一致）
QString passwordTxtLine()
{
    const PmkidFixture fx = pmkidFixture();
    const char* macAp = "001122334455";
    const char* macSta = "aabbccddeeff";
    CryptoUtils::ByteVec pmk(32, 0x41);
    const auto pmkid = CryptoUtils::calcPmkid(
        pmk, CryptoUtils::hexToBytes(macAp), CryptoUtils::hexToBytes(macSta));
    const auto pmkidHex =
        QByteArray(reinterpret_cast<const char*>(pmkid.data()), int(pmkid.size()))
            .toHex();
    return QString("%1:%2:%3:HelloWorld:secret123")
        .arg(QString::fromLatin1(pmkidHex), macAp, macSta);
}
} // namespace

class TestWifiListModel : public QObject {
    Q_OBJECT
private slots:
    void exportCrackedWritesNameAndPassword();
    void exportCrackedSkipsUncracked();
    void exportCrackedExcludesDisabled();
    void exportCrackedSanitizesEssid();
    void exportCrackedBorrowsPasswordFromPasswordTxt();
    void exportCrackedBorrowsFromCrackedTxt();
    void exportCrackedEmptyPasswordTxtLeavesNameOnly();
    void exportCrackedReturnsZeroAndCreatesNoFile();
    void exportCrackedReturnsMinusOneOnBadPath();
    void sameMacDifferentEssidAreDistinct();
    void syncCrackedFromKeysBackfillsPasswords();
    void exportCrackedLaterPasswordWins();
};

static QString readAll(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return QString();
    return QString::fromUtf8(f.readAll());
}

void TestWifiListModel::exportCrackedWritesNameAndPassword()
{
    WifiListModel model;
    model.addRecord("AA:BB:CC:DD:EE:01", "MyWifi", "a.cap", "line1");
    model.addRecord("AA:BB:CC:DD:EE:02", "Other", "a.cap", "line2");
    model.setCracked("AA:BB:CC:DD:EE:01", "p@ss");
    model.setCracked("AA:BB:CC:DD:EE:02", "1234");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString out = dir.filePath("cracked.txt");
    QCOMPARE(model.exportCracked(out), 2);

    QFile raw(out);
    QVERIFY(raw.open(QIODevice::ReadOnly));
    QVERIFY(raw.readAll().startsWith(QByteArray("\xEF\xBB\xBF"))); // UTF-8 BOM

    const QString content = readAll(out);
    QVERIFY(content.contains("MyWifi\tp@ss"));
    QVERIFY(content.contains("Other\t1234"));
    // 只含「名字\t密码」，不含 MAC、hc22000 原始行
    QVERIFY(!content.contains("AA:BB:CC"));
    QVERIFY(!content.contains("line1"));
}

void TestWifiListModel::exportCrackedSkipsUncracked()
{
    WifiListModel model;
    model.addRecord("AA:BB:CC:DD:EE:01", "Cracked", "a.cap", "l1");
    model.addRecord("AA:BB:CC:DD:EE:02", "NoPwd", "a.cap", "l2");
    model.addRecord("AA:BB:CC:DD:EE:03", "Uncracked", "a.cap", "l3");
    model.setCracked("AA:BB:CC:DD:EE:01", "secret");
    model.setCracked("AA:BB:CC:DD:EE:02", ""); // 已破解但无密码：只导出名字
    // EE:03 未破解：不导出

    QTemporaryDir dir;
    const QString out = dir.filePath("cracked.txt");
    QCOMPARE(model.exportCracked(out), 2);

    const QString content = readAll(out);
    QVERIFY(content.contains("Cracked\tsecret"));
    QVERIFY(content.contains("NoPwd"));
    QVERIFY(!content.contains("NoPwd\t")); // 无密码不写空制表符
    QVERIFY(!content.contains("Uncracked"));
}

void TestWifiListModel::exportCrackedExcludesDisabled()
{
    WifiListModel model;
    model.addRecord("AA:BB:CC:DD:EE:01", "A", "a.cap", "l1");
    model.addRecord("AA:BB:CC:DD:EE:02", "B", "b.cap", "l2");
    model.setCracked("AA:BB:CC:DD:EE:01", "p1");
    model.setCracked("AA:BB:CC:DD:EE:02", "p2");
    model.updateEnabledState({"a.cap"}); // 只勾选 a.cap，B 被禁用（不在列表显示）

    QTemporaryDir dir;
    const QString out = dir.filePath("cracked.txt");
    QCOMPARE(model.exportCracked(out), 1);

    const QString content = readAll(out);
    QVERIFY(content.contains("A\tp1"));
    QVERIFY(!content.contains("B"));
}

void TestWifiListModel::exportCrackedSanitizesEssid()
{
    WifiListModel model;
    model.addRecord("AA:BB:CC:DD:EE:01", "Bad\nName\tTab", "a.cap", "l1");
    model.setCracked("AA:BB:CC:DD:EE:01", "pwd");

    QTemporaryDir dir;
    const QString out = dir.filePath("cracked.txt");
    QCOMPARE(model.exportCracked(out), 1);

    const QString content = readAll(out);
    QVERIFY(content.contains("Bad Name Tab\tpwd"));
}

void TestWifiListModel::exportCrackedBorrowsPasswordFromPasswordTxt()
{
    // 绿标来自「已破解文件」同步时模型内无密码；导出应能从 password.txt 补齐
    const QString line = pmkidRecordLine();
    const QString pwdLine = passwordTxtLine();

    WifiListModel model;
    // ESSID 需与记录/password.txt 一致（复合键按 MAC+ESSID 匹配），本用例为 HelloWorld
    model.addRecord("00:11:22:33:44:55", "HelloWorld", "a.cap", line);
    model.setCracked("00:11:22:33:44:55", ""); // 绿标但无密码

    QTemporaryDir dir;
    const QString pwdTxt = dir.filePath("password.txt");
    QFile pf(pwdTxt);
    QVERIFY(pf.open(QIODevice::WriteOnly | QIODevice::Append));
    pf.write(pwdLine.toUtf8() + '\n');
    pf.close();

    const QString out = dir.filePath("cracked.txt");
    QCOMPARE(model.exportCracked(out, pwdTxt), 1);
    QVERIFY(readAll(out).contains("HelloWorld\tsecret123"));
}

void TestWifiListModel::exportCrackedBorrowsFromCrackedTxt()
{
    // cracked.txt（绿色唯一真相源）自带密码；password.txt 缺失时应从它补
    const QString line = pmkidRecordLine();
    const QString pwdLine = passwordTxtLine();

    WifiListModel model;
    model.addRecord("00:11:22:33:44:55", "HelloWorld", "a.cap", line);
    model.setCracked("00:11:22:33:44:55", "");

    QTemporaryDir dir;
    const QString crackedTxt = dir.filePath("cracked.txt");
    QFile cf(crackedTxt);
    QVERIFY(cf.open(QIODevice::WriteOnly | QIODevice::Append));
    cf.write(pwdLine.toUtf8() + '\n');
    cf.close();

    const QString out = dir.filePath("导出.txt");
    // password.txt 传不存在路径，靠 cracked.txt（第三参）补齐
    QCOMPARE(model.exportCracked(out, dir.filePath("missing.txt"), crackedTxt),
             1);
    QVERIFY(readAll(out).contains("HelloWorld\tsecret123"));
}

void TestWifiListModel::exportCrackedEmptyPasswordTxtLeavesNameOnly()
{
    // 两个清单都不含该 AP 密码时，只导出名字（与旧 potfile 缺失行为一致）
    const QString line = pmkidRecordLine();

    WifiListModel model;
    model.addRecord("00:11:22:33:44:55", "HelloWorld", "a.cap", line);
    model.setCracked("00:11:22:33:44:55", "");

    QTemporaryDir dir;
    const QString out = dir.filePath("cracked.txt");
    QCOMPARE(model.exportCracked(out), 1);
    QVERIFY(readAll(out).contains("HelloWorld"));
    QVERIFY(!readAll(out).contains("HelloWorld\t"));
}

void TestWifiListModel::exportCrackedReturnsZeroAndCreatesNoFile()
{
    WifiListModel model;
    QTemporaryDir dir;
    const QString out = dir.filePath("none.txt");
    QCOMPARE(model.exportCracked(out), 0);
    QVERIFY(!QFile::exists(out));
}

void TestWifiListModel::exportCrackedReturnsMinusOneOnBadPath()
{
    WifiListModel model;
    model.addRecord("AA:BB:CC:DD:EE:01", "X", "a.cap", "l1");
    model.setCracked("AA:BB:CC:DD:EE:01", "pwd");
    QCOMPARE(model.exportCracked(QString()), -1);
}

void TestWifiListModel::sameMacDifferentEssidAreDistinct()
{
    WifiListModel model;
    model.addRecord("AA:BB:CC:DD:EE:01", "WifiA", "a.cap");
    // 同一 MAC 不同名字 → 视为不同 WiFi，各自入列
    model.addRecord("AA:BB:CC:DD:EE:01", "WifiB", "b.cap");
    QCOMPARE(model.rowCount(), 2);
    // 完全相同（同 MAC 同名字）→ 去重
    model.addRecord("AA:BB:CC:DD:EE:01", "WifiA", "c.cap");
    QCOMPARE(model.rowCount(), 2);

    // setSkipped 复合键只命中同 MAC 同名字的项
    model.setSkipped(QStringList{ QStringLiteral("aabbccddee01\u001FWifiA") });
    QCOMPARE(model.data(model.index(0, 0), WifiListModel::SkippedRole).toBool(),
             true);
    QCOMPARE(model.data(model.index(1, 0), WifiListModel::SkippedRole).toBool(),
             false);

    // 复合键刷绿同理：同 MAC 不同名字不误标
    model.syncCrackedFromKeys(
        QStringList{ QStringLiteral("aabbccddee01\u001FWifiA") });
    QCOMPARE(model.data(model.index(0, 0), WifiListModel::CrackedRole).toBool(),
             true);
    QCOMPARE(model.data(model.index(1, 0), WifiListModel::CrackedRole).toBool(),
             false);
    QCOMPARE(model.crackedCount(), 1);
}

void TestWifiListModel::syncCrackedFromKeysBackfillsPasswords()
{
    WifiListModel model;
    model.addRecord("AA:BB:CC:DD:EE:01", "WifiA", "a.cap", "line1");

    // 标绿同时按密码映射同轮回填
    model.syncCrackedFromKeys(
        QStringList{ QStringLiteral("aabbccddee01\u001FWifiA") },
        QVariantMap{ { QStringLiteral("aabbccddee01\u001FWifiA"),
                       QStringLiteral("secret") } });
    QCOMPARE(model.data(model.index(0, 0), WifiListModel::CrackedRole).toBool(),
             true);
    QCOMPARE(model.data(model.index(0, 0), WifiListModel::PasswordRole)
                 .toString(),
             QStringLiteral("secret"));

    // 已绿且已有密码：空映射重同步不得清密码（仅 shouldBe=false 才清）
    model.syncCrackedFromKeys(
        QStringList{ QStringLiteral("aabbccddee01\u001FWifiA") }, {});
    QCOMPARE(model.data(model.index(0, 0), WifiListModel::CrackedRole).toBool(),
             true);
    QCOMPARE(model.data(model.index(0, 0), WifiListModel::PasswordRole)
                 .toString(),
             QStringLiteral("secret"));

    // 键从集合移除 → 恢复未破解并清密码
    model.syncCrackedFromKeys({}, QVariantMap{});
    QCOMPARE(model.data(model.index(0, 0), WifiListModel::CrackedRole).toBool(),
             false);
    QCOMPARE(model.data(model.index(0, 0), WifiListModel::PasswordRole)
                 .toString(),
             QString());
}

void TestWifiListModel::exportCrackedLaterPasswordWins()
{
    // 同一复合键在两个清单出现不同密码：password.txt 后并入并覆盖 cracked.txt
    // 旧值（hashcat 实时输出「越新越好」）
    const QString line = pmkidRecordLine();
    const QString pwdLine = passwordTxtLine();
    const auto parts = pwdLine.split(QLatin1Char(':'));
    QVERIFY(parts.size() >= 5);
    const QString head =
        parts.at(0) + QLatin1Char(':') + parts.at(1) + QLatin1Char(':')
        + parts.at(2) + QLatin1Char(':') + parts.at(3) + QLatin1Char(':');
    const QString lineOld = head + QStringLiteral("oldpwd");
    const QString lineNew = head + QStringLiteral("newpwd");

    WifiListModel model;
    model.addRecord("00:11:22:33:44:55", "HelloWorld", "a.cap", line);
    model.setCracked("00:11:22:33:44:55", ""); // 绿标但无密码

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString crackedTxt = dir.filePath("cracked.txt");
    QFile cf(crackedTxt);
    QVERIFY(cf.open(QIODevice::WriteOnly | QIODevice::Append));
    cf.write(lineOld.toUtf8() + '\n');
    cf.close();

    const QString pwdTxt = dir.filePath("password.txt");
    QFile pf(pwdTxt);
    QVERIFY(pf.open(QIODevice::WriteOnly | QIODevice::Append));
    pf.write(lineNew.toUtf8() + '\n');
    pf.close();

    const QString out = dir.filePath("export.txt");
    QCOMPARE(model.exportCracked(out, pwdTxt, crackedTxt), 1);
    const QString content = readAll(out);
    QVERIFY(content.contains("HelloWorld\tnewpwd"));
    QVERIFY(!content.contains("oldpwd"));
}

QTEST_MAIN(TestWifiListModel)
#include "test_wifi_list_model.moc"
