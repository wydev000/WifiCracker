#include "OnlineAtomicFile.h"

#include "../utils/PathUtils.h"

#include <QDateTime>
#include <QFile>
#include <QFileDevice>

#include <algorithm>
#include <string>
#include <system_error>
#include <utility>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
// _getpid / _commit：Windows 上分别来自 <process.h> 与 <io.h>
#  include <io.h>
#  include <process.h>
#else
#  include <unistd.h>
#endif

namespace wifitools::OnlineAtomicFile {

namespace {

qint64 currentProcessId()
{
#ifdef _WIN32
    return static_cast<qint64>(::_getpid());
#else
    return static_cast<qint64>(::getpid());
#endif
}

/// 把 Qt 已 flush 的数据再推给磁盘。
/// QFile::flush() 只保证「Qt 缓冲 → OS 缓冲」，断电后仍可能拿到旧内容/半截文件；
/// 这里是 §5 第三批要求的 fsync 那一层（拿不到 fd 时按成功处理，flush 已尽力）。
bool syncToDisk(QFile& f)
{
    const qintptr fd = f.handle();
    if (fd < 0)
        return true;
#ifdef _WIN32
    return ::_commit(static_cast<int>(fd)) == 0;
#else
    return ::fsync(static_cast<int>(fd)) == 0;
#endif
}

/// 原子替换：from → to（覆盖已存在的 to）。
bool replaceAtomically(const std::filesystem::path& from, const std::filesystem::path& to)
{
#ifdef _WIN32
    // Windows 上没有「rename 覆盖」语义，MoveFileExW 的 REPLACE_EXISTING 才是
    // 同卷原子替换；WRITE_THROUGH 保证元数据落盘（否则掉电可能留下旧文件）。
    const std::wstring source = from.wstring();
    const std::wstring target = to.wstring();
    return ::MoveFileExW(source.c_str(), target.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)
        != 0;
#else
    std::error_code ec;
    std::filesystem::rename(from, to, ec); // POSIX rename 本身就覆盖
    if (ec) {
        // 跨卷等极端情况：退化成「先删目标再搬」（不再是严格原子的，但比失败强）
        std::error_code ignored;
        std::filesystem::remove(to, ignored);
        std::filesystem::rename(from, to, ec);
    }
    return !ec;
#endif
}

/// 建父目录（不存在才建；失败不在这里判死，后续 open 会给出准确结论）。
void ensureParentDirectory(const std::filesystem::path& file)
{
    if (!file.has_parent_path() || file.parent_path().empty())
        return;
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
}

} // namespace

FileLoadResult load(const std::filesystem::path& file)
{
    FileLoadResult result;
    if (file.empty()) {
        result.status = FileLoadStatus::Missing;
        return result;
    }

    std::error_code ec;
    const bool exists = std::filesystem::exists(file, ec);
    if (ec) {
        // 存在性查询出错（权限不足、IO 异常等）：视作不可信/损坏，避免误判为 Missing 导致被新建覆盖
        result.status = FileLoadStatus::Corrupt;
        return result;
    }
    if (!exists) {
        result.status = FileLoadStatus::Missing;
        return result;
    }

    QFile in(PathUtils::toQString(file));
    if (!in.open(QIODevice::ReadOnly)) {
        // 存在却打不开（被独占、是目录、权限不足）：**绝不**当作空文件
        result.status = FileLoadStatus::Corrupt;
        return result;
    }
    result.data = in.readAll();
    const bool failed = in.error() != QFileDevice::NoError;
    in.close();
    if (failed) {
        result.data.clear();
        result.status = FileLoadStatus::Corrupt;
        return result;
    }

    // 读成功，包括 0 字节空文件（旧文件被外部 truncate 过也走这里，由调用方决定语义）
    result.status = FileLoadStatus::Ok;
    return result;
}

bool write(const std::filesystem::path& file, const QByteArray& data)
{
    if (file.empty())
        return false;
    ensureParentDirectory(file);

    std::filesystem::path tmp = file;
    tmp += ".tmp-" + std::to_string(currentProcessId());

    bool ok = false;
    {
        QFile out(PathUtils::toQString(tmp));
        if (out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            qsizetype written = 0;
            while (written < data.size()) {
                const qint64 n = out.write(data.constData() + written, data.size() - written);
                if (n <= 0)
                    break;
                written += static_cast<qsizetype>(n);
            }
            ok = written == data.size();
            if (ok)
                ok = out.flush();
            if (ok)
                ok = syncToDisk(out);
            ok = ok && out.error() == QFileDevice::NoError;
        }
        // ⚠️ 必须先关句柄再删/搬：Windows 上仍打开的文件删不掉（共享冲突会让
        // remove/rename 静默失败，于是留下一个半截 .tmp-<pid>）。
        out.close();
    }

    if (!ok) {
        std::error_code ignored;
        std::filesystem::remove(tmp, ignored);
        return false;
    }

    if (!replaceAtomically(tmp, file)) {
        std::error_code ignored;
        std::filesystem::remove(tmp, ignored);
        return false;
    }
    return true;
}

void remove(const std::filesystem::path& file)
{
    if (file.empty())
        return;
    std::error_code ignored;
    std::filesystem::remove(file, ignored);
}

QString quarantine(const std::filesystem::path& file)
{
    if (file.empty())
        return {};

    std::error_code ec;
    if (!std::filesystem::exists(file, ec) || ec)
        return {};

    // 时间戳用本地时间、秒级：同日多次损坏靠 -1/-2 后缀区分（同一秒内可能连坏两次）。
    const QString stamp =
        QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));

    std::filesystem::path base = file;
    base += ".broken-";
    base += stamp.toStdString();

    std::filesystem::path target = base;
    for (int n = 1; std::filesystem::exists(target, ec) && n <= 9999; ++n) {
        target = base;
        target += "-" + std::to_string(n);
    }

    std::filesystem::rename(file, target, ec);
    if (ec)
        return {}; // 改名失败：现场保持原样，调用方据「空路径」报错
    return PathUtils::toQString(target);
}

} // namespace wifitools::OnlineAtomicFile
