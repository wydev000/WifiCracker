#include "AppConfig.h"
#include "src/utils/SystemDisplayUtils.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QUrl>

#include <filesystem>

namespace wifitools {

namespace {
/// 默认文档目录：Documents 被 OneDrive 重定向时退回用户目录下物理 Documents
QString defaultDocumentsDir()
{
    const QString docs =
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (docs.contains(QStringLiteral("OneDrive"), Qt::CaseInsensitive))
        return QStandardPaths::writableLocation(QStandardPaths::HomeLocation) +
               QStringLiteral("/Documents");
    return docs;
}

/// app_config.json 结构版本
/// v2：hashcatParams 默认值迁移（blockSize 1024→32、statusTimer 3→10）
constexpr int kSchemaVersion = 2;

/// v1 → v2 迁移：把"旧默认值"换成新默认值。
/// 只替换与旧默认值**完全相等**的值，用户自己设成别的值一律不动。
/// （旧默认 blockSize=1024 会让 hashcat 开跑前先建 1GB 缓存，2GB 字典跑 100s 仍未开跑）
QVariantMap migrateHashcatParams(QVariantMap params)
{
    if (params.value(QStringLiteral("blockSize")).toInt() == 1024)
        params[QStringLiteral("blockSize")] = 32;
    if (params.value(QStringLiteral("statusTimer")).toInt() == 3)
        params[QStringLiteral("statusTimer")] = 10;
    return params;
}
}

AppConfig::AppConfig(QObject* parent)
    : QObject(parent)
{
    const auto displayInfo = SystemDisplayUtils::detectSystemDisplay();
    m_hasSystemUiScale = displayInfo.hasUiScale;
    m_systemUiScale = displayInfo.uiScale;
    m_hasSystemFontSizeDelta = displayInfo.hasTextScale;
    m_systemFontSizeDelta = displayInfo.fontSizeDelta;
    m_systemTextScalePercent = displayInfo.textScalePercent;

    resetDefaults();
}

void AppConfig::setWorkDir(const QString& v)
{
    const QString cleaned =
        QDir::cleanPath(QDir::fromNativeSeparators(v.trimmed()));
    if (m_workDir == cleaned)
        return;
    m_workDir = cleaned;
    emit workDirChanged();
    // 工作目录变化时派生路径自动跟随（转换/输出/跑过/字典列表）
    deriveChildPaths();
}

void AppConfig::deriveChildPaths()
{
    setConvertOutput(m_workDir + QStringLiteral("/转换/HB.hc22000"));
    setDictListFile(m_workDir + QStringLiteral("/字典列表.txt"));
    setPotfilePath(m_workDir + QStringLiteral("/输出/hashcat.potfile"));
    setHistoryFile(m_workDir + QStringLiteral("/跑过的/ran.hc22000"));
    // 已破解文件从 hc22000 9 字段改为 password.txt 同款 5 字段清单格式（cracked.txt）
    setCrackedFile(m_workDir + QStringLiteral("/跑过的/cracked.txt"));
    setOutFile(m_workDir + QStringLiteral("/输出/password.txt"));
    // 在线猜密码独立数据目录：与跑包侧零共享（不读写 跑过的/cracked.txt、potfile、ran.hc22000）。
    // 旧版路径只保留作一次性迁移来源。
    setOnlinePasswordFile(m_workDir + QStringLiteral("/跑过的/online_passwords.json"));
    setOnlineAttemptedFile(m_workDir + QStringLiteral("/跑过的/online_attempted.json"));
    setOnlineProgressFile(m_workDir + QStringLiteral("/在线猜密码/进度.json"));
    setOnlineResultFile(m_workDir + QStringLiteral("/在线猜密码/已猜中.txt"));
}

QString AppConfig::ensureOutputDir() const
{
    // outFile 形如 "工作目录/输出/password.txt"，取其目录部分
    const QFileInfo info(m_outFile);
    const QString dir = info.absolutePath();
    QDir().mkpath(dir);
    return dir;
}

QString AppConfig::outputDir() const
{
    const QFileInfo info(m_outFile);
    return info.absolutePath();
}

void AppConfig::setConvertOutput(const QString& v)
{
    if (m_convertOutput == v)
        return;
    m_convertOutput = v;
    emit convertOutputChanged();
}

void AppConfig::setHashcatTool(const QString& v)
{
    if (m_hashcatTool == v)
        return;
    m_hashcatTool = v;
    emit hashcatToolChanged();
}

void AppConfig::setHcxTool(const QString& v)
{
    if (m_hcxTool == v)
        return;
    m_hcxTool = v;
    emit hcxToolChanged();
}

void AppConfig::setDictListFile(const QString& v)
{
    if (m_dictListFile == v)
        return;
    m_dictListFile = v;
    emit dictListFileChanged();
}

void AppConfig::setPotfilePath(const QString& v)
{
    if (m_potfilePath == v)
        return;
    m_potfilePath = v;
    emit potfilePathChanged();
}

void AppConfig::setHistoryFile(const QString& v)
{
    if (m_historyFile == v)
        return;
    m_historyFile = v;
    emit historyFileChanged();
}

void AppConfig::setCrackedFile(const QString& v)
{
    if (m_crackedFile == v)
        return;
    m_crackedFile = v;
    emit crackedFileChanged();
}

void AppConfig::setOutFile(const QString& v)
{
    if (m_outFile == v)
        return;
    m_outFile = v;
    emit outFileChanged();
}

void AppConfig::setOnlinePasswordFile(const QString& v)
{
    if (m_onlinePasswordFile == v)
        return;
    m_onlinePasswordFile = v;
    emit onlinePasswordFileChanged();
}

void AppConfig::setOnlineAttemptedFile(const QString& v)
{
    if (m_onlineAttemptedFile == v)
        return;
    m_onlineAttemptedFile = v;
    emit onlineAttemptedFileChanged();
}

void AppConfig::setOnlineProgressFile(const QString& v)
{
    if (m_onlineProgressFile == v)
        return;
    m_onlineProgressFile = v;
    emit onlineProgressFileChanged();
}

void AppConfig::setOnlineResultFile(const QString& v)
{
    if (m_onlineResultFile == v)
        return;
    m_onlineResultFile = v;
    emit onlineResultFileChanged();
}

void AppConfig::setDictionaryEntries(const QVariantList& v)
{
    if (m_dictionaryEntries == v)
        return;
    m_dictionaryEntries = v;
    emit dictionaryEntriesChanged();
}

void AppConfig::setOnlineDictionaryEntries(const QVariantList& v)
{
    if (m_onlineDictionaryEntries == v)
        return;
    m_onlineDictionaryEntries = v;
    emit onlineDictionaryEntriesChanged();
}

void AppConfig::setFilterSkipped(bool v)
{
    if (m_filterSkipped == v)
        return;
    m_filterSkipped = v;
    emit filterSkippedChanged();
}

void AppConfig::setHideParent(bool v)
{
    if (m_hideParent == v)
        return;
    m_hideParent = v;
    emit hideParentChanged();
}

void AppConfig::setHideEmpty(bool v)
{
    if (m_hideEmpty == v)
        return;
    m_hideEmpty = v;
    emit hideEmptyChanged();
}

void AppConfig::setHideDuplicates(bool v)
{
    if (m_hideDuplicates == v)
        return;
    m_hideDuplicates = v;
    emit hideDuplicatesChanged();
}

void AppConfig::setAutoAppendRan(bool v)
{
    if (m_autoAppendRan == v)
        return;
    m_autoAppendRan = v;
    emit autoAppendRanChanged();
}

void AppConfig::setAutoExportCracked(bool v)
{
    if (m_autoExportCracked == v)
        return;
    m_autoExportCracked = v;
    emit autoExportCrackedChanged();
}

void AppConfig::setThemeMode(int v)
{
    if (m_themeMode == v)
        return;
    m_themeMode = v;
    emit themeModeChanged();
}

void AppConfig::setThemeColor(int v)
{
    if (m_themeColor == v)
        return;
    m_themeColor = v;
    emit themeColorChanged();
}

void AppConfig::setFontSizeDelta(int v)
{
    if (m_fontSizeDelta == v)
        return;
    m_fontSizeDelta = v;
    emit fontSizeDeltaChanged();
}

void AppConfig::setUiScale(double v)
{
    if (qFuzzyCompare(m_uiScale, v))
        return;
    m_uiScale = v;
    emit uiScaleChanged();
}

void AppConfig::setUseAccentBorder(bool v)
{
    if (m_useAccentBorder == v)
        return;
    m_useAccentBorder = v;
    emit useAccentBorderChanged();
}

void AppConfig::applySystemUiScale()
{
    if (m_hasSystemUiScale) {
        setUiScale(m_systemUiScale);
    }
}

void AppConfig::applySystemFontSizeDelta()
{
    if (m_hasSystemFontSizeDelta) {
        setFontSizeDelta(m_systemFontSizeDelta);
    }
}

void AppConfig::applySystemDisplaySettings()
{
    if (m_hasSystemUiScale) {
        setUiScale(m_systemUiScale);
    }
    if (m_hasSystemFontSizeDelta) {
        setFontSizeDelta(m_systemFontSizeDelta);
    }
}

void AppConfig::setSideRailCollapsed(bool v)
{
    if (m_sideRailCollapsed == v)
        return;
    m_sideRailCollapsed = v;
    emit sideRailCollapsedChanged();
}

void AppConfig::setHashcatParams(const QVariantMap& v)
{
    if (m_hashcatParams == v)
        return;
    m_hashcatParams = v;
    emit hashcatParamsChanged();
}

void AppConfig::setLastDialogDirs(const QVariantMap& v)
{
    if (m_lastDialogDirs == v)
        return;
    m_lastDialogDirs = v;
    emit lastDialogDirsChanged();
}

QString AppConfig::lastDialogDir(const QString& key) const
{
    return m_lastDialogDirs.value(key).toString();
}

void AppConfig::setLastDialogDir(const QString& key, const QString& url)
{
    const bool had = m_lastDialogDirs.contains(key);
    const bool changed =
        (!url.isEmpty() && (!had || m_lastDialogDirs.value(key).toString() != url)) ||
        (url.isEmpty() && had);
    if (!changed)
        return;
    if (url.isEmpty())
        m_lastDialogDirs.remove(key);
    else
        m_lastDialogDirs[key] = url;
    emit lastDialogDirsChanged();
}

void AppConfig::setRestTimerEnabled(bool v)
{
    if (m_restTimerEnabled == v)
        return;
    m_restTimerEnabled = v;
    emit restTimerEnabledChanged();
}

void AppConfig::setRestWorkMinutes(int v)
{
    if (m_restWorkMinutes == v)
        return;
    m_restWorkMinutes = v;
    emit restWorkMinutesChanged();
}

void AppConfig::setRestRestMinutes(int v)
{
    if (m_restRestMinutes == v)
        return;
    m_restRestMinutes = v;
    emit restRestMinutesChanged();
}

void AppConfig::setPostCrackAction(int v)
{
    if (m_postCrackAction == v)
        return;
    m_postCrackAction = v;
    emit postCrackActionChanged();
}

void AppConfig::setDictToolParams(const QVariantMap& v)
{
    if (m_dictToolParams == v)
        return;
    m_dictToolParams = v;
    emit dictToolParamsChanged();
}

void AppConfig::setPacketToolParams(const QVariantMap& v)
{
    if (m_packetToolParams == v)
        return;
    m_packetToolParams = v;
    emit packetToolParamsChanged();
}

void AppConfig::setOnlineGuessParams(const QVariantMap& v)
{
    if (m_onlineGuessParams == v)
        return;
    m_onlineGuessParams = v;
    emit onlineGuessParamsChanged();
}

void AppConfig::resetDefaults()
{
    // 工作目录 = 我的文档/WifiCracker（setWorkDir 内部自动联动派生路径）
    setWorkDir(defaultDocumentsDir() + QStringLiteral("/WifiCracker"));
    setFilterSkipped(true);
    setHideParent(true);
    setHideEmpty(true);
    setHideDuplicates(true);
    setAutoAppendRan(false);
    setAutoExportCracked(true);
    setThemeMode(0);
    setThemeColor(0);
    setFontSizeDelta(0);
    setUiScale(1.0);
    setUseAccentBorder(true);
    setRestTimerEnabled(false);
    setRestWorkMinutes(30);
    setRestRestMinutes(5);
    setPostCrackAction(0);
    setDictToolParams({});
    setPacketToolParams({});
    setOnlineGuessParams({});

    // 外部工具默认路径（相对程序目录）
    const QString appDir = QCoreApplication::applicationDirPath();
    setHashcatTool(appDir + QStringLiteral("/tools/hashcat/hashcat.exe"));
    setHcxTool(appDir + QStringLiteral("/tools/MSYS2/hcxtools/hcxpcapngtool.exe"));

    // 默认字典：若 defaults 目录下存在内置字典，作为默认字典条目
    const QStringList defDicts = resolveDefaultDictionaryPaths();
    if (!defDicts.isEmpty()) {
        QVariantList entries;
        for (const auto& p : defDicts) {
            QVariantMap entry;
            entry[QStringLiteral("path")] = p;
            entry[QStringLiteral("enabled")] = true;
            entries.append(entry);
        }
        setDictionaryEntries(entries);
        setOnlineDictionaryEntries(entries);
    } else {
        setDictionaryEntries({});
        setOnlineDictionaryEntries({});
    }
}

QStringList AppConfig::resolveDefaultDictionaryPaths()
{
    QStringList paths;
    const QString appDir = QCoreApplication::applicationDirPath();

    // 优先：appDir/defaults/ 目录
    QDir defaultsDir(appDir + QStringLiteral("/defaults"));
    if (!defaultsDir.exists()) {
#if defined(WIFICRACKER_SOURCE_DIR)
        defaultsDir.setPath(QStringLiteral(WIFICRACKER_SOURCE_DIR) + QStringLiteral("/defaults"));
#endif
    }

    if (defaultsDir.exists()) {
        const auto files = defaultsDir.entryInfoList(QDir::Files | QDir::Readable, QDir::Name);
        for (const auto& fi : files) {
            paths.append(QDir::toNativeSeparators(fi.absoluteFilePath()));
        }
    }

    // 兼容可能遗留放置在程序根目录的 内置常用密码.txt
    const QString rootDict = QDir::toNativeSeparators(appDir + QStringLiteral("/内置常用密码.txt"));
    if (paths.isEmpty() && QFile::exists(rootDict)) {
        paths.append(rootDict);
    }
    return paths;
}

QStringList AppConfig::defaultDictionaryPaths() const
{
    return resolveDefaultDictionaryPaths();
}


QString AppConfig::defaultWorkDir() const
{
    return defaultDocumentsDir() + QStringLiteral("/WifiCracker");
}

bool AppConfig::load(const QString& jsonFile)
{
    QFile file(jsonFile);
    if (!file.open(QIODevice::ReadOnly))
        return false;

    const QByteArray data = file.readAll();
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return false;

    const QJsonObject obj = doc.object();
    // 路径只存工作目录；其余（转换/输出/跑过/字典列表/工具路径）均由工作目录
    // 或程序目录动态派生，不写入配置
    if (obj.contains(QStringLiteral("workDir")))
        setWorkDir(obj[QStringLiteral("workDir")].toString());
    if (obj.contains(QStringLiteral("filterSkipped")))
        setFilterSkipped(obj[QStringLiteral("filterSkipped")].toBool(true));
    if (obj.contains(QStringLiteral("hideParent")))
        setHideParent(obj[QStringLiteral("hideParent")].toBool(true));
    if (obj.contains(QStringLiteral("hideEmpty")))
        setHideEmpty(obj[QStringLiteral("hideEmpty")].toBool(true));
    if (obj.contains(QStringLiteral("hideDuplicates")))
        setHideDuplicates(obj[QStringLiteral("hideDuplicates")].toBool(true));
    if (obj.contains(QStringLiteral("autoAppendRan")))
        setAutoAppendRan(obj[QStringLiteral("autoAppendRan")].toBool(true));
    if (obj.contains(QStringLiteral("autoExportCracked")))
        setAutoExportCracked(obj[QStringLiteral("autoExportCracked")].toBool(true));
    if (obj.contains(QStringLiteral("themeMode")))
        setThemeMode(obj[QStringLiteral("themeMode")].toInt(0));
    if (obj.contains(QStringLiteral("themeColor")))
        setThemeColor(obj[QStringLiteral("themeColor")].toInt(0));
    if (obj.contains(QStringLiteral("fontSizeDelta")))
        setFontSizeDelta(obj[QStringLiteral("fontSizeDelta")].toInt(0));
    if (obj.contains(QStringLiteral("uiScale")))
        setUiScale(obj[QStringLiteral("uiScale")].toDouble(1.0));
    if (obj.contains(QStringLiteral("useAccentBorder")))
        setUseAccentBorder(obj[QStringLiteral("useAccentBorder")].toBool(true));
    if (obj.contains(QStringLiteral("sideRailCollapsed")))
        setSideRailCollapsed(obj[QStringLiteral("sideRailCollapsed")].toBool(false));
    if (obj.contains(QStringLiteral("hashcatParams"))) {
        // 缺 schemaVersion 视为 v1（旧版从未写过该字段）
        const int schema = obj.value(QStringLiteral("schemaVersion")).toInt(1);
        QVariantMap params = obj[QStringLiteral("hashcatParams")].toObject().toVariantMap();
        if (schema < kSchemaVersion)
            params = migrateHashcatParams(params);
        setHashcatParams(params);
    }
    if (obj.contains(QStringLiteral("lastDialogDirs")))
        setLastDialogDirs(obj[QStringLiteral("lastDialogDirs")].toObject().toVariantMap());
    if (obj.contains(QStringLiteral("restTimerEnabled")))
        setRestTimerEnabled(obj[QStringLiteral("restTimerEnabled")].toBool(false));
    if (obj.contains(QStringLiteral("restWorkMinutes")))
        setRestWorkMinutes(obj[QStringLiteral("restWorkMinutes")].toInt(30));
    if (obj.contains(QStringLiteral("restRestMinutes")))
        setRestRestMinutes(obj[QStringLiteral("restRestMinutes")].toInt(5));
    if (obj.contains(QStringLiteral("postCrackAction")))
        setPostCrackAction(obj[QStringLiteral("postCrackAction")].toInt(0));
    if (obj.contains(QStringLiteral("dictToolParams")))
        setDictToolParams(obj[QStringLiteral("dictToolParams")].toObject().toVariantMap());
    if (obj.contains(QStringLiteral("packetToolParams")))
        setPacketToolParams(obj[QStringLiteral("packetToolParams")].toObject().toVariantMap());
    if (obj.contains(QStringLiteral("onlineGuessParams")))
        setOnlineGuessParams(obj[QStringLiteral("onlineGuessParams")].toObject().toVariantMap());

    if (obj.contains(QStringLiteral("dictionaryEntries"))) {
        QVariantList entries;
        const QJsonArray arr = obj[QStringLiteral("dictionaryEntries")].toArray();
        for (const auto& v : arr) {
            const QJsonObject o = v.toObject();
            QVariantMap m;
            m[QStringLiteral("path")] = o.value(QStringLiteral("path")).toString();
            m[QStringLiteral("enabled")] = o.value(QStringLiteral("enabled")).toBool(true);
            entries.append(m);
        }
        if (entries.isEmpty()) {
            const auto defDicts = resolveDefaultDictionaryPaths();
            for (const auto& p : defDicts) {
                QVariantMap entry;
                entry[QStringLiteral("path")] = p;
                entry[QStringLiteral("enabled")] = true;
                entries.append(entry);
            }
        }
        setDictionaryEntries(entries);
    }
    if (obj.contains(QStringLiteral("onlineDictionaryEntries"))) {
        QVariantList entries;
        const QJsonArray arr = obj[QStringLiteral("onlineDictionaryEntries")].toArray();
        for (const auto& v : arr) {
            const QJsonObject o = v.toObject();
            QVariantMap m;
            m[QStringLiteral("path")] = o.value(QStringLiteral("path")).toString();
            m[QStringLiteral("enabled")] = o.value(QStringLiteral("enabled")).toBool(true);
            entries.append(m);
        }
        if (entries.isEmpty()) {
            const auto defDicts = resolveDefaultDictionaryPaths();
            for (const auto& p : defDicts) {
                QVariantMap entry;
                entry[QStringLiteral("path")] = p;
                entry[QStringLiteral("enabled")] = true;
                entries.append(entry);
            }
        }
        setOnlineDictionaryEntries(entries);
    }
    return true;
}

bool AppConfig::save(const QString& jsonFile) const
{
    QJsonObject obj;
    // 结构版本：load() 依此做一次性迁移（缺字段按 v1 处理）
    obj[QStringLiteral("schemaVersion")] = kSchemaVersion;
    // 路径只写工作目录；其余路径均运行时按工作目录动态派生
    obj[QStringLiteral("workDir")]       = m_workDir;
    obj[QStringLiteral("filterSkipped")] = m_filterSkipped;
    obj[QStringLiteral("hideParent")]    = m_hideParent;
    obj[QStringLiteral("hideEmpty")]     = m_hideEmpty;
    obj[QStringLiteral("hideDuplicates")] = m_hideDuplicates;
    obj[QStringLiteral("autoAppendRan")] = m_autoAppendRan;
    obj[QStringLiteral("autoExportCracked")] = m_autoExportCracked;
    obj[QStringLiteral("themeMode")]     = m_themeMode;
    obj[QStringLiteral("themeColor")]    = m_themeColor;
    obj[QStringLiteral("fontSizeDelta")] = m_fontSizeDelta;
    obj[QStringLiteral("uiScale")]       = m_uiScale;
    obj[QStringLiteral("useAccentBorder")] = m_useAccentBorder;
    obj[QStringLiteral("sideRailCollapsed")] = m_sideRailCollapsed;
    obj[QStringLiteral("hashcatParams")] = QJsonObject::fromVariantMap(m_hashcatParams);
    obj[QStringLiteral("lastDialogDirs")] = QJsonObject::fromVariantMap(m_lastDialogDirs);
    obj[QStringLiteral("restTimerEnabled")] = m_restTimerEnabled;
    obj[QStringLiteral("restWorkMinutes")]  = m_restWorkMinutes;
    obj[QStringLiteral("restRestMinutes")]  = m_restRestMinutes;
    obj[QStringLiteral("postCrackAction")]  = m_postCrackAction;
    if (!m_dictToolParams.isEmpty())
        obj[QStringLiteral("dictToolParams")] = QJsonObject::fromVariantMap(m_dictToolParams);
    if (!m_packetToolParams.isEmpty())
        obj[QStringLiteral("packetToolParams")] = QJsonObject::fromVariantMap(m_packetToolParams);
    if (!m_onlineGuessParams.isEmpty())
        obj[QStringLiteral("onlineGuessParams")] = QJsonObject::fromVariantMap(m_onlineGuessParams);


    // 字典条目（路径 + 勾选状态）
    QJsonArray dictArr;
    for (const auto& e : m_dictionaryEntries) {
        const auto map = e.toMap();
        QJsonObject o;
        o[QStringLiteral("path")] = map.value(QStringLiteral("path")).toString();
        o[QStringLiteral("enabled")] = map.value(QStringLiteral("enabled"), true).toBool();
        dictArr.append(o);
    }
    obj[QStringLiteral("dictionaryEntries")] = dictArr;

    // 在线猜密码字典条目（路径 + 勾选状态，与跑包页字典互不干扰）
    QJsonArray onlineDictArr;
    for (const auto& e : m_onlineDictionaryEntries) {
        const auto map = e.toMap();
        QJsonObject o;
        o[QStringLiteral("path")] = map.value(QStringLiteral("path")).toString();
        o[QStringLiteral("enabled")] = map.value(QStringLiteral("enabled"), true).toBool();
        onlineDictArr.append(o);
    }
    obj[QStringLiteral("onlineDictionaryEntries")] = onlineDictArr;

    const QJsonDocument doc(obj);
    const QByteArray data = doc.toJson(QJsonDocument::Indented);

    // 确保目录存在
    const QFileInfo info(jsonFile);
    QDir().mkpath(info.absolutePath());

    QFile file(jsonFile);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    // B4：写入大小校验 + flush，失败返回 false（不报告伪成功）
    const qint64 written = file.write(data);
    return written == data.size() && file.flush();
}

bool AppConfig::saveDefault() const
{
    const QString configPath =
        QCoreApplication::applicationDirPath() + QStringLiteral("/config/app_config.json");
    return save(configPath);
}

QString AppConfig::fromFileUrl(const QString& url) const
{
    const QString trimmed = url.trimmed();
    if (trimmed.isEmpty())
        return {};
    // file:// URL → 本地路径（去前缀 + 解码百分号编码）
    if (trimmed.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive)) {
        const QString local = QUrl(trimmed).toLocalFile();
        if (!local.isEmpty())
            return local;
    }
    // 已是本地路径（含 Windows 盘符反斜杠）→ 原样规范化返回
    return QDir::fromNativeSeparators(trimmed);
}

QString AppConfig::dirFromUrl(const QString& url) const
{
    const QString local = fromFileUrl(url);
    if (local.isEmpty())
        return {};
    const QFileInfo fi(local);
    if (fi.exists()) {
        if (fi.isDir()) {
            return QDir::fromNativeSeparators(fi.absoluteFilePath());
        }
        return QDir::fromNativeSeparators(fi.absolutePath());
    }
    if (!fi.suffix().isEmpty()) {
        return QDir::fromNativeSeparators(fi.absolutePath());
    }
    return QDir::fromNativeSeparators(local);
}

QString AppConfig::fileNameFromUrl(const QString& url) const
{
    const QString local = fromFileUrl(url);
    if (local.isEmpty())
        return {};
    const QFileInfo fi(local);
    return fi.fileName();
}

bool AppConfig::isFileUrl(const QString& url) const
{
    const QString local = fromFileUrl(url);
    if (local.isEmpty())
        return false;
    const QFileInfo fi(local);
    return fi.exists() && fi.isFile();
}

void AppConfig::openFileLocation(const QString& filePath) const
{
    if (filePath.trimmed().isEmpty())
        return;
    const QFileInfo info(QDir::fromNativeSeparators(filePath));
    // 文件存在 → 定位选中；不存在 → 打开其所在目录
    const QString target = info.exists() ? info.absoluteFilePath()
                                         : info.absolutePath();
    QProcess::startDetached(QStringLiteral("explorer.exe"),
                            QStringList{QStringLiteral("/select,") + QDir::toNativeSeparators(target)});
}

bool AppConfig::exists(const QString& path) const
{
    return QFileInfo::exists(QDir::fromNativeSeparators(path));
}

void AppConfig::copyToClipboard(const QString& text) const
{
    if (auto* cb = QGuiApplication::clipboard())
        cb->setText(text);
}

} // namespace wifitools