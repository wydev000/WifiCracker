#include "PipelineRunner.h"

#include "../capture/CaptureTypes.h"
#include "../capture/Dot11Parser.h"
#include "../capture/PcapReader.h"
#include "../capture/RadiotapParser.h"
#include "../filter/RanApExcluder.h"
#include "../loader/DictionaryLoader.h"
#include "../merger/HashMerger.h"
#include "../parser/CrackedListParser.h"
#include "../tools/HashcatRunner.h"
#include "../tools/HcxHashTool.h"
#include "../tools/PcapConverter.h"
#include "../utils/Encoding.h"
#include "../utils/OutputFramer.h"
#include "../utils/PathUtils.h"

#include <QFileInfo>
#include <QMetaObject>
#include <QMetaType>
#include <QRegularExpression>
#include <QVariantList>
#include <QVariantMap>

#include <algorithm>
#include <filesystem>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace wifitools {

PipelineRunner::PipelineRunner(QObject* parent)
    : QObject(parent)
{
    // 跨线程队列信号需要注册元类型（progressChanged 携带 PipelineStage）
    qRegisterMetaType<PipelineStage>("PipelineStage");
}

PipelineRunner::~PipelineRunner()
{
    cancel();
    if (m_worker.joinable())
        m_worker.join();
}

void PipelineRunner::setConfig(const PipelineConfig& config)
{
    std::scoped_lock lk(m_configMutex);
    m_config = config;
}

PipelineConfig PipelineRunner::config() const
{
    std::scoped_lock lk(m_configMutex);
    return m_config;
}

/// 逐键合并进当前配置（不整体替换）。
/// QML 两处调用传入的键集不同：autoConvertMerge（转换+合并）不传 hashcatParams /
/// recordsLines / auto* 开关，doStartCrack（跑包）才传。若整体替换，转换路径会把
/// 参数面板快照清空，配合 configFromMap 的"缺失即默认"语义 → 跑包静默
/// 回落到 HashcatConfig 结构体默认值（工作负载恒为 4、statusTimer 恒为 10）。
void PipelineRunner::setConfigMap(const QVariantMap& map)
{
    std::scoped_lock lk(m_configMutex);
    PipelineConfig cfg = m_config; // 以现有配置为基线，map 里缺的键保持不变
    if (map.contains(QStringLiteral("workDir")))
        cfg.workDir = PathUtils::toPath(map[QStringLiteral("workDir")].toString());
    if (map.contains(QStringLiteral("mergedHashFile")))
        cfg.mergedHashFile = PathUtils::toPath(map[QStringLiteral("mergedHashFile")].toString());
    if (map.contains(QStringLiteral("inputFiles"))) {
        // 合并语义下必须先清空再填（原来整体替换时 cfg 是空构造，只能 emplace_back 追加）
        const auto list = map[QStringLiteral("inputFiles")].toStringList();
        cfg.inputFiles.clear();
        cfg.inputFiles.reserve(list.size());
        for (const auto& s : list)
            cfg.inputFiles.emplace_back(PathUtils::toPath(s));
    }
    if (map.contains(QStringLiteral("dictPaths"))) {
        const auto list = map[QStringLiteral("dictPaths")].toStringList();
        cfg.dictPaths.clear();
        cfg.dictPaths.reserve(list.size());
        for (const auto& s : list)
            cfg.dictPaths.emplace_back(PathUtils::toPath(s));
    }
    if (map.contains(QStringLiteral("recordsLines"))) {
        const auto list = map[QStringLiteral("recordsLines")].toStringList();
        // 同样必须先清空：合并语义下 append 会把本轮记录追加到上一轮残留之后，
        // 导致待跑数翻倍、临时 hc22000 里出现重复行
        cfg.recordsLines.clear();
        cfg.recordsLines.reserve(list.size());
        for (const auto& s : list)
            cfg.recordsLines.push_back(s.toStdString());
    }
    if (map.contains(QStringLiteral("hashcatToolPath")))
        cfg.hashcatToolPath = PathUtils::toPath(map[QStringLiteral("hashcatToolPath")].toString());
    if (map.contains(QStringLiteral("hcxToolPath")))
        cfg.hcxToolPath = PathUtils::toPath(map[QStringLiteral("hcxToolPath")].toString());
    if (map.contains(QStringLiteral("historyFile")))
        cfg.historyFile = PathUtils::toPath(map[QStringLiteral("historyFile")].toString());
    if (map.contains(QStringLiteral("crackedFile")))
        cfg.crackedFile = PathUtils::toPath(map[QStringLiteral("crackedFile")].toString());
    if (map.contains(QStringLiteral("potfilePath")))
        cfg.potfilePath = PathUtils::toPath(map[QStringLiteral("potfilePath")].toString());
    if (map.contains(QStringLiteral("outFile")))
        cfg.outFile = PathUtils::toPath(map[QStringLiteral("outFile")].toString());
    if (map.contains(QStringLiteral("autoAppendRan")))
        cfg.autoAppendRan = map[QStringLiteral("autoAppendRan")].toBool();
    if (map.contains(QStringLiteral("autoExportCracked")))
        cfg.autoExportCracked = map[QStringLiteral("autoExportCracked")].toBool();
    if (map.contains(QStringLiteral("hashcatParams")))
        cfg.hashcatParams = map[QStringLiteral("hashcatParams")].toMap();
    m_config = std::move(cfg);
}

void PipelineRunner::setProgressCallback(PipelineProgressCallback cb)
{
    m_progressCb = std::move(cb);
}

PipelineStage PipelineRunner::currentStage() const
{
    return m_stage.load();
}

const std::vector<CrackResult>& PipelineRunner::crackedResults() const
{
    return m_cracked;
}

/// 启动跑包管线。
/// 若已有管线（如自动转换合并在跑）在运行，不丢弃请求：置排队标志，
/// 当前管线结束时会自动启动跑包（finalize 中串联）。
void PipelineRunner::start()
{
    std::scoped_lock lk(m_lifeMutex);
    if (m_running.load()) {
        m_pendingCrack.store(true);
        return;
    }
    m_pendingCrack.store(false);
    m_pendingConvert.store(false);
    m_cancel.store(false);
    m_paused.store(false);
    m_finish.store(false);
    m_cracked.clear();
    m_stage.store(PipelineStage::Idle);
    if (m_worker.joinable())
        m_worker.join(); // 上一条管线已结束，回收线程句柄
    m_running.store(true);
    m_worker = std::thread([this] { runPipeline(true); });
}

void PipelineRunner::startConvertMerge()
{
    std::scoped_lock lk(m_lifeMutex);
    if (m_running.load()) {
        // 已有管线在跑：不丢请求——先跑完当前转换，若已排队跑包则忽略（跑包
        // 会直接用 WIFI 列表记录，无需再转）；否则把本次转换排队串联执行。
        if (!m_pendingCrack.load())
            m_pendingConvert.store(true);
        return;
    }
    m_pendingCrack.store(false);
    m_pendingConvert.store(false);
    m_cancel.store(false);
    m_paused.store(false);
    m_finish.store(false);
    m_stage.store(PipelineStage::Idle);
    if (m_worker.joinable())
        m_worker.join();
    m_running.store(true);
    m_worker = std::thread([this] { runPipeline(false); });
}

void PipelineRunner::cancel()
{
    m_cancel.store(true);
    m_pendingCrack.store(false); // 排队中的跑包一并取消
    m_pendingConvert.store(false); // 排队中的转换一并取消
}

void PipelineRunner::finalize(int exitCode)
{
    std::scoped_lock lk(m_lifeMutex);
    m_running.store(false);
    const bool wantCrack = m_pendingCrack.exchange(false);
    bool wantConvert = false;
    if (wantCrack)
        m_pendingConvert.store(false); // 跑包会直接用 WIFI 列表记录，忽略排队转换
    else
        wantConvert = m_pendingConvert.exchange(false);
    if (!wantCrack && !wantConvert) {
        emit finished(exitCode);
        return;
    }
    // 当前管线已排队了后续请求：立即串联启动（跑包优先于转换）
    m_cancel.store(false);
    m_paused.store(false);
    m_finish.store(false);
    m_stage.store(PipelineStage::Idle);
    m_running.store(true);
    if (m_worker.joinable())
        m_worker.detach(); // 当前线程即 m_worker 对应线程，释放句柄后再复用
    m_worker = std::thread([this, wantCrack] { runPipeline(wantCrack); });
    // 不发射 finished，等后续管线真正结束后再发
}

void PipelineRunner::setPaused(bool paused)
{
    if (m_paused.exchange(paused) == paused)
        return;
    // 即时反映到状态显示：hashcat 基变速箱被 OS 线程挂起，不会自行输出 Paused
    // 状态块，须由管线主动补发，避免 UI 停留在“运行中”。
    // 主线程写、worker 并发读写的整组状态都在 m_statusMutex 保护下
    {
        std::scoped_lock lk(m_statusMutex);
        m_statusStatus = paused ? QStringLiteral("已暂停")
                                : QStringLiteral("运行中");
        emitStatusInfoLocked();
    }
    emit pausedChanged(paused);
}

void PipelineRunner::requestFinish()
{
    m_finish.store(true);
}

bool PipelineRunner::cacheMatchesInputs(const PipelineConfig& cfg) const
{
    if (m_cacheInputs.size() != cfg.inputFiles.size())
        return false;
    for (size_t i = 0; i < m_cacheInputs.size(); ++i) {
        // 大小写不敏感比较（Windows 路径）
        if (PathUtils::toQString(m_cacheInputs[i]).compare(
                PathUtils::toQString(cfg.inputFiles[i]),
                Qt::CaseInsensitive) != 0)
            return false;
    }
    return true;
}

void PipelineRunner::emitLog(QStringView line)
{
    emit logMessage(line.toString());
}

void PipelineRunner::emitLog(const std::string& line)
{
    // std::string 里的日志文案一律是 UTF-8（我们自己拼的字面量与
    // QString::toStdString 的产物），显式 fromUtf8 而不是隐式 fromStdString
    emit logMessage(QString::fromUtf8(line.data(), int(line.size())));
}

void PipelineRunner::emitProgress(PipelineStage stage, const std::string& msg)
{
    m_stage.store(stage);
    emit progressChanged(stage, QString::fromStdString(msg));
    if (m_progressCb)
        m_progressCb(stage, msg);
}

QString PipelineRunner::formatSpeed(double hs)
{
    if (hs >= 1e12)
        return QString::number(hs / 1e12, 'f', 2) + QStringLiteral(" TH/s");
    if (hs >= 1e9)
        return QString::number(hs / 1e9, 'f', 2) + QStringLiteral(" GH/s");
    if (hs >= 1e6)
        return QString::number(hs / 1e6, 'f', 2) + QStringLiteral(" MH/s");
    if (hs >= 1e3)
        return QString::number(hs / 1e3, 'f', 2) + QStringLiteral(" kH/s");
    return QString::number(hs, 'f', 1) + QStringLiteral(" H/s");
}

QString PipelineRunner::translateEta(const QString& raw)
{
    QString trimmed = raw.trimmed();
    if (trimmed.isEmpty())
        return {};

    // 去掉可能包裹的外层括号，如 "(29 secs)"
    if (trimmed.startsWith(QLatin1Char('(')) && trimmed.endsWith(QLatin1Char(')'))) {
        trimmed = trimmed.mid(1, trimmed.size() - 2).trimmed();
    }

    if (trimmed.compare(QLatin1String("N/A"), Qt::CaseInsensitive) == 0
        || trimmed.compare(QLatin1String("unknown"), Qt::CaseInsensitive) == 0
        || trimmed == QLatin1String("?")) {
        return QStringLiteral("未知");
    }
    if (trimmed.compare(QLatin1String("infinite"), Qt::CaseInsensitive) == 0) {
        return QStringLiteral("无限");
    }

    static const QRegularExpression reUnit(
        QStringLiteral("(\\d+)\\s*(years?|months?|days?|hours?|hrs?|mins?|minutes?|secs?|seconds?)"),
        QRegularExpression::CaseInsensitiveOption);

    auto it = reUnit.globalMatch(trimmed);
    if (!it.hasNext()) {
        bool ok = false;
        qint64 sec = trimmed.toLongLong(&ok);
        if (ok && sec >= 0) {
            if (sec < 60)
                return QStringLiteral("%1 秒").arg(sec);
            if (sec < 3600)
                return QStringLiteral("%1 分 %2 秒").arg(sec / 60).arg(sec % 60);
            if (sec < 86400)
                return QStringLiteral("%1 小时 %2 分").arg(sec / 3600).arg((sec % 3600) / 60);
            return QStringLiteral("%1 天 %2 小时").arg(sec / 86400).arg((sec % 86400) / 3600);
        }
        return trimmed;
    }

    QString result;
    if (trimmed.startsWith(QLatin1Char('>')))
        result += QStringLiteral("> ");
    else if (trimmed.startsWith(QLatin1Char('<')))
        result += QStringLiteral("< ");
    else if (trimmed.startsWith(QLatin1Char('~')))
        result += QStringLiteral("~ ");

    QStringList parts;
    while (it.hasNext()) {
        const auto m = it.next();
        const QString num = m.captured(1);
        const QString unit = m.captured(2).toLower();

        QString unitCn;
        if (unit.startsWith(QLatin1String("year")))
            unitCn = QStringLiteral("年");
        else if (unit.startsWith(QLatin1String("month")))
            unitCn = QStringLiteral("月");
        else if (unit.startsWith(QLatin1String("day")))
            unitCn = QStringLiteral("天");
        else if (unit.startsWith(QLatin1String("hour")) || unit.startsWith(QLatin1String("hr")))
            unitCn = QStringLiteral("小时");
        else if (unit.startsWith(QLatin1String("min")))
            unitCn = QStringLiteral("分");
        else if (unit.startsWith(QLatin1String("sec")))
            unitCn = QStringLiteral("秒");
        else
            unitCn = unit;

        parts << (num + QLatin1Char(' ') + unitCn);
    }

    result += parts.join(QLatin1Char(' '));
    return result;
}

void PipelineRunner::parseCrackLine(const std::string& line,
                                    const std::filesystem::path& dict,
                                    const PipelineConfig& cfg)
{
    parseCrackLine(QString::fromUtf8(line.data(), int(line.size())), dict, cfg);
}

void PipelineRunner::parseCrackLine(const QString& line,
                                    const std::filesystem::path& dict,
                                    const PipelineConfig& cfg)
{
    QString s = line;
    // 去掉 ANSI 转义（hashcat 状态刷新会输出 \x1b[2J 等控制序列）
    s.remove(QRegularExpression(QStringLiteral("\x1B\\[[0-9;]*[A-Za-z]")));
    s = s.trimmed();
    if (s.isEmpty())
        return;

    // 构建字典缓存的进度行：hashcat 在真正开跑前要把整个词表读进内存（大字典
    // 要几十秒~几分钟），期间**没有任何状态块**，不接进状态栏的话界面看起来
    // 就是「一直读磁盘、卡住了」。这里把它的进度直接映射到状态/进度条。
    // 整组状态在 m_statusMutex 下统一更新：主线程 setPaused 会并发读写，
    // 且本函数末尾要持锁补发状态，故整段持锁（m_statusBlockStart /
    // m_statusCachePct 是 worker 内部状态，不入锁）
    std::unique_lock lk(m_statusMutex);

    const int cachePct = OutputFraming::cacheBuildPercent(s);
    if (cachePct >= 0) {
        // 进度点很密（大字典可上千条），整数百分比变化才发信号
        if (cachePct == m_statusCachePct)
            return;
        m_statusCachePct = cachePct;
        m_statusProgress = cachePct;
        m_statusProgressText =
            QStringLiteral("字典缓存 %1%").arg(cachePct);
        m_statusSpeedHs = 0.0;
        m_statusCracked = 0;
        m_statusStatus = QStringLiteral("构建字典缓存");
        m_statusEta.clear();
        emitStatusInfoLocked();
        return;
    }

    const int colon = s.indexOf(QLatin1Char(':'));
    if (colon <= 0)
        return;
    QString key = s.left(colon).trimmed();
    // hashcat 状态键形如 "Session.........."：去掉尾部填充点后再匹配
    key.remove(QRegularExpression(QStringLiteral("\\.+$")));
    const QString value = s.mid(colon + 1).trimmed();

    if (key == QLatin1String("Session")) {
        // 状态块起点：重置累加字段
        m_statusBlockStart = true;
        m_statusSpeedHs = 0.0;
        m_statusProgressText.clear();
        m_statusProgress = 0.0;
        m_statusCracked = 0;
        m_statusTotal = 0;
        m_statusDict = PathUtils::toQString(dict.filename());
        m_statusStatus.clear();
        m_statusEta.clear();
        return;
    }

    if (key == QLatin1String("Status")) {
        // 运行状态 → 中文
        const QString v = value.split(QLatin1Char(' ')).front();
        QString mapped;
        if (v == QLatin1String("Running"))
            mapped = QStringLiteral("运行中");
        else if (v == QLatin1String("Exhausted"))
            mapped = QStringLiteral("已穷尽");
        else if (v == QLatin1String("Cracked"))
            mapped = QStringLiteral("已破解");
        else if (v == QLatin1String("Aborted"))
            mapped = QStringLiteral("已中止");
        else if (v == QLatin1String("Quit"))
            mapped = QStringLiteral("已退出");
        else if (v == QLatin1String("Paused"))
            mapped = QStringLiteral("已暂停");
        else
            mapped = v;
        m_statusStatus = mapped;
        return;
    }

    if (key == QLatin1String("Time.Estimated")) {
        // 剩余时间在末尾括号内，如 "(29 secs)" / "(1 min 24 secs)"
        static const QRegularExpression reParen(
            QStringLiteral("\\((.*)\\)\\s*$"));
        const auto m = reParen.match(value);
        if (m.hasMatch()) {
            m_statusEta = translateEta(m.captured(1).trimmed());
        } else {
            const QString trimmed = value.trimmed();
            if (trimmed.compare(QLatin1String("N/A"), Qt::CaseInsensitive) == 0)
                m_statusEta = QStringLiteral("未知");
            else if (!trimmed.isEmpty())
                m_statusEta = translateEta(trimmed);
            else
                m_statusEta.clear();
        }
        return;
    }

    if (key.startsWith(QLatin1String("Speed."))) {
        // 多 GPU 时有多行 Speed.#1、Speed.#2... → 累加为总速度
        static const QRegularExpression re(
            QStringLiteral("([\\d.]+)\\s*([kKMGT]?)\\s*[Hh]/s"));
        const auto m = re.match(value);
        if (m.hasMatch()) {
            double mult = 1.0;
            const QString u = m.captured(2);
            if (u == QLatin1String("k") || u == QLatin1String("K"))
                mult = 1e3;
            else if (u == QLatin1String("M"))
                mult = 1e6;
            else if (u == QLatin1String("G"))
                mult = 1e9;
            else if (u == QLatin1String("T"))
                mult = 1e12;
            m_statusSpeedHs += m.captured(1).toDouble() * mult;
        }
        return;
    }

    if (key == QLatin1String("Recovered")) {
        static const QRegularExpression re(QStringLiteral("(\\d+)/(\\d+)"));
        const auto m = re.match(value);
        if (m.hasMatch()) {
            m_statusCracked = m.captured(1).toInt();
            m_statusTotal = m.captured(2).toInt();
        }
        return;
    }

    if (key == QLatin1String("Progress")) {
        static const QRegularExpression rePct(
            QStringLiteral("\\((\\d+(?:\\.\\d+)?)%\\)"));
        const auto pm = rePct.match(value);
        if (pm.hasMatch()) {
            m_statusProgress = pm.captured(1).toDouble();
            // 显示顺序调换：百分比放前（去括号），计数“前面数字”挪进括号
            // “19/21 (90.48%)” → “90.48% (19/21)”
            const int lp = value.indexOf(QLatin1Char('('));
            const QString prefix = (lp > 0 ? value.left(lp) : value).trimmed();
            m_statusProgressText = pm.captured(1) + QLatin1Char('%');
            if (!prefix.isEmpty())
                m_statusProgressText += QStringLiteral(" (") + prefix +
                                        QLatin1Char(')');
        } else {
            m_statusProgressText = value;
        }
        if (m_statusBlockStart) {
            emitStatusInfoLocked();
            // emitCrackedRecords 内部要先读 password.txt / cracked.txt 再发信号，
            // 是磁盘 I/O：先放锁，别让主线程 setPaused（补发状态）被它堵住。
            lk.unlock();
            // emitCrackedRecords 内部先把 password.txt 新行并入已破解文件并更新
            // worker 缓存（m_crackedKeys / m_crackedPwdByKey），再同步 WIFI 列表——
            // 保证刚破解行的密码缓存无滞后即可命中
            emitCrackedRecords(cfg);
        }
        return;
    }
}

void PipelineRunner::appendNewCrackedFromOutfile(const PipelineConfig& cfg)
{
    // hashcat -o（password.txt）在 status 块期间可能已追加新行：其 5 字段布局
    // （field1:apmac:stamac:essid:password）与已破解清单同构，直解析后按
    // (MAC, ESSID) 去重并合并写到 cracked.txt。写盘后把新增行发回主线程做
    // 增量插入。
    // B7：只读上次游标之后的「完整行」尾部；末尾未换行的半行（hashcat 正在写）
    // 不并入、留待下个状态块续读（I1）。
    // 注意：autoExportCracked 开关不再在此提前 return（D-CPP-2）——即便关闭，
    // 新破出的行也必须读入 worker 缓存（m_crackedKeys / m_crackedPwdByKey）
    // 供 emitCrackedRecords 命中刷绿；开关只控制是否写盘 + 两个信号。
    if (cfg.outFile.empty() || cfg.crackedFile.empty())
        return;

    if (!m_crackedStateLoaded)
        loadCrackedFileState(cfg); // 需要现有键集合去重（增量起点）

    if (!m_outfileStateValid) {
        // 本轮首次轮询：从文件头读起，把历史遗留行一次并入（与旧行为一致）
        m_outfileOffset = 0;
        m_outfileStateValid = true;
    }

    // 读取 [m_outfileOffset, 末尾) 增量字节
    std::ifstream in(cfg.outFile, std::ios::binary | std::ios::ate);
    if (!in) {
        emitLog("[警告] password.txt 打开失败，跳过本轮实时同步");
        return;
    }
    const std::streamoff total = std::streamoff(in.tellg());
    if (total < m_outfileOffset) {
        m_outfileOffset = 0; // 文件被重写/截断：从头重读
    }
    // 文件头 64 字节指纹：识别「被整文件重写为长度 ≥ 游标的新文件」（size 检测不到）。
    // hashcat -o 只做尾部追加，正常运行中首 64 字节不变；指纹不匹配即游标复位重读。
    {
        std::string head;
        const std::streamoff headLen = std::min<std::streamoff>(total, 64);
        if (headLen > 0) {
            head.resize(size_t(headLen));
            in.seekg(0);
            in.read(head.data(), std::streamsize(headLen));
            const std::streamsize got = in.gcount();
            if (got < headLen) {
                in.clear();
                head.resize(size_t(std::max<std::streamsize>(got, 0)));
            }
        }

        bool replaced = false;
        if (m_outfileSigValid) {
            if (m_outfileSig.empty()) {
                // 文件刚诞生/首行尚未写定：跟进当前指纹，不复位游标
                m_outfileSig = head;
            } else {
                const bool prefixEq =
                    (m_outfileSig.size() <= head.size())
                        ? std::equal(m_outfileSig.begin(),
                                     m_outfileSig.end(), head.begin())
                        : std::equal(head.begin(), head.end(),
                                     m_outfileSig.begin());
                if (!prefixEq)
                    replaced = true;
            }
        } else {
            m_outfileSig = head;
            m_outfileSigValid = true;
        }
        if (replaced) {
            m_outfileSig = head;
            m_outfileOffset = 0; // 文件被替换：从头重读并重新并入
            emitLog("[信息] 检测到 password.txt 被重写，游标复位重读");
        }
    }
    const std::streamoff startPos = m_outfileOffset;
    const std::streamoff delta = total - startPos;
    if (delta <= 0)
        return;

    std::string content;
    content.resize(size_t(delta));
    in.seekg(startPos);
    in.read(content.data(), std::streamsize(content.size()));
    if (!in && !in.eof())
        return;

    // 只保留最后一个完整换行之前的字节（末尾半行等下次写完再读）
    const size_t lastLf = content.find_last_of('\n');
    if (lastLf == std::string::npos) {
        if (content.empty())
            return;
        return; // 增量全是未写完的半行：不推进游标，下轮续读
    }
    const std::streamoff consumed = std::streamoff(lastLf + 1);
    content.resize(size_t(consumed));

    // 增量完整行 → 逐行解析
    std::vector<CrackedEntry> newEntries;
    {
        std::istringstream is(content);
        std::string line;
        while (std::getline(is, line)) {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.empty())
                continue;
            if (const auto e = CrackedListParser::parse(line))
                newEntries.push_back(std::move(*e));
        }
    }
    if (newEntries.empty()) {
        m_outfileOffset = startPos + consumed;
        return;
    }

    // 按现有键集合去重，收集本次真正新增的 {key, password, serialized}
    struct ToAdd {
        std::string key;
        std::string password;
        std::string serialized;
    };
    std::vector<ToAdd> toAdd;
    std::vector<std::string> insertedKeys; // 本轮新预插的键；写盘失败需回滚
    toAdd.reserve(newEntries.size());
    insertedKeys.reserve(newEntries.size());
    for (const auto& e : newEntries) {
        const std::string key = CrackedListParser::apKey(e);
        if (m_crackedKeys.count(key))
            continue;
        if (!m_crackedKeys.insert(key).second)
            continue;
        insertedKeys.push_back(key);
        toAdd.push_back({key, e.password, CrackedListParser::serialize(e)});
    }
    if (toAdd.empty()) {
        // 无新增行：已有都重复，游标照常推进（避免每轮重复解析）
        m_outfileOffset = startPos + consumed;
        return;
    }

    // 提交到 worker 缓存：无论「自动导出已破解」开关是否开启，本次新增行都必须
    // 进入缓存（D-CPP-2：开关关闭时不再提前 return，否则本次会话新破解的哈希
    // 无法命中缓存 → WIFI 列表不刷绿）。键在去重阶段已预插 m_crackedKeys，此处
    // 补齐密码快照；写盘失败时按 insertedKeys 整体回滚。
    for (const auto& a : toAdd) {
        m_crackedKeys.insert(a.key);
        if (!a.password.empty())
            m_crackedPwdByKey[a.key] = a.password;
    }

    if (!cfg.autoExportCracked) {
        // 开关关闭：新行只进缓存（供本次会话刷绿），不写盘、不发信号
        m_outfileOffset = startPos + consumed;
        return;
    }

    // 写盘（共享互斥 + flush 校验 B4）。写盘前重读文件键集（D-CPP-4）：主线程
    // 「加入已破解」随时可能已把同一键持久化到 cracked.txt（hashcat -o 追加不
    // 覆盖），worker 内存缓存是管线启动快照会漏掉它 → 不重读就会二次写入重复
    // 行/把密码切成两行。已存在文件中的键不再写第二遍，其密码已在上面缓存提交
    // 时登记。
    std::scoped_lock lk(PathUtils::historyWriteMutex());
    const auto fileKeys = RanApExcluder::collectHistoricApKeys(cfg.crackedFile);
    if (!fileKeys.empty()) {
        size_t w = 0;
        for (size_t i = 0; i < toAdd.size(); ++i) {
            if (fileKeys.count(toAdd[i].key))
                continue;
            toAdd[w] = toAdd[i];
            insertedKeys[w] = insertedKeys[i];
            ++w;
        }
        toAdd.resize(w);
        insertedKeys.resize(w);
    }
    if (toAdd.empty()) {
        // 全部已被主线程先行落盘：字节已消耗，游标照常推进，跳过写入
        m_outfileOffset = startPos + consumed;
        return;
    }

    // 写盘失败需回滚本轮预插的键与密码缓存（D-CPP-10）：否则下轮重读会误判为
    // 已见而跳过该行（增量路径永久丢失）；游标不推进，下轮重读同一段字节自动
    // 重试。收尾的 persistCracked（appendNewCrackedFromOutfile）幂等兜底。
    auto rollbackCache = [&]() {
        for (const auto& k : insertedKeys) {
            m_crackedKeys.erase(k);
            m_crackedPwdByKey.erase(k);
        }
    };

    std::error_code ec;
    if (!cfg.crackedFile.parent_path().empty())
        std::filesystem::create_directories(cfg.crackedFile.parent_path(), ec);
    std::ofstream out(cfg.crackedFile,
                      std::ios::binary | std::ios::app | std::ios::out);
    if (!out) {
        // 打开失败：回滚缓存、游标不推进，下轮重试
        rollbackCache();
        emitLog("[警告] 已破解文件打开失败，增量写入已跳过（下轮重试）");
        return;
    }
    std::string data;
    for (const auto& a : toAdd)
        data += a.serialized + '\n';
    out.write(data.data(), std::streamsize(data.size()));
    out.flush();
    if (!out) {
        // 写盘失败（磁盘满等）：回滚缓存、游标不推进，下轮重试
        rollbackCache();
        emitLog("[警告] 实时写入已破解文件失败（磁盘满？）");
        return;
    }

    // 写盘成功：推进游标 + 通知主线程增量插入
    m_outfileOffset = startPos + consumed;
    emitLog("[信息] 实时同步 " + std::to_string(toAdd.size()) +
            " 个新破解到 已破解文件");
    QStringList newLines;
    {
        std::istringstream is(data);
        std::string ln;
        while (std::getline(is, ln)) {
            if (!ln.empty())
                newLines << QString::fromStdString(ln);
        }
    }
    emit crackedLinesAdded(newLines);
    emit crackedFileUpdated(int(toAdd.size()));
}

/// 把已破解文件（cracked.txt）的复合键与密码加载到 worker 缓存。
/// 每轮管线只加载一次，随 appendNewCrackedFromOutfile 增量更新，避免
/// emitCrackedRecords/实时并入每状态块重复读整个文件（B7）。
void PipelineRunner::loadCrackedFileState(const PipelineConfig& cfg)
{
    // 读文件键集/密码与 worker 自身增量写入、主线程 persistPending 并发写同一
    // 文件互斥（D-CPP-3）：不锁会读到半行/漏读，导致键集合快照残缺
    {
        std::scoped_lock lk(PathUtils::historyWriteMutex());
        m_crackedKeys.clear();
        m_crackedPwdByKey.clear();
        if (!cfg.crackedFile.empty()) {
            m_crackedKeys = RanApExcluder::collectHistoricApKeys(cfg.crackedFile);
            for (const auto& entry :
                 CrackedListParser::parseFile(cfg.crackedFile))
                if (!entry.password.empty())
                    m_crackedPwdByKey[CrackedListParser::apKey(entry)] =
                        entry.password;
        }
    }
    m_crackedStateLoaded = true;
}

QVariantMap PipelineRunner::statusSnapshotLocked() const
{
    QVariantMap info;
    // 只显示文件名（不显示完整路径）
    info[QStringLiteral("dict")] = QFileInfo(m_statusDict).fileName();
    info[QStringLiteral("speed")] = formatSpeed(m_statusSpeedHs);
    info[QStringLiteral("progress")] = m_statusProgress;
    info[QStringLiteral("progressText")] = m_statusProgressText;
    info[QStringLiteral("cracked")] = m_statusCracked;
    info[QStringLiteral("total")] = m_statusTotal;
    info[QStringLiteral("status")] = m_statusStatus;
    info[QStringLiteral("eta")] = !m_statusEta.isEmpty() ? m_statusEta : QStringLiteral("—");
    return info;
}

void PipelineRunner::emitStatusInfo()
{
    // 一次锁、一次快照：整组状态（QString 尤其）拷进局部后才发射，
    // 避免与 worker 的并发写/clear() 构成数据竞争与 UAF
    const QVariantMap info = [this] {
        std::scoped_lock lk(m_statusMutex);
        return statusSnapshotLocked();
    }();
    emit crackStatusChanged(info);
}

void PipelineRunner::emitStatusInfoLocked()
{
    emit crackStatusChanged(statusSnapshotLocked());
}

void PipelineRunner::resetStatusForDict(const std::filesystem::path& dict,
                                        const PipelineConfig& cfg)
{
    m_statusBlockStart = false;
    m_statusCachePct = -1;
    {
        // 整组一次持锁更新并补发，避免与主线程 setPaused 交错出半新半旧的状态
        std::scoped_lock lk(m_statusMutex);
        m_statusSpeedHs = 0.0;
        m_statusProgressText = QStringLiteral("0%");
        m_statusProgress = 0.0;
        m_statusCracked = 0;
        m_statusTotal = int(cfg.recordsLines.size());
        m_statusDict = dict.empty() ? QString()
                                    : PathUtils::toQString(dict.filename());
        m_statusStatus = QStringLiteral("运行中");
        m_statusEta.clear();
        emitStatusInfoLocked();
    }
}

void PipelineRunner::emitCrackedRecords(const PipelineConfig& cfg)
{
    // 全部在 worker 线程执行。绿标唯一真相 = 已破解文件（cracked.txt）键集：
    // 1) 先把 hashcat -o（password.txt）尾部新增行并入已破解文件
    //    （appendNewCrackedFromOutfile；autoExportCracked 只控制写盘与信号，
    //    新行始终进 worker 缓存保证刷绿；每轮从游标处续读，历史遗留行一次并入），
    //    并入即更新 worker 缓存（B7，不重读整个文件）；
    // 2) 从缓存把全量记录中键已命中的 {line, password, key} 发回主线程，
    //    由 Main.qml 调用 WifiListModel::applyCrackedInfos 刷绿。
    if (m_recordsAll.empty())
        return;

    appendNewCrackedFromOutfile(cfg);

    if (!m_crackedStateLoaded)
        loadCrackedFileState(cfg);

    QVariantList infos;
    infos.reserve(m_recordsAll.size());
    std::unordered_set<std::string> seenKeys;
    for (const auto& rec : m_recordsAll) {
        const std::string key = RanApExcluder::apKey(rec);
        if (!m_crackedKeys.count(key))
            continue;
        if (!seenKeys.insert(key).second)
            continue;
        QVariantMap m;
        m[QStringLiteral("line")] = QString::fromStdString(
            rec.rawLine.empty() ? rec.serialize() : rec.rawLine);
        const auto itC = m_crackedPwdByKey.find(key);
        m[QStringLiteral("password")] = QString::fromStdString(
            itC == m_crackedPwdByKey.end() ? std::string() : itC->second);
        m[QStringLiteral("key")] = QString::fromStdString(key);
        infos.append(m);
    }

    if (!infos.isEmpty())
        emit crackedRecordsReady(infos);
}

void PipelineRunner::runPipeline(bool crack)
{
    // B5：worker 只在入口经锁快照一次配置为局部 cfg，其后本次管线全部使用局部
    // 副本——主线程 setConfigMap（如排队跑包前更新）不再与 worker 的 m_config
    // 并发读写，消除数据竞争。密勒缓存以下每次运行重置，重新从文件增量起步。
    const PipelineConfig cfgBase = [this] {
        std::scoped_lock lk(m_configMutex);
        return m_config;
    }();
    // 剔除「路径已不存在」的字典（磁盘移除/路径写错）。目录必须保留：hashcat
    // 原生支持把文件夹当词表，会逐个跑目录下的文件。
    PipelineConfig cfg = cfgBase;
    std::vector<std::filesystem::path> droppedDicts;
    if (!cfg.dictPaths.empty()) {
        std::vector<std::filesystem::path> usable;
        usable.reserve(cfg.dictPaths.size());
        for (const auto& p : cfg.dictPaths) {
            std::error_code ec;
            if (!std::filesystem::exists(p, ec)) {
                // 打完整路径而非文件名：同名不同目录无法区分，末尾带分隔符时
                // filename() 还是空串。ec 区分「不存在」与「不可读」两种原因。
                droppedDicts.push_back(p);
                emitLog(QStringLiteral("[跳过字典] %1（%2）")
                             .arg(PathUtils::toQString(p),
                                  ec ? QString::fromStdString(ec.message())
                                     : QStringLiteral("文件不存在"))
                             .toStdString());
                continue;
            }
            usable.push_back(p);
        }
        cfg.dictPaths = std::move(usable);
    }
    m_outfileStateValid = false;
    m_outfileOffset = 0;
    m_outfileSigValid = false;
    m_outfileSig.clear();
    m_crackedStateLoaded = false;
    m_crackedKeys.clear();
    m_crackedPwdByKey.clear();

    if (crack) {
        // 点“开始跑包”立即刷新状态，不等 hashcat 首个状态块（通常要等数秒）。
        // 覆盖：状态=运行中、进度=0、字典=第一个字典、待跑数=勾选 AP 数。
        resetStatusForDict(cfg.dictPaths.empty()
                               ? std::filesystem::path()
                               : cfg.dictPaths.front(),
                           cfg);
    }

    // 阶段1/2: 转换 pcap → hc22000 → 合并去重
    // 跑包时若已从 WIFI 列表模型拿到当前勾选的 hc22000 行，直接复用（跳过转换/合并）
    MergeResult merged;
    // 转换出的全部记录（与 WIFI 列表一致，未经过合并的质量过滤）
    std::vector<Hc22000Record> allRecords;
    const bool hasModelLines = crack && !cfg.recordsLines.empty();
    if (hasModelLines) {
        emitProgress(PipelineStage::MergingHashes, "使用 WIFI 列表中的待跑记录");
        emitLog("[信息] 使用 WIFI 列表勾选的待跑记录（" +
                std::to_string(cfg.recordsLines.size()) + " 条）");
        merged.invalidCount = 0;
        merged.duplicateCount = 0;
        for (const auto& line : cfg.recordsLines) {
            const auto recOpt = Hc22000Record::parse(line);
            if (recOpt)
                merged.records.push_back(*recOpt);
            else
                ++merged.invalidCount;
        }
        merged.totalInput = int(cfg.recordsLines.size());
        emitLog("[信息] 待跑记录解析: " +
                std::to_string(merged.records.size()) + " 条有效" +
                (merged.invalidCount ? ", 无效 " +
                    std::to_string(merged.invalidCount) : ""));
    } else if (crack && m_cacheValid && cacheMatchesInputs(cfg)) {
        emitProgress(PipelineStage::MergingHashes, "复用内存中的转换结果");
        emitLog("[信息] 检测到拖入阶段的转换结果，直接复用（跳过转换/合并）");
        merged.records = m_cacheMerged;
        merged.totalInput = int(m_cacheMerged.size());
    } else {
        emitProgress(PipelineStage::ConvertingPcap, "开始转换握手包...");
        emitLog("[信息] 开始转换握手包...");

        PcapConverter::setToolPath(cfg.hcxToolPath);
        if (!cfg.hcxToolPath.empty()) {
            HcxHashTool::setToolPath(cfg.hcxToolPath.parent_path() / "hcxhashtool.exe");
        }
        HashcatRunner::setToolPath(cfg.hashcatToolPath);

        // 中文路径段必须经 QString→wstring 转换：const char* 字面量会按
        // ANSI 代码页(GBK)解码 UTF-8 字节，写出乱码目录名（如 杞崲）
        const auto convertedDir =
            cfg.workDir / PathUtils::toPath(QStringLiteral("转换")) /
            PathUtils::toPath(QStringLiteral(".converted"));
        std::error_code ec;
        std::filesystem::create_directories(convertedDir, ec);

        const auto results = PcapConverter::convertFiles(
            cfg.inputFiles, convertedDir,
            [this, &allRecords](const ConvertResult& r) {
                // 转换结果直接进模型（通过信号发回主线程）
                emit convertResultReady(
                    PathUtils::toQString(r.inputFile),
                    QString::fromStdString(r.message), r.success,
                    int(r.pairsWritten), r.exitCode);
                if (r.success) {
                    // 标记每条记录的来源文件（供合并去重统计）
                    auto fileRecords = r.records;
                    for (auto& rec : fileRecords)
                        rec.sourceFile = r.inputFile;
                    allRecords.insert(allRecords.end(),
                                      std::make_move_iterator(fileRecords.begin()),
                                      std::make_move_iterator(fileRecords.end()));
                    // 若为抓包文件，轻量扫描提取各 AP 信道与信号强度
                    struct PcapApMeta {
                        int channel = 0;
                        int freqMhz = 0;
                        int rssiDbm = -1000;
                        bool hasSignal = false;
                    };
                    std::unordered_map<std::string, PcapApMeta> apMetaMap;
                    if (capture::isCapture(capture::formatFromPath(r.inputFile.string()))) {
                        capture::PcapReader pcapReader(r.inputFile);
                        if (pcapReader.isOpen()) {
                            std::size_t sc = 0;
                            while (auto rawOpt = pcapReader.next()) {
                                if (++sc > 5000) break;
                                const auto& raw = *rawOpt;
                                int freq = raw.freqMhz.value_or(0);
                                std::optional<int> rssi = raw.rssiDbm;
                                std::size_t offset = 0;
                                if (raw.linktype == capture::kDltIeee80211Radio) {
                                    auto rt = capture::parseRadiotap(raw.data);
                                    if (!rt) continue;
                                    offset = rt->headerLen;
                                } else if (raw.linktype != capture::kDltIeee80211) {
                                    continue;
                                }
                                if (offset >= raw.data.size()) continue;
                                auto d11 = capture::parseDot11(raw.data.data() + offset, raw.data.size() - offset, raw.linktype);
                                if (d11.bssid.empty()) continue;
                                std::string normMac = d11.bssid;
                                normMac.erase(std::remove(normMac.begin(), normMac.end(), ':'), normMac.end());
                                normMac.erase(std::remove(normMac.begin(), normMac.end(), '-'), normMac.end());
                                for (auto& c : normMac) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                                auto& meta = apMetaMap[normMac];
                                if (freq > 0) {
                                    meta.freqMhz = freq;
                                    meta.channel = capture::freqToChannel(freq);
                                }
                                if (rssi.has_value()) {
                                    meta.hasSignal = true;
                                    if (*rssi > meta.rssiDbm) meta.rssiDbm = *rssi;
                                }
                            }
                        }
                    }

                    // 把握手记录（mac/essid/sourceFile/channel/rssi）发回主线程更新 WifiListModel / CrackTargetTreeModel
                    QVariantList recList;
                    recList.reserve(int(r.records.size()));
                    for (const auto& rec : r.records) {
                        QVariantMap m;
                        m[QStringLiteral("mac")] =
                            QString::fromStdString(rec.macAp);
                        m[QStringLiteral("essid")] =
                            QString::fromStdString(rec.essidText());
                        m[QStringLiteral("sourceFile")] =
                            PathUtils::toQString(r.inputFile);
                        m[QStringLiteral("line")] =
                            QString::fromStdString(rec.serialize());
                        std::string recMac = rec.macAp;
                        recMac.erase(std::remove(recMac.begin(), recMac.end(), ':'), recMac.end());
                        recMac.erase(std::remove(recMac.begin(), recMac.end(), '-'), recMac.end());
                        for (auto& c : recMac) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        auto it = apMetaMap.find(recMac);
                        if (it != apMetaMap.end()) {
                            if (it->second.channel > 0)
                                m[QStringLiteral("channel")] = it->second.channel;
                            if (it->second.freqMhz > 0)
                                m[QStringLiteral("freqMhz")] = it->second.freqMhz;
                            if (it->second.hasSignal)
                                m[QStringLiteral("rssi")] = it->second.rssiDbm;
                        }
                        recList.append(m);
                    }
                    emit recordsReady(recList);
                }
                emitLog(r.message);
            });

        if (m_cancel.load()) {
            emitProgress(PipelineStage::Idle, "已取消");
            finalize(1);
            return;
        }

        // 阶段2: 合并去重
        emitProgress(PipelineStage::MergingHashes, "合并去重...");
        emitLog("[信息] 合并去重...");
        merged = HashMerger::merge(allRecords);
        emitLog("[信息] 合并去重: " + std::to_string(merged.records.size()) +
                " 个 AP (输入 " + std::to_string(merged.totalInput) +
                ", 无效 " + std::to_string(merged.invalidCount) +
                ", 去重 " + std::to_string(merged.duplicateCount) + ")");

        // 每文件去重统计（发回主线程更新握手包列表状态）
        {
            QVariantList stats;
            for (const auto& input : cfg.inputFiles) {
                const auto inputStr = PathUtils::toQString(input);
                size_t total = 0;
                for (const auto& rec : allRecords) {
                    if (rec.sourceFile == input)
                        ++total;
                }
                size_t kept = 0;
                for (const auto& rec : merged.records) {
                    if (rec.sourceFile == input)
                        ++kept;
                }
                QVariantMap m;
                m[QStringLiteral("filePath")] = inputStr;
                m[QStringLiteral("total")] = qulonglong(total);
                m[QStringLiteral("kept")] = qulonglong(kept);
                stats.append(m);
            }
            emit mergeStatsReady(stats);
        }

        // 清理中间文件
        std::filesystem::remove_all(convertedDir, ec);

        // 保存内存缓存：下次跑包直接复用，免重复转换
        m_cacheMerged = merged.records;
        m_cacheInputs = cfg.inputFiles;
        m_cacheValid = true;
    }

    if (m_cancel.load()) {
        emitProgress(PipelineStage::Idle, "已取消");
        finalize(1);
        return;
    }

    // 保存当前全量记录，供已破解键集匹配刷绿（变绿要用全部）
    m_recordsAll = merged.records;
    auto records = std::move(merged.records);

    // 转换阶段标记历史「已跑过」AP（不排除，仅发回 WIFI 列表供「已跑过」过滤开关使用）
    // 基准必须用转换出的全部记录（与 WIFI 列表一致）：合并会丢弃质量分为负的记录，
    // 若按合并结果取交集，这些记录对应的 AP 会因不在合并结果里而漏标记。
    // 「跑过文件」与「已破解文件」都算历史：联合取并集后再匹配。
    // 匹配键为 (MAC+ESSID) 复合键：同一 MAC 不同名字是不同 WiFi。
    if (!crack) {
        const auto historyKeys = RanApExcluder::collectHistoricApKeys(
            { cfg.historyFile, cfg.crackedFile });
        QStringList skipped;
        std::unordered_set<std::string> matched;
        for (auto& key :
             RanApExcluder::matchedApKeys(allRecords, historyKeys)) {
            matched.insert(key);
            skipped.append(QString::fromStdString(key));
        }
        if (historyKeys.empty())
            emitLog(QStringLiteral(
                        "[信息] 「跑过文件」与「已破解文件」未发现记录，无已跳过 AP")
                        .toStdString());
        else {
            emitLog("[信息] 历史已跑 AP: " + std::to_string(skipped.size()) +
                    " 个（可在「已跑过」开关中显示/过滤）");
            // 诊断：转换出但不在历史中的 AP——即不会被过滤的项
            QStringList unmatched;
            std::unordered_set<std::string> seen;
            for (const auto& rec : allRecords) {
                std::string mac = rec.macAp;
                for (auto& c : mac)
                    c = char(std::tolower(static_cast<unsigned char>(c)));
                if (seen.insert(mac).second &&
                    !matched.count(RanApExcluder::apKey(rec)))
                    unmatched.append(QString::fromStdString(mac));
            }
            if (!unmatched.isEmpty())
                emitLog("[信息] 不在「跑过/已破解」中的 AP（不会过滤）: " +
                        unmatched.join(QStringLiteral(", ")).toStdString());
        }
        emit skippedApKeysReady(skipped);
    }

    if (m_cancel.load()) {
        emitProgress(PipelineStage::Idle, "已取消");
        finalize(1);
        return;
    }

    // 写入 HB.hc22000：跑包时从内存结果落盘供 hashcat 使用（拖入阶段不写盘）
    if (crack) {
        {
            std::error_code dirEc;
            std::filesystem::create_directories(
                cfg.mergedHashFile.parent_path(), dirEc);
        }
        HashMerger::writeHc22000(cfg.mergedHashFile, records);
        emitLog("[信息] 已写入 " +
                PathUtils::toQString(cfg.mergedHashFile).toStdString() + " (" +
                std::to_string(records.size()) + " 条)");
    }

    if (!crack) {
        // 转换/合并完成后立即同步历史已破解状态（打开后添加握手包即变绿）
        emitCrackedRecords(cfg);
        emitProgress(PipelineStage::Done, "转换合并完成");
        emitLog("[成功] 转换合并完成（仅内存预览，未写入文件）");
        finalize(0);
        return;
    }

    // 参数面板参数（HashcatConfigModel 快照）→ HashcatRunner 配置；
    // 映射逻辑与参数面板「命令行预览」共用 HashcatRunner::configFromMap，
    // 避免两处各自维护字段列表而漂移。potfile 输出位置由配置强制指定：
    // hashcat 与 UI 读取/导出必须读同一文件
    const HashcatConfig hcConfig =
        HashcatRunner::configFromMap(cfg.hashcatParams, cfg.potfilePath);

    // 掩码攻击（-a 3）不需要字典。必须**先**判定攻击模式再判字典是否可用：
    // Main.qml 对 attackMode 3 特意放行字典检查，这里若先查字典，
    // 掩码用户会被"勾选的字典路径都不存在"这种纯误报掐掉。
    const bool maskAttack = hcConfig.attackMode == 3;

    // 阶段4: 加载字典
    emitProgress(PipelineStage::LoadingDictionaries, "加载字典...");
    emitLog("[信息] 加载字典...");
    if (cfg.dictPaths.empty() && !maskAttack) {
        // 两种"没字典"要分开报：用户一个都没勾 vs 勾选的被存在性过滤全丢掉
        const QString msg =
            droppedDicts.empty()
                ? QStringLiteral("没有勾选任何字典，请先在字典列表中勾选")
                : (QStringLiteral("勾选的 %1 个字典路径都不存在：\n%2")
                       .arg(droppedDicts.size())
                       .arg([&droppedDicts] {
                           QStringList l;
                           for (const auto& p : droppedDicts)
                               l << QStringLiteral("  • ") + PathUtils::toQString(p);
                           return l.join(QLatin1Char('\n'));
                       }()));
        emitProgress(PipelineStage::Error, "没有可用的字典");
        emitLog(QStringLiteral("[错误] %1").arg(msg).toStdString());
        emit errorOccurred(msg);
        finalize(1);
        return;
    }

    if (m_cancel.load()) {
        emitProgress(PipelineStage::Idle, "已取消");
        finalize(1);
        return;
    }

    // 阶段5: 跑包（逐字典执行）
    emitProgress(PipelineStage::Cracking, "开始跑包...");
    emitLog("[信息] 开始跑包...");

    // 确保输出目录（password.txt / potfile 所在目录）存在
    {
        std::error_code outEc;
        std::filesystem::create_directories(cfg.outFile.parent_path(), outEc);
    }

    // 掩码攻击（-a 3）无需字典：即使字典没勾选也至少执行一轮
    const size_t dictCount =
        cfg.dictPaths.empty() ? 1 : cfg.dictPaths.size();

    int exitCode = 0;
    for (size_t i = 0; i < dictCount; ++i) {
        if (m_cancel.load())
            break;

        std::filesystem::path dict;
        if (!cfg.dictPaths.empty())
            dict = cfg.dictPaths[i];
        const std::string label =
            (maskAttack && cfg.dictPaths.empty())
                ? "掩码攻击"
                : ("字典 " + std::to_string(i + 1) + "/" +
                   std::to_string(cfg.dictPaths.size()) + ": " +
                   PathUtils::toQString(dict.filename()).toStdString());
        // 切换字典立即刷新进度/状态（0%、运行中、新字典名），不等 hashcat 加载
        resetStatusForDict(dict, cfg);
        emitLog("[信息] 开始跑包 (" + label + ")");

        // 输出分帧器 + 缓存进度日志节流状态（每轮字典重置）
        OutputFraming::OutputFramer framer;
        int lastLoggedCachePct = -1;

        // 统一处理分帧后的一条记录：剥 ANSI、去空行、缓存进度按整数百分比节流、
        // 进日志视图 + 状态解析。增量路径走子进程字节块，收尾路径走进程退出后的残片
        const auto consumeRecords = [this, &dict, &cfg, &lastLoggedCachePct](
                                        const QList<QString>& records) {
            // hashcat 输出含 \x1B[2J 等重绘序列，剥掉再进日志/状态匹配
            static const QRegularExpression ansiRe(
                QStringLiteral("\x1B\\[[0-9;]*[A-Za-z]"));
            // hashcat 每个交互状态块以菜单提示行收尾：
            //   [s]tatus [p]ause [b]ypass [c]heckpoint [f]inish [q]uit =>
            // 只在块结束后补一个空行分隔（逐行回调，不能给每行都垫空白）
            static const QString menuEnd(
                QStringLiteral("[s]tatus [p]ause [b]ypass"));
            bool blockEnded = false;
            for (const QString& part : records) {
                QString t = part;
                t.remove(ansiRe);
                t = t.trimmed();
                if (t.isEmpty())
                    continue;
                // 缓存构建进度点：大字典会连着输出几十~几千条，整数百分比
                // 变化才写日志（状态/进度条每次都更新，不受节流影响）
                // t 直接以 QString 往下传：转成 std::string 再解回 QString
                // 是纯浪费（每条记录多 3 次堆分配 + 1 次 QString detach）
                const int pct = OutputFraming::cacheBuildPercent(t);
                if (pct >= 0) {
                    if (pct != lastLoggedCachePct) {
                        lastLoggedCachePct = pct;
                        emitLog(t);
                    }
                } else {
                    emitLog(t);
                }
                parseCrackLine(t, dict, cfg);
                if (t.contains(menuEnd))
                    blockEnded = true;
            }
            // 每个状态块（以菜单提示行结束）之后留一个空行，便于阅读
            if (blockEnded)
                emitLog("");
        };

        const int code = HashcatRunner::runCrack(
            hcConfig, cfg.mergedHashFile, dict, cfg.outFile,
            // 子进程按字节块交付（见 HashcatRunner::runCrack：不能用 readLine
            // 按换行分帧，构建字典缓存的进度点之间没有任何换行符）。这里用
            // OutputFramer 统一按 '\n' / '\r' / 缓存进度前缀切记录
            [&consumeRecords, &framer](const std::string& chunk) {
                consumeRecords(framer.feed(chunk));
            }, &m_cancel, &m_paused, &m_finish);
        // hashcat 已退出，末尾没有 \r/\n 的半行也交出去，别把最后一条状态吞了
        consumeRecords(framer.flush());

        if (m_cancel.load()) {
            emitLog("[信息] 已取消");
            exitCode = 1;
            break;
        }
        if (m_finish.load()) {
            // Finish/正常结束：当前攻击已优雅结束，跳过剩余字典
            emitLog("[信息] 已请求正常结束，跳过剩余字典");
            exitCode = 0;
            break;
        }
        // hashcat 7.x 退出码（docs/exit_status_code.txt，本机实测确认）：
        //   0 = 已破解 —— 本轮字典已把当前批次哈希全部破解完，剩余字典无可跑目标
        //       （再跑会 "No hashes loaded" 空跑），立即结束整个跑包；
        //   1 = 已穷尽 —— 本轮字典正常跑完但仍有哈希未破解，继续下一个字典；
        //   2+ = 用户中止，负值 = 运行失败，均终止整个跑包。
        if (code != 0 && code != 1) {
            emitLog("[错误] hashcat 退出码: " + std::to_string(code));
            exitCode = code;
            break;
        }
        if (code == 0) {
            emitLog("[成功] 全部已破解，跳过剩余字典");
            break;
        }
        emitLog("[成功] 字典完成: " +
                PathUtils::toQString(dict.filename()).toStdString() +
                "（已穷尽）");
    }

    // 收尾统一在「取消/正常完成」路径都执行：password.txt 里写出的破解是真实的，
    // 取消也必须同步到「已破解文件」，否则 QML 收尾按「已破解文件」重建绿标时，
    // 会把本次已破解、但尚未落盘的记录覆盖回未破解（视图/导出丢破解）。
    auto persistCracked = [this, &cfg]() {
        if (cfg.autoExportCracked) {
            emitLog("[信息] 导出已破解握手到 已破解文件...");
            // 幂等：游标已推进，只补尚未并入的 password.txt 尾部（含历史遗留行），
            // 并入即持久化，绿标下次启动仍在
            appendNewCrackedFromOutfile(cfg);
        } else {
            emitLog("[信息] 「自动导出已破解」已关闭，跳过导出");
        }
    };

    if (m_cancel.load()) {
        persistCracked();
        // 取消路径补一次键集同步（幂等），确保停止瞬间已破解的记录仍保持绿标。
        // 取消不追加「跑过文件」：字典未跑完，避免把未穷尽的 AP 提前标记为已跑过。
        emitCrackedRecords(cfg);
        emitProgress(PipelineStage::Idle, "已取消");
        finalize(1);
        return;
    }

    persistCracked();
    if (cfg.autoAppendRan) {
        if (!droppedDicts.empty()) {
            // 有字典被静默丢弃 → 本轮并未覆盖完整词表空间。若照常把**全部** AP
            // 记为已跑过，下次 RanApExcluder 会把它们全排除，这些 AP 就永久退出
            // 攻击面，而唯一证据只是一行 [跳过字典] 日志。故本轮不记账。
            emitLog(QStringLiteral("[警告] 有 %1 个字典被跳过，本轮不追加「跑过文件」"
                                   "（补齐字典路径后重跑即可）")
                         .arg(droppedDicts.size())
                         .toStdString());
        } else {
            emitLog("[信息] 追加已破解 AP 到 跑过文件...");
            const auto appended =
                RanApExcluder::appendRecords(cfg.historyFile, records);
            emitLog("[信息] 已追加到跑过文件: " + std::to_string(appended) + " 条");
        }
    }
    // 收尾再同步一次（幂等，确保终态变绿 + 计数）
    emitCrackedRecords(cfg);

    emitProgress(PipelineStage::Done, "跑包完成");
    emitLog(droppedDicts.empty() ? "[成功] 跑包完成"
                                  : "[警告] 跑包完成（有字典被跳过，未记账）");
    finalize(exitCode);
}

} // namespace wifitools