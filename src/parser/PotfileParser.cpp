#include "PotfileParser.h"

#include <fstream>

namespace wifitools {

std::vector<PotfileEntry> PotfileParser::parse(const std::filesystem::path& potfilePath)
{
    std::vector<PotfileEntry> entries;
    std::ifstream in(potfilePath, std::ios::binary);
    if (!in)
        return entries;

    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;

        // 格式: <PMK>*<ESSID_hex>:<密码>
        const size_t starPos = line.find('*');
        if (starPos == std::string::npos)
            continue;
        const size_t colonPos = line.find(':', starPos + 1);
        if (colonPos == std::string::npos)
            continue;

        PotfileEntry entry;
        entry.pmk      = line.substr(0, starPos);
        entry.essidHex = line.substr(starPos + 1, colonPos - starPos - 1);
        entry.password = line.substr(colonPos + 1);
        entries.push_back(std::move(entry));
    }
    return entries;
}

std::map<std::string, std::vector<std::string>>
PotfileParser::parseByEssid(const std::filesystem::path& potfilePath)
{
    std::map<std::string, std::vector<std::string>> result;
    for (auto& entry : parse(potfilePath))
        result[entry.essidHex].push_back(entry.pmk);
    return result;
}

} // namespace wifitools