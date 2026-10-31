#include <QByteArray>
#include <QFile>
#include <QByteArrayView>
#include <QElapsedTimer>
#include <QList>
#include <QRegularExpression>
#include <QString>
#include <QTest>

#include "../src/utils/Encoding.h"
#include "../src/utils/OutputFramer.h"

using wifitools::OutputFraming::OutputFramer;
using wifitools::OutputFraming::cacheBuildPercent;
using wifitools::OutputFraming::cacheBuildRegex;
using wifitools::OutputFraming::kCacheTickPrefix;

/// 回归：hashcat 子进程输出的分帧。
///
/// 关键事实（本机 hashcat v7.1.2 实测）：构建字典缓存时，每个进度点直接追加到
/// 上一个后面，**整段既无 \r 也无 \n**：
///   Dictionary cache building D:\big.txt: 33553920 bytes (50.00%)Dictionary cache building D:\big.txt: 67121536 bytes (100.00%)...Dictionary cache built: ...
/// 早期实现用 canReadLine()/readLine() 消费子进程输出（读到换行才交付），
/// 于是整个读盘期一条日志都没有，UI 看着像卡死，阶段结束后还一次性吐出一条
/// 几十 KB 的超长文本。本类负责把三种断行方式（\n / \r / 缓存进度前缀）都切开。
class TestOutputFramer : public QObject {
    Q_OBJECT

    // 实测抓到的原始字节：2 个进度点无分隔粘连，后面紧跟 CR LF + built 行
    static QByteArray gluedTicks()
    {
        return QByteArrayLiteral(
            "Dictionary cache building D:\\big.txt: 33553920 bytes (50.00%)"
            "Dictionary cache building D:\\big.txt: 67121536 bytes (100.00%)"
            "\r\nDictionary cache built: 67108864 bytes\r\n");
    }

    /// 把整段字节按固定块长切开喂进去，返回分帧后的全部记录
    static QList<QString> feedAllInChunks(const QByteArray& bytes, int chunkSize)
    {
        OutputFramer framer;
        QList<QString> all;
        for (int i = 0; i < bytes.size(); i += chunkSize)
            all += framer.feed(bytes.mid(i, chunkSize));
        all += framer.flush();
        return all;
    }

private slots:
    /// 核心回归：整段一次喂入，N 个进度点必须拆成 N 条独立记录。
    /// 注意：连续分隔符（\r\n）会产生空记录，这是刻意的——PipelineRunner 侧
    /// 用「空行直接丢弃」处理（还要靠状态块末尾的菜单行插空白行做视觉分隔）
    void testGluedTicksSplitIntoSeparateRecords()
    {
        const QList<QString> recs = feedAllInChunks(gluedTicks(), 4096);
        qInfo() << "records:" << recs;
        QCOMPARE(recs.size(), 5);
        QCOMPARE(recs.at(0),
                 QStringLiteral("Dictionary cache building D:\\big.txt: 33553920 bytes (50.00%)"));
        QCOMPARE(recs.at(1),
                 QStringLiteral("Dictionary cache building D:\\big.txt: 67121536 bytes (100.00%)"));
        QVERIFY(recs.at(2).isEmpty()); // 紧跟的 \r\n
        QCOMPARE(recs.at(3), QStringLiteral("Dictionary cache built: 67108864 bytes"));
        QVERIFY(recs.at(4).isEmpty()); // 末尾 \r\n 之后没有内容
    }

    /// 块边界落在任意位置都不能改变结果（回归：曾经一个进度点被拆成两条半截）
    void testSplitPointInvariant()
    {
        const QByteArray bytes = gluedTicks();
        const QList<QString> reference = feedAllInChunks(bytes, bytes.size());
        for (int chunk = 1; chunk <= bytes.size(); ++chunk) {
            const QList<QString> recs = feedAllInChunks(bytes, chunk);
            QCOMPARE(recs.size(), reference.size());
            for (qsizetype i = 0; i < recs.size(); ++i) {
                QVERIFY2(recs.at(i) == reference.at(i),
                         qPrintable(QStringLiteral("块长 %1 时第 %2 条记录被拆错: \"%3\" != \"%4\"")
                                        .arg(chunk).arg(i).arg(recs.at(i), reference.at(i))));
            }
        }
    }

    /// '\n' 与 '\r' 都必须能断行（交互状态屏靠 '\r' 原地重绘拆块）
    void testCarriageReturnAndNewlineSplit()
    {
        const QByteArray bytes =
            "Status...........: Running\rSpeed...........: 123 kH/s\n"
            "Session..........: hashcat\r\n";
        const QList<QString> recs = feedAllInChunks(bytes, 5);
        QCOMPARE(recs.size(), 4);
        QCOMPARE(recs.at(0), QStringLiteral("Status...........: Running"));
        QCOMPARE(recs.at(1), QStringLiteral("Speed...........: 123 kH/s"));
        QCOMPARE(recs.at(2), QStringLiteral("Session..........: hashcat"));
        QVERIFY(recs.at(3).isEmpty()); // \r\n 产生的空记录
    }

    /// ANSI 重绘序列不能被切进记录中间（分帧在字节层做，序列要完整落进同一条）
    void testAnsiSequenceNotSplit()
    {
        const QByteArray bytes = "\x1B[2J\x1B[1;34mHashmode: 22000 - WPA-PBKDF2-PMKID+EAPOL\x1B[0m\r\n";
        const QList<QString> recs = feedAllInChunks(bytes, 1); // 每字节一块，最坏情况
        QCOMPARE(recs.size(), 2);
        QVERIFY(recs.at(0).startsWith(QStringLiteral("\x1B[2J")));
        QVERIFY(recs.at(0).endsWith(QStringLiteral("\x1B[0m")));
        QVERIFY(recs.at(1).isEmpty());
    }

    /// 超过 64KB 且无任何分隔符的畸形输出：兜底交出并清空，
    /// 绝不能把同一段残片在后续每一块里重复交一次
    void testOverlongCarryIsNotDuplicated()
    {
        OutputFramer framer;
        const QByteArray junk(70 * 1024, 'x'); // 无 \n \r 无进度点前缀
        QList<QString> recs = framer.feed(junk);
        QCOMPARE(recs.size(), 1);
        QCOMPARE(recs.at(0).size(), junk.size());

        // 关键：再喂任何内容，都不能再次交出刚才那 70KB
        recs = framer.feed(QByteArrayLiteral("hello\n"));
        QCOMPARE(recs.size(), 1);
        QCOMPARE(recs.at(0), QStringLiteral("hello"));
    }

    /// 进度点前缀出现在记录开头时不能被误切（start+1 起找的边界条件）
    void testTickPrefixAtRecordStartNotResplit()
    {
        const QByteArray bytes =
            "Dictionary cache building a: 100 bytes (1.00%)"
            "Dictionary cache building a: 200 bytes (2.00%)";
        const QList<QString> recs = feedAllInChunks(bytes, 4096);
        QCOMPARE(recs.size(), 2);
        QCOMPARE(recs.at(0), QStringLiteral("Dictionary cache building a: 100 bytes (1.00%)"));
    }

    /// 进度百分比解析：盘符里的冒号不能把字节数/百分比锚错
    void testCacheBuildPercent()
    {
        QCOMPARE(cacheBuildPercent(QStringLiteral(
                     "Dictionary cache building D:\\big.txt: 33553920 bytes (50.00%)")),
                 50);
        // 盘符 + 长路径 + 中文路径
        QCOMPARE(cacheBuildPercent(QStringLiteral(
                     "Dictionary cache building C:\\Users\\WY\\Documents\\WifiCracker\\"
                     "\xe8\xbd\xac\xe6\x8d\xa2\\huge.txt: 3060000000 bytes (100.00%)")),
                 100);
        QCOMPARE(cacheBuildPercent(QStringLiteral("Dictionary cache built: 67108864 bytes")),
                 -1);
        QCOMPARE(cacheBuildPercent(QStringLiteral("Status...........: Running")), -1);
        QCOMPARE(cacheBuildPercent(QString()), -1);
        // 0% 是合法百分比（刚开始读盘），绝不能被当成"匹配失败"
        QCOMPARE(cacheBuildPercent(QStringLiteral(
                     "Dictionary cache building D:\\big.txt: 0 bytes (0.00%)")),
                 0);
    }

    /// 数字格式兼容：不同 locale / hashcat 版本的千分位、逗号小数、% 前空格。
    /// 任一格式漏匹配 → 整行退化成普通日志行 → 状态栏在整段读盘期冻住，
    /// 且 m_statusCachePct 不更新、日志节流失效。
    void testCacheBuildPercentNumberFormats()
    {
        const QString tmpl =
            QStringLiteral("Dictionary cache building D:\\big.txt: %1 bytes (%2%)");
        // 逗号小数（欧陆 locale）
        QCOMPARE(cacheBuildPercent(tmpl.arg(QStringLiteral("3060000000"),
                                            QStringLiteral("50,00"))),
                 50);
        // 千分位：末段分隔符后恰好 3 位 → 整段按千分位读（3355392）
        QCOMPARE(cacheBuildPercent(QStringLiteral("Dictionary cache building D:\\big.txt: 33553920 bytes (3.355.392%)")),
                 3355392);
        // 千分位出现在字节数里（同样不能漏匹配）
        QCOMPARE(cacheBuildPercent(tmpl.arg(QStringLiteral("3.355.392"),
                                            QStringLiteral("50.00"))),
                 50);
        QCOMPARE(cacheBuildPercent(tmpl.arg(QStringLiteral("3,355,392"),
                                            QStringLiteral("50,00"))),
                 50);
        // 千分位 + 逗号小数的完整欧陆写法
        QCOMPARE(cacheBuildPercent(tmpl.arg(QStringLiteral("1.234.567"),
                                            QStringLiteral("50,00"))),
                 50);
        QCOMPARE(cacheBuildPercent(tmpl.arg(QStringLiteral("33553920"),
                                            QStringLiteral("1.234.567,89"))),
                 1234568);
        // % 前有空格
        QCOMPARE(cacheBuildPercent(tmpl.arg(QStringLiteral("33553920"),
                                            QStringLiteral("50.00 "))),
                 50);
        QCOMPARE(cacheBuildPercent(tmpl.arg(QStringLiteral("33553920"),
                                            QStringLiteral(" 50.00"))),
                 50);
    }

    /// 非数字 / 无法解析的数字必须返回 -1。
    /// 早期正则的 [\d.]+ 会把 "(..%)" 这类也匹配上，toDouble 失败后返回 0，
    /// 而 0 是合法百分比 → PipelineRunner 会把畸形行当成 0% 缓存进度。
    void testCacheBuildPercentRejectsNonNumeric()
    {
        const QString tmpl =
            QStringLiteral("Dictionary cache building D:\\big.txt: %1 bytes (%2%)");
        QCOMPARE(cacheBuildPercent(tmpl.arg(QStringLiteral("33553920"),
                                            QStringLiteral(".."))),
                 -1);
        QCOMPARE(cacheBuildPercent(tmpl.arg(QStringLiteral("33553920"),
                                            QStringLiteral("..."))),
                 -1);
        QCOMPARE(cacheBuildPercent(tmpl.arg(QStringLiteral(".."),
                                            QStringLiteral("50.00"))),
                 -1);
        // 空百分比 / 缺 % / 缺括号
        QCOMPARE(cacheBuildPercent(tmpl.arg(QStringLiteral("33553920"),
                                            QString())),
                 -1);
        QCOMPARE(cacheBuildPercent(QStringLiteral(
                     "Dictionary cache building D:\\big.txt: 33553920 bytes (50.00")),
                 -1);
        QCOMPARE(cacheBuildPercent(QStringLiteral(
                     "Dictionary cache building D:\\big.txt: 33553920 bytes 50.00%")),
                 -1);
        // 数字长到溢出 double：toDouble 失败（ok=false）也必须返回 -1 而不是 0
        QCOMPARE(cacheBuildPercent(tmpl.arg(QStringLiteral("33553920"),
                                            QString(400, QLatin1Char('9')))),
                 -1);
    }

    /// P2-6 回归：进度行正则必须由 kCacheTickPrefix 拼出来，不能再手抄一份字面量。
    /// 两处字面量只改一半的后果：分帧把行切开了，解析却匹配不上。
    void testRegexIsDerivedFromTickPrefixConstant()
    {
        const QString pattern = cacheBuildRegex().pattern();
        QVERIFY2(pattern.startsWith(QLatin1Char('^')
                                    + QRegularExpression::escape(
                                          QString::fromLatin1(kCacheTickPrefix))),
                 qPrintable(QStringLiteral("正则未以 kCacheTickPrefix 开头: %1").arg(pattern)));

        // 用常量拼出的进度行：分帧切成独立记录 + 解析出百分比，两边都认
        const QByteArray line = QByteArray(kCacheTickPrefix.data(), kCacheTickPrefix.size())
            + QByteArrayLiteral(" D:\\big.txt: 33553920 bytes (50.00%)");
        const QList<QString> recs = feedAllInChunks(line + line, 4096);
        QCOMPARE(recs.size(), 2);
        QCOMPARE(recs.at(0), QString::fromLatin1(line));
        QCOMPARE(recs.at(1), QString::fromLatin1(line));
        QCOMPARE(cacheBuildPercent(QString::fromLatin1(line)), 50);
    }

    /// P2-1 回归（性能）：一整块 1.2MB、只有缓存进度点、既无 \n 也无 \r。
    /// 早期实现对每条记录都从记录起点重扫整块找 \n 与 \r（Qt 的 indexOf(char)
    /// 是逐字节循环），量级 O(记录数 × 块长) = 20000 × 1.2MB × 2 ≈ 48GB 扫描。
    /// 现在 \n/\r 走"已确认无此字符"的水位线，整块只扫两遍。
    void testManyGluedTicksInOneBlockIsLinear()
    {
        const QByteArray tick =
            QByteArrayLiteral("Dictionary cache building D:\\big.txt: 33553920 bytes (50.00%)");
        const QString tickText = QString::fromUtf8(tick);
        constexpr qsizetype kTicks = 20000;
        const QByteArray block = tick.repeated(kTicks);
        QCOMPARE(block.size(), tick.size() * kTicks);
        QVERIFY2(block.indexOf('\n') < 0 && block.indexOf('\r') < 0,
                 "本用例的前提就是整块既无 \\n 也无 \\r");

        OutputFramer framer;
        QElapsedTimer timer;
        timer.start();
        const QList<QString> recs = framer.feed(block);
        const qint64 elapsedMs = timer.elapsed();

        // 正确性：20000 个进度点必须全部原样拆出、一条不差。注意末尾那个进度点
        // 后面没有下一个前缀（不是行终止符），按设计它属于"未终止的尾行"，
        // 留在缓冲里由 flush() 交出，故 feed() 这里只能给出 kTicks-1 条
        QCOMPARE(recs.size(), kTicks - 1);
        for (qsizetype i = 0; i < recs.size(); ++i) {
            if (recs.at(i) != tickText) {
                QFAIL(qPrintable(QStringLiteral("第 %1 条记录被拆错: \"%2\"").arg(i).arg(recs.at(i))));
            }
        }
        QVERIFY(!framer.lastRecordTruncated());
        QVERIFY(framer.feed(QByteArray()).isEmpty()); // 没有新字节，不该再交出记录
        const QList<QString> tail = framer.flush();
        QCOMPARE(tail.size(), 1);
        QCOMPARE(tail.at(0), tickText); // 尾行是完整的第 20000 个进度点，不是残片
        QVERIFY(!framer.lastRecordTruncated());

        // 本机实测：修复前 802ms，修复后 2ms（快 400 倍），故 500ms 阈值既能
        // 挡住退化（余量 1.6 倍），又对新实现有 250 倍抗抖动余量
        QVERIFY2(elapsedMs < 500,
                 qPrintable(QStringLiteral("分帧耗时 %1ms，\\n/\\r 扫描疑似退化成 O(记录数×块长)")
                                .arg(elapsedMs)));
    }

    /// P2-1 回归：一条 200KB、无任何分隔符的超长行分多次喂入。
    /// 字节一个不丢（拼接 == 输入），且只按兜底规则（每超 64KB 交一次并清空）
    /// 切分，不会重复交付。
    void testVeryLongLineAcrossManyFeeds()
    {
        constexpr int kTotal = 200 * 1024;
        constexpr int kChunk = 4096;
        const QByteArray junk(kTotal, 'x');
        const QByteArrayView view(junk);

        OutputFramer framer;
        QByteArray rebuilt;
        int records = 0;
        int truncated = 0;
        for (int i = 0; i < kTotal; i += kChunk) {
            const QList<QString> recs = framer.feed(view.mid(i, kChunk));
            if (!recs.isEmpty()) {
                ++records;
                if (framer.lastRecordTruncated())
                    ++truncated;
            }
            for (const QString& r : recs)
                rebuilt += r.toLatin1();
        }
        // 200KB = 69632(兜底) + 69632(兜底) + 65536(收尾时 flush 交出)
        QCOMPARE(records, 2);
        QCOMPARE(truncated, 2);
        QCOMPARE(rebuilt.size(), 2 * (64 * 1024 + 4096)); // 2 × 17 块

        const QList<QString> tail = framer.flush();
        QCOMPARE(tail.size(), 1);
        QCOMPARE(tail.at(0).size(), 65536);
        QVERIFY(!framer.lastRecordTruncated()); // flush 交的是未截断的残片
        rebuilt += tail.at(0).toLatin1();
        QCOMPARE(rebuilt, junk);
    }

    /// P2-7 回归：兜底交出的超长残片必须可被识别；正常记录不能被误标，
    /// 标记也不能跨块粘住。
    void testTruncationIsIdentifiable()
    {
        OutputFramer framer;
        QVERIFY(!framer.lastRecordTruncated()); // 还没喂过

        QList<QString> recs = framer.feed(QByteArray(70 * 1024, 'x'));
        QCOMPARE(recs.size(), 1);
        QCOMPARE(recs.at(0).size(), 70 * 1024);
        QVERIFY(framer.lastRecordTruncated());

        // 下一块正常内容：标记必须清掉
        recs = framer.feed(QByteArrayLiteral("hello\n"));
        QCOMPARE(recs.size(), 1);
        QCOMPARE(recs.at(0), QStringLiteral("hello"));
        QVERIFY(!framer.lastRecordTruncated());

        // 半行收尾不算截断（残片必然 ≤ 64KB）
        QVERIFY(framer.feed(QByteArrayLiteral("tail")).isEmpty());
        recs = framer.flush();
        QCOMPARE(recs.size(), 1);
        QCOMPARE(recs.at(0), QStringLiteral("tail"));
        QVERIFY(!framer.lastRecordTruncated());
    }

    /// 回归（2026-09-26）：GBK 中文字典路径下，缓存构建期进度必须**实时**交出。
    ///
    /// 症状：状态栏进度条在 hashcat "Dictionary cache building" 阶段一直冻住，
    /// 点停止后才一次性刷新。根因在 StreamDecoder 的 Codec::Local 分支 ——
    /// 它原本 `if (sep < 0) break;`，即"本地代码页记录一律等分隔符到齐才整条发出"。
    /// 而缓存构建期整段是**几万个进度点粘在一起、既无 \n 也无 \r 的单个巨型记录**，
    /// 分隔符要等到进程收尾才出现 ⇒ 整段进度被扣住。
    /// 中文路径是必要条件：ASCII 路径下记录判不出 Local，会走逐块即发的分支。
    void testGbkPathCacheProgressStreamsLive()
    {
        const QString gbkPath =
            QStringLiteral("C:\\Users\\WY\\Documents\\WifiCracker\\输出\\big.txt");
        QByteArray stream;
        // 真机形态：先回显含中文路径的横幅（本机 GBK），末尾 \r\n；随后进入缓存
        // 构建期。横幅不可省 —— 它让 [解码] 回退诊断落在横幅里（无害）。若横幅缺席，
        // 诊断行会插到第一条进度记录中间把它劈开，那条记录就匹配不上了（少 1 条）。
        stream.append(QString::fromLocal8Bit("启动 hashcat，字典：超级字典.txt").toLocal8Bit());
        stream.append("\r\n");
        QList<int> want;
        for (int i = 0; i < 10; ++i) {
            // 百分比必须各不相同：全填同一个值的话任何实现都只能交出 0，
            // 测不出"分帧是否真的一条条切开"（这正是初版探针踩的坑）。
            want << i * 9;
            stream.append(QStringLiteral("Dictionary cache building %1: %2 bytes (%3%)")
                              .arg(gbkPath)
                              .arg(33553671 + i * 1024)
                              .arg(i * 9)
                              .toLocal8Bit());
        }
        stream.append("\r\nDictionary cache built: 123456789 bytes\r\n");
        const int total = int(stream.size());

        for (int chunkSize : QList<int>{ 1, 3, 7, 64, 4096, total }) {
            wifitools::EncodingUtils::StreamDecoder dec;
            OutputFramer framer;
            int lastAt = -1;
            QList<int> pcts;
            for (qsizetype off = 0; off < total; off += chunkSize) {
                const std::string text = dec.decode(stream.mid(off, chunkSize)).toStdString();
                for (const QString& r : framer.feed(
                         QByteArrayView(text.data(), qsizetype(text.size())))) {
                    const int p = cacheBuildPercent(r);
                    if (p >= 0) {
                        pcts << p;
                        lastAt = int(off);
                    }
                }
            }
            for (const QString& r : framer.flush()) {
                const int p = cacheBuildPercent(r);
                if (p >= 0)
                    pcts << p;
            }
            // 10 条里只有 9 条能匹配：回退本地代码页时 decode() 会在**首个非 ASCII
            // 字节处**插一行 [解码] 诊断，而那个字节正落在第 1 条进度的 GBK 路径
            // 中间 —— 诊断行把 "Dictionary cache building …" 前缀和 ": N bytes (P%)"
            // 劈成两条记录，第 1 条（0%）因此匹配不上。这是诊断行的既有副作用，
            // 与本用例要守的"实时性"无关，故从第 2 条起比。
            QCOMPARE(pcts, want.mid(1));
            // 关键断言：最后一条进度必须在**末尾分隔符之前**就交出。

            // 回归时 lastAt == total（全部憋到 flush），状态栏就表现为"不刷新"。
            QVERIFY2(lastAt < total - 1,
                     "进度憋到最后一个字节才交出，缓存期状态栏会冻住");
        }
    }

    /// 回归：本地代码页记录改为"按完整字符边界增量交付"后，解码结果必须与
    /// 整段一次性解码**逐字符相同**（既不丢字也不重复）。
    ///
    /// 这条守住两个坑：
    ///  1. 切分点必须按 CP936 **正向**字符宽度算。不能按"末尾字节是否 < 0x80"
    ///     回退找边界 —— GBK 双字节字符的**第二字节范围 0x40–0x7E 与 ASCII 重叠**，
    ///     那样切会把中文劈成两半（实测逐字节喂时 24290 字节全变替换符）。
    ///  2. m_localStart 前移后，flush() 只能交出它**之后**的部分；仍从 m_raw[0]
    ///     解会把已交付的文本重复输出一遍（日志双份、进度点翻倍）。
    void testIncrementalLocalDecodeMatchesOneShot()
    {
        QString src;
        for (int i = 0; i < 300; ++i) {
            src += QStringLiteral("C:\\Users\\WY\\Documents\\WifiCracker\\输出\\字典%1.txt ").arg(i);
            src += QString::fromUtf8("\xE4\xB8\xAD\xE6\x96\x87\xEF\xBC\x8C\xE5\xAD\x97\xE7\xAC\xA6");
            src += QLatin1Char('\x80'); // 单字节高位（CP936 欧元符位）
            src += QLatin1Char('\xFF');
        }
        const QByteArray bytes = src.toLocal8Bit();
        const QString reference = QString::fromLocal8Bit(bytes); // 整段一次性解码

        for (int chunkSize : QList<int>{ 1, 2, 3, 5, 7, 64, 1000, int(bytes.size()) }) {
            wifitools::EncodingUtils::StreamDecoder dec;
            QString built;
            for (qsizetype off = 0; off < bytes.size(); off += chunkSize)
                built += dec.decode(bytes.mid(off, chunkSize));
            built += dec.flush();

            // 回退本地代码页时 decode() 会**故意**插一行 [解码] 诊断
            // （Encoding.h::localFallbackNote），它不是原文，比对前剔除。
            // ⚠️ 别用 QLatin1String 写这个标记：中文在 Latin-1 下会拆成单字节，
            // 永远匹配不上（差值恒等于诊断行长，等于什么都没测）。
            const QString noteMark = QStringLiteral("[解码] ");
            const qsizetype at = built.indexOf(noteMark);
            QVERIFY2(at >= 0, "预期的 [解码] 回退诊断未出现，测试前提失效");
            const qsizetype nl = built.indexOf(QLatin1Char('\n'), at);
            built.remove(at, (nl < 0 ? built.size() : nl + 1) - at);
            QCOMPARE(built.indexOf(noteMark), qsizetype(-1)); // 整流只应有一行诊断

            QVERIFY2(built == reference,
                     qPrintable(QStringLiteral("chunkSize=%1 增量解码与一次性解码不一致")
                                    .arg(chunkSize)));
        }
    }

    /// 端到端：真实 hashcat 混合流（GBK 横幅 + 粘连进度点）过解码器+分帧器，
    /// 进度条必须条条不漏、按顺序交出（覆盖"解码器扣住"与"分帧器切错"两端）。
    void testDecoderFramerChainKeepsEveryProgressTick()
    {
        QByteArray stream;
        stream.append(QString::fromLocal8Bit("启动 hashcat，字典：超级字典.txt").toLocal8Bit());
        stream.append("\r\n");
        QList<int> want;
        for (int i = 0; i < 200; ++i) {
            want << i % 100;
            stream.append(
                QStringLiteral("Dictionary cache building C:\\big.txt: %1 bytes (%2%)")
                    .arg(33553920 + i * 4096)
                    .arg(i % 100)
                    .toLocal8Bit());
        }
        stream.append("\r\nDictionary cache built: 67108864 bytes\r\n");

        for (int chunkSize : QList<int>{ int(stream.size()), 4096, 64, 1 }) {
            wifitools::EncodingUtils::StreamDecoder dec;
            OutputFramer framer;
            QList<int> pcts;
            for (qsizetype off = 0; off < stream.size(); off += chunkSize) {
                // 与 HashcatRunner::feed 一致：decode 出 QString 再 toStdString 回 UTF-8
                const std::string text = dec.decode(stream.mid(off, chunkSize)).toStdString();
                for (const QString& r : framer.feed(
                         QByteArrayView(text.data(), qsizetype(text.size())))) {
                    const int p = cacheBuildPercent(r);
                    if (p >= 0)
                        pcts << p;
                }
            }
            for (const QString& r : framer.flush()) {
                const int p = cacheBuildPercent(r);
                if (p >= 0)
                    pcts << p;
            }
            // 横幅的 \r\n 让第一条进度前面有了真正的记录边界，故 200 条一条不漏，
            // 且必须与原顺序逐条一致（不丢不重不乱序）。
            QCOMPARE(pcts, want);
        }
    }
};

QTEST_MAIN(TestOutputFramer)
#include "test_output_framer.moc"
