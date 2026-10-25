#include "HandshakeListModel.h"

#include "../utils/PathUtils.h"

#include <QDateTime>
#include <QDirIterator>
#include <QFileInfo>

namespace wifitools {

HandshakeListModel::HandshakeListModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

int HandshakeListModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return m_items.size();
}

QVariant HandshakeListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
        return {};
    const auto& item = m_items[index.row()];
    switch (role) {
    case FilePathRole:     return item.filePath;
    case FileNameRole:     return item.fileName;
    case FileSizeRole:     return item.fileSize;
    case ModifiedTimeRole: return item.modifiedTime;
    case EnabledRole:      return item.enabled;
    case StatusRole:       return item.status;
    default:               return {};
    }
}

QHash<int, QByteArray> HandshakeListModel::roleNames() const
{
    return {
        {FilePathRole,     "filePath"},
        {FileNameRole,     "fileName"},
        {FileSizeRole,     "fileSize"},
        {ModifiedTimeRole, "modifiedTime"},
        {EnabledRole,      "enabled"},
        {StatusRole,       "status"},
    };
}

void HandshakeListModel::addFiles(const QStringList& paths)
{
    QStringList resolvedFiles;
    for (const auto& rawPath : paths) {
        const auto path = PathUtils::urlToLocalPath(rawPath);
        QFileInfo info(path);
        if (!info.exists())
            continue;
        if (info.isDir()) {
            QDirIterator it(path, {
                                QStringLiteral("*.pcap"), QStringLiteral("*.pcapng"), QStringLiteral("*.cap"),
                                QStringLiteral("*.hccapx"), QStringLiteral("*.hc22000"), QStringLiteral("*.22000")
                            },
                            QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                resolvedFiles.append(it.next());
            }
        } else {
            const QString ext = info.suffix().toLower();
            static const QSet<QString> validExts{
                QStringLiteral("pcap"), QStringLiteral("pcapng"), QStringLiteral("cap"),
                QStringLiteral("hccapx"), QStringLiteral("hc22000"), QStringLiteral("22000")
            };
            if (validExts.contains(ext)) {
                resolvedFiles.append(path);
            }
        }
    }

    for (const auto& path : resolvedFiles) {
        // 已存在则跳过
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
        if (!info.exists())
            continue;

        HandshakeItem item;
        item.filePath = path;
        item.fileName = info.fileName();
        item.fileSize = info.size();
        item.modifiedTime = info.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
        item.enabled = true;
        item.status = QStringLiteral("待转换");

        beginInsertRows(QModelIndex(), m_items.size(), m_items.size());
        m_items.push_back(item);
        endInsertRows();
    }
    if (!resolvedFiles.isEmpty())
        emit selectionChanged();
}

void HandshakeListModel::removeAt(int row)
{
    if (row < 0 || row >= m_items.size())
        return;
    beginRemoveRows(QModelIndex(), row, row);
    m_items.removeAt(row);
    endRemoveRows();
    emit selectionChanged();
}

void HandshakeListModel::clear()
{
    if (m_items.isEmpty())
        return;
    beginResetModel();
    m_items.clear();
    endResetModel();
    emit selectionChanged();
}

void HandshakeListModel::setEnabled(int row, bool enabled)
{
    if (row < 0 || row >= m_items.size())
        return;
    if (m_items[row].enabled == enabled)
        return;
    m_items[row].enabled = enabled;
    emit dataChanged(index(row), index(row), {EnabledRole});
    emit selectionChanged();
}

void HandshakeListModel::selectAll(bool enabled)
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

void HandshakeListModel::invertSelection()
{
    for (int i = 0; i < m_items.size(); ++i) {
        m_items[i].enabled = !m_items[i].enabled;
        emit dataChanged(index(i), index(i), {EnabledRole});
    }
    if (!m_items.isEmpty())
        emit selectionChanged();
}

void HandshakeListModel::setStatus(int row, const QString& status)
{
    if (row < 0 || row >= m_items.size())
        return;
    if (m_items[row].status == status)
        return;
    m_items[row].status = status;
    emit dataChanged(index(row), index(row), {StatusRole});
}

QStringList HandshakeListModel::enabledFiles() const
{
    QStringList files;
    for (const auto& item : m_items) {
        if (item.enabled)
            files << item.filePath;
    }
    return files;
}

QStringList HandshakeListModel::allFiles() const
{
    QStringList files;
    for (const auto& item : m_items)
        files << item.filePath;
    return files;
}

bool HandshakeListModel::allEnabled() const
{
    for (const auto& item : m_items) {
        if (!item.enabled)
            return false;
    }
    return true;
}

void HandshakeListModel::restoreFromPaths(const QStringList& paths)
{
    clear();
    addFiles(paths);
}

} // namespace wifitools