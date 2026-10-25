#include "PcapConverter.h"

#include "HcxHashTool.h"
#include "../parser/Hc22000Parser.h"
#include "../utils/Encoding.h"
#include "../utils/PathUtils.h"

#include <QCoreApplication>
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

    if (!std::filesystem::exists(input)) {
        result.message = "输入文件不存在: " +
                         PathUtils::toQString(input).toStdString();
        return result;
    }

    const auto ext = input.extension().string();
    QString extLower = QString::fromStdString(ext).toLower();

    // 1. 若本身即为 hc22000 文本哈希文件，直接拷贝与解析，无需调用外部抓包工具
    if (extLower == QStringLiteral(".hc22000") || extLower == QStringLiteral(".22000")) {
        std::error_code ec;
        std::filesystem::remove(output, ec);
        std::filesystem::copy_file(input, output, std::filesystem::copy_options::overwrite_existing, ec);
        result.exitCode = 0;
        result.records = Hc22000Parser::parseFile(output);
        result.pairsWritten = result.records.size();
        if (!result.records.empty()) {
            result.success = true;
            result.message = QStringLiteral("加载成功: %1 个握手")
                                 .arg(result.records.size())
                                 .toStdString();
        } else {
            result.success = false;
            result.message = QStringLiteral("未包含有效握手: %1")
                                 .arg(PathUtils::toQString(input.filename()))
                                 .toStdString();
        }
        return result;
    }

    // 2. 若为 hccapx 二进制哈希，调用 hcxhashtool 转换为 hc22000
    if (extLower == QStringLiteral(".hccapx")) {
        if (HcxHashTool::toolPath().empty()) {
            if (!g_toolPath.empty()) {
                HcxHashTool::setToolPath(g_toolPath.parent_path() / "hcxhashtool.exe");
            } else {
                const auto defaultTool = PathUtils::toPath(QCoreApplication::applicationDirPath()) / "tools" / "MSYS2" / "hcxtools" / "hcxhashtool.exe";
                if (std::filesystem::exists(defaultTool)) {
                    HcxHashTool::setToolPath(defaultTool);
                }
            }
        }
        const auto hr = HcxHashTool::toHc22000(input, output);
        result.exitCode = hr.success ? 0 : 1;
        if (!hr.success) {
            result.success = false;
            result.message = hr.message;
            return result;
        }
        result.records = Hc22000Parser::parseFile(output);
        result.pairsWritten = result.records.size();
        if (!result.records.empty()) {
            result.success = true;
            result.message = QStringLiteral("转换成功: %1 个握手")
                                 .arg(result.records.size())
                                 .toStdString();
        } else {
            result.success = false;
            result.message = QStringLiteral("hccapx 未包含有效握手: %1")
                                 .arg(PathUtils::toQString(input.filename()))
                                 .toStdString();
        }
        return result;
    }

    // 3. 常规 pcap/pcapng/cap 抓包，走 hcxpcapngtool
    if (g_toolPath.empty()) {
        result.message = "未设置 hcxpcapngtool 路径";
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
        const auto ext = QString::fromStdString(entry.path().extension().string()).toLower();
        if (ext == QStringLiteral(".pcap") || ext == QStringLiteral(".pcapng") || ext == QStringLiteral(".cap")
            || ext == QStringLiteral(".hccapx") || ext == QStringLiteral(".hc22000") || ext == QStringLiteral(".22000")) {
            files.push_back(entry.path());
        }
    }
    return files;
}

} // namespace wifitools