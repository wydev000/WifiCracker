#include "PcapConverter.h"

#include "../parser/Hc22000Parser.h"
#include "../utils/Encoding.h"
#include "../utils/PathUtils.h"

#include <QProcess>
#include <QString>
#include <QStringList>

#include <filesystem>
#include <fstream>

namespace wifitools {

namespace {
std::filesystem::path g_toolPath;
}

void PcapConverter::setToolPath(const std::filesystem::path& toolPath)
{
    g_toolPath = toolPath;
}

std::filesystem::path PcapConverter::toolPath()
{
    return g_toolPath;
}

ConvertResult PcapConverter::convert(const std::filesystem::path& input,
                                     const std::filesystem::path& output)
{
    ConvertResult result;
    result.inputFile = input;

    if (g_toolPath.empty()) {
        result.message = "未设置 hcxpcapngtool 路径";
        return result;
    }
    if (!std::filesystem::exists(input)) {
        result.message = "输入文件不存在: " +
                         PathUtils::toQString(input).toStdString();
        return result;
    }

    // 先删除旧输出文件（避免 hcxpcapngtool -o 追加导致重复）
    std::error_code ec;
    std::filesystem::remove(output, ec);

    QProcess proc;
    proc.setProgram(PathUtils::toQString(g_toolPath));
    proc.setArguments({
        QStringLiteral("--all"),
        QStringLiteral("-o"),
        PathUtils::toQString(output),
        PathUtils::toQString(input),
    });

    proc.start();
    if (!proc.waitForStarted(10000)) {
        result.message = "无法启动 hcxpcapngtool";
        return result;
    }
    if (!proc.waitForFinished(-1)) {
        result.message = "hcxpcapngtool 执行超时";
        return result;
    }

    const QString stderrText = EncodingUtils::decodeProcessBytes(proc.readAllStandardError());
    const int exitCode = proc.exitCode();
    result.exitCode = exitCode;

    // 解析输出文件中的握手记录
    if (std::filesystem::exists(output)) {
        result.records = Hc22000Parser::parseFile(output);
        result.pairsWritten = result.records.size();
    }

    if (exitCode == 0 && !result.records.empty()) {
        result.success = true;
        result.message = QStringLiteral("转换成功: %1 个握手")
                             .arg(result.records.size())
                             .toStdString();
    } else if (exitCode == 0 && result.records.empty()) {
        result.success = false;
        result.message = QStringLiteral("未提取到有效握手包: %1")
                             .arg(PathUtils::toQString(input.filename()))
                             .toStdString();
    } else {
        result.success = false;
        result.message = QStringLiteral("转换失败 (exit=%1): %2")
                             .arg(exitCode)
                             .arg(stderrText.trimmed())
                             .toStdString();
    }
    return result;
}

std::vector<ConvertResult>
PcapConverter::convertFiles(const std::vector<std::filesystem::path>& inputs,
                            const std::filesystem::path& outputDir,
                            ConvertProgressCallback progress)
{
    std::vector<ConvertResult> results;
    results.reserve(inputs.size());

    std::error_code ec;
    std::filesystem::create_directories(outputDir, ec);

    for (const auto& input : inputs) {
        const auto outFile =
            outputDir / (input.stem().wstring() + L".hc22000");
        auto result = convert(input, outFile);
        results.push_back(result);
        if (progress)
            progress(result);
    }
    return results;
}

ConvertResult PcapConverter::convertHccapx(const std::filesystem::path& input,
                                           const std::filesystem::path& output)
{
    ConvertResult result;
    result.inputFile = input;

    if (g_toolPath.empty()) {
        result.message = "未设置 hcxpcapngtool 路径";
        return result;
    }
    if (!std::filesystem::exists(input)) {
        result.message = "输入文件不存在: " +
                         PathUtils::toQString(input).toStdString();
        return result;
    }

    // 先删除旧输出文件（避免 --hccapx 追加导致重复）
    std::error_code ec;
    std::filesystem::remove(output, ec);

    QProcess proc;
    proc.setProgram(PathUtils::toQString(g_toolPath));
    proc.setArguments({
        QStringLiteral("--all"),
        QStringLiteral("--hccapx=") + PathUtils::toQString(output),
        PathUtils::toQString(input),
    });

    proc.start();
    if (!proc.waitForStarted(10000)) {
        result.message = "无法启动 hcxpcapngtool";
        return result;
    }
    if (!proc.waitForFinished(-1)) {
        result.message = "hcxpcapngtool 执行超时";
        return result;
    }

    const QString stderrText = EncodingUtils::decodeProcessBytes(proc.readAllStandardError());
    const int exitCode = proc.exitCode();
    result.exitCode = exitCode;

    // hccapx 为二进制定长记录（393 字节/条）：跳过文本解析，按大小估算记录数。
    // records 保持为空（调用方不进 WIFI 列表，只落盘）。
    if (std::filesystem::exists(output)) {
        std::error_code ec2;
        const auto size = std::filesystem::file_size(output, ec2);
        if (!ec2)
            result.pairsWritten = static_cast<size_t>(size / 393);
    }

    if (exitCode == 0 && result.pairsWritten > 0) {
        result.success = true;
        result.message = QStringLiteral("转换成功 (hccapx): %1 个握手")
                             .arg(result.pairsWritten)
                             .toStdString();
    } else if (exitCode == 0 && result.pairsWritten == 0) {
        result.success = false;
        result.message = QStringLiteral("未提取到有效握手包 (hccapx): %1")
                             .arg(PathUtils::toQString(input.filename()))
                             .toStdString();
    } else {
        result.success = false;
        result.message = QStringLiteral("hccapx 转换失败 (exit=%1): %2")
                             .arg(exitCode)
                             .arg(stderrText.trimmed())
                             .toStdString();
    }
    return result;
}

std::vector<std::filesystem::path>
PcapConverter::scanPcapFiles(const std::filesystem::path& dir)
{
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec))
        return files;

    for (const auto& entry : std::filesystem::recursive_directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec))
            continue;
        const auto ext = entry.path().extension().string();
        if (ext == ".pcap" || ext == ".pcapng" || ext == ".cap")
            files.push_back(entry.path());
    }
    return files;
}

} // namespace wifitools