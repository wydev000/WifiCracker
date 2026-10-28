// 字典行内容检查测试（dicttext::inspectLine / isCjkCodePoint）
//
// 过滤的「长度」按字符数、「汉字」按表意文字区间判定，两者都在这里钉死。
// 这是整个第二阶段里**最容易出错、最该先单测**的纯函数：
//   * UTF-8 解码的边界（过长编码 / 截断 / 代理区 / F5+）
//   * 「字符数」与「字节数」的差异（长度过滤直接依赖它）
//   * 中文标点不算汉字（把标点算成汉字会误留大量纯标点行）
//   * 非法字节的兜底：不抛异常、不丢字节

#include "../src/dict/DictText.h"

#include <QtTest/QtTest>

#include <string>
#include <string_view>

using namespace wifitools::dicttext;

namespace {

LineInfo inspect(const std::string& s)
{
    return inspectLine(std::string_view(s.data(), s.size()));
}

LineInfo inspect(const char* s)
{
    return inspectLine(std::string_view(s));
}

/// UTF-8 编码单个码点（只编测试里用到的几个码点，含扩展 B 的 4 字节）
std::string utf8(std::uint32_t cp)
{
    std::string out;
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
    return out;
}

} // namespace

class TestDictText : public QObject
{
    Q_OBJECT

private slots:
    // ── 字符数 ───────────────────────────────────────────────────────────
    void chars_emptyLine();
    void chars_asciiIsByteCount();
    void chars_mixedWidthIsCharacterCount();
    void chars_threeAndFourByteSequences();
    void chars_lineWithoutTrailingNewline();

    // ── 汉字区间 ─────────────────────────────────────────────────────────
    void cjk_commonBlock();
    void cjk_extensionA();
    void cjk_extensionB();
    void cjk_compatibilityBlock();
    void cjk_chinesePunctuationIsNotCjk();
    void cjk_ideographicZeroIsNotCjk();
    void cjk_fullwidthFormsAreNotCjk();
    void cjk_otherScriptsAreNotCjk();

    // ── 非法 UTF-8 兜底 ─────────────────────────────────────────────────
    void invalid_loneContinuationByte();
    void invalid_overlongC0C1();
    void invalid_f5Plus();
    void invalid_truncatedSequenceAtEol();
    void invalid_badContinuationByte();
    void invalid_surrogateRejected();
    void invalid_noExceptionAndCountStillAdvances();

    // ── 自动转 UTF-8 ─────────────────────────────────────────────────────
    void ensureUtf8_asciiPassThrough();
    void ensureUtf8_stripBom();
    void ensureUtf8_validUtf8PassThrough();
    void ensureUtf8_gbkConvertedToUtf8();

private:
    void verifyRoundTrip(const std::string& s, std::uint64_t chars, bool cjk, bool invalid);
};

void TestDictText::verifyRoundTrip(const std::string& s, std::uint64_t chars, bool cjk, bool invalid)
{
    const auto info = inspect(s);
    QCOMPARE(info.chars, chars);
    QCOMPARE(info.hasCjk, cjk);
    QCOMPARE(info.hasInvalid, invalid);
}

// ── 字符数 ────────────────────────────────────────────────────────────────

void TestDictText::chars_emptyLine()
{
    const auto info = inspect(std::string());
    QCOMPARE(info.chars, std::uint64_t(0));
    QVERIFY(!info.hasCjk);
    QVERIFY(!info.hasInvalid);
}

void TestDictText::chars_asciiIsByteCount()
{
    QCOMPARE(inspect("abc").chars, std::uint64_t(3));
    QCOMPARE(inspect("1234567890").chars, std::uint64_t(10));
    // ASCII 高位边界：0x7F 仍是 ASCII
    const auto info = inspect(std::string(1, '\x7F'));
    QCOMPARE(info.chars, std::uint64_t(1));
    QVERIFY(!info.hasInvalid);
}

void TestDictText::chars_mixedWidthIsCharacterCount()
{
    // 「密码abc」= 2 个汉字 + 3 个 ASCII = 5 字符 / 9 字节（这是长度过滤的核心用例）
    const auto info = inspect(utf8(0x5BC6) + utf8(0x7801) + "abc");
    QCOMPARE(info.chars, std::uint64_t(5));
    QVERIFY(info.hasCjk);
    QVERIFY(!info.hasInvalid);
}

void TestDictText::chars_threeAndFourByteSequences()
{
    // U+20AC € 与 U+10348 𐍈（Gothic 区域的 4 字节字符）
    QCOMPARE(inspect(utf8(0x20AC)).chars, std::uint64_t(1));
    QCOMPARE(inspect(utf8(0x10348)).chars, std::uint64_t(1));
    // 多个 4 字节字符
    QCOMPARE(inspect(utf8(0x10348) + utf8(0x10349) + utf8(0x1034A)).chars, std::uint64_t(3));
}

void TestDictText::chars_lineWithoutTrailingNewline()
{
    // reader 已剥掉行尾分隔符，inspectLine 见到的是纯行内容 —— 不应期待也不该处理 '\n'
    const auto info = inspect("abc\n");
    QCOMPARE(info.chars, std::uint64_t(4));
}

// ── 汉字区间 ──────────────────────────────────────────────────────────────

void TestDictText::cjk_commonBlock()
{
    QVERIFY(inspect(utf8(0x4E00)).hasCjk); // 一
    QVERIFY(inspect(utf8(0x4F60)).hasCjk); // 你
    QVERIFY(inspect(utf8(0x9FFF)).hasCjk); // 龥（区间上界）
    QVERIFY(inspect(utf8(0x4E01)).hasCjk); // 丠
    // 区间外
    QVERIFY(!inspect(utf8(0x4DFF)).hasCjk); // 丿 之前的最后一点
    QVERIFY(!inspect(utf8(0xA000)).hasCjk); // ꀀ（彝文音节，非表意文字）
}

void TestDictText::cjk_extensionA()
{
    QVERIFY(inspect(utf8(0x3400)).hasCjk); // 区间下界
    QVERIFY(inspect(utf8(0x4DBF)).hasCjk); // 区间上界
    QVERIFY(inspect(utf8(0x4DBC)).hasCjk); // 扩展 A 内的一个字
}

void TestDictText::cjk_extensionB()
{
    QVERIFY(inspect(utf8(0x20000)).hasCjk); // 区间下界
    QVERIFY(inspect(utf8(0x2A6DF)).hasCjk); // 区间上界
    QVERIFY(inspect(utf8(0x2A6E0)).hasCjk == false); // 刚出区间：𪛠
}

void TestDictText::cjk_compatibilityBlock()
{
    QVERIFY(inspect(utf8(0xF900)).hasCjk); // 区间下界
    QVERIFY(inspect(utf8(0xFAFF)).hasCjk); // 区间上界
}

void TestDictText::cjk_chinesePunctuationIsNotCjk()
{
    // 中文标点行按「不含汉字」处理 —— 这是「只保留含汉字的行」不被标点行灌水的关键
    QVERIFY(!inspect(utf8(0xFF0C)).hasCjk); // ，
    QVERIFY(!inspect(utf8(0x3002)).hasCjk); // 。
    QVERIFY(!inspect(utf8(0x300C)).hasCjk); // 「
    QVERIFY(!inspect(utf8(0x3001)).hasCjk); // 、
    // 标点 + 汉字混排：整行仍判为含汉字
    QVERIFY(inspect(utf8(0xFF0C) + utf8(0x4F60)).hasCjk);
}

void TestDictText::cjk_ideographicZeroIsNotCjk()
{
    // U+3007 〇 是数字零，不是表意文字，按不在区间处理
    QVERIFY(!inspect(utf8(0x3007)).hasCjk);
}

void TestDictText::cjk_fullwidthFormsAreNotCjk()
{
    QVERIFY(!inspect(utf8(0xFF21)).hasCjk); // Ａ
    QVERIFY(!inspect(utf8(0xFF41)).hasCjk); // ａ
    QVERIFY(!inspect(utf8(0xFFEF)).hasCjk); // 区间上界
}

void TestDictText::cjk_otherScriptsAreNotCjk()
{
    QVERIFY(!inspect(utf8(0x3042)).hasCjk); // あ（平假名）
    QVERIFY(!inspect(utf8(0xAC00)).hasCjk); // 가（韩文）
    QVERIFY(!inspect(utf8(0x0410)).hasCjk); // А（西里尔）
    QVERIFY(!inspect(utf8(0x00E9)).hasCjk); // é（拉丁带重音，2 字节）
    QVERIFY(!inspect("abc123!@#").hasCjk);
}

// ── 非法 UTF-8 兜底 ──────────────────────────────────────────────────────

void TestDictText::invalid_loneContinuationByte()
{
    // 0x80–0xBF 单独出现：消费 1 字节、计 1 字符、hasInvalid
    for (unsigned char b = 0x80; b <= 0xBF; ++b) {
        const std::string s(1, static_cast<char>(b));
        const auto info = inspect(s);
        QCOMPARE(info.chars, std::uint64_t(1));
        QVERIFY2(info.hasInvalid, std::to_string(b).c_str());
        QVERIFY(!info.hasCjk);
    }
    verifyRoundTrip(std::string("ab\xBF", 3), 3, false, true);
}

void TestDictText::invalid_overlongC0C1()
{
    // 0xC0/0xC1 只能引出过长的 2 字节编码，永久非法
    verifyRoundTrip(std::string("\xC0", 1), 1, false, true);
    verifyRoundTrip(std::string("\xC1", 1), 1, false, true);
    // 完整的三字节「过长 2 字节」：E0 80 80 编码 U+0000
    verifyRoundTrip(std::string("\xE0\x80\x80", 3), 3, false, true);
    // 四字节「过长 3 字节」：F0 80 80 80 编码 U+0000
    verifyRoundTrip(std::string("\xF0\x80\x80\x80", 4), 4, false, true);
}

void TestDictText::invalid_f5Plus()
{
    // U+10FFFF 是上限，F5 起的首字节一律非法
    // ⚠️ 用 int 循环：`unsigned char b <= 0xFF` 恒真会死循环并回绕到 0。
    for (int i = 0xF5; i <= 0xFF; ++i)
        verifyRoundTrip(std::string(1, static_cast<char>(i)), 1, false, true);
    // U+10FFFF 本身（合法上界）不判非法
    QVERIFY(!inspect(utf8(0x10FFFF)).hasInvalid);
}

void TestDictText::invalid_truncatedSequenceAtEol()
{
    // 行尾被 3 字节序列截断：不能越界读，按兜底逐字节计
    const std::string s = std::string("ab") + "\xE4\xBD"; // 「你」缺最后一片
    verifyRoundTrip(s, 4, false, true);
    const std::string s2 = std::string("ab") + "\xF0\xA0"; // 4 字节缺两片
    verifyRoundTrip(s2, 4, false, true);
    const std::string s3 = std::string("a") + "\xE4"; // 只剩首字节
    verifyRoundTrip(s3, 2, false, true);
}

void TestDictText::invalid_badContinuationByte()
{
    // 声称 3 字节但第二个字节不是续字节：只消费首字节，后面的照常解析
    const std::string s = std::string("\xE4") + "a" + "\xBD"; // E4 'a' BD
    const auto info = inspect(s);
    QVERIFY(info.hasInvalid);
    QCOMPARE(info.chars, std::uint64_t(3)); // E4、a、BD 各算 1 个
}

void TestDictText::invalid_surrogateRejected()
{
    // UTF-8 编码的代理区码点（ED A0 80 = U+D800）不是合法字符
    verifyRoundTrip(std::string("\xED\xA0\x80", 3), 3, false, true);
    verifyRoundTrip(std::string("\xED\xBF\xBF", 3), 3, false, true);
}

void TestDictText::invalid_noExceptionAndCountStillAdvances()
{
    // 一整行全是垃圾字节：仍应正常返回、每个字节各算 1 字符、不抛异常
    std::string junk;
    for (int i = 0; i < 256; ++i)
        junk += static_cast<char>(i);
    const auto info = inspect(junk);
    QCOMPARE(info.chars, std::uint64_t(256));
    QVERIFY(info.hasInvalid);
    QVERIFY(!info.hasCjk);
    // 垃圾行里夹一个真汉字仍能被认出来
    verifyRoundTrip(junk + utf8(0x4F60), 257, true, true);
}

void TestDictText::ensureUtf8_asciiPassThrough()
{
    const std::string s = "password123!";
    QCOMPARE(ensureUtf8(s), s);
}

void TestDictText::ensureUtf8_stripBom()
{
    // UTF-8 BOM: EF BB BF
    const std::string s = "\xEF\xBB\xBF" "admin888";
    QCOMPARE(ensureUtf8(s), std::string("admin888"));
}

void TestDictText::ensureUtf8_validUtf8PassThrough()
{
    // "湖" UTF-8: E6 B9 96
    const std::string s = "\xE6\xB9\x96" "123456";
    QCOMPARE(ensureUtf8(s), s);
}

void TestDictText::ensureUtf8_gbkConvertedToUtf8()
{
    // "湖" GBK: BA FE
    const std::string gbkStr = "\xBA\xFE" "123456";
    const std::string utf8Expected = "\xE6\xB9\x96" "123456";
    QCOMPARE(ensureUtf8(gbkStr), utf8Expected);

    // "中国" GBK: D6 D0 B9 FA
    const std::string gbkChina = "\xD6\xD0\xB9\xFA";
    const std::string utf8China = "\xE4\xB8\xAD\xE5\x9B\xBD";
    QCOMPARE(ensureUtf8(gbkChina), utf8China);
}

QTEST_MAIN(TestDictText)
#include "test_dict_text.moc"