#pragma once
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace wifitools {

/// 应用配置（对应 config/app_config.json）
/// QObject 以便 QML 属性绑定
class AppConfig : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString workDir READ workDir WRITE setWorkDir NOTIFY workDirChanged)
    Q_PROPERTY(QString convertOutput READ convertOutput WRITE setConvertOutput NOTIFY convertOutputChanged)
    Q_PROPERTY(QString hashcatTool READ hashcatTool WRITE setHashcatTool NOTIFY hashcatToolChanged)
    Q_PROPERTY(QString hcxTool READ hcxTool WRITE setHcxTool NOTIFY hcxToolChanged)
    Q_PROPERTY(QString dictListFile READ dictListFile WRITE setDictListFile NOTIFY dictListFileChanged)
    Q_PROPERTY(QString potfilePath READ potfilePath WRITE setPotfilePath NOTIFY potfilePathChanged)
    // 「跑过文件」：用户手动维护的已跑 AP 清单（hc22000 记录行）
    Q_PROPERTY(QString historyFile READ historyFile WRITE setHistoryFile NOTIFY historyFileChanged)
    // 「已破解文件」：已破解 AP 导出（5 字段清单格式 cracked.txt，自带 MAC+ESSID+密码）
    Q_PROPERTY(QString crackedFile READ crackedFile WRITE setCrackedFile NOTIFY crackedFileChanged)
    Q_PROPERTY(QString outFile READ outFile WRITE setOutFile NOTIFY outFileChanged)
    // 在线猜密码派生路径（跟随 workDir，不进 save/load JSON）：已存密码 + 已试记录
    Q_PROPERTY(QString onlinePasswordFile READ onlinePasswordFile WRITE setOnlinePasswordFile NOTIFY onlinePasswordFileChanged)
    Q_PROPERTY(QString onlineAttemptedFile READ onlineAttemptedFile WRITE setOnlineAttemptedFile NOTIFY onlineAttemptedFileChanged)
    Q_PROPERTY(QString onlineProgressFile READ onlineProgressFile WRITE setOnlineProgressFile NOTIFY onlineProgressFileChanged)
    // 在线猜密码「已猜中」结果文件（独立于跑包 cracked.txt；5 列 Tab 文本）
    Q_PROPERTY(QString onlineResultFile READ onlineResultFile WRITE setOnlineResultFile NOTIFY onlineResultFileChanged)
    Q_PROPERTY(QVariantList dictionaryEntries READ dictionaryEntries WRITE setDictionaryEntries NOTIFY dictionaryEntriesChanged)
    // 在线猜密码页字典列表（独立实例，持久化，启动恢复；与跑包页 dictionaryEntries 互不干扰）
    Q_PROPERTY(QVariantList onlineDictionaryEntries READ onlineDictionaryEntries WRITE setOnlineDictionaryEntries NOTIFY onlineDictionaryEntriesChanged)
    // WIFI 列表「过滤跑过的」开关（持久化，启动恢复）
    Q_PROPERTY(bool filterSkipped READ filterSkipped WRITE setFilterSkipped NOTIFY filterSkippedChanged)
    // 跑包目标表格「隐藏父项」开关（持久化，启动恢复，默认 true）
    Q_PROPERTY(bool hideParent READ hideParent WRITE setHideParent NOTIFY hideParentChanged)
    // 跑包目标表格「隐藏空包」开关（持久化，启动恢复，默认 true）
    Q_PROPERTY(bool hideEmpty READ hideEmpty WRITE setHideEmpty NOTIFY hideEmptyChanged)
    // 跑包目标表格「隐藏重复项」开关（持久化，启动恢复，默认 true）
    Q_PROPERTY(bool hideDuplicates READ hideDuplicates WRITE setHideDuplicates NOTIFY hideDuplicatesChanged)
    // 跑包结束后自动把已破解 AP 追加到 跑过文件 / 已破解文件
    Q_PROPERTY(bool autoAppendRan READ autoAppendRan WRITE setAutoAppendRan NOTIFY autoAppendRanChanged)
    Q_PROPERTY(bool autoExportCracked READ autoExportCracked WRITE setAutoExportCracked NOTIFY autoExportCrackedChanged)
    Q_PROPERTY(int themeMode READ themeMode WRITE setThemeMode NOTIFY themeModeChanged)
    // 主题强调色: 0=经典紫, 1=极光蓝, 2=翡翠绿, 3=活力橙, 4=胭脂红, 5=极客青, 6=琥珀金
    Q_PROPERTY(int themeColor READ themeColor WRITE setThemeColor NOTIFY themeColorChanged)
    // 字体大小增量: -2 ~ +3 (0 为标准)
    Q_PROPERTY(int fontSizeDelta READ fontSizeDelta WRITE setFontSizeDelta NOTIFY fontSizeDeltaChanged)
    // 界面整体缩放百分比: 0.75 ~ 2.0 (1.0 为 100%)
    Q_PROPERTY(double uiScale READ uiScale WRITE setUiScale NOTIFY uiScaleChanged)
    // 窗口边框是否使用主题强调色（默认 true）
    Q_PROPERTY(bool useAccentBorder READ useAccentBorder WRITE setUseAccentBorder NOTIFY useAccentBorderChanged)
    // 系统显示缩放与文本大小
    Q_PROPERTY(double systemUiScale READ systemUiScale CONSTANT)
    Q_PROPERTY(bool hasSystemUiScale READ hasSystemUiScale CONSTANT)
    Q_PROPERTY(int systemFontSizeDelta READ systemFontSizeDelta CONSTANT)
    Q_PROPERTY(bool hasSystemFontSizeDelta READ hasSystemFontSizeDelta CONSTANT)
    Q_PROPERTY(int systemTextScalePercent READ systemTextScalePercent CONSTANT)
    // 左侧版块导航折叠状态（持久化，启动恢复）：true=仅图标轨
    Q_PROPERTY(bool sideRailCollapsed READ sideRailCollapsed WRITE setSideRailCollapsed NOTIFY sideRailCollapsedChanged)
    // 参数面板 hashcat 参数（HashcatConfigModel 快照，启动恢复 + 运行注入）
    Q_PROPERTY(QVariantMap hashcatParams READ hashcatParams WRITE setHashcatParams NOTIFY hashcatParamsChanged)
    // 各文件对话框记住的上次目录（key → file:// URL），避免每次打开都要重新导航
    Q_PROPERTY(QVariantMap lastDialogDirs READ lastDialogDirs WRITE setLastDialogDirs NOTIFY lastDialogDirsChanged)
    // 定时休息与完成后操作配置（持久化，启动恢复）
    Q_PROPERTY(bool restTimerEnabled READ restTimerEnabled WRITE setRestTimerEnabled NOTIFY restTimerEnabledChanged)
    Q_PROPERTY(int restWorkMinutes READ restWorkMinutes WRITE setRestWorkMinutes NOTIFY restWorkMinutesChanged)
    Q_PROPERTY(int restRestMinutes READ restRestMinutes WRITE setRestRestMinutes NOTIFY restRestMinutesChanged)
    Q_PROPERTY(int postCrackAction READ postCrackAction WRITE setPostCrackAction NOTIFY postCrackActionChanged)
    // 字典工具参数（去重/过滤/合并/拆分选项、输出目录、autoToUtf8等）
    Q_PROPERTY(QVariantMap dictToolParams READ dictToolParams WRITE setDictToolParams NOTIFY dictToolParamsChanged)
    // 握手包工具参数（转换/过滤选项与输出目录）
    Q_PROPERTY(QVariantMap packetToolParams READ packetToolParams WRITE setPacketToolParams NOTIFY packetToolParamsChanged)
    // 在线猜密码高级参数（超时/重试等）
    Q_PROPERTY(QVariantMap onlineGuessParams READ onlineGuessParams WRITE setOnlineGuessParams NOTIFY onlineGuessParamsChanged)

public:
    explicit AppConfig(QObject* parent = nullptr);

    QString workDir() const { return m_workDir; }
    void setWorkDir(const QString& v);
    QString convertOutput() const { return m_convertOutput; }
    void setConvertOutput(const QString& v);
    QString hashcatTool() const { return m_hashcatTool; }
    void setHashcatTool(const QString& v);
    QString hcxTool() const { return m_hcxTool; }
    void setHcxTool(const QString& v);
    QString dictListFile() const { return m_dictListFile; }
    void setDictListFile(const QString& v);
    QString potfilePath() const { return m_potfilePath; }
    void setPotfilePath(const QString& v);
    QString historyFile() const { return m_historyFile; }
    void setHistoryFile(const QString& v);
    QString crackedFile() const { return m_crackedFile; }
    void setCrackedFile(const QString& v);
    QString outFile() const { return m_outFile; }
    void setOutFile(const QString& v);
    QString onlinePasswordFile() const { return m_onlinePasswordFile; }
    void setOnlinePasswordFile(const QString& v);
    QString onlineAttemptedFile() const { return m_onlineAttemptedFile; }
    void setOnlineAttemptedFile(const QString& v);
    QString onlineProgressFile() const { return m_onlineProgressFile; }
    void setOnlineProgressFile(const QString& v);
    QString onlineResultFile() const { return m_onlineResultFile; }
    void setOnlineResultFile(const QString& v);
    QVariantList dictionaryEntries() const { return m_dictionaryEntries; }
    void setDictionaryEntries(const QVariantList& v);
    QVariantList onlineDictionaryEntries() const { return m_onlineDictionaryEntries; }
    void setOnlineDictionaryEntries(const QVariantList& v);
    bool filterSkipped() const { return m_filterSkipped; }
    void setFilterSkipped(bool v);
    bool hideParent() const { return m_hideParent; }
    void setHideParent(bool v);
    bool hideEmpty() const { return m_hideEmpty; }
    void setHideEmpty(bool v);
    bool hideDuplicates() const { return m_hideDuplicates; }
    void setHideDuplicates(bool v);
    bool autoAppendRan() const { return m_autoAppendRan; }
    void setAutoAppendRan(bool v);
    bool autoExportCracked() const { return m_autoExportCracked; }
    void setAutoExportCracked(bool v);
    /// 主题模式: 0=跟随系统, 1=亮色, 2=暗色
    int themeMode() const { return m_themeMode; }
    void setThemeMode(int v);
    /// 主题强调色: 0=经典紫, 1=极光蓝, 2=翡翠绿, 3=活力橙, 4=胭脂红, 5=极客青, 6=琥珀金
    int themeColor() const { return m_themeColor; }
    void setThemeColor(int v);
    /// 字体大小增量: -2 ~ +3 (0 为标准)
    int fontSizeDelta() const { return m_fontSizeDelta; }
    void setFontSizeDelta(int v);
    /// 界面整体缩放百分比: 0.75 ~ 2.0 (1.0 为 100%)
    double uiScale() const { return m_uiScale; }
    void setUiScale(double v);
    bool useAccentBorder() const { return m_useAccentBorder; }
    void setUseAccentBorder(bool v);
    double systemUiScale() const { return m_systemUiScale; }
    bool hasSystemUiScale() const { return m_hasSystemUiScale; }
    int systemFontSizeDelta() const { return m_systemFontSizeDelta; }
    bool hasSystemFontSizeDelta() const { return m_hasSystemFontSizeDelta; }
    int systemTextScalePercent() const { return m_systemTextScalePercent; }
    Q_INVOKABLE void applySystemUiScale();
    Q_INVOKABLE void applySystemFontSizeDelta();
    Q_INVOKABLE void applySystemDisplaySettings();
    bool sideRailCollapsed() const { return m_sideRailCollapsed; }
    void setSideRailCollapsed(bool v);
    QVariantMap hashcatParams() const { return m_hashcatParams; }
    void setHashcatParams(const QVariantMap& v);
    QVariantMap lastDialogDirs() const { return m_lastDialogDirs; }
    void setLastDialogDirs(const QVariantMap& v);
    /// 某个对话框记住的上次目录（file:// URL，可能为空）
    Q_INVOKABLE QString lastDialogDir(const QString& key) const;
    /// 记录某对话框的上次目录（file:// URL；空串表示清除）
    Q_INVOKABLE void setLastDialogDir(const QString& key, const QString& url);

    bool restTimerEnabled() const { return m_restTimerEnabled; }
    void setRestTimerEnabled(bool v);
    int restWorkMinutes() const { return m_restWorkMinutes; }
    void setRestWorkMinutes(int v);
    int restRestMinutes() const { return m_restRestMinutes; }
    void setRestRestMinutes(int v);
    int postCrackAction() const { return m_postCrackAction; }
    void setPostCrackAction(int v);

    QVariantMap dictToolParams() const { return m_dictToolParams; }
    void setDictToolParams(const QVariantMap& v);
    QVariantMap packetToolParams() const { return m_packetToolParams; }
    void setPacketToolParams(const QVariantMap& v);
    QVariantMap onlineGuessParams() const { return m_onlineGuessParams; }
    void setOnlineGuessParams(const QVariantMap& v);

    /// 用默认值填充（工作目录 = 我的文档/WifiCracker，避开 OneDrive 重定向）
    Q_INVOKABLE void resetDefaults();
    /// 默认工作目录（Documents/WifiCracker）
    Q_INVOKABLE QString defaultWorkDir() const;

    /// 确保输出目录（outFile 所在目录）存在，返回目录路径
    Q_INVOKABLE QString ensureOutputDir() const;

    /// 输出目录（outFile 所在目录 = 工作目录/输出）
    Q_INVOKABLE QString outputDir() const;

    /// 从 JSON 文件加载；文件不存在时保留默认值
    Q_INVOKABLE bool load(const QString& jsonFile);
    /// 保存到 JSON 文件（UTF-8，无 BOM）
    Q_INVOKABLE bool save(const QString& jsonFile) const;
    /// 保存到默认配置路径（config/app_config.json）
    Q_INVOKABLE bool saveDefault() const;
    /// 把 file:// URL（如 QML FileDialog.selectedFile）转为本地路径
    /// 将 URL 或本地路径规范化（去掉 file:// 前缀并转为标准正斜杠）
    Q_INVOKABLE QString fromFileUrl(const QString& url) const;
    /// 将 URL 或路径转为本地目录路径：若指向文件则返回其所在目录，若指向目录则返回自身
    Q_INVOKABLE QString dirFromUrl(const QString& url) const;
    /// 获取 URL 或路径的文件名（不含目录）
    Q_INVOKABLE QString fileNameFromUrl(const QString& url) const;
    /// 判断 URL 或路径是否为现有文件
    Q_INVOKABLE bool isFileUrl(const QString& url) const;
    /// 在资源管理器中打开文件位置（文件存在则定位选中，不存在则打开所在目录）
    Q_INVOKABLE void openFileLocation(const QString& filePath) const;
    /// 判断文件或目录是否存在
    Q_INVOKABLE bool exists(const QString& path) const;
    /// 复制文本到系统剪贴板（QML 便捷方法）
    Q_INVOKABLE void copyToClipboard(const QString& text) const;
    /// 获取程序内置字典文件路径列表（扫描 defaults/ 目录）
    Q_INVOKABLE QStringList defaultDictionaryPaths() const;
    static QStringList resolveDefaultDictionaryPaths();

signals:
    void workDirChanged();
    void convertOutputChanged();
    void hashcatToolChanged();
    void hcxToolChanged();
    void dictListFileChanged();
    void potfilePathChanged();
    void historyFileChanged();
    void crackedFileChanged();
    void outFileChanged();
    void onlinePasswordFileChanged();
    void onlineAttemptedFileChanged();
    void onlineProgressFileChanged();
    void onlineResultFileChanged();
    void dictionaryEntriesChanged();
    void onlineDictionaryEntriesChanged();
    void filterSkippedChanged();
    void hideParentChanged();
    void hideEmptyChanged();
    void hideDuplicatesChanged();
    void autoAppendRanChanged();
    void autoExportCrackedChanged();
    void themeModeChanged();
    void themeColorChanged();
    void fontSizeDeltaChanged();
    void uiScaleChanged();
    void useAccentBorderChanged();
    void sideRailCollapsedChanged();
    void hashcatParamsChanged();
    void lastDialogDirsChanged();
    void restTimerEnabledChanged();
    void restWorkMinutesChanged();
    void restRestMinutesChanged();
    void postCrackActionChanged();
    void dictToolParamsChanged();
    void packetToolParamsChanged();
    void onlineGuessParamsChanged();

private:
    /// 按当前 m_workDir 重算全部派生路径（转换/输出/跑过/字典列表）
    void deriveChildPaths();

private:
    QString m_workDir;
    QString m_convertOutput;
    QString m_hashcatTool;
    QString m_hcxTool;
    QString m_dictListFile;
    QString m_potfilePath;
    QString m_historyFile;
    QString m_crackedFile;
    QString m_outFile;
    QString m_onlinePasswordFile;
    QString m_onlineAttemptedFile;
    QString m_onlineProgressFile;
    QString m_onlineResultFile;
    QVariantList m_dictionaryEntries;
    QVariantList m_onlineDictionaryEntries;
    bool m_filterSkipped = true;
    bool m_hideParent = true;
    bool m_hideEmpty = true;
    bool m_hideDuplicates = true;
    bool m_autoAppendRan = false;
    bool m_autoExportCracked = true;
    int m_themeMode = 0; // 0=跟随系统, 1=亮色, 2=暗色
    int m_themeColor = 0; // 0=经典紫, 1=极光蓝, 2=翡翠绿, 3=活力橙, 4=胭脂红, 5=极客青, 6=琥珀金
    int m_fontSizeDelta = 0; // -2 ~ +3 (0 为标准)
    double m_uiScale = 1.0; // 0.75 ~ 2.0 (1.0 为 100%)
    bool m_useAccentBorder = true; // 窗口边框是否使用主题强调色
    bool m_sideRailCollapsed = true; // 默认折叠：侧栏只留图标轨，把横向空间让给内容
    QVariantMap m_hashcatParams;
    QVariantMap m_lastDialogDirs;
    bool m_restTimerEnabled = false;
    int m_restWorkMinutes = 30;
    int m_restRestMinutes = 5;
    int m_postCrackAction = 0; // 0=无操作, 1=睡眠, 2=休眠, 3=关机
    QVariantMap m_dictToolParams;
    QVariantMap m_packetToolParams;
    bool m_hasSystemUiScale = false;
    double m_systemUiScale = 1.0;
    bool m_hasSystemFontSizeDelta = false;
    int m_systemFontSizeDelta = 0;
    int m_systemTextScalePercent = 100;
    QVariantMap m_onlineGuessParams;
};


} // namespace wifitools