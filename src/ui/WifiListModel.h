#pragma once
#include <QAbstractListModel>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>
#include <QtQml/qqmlregistration.h>

namespace wifitools {

/// WIFI 列表项（转换结果直接进模型）
struct WifiItem {
    QString mac;          // "AA:BB:CC:DD:EE:FF"
    QString essid;        // ESSID 文本
    QString sourceFile;   // 来源抓包文件
    QString line;         // hc22000 原始行（供跑包时直接写 HB.hc22000）
    bool    cracked = false;  // 是否已破解
    QString password;    // 破解密码（已破解时显示）
    bool    enabled = true;   // 是否启用（对应所属握手包是否勾选）
    bool    skipped = false;  // 是否已跳过（历史「已跑过」中已存在该 AP）
};

/// WIFI 列表模型（绿色=已破解）
class WifiListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int crackedCount READ crackedCount NOTIFY crackedCountChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY totalCountChanged)
    Q_PROPERTY(bool filterSkipped READ filterSkipped WRITE setFilterSkipped
               NOTIFY filterSkippedChanged)
public:
    enum Roles {
        MacRole = Qt::UserRole + 1,
        EssidRole,
        SourceFileRole,
        CrackedRole,
        PasswordRole,
        EnabledRole,
        SkippedRole,
        LineRole,
    };

    explicit WifiListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    /// 添加一条握手记录（按 (MAC, ESSID) 去重，同一 MAC 不同名字视为不同 WiFi，
    /// 各自保留首条；完全相同的 AP 已存在则跳过）
    Q_INVOKABLE void addRecord(const QString& mac, const QString& essid,
                               const QString& sourceFile);
    /// 添加一条握手记录（含 hc22000 原始行，供跑包直接写文件）
    Q_INVOKABLE void addRecord(const QString& mac, const QString& essid,
                               const QString& sourceFile, const QString& line);
    /// 清空列表
    Q_INVOKABLE void clear();
    /// 仅保留来源抓包文件仍在 allSources 中的记录（握手包被删除/清空时同步）
    Q_INVOKABLE void pruneToSources(const QStringList& allSources);
    /// 设置破解状态（跑包中实时更新）
    Q_INVOKABLE void setCracked(const QString& mac, const QString& password);
    /// 按 AP 批量更新破解状态（回退到 hc22000 原始行匹配）
    /// infos 为 [{line, password?, mac?, key?}, ...]（来自已破解文件键集命中，
    /// 密码允许为空——命中即判绿），优先按复合键 (MAC+ESSID)，其次按 hc22000 原始行。
    Q_INVOKABLE void applyCrackedInfos(const QVariantList& infos);
    /// 标记历史「已跑过」中已存在的 AP（转换阶段由 PipelineRunner 发回）。
    /// 入参为复合键列表：规范化MAC + '\x1F' + ESSID 文本（与 RanApListModel::allKeys
    /// / RanApExcluder::apKey 同格式），仅匹配同 MAC 且同名字的项
    Q_INVOKABLE void setSkipped(const QStringList& keys);
    /// 按「已破解文件」中的复合键 (MAC+ESSID) 集合双向同步 WIFI 行的「已破解」状态：
    /// 出现在集合中→标绿（空密码），从集合移除→恢复未破解（清密码）。
    /// 这是绿标的唯一真相源（绿标 == cracked.txt 键集）。「已破解」列表的增删实时
    /// 反馈到 WIFI 列表，与 setSkipped 正交。
    /// pwdByKey 为可选的「键→密码」映射（来自 RanApListModel::allKeyPasswords），
    /// 标绿同轮回填密码：启动恢复、手工编辑清单、拖入文件等非管线刷新不再留下
    /// 「绿标但无密码」的行；仅在 shouldBe=false 时清密码（已绿复同步不清）。
    Q_INVOKABLE void syncCrackedFromKeys(const QStringList& keys,
                                         const QVariantMap& pwdByKey = {});
    /// 获取已破解数量（不含被「已跑过」开关过滤掉的项）
    Q_INVOKABLE int crackedCount() const;
    /// 获取总条数（不含被「已跑过」开关过滤掉的项）
    int totalCount() const;
    /// 「过滤跑过的」开关：true 时过滤掉跳过的项（含已破解），false（默认）全部显示
    bool filterSkipped() const { return m_filterSkipped; }
    void setFilterSkipped(bool filter);
    /// 根据勾选的握手包列表更新 WIFI 项的启用状态
    Q_INVOKABLE void updateEnabledState(const QStringList& enabledSources);
    /// 当前启用（勾选对应的）项的 hc22000 原始行（跑包前直接写出；
    /// 受「过滤跑过的」开关影响，过滤时会排除已跳过/已破解项）
    Q_INVOKABLE QStringList enabledLines() const;
    /// 当前启用且未破解的项的 hc22000 原始行（「加入跑过」按钮用，
    /// 不受 filterSkipped 开关影响）
    Q_INVOKABLE QStringList enabledUncrackedLines() const;
    /// 当前启用且已破解的项的 hc22000 原始行（「加入已破解」按钮用，
    /// 不受 filterSkipped 开关影响）
    Q_INVOKABLE QStringList enabledCrackedLines() const;
    /// 当前启用且已破解的项 [{line: hc22000行, password: 密码}, ...]（「加入已破解」
    /// 按钮用，密码连带记录到「已破解」清单；不受 filterSkipped 开关影响）
    Q_INVOKABLE QVariantList enabledCrackedRecords() const;
    /// 按 hc22000 原始行定位已破解项，返回 {line, password}；未找到返回空 map
    Q_INVOKABLE QVariantMap crackedRecordByLine(const QString& line) const;
    /// 把所有已破解（列表中可见）的记录导出为文本文件，每行「WIFI名字\t密码」。
    /// 模型无密码（如来自「已破解文件」同步）时，依次从 crackedTxtPath（cracked.txt，
    /// 优先）与 passwordTxtPath（password.txt，兜底）两个 5 字段清单文件按复合键
    /// (MAC+ESSID) 借密码补齐；仍无密码则只写名字。零密码学计算。
    /// 返回写入条数；文件无法打开/写入失败返回 -1；无已破解记录返回 0。
    Q_INVOKABLE int exportCracked(const QString& filePath,
                                  const QString& passwordTxtPath = QString(),
                                  const QString& crackedTxtPath = QString()) const;

signals:
    void crackedCountChanged();
    void totalCountChanged();
    void filterSkippedChanged();

private:
    /// 该项是否被「过滤跑过的」开关过滤（不含 enabled）。
    /// 已破解项也算「跳过的」（必然跑过），勾选过滤时一并过滤。
    bool passesSkippedFilter(const WifiItem& item) const
    {
        return !m_filterSkipped || (!item.skipped && !item.cracked);
    }

    QVector<WifiItem> m_items;
    bool m_filterSkipped = false;
};

} // namespace wifitools