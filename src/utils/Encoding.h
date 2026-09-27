#pragma once
#include <QByteArray>
#include <QByteArrayView>
#include <QString>
#include <QStringConverter>
#include <QStringDecoder>

namespace wifitools {
namespace EncodingUtils {

/// 解码外部工具（hashcat/hcxpcapngtool 等子进程）的字节输出。
/// Windows 中文系统下子进程按控制台代码页(GBK)写中文路径/ESSID，
/// 直接 QString::fromUtf8 会得到乱码替换符。这里先按严格 UTF-8 解码，
/// 失败（说明是本地代码页字节）再回退本地代码页（Windows = ANSI 代码页）。
inline QString decodeProcessBytes(const QByteArray& ba)
{
    QStringDecoder dec(QStringConverter::Utf8);
    const QString utf8 = dec.decode(ba);
    return dec.hasError() ? QString::fromLocal8Bit(ba) : utf8;
}

/// 流式版 decodeProcessBytes：子进程输出按 readAll() 的到达块交付时，
/// 块边界会落在多字节字符中间（hashcat 输出含中文路径/ESSID）。
///
/// **hashcat 合并后的 stdout+stderr 是「混合编码」的同一个流**：启动横幅/回显里
/// 的中文路径走 Windows 控制台代码页（本项目前提就是 GBK/936），而破解出的密码与
/// ESSID 来自 .hc22000/字典的原始字节（中文词表、SSID 多为 UTF-8）。所以编码判定
/// **按记录**做，绝不做"整个进程一次性"判定 —— 后者是谁先到谁赢，结果依赖管道时序，
/// 同一段字节两次运行可能解出不同文本。
///
/// 记录 = 两个 '\n' / '\r' 之间的字节。这么切是安全的：GBK/CP936、UTF-8、CP1252
/// 的多字节序列里都不可能出现 0x0A/0x0D，故它一定是真正的记录边界，
/// 也不会把一个双字节字符劈成两半。
///
/// 判定规则（每条记录各判一次，结果在本记录内保持不变）：
///  1. 记录里已收到的**纯 ASCII 前缀**直接交出 —— ASCII 在两种编码下字节含义完全
///     相同，交付它不构成任何判定，也就不会"赌"管道时序；
///  2. 出现首个非 ASCII 字节后，等这个字符**收齐**（末尾半个序列不动），再用已
///     收到的那一段做一次严格 UTF-8 判定：成立 → 本记录按 UTF-8；不成立 → 本记录
///     按本地代码页，并打一行含字节偏移的诊断；
///  3. 记录内一旦判定就**不再换编码**（否则一条记录会被拼成两种编码的碎片）。
///
/// 另两个坑（都踩过）：
///  - UTF-8 序列被块边界切开 → 原始字节自己留着，只解码「末尾序列已完整」的前缀；
///  - 切到本地代码页后**不要拿 QStringDecoder 跨块流式解**，等整条记录收齐了一次性
///    QString::fromLocal8Bit 解。Qt 的 CP936 状态机会把"已经完整、只等后继字节定音"
///    的那个字押在自己的 lookahead 里（不进 State），finalize() 看不见它 —— 跨块流式
///    喂到记录边界时 finalize() 会把那个字**静默丢掉**（实测 "转" 后面的 "换" 就没了），
///    而且丢不丢还取决于块边界在哪儿。
class StreamDecoder {
public:
    /// 追加原始字节，返回本次可交付的文本（记录分隔符原样透传）。
    ///
    /// ⚠️ **交付粒度不是行**，也随时可能被扣住不发：
    ///  - 纯 ASCII 记录逐块即到即发；
    ///  - 判定为本地代码页的记录要**等它的分隔符到齐**才整条发出（见上文坑二）；
    ///  - 当前记录还没收齐、或末尾差半个多字节序列时，本次可以一个字都交不出。
    /// 需要分行请自己按 '\n' / '\r' 切（本项目用 src/utils/OutputFramer.h）。
    QString decode(const QByteArray& chunk)
    {
        if (chunk.isEmpty())
            return {};
        m_raw.append(chunk);
        QString out;
        qsizetype pos = 0; // 本次已交付到的位置（m_raw 内绝对下标）
        for (;;) {
            if (pos >= m_raw.size())
                break;
            const qsizetype sep = firstSeparator(pos);
            const qsizetype avail = (sep >= 0) ? sep : m_raw.size(); // 本记录已收到的一段
            // ⚠️ 只能看**本记录这一段**，不能扫到 m_raw 末尾：后面那条记录（哪怕是
            // 一条 GBK 尾巴）会让 completeUtf8PrefixSize 误报 -1，把已经解完的当前
            // 记录也拽去本地代码页 —— 症状是多一行诊断、诊断里的记录偏移错位、
            // 还多吐一个分隔符（分隔符被当成新记录的首字节）。
            const int safe = completeUtf8PrefixSize(avail); // -1 = 本记录这段不可能是合法 UTF-8

            if (m_codec == Codec::Local) {
                // 本记录已判定本地代码页 → 用**一次性** QString::fromLocal8Bit 解，
                // 绝不用 QStringDecoder 跨块流式解（Qt CP936 状态机会把"已完整、只等
                // 后继字节定音"的那个字押在 lookahead 里，finalize() 看不见它 → 静默
                // 丢字，且丢不丢还取决于块边界在哪儿）。
                //
                // 收齐了（sep >= 0）就整条一次性解；**没收齐也要先把已收齐的完整
                // 字符前缀交出去**（completeLocalPrefixSize 找 CP936 字符边界）。
                // 否则字典缓存构建期会全程无反馈：那整段是几万个进度点粘在一起、
                // 既无 \n 也无 \r 的**单个巨型"记录"**，等到它的分隔符（往往是进程
                // 退出前最后那个 \r\n）才发，状态栏进度就整段冻住、只在停止后刷新。
                const qsizetype cut = completeLocalPrefixSize(m_localStart, avail);
                if (cut > m_localStart) {
                    out += QString::fromLocal8Bit(view(m_localStart, cut - m_localStart));
                    m_localStart = cut;
                }
                if (sep < 0)
                    break; // 记录没收齐（或末尾差半个字）→ 等下一块
                // 记录边界落在半个字符上（畸形输入）：剩余字节按本地代码页交出，
                // 显式产生替换符而不是静默丢字节。
                if (m_localStart < sep) {
                    out += QString::fromLocal8Bit(view(m_localStart, sep - m_localStart));
                    m_localStart = sep;
                }
                out += QChar::fromLatin1(m_raw.at(sep));
                pos = sep + 1;
                closeRecord(pos);
                continue;
            }

            if (safe < 0) {
                // 悬空尾字节过多：这些字节根本拼不成合法 UTF-8 → 本记录按本地代码页。
                // 先把已确认的 ASCII 前缀交出（与下面 probe 分支同一顺序）：否则前缀
                // 交出过早就诊断跑到记录文本前面、还没交出就跑到后面，诊断行的位置
                // 随块边界漂移（实测整块到齐 vs 逐字节喂入两种顺序）。
                const qsizetype asciiEnd = firstNonAscii(pos, avail);
                if (asciiEnd > pos) {
                    out += QString::fromLatin1(view(pos, asciiEnd - pos));
                    pos = asciiEnd;
                }
                out += localFallbackNote();
                beginLocal(pos);
                continue;
            }

            // 本次能安全解码的长度：不超过记录边界，也不越过末尾未成字的序列
            const qsizetype n = (sep >= 0) ? (avail - pos)
                                            : qMax<qsizetype>(0, qsizetype(safe) - pos);
            if (m_codec == Codec::Undecided) {
                // 规则 1：纯 ASCII 前缀直接交出（不构成判定）
                const qsizetype asciiEnd = firstNonAscii(pos, pos + n);
                if (asciiEnd > pos) {
                    out += QString::fromLatin1(view(pos, asciiEnd - pos));
                    pos = asciiEnd;
                    continue;
                }
                // 规则 2：本记录已全部交出（pos == sep，剩下只有分隔符）→ 直接收尾。
                // 不能拿空串去下编码判定（会把"没有任何非 ASCII 证据"的记录也钉死成
                // UTF-8），也不能 break —— 收尾交给下一轮，分隔符才是本记录的边界。
                if (n == 0) {
                    if (avail > pos)
                        break; // 末尾还挂着半个多字节序列 → 等下一块
                    out += QChar::fromLatin1(m_raw.at(sep));
                    pos = sep + 1;
                    closeRecord(pos);
                    continue;
                }
                QStringDecoder probe(QStringConverter::Utf8);
                const QString utf8 = probe.decode(view(pos, n));
                // finalize 的错误位是"末尾还挂着半个字符"的唯一可靠信号
                //（decode() 对不完整尾部既不报错也不输出，只挂在解码器里）。
                // 不看它的话，被截断在字符中间的那几个字节会被静默丢掉。
                const bool strictUtf8 =
                    !probe.hasError()
                    && probe.finalize().error
                           == QStringConverter::FinalizeResultError::NoError;
                if (!strictUtf8) { // 确实不是 UTF-8 → 本记录剩下整段按本地代码页解
                    out += localFallbackNote();
                    beginLocal(pos);
                    continue;
                }
                out += utf8;
                pos += n;
                setCodec(Codec::Utf8);
                continue;
            }

            // 规则 3：本记录已判定 UTF-8，剩下的直接解（非法字节出替换符，不静默丢）
            out += QString::fromUtf8(view(pos, n));
            pos += n;
            // 判据是"本记录还剩多少字节没解"（avail - pos），不是 avail：
            // pos 可能已被 ASCII 前缀推前过，n == avail - pos == 0 意味着本记录
            // 已解完、只剩分隔符，应当收尾而不是等下一块。
            if (sep < 0 || n < avail - pos)
                break; // 记录没收齐（或末尾还挂着半个序列）
            out += QChar::fromLatin1(m_raw.at(sep));
            pos = sep + 1;
            closeRecord(pos);
        }
        m_raw.remove(0, pos);
        m_offset += pos;
        // 缓冲区左移了 pos 字节，m_localStart 与两个水位线同步左移（下限夹到 0）
        m_localStart = qMax<qsizetype>(0, m_localStart - pos);
        m_nlClean = qMax<qsizetype>(0, m_nlClean - pos);
        m_crClean = qMax<qsizetype>(0, m_crClean - pos);
        return out;
    }

    /// 收尾：进程已退出，不会再有新字节。
    /// 末尾**能解的全解出来**，确实残缺的半个序列才补一个 U+FFFD（显式报截断，
    /// 而不是像只 decode() 不 flush 那样静默丢字）。随后复位编码判定，
    /// 下一轮子进程输出重新判。
    QString flush()
    {
        QString out;
        if (!m_raw.isEmpty()) {
            if (m_codec == Codec::Local) {
                // ⚠️ 只交出 m_localStart 之后的部分：decode() 里已按完整字符边界
                // 增量交出过前缀（m_localStart 会前移），从 m_raw[0] 再解一遍会
                // 把同一段文本**重复交付**一遍（日志出现双份、进度点翻倍）。
                out += QString::fromLocal8Bit(view(m_localStart, m_raw.size() - m_localStart));
            } else {
                const int safe = completeUtf8PrefixSize(m_raw.size());
                if (safe < 0) {
                    // 到收尾仍判不出 UTF-8 → 整段按本地代码页交出
                    out += localFallbackNote();
                    out += QString::fromLocal8Bit(m_raw);
                } else {
                    if (safe > 0)
                        out += QString::fromUtf8(m_raw.constData(), safe);
                    if (safe < m_raw.size())
                        out += QChar(0xFFFD); // 显式报截断，不静默丢字节
                }
            }
        }
        m_raw.clear();
        m_recordStart = m_offset;
        m_localStart = 0;
        setCodec(Codec::Undecided);
        m_nlClean = m_crClean = 0;
        return out;
    }

private:
    enum class Codec { Undecided, Utf8, Local };

    QByteArrayView view(qsizetype from, qsizetype len) const
    {
        return QByteArrayView(m_raw).mid(from, len);
    }

    /// 切换本记录的编码判定。
    void setCodec(Codec c)
    {
        m_codec = c;
        // 出现过 UTF-8 记录 → 下一次回退到本地代码页时再看是不是"编码切换"
        if (c != Codec::Local)
            m_localNoted = false;
    }

    /// 判定为本地代码页接管（诊断在前，重解在循环下一步）
    void beginLocal(qsizetype from)
    {
        m_localStart = from; // 本记录还没解码的起点（前面已交付的 ASCII 不含在内）
        setCodec(Codec::Local);
    }

    /// 记录结束（分隔符已交出，下一条记录重新判定编码）
    void closeRecord(qsizetype pos)
    {
        m_recordStart = m_offset + pos;
        setCodec(Codec::Undecided);
    }

    /// 回退到本地代码页时的一行诊断（判定"切换"时才产出：否则整屏 GBK 横幅会
    /// 刷出几百行同样的提示）。含流内字节偏移，便于回查是哪一段输出。
    /// 刻意不含 ':' —— PipelineRunner::parseCrackLine 按首个 ':' 拆 hashcat 状态键，
    /// 诊断行混进去只会添乱。
    QString localFallbackNote()
    {
        if (m_localNoted)
            return {};
        m_localNoted = true;
        return QStringLiteral("[解码] 本条记录不是 UTF-8（流偏移 %1 字节），"
                              "已按本地代码页解码\n")
            .arg(m_recordStart);
    }

    /// 从 from 起找第一个记录分隔符（'\n' 或 '\r'），没有则 -1。
    /// 走水位线：整段都没找到就把水位线推到块尾，同块内后续记录 O(1) 跳过 ——
    /// 字典缓存构建期整块既无 \n 也无 \r（就是几万个进度点粘在一起），
    /// 每条记录都从 0 重扫就是 O(记录数 × 块长)。
    qsizetype firstSeparator(qsizetype from)
    {
        const qsizetype nl = findSep('\n', from, m_nlClean);
        const qsizetype cr = findSep('\r', from, m_crClean);
        if (nl < 0)
            return cr;
        if (cr < 0)
            return nl;
        return qMin(nl, cr);
    }

    /// 找分隔字符 ch，from 起向前；cleanBefore 是"已确认 [0, cleanBefore) 内无 ch"
    /// 的水位线：整段扫到末尾都没找到就把它推到末尾，同块内后续记录 O(1) 跳过；
    /// 找到则 [0, hit) 已确认干净，水位线顺便前移（hit 必 ≥ 原水位线，只进不退）。
    qsizetype findSep(char ch, qsizetype from, qsizetype& cleanBefore)
    {
        const qsizetype hit = m_raw.indexOf(ch, qMax(from, cleanBefore));
        cleanBefore = (hit < 0) ? m_raw.size() : hit;
        return hit;
    }

    /// [from, to) 内第一个非 ASCII 字节的位置；没有则返回 to。
    /// 范围受限（只扫本记录已到的一段），否则每条记录都要重扫整块。
    qsizetype firstNonAscii(qsizetype from, qsizetype to) const
    {
        for (qsizetype i = from; i < to; ++i) {
            if (static_cast<unsigned char>(m_raw.at(i)) >= 0x80)
                return i;
        }
        return to;
    }

    /// 返回 [0, end) 末尾「未成形 UTF-8 序列」之前的可解码长度；无悬空则返回 end。
    /// 若连续回退仍找不到字符边界（悬空字节 > 3，合法 UTF-8 序列最长 4 字节），
    /// 返回 -1 表示这批字节根本不是 UTF-8（如 GBK 逐字节喂入）。
    /// ⚠️ end 必须由调用方夹到**本记录边界**：越过记录边界去扫，等于让下一条记录
    /// 的字节参与对当前记录的判定。
    int completeUtf8PrefixSize(qsizetype end) const
    {
        int stop = static_cast<int>(qBound<qsizetype>(0, end, m_raw.size()));
        for (int guard = 0; guard <= 3; ++guard) {
            int cut = stop;
            for (int i = 1; i <= 4 && i <= stop; ++i) {
                const auto c = static_cast<unsigned char>(m_raw.at(stop - i));
                if (c < 0x80) // ASCII：末尾已对齐在字符边界
                    break;
                if ((c & 0xC0) == 0x80) // 续字节，继续往前找首字节
                    continue;
                const int need = (c < 0xE0) ? 2 : (c < 0xF0) ? 3 : 4;
                if (i < need) // 首字节在末尾，后续字节不足
                    cut = stop - i;
                break;
            }
            if (cut == stop)
                return stop; // 已对齐
            stop = cut;
        }
        return -1;
    }

    /// 返回 [from, end) 末尾「未成形 CP936 字符」之前的可解码长度；无悬空则返回 end。
    ///
    /// ⚠️ **不能按"末尾是不是 ASCII 字节"回退找边界**（这是本函数最初写错的地方）：
    /// CP936/GBK 双字节字符的**第二字节范围是 0x40–0x7E，与 ASCII 段重叠** ——
    /// "输" = CA E4，而 GBK 常用的下 trail 字节（如 0x40 后的字符）本身就 < 0x80。
    /// 于是"末尾那个字节 < 0x80 就一定收齐了"是错的：它可能只是某个双字节字符的
    /// 后半截。实测按 ASCII 边界切分，单字节喂入时 24290 字节被解成 24290 个字符
    /// （一次性解只有 20690 个），即每个字节都成了替换符 —— 中文全烂。
    ///
    /// 正确做法：**从已知字符边界正向扫描**（m_localStart 就是那个已知边界，
    /// 每解一批都会前移，天然保持"从头对齐"），按 CP936 的字符宽度前进：
    ///  - 0x00–0x7F：单字节 ASCII；
    ///  - 0x80 (CP936 欧元符) 与 0xFF：单字节；
    ///  - 0x81–0xFE：双字节字符的首字节，**必须**再吃 1 个字节才是完整字符。
    /// 末尾不足一个完整字符就停在那里，等下一块（字节自己留在 m_raw 里）。
    qsizetype completeLocalPrefixSize(qsizetype from, qsizetype end) const
    {
        qsizetype i = qMax<qsizetype>(0, from);
        const qsizetype stop = qBound<qsizetype>(i, end, m_raw.size());
        while (i < stop) {
            const auto c = static_cast<unsigned char>(m_raw.at(i));
            if (c >= 0x81 && c <= 0xFE) {
                if (i + 1 >= stop)
                    break; // 末尾只有首字节，差 1 个后字节 → 等下一块
                i += 2;
            } else {
                ++i;
            }
        }
        return i;
    }

    QByteArray m_raw;    // 已收到但还没交付的字节
    qsizetype m_offset = 0;   // m_raw[0] 在整个流中的绝对字节偏移
    qsizetype m_recordStart = 0; // 当前记录的起始绝对偏移（诊断用）
    qsizetype m_localStart = 0;  // 本地代码页记录里"还没解码"的起点（m_raw 内下标）
    qsizetype m_nlClean = 0;  // [0, m_nlClean) 内已确认无 '\n'
    qsizetype m_crClean = 0;  // [0, m_crClean) 内已确认无 '\r'
    Codec m_codec{Codec::Undecided};
    bool m_localNoted{false};
};

} // namespace EncodingUtils
} // namespace wifitools
