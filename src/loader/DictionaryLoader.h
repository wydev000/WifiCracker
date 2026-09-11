#pragma once
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <vector>

namespace wifitools {

/// 字典列表条目
struct DictEntry {
    std::string rawLine;           // 原始行
    std::filesystem::path path;    // 解析后的绝对路径
    bool exists = false;           // 文件是否存在
};

/// 字典列表加载/保存（对应源脚本 00-hashcat_run_7.1.2.ps1 读取字典列表部分）
class DictionaryLoader {
public:
    /// 从字典列表文件加载
    /// @param listFile 字典列表文件路径
    /// @param basePath 相对路径的基准目录
    /// @param 盘符补全 以 \ 开头的路径自动补上 basePath 的盘符
    static std::vector<DictEntry> load(const std::filesystem::path& listFile,
                                       const std::filesystem::path& basePath)
    {
        std::vector<DictEntry> entries;
        std::ifstream in(listFile, std::ios::binary);
        if (!in)
            return entries;

        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.empty())
                continue;
            // 注释行（未勾选的字典）跳过
            if (line[0] == '#')
                continue;
            entries.push_back(resolve(line, basePath));
        }
        return entries;
    }

    /// 从字符串数组直接加载（对应 -DictPaths 参数）
    /// 同样处理相对路径（以 basePath 为基准）和盘符补全（以 \ 开头）
    static std::vector<DictEntry> loadFromPaths(std::span<const std::string> paths,
                                                const std::filesystem::path& basePath)
    {
        std::vector<DictEntry> entries;
        entries.reserve(paths.size());
        for (const auto& p : paths)
            entries.push_back(resolve(p, basePath));
        return entries;
    }

    /// 保存字典列表到文件（UTF-8，无 BOM）
    /// @param entries  按当前顺序写入（含勾选状态，格式见下）
    /// @param listFile 目标文件路径
    /// @return 是否成功
    ///
    /// 保存格式（与源脚本兼容）：
    ///   - 普通路径：直接写路径
    ///   - 相对路径：写相对 basePath 的路径
    ///   - 未勾选的字典：行首加 `#` 注释（加载时跳过）
    static bool save(std::span<const DictEntry> entries,
                     const std::filesystem::path& listFile,
                     const std::filesystem::path& basePath)
    {
        std::ofstream out(listFile, std::ios::binary | std::ios::trunc);
        if (!out)
            return false;
        for (const auto& entry : entries) {
            // 相对路径处理：相对 basePath 写相对形式
            std::string pathStr = entry.path.string();
            std::error_code ec;
            const auto rel = std::filesystem::relative(entry.path, basePath, ec);
            if (!ec && !rel.empty() && rel.native().size() < pathStr.size())
                pathStr = rel.string();

            if (entry.rawLine.empty() || entry.rawLine[0] != '#')
                out << pathStr << '\n';
            else
                out << '#' << pathStr << '\n';
        }
        return true;
    }

private:
    /// 解析单条路径：相对路径补 basePath，\ 开头补盘符
    static DictEntry resolve(const std::string& raw, const std::filesystem::path& basePath)
    {
        DictEntry entry;
        entry.rawLine = raw;

        std::filesystem::path p(raw);
        if (p.is_relative()) {
            // 以 \ 开头的路径（如 \已跑过\xxx）补上 basePath 的盘符
            if (!raw.empty() && (raw[0] == '\\' || raw[0] == '/')) {
                std::string drive = basePath.root_name().string();
                p = std::filesystem::path(drive + raw);
            } else {
                p = basePath / p;
            }
        }
        entry.path = p.lexically_normal();
        entry.exists = std::filesystem::exists(entry.path);
        return entry;
    }
};

} // namespace wifitools