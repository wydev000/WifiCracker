// 在线猜密码持久化层测试（.agents/COMPARE-ONLINE-GUESS-2026-10-19.md §5 第三/六批）。
//
// 覆盖三个新组件：
//   - OnlineAtomicFile  ：原子写、Missing/Ok/Corrupt 三态、损坏隔离、临时文件不残留；
//   - OnlineProgressStore：v2 每目标游标往返、pending 合并/上限、LegacyV1 不删原文件、
//                          Corrupt 隔离、save 失败不崩；
//   - OnlineResultStore ：已猜中.txt 往返（含转义）、identity+password 去重、
//                          passwordFor 回退、旧 online_passwords.json 迁移。
//
// 全程 QTemporaryDir，不碰真实网卡、不读写真实工作目录下的任何文件。

#include "../src/online/OnlineAtomicFile.h"
#include "../src/online/OnlineProgressStore.h"
#include "../src/online/OnlineResultStore.h"

#include <QtTest/QtTest>

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QTemporaryDir>

#include <filesystem>
#include <string>

using namespace wifitools;

namespace {

std::filesystem::path fsPath(const QTemporaryDir& dir, const QString& relative)
{
    return std::filesystem::path(dir.filePath(relative).toStdWString());
}

void writeBytes(const std::filesystem::path& file, const QByteArray& bytes)
{
    QFile out(QString::fromStdWString(file.wstring()));
    QVERIFY(out.open(QIODevice::WriteOnly | QIODevice::Truncate));
    out.write(bytes);
    out.close();
}

QByteArray readBytes(const std::filesystem::path& file)
{
    QFile in(QString::fromStdWString(file.wstring()));
    if (!in.open(QIODevice::ReadOnly))
        return {};
    return in.readAll();
}

bool fileExists(const std::filesystem::path& file)
{
    std::error_code ec;
    return std::filesystem::exists(file, ec);
}

} // namespace

class TestOnlineState : public QObject
{
    Q_OBJECT

private slots:
    // ───────────────────────── OnlineAtomicFile ─────────────────────────

    void atomicWriteLoadRoundTrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file = fsPath(dir, QStringLiteral("state.json"));

        QByteArray payload = QStringLiteral("中文密码 ✓").toUtf8();
        payload.append('\0');
        payload.append('\xff');
        payload.append(QByteArrayLiteral("\ttab\r\n"));

        QVERIFY(OnlineAtomicFile::write(file, payload));
        const FileLoadResult loaded = OnlineAtomicFile::load(file);
        QCOMPARE(loaded.status, FileLoadStatus::Ok);
        QCOMPARE(loaded.data, payload);
    }

    void atomicLoadMissingAndEmpty()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // 不存在 → Missing
        const FileLoadResult missing = OnlineAtomicFile::load(fsPath(dir, QStringLiteral("nope.json")));
        QCOMPARE(missing.status, FileLoadStatus::Missing);
        QVERIFY(missing.data.isEmpty());
        QVERIFY(missing.backupPath.isEmpty());

        // 空路径也不崩（等价于「没有文件」）
        QCOMPARE(OnlineAtomicFile::load(std::filesystem::path{}).status, FileLoadStatus::Missing);

        // 存在但 0 字节 → Ok + 空 data（契约明确要求，不能算 Corrupt）
        const std::filesystem::path empty = fsPath(dir, QStringLiteral("empty.json"));
        writeBytes(empty, QByteArray());
        const FileLoadResult loaded = OnlineAtomicFile::load(empty);
        QCOMPARE(loaded.status, FileLoadStatus::Ok);
        QVERIFY(loaded.data.isEmpty());
    }

    void atomicOverwriteReplacesWholeFile()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file = fsPath(dir, QStringLiteral("over.json"));

        QVERIFY(OnlineAtomicFile::write(file, QByteArray(64, 'A')));
        QVERIFY(OnlineAtomicFile::write(file, QByteArrayLiteral("bb")));
        // 覆盖写必须整份替换（不能留下上一次的尾巴）
        QCOMPARE(readBytes(file), QByteArrayLiteral("bb"));
        QCOMPARE(OnlineAtomicFile::load(file).data, QByteArrayLiteral("bb"));
    }

    void atomicNoTempLeftover()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file = fsPath(dir, QStringLiteral("state.json"));

        QVERIFY(OnlineAtomicFile::write(file, QByteArrayLiteral("x")));

        // 成功路径：临时文件必须已经被改名（不残留 .tmp-<pid>）
        const QStringList afterSuccess = QDir(dir.path()).entryList(QDir::Files | QDir::Hidden);
        for (const QString& name : afterSuccess)
            QVERIFY2(!name.contains(QStringLiteral(".tmp-")), qPrintable(name));

        // 失败路径：父路径是普通文件 → 写失败，同样不得残留临时文件
        QFile blocker(dir.filePath(QStringLiteral("blocker")));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        const std::filesystem::path bad = fsPath(dir, QStringLiteral("blocker/sub/state.json"));
        QVERIFY(!OnlineAtomicFile::write(bad, QByteArrayLiteral("y")));

        const QStringList afterFail = QDir(dir.path()).entryList(QDir::Files | QDir::Hidden);
        for (const QString& name : afterFail)
            QVERIFY2(!name.contains(QStringLiteral(".tmp-")), qPrintable(name));
    }

    void atomicQuarantine()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file = fsPath(dir, QStringLiteral("进度.json"));

        QVERIFY(OnlineAtomicFile::write(file, QByteArrayLiteral("broken")));

        const QString backup = OnlineAtomicFile::quarantine(file);
        QVERIFY(!backup.isEmpty());
        QVERIFY(backup.contains(QStringLiteral(".broken-")));
        QVERIFY(!fileExists(file)); // 原路径必须已让位
        QVERIFY(QFile::exists(backup));
        // 现场原样保留（隔离 ≠ 重写）
        QCOMPARE(readBytes(std::filesystem::path(backup.toStdWString())), QByteArrayLiteral("broken"));

        // 同一秒内再坏一次：备份名不能撞（加 -1/-2…）
        const std::filesystem::path file2 = fsPath(dir, QStringLiteral("进度.json"));
        QVERIFY(OnlineAtomicFile::write(file2, QByteArrayLiteral("broken2")));
        const QString backup2 = OnlineAtomicFile::quarantine(file2);
        QVERIFY(!backup2.isEmpty());
        QVERIFY(backup2 != backup);
        QVERIFY(QFile::exists(backup2));
        QCOMPARE(readBytes(std::filesystem::path(backup2.toStdWString())), QByteArrayLiteral("broken2"));

        // 源文件不存在 → 返回空（幂等，不抛）
        QVERIFY(OnlineAtomicFile::quarantine(file2).isEmpty());
        QVERIFY(OnlineAtomicFile::quarantine(std::filesystem::path{}).isEmpty());
    }

    // ──────────────────────── OnlineProgressStore ────────────────────────

    void progressV2RoundTrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file = fsPath(dir, QStringLiteral("进度.json"));

        {
            OnlineProgressStore store(file);
            QString detail;
            QVERIFY2(store.load(&detail) == OnlineProgressStore::LoadResult::Missing,
                     qPrintable(detail));
            store.setFingerprint(QStringLiteral("fp-1"));

            OnlineTargetProgress& target =
                store.ensure("aa:bb:cc:dd:ee:ff", "测试网络", "aa:bb:cc:dd:ee:ff");
            target.cursor = 3;
            target.tried = 2;
            target.total = 5;
            target.cracked = false;
            target.completed = false;
            target.status = QStringLiteral("没试出来");
            target.addPending(4, 5);

            QVERIFY(store.save());
            QVERIFY(!store.savedAt().isEmpty());
        }

        // 落盘是 Compact JSON（无换行），且带 version:2
        const QByteArray raw = readBytes(file);
        QVERIFY(!raw.isEmpty());
        QVERIFY(!raw.contains('\n'));
        const QJsonDocument doc = QJsonDocument::fromJson(raw);
        QVERIFY(doc.isObject());
        QCOMPARE(doc.object().value(QStringLiteral("version")).toInt(), 2);

        OnlineProgressStore reloaded(file);
        QString detail;
        QVERIFY2(reloaded.load(&detail) == OnlineProgressStore::LoadResult::V2, qPrintable(detail));
        QVERIFY(reloaded.fingerprintMatches(QStringLiteral("fp-1")));
        QVERIFY(!reloaded.fingerprintMatches(QStringLiteral("fp-2")));
        QVERIFY(!reloaded.fingerprintMatches(QString()));
        QCOMPARE(int(reloaded.targets().size()), 1);

        const auto it = reloaded.targets().find("aa:bb:cc:dd:ee:ff");
        QVERIFY(it != reloaded.targets().end());
        const OnlineTargetProgress& target = it->second;
        QCOMPARE(target.ssid, std::string("测试网络"));
        QCOMPARE(target.bssid, std::string("aa:bb:cc:dd:ee:ff"));
        QCOMPARE(target.cursor, qint64(3));
        QCOMPARE(target.tried, qint64(2));
        QCOMPARE(target.total, qint64(5));
        QVERIFY(!target.cracked);
        QVERIFY(!target.completed);
        QCOMPARE(target.status, QStringLiteral("没试出来"));
        QCOMPARE(int(target.pending.size()), 1);
        QCOMPARE(target.pending[0].start, qint64(4));
        QCOMPARE(target.pending[0].end, qint64(5));
        QCOMPARE(reloaded.totalTraversed(), qint64(3));
        QCOMPARE(reloaded.totalTried(), qint64(2));
        QCOMPARE(reloaded.totalPending(), qint64(1));
        QVERIFY(reloaded.find("aa:bb:cc:dd:ee:ff") != nullptr);
        QVERIFY(reloaded.find("不存在") == nullptr);
    }

    void progressPerIdentityIndependent()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file = fsPath(dir, QStringLiteral("p.json"));

        {
            OnlineProgressStore store(file);
            // 同名 SSID 的两个 AP：必须各记各的游标（这正是 v1 全局计数做不到的）
            store.ensure("aa:aa:aa:aa:aa:01", "同名网络", "aa:aa:aa:aa:aa:01").cursor = 1;
            store.ensure("aa:aa:aa:aa:aa:02", "同名网络", "aa:aa:aa:aa:aa:02").cursor = 7;
            QVERIFY(store.save());
        }

        OnlineProgressStore reloaded(file);
        QVERIFY(reloaded.load() == OnlineProgressStore::LoadResult::V2);
        QCOMPARE(int(reloaded.targets().size()), 2);
        QCOMPARE(reloaded.find("aa:aa:aa:aa:aa:01")->cursor, qint64(1));
        QCOMPARE(reloaded.find("aa:aa:aa:aa:aa:02")->cursor, qint64(7));
    }

    void pendingMergeBounded()
    {
        OnlineTargetProgress target;
        target.addPending(5, 7);
        target.addPending(1, 3);
        target.addPending(3, 5); // 相邻：三段连成 [1,7)
        QCOMPARE(int(target.pending.size()), 1);
        QCOMPARE(target.pending[0].start, qint64(1));
        QCOMPARE(target.pending[0].end, qint64(7));
        QVERIFY(target.hasPending());

        // 空 / 倒置 / 全负区间一律丢弃
        target.addPending(9, 9);
        target.addPending(10, 4);
        target.addPending(-5, -1);
        QCOMPARE(int(target.pending.size()), 1);

        target.addPending(20, 25);
        target.addPending(15, 18);
        QCOMPARE(int(target.pending.size()), 3);
        QCOMPARE(target.pending[0].start, qint64(1));
        QCOMPARE(target.pending[1].start, qint64(15));
        QCOMPARE(target.pending[2].start, qint64(20));

        // 段数有上限：超出就合并最近的两段，绝不无限增长
        for (qint64 i = 0; i < 5000; ++i)
            target.addPending(1000 + i * 10, 1000 + i * 10 + 1);
        QVERIFY(int(target.pending.size()) <= int(OnlineTargetProgress::kMaxPendingRanges));
        QVERIFY(target.pending.size() > 1);
        // 合并后仍保持有序、不重叠
        for (std::size_t i = 0; i + 1 < target.pending.size(); ++i)
            QVERIFY(target.pending[i].end < target.pending[i + 1].start);
    }

    void progressHasResumable()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        OnlineProgressStore store(fsPath(dir, QStringLiteral("p.json")));

        OnlineTargetProgress& a = store.ensure("id-a", "甲", "id-a");
        a.total = 5;
        QVERIFY(store.hasResumable()); // 0 < 5
        a.cursor = 5;
        QVERIFY(!store.hasResumable()); // 遍历完、没有待重试
        a.addPending(2, 4);
        QVERIFY(store.hasResumable()); // 只剩 pending
        a.completed = true;
        QVERIFY(!store.hasResumable()); // 已完成的不算可续跑

        // 多目标：任一可续跑即为真
        OnlineTargetProgress& b = store.ensure("id-b", "乙", "id-b");
        b.total = 3;
        QVERIFY(store.hasResumable());
    }

    void progressLegacyV1Kept()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file = fsPath(dir, QStringLiteral("progress_v1.json"));
        const QByteArray legacy = QByteArrayLiteral(R"({"fingerprint":"old","doneCombos":123,"total":456})");
        writeBytes(file, legacy);

        OnlineProgressStore store(file);
        QString detail;
        QVERIFY2(store.load(&detail) == OnlineProgressStore::LoadResult::LegacyV1,
                 qPrintable(detail));
        QVERIFY(!detail.isEmpty());
        QVERIFY(detail.contains(QStringLiteral("旧版")));

        // ⚠️ 契约：v1 只识别、不迁移，**原文件一字不动**
        QVERIFY(fileExists(file));
        QCOMPARE(readBytes(file), legacy);
        QVERIFY(store.targets().empty());
        QVERIFY(store.corruptBackup().isEmpty());
        QVERIFY(!store.hasResumable());
    }

    void progressCorruptQuarantined()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file = fsPath(dir, QStringLiteral("坏进度.json"));
        writeBytes(file, QByteArrayLiteral("{ this is not json"));

        OnlineProgressStore store(file);
        QString detail;
        QVERIFY2(store.load(&detail) == OnlineProgressStore::LoadResult::Corrupt, qPrintable(detail));
        QVERIFY(!store.corruptBackup().isEmpty());
        QVERIFY(QFile::exists(store.corruptBackup()));
        QVERIFY(detail.contains(QStringLiteral("隔离")));
        QVERIFY(!fileExists(file)); // 损坏现场被移走（隔离），不是静默清空
        QVERIFY(store.targets().empty());
        QCOMPARE(readBytes(std::filesystem::path(store.corruptBackup().toStdWString())),
                 QByteArrayLiteral("{ this is not json"));

        // 构造时已隔离过一次；显式再 load() 必须仍报 Corrupt，不能退化成 Missing
        QVERIFY(store.load() == OnlineProgressStore::LoadResult::Corrupt);
        QVERIFY(!store.corruptBackup().isEmpty());
    }

    void progressInvalidStructure()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // targets 不是对象
        const std::filesystem::path file = fsPath(dir, QStringLiteral("a.json"));
        writeBytes(file, QByteArrayLiteral(R"({"version":2,"targets":[]})"));
        OnlineProgressStore store(file);
        QVERIFY(store.load() == OnlineProgressStore::LoadResult::Corrupt);
        QVERIFY(!store.corruptBackup().isEmpty());
        QVERIFY(!fileExists(file));

        // targets 里的条目不是对象
        const std::filesystem::path file2 = fsPath(dir, QStringLiteral("b.json"));
        writeBytes(file2, QByteArrayLiteral(R"({"version":2,"targets":{"x":"nope"}})"));
        OnlineProgressStore store2(file2);
        QVERIFY(store2.load() == OnlineProgressStore::LoadResult::Corrupt);
        QVERIFY(!store2.corruptBackup().isEmpty());

        // 没有 version 也没有 doneCombos
        const std::filesystem::path file3 = fsPath(dir, QStringLiteral("c.json"));
        writeBytes(file3, QByteArrayLiteral(R"({"fingerprint":"x"})"));
        OnlineProgressStore store3(file3);
        QVERIFY(store3.load() == OnlineProgressStore::LoadResult::Corrupt);
    }

    void progressTolerantFields()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file = fsPath(dir, QStringLiteral("tolerant.json"));
        // 负数归 0、缺字段取默认、pending 里的非法元素逐个丢弃
        writeBytes(file, QByteArrayLiteral(R"({"version":2,"fingerprint":"fp","targets":{
            "id-a":{"ssid":"甲","cursor":-3,"tried":-1,"total":-9,
                    "pending":[[3,2],[5,5],[7,9],"x",{"start":1},{"start":11,"end":13}]}
        }})"));

        OnlineProgressStore store(file);
        QString detail;
        QVERIFY2(store.load(&detail) == OnlineProgressStore::LoadResult::V2, qPrintable(detail));
        const auto it = store.targets().find("id-a");
        QVERIFY(it != store.targets().end());
        const OnlineTargetProgress& target = it->second;
        QCOMPARE(target.cursor, qint64(0));
        QCOMPARE(target.tried, qint64(0));
        QCOMPARE(target.total, qint64(0));
        QVERIFY(!target.cracked);
        QVERIFY(!target.completed);
        QVERIFY(target.status.isEmpty());
        // 只有 [7,9) 和 {11,13} 合法
        QCOMPARE(int(target.pending.size()), 2);
        QCOMPARE(target.pending[0].start, qint64(7));
        QCOMPARE(target.pending[0].end, qint64(9));
        QCOMPARE(target.pending[1].start, qint64(11));
        QCOMPARE(target.pending[1].end, qint64(13));
    }

    void progressTotals()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        OnlineProgressStore store(fsPath(dir, QStringLiteral("p.json")));

        OnlineTargetProgress& a = store.ensure("a", "s1", "a");
        a.total = 10;
        a.cursor = 4;
        a.tried = 3;
        a.addPending(4, 6);
        a.addPending(8, 10);

        OnlineTargetProgress& b = store.ensure("b", "s2", "b");
        b.total = 5;
        b.cursor = 9; // 超过 total：按 total 计，不能把已遍历数算多
        b.tried = 1;

        QCOMPARE(store.totalTraversed(), qint64(4 + 5));
        QCOMPARE(store.totalTried(), qint64(4));
        QCOMPARE(store.totalPending(), qint64(4));
    }

    void progressSaveFailureDoesNotCrash()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile blocker(dir.filePath(QStringLiteral("blocker")));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();

        // 父路径被普通文件占住：目录建不出来 → 原子写失败 → save() 返回 false
        const std::filesystem::path bad = fsPath(dir, QStringLiteral("blocker/sub/progress.json"));
        OnlineProgressStore store(bad);
        QVERIFY(store.load() == OnlineProgressStore::LoadResult::Missing);
        store.setFingerprint(QStringLiteral("fp"));
        store.ensure("id", "s", "id").cursor = 1;
        QVERIFY(!store.save()); // 调用方据此停止任务并报错

        // 空路径（配置里没给文件）：任何操作都不崩
        OnlineProgressStore empty(std::filesystem::path{});
        QVERIFY(empty.load() == OnlineProgressStore::LoadResult::Missing);
        QVERIFY(!empty.save());
        empty.clear();
        QVERIFY(empty.status() == OnlineProgressStore::LoadResult::Missing);
    }

    void progressClearRemovesFiles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file = fsPath(dir, QStringLiteral("p.json"));
        std::filesystem::path previous = file;
        previous += ".previous";

        {
            OnlineProgressStore store(file);
            store.ensure("id", "s", "id").total = 3;
            QVERIFY(store.save());
        }
        QVERIFY(OnlineAtomicFile::write(previous, QByteArrayLiteral("old")));

        OnlineProgressStore store(file);
        QVERIFY(store.load() == OnlineProgressStore::LoadResult::V2);
        store.clear();

        QVERIFY(!fileExists(file));
        QVERIFY(!fileExists(previous)); // <file>.previous 也要一起删
        QVERIFY(store.targets().empty());
        QVERIFY(store.savedAt().isEmpty());
        QVERIFY(store.status() == OnlineProgressStore::LoadResult::Missing);
    }

    void progressMarkAllCompleted()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file = fsPath(dir, QStringLiteral("p.json"));

        {
            OnlineProgressStore store(file);
            store.ensure("a", "甲", "a").total = 4;
            store.ensure("b", "乙", "b").total = 6;
            store.markAllCompleted();
            QVERIFY(!store.hasResumable());
            QVERIFY(store.save());
        }

        OnlineProgressStore reloaded(file);
        QVERIFY(reloaded.load() == OnlineProgressStore::LoadResult::V2);
        // 记录仍保留（界面还要显示「已试 x/y」），只是都标成 completed
        QCOMPARE(int(reloaded.targets().size()), 2);
        for (const auto& [identity, target] : reloaded.targets()) {
            Q_UNUSED(identity);
            QVERIFY(target.completed);
        }
        QVERIFY(!reloaded.hasResumable());
    }

    // ───────────────────────── OnlineResultStore ─────────────────────────

    void resultRoundTripEscaping()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file = fsPath(dir, QStringLiteral("已猜中.txt"));

        OnlineCrackedRecord rec;
        rec.ssid = "测试网络";
        rec.bssid = "aa:bb:cc:dd:ee:ff";
        rec.encryption = "WPA2-Personal";
        rec.password = "a\\b\tc\nd\re:中"; // 反斜杠 / Tab / LF / CR / 冒号 / 中文
        rec.crackedAt = QStringLiteral("2026-10-19T20:00:00");

        {
            OnlineResultStore store(file);
            QCOMPARE(store.status(), OnlineResultStore::LoadStatus::Missing); // 首次即建
            QVERIFY(QFile::exists(QString::fromStdWString(file.wstring())));
            QVERIFY(store.add(rec));
            QCOMPARE(store.count(), 1);
            QCOMPARE(store.passwordFor("aa:bb:cc:dd:ee:ff", "测试网络").value_or(""),
                     rec.password);
        }

        // 首行表头；数据行恰好 5 列，字段里的 Tab/换行必须已转义
        const QByteArray raw = readBytes(file);
        const QList<QByteArray> lines = raw.split('\n');
        QVERIFY(lines.size() >= 2);
        QCOMPARE(lines.at(0), QByteArray(kCrackedFileHeader));
        const QByteArray dataLine = lines.at(1);
        QCOMPARE(dataLine.count('\t'), 4);
        QVERIFY(dataLine.contains("\\t"));
        QVERIFY(dataLine.contains("\\\\"));
        QVERIFY(!dataLine.contains('\r'));

        OnlineResultStore reloaded(file);
        QCOMPARE(reloaded.status(), OnlineResultStore::LoadStatus::Ok);
        QCOMPARE(reloaded.count(), 1);
        const OnlineCrackedRecord& back = reloaded.records().front();
        QCOMPARE(back.ssid, rec.ssid);
        QCOMPARE(back.bssid, rec.bssid);
        QCOMPARE(back.encryption, rec.encryption);
        QCOMPARE(back.password, rec.password); // 转义全部原样还原
        QCOMPARE(back.crackedAt, rec.crackedAt);
    }

    void resultDedup()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file = fsPath(dir, QStringLiteral("已猜中.txt"));

        OnlineResultStore store(file);
        OnlineCrackedRecord rec;
        rec.ssid = "网络";
        rec.bssid = "11:22:33:44:55:66";
        rec.password = "pw1";

        QVERIFY(store.add(rec));
        QVERIFY(!store.add(rec)); // 同一 identity + 同一密码：不写盘
        QCOMPARE(store.count(), 1);

        // 同一 AP 换密码 → 是新记录
        OnlineCrackedRecord other = rec;
        other.password = "pw2";
        QVERIFY(store.add(other));
        QCOMPARE(store.count(), 2);

        // 换 AP（同 SSID 同密码）→ 也是新记录
        OnlineCrackedRecord otherAp = rec;
        otherAp.bssid = "11:22:33:44:55:77";
        QVERIFY(store.add(otherAp));
        QCOMPARE(store.count(), 3);

        // 磁盘上必须恰好是表头 + 3 行（重复 add 没追加）
        const QList<QByteArray> lines = readBytes(file).split('\n');
        QCOMPARE(lines.size(), 5); // 表头 + 3 行 + 末尾空串
        OnlineResultStore reloaded(file);
        QCOMPARE(reloaded.count(), 3);
    }

    void resultPasswordForAndFallback()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file = fsPath(dir, QStringLiteral("已猜中.txt"));
        OnlineResultStore store(file);

        OnlineCrackedRecord known;
        known.ssid = "同名";
        known.bssid = "aa:aa:aa:aa:aa:01";
        known.password = "p1";
        QVERIFY(store.add(known));

        OnlineCrackedRecord legacy; // 旧库迁移来的：没有 BSSID
        legacy.ssid = "老网络";
        legacy.password = "老密码";
        QVERIFY(store.add(legacy));

        QCOMPARE(store.passwordFor("aa:aa:aa:aa:aa:01", "同名").value_or(""), std::string("p1"));
        // 同名不同 AP：绝不能拿别人的密码冒充「已猜中」
        QVERIFY(!store.passwordFor("aa:aa:aa:aa:aa:02", "同名").has_value());
        // 只知道 SSID（BSSID 为空的历史记录）→ 允许回退
        QCOMPARE(store.passwordFor("老网络", "老网络").value_or(""), std::string("老密码"));
        QCOMPARE(store.passwordFor("bb:bb:bb:bb:bb:02", "老网络").value_or(""),
                 std::string("老密码"));
        QVERIFY(!store.passwordFor("", "").has_value());
    }

    void resultExactMatching()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file = fsPath(dir, QStringLiteral("已猜中.txt"));
        OnlineResultStore store(file);

        OnlineCrackedRecord legacy; // 旧库迁移记录：没有 BSSID，identity == "MyHome"
        legacy.ssid = "MyHome";
        legacy.password = "oldpwd";
        QVERIFY(store.add(legacy));

        // passwordFor 具有历史回退能力
        QCOMPARE(store.passwordFor("aa:bb:cc:dd:ee:ff", "MyHome").value_or(""), std::string("oldpwd"));
        // 但 hasExact / passwordForExact 绝不会将带有不同 BSSID 的 target 判定为已破解
        QVERIFY(!store.hasExact("aa:bb:cc:dd:ee:ff"));
        QVERIFY(!store.passwordForExact("aa:bb:cc:dd:ee:ff").has_value());

        // 当 identity 精确一致时命中
        QVERIFY(store.hasExact("MyHome"));
        QCOMPARE(store.passwordForExact("MyHome").value_or(""), std::string("oldpwd"));
    }

    void resultMissingCreatesHeader()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // 连子目录一起建（对齐旧 PasswordStore 的「首次即建」）
        const std::filesystem::path file = fsPath(dir, QStringLiteral("sub/dir/已猜中.txt"));

        OnlineResultStore store(file);
        QCOMPARE(store.status(), OnlineResultStore::LoadStatus::Missing);
        QVERIFY(fileExists(file));
        QCOMPARE(readBytes(file), QByteArray(kCrackedFileHeader) + "\n");
        QCOMPARE(store.count(), 0);
        QVERIFY(store.records().empty());
    }

    void resultCorruptQuarantined()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path file = fsPath(dir, QStringLiteral("已猜中.txt"));
        const QByteArray garbage = QByteArrayLiteral("这行没有任何 Tab\n第二行也坏\n");
        writeBytes(file, garbage);

        OnlineResultStore store(file);
        QCOMPARE(store.status(), OnlineResultStore::LoadStatus::Corrupt);
        QVERIFY(!store.corruptBackup().isEmpty());
        QVERIFY(QFile::exists(store.corruptBackup()));
        QVERIFY(!fileExists(file));
        QCOMPARE(store.count(), 0);
        QVERIFY(store.records().empty());
        QCOMPARE(readBytes(std::filesystem::path(store.corruptBackup().toStdWString())), garbage);
    }

    void resultHeaderOnlyAndTolerance()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // 只有表头：是合法文件（0 条记录），不是损坏
        const std::filesystem::path file = fsPath(dir, QStringLiteral("header.txt"));
        writeBytes(file, QByteArray(kCrackedFileHeader) + "\n");
        OnlineResultStore store(file);
        QCOMPARE(store.status(), OnlineResultStore::LoadStatus::Ok);
        QCOMPARE(store.count(), 0);

        // BOM + CRLF + 注释行：手工编辑过的文件也要能读
        const std::filesystem::path file2 = fsPath(dir, QStringLiteral("bom.txt"));
        QByteArray content = QByteArray("\xEF\xBB\xBF") + kCrackedFileHeader + "\r\n";
        content += QByteArrayLiteral("# 手写的注释行\r\n");
        content += "网络\t11:22:33:44:55:66\tWPA2\tpw\t\r\n";
        writeBytes(file2, content);
        OnlineResultStore store2(file2);
        QCOMPARE(store2.status(), OnlineResultStore::LoadStatus::Ok);
        QCOMPARE(store2.count(), 1);
        QCOMPARE(store2.records().front().password, std::string("pw"));
        QCOMPARE(store2.passwordFor("11:22:33:44:55:66", "网络").value_or(""), std::string("pw"));
    }

    void resultMigrateLegacy()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path legacy = fsPath(dir, QStringLiteral("online_passwords.json"));
        const std::filesystem::path result = fsPath(dir, QStringLiteral("已猜中.txt"));
        writeBytes(legacy, QByteArrayLiteral(R"({"测试网络":"密码123","Other":"p:a\\ss"})"));

        QString error;
        QVERIFY2(OnlineResultStore::migrateFromLegacyJson(legacy, result, &error),
                 qPrintable(error));
        QVERIFY(error.isEmpty());

        // 成功迁移 → 旧库改名 .migrated（不删数据，也不留原名被重复迁移）
        QVERIFY(!fileExists(legacy));
        QVERIFY(fileExists(fsPath(dir, QStringLiteral("online_passwords.json.migrated"))));

        OnlineResultStore store(result);
        QCOMPARE(store.count(), 2);
        QCOMPARE(store.passwordFor("测试网络", "测试网络").value_or(""), std::string("密码123"));
        QCOMPARE(store.passwordFor("Other", "Other").value_or(""), std::string("p:a\\ss"));
        // 旧库没有 BSSID/加密/时间 → 一律留空，不许编造
        for (const auto& rec : store.records()) {
            QVERIFY(rec.bssid.empty());
            QVERIFY(rec.encryption.empty());
            QVERIFY(rec.crackedAt.isEmpty());
        }

        // 幂等：旧库已不存在 → 再迁移一次返回 true，且不重复追加
        QVERIFY(OnlineResultStore::migrateFromLegacyJson(legacy, result, &error));
        OnlineResultStore again(result);
        QCOMPARE(again.count(), 2);
    }

    void resultMigrateFailureKeepsFile()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::filesystem::path result = fsPath(dir, QStringLiteral("已猜中.txt"));
        QString error;

        {
            // 旧库不是合法 JSON：返回 false、填错误、**旧文件原样保留**
            const std::filesystem::path legacy = fsPath(dir, QStringLiteral("broken.json"));
            writeBytes(legacy, QByteArrayLiteral("{not json"));
            QVERIFY(!OnlineResultStore::migrateFromLegacyJson(legacy, result, &error));
            QVERIFY(!error.isEmpty());
            QVERIFY(fileExists(legacy));
            QCOMPARE(readBytes(legacy), QByteArrayLiteral("{not json"));
            QVERIFY(!fileExists(fsPath(dir, QStringLiteral("broken.json.migrated"))));
        }
        {
            // 值不是字符串：结构上就不是 {SSID: 密码}
            const std::filesystem::path legacy = fsPath(dir, QStringLiteral("nonstring.json"));
            writeBytes(legacy, QByteArrayLiteral(R"({"a":1})"));
            QVERIFY(!OnlineResultStore::migrateFromLegacyJson(legacy, result, &error));
            QVERIFY(!error.isEmpty());
            QVERIFY(fileExists(legacy));
        }
        {
            // 结果文件写不进去（父路径被普通文件占住）：依旧保留旧库
            const std::filesystem::path legacy = fsPath(dir, QStringLiteral("ok.json"));
            writeBytes(legacy, QByteArrayLiteral(R"({"s":"p"})"));
            QFile blocker(dir.filePath(QStringLiteral("blocker")));
            QVERIFY(blocker.open(QIODevice::WriteOnly));
            blocker.close();
            const std::filesystem::path badResult =
                fsPath(dir, QStringLiteral("blocker/sub/已猜中.txt"));
            QVERIFY(!OnlineResultStore::migrateFromLegacyJson(legacy, badResult, &error));
            QVERIFY(!error.isEmpty());
            QVERIFY(fileExists(legacy));
        }

        // 旧库根本不存在（已经迁移过/用户删了）：不算失败
        QVERIFY(OnlineResultStore::migrateFromLegacyJson(fsPath(dir, QStringLiteral("nope.json")),
                                                         result, &error));
        QVERIFY(error.isEmpty());
    }

    void resultIdentityOf()
    {
        QCOMPARE(OnlineResultStore::identityOf("aa:bb", "ssid"), std::string("aa:bb"));
        QCOMPARE(OnlineResultStore::identityOf("", "ssid"), std::string("ssid"));
        QCOMPARE(OnlineResultStore::identityOf("", ""), std::string());
    }
};

QTEST_MAIN(TestOnlineState)
#include "test_online_state.moc"
