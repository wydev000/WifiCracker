#include "Hc22000Parser.h"

#include <fstream>
#include <sstream>

namespace wifitools {

std::optional<Hc22000Record> Hc22000Parser::parseLine(std::string_view line)
{
    return Hc22000Record::parse(line);
}

std::vector<Hc22000Record> Hc22000Parser::parseFile(const std::filesystem::path& file)
{
    std::vector<Hc22000Record> records;
    std::ifstream in(file, std::ios::binary);
    if (!in)
        return records;

    std::string line;
    while (std::getline(in, line)) {
        // 去掉行尾 \r（Windows 换行）
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;
        if (auto rec = Hc22000Record::parse(line))
            records.push_back(std::move(*rec));
    }
    return records;
}

std::vector<Hc22000Record> Hc22000Parser::parseDirectory(const std::filesystem::path& dir)
{
    std::vector<Hc22000Record> records;
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec))
        return records;

    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec))
            continue;
        if (entry.path().extension() != ".hc22000")
            continue;
        auto fileRecords = parseFile(entry.path());
        records.insert(records.end(),
                       std::make_move_iterator(fileRecords.begin()),
                       std::make_move_iterator(fileRecords.end()));
    }
    return records;
}

} // namespace wifitools