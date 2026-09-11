#pragma once
#include <filesystem>
#include <mutex>
#include <string>
#include <QString>
#include <QUrl>

namespace wifitools {
namespace PathUtils {

/// 串行化「跑过/已破解」历史文件写入的共享互斥锁（I3）：
/// 管线后台线程（appendRecords / appendCrackedList / appendNewCrackedFromOutfile）
/// 与主线程列表模型（persistPending / removeRow / clear）并发写同一批文件时，
/// 必须经此锁互斥，避免整文件重写与追加交错损坏。
inline std::mutex& historyWriteMutex()
{
    static std::mutex mutex;
    return mutex;
}

/// QString → std::filesystem::path（Windows 使用 wstring 避免代码页问题）
inline std::filesystem::path toPath(const QString& qstr)
{
#ifdef _WIN32
    return std::filesystem::path(qstr.toStdWString());
#else
    return std::filesystem::path(qstr.toStdString());
#endif
}

/// std::filesystem::path → QString（Windows 使用 wstring 避免代码页问题）
inline QString toQString(const std::filesystem::path& path)
{
#ifdef _WIN32
    return QString::fromStdWString(path.wstring());
#else
    return QString::fromStdString(path.string());
#endif
}

/// URL 字符串 → 本地文件路径（去掉 file:/// 前缀 + 解码百分号编码）
/// 如果传入的已经是本地路径则原样返回
inline QString urlToLocalPath(const QString& urlOrPath)
{
    if (urlOrPath.startsWith(QStringLiteral("file://")))
        return QUrl(urlOrPath).toLocalFile();
    return urlOrPath;
}

} // namespace PathUtils
} // namespace wifitools
