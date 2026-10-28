#pragma once

// 字典过滤的行内容检查：UTF-8 字符数 + 汉字判定（header-only 纯函数）。
//
// 为什么需要它：过滤的「长度」口径必须是**字符数**而不是字节数
//（用户按「几位密码」思考，`密码abc` 是 5 位而不是 7 字节），
// 「汉字」判定必须覆盖 CJK 扩展区且**不把中文标点算成汉字**。
// 判定集中在两个纯函数里，便于单测钉死（test_dict_text.cpp）。
//
// ⚠️ 非法 UTF-8 的处理原则（贯穿全文件）：
//   **消费 1 字节、计 1 字符、hasInvalid=true，不抛异常、不丢行**。
//   字典文件是任意的二进制流，为了一个坏字节丢掉整行是不可接受的；
//   「字符数」在这种情况下退化成「字节数」，但过滤功能本身照常跑完。

#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

#include <QString>
#include <QStringConverter>
#include <QStringDecoder>

namespace wifitools::dicttext {

/// 一行的检查结果
struct LineInfo {
    std::uint64_t chars = 0;  ///< UTF-8 字符数（非法序列按 1 字节 = 1 字符兜底）
    bool hasCjk = false;     ///< 是否含 CJK 表意文字
    bool hasInvalid = false; ///< 是否遇到过非法 UTF-8 序列
};

/// CJK 统一表意文字判定。
///
/// 收录：扩展 A、扩展 B 片段、常用区、兼容表意文字。
/// ⚠️ **不收录**：
///   * U+3000–U+303F（CJK 符号与标点）—— 中文标点不是汉字，
///     「只保留含汉字的密码」不该留下 `，` `。` `「」` 这类行；
///   * U+FF00–U+FFEF（全角/半角）—— 同理；
///   * U+3007（〇）—— 数字零，不是表意文字。
inline bool isCjkCodePoint(std::uint32_t cp)
{
    return (cp >= 0x3400 && cp <= 0x4DBF)      // 扩展 A
        || (cp >= 0x4E00 && cp <= 0x9FFF)      // 常用区
        || (cp >= 0xF900 && cp <= 0xFAFF)      // 兼容表意文字
        || (cp >= 0x20000 && cp <= 0x2A6DF);   // 扩展 B 片段
}

/// 单遍解码一行：chars = UTF-8 字符数，hasCjk = 含 CJK 表意文字。
///
/// 快速路径：全 ASCII 行直接 chars = size、hasCjk = false、hasInvalid = false
/// （memchr 找 ≥0x80 的字节，找不到就走这条），避免对绝大多数英文字典逐字节解码。
inline LineInfo inspectLine(std::string_view line)
{
    LineInfo info;
    const char* p = line.data();
    const char* const end = p + line.size();

    // 快速路径：全 ASCII（**所有**字节都 < 0x80）。
    // ⚠️ 这里不能写成 memchr(p, '\x80', n) 去找 0x80 那个字节——高字节有 0x80..0xFF
    // 共 128 个值，「你」= E4 BD A0 就不含 0x80，那样绝大多数中文字典行会被误判成
    // 纯 ASCII（hasCjk 恒 false、hasInvalid 恒 false、字符数 == 字节数）。
    bool ascii = true;
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (static_cast<unsigned char>(p[i]) >= 0x80) {
            ascii = false;
            break;
        }
    }
    if (ascii) {
        info.chars = line.size();
        return info;
    }

    while (p < end) {
        const auto b0 = static_cast<unsigned char>(*p);
        if (b0 < 0x80) {
            ++info.chars;
            ++p;
            continue;
        }

        // 按首字节定长度：0xC0-0xDF → 2，0xE0-0xEF → 3，0xF0-0xF4 → 4
        int len = 0;
        std::uint32_t cp = 0;
        if (b0 >= 0xC2 && b0 <= 0xDF) {        // 0xC0/0xC1 是过长编码，非法
            len = 2;
            cp = b0 & 0x1Fu;
        } else if (b0 >= 0xE0 && b0 <= 0xEF) {
            len = 3;
            cp = b0 & 0x0Fu;
        } else if (b0 >= 0xF0 && b0 <= 0xF4) { // F5+ 超出 Unicode 上限
            len = 4;
            cp = b0 & 0x07u;
        } else {
            // 孤立续字节(0x80–0xBF) / 0xC0 / 0xC1 / 0xF5–0xFF
            ++info.chars;
            info.hasInvalid = true;
            ++p;
            continue;
        }

        if (end - p < len) {
            // 序列被行尾截断：兜底按 1 字节计
            ++info.chars;
            info.hasInvalid = true;
            ++p;
            continue;
        }
        bool ok = true;
        std::uint32_t acc = cp;
        for (int i = 1; i < len; ++i) {
            const auto b = static_cast<unsigned char>(p[i]);
            if ((b & 0xC0) != 0x80) { // 必须是续字节
                ok = false;
                break;
            }
            acc = (acc << 6) | (b & 0x3Fu);
        }
        // 过长编码与代理区（U+D800–U+DFFF）也要拒绝
        if (ok) {
            if ((len == 3 && acc < 0x800) || (len == 4 && acc < 0x10000)
                || (acc >= 0xD800 && acc <= 0xDFFF) || acc > 0x10FFFF)
                ok = false;
        }
        if (!ok) {
            ++info.chars;
            info.hasInvalid = true;
            ++p;
            continue;
        }

        if (isCjkCodePoint(acc))
            info.hasCjk = true;
        ++info.chars;
        p += len;
    }
    return info;
}

/// 自动识别单行编码并确保转换为标准 UTF-8 字符串：
/// 1. 若首行含 UTF-8 BOM (\xEF\xBB\xBF)，自动剥离；
/// 2. 快速路径：全 ASCII 直接返回；
/// 3. 合法 UTF-8 且无非法序列，直接返回；
/// 4. 出现非法 UTF-8（如 Windows 下常见的 GBK/ANSI 编码），自动转为 UTF-8。
inline std::string ensureUtf8(std::string_view line)
{
    // 剥离可能存在的 UTF-8 BOM
    if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF
        && static_cast<unsigned char>(line[1]) == 0xBB
        && static_cast<unsigned char>(line[2]) == 0xBF) {
        line.remove_prefix(3);
    }

    if (line.empty())
        return {};

    // 检查是否全 ASCII 或合法 UTF-8
    const LineInfo info = inspectLine(line);
    if (!info.hasInvalid) {
        return std::string(line);
    }

    // 含有非法 UTF-8 字节（通常是 GBK/GB18030/ANSI）
    // 优先尝试 GB18030 解码（覆盖 GBK、GB2312）
    static const auto gbkDecoderAvailable = [] {
        QStringDecoder d("GB18030");
        return d.isValid();
    }();

    QString text;
    if (gbkDecoderAvailable) {
        QStringDecoder gbk("GB18030");
        text = gbk.decode(QByteArrayView(line.data(), static_cast<qsizetype>(line.size())));
        if (gbk.hasError()) {
            text = QString::fromLocal8Bit(line.data(), static_cast<qsizetype>(line.size()));
        }
    } else {
        text = QString::fromLocal8Bit(line.data(), static_cast<qsizetype>(line.size()));
    }

    const QByteArray utf8Bytes = text.toUtf8();
    return std::string(utf8Bytes.constData(), static_cast<std::size_t>(utf8Bytes.size()));
}

} // namespace wifitools::dicttext