#pragma once

#include <filesystem>
#include <fstream>
#include <string>
#include <optional>
#include <string_view>
#include <cstdint>

namespace wifitools {

/// 流式二进制行读取器：\n / \r\n / 裸 \r 统一为分隔符，输出去掉行尾 \r，
/// 输出统一由上层写 \n。行内容按字节原样保留（含 \0）。
class DictLineReader {
public:
    static constexpr std::size_t kChunkBytes = 1u << 20; // 1 MiB

    explicit DictLineReader(const std::filesystem::path& p);
    ~DictLineReader();

    DictLineReader(const DictLineReader&) = delete;
    DictLineReader& operator=(const DictLineReader&) = delete;

    /// 下一行（去掉分隔符）；空行返回空 view（has_value 且 empty）
    /// 文件尾返回 nullopt。view 指向内部 m_line，调用下一次 next 前有效。
    std::optional<std::string_view> next();
    bool isOpen() const { return m_isOpen; }
    const std::string& error() const { return m_error; }
    /// 提前关闭底层文件句柄（Windows 下覆盖原文件前必须先释放读锁，
    /// 否则 part → src 的原子替换会因源文件被占用而失败）
    void close()
    {
        if (m_stream.is_open())
            m_stream.close();
    }
    std::uint64_t lineCount() const { return m_lineCount; }
    std::uint64_t bytesRead() const;

private:
    void fill();

    std::ifstream m_stream;
    bool m_isOpen = false;
    std::string m_error;
    std::string m_buf;
    std::size_t m_pos = 0;
    std::size_t m_size = 0;
    bool m_eof = false;
    bool m_finished = false;
    std::string m_line;
    std::uint64_t m_lineCount = 0;
    std::uint64_t m_totalStreamRead = 0;
};

} // namespace wifitools
