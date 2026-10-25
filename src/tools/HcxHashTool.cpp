#include "HcxHashTool.h"

#include "../utils/Encoding.h"
#include "../utils/PathUtils.h"

#include <QProcess>
#include <QString>
#include <QStringList>

namespace wifitools {

namespace {
std::filesystem::path g_toolPath;

HcxHashConvertResult runHcxHashTool(const std::filesystem::path& input,
                                   const std::filesystem::path& output,
                                   const QString& inFlag,
                                   const QString& outFlag)
{
    HcxHashConvertResult result;
    result.inputFile = input;
    result.outputFile = output;

    if (g_toolPath.empty()) {
        result.message = "未设置 hcxhashtool 路径";
        return result;
    }
    if (!std::filesystem::exists(input)) {
        result.message = "输入文件不存在: " + PathUtils::toQString(input).toStdString();
        return result;
    }

    // hcx* 为追加语义：先删旧输出（沿用 PcapConverter 教训）
    std::error_code ec;
    std::filesystem::remove(output, ec);

    QProcess proc;
    proc.setProgram(PathUtils::toQString(g_toolPath));
    QStringList args;
    if (inFlag.startsWith(QStringLiteral("--"))) {
        args << (inFlag + QStringLiteral("=") + PathUtils::toQString(input));
    } else {
        args << inFlag << PathUtils::toQString(input);
    }
    if (outFlag.startsWith(QStringLiteral("--"))) {
        args << (outFlag + QStringLiteral("=") + PathUtils::toQString(output));
    } else {
        args << outFlag << PathUtils::toQString(output);
    }
    proc.setArguments(args);

    proc.start();
    if (!proc.waitForStarted(10000)) {
        result.message = "无法启动 hcxhashtool";
        return result;
    }
    if (!proc.waitForFinished(-1)) {
        result.message = "hcxhashtool 执行超时";
        return result;
    }

    const QString stderrText = EncodingUtils::decodeProcessBytes(proc.readAllStandardError());
    const QString stdoutText = EncodingUtils::decodeProcessBytes(proc.readAllStandardOutput());
    const int exitCode = proc.exitCode();
    if (exitCode == 0 && std::filesystem::exists(output)) {
        result.success = true;
        result.message = "转换成功";
    } else {
        const QString err = stderrText.trimmed().isEmpty() ? stdoutText.trimmed() : stderrText.trimmed();
        result.message = QStringLiteral("转换失败 (exit=%1): %2")
                             .arg(exitCode)
                             .arg(err)
                             .toStdString();
    }
    return result;
}
} // namespace

void HcxHashTool::setToolPath(const std::filesystem::path& toolPath)
{
    g_toolPath = toolPath;
}

std::filesystem::path HcxHashTool::toolPath()
{
    return g_toolPath;
}

HcxHashConvertResult HcxHashTool::toHccapx(const std::filesystem::path& input,
                                           const std::filesystem::path& output)
{
    // hc22000 → hccapx：-i + --hccapx-out（MESSAGEPAIR 按最坏值估算，降级）
    return runHcxHashTool(input, output, QStringLiteral("-i"), QStringLiteral("--hccapx-out"));
}

HcxHashConvertResult HcxHashTool::toHc22000(const std::filesystem::path& input,
                                            const std::filesystem::path& output)
{
    // hccapx → hc22000：--hccapx-in + -o（升级/部分有损）
    return runHcxHashTool(input, output, QStringLiteral("--hccapx-in"), QStringLiteral("-o"));
}

} // namespace wifitools
