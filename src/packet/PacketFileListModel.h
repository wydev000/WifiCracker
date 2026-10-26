#pragma once

// 握手包工具输入文件列表模型：照抄 HandshakeListModel 结构
// （文件名/大小/修改时间/勾选/状态），不复用 DictionaryListModel
// （那是字典专用，带目录项与 PathState 探测）。
//
// 与跑包页 handshakeModel 零耦合：PacketToolPage 自建实例。
// 单格式约束（PLAN §5.1）在 QML 层先拦（suffixKey 对外暴露当前批次后缀），
// C++ 引擎入口再做一次同格式校验；模型本身只管"同名去重 + 增删改查"。

#include <QAbstractListModel>
#include <QString>
#include <QVector>
#include <QtQml/qqmlregistration.h>

namespace wifitools {

/// 抓包/哈希输入文件列表项
struct PacketFileItem {
    QString filePath;     // 完整路径
    QString fileName;     // 文件名
    qint64 fileSize = 0;  // 文件大小（字节）
    QString modifiedTime; // 修改时间
    bool enabled = true;  // 勾选状态
    QString status;       // 待处理 / 处理中 / 完成 / 失败
};

/// 握手包工具输入文件列表模型（QAbstractListModel）
class PacketFileListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool allEnabled READ allEnabled NOTIFY selectionChanged)
    Q_PROPERTY(int enabledCount READ enabledCount NOTIFY selectionChanged)
public:
    enum Roles {
        FilePathRole = Qt::UserRole + 1,
        FileNameRole,
        FileSizeRole,
        ModifiedTimeRole,
        EnabledRole,
        StatusRole,
    };

    explicit PacketFileListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    /// 添加文件（不存在/已存在则跳过，支持文件夹递归展开）
    Q_INVOKABLE void addFiles(const QStringList& paths);
    /// 展开目录中的抓包文件（若不是目录则原样保留）
    Q_INVOKABLE QStringList expandDirectories(const QStringList& paths) const;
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
    /// 已勾选文件数（Start/预览门禁锚点：只看勾选，不看列表总数）
    Q_INVOKABLE int enabledCount() const;
    /// 设置处理状态
    Q_INVOKABLE void setStatus(int row, const QString& status);

    /// 获取勾选的文件路径列表
    Q_INVOKABLE QStringList enabledFiles() const;
    /// 获取所有文件路径列表
    Q_INVOKABLE QStringList allFiles() const;
    /// 当前批次后缀（小写、无点；空列表返回空串）。
    /// QML 单格式门禁锚点：新文件后缀与它不同则拒绝（PLAN §5.1）。
    Q_INVOKABLE QString suffixKey() const;

signals:
    /// 勾选状态变化（勾选/去勾/全选/反选/添加/删除/清空均触发）
    void selectionChanged();

private:
    QVector<PacketFileItem> m_items;
};

} // namespace wifitools
