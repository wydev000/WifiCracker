#pragma once
#include "HashcatConfig.h"

#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <atomic>
#include <filesystem>
#include <functional>
#include <limits>
#include <string>

namespace wifitools {

/// runCrack() 的「进程压根没起来」返回值。
/// 必须与「起来了但退出码就是 -1」区分开：否则启动失败会被误报成"hashcat 崩了"。
inline constexpr int kHashcatNotStarted = std::numeric_limits<int>::min();

/// hashcat 输出回调（实时日志）。
/// **参数是一段"块"，不是一行** —— 一次回调可能带半条记录、几十条记录，或者一条都
/// 没有（管道块边界与 '\n' 毫无关系）。分行请交给调用方（OutputFramer 按 '\n'/'\r'
/// 切），本回调保证的只有：文本已按 EncodingUtils::StreamDecoder 解码、分隔符原样透传。
using HashcatLogCallback = std::function<void(const std::string& chunk)>;

/// hashcat 执行封装（对应源脚本 00-hashcat_run_7.1.2.ps1 调用部分）
class HashcatRunner {
public:
    /// 设置 hashcat 可执行文件路径
    static void setToolPath(const std::filesystem::path& toolPath);
    static std::filesystem::path toolPath();

    /// 根据文件扩展名自动识别哈希文件类型，返回对应的 hashcat mode：
    ///   .hc22000 → 22000 (WPA-PBKDF2-PMKID+EAPOL)
    ///   .hccapx  → 2500  (WPA-EAPOL-PBKDF2)
    ///   其他     → 0     (无法识别，需用户手动指定)
    static int detectMode(const std::filesystem::path& hashFile);

    /// 运行 hashcat 字典攻击（阻塞直到进程退出/被取消）
    /// @param config.mode 为 0 时自动调用 detectMode 识别
    /// @param log         可空；非空时按"块"回调（不是按行！见 HashcatLogCallback）。
    ///                    进程退出前会先把管道里剩下的字节全部读干净并回调（含 flush）
    /// @param cancelFlag  非空时，每轮输出泵检查一次；置 true 则终止进程
    /// @param pauseFlag   非空时，值变化触发进程挂起/恢复（Windows SuspendThread/ResumeThread）
    /// @param finishFlag  非空时，置 true 请求正常结束（模拟 Ctrl+C，hashcat 保存 restore 后退出）
    /// @param startError  可空；非空时若进程压根没起来，这里写入原因（errorString）
    /// @return 进程退出码；**没起来时返回 kHashcatNotStarted**（不是 -1，
    ///         否则"启动失败"与"退出码 -1"分不开）
    static int runCrack(const HashcatConfig& config,
                        const std::filesystem::path& hashFile,
                        const std::filesystem::path& dictFile,
                        const std::filesystem::path& outFile,
                        HashcatLogCallback log = nullptr,
                        std::atomic<bool>* cancelFlag = nullptr,
                        std::atomic<bool>* pauseFlag = nullptr,
                        std::atomic<bool>* finishFlag = nullptr,
                        std::string* startError = nullptr);

    /// 组装 hashcat 命令行参数（不含可执行文件路径）。
    /// **实际执行与参数面板「命令行预览」共用的唯一实现** —— 两边各写一份必然漂移
    /// （历史上预览就漏了 -o/--potfile-path、-m 0 显示为占位符，看起来"参数没生效"）。
    /// @param config.mode 为 0 时自动调用 detectMode(hashFile) 解析成真实 mode
    static QStringList buildArgs(const HashcatConfig& config,
                                 const std::filesystem::path& hashFile,
                                 const std::filesystem::path& dictFile,
                                 const std::filesystem::path& outFile);

    /// 把参数列表拼成可读命令行（也用于实际执行的命令行展示）。
    /// 引号规则 = **Windows CreateProcess/CommandLineToArgvW 的反解析规则**（不是
    /// "看着像就加引号"）：含空格/Tab/引号或为空的参数整体加引号；参数内成对出现的
    /// `"` 写成 `\"`，参数末尾的 `\` 翻倍（否则会把收尾引号吃掉）。
    /// 无需转义的参数不加引号，输出与参数一一对应。
    static QString joinCommand(const QStringList& args);

    /// QVariantMap（参数面板 toMap 快照）→ HashcatConfig。
    /// map 中缺失的字段保持 HashcatConfig 默认值。
    /// @param potfilePath 单独指定 potfile 输出位置（不在参数面板里，强制传给 hashcat）
    static HashcatConfig configFromMap(const QVariantMap& map,
                                       const std::filesystem::path& potfilePath = {});

    /// 按引号/空白规则拆分「附加参数」文本为一个参数列表：    /// 空白分隔，双引号可包裹含空格的参数（如 --potfile-path "C:\my dir\x.potfile"）。
    /// **不支持反斜杠转义**（没有 \" 也没有 \\ ：反斜杠只当普通字符，按 Windows 路径
    /// 原样保留）—— 与 joinCommand() 的引号规则不是一对，别把它们当互逆运算用。
    static QStringList splitExtraArgs(const QString& text);

    /// 计算要注入子进程的 POCL_CPU_MAX_CU_COUNT 值（PoCL CPU 计算单元数）。
    /// @return >0 = 注入该值；0 = **不注入**（沿用 PoCL 自身默认值）。
    /// 不注入的三种情况：参数为 0（用户显式选「PoCL 默认」）、设备类型不含 CPU
    /// （-D 2 纯 GPU 时 PoCL 根本不会加载，注入无意义）、hardware_concurrency 异常返回 0。
    static int resolvePoclCpuMaxCu(const HashcatConfig& config);

    /// 获取已破解的条目 (hashcat --show)
    /// @param mode 0=自动识别
    static std::vector<std::string> showCracked(const std::filesystem::path& hashFile,
                                                int mode = 0);

    /// 获取未破解的握手 (hashcat --left)
    /// @param mode 0=自动识别
    static std::vector<std::string> showLeft(const std::filesystem::path& hashFile,
                                             int mode = 0);

    /// 检查 hashcat.exe 是否存在
    static bool isAvailable();
};

} // namespace wifitools