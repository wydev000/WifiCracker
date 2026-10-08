#include "PcapReader.h"
#include "Dot11Parser.h"
#include "RadiotapParser.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace wifitools::capture {

namespace {

inline std::uint32_t readLe32(const std::uint8_t* p)
{
    return static_cast<std::uint32_t>(p[0])
        | (static_cast<std::uint32_t>(p[1]) << 8)
        | (static_cast<std::uint32_t>(p[2]) << 16)
        | (static_cast<std::uint32_t>(p[3]) << 24);
}

inline std::uint32_t swap32(std::uint32_t v)
{
    return ((v & 0xFFu) << 24) | (((v >> 8) & 0xFFu) << 16)
        | (((v >> 16) & 0xFFu) << 8) | ((v >> 24) & 0xFFu);
}

inline std::uint32_t readU32(const std::uint8_t* p, bool swap)
{
    const std::uint32_t v = readLe32(p);
    return swap ? swap32(v) : v;
}

inline void writeLe32(std::FILE* fp, std::uint32_t v)
{
    std::uint8_t b[4] = {
        static_cast<std::uint8_t>(v & 0xFF),
        static_cast<std::uint8_t>((v >> 8) & 0xFF),
        static_cast<std::uint8_t>((v >> 16) & 0xFF),
        static_cast<std::uint8_t>((v >> 24) & 0xFF),
    };
    std::fwrite(b, 1, 4, fp);
}

inline void writeLe16(std::FILE* fp, std::uint16_t v)
{
    std::uint8_t b[2] = {
        static_cast<std::uint8_t>(v & 0xFF),
        static_cast<std::uint8_t>((v >> 8) & 0xFF),
    };
    std::fwrite(b, 1, 2, fp);
}

// hccapx 定长记录 393 字节，首 4 字节 "HCPX" 签名（小端 0x58504348）。
inline constexpr std::size_t kHccapxRecordSize = 393;

} // namespace

bool isPcapMagic(std::uint32_t magicLe)
{
    return magicLe == 0xA1B2C3D4u || magicLe == 0xA1B23C4Du
        || magicLe == 0xD4C3B2A1u || magicLe == 0x4D3CB2A1u;
}

bool isPcapngMagic(const std::uint8_t head[4])
{
    return head[0] == 0x0A && head[1] == 0x0D && head[2] == 0x0D && head[3] == 0x0A;
}

std::string sniffCaptureFile(const std::filesystem::path& path, CaptureFormat fmt)
{
    std::FILE* fp = nullptr;
#ifdef _WIN32
    fp = _wfopen(path.c_str(), L"rb");
#else
    fp = std::fopen(path.c_str(), "rb");
#endif
    if (!fp)
        return "无法打开文件";
    std::uint8_t head[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    const std::size_t n = std::fread(head, 1, sizeof(head), fp);
    std::error_code ec;
    const auto fsize = std::filesystem::file_size(path, ec);
    std::fclose(fp);
    if (n < 4)
        return "文件过小，不是合法的抓包/哈希文件";

    switch (fmt) {
    case CaptureFormat::Pcap:
    case CaptureFormat::Cap: {
        const std::uint32_t magic = readLe32(head);
        if (!isPcapMagic(magic))
            return "pcap 全局头魔数不匹配（不是 libpcap 抓包文件）";
        return {};
    }
    case CaptureFormat::Pcapng: {
        if (!isPcapngMagic(head))
            return "pcapng SHB 魔数不匹配（不是 pcapng 文件）";
        return {};
    }
    case CaptureFormat::Hc22000: {
        // 文本首行 WPA*（读前 4KB 找首行即可）
        std::FILE* fp2 = nullptr;
#ifdef _WIN32
        fp2 = _wfopen(path.c_str(), L"rb");
#else
        fp2 = std::fopen(path.c_str(), "rb");
#endif
        if (!fp2)
            return "无法打开文件";
        char buf[4096] = {0};
        const std::size_t m = std::fread(buf, 1, sizeof(buf) - 1, fp2);
        std::fclose(fp2);
        std::string_view sv(buf, m);
        auto nl = sv.find('\n');
        std::string_view first = (nl == std::string_view::npos) ? sv : sv.substr(0, nl);
        if (!first.empty() && first.back() == '\r')
            first.remove_suffix(1);
        if (first.size() < 4 || first.substr(0, 4) != "WPA*")
            return "首行不是 WPA*（不是 hc22000 文件）";
        return {};
    }
    case CaptureFormat::Hccapx: {
        if (ec || fsize == 0 || (fsize % kHccapxRecordSize) != 0)
            return "文件大小不是 393 整数倍（不是 hccapx 文件）";
        if (!(head[0] == 'H' && head[1] == 'C' && head[2] == 'P' && head[3] == 'X'))
            return "缺少 HCPX 签名（不是 hccapx 文件）";
        return {};
    }
    default:
        return "未知格式";
    }
}

// ---------------------------------------------------------------- PcapReader --

PcapReader::PcapReader(const std::filesystem::path& path)
{
#ifdef _WIN32
    m_fp = _wfopen(path.c_str(), L"rb");
#else
    m_fp = std::fopen(path.c_str(), "rb");
#endif
    if (!m_fp) {
        m_error = "无法打开文件";
        return;
    }
    std::uint8_t magic[4];
    if (std::fread(magic, 1, 4, m_fp) != 4) {
        m_error = "文件过小";
        return;
    }
    if (isPcapngMagic(magic)) {
        // 回退 4 字节，pcapng 按块解析（含首个 SHB）。
        std::fseek(m_fp, 0, SEEK_SET);
        if (!openPcapng())
            return;
        m_pcapng = true;
        m_ok = true;
        return;
    }
    const std::uint32_t m = readLe32(magic);
    if (!isPcapMagic(m)) {
        m_error = "不是 pcap/pcapng 文件（魔数不匹配）";
        return;
    }
    // 回退，pcap 按全局头解析。
    std::fseek(m_fp, 0, SEEK_SET);
    if (!openPcap())
        return;
    m_ok = true;
}

PcapReader::~PcapReader()
{
    if (m_fp)
        std::fclose(m_fp);
}

bool PcapReader::readBytes(std::uint8_t* dst, std::size_t n)
{
    if (n == 0)
        return true;
    return std::fread(dst, 1, n, m_fp) == n;
}

bool PcapReader::openPcap()
{
    std::uint8_t hdr[24];
    if (!readBytes(hdr, sizeof(hdr))) {
        m_error = "pcap 全局头不完整";
        return false;
    }
    const std::uint32_t magic = readLe32(hdr);
    if (magic == 0xA1B2C3D4u) {
        m_swap = false; m_nano = false;
    } else if (magic == 0xA1B23C4Du) {
        m_swap = false; m_nano = true;
    } else if (magic == 0xD4C3B2A1u) {
        m_swap = true; m_nano = false;
    } else if (magic == 0x4D3CB2A1u) {
        m_swap = true; m_nano = true;
    } else {
        m_error = "pcap 魔数不匹配";
        return false;
    }
    m_snaplen = readU32(hdr + 16, m_swap);
    m_linktype = readU32(hdr + 20, m_swap);
    m_stats.linktype = m_linktype;
    // pcap 单全局头：最小 snaplen 即该值（0=不限，保持 0 由调用方兜底）。
    m_snaplenMin = m_snaplen;
    return true;
}

std::uint32_t PcapReader::snaplenMin() const
{
    // 0=不限/未见：回退当前 snaplen（pcapng 首个 IDB 前即此状态）。
    return m_snaplenMin != 0 ? m_snaplenMin : m_snaplen;
}

bool PcapReader::openPcapng()
{
    // 首个块必须是 SHB；解析字节序与版本，之后 nextPcapng 接管。
    // 块头 8 字节：type(4) + totalLen(4)；body 长 totalLen-12，尾 4 字节。
    std::uint8_t hdr[8];
    if (!readBytes(hdr, sizeof(hdr))) {
        m_error = "pcapng 为空";
        return false;
    }
    if (!isPcapngMagic(hdr)) {
        m_error = "pcapng SHB 魔数不匹配";
        return false;
    }
    // 先按小端读总长，读出 body 后再按 BOM 确定字节序。
    const std::uint32_t totalLen = readLe32(hdr + 4);
    if (totalLen < 28 || totalLen > (1u << 24)) {
        m_error = "pcapng SHB 长度异常";
        return false;
    }
    std::vector<std::uint8_t> body(totalLen - 12);
    if (!readBytes(body.data(), body.size())) {
        m_error = "pcapng SHB 不完整";
        return false;
    }
    std::uint8_t trailer[4];
    if (!readBytes(trailer, 4)) {
        m_error = "pcapng SHB 截断";
        return false;
    }
    if (body.size() < 12) {
        m_error = "pcapng SHB 过短";
        return false;
    }
    // BOM 判定字节序：小端文件存 4D 3C 2B 1A（LE 读 = 0x1A2B3C4D）。
    const std::uint32_t bom = readLe32(body.data());
    if (bom == 0x1A2B3C4Du) {
        m_pngSwap = false;
    } else if (bom == 0x4D3C2B1Au) {
        m_pngSwap = true;
    } else {
        m_error = "pcapng 字节序魔数异常";
        return false;
    }
    return true;
}

std::optional<RawPacket> PcapReader::next()
{
    if (!m_ok || m_eof)
        return std::nullopt;
    if (m_pcapng)
        return nextPcapng();
    return nextPcap();
}

std::optional<RawPacket> PcapReader::nextPcap()
{
    std::uint8_t hdr[16];
    const std::size_t n = std::fread(hdr, 1, sizeof(hdr), m_fp);
    if (n == 0) {
        m_eof = true;
        return std::nullopt;
    }
    if (n < sizeof(hdr)) {
        ++m_stats.skipped;
        m_eof = true;
        return nextPcap();
    }
    const std::uint32_t tsSec = readU32(hdr, m_swap);
    const std::uint32_t tsFrac = readU32(hdr + 4, m_swap);
    std::uint32_t incl = readU32(hdr + 8, m_swap);
    const std::uint32_t orig = readU32(hdr + 12, m_swap);
    if (incl > (1u << 26)) { // 64MB 护栏：异常包头，跳过整文件剩余过于粗暴→仅跳此包
        ++m_stats.skipped;
        return nextPcap();
    }
    std::vector<std::uint8_t> data(incl);
    if (incl > 0 && !readBytes(data.data(), incl)) {
        ++m_stats.skipped;
        m_eof = true;
        return std::nullopt;
    }
    RawPacket pkt;
    pkt.caplen = incl;
    pkt.origlen = orig;
    pkt.linktype = m_linktype;
    pkt.truncated = incl < orig;
    if (m_nano)
        pkt.timestampUs = static_cast<std::uint64_t>(tsSec) * 1000000u + tsFrac / 1000u;
    else
        pkt.timestampUs = static_cast<std::uint64_t>(tsSec) * 1000000u + tsFrac;
    pkt.data = std::move(data);
    if (pkt.truncated)
        ++m_stats.truncated;
    if (m_linktype == kDltIeee80211Radio) {
        m_stats.hasRadiotap = true;
        if (auto rt = parseRadiotap(pkt.data)) {
            pkt.rssiDbm = rt->rssiDbm;
            pkt.freqMhz = rt->freqMhz;
        }
    }
    ++m_stats.packets;
    if (pkt.rssiDbm.has_value())
        ++m_stats.withSignal;
    return pkt;
}

std::optional<RawPacket> PcapReader::nextPcapng()
{
    // 循环直到 EPB / EOF；SHB/IDB 更新 section 状态，其它块跳过计数。
    // 注意：时间戳精度是 section 状态（随 IDB 更新），必须存成员跨 next() 调用保持；
    // 局部变量会在每个包重置，导致纳秒精度文件时间戳错误。
    for (;;) {
        // 块头 8 字节：type(4) + totalLen(4)；body = payload + 尾 4 字节。
        std::uint8_t hdr[8];
        const std::size_t n = std::fread(hdr, 1, sizeof(hdr), m_fp);
        if (n == 0) {
            m_eof = true;
            return std::nullopt;
        }
        if (n < sizeof(hdr)) {
            ++m_stats.skipped;
            m_eof = true;
            return std::nullopt;
        }
        // 块类型与总长按当前 section 字节序读（首个 section 小端已定）。
        const std::uint32_t blockType = readU32(hdr, m_pngSwap);
        std::uint32_t totalLen = readU32(hdr + 4, m_pngSwap);
        // 字节序误判兜底：总长不可能 <12 或 >256MB 时尝试切换字节序重读。
        if ((totalLen < 12 || totalLen > (1u << 28)) && !m_pngHaveIdb) {
            const std::uint32_t alt = swap32(readLe32(hdr + 4));
            if (alt >= 12 && alt <= (1u << 28)) {
                m_pngSwap = !m_pngSwap;
                totalLen = alt;
            } else {
                ++m_stats.skipped;
                m_eof = true;
                return std::nullopt;
            }
        }
        if (totalLen < 12 || totalLen > (1u << 28)) {
            ++m_stats.skipped;
            m_eof = true;
            return std::nullopt;
        }
        // body = 全部剩余（含尾 totalLen）：payload = bodyLen - 4。
        const std::size_t bodyLen = static_cast<std::size_t>(totalLen) - 8;
        std::vector<std::uint8_t> body(bodyLen);
        if (bodyLen > 0 && !readBytes(body.data(), bodyLen)) {
            ++m_stats.skipped;
            m_eof = true;
            return std::nullopt;
        }
        const std::size_t payloadLen = bodyLen >= 4 ? bodyLen - 4 : 0;

        if (blockType == 0x0A0D0D0Au) { // SHB：重定字节序
            if (payloadLen >= 16) {
                const std::uint32_t bom = readLe32(body.data());
                if (bom == 0x1A2B3C4Du)
                    m_pngSwap = false;
                else if (bom == 0x4D3C2B1Au)
                    m_pngSwap = true;
            }
            m_pngHaveIdb = false;
            m_pngTsResolPerSec = 1000000u;
            continue;
        }
        if (blockType == 0x00000001u) { // IDB
            if (payloadLen >= 8) {
                const std::uint16_t ltLe = static_cast<std::uint16_t>(
                    body[0] | (body[1] << 8));
                m_pngLinktype = m_pngSwap
                    ? static_cast<std::uint32_t>(
                          static_cast<std::uint16_t>((ltLe >> 8) | (ltLe << 8)))
                    : ltLe;
                m_pngSnaplen = readU32(body.data() + 4, m_pngSwap);
                m_linktype = m_pngLinktype;
                m_snaplen = m_pngSnaplen;
                m_stats.linktype = m_linktype;
                // 多 IDB 取最小（0=不限，不参与；首个非零直接采用）。
                if (m_pngSnaplen != 0
                    && (m_snaplenMin == 0 || m_pngSnaplen < m_snaplenMin))
                    m_snaplenMin = m_pngSnaplen;
                m_pngHaveIdb = true;
                // 解析 if_tsresol（option 9，1 字节：高位置 1 表 2 的幂，否则 10 的负幂）。
                std::size_t pos = 8;
                m_pngTsResolPerSec = 1000000u;
                while (pos + 4 <= payloadLen) {
                    const std::uint16_t c2 = static_cast<std::uint16_t>(
                        body[pos] | (body[pos + 1] << 8));
                    const std::uint16_t l2 = static_cast<std::uint16_t>(
                        body[pos + 2] | (body[pos + 3] << 8));
                    if (c2 == 0) // opt_endofopt
                        break;
                    pos += 4;
                    const std::size_t vlen = l2;
                    const std::size_t padded = (vlen + 3) & ~std::size_t(3);
                    if (pos + padded > payloadLen)
                        break;
                    if (c2 == 9 && vlen >= 1) {
                        const std::uint8_t v = body[pos];
                        if ((v & 0x80) == 0) {
                            // 10^-v 秒 → 每秒 10^v tick；v=6 → 1e6（微秒默认）
                            const int exp = v & 0x7F;
                            std::uint64_t ticks = 1;
                            for (int i = 0; i < exp && i < 18; ++i)
                                ticks *= 10;
                            m_pngTsResolPerSec = (ticks == 0) ? 1000000u : ticks;
                        } else {
                            // 2^-v 秒 → 每秒 2^v tick
                            const int exp = v & 0x7F;
                            m_pngTsResolPerSec = (exp >= 32) ? 1000000u : (1ull << exp);
                        }
                    }
                    pos += padded;
                }
            }
            continue;
        }
        if (blockType == 0x00000006u) { // EPB
            if (payloadLen < 20 || !m_pngHaveIdb) {
                ++m_stats.skipped;
                continue;
            }
            const std::uint32_t tsHigh = readU32(body.data() + 4, m_pngSwap);
            const std::uint32_t tsLow = readU32(body.data() + 8, m_pngSwap);
            const std::uint32_t caplen = readU32(body.data() + 12, m_pngSwap);
            const std::uint32_t origlen = readU32(body.data() + 16, m_pngSwap);
            if (caplen > (1u << 26) || 20 + caplen > payloadLen) {
                ++m_stats.skipped;
                continue;
            }
            RawPacket pkt;
            pkt.caplen = caplen;
            pkt.origlen = origlen;
            pkt.linktype = m_pngLinktype;
            pkt.truncated = caplen < origlen;
            const std::uint64_t ticks = (static_cast<std::uint64_t>(tsHigh) << 32) | tsLow;
            if (m_pngTsResolPerSec == 1000000u)
                pkt.timestampUs = ticks;
            else if (m_pngTsResolPerSec != 0)
                pkt.timestampUs = ticks * 1000000u / m_pngTsResolPerSec;
            pkt.data.assign(body.begin() + 20, body.begin() + 20 + caplen);
            if (pkt.truncated)
                ++m_stats.truncated;
            if (m_pngLinktype == kDltIeee80211Radio) {
                m_stats.hasRadiotap = true;
                if (auto rt = parseRadiotap(pkt.data)) {
                    pkt.rssiDbm = rt->rssiDbm;
                    pkt.freqMhz = rt->freqMhz;
                }
            }
            ++m_stats.packets;
            if (pkt.rssiDbm.has_value())
                ++m_stats.withSignal;
            return pkt;
        }
        // 其它块（ISB/PB/旧式等）：跳过计数。
        ++m_stats.skipped;
    }
}

// ---------------------------------------------------------------- PcapWriter --

bool PcapWriter::open(const std::filesystem::path& path, bool pcapng,
                      std::uint32_t linktype, std::uint32_t snaplen)
{
#ifdef _WIN32
    m_fp = _wfopen(path.c_str(), L"wb");
#else
    m_fp = std::fopen(path.c_str(), "wb");
#endif
    if (!m_fp) {
        m_error = "无法创建输出文件";
        return false;
    }
    m_pcapng = pcapng;
    // 归一化输出截断上限（0=不限→262144），write 按此钳制包数据，保证容器合法。
    m_snaplen = (snaplen == 0) ? 262144u : snaplen;
    if (m_pcapng) {
        // SHB（28 字节，section_len = -1 未指定）
        writeLe32(m_fp, 0x0A0D0D0A);
        writeLe32(m_fp, 28);
        writeLe32(m_fp, 0x1A2B3C4D);
        writeLe16(m_fp, 1);
        writeLe16(m_fp, 0);
        writeLe32(m_fp, 0xFFFFFFFFu);
        writeLe32(m_fp, 0xFFFFFFFFu);
        writeLe32(m_fp, 28);
        // IDB（20 字节，无选项）
        writeLe32(m_fp, 0x00000001);
        writeLe32(m_fp, 20);
        writeLe16(m_fp, static_cast<std::uint16_t>(linktype));
        writeLe16(m_fp, 0);
        writeLe32(m_fp, snaplen == 0 ? 262144u : snaplen);
        writeLe32(m_fp, 20);
    } else {
        // pcap 全局头（小端，微秒）
        writeLe32(m_fp, 0xA1B2C3D4u);
        writeLe16(m_fp, 2);
        writeLe16(m_fp, 4);
        writeLe32(m_fp, 0);
        writeLe32(m_fp, 0);
        writeLe32(m_fp, snaplen == 0 ? 262144u : snaplen);
        writeLe32(m_fp, linktype);
    }
    if (std::ferror(m_fp)) {
        m_error = "写入文件头失败";
        return false;
    }
    return true;
}

bool PcapWriter::write(const RawPacket& pkt)
{
    if (!m_fp)
        return false;
    // 输出容器截断钳制：超 snaplen 的包按上限截断（origlen 保持线上长度）。
    std::uint32_t outCap = pkt.caplen;
    if (outCap > m_snaplen)
        outCap = m_snaplen;
    if (outCap > pkt.data.size())
        outCap = static_cast<std::uint32_t>(pkt.data.size());
    if (m_pcapng) {
        const std::uint32_t pad = (4 - (outCap % 4)) % 4;
        const std::uint32_t totalLen = 32 + outCap + pad;
        writeLe32(m_fp, 0x00000006);
        writeLe32(m_fp, totalLen);
        writeLe32(m_fp, 0); // interface_id
        writeLe32(m_fp, static_cast<std::uint32_t>(pkt.timestampUs >> 32));
        writeLe32(m_fp, static_cast<std::uint32_t>(pkt.timestampUs & 0xFFFFFFFFu));
        writeLe32(m_fp, outCap);
        writeLe32(m_fp, pkt.origlen);
        if (outCap > 0)
            std::fwrite(pkt.data.data(), 1, outCap, m_fp);
        for (std::uint32_t i = 0; i < pad; ++i)
            std::fputc(0, m_fp);
        writeLe32(m_fp, totalLen);
    } else {
        const std::uint32_t sec = static_cast<std::uint32_t>(pkt.timestampUs / 1000000u);
        const std::uint32_t usec = static_cast<std::uint32_t>(pkt.timestampUs % 1000000u);
        writeLe32(m_fp, sec);
        writeLe32(m_fp, usec);
        writeLe32(m_fp, outCap);
        writeLe32(m_fp, pkt.origlen);
        if (outCap > 0)
            std::fwrite(pkt.data.data(), 1, outCap, m_fp);
    }
    return !std::ferror(m_fp);
}

void PcapWriter::close()
{
    if (m_fp) {
        std::fclose(m_fp);
        m_fp = nullptr;
    }
}

bool convertCaptureFile(const std::filesystem::path& src,
                        const std::filesystem::path& dst,
                        bool toPcapng,
                        PcapStats* statsOut,
                        const std::function<void(std::uint64_t, std::uint64_t)>& progress,
                        const std::function<bool()>& isCancelled)
{
    PcapReader reader(src);
    if (!reader.isOpen())
        return false;
    // 空文件也写合法空容器：linktype/snaplen 取构造时已知值（pcap 全局头；
    // pcapng 无 IDB 时 openPcapng 已兜底 linktype，snaplenMin 回退当前值）。
    std::uint32_t linktype = reader.linktype();
    std::uint32_t snaplen = reader.snaplen();
    std::error_code ec;
    const std::uint64_t fileSize = std::filesystem::file_size(src, ec);
    std::uint64_t doneBytes = 0;

    PcapWriter writer;
    // pcapng 源：先扫一遍取全文件最小 snaplen（多 IDB 取最小，0=不限不参与；
    // 单独 FILE* 预扫，主 reader 仍停在 SHB 后，输出头一次写对，不用回头改）。
    std::uint32_t outSnaplen = snaplen;
    if (reader.isPcapng()) {
        PcapReader scan(src);
        if (scan.isOpen()) {
            while (scan.next()) {
            }
            outSnaplen = scan.snaplenMin();
            if (linktype == 0)
                linktype = scan.linktype();
        }
    }
    // linktype 在首个 IDB/全局头已知（pcap 全局头 / pcapng 首个 IDB 前的包没有时
    // linktype=0：延迟到第一包出现再 open writer）。
    bool writerOpen = false;
    const auto ensureOpen = [&](std::uint32_t lt, std::uint32_t sl) {
        if (writerOpen)
            return true;
        if (!writer.open(dst, toPcapng, lt == 0 ? 127u : lt, sl == 0 ? 262144u : sl))
            return false;
        writerOpen = true;
        return true;
    };

    // pcap 全局头已知 linktype，可直接 open；pcapng 需等首个 IDB。
    if (!reader.isPcapng()) {
        if (!ensureOpen(linktype, snaplen))
            return false;
    }
    for (;;) {
        if (isCancelled && isCancelled())
            return false;
        auto pkt = reader.next();
        if (!pkt)
            break;
        if (!writerOpen) {
            // pcapng 首包到达：linktype 已定；输出头按预扫的最小 snaplen 一次写对。
            if (!ensureOpen(reader.linktype(), outSnaplen))
                return false;
        }
        if (!writer.write(*pkt))
            return false;
        doneBytes += pkt->caplen + 16;
        if (progress && ((reader.stats().packets & 0xFF) == 0))
            progress(doneBytes, ec ? 0 : fileSize);
    }
    if (!writerOpen) {
        // 空文件：写合法空容器（linktype 兜底 RADIOTAP；snaplen 用预扫最小值）。
        if (!ensureOpen(linktype == 0 ? 127u : linktype, outSnaplen))
            return false;
    }
    writer.close();
    if (statsOut)
        *statsOut = reader.stats();
    if (progress)
        progress(ec ? 0 : fileSize, ec ? 0 : fileSize);
    return true;
}

} // namespace wifitools::capture
