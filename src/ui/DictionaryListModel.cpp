#include "DictionaryListModel.h"

#include "../utils/PathUtils.h"

#include <QFileInfo>
#include <QRegularExpression>

namespace wifitools {

DictionaryListModel::DictionaryListModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

int DictionaryListModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return m_items.size();
}

QVariant DictionaryListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
        return {};
    const auto& item = m_items[index.row()];
    switch (role) {
    case FilePathRole: return item.filePath;
    case FileNameRole: return item.fileName;
    case EnabledRole:  return item.enabled;
    case ExistsRole:   return item.exists;
    case SizeRole:     return item.size;
    default:           return {};
    }
}

QHash<int, QByteArray> DictionaryListModel::roleNames() const
{
    return {
        {FilePathRole, "filePath"},
        {FileNameRole, "fileName"},
        {EnabledRole,  "enabled"},
        {ExistsRole,   "exists"},
        {SizeRole,     "size"},
    };
}

void DictionaryListModel::addPaths(const QStringList& paths)
{
    for (const auto& rawPath : paths) {
        // URL → 本地路径（处理 file:/// 和百分号编码）
        const auto path = PathUtils::urlToLocalPath(rawPath);
        bool exists = false;
        for (const auto& item : m_items) {
            if (item.filePath == path) {
                exists = true;
                break;
            }
        }
        if (exists)
            continue;

        QFileInfo info(path);
        DictionaryItem item;
        item.filePath = path;
        item.fileName = info.fileName();
        item.enabled = true;
        item.exists = info.exists();
        item.size = info.exists() ? info.size() : 0;

        beginInsertRows(QModelIndex(), m_items.size(), m_items.size());
        m_items.push_back(item);
        endInsertRows();
        emit selectionChanged();
    }
}

void DictionaryListModel::removeAt(int row)
{
    if (row < 0 || row >= m_items.size())
        return;
    beginRemoveRows(QModelIndex(), row, row);
    m_items.removeAt(row);
    endRemoveRows();
    emit selectionChanged();
}

void DictionaryListModel::clear()
{
    if (m_items.isEmpty())
        return;
    beginResetModel();
    m_items.clear();
    endResetModel();
    emit selectionChanged();
}

void DictionaryListModel::setEnabled(int row, bool enabled)
{
    if (row < 0 || row >= m_items.size())
        return;
    if (m_items[row].enabled == enabled)
        return;
    m_items[row].enabled = enabled;
    emit dataChanged(index(row), index(row), {EnabledRole});
    emit selectionChanged();
}

void DictionaryListModel::selectAll(bool enabled)
{
    bool changed = false;
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].enabled != enabled) {
            m_items[i].enabled = enabled;
            emit dataChanged(index(i), index(i), {EnabledRole});
            changed = true;
        }
    }
    if (changed)
        emit selectionChanged();
}

bool DictionaryListModel::allEnabled() const
{
    for (const auto& item : m_items) {
        if (!item.enabled)
            return false;
    }
    return true;
}

void DictionaryListModel::moveUp(int row)
{
    if (row <= 0 || row >= m_items.size())
        return;
    beginMoveRows(QModelIndex(), row, row, QModelIndex(), row - 1);
    m_items.move(row, row - 1);
    endMoveRows();
}

void DictionaryListModel::moveDown(int row)
{
    if (row < 0 || row >= m_items.size() - 1)
        return;
    beginMoveRows(QModelIndex(), row, row, QModelIndex(), row + 2);
    m_items.move(row, row + 1);
    endMoveRows();
}

void DictionaryListModel::addFromClipboard(const QString& text)
{
    QStringList paths;
    const auto lines = text.split(QRegularExpression(QStringLiteral("[\r\n]+")),
                                  Qt::SkipEmptyParts);
    for (const auto& line : lines) {
        const QString trimmed = line.trimmed();
        if (!trimmed.isEmpty())
            paths << trimmed;
    }
    addPaths(paths);
}

QStringList DictionaryListModel::enabledPaths() const
{
    QStringList paths;
    for (const auto& item : m_items) {
        if (item.enabled && item.exists)
            paths << item.filePath;
    }
    return paths;
}

QStringList DictionaryListModel::allPaths() const
{
    QStringList paths;
    for (const auto& item : m_items)
        paths << item.filePath;
    return paths;
}

void DictionaryListModel::restoreFromPaths(const QStringList& paths)
{
    clear();
    addPaths(paths);
}

QVariantList DictionaryListModel::allEntries() const
{
    QVariantList entries;
    entries.reserve(m_items.size());
    for (const auto& item : m_items) {
        QVariantMap m;
        m[QStringLiteral("path")] = item.filePath;
        m[QStringLiteral("enabled")] = item.enabled;
        entries.append(m);
    }
    return entries;
}

void DictionaryListModel::restoreFromEntries(const QVariantList& entries)
{
    QStringList paths;
    QVector<bool> enabled;
    for (const auto& e : entries) {
        const auto map = e.toMap();
        const QString p = map.value(QStringLiteral("path")).toString();
        if (p.isEmpty())
            continue;
        paths << p;
        enabled << map.value(QStringLiteral("enabled"), true).toBool();
    }
    clear();
    addPaths(paths);
    for (int i = 0; i < m_items.size() && i < enabled.size(); ++i)
        setEnabled(i, enabled[i]);
}

} // namespace wifitools