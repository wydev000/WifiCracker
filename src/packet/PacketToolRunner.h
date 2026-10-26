#pragma once

// 握手包工具 QML 门面：格式转换 / 包过滤 / 包预览三入口 + 预估分派。
//
// 仿 DictToolRunner：后台 std::thread + finished/resultsReady/logLine/
// progressChanged/estimateReady 五信号（签名照抄 DictToolRunner.h:128-132，
// 不新增信号名）+ running/percent/statusText 属性与 runningChanged、
// cancel/requestEstimate 入口。同一时刻只跑一个任务（忙时拒绝）。
//
// 信号复用约定（不新增信号名的代价，QML 侧按"自己刚发起了什么"区分）：
//   * startConvertFromMap → resultsReady 行
//     {sourcePath,outputPath,status,total,kept,withSignal,note}；
//   * startFilterFromMap  → 同上（单输出，outputPath 为 *_filtered 同容器文件）；
//   * inspectPacketsFromMap → resultsReady 行是包行
//     {index,bssid,sta,frameType,rssi,hasSignal,channel,freqMhz,timestampUs,len}
//     （rssi 缺失时该 key 不存在，QML 判 undefined 显示 —），
//     紧随其后的 estimateReady 文本即聚合条文案
//     （"共 N 包 / 有信号 M 包 / 最强 -x dBm(..) / 最弱 -y dBm" 或无信号提示；
//     截断时追加" · 仅预览前 N 包（共 M 包），完整结果以运行输出为准"，
//     QML 用该子串判断是否显示截断提示条）。
// 发射顺序（同一线程先 resultsReady 后 estimateReady）即 QML 接收顺序。

#include "PacketConvertEngine.h"
#include "PacketFilterEngine.h"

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

// QML/测试共用的转换请求参数（纯数据、可拷贝）。
// targets: int 列表，与 packet::ConvertTarget 一一对应
//   0=pcap 1=pcapng 2=cap 3=hc22000 4=hccapx。
struct PacketConvertRequest {
    QStringList sourcePaths;
    QString outputDir;
    QList<int> targets;

    static PacketConvertRequest fromVariantMap(const QVariantMap& m);
    packet::PacketConvertOptions toOptions() const;
};

// QML/测试共用的过滤请求参数（纯数据、可拷贝；全部条件可关，全关=原样拷贝）。
struct PacketFilterRequest {
    QStringList sourcePaths;
    QString outputDir;
    QStringList bssids;
    QString essidKey;
    bool useMinDbm = false;
    int minDbm = -70;
    QString frameType;
    QString channelFilter;
    bool handshakeOnly = false;
    bool timeWindow = false;
    quint64 timeBeginUs = 0;
    quint64 timeEndUs = 0;

    static PacketFilterRequest fromVariantMap(const QVariantMap& m);
    packet::PacketFilterOptions toOptions() const;
};

class PacketToolRunner : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(int percent READ percent NOTIFY progressChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY progressChanged)

public:
    explicit PacketToolRunner(QObject* parent = nullptr);
    ~PacketToolRunner() override;

    bool running() const { return m_running.load(); }
    int percent() const { return m_percent.load(); }
    QString statusText() const;
    QString lastOutputDir() const;

    // C++ 测试入口：返回空串=已启动，非空=拒绝原因。
    QString startConvert(const PacketConvertRequest& req);
    QString startFilter(const PacketFilterRequest& req);
    QString inspectPackets(const QString& path, std::size_t previewLimit);
    // QML 入口：JS 对象→Request 的薄封装。
    Q_INVOKABLE QString startConvertFromMap(const QVariantMap& map);
    Q_INVOKABLE QString startFilterFromMap(const QVariantMap& map);
    // map: {path, previewLimit}（previewLimit 省略=5000；0=全量）。
    Q_INVOKABLE QString inspectPacketsFromMap(const QVariantMap& map);
    Q_INVOKABLE void cancel();
    // 预估入口：同步采样，回 estimateReady。map 须带 tool="convert"/"filter"，
    // 其余键与对应 start*FromMap 相同。空输入回默认提示，保证预估行永远有内容。
    Q_INVOKABLE void requestEstimate(const QVariantMap& map);

    // —— QML 动态启用矩阵用的纯函数（输入格式 int = capture::CaptureFormat 数值）——
    Q_INVOKABLE int detectFormat(const QString& path) const;
    Q_INVOKABLE QString suffixForFormat(int fmt) const;
    Q_INVOKABLE bool convertAllowed(int inputFormat, int target) const;
    Q_INVOKABLE bool convertLossy(int inputFormat, int target) const;
    Q_INVOKABLE QString lossyNote(int inputFormat, int target) const;

signals:
    void finished(bool ok, const QString& message);
    void resultsReady(const QVariantList& rows);
    void logLine(const QString& line);
    void progressChanged(int percent, const QString& text);
    void estimateReady(const QString& text);
    void runningChanged();

private:
    void runConvertInternal(PacketConvertRequest req);
    void runFilterInternal(PacketFilterRequest req);
    void runInspectInternal(QString path, std::size_t previewLimit);
    QString startThreaded();
    void emitLog(const QString& line);
    void emitProgress(int pct, const QString& text);
    void setStatus(const QString& s);
    void setLastOutputDir(const QString& dir);

    std::atomic<bool> m_running{false};
    std::atomic<bool> m_cancel{false};
    std::atomic<int> m_percent{0};
    mutable std::mutex m_mutex;
    QString m_statusText;
    QString m_lastDir;
    std::thread m_worker;
};

} // namespace wifitools
