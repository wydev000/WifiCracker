#include <QFile>
#include <QTest>

/// 回归：代码里引用的资源路径必须在二进制里真的存在。
///
/// 这类失配是**静默**的：资源注册成了 :/assets/app.ico，代码去读 :/app.ico，
/// QIcon 拿到空图标、QFile 直接打不开，程序照跑不误，日志里也看不到任何异常。
/// 曾经就踩过：main.cpp 写 :/app.ico，图标实际注册在 :/assets/app.ico，
/// 窗口/任务栏图标一直是空的（qt_add_resources 的 ALIAS 只换文件名、保留源目录
/// 层级，得用 BASE 才决定路径）。这里把两条路径钉死，改坏了立刻红。
class TestResources : public QObject {
    Q_OBJECT

private slots:
    void appIconIsRegistered()
    {
        QFile f(QStringLiteral(":/app.ico"));
        QVERIFY2(f.open(QIODevice::ReadOnly),
                 qPrintable(QStringLiteral("窗口图标资源 :/app.ico 打不开：%1").arg(f.errorString())));
        QVERIFY2(f.size() > 0, "窗口图标资源 :/app.ico 是空文件");
    }

    void changelogIsRegistered()
    {
        QFile f(QStringLiteral(":/CHANGELOG.md"));
        QVERIFY2(f.open(QIODevice::ReadOnly),
                 qPrintable(QStringLiteral("更新日志资源 :/CHANGELOG.md 打不开：%1").arg(f.errorString())));
        QVERIFY2(f.size() > 0, "更新日志资源 :/CHANGELOG.md 是空文件");
    }
};

QTEST_MAIN(TestResources)
#include "test_resources.moc"
