#pragma once
#include <QAbstractListModel>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <QtQml/qqmlregistration.h>

namespace wifitools {

/// 字典路径可用性（QML 侧经 state 角色取名、reason 角色取原因说明）
enum class PathState {
    Ok,         ///< 存在且可读
    Missing,    ///< 路径不存在（文件/目录被删除或移走、磁盘未连接）
    Unreadable, ///< 存在但打不开（权限不足、被其他程序独占）
    PathError,  ///< 路径本身无法访问（超长、盘符/网络位置不可用）
};

/// PathState → 稳定的英文字符串名（QML 用它做状态分支，别名集中在这一处）
QString pathStateName(PathState state);

/// 单路径探测结果
struct PathStatus {
    PathState state = PathState::Missing;
    QString  reason;     ///< state != Ok 时给用户看的原因说明
    qint64   size   = 0; ///< 字节数（目录恒为 0）
    bool     isDir  = false;
};

/// 字典列表项
struct DictionaryItem {
    QString   filePath;                 // 完整路径
    QString   fileName;                 // 文件名
    bool      enabled = true;           // 勾选状态
    PathState state   = PathState::Ok;  // 当前可用性（exists 由此派生，不做二次存储）
    QString   reason;                   // state != Ok 时的原因说明
    qint64    size    = 0;              // 字典大小
    bool      isDir   = false;          // 是否目录（hashcat 支持文件夹词表）

    /// 「路径可用」= 存在且可读：哈希侧能真正打开的充要条件
    [[nodiscard]] bool usable() const { return state == PathState::Ok; }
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
        StateRole,  ///< PathState 的字符串名（见 pathStateName）
        ReasonRole, ///< state != Ok 时的原因说明（面向用户）
        IsDirRole,  ///< 是否目录（字典去重页用它渲染文件夹标记）
    };

    explicit DictionaryListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    /// 探测单个字典路径的可用性。存在性一律走 Qt（QFileInfo，扩展长度形式
    /// \\?\ ，超 MAX_PATH 也能解析），可读性另开一次只读句柄判定；
    /// 哈希侧过滤字典时应复用本函数，避免出现第二套「存在性」判定。
    static PathStatus probePath(const QString& path);

    /// 添加字典（已存在则跳过）
    Q_INVOKABLE void addPaths(const QStringList& paths);
    /// 一键添加程序内置字典到列表（扫描 defaults/ 目录，已存在则跳过），返回新添加的条目数
    Q_INVOKABLE int addDefaultDictionaries();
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

    /// 重新探测全部条目的可用性。逐行 stat，只对状态/大小/原因真正变化的行发
    /// dataChanged（不给未变化的行发，delegate 不会闪烁、滚动位置不丢）。
    Q_INVOKABLE void refreshExists();

    /// 获取勾选的字典路径列表（仅含可用路径：存在且可读；目录合法）
    Q_INVOKABLE QStringList enabledPaths() const;
    /// 获取勾选中「不可用」的条目（多为磁盘移除/路径写错/不可读），用于给出明确报错
    Q_INVOKABLE QStringList enabledBadPaths() const;
    /// 同上，但按条目返回 [{path, state, reason}]，供 QML 分状态提示
    Q_INVOKABLE QVariantList enabledBadEntries() const;
    /// 把勾选中「不可用」的字典路径复制到剪贴板（每行一条）
    Q_INVOKABLE void copyBadPaths();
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
