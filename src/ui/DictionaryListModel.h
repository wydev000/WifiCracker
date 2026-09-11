#pragma once
#include <QAbstractListModel>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <QtQml/qqmlregistration.h>

namespace wifitools {

/// 字典列表项
struct DictionaryItem {
    QString filePath;       // 完整路径
    QString fileName;       // 文件名
    bool    enabled = true; // 勾选状态
    bool    exists  = true; // 文件是否存在（不存在标红）
    qint64  size    = 0;    // 字典大小
};

/// 字典列表模型（QAbstractListModel）
class DictionaryListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool allEnabled READ allEnabled NOTIFY selectionChanged)
public:
    enum Roles {
        FilePathRole = Qt::UserRole + 1,
        FileNameRole,
        EnabledRole,
        ExistsRole,
        SizeRole,
    };

    explicit DictionaryListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    /// 添加字典（已存在则跳过）
    Q_INVOKABLE void addPaths(const QStringList& paths);
    /// 删除指定行
    Q_INVOKABLE void removeAt(int row);
    /// 清空列表
    Q_INVOKABLE void clear();
    /// 设置勾选状态
    Q_INVOKABLE void setEnabled(int row, bool enabled);
    /// 全选 / 全不选
    Q_INVOKABLE void selectAll(bool enabled);
    /// 是否全部勾选（空列表视为全部勾选）
    Q_INVOKABLE bool allEnabled() const;
    /// 上移 / 下移
    Q_INVOKABLE void moveUp(int row);
    Q_INVOKABLE void moveDown(int row);
    /// 从剪贴板粘贴路径（多行）
    Q_INVOKABLE void addFromClipboard(const QString& text);

    /// 获取勾选的字典路径列表
    Q_INVOKABLE QStringList enabledPaths() const;
    /// 获取所有字典路径列表
    Q_INVOKABLE QStringList allPaths() const;
    /// 获取所有字典 {path, enabled} 条目（供配置持久化）
    Q_INVOKABLE QVariantList allEntries() const;
    /// 从配置恢复（路径 + 勾选状态）
    Q_INVOKABLE void restoreFromEntries(const QVariantList& entries);
    /// 从配置恢复（仅路径，全部勾选）
    Q_INVOKABLE void restoreFromPaths(const QStringList& paths);

signals:
    /// 勾选状态变化（勾选/去勾/全选/添加/删除/清空均触发）
    void selectionChanged();

private:
    QVector<DictionaryItem> m_items;
};

} // namespace wifitools