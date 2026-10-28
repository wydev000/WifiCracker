#include "DictLineReader.h"

namespace wifitools {

DictLineReader::DictLineReader(const std::filesystem::path& p)
{
    m_stream.open(p, std::ios::binary);
    if (!m_stream.is_open()) {
        m_isOpen = false;
        m_error = "Failed to open file";
        return;
    }
    m_isOpen = true;
    m_buf.resize(kChunkBytes);
    m_pos = 0;
    m_size = 0;
    m_eof = false;
    m_finished = false;
}

DictLineReader::~DictLineReader() = default;

void DictLineReader::fill()
{
    if (m_eof)
        return;
    m_stream.read(m_buf.data(), static_cast<std::streamsize>(m_buf.size()));
    const auto n = m_stream.gcount();
    if (n <= 0) {
        m_size = 0;
        m_pos = 0;
        m_eof = true;
        return;
    }
    m_totalStreamRead += static_cast<std::uint64_t>(n);
    m_size = static_cast<std::size_t>(n);
    m_pos = 0;
    if (m_stream.eof())
        m_eof = true;
}

std::uint64_t DictLineReader::bytesRead() const
{
    const std::size_t unconsumed = (m_size >= m_pos) ? (m_size - m_pos) : 0;
    if (m_totalStreamRead >= unconsumed)
        return m_totalStreamRead - unconsumed;
    return m_totalStreamRead;
}

std::optional<std::string_view> DictLineReader::next()
{
    if (!m_isOpen || m_finished)
        return std::nullopt;

    m_line.clear();
    bool started = false; // 是否消费过任何内容字节
    bool gotLine = false; // 是否遇到分隔符

    for (;;) {
        if (m_pos >= m_size) {
            if (m_eof)
                break;
            fill();
            if (m_pos >= m_size) {
                if (m_eof)
                    break;
                continue;
            }
        }
        const char c = m_buf[m_pos++];
        if (c == '\n') {
            gotLine = true;
            started = true;
            break;
        }
        if (c == '\r') {
            // \r 可能是 \r\n 的一半：向后看一个字节，跨块时先补一块
            if (m_pos >= m_size && !m_eof)
                fill();
            if (m_pos < m_size && m_buf[m_pos] == '\n')
                ++m_pos; // \r\n 算一个分隔符
            gotLine = true;
            started = true;
            break;
        }
        m_line.push_back(c);
        started = true;
    }

    if (gotLine) {
        ++m_lineCount;
        return std::string_view(m_line.data(), m_line.size());
    }
    // 走到这里：EOF 且没再遇到分隔符
    if (!started && m_line.empty()) {
        m_finished = true;
        return std::nullopt;
    }
    ++m_lineCount;
    m_finished = true;
    return std::string_view(m_line.data(), m_line.size());
}

} // namespace wifitools
