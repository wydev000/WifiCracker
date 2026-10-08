#include "HcxHash2Cap.h"

#include "../utils/Encoding.h"
#include "../utils/PathUtils.h"

#include <QProcess>
#include <QString>
#include <QStringList>

namespace wifitools {

namespace {
std::filesystem::path g_toolPath;

/// stderr 中 "M3" 相关跳过行计数（hcxhash2cap 对含 EAPOL M3 的记录逐条记 skipped）。
std::size_t countM3Skipped(const QString& stderrText)
{
    std::size_t n = 0;
    const auto lines = stderrText.split(u'\n');
    for (const auto& line : lines) {
        if (line.contains(QStringLiteral("M3"), Qt::CaseInsensitive)
            && (line.contains(QStringLiteral("skip"), Qt::CaseInsensitive)
                || line.contains(QStringLiteral("unconvertible"), Qt::CaseInsensitive)
                || line.contains(QStringLiteral("can't"), Qt::CaseInsensitive)))
            ++n;
    }
    return n;
}

HcxHash2CapResult runHcxHash2Cap(const std::filesystem::path& input,
                                 const std::filesystem::path& output,
                                 const QString& inFlag)
{
    HcxHash2CapResult result;
    result.inputFile = input;
    result.outputFile = output;

    if (g_toolPath.empty()) {
        result.message = "未设置 hcxhash2cap 路径";
        return result;
    }
    if (!std::filesystem::exists(input)) {
        result.message = "输入文件不存在: " + PathUtils::toQString(input).toStdString();
        return result;
    }

    // 先删旧输出（hcx* 追加语义）
    std::error_code ec;
    std::filesystem::remove(output, ec);

    QProcess proc;
    proc.setProgram(PathUtils::toQString(g_toolPath));
    proc.setArguments({
        inFlag + PathUtils::toQString(input),
        QStringLiteral("-c") + PathUtils::toQString(output),
    });

    proc.start();
    if (!proc.waitForStarted(10000)) {
        result.message = "无法启动 hcxhash2cap";
        return result;
    }
    if (!proc.waitForFinished(-1)) {
        result.message = "hcxhash2cap 执行超时";
        return result;
    }

    const QString stderrText = EncodingUtils::decodeProcessBytes(proc.readAllStandardError());
    const int exitCode = proc.exitCode();
    result.skippedM3 = countM3Skipped(stderrText);
    if (exitCode == 0 && std::filesystem::exists(output)) {
        result.success = true;
        result.message = result.skippedM3 > 0
            ? QStringLiteral("转换成功（skipped(M3)=%1）").arg(result.skippedM3).toStdString()
            : "转换成功";
    } else {
        // M3 逐条跳过不判整任务失败：只要输出存在即算成功
        if (std::filesystem::exists(output)) {
            result.success = true;
            result.message = QStringLiteral("转换成功（部分跳过，exit=%1）").arg(exitCode).toStdString();
        } else {
            result.message = QStringLiteral("转换失败 (exit=%1): %2")
                                 .arg(exitCode)
                                 .arg(stderrText.trimmed())
                                 .toStdString();
        }
    }
    return result;
}
} // namespace

void HcxHash2Cap::setToolPath(const std::filesystem::path& toolPath)
{
    g_toolPath = toolPath;
}

std::filesystem::path HcxHash2Cap::toolPath()
{
    return g_toolPath;
}

HcxHash2CapResult HcxHash2Cap::fromHc22000(const std::filesystem::path& input,
                                           const std::filesystem::path& output)
{
    return runHcxHash2Cap(input, output, QStringLiteral("--pmkid-eapol="));
}

HcxHash2CapResult HcxHash2Cap::fromHccapx(const std::filesystem::path& input,
                                          const std::filesystem::path& output)
{
    return runHcxHash2Cap(input, output, QStringLiteral("--hccapx="));
}

} // namespace wifitools
