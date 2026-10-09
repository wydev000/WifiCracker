#pragma once

// 在线 WiFi 勾选模型（对标 NeTools WifiTable，QML 化）。
//
// - 9 列口径：ssid/signal/auth/enc/bssid/rssi/channel/frequency（信号由 QML
//   拼 "%"）；缺失字段 data() 直接给 "-"（含 bssid/rssi/channel/auth/enc）。
// - frequency 显示照抄 format_frequency（空→-、纯数字且 >10000 除以 1000、
//   后缀 " MHz"、非数字原样返回）。
// - best_bssid 口径：按 RSSI 最大，缺失按 -1000——Phase B 的 netsh 文本路径
//   无 rssi 字段，bssids 只有 {bssid, signal}，setNetworks 时按首个 BSSID
//   填充 bssid（与 Python max 打平取首个一致；刻意不用 signal 排序）。
//   setNetworkMaps 预留 rssi/channel/frequency 透传（原生扫描接上即用）。
// - setNetworks 按信号降序插入；保留上次勾选 SSID（对齐 checked_ssids 保留）
//   与已破解绿标（cracked+password 按 SSID 保留）。
// - setCracked(ssid,password) 刷绿 + 存密码；cracked(ssid) 查询。
//   绿标 == 已成功真相源（Runner 侧另持 worker 线程内集合，不跨线程查模型）。
// - 过滤只存文本不删行（QML delegate 按 filterText visible，勾选保留）；
//   大小写不敏感子串匹配由 QML 侧做，模型只存文本。

#include "NetshOutput.h"

#include <QAbstractListModel>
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
    QString authentication; // 空 = 缺失（data 给 "-"）
    QString encryption;     // 空 = 缺失
    QString bssid;          // 空 = 缺失
    QString rssi;           // 空 = 缺失
    QString channel;        // 空 = 缺失
    QString frequency;      // 空 = 缺失（显示走 formatFrequency）
    bool checked = false;
    bool cracked = false;
    QString password;
};

class OnlineWifiModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString filterText READ filterText WRITE setFilterText NOTIFY filterTextChanged)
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
    };

    explicit OnlineWifiModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role) override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;

    /// 刷新网络列表：按信号降序；保留上次勾选 SSID 与已破解绿标。
    Q_INVOKABLE void setNetworks(const std::vector<OnlineNetwork>& nets);
    /// QML 喂入通道：[{ssid, signal, authentication, encryption, bssids:[{bssid, signal}],
    /// bssid, rssi, channel, frequency}]，同 setNetworks 语义。
    Q_INVOKABLE void setNetworkMaps(const QVariantList& nets);
    /// 勾选行的 {ssid, authentication, encryption}（供 Runner targets）
    Q_INVOKABLE QVariantList checkedTargets() const;
    /// 勾选/去勾一行
    Q_INVOKABLE void setChecked(int row, bool checked);
    /// 刷绿 + 存密码
    Q_INVOKABLE void setCracked(const QString& ssid, const QString& password);
    /// 是否已破解（绿标真相源查询）
    Q_INVOKABLE bool cracked(const QString& ssid) const;

    QString filterText() const { return m_filterText; }
    void setFilterText(const QString& text);

    /// 照抄 wifi_table.format_frequency
    static QString formatFrequency(const QString& value);

signals:
    void checkedChanged();
    void filterTextChanged();

private:
    static OnlineWifiRow rowFromNet(const OnlineNetwork& n);
    static OnlineWifiRow rowFromMap(const QVariantMap& m);
    void applyNetworks(std::vector<OnlineWifiRow> rows);

    QVector<OnlineWifiRow> m_rows;
    QString m_filterText;
};

} // namespace wifitools
