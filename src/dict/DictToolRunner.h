#pragma once

#include "DedupEngine.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace wifitools {

// QML/测试共用的去重请求参数（纯数据、可拷贝）。
// int 字段语义与 DedupEngine 枚举一一对应：
//   mode: 0=MultiFile 1=Reference
//   keepPolicy: 0=PreferLarger 1=PreferSmaller
//   strategy: 0=Auto 1=Memory 2=External
//   writeTarget: 0=OutputDir 1=InPlace
struct DedupRequest {
    QStringList targetPaths;
    QStringList referencePaths;
    QString outputDir;
    QString mergedFileName = QStringLiteral("合并去重.txt");
    int mode = 0;
    int keepPolicy = 0;
    int strategy = 0;
    int writeTarget = 0;
    bool recursive = true;
    bool extensionFilter = true;
    bool skipEmptyLines = true;
    bool trimBlank = false;
    bool lowerCase = false;
    bool mergeToSingle = false;

    static DedupRequest fromVariantMap(const QVariantMap& m);
    DedupOptions toOptions() const;
};

class DictToolRunner : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(int percent READ percent NOTIFY progressChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY progressChanged)

public:
    explicit DictToolRunner(QObject* parent = nullptr);
    ~DictToolRunner() override;

    bool running() const { return m_running.load(); }
    int percent() const { return m_percent.load(); }
    QString statusText() const;
    QString lastMergedOutput() const;
    QString lastOutputDir() const;

    // C++ 测试入口：返回空串=已启动，非空=拒绝原因。
    QString startDedup(const DedupRequest& req);
    // QML 入口：JS 对象→DedupRequest 的薄封装。
    Q_INVOKABLE QString startDedupFromMap(const QVariantMap& map);
    Q_INVOKABLE void cancel();
    // 预估入口：同步采样（每文件最多读前 1 MiB、最多 20 个文件），回 estimateReady。
    // 空输入也回默认提示文案，保证预估行永远有内容（添加字典后不再空白）。
    Q_INVOKABLE void requestEstimate(const QVariantMap& map);

signals:
    void finished(bool ok, const QString& message);
    void resultsReady(const QVariantList& rows);
    void logLine(const QString& line);
    void progressChanged(int percent, const QString& text);
    void estimateReady(const QString& text);
    void runningChanged();

private:
    void runInternal(DedupRequest req);
    void emitLog(const QString& line);
    void emitProgress(int pct, const QString& text);
    void setStatus(const QString& s);
    void setLastOutputs(const QString& merged, const QString& dir);

    std::atomic<bool> m_running{false};
    std::atomic<bool> m_cancel{false};
    std::atomic<int> m_percent{0};
    mutable std::mutex m_mutex;
    QString m_statusText;
    QString m_lastMerged;
    QString m_lastDir;
    std::thread m_worker;
};

} // namespace wifitools
