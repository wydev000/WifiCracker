#include "DictionaryListModel.h"

#include "../config/AppConfig.h"
#include "../utils/PathUtils.h"

#include <QClipboard>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QRegularExpression>
#include <system_error>

namespace wifitools {

namespace {

/// 非扩展长度形式（无 \\?\ 前缀）下 Windows 能打开的路径字符数上限（MAX_PATH - 1）。
/// 超过它的路径在 Qt（扩展长度形式）能 stat 成功，但在 std::filesystem /
/// CreateFileW 的非扩展形式下会直接判为「不存在」。
constexpr int kMaxLegacyPathChars = 259;

} // namespace

QString pathStateName(PathState state)
{
    switch (state) {
    case PathState::Ok:         return QStringLiteral("ok");
    case PathState::Missing:    return QStringLiteral("missing");
    case PathState::Unreadable: return QStringLiteral("unreadable");
    case PathState::PathError:  return QStringLiteral("pathError");
    }
    return QStringLiteral("pathError");
}

PathStatus DictionaryListModel::probePath(const QString& path)
{
    PathStatus st;
    if (path.isEmpty()) {
        st.state = PathState::PathError;
        st.reason = tr("路径为空");
        return st;
    }
    // 长度先判：存在性判定只以 Qt 为准（QFileInfo 走扩展长度形式，> MAX_PATH
    // 也能解析），但哈希侧 PipelineRunner 过滤字典用的是 std::filesystem::exists
    // （无 \\?\ 前缀），超长路径在那边一律被判为不存在并静默丢弃。这里提前判成
    // 「路径异常」，保证「模型说可用」与「管线能用」永远一致。
    if (path.size() > kMaxLegacyPathChars &&
        !path.startsWith(QLatin1String("\\\\?\\"))) {
        st.state = PathState::PathError;
        st.reason = tr("路径过长（超过 %1 个字符），请把字典移到更短的目录")
                        .arg(kMaxLegacyPathChars);
        return st;
    }

    const QFileInfo info(path);
    if (!info.exists()) {
        // 细分「确实没有」与「路径本身访问不了」：离线网络盘、无权限的父目录
        // 的错误码都不是 ENOENT。std::filesystem 在 Windows 上把 ec 归到
        // system_category，不能直接和 std::errc 比，按 errno 数值比。
        std::error_code ec;
        (void)std::filesystem::status(PathUtils::toPath(path), ec);
        if (ec && ec.value() != static_cast<int>(std::errc::no_such_file_or_directory)) {
            st.state = PathState::PathError;
            st.reason = tr("无法访问该路径：%1")
                            .arg(QString::fromStdString(ec.message()));
        } else {
            st.state = PathState::Missing;
            st.reason = tr("路径不存在（已删除或移走，或磁盘未连接）");
        }
        return st;
    }

    st.isDir = info.isDir();
    if (st.isDir) {
        // 目录不探测可读性：hashcat 原生支持文件夹词表，QFile 打不开目录是正常的
        st.state = PathState::Ok;
        return st;
    }

    st.size = info.size();
    // 可读性：只 open 不 read，O(1)。存在却打不开的字典 hashcat 同样跑不了，
    // 提前拦下来给出点名报错，而不是让它在跑包中途被丢掉。
    QFile probe(path);
    if (!probe.open(QIODevice::ReadOnly)) {
        st.state = PathState::Unreadable;
        st.reason = tr("路径存在但无法读取（权限不足，或文件被其他程序独占）");
        return st;
    }
    probe.close();
    st.state = PathState::Ok;
    return st;
}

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
    case ExistsRole:   return item.usable();
    case SizeRole:     return item.size;
    case StateRole:    return pathStateName(item.state);
    case ReasonRole:   return item.reason;
    case IsDirRole:    return item.isDir;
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
        {StateRole,    "state"},
        {ReasonRole,   "reason"},
        {IsDirRole,    "isDir"},
    };
}

void DictionaryListModel::addPaths(const QStringList& paths)
{
    for (const auto& rawPath : paths) {
        // URL → 本地路径（处理 file:/// 和百分号编码）
        const auto path = PathUtils::urlToLocalPath(rawPath);
        bool alreadyAdded = false;
        for (const auto& item : m_items) {
            if (item.filePath == path) {
                alreadyAdded = true;
                break;
            }
        }
        if (alreadyAdded)
            continue;

        const auto status = probePath(path);
        DictionaryItem item;
        item.filePath = path;
        item.fileName = QFileInfo(path).fileName();
        item.enabled = true;
        // 目录也允许：hashcat 原生支持把文件夹当词表（会逐个跑目录下的文件）
        item.state = status.state;
        item.reason = status.reason;
        item.size = status.size;
        item.isDir = status.isDir;

        beginInsertRows(QModelIndex(), m_items.size(), m_items.size());
        m_items.push_back(item);
        endInsertRows();
        emit selectionChanged();
    }
}

int DictionaryListModel::addDefaultDictionaries()
{
    const QStringList paths = AppConfig::resolveDefaultDictionaryPaths();
    if (paths.isEmpty())
        return 0;
    const int before = m_items.size();
    addPaths(paths);
    return m_items.size() - before;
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
        if (item.enabled && item.usable())
            paths << item.filePath;
    }
    return paths;
}

QStringList DictionaryListModel::enabledBadPaths() const
{
    QStringList paths;
    for (const auto& item : m_items) {
        if (item.enabled && !item.usable())
            paths << item.filePath;
    }
    return paths;
}

QVariantList DictionaryListModel::enabledBadEntries() const
{
    QVariantList entries;
    for (const auto& item : m_items) {
        if (!item.enabled || item.usable())
            continue;
        QVariantMap m;
        m[QStringLiteral("path")] = item.filePath;
        m[QStringLiteral("state")] = pathStateName(item.state);
        m[QStringLiteral("reason")] = item.reason;
        entries.append(m);
    }
    return entries;
}

void DictionaryListModel::copyBadPaths()
{
    const QStringList paths = enabledBadPaths();
    if (paths.isEmpty())
        return;
    // 每行一条，粘到记事本/命令行即可用
    QGuiApplication::clipboard()->setText(paths.join(QLatin1Char('\n')));
}

void DictionaryListModel::refreshExists()
{
    // 逐行重探：磁盘被拔/文件被删这类变化只有重新 stat 才能发现（添加时的快照会过期）
    bool anyChanged = false;
    for (int row = 0; row < m_items.size(); ++row) {
        auto& item = m_items[row];
        const auto status = probePath(item.filePath);
        if (status.state == item.state && status.size == item.size &&
            status.reason == item.reason)
            continue; // 没变就不发信号：delegate 不闪烁、滚动位置不丢
        item.state = status.state;
        item.reason = status.reason;
        item.size = status.size;
        item.isDir = status.isDir;
        emit dataChanged(index(row), index(row),
                         {ExistsRole, StateRole, ReasonRole, SizeRole, IsDirRole});
        anyChanged = true;
    }
    if (anyChanged)
        emit selectionChanged();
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