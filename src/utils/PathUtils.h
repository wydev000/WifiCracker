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

/// 交给外部进程（hashcat）的路径参数：统一成 Windows 原生反斜杠形式。
///
/// hashcat 7.x 的字典索引缓存 hashcat.dictstat2 以「字面路径串」为键，
/// `J:/dict/a` 与 `J:\dict\a` 是两条互不匹配的记录。传正斜杠形式时
/// hashcat 永远命中不了已有索引，每次都要把整个字典从头分词一遍建索引
/// 才启动 GPU（实测 21 GiB 字典 = 3~9 分钟白等，传反斜杠则是 12 秒开跑）。
/// Qt 的 QUrl 天然产出正斜杠，配置里存下来的也都是正斜杠，所以凡是要拼进
/// hashcat 命令行的路径都必须过这里。
inline QString toNativeSeparators(const QString& path)
{
    QString native = path;
    native.replace(QLatin1Char('/'), QLatin1Char('\\'));
    return native;
}

/// URL 字符串 → 本地文件路径（去掉 file:/// 前缀 + 解码百分号编码）
/// 如果传入的已经是本地路径则原样返回
inline QString urlToLocalPath(const QString& urlOrPath)
{
    if (urlOrPath.startsWith(QStringLiteral("file://")))
        return QUrl(urlOrPath).toLocalFile();
    return urlOrPath;
}

/// 合并文件名净化（S-1）：只允许纯文件名，禁路径分隔符 / \ 、盘符/ADS 冒号 : 与 ..。
/// "a..b" 这类合法名也会被拦——合并文件名由面板/默认值产生，几乎不会用到 ..，从严拒绝。
inline bool isSafeFileName(const QString& name)
{
    if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral(".."))
        return false;
    if (name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\'))
        || name.contains(QLatin1Char(':')))
        return false;
    if (name.contains(QStringLiteral("..")))
        return false;
    return true;
}

} // namespace PathUtils
} // namespace wifitools
