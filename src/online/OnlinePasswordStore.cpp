#include "OnlinePasswordStore.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringDecoder>
#include <QStringConverter>

namespace wifitools {

namespace {

// UTF-8 优先、本地编码（中文 Windows = GBK）回退：std::string 内部一律 UTF-8，
// GBK 字节先解成 QString 再转 UTF-8，避免 fromStdString 直解成 U+FFFD 不可逆丢失。
QString toQStringUtf8OrLocal(const std::string& s)
{
    if (s.empty())
        return {};
    {
        QStringDecoder utf8(QStringConverter::Utf8);
        const QString text = utf8.decode(QByteArrayView(s.data(), s.size()));
        if (!utf8.hasError())
            return text;
    }
    return QString::fromLocal8Bit(QByteArrayView(s.data(), s.size()));
}

std::string fromQStringToUtf8(const QString& s)
{
    return s.toUtf8().toStdString();
}

} // namespace

OnlinePasswordStore::OnlinePasswordStore(std::filesystem::path file)
    : m_file(std::move(file))
{
    load();
}

std::optional<std::string> OnlinePasswordStore::get(const std::string& ssid) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto it = m_passwords.find(ssid);
    if (it == m_passwords.end())
        return std::nullopt;
    return it->second;
}

void OnlinePasswordStore::set(const std::string& ssid, const std::string& password)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_passwords[ssid] = password;
    saveLocked();
}

void OnlinePasswordStore::load()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_passwords.clear();
    QFile f(QString::fromStdWString(m_file.wstring()));
    if (!f.exists()) {
        saveLocked();
        return;
    }
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QByteArray data = f.readAll();
    f.close();
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(data, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return; // 损坏 → 置空（对齐 PasswordManager.load 的 except 置空）
    const QJsonObject obj = doc.object();
    for (auto it = obj.begin(); it != obj.end(); ++it)
        m_passwords[fromQStringToUtf8(it.key())] = fromQStringToUtf8(it.value().toString());
}

void OnlinePasswordStore::saveLocked() const
{
    QJsonObject obj;
    for (const auto& [ssid, password] : m_passwords)
        obj.insert(toQStringUtf8OrLocal(ssid), toQStringUtf8OrLocal(password));
    // 建目录（对齐 makedirs(exist_ok=True)；注意 std::filesystem 在 wstring 路径下正常工作）
    std::error_code ec;
    if (m_file.has_parent_path())
        std::filesystem::create_directories(m_file.parent_path(), ec);
    QFile f(QString::fromStdWString(m_file.wstring()));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    f.close();
}

} // namespace wifitools
