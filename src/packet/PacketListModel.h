#pragma once

// 包表树形模型：完全采用 CrackTargetTreeModel 的设计思路，
// 统一承载抓包文件父节点与数据包明细子节点，专为 QML 统一层级表格定制。
//
// rssi 缺失（无 radiotap）时 RssiRole 返回无效 QVariant，
// QML 判 undefined 显示 "—"；HasSignalRole 供 delegate 直接分支。

#include <QAbstractListModel>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVector>
#include <QtQml/qqmlregistration.h>

namespace wifitools {

enum class PacketNodeType {
    File = 0,
    Packet = 1
};

/// 单个报文数据帧
struct PacketItem {
    quint64 index = 0;
    QString bssid;
    QString sta;
    QString frameType;
    QString essid;
    bool hasSignal = false;
    int rssiDbm = 0; ///< 仅 hasSignal=true 时有效
    int channel = 0; ///< 0 = 未知
    int freqMhz = 0; ///< 0 = 未知
    quint64 timestampUs = 0;
    quint32 len = 0;
};

/// 抓包文件容器（父节点）
struct PacketFileNode {
    QString filePath;
    QString fileName;
    QString status;
    bool enabled = true;
    bool expanded = true;
    bool loaded = false;
    quint64 totalPackets = 0;
    bool truncated = false;
    QVector<PacketItem> packets;
};

/// 展平后的可见行（支持折叠/平铺/过滤）
struct PacketVisibleRow {
    PacketNodeType type = PacketNodeType::File;
    int fileIndex = -1;
    int packetIndex = -1;
};

/// 包预览树形模型（QAbstractListModel，对标 CrackTargetTreeModel）
class PacketListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(int fileCount READ fileCount NOTIFY fileCountChanged)
    Q_PROPERTY(int allPacketCount READ allPacketCount NOTIFY allPacketCountChanged)
    Q_PROPERTY(bool allEnabled READ allEnabled NOTIFY selectionChanged)
    Q_PROPERTY(bool hideParent READ hideParent WRITE setHideParent NOTIFY hideParentChanged)
    Q_PROPERTY(bool hideEmpty READ hideEmpty WRITE setHideEmpty NOTIFY hideEmptyChanged)
    Q_PROPERTY(quint64 totalPackets READ totalPackets NOTIFY metaChanged)
    Q_PROPERTY(bool truncated READ truncated NOTIFY metaChanged)
    Q_PROPERTY(QString bssidFilter READ bssidFilter NOTIFY filterChanged)
    Q_PROPERTY(bool hasBssidFilter READ hasBssidFilter NOTIFY filterChanged)
    Q_PROPERTY(QString frameTypeFilter READ frameTypeFilter WRITE setFrameTypeFilter NOTIFY filterChanged)
    Q_PROPERTY(QString nameFilter READ nameFilter WRITE setNameFilter NOTIFY filterChanged)
    Q_PROPERTY(QString channelFilter READ channelFilter WRITE setChannelFilter NOTIFY filterChanged)
    Q_PROPERTY(int minRssiFilter READ minRssiFilter WRITE setMinRssiFilter NOTIFY filterChanged)
    Q_PROPERTY(bool minRssiFilterEnabled READ minRssiFilterEnabled WRITE setMinRssiFilterEnabled NOTIFY filterChanged)
    Q_PROPERTY(QVariantList apSummary READ apSummary NOTIFY apSummaryChanged)
    Q_PROPERTY(QString fileName READ fileName WRITE setFileName NOTIFY fileNameChanged)

public:
    enum Roles {
        NodeTypeRole = Qt::UserRole + 1, ///< 0=File, 1=Packet
        FileIndexRole,
        PacketIndexRole,
        ExpandedRole,
        EnabledRole,
        FilePathRole,
        FileNameRole,
        StatusRole,
        PacketCountRole,
        IndexRole,
        NameRole,
        EssidRole,
        BssidRole,
        StaRole,
        FrameTypeRole,
        RssiRole,
        HasSignalRole,
        ChannelRole,
        FreqMhzRole,
        TimestampUsRole,
        LenRole,
        IsPlaceholderRole,
    };

    explicit PacketListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int fileCount() const { return static_cast<int>(m_files.size()); }
    int allPacketCount() const;
    bool allEnabled() const;
    bool hideParent() const { return m_hideParent; }
    void setHideParent(bool hide);
    bool hideEmpty() const { return m_hideEmpty; }
    void setHideEmpty(bool hide);

    quint64 totalPackets() const { return m_totalPackets; }
    bool truncated() const { return m_truncated; }
    QString bssidFilter() const { return m_bssidFilter; }
    bool hasBssidFilter() const { return m_filterActive; }
    QString frameTypeFilter() const { return m_frameTypeFilter; }
    void setFrameTypeFilter(const QString& ft);
    QString nameFilter() const { return m_nameFilter; }
    void setNameFilter(const QString& name);
    QString channelFilter() const { return m_channelFilter; }
    void setChannelFilter(const QString& ch);
    int minRssiFilter() const { return m_minRssiFilter; }
    void setMinRssiFilter(int rssi);
    bool minRssiFilterEnabled() const { return m_minRssiFilterEnabled; }
    void setMinRssiFilterEnabled(bool en);
    QVariantList apSummary() const { return m_apSummary; }
    QString fileName() const { return m_fileName; }
    void setFileName(const QString& name);

    // ── 树形多文件管理接口（对标 CrackTargetTreeModel） ──
    Q_INVOKABLE void addFiles(const QStringList& paths);
    Q_INVOKABLE void removeFile(int fileIndex);
    Q_INVOKABLE void removeFileByName(const QString& fileName);
    Q_INVOKABLE void setExpanded(int fileIndex, bool expanded);
    Q_INVOKABLE void toggleExpanded(int fileIndex);
    Q_INVOKABLE void expandAll();
    Q_INVOKABLE void collapseAll();
    Q_INVOKABLE void setFileEnabled(int fileIndex, bool enabled);
    Q_INVOKABLE void selectAll(bool enabled);
    Q_INVOKABLE void invertSelection();
    Q_INVOKABLE QStringList enabledFiles() const;
    Q_INVOKABLE QStringList allFiles() const;
    Q_INVOKABLE QString getFilePath(int fileIndex) const;
    Q_INVOKABLE int findFileIndex(const QString& pathOrName) const;

    // ── 报文与预览更新 ──
    Q_INVOKABLE void setRows(const QVariantList& rows);
    Q_INVOKABLE void setFilePackets(const QString& fileName, const QVariantList& rows);
    Q_INVOKABLE void setFileStatus(int fileIndex, const QString& status);
    Q_INVOKABLE void ensureFilePlaceholder(const QString& fileName);
    Q_INVOKABLE void removeFile(const QString& fileName) { removeFileByName(fileName); }
    Q_INVOKABLE int packetCountForFile(const QString& fileName) const;
    Q_INVOKABLE bool isFilePlaceholder(const QString& fileName) const;
    Q_INVOKABLE void setMeta(quint64 totalPackets, bool truncated);
    Q_INVOKABLE void clear();

    // ── AP 视图过滤 ──
    Q_INVOKABLE int applyBssidFilter(const QString& bssid);
    Q_INVOKABLE void clearBssidFilter();

signals:
    void fileCountChanged();
    void allPacketCountChanged();
    void selectionChanged();
    void hideParentChanged();
    void hideEmptyChanged();
    void metaChanged();
    void filterChanged();
    void apSummaryChanged();
    void fileNameChanged();

private:
    static QString normMacKey(const QString& raw, QString* formatted = nullptr);
    void rebuildDerived();
    void rebuildApSummary();

    QVector<PacketFileNode> m_files;
    QVector<PacketItem> m_legacyPackets; ///< 兼容单模型独立调用 setRows
    QVector<PacketVisibleRow> m_visibleRows;

    bool m_hideParent = false;
    bool m_hideEmpty = false;
    QVariantList m_apSummary;
    QString m_fileName;
    QString m_filterKey;
    QString m_bssidFilter;
    bool m_filterActive = false;
    QString m_frameTypeFilter;
    QString m_nameFilter;
    QString m_channelFilter;
    int m_minRssiFilter = -100;
    bool m_minRssiFilterEnabled = false;
    quint64 m_totalPackets = 0;
    bool m_truncated = false;
};

} // namespace wifitools
