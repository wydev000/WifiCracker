#pragma once

// 包表模型：仅承载 inspect 结果作视图展示，不持久化，不进跑包页。
// （PLAN §6：新增 PacketListModel: QAbstractListModel QML_ELEMENT，
// 角色 bssid/sta/type/rssi/channel/time/len。）
//
// rssi 缺失（无 radiotap）时 RssiRole 返回无效 QVariant，
// QML 判 undefined 显示 "—"；HasSignalRole 供 delegate 直接分支。

#include <QAbstractListModel>
#include <QString>
#include <QVariantList>
#include <QVector>
#include <QtQml/qqmlregistration.h>

namespace wifitools {

/// 包表行（与 PacketToolRunner inspect 行键一一对应）。
struct PacketListItem {
    quint64 index = 0;
    QString bssid;
    QString sta;
    QString frameType;
    bool hasSignal = false;
    int rssiDbm = 0; ///< 仅 hasSignal=true 时有效
    int channel = 0; ///< 0 = 未知（QML 显示频率原文）
    int freqMhz = 0; ///< 0 = 未知
    quint64 timestampUs = 0;
    quint32 len = 0;
};

/// 包预览表模型（QAbstractListModel）
class PacketListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(quint64 totalPackets READ totalPackets NOTIFY metaChanged)
    Q_PROPERTY(bool truncated READ truncated NOTIFY metaChanged)
    // AP 聚合纯视图过滤（PLAN §5.3）：只影响包表显示，不改文件、不重排（保序）。
    // bssidFilter 为空=不过滤；非空时按规整 MAC 精确匹配（大小写/冒号不敏感）。
    Q_PROPERTY(QString bssidFilter READ bssidFilter NOTIFY filterChanged)
    Q_PROPERTY(bool hasBssidFilter READ hasBssidFilter NOTIFY filterChanged)
    // 预览包按 BSSID 聚合：[{bssid, key, count}]，按 count 降序（QML 直接做 Repeater）。
    Q_PROPERTY(QVariantList apSummary READ apSummary NOTIFY apSummaryChanged)
public:
    enum Roles {
        IndexRole = Qt::UserRole + 1,
        BssidRole,
        StaRole,
        FrameTypeRole,
        RssiRole, ///< 无信号时返回无效 QVariant（QML 侧 undefined）
        HasSignalRole,
        ChannelRole,
        FreqMhzRole,
        TimestampUsRole,
        LenRole,
    };

    explicit PacketListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    quint64 totalPackets() const { return m_totalPackets; }
    bool truncated() const { return m_truncated; }
    QString bssidFilter() const { return m_bssidFilter; }
    bool hasBssidFilter() const { return m_filterActive; }
    QVariantList apSummary() const { return m_apSummary; }

    /// 用 inspect 行（QVariantList<QVariantMap>）整体替换，保序原样承载。
    /// 新一轮预览会清空已选的 bssidFilter（避免旧过滤条件藏住新包表）。
    Q_INVOKABLE void setRows(const QVariantList& rows);
    /// inspect 元信息（总数/是否截断，供截断提示条 "共 M 包" 用）。
    Q_INVOKABLE void setMeta(quint64 totalPackets, bool truncated);
    Q_INVOKABLE void clear();
    /// AP 聚合过滤：key 为 apSummary 行的 key（规整 MAC）或任意 MAC 写法；
    /// 空串=清除过滤。返回匹配行数（无匹配返回 0，QML 可提示）。
    Q_INVOKABLE int applyBssidFilter(const QString& bssid);
    Q_INVOKABLE void clearBssidFilter();

signals:
    void metaChanged();
    void filterChanged();
    void apSummaryChanged();

private:
    static QString normBssid(const QString& s);
    void rebuildDerived();

    QVector<PacketListItem> m_items;
    QVector<int> m_visible; ///< 过滤后可见行下标（保序，存 m_items 下标）
    QVariantList m_apSummary;
    QString m_filterKey; ///< 规整 MAC（空串=空 BSSID 组；"\x01"=非法输入哨兵，保证 0 匹配）
    QString m_bssidFilter; ///< 展示用（冒号分隔 MAC / "—" / 原样非法输入）
    bool m_filterActive = false;
    quint64 m_totalPackets = 0;
    bool m_truncated = false;
};

} // namespace wifitools
