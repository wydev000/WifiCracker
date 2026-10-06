#include "DictIo.h"
#include "../utils/PathUtils.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <set>

namespace wifitools::dictio {

namespace fs = std::filesystem;

namespace {

/// 规范化路径用于「重复输入」判定：weakly_canonical 失败时逐级降级
/// （absolute → lexically_normal → 原样）。
fs::path canonicalKey(const fs::path& p)
{
    std::error_code ec;
    auto c = fs::weakly_canonical(p, ec);
    if (!ec)
        return c;
    auto a = fs::absolute(p, ec);
    if (!ec)
        return a.lexically_normal();
    return p;
}

} // namespace

bool hasTextExtension(const fs::path& p)
{
    std::string ext = p.extension().string();
    for (auto& c : ext)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == ".txt" || ext == ".dic" || ext == ".lst" || ext == ".list"
        || ext == ".dict" || ext == ".text";
}

std::vector<SourceFile> expand(const std::vector<std::string>& inputs,
                               bool recursive,
                               bool extensionFilter,
                               std::vector<QString>* warnings)
{
    std::vector<SourceFile> out;
    std::set<fs::path> seen;
    for (const auto& in : inputs) {
        const QString q = QString::fromUtf8(in.data(), static_cast<qsizetype>(in.size()));
        if (q.isEmpty())
            continue;
        const fs::path p = PathUtils::toPath(q);
        std::error_code ec;
        if (!fs::exists(p, ec))
            continue;
        if (fs::is_directory(p, ec)) {
            std::vector<std::pair<fs::path, fs::path>> found; // (绝对, 相对)
            if (recursive) {
                fs::recursive_directory_iterator it(p, fs::directory_options::skip_permission_denied, ec);
                fs::recursive_directory_iterator end;
                for (; it != end; it.increment(ec)) {
                    if (ec)
                        break;
                    if (it->is_directory(ec))
                        continue;
                    const fs::path fp = it->path();
                    if (extensionFilter && !hasTextExtension(fp))
                        continue;
                    std::error_code rec;
                    fs::path rel = fs::relative(fp, p, rec);
                    if (rec)
                        rel = fp.filename();
                    found.emplace_back(fp, rel);
                }
            } else {
                fs::directory_iterator it(p, ec);
                fs::directory_iterator end;
                for (; it != end; it.increment(ec)) {
                    if (ec)
                        break;
                    if (it->is_directory(ec))
                        continue;
                    const fs::path fp = it->path();
                    if (extensionFilter && !hasTextExtension(fp))
                        continue;
                    found.emplace_back(fp, fp.filename());
                }
            }
            std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
                return a.second.generic_string() < b.second.generic_string();
            });
            for (const auto& [fp, rel] : found) {
                const fs::path key = canonicalKey(fp);
                if (seen.count(key)) {
                    if (warnings)
                        warnings->push_back(QStringLiteral("重复的输入已跳过：") + PathUtils::toQString(fp));
                    continue;
                }
                seen.insert(key);
                SourceFile sf;
                sf.src = key;
                sf.rel = rel;
                sf.size = fs::file_size(key, ec);
                if (ec)
                    sf.size = 0;
                out.push_back(std::move(sf));
            }
        } else if (fs::is_regular_file(p, ec)) {
            if (extensionFilter && !hasTextExtension(p))
                continue;
            const fs::path key = canonicalKey(p);
            if (seen.count(key)) {
                if (warnings)
                    warnings->push_back(QStringLiteral("重复的输入已跳过：") + PathUtils::toQString(p));
                continue;
            }
            seen.insert(key);
            SourceFile sf;
            sf.src = key;
            sf.rel = p.filename();
            sf.size = fs::file_size(key, ec);
            if (ec)
                sf.size = 0;
            out.push_back(std::move(sf));
        }
    }
    return out;
}

fs::path outputPathFor(const SourceFile& sf, const fs::path& outputDir, bool inPlace)
{
    if (inPlace)
        return sf.src;
    return outputDir / sf.rel;
}

std::vector<fs::path> allocateOutputPaths(const std::vector<SourceFile>& files,
                                           const std::vector<std::size_t>& order,
                                           const fs::path& outputDir,
                                           bool inPlace,
                                           std::vector<QString>* warnings)
{
    const std::size_t n = files.size();
    std::vector<fs::path> outPaths(n);
    if (inPlace) {
        for (std::size_t i = 0; i < n; ++i)
            outPaths[i] = files[i].src;
        return outPaths;
    }
    std::set<std::string> used;
    // Windows 文件系统不区分大小写：a.txt 与 A.txt 同目录会互覆盖，
    // 比较键统一转小写以触发改名（Linux 上转小写无副作用，只是多判）。
    const auto keyOf = [](const fs::path& p) {
        std::string k = p.generic_string();
        for (auto& c : k)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return k;
    };
    for (std::size_t oi = 0; oi < order.size() && oi < n; ++oi) {
        const std::size_t i = order[oi];
        fs::path cand = outputDir / files[i].rel;
        const std::string key = keyOf(cand);
        if (!used.count(key)) {
            used.insert(key);
            outPaths[i] = cand;
            continue;
        }
        fs::path parent = cand.parent_path();
        std::string stem = cand.stem().string();
        std::string ext = cand.extension().string();
        // Windows 下中文路径：stem/extension 按字节处理即可（只追加 ASCII 后缀）
        fs::path renamed;
        for (int k = 2;; ++k) {
            std::string name = stem + " (" + std::to_string(k) + ")" + ext;
            renamed = parent / name;
            if (!used.count(keyOf(renamed))) {
                used.insert(keyOf(renamed));
                break;
            }
        }
        outPaths[i] = renamed;
        if (warnings)
            warnings->push_back(QStringLiteral("同名冲突，已改名：")
                + PathUtils::toQString(renamed.filename()));
    }
    // order 长度不足时兜底：未分配到的按原始顺序补齐（调用方契约是 order.size()==n，
    // 这里只是防止越界留下的未初始化路径）
    for (std::size_t i = 0; i < n; ++i) {
        if (outPaths[i].empty())
            outPaths[i] = outputDir / files[i].rel;
    }
    return outPaths;
}

bool writeAtomically(const fs::path& finalPath, const std::function<bool(std::ofstream&)>& produce,
                     std::string* errMsg)
{
    std::error_code ec;
    fs::create_directories(finalPath.parent_path(), ec);
    fs::path part = finalPath;
    part += ".part";
    bool produced = false;
    bool flushFailed = false;
    bool openFailed = false;
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        if (!out) {
            openFailed = true;
        } else if (!produce(out)) {
            produced = false;
        } else {
            produced = true;
            out.flush();
            flushFailed = !out;
        }
        // ⚠️ 必须在这里、**退出 if 链之后**关闭句柄再删除 .part：
        // Windows 上 `std::ofstream` 默认不带 FILE_SHARE_DELETE，仍打开时
        // fs::remove(part) 会因共享冲突静默失败（error_code 被吞掉），结果就是
        // 一次失败/取消之后输出目录里留一个半截 .part。
        // （这条是从 DedupEngine 原实现搬过来的潜在缺陷，由 test_dict_io 钉死。）
        out.close();
    }
    if (openFailed) {
        std::error_code rec;
        fs::remove(part, rec);
        if (errMsg)
            *errMsg = "无法写入文件";
        return false;
    }
    if (!produced) {
        std::error_code rec;
        fs::remove(part, rec);
        return false;
    }
    if (flushFailed) {
        std::error_code rec;
        fs::remove(part, rec);
        if (errMsg)
            *errMsg = "写入失败（磁盘满？）";
        return false;
    }
    fs::rename(part, finalPath, ec);
    if (ec) {
        // Windows 上目标已存在时 rename 失败：删掉再搬（同卷内仍是快速操作）
        std::error_code rec;
        fs::remove(finalPath, rec);
        fs::rename(part, finalPath, ec);
        if (ec) {
            fs::remove(part, rec);
            if (errMsg)
                *errMsg = "无法替换目标文件";
            return false;
        }
    }
    return true;
}

void removePart(const fs::path& finalPath)
{
    std::error_code ec;
    fs::path part = finalPath;
    part += ".part";
    fs::remove(part, ec);
}

} // namespace wifitools::dictio