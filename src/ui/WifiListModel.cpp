#include "WifiListModel.h"

#include "../parser/CrackedListParser.h"
#include "../utils/PathUtils.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QVariantList>
#include <QVariantMap>

#include <unordered_map>

namespace wifitools {

namespace {

QString normalizeMac(QString mac)
{
    mac.remove(QLatin1Char(':'));
    mac.remove(QLatin1Char('-'));
    return mac.toLower();
}

/// 与 RanApExcluder::apKey 同格式的复合键：规范化MAC + '\x1F' + ESSID 文本。
/// 同一 MAC 不同名字的路由器是不同 WiFi，判定「跑过/已破解」必须用此键。
QString apKey(const QString& normalizedMac, const QString& essid)
{
    return normalizedMac + QLatin1Char('\x1F') + essid;
}

QString apKey(const WifiItem& item)
{
    return apKey(normalizeMac(item.mac), item.essid);
}
} // namespace

WifiListModel::WifiListModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

int WifiListModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return m_items.size();
}

QVariant WifiListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
        return {};
    const auto& item = m_items[index.row()];
    switch (role) {
    case MacRole:         return item.mac;
    case EssidRole:       return item.essid;
    case SourceFileRole:  return item.sourceFile;
    case CrackedRole:     return item.cracked;
    case PasswordRole:    return item.password;
    case EnabledRole:     return item.enabled;
    case SkippedRole:     return item.skipped;
    case LineRole:        return item.line;
    default:              return {};
    }
}

QHash<int, QByteArray> WifiListModel::roleNames() const
{
    return {
        {MacRole,        "mac"},
        {EssidRole,      "essid"},
        {SourceFileRole, "sourceFile"},
        {CrackedRole,    "cracked"},
        {PasswordRole,   "password"},
        {EnabledRole,    "enabled"},
        {SkippedRole,    "skipped"},
        {LineRole,       "line"},
    };
}

void WifiListModel::addRecord(const QString& mac, const QString& essid,
                              const QString& sourceFile)
{
    addRecord(mac, essid, sourceFile, QString());
}

void WifiListModel::addRecord(const QString& mac, const QString& essid,
                              const QString& sourceFile, const QString& line)
{
    // 按 (MAC, ESSID) 复合键去重：同一 MAC 不同名字视为不同 WiFi，各自保留
    const QString fullKey = [&] {
        QString normalized = mac;
        normalized.remove(QLatin1Char(':'));
        normalized.remove(QLatin1Char('-'));
        return apKey(normalized.toLower(), essid);
    }();
    for (const auto& item : m_items) {
        if (apKey(item) == fullKey)
            return;
    }

    WifiItem item;
    item.mac = mac;
    item.essid = essid;
    item.sourceFile = sourceFile;
    item.line = line;

    beginInsertRows(QModelIndex(), m_items.size(), m_items.size());
    m_items.push_back(item);
    endInsertRows();
    emit totalCountChanged();
}

void WifiListModel::clear()
{
    if (m_items.isEmpty())
        return;
    const bool hadCracked = crackedCount() > 0;
    beginResetModel();
    m_items.clear();
    endResetModel();
    emit totalCountChanged();
    if (hadCracked)
        emit crackedCountChanged();
}

void WifiListModel::pruneToSources(const QStringList& allSources)
{
    // 来源文件集合（路径小写化，适配 Windows 不区分大小写）
    QSet<QString> keepSet;
    keepSet.reserve(allSources.size());
    for (const auto& src : allSources)
        keepSet.insert(src.toLower());

    QVector<WifiItem> kept;
    kept.reserve(m_items.size());
    for (const auto& item : m_items) {
        if (keepSet.contains(item.sourceFile.toLower()))
            kept.push_back(item);
    }
    // 无变化（含双方都为空）时不发信号，避免多余刷新
    if (kept.size() == m_items.size())
        return;

    const int beforeTotal = totalCount();
    const int beforeCracked = crackedCount();
    beginResetModel();
    m_items = std::move(kept);
    endResetModel();
    if (totalCount() != beforeTotal)
        emit totalCountChanged();
    if (crackedCount() != beforeCracked)
        emit crackedCountChanged();
}

void WifiListModel::setCracked(const QString& mac, const QString& password)
{
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].mac.compare(mac, Qt::CaseInsensitive) == 0) {
            if (!m_items[i].cracked || m_items[i].password != password) {
                const bool wasCracked = m_items[i].cracked;
                m_items[i].cracked = true;
                m_items[i].password = password;
                emit dataChanged(index(i), index(i),
                                {CrackedRole, PasswordRole});
                if (!wasCracked) {
                    emit crackedCountChanged();
                    // 已破解项在勾选「过滤跑过的」时被过滤 → 总数随之变化
                    if (m_filterSkipped)
                        emit totalCountChanged();
                }
            }
            return;
        }
    }
}

void WifiListModel::applyCrackedInfos(const QVariantList& infos)
{
    // 已破解文件键集命中结果按复合键 (MAC+ESSID) 对应，行匹配作为回退。
    // 同一 AP 在不同抓包文件中的记录可能不同（WIFI 列表按 (MAC+ESSID) 保留首条，
    // 而合并结果保留质量最佳者），故以复合键为匹配键。
    // password 允许为空：来自「已破解文件」的条目没有密码快照也应判绿
    // （syncCrackedFromKeys 已保证键集即绿，此处负责回填密码）。
    QHash<QString, QString> pwdByKey;
    QHash<QString, QString> pwdByLine;
    for (const auto& v : infos) {
        const auto map = v.toMap();
        const QString line = map.value(QStringLiteral("line")).toString();
        if (line.isEmpty())
            continue;
        const QString pwd = map.value(QStringLiteral("password")).toString();
        const QString key = map.value(QStringLiteral("key")).toString();
        pwdByLine.insert(line, pwd);
        if (!key.isEmpty())
            pwdByKey.insert(key, pwd);
    }
    if (pwdByKey.isEmpty() && pwdByLine.isEmpty())
        return;

    bool countChanged = false;
    for (int i = 0; i < m_items.size(); ++i) {
        QString pwd;
        bool matched = false;
        const auto itKey = pwdByKey.constFind(apKey(m_items[i]));
        if (itKey != pwdByKey.cend()) {
            pwd = itKey.value();
            matched = true;
        } else {
            const auto itLine = pwdByLine.constFind(m_items[i].line);
            if (itLine != pwdByLine.cend()) {
                pwd = itLine.value();
                matched = true;
            }
        }
        if (!matched)
            continue;
        if (!m_items[i].cracked) {
            // 未破解 → 标绿（密码允许为空：已破解文件命中也要判绿）
            m_items[i].cracked = true;
            m_items[i].password = pwd;
            emit dataChanged(index(i), index(i), {CrackedRole, PasswordRole});
            countChanged = true;
        } else if (!pwd.isEmpty() && m_items[i].password != pwd) {
            // 已破解：空密码不得覆盖（同轮先按已破解文件空密码标绿，
            // 后到的 password.txt 密码快照才允许回填）；非空且不同才更新
            m_items[i].password = pwd;
            emit dataChanged(index(i), index(i), {PasswordRole});
        }
    }
    if (countChanged) {
        emit crackedCountChanged();
        // 已破解项在勾选「过滤跑过的」时被过滤 → 总数随之变化
        if (m_filterSkipped)
            emit totalCountChanged();
    }
}

void WifiListModel::syncCrackedFromKeys(const QStringList& keys,
                                        const QVariantMap& pwdByKey)
{
    QSet<QString> set;
    set.reserve(keys.size());
    for (const auto& k : keys)
        set.insert(k);

    // 密码映射（键 → 密码，跳过空值；来源 RanApListModel::allKeyPasswords）。
    // 与标绿同轮回填：非管线触发的刷新（启动恢复、手工编辑 cracked.txt、拖入清单）
    // 不再留下「标绿但无密码」的行；杀绿（shouldBe=false）仍照旧清空。
    QHash<QString, QString> pwdMap;
    for (auto it = pwdByKey.constBegin(); it != pwdByKey.constEnd(); ++it) {
        const QString pwd = it.value().toString();
        if (!pwd.isEmpty())
            pwdMap.insert(it.key(), pwd);
    }

    bool countChanged = false;
    for (int i = 0; i < m_items.size(); ++i) {
        const bool shouldBe = set.contains(apKey(m_items[i]));
        if (m_items[i].cracked == shouldBe)
            continue;
        if (shouldBe) {
            // 出现在「已破解」文件中 → 标绿。模型无密码时用映射同轮回填（无则保留原值）。
            m_items[i].cracked = true;
            if (m_items[i].password.isEmpty()) {
                const auto it = pwdMap.constFind(apKey(m_items[i]));
                if (it != pwdMap.cend())
                    m_items[i].password = it.value();
            }
        } else {
            // 从「已破解」文件移除 → 恢复未破解并清密码
            m_items[i].cracked = false;
            m_items[i].password.clear();
        }
        countChanged = true;
        emit dataChanged(index(i), index(i), {CrackedRole, PasswordRole});
    }
    if (countChanged) {
        emit crackedCountChanged();
        // 已破解项在勾选「过滤跑过的」时被过滤 → 总数随之变化
        if (m_filterSkipped)
            emit totalCountChanged();
    }
}

void WifiListModel::setSkipped(const QStringList& keys)
{
    QSet<QString> skippedSet;
    for (const auto& key : keys)
        skippedSet.insert(key);

    bool skippedChanged = false;
    for (int i = 0; i < m_items.size(); ++i) {
        const bool newState = skippedSet.contains(apKey(m_items[i]));
        if (m_items[i].skipped != newState) {
            m_items[i].skipped = newState;
            skippedChanged = true;
            emit dataChanged(index(i), index(i), {SkippedRole});
        }
    }
    if (!skippedChanged)
        return;
    // 「跳过的」项的可见性可能变化 → 总数、已破解数（过滤时不含它们）随之变化
    emit totalCountChanged();
    if (m_filterSkipped)
        emit crackedCountChanged();
}

void WifiListModel::setFilterSkipped(bool filter)
{
    if (m_filterSkipped == filter)
        return;
    m_filterSkipped = filter;
    emit filterSkippedChanged();
    emit totalCountChanged();
    emit crackedCountChanged();
}

int WifiListModel::crackedCount() const
{
    int count = 0;
    for (const auto& item : m_items) {
        if (item.cracked && item.enabled && passesSkippedFilter(item))
            ++count;
    }
    return count;
}

int WifiListModel::totalCount() const
{
    int count = 0;
    for (const auto& item : m_items) {
        if (item.enabled && passesSkippedFilter(item))
            ++count;
    }
    return count;
}

void WifiListModel::updateEnabledState(const QStringList& enabledSources)
{
    // 构建快速查找集合（路径小写化，适配 Windows 不区分大小写）
    QSet<QString> enabledSet;
    enabledSet.reserve(enabledSources.size());
    for (const auto& src : enabledSources)
        enabledSet.insert(src.toLower());

    bool changed = false;
    for (int i = 0; i < m_items.size(); ++i) {
        bool newState = enabledSet.contains(m_items[i].sourceFile.toLower());
        if (m_items[i].enabled != newState) {
            m_items[i].enabled = newState;
            changed = true;
            emit dataChanged(index(i), index(i), {EnabledRole});
        }
    }
    if (!changed)
        return;
    // 可见项数量变化 → 同步更新「已破解 / 待破解」计数
    emit totalCountChanged();
    emit crackedCountChanged();
}

QStringList WifiListModel::enabledLines() const
{
    QStringList lines;
    for (const auto& item : m_items) {
        if (item.enabled && passesSkippedFilter(item) && !item.line.isEmpty())
            lines.append(item.line);
    }
    return lines;
}

QStringList WifiListModel::enabledUncrackedLines() const
{
    QStringList lines;
    for (const auto& item : m_items) {
        if (item.enabled && !item.cracked && !item.line.isEmpty())
            lines.append(item.line);
    }
    return lines;
}

QStringList WifiListModel::enabledCrackedLines() const
{
    QStringList lines;
    for (const auto& item : m_items) {
        if (item.enabled && item.cracked && !item.line.isEmpty())
            lines.append(item.line);
    }
    return lines;
}

QVariantList WifiListModel::enabledCrackedRecords() const
{
    QVariantList records;
    for (const auto& item : m_items) {
        if (item.enabled && item.cracked && !item.line.isEmpty()) {
            QVariantMap m;
            m[QStringLiteral("line")] = item.line;
            m[QStringLiteral("password")] = item.password;
            records.append(m);
        }
    }
    return records;
}

QVariantMap WifiListModel::crackedRecordByLine(const QString& line) const
{
    for (const auto& item : m_items) {
        if (item.enabled && item.cracked && item.line == line) {
            QVariantMap m;
            m[QStringLiteral("line")] = item.line;
            m[QStringLiteral("password")] = item.password;
            return m;
        }
    }
    return {};
}

int WifiListModel::exportCracked(const QString& filePath,
                                 const QString& passwordTxtPath,
                                 const QString& crackedTxtPath) const
{
    // 绿标可能来自「已破解文件」同步，本身不带密码；此时从 5 字段清单格式文件按
    // 复合键 (MAC+ESSID) 查密码补齐。password.txt 是 hashcat 实时输出文件（越新越
    // 好），后并入时覆盖同键的 cracked.txt 旧值；cracked.txt 兜底历史记录。零计算。
    // 仅当存在「已破解但模型内无密码」的行时才读清单文件：全部有密码时跳过，
    // 避免每次导出都解析两个可能很大的文件（I-CPP-3）。
    std::unordered_map<std::string, std::string> pwdByKey;
    bool needIngest = false;
    for (const auto& item : m_items) {
        if (item.cracked && item.enabled && passesSkippedFilter(item) &&
            item.password.isEmpty()) {
            needIngest = true;
            break;
        }
    }
    if (needIngest) {
        // 读清单与管线后台线程的追加写互斥（D-CPP-3），避免读到半截行
        std::scoped_lock lk(PathUtils::historyWriteMutex());
        auto ingest = [&](const QString& path) {
            if (path.isEmpty() || !QFileInfo::exists(path))
                return;
            for (const auto& e :
                 CrackedListParser::parseFile(PathUtils::toPath(path)))
                if (!e.password.empty())
                    pwdByKey[CrackedListParser::apKey(e)] = e.password;
        };
        ingest(crackedTxtPath);
        ingest(passwordTxtPath);
    }

    QStringList lines;
    for (const auto& item : m_items) {
        // 与 crackedCount() 一致：导出列表中可见的已破解项
        if (!item.cracked || !item.enabled || !passesSkippedFilter(item))
            continue;
        // ESSID 中嵌入的换行/制表符会破坏「每行一个 WIFI名字+密码」的格式，统一替换为空格
        QString essid = item.essid;
        essid.replace(QLatin1Char('\r'), QLatin1Char(' '))
             .replace(QLatin1Char('\n'), QLatin1Char(' '))
             .replace(QLatin1Char('\t'), QLatin1Char(' '));
        // 密码优先用模型里的；为空则用密码清单（password.txt/cracked.txt）补
        QString pwd = item.password;
        if (pwd.isEmpty()) {
            const auto it = pwdByKey.find(apKey(item).toStdString());
            if (it != pwdByKey.end())
                pwd = QString::fromStdString(it->second);
        }
        lines.append(pwd.isEmpty() ? essid : essid + QLatin1Char('\t') + pwd);
    }
    if (lines.isEmpty())
        return 0;

    if (filePath.isEmpty())
        return -1;
    const QFileInfo info(filePath);
    QDir().mkpath(info.absolutePath());

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return -1;
    QByteArray data;
    data.reserve((lines.size() * 32) + 3);
    data.append("\xEF\xBB\xBF"); // UTF-8 BOM，便于记事本/Excel 正确识别中文 ESSID
    for (const auto& line : lines)
        data.append(line.toUtf8()).append('\n');
    if (file.write(data) != data.size())
        return -1;
    return lines.size();
}

} // namespace wifitools