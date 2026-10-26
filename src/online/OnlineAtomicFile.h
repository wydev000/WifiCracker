#pragma once

// 在线猜密码模块的原子文件读写原语（.agents/COMPARE-ONLINE-GUESS-2026-10-19.md §5 第三批）。
//
// 本模块的状态文件（进度.json / 已猜中.txt）全部经这里落盘，理由：
//   - 写：同目录 `<name>.tmp-<pid>` → flush/fsync → close → 原子替换。
//     直接截断重写的老做法一旦在写一半时断电/被杀，用户数据就成了半截 JSON；
//   - 读：明确区分「文件不存在（Missing）」「存在但读不出/内容坏了（Corrupt）」。
//     老实现把解析失败当成空对象静默清空——那是**丢用户数据**，不是容错；
//   - 隔离：损坏文件不改写、不删除，改名 `<name>.broken-<yyyyMMdd-HHmmss>` 留现场。
//
// 这里只有 4 个自由函数，不含任何业务字段（谁都能用，与具体存储无关）；
// 目录不存在会自动创建（对齐旧 PasswordStore 的 makedirs(exist_ok=True)）。
// 无 QObject、无线程亲和性，后台线程可直接调用。

#include <QByteArray>
#include <QString>

#include <filesystem>

namespace wifitools {

/// 一次「读」的结论。
/// Ok / Missing 都代表内存可以安全使用；Corrupt 必须由调用方决定怎么处置
/// （本模块一律「隔离 + 拒绝续跑」，绝不静默清空用户数据）。
enum class FileLoadStatus { Ok, Missing, Corrupt };

struct FileLoadResult {
    FileLoadStatus status = FileLoadStatus::Missing;
    QByteArray data;
    /// Corrupt 且已被隔离时的备份完整路径。
    /// load() 本身**不做**隔离（读失败可能只是暂时被占用），这里通常为空，
    /// 由调用方在确认「内容确实坏了」之后填自身记录的备份路径。
    QString backupPath;
};

namespace OnlineAtomicFile {

/// 读文件。
/// - 不存在（含为空路径）→ Missing；
/// - 存在但打不开 / 读到一半出错 → Corrupt（**不隔离**，放手给调用方）；
/// - 存在且读取成功 → Ok（空文件也是 Ok + 空 data）。
FileLoadResult load(const std::filesystem::path& file);

/// 原子写：同目录 `<name>.tmp-<pid>` → write → flush → fsync → close → 原子替换。
/// 父目录不存在会先递归创建。成功返回 true；任一步失败返回 false（不抛异常），
/// 临时文件一律清掉，目标文件保持原样（旧内容仍在）。
bool write(const std::filesystem::path& file, const QByteArray& data);

/// 存在性删除（幂等，不抛）。文件不存在、删不掉（被占用/只读）都静默返回。
void remove(const std::filesystem::path& file);

/// 把损坏文件改名成 `<name>.broken-<yyyyMMdd-HHmmss>`（同目录；同一秒内重名
/// 自动加 -1/-2…），返回新路径。源文件不存在或改名失败返回空 QString。
QString quarantine(const std::filesystem::path& file);

} // namespace OnlineAtomicFile
} // namespace wifitools
