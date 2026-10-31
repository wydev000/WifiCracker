#include <QtQuickTest>
#include <QCoreApplication>
#include <QQmlEngine>
#include <QQmlContext>
#include <QObject>
#include <QFile>
#include <QDir>

#ifndef WIFICRACKER_VERSION
#define WIFICRACKER_VERSION "0.0.0-dev"
#endif

class Setup : public QObject
{
    Q_OBJECT
public slots:
    void applicationAvailable()
    {
        // 与主程序一致：强制 Fusion 样式（支持自定义 background 等）
        qputenv("QT_QUICK_CONTROLS_STYLE", "Fusion");

        QCoreApplication::setOrganizationName(QStringLiteral("WifiCracker"));
        QCoreApplication::setOrganizationDomain(QStringLiteral("wificracker.local"));
        QCoreApplication::setApplicationName(QStringLiteral("qmltests"));
        // 与主程序一致：QML 侧读 Qt.application.version（窗口标题/关于/更新日志对话框），
        // 不设置的话这些位置的版本号会是空串
        QCoreApplication::setApplicationVersion(
            QString::fromLatin1(WIFICRACKER_VERSION));

        // QML 类型（HandshakeListModel/WifiListModel/DictionaryListModel/
        // LogListModel/HashcatConfig/PipelineRunner/AppConfig）由
        // qt_add_qml_module 自动注册，无需手动 qmlRegisterType。

        // 创建测试用临时文件（HandshakeListModel.addFiles 要求文件真实存在）
        // 统一放在构建目录 QUICK_TEST_TMP_DIR 下，避免污染源码目录
#ifndef QUICK_TEST_TMP_DIR
#define QUICK_TEST_TMP_DIR "."
#endif
        QDir tmpDir(QStringLiteral(QUICK_TEST_TMP_DIR));
        tmpDir.mkpath(QStringLiteral("."));
        const QStringList tmpFiles = {
            QStringLiteral("test1.pcap"),
            QStringLiteral("test2.pcap"),
            QStringLiteral("test_add.pcap"),
            QStringLiteral("test_clear_a.pcap"),
            QStringLiteral("test_clear_b.pcap"),
        };
        for (const auto& f : tmpFiles) {
            QFile file(tmpDir.absoluteFilePath(f));
            if (!file.exists()) {
                [[maybe_unused]] bool ok = file.open(QIODevice::WriteOnly);
                file.close();
            }
        }

        // 暴露测试临时目录路径给 QML
        m_testDir = tmpDir.absolutePath();
    }

    void qmlEngineAvailable(QQmlEngine* engine)
    {
        if (engine && !m_testDir.isEmpty()) {
            engine->rootContext()->setContextProperty(
                QStringLiteral("TEST_DIR"), m_testDir);
        }
    }

private:
    QString m_testDir;
};

QUICK_TEST_MAIN_WITH_SETUP(qmltests, Setup)

#include "main.moc"
