#include <QtTest>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include "../src/ui/CrackTargetTreeModel.h"
#include "../src/tools/HcxHashTool.h"
#include "../src/tools/PcapConverter.h"
#include "../src/utils/PathUtils.h"

using namespace wifitools;

namespace {

// PMKID 格式 (score 50)
QString makePmkidLine(const QString& macAp, const QString& essidHex)
{
    return QStringLiteral("WPA*01*4d4fe7aac3a2cecab195321ceb99a7d0*%1*aabbccddeeff*%2***")
        .arg(macAp, essidHex);
}

// EAPOL 格式 msgpair 01 (score 30)
QString makeEapolLine(const QString& macAp, const QString& essidHex)
{
    return QStringLiteral("WPA*02*01*%1*aabbccddeeff*%2*"
                          "0000000000000000000000000000000000000000000000000000000000000000*"
                          "0100000c43747374200000000000000000000000000000000000000000000000"
                          "0000000000000000000000000000000000000000000000000000000000000000"
                          "0000000000000000000000000000000000000000000000000000000000000000"
                          "0000000000*01")
        .arg(macAp, essidHex);
}

} // namespace

class TestCrackTargetTreeModel : public QObject {
    Q_OBJECT

private slots:
    void testAddFilesAndClear() {
        CrackTargetTreeModel model;
        QCOMPARE(model.fileCount(), 0);
        QCOMPARE(model.rowCount(), 0);

        model.addFiles({QStringLiteral("C:/caps/home.pcap"), QStringLiteral("C:/caps/office.cap")});
        QCOMPARE(model.fileCount(), 2);
        QCOMPARE(model.rowCount(), 2);

        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::NodeTypeRole).toInt(), int(NodeType::File));
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::FileNameRole).toString(), QStringLiteral("home.pcap"));
        QCOMPARE(model.data(model.index(1, 0), CrackTargetTreeModel::FileNameRole).toString(), QStringLiteral("office.cap"));
        QCOMPARE(model.allEnabled(), true);

        model.clear();
        QCOMPARE(model.fileCount(), 0);
        QCOMPARE(model.rowCount(), 0);
    }

    void testAddRecordAndHierarchy() {
        CrackTargetTreeModel model;
        model.addFiles({QStringLiteral("C:/caps/home.pcap")});

        const QString line1 = makePmkidLine(QStringLiteral("001122334455"), QStringLiteral("486f6d6557694669")); // HomeWiFi
        const QString line2 = makeEapolLine(QStringLiteral("223344556677"), QStringLiteral("4775657374"));     // Guest
        model.addRecord(QStringLiteral("001122334455"), QStringLiteral("HomeWiFi"), QStringLiteral("C:/caps/home.pcap"), line1);
        model.addRecord(QStringLiteral("223344556677"), QStringLiteral("Guest"), QStringLiteral("C:/caps/home.pcap"), line2);

        QCOMPARE(model.fileCount(), 1);
        QCOMPARE(model.allWifiCount(), 2);
        QCOMPARE(model.totalCount(), 2);
        // 1 个父节点 + 2 个展开的子节点 = 3 行
        QCOMPARE(model.rowCount(), 3);

        // 折叠父节点
        model.setExpanded(0, false);
        QCOMPARE(model.rowCount(), 1); // 仅父节点

        model.setExpanded(0, true);
        QCOMPARE(model.rowCount(), 3);

        // 验证子项 MAC 规范化展示
        QCOMPARE(model.data(model.index(1, 0), CrackTargetTreeModel::MacFormattedRole).toString(),
                 QStringLiteral("00:11:22:33:44:55"));
        QCOMPARE(model.data(model.index(1, 0), CrackTargetTreeModel::HandshakeTypeRole).toString(),
                 QStringLiteral("PMKID"));
        QCOMPARE(model.data(model.index(1, 0), CrackTargetTreeModel::QualityScoreRole).toInt(), 50);

        QCOMPARE(model.data(model.index(2, 0), CrackTargetTreeModel::HandshakeTypeRole).toString(),
                 QStringLiteral("EAPOL"));
        QCOMPARE(model.data(model.index(2, 0), CrackTargetTreeModel::QualityScoreRole).toInt(), 30);
    }

    void testDuplicateQualityAssessmentAndIgnore() {
        CrackTargetTreeModel model;
        model.addFiles({QStringLiteral("C:/caps/old.cap"), QStringLiteral("C:/caps/new.pcap")});

        // 相同的 AP (001122334455, CMCC-1234) 分别在 old.cap(EAPOL 30分) 与 new.pcap(PMKID 50分)
        const QString eapolLine = makeEapolLine(QStringLiteral("001122334455"), QStringLiteral("434d43432d31323334"));
        const QString pmkidLine = makePmkidLine(QStringLiteral("001122334455"), QStringLiteral("434d43432d31323334"));

        model.addRecord(QStringLiteral("001122334455"), QStringLiteral("CMCC-1234"), QStringLiteral("C:/caps/old.cap"), eapolLine);
        model.addRecord(QStringLiteral("001122334455"), QStringLiteral("CMCC-1234"), QStringLiteral("C:/caps/new.pcap"), pmkidLine);

        // 默认 hideDuplicates = true
        QCOMPARE(model.hideDuplicates(), true);
        QCOMPARE(model.allWifiCount(), 2);
        QCOMPARE(model.totalCount(), 1); // 唯一下发目标只有 1 个

        // enabledLines 必须自动忽略次优项，只提交 1 条最高质量的 PMKID
        const QStringList lines = model.enabledLines();
        QCOMPARE(lines.size(), 1);
        QCOMPARE(lines[0], pmkidLine);

        // 取消隐藏重复项，展示 2 个文件 + 2 个 WiFi = 4 行
        model.setHideDuplicates(false);
        QCOMPARE(model.rowCount(), 4);

        // 检查 old.cap 中的子项标记为 duplicate
        QCOMPARE(model.data(model.index(1, 0), CrackTargetTreeModel::DuplicateRole).toBool(), true);
        QCOMPARE(model.data(model.index(1, 0), CrackTargetTreeModel::StatusRole).toString(), QStringLiteral("重复"));

        // 检查 new.pcap 中的子项标记为主项 (!duplicate)
        QCOMPARE(model.data(model.index(3, 0), CrackTargetTreeModel::DuplicateRole).toBool(), false);
        QCOMPARE(model.data(model.index(3, 0), CrackTargetTreeModel::StatusRole).toString(), QStringLiteral("待跑"));

        // 模拟用户删除了包含主项的 new.pcap 文件（索引 1）
        model.removeFile(1);
        QCOMPARE(model.fileCount(), 1);
        // old.cap 中的项自动提升为主项！
        QCOMPARE(model.totalCount(), 1);
        const QStringList fallbackLines = model.enabledLines();
        QCOMPARE(fallbackLines.size(), 1);
        QCOMPARE(fallbackLines[0], eapolLine);
    }

    void testParentChildCascade() {
        CrackTargetTreeModel model;
        model.addFiles({QStringLiteral("C:/caps/home.pcap")});

        const QString line1 = makePmkidLine(QStringLiteral("001122334455"), QStringLiteral("5769666931"));
        const QString line2 = makePmkidLine(QStringLiteral("001122334466"), QStringLiteral("5769666932"));
        model.addRecord(QStringLiteral("001122334455"), QStringLiteral("Wifi1"), QStringLiteral("C:/caps/home.pcap"), line1);
        model.addRecord(QStringLiteral("001122334466"), QStringLiteral("Wifi2"), QStringLiteral("C:/caps/home.pcap"), line2);

        // 初始全选
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::EnabledRole).toBool(), true);
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::PartiallyCheckedRole).toBool(), false);

        // 取消勾选第 1 个子项
        model.setWifiEnabled(0, 0, false);
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::EnabledRole).toBool(), false);
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::PartiallyCheckedRole).toBool(), true);

        // 取消勾选第 2 个子项
        model.setWifiEnabled(0, 1, false);
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::EnabledRole).toBool(), false);
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::PartiallyCheckedRole).toBool(), false);

        // 勾选父节点 → 子项全部勾选
        model.setFileEnabled(0, true);
        QCOMPARE(model.data(model.index(1, 0), CrackTargetTreeModel::EnabledRole).toBool(), true);
        QCOMPARE(model.data(model.index(2, 0), CrackTargetTreeModel::EnabledRole).toBool(), true);
    }

    void testCrackedAndExport() {
        CrackTargetTreeModel model;
        model.addFiles({QStringLiteral("C:/caps/home.pcap")});
        const QString line = makePmkidLine(QStringLiteral("001122334455"), QStringLiteral("486f6d65"));
        model.addRecord(QStringLiteral("001122334455"), QStringLiteral("Home"), QStringLiteral("C:/caps/home.pcap"), line);

        QCOMPARE(model.crackedCount(), 0);
        model.setCracked(QStringLiteral("00:11:22:33:44:55"), QStringLiteral("pass123456"));
        QCOMPARE(model.crackedCount(), 1);

        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString exportPath = tmp.path() + QStringLiteral("/cracked.txt");
        const int count = model.exportCracked(exportPath);
        QCOMPARE(count, 1);

        QFile f(exportPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray content = f.readAll();
        QVERIFY(content.startsWith("\xEF\xBB\xBF")); // UTF-8 BOM
        QVERIFY(content.contains("Home\tpass123456"));
    }

    void testFilterChipsAndSearch() {
        CrackTargetTreeModel model;
        model.addFiles({QStringLiteral("C:/caps/home.pcap")});
        const QString line1 = makePmkidLine(QStringLiteral("001122334455"), QStringLiteral("4170706c65")); // Apple
        const QString line2 = makePmkidLine(QStringLiteral("001122334466"), QStringLiteral("42616e616e61")); // Banana
        model.addRecord(QStringLiteral("001122334455"), QStringLiteral("Apple"), QStringLiteral("C:/caps/home.pcap"), line1);
        model.addRecord(QStringLiteral("001122334466"), QStringLiteral("Banana"), QStringLiteral("C:/caps/home.pcap"), line2);

        // 初始状态：两个目标均待跑
        QCOMPARE(model.totalCount(), 2);
        QCOMPARE(model.pendingCount(), 2);
        QCOMPARE(model.ranCount(), 0);

        // 搜索 "Banana"
        model.setSearchKeyword(QStringLiteral("Banana"));
        // 只有 1 个文件 + 1 个匹配的 WiFi = 2 行
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.data(model.index(1, 0), CrackTargetTreeModel::EssidRole).toString(), QStringLiteral("Banana"));

        model.setSearchKeyword(QString());
        QCOMPARE(model.rowCount(), 3);

        // 标记 Apple 已破解
        model.setCracked(QStringLiteral("001122334455"), QStringLiteral("secret"));
        QCOMPARE(model.crackedCount(), 1);
        QCOMPARE(model.pendingCount(), 1);

        model.setFilterChip(QStringLiteral("cracked"));
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.data(model.index(1, 0), CrackTargetTreeModel::EssidRole).toString(), QStringLiteral("Apple"));

        // 筛选待跑：应只有 Banana
        model.setFilterChip(QStringLiteral("pending"));
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.data(model.index(1, 0), CrackTargetTreeModel::EssidRole).toString(), QStringLiteral("Banana"));

        // 标记 Banana 历史已跑过
        model.setSkipped({QStringLiteral("001122334466\u001FBanana")});
        QCOMPARE(model.ranCount(), 1);
        QCOMPARE(model.pendingCount(), 0);

        // 筛选已跑过：应只有 Banana
        model.setFilterChip(QStringLiteral("ran"));
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.data(model.index(1, 0), CrackTargetTreeModel::EssidRole).toString(), QStringLiteral("Banana"));

        // 测试切换 filterSkipped：
        // filterSkipped == true 时，Apple (cracked) 与 Banana (skipped) 均属已排除
        QCOMPARE(model.filterSkipped(), true);
        QCOMPARE(model.skippedCount(), 2);
        model.setFilterChip(QStringLiteral("skipped"));
        QCOMPARE(model.rowCount(), 3); // 1 个文件 + 2 个排除项

        // 取消勾选「过滤跑过的」：已排除归 0，Banana 重新参与跑包变为待跑
        model.setFilterSkipped(false);
        QCOMPARE(model.skippedCount(), 0);
        QCOMPARE(model.pendingCount(), 1);
        QCOMPARE(model.rowCount(), 0); // 已排除视图下无可见项

        // 重新开启「过滤跑过的」：已排除恢复为 2
        model.setFilterSkipped(true);
        QCOMPARE(model.skippedCount(), 2);
        QCOMPARE(model.rowCount(), 3);

        model.setFilterChip(QStringLiteral("all"));
        QCOMPARE(model.rowCount(), 3);
    }

    void testHideEmptyToggle() {
        CrackTargetTreeModel model;
        model.addFiles({QStringLiteral("C:/caps/valid.pcap"), QStringLiteral("C:/caps/empty.pcap")});
        
        // 初始待转换，两者均可见
        QCOMPARE(model.rowCount(), 2);

        // valid.pcap 抓到了握手包
        const QString line = makePmkidLine(QStringLiteral("001122334455"), QStringLiteral("486f6d65"));
        model.addRecord(QStringLiteral("001122334455"), QStringLiteral("Home"), QStringLiteral("C:/caps/valid.pcap"), line);
        
        // empty.pcap 转换结束，状态标为“无握手包”
        model.setFileStatusByPath(QStringLiteral("C:/caps/empty.pcap"), QStringLiteral("无握手包"));

        // 默认 hideEmpty == true，empty.pcap 被隐藏，只剩 valid.pcap + 1 个 WiFi（共 2 行）
        QCOMPARE(model.hideEmpty(), true);
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::FileNameRole).toString(), QStringLiteral("valid.pcap"));

        // 取消隐藏空包：empty.pcap 重新出现（共 3 行）
        model.setHideEmpty(false);
        QCOMPARE(model.rowCount(), 3);

        // 重新开启隐藏空包：再次隐藏
        model.setHideEmpty(true);
        QCOMPARE(model.rowCount(), 2);

        // 测试新增文件 dup.pcap：包含同名但低分重复项 (EAPOL score 30 vs PMKID 50)
        model.addFiles({QStringLiteral("C:/caps/dup.pcap")});
        const QString eapol = makeEapolLine(QStringLiteral("001122334455"), QStringLiteral("486f6d65"));
        model.addRecord(QStringLiteral("001122334455"), QStringLiteral("Home"), QStringLiteral("C:/caps/dup.pcap"), eapol);
        model.setFileStatusByPath(QStringLiteral("C:/caps/dup.pcap"), QStringLiteral("已转换"));

        // 此时 dup.pcap 下的唯一子项为 duplicate。在 hideDuplicates=true 且 hideEmpty=true 下，
        // dup.pcap 没有可见子项，因此 dup.pcap 整个父项也自动隐藏！
        QCOMPARE(model.hideDuplicates(), true);
        QCOMPARE(model.hideEmpty(), true);
        QCOMPARE(model.rowCount(), 2);

        // 如果用户关闭「隐藏重复项」，dup.pcap 的子项可见，dup.pcap 父项也显现出来（共 4 行）
        model.setHideDuplicates(false);
        QCOMPARE(model.rowCount(), 4);

        // 重新开启「隐藏重复项」，dup.pcap 再次被隐藏
        model.setHideDuplicates(true);
        QCOMPARE(model.rowCount(), 2);
    }

    void testHideParentToggle() {
        CrackTargetTreeModel model;
        QCOMPARE(model.hideParent(), false);

        model.addFiles({QStringLiteral("C:/caps/home.pcap")});
        const QString line1 = makePmkidLine(QStringLiteral("001122334455"), QStringLiteral("486f6d6557694669"));
        const QString line2 = makeEapolLine(QStringLiteral("223344556677"), QStringLiteral("4775657374"));
        model.addRecord(QStringLiteral("001122334455"), QStringLiteral("HomeWiFi"), QStringLiteral("C:/caps/home.pcap"), line1);
        model.addRecord(QStringLiteral("223344556677"), QStringLiteral("Guest"), QStringLiteral("C:/caps/home.pcap"), line2);

        // 未开启隐藏父项时：1 个父项 + 2 个子项 = 3 行
        QCOMPARE(model.rowCount(), 3);
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::NodeTypeRole).toInt(), int(NodeType::File));
        QCOMPARE(model.data(model.index(1, 0), CrackTargetTreeModel::NodeTypeRole).toInt(), int(NodeType::Wifi));

        // 开启「隐藏父项」：父项被隐藏，仅直接平铺显示 2 个 WiFi 子项
        model.setHideParent(true);
        QCOMPARE(model.hideParent(), true);
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::NodeTypeRole).toInt(), int(NodeType::Wifi));
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::EssidRole).toString(), QStringLiteral("HomeWiFi"));
        QCOMPARE(model.data(model.index(1, 0), CrackTargetTreeModel::NodeTypeRole).toInt(), int(NodeType::Wifi));
        QCOMPARE(model.data(model.index(1, 0), CrackTargetTreeModel::EssidRole).toString(), QStringLiteral("Guest"));

        // 关闭「隐藏父项」：重新恢复父子树形结构（3 行）
        model.setHideParent(false);
        QCOMPARE(model.rowCount(), 3);
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::NodeTypeRole).toInt(), int(NodeType::File));
        QCOMPARE(model.data(model.index(1, 0), CrackTargetTreeModel::NodeTypeRole).toInt(), int(NodeType::Wifi));
    }

    void testAddDirectoryAsParent() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        const QString dirPath = tempDir.path();
        const QString dirName = QFileInfo(dirPath).fileName();

        // 在临时目录下创建两个实际抓包文件
        const QString cap1 = QDir(dirPath).filePath(QStringLiteral("cap1.pcap"));
        const QString cap2 = QDir(dirPath).filePath(QStringLiteral("cap2.cap"));
        {
            QFile f1(cap1);
            QVERIFY(f1.open(QIODevice::WriteOnly));
            f1.write("dummy-pcap");
            f1.close();

            QFile f2(cap2);
            QVERIFY(f2.open(QIODevice::WriteOnly));
            f2.write("dummy-cap");
            f2.close();
        }

        CrackTargetTreeModel model;
        QStringList packets = model.addPaths({ dirPath });
        QCOMPARE(packets.size(), 2);
        QCOMPARE(model.fileCount(), 1);

        // 父项名字必须是目录名！
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::NodeTypeRole).toInt(), int(NodeType::File));
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::FileNameRole).toString(), dirName);
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::IsDirRole).toBool(), true);
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::PacketCountRole).toInt(), 2);

        // 验证 packetFilesForIndex 与 enabledFiles
        QStringList pFiles = model.packetFilesForIndex(0);
        QCOMPARE(pFiles.size(), 2);
        QStringList enFiles = model.enabledFiles();
        QCOMPARE(enFiles.size(), 2);
        QVERIFY(!enFiles.contains(dirPath)); // 绝不能包含目录自身

        // 向该目录下的各包添加记录
        const QString line1 = makePmkidLine(QStringLiteral("001122334455"), QStringLiteral("486f6d6557694669"));
        const QString line2 = makeEapolLine(QStringLiteral("223344556677"), QStringLiteral("4775657374"));
        model.addRecord(QStringLiteral("001122334455"), QStringLiteral("HomeWiFi"), cap1, line1);
        model.addRecord(QStringLiteral("223344556677"), QStringLiteral("Guest"), cap2, line2);

        // 仍为 1 个父项，2 个子项
        QCOMPARE(model.fileCount(), 1);
        QCOMPARE(model.allWifiCount(), 2);
        QCOMPARE(model.rowCount(), 3);

        // 测试状态更新：转换中 -> 已转换
        model.setFileStatusByResult(cap1, QStringLiteral("ok"), true, 2, 0);
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::StatusRole).toString(), QStringLiteral("转换中「1/2」"));

        model.setFileStatusByResult(cap2, QStringLiteral("ok"), true, 3, 0);
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::StatusRole).toString(), QStringLiteral("2 个有效包"));

        // 测试去重统计后，父项仍显示有效包数量（而非旧版去重统计「2/7」）
        model.setFileMergeStats(cap1, 2, 3);
        model.setFileMergeStats(cap2, 3, 4);
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::StatusRole).toString(), QStringLiteral("2 个有效包"));
    }

    void testHccapxAndHc22000Support() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString dirPath = tempDir.path();

        // 写入测试文件
        const QString hc22000Path = dirPath + QStringLiteral("/capture.hc22000");
        const QString hccapxPath = dirPath + QStringLiteral("/capture.hccapx");
        const QString pcapPath = dirPath + QStringLiteral("/capture.pcap");
        const QString txtPath = dirPath + QStringLiteral("/ignored.txt");

        const QByteArray validHccapx = QByteArray::fromHex(
            "48435058040000000002353800000000000000000000000000000000000000000000000000000000"
            "00000151aecc428f182acefbd1a9e62d369a079265784da83ba4cf88375c44c830e6e5aa5d6faf35"
            "2aa496a9ee129fb8292f7435df5420b823a1cd402aed449cced04f552c5b5acfebf06ae96a09c96d"
            "9a01c443a17aa62258c4f651a68aa67b0001030077fe010900200000000000000001a4cf88375c44"
            "c830e6e5aa5d6faf352aa496a9ee129fb8292f7435df5420b8230000000000000000000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000018dd160050"
            "f20101000050f20201000050f20201000050f2020000000000000000000000000000000000000000"
            "00000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "00000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000");
        QCOMPARE(validHccapx.size(), 393);

        const QString line = makePmkidLine(QStringLiteral("aabbccddeeff"), QStringLiteral("54657374"));
        {
            QFile f(hc22000Path);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
            f.write(line.toUtf8() + "\n");
        }
        {
            QFile f(hccapxPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(validHccapx);
        }
        {
            QFile f(pcapPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("pcap");
        }
        {
            QFile f(txtPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("text");
        }

        CrackTargetTreeModel model;
        // 1. 目录扫描：包含 hc22000, hccapx, pcap，但排除 txt
        QStringList added = model.addPaths({dirPath});
        QCOMPARE(model.fileCount(), 1);
        QCOMPARE(model.data(model.index(0, 0), CrackTargetTreeModel::PacketCountRole).toInt(), 3);
        QCOMPARE(added.size(), 3);
        QVERIFY(added.contains(hc22000Path));
        QVERIFY(added.contains(hccapxPath));
        QVERIFY(added.contains(pcapPath));
        QVERIFY(!added.contains(txtPath));

        // 2. 单文件添加：txt 必须被拒绝
        model.clear();
        QStringList txtAdded = model.addPaths({txtPath});
        QCOMPARE(txtAdded.size(), 0);
        QCOMPARE(model.fileCount(), 0);

        // 3. 单文件添加：hc22000 与 hccapx 必须接受
        QStringList hcAdded = model.addPaths({hc22000Path, hccapxPath});
        QCOMPARE(hcAdded.size(), 2);
        QCOMPARE(model.fileCount(), 2);

        // 4. PcapConverter::convert 对 hc22000 的转换（直接解析）
        const QString hcOut = dirPath + QStringLiteral("/out_from_hc.hc22000");
        ConvertResult rHc = PcapConverter::convert(PathUtils::toPath(hc22000Path), PathUtils::toPath(hcOut));
        QVERIFY(rHc.success);
        QCOMPARE(rHc.records.size(), std::size_t(1));
        QCOMPARE(QString::fromStdString(rHc.records[0].macAp), QStringLiteral("aabbccddeeff"));

        // 5. 若本机存在 hcxhashtool，验证 hccapx 实转及解析
        const auto tool = PathUtils::toPath(QCoreApplication::applicationDirPath()) / "tools" / "MSYS2" / "hcxtools" / "hcxhashtool.exe";
        if (std::filesystem::exists(tool)) {
            HcxHashTool::setToolPath(tool);
            const QString hccapxOut = dirPath + QStringLiteral("/out_from_hccapx.hc22000");
            ConvertResult rHccapx = PcapConverter::convert(PathUtils::toPath(hccapxPath), PathUtils::toPath(hccapxOut));
            QVERIFY(rHccapx.success);
            QCOMPARE(rHccapx.records.size(), std::size_t(1));
            QCOMPARE(QString::fromStdString(rHccapx.records[0].macAp), QStringLiteral("9265784da83b"));
        }
    }

    void testSignalAndChannelRoles() {
        CrackTargetTreeModel model;
        model.addFiles({QStringLiteral("C:/caps/office.pcap")});

        const QString line1 = makePmkidLine(QStringLiteral("001122334455"), QStringLiteral("4f6666696365")); // Office
        // 添加带信号 -62 dBm、信道 6、频率 2437 MHz 的记录
        model.addRecord(QStringLiteral("001122334455"), QStringLiteral("Office"), QStringLiteral("C:/caps/office.pcap"), line1, -62, 6, 2437);

        QCOMPARE(model.rowCount(), 2); // 1 父 + 1 子
        QModelIndex childIdx = model.index(1, 0);

        QCOMPARE(model.data(childIdx, CrackTargetTreeModel::RssiRole).toInt(), -62);
        QCOMPARE(model.data(childIdx, CrackTargetTreeModel::HasSignalRole).toBool(), true);
        QCOMPARE(model.data(childIdx, CrackTargetTreeModel::ChannelRole).toInt(), 6);
        QCOMPARE(model.data(childIdx, CrackTargetTreeModel::FreqMhzRole).toInt(), 2437);
        QCOMPARE(model.data(childIdx, CrackTargetTreeModel::RssiTextRole).toString(), QStringLiteral("-62 dBm"));
        QCOMPARE(model.data(childIdx, CrackTargetTreeModel::ChannelTextRole).toString(), QStringLiteral("2437 / 6"));

        // 未知信号/信道测试
        const QString line2 = makePmkidLine(QStringLiteral("223344556677"), QStringLiteral("4775657374"));
        model.addRecord(QStringLiteral("223344556677"), QStringLiteral("Guest"), QStringLiteral("C:/caps/office.pcap"), line2);

        QCOMPARE(model.rowCount(), 3); // 1 父 + 2 子
        QModelIndex guestIdx = model.index(2, 0);
        QCOMPARE(model.data(guestIdx, CrackTargetTreeModel::HasSignalRole).toBool(), false);
        QCOMPARE(model.data(guestIdx, CrackTargetTreeModel::RssiTextRole).toString(), QStringLiteral("—"));
        QCOMPARE(model.data(guestIdx, CrackTargetTreeModel::ChannelTextRole).toString(), QStringLiteral("—"));
    }

    void testLoadingStatus() {
        CrackTargetTreeModel model;
        model.addFiles({QStringLiteral("C:/caps/test.pcap")});
        const QString line = makePmkidLine(QStringLiteral("001122334455"), QStringLiteral("57696669"));
        model.addRecord(QStringLiteral("001122334455"), QStringLiteral("WiFi"), QStringLiteral("C:/caps/test.pcap"), line);

        QCOMPARE(model.rowCount(), 2);
        QModelIndex fileIdx = model.index(0, 0);
        QModelIndex wifiIdx = model.index(1, 0);

        // 默认刚添加未转换：父项待转换，子项待跑
        QCOMPARE(model.data(fileIdx, CrackTargetTreeModel::StatusRole).toString(), QStringLiteral("待转换"));
        QCOMPARE(model.data(wifiIdx, CrackTargetTreeModel::StatusRole).toString(), QStringLiteral("待跑"));
        QCOMPARE(model.data(wifiIdx, CrackTargetTreeModel::StatusCodeRole).toInt(), 0);

        // 设置 loading = true（模拟加载/转换抓包中）
        model.setLoading(true);
        QCOMPARE(model.loading(), true);
        QCOMPARE(model.data(fileIdx, CrackTargetTreeModel::StatusRole).toString(), QStringLiteral("加载中"));
        QCOMPARE(model.data(wifiIdx, CrackTargetTreeModel::StatusRole).toString(), QStringLiteral("加载中"));
        QCOMPARE(model.data(wifiIdx, CrackTargetTreeModel::StatusCodeRole).toInt(), 6);

        // 模拟转换完成，清空单文件显式状态让其展示有效包数
        model.setFileStatus(0, QString());
        // 结束 loading
        model.setLoading(false);
        QCOMPARE(model.loading(), false);
        QCOMPARE(model.data(fileIdx, CrackTargetTreeModel::StatusRole).toString(), QStringLiteral("1 个有效包"));
        QCOMPARE(model.data(wifiIdx, CrackTargetTreeModel::StatusRole).toString(), QStringLiteral("待跑"));
        QCOMPARE(model.data(wifiIdx, CrackTargetTreeModel::StatusCodeRole).toInt(), 0);

        // 真正跑包：running = true
        model.setRunning(true);
        QCOMPARE(model.data(wifiIdx, CrackTargetTreeModel::StatusRole).toString(), QStringLiteral("正在跑"));
        QCOMPARE(model.data(wifiIdx, CrackTargetTreeModel::StatusCodeRole).toInt(), 1);
    }
};

QTEST_MAIN(TestCrackTargetTreeModel)
#include "test_crack_target_tree_model.moc"
