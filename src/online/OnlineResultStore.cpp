#include "OnlineResultStore.h"

#include "OnlineAtomicFile.h"
#include "../utils/PathUtils.h"

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>

#include <string_view>
#include <system_error>
#include <utility>

namespace wifitools {

namespace {

/// QString → UTF-8 std::string（**不能**用 toStdString/fromLocal8Bit：中文会坏）
std::string toUtf8(const QString& text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

/// UTF-8 std::string → QString
QString fromUtf8(const std::string& text)
{
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

/// std::string → QByteArray（逐字节，不做任何编码转换）
QByteArray rawBytes(const std::string& text)
{
    return QByteArray(text.data(), static_cast<qsizetype>(text.size()));
}

/// 字段转义：`\` → `\\`、Tab → `\t`、CR → `\r`、LF → `\n`。
/// Tab 必须转义，否则整行的列边界就废了；其余三个是为了「一行一条记录」不被破坏。
std::string escapeField(std::string_view field)
{
    std::string out;
    out.reserve(field.size());
    for (const char ch : field) {
        switch (ch) {
        case '\\':
            out += "\\\\";
            break;
        case '\t':
            out += "\\t";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\n':
            out += "\\n";
            break;
        default:
            out += ch;
            break;
        }
    }
    return out;
}

/// 反向还原；未知转义（`\x`）原样保留，避免把用户数据吃掉。
std::string unescapeField(std::string_view field)
{
    std::string out;
    out.reserve(field.size());
    for (std::size_t i = 0; i < field.size(); ++i) {
        if (field[i] != '\\' || i + 1 >= field.size()) {
            out += field[i];
            continue;
        }
        const char next = field[++i];
        switch (next) {
        case '\\':
            out += '\\';
            break;
        case 't':
            out += '\t';
            break;
        case 'r':
            out += '\r';
            break;
        case 'n':
            out += '\n';
            break;
        default:
            out += '\\';
            out += next;
            break;
        }
    }
    return out;
}

/// 一行 → 5 个字段。列数不是恰好 5 → 该行非法（字段里有未转义的 Tab 才会这样）。
bool parseLine(std::string_view line, OnlineCrackedRecord* rec)
{
    std::string_view fields[5];
    std::size_t count = 0;
    std::size_t pos = 0;
    while (true) {
        const std::size_t tab = line.find('\t', pos);
        const std::string_view field = (tab == std::string_view::npos)
            ? line.substr(pos)
            : line.substr(pos, tab - pos);
        if (count == 5)
            return false; // 第 6 列：数据已不可信
        fields[count++] = field;
        if (tab == std::string_view::npos)
            break;
        pos = tab + 1;
    }
    if (count != 5)
        return false;

    rec->ssid = unescapeField(fields[0]);
    rec->bssid = unescapeField(fields[1]);
    rec->encryption = unescapeField(fields[2]);
    rec->password = unescapeField(fields[3]);
    rec->crackedAt = fromUtf8(unescapeField(fields[4]));
    return true;
}

} // namespace

OnlineResultStore::OnlineResultStore(std::filesystem::path file)
    : m_file(std::move(file))
{
    load();
}

std::string OnlineResultStore::identityOf(const std::string& bssid, const std::string& ssid)
{
    return bssid.empty() ? ssid : bssid;
}

std::string OnlineResultStore::dedupeKeyOf(const OnlineCrackedRecord& rec)
{
    return identityOf(rec.bssid, rec.ssid) + '\x1f' + rec.password;
}

void OnlineResultStore::load()
{
    m_records.clear();
    m_keys.clear();
    m_backup.clear();

    const FileLoadResult raw = OnlineAtomicFile::load(m_file);
    if (raw.status == FileLoadStatus::Missing) {
        m_status = LoadStatus::Missing;
        // 「首次即建」：建目录 + 写表头（与旧 PasswordStore 的行为一致）。
        // 写不进去不在这里报错，add() 会如实返回 false 让调用方提示。
        if (!m_file.empty())
            (void)persist();
        return;
    }
    if (raw.status == FileLoadStatus::Corrupt) {
        // 存在却读不出：内容不可信，隔离现场（不静默当空）
        m_status = LoadStatus::Corrupt;
        m_backup = OnlineAtomicFile::quarantine(m_file);
        return;
    }

    QByteArray data = raw.data;
    if (data.startsWith("\xEF\xBB\xBF"))
        data.remove(0, 3); // 编辑器给文件加了 UTF-8 BOM：不该因此判成损坏

    qsizetype start = 0;
    while (start <= data.size()) {
        qsizetype lineEnd = data.indexOf('\n', start);
        if (lineEnd < 0)
            lineEnd = data.size();
        std::string_view line(data.constData() + start,
                              static_cast<std::size_t>(lineEnd - start));
        start = lineEnd + 1;
        if (!line.empty() && line.back() == '\r')
            line.remove_suffix(1); // 容忍 CRLF
        if (line.empty() || line.front() == '#')
            continue; // 空行 / 注释（含首行表头）

        OnlineCrackedRecord rec;
        if (!parseLine(line, &rec)) {
            // 有一行结构不对就整份隔离：宁可拒绝运行，也不能把半份密码当成全部
            m_records.clear();
            m_keys.clear();
            m_status = LoadStatus::Corrupt;
            m_backup = OnlineAtomicFile::quarantine(m_file);
            return;
        }
        // 手改/复制产生的重复行只留第一条（与 add() 的去重口径一致）
        if (!m_keys.insert(dedupeKeyOf(rec)).second)
            continue;
        m_records.push_back(std::move(rec));
    }

    m_status = LoadStatus::Ok;
}

bool OnlineResultStore::persist()
{
    if (m_file.empty())
        return false;

    std::string body;
    body.reserve(static_cast<std::size_t>(128 + m_records.size() * 96));
    body += kCrackedFileHeader;
    body += '\n';
    for (const auto& rec : m_records) {
        body += escapeField(rec.ssid);
        body += '\t';
        body += escapeField(rec.bssid);
        body += '\t';
        body += escapeField(rec.encryption);
        body += '\t';
        body += escapeField(rec.password);
        body += '\t';
        body += escapeField(toUtf8(rec.crackedAt));
        body += '\n';
    }
    return OnlineAtomicFile::write(m_file, rawBytes(body));
}

bool OnlineResultStore::add(const OnlineCrackedRecord& rec)
{
    const std::string key = dedupeKeyOf(rec);
    if (m_keys.find(key) != m_keys.end())
        return false; // 已存在：不写盘（调用方按「已记录」处理，不是错误）

    m_records.push_back(rec);
    if (!persist()) {
        m_records.pop_back(); // 写盘失败：内存回滚，绝不假装成功
        return false;
    }
    m_keys.insert(key);
    return true;
}

std::optional<std::string> OnlineResultStore::passwordFor(const std::string& identity,
                                                          const std::string& ssid) const
{
    if (!identity.empty()) {
        for (const auto& rec : m_records) {
            if (identityOf(rec.bssid, rec.ssid) == identity)
                return rec.password;
        }
    }
    // 回退：BSSID 未知（空）的历史记录只能按 SSID 认领——这正是旧
    // online_passwords.json 迁移过来的那批数据。
    if (!ssid.empty()) {
        for (const auto& rec : m_records) {
            if (rec.bssid.empty() && rec.ssid == ssid)
                return rec.password;
        }
    }
    return std::nullopt;
}

bool OnlineResultStore::hasExact(const std::string& identity) const
{
    if (identity.empty())
        return false;
    for (const auto& rec : m_records) {
        if (identityOf(rec.bssid, rec.ssid) == identity)
            return true;
    }
    return false;
}

std::optional<std::string> OnlineResultStore::passwordForExact(const std::string& identity) const
{
    if (identity.empty())
        return std::nullopt;
    for (const auto& rec : m_records) {
        if (identityOf(rec.bssid, rec.ssid) == identity)
            return rec.password;
    }
    return std::nullopt;
}

bool OnlineResultStore::migrateFromLegacyJson(const std::filesystem::path& legacyFile,
                                              const std::filesystem::path& resultFile,
                                              QString* errorText)
{
    if (errorText)
        errorText->clear();

    const auto fail = [errorText](const QString& message) {
        if (errorText)
            *errorText = message;
        return false;
    };

    if (legacyFile.empty())
        return true; // 没有旧库：无事可做，不算失败

    const FileLoadResult raw = OnlineAtomicFile::load(legacyFile);
    if (raw.status == FileLoadStatus::Missing)
        return true; // 旧库不存在（已迁移过/用户删了）：幂等成功
    if (raw.status == FileLoadStatus::Corrupt)
        return fail(QStringLiteral("旧版密码库无法读取，已保留原文件：%1")
                        .arg(PathUtils::toQString(legacyFile)));

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(raw.data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return fail(QStringLiteral("旧版密码库不是 {SSID: 密码} 的 JSON 对象，已保留原文件：%1")
                        .arg(PathUtils::toQString(legacyFile)));

    OnlineResultStore store(resultFile);
    if (store.status() == LoadStatus::Corrupt)
        return fail(QStringLiteral("已猜中文件损坏，已备份为：%1；旧版密码库未改动：%2")
                        .arg(store.corruptBackup(), PathUtils::toQString(legacyFile)));

    const QJsonObject object = doc.object();
    for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
        const QJsonValue value = it.value();
        if (!value.isString())
            return fail(QStringLiteral("旧版密码库含非字符串条目（%1），未做任何改动：%2")
                            .arg(it.key(), PathUtils::toQString(legacyFile)));

        OnlineCrackedRecord rec;
        rec.ssid = toUtf8(it.key());
        // 旧库只有 {SSID: 密码}：BSSID/加密方式/时间都不知道，一律留空。
        rec.password = toUtf8(value.toString());

        // 已经在结果文件里（重复迁移/用户手工补过）就跳过，不重复追加
        if (store.passwordFor(identityOf(rec.bssid, rec.ssid), rec.ssid).has_value())
            continue;
        if (!store.add(rec)) {
            // 再确认一次：add() 对「已存在」和「写失败」都返回 false，但上面已排除了
            // 已存在，所以这里只能是落盘失败——旧文件必须原样保留。
            if (!store.passwordFor(identityOf(rec.bssid, rec.ssid), rec.ssid).has_value())
                return fail(QStringLiteral("写入已猜中文件失败（旧版密码库已保留）：%1")
                                .arg(PathUtils::toQString(resultFile)));
        }
    }

    // 只有全部写成功才把旧库改名，作为「迁移完成」的标记（重名加 -1/-2…）
    std::error_code ec;
    std::filesystem::path target = legacyFile;
    target += ".migrated";
    for (int n = 1; std::filesystem::exists(target, ec) && n <= 999; ++n) {
        target = legacyFile;
        target += ".migrated-" + std::to_string(n);
    }
    std::filesystem::rename(legacyFile, target, ec);
    if (ec)
        return fail(QStringLiteral("密码已写入结果文件，但旧库改名失败（已保留原文件，下次会重试）：%1")
                        .arg(PathUtils::toQString(legacyFile)));
    return true;
}

} // namespace wifitools
