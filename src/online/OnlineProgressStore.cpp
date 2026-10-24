#include "OnlineProgressStore.h"

#include "OnlineAtomicFile.h"
#include "../utils/PathUtils.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>

#include <algorithm>
#include <cmath>
#include <limits>
#include <system_error>
#include <utility>

namespace wifitools {

namespace {

/// QString → UTF-8 std::string（**不能**用 toStdString/fromLocal8Bit：中文会坏）
std::string toUtf8(const QString& text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

/// UTF-8 std::string → QString
QString fromUtf8(const std::string& text)
{
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

/// cursor/tried/total：非数字/NaN/负数一律归 0（旧文件与手改文件都可能出现）。
qint64 nonNegativeCount(const QJsonValue& value)
{
    if (!value.isDouble())
        return 0;
    const double d = value.toDouble();
    if (!std::isfinite(d) || d <= 0.0)
        return 0;
    if (d >= static_cast<double>(std::numeric_limits<qint64>::max()))
        return std::numeric_limits<qint64>::max();
    return static_cast<qint64>(d);
}

/// 读一个 pending 区间：只认 [start,end] 数组（也容忍 {start,end} 对象）。
bool readRange(const QJsonValue& value, qint64* start, qint64* end)
{
    const auto numeric = [](const QJsonValue& v, qint64* out) {
        if (!v.isDouble())
            return false;
        const double d = v.toDouble();
        if (!std::isfinite(d) || d < 0)
            return false;
        // 允许的最大候选上限为 20,000,000，防止 ~9e18 的天文数字造成无限循环
        *out = static_cast<qint64>(std::clamp(d, 0.0, 20000000.0));
        return true;
    };

    bool ok = false;
    if (value.isArray()) {
        const QJsonArray arr = value.toArray();
        if (arr.size() == 2)
            ok = numeric(arr.at(0), start) && numeric(arr.at(1), end);
    } else if (value.isObject()) {
        const QJsonObject obj = value.toObject();
        ok = numeric(obj.value(QStringLiteral("start")), start)
            && numeric(obj.value(QStringLiteral("end")), end);
    }
    return ok && (*end >= *start);
}

/// 段数超限时合并「最近的两段」（gap 最小的一对）。
void mergeClosestPair(std::vector<OnlinePendingRange>& ranges)
{
    if (ranges.size() < 2)
        return;
    std::size_t best = 0;
    qint64 bestGap = std::numeric_limits<qint64>::max();
    for (std::size_t i = 0; i + 1 < ranges.size(); ++i) {
        // 已保证有序且不相邻，故 gap > 0
        const qint64 gap = ranges[i + 1].start - ranges[i].end;
        if (gap < bestGap) {
            bestGap = gap;
            best = i;
        }
    }
    ranges[best].end = std::max(ranges[best].end, ranges[best + 1].end);
    ranges.erase(ranges.begin() + static_cast<std::ptrdiff_t>(best + 1));
}

} // namespace

void OnlineTargetProgress::addPending(qint64 start, qint64 end)
{
    if (start < 0)
        start = 0; // 负起点夹到 0（全负区间会在下面被判空）
    if (end <= start)
        return; // 空区间 / 倒置区间：丢弃

    // pending 始终「有序 + 互不重叠 + 互不相邻」，所以按 start 二分插入后
    // 只需向两侧各扫一遍即可完成合并 —— O(n)，段数上限 4096 也不会有性能问题。
    const auto at = std::lower_bound(pending.begin(), pending.end(), start,
                                     [](const OnlinePendingRange& range, qint64 value) {
                                         return range.start < value;
                                     });
    const auto inserted = pending.insert(at, OnlinePendingRange{start, end});
    std::size_t index = static_cast<std::size_t>(inserted - pending.begin());

    // 向后吞并（当前区间覆盖/紧邻后面的区间）
    while (index + 1 < pending.size() && pending[index].end >= pending[index + 1].start) {
        pending[index].end = std::max(pending[index].end, pending[index + 1].end);
        pending.erase(pending.begin() + static_cast<std::ptrdiff_t>(index + 1));
    }
    // 向前归并（当前区间被前一个区间覆盖/紧邻）
    while (index > 0 && pending[index - 1].end >= pending[index].start) {
        pending[index - 1].end = std::max(pending[index - 1].end, pending[index].end);
        pending.erase(pending.begin() + static_cast<std::ptrdiff_t>(index));
        --index;
    }

    while (pending.size() > kMaxPendingRanges)
        mergeClosestPair(pending);
}

OnlineProgressStore::OnlineProgressStore(std::filesystem::path file)
    : m_file(std::move(file))
{
    load();
}

OnlineProgressStore::LoadResult OnlineProgressStore::markCorrupt(const QString& reason,
                                                                 QString* detail)
{
    m_targets.clear();
    m_status = LoadResult::Corrupt;
    // 损坏不静默清空：现场改名留证，备份路径要能被调用方报给用户。
    m_backup = OnlineAtomicFile::quarantine(m_file);
    if (detail) {
        const QString where = PathUtils::toQString(m_file);
        *detail = m_backup.isEmpty()
            ? QStringLiteral("%1：%2，且隔离失败（原文件保留）。").arg(reason, where)
            : QStringLiteral("%1：%2，已隔离为 %3。").arg(reason, where, m_backup);
    }
    return m_status;
}

OnlineProgressStore::LoadResult OnlineProgressStore::load(QString* detail)
{
    // load 可重入。注意「构造时已隔离过一次」的情况：此时文件确实不在了，
    // 但对调用方而言结论仍必须是 Corrupt，否则它会把「损坏」误当成「没有进度」。
    const bool quarantinedBefore = (m_status == LoadResult::Corrupt) && !m_backup.isEmpty();
    const QString backupBefore = m_backup;

    m_targets.clear();
    m_fingerprint.clear();
    m_savedAt.clear();
    m_completed = false;
    m_backup.clear();
    m_dirty = false;
    m_status = LoadResult::Missing;

    const FileLoadResult raw = OnlineAtomicFile::load(m_file);
    if (raw.status == FileLoadStatus::Missing) {
        if (quarantinedBefore) {
            m_status = LoadResult::Corrupt;
            m_backup = backupBefore;
            if (detail)
                *detail = QStringLiteral("进度文件已被隔离（损坏），备份：%1").arg(m_backup);
            return m_status;
        }
        return m_status; // Missing：没有可续跑的东西
    }
    if (raw.status == FileLoadStatus::Corrupt) {
        // 存在却读不出（被独占 / 是目录 / 读到一半失败）：内容不可信，隔离现场
        return markCorrupt(QStringLiteral("进度文件无法读取"), detail);
    }

    if (raw.data.trimmed().isEmpty()) {
        // 0 字节 / 纯空白：没有任何信息可续跑，按「无进度」处理（不隔离、不报错）
        if (detail)
            *detail = QStringLiteral("进度文件为空，按无进度处理");
        return m_status; // Missing
    }

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(raw.data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return markCorrupt(QStringLiteral("进度文件不是合法 JSON"), detail);

    const QJsonObject root = doc.object();
    const QJsonValue versionValue = root.value(QStringLiteral("version"));

    if (versionValue.isUndefined()) {
        if (root.contains(QStringLiteral("doneCombos"))) {
            // 旧 v1：只有全局计数，没有每目标位置 → 无法映射。
            // 按契约**原文件保留不动**（不隔离、不重写），交由调用方提示用户。
            m_status = LoadResult::LegacyV1;
            if (detail)
                *detail = QStringLiteral("检测到旧版进度（v1：仅全局 doneCombos），"
                                         "无法换算成每 WiFi 游标；原文件保留未改动：%1")
                              .arg(PathUtils::toQString(m_file));
            return m_status;
        }
        return markCorrupt(QStringLiteral("进度文件缺少 version 字段"), detail);
    }
    if (!versionValue.isDouble() || versionValue.toInt(-1) != 2) {
        return markCorrupt(QStringLiteral("不支持的进度文件版本 %1").arg(versionValue.toDouble()),
                           detail);
    }

    m_fingerprint = root.value(QStringLiteral("fingerprint")).toString();
    m_savedAt = root.value(QStringLiteral("savedAt")).toString();
    m_completed = root.value(QStringLiteral("completed")).toBool(false);

    const QJsonValue targetsValue = root.value(QStringLiteral("targets"));
    if (!targetsValue.isUndefined() && !targetsValue.isNull() && !targetsValue.isObject())
        return markCorrupt(QStringLiteral("targets 字段不是对象"), detail);

    const QJsonObject targets = targetsValue.toObject();
    for (auto it = targets.constBegin(); it != targets.constEnd(); ++it) {
        const QJsonValue value = it.value();
        if (!value.isObject())
            return markCorrupt(
                QStringLiteral("targets 里的条目 %1 不是对象").arg(it.key()), detail);

        const QJsonObject obj = value.toObject();
        OnlineTargetProgress target;
        target.ssid = toUtf8(obj.value(QStringLiteral("ssid")).toString());
        target.bssid = toUtf8(obj.value(QStringLiteral("bssid")).toString());
        target.cursor = nonNegativeCount(obj.value(QStringLiteral("cursor")));
        target.tried = nonNegativeCount(obj.value(QStringLiteral("tried")));
        target.total = nonNegativeCount(obj.value(QStringLiteral("total")));
        target.cracked = obj.value(QStringLiteral("cracked")).toBool(false);
        target.completed = obj.value(QStringLiteral("completed")).toBool(false);
        target.status = obj.value(QStringLiteral("status")).toString();

        // pending 是「猜着读」都安全的字段：单段坏了就丢这一段，不让整份进度作废
        const QJsonValue pendingValue = obj.value(QStringLiteral("pending"));
        if (pendingValue.isArray()) {
            const QJsonArray pendingArray = pendingValue.toArray();
            for (const QJsonValue& element : pendingArray) {
                qint64 start = 0;
                qint64 end = 0;
                if (!readRange(element, &start, &end))
                    continue; // 非法区间丢弃
                target.addPending(start, end);
            }
        }

        const std::string identity = toUtf8(it.key());
        if (identity.empty())
            continue;
        m_targets.emplace(identity, std::move(target));
    }

    m_status = LoadResult::V2;
    return m_status;
}

bool OnlineProgressStore::fingerprintMatches(const QString& fingerprint) const
{
    // 空指纹不算匹配：那代表「上次没记下输入是什么」，不能据此续跑。
    if (m_fingerprint.isEmpty() || fingerprint.isEmpty())
        return false;
    return m_fingerprint == fingerprint;
}

void OnlineProgressStore::setFingerprint(const QString& fingerprint)
{
    if (m_fingerprint == fingerprint)
        return;
    m_fingerprint = fingerprint;
    m_dirty = true;
}

OnlineTargetProgress* OnlineProgressStore::find(const std::string& identity)
{
    const auto it = m_targets.find(identity);
    return it == m_targets.end() ? nullptr : &it->second;
}

const OnlineTargetProgress* OnlineProgressStore::find(const std::string& identity) const
{
    const auto it = m_targets.find(identity);
    return it == m_targets.end() ? nullptr : &it->second;
}

OnlineTargetProgress& OnlineProgressStore::ensure(const std::string& identity,
                                                  const std::string& ssid,
                                                  const std::string& bssid)
{
    const auto it = m_targets.find(identity);
    if (it == m_targets.end()) {
        OnlineTargetProgress target;
        target.ssid = ssid;
        target.bssid = bssid;
        m_dirty = true;
        return m_targets.emplace(identity, std::move(target)).first->second;
    }

    // 已存在：只补全展示字段（游标/pending 一律不动，那才是断点本身）
    if (!ssid.empty() && it->second.ssid != ssid) {
        it->second.ssid = ssid;
        m_dirty = true;
    }
    if (!bssid.empty() && it->second.bssid != bssid) {
        it->second.bssid = bssid;
        m_dirty = true;
    }
    return it->second;
}

qint64 OnlineProgressStore::totalTraversed() const
{
    qint64 sum = 0;
    for (const auto& [identity, target] : m_targets) {
        Q_UNUSED(identity);
        sum += std::min<qint64>(std::max<qint64>(target.cursor, 0),
                                std::max<qint64>(target.total, 0));
    }
    return sum;
}

qint64 OnlineProgressStore::totalTried() const
{
    qint64 sum = 0;
    for (const auto& [identity, target] : m_targets) {
        Q_UNUSED(identity);
        sum += std::max<qint64>(target.tried, 0);
    }
    return sum;
}

qint64 OnlineProgressStore::totalPending() const
{
    qint64 sum = 0;
    for (const auto& [identity, target] : m_targets) {
        Q_UNUSED(identity);
        for (const auto& range : target.pending) {
            if (range.end > range.start)
                sum += range.end - range.start;
        }
    }
    return sum;
}

bool OnlineProgressStore::hasResumable() const
{
    for (const auto& [identity, target] : m_targets) {
        Q_UNUSED(identity);
        if (target.completed)
            continue;
        if (target.cursor < target.total || !target.pending.empty())
            return true;
    }
    return false;
}

bool OnlineProgressStore::save()
{
    // 损坏但隔离失败（备份为空）时不许落盘覆盖：那份坏文件是唯一的现场，
    // 宁可让调用方停下来报错，也不能把它换掉。
    if (m_status == LoadResult::Corrupt && m_backup.isEmpty()) {
        m_backup = OnlineAtomicFile::quarantine(m_file);
        if (m_backup.isEmpty())
            return false;
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), 2);
    root.insert(QStringLiteral("fingerprint"), m_fingerprint);
    const QString now = QDateTime::currentDateTime().toString(Qt::ISODate);
    root.insert(QStringLiteral("savedAt"), now);
    root.insert(QStringLiteral("completed"), m_completed);

    QJsonObject targets;
    for (const auto& [identity, target] : m_targets) {
        QJsonObject obj;
        obj.insert(QStringLiteral("ssid"), fromUtf8(target.ssid));
        obj.insert(QStringLiteral("bssid"), fromUtf8(target.bssid));
        obj.insert(QStringLiteral("cursor"), static_cast<double>(target.cursor));
        obj.insert(QStringLiteral("tried"), static_cast<double>(target.tried));
        obj.insert(QStringLiteral("total"), static_cast<double>(target.total));
        obj.insert(QStringLiteral("cracked"), target.cracked);
        obj.insert(QStringLiteral("completed"), target.completed);
        obj.insert(QStringLiteral("status"), target.status);

        QJsonArray pending;
        for (const auto& range : target.pending) {
            if (range.end <= range.start)
                continue; // 不该出现；防御性跳过，别把非法区间写回文件
            QJsonArray pair;
            pair.append(static_cast<double>(range.start));
            pair.append(static_cast<double>(range.end));
            pending.append(pair);
        }
        obj.insert(QStringLiteral("pending"), pending);
        targets.insert(fromUtf8(identity), obj);
    }
    root.insert(QStringLiteral("targets"), targets);

    // 固定 Compact：QJsonObject 按 key 字典序输出，同一内存状态写出的字节始终一致。
    // ⚠️ 即使 m_dirty 为 false 也必须照写——cursor 是调用方直接改指针推进的，
    // 本类看不见；「跳过没变化的保存」会让进度永远落不了盘。
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (!OnlineAtomicFile::write(m_file, bytes))
        return false; // 落盘失败：调用方必须停止任务并报错

    m_savedAt = now;
    m_dirty = false;
    m_status = LoadResult::V2;
    return true;
}

void OnlineProgressStore::clear()
{
    OnlineAtomicFile::remove(m_file);
    if (!m_file.empty()) {
        // 旧实现的「镜像/上一版」文件；clear 必须一起删干净，否则下次读回旧进度
        std::filesystem::path previous = m_file;
        previous += ".previous";
        OnlineAtomicFile::remove(previous);
    }

    m_targets.clear();
    m_fingerprint.clear();
    m_savedAt.clear();
    m_completed = false;
    m_backup.clear();
    m_dirty = false;
    m_status = LoadResult::Missing;
}

void OnlineProgressStore::markAllCompleted()
{
    for (auto& [identity, target] : m_targets) {
        Q_UNUSED(identity);
        target.completed = true;
    }
    m_completed = true;
    m_dirty = true;
}

} // namespace wifitools
