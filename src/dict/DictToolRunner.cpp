#include "DictToolRunner.h"
#include "DictIo.h"
#include "../utils/PathUtils.h"

#include <QDir>
#include <QFileInfo>

#include <cstdint>
#include <filesystem>
#include <system_error>

namespace wifitools {

DedupRequest DedupRequest::fromVariantMap(const QVariantMap& m)
{
    DedupRequest r;
    r.targetPaths = m.value(QStringLiteral("targetPaths")).toStringList();
    r.referencePaths = m.value(QStringLiteral("referencePaths")).toStringList();
    if (m.contains(QStringLiteral("outputDir")))
        r.outputDir = m.value(QStringLiteral("outputDir")).toString();
    if (m.contains(QStringLiteral("mergedFileName"))) {
        const QString v = m.value(QStringLiteral("mergedFileName")).toString();
        if (!v.isEmpty())
            r.mergedFileName = v;
    }
    if (m.contains(QStringLiteral("mode")))
        r.mode = m.value(QStringLiteral("mode")).toInt();
    if (m.contains(QStringLiteral("keepPolicy")))
        r.keepPolicy = m.value(QStringLiteral("keepPolicy")).toInt();
    if (m.contains(QStringLiteral("strategy")))
        r.strategy = m.value(QStringLiteral("strategy")).toInt();
    if (m.contains(QStringLiteral("writeTarget")))
        r.writeTarget = m.value(QStringLiteral("writeTarget")).toInt();
    if (m.contains(QStringLiteral("recursive")))
        r.recursive = m.value(QStringLiteral("recursive")).toBool();
    if (m.contains(QStringLiteral("extensionFilter")))
        r.extensionFilter = m.value(QStringLiteral("extensionFilter")).toBool();
    if (m.contains(QStringLiteral("skipEmptyLines")))
        r.skipEmptyLines = m.value(QStringLiteral("skipEmptyLines")).toBool();
    if (m.contains(QStringLiteral("autoToUtf8")))
        r.autoToUtf8 = m.value(QStringLiteral("autoToUtf8")).toBool();
    if (m.contains(QStringLiteral("trimBlank")))
        r.trimBlank = m.value(QStringLiteral("trimBlank")).toBool();
    if (m.contains(QStringLiteral("lowerCase")))
        r.lowerCase = m.value(QStringLiteral("lowerCase")).toBool();
    if (m.contains(QStringLiteral("mergeToSingle")))
        r.mergeToSingle = m.value(QStringLiteral("mergeToSingle")).toBool();
    return r;
}

DedupOptions DedupRequest::toOptions() const
{
    DedupOptions o;
    o.mode = (mode == 1) ? DedupMode::Reference : DedupMode::MultiFile;
    o.policy = (keepPolicy == 1) ? KeepPolicy::PreferSmaller : KeepPolicy::PreferLarger;
    switch (strategy) {
    case 1: o.strategy = Strategy::Memory; break;
    case 2: o.strategy = Strategy::External; break;
    default: o.strategy = Strategy::Auto; break;
    }
    o.writeTarget = (writeTarget == 1) ? WriteTarget::InPlace : WriteTarget::OutputDir;
    o.recursive = recursive;
    o.extensionFilter = extensionFilter;
    o.skipEmptyLines = skipEmptyLines;
    o.autoToUtf8 = autoToUtf8;
    unsigned n = static_cast<unsigned>(Normalize::None);
    if (trimBlank)
        n |= static_cast<unsigned>(Normalize::TrimBlank);
    if (lowerCase)
        n |= static_cast<unsigned>(Normalize::LowerCase);
    o.normalize = static_cast<Normalize>(n);
    o.mergeToSingle = mergeToSingle;
    if (!mergedFileName.isEmpty())
        o.mergedFileName = PathUtils::toPath(mergedFileName);
    if (!outputDir.isEmpty())
        o.outputDir = PathUtils::toPath(outputDir);
    return o;
}

FilterRequest FilterRequest::fromVariantMap(const QVariantMap& m)
{
    FilterRequest r;
    r.targetPaths = m.value(QStringLiteral("targetPaths")).toStringList();
    if (m.contains(QStringLiteral("outputDir")))
        r.outputDir = m.value(QStringLiteral("outputDir")).toString();
    if (m.contains(QStringLiteral("writeTarget")))
        r.writeTarget = m.value(QStringLiteral("writeTarget")).toInt();
    if (m.contains(QStringLiteral("lengthFilter")))
        r.lengthFilter = m.value(QStringLiteral("lengthFilter")).toBool();
    if (m.contains(QStringLiteral("minLength")))
        r.minLength = m.value(QStringLiteral("minLength")).toInt();
    if (m.contains(QStringLiteral("maxLength")))
        r.maxLength = m.value(QStringLiteral("maxLength")).toInt();
    if (m.contains(QStringLiteral("cjkPolicy")))
        r.cjkPolicy = m.value(QStringLiteral("cjkPolicy")).toInt();
    if (m.contains(QStringLiteral("containsText")))
        r.containsText = m.value(QStringLiteral("containsText")).toString();
    if (m.contains(QStringLiteral("excludesText")))
        r.excludesText = m.value(QStringLiteral("excludesText")).toString();
    if (m.contains(QStringLiteral("recursive")))
        r.recursive = m.value(QStringLiteral("recursive")).toBool();
    if (m.contains(QStringLiteral("extensionFilter")))
        r.extensionFilter = m.value(QStringLiteral("extensionFilter")).toBool();
    if (m.contains(QStringLiteral("autoToUtf8")))
        r.autoToUtf8 = m.value(QStringLiteral("autoToUtf8")).toBool();
    return r;
}

FilterOptions FilterRequest::toOptions() const
{
    FilterOptions o;
    o.lengthFilter = lengthFilter;
    o.minLength = minLength;
    o.maxLength = maxLength;
    switch (cjkPolicy) {
    case 1: o.cjkPolicy = CjkPolicy::OnlyCjk; break;
    case 2: o.cjkPolicy = CjkPolicy::NoCjk; break;
    default: o.cjkPolicy = CjkPolicy::Any; break;
    }
    o.containsText = containsText;
    o.excludesText = excludesText;
    o.writeTarget = (writeTarget == 1) ? WriteTarget::InPlace : WriteTarget::OutputDir;
    o.recursive = recursive;
    o.extensionFilter = extensionFilter;
    o.autoToUtf8 = autoToUtf8;
    if (!outputDir.isEmpty())
        o.outputDir = PathUtils::toPath(outputDir);
    return o;
}

MergeRequest MergeRequest::fromVariantMap(const QVariantMap& m)
{
    MergeRequest r;
    if (m.contains(QStringLiteral("sourcePaths")))
        r.sourcePaths = m.value(QStringLiteral("sourcePaths")).toStringList();
    else
        r.sourcePaths = m.value(QStringLiteral("targetPaths")).toStringList();
    if (m.contains(QStringLiteral("outputDir")))
        r.outputDir = m.value(QStringLiteral("outputDir")).toString();
    if (m.contains(QStringLiteral("mergedFileName"))) {
        const QString v = m.value(QStringLiteral("mergedFileName")).toString();
        if (!v.isEmpty())
            r.mergedFileName = v;
    }
    if (m.contains(QStringLiteral("recursive")))
        r.recursive = m.value(QStringLiteral("recursive")).toBool();
    if (m.contains(QStringLiteral("extensionFilter")))
        r.extensionFilter = m.value(QStringLiteral("extensionFilter")).toBool();
    if (m.contains(QStringLiteral("autoToUtf8")))
        r.autoToUtf8 = m.value(QStringLiteral("autoToUtf8")).toBool();
    return r;
}

MergeOptions MergeRequest::toOptions() const
{
    MergeOptions o;
    o.recursive = recursive;
    o.extensionFilter = extensionFilter;
    o.autoToUtf8 = autoToUtf8;
    if (!outputDir.isEmpty())
        o.outputDir = PathUtils::toPath(outputDir);
    if (!mergedFileName.isEmpty())
        o.mergedFileName = PathUtils::toPath(mergedFileName);
    return o;
}

SplitRequest SplitRequest::fromVariantMap(const QVariantMap& m)
{
    SplitRequest r;
    if (m.contains(QStringLiteral("sourcePaths")))
        r.sourcePaths = m.value(QStringLiteral("sourcePaths")).toStringList();
    else
        r.sourcePaths = m.value(QStringLiteral("targetPaths")).toStringList();
    if (m.contains(QStringLiteral("outputDir")))
        r.outputDir = m.value(QStringLiteral("outputDir")).toString();
    if (m.contains(QStringLiteral("mode")))
        r.mode = m.value(QStringLiteral("mode")).toInt();
    if (m.contains(QStringLiteral("partCount")))
        r.partCount = m.value(QStringLiteral("partCount")).toInt();
    if (m.contains(QStringLiteral("partSizeMiB")))
        r.partSizeMiB = m.value(QStringLiteral("partSizeMiB")).toLongLong();
    if (m.contains(QStringLiteral("recursive")))
        r.recursive = m.value(QStringLiteral("recursive")).toBool();
    if (m.contains(QStringLiteral("extensionFilter")))
        r.extensionFilter = m.value(QStringLiteral("extensionFilter")).toBool();
    if (m.contains(QStringLiteral("autoToUtf8")))
        r.autoToUtf8 = m.value(QStringLiteral("autoToUtf8")).toBool();
    return r;
}

SplitOptions SplitRequest::toOptions() const
{
    SplitOptions o;
    o.mode = (mode == 1) ? SplitMode::BySize : SplitMode::ByCount;
    o.partCount = partCount;
    o.partSizeBytes = partSizeMiB > 0
        ? static_cast<std::uint64_t>(partSizeMiB) << 20
        : 0;
    o.recursive = recursive;
    o.extensionFilter = extensionFilter;
    o.autoToUtf8 = autoToUtf8;
    if (!outputDir.isEmpty())
        o.outputDir = PathUtils::toPath(outputDir);
    return o;
}

DictToolRunner::DictToolRunner(QObject* parent)
    : QObject(parent)
{
}

DictToolRunner::~DictToolRunner()
{
    m_cancel.store(true);
    if (m_worker.joinable())
        m_worker.join();
}

QString DictToolRunner::statusText() const
{
    std::lock_guard<std::mutex> lk(m_mutex);
    return m_statusText;
}

QString DictToolRunner::lastMergedOutput() const
{
    std::lock_guard<std::mutex> lk(m_mutex);
    return m_lastMerged;
}

QString DictToolRunner::lastOutputDir() const
{
    std::lock_guard<std::mutex> lk(m_mutex);
    return m_lastDir;
}

void DictToolRunner::setStatus(const QString& s)
{
    std::lock_guard<std::mutex> lk(m_mutex);
    m_statusText = s;
}

void DictToolRunner::setLastOutputs(const QString& merged, const QString& dir)
{
    std::lock_guard<std::mutex> lk(m_mutex);
    m_lastMerged = merged;
    m_lastDir = dir;
}

void DictToolRunner::emitLog(const QString& line)
{
    emit logLine(line);
}

void DictToolRunner::emitProgress(int pct, const QString& text)
{
    if (pct < 0)
        pct = 0;
    if (pct > 100)
        pct = 100;
    m_percent.store(pct);
    setStatus(text);
    emit progressChanged(pct, text);
}

QString DictToolRunner::startDedup(const DedupRequest& req)
{
    if (m_running.load())
        return QStringLiteral("任务正在运行中，请等待完成或取消后再试");
    if (req.targetPaths.isEmpty())
        return QStringLiteral("请选择至少一个目标文件或目录");
    // 输出目录仅 OutputDir 模式需要：InPlace 直接覆盖源文件，不需要输出目录
    //（对齐 DedupPanel.qml validate：writeTarget===0 才要求非空；合并文件同样
    // 落在输出目录下，故 mergeToSingle 不改变该要求）
    if (req.writeTarget == 0 && req.outputDir.isEmpty())
        return QStringLiteral("输出目录为空，请先选择输出目录");
    if (req.mode == 1 && req.referencePaths.isEmpty())
        return QStringLiteral("参考去重需要至少一个参考文件");
    // S-1：合并文件名只允许纯文件名（禁 / \ : 与 ..，防目录穿越/绝对路径覆盖）
    if (req.mergeToSingle && req.writeTarget == 0
        && !PathUtils::isSafeFileName(req.mergedFileName))
        return QStringLiteral("合并文件名非法，不能包含 / \\ : 或 ..");

    if (m_worker.joinable())
        m_worker.join();
    m_cancel.store(false);
    m_running.store(true);
    m_percent.store(0);
    setStatus(QStringLiteral("准备中"));
    setLastOutputs({}, req.outputDir);
    emit runningChanged();

    DedupRequest copy = req;
    m_worker = std::thread([this, copy]() { runInternal(copy); });
    return {};
}

QString DictToolRunner::startDedupFromMap(const QVariantMap& map)
{
    return startDedup(DedupRequest::fromVariantMap(map));
}

QString DictToolRunner::startThreaded()
{
    if (m_running.load())
        return QStringLiteral("任务正在运行中，请等待完成或取消后再试");
    if (m_worker.joinable())
        m_worker.join();
    m_cancel.store(false);
    m_running.store(true);
    m_percent.store(0);
    setStatus(QStringLiteral("准备中"));
    emit runningChanged();
    return {};
}

QString DictToolRunner::startFilter(const FilterRequest& req)
{
    if (m_running.load())
        return QStringLiteral("任务正在运行中，请等待完成或取消后再试");
    if (req.targetPaths.isEmpty())
        return QStringLiteral("请选择至少一个目标文件或目录");
    if (req.writeTarget == 0 && req.outputDir.isEmpty())
        return QStringLiteral("输出目录为空，请先选择输出目录");
    if (const QString err = DictFilterEngine::validate(req.toOptions()); !err.isEmpty())
        return err;
    if (const QString busy = startThreaded(); !busy.isEmpty())
        return busy;
    setLastOutputs({}, req.outputDir);
    FilterRequest copy = req;
    m_worker = std::thread([this, copy]() { runFilterInternal(copy); });
    return {};
}

QString DictToolRunner::startFilterFromMap(const QVariantMap& map)
{
    return startFilter(FilterRequest::fromVariantMap(map));
}

QString DictToolRunner::startMerge(const MergeRequest& req)
{
    if (m_running.load())
        return QStringLiteral("任务正在运行中，请等待完成或取消后再试");
    if (req.sourcePaths.isEmpty())
        return QStringLiteral("请选择至少一个来源文件或目录");
    if (req.outputDir.isEmpty())
        return QStringLiteral("输出目录为空，请先选择输出目录");
    if (const QString err = DictMergeEngine::validate(req.toOptions()); !err.isEmpty())
        return err;
    if (const QString busy = startThreaded(); !busy.isEmpty())
        return busy;
    setLastOutputs({}, req.outputDir);
    MergeRequest copy = req;
    m_worker = std::thread([this, copy]() { runMergeInternal(copy); });
    return {};
}

QString DictToolRunner::startMergeFromMap(const QVariantMap& map)
{
    return startMerge(MergeRequest::fromVariantMap(map));
}

QString DictToolRunner::startSplit(const SplitRequest& req)
{
    if (m_running.load())
        return QStringLiteral("任务正在运行中，请等待完成或取消后再试");
    if (req.sourcePaths.isEmpty())
        return QStringLiteral("请选择至少一个来源文件或目录");
    if (req.outputDir.isEmpty())
        return QStringLiteral("输出目录为空，请先选择输出目录");
    if (const QString err = DictSplitEngine::validate(req.toOptions()); !err.isEmpty())
        return err;
    if (const QString busy = startThreaded(); !busy.isEmpty())
        return busy;
    setLastOutputs({}, req.outputDir);
    SplitRequest copy = req;
    m_worker = std::thread([this, copy]() { runSplitInternal(copy); });
    return {};
}

QString DictToolRunner::startSplitFromMap(const QVariantMap& map)
{
    return startSplit(SplitRequest::fromVariantMap(map));
}

void DictToolRunner::cancel()
{
    m_cancel.store(true);
}

namespace {

// 行数中文格式化：≥1 亿 → "1.2 亿行"，≥1 万 → "12.3 万行"，否则 "123 行"
QString formatLines(std::uint64_t lines)
{
    if (lines >= 100000000ULL) {
        return QString::number(lines / 100000000.0, 'f', 1) + QStringLiteral(" 亿行");
    }
    if (lines >= 10000ULL) {
        return QString::number(lines / 10000.0, 'f', 1) + QStringLiteral(" 万行");
    }
    return QString::number(lines) + QStringLiteral(" 行");
}

// 内存字节格式化：GB / MB / KB / B
QString formatBytes(std::uint64_t bytes)
{
    if (bytes >= (1ULL << 30))
        return QString::number(bytes / 1073741824.0, 'f', 1) + QStringLiteral(" GB");
    if (bytes >= (1ULL << 20))
        return QString::number(bytes / 1048576.0, 'f', 1) + QStringLiteral(" MB");
    if (bytes >= (1ULL << 10))
        return QString::number(bytes / 1024.0, 'f', 1) + QStringLiteral(" KB");
    return QString::number(bytes) + QStringLiteral(" B");
}

QString strategyName(Strategy s)
{
    return s == Strategy::Memory ? QStringLiteral("内存去重")
                                 : QStringLiteral("磁盘排序去重");
}

} // namespace

void DictToolRunner::requestEstimate(const QVariantMap& map)
{
    const QString tool = map.value(QStringLiteral("tool")).toString().toLower();

    auto emitNoInputsHint = [this]() {
        emit estimateReady(QStringLiteral("添加字典后显示预计规模与自动选型"));
    };
    auto emitNoFilesHint = [this]() {
        emit estimateReady(QStringLiteral("未找到可处理文件，请检查路径与扩展名过滤"));
    };
    auto toInputs = [](const QStringList& paths) {
        std::vector<std::string> inputs;
        inputs.reserve(static_cast<std::size_t>(paths.size()));
        for (const auto& s : paths)
            inputs.push_back(s.toUtf8().toStdString());
        return inputs;
    };

    // —— 过滤：抽样通过率 → 预计保留行数 ——
    if (tool == QStringLiteral("filter")) {
        const FilterRequest req = FilterRequest::fromVariantMap(map);
        if (req.targetPaths.isEmpty()) {
            emitNoInputsHint();
            return;
        }
        FilterOptions opts = req.toOptions();
        std::vector<QString> warnings;
        auto files = dictio::expand(toInputs(req.targetPaths), req.recursive,
                                    req.extensionFilter, &warnings);
        if (files.empty()) {
            emitNoFilesHint();
            return;
        }
        const FilterEstimate est = DictFilterEngine::estimate(files, opts);
        const int ratePct = static_cast<int>(est.passRate * 100.0 + 0.5);
        const QString text =
            QStringLiteral("预计 %1（共 %2 个文件）· 抽样通过率 %3% · 预计保留 %4")
                .arg(formatLines(est.estimatedLines))
                .arg(files.size())
                .arg(ratePct)
                .arg(formatLines(est.estimatedKept));
        emit estimateReady(text);
        return;
    }

    // —— 合并：总字节 + 抽样估算总行数 + 输出名 ——
    if (tool == QStringLiteral("merge")) {
        const MergeRequest req = MergeRequest::fromVariantMap(map);
        if (req.sourcePaths.isEmpty()) {
            emitNoInputsHint();
            return;
        }
        MergeOptions opts = req.toOptions();
        std::vector<QString> warnings;
        auto files = dictio::expand(toInputs(req.sourcePaths), req.recursive,
                                    req.extensionFilter, &warnings);
        if (files.empty()) {
            emitNoFilesHint();
            return;
        }
        std::uint64_t totalBytes = 0;
        for (const auto& sf : files)
            totalBytes += sf.size;
        // 行数按「不过滤」抽样估算（与过滤同一采样口径：每文件 1 MiB、最多 20 文件）
        FilterOptions fo;
        const FilterEstimate lest = DictFilterEngine::estimate(files, fo);
        const QString outName = req.mergedFileName.isEmpty()
            ? QStringLiteral("合并字典.txt")
            : req.mergedFileName;
        const QString text =
            QStringLiteral("共 %1 个文件 · 预计 %2 / %3 · 输出 %4")
                .arg(files.size())
                .arg(formatBytes(totalBytes))
                .arg(formatLines(lest.estimatedLines))
                .arg(outName);
        emit estimateReady(text);
        return;
    }

    // —— 拆分：预计片数（按份数提示需先统计行数） ——
    if (tool == QStringLiteral("split")) {
        const SplitRequest req = SplitRequest::fromVariantMap(map);
        if (req.sourcePaths.isEmpty()) {
            emitNoInputsHint();
            return;
        }
        SplitOptions opts = req.toOptions();
        std::vector<QString> warnings;
        auto files = dictio::expand(toInputs(req.sourcePaths), req.recursive,
                                    req.extensionFilter, &warnings);
        if (files.empty()) {
            emitNoFilesHint();
            return;
        }
        const SplitEstimate est = DictSplitEngine::estimate(files, opts);
        std::uint64_t totalBytes = 0;
        for (const auto& sf : files)
            totalBytes += sf.size;
        QString text = QStringLiteral("共 %1 个文件 · %2 · 预计 %3 片")
                           .arg(files.size())
                           .arg(formatBytes(totalBytes))
                           .arg(est.estimatedParts);
        if (est.needsTwoPass)
            text += QStringLiteral(" · 按份数需先统计行数（约一遍读取）");
        emit estimateReady(text);
        return;
    }

    const DedupRequest req = DedupRequest::fromVariantMap(map);
    // 空输入也回默认提示：保证预估行永远有内容，不出现空白
    if (req.targetPaths.isEmpty()) {
        emit estimateReady(QStringLiteral("添加字典后显示预计规模与自动选型"));
        return;
    }
    DedupOptions opts = req.toOptions();

    std::vector<std::string> inputs;
    inputs.reserve(static_cast<std::size_t>(req.targetPaths.size()));
    for (const auto& s : req.targetPaths)
        inputs.push_back(s.toUtf8().toStdString());

    std::vector<QString> warnings;
    auto files = DedupEngine::expand(inputs, req.recursive, req.extensionFilter, &warnings);
    if (files.empty()) {
        emit estimateReady(QStringLiteral("未找到可处理文件，请检查路径与扩展名过滤"));
        return;
    }

    const Estimate est = DedupEngine::estimate(files, opts, 0);
    const Strategy resolved = DedupEngine::resolveStrategy(opts.strategy, est);
    const bool isAuto = (opts.strategy == Strategy::Auto);
    const QString pickWord = isAuto ? QStringLiteral("自动选择")
                                    : QStringLiteral("已指定");
    QString text = QStringLiteral("预计 %1（共 %2 个文件）· 内存去重约 %3 · %4：%5")
                       .arg(formatLines(est.estimatedLines))
                       .arg(files.size())
                       .arg(formatBytes(est.memoryBytes))
                       .arg(pickWord)
                       .arg(strategyName(resolved));
    if (!req.referencePaths.isEmpty())
        text += QStringLiteral(" · 参考 %1 个").arg(req.referencePaths.size());
    emit estimateReady(text);
}

void DictToolRunner::runInternal(DedupRequest req)
{
    emitLog(QStringLiteral("开始去重：%1 个目标").arg(req.targetPaths.size()));
    emitProgress(0, QStringLiteral("准备中"));
    DedupOptions opts = req.toOptions();

    std::vector<std::string> inputs;
    inputs.reserve(static_cast<std::size_t>(req.targetPaths.size()));
    for (const auto& s : req.targetPaths)
        inputs.push_back(s.toUtf8().toStdString());
    std::vector<std::string> refInputs;
    for (const auto& s : req.referencePaths)
        refInputs.push_back(s.toUtf8().toStdString());

    std::vector<QString> warnings;
    auto files = DedupEngine::expand(inputs, req.recursive, req.extensionFilter, &warnings);
    auto refs = DedupEngine::expand(refInputs, req.recursive, req.extensionFilter, &warnings);
    for (const auto& w : warnings)
        emitLog(w);

    if (files.empty()) {
        emitLog(QStringLiteral("没有可处理的文件"));
        setLastOutputs({}, req.outputDir);
        emitProgress(0, QStringLiteral("失败"));
        m_running.store(false);
        emit runningChanged();
        emit finished(false, QStringLiteral("没有可处理的文件"));
        return;
    }

    const bool inPlace = (opts.writeTarget == WriteTarget::InPlace);
    if (!inPlace && !opts.outputDir.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(opts.outputDir, ec);
    }

    auto report = DedupEngine::run(
        files, refs, opts,
        [this](int pct, std::uint64_t, std::uint64_t) {
            emitProgress(pct, pct >= 100 ? QStringLiteral("完成") : QStringLiteral("去重中"));
        },
        [this]() { return m_cancel.load(); });

    QVariantList rows;
    rows.reserve(static_cast<int>(report.results.size()));
    for (const auto& fr : report.results) {
        QVariantMap r;
        r[QStringLiteral("sourcePath")] = fr.sourcePath;
        r[QStringLiteral("outputPath")] = fr.outputPath;
        r[QStringLiteral("status")] = fr.status;
        r[QStringLiteral("total")] = static_cast<qulonglong>(fr.total);
        r[QStringLiteral("kept")] = static_cast<qulonglong>(fr.kept);
        r[QStringLiteral("removed")] = static_cast<qulonglong>(fr.removed);
        rows.append(r);
    }
    emit resultsReady(rows);

    const QString mergedQ = report.mergedOutput.empty()
        ? QString()
        : PathUtils::toQString(report.mergedOutput);
    setLastOutputs(mergedQ, req.outputDir);

    if (report.cancelled || m_cancel.load()) {
        emitLog(QStringLiteral("已取消"));
        emitProgress(m_percent.load(), QStringLiteral("已取消"));
        m_running.store(false);
        emit runningChanged();
        emit finished(false, QStringLiteral("已取消"));
        return;
    }

    if (report.ok) {
        if (inPlace)
            emitLog(QStringLiteral("完成：保留 %1 行，剔除 %2 行（已覆盖原文件）")
                        .arg(report.keptLines)
                        .arg(report.removedLines));
        else
            emitLog(QStringLiteral("完成：保留 %1 行，剔除 %2 行")
                        .arg(report.keptLines)
                        .arg(report.removedLines));
        emitProgress(100, QStringLiteral("完成"));
        m_running.store(false);
        emit runningChanged();
        emit finished(true, QStringLiteral("完成"));
    } else {
        const QString msg = report.error.isEmpty() ? QStringLiteral("去重失败") : report.error;
        emitLog(msg);
        emitProgress(m_percent.load(), msg);
        m_running.store(false);
        emit runningChanged();
        emit finished(false, msg);
    }
}

void DictToolRunner::runFilterInternal(FilterRequest req)
{
    emitLog(QStringLiteral("开始过滤：%1 个目标").arg(req.targetPaths.size()));
    emitProgress(0, QStringLiteral("准备中"));
    FilterOptions opts = req.toOptions();

    std::vector<std::string> inputs;
    inputs.reserve(static_cast<std::size_t>(req.targetPaths.size()));
    for (const auto& s : req.targetPaths)
        inputs.push_back(s.toUtf8().toStdString());

    std::vector<QString> warnings;
    auto files = dictio::expand(inputs, req.recursive, req.extensionFilter, &warnings);
    for (const auto& w : warnings)
        emitLog(w);

    if (files.empty()) {
        emitLog(QStringLiteral("没有可处理的文件"));
        setLastOutputs({}, req.outputDir);
        emitProgress(0, QStringLiteral("失败"));
        m_running.store(false);
        emit runningChanged();
        emit finished(false, QStringLiteral("没有可处理的文件"));
        return;
    }

    const bool inPlace = (opts.writeTarget == WriteTarget::InPlace);
    if (!inPlace && !opts.outputDir.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(opts.outputDir, ec);
    }

    auto report = DictFilterEngine::run(
        files, opts,
        [this](int pct, std::uint64_t, std::uint64_t) {
            emitProgress(pct, pct >= 100 ? QStringLiteral("完成") : QStringLiteral("过滤中"));
        },
        [this]() { return m_cancel.load(); });

    QVariantList rows;
    rows.reserve(static_cast<int>(report.results.size()));
    for (const auto& fr : report.results) {
        QVariantMap r;
        r[QStringLiteral("sourcePath")] = fr.sourcePath;
        r[QStringLiteral("outputPath")] = fr.outputPath;
        r[QStringLiteral("status")] = fr.status;
        r[QStringLiteral("total")] = static_cast<qulonglong>(fr.total);
        r[QStringLiteral("kept")] = static_cast<qulonglong>(fr.kept);
        r[QStringLiteral("removed")] = static_cast<qulonglong>(fr.removed);
        rows.append(r);
    }
    emit resultsReady(rows);
    for (const auto& w : report.warnings)
        emitLog(w);

    setLastOutputs({}, req.outputDir);

    if (report.cancelled || m_cancel.load()) {
        emitLog(QStringLiteral("已取消"));
        emitProgress(m_percent.load(), QStringLiteral("已取消"));
        m_running.store(false);
        emit runningChanged();
        emit finished(false, QStringLiteral("已取消"));
        return;
    }

    if (report.ok) {
        if (inPlace)
            emitLog(QStringLiteral("完成：保留 %1 行，剔除 %2 行（已覆盖原文件）")
                        .arg(report.keptLines)
                        .arg(report.removedLines));
        else
            emitLog(QStringLiteral("完成：保留 %1 行，剔除 %2 行")
                        .arg(report.keptLines)
                        .arg(report.removedLines));
        emitProgress(100, QStringLiteral("完成"));
        m_running.store(false);
        emit runningChanged();
        emit finished(true, QStringLiteral("完成"));
    } else {
        const QString msg = report.error.isEmpty() ? QStringLiteral("过滤失败") : report.error;
        emitLog(msg);
        emitProgress(m_percent.load(), msg);
        m_running.store(false);
        emit runningChanged();
        emit finished(false, msg);
    }
}

void DictToolRunner::runMergeInternal(MergeRequest req)
{
    emitLog(QStringLiteral("开始合并：%1 个来源").arg(req.sourcePaths.size()));
    emitProgress(0, QStringLiteral("准备中"));
    MergeOptions opts = req.toOptions();

    std::vector<std::string> inputs;
    inputs.reserve(static_cast<std::size_t>(req.sourcePaths.size()));
    for (const auto& s : req.sourcePaths)
        inputs.push_back(s.toUtf8().toStdString());

    std::vector<QString> warnings;
    auto files = dictio::expand(inputs, req.recursive, req.extensionFilter, &warnings);
    for (const auto& w : warnings)
        emitLog(w);

    if (files.empty()) {
        emitLog(QStringLiteral("没有可处理的文件"));
        setLastOutputs({}, req.outputDir);
        emitProgress(0, QStringLiteral("失败"));
        m_running.store(false);
        emit runningChanged();
        emit finished(false, QStringLiteral("没有可处理的文件"));
        return;
    }

    if (!opts.outputDir.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(opts.outputDir, ec);
    }

    auto report = DictMergeEngine::run(
        files, opts,
        [this](int pct, std::uint64_t, std::uint64_t) {
            emitProgress(pct, pct >= 100 ? QStringLiteral("完成") : QStringLiteral("合并中"));
        },
        [this]() { return m_cancel.load(); });

    const QString mergedQ = report.output.empty()
        ? QString()
        : PathUtils::toQString(report.output);

    QVariantList rows;
    rows.reserve(static_cast<int>(report.items.size()));
    for (const auto& item : report.items) {
        QVariantMap r;
        r[QStringLiteral("sourcePath")] = item.sourcePath;
        r[QStringLiteral("outputPath")] = mergedQ;
        r[QStringLiteral("status")] = item.status;
        r[QStringLiteral("total")] = static_cast<qulonglong>(item.lines);
        r[QStringLiteral("kept")] = static_cast<qulonglong>(item.lines);
        r[QStringLiteral("removed")] = static_cast<qulonglong>(0);
        rows.append(r);
    }
    emit resultsReady(rows);
    for (const auto& w : report.warnings)
        emitLog(w);

    setLastOutputs(mergedQ, req.outputDir);

    if (report.cancelled || m_cancel.load()) {
        emitLog(QStringLiteral("已取消"));
        emitProgress(m_percent.load(), QStringLiteral("已取消"));
        m_running.store(false);
        emit runningChanged();
        emit finished(false, QStringLiteral("已取消"));
        return;
    }

    if (report.ok) {
        emitLog(QStringLiteral("合并完成：%1 个文件 → %2")
                    .arg(report.items.size())
                    .arg(mergedQ));
        emitProgress(100, QStringLiteral("完成"));
        m_running.store(false);
        emit runningChanged();
        emit finished(true, QStringLiteral("完成"));
    } else {
        const QString msg = report.error.isEmpty() ? QStringLiteral("合并失败") : report.error;
        emitLog(msg);
        emitProgress(m_percent.load(), msg);
        m_running.store(false);
        emit runningChanged();
        emit finished(false, msg);
    }
}

void DictToolRunner::runSplitInternal(SplitRequest req)
{
    emitLog(QStringLiteral("开始拆分：%1 个来源").arg(req.sourcePaths.size()));
    emitProgress(0, QStringLiteral("准备中"));
    SplitOptions opts = req.toOptions();

    std::vector<std::string> inputs;
    inputs.reserve(static_cast<std::size_t>(req.sourcePaths.size()));
    for (const auto& s : req.sourcePaths)
        inputs.push_back(s.toUtf8().toStdString());

    std::vector<QString> warnings;
    auto files = dictio::expand(inputs, req.recursive, req.extensionFilter, &warnings);
    for (const auto& w : warnings)
        emitLog(w);

    if (files.empty()) {
        emitLog(QStringLiteral("没有可处理的文件"));
        setLastOutputs({}, req.outputDir);
        emitProgress(0, QStringLiteral("失败"));
        m_running.store(false);
        emit runningChanged();
        emit finished(false, QStringLiteral("没有可处理的文件"));
        return;
    }

    if (!opts.outputDir.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(opts.outputDir, ec);
    }

    auto report = DictSplitEngine::run(
        files, opts,
        [this](int pct, std::uint64_t, std::uint64_t) {
            emitProgress(pct, pct >= 100 ? QStringLiteral("完成") : QStringLiteral("拆分中"));
        },
        [this]() { return m_cancel.load(); });

    QVariantList rows;
    for (const auto& fr : report.results) {
        for (const auto& sp : fr.parts) {
            QVariantMap r;
            r[QStringLiteral("sourcePath")] = fr.sourcePath;
            r[QStringLiteral("outputPath")] = PathUtils::toQString(sp.path);
            r[QStringLiteral("status")] = QStringLiteral("完成");
            r[QStringLiteral("total")] = static_cast<qulonglong>(sp.lines);
            r[QStringLiteral("kept")] = static_cast<qulonglong>(sp.lines);
            r[QStringLiteral("removed")] = static_cast<qulonglong>(0);
            rows.append(r);
        }
        // 空文件 / 失败时无分片：仍给一行，保证结果表可见
        if (fr.parts.empty()) {
            QVariantMap r;
            r[QStringLiteral("sourcePath")] = fr.sourcePath;
            r[QStringLiteral("outputPath")] = QString();
            r[QStringLiteral("status")] = fr.status;
            r[QStringLiteral("total")] = static_cast<qulonglong>(fr.totalLines);
            r[QStringLiteral("kept")] = static_cast<qulonglong>(0);
            r[QStringLiteral("removed")] = static_cast<qulonglong>(0);
            rows.append(r);
        }
    }
    emit resultsReady(rows);
    for (const auto& w : report.warnings)
        emitLog(w);

    setLastOutputs({}, req.outputDir);

    if (report.cancelled || m_cancel.load()) {
        emitLog(QStringLiteral("已取消"));
        emitProgress(m_percent.load(), QStringLiteral("已取消"));
        m_running.store(false);
        emit runningChanged();
        emit finished(false, QStringLiteral("已取消"));
        return;
    }

    if (report.ok) {
        emitLog(QStringLiteral("拆分完成：%1 个分片").arg(rows.size()));
        emitProgress(100, QStringLiteral("完成"));
        m_running.store(false);
        emit runningChanged();
        emit finished(true, QStringLiteral("完成"));
    } else {
        const QString msg = report.error.isEmpty() ? QStringLiteral("拆分失败") : report.error;
        emitLog(msg);
        emitProgress(m_percent.load(), msg);
        m_running.store(false);
        emit runningChanged();
        emit finished(false, msg);
    }
}

} // namespace wifitools
