#pragma once

// pcap / pcapng 流式读写（纯 C++，无 Qt 依赖）。
//
// 读：PcapReader（pcap 全局头 + 包头 / pcapng SHB/IDB/EPB），大小端 + 纳秒，流式 O(1)。
// 写：PcapWriter（互转：原样搬运包数据，保留 radiotap；pcapng→pcap 多 IDB 取最小
//     snaplen 截断、纳秒降级、非 EPB 块与接口注释丢弃，计数进 stats）。
//
// radiotap 头内嵌在包数据里，搬运即保留；过滤/信号解析走 RadiotapParser/Dot11Parser。

#include "CaptureTypes.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace wifitools::capture {

/// 轻量魔数抽查（转换页"坏文件只拒该文件"的校验规则）。
/// 返回空串=通过，非空=原因。
std::string sniffCaptureFile(const std::filesystem::path& path, CaptureFormat fmt);

/// pcap 全局头魔数（4 种）：a1b2c3d4（us）/ a1b23c4d（ns）+ 字节序变体。
bool isPcapMagic(std::uint32_t magic);
/// pcapng SHB 魔数 0x0A0D0D0A（小端 Section Header Block type）。
bool isPcapngMagic(const std::uint8_t head[4]);

class PcapReader {
public:
    explicit PcapReader(const std::filesystem::path& path);
    ~PcapReader();
    PcapReader(const PcapReader&) = delete;
    PcapReader& operator=(const PcapReader&) = delete;

    bool isOpen() const { return m_ok; }
    std::string error() const { return m_error; }
    bool isPcapng() const { return m_pcapng; }
    std::uint32_t linktype() const { return m_linktype; }
    std::uint32_t snaplen() const { return m_snaplen; }
    /// 全文件最小 snaplen（pcapng 多 IDB 取最小；pcap 即全局头 snaplen；
    /// IDB snaplen=0 视为不限，不参与取最小；无 IDB 时回退 snaplen()）。
    std::uint32_t snaplenMin() const;

    /// 读下一包；返回 nullopt = EOF 或不可恢复错误（查 error()/stats()）。
    /// 越界/截断包按跳过计数，不中断整文件。
    std::optional<RawPacket> next();

    const PcapStats& stats() const { return m_stats; }

private:
    bool openPcap();
    bool openPcapng();
    std::optional<RawPacket> nextPcap();
    std::optional<RawPacket> nextPcapng();
    bool readBytes(std::uint8_t* dst, std::size_t n);

    std::FILE* m_fp = nullptr;
    bool m_ok = false;
    bool m_pcapng = false;
    bool m_swap = false;      ///< pcap 大小端交换
    bool m_nano = false;      ///< pcap 纳秒精度
    bool m_eof = false;
    std::string m_error;
    std::uint32_t m_linktype = 0;
    std::uint32_t m_snaplen = 0;
    PcapStats m_stats;
    // pcapng 当前 section 状态
    bool m_pngSwap = false;
    std::uint32_t m_pngSnaplen = 0;
    std::uint32_t m_pngLinktype = 0;
    bool m_pngHaveIdb = false;
    std::uint64_t m_pngTsResolPerSec = 1000000u; ///< 当前 IDB 时间戳精度（每秒 tick）
    std::uint32_t m_snaplenMin = 0; ///< 全文件最小 snaplen（0=不限/未见，不参与取最小）
};

class PcapWriter {
public:
    PcapWriter() = default;
    ~PcapWriter() { close(); }
    PcapWriter(const PcapWriter&) = delete;
    PcapWriter& operator=(const PcapWriter&) = delete;

    /// 打开输出（pcapng=true 写 pcapng SHB+IDB+EPB，否则写 pcap 全局头）。
    /// linktype/snaplen 取自源（pcapng→pcap 多 IDB 时取最小 snaplen，由调用方传入）。
    bool open(const std::filesystem::path& path, bool pcapng,
              std::uint32_t linktype, std::uint32_t snaplen);
    bool write(const RawPacket& pkt);
    void close();
    bool isOpen() const { return m_fp != nullptr; }
    std::string error() const { return m_error; }

private:
    std::FILE* m_fp = nullptr;
    bool m_pcapng = false;
    std::uint32_t m_snaplen = 262144u; ///< 输出容器声明的截断上限（open 时归一化，write 钳制用）
    std::string m_error;
};

/// 互转一整个文件（自研抓包互转：原样搬运包数据，保留 radiotap；包序不变）。
/// toPcapng=false → 写 pcap；true → 写 pcapng。
/// progress(doneBytes, totalBytes) 可空；isCancelled 可空。
/// 返回 true=成功；stats 供结果表说明列（truncated/skipped 计数）。
bool convertCaptureFile(const std::filesystem::path& src,
                        const std::filesystem::path& dst,
                        bool toPcapng,
                        PcapStats* statsOut = nullptr,
                        const std::function<void(std::uint64_t, std::uint64_t)>& progress = {},
                        const std::function<bool()>& isCancelled = {});

} // namespace wifitools::capture
