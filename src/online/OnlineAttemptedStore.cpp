#include "OnlineAttemptedStore.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringConverter>
#include <QStringDecoder>

namespace wifitools {

namespace {

// 与 PasswordStore 同口径：内部 std::string 一律 UTF-8，GBK 回退解码保真。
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

OnlineAttemptedStore::OnlineAttemptedStore(std::filesystem::path file)
    : m_file(std::move(file))
{
    load();
}

bool OnlineAttemptedStore::contains(const std::string& ssid, const std::string& password) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto it = m_attempted.find(ssid);
    if (it == m_attempted.end())
        return false;
    return it->second.count(password) > 0;
}

void OnlineAttemptedStore::markAttempted(const std::string& ssid, const std::string& password)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_attempted[ssid].insert(password);
    saveLocked();
}

void OnlineAttemptedStore::clearAll()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_attempted.clear();
    saveLocked();
}

void OnlineAttemptedStore::load()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_attempted.clear();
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
        return;
    const QJsonObject obj = doc.object();
    for (auto it = obj.begin(); it != obj.end(); ++it) {
        if (!it.value().isArray())
            continue;
        auto& set = m_attempted[fromQStringToUtf8(it.key())];
        for (const QJsonValue& v : it.value().toArray()) {
            if (v.isString())
                set.insert(fromQStringToUtf8(v.toString()));
        }
    }
}

void OnlineAttemptedStore::saveLocked() const
{
    QJsonObject obj;
    for (const auto& [ssid, passwords] : m_attempted) {
        QJsonArray arr;
        for (const auto& pw : passwords)
            arr.append(toQStringUtf8OrLocal(pw));
        obj.insert(toQStringUtf8OrLocal(ssid), arr);
    }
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
