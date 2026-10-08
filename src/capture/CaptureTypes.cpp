#include "CaptureTypes.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace wifitools::capture {

CaptureFormat formatFromSuffix(const std::string& suffixLower)
{
    std::string s = suffixLower;
    for (auto& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (s == "pcap")
        return CaptureFormat::Pcap;
    if (s == "pcapng")
        return CaptureFormat::Pcapng;
    if (s == "cap")
        return CaptureFormat::Cap;
    if (s == "hc22000")
        return CaptureFormat::Hc22000;
    if (s == "hccapx")
        return CaptureFormat::Hccapx;
    return CaptureFormat::Unknown;
}

CaptureFormat formatFromPath(const std::string& pathUtf8)
{
    const auto dot = pathUtf8.find_last_of('.');
    if (dot == std::string::npos)
        return CaptureFormat::Unknown;
    return formatFromSuffix(pathUtf8.substr(dot + 1));
}

std::string suffixFor(CaptureFormat fmt)
{
    switch (fmt) {
    case CaptureFormat::Pcap: return ".pcap";
    case CaptureFormat::Pcapng: return ".pcapng";
    case CaptureFormat::Cap: return ".cap";
    case CaptureFormat::Hc22000: return ".hc22000";
    case CaptureFormat::Hccapx: return ".hccapx";
    default: return "";
    }
}

bool isCapture(CaptureFormat fmt)
{
    return fmt == CaptureFormat::Pcap || fmt == CaptureFormat::Pcapng
        || fmt == CaptureFormat::Cap;
}

bool isHash(CaptureFormat fmt)
{
    return fmt == CaptureFormat::Hc22000 || fmt == CaptureFormat::Hccapx;
}

int freqToChannel(int freqMhz)
{
    if (freqMhz >= 2412 && freqMhz <= 2484) {
        if (freqMhz == 2484)
            return 14;
        return (freqMhz - 2407) / 5;
    }
    if (freqMhz >= 5000 && freqMhz <= 5900)
        return (freqMhz - 5000) / 5;
    if (freqMhz >= 5955 && freqMhz <= 7115)
        return (freqMhz - 5950) / 5;
    return 0;
}

std::string macToString(const std::uint8_t* mac)
{
    char buf[18];
    std::snprintf(buf, sizeof(buf), "%02x:%02x:%02x:%02x:%02x:%02x",
                  mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return std::string(buf);
}

} // namespace wifitools::capture
