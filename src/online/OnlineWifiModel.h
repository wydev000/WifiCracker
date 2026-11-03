#pragma once

// 在线 WiFi 勾选模型（对标 NeTools WifiTable，QML 化）。
//
// 身份键是 **BSSID**（缺失时退回 SSID）：同名不同 AP（CMCC / ChinaNet / TP-LINK
// 遍地重名）必须各自有独立的「已试/总数/状态/已猜中」，否则会互相污染（P0-6）。
//
// - 9 列口径：ssid/signal/auth/enc/bssid/rssi/channel/frequency + status/tried/total。
//   缺失字段 data() 给 "-"。
// - best_bssid 口径：按 RSSI 最大，缺失按 -1000（打平取首个）。
// - setNetworks 按信号降序；保留上次勾选与已猜中绿标（均按身份键）。
// - setCracked(ssid,password) 兼容旧调用（按 SSID 匹配）；三参版按 BSSID 精确匹配。
// - targetStatusChanged 槽：Runner 发来的状态/已试/总数，按身份键回填。
// - applyCrackedRecords：启动时从 已猜中.txt 回灌绿标（按 BSSID，不按 SSID）。

#include "NetshOutput.h"

#include <QAbstractListModel>
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <QtQml/qqmlregistration.h>

#include <string>
#include <vector>

namespace wifitools {

struct OnlineWifiRow {
    QString ssid;
    int signal = 0;
    QString authentication;
    QString encryption;
    QString bssid;
    QString rssi;
    QString channel;
    QString frequency;
    bool checked = false;
    bool cracked = false;
    QString password;
    QString status;       // 等待/尝试中/已猜中/没试出来/不可猜/待重试/已取消
    qint64 tried = 0;
    qint64 total = 0;
    QString note;
    std::vector<OnlineNicSignal> nicSignals;
};

class OnlineWifiModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString filterText READ filterText WRITE setFilterText NOTIFY filterTextChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(bool allChecked READ allChecked NOTIFY checkedChanged)
public:
    enum Roles {
        SsidRole = Qt::UserRole + 1,
        SignalRole,
        AuthenticationRole,
        EncryptionRole,
        BssidRole,
        RssiRole,
        ChannelRole,
        FrequencyRole,
        CheckedRole,
        CrackedRole,
        PasswordRole,
        StatusRole,
        TriedRole,
        TotalRole,
        NoteRole,
        VisibleNicsRole,
        NicSignalsRole,
    };

    explicit OnlineWifiModel(QObject* parent = nullptr);

    Q_INVOKABLE int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    Q_INVOKABLE int count() const;
    Q_INVOKABLE void selectAll(bool checked);
    Q_INVOKABLE bool allChecked() const;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role) override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;

    Q_INVOKABLE void setNetworks(const std::vector<OnlineNetwork>& nets);
    Q_INVOKABLE void setNetworkMaps(const QVariantList& nets);
    /// 勾选行的 {ssid, authentication, encryption, bssid}（供 Runner targets）
    Q_INVOKABLE QVariantList checkedTargets() const;
    Q_INVOKABLE void setChecked(int row, bool checked);
    /// 两参兼容版：按 SSID 命中所有同名行。
    Q_INVOKABLE void setCracked(const QString& ssid, const QString& password);
    /// 三参精确版：按 BSSID（空则退回 SSID）命中一行。
    Q_INVOKABLE void setCracked(const QString& bssid, const QString& ssid,
                                const QString& password);
    /// Runner 的 targetStatusChanged 回填。
    Q_INVOKABLE void setTargetStatus(const QString& identity, const QString& ssid,
                                     const QString& status, qint64 tried, qint64 total,
                                     const QString& note);
    /// 启动回灌：[{ssid,bssid,encryption,password}]（已猜中.txt 解析结果）。
    Q_INVOKABLE void applyCrackedRecords(const QVariantList& records);
    Q_INVOKABLE bool cracked(const QString& ssid) const;
    Q_INVOKABLE void copyToClipboard(const QString& text) const;
    Q_INVOKABLE void setInterfaceOrder(const QStringList& ifaceNames);
    QString formatVisibleNics(const OnlineWifiRow& r) const;

    QString filterText() const { return m_filterText; }
    void setFilterText(const QString& text);

    static QString formatFrequency(const QString& value);

signals:
    void checkedChanged();
    void filterTextChanged();
    void countChanged();

private:
    static OnlineWifiRow rowFromNet(const OnlineNetwork& n);
    static OnlineWifiRow rowFromMap(const QVariantMap& m);
    static QString identityOf(const QString& bssid, const QString& ssid);
    void applyNetworks(std::vector<OnlineWifiRow> rows);
    void updateFiltered();
    int actualIndex(int viewRow) const;
    int viewIndex(int actualRow) const;

    QVector<OnlineWifiRow> m_rows;
    QVector<int> m_filteredIndices;
    QStringList m_ifaceOrder;
    QString m_filterText;
};

} // namespace wifitools
