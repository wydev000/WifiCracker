#include <QTest>
#include <QTemporaryDir>
#include <fstream>
#include "../src/loader/DictionaryLoader.h"

using namespace wifitools;

class TestDictionaryLoader : public QObject {
    Q_OBJECT

private slots:
    void testLoad() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // 创建字典文件
        std::ofstream dict((dir.path() + "/dict1.txt").toStdString());
        dict << "password\n";
        dict.close();

        // 创建列表文件（用 ASCII 名称避免编码问题）
        QString listFile = dir.filePath("dictlist.txt");
        std::ofstream out(listFile.toStdString());
        out << "dict1.txt\n";          // 相对路径
        out << "# comment\n";          // 注释
        out << "\n";                   // 空行
        out << "C:/nonexistent/dict2.txt\n"; // 不存在的文件
        out.close();

        std::filesystem::path basePath = dir.path().toStdString();
        auto entries = DictionaryLoader::load(listFile.toStdString(), basePath);
        QCOMPARE(entries.size(), size_t(2)); // 注释和空行被跳过
        QVERIFY(entries[0].exists);
        QVERIFY(!entries[1].exists);
    }

    void testLoadMissingFile() {
        auto entries = DictionaryLoader::load("C:/nonexistent/list.txt", "C:/");
        QCOMPARE(entries.size(), size_t(0));
    }

    void testLoadFromPaths() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        std::ofstream dict((dir.path() + "/dict1.txt").toStdString());
        dict << "password\n";
        dict.close();

        std::vector<std::string> paths = {"dict1.txt", "C:/nonexistent/dict2.txt"};
        auto entries = DictionaryLoader::loadFromPaths(paths, dir.path().toStdString());
        QCOMPARE(entries.size(), size_t(2));
        QVERIFY(entries[0].exists);
        QVERIFY(!entries[1].exists);
    }

    void testSave() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        std::vector<DictEntry> entries;
        DictEntry e1;
        e1.rawLine = "dict1.txt";
        e1.path = dir.path().toStdString() + "/dict1.txt";
        e1.exists = true;
        entries.push_back(e1);

        DictEntry e2;
        e2.rawLine = "dict2.txt";
        e2.path = dir.path().toStdString() + "/dict2.txt";
        e2.exists = false;
        entries.push_back(e2);

        QString listFile = dir.filePath("out_list.txt");
        bool ok = DictionaryLoader::save(entries, listFile.toStdString(), dir.path().toStdString());
        QVERIFY(ok);

        // 读回验证
        auto loaded = DictionaryLoader::load(listFile.toStdString(), dir.path().toStdString());
        QCOMPARE(loaded.size(), size_t(2));
    }
};

QTEST_MAIN(TestDictionaryLoader)
#include "test_dictionary_loader.moc"