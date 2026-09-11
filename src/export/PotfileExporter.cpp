#include "PotfileExporter.h"

#include "../crypto/CryptoUtils.h"
#include "../filter/RanApExcluder.h"
#include "../parser/CrackedListParser.h"
#include "../parser/PotfileParser.h"
#include "../utils/PathUtils.h"

#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace wifitools {

ExportResult PotfileExporter::match(const std::filesystem::path& potfilePath,
                                    std::span<const Hc22000Record> hcRecords)
{
    ExportResult result;
    result.checkedCount = hcRecords.size();

    // 解析所有条目，按 ESSID hex 分组 (PMK, password)
    // 同一 ESSID 下可能有多个 AP/PMK，须用密码学校验逐一对应
    const auto entries = PotfileParser::parse(potfilePath);
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> pmksByEssid;
    for (const auto& entry : entries)
        pmksByEssid[entry.essidHex].push_back({entry.pmk, entry.password});
    if (pmksByEssid.empty())
        return result;

    std::unordered_set<std::string> seen; // 去重
    for (const auto& rec : hcRecords) {
        const auto it = pmksByEssid.find(rec.essidHex);
        if (it == pmksByEssid.end())
            continue;

        // 对每个 PMK 做密码学匹配
        for (const auto& [pmkHex, password] : it->second) {
            const auto pmk = CryptoUtils::hexToBytes(pmkHex);
            if (pmk.size() != 32)
                continue;

            bool matched = false;
            if (rec.type == 1) {
                // PMKID 匹配: PMKID = HMAC-SHA1(PMK, "PMK Name"||MAC_AP||MAC_STA)[0:16]
                const auto macAp = CryptoUtils::hexToBytes(rec.macAp);
                const auto macSta = CryptoUtils::hexToBytes(rec.macClient);
                if (macAp.size() == 6 && macSta.size() == 6) {
                    const auto calc = CryptoUtils::calcPmkid(pmk, macAp, macSta);
                    const auto expect = CryptoUtils::hexToBytes(rec.pmkid);
                    if (expect.size() == 16 &&
                        std::equal(calc.begin(), calc.end(), expect.begin()))
                        matched = true;
                }
            } else if (rec.type == 2) {
                // EAPOL MIC 匹配
                const auto mic = CryptoUtils::hexToBytes(rec.mic);
                const auto macAp = CryptoUtils::hexToBytes(rec.macAp);
                const auto macSta = CryptoUtils::hexToBytes(rec.macClient);
                const auto nonceAp = CryptoUtils::hexToBytes(rec.nonce);
                const auto eapol = CryptoUtils::hexToBytes(rec.eapol);
                if (mic.size() == 16 && macAp.size() == 6 &&
                    macSta.size() == 6 && nonceAp.size() == 32 &&
                    eapol.size() >= 97) {
                    if (CryptoUtils::verifyEapolMic(pmk, mic, macAp, macSta,
                                                    nonceAp, eapol))
                        matched = true;
                }
            }

            if (matched) {
                ++result.matchedCount;
                // 统一用「序列化后的规范行」作为定位键：rawLine 为空（仅字段构造）
                // 的记录也能被下游精确回解析；非空 rawLine 时二者逐字符一致
                const std::string canonical =
                    rec.rawLine.empty() ? rec.serialize() : rec.rawLine;
                if (seen.insert(canonical).second) {
                    result.matchedLines.push_back(canonical);
                    result.matchedPasswords.push_back({canonical, password});
                    ++result.uniqueCount;
                }
                break; // 该记录已匹配，无需继续
            }
        }
    }
    return result;
}

size_t PotfileExporter::appendCrackedList(
    const std::filesystem::path& potfilePath,
    std::span<const Hc22000Record> hcRecords,
    const std::filesystem::path& crackedTxtFile)
{
    const auto result = match(potfilePath, hcRecords);
    if (result.matchedPasswords.empty())
        return 0;

    // 按原始行索引密码（同一行可能匹配多条密码，取第一个）
    std::unordered_map<std::string, std::string> pwdByLine;
    for (const auto& [line, password] : result.matchedPasswords)
        pwdByLine.emplace(line, password);

    // 已存在的已破解清单 key（5 字段格式，逐行自动识别），重复 (MAC, ESSID) 不追加
    auto existingKeys = RanApExcluder::collectHistoricApKeys(crackedTxtFile);

    // 写盘经共享互斥锁串行化（I3）
    std::scoped_lock lk(PathUtils::historyWriteMutex());

    std::error_code ec;
    const auto parent = crackedTxtFile.parent_path();
    if (!parent.empty())
        std::filesystem::create_directories(parent, ec);

    std::string data;
    size_t appended = 0;
    for (const auto& rec : hcRecords) {
        const std::string rawLine =
            rec.rawLine.empty() ? rec.serialize() : rec.rawLine;
        const auto it = pwdByLine.find(rawLine);
        if (it == pwdByLine.end())
            continue;
        const auto entry = CrackedListParser::fromHcRecord(rec, it->second);
        const std::string key = CrackedListParser::apKey(entry);
        if (existingKeys.count(key))
            continue;
        existingKeys.insert(key);
        data += CrackedListParser::serialize(entry);
        data += '\n';
        ++appended;
    }
    if (appended == 0)
        return 0;

    std::ofstream out(crackedTxtFile,
                      std::ios::binary | std::ios::app | std::ios::out);
    if (!out)
        return 0;
    out.write(data.data(), std::streamsize(data.size()));
    out.flush();
    if (!out)
        return 0; // 写入失败（磁盘满等）：不报告伪成功（B4）
    return appended;
}

} // namespace wifitools