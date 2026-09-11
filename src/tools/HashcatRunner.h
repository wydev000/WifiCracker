#pragma once
#include <atomic>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace wifitools {

/// hashcat 运行参数（对应 UI 参数面板，全部字段）
struct HashcatConfig {
    int     mode        = 0;          // -m 0 = 自动识别（见 detectMode）
    int     attackMode  = 0;          // -a 0=字典 / 3=掩码 / 6=混合字典+掩码 / 7=混合掩码+字典
    int     workload    = 4;          // -w 4
    std::string devices = "1,2,3";    // -D 1,2,3 (设备类型)
    std::string deviceIds = "";       // -d 具体设备编号（空=不传）
    int     blockSize   = 1024;       // -c 1024
    bool    force       = true;       // --force
    bool    status      = true;       // --status
    int     statusTimer = 3;         // --status-timer 3（秒）
    std::vector<std::string> rules;   // -r 规则文件（可多个）
    std::string mask;                 // -a 3 时的掩码，如 ?d?d?d?d?d?d?d?d
    std::string session;              // --session 会话名（空=不传）
    bool    restore     = false;      // --restore 恢复会话
    std::filesystem::path potfilePath; // --potfile-path 输出文件（空=hashcat 默认位置）
    std::string extraArgs;            // 额外参数（原样追加到命令行）
};

/// hashcat 输出回调（实时日志）
using HashcatLogCallback = std::function<void(const std::string& line)>;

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

    /// 运行 hashcat 字典攻击
    /// @param config.mode 为 0 时自动调用 detectMode 识别
    /// @param cancelFlag  非空时，每行输出检查一次；置 true 则终止进程
    /// @param pauseFlag   非空时，值变化触发进程挂起/恢复（Windows SuspendThread/ResumeThread）
    /// @param finishFlag  非空时，置 true 请求正常结束（模拟 Ctrl+C，hashcat 保存 restore 后退出）
    /// @return exit code
    static int runCrack(const HashcatConfig& config,
                        const std::filesystem::path& hashFile,
                        const std::filesystem::path& dictFile,
                        const std::filesystem::path& outFile,
                        HashcatLogCallback log = nullptr,
                        std::atomic<bool>* cancelFlag = nullptr,
                        std::atomic<bool>* pauseFlag = nullptr,
                        std::atomic<bool>* finishFlag = nullptr);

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