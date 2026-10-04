#include "LogListModel.h"

#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QTime>

#include <algorithm>

namespace wifitools {

constexpr int kTrimWindow = 64;

LogListModel::LogListModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

int LogListModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return m_items.size();
}

QVariant LogListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
        return {};
    const auto& item = m_items[index.row()];
    switch (role) {
    case TimeRole:  return item.time;
    case TextRole:  return item.text;
    case LevelRole: return item.level;
    default:        return {};
    }
}

QHash<int, QByteArray> LogListModel::roleNames() const
{
    return {
        {TimeRole,  "time"},
        {TextRole,  "text"},
        {LevelRole, "level"},
    };
}

void LogListModel::append(const QString& text, int level)
{
    LogItem item;
    item.time = QTime::currentTime().toString(QStringLiteral("HH:mm:ss"));
    item.text = text;
    item.level = level;

    const int first = m_items.size();
    beginInsertRows(QModelIndex(), first, first);
    m_items.push_back(item);
    endInsertRows();

    const int excess = m_items.size() - m_maxRows;
    if (excess >= kTrimWindow)
        trimFromFront(excess);
}

void LogListModel::clear()
{
    if (m_items.isEmpty())
        return;
    // 清空用 beginRemoveRows 而非 reset：offscreen 测试里 reset 后 ListView
    // 的点击投递偶发打到旧 delegate 上，导致 mouseClick 落空
    beginRemoveRows(QModelIndex(), 0, m_items.size() - 1);
    m_items.clear();
    endRemoveRows();
}

QString LogListModel::allText() const
{
    QString out;
    out.reserve(m_items.size() * 48);
    for (const auto& item : m_items) {
        // 空白行是 hashcat 输出之间的视觉分隔，复制时跳过
        if (item.text.isEmpty())
            continue;
        out += item.time + QStringLiteral("  ") + item.text;
        out += QLatin1Char('\n');
    }
    return out;
}

void LogListModel::copyAll()
{
    if (auto* clipboard = QGuiApplication::clipboard())
        clipboard->setText(allText());
}

void LogListModel::setMaxRows(int rows)
{
    const int capped = std::max<int>(1, rows);
    if (capped == m_maxRows)
        return;
    m_maxRows = capped;
    const int excess = m_items.size() - m_maxRows;
    if (excess > 0)
        trimFromFront(excess);
    emit maxRowsChanged();
}

void LogListModel::trimFromFront(int count)
{
    if (count <= 0 || count > m_items.size())
        return;
    beginRemoveRows(QModelIndex(), 0, count - 1);
    m_items.remove(0, count);
    endRemoveRows();
}

} // namespace wifitools