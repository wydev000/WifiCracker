#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QFile>
#include <QFileInfo>
#include <fstream>
#include "../src/ui/DictionaryListModel.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

using namespace wifitools;

class TestDictionaryListModel : public QObject {
    Q_OBJECT

private:
    // 写一个指定大小的字典文件（ASCII 文件名，避免编码问题）
    static QString writeDict(const QString& path, int bytes)
    {
        std::ofstream out(path.toStdString(), std::ios::binary);
        out << std::string(bytes, 'a') << "\n";
        out.close();
        return path;
    }

    static QString state(const DictionaryListModel& model, int row)
    {
        return model.data(model.index(row, 0), DictionaryListModel::StateRole)
            .toString();
    }

private slots:
    // 目录是合法词表（hashcat 原生支持文件夹）：不该被可读性探测误判
    void test_directoryIsUsable() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto status = DictionaryListModel::probePath(dir.path());
        QCOMPARE(status.state, PathState::Ok);
        QVERIFY(status.isDir);
        QVERIFY(status.reason.isEmpty());

        DictionaryListModel model;
        model.addPaths({dir.path()});
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.enabledPaths().size(), 1);
        QCOMPARE(model.enabledBadPaths().size(), 0);
        QCOMPARE(state(model, 0), QStringLiteral("ok"));
    }

    void test_missingFileIsMissingNotUnreadable() {
        const auto status = DictionaryListModel::probePath(
            QStringLiteral("X:/definitely-not-here-12345.txt"));
        QCOMPARE(status.state, PathState::Missing);
        QVERIFY(!status.reason.isEmpty());
    }

    // 磁盘移除/文件被删：refreshExists 必须把已勾选的行翻成不可用
    void test_refreshDetectsDeletion() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = writeDict(dir.filePath("dict1.txt"), 16);

        DictionaryListModel model;
        model.addPaths({path});
        QCOMPARE(model.enabledPaths().size(), 1);
        QVERIFY(QFile::remove(path));

        model.refreshExists();
        QCOMPARE(state(model, 0), QStringLiteral("missing"));
        QCOMPARE(model.data(model.index(0, 0), DictionaryListModel::ExistsRole).toBool(),
                 false);
        QCOMPARE(model.enabledPaths().size(), 0);
        QCOMPARE(model.enabledBadPaths(), QStringList{path});
        // 原因说明面向用户，且不再是「一切都是不存在」的一句话
        QVERIFY(!model.data(model.index(0, 0), DictionaryListModel::ReasonRole)
                     .toString().isEmpty());
    }

    // 反向：添加时不存在的文件，之后被创建出来 → 重新纳入 enabledPaths
    void test_refreshDetectsCreation() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("later.txt");

        DictionaryListModel model;
        model.addPaths({path});
        QCOMPARE(model.enabledBadPaths().size(), 1);
        QCOMPARE(model.enabledPaths().size(), 0);

        writeDict(path, 8);
        model.refreshExists();
        QCOMPARE(state(model, 0), QStringLiteral("ok"));
        QCOMPARE(model.enabledPaths(), QStringList{path});
        QCOMPARE(model.enabledBadPaths().size(), 0);
    }

    // 没变化就不发信号：避免 delegate 闪烁、列表滚动位置被重置
    void test_refreshNoSignalWhenNothingChanged() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        DictionaryListModel model;
        model.addPaths({writeDict(dir.filePath("dict1.txt"), 4)});

        QSignalSpy dataSpy(&model, &DictionaryListModel::dataChanged);
        QSignalSpy selSpy(&model, &DictionaryListModel::selectionChanged);
        model.refreshExists();
        model.refreshExists();
        QCOMPARE(dataSpy.count(), 0);
        QCOMPARE(selSpy.count(), 0);

        QVERIFY(QFile::remove(dir.filePath("dict1.txt")));
        model.refreshExists();
        QCOMPARE(dataSpy.count(), 1);
        QCOMPARE(selSpy.count(), 1);
        // 只有状态/大小/原因变化才发；勾选状态不在这批角色里
        const auto roles = dataSpy.takeFirst().at(2).toList();
        QVERIFY(roles.contains(DictionaryListModel::ExistsRole));
        QVERIFY(roles.contains(DictionaryListModel::StateRole));
        QVERIFY(roles.contains(DictionaryListModel::ReasonRole));
        QVERIFY(!roles.contains(DictionaryListModel::EnabledRole));
    }

    // 文件被改写后大小要跟上（size 与 exists 一起刷新）
    void test_refreshUpdatesSize() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = writeDict(dir.filePath("dict1.txt"), 4);
        DictionaryListModel model;
        model.addPaths({path});
        const auto idx = model.index(0, 0);
        const qint64 before =
            model.data(idx, DictionaryListModel::SizeRole).toLongLong();
        QVERIFY(before > 0);

        writeDict(path, 4096);
        model.refreshExists();
        const qint64 after = model.data(idx, DictionaryListModel::SizeRole).toLongLong();
        QVERIFY(after > before);
        QCOMPARE(state(model, 0), QStringLiteral("ok"));
    }

    // 存在但打不开：独占句柄模拟「被其他程序占用」，必须报不可读而非「不存在」
    void test_unreadableIsDistinguished() {
#ifdef Q_OS_WIN
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = writeDict(dir.filePath("locked.txt"), 32);

        // dwShareMode = 0：任何其他打开请求都会失败（sharing violation）
        HANDLE h = CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()),
                               GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        QVERIFY(h != INVALID_HANDLE_VALUE);

        const auto status = DictionaryListModel::probePath(path);
        QCOMPARE(status.state, PathState::Unreadable);
        QVERIFY(!status.reason.isEmpty());
        // 不可读的行不得进入 enabledPaths（hashcat 同样打不开它）
        DictionaryListModel model;
        model.addPaths({path});
        QCOMPARE(model.enabledPaths().size(), 0);
        QCOMPARE(model.enabledBadPaths(), QStringList{path});
        QCOMPARE(state(model, 0), QStringLiteral("unreadable"));

        // 独占句柄释放后应自动恢复可用
        CloseHandle(h);
        model.refreshExists();
        QCOMPARE(state(model, 0), QStringLiteral("ok"));
        QCOMPARE(model.enabledPaths().size(), 1);
#else
        QSKIP("独占句柄模拟仅适用于 Windows");
#endif
    }

    // 超长路径：Qt 能 stat 到、管线（std::filesystem，无 \\?\ 前缀）打不开，
    // 模型必须提前判为路径异常，两者结论才一致
    void test_overlongPathIsPathError() {
        QString longPath = QStringLiteral("C:/");
        longPath += QString(300, QLatin1Char('a'));
        longPath += QStringLiteral("/dict.txt");
        const auto status = DictionaryListModel::probePath(longPath);
        QCOMPARE(status.state, PathState::PathError);

        DictionaryListModel model;
        model.addPaths({longPath});
        QCOMPARE(model.enabledBadPaths(), QStringList{longPath});
        QCOMPARE(state(model, 0), QStringLiteral("pathError"));
    }

    // 已扩展长度形式的超长路径不受长度闸门限制（交由真实存在性判定）
    void test_extendedLengthPathSkipsLengthGate() {
        QString longPath = QStringLiteral("\\\\?\\C:/");
        longPath += QString(300, QLatin1Char('a'));
        longPath += QStringLiteral("/dict.txt");
        const auto status = DictionaryListModel::probePath(longPath);
        // 不该是「路径过长」，只能是真实的探测结果（此处文件不存在 → missing）
        QCOMPARE(status.state, PathState::Missing);
    }

    void test_enabledBadEntriesCarryStateAndReason() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString gone = dir.filePath("gone.txt");
        const QString okPath = writeDict(dir.filePath("ok.txt"), 4);

        DictionaryListModel model;
        model.addPaths({gone, okPath});
        const auto entries = model.enabledBadEntries();
        QCOMPARE(entries.size(), 1);
        const auto m = entries.first().toMap();
        QCOMPARE(m.value("path").toString(), gone);
        QCOMPARE(m.value("state").toString(), QStringLiteral("missing"));
        QVERIFY(!m.value("reason").toString().isEmpty());

        // 去勾后不再算「不可用条目」
        model.setEnabled(0, false);
        QCOMPARE(model.enabledBadEntries().size(), 0);
        QCOMPARE(model.enabledBadPaths().size(), 0);
    }

    void test_clearAndRestoreReProbes() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = writeDict(dir.filePath("dict1.txt"), 4);

        DictionaryListModel model;
        model.addPaths({path});
        model.setEnabled(0, false);
        model.restoreFromEntries(model.allEntries());
        QCOMPARE(model.rowCount(), 1);
        // restoreFromEntries 走 addPaths → 重新探测 + 重放勾选
        QCOMPARE(model.data(model.index(0, 0), DictionaryListModel::EnabledRole)
                     .toBool(), false);
        QVERIFY(QFile::remove(path));
        model.restoreFromEntries(model.allEntries());
        QCOMPARE(state(model, 0), QStringLiteral("missing"));
    }
};

QTEST_MAIN(TestDictionaryListModel)
#include "test_dictionary_list_model.moc"
