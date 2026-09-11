#pragma once
#include "../parser/CrackedListParser.h"

#include <QAbstractListModel>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <QtQml/qqmlregistration.h>

#include <string>
#include <vector>

namespace wifitools {

/// 跑过/已破解列表项（已破解格式 5 字段含密码；跑过格式为 hc22000 记录行）
struct RanApItem {
    QString mac;       // 规范化 MAC（小写去分隔符）
    QString essid;     // ESSID 文本
    QString password;  // 密码（已破解清单格式有值；hc22000 记录行为空）
    QString line;      // 原始行（跑过=hc22000 行；已破解=5 字段行，供再次追加/排除）
};

/// 「跑过」/「已破解」列表模型。
/// 直接读写单个历史文件：加载/刷新（自动识别 hc22000 9 字段与已破解清单 5 字段）、
/// 追加（按 (MAC, ESSID) 复合键去重）、删除、清空。
/// 「已破解」卡片拖拽统一走 appendCrackedFiles（password.txt 直解析 + potfile
/// 加密学匹配「已跑过」记录），拒绝 .hc22000。
class RanApListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString filePath READ filePath WRITE setFilePath NOTIFY filePathChanged)
    Q_PROPERTY(QString ranFilePath READ ranFilePath WRITE setRanFilePath NOTIFY ranFilePathChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Roles {
        MacRole = Qt::UserRole + 1,
        EssidRole,
        LineRole,
        PasswordRole,
    };

    explicit RanApListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString filePath() const { return m_filePath; }
    QString ranFilePath() const { return m_ranFilePath; }
    int count() const { return m_items.size(); }

    /// 设置文件路径并加载内容（路径为空则清空列表）
    Q_INVOKABLE void setFilePath(const QString& path);
    /// 「已跑过」文件路径：potfile 拖入「已破解」时需要对照它做加密学匹配
    Q_INVOKABLE void setRanFilePath(const QString& path);
    /// 重新读取文件（文件不存在或为空时清空列表）
    Q_INVOKABLE bool reload();
    /// 追加若干 hc22000 记录行（按 MAC 去重），写盘成功后更新列表，
    /// 返回实际追加条数（解析失败/重复/无法写盘均不计入）
    Q_INVOKABLE int appendLines(const QVariantList& lines);
    /// 追加若干 hc22000 文件（拖拽/直接导入），按 MAC 去重，写盘成功后更新列表，
    /// 返回实际追加条数（文件读取失败/无有效记录/无法写盘均不计入）
    Q_INVOKABLE int appendFiles(const QVariantList& paths);
    /// 追加「已破解」记录：entries 为 [{line: hc22000行, password: 密码}, ...]，
    /// 转 5 字段清单格式按 (MAC, ESSID) 去重落盘。供 WIFI 列表「加入已破解」按钮。
    Q_INVOKABLE int appendCrackedRecords(const QVariantList& entries);
    /// 追加「已破解」文件（拖拽到「已破解」卡片）：
    /// password.txt（5 字段直解析）直接并入；potfile 对照「已跑过」记录加密学匹配
    /// 后并入；其他格式（含 .hc22000）忽略。按 (MAC, ESSID) 去重，返回新增条数。
    Q_INVOKABLE int appendCrackedFiles(const QVariantList& paths);
    /// 追加已在别处（管线后台线程）写盘成功的 5 字段行（数组），仅按 (MAC, ESSID)
    /// 去重后插入模型、不重复写盘。供管线实时增量同步（B7：替代整表 reload，
    /// 避免「已破解」列表滚动位置重置）。返回新增条数。
    Q_INVOKABLE int appendCrackedLines(const QStringList& lines);
    /// 删除指定行（先写盘成功再删内存行，失败返回 false 且模型不变）
    Q_INVOKABLE bool removeRow(int row);
    /// 按 (MAC, ESSID) 复合键删除一条（mac 大小写/分隔符不敏感），
    /// 供 WIFI 列表行内「－」按钮从「已跑过」中移除。未找到返回 false。
    Q_INVOKABLE bool removeRecord(const QString& mac, const QString& essid);
    /// 清空列表与文件（先移除文件成功再清内存，失败返回 false 且模型不变）
    Q_INVOKABLE bool clear();
    /// 当前全部规范化 MAC（供主线程刷新 WIFI 列表「已跑过」标记）
    Q_INVOKABLE QStringList allMacs() const;
    /// 当前全部复合键（规范化MAC + '\x1F' + ESSID 文本），供 WIFI 列表按
    /// (MAC, ESSID) 精确标记「已跑过/已破解」——同一 MAC 不同名字视为不同 WiFi
    Q_INVOKABLE QStringList allKeys() const;
    /// 当前全部「复合键 → 密码」映射（键格式同 allKeys），仅含有密码的已破解项；
    /// 供 WIFI 列表标绿时同轮回填密码（syncCrackedFromKeys 的 pwdByKey 来源）
    Q_INVOKABLE QVariantMap allKeyPasswords() const;

    /// 便捷：追加单行 hc22000，供 C++ 侧与测试调用
    int appendRecord(const QString& line);

signals:
    void filePathChanged();
    void ranFilePathChanged();
    void countChanged();

private:
    static QString normalizeMac(const QString& mac);
    /// 把 lines 解析为待追加条目（含 MAC 去重），不落盘
    struct Pending {
        RanApItem item;
        std::string rawLine;
    };
    std::vector<Pending> parsePending(const QVariantList& lines);
    /// 把已破解条目转为待追加 Pending（含去重），不落盘
    std::vector<Pending> pendingFromCracked(
        const std::vector<CrackedEntry>& entries);
    /// 落盘 + 插入模型（含写校验回滚），返回实际追加条数
    int persistPending(std::vector<Pending>&& pending);
    /// 追加 items 到模型（beginInsertRows + countChanged）
    void insertItems(std::vector<RanApItem>&& items);

    QString m_filePath;
    QString m_ranFilePath;
    QVector<RanApItem> m_items;
};

} // namespace wifitools