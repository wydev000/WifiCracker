#include <QByteArray>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QTest>

#include "../src/tools/HashcatRunner.h"
#include "../src/utils/Encoding.h"

namespace {

/// 去掉 StreamDecoder 的编码回退诊断行（它的内容在专门用例里逐条断言，
/// 其余用例只关心"文本解对没有"，不重复比对那行提示）
QString stripDecodeNote(const QString& text)
{
    static const QRegularExpression note(QStringLiteral("\\[解码\\][^\\n]*\\n"));
    QString out = text;
    out.remove(note);
    return out;
}

/// 诊断行的固定前缀（源码是 UTF-8，不能用 fromLatin1 读它）
QString noteTag()
{
    static const QString tag = QString::fromUtf8("[解码]");
    return tag;
}

int decodeNoteCount(const QString& text)
{
    return text.count(noteTag());
}

/// 取第一条诊断行（不含结尾 '\n'）
QString firstDecodeNote(const QString& text)
{
    const qsizetype start = text.indexOf(noteTag());
    if (start < 0)
        return {};
    return text.mid(start, text.indexOf(QLatin1Char('\n'), start) - start);
}

/// 按固定块长喂进去（最坏切分：1 = 逐字节），返回"已交付文本 + 收尾 flush"
QString decodeInChunks(const QByteArray& all, int step)
{
    wifitools::EncodingUtils::StreamDecoder dec;
    QString out;
    for (int i = 0; i < all.size(); i += step)
        out += dec.decode(all.mid(i, step));
    return out + dec.flush();
}

} // namespace

/// 回归：子进程输出编码解码（UTF-8 优先，GBK/本地代码页回退）。
/// 中文 Windows 下 hashcat 按控制台代码页(GBK)输出中文文件名/路径，
/// 直接 QString::fromUtf8 会产生乱码替换符。
///
/// 重点是 StreamDecoder：hashcat 合并后的 stdout+stderr 是**混合编码**的同一个流
/// （横幅/回显走控制台代码页，破解出的密码与 ESSID 走 UTF-8），所以编码必须
/// **按记录**判定，且交付结果与 readAll() 的块边界无关。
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

    /// 回归：子进程输出按 readAll() 的块交付，块边界会切在多字节字符中间。
    /// 逐块新建解码器会把「中文」的 6 字节拆成两半，各解出一个替换符。
    void testStreamDecoderSplitMultiByte()
    {
        wifitools::EncodingUtils::StreamDecoder dec;
        // "中文" = E4B8AD E69687，在第 3 字节后切开
        const QByteArray all = QByteArray("\xE4\xB8\xAD\xE6\x96\x87");
        const QByteArray first = all.left(3);
        const QByteArray second = all.mid(3);

        QString assembled = dec.decode(first);
        QVERIFY2(!assembled.contains(QChar(0xFFFD)),
                 "半截多字节序列不应被解成替换符");
        assembled += dec.decode(second);
        assembled += dec.flush();
        QCOMPARE(assembled, QStringLiteral("中文"));
    }

    /// 逐块 ASCII 与多字节混排，整体拼接结果必须与一次性解码完全一致
    void testStreamDecoderChunkedEqualsWhole()
    {
        const QByteArray all = QByteArray(
            "Hashmode: 22000 - WPA-PBKDF2-PMKID+EAPOL\xE4\xB8\xAD\xE6\x96\x87"
            "\xE9\xA6\x96\xE5\xAD\x97 done\n");

        // 每字节一块（最坏切分）与整块解码结果必须相同
        QCOMPARE(decodeInChunks(all, 1),
                 wifitools::EncodingUtils::decodeProcessBytes(all));
    }

    /// 混合编码同一个流：GBK 记录与 UTF-8 记录必须**逐记录各自判对**，
    /// 不能"整个进程一次性"判定（那等于谁先到谁赢，同一段字节两次运行可能
    /// 解出不同文本 —— 管道时序决定结果）。
    void testStreamDecoderMixedEncodingsPerRecord()
    {
        const QByteArray gbkZhong = QByteArray::fromHex("D6D0");   // GBK "中"
        const QByteArray utf8Zhong = QStringLiteral("中").toUtf8(); // UTF-8 "中"
        // rec1=GBK(4 字节, 偏移 0) rec2=UTF-8(5 字节, 偏移 4) rec3=GBK(偏移 9)
        const QByteArray stream = QByteArray("A") + gbkZhong + '\n'
                                  + QByteArray("B") + utf8Zhong + '\n'
                                  + QByteArray("C") + gbkZhong + '\n';

        for (int step : {1, 2, 3, 5, 7, 16, 4096}) {
            const QString out = decodeInChunks(stream, step);
            QVERIFY2(!out.contains(QChar(0xFFFD)),
                     qPrintable(QStringLiteral("块长 %1 出现替换符: %2")
                                    .arg(step).arg(out)));
            QCOMPARE(stripDecodeNote(out), QStringLiteral("A中\nB中\nC中\n"));
        }
    }

    /// 回归：分隔符紧跟在"已解完的记录"后面、且**下一条记录同块到达**时，
    /// 本记录剩下 0 字节。这时既不能 break 等下一块（否则分隔符被留给 flush()，
    /// 下一条记录的首字节被当成上一条记录的尾巴 → 整条按 UTF-8 解出替换符），
    /// 也不能拿空串去下编码判定。
    void testStreamDecoderRecordAfterSeparatorInSameChunk()
    {
        const QByteArray gbkZhong = QByteArray::fromHex("D6D0");
        const QByteArray utf8Zhong = QStringLiteral("中").toUtf8();
        // 三种前驱：UTF-8 记录 / GBK 记录 / 纯 ASCII 记录，后面接同块的 GBK 记录
        const QList<QByteArray> prefixes{ utf8Zhong + '\n', gbkZhong + '\n',
                                          QByteArray("plain") + '\n' };
        for (const QByteArray& prefix : prefixes) {
            const QByteArray stream = prefix + gbkZhong + '\n';
            for (int step : {1, 2, 3, 4, 7, 16, 4096}) {
                const QString out = decodeInChunks(stream, step);
                QVERIFY2(!out.contains(QChar(0xFFFD)),
                         qPrintable(QStringLiteral("块长 %1 出现替换符: %2")
                                        .arg(step).arg(out)));
                QCOMPARE(stripDecodeNote(out),
                         (prefix.startsWith("plain") ? QStringLiteral("plain\n")
                                                     : QStringLiteral("中\n"))
                             + QStringLiteral("中\n"));
            }
        }
    }

    /// 交付结果必须与块边界**完全无关**（含诊断行的位置/内容）：
    /// 同一条流按 1/2/3/5/7/16/4096 字节切分，拼起来要一个字都不差
    void testStreamDecoderChunkSizeIndependent()
    {
        const QByteArray gbk = QByteArray::fromHex("D6D0CEC4C3DCC2EB"); // 中文密码
        const QByteArray utf8 = QStringLiteral("已破解：中文密码").toUtf8();
        const QByteArray stream = gbk + '\n' + QByteArray("plain ascii\n")
                                  + utf8 + '\n' + gbk + "\r" + utf8 + '\n';

        const QString reference = decodeInChunks(stream, 4096);
        for (int step : {1, 2, 3, 4, 5, 7, 8, 11, 16, 33, 64, 4096}) {
            QCOMPARE(decodeInChunks(stream, step), reference);
        }
        QCOMPARE(stripDecodeNote(reference),
                 QStringLiteral("中文密码\nplain ascii\n已破解：中文密码\n"
                                "中文密码\r已破解：中文密码\n"));
    }

    /// 穷举扫描：7 种记录形态 × 块长 1..32 与整块，输出必须**逐字符相同**
    /// （含诊断行位置）。这里刻意收录了三种曾经踩过的坑：
    ///  1. ASCII 前缀 + GBK 记录 —— 诊断行必须落在前缀**之后**（前缀逐块即到
    ///     即发，不先交出就会随块边界前后漂移）；
    ///  2. CRLF 混排 —— '\r' 收尾的记录，下一条以 '\n' 开头（空记录）；
    ///  3. 完全没有分隔符的尾巴 —— 只能靠 flush() 收尾。
    void testStreamDecoderAllChunkSizesAgree()
    {
        const QByteArray gbk = QByteArray::fromHex("D6D0CEC4C3DCC2EB");   // 中文密码
        const QByteArray gbk2 = QByteArray::fromHex("B2E2CAD4");            // 字典
        const QByteArray u8 = QStringLiteral("已破解：中文密码").toUtf8();
        const QByteArray u8b = QStringLiteral("测试").toUtf8();
        const QList<QByteArray> streams{
            gbk + '\n' + QByteArray("plain ascii\n") + u8 + '\n' + gbk + "\r" + u8 + '\n',
            QByteArray("A") + gbk + '\n' + QByteArray("B") + u8b + '\n'
                + QByteArray("C") + gbk + '\n',
            u8b + '\r' + gbk2 + "\r" + gbk2 + "\r",
            QByteArray("hashcat: 22000\n") + gbk2 + '\n' + QByteArray("\n")
                + u8b + "\r\n",
            gbk + "\r\n" + u8 + "\r\n" + gbk2 + "\r\n",
            QByteArray("no separator at all ") + gbk,
            u8 + '\n' + u8 + '\n' + gbk + '\n' + QByteArray("tail") + gbk2,
        };
        for (qsizetype i = 0; i < streams.size(); ++i) {
            const QByteArray& stream = streams.at(i);
            const QString reference = decodeInChunks(stream, 1 << 20);
            QVERIFY2(!reference.contains(QChar(0xFFFD)),
                     qPrintable(QStringLiteral("流 %1 整块解码就出了替换符").arg(i)));
            for (int step = 1; step <= 32; ++step) {
                const QString out = decodeInChunks(stream, step);
                QVERIFY2(out == reference,
                         qPrintable(QStringLiteral("流 %1 块长 %2 与整块不一致")
                                        .arg(i).arg(step)));
            }
        }
        // 诊断行必须跟在同一条记录的 ASCII 前缀后面（不是记录文本前面）
        const QString oneShot = decodeInChunks(QByteArray("A") + gbk + '\n', 1 << 20);
        QCOMPARE(decodeNoteCount(oneShot), 1);
        QVERIFY(oneShot.startsWith(QStringLiteral("A") + noteTag()));
    }

    /// 本地代码页（GBK）流式路径：确认判定为非 UTF-8 后，跨块字节仍能正确还原。
    /// 关键回归：GBK 双字节汉字的首字节若落在上一个块里，回退时不能被丢掉。
    /// 交付时机：整条记录收齐（分隔符到齐或 flush）才整条发出 —— 跨块喂给
    /// QStringDecoder 会在 finalize 时**静默吞字**（Qt CP936 状态机把已完整、
    /// 只等后继字节定音的那个字押在自己 lookahead 里，finalize 看不见它）。
    void testStreamDecoderGbkAcrossChunks()
    {
        wifitools::EncodingUtils::StreamDecoder dec;
        // "中文密码" GBK: D6D0 CEC4 C3DC C2EB，每字节一块（GBK 双字节也会被切开）
        const QByteArray gbk = QByteArray::fromHex("D6D0CEC4C3DCC2EB");
        QString assembled;
        for (int i = 0; i < gbk.size(); ++i)
            assembled += dec.decode(gbk.mid(i, 1));
        assembled += dec.flush();
        QCOMPARE(stripDecodeNote(assembled), QStringLiteral("中文密码"));
        QVERIFY(!assembled.contains(QChar(0xFFFD)));
    }

    /// GBK 双字节汉字正好跨块（首字节单独一块），回退本地代码页时不得丢首字节
    void testStreamDecoderGbkLeadByteAloneInChunk()
    {
        wifitools::EncodingUtils::StreamDecoder dec;
        QString assembled = dec.decode(QByteArray::fromHex("D6")); // 「中」首字节
        assembled += dec.decode(QByteArray::fromHex("D0CEC4"));  // 剩余 + 「文」
        assembled += dec.flush();
        QCOMPARE(stripDecodeNote(assembled), QStringLiteral("中文"));
    }

    /// 本地代码页记录按**完整字符边界**增量交付：可以早交，但绝不能吐出半个字符。
    ///
    /// 2026-09-26 行为变更：原实现是"本地代码页记录一律等分隔符到齐才整条发出"。
    /// 那在字典缓存构建期是致命的 —— 整段是几万个进度点粘在一起、既无 \n 也无 \r
    /// 的单个巨型记录，分隔符要等到进程收尾才出现，状态栏进度就全程冻住、
    /// 只在点停止后一次性刷新（真机路径含中文 → 必判本地代码页 → 必现）。
    /// 现在改为按 CP936 字符宽度正向切、收齐一批就交一批。
    void testStreamDecoderLocalRecordNeverSplitsCharacter()
    {
        wifitools::EncodingUtils::StreamDecoder dec;
        const QByteArray gbkLine = QByteArray("hash: ")
                                   + QByteArray::fromHex("D6D0CEC4") + '\n';
        QString out;
        for (qsizetype i = 0; i < gbkLine.size(); ++i) {
            const QString step = stripDecodeNote(dec.decode(gbkLine.mid(i, 1)));
            // 关键：逐字节喂也不能漏出半个 GBK 字符（替换符）
            QVERIFY2(!step.contains(QChar(0xFFFD)),
                     "半个 GBK 字符被提前吐出（U+FFFD 泄漏）");
            out += step;
        }
        out += dec.flush();
        QCOMPARE(stripDecodeNote(out), QStringLiteral("hash: 中文\n"));
    }

    /// 状态屏用 '\r' 重绘（无 '\n'），'\r' 同样是记录边界，且边界后**重新判定**编码
    void testStreamDecoderCarriageReturnResetsDecision()
    {
        const QByteArray gbk = QByteArray::fromHex("D6D0CEC4"); // GBK 中文
        const QByteArray utf8 = QStringLiteral("中文").toUtf8();
        wifitools::EncodingUtils::StreamDecoder dec;
        const QString out = dec.decode(gbk + '\r' + utf8 + '\r') + dec.flush();
        QCOMPARE(stripDecodeNote(out), QStringLiteral("中文\r中文\r"));
        QCOMPARE(decodeNoteCount(out), 1); // 只在第一次回退时报一次
    }

    /// 回退诊断必须带**流内字节偏移**（否则无从判断是哪一段输出被判成了本地代码页），
    /// 且不能含 ':' —— PipelineRunner::parseCrackLine 按首个 ':' 拆 hashcat 状态键，
    /// 诊断行混进去只会添乱
    void testStreamDecoderDiagnosticContent()
    {
        const QByteArray gbkZhong = QByteArray::fromHex("D6D0");
        const QByteArray stream = QByteArray("A") + gbkZhong + '\n'
                                  + QByteArray("B")
                                  + QStringLiteral("中").toUtf8() + '\n'
                                  + QByteArray("C") + gbkZhong + '\n';
        const QString out = decodeInChunks(stream, 1);
        QCOMPARE(decodeNoteCount(out), 2); // 每次"UTF-8 → 本地代码页"切换报一次
        QVERIFY2(out.contains(QStringLiteral("流偏移 0 字节")),
                 qPrintable(out));   // 第一条 GBK 记录起点
        QVERIFY2(out.contains(QStringLiteral("流偏移 9 字节")),
                 qPrintable(out));   // 第二条 GBK 记录起点（4+5）
        const QString note = firstDecodeNote(out);
        QVERIFY2(!note.contains(QLatin1Char(':')),
                 qPrintable(QStringLiteral("诊断行不能含 ':': %1").arg(note)));
    }

    /// 复位后（模拟下一轮子进程输出）必须能重新按 UTF-8 流式解码：
    /// 上一次判定为本地代码页不能"传染"到下一段
    void testStreamDecoderFlushResetsCodec()
    {
        wifitools::EncodingUtils::StreamDecoder dec;
        // 记录没结束、且末尾差半个字：decode 扣住不发，flush 显式报截断
        QCOMPARE(stripDecodeNote(dec.decode(QByteArray::fromHex("D6"))), QString());
        QCOMPARE(dec.flush(), QString(QChar(0xFFFD)));
        // 复位后再来一段 UTF-8：仍按 UTF-8 解
        QCOMPARE(dec.decode(QByteArray("\xE4\xB8\xAD\xE6\x96\x87")),
                 QStringLiteral("中文"));
        QVERIFY(dec.flush().isEmpty());
        // 复位后再来一段 GBK：仍按本地代码页解（判定确实重新判了）。
        // 注意现在是**按完整字符边界增量交付**，decode() 当场就交出"中文"，
        // flush() 不再有任何残留。
        QCOMPARE(stripDecodeNote(dec.decode(QByteArray::fromHex("D6D0CEC4"))),
                 QStringLiteral("中文"));
        QVERIFY(dec.flush().isEmpty());
    }

    /// 进程被截断：末尾半截序列显式交出替换符，不静默丢字节
    void testStreamDecoderTruncatedTail()
    {
        wifitools::EncodingUtils::StreamDecoder dec;
        QString assembled = dec.decode(QByteArray("run"));
        assembled += dec.decode(QByteArray("\xE4\xB8")); // 半截 3 字节序列
        assembled += dec.flush();
        QCOMPARE(assembled, QStringLiteral("run") + QChar(0xFFFD));
    }

    /// 截断在 GBK 双字节汉字中间：同样显式报出来（不丢，也不当 UTF-8 硬解）
    void testStreamDecoderTruncatedGbkTail()
    {
        wifitools::EncodingUtils::StreamDecoder dec;
        QString assembled = dec.decode(QByteArray("run"));
        assembled += dec.decode(QByteArray::fromHex("D6")); // 「中」首字节，没了后继
        assembled += dec.flush();
        QCOMPARE(assembled, QStringLiteral("run") + QChar(0xFFFD));
    }

    /// flush() 幂等且清空缓冲：重复收尾不会重复吐内容
    void testStreamDecoderFlushIsIdempotent()
    {
        wifitools::EncodingUtils::StreamDecoder dec;
        dec.decode(QByteArray("abc"));
        QCOMPARE(dec.flush(), QString());
        QVERIFY(dec.flush().isEmpty());
        QCOMPARE(dec.decode(QByteArray("def")), QStringLiteral("def"));
    }

    /// buildArgs：outFile 为空时**整个 -o 都不传**。
    /// 回归：原来无条件输出 `-o ""`，hashcat 会去写一个空文件名（Windows 上直接
    /// 创建失败），"只破解不导出"的用法根本跑不起来。potfile 同理。
    void testBuildArgsOmitsEmptyOutputPaths()
    {
        wifitools::HashcatConfig cfg;
        const QStringList noOut = wifitools::HashcatRunner::buildArgs(
            cfg, "C:/wd/a.hc22000", "C:/wd/dict.txt", "");
        QVERIFY2(!noOut.contains(QStringLiteral("-o")),
                 qPrintable(noOut.join(QLatin1Char(' '))));
        QVERIFY2(!noOut.contains(QStringLiteral("--potfile-path")),
                 qPrintable(noOut.join(QLatin1Char(' '))));
        // 字典参数走原生反斜杠（命中 hashcat 字典索引的关键，见 PathUtils::toNativeSeparators）
        QCOMPARE(noOut.last(), QStringLiteral("C:\\wd\\dict.txt"));

        // 非空时 -o 成对出现（不能只剩参数名）
        const QStringList withOut = wifitools::HashcatRunner::buildArgs(
            cfg, "C:/wd/a.hc22000", "C:/wd/dict.txt", "C:/wd/out.txt");
        const qsizetype oIdx = withOut.indexOf(QStringLiteral("-o"));
        QVERIFY(oIdx > 0);
        QCOMPARE(withOut.at(oIdx + 1), QStringLiteral("C:/wd/out.txt"));

        // potfile 非空时同样成对出现
        cfg.potfilePath = "C:/wd/x.potfile";
        const QStringList withPot = wifitools::HashcatRunner::buildArgs(
            cfg, "C:/wd/a.hc22000", "C:/wd/dict.txt", "C:/wd/out.txt");
        const qsizetype pIdx = withPot.indexOf(QStringLiteral("--potfile-path"));
        QVERIFY(pIdx > 0);
        QCOMPARE(withPot.at(pIdx + 1), QStringLiteral("C:/wd/x.potfile"));
    }

    /// joinCommand 必须实现 **Windows 反解析规则**（CommandLineToArgvW），
    /// 否则"预览/日志可原样复制粘贴到命令行"是假的：
    /// 含空格/引号/为空的参数要整体加引号，参数内的 " 写成 \"，
    /// 收尾引号前的 \ 必须成对（否则末尾的 \ 会把收尾引号吃掉，整条命令引号错位）。
    void testJoinCommandWindowsQuoting()
    {
        using wifitools::HashcatRunner;
        // 无需转义 → 原样
        QCOMPARE(HashcatRunner::joinCommand({ QStringLiteral("hashcat"),
                                             QStringLiteral("-m"),
                                             QStringLiteral("22000") }),
                 QStringLiteral("hashcat -m 22000"));
        // 含空格 → 整体加引号
        QCOMPARE(HashcatRunner::joinCommand({ QStringLiteral("-o"),
                                             QStringLiteral("C:/my dir/out.txt") }),
                 QStringLiteral("-o \"C:/my dir/out.txt\""));
        // 空参数 → 显式空引号（少了它，这个参数就没了）
        QCOMPARE(HashcatRunner::joinCommand({ QStringLiteral("--x"),
                                             QString() }),
                 QStringLiteral("--x \"\""));
        // 以 \ 结尾的目录字典（回归：渲染成 "D:\my dicts\" 会被 cmd 重解析错，
        // 末尾反斜杠必须与收尾引号成对）
        QCOMPARE(HashcatRunner::joinCommand({ QStringLiteral("D:\\my dicts\\") }),
                 QString::fromLatin1("\"D:\\my dicts\\\\\""));
        // 内部反斜杠不是转义序列 → 不加倍
        QCOMPARE(HashcatRunner::joinCommand({ QStringLiteral("C:\\my dicts\\d.txt") }),
                 QString::fromLatin1("\"C:\\my dicts\\d.txt\""));
        // 内嵌引号 → 转义成反斜杠 + 引号
        QCOMPARE(HashcatRunner::joinCommand({ QStringLiteral("a b\"c") }),
                 QString::fromLatin1("\"a b\\\"c\""));
        // 反斜杠紧跟引号：2n 个 \ + " 才表示 n 个 \ + 一个 "
        // （注意是"紧跟"——上面 a\b"c 的 \ 后面是 b，属于普通字符，不加倍）
        QCOMPARE(HashcatRunner::joinCommand({ QStringLiteral("a\\\"c") }),
                 QString::fromLatin1("\"a\\\\\\\"c\""));
        // 不含空格的末尾反斜杠无需加引号，也不该被加倍
        QCOMPARE(HashcatRunner::joinCommand({ QStringLiteral("C:\\dir\\") }),
                 QStringLiteral("C:\\dir\\"));
    }

    /// splitExtraArgs 明确**不支持反斜杠转义**（头注释已写明）：
    /// 反斜杠按普通字符保留，Windows 路径原样通过
    void testSplitExtraArgsBackslashIsLiteral()
    {
        using wifitools::HashcatRunner;
        QCOMPARE(HashcatRunner::splitExtraArgs(
                     QStringLiteral("--potfile-path C:\\x\\y.potfile")),
                 (QStringList{ QStringLiteral("--potfile-path"),
                               QStringLiteral("C:\\x\\y.potfile") }));
        // \" 不构成转义：引号照常当引号解析，反斜杠留在参数里
        QCOMPARE(HashcatRunner::splitExtraArgs(QString::fromLatin1("--x C:\\dir\\\"a\"")),
                 (QStringList{ QStringLiteral("--x"),
                               QStringLiteral("C:\\dir\\a") }));
    }
};

QTEST_MAIN(TestEncoding)
#include "test_encoding.moc"
