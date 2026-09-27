#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QList>
#include <QRegularExpression>
#include <QRegularExpressionMatch>
#include <QString>
#include <QStringView>

namespace wifitools {
namespace OutputFraming {

/// hashcat 构建字典缓存的进度行前缀。该阶段 hashcat 把每个进度点直接追加到
/// 上一个后面（实测整段读盘期的进度全部粘在一起，既无 \r 也无 \n），
/// 例："Dictionary cache building D:\big.txt: 33553920 bytes (50.00%)"
inline constexpr QByteArrayView kCacheTickPrefix{"Dictionary cache building"};

/// 进度行的匹配正则（唯一真源）。行首前缀直接引用 kCacheTickPrefix 拼进来，
/// 绝不在模式串里再手抄一份字面量：两处字面量只要改漏一处，分帧就会把行切开
/// 而解析却匹配不上（表现为整段读盘期状态栏冻住、缓存进度日志节流失效）。
///
/// 数字部分（字节数、百分比）放宽成 `\d+(?:[.,]\d+)*`：不同 locale/版本
/// hashcat 可能输出千分位（3.355.392）或逗号小数（50,00），且 % 前可能带空格。
inline const QRegularExpression& cacheBuildRegex()
{
    static const QRegularExpression re(
        QStringLiteral("^")
        + QRegularExpression::escape(QString::fromLatin1(kCacheTickPrefix))
        + QStringLiteral(
            "\\s+.*:\\s*\\d+(?:[.,]\\d+)*\\s+bytes\\s*\\(\\s*(?<pct>\\d+(?:[.,]\\d+)*)\\s*%\\)"));
    return re;
}

/// 把匹配到的数字文本归一成 QString::toDouble 认得的写法：
/// 末段分隔符后不足 3 位 → 当小数分隔符（换成 '.'），其余分隔符 → 当千分位丢弃。
/// 于是 "50.00" / "50,00" / "1.234.567" / "1.234.567,89" 都能解析。
inline QString normalizeNumber(QStringView num)
{
    qsizetype lastSep = -1;
    for (qsizetype i = num.size() - 1; i >= 0; --i) {
        if (num[i] == QLatin1Char('.') || num[i] == QLatin1Char(',')) {
            lastSep = i;
            break;
        }
    }
    // 末段分隔符后恰好 3 位 → 千分位（"3.355.392"）；否则末段是小数部分（"50,00"）
    const bool lastIsDecimal = lastSep >= 0 && num.size() - lastSep - 1 != 3;

    QString norm;
    norm.reserve(num.size());
    for (qsizetype i = 0; i < num.size(); ++i) {
        const QChar c = num[i];
        if (c == QLatin1Char('.') || c == QLatin1Char(',')) {
            if (lastIsDecimal && i == lastSep)
                norm += QLatin1Char('.');
            continue;
        }
        norm += c;
    }
    return norm;
}

/// 匹配 hashcat 的字典缓存构建进度行；@return 整数百分比（四舍五入），
/// 非该行、或数字无法解析时返回 -1。
/// ⚠️ 绝不能用 0 表示"失败"：0 是合法百分比，PipelineRunner 靠 >= 0 区分
/// 「这是缓存进度行」和「这是普通日志行」，混淆会让整段读盘期状态栏冻住。
inline int cacheBuildPercent(QStringView text)
{
    // 路径里自带冒号（盘符 C:\），故用贪婪的 .* 让它锚定在最后一个 ": <字节> bytes ("
    const auto m = cacheBuildRegex().matchView(text); // matchView：零拷贝，不产生临时 QString
    if (!m.hasMatch())
        return -1;
    bool ok = false;
    const double pct = normalizeNumber(m.capturedView(QStringLiteral("pct"))).toDouble(&ok);
    return ok ? qRound(pct) : -1;
}

/// hashcat 子进程输出的分帧器。
///
/// 子进程输出混用三种断行方式，必须都能切：
///   1. '\n'（启动横幅、状态块）；
///   2. '\r'（交互状态屏原地重绘，PipelineRunner 逐行回调依赖它拆状态块）；
///   3. 无分隔（Dictionary cache building 的连续进度点）。
/// 且字节块的边界会落在进度点/转义序列中间，因此必须保留尾部残片到下一块
/// 拼接，否则会把一个进度点拆成两条半截文本、状态也永远匹配不上。
class OutputFramer {
public:
    /// 追加原始字节，返回本次可完整交付的记录（不含分隔符）。
    /// QByteArrayView 可由 QByteArray / std::string 直接隐式构造，子进程回调
    /// 给的 std::string 不必先拷一份 QByteArray。
    QList<QString> feed(QByteArrayView bytes)
    {
        m_buf.append(bytes);
        QList<QString> out;
        qsizetype start = 0;
        while (start < m_buf.size()) {
            // \n / \r 走水位线扫描：字典缓存构建期整块既无 \n 也无 \r，若每条记录
            // 都从 start 重扫到块尾就是 O(记录数 × 块长)（本机实测 1.2MB 块 /
            // 20000 条记录 = 48GB 扫描，802ms；水位线后 2ms）。水位线让每个字节
            // 每块只被扫常数次。
            const qsizetype nl = findSep('\n', start, m_nlClean);
            const qsizetype cr = findSep('\r', start, m_crClean);
            // 进度点前缀从 start+1 起找：start 本身已是新记录开头，不能再切一次
            const qsizetype dp = m_buf.indexOf(kCacheTickPrefix, start + 1);
            qsizetype cut = -1;  // 本记录结束位置
            qsizetype next = -1; // 下一记录起点
            if (nl >= 0) { cut = nl; next = nl + 1; }
            if (cr >= 0 && (cut < 0 || cr < cut)) { cut = cr; next = cr + 1; }
            if (dp >= 0 && (cut < 0 || dp < cut)) { cut = dp; next = dp; }
            if (cut < 0)
                break;
            out << take(start, cut);
            start = next;
        }
        m_buf.remove(0, start);
        // 缓冲区左移了 start 字节，水位线同步左移（下限夹到 0）
        m_nlClean = qMax<qsizetype>(0, m_nlClean - start);
        m_crClean = qMax<qsizetype>(0, m_crClean - start);

        m_truncated = false;
        if (m_buf.size() > kMaxCarry) {
            // 兜底：异常长且无分隔的行，别无限攒着。必须清空，
            // 否则下一块到达时会把同一段残片再交一次（重复日志）。
            // 交出的仍是整段残片（不截字节），但用 lastRecordTruncated() 标记，
            // 让消费方能分辨「被截断的一行」和「完整的一行」。
            out << take(0, m_buf.size());
            m_buf.clear();
            m_nlClean = m_crClean = 0;
            m_truncated = true;
        }
        return out;
    }

    /// 收尾：把残留的半行交出去（进程已退出，不会再有新字节）
    QList<QString> flush()
    {
        m_truncated = false; // flush 交的是 ≤kMaxCarry 的残片，天然没被截断
        if (m_buf.isEmpty())
            return {};
        QList<QString> out;
        out << take(0, m_buf.size());
        m_buf.clear();
        m_nlClean = m_crClean = 0;
        return out;
    }

    /// 刚刚 feed()/flush() 返回的**最后一条**记录是否被截断（兜底交出的
    /// 超长残片）。每次 feed()/flush() 返回时更新，其余情况为 false。
    ///
    /// 为什么只标最后一条：兜底分支每次 feed() 至多触发一次，且只追加在本次
    /// 返回列表的末尾，其余记录永远来自正常切分、不可能被截断。故一个粘性
    /// 标志即可精确定位，不必改 feed() 的返回类型（QList<QString>）。
    bool lastRecordTruncated() const { return m_truncated; }

private:
    static constexpr qsizetype kMaxCarry = 64 * 1024;

    /// 找分隔字符 ch，from 起向前；cleanBefore 是"已确认 [0, cleanBefore) 内无 ch"
    /// 的水位线：整块扫到末尾都没找到就把水位线推到块尾，同块内后续记录 O(1) 跳过；
    /// 找到则 [0, hit) 已确认干净，水位线顺便前移（hit 必 ≥ 原水位线，只进不退）。
    qsizetype findSep(char ch, qsizetype from, qsizetype& cleanBefore) const
    {
        const qsizetype hit = m_buf.indexOf(ch, qMax(from, cleanBefore));
        cleanBefore = (hit < 0) ? m_buf.size() : hit;
        return hit;
    }

    QString take(qsizetype from, qsizetype to)
    {
        const qsizetype len = to - from;
        if (len <= 0)
            return {};
        return QString::fromUtf8(m_buf.constData() + from, len);
    }

    QByteArray m_buf;
    qsizetype m_nlClean = 0; // [0, m_nlClean) 内已确认无 '\n'
    qsizetype m_crClean = 0; // [0, m_crClean) 内已确认无 '\r'
    bool m_truncated = false;
};

} // namespace OutputFraming
} // namespace wifitools
