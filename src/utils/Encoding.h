#pragma once
#include <QByteArray>
#include <QString>
#include <QStringDecoder>

namespace wifitools {
namespace EncodingUtils {

/// 解码外部工具（hashcat/hcxpcapngtool 等子进程）的字节输出。
/// Windows 中文系统下子进程按控制台代码页(GBK)写中文路径/ESSID，
/// 直接 QString::fromUtf8 会得到乱码替换符。这里先按严格 UTF-8 解码，
/// 失败（说明是本地代码页字节）再回退 QLocal8Bit（Windows = ANSI 代码页）。
inline QString decodeProcessBytes(const QByteArray& ba)
{
    QStringDecoder dec(QStringConverter::Utf8);
    const QString utf8 = dec.decode(ba);
    return dec.hasError() ? QString::fromLocal8Bit(ba) : utf8;
}

} // namespace EncodingUtils
} // namespace wifitools