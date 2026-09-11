#include <QTest>
#include <QTemporaryDir>
#include <QFile>
#include <QFileInfo>
#include <fstream>
#include "../src/ui/RanApListModel.h"
#include "../src/crypto/CryptoUtils.h"

using namespace wifitools;

class TestRanApListModel : public QObject {
    Q_OBJECT

private:
    static QString line(const QString& mac, const QString& mic,
                        const QString& essidHex =
                            QStringLiteral("48656c6c6f")) {
        return QStringLiteral("WPA*02*") + mic +
               QStringLiteral("*") + mac +
               QStringLiteral("*aabbccddeeff*") + essidHex +
               QLatin1Char('*') +
               QString(64, QLatin1Char('0')) + QLatin1Char('*') +
               QStringLiteral("00*00000000000000000000000000000000*01");
    }
    // type 01（PMKID）9 字段 hc22000 行，用于「已跑过」对照匹配
    static QString pmkidLine(const QString& mac, const QString& pmkid,
                             const QString& essidHex =
                                 QStringLiteral("48656c6c6f")) {
        return QStringLiteral("WPA*01*") + pmkid +
               QStringLiteral("*") + mac +
               QStringLiteral("*aabbccddeeff*") + essidHex +
               QLatin1Char('*') + QString(64, QLatin1Char('0')) +
               QLatin1Char('*') + QStringLiteral("00*") +
               QString(32, QLatin1Char('0')) + QLatin1Char('*') +
               QStringLiteral("00");
    }
    // 由真实 PMK 算出 pmkid，返回 {pmkidHex, pmkHex} 用于构造对照记录与 potfile
    static QString makePmkid() {
        const std::string pmk =
            "aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899";
        const auto bytes = CryptoUtils::calcPmkid(
            CryptoUtils::hexToBytes(pmk),
            CryptoUtils::hexToBytes("001122334455"),
            CryptoUtils::hexToBytes("aabbccddeeff"));
        return QString::fromStdString(CryptoUtils::bytesToHex(bytes));
    }

private slots:
    void testEmpty() {
        RanApListModel model;
        QCOMPARE(model.rowCount(), 0);
        QCOMPARE(model.count(), 0);
        QVERIFY(model.allMacs().isEmpty());
    }

    void testFilePathReload() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        RanApListModel model;
        const QString file = dir.filePath("ran.hc22000");
        model.setFilePath(file);
        QCOMPARE(model.filePath(), file);
        QCOMPARE(model.count(), 0); // 文件不存在 → 空
    }

    void testAppendAndDedup() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        RanApListModel model;
        model.setFilePath(dir.filePath("ran.hc22000"));

        // 追加一条
        QCOMPARE(model.appendRecord(line("001122334455",
                                         QStringLiteral("aa") + QString(30, QLatin1Char('0')))),
                 1);
        QCOMPARE(model.count(), 1);
        QCOMPARE(model.data(model.index(0, 0), RanApListModel::MacRole).toString(),
                 QStringLiteral("001122334455"));
        QCOMPARE(model.data(model.index(0, 0), RanApListModel::EssidRole).toString(),
                 QStringLiteral("Hello"));

        // 追加第二条 + 一批（含一条重复）
        QVariantList lines;
        lines << line("66778899aabb", QStringLiteral("bb") + QString(30, QLatin1Char('0')))
              << line("001122334455", QStringLiteral("cc") + QString(30, QLatin1Char('0'))) // 重复 MAC
              << "invalid garbage line"; // 无效行不计入
        QCOMPARE(model.appendLines(lines), 1);
        QCOMPARE(model.count(), 2);
        QCOMPARE(model.data(model.index(1, 0), RanApListModel::MacRole).toString(),
                 QStringLiteral("66778899aabb"));

        // allMacs 返回规范化 MAC
        QStringList macs = model.allMacs();
        QCOMPARE(macs.size(), 2);
        QVERIFY(macs.contains(QStringLiteral("001122334455")));
        QVERIFY(macs.contains(QStringLiteral("66778899aabb")));

        // allKeys 返回复合键 (MAC + '\x1F' + ESSID)
        QStringList keys = model.allKeys();
        QCOMPARE(keys.size(), 2);
        QVERIFY(keys.contains(QStringLiteral("001122334455\u001FHello")));
        QVERIFY(keys.contains(QStringLiteral("66778899aabb\u001FHello")));

        // 同 MAC 同 ESSID（换大小写）依然去重
        QCOMPARE(model.appendRecord(line("66778899AABB", QStringLiteral("ee") + QString(30, QLatin1Char('0')))),
                 0); // 与已有 66778899aabb/Hello 复合键重复（大小写不敏感）
        QCOMPARE(model.count(), 2);
        // 新 MAC 追加
        QCOMPARE(model.appendRecord(line("0011223344FF", QStringLiteral("dd") + QString(30, QLatin1Char('0')))),
                 1);
        QCOMPARE(model.count(), 3);

        // 同 MAC 不同 ESSID → 视为不同 WiFi，允许追加
        QCOMPARE(model.appendRecord(line("001122334455",
                                         QStringLiteral("ff") + QString(30, QLatin1Char('0')),
                                         QStringLiteral("4368696e61"))), // China
                 1);
        QCOMPARE(model.count(), 4);
        QVERIFY(model.allKeys().contains(
            QStringLiteral("001122334455\u001FChina")));
    }

    void testPersistence() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath("ran.hc22000");

        {
            RanApListModel model;
            model.setFilePath(file);
            QCOMPARE(model.appendRecord(line("001122334455",
                                             QStringLiteral("aa") + QString(30, QLatin1Char('0')))),
                     1);
        }
        {
            // 新实例重新加载：内容持久化
            RanApListModel model;
            model.setFilePath(file);
            QCOMPARE(model.count(), 1);
            QCOMPARE(model.data(model.index(0, 0), RanApListModel::LineRole).toString(),
                     line("001122334455", QStringLiteral("aa") + QString(30, QLatin1Char('0'))));
        }
    }

    void testReloadAfterExternalWrite() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath("ran.hc22000");

        RanApListModel model;
        model.setFilePath(file);
        QCOMPARE(model.count(), 0);

        // 模拟管线末尾自动追加：外部（后台线程）直接写盘追加两条
        const QString l1 = line("001122334455", QStringLiteral("aa") + QString(30, QLatin1Char('0')));
        const QString l2 = line("66778899aabb", QStringLiteral("bb") + QString(30, QLatin1Char('0')));
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write((l1 + "\n" + l2 + "\n").toUtf8());
        f.close();

        // 视图未刷新（旧数据），reload() 后应反映外部写入
        QCOMPARE(model.count(), 0);
        QVERIFY(model.reload());
        QCOMPARE(model.count(), 2);
        QCOMPARE(model.data(model.index(0, 0), RanApListModel::MacRole).toString(),
                 QStringLiteral("001122334455"));
        QCOMPARE(model.data(model.index(1, 0), RanApListModel::MacRole).toString(),
                 QStringLiteral("66778899aabb"));
    }

    void testRemoveRowAndClear() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath("ran.hc22000");

        RanApListModel model;
        model.setFilePath(file);
        model.appendRecord(line("001122334455", QStringLiteral("aa") + QString(30, QLatin1Char('0'))));
        model.appendRecord(line("66778899aabb", QStringLiteral("bb") + QString(30, QLatin1Char('0'))));
        QCOMPARE(model.count(), 2);

        // 删除一行 → 另一行保留（重写文件后重新加载一致）
        QVERIFY(model.removeRow(0));
        QCOMPARE(model.count(), 1);
        QCOMPARE(model.data(model.index(0, 0), RanApListModel::MacRole).toString(),
                 QStringLiteral("66778899aabb"));

        RanApListModel reloaded;
        reloaded.setFilePath(file);
        QCOMPARE(reloaded.count(), 1);
        QCOMPARE(reloaded.data(reloaded.index(0, 0), RanApListModel::MacRole).toString(),
                 QStringLiteral("66778899aabb"));

        // 清空 → 文件删除、列表空
        QVERIFY(model.clear());
        QCOMPARE(model.count(), 0);
        QVERIFY(!QFile::exists(file));
    }

    void testRemoveRecord() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath("ran.hc22000");

        RanApListModel model;
        model.setFilePath(file);
        model.appendRecord(line("001122334455", QStringLiteral("aa") + QString(30, QLatin1Char('0'))));
        model.appendRecord(line("66778899AABB", QStringLiteral("bb") + QString(30, QLatin1Char('0'))));
        model.appendRecord(line("001122334455", QStringLiteral("ff") + QString(30, QLatin1Char('0')),
                                QStringLiteral("4368696e61"))); // 同 MAC 不同 ESSID → China
        QCOMPARE(model.count(), 3);

        // mac 大小写/分隔符不敏感：移除 66778899AABB / Hello → 删除 66778899aabb 那条
        QVERIFY(model.removeRecord("66:77:88:99:AA:BB", QStringLiteral("Hello")));
        QCOMPARE(model.count(), 2);
        // 同 MAC 但不同 ESSID 的条目不受影响
        QVERIFY(model.allKeys().contains(QStringLiteral("001122334455\u001FChina")));
        QVERIFY(model.allKeys().contains(QStringLiteral("001122334455\u001FHello")));

        // 未找到 → false，列表不变
        QVERIFY(!model.removeRecord("001122334455", QStringLiteral("HelloX")));
        QCOMPARE(model.count(), 2);

        // 移除最后一条 → 文件被删除
        QVERIFY(model.removeRecord("001122334455", QStringLiteral("Hello")));
        QVERIFY(model.removeRecord("001122334455", QStringLiteral("China")));
        QCOMPARE(model.count(), 0);
        QVERIFY(!QFile::exists(file));

        // 重载一致性：逐条追加再删后文件内容正确
        RanApListModel model2;
        model2.setFilePath(file);
        model2.appendRecord(line("001122334455", QStringLiteral("aa") + QString(30, QLatin1Char('0'))));
        model2.appendRecord(line("66778899aabb", QStringLiteral("bb") + QString(30, QLatin1Char('0'))));
        QVERIFY(model2.removeRecord("001122334455", QStringLiteral("Hello")));
        RanApListModel reloaded;
        reloaded.setFilePath(file);
        QCOMPARE(reloaded.count(), 1);
        QCOMPARE(reloaded.data(reloaded.index(0, 0), RanApListModel::MacRole).toString(),
                 QStringLiteral("66778899aabb"));
    }

    void testAppendFiles() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // 准备源文件：两条有效 + 一条无效行
        const QString src = dir.filePath(QStringLiteral("源.hc22000"));
        QFile f(src);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write((line("001122334455", QStringLiteral("aa") + QString(30, QLatin1Char('0'))) + "\n" +
                 "invalid garbage line\n" +
                 line("66778899aabb", QStringLiteral("bb") + QString(30, QLatin1Char('0'))) + "\n")
                    .toUtf8());
        f.close();

        RanApListModel model;
        model.setFilePath(dir.filePath("ran.hc22000"));

        // URL 形式路径（拖拽 drop.urls 为 file:/// 前缀）追加
        const QString url = "file:///" + src;
        QCOMPARE(model.appendFiles(QVariantList{ url }), 2);
        QCOMPARE(model.count(), 2);
        QCOMPARE(model.data(model.index(0, 0), RanApListModel::MacRole).toString(),
                 QStringLiteral("001122334455"));
        QCOMPARE(model.data(model.index(1, 0), RanApListModel::MacRole).toString(),
                 QStringLiteral("66778899aabb"));

        // 本地路径重复追加 → MAC 去重，不再新增
        QCOMPARE(model.appendFiles(QVariantList{ src }), 0);
        QCOMPARE(model.count(), 2);

        // 文件不存在 → 0，不崩溃
        QCOMPARE(model.appendFiles(QVariantList{ dir.filePath("missing.hc22000") }), 0);
        QCOMPARE(model.count(), 2);

        // 当前列表已有 MAC 与文件内容重复 → 追加其余
        QVariantList withDup;
        withDup << src << dir.filePath("missing.hc22000");
        QCOMPARE(model.appendFiles(withDup), 0);
        QCOMPARE(model.count(), 2);
    }

    void testAppendWithoutPath() {
        RanApListModel model;
        // 未设置文件路径 → 不追加
        QCOMPARE(model.appendRecord(line("001122334455",
                                         QStringLiteral("aa") + QString(30, QLatin1Char('0')))),
                 0);
        QCOMPARE(model.count(), 0);
    }

    void testAppendCreatesParentDir() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // 父目录不存在时也能追加（自动创建）
        const QString file = dir.filePath("nonexistent-sub/ran.hc22000");
        RanApListModel model;
        model.setFilePath(file);
        QCOMPARE(model.appendRecord(line("001122334455",
                                         QStringLiteral("aa") + QString(30, QLatin1Char('0')))),
                 1);
        QCOMPARE(model.count(), 1);
        QVERIFY(QFile::exists(file));
    }

    void testNonAsciiPath() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // 回归：libc++(Windows "C" locale) 下窄字符路径构造会抛
        // filesystem_error("__char_to_wide: Illegal byte sequence")。
        // 必须走宽字符路径（PathUtils::toPath），含中文路径也不崩溃。
        const QString file = dir.filePath(QStringLiteral("跑过的/中文名.hc22000"));
        RanApListModel model;
        model.setFilePath(file);
        QCOMPARE(model.appendRecord(line("001122334455",
                                         QStringLiteral("aa") + QString(30, QLatin1Char('0')))),
                 1);
        QCOMPARE(model.count(), 1);
        QVERIFY(QFile::exists(file));

        RanApListModel reloaded;
        reloaded.setFilePath(file);
        QCOMPARE(reloaded.count(), 1);
        QCOMPARE(reloaded.allMacs(),
                 QStringList{ QStringLiteral("001122334455") });
        QVERIFY(reloaded.removeRow(0));
        QVERIFY(reloaded.clear());
    }

    void testCrackedFileReloadFiveField() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // 5 字段清单格式：含密码；$HEX ESSID 解码为可打印文本
        const QString file = dir.filePath("cracked.txt");
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write(QStringLiteral(
                    "f739220610c270239273bf8f4dc41180:3c6801ccf294:0a09c1a85be3:MIFI-F294:1234567890\n"
                    "aa00000000000000000000000000000000:001122334455:aabbccddeeff:"
                    "$HEX[d5e9bfcdbec6b5ea5f3547]:pass中文\n")
                    .toUtf8());
        f.close();

        RanApListModel model;
        model.setFilePath(file);
        QVERIFY(model.reload());
        QCOMPARE(model.count(), 2);
        QCOMPARE(model.data(model.index(0, 0), RanApListModel::MacRole).toString(),
                 QStringLiteral("3c6801ccf294"));
        QCOMPARE(model.data(model.index(0, 0), RanApListModel::PasswordRole).toString(),
                 QStringLiteral("1234567890"));
        QCOMPARE(model.data(model.index(1, 0), RanApListModel::PasswordRole).toString(),
                 QStringLiteral("pass中文"));
        // $HEX 内 hex 解码（中文 GBK → UTF-8），不再显示 $HEX 原样
        const QString essid = model.data(model.index(1, 0), RanApListModel::EssidRole).toString();
        QVERIFY(essid.contains(QString("$HEX")) == false);
        QVERIFY(!essid.isEmpty());
        // LineRole 重新序列化为 5 字段（同一行往返不变）
        QCOMPARE(model.data(model.index(0, 0), RanApListModel::LineRole).toString(),
                 QStringLiteral("f739220610c270239273bf8f4dc41180:3c6801ccf294:0a09c1a85be3:MIFI-F294:1234567890"));
    }

    void testAppendCrackedRecords() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        RanApListModel model;
        model.setFilePath(dir.filePath("cracked.txt"));

        QVariantList records;
        QVariantMap a;
        a[QStringLiteral("line")] =
            line("001122334455", QStringLiteral("aa") + QString(30, QLatin1Char('0')));
        a[QStringLiteral("password")] = QStringLiteral("secret1");
        records << a;
        QCOMPARE(model.appendCrackedRecords(records), 1);
        QCOMPARE(model.count(), 1);
        QCOMPARE(model.data(model.index(0, 0), RanApListModel::PasswordRole).toString(),
                 QStringLiteral("secret1"));
        // 复合键去重（同 MAC+ESSID）→ 返回 0，内容不变
        QCOMPARE(model.appendCrackedRecords(records), 0);
        QCOMPARE(model.count(), 1);
        // line 为空 → 忽略
        QVariantMap bad;
        bad[QStringLiteral("line")] = QString();
        bad[QStringLiteral("password")] = QStringLiteral("x");
        QCOMPARE(model.appendCrackedRecords(QVariantList{ bad }), 0);
    }

    void testAppendCrackedFilesPasswordTxt() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // password.txt（5 字段直解析）→ 追加，含去重
        const QString src = dir.filePath("password.txt");
        QFile f(src);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write(QStringLiteral(
                    "f739220610c270239273bf8f4dc41180:3c6801ccf294:0a09c1a85be3:MIFI-F294:pw1\n"
                    "bb00000000000000000000000000000000:66778899aabb:aabbccddeeff:MIFI-F294:pw2\n")
                    .toUtf8());
        f.close();

        RanApListModel model;
        model.setFilePath(dir.filePath("cracked.txt"));
        QCOMPARE(model.appendCrackedFiles(QVariantList{ src }), 2);
        QCOMPARE(model.count(), 2);
        QCOMPARE(model.data(model.index(1, 0), RanApListModel::PasswordRole).toString(),
                 QStringLiteral("pw2"));
        // 重复再拽 → 0
        QCOMPARE(model.appendCrackedFiles(QVariantList{ "file:///" + src }), 0);
        QCOMPARE(model.count(), 2);

        // 拒绝 hc22000 / 缺失文件 → 0
        QCOMPARE(model.appendCrackedFiles(QVariantList{
                     dir.filePath("some.hc22000"), dir.filePath("missing.txt") }),
                 0);
        QCOMPARE(model.count(), 2);
    }

    void testAppendCrackedFilesPotfile() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // potfile → 对「已跑过」记录加密学匹配后追加
        const QString pmkidHex = makePmkid();
        const QString pmkHex =
            QStringLiteral("aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899");
        const QString essidHex = QStringLiteral("48656c6c6f"); // Hello

        const QString ranFile = dir.filePath("ran.hc22000");
        // 「已跑过」文件由跑过卡维护（独立实例），已破解卡只读它做加密学匹配
        {
            RanApListModel ran;
            ran.setFilePath(ranFile);
            QCOMPARE(ran.appendRecord(pmkidLine("001122334455", pmkidHex, essidHex)), 1);
        }
        RanApListModel model;
        model.setFilePath(dir.filePath("cracked.txt"));
        model.setRanFilePath(ranFile);

        // potfile：field1=PMK（无 MAC，只能加密学匹配）
        const QString pot = dir.filePath("hashcat.potfile");
        {
            std::ofstream out(pot.toStdString(), std::ios::binary);
            out << pmkHex.toStdString() << "*" << essidHex.toStdString()
                << ":password123\n";
        }
        QCOMPARE(model.appendCrackedFiles(QVariantList{ pot }), 1);
        QCOMPARE(model.count(), 1);
        QCOMPARE(model.data(model.index(0, 0), RanApListModel::MacRole).toString(),
                 QStringLiteral("001122334455"));
        QCOMPARE(model.data(model.index(0, 0), RanApListModel::PasswordRole).toString(),
                 QStringLiteral("password123"));
        // potfile 重复导入 → 复合键去重
        QCOMPARE(model.appendCrackedFiles(QVariantList{ pot }), 0);
    }

    void testCrackedFilePersisted() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath("跑过的/cracked.txt"); // 父目录不存在
        {
            RanApListModel model;
            model.setFilePath(file);
            QVariantList records;
            QVariantMap a;
            a[QStringLiteral("line")] =
                line("001122334455", QStringLiteral("aa") + QString(30, QLatin1Char('0')));
            a[QStringLiteral("password")] = QStringLiteral("pw");
            records << a;
            QCOMPARE(model.appendCrackedRecords(records), 1);
        }
        // 落盘 5 字段 + 重载一致
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly | QIODevice::Text));
        const QString content = QString::fromUtf8(f.readAll());
        f.close();
        QVERIFY(content.contains(QStringLiteral(":pw\n")));
        QVERIFY(!content.contains(QStringLiteral("WPA*")));

        RanApListModel reloaded;
        reloaded.setFilePath(file);
        QCOMPARE(reloaded.count(), 1);
        QCOMPARE(reloaded.data(reloaded.index(0, 0), RanApListModel::PasswordRole).toString(),
                 QStringLiteral("pw"));
    }
};

QTEST_MAIN(TestRanApListModel)
#include "test_ranap_list_model.moc"