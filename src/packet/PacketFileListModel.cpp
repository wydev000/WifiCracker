#include "PacketFileListModel.h"

#include "../utils/PathUtils.h"

#include <QDateTime>
#include <QDirIterator>
#include <QFileInfo>

namespace wifitools {

PacketFileListModel::PacketFileListModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

int PacketFileListModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return m_items.size();
}

QVariant PacketFileListModel::data(const QModelIndex& index, int role) const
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

QHash<int, QByteArray> PacketFileListModel::roleNames() const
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

QStringList PacketFileListModel::expandDirectories(const QStringList& paths) const
{
    QStringList result;
    for (const auto& rawPath : paths) {
        const auto path = PathUtils::urlToLocalPath(rawPath);
        QFileInfo info(path);
        if (info.exists() && info.isDir()) {
            QDirIterator it(path, {
                                QStringLiteral("*.pcap"), QStringLiteral("*.pcapng"), QStringLiteral("*.cap"),
                                QStringLiteral("*.hccapx"), QStringLiteral("*.hc22000"), QStringLiteral("*.22000")
                            },
                            QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                result.append(it.next());
            }
        } else {
            result.append(path);
        }
    }
    return result;
}

void PacketFileListModel::addFiles(const QStringList& paths)
{
    const QStringList resolved = expandDirectories(paths);
    for (const auto& rawPath : resolved) {
        // URL → 本地路径（处理 file:/// 和百分号编码）
        const auto path = PathUtils::urlToLocalPath(rawPath);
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

        PacketFileItem item;
        item.filePath = path;
        item.fileName = info.fileName();
        item.fileSize = info.size();
        item.modifiedTime = info.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
        item.enabled = true;
        item.status = QStringLiteral("待处理");

        beginInsertRows(QModelIndex(), m_items.size(), m_items.size());
        m_items.push_back(item);
        endInsertRows();
    }
    if (!resolved.isEmpty())
        emit selectionChanged();
}

void PacketFileListModel::removeAt(int row)
{
    if (row < 0 || row >= m_items.size())
        return;
    beginRemoveRows(QModelIndex(), row, row);
    m_items.removeAt(row);
    endRemoveRows();
    emit selectionChanged();
}

void PacketFileListModel::clear()
{
    if (m_items.isEmpty())
        return;
    beginResetModel();
    m_items.clear();
    endResetModel();
    emit selectionChanged();
}

void PacketFileListModel::setEnabled(int row, bool enabled)
{
    if (row < 0 || row >= m_items.size())
        return;
    if (m_items[row].enabled == enabled)
        return;
    m_items[row].enabled = enabled;
    emit dataChanged(index(row), index(row), {EnabledRole});
    emit selectionChanged();
}

void PacketFileListModel::selectAll(bool enabled)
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

void PacketFileListModel::invertSelection()
{
    for (int i = 0; i < m_items.size(); ++i) {
        m_items[i].enabled = !m_items[i].enabled;
        emit dataChanged(index(i), index(i), {EnabledRole});
    }
    if (!m_items.isEmpty())
        emit selectionChanged();
}

void PacketFileListModel::setStatus(int row, const QString& status)
{
    if (row < 0 || row >= m_items.size())
        return;
    if (m_items[row].status == status)
        return;
    m_items[row].status = status;
    emit dataChanged(index(row), index(row), {StatusRole});
}

QStringList PacketFileListModel::enabledFiles() const
{
    QStringList files;
    for (const auto& item : m_items) {
        if (item.enabled)
            files << item.filePath;
    }
    return files;
}

QStringList PacketFileListModel::allFiles() const
{
    QStringList files;
    for (const auto& item : m_items)
        files << item.filePath;
    return files;
}

bool PacketFileListModel::allEnabled() const
{
    for (const auto& item : m_items) {
        if (!item.enabled)
            return false;
    }
    return true;
}

int PacketFileListModel::enabledCount() const
{
    int n = 0;
    for (const auto& item : m_items) {
        if (item.enabled)
            ++n;
    }
    return n;
}

QString PacketFileListModel::suffixKey() const
{
    if (m_items.isEmpty())
        return {};
    const QString name = QFileInfo(m_items.front().filePath).suffix();
    return name.toLower();
}

} // namespace wifitools
