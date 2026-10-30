#pragma once
#include <QAbstractListModel>
#include <QFileInfo>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <QtQml/qqmlregistration.h>

namespace wifitools {

enum class NodeType {
    File = 0,
    Wifi = 1
};

struct WifiNode {
    QString mac;               // 路由器 MAC (十六进制)
    QString essid;             // WIFI 名称
    QString sourceFile;        // 所属抓包文件绝对路径
    QString line;              // hc22000 原始行
    QString password;          // 破解密码
    QString handshakeType;     // "PMKID" 或 "EAPOL"
    int     qualityScore = 0;  // 握手质量评分 (0~50)
    bool    enabled = true;    // 是否勾选
    bool    cracked = false;   // 是否已破解
    bool    skipped = false;   // 是否历史已跑过
    bool    duplicate = false; // 是否为次优重复项（同 MAC+ESSID）
    int     channel = 0;       // 信道（如 1, 6, 11, 36, 149 等，0 为未知）
    int     freqMhz = 0;       // 频率（MHz，如 2412, 5180 等，0 为未知）
    int     rssiDbm = 0;       // 信号强度（dBm，负数如 -45）
    bool    hasSignal = false; // 是否捕获到有效信号强度
};

struct ApSignalMeta {
    int channel = 0;
    int freqMhz = 0;
    int rssiDbm = -1000;
    bool hasSignal = false;
};

struct PacketStat {
    bool finished = false;
    bool success = false;
    int pairsWritten = 0;
    int exitCode = 0;
    int kept = -1;
    int total = -1;
};

struct FileNode {
    QString filePath;          // 抓包文件绝对路径 或 目录绝对路径
    QString fileName;          // 文件名 或 目录名（父项显示名）
    QString status;            // 转换状态（"待转换", "已转换", "无握手包", "去重「2/5」", "失败" 等）
    bool    enabled = true;    // 父级是否勾选（三态计算）
    bool    partiallyChecked = false;
    bool    expanded = true;   // 是否展开
    QVector<WifiNode> wifis;   // 该文件解析出的子 WiFi 列表
    bool    isDir = false;     // 是否为目录节点
    QStringList packetFiles;   // 包含的所有抓包文件（单文件包含自己，目录包含所有扫描出的包）
    QHash<QString, PacketStat> packetStats; // 内部各包文件的转换与去重状态追踪
};

struct VisibleRow {
    NodeType type;
    int fileIndex;
    int wifiIndex; // type == File 时为 -1
};

/// 跑包目标层级树模型（平铺映射为 QAbstractListModel，专为 QML 统一多列表格定制）
class CrackTargetTreeModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(int fileCount READ fileCount NOTIFY fileCountChanged)
    Q_PROPERTY(int allWifiCount READ allWifiCount NOTIFY allWifiCountChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY totalCountChanged)
    Q_PROPERTY(int pendingCount READ pendingCount NOTIFY pendingCountChanged)
    Q_PROPERTY(int crackedCount READ crackedCount NOTIFY crackedCountChanged)
    Q_PROPERTY(int runningCount READ runningCount NOTIFY runningCountChanged)
    Q_PROPERTY(int ranCount READ ranCount NOTIFY ranCountChanged)
    Q_PROPERTY(int skippedCount READ skippedCount NOTIFY skippedCountChanged)
    Q_PROPERTY(bool allEnabled READ allEnabled NOTIFY selectionChanged)
    Q_PROPERTY(bool filterSkipped READ filterSkipped WRITE setFilterSkipped NOTIFY filterSkippedChanged)
    Q_PROPERTY(bool hideDuplicates READ hideDuplicates WRITE setHideDuplicates NOTIFY hideDuplicatesChanged)
    Q_PROPERTY(bool hideEmpty READ hideEmpty WRITE setHideEmpty NOTIFY hideEmptyChanged)
    Q_PROPERTY(bool hideParent READ hideParent WRITE setHideParent NOTIFY hideParentChanged)
    Q_PROPERTY(bool running READ running WRITE setRunning NOTIFY runningChanged)
    Q_PROPERTY(bool loading READ loading WRITE setLoading NOTIFY loadingChanged)
    Q_PROPERTY(QString filterChip READ filterChip WRITE setFilterChip NOTIFY filterChipChanged)
    Q_PROPERTY(QString searchKeyword READ searchKeyword WRITE setSearchKeyword NOTIFY searchKeywordChanged)

public:
    enum Roles {
        NodeTypeRole = Qt::UserRole + 1,
        FilePathRole,
        FileNameRole,
        MacRole,
        MacFormattedRole,
        EssidRole,
        HandshakeTypeRole,
        QualityScoreRole,
        PasswordRole,
        StatusRole,
        StatusCodeRole, // 0=待跑, 1=正在跑, 2=已破解, 3=已跑过, 4=重复, 5=未勾选, 6=加载中
        EnabledRole,
        PartiallyCheckedRole,
        ExpandedRole,
        CrackedRole,
        SkippedRole,
        DuplicateRole,
        LineRole,
        WifiCountRole,
        DedupStatsRole,
        FileIndexRole,
        WifiIndexRole,
        IsDirRole,
        PacketCountRole,
        RssiRole,
        HasSignalRole,
        ChannelRole,
        FreqMhzRole,
        ChannelTextRole,
        RssiTextRole,
    };

    explicit CrackTargetTreeModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // ── 抓包文件与目录操作 ──
    Q_INVOKABLE QStringList addPaths(const QStringList& paths);
    Q_INVOKABLE void addFiles(const QStringList& paths);
    Q_INVOKABLE QStringList packetFilesForIndex(int fileIndex) const;
    Q_INVOKABLE void removeFile(int fileIndex);
    Q_INVOKABLE void removeAt(int visibleRow);
    Q_INVOKABLE void clear();

    // ── 折叠 / 展开 ──
    Q_INVOKABLE void setExpanded(int fileIndex, bool expanded);
    Q_INVOKABLE void toggleExpanded(int fileIndex);
    Q_INVOKABLE void collapseAll();
    Q_INVOKABLE void expandAll();

    // ── 勾选联动 ──
    Q_INVOKABLE void setFileEnabled(int fileIndex, bool enabled);
    Q_INVOKABLE void setWifiEnabled(int fileIndex, int wifiIndex, bool enabled);
    Q_INVOKABLE void setItemEnabled(int visibleRow, bool enabled);
    Q_INVOKABLE void selectAll(bool enabled);
    Q_INVOKABLE void invertSelection();
    bool allEnabled() const;

    // ── 状态更新 ──
    Q_INVOKABLE void setFileStatus(int fileIndex, const QString& status);
    Q_INVOKABLE void setFileStatusByPath(const QString& filePath, const QString& status);
    Q_INVOKABLE void setFileStatusByResult(const QString& inputFile, const QString& message,
                                          bool success, int pairsWritten, int exitCode = 0);
    Q_INVOKABLE void setFileMergeStats(const QString& filePath, int kept, int total);

    // ── WiFi 记录添加与状态同步 ──
    Q_INVOKABLE void addRecord(const QString& mac, const QString& essid,
                               const QString& sourceFile, const QString& line,
                               const QVariant& rssi = {}, int channel = 0, int freqMhz = 0);
    Q_INVOKABLE void pruneToSources(const QStringList& allSources);
    Q_INVOKABLE void applyCrackedInfos(const QVariantList& infos);
    Q_INVOKABLE void setCracked(const QString& mac, const QString& password);
    Q_INVOKABLE void syncCrackedFromKeys(const QStringList& keys,
                                         const QVariantMap& pwdByKey = {});
    Q_INVOKABLE void setSkipped(const QStringList& keys);

    // ── 跑包接口（Hashcat 消费） ──
    Q_INVOKABLE QStringList enabledFiles() const;
    Q_INVOKABLE QStringList allFiles() const;
    /// 提取待跑 hc22000 行：严格忽略所有 duplicate 次优重复项！
    /// 勾选「过滤跑过的」时一并排除已跑过/已破解项。
    Q_INVOKABLE QStringList enabledLines() const;
    Q_INVOKABLE QStringList enabledUncrackedLines() const;
    Q_INVOKABLE QStringList enabledCrackedLines() const;
    Q_INVOKABLE QVariantList enabledCrackedRecords() const;
    Q_INVOKABLE QVariantMap crackedRecordByLine(const QString& line) const;
    Q_INVOKABLE int exportCracked(const QString& filePath,
                                  const QString& passwordTxtPath = QString(),
                                  const QString& crackedTxtPath = QString()) const;

    /// 复制文本到系统剪贴板
    Q_INVOKABLE void copyToClipboard(const QString& text) const;

    // ── 运行态与汇总 ──
    Q_INVOKABLE int runningTargetCount() const;
    /// 启动时待跑的目标清单（格式："WIFI名 (MAC)"），供日志首行打印
    Q_INVOKABLE QStringList activeTargetSummaries() const;

    // ── 属性读写 ──
    int fileCount() const { return m_files.size(); }
    int allWifiCount() const;
    int totalCount() const;
    int pendingCount() const;
    int crackedCount() const;
    int runningCount() const;
    int ranCount() const;
    int skippedCount() const;

    bool filterSkipped() const { return m_filterSkipped; }
    void setFilterSkipped(bool filter);

    bool hideDuplicates() const { return m_hideDuplicates; }
    void setHideDuplicates(bool hide);

    bool hideEmpty() const { return m_hideEmpty; }
    void setHideEmpty(bool hide);

    bool hideParent() const { return m_hideParent; }
    void setHideParent(bool hide);

    bool running() const { return m_running; }
    void setRunning(bool r);

    bool loading() const { return m_loading; }
    void setLoading(bool l);

    QString filterChip() const { return m_filterChip; }
    void setFilterChip(const QString& chip);

    QString searchKeyword() const { return m_searchKeyword; }
    void setSearchKeyword(const QString& keyword);

    // ── 重复项重新评定 ──
    void recalculateDuplicates();

    // 规范化 MAC 格式化
    static QString formatMac(QString mac);
    static QString normalizeMac(QString mac);

signals:
    void fileCountChanged();
    void allWifiCountChanged();
    void totalCountChanged();
    void pendingCountChanged();
    void crackedCountChanged();
    void runningCountChanged();
    void ranCountChanged();
    void skippedCountChanged();
    void selectionChanged();
    void filterSkippedChanged();
    void hideDuplicatesChanged();
    void hideEmptyChanged();
    void hideParentChanged();
    void runningChanged();
    void loadingChanged();
    void filterChipChanged();
    void searchKeywordChanged();

private:
    void rebuildVisibleRows();
    void updateFileCascade(int fileIndex);
    bool passesFilterChip(const WifiNode& wifi) const;
    bool passesSearch(const WifiNode& wifi, const FileNode& file) const;
    int findFileIndex(const QString& filePath) const;

    QVector<FileNode> m_files;
    QVector<VisibleRow> m_visibleRows;

    bool m_filterSkipped = true;
    bool m_hideDuplicates = true;
    bool m_hideEmpty = true;
    bool m_hideParent = false;
    bool m_running = false;
    bool m_loading = false;
    QString m_filterChip = QStringLiteral("all"); // "all", "pending", "running", "cracked", "ran", "skipped"
    QString m_searchKeyword;

    mutable QHash<QString, QHash<QString, ApSignalMeta>> m_pcapMetaCache;
};

} // namespace wifitools
