#include "OnlineGuessRunner.h"

#include "../dict/DictLineReader.h"
#include "OnlineAttemptedStore.h"
#include "OnlinePasswordStore.h"
#include "OnlineProfileXml.h"

#include <QDir>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QVariant>

#include <algorithm>
#include <cctype>
#include <chrono>

namespace wifitools {

namespace {

std::string trimAscii(const std::string& s)
{
    size_t b = 0;
    while (b < s.size()
           && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n' || s[b] == '\v'
               || s[b] == '\f'))
        ++b;
    size_t e = s.size();
    while (e > b
           && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n'
               || s[e - 1] == '\v' || s[e - 1] == '\f'))
        --e;
    return s.substr(b, e - b);
}

std::string upperAscii(const std::string& s)
{
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::toupper(c));
    });
    return out;
}

bool isOpenAuth(const std::string& authentication)
{
    // 对齐 password_candidates：auth.upper() 含 OPEN，或原串含"开放"（不对 upper）。
    return upperAscii(authentication).find("OPEN") != std::string::npos
        || authentication.find("\xe5\xbc\x80\xe6\x94\xbe") != std::string::npos; // 开放
}

QString ssidQ(const std::string& ssid)
{
    // 内部 std::string 一律 UTF-8：显式 fromUtf8，避免 fromStdString 的
    // 隐式编码依赖；GBK 字典已在入库前归一化为 UTF-8，此处不再回退。
    return QString::fromUtf8(ssid.data(), static_cast<qsizetype>(ssid.size()));
}

QString nicQ(const std::string& name)
{
    return QString::fromUtf8(name.data(), static_cast<qsizetype>(name.size()));
}

/// 字典原始字节 → UTF-8 归一化（GBK 保真）：严格 UTF-8 能解则直接用；
/// 否则按本地编码（中文 Windows = GBK）解后转 UTF-8，避免
/// QString::fromStdString 把 GBK 字节当 UTF-8 解释成 U+FFFD（不可逆丢失）。
/// 已是 UTF-8 的文件走零拷贝路径，无额外开销。
static std::string normalizeToUtf8(const std::string& raw)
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

} // namespace

OnlineGuessRunner::OnlineGuessRunner(QObject* parent)
    : QObject(parent)
{
}

OnlineGuessRunner::~OnlineGuessRunner()
{
    m_cancel.store(true);
    if (m_worker.joinable()) {
        if (std::this_thread::get_id() != m_worker.get_id())
            m_worker.join();
        else
            m_worker.detach();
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
            m_config.targets.push_back(
                OnlineGuessTarget{m.value(QStringLiteral("ssid")).toString().toStdString(),
                                  m.value(QStringLiteral("authentication")).toString().toStdString(),
                                  m.value(QStringLiteral("encryption")).toString().toStdString()});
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
    setPath("passwordFile", m_config.passwordFile);
    setPath("attemptedFile", m_config.attemptedFile);
    setPath("progressFile", m_config.progressFile);
    setPath("tempDir", m_config.tempDir);
    if (map.contains(QStringLiteral("connectTimeoutSec")))
        m_config.connectTimeoutSec = map.value(QStringLiteral("connectTimeoutSec")).toInt();
    if (map.contains(QStringLiteral("disconnectTimeoutSec")))
        m_config.disconnectTimeoutSec = map.value(QStringLiteral("disconnectTimeoutSec")).toInt();
    if (map.contains(QStringLiteral("connectPollMs")))
        m_config.connectPollMs = map.value(QStringLiteral("connectPollMs")).toInt();
    if (map.contains(QStringLiteral("disconnectPollMs")))
        m_config.disconnectPollMs = map.value(QStringLiteral("disconnectPollMs")).toInt();
    if (map.contains(QStringLiteral("loopOrder")))
        m_config.loopOrder = map.value(QStringLiteral("loopOrder")).toString();
    if (map.contains(QStringLiteral("stopOnFirstSuccess")))
        m_config.stopOnFirstSuccess = map.value(QStringLiteral("stopOnFirstSuccess")).toBool();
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
    if (m_worker.joinable())
        m_worker.join();
    m_running.store(true);
    m_worker = std::thread([this] { run(); });
}

void OnlineGuessRunner::cancel()
{
    m_cancel.store(true);
}

void OnlineGuessRunner::setPaused(bool paused)
{
    if (m_paused.exchange(paused) == paused)
        return;
    // 状态格即时反馈（worker 侧暂停点不发 guessStatusChanged，避免与进度信号交错）。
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
    clearProgress(cfg);
}

QString OnlineGuessRunner::progressFingerprint(const OnlineGuessConfig& cfg)
{
    QStringList parts;
    for (const auto& n : cfg.interfaces)
        parts << QString::fromStdString(n.name);
    QStringList tg;
    for (const auto& t : cfg.targets)
        tg << QString::fromStdString(t.ssid + "|" + t.authentication + "|" + t.encryption);
    QStringList dicts;
    for (const auto& p : cfg.dictPaths) {
        // 字典按“内容哈希”而非路径：同路径改内容（测试换字典/用户换文件）即作废旧进度。
        // 读失败（文件被删）则回退路径，保证指纹仍可用。
        QFile df(QString::fromStdWString(p.wstring()));
        if (df.open(QIODevice::ReadOnly)) {
            QCryptographicHash h(QCryptographicHash::Sha1);
            if (h.addData(&df))
                dicts << QString::fromLatin1(h.result().toHex());
            else
                dicts << QString::fromStdWString(p.wstring());
        } else {
            dicts << QString::fromStdWString(p.wstring());
        }
    }
    // 注意：passwordFile/attempedFile/progressFile/tempDir 是“记录位置”不是“猜测内容”，
    // 换文件路径不影响组合序列，故不进指纹；只看网卡/目标/字典内容/循环顺序/超时。
    return QStringList{parts.join(QStringLiteral(",")),
                       tg.join(QStringLiteral(",")),
                       dicts.join(QStringLiteral(",")),
                       cfg.loopOrder,
                       QString::number(cfg.connectTimeoutSec),
                       QString::number(cfg.disconnectTimeoutSec)}
        .join(QStringLiteral("||"));
}

std::optional<qlonglong> OnlineGuessRunner::readProgress(const OnlineGuessConfig& cfg)
{
    // Early-exit：无进度文件/文件不存在时不算指纹（避免全量哈希字典）。
    if (cfg.progressFile.empty())
        return std::nullopt;
    std::error_code ec;
    if (!std::filesystem::exists(cfg.progressFile, ec))
        return std::nullopt;
    return readProgress(cfg, progressFingerprint(cfg));
}

std::optional<qlonglong> OnlineGuessRunner::readProgress(const OnlineGuessConfig& cfg,
                                                         const QString& fingerprint)
{
    if (cfg.progressFile.empty())
        return std::nullopt;
    QFile f(QString::fromStdWString(cfg.progressFile.wstring()));
    if (!f.open(QIODevice::ReadOnly))
        return std::nullopt;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    if (o.value(QStringLiteral("fingerprint")).toString() != fingerprint)
        return std::nullopt; // 配置变化，旧进度作废
    const qlonglong done = o.value(QStringLiteral("doneCombos")).toVariant().toLongLong();
    const qlonglong total = o.value(QStringLiteral("total")).toVariant().toLongLong();
    if (done < 0 || total <= 0 || done >= total)
        return std::nullopt;
    return done;
}

void OnlineGuessRunner::writeProgress(const OnlineGuessConfig& cfg, qlonglong doneCombos,
                                      qlonglong total)
{
    writeProgress(cfg, doneCombos, total, progressFingerprint(cfg));
}

void OnlineGuessRunner::writeProgress(const OnlineGuessConfig& cfg, qlonglong doneCombos,
                                      qlonglong total, const QString& fingerprint)
{
    if (cfg.progressFile.empty() || doneCombos < 0 || total <= 0)
        return;
    QJsonObject o;
    o[QStringLiteral("fingerprint")] = fingerprint;
    o[QStringLiteral("doneCombos")] = doneCombos;
    o[QStringLiteral("total")] = total;
    o[QStringLiteral("savedAt")] = QDateTime::currentDateTime().toString(Qt::ISODate);
    QFile f(QString::fromStdWString(cfg.progressFile.wstring()));
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

void OnlineGuessRunner::clearProgress(const OnlineGuessConfig& cfg)
{
    if (cfg.progressFile.empty())
        return;
    std::error_code ec;
    std::filesystem::remove(cfg.progressFile, ec);
}

bool OnlineGuessRunner::hasResumableProgress()
{
    // 快照拷贝后解锁再读文件：progressFingerprint 要全量哈希字典，
    // 不能让 QML 查询线程长期占着 m_mutex（start() 的 setConfigMap 会饿死）。
    OnlineGuessConfig cfg;
    {
        std::scoped_lock lk(m_mutex);
        cfg = m_config;
    }
    return readProgress(cfg).has_value();
}

QString OnlineGuessRunner::resumeInfoText()
{
    OnlineGuessConfig cfg;
    {
        std::scoped_lock lk(m_mutex);
        cfg = m_config;
    }
    const auto pos = readProgress(cfg);
    if (!pos.has_value())
        return {};
    QFile f(QString::fromStdWString(cfg.progressFile.wstring()));
    QString when;
    if (f.open(QIODevice::ReadOnly))
        when = QJsonDocument::fromJson(f.readAll())
                   .object()
                   .value(QStringLiteral("savedAt"))
                   .toString();
    QString text = QStringLiteral("上次已完成 %1 个组合").arg(*pos);
    if (!when.isEmpty())
        text += QStringLiteral("（%1）").arg(when);
    text += QStringLiteral("，是否从停止位置继续？\n选“否”从头开始。");
    return text;
}

QString OnlineGuessRunner::formatEta(qint64 totalSeconds)
{
    if (totalSeconds < 60)
        return QStringLiteral("约 %1 秒").arg(totalSeconds);
    if (totalSeconds < 3600)
        return QStringLiteral("约 %1 分 %2 秒").arg(totalSeconds / 60).arg(totalSeconds % 60);
    return QStringLiteral("约 %1 小时 %2 分")
        .arg(totalSeconds / 3600)
        .arg((totalSeconds % 3600) / 60);
}

bool OnlineGuessRunner::isConnectedState(const std::string& state)
{
    std::string s = trimAscii(state);
    std::string lowered = s;
    std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (lowered == "connected")
        return true;
    // 中文无大小写，原串比
    return s == "\xe5\xb7\xb2\xe8\xbf\x9e\xe6\x8e\xa5"       // 已连接
        || s == "\xe5\xb7\xb2\xe9\x80\xa3\xe7\xb7\x9a"; // 已連線
}

QString OnlineGuessRunner::profileFileName(const std::string& ifaceName)
{
    std::string safe;
    for (const char c : ifaceName) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        safe += ok ? c : '_';
    }
    if (safe.empty())
        safe = "nic";
    return QStringLiteral("profile_%1.xml").arg(QString::fromStdString(safe));
}

QString OnlineGuessRunner::opDetail(const NetshResult& r, const QString& fallback)
{
    if (!r.stderrText.isEmpty())
        return r.stderrText.trimmed();
    if (!r.stdoutText.isEmpty())
        return r.stdoutText.trimmed();
    return fallback;
}

void OnlineGuessRunner::sleepSlice(int totalMs)
{
    if (totalMs <= 0)
        return;
    int slept = 0;
    while (slept < totalMs) {
        if (m_cancel.load())
            return;
        const int step = std::min(50, totalMs - slept);
        std::this_thread::sleep_for(std::chrono::milliseconds(step));
        slept += step;
    }
}

bool OnlineGuessRunner::takeGapCancel()
{
    if (m_cancel.load()) {
        emit logMessage(QStringLiteral("任务已取消"));
        return true;
    }
    return false;
}

bool OnlineGuessRunner::waitIfPaused()
{
    // 方案1：只在组合间隙停住，in-flight 的 netsh 不中断；
    // 用 50ms 切片等待，保持对 cancel 的响应。被取消时打"任务已取消"行，
    // 调用方补"任务结束"+finishLocked(1)（与 takeGapCancel 同口径）。
    while (m_paused.load()) {
        if (m_cancel.load()) {
            emit logMessage(QStringLiteral("任务已取消"));
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return m_cancel.load();
}

QVariantMap OnlineGuessRunner::statusSnapshot(const OnlineGuessConfig& cfg,
                                              const QString& dictName,
                                              const QString& progressText,
                                              const QString& statusText) const
{
    QVariantMap info;
    info[QStringLiteral("dict")] = dictName;
    if (m_samples.empty()) {
        info[QStringLiteral("speed")] = QStringLiteral("—");
        info[QStringLiteral("eta")] = QStringLiteral("—");
    } else {
        qint64 sum = 0;
        for (const qint64 v : m_samples)
            sum += v;
        const double avgMs = static_cast<double>(sum) / static_cast<double>(m_samples.size());
        const double perMin = avgMs > 0 ? 60000.0 / avgMs : 0.0;
        info[QStringLiteral("speed")] =
            QStringLiteral("约 %1 次/分").arg(perMin, 0, 'f', 1);
        const qlonglong remain = m_total > m_done ? m_total - m_done : 0;
        const qint64 etaSec =
            static_cast<qint64>(avgMs * static_cast<double>(remain) / 1000.0);
        info[QStringLiteral("eta")] = formatEta(etaSec);
    }
    const int pct =
        m_total > 0 ? static_cast<int>(m_done * 100 / m_total) : 0;
    info[QStringLiteral("progress")] = std::clamp(pct, 0, 100);
    info[QStringLiteral("progressText")] = progressText;
    info[QStringLiteral("cracked")] = static_cast<int>(m_cracked.size());
    info[QStringLiteral("total")] = static_cast<int>(cfg.targets.size());
    info[QStringLiteral("status")] = statusText;
    return info;
}

void OnlineGuessRunner::emitStatus(const OnlineGuessConfig& cfg, const QString& dictName,
                                   const QString& progressText, const QString& statusText)
{
    const int pct = m_total > 0 ? static_cast<int>(m_done * 100 / m_total) : 0;
    if (pct == m_statusCachePct)
        return; // 整数节流，仿 PipelineRunner::m_statusCachePct
    m_statusCachePct = pct;
    emit guessStatusChanged(statusSnapshot(cfg, dictName, progressText, statusText));
}

void OnlineGuessRunner::finishLocked(int exitCode, const QString& statusText)
{
    Q_UNUSED(statusText);
    m_running.store(false);
    emit finished(exitCode);
}

bool OnlineGuessRunner::waitConnected(const OnlineNetshOps& ops, const QString& iface,
                                      const std::string& ssid, const OnlineGuessConfig& cfg)
{
    const qint64 budgetMs = static_cast<qint64>(cfg.connectTimeoutSec) * 1000;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < budgetMs) {
        if (m_cancel.load())
            return false;
        NetshResult r = ops.showInterfaces(iface);
        if (!r.ok) {
            emit logMessage(QStringLiteral("读取连接状态失败：") + opDetail(r, QStringLiteral("未知错误")));
        } else {
            const auto ifs = NetshOutput::parseInterfaces(r.stdoutText.toStdString());
            const std::string want = iface.toStdString();
            for (const auto& e : ifs) {
                if (e.name == want && e.ssid == ssid && isConnectedState(e.state))
                    return true;
            }
        }
        sleepSlice(cfg.connectPollMs);
    }
    return false;
}

bool OnlineGuessRunner::waitDisconnected(const OnlineNetshOps& ops, const QString& iface,
                                         const std::string& ifaceName, const OnlineGuessConfig& cfg)
{
    Q_UNUSED(ifaceName);
    const qint64 budgetMs = static_cast<qint64>(cfg.disconnectTimeoutSec) * 1000;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < budgetMs) {
        if (m_cancel.load())
            return false;
        NetshResult r = ops.showInterfaces(iface);
        if (!r.ok)
            return false; // 对齐 wait_disconnected：异常直接回 False
        const auto ifs = NetshOutput::parseInterfaces(r.stdoutText.toStdString());
        const std::string want = iface.toStdString();
        bool found = false;
        for (const auto& e : ifs) {
            if (e.name != want)
                continue;
            found = true;
            // 断开判定：SSID 为空（对齐 try_network：只要还挂在本 SSID 就继续等）；
            // 不强求 state 字样（中文"已断开"/"断开"口径不一，无可靠枚举可抄）。
            if (e.ssid.empty())
                return true;
        }
        if (!found)
            return false; // 网卡在输出中消失：驱动被禁用/拔出，等下去无意义
        sleepSlice(cfg.disconnectPollMs);
    }
    return false;
}

bool OnlineGuessRunner::tryCombo(const OnlineNetshOps& ops, const OnlineGuessConfig& cfg,
                                 const CandTarget& cand, const std::optional<std::string>& password,
                                 const QString& attemptLabel, const QString& progressText,
                                 const QString& dictName,
                                 OnlinePasswordStore* passwords, OnlineAttemptedStore* attempted)
{
    const std::string& ssid = cand.target.ssid;
    const QString qSsid = ssidQ(ssid);
    const std::string attKey = password.value_or("");

    // 已试判定：连接之前先查，不计尝试、不发 attemptFinished、不碰网卡
    if (attempted && attempted->contains(ssid, attKey)) {
        emit logMessage(QStringLiteral("已尝试过，跳过：") + qSsid);
        return false;
    }

    ++m_attemptSeq;
    if (password.has_value())
        emit logMessage(QStringLiteral("尝试 %1：第 %2").arg(qSsid, attemptLabel));
    else
        emit logMessage(QStringLiteral("尝试 %1：开放网络").arg(qSsid));

    const std::filesystem::path tempDir =
        cfg.tempDir.empty() ? std::filesystem::path(QDir::tempPath().toStdWString())
                            : cfg.tempDir;
    bool didTry = false;
    bool connected = false;

    for (const auto& nic : cfg.interfaces) {
        if (m_cancel.load())
            return false; // 静默：组合内取消不打"任务已取消"，由间隙检查打
        const QString qNic = nicQ(nic.name);
        const QString nicLabel = QString::fromStdString(nic.label());
        emit logMessage(QStringLiteral("使用网卡：") + nicLabel);

        NetshResult disc = ops.disconnect(qNic);
        if (!disc.ok)
            emit logMessage(QStringLiteral("断开当前 WiFi 失败，继续尝试连接：")
                            + opDetail(disc, QStringLiteral("未知错误")));
        waitDisconnected(ops, qNic, nic.name, cfg);

        NetshResult del = ops.deleteProfile(qSsid, qNic);
        if (!del.ok)
            emit logMessage(QStringLiteral("清理旧 Profile：") + opDetail(del, QStringLiteral("未删除旧 Profile")));

        const QString fileName = profileFileName(nic.name);
        const std::filesystem::path tmpFile = tempDir / fileName.toStdWString();
        if (!ops.writeProfile(tempDir, fileName.toStdString(), ssid, password,
                              cand.target.authentication, cand.target.encryption)) {
            emit logMessage(QStringLiteral("连接失败：写入 Profile 失败"));
            std::error_code ecW;
            std::filesystem::remove(tmpFile, ecW);
            continue; // 下一网卡
        }
        const QString absPath = QString::fromStdWString(tmpFile.wstring());
        NetshResult add = ops.addProfile(absPath, qNic);
        if (!add.ok) {
            emit logMessage(QStringLiteral("连接失败：") + opDetail(add, QStringLiteral("导入 Profile 失败")));
            didTry = true;
            std::error_code ec0;
            std::filesystem::remove(tmpFile, ec0);
            continue;
        }
        QElapsedTimer connTimer;
        connTimer.start();
        NetshResult conn = ops.connect(qSsid, qNic);
        if (!conn.ok) {
            emit logMessage(QStringLiteral("连接失败：") + opDetail(conn, QStringLiteral("连接 WiFi 失败")));
            m_samples.push_back(connTimer.elapsed());
            if (m_samples.size() > kSpeedWindow)
                m_samples.pop_front();
            didTry = true;
            std::error_code ec0;
            std::filesystem::remove(tmpFile, ec0);
            continue;
        }
        const bool ok = waitConnected(ops, qNic, ssid, cfg);
        m_samples.push_back(connTimer.elapsed());
        if (m_samples.size() > kSpeedWindow)
            m_samples.pop_front();
        didTry = true;
        std::error_code ec1;
        std::filesystem::remove(tmpFile, ec1);

        if (ok) {
            connected = true;
            if (attempted)
                attempted->markAttempted(ssid, attKey);
            if (password.has_value() && passwords)
                passwords->set(ssid, *password);
            m_cracked.insert(ssid);
            emit networkCracked(qSsid, password.has_value()
                                            ? QString::fromStdString(*password)
                                            : QString());
            emit logMessage(QStringLiteral("连接成功：%1 / %2").arg(qSsid, nicLabel));
            break; // 该组合已连上，不再轮试其余网卡
        }
        emit logMessage(QStringLiteral("连接失败：%1 未确认连接").arg(qSsid));
    }

    // 进度按组合推进一次（多网卡轮试不重复计；add/connect 失败同样计一次真实尝试；
    // 纯 write 失败未真实连接，不计）。
    if (didTry) {
        ++m_done;
        emit attemptFinished(qSsid, m_attemptSeq, m_total, connected);
        emitStatus(cfg, dictName, progressText, QStringLiteral("尝试中"));
        if (attempted && !connected)
            attempted->markAttempted(ssid, attKey);
    }
    return connected;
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
            // 真实 netsh：cancel 直通 NetshClient 切片
            ops.disconnect = [this](const QString& iface) {
                NetshClient c;
                return c.run(NetshClient::disconnectArgs(iface), 25000, &m_cancel);
            };
            ops.deleteProfile = [this](const QString& ssid, const QString& iface) {
                NetshClient c;
                return c.run(NetshClient::deleteProfileArgs(ssid, iface), 25000, &m_cancel);
            };
            ops.writeProfile = [](const std::filesystem::path& dir, const std::string& fileName,
                                   const std::string& ssid, const std::optional<std::string>& pw,
                                   const std::string& auth, const std::string& enc) {
                return OnlineProfileXml::writeProfile(dir, fileName, ssid, pw, auth, enc);
            };
            ops.addProfile = [this](const QString& absPath, const QString& iface) {
                NetshClient c;
                return c.run(NetshClient::addProfileArgs(absPath, iface), 25000, &m_cancel);
            };
            ops.connect = [this](const QString& ssid, const QString& iface) {
                NetshClient c;
                return c.run(NetshClient::connectArgs(ssid, iface), 40000, &m_cancel);
            };
            ops.showInterfaces = [this](const QString& iface) {
                NetshClient c;
                return c.run(NetshClient::showInterfacesArgs(iface), 25000, &m_cancel);
            };
        }
    }

    m_cracked.clear();
    m_samples.clear();
    m_done = 0;
    m_total = 1;
    m_attemptSeq = 0;
    m_statusCachePct = -1;

    // 启动前校验三件套（QML 用行内提示 + 日志，不弹窗）
    if (cfg.interfaces.empty() || cfg.targets.empty() || cfg.dictPaths.empty()) {        if (cfg.interfaces.empty())
            emit logMessage(QStringLiteral("请勾选至少一个网卡"));
        if (cfg.targets.empty())
            emit logMessage(QStringLiteral("请勾选至少一个 WiFi"));
        if (cfg.dictPaths.empty())
            emit logMessage(QStringLiteral("请勾选至少一个字典"));
        emit logMessage(QStringLiteral("任务结束"));
        finishLocked(1, QStringLiteral("已取消"));
        return;
    }

    std::unique_ptr<OnlinePasswordStore> passwords;
    if (!cfg.passwordFile.empty())
        passwords = std::make_unique<OnlinePasswordStore>(cfg.passwordFile);
    std::unique_ptr<OnlineAttemptedStore> attempted;
    if (!cfg.attemptedFile.empty())
        attempted = std::make_unique<OnlineAttemptedStore>(cfg.attemptedFile);

    // 1. 流式读字典：strip + 空行跳过 + 跨文件去重；不跳过 # 行（对齐 read_dict_passwords）
    std::vector<std::string> dictPasswords;
    std::unordered_set<std::string> seen;
    QStringList dictNames;
    bool dictCapped = false;
    for (const auto& p : cfg.dictPaths) {
        if (m_cancel.load()) {
            emit logMessage(QStringLiteral("任务已取消"));
            emit logMessage(QStringLiteral("任务结束"));
            finishLocked(1, QStringLiteral("已取消"));
            return;
        }
        const QString base = QString::fromStdWString(p.filename().wstring());
        dictNames << base;
        DictLineReader reader(p);
        if (!reader.isOpen()) {
            emit logMessage(QStringLiteral("读取字典失败 %1：%2")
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
            std::string pw = trimAscii(std::string(*line));
            // GBK 保真：字典原始字节归一化为 UTF-8，避免 fromStdString 把 GBK
            // 当 UTF-8 解释成 U+FFFD（不可逆丢失）；UTF-8 文件走零拷贝路径。
            pw = normalizeToUtf8(pw);
            if (pw.empty())
                continue;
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
        emit logMessage(QStringLiteral("读取字典 %1：%2 条有效密码").arg(base).arg(count));
        if (dictCapped) {
            emit logMessage(QStringLiteral("字典超过 %1 条上限，已截断").arg(kMaxPasswords));
            break;
        }
        if (m_cancel.load()) {
            emit logMessage(QStringLiteral("任务已取消"));
            emit logMessage(QStringLiteral("任务结束"));
            finishLocked(1, QStringLiteral("已取消"));
            return;
        }
    }
    const QString dictName = dictNames.join(QStringLiteral(", "));

    // 2. 候选序列：开放 = 单 nullopt；PSK = 已存置顶 + 字典去重
    std::vector<CandTarget> cands;
    cands.reserve(cfg.targets.size());
    for (const auto& t : cfg.targets) {
        CandTarget c;
        c.target = t;
        c.isOpen = isOpenAuth(t.authentication);
        if (c.isOpen) {
            c.candidates.push_back(std::nullopt);
        } else {
            std::optional<std::string> saved;
            if (passwords)
                saved = passwords->get(t.ssid);
            if (saved && !saved->empty()) {
                c.candidates.push_back(saved);
                c.savedFirst = saved;
            }
            for (const auto& pw : dictPasswords) {
                if (saved && pw == *saved)
                    continue;
                c.candidates.push_back(pw);
            }
        }
        cands.push_back(std::move(c));
    }

    qlonglong totalCombos = 0;
    for (const auto& c : cands)
        totalCombos += static_cast<qlonglong>(c.candidates.size());
    if (totalCombos == 0) {
        emit logMessage(QStringLiteral("没有可用密码。"));
        emit logMessage(QStringLiteral("任务结束"));
        finishLocked(1, QStringLiteral("已取消"));
        return;
    }
    m_total = totalCombos;

    // 续跑起点：组合序号全局计数（跨循环顺序统一为 doneCombos 口径）；
    // resumeEnabled 且指纹一致时从已完成位置继续，否则从 0 起。
    // 注意：必须先读进度再写任何进度（首个组合落盘会覆盖旧文件），否则续跑会被清零。
    // 已试跳过（attempted）仍独立工作——续跑起点只拦“本轮已完成”的组合，
    // attempted 负责拦“历史轮已试过”的组合，两者叠加不冲突。
    // 指纹在本轮只算一次：字典内容哈希按配置不变缓存，后续每组合写进度复用，
    // 避免每组合全量重读字典（大字典下 writeProgress 是热点）。
    const QString runFingerprint = progressFingerprint(cfg);
    qlonglong resumeFrom = 0;
    if (cfg.resumeEnabled) {
        const auto pos = readProgress(cfg, runFingerprint);
        if (pos.has_value()) {
            resumeFrom = *pos;
            emit logMessage(QStringLiteral("从上次进度继续：已完成 %1 个组合").arg(resumeFrom));
        }
        // 一次性消费：本次 start 用完即关，避免下次 start 误续
        {
            std::scoped_lock lk(m_mutex);
            m_config.resumeEnabled = false;
        }
    }
    // 字典/候选就绪后记一次占位进度（doneCombos=0）：cancel 若落在首个组合的
    // 间隙检查之前也不断点可查；仅当无旧进度时写，避免覆盖上一轮的断点。
    // 跳过条件：续跑中（旧进度有效）或已有同指纹进度文件时不覆盖。
    {
        const auto existing = readProgress(cfg, runFingerprint);
        if (!existing.has_value())
            writeProgress(cfg, 0, m_total, runFingerprint);
    }
    qlonglong comboCursor = 0; // 本轮已走过的组合序号（tryCombo 调用前自增）

    // 启动日志（脱敏：只记条数）
    {
        QStringList nicLabels, ssids;
        for (const auto& n : cfg.interfaces)
            nicLabels << QString::fromStdString(n.label());
        for (const auto& t : cfg.targets)
            ssids << ssidQ(t.ssid);
        emit logMessage(QStringLiteral("开始任务"));
        emit logMessage(QStringLiteral("选中网卡：") + nicLabels.join(QStringLiteral(", ")));
        emit logMessage(QStringLiteral("选中 WiFi：") + ssids.join(QStringLiteral(", ")));
        emit logMessage(QStringLiteral("选中字典：") + dictName);
        emit logMessage(QStringLiteral("已准备 %1 个网卡、%2 个 WiFi、%3 条字典密码。")
                            .arg(cfg.interfaces.size())
                            .arg(cfg.targets.size())
                            .arg(dictPasswords.size()));
    }
    emit guessStatusChanged(statusSnapshot(cfg, dictName, QStringLiteral("准备中"), QStringLiteral("尝试中")));

    const bool wifiOuter = (cfg.loopOrder == QStringLiteral("wifiOuter"));
    int wifiOuterFailTargets = 0;

    if (!wifiOuter) {
        // passwordOuter：并集密码在外、WiFi 在中、网卡在内；开放目标先单次尝试
        for (const auto& c : cands) {
            if (!c.isOpen)
                continue;
            if (takeGapCancel()) {
                emit logMessage(QStringLiteral("任务结束"));
                finishLocked(1, QStringLiteral("已取消"));
                return;
            }
            // 组合间隙暂停点（方案1：当前尝试走完超时/出结果才停）
            if (waitIfPaused()) {
                emit logMessage(QStringLiteral("任务结束"));
                finishLocked(1, QStringLiteral("已取消"));
                return;
            }
            emit logMessage(QStringLiteral("开始尝试 WiFi：") + ssidQ(c.target.ssid));
            const qlonglong thisCombo = comboCursor++;
            if (thisCombo < resumeFrom) {
                ++m_done; // 续跑跳过：进度条保持连续
                continue;
            }
            const bool ok = tryCombo(ops, cfg, c, std::nullopt, QStringLiteral("开放网络"),
                                     QStringLiteral("开放网络"), dictName, passwords.get(),
                                     attempted.get());
            writeProgress(cfg, m_done, m_total, runFingerprint);
            if (m_cancel.load()) {
                emit logMessage(QStringLiteral("任务已取消"));
                emit logMessage(QStringLiteral("任务结束"));
                finishLocked(1, QStringLiteral("已取消"));
                return;
            }
            if (ok && cfg.stopOnFirstSuccess) {
                emit logMessage(QStringLiteral("任务结束"));
                m_statusCachePct = -1;
                emit guessStatusChanged(
                    statusSnapshot(cfg, dictName, QStringLiteral("已完成"), QStringLiteral("已完成")));
                clearProgress(cfg); // 首停收尾：不断点残留
                finishLocked(0, QStringLiteral("已完成"));
                return;
            }
        }
        // 并集密码序列：各目标已存先行（按目标序去重），再跟字典全局序
        std::vector<std::string> unionPw;
        std::unordered_set<std::string> unionSeen;
        for (const auto& c : cands) {
            if (c.isOpen || !c.savedFirst || c.savedFirst->empty())
                continue;
            if (unionSeen.insert(*c.savedFirst).second)
                unionPw.push_back(*c.savedFirst);
        }
        for (const auto& pw : dictPasswords) {
            if (unionSeen.insert(pw).second)
                unionPw.push_back(pw);
        }
        const qlonglong nPw = static_cast<qlonglong>(unionPw.size());
        for (qlonglong k = 0; k < nPw; ++k) {
            if (takeGapCancel()) {
                emit logMessage(QStringLiteral("任务结束"));
                finishLocked(1, QStringLiteral("已取消"));
                return;
            }
            // 密码轮间隙暂停点
            if (waitIfPaused()) {
                emit logMessage(QStringLiteral("任务结束"));
                finishLocked(1, QStringLiteral("已取消"));
                return;
            }
            const QString label =
                QStringLiteral("第 %1/%2 个").arg(k + 1).arg(nPw);
            emit progressChanged(QStringLiteral("正在尝试第 %1/%2 个密码").arg(k + 1).arg(nPw));
            for (const auto& c : cands) {
                if (c.isOpen)
                    continue;
                if (m_cracked.find(c.target.ssid) != m_cracked.end()) {
                    emit logMessage(QStringLiteral("已破解，跳过：") + ssidQ(c.target.ssid));
                    continue;
                }
                // 该目标候选不含此密码（已存互斥）则跳过
                bool has = false;
                for (const auto& cand : c.candidates) {
                    if (cand.has_value() && *cand == unionPw[static_cast<size_t>(k)]) {
                        has = true;
                        break;
                    }
                }
                if (!has)
                    continue;
                if (takeGapCancel()) {
                    emit logMessage(QStringLiteral("任务结束"));
                    finishLocked(1, QStringLiteral("已取消"));
                    return;
                }
                // 组合间隙暂停点
                if (waitIfPaused()) {
                    emit logMessage(QStringLiteral("任务结束"));
                    finishLocked(1, QStringLiteral("已取消"));
                    return;
                }
                const std::optional<std::string> pw = unionPw[static_cast<size_t>(k)];
                const QString progressText = QStringLiteral("第 %1/%2 个密码 × %3 个 WiFi")
                                                 .arg(k + 1)
                                                 .arg(nPw)
                                                 .arg(cfg.targets.size());
                const qlonglong thisCombo = comboCursor++;
                if (thisCombo < resumeFrom) {
                    ++m_done; // 续跑跳过：进度条保持连续
                    continue;
                }
                const bool ok = tryCombo(ops, cfg, c, pw, label, progressText, dictName,
                                         passwords.get(), attempted.get());
                writeProgress(cfg, m_done, m_total, runFingerprint);
                if (m_cancel.load()) {
                    emit logMessage(QStringLiteral("任务已取消"));
                    emit logMessage(QStringLiteral("任务结束"));
                    finishLocked(1, QStringLiteral("已取消"));
                    return;
                }
                if (ok && cfg.stopOnFirstSuccess) {
                    emit logMessage(QStringLiteral("任务结束"));
                    m_statusCachePct = -1;
                    emit guessStatusChanged(statusSnapshot(cfg, dictName, QStringLiteral("已完成"),
                                                           QStringLiteral("已完成")));
                    clearProgress(cfg); // 首停收尾：不断点残留
                    finishLocked(0, QStringLiteral("已完成"));
                    return;
                }
            }
            emit logMessage(QStringLiteral("第 %1/%2 个密码已试完所有 WiFi").arg(k + 1).arg(nPw));
        }
    } else {
        // wifiOuter（NeTools 复刻）：WiFi → 网卡 → 密码
        for (const auto& c : cands) {
            if (takeGapCancel()) {
                emit logMessage(QStringLiteral("任务结束"));
                finishLocked(1, QStringLiteral("已取消"));
                return;
            }
            // WiFi 目标间隙暂停点
            if (waitIfPaused()) {
                emit logMessage(QStringLiteral("任务结束"));
                finishLocked(1, QStringLiteral("已取消"));
                return;
            }
            emit logMessage(QStringLiteral("开始尝试 WiFi：") + ssidQ(c.target.ssid));
            bool targetOk = false;
            const qlonglong nCand = static_cast<qlonglong>(c.candidates.size());
            for (qlonglong i = 0; i < nCand; ++i) {
                if (m_cracked.find(c.target.ssid) != m_cracked.end())
                    break;
                if (takeGapCancel()) {
                    emit logMessage(QStringLiteral("任务结束"));
                    finishLocked(1, QStringLiteral("已取消"));
                    return;
                }
                // 组合间隙暂停点
                if (waitIfPaused()) {
                    emit logMessage(QStringLiteral("任务结束"));
                    finishLocked(1, QStringLiteral("已取消"));
                    return;
                }
                const QString label =
                    QStringLiteral("第 %1/%2 个").arg(i + 1).arg(nCand);
                const qlonglong thisCombo = comboCursor++;
                if (thisCombo < resumeFrom) {
                    ++m_done; // 续跑跳过：进度条保持连续
                    continue;
                }
                const bool ok = tryCombo(ops, cfg, c, c.candidates[static_cast<size_t>(i)], label,
                                         label, dictName, passwords.get(), attempted.get());
                writeProgress(cfg, m_done, m_total, runFingerprint);
                if (m_cancel.load()) {
                    emit logMessage(QStringLiteral("任务已取消"));
                    emit logMessage(QStringLiteral("任务结束"));
                    finishLocked(1, QStringLiteral("已取消"));
                    return;
                }
                if (ok) {
                    targetOk = true;
                    break;
                }
            }
            if (targetOk && cfg.stopOnFirstSuccess) {
                emit logMessage(QStringLiteral("任务结束"));
                m_statusCachePct = -1;
                emit guessStatusChanged(
                    statusSnapshot(cfg, dictName, QStringLiteral("已完成"), QStringLiteral("已完成")));
                clearProgress(cfg); // 首停收尾：不断点残留
                finishLocked(0, QStringLiteral("已完成"));
                return;
            }
            if (!targetOk) {
                ++wifiOuterFailTargets;
                emit logMessage(QStringLiteral("WiFi 尝试结束，连接失败：") + ssidQ(c.target.ssid));
            }
        }
    }

    if (m_cancel.load()) {
        emit logMessage(QStringLiteral("任务已取消"));
        emit logMessage(QStringLiteral("任务结束"));
        finishLocked(1, QStringLiteral("已取消"));
        return;
    }
    if (m_cracked.empty())
        emit logMessage(QStringLiteral("所有选中 WiFi 均连接失败。"));
    else
        emit logMessage(QStringLiteral("任务完成：%1 个 WiFi 连接成功。").arg(m_cracked.size()));
    emit logMessage(QStringLiteral("任务结束"));
    m_statusCachePct = -1;
    emit guessStatusChanged(
        statusSnapshot(cfg, dictName, QStringLiteral("已完成"), QStringLiteral("已完成")));
    clearProgress(cfg); // 正常跑完：不断点残留
    finishLocked(0, QStringLiteral("已完成"));
}

} // namespace wifitools
