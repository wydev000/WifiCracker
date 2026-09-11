#include <QByteArray>
#include <QString>
#include <QTest>

#include "../src/utils/Encoding.h"

/// 回归：子进程输出编码解码（UTF-8 优先，GBK/本地代码页回退）。
/// 中文 Windows 下 hashcat 按控制台代码页(GBK)输出中文文件名/路径，
/// 直接 QString::fromUtf8 会产生乱码替换符。
class TestEncoding : public QObject {
    Q_OBJECT

private slots:
    void testUtf8Bytes()
    {
        // 标准 UTF-8 字节原样解码
        const QString decoded = wifitools::EncodingUtils::decodeProcessBytes(
            QByteArrayLiteral("\xE4\xB8\xAD\xE6\x96\x87"));
        QCOMPARE(decoded, QStringLiteral("中文"));
    }

    void testGbkBytesFallback()
    {
        // hashcat 在中文 Windows 实际输出的 GBK 字节（实测抓取）
        // "中文哈希" GBK: D6D0 CEC4 B9FE CFA3
        const QByteArray gbk = QByteArray::fromHex("D6D0CEC4B9FECFA3");
        const QString decoded =
            wifitools::EncodingUtils::decodeProcessBytes(gbk);
        QCOMPARE(decoded, QStringLiteral("中文哈希"));

        // "中文密码" GBK: D6D0 CEC4 C3DC C2EB
        const QString decoded2 =
            wifitools::EncodingUtils::decodeProcessBytes(
                QByteArray::fromHex("D6D0CEC4C3DCC2EB"));
        QCOMPARE(decoded2, QStringLiteral("中文密码"));
    }

    void testAsciiUnaffected()
    {
        const QByteArray ascii("Status...........: Running");
        QCOMPARE(wifitools::EncodingUtils::decodeProcessBytes(ascii),
                 QString::fromLatin1(ascii));
    }

    void testEmpty()
    {
        QVERIFY(wifitools::EncodingUtils::decodeProcessBytes(QByteArray()).isEmpty());
    }
};

QTEST_MAIN(TestEncoding)
#include "test_encoding.moc"