#include "RanApListModel.h"

#include "../export/PotfileExporter.h"
#include "../filter/RanApExcluder.h"
#include "../model/Hc22000Record.h"
#include "../parser/Hc22000Parser.h"
#include "../parser/PotfileParser.h"
#include "../utils/PathUtils.h"

#include <QHash>
#include <QVariantMap>
#include <fstream>
#include <unordered_set>

namespace wifitools {

RanApListModel::RanApListModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

int RanApListModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return m_items.size();
}

QVariant RanApListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
        return {};
    const auto& item = m_items[index.row()];
    switch (role) {
    case MacRole:      return item.mac;
    case EssidRole:    return item.essid;
    case LineRole:     return item.line;
    case PasswordRole: return item.password;
    default:           return {};
    }
}

QHash<int, QByteArray> RanApListModel::roleNames() const
{
    return {
        {MacRole,      "mac"},
        {EssidRole,    "essid"},
        {LineRole,     "line"},
        {PasswordRole, "password"},
    };
}

QString RanApListModel::normalizeMac(const QString& mac)
{
    QString out;
    out.reserve(mac.size());
    for (const QChar c : mac) {
        if (c == QLatin1Char(':') || c == QLatin1Char('-'))
            continue;
        out.append(c.toLower());
    }
    return out;
}

void RanApListModel::setFilePath(const QString& path)
{
    if (m_filePath == path) {
        reload();
        return;
    }
    m_filePath = path;
    emit filePathChanged();
    reload();
}

void RanApListModel::setRanFilePath(const QString& path)
{
    if (m_ranFilePath == path)
        return;
    m_ranFilePath = path;
    emit ranFilePathChanged();
}

bool RanApListModel::reload()
{
    beginResetModel();
    m_items.clear();
    if (!m_filePath.isEmpty()) {
        // 按 (MAC, ESSID) 复合键去重：同一 MAC 不同名字是不同 WiFi，都保留。
        // 逐行自动识别：hc22000 9 字段行（跑过/旧数据）与已破解清单 5 字段行。
        std::unordered_set<std::string> seen;
        std::ifstream in(PathUtils::toPath(m_filePath), std::ios::binary);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.empty())
                continue;

            QString mac;
            QString essid;
            QString password;
            if (line.rfind("WPA", 0) == 0) {
                const auto rec = Hc22000Record::parse(line);
                if (!rec)
                    continue;
                mac = normalizeMac(QString::fromStdString(rec->macAp));
                essid = QString::fromStdString(rec->essidText());
            } else {
                const auto e = CrackedListParser::parse(line);
                if (!e)
                    continue;
                mac = normalizeMac(QString::fromStdString(e->macAp));
                essid = QString::fromStdString(CrackedListParser::essidText(*e));
                password = QString::fromStdString(e->password);
            }

            const std::string key =
                (mac + QLatin1Char('\x1F') + essid).toStdString();
            if (!seen.insert(key).second)
                continue;
            RanApItem item;
            item.mac = mac;
            item.essid = essid;
            item.password = password;
            item.line = QString::fromStdString(line);
            m_items.push_back(std::move(item));
        }
    }
    endResetModel();
    emit countChanged();
    return true;
}

std::vector<RanApListModel::Pending> RanApListModel::parsePending(
    const QVariantList& lines)
{
    std::unordered_set<std::string> seen;
    for (const auto& item : m_items)
        seen.insert((item.mac + QLatin1Char('\x1F') + item.essid)
                        .toStdString());

    std::vector<Pending> pending;
    for (const auto& v : lines) {
        const QString line = v.toString();
        const auto rec = Hc22000Record::parse(line.toStdString());
        if (!rec)
            continue;
        const QString mac = normalizeMac(QString::fromStdString(rec->macAp));
        const QString essid = QString::fromStdString(rec->essidText());
        const std::string key =
            (mac + QLatin1Char('\x1F') + essid).toStdString();
        if (!seen.insert(key).second)
            continue;
        Pending p;
        p.item.mac = mac;
        p.item.essid = essid;
        p.item.line = QString::fromStdString(
            rec->rawLine.empty() ? rec->serialize() : rec->rawLine);
        p.rawLine = p.item.line.toStdString();
        pending.push_back(std::move(p));
    }
    return pending;
}

std::vector<RanApListModel::Pending> RanApListModel::pendingFromCracked(
    const std::vector<CrackedEntry>& entries)
{
    std::unordered_set<std::string> seen;
    for (const auto& item : m_items)
        seen.insert((item.mac + QLatin1Char('\x1F') + item.essid)
                        .toStdString());

    std::vector<Pending> pending;
    for (const auto& e : entries) {
        const QString mac = normalizeMac(QString::fromStdString(e.macAp));
        const QString essid =
            QString::fromStdString(CrackedListParser::essidText(e));
        const std::string key =
            (mac + QLatin1Char('\x1F') + essid).toStdString();
        if (!seen.insert(key).second)
            continue;
        Pending p;
        p.item.mac = mac;
        p.item.essid = essid;
        p.item.password = QString::fromStdString(e.password);
        p.item.line = QString::fromStdString(CrackedListParser::serialize(e));
        p.rawLine = p.item.line.toStdString();
        pending.push_back(std::move(p));
    }
    return pending;
}

void RanApListModel::insertItems(std::vector<RanApItem>&& items)
{
    if (items.empty())
        return;
    const int first = m_items.size();
    const int last = first + int(items.size()) - 1;
    beginInsertRows(QModelIndex(), first, last);
    for (auto& item : items)
        m_items.push_back(std::move(item));
    endInsertRows();
    emit countChanged();
}

int RanApListModel::persistPending(std::vector<Pending>&& pending)
{
    if (pending.empty() || m_filePath.isEmpty())
        return 0;

    // 写盘经共享互斥锁串行化（I3）：与管线后台线程的增量追加互斥，防止
    // 整文件增删重写与追加交错损坏
    std::scoped_lock lk(PathUtils::historyWriteMutex());

    const auto file = PathUtils::toPath(m_filePath);
    std::error_code ec;
    const auto parent = file.parent_path();
    if (!parent.empty())
        std::filesystem::create_directories(parent, ec);
    std::ofstream out(file, std::ios::binary | std::ios::app | std::ios::out);
    if (!out)
        return 0;
    for (const auto& p : pending)
        out << p.rawLine << '\n';
    out.flush();
    if (!out)
        return 0; // 写入失败（磁盘满等）回滚

    std::vector<RanApItem> items;
    items.reserve(pending.size());
    for (auto& p : pending)
        items.push_back(std::move(p.item));
    insertItems(std::move(items));
    return int(items.size());
}

int RanApListModel::appendLines(const QVariantList& lines)
{
    return persistPending(parsePending(lines));
}

int RanApListModel::appendFiles(const QVariantList& paths)
{
    QVariantList lines;
    for (const auto& v : paths) {
        const auto file = PathUtils::toPath(
            PathUtils::urlToLocalPath(v.toString()));
        for (const auto& rec : Hc22000Parser::parseFile(file)) {
            lines << QString::fromStdString(
                rec.rawLine.empty() ? rec.serialize() : rec.rawLine);
        }
    }
    return appendLines(lines);
}

int RanApListModel::appendCrackedRecords(const QVariantList& entries)
{
    std::vector<CrackedEntry> parsed;
    for (const auto& v : entries) {
        const auto map = v.toMap();
        const QString lineStr = map.value(QStringLiteral("line")).toString();
        const auto rec = Hc22000Record::parse(lineStr.toStdString());
        if (!rec)
            continue;
        parsed.push_back(CrackedListParser::fromHcRecord(
            *rec, map.value(QStringLiteral("password")).toString().toStdString()));
    }
    return persistPending(pendingFromCracked(parsed));
}

int RanApListModel::appendCrackedFiles(const QVariantList& paths)
{
    std::vector<CrackedEntry> parsed;
    for (const auto& v : paths) {
        const auto file = PathUtils::toPath(
            PathUtils::urlToLocalPath(v.toString()));

        // 1) password.txt：5 字段行直解析（hashcat -o 输出即此格式）
        const auto pw = CrackedListParser::parseFile(file);
        if (!pw.empty()) {
            parsed.insert(parsed.end(), pw.begin(), pw.end());
            continue;
        }

        // 2) potfile：对「已跑过」记录加密学匹配，可定位到具体 MAC
        const auto pot = PotfileParser::parse(file);
        if (!pot.empty()) {
            const QString ranPath = m_ranFilePath;
            if (!ranPath.isEmpty()) {
                const auto records = Hc22000Parser::parseFile(
                    PathUtils::toPath(ranPath));
                if (!records.empty()) {
                    const auto result =
                        PotfileExporter::match(file, records);
                    for (const auto& [lineStr, password] :
                         result.matchedPasswords) {
                        const auto rec = Hc22000Record::parse(lineStr);
                        if (rec)
                            parsed.push_back(CrackedListParser::fromHcRecord(
                                *rec, password));
                    }
                }
            }
        }
        // 3) 其他（含 .hc22000 9 字段无密码）不予接受
    }
    return persistPending(pendingFromCracked(parsed));
}

int RanApListModel::appendCrackedLines(const QStringList& lines)
{
    std::vector<CrackedEntry> parsed;
    parsed.reserve(size_t(lines.size()));
    for (const auto& s : lines) {
        if (const auto e = CrackedListParser::parse(s.toStdString()))
            parsed.push_back(std::move(*e));
    }
    std::vector<RanApItem> items;
    for (auto& p : pendingFromCracked(parsed))
        items.push_back(std::move(p.item));
    const int added = int(items.size());
    insertItems(std::move(items));
    return added;
}

int RanApListModel::appendRecord(const QString& line)
{
    return appendLines(QVariantList{ line });
}

bool RanApListModel::removeRow(int row)
{
    if (row < 0 || row >= m_items.size())
        return false;

    // B3：先写盘成功、再删内存行；写盘失败不动模型并返回 false。
    // 整文件重写与管线后台线程的增量追加互斥（I3），避免交错损坏。
    std::scoped_lock lk(PathUtils::historyWriteMutex());

    std::error_code ec;
    const auto file = PathUtils::toPath(m_filePath);
    if (!m_filePath.isEmpty()) {
        if (m_items.size() == 1) {
            // 删除最后一条：移除文件
            std::filesystem::remove(file, ec);
            if (ec && std::filesystem::exists(file, ec))
                return false; // 无法删除文件
        } else {
            // 重写文件（排除该行），flush 后校验
            std::string data;
            data.reserve(m_items.size() * 40);
            for (int i = 0; i < m_items.size(); ++i) {
                if (i == row)
                    continue;
                data += m_items[i].line.toStdString();
                data += '\n';
            }
            std::ofstream out(file, std::ios::binary | std::ios::trunc);
            if (!out)
                return false;
            out.write(data.data(), std::streamsize(data.size()));
            out.flush();
            if (!out)
                return false; // 写入失败：模型保持原样
        }
    }

    beginRemoveRows(QModelIndex(), row, row);
    m_items.removeAt(row);
    endRemoveRows();
    emit countChanged();
    return true;
}

bool RanApListModel::removeRecord(const QString& mac, const QString& essid)
{
    const QString key = normalizeMac(mac) + QLatin1Char('\x1F') + essid;
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].mac + QLatin1Char('\x1F') + m_items[i].essid == key)
            return removeRow(i);
    }
    return false;
}

bool RanApListModel::clear()
{
    // B3：先移除文件成功再清空模型；失败返回 false 且模型不变
    std::scoped_lock lk(PathUtils::historyWriteMutex());
    if (!m_filePath.isEmpty()) {
        std::error_code ec;
        const auto file = PathUtils::toPath(m_filePath);
        std::filesystem::remove(file, ec);
        if (ec && std::filesystem::exists(file, ec))
            return false; // 无法删除文件
    }
    if (m_items.isEmpty())
        return true;
    beginResetModel();
    m_items.clear();
    endResetModel();
    emit countChanged();
    return true;
}

QStringList RanApListModel::allMacs() const
{
    QStringList macs;
    macs.reserve(m_items.size());
    for (const auto& item : m_items)
        macs.append(item.mac);
    return macs;
}

QStringList RanApListModel::allKeys() const
{
    QStringList keys;
    keys.reserve(m_items.size());
    for (const auto& item : m_items)
        keys.append(item.mac + QLatin1Char('\x1F') + item.essid);
    return keys;
}

QVariantMap RanApListModel::allKeyPasswords() const
{
    QVariantMap result;
    for (const auto& item : m_items) {
        if (!item.password.isEmpty())
            result[item.mac + QLatin1Char('\x1F') + item.essid] = item.password;
    }
    return result;
}

} // namespace wifitools