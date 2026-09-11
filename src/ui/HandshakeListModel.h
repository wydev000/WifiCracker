#pragma once
#include <QAbstractListModel>
#include <QString>
#include <QVector>
#include <QtQml/qqmlregistration.h>

namespace wifitools {

/// 抓包文件列表项
struct HandshakeItem {
    QString filePath;       // 完整路径
    QString fileName;       // 文件名
    qint64  fileSize = 0;   // 文件大小（字节）
    QString modifiedTime;   // 修改时间
    bool    enabled = true; // 勾选状态
    QString status;         // 待转换 / 转换中 / 已转换 / 失败
};

/// 抓包文件列表模型（QAbstractListModel）
class HandshakeListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool allEnabled READ allEnabled NOTIFY selectionChanged)
public:
    enum Roles {
        FilePathRole = Qt::UserRole + 1,
        FileNameRole,
        FileSizeRole,
        ModifiedTimeRole,
        EnabledRole,
        StatusRole,
    };

    explicit HandshakeListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    /// 添加文件（已存在则跳过）
    Q_INVOKABLE void addFiles(const QStringList& paths);
    /// 删除指定行
    Q_INVOKABLE void removeAt(int row);
    /// 清空列表
    Q_INVOKABLE void clear();
    /// 设置勾选状态
    Q_INVOKABLE void setEnabled(int row, bool enabled);
    /// 全选 / 全不选 / 反选
    Q_INVOKABLE void selectAll(bool enabled);
    Q_INVOKABLE void invertSelection();
    /// 是否全部勾选（空列表视为全部勾选）
    Q_INVOKABLE bool allEnabled() const;
    /// 设置转换状态
    Q_INVOKABLE void setStatus(int row, const QString& status);

    /// 获取勾选的文件路径列表
    Q_INVOKABLE QStringList enabledFiles() const;
    /// 获取所有文件路径列表
    Q_INVOKABLE QStringList allFiles() const;
    /// 从配置恢复
    void restoreFromPaths(const QStringList& paths);

signals:
    /// 勾选状态变化（勾选/去勾/全选/反选/添加/删除/清空均触发）
    void selectionChanged();

private:
    QVector<HandshakeItem> m_items;
};

} // namespace wifitools