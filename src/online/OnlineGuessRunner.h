#pragma once

// 在线猜密码编排器（对标 NeTools ConnectPlanner::run/try_network + PipelineRunner 骨架）。
//
// 线程模型照抄 PipelineRunner：后台 std::thread 跑 run()，经 Qt 信号队列回主线程；
// cancel() 只置 atomic（配合 NetshClient 切片杀 in-flight，NeTools 最坏卡 25s 的毛病不跟）；
// 析构 join。
//
// 循环顺序（用户拍板，默认与 NeTools 相反）：
//   - passwordOuter（默认）：密码在外、WiFi 在中、网卡在内；已存密码先按目标预跑一轮。
//   - wifiOuter（NeTools 复刻）：WiFi → 网卡 → 密码。
// 多网卡是可选轮试，不是并发。
//
// netsh 调用经可注入的 OnlineNetshOps（默认真实 NetshClient），测试喂 Fake 即可。
// 日志默认脱敏：只记"第 k/n 个"，不记明文密码（§7 Q3；NeTools 明文口径不跟）。
// 失败行措辞刻意避开"成功"子串（"连接失败/均连接失败"），否则 Main.qml 同款
// includes("成功") 判绿会误染；成功行"连接成功"正常判绿。
//
// ⚠️ 形参/变量一律叫 iface 不叫 interface：Windows SDK rpc.h 把 interface
// 定义成宏（#define interface struct），叫 interface 编译期直接炸。

#include "NetshClient.h"
#include "NetshOutput.h"

#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace wifitools {

class OnlinePasswordStore;
class OnlineAttemptedStore;

struct OnlineGuessNic {
    std::string name;
    std::string description;
    std::string label() const { return description.empty() ? name : description; }
};

struct OnlineGuessTarget {
    std::string ssid;
    std::string authentication;
    std::string encryption;
};

struct OnlineGuessConfig {
    std::vector<OnlineGuessNic> interfaces;
    std::vector<OnlineGuessTarget> targets;
    std::vector<std::filesystem::path> dictPaths;
    std::filesystem::path passwordFile;  // online_passwords.json（空 = 不持久化）
    std::filesystem::path attemptedFile; // online_attempted.json（空 = 不持久化）
    std::filesystem::path tempDir;       // 临时 profile 目录（空 = 系统临时目录）
    std::filesystem::path progressFile;  // 进度文件（空 = 不记录；JSON：组合位置+配置指纹）
    int connectTimeoutSec = 12;          // 对齐 wait_connected
    int disconnectTimeoutSec = 5;        // 对齐 wait_disconnected
    int connectPollMs = 1000;            // 状态轮询间隔（对齐 wait_connected 的 1s）
    int disconnectPollMs = 500;          // 对齐 wait_disconnected 的 0.5s
    QString loopOrder = QStringLiteral("passwordOuter"); // passwordOuter | wifiOuter
    bool stopOnFirstSuccess = false;     // 首个成功即结束整个任务（默认关：继续扫其余 WiFi）
    bool resumeEnabled = false;          // 从进度文件位置继续（QML 续跑确认后置 true）
};

/// netsh 操作注入点（默认真实调用；测试注入 Fake）。
struct OnlineNetshOps {
    std::function<NetshResult(const QString& iface)> disconnect;
    std::function<NetshResult(const QString& ssid, const QString& iface)> deleteProfile;
    std::function<bool(const std::filesystem::path& dir, const std::string& fileName,
                       const std::string& ssid, const std::optional<std::string>& password,
                       const std::string& authentication, const std::string& encryption)>
        writeProfile;
    std::function<NetshResult(const QString& absProfilePath, const QString& iface)> addProfile;
    std::function<NetshResult(const QString& ssid, const QString& iface)> connect;
    /// 返回原始 NetshResult，由 Runner 侧统一 parseInterfaces（Fake 可直接编文本）。
    std::function<NetshResult(const QString& iface)> showInterfaces;
};

class OnlineGuessRunner : public QObject {
    Q_OBJECT
    QML_ELEMENT
public:
    /// 字典上限：超过即停并记警告（NeTools 无此保护，会爆内存）。
    static constexpr size_t kMaxPasswords = 2000000;
    /// 速率滑动窗口样本数。
    static constexpr size_t kSpeedWindow = 5;

    explicit OnlineGuessRunner(QObject* parent = nullptr);
    ~OnlineGuessRunner() override;

    void setConfig(const OnlineGuessConfig& cfg);
    OnlineGuessConfig config() const;
    /// 测试注入 Fake netsh；默认（空 ops）= 真实 NetshClient。
    void setNetshOps(OnlineNetshOps ops);

    /// 从 QML JavaScript 对象设置配置（逐键合并，未出现的键保持原值）。
    Q_INVOKABLE void setConfigMap(const QVariantMap& map);
    Q_INVOKABLE void start();
    Q_INVOKABLE void cancel();
    /// 暂停/恢复：只在组合间隙生效，当前 in-flight 的 netsh 走完超时/出结果；
    /// 状态经 pausedChanged 回主线程（QML 立即给反馈，不干等）。
    Q_INVOKABLE void setPaused(bool paused);
    Q_INVOKABLE bool isPaused() const;
    /// 续跑确认后调用（本次 start 从进度位置继续）。
    Q_INVOKABLE void setResumeEnabled(bool resume);
    /// 丢弃已存进度（续跑选“否”时调用，本次从头计数）。
    Q_INVOKABLE void discardProgress();
    /// 当前配置下是否有可续跑进度（配置指纹一致且位置有效）。
    Q_INVOKABLE bool hasResumableProgress();
    /// 续跑确认框文案（"上次到第 k/n 个…，是否继续？"）。
    Q_INVOKABLE QString resumeInfoText();

    /// 中文 ETA 口径（在线侧自建，无 hashcat 可抄）：无样本显示 "—" 由调用方处理。
    static QString formatEta(qint64 totalSeconds);
    /// 成功态判定（对齐 is_connected_state：connected/已连接/已連線）。
    static bool isConnectedState(const std::string& state);

signals:
    void logMessage(const QString& line);
    void progressChanged(const QString& msg); // 短状态，进状态栏
    /// 进度六格，键与 crackStatusChanged 同名：dict/speed/progress/progressText/cracked/total/status/eta
    void guessStatusChanged(const QVariantMap& info);
    void attemptFinished(const QString& ssid, qlonglong index, qlonglong total, bool connected);
    void networkCracked(const QString& ssid, const QString& password);
    void pausedChanged(bool paused);
    void finished(int exitCode); // 0=跑完（无论有无成功），1=取消/配置错误/无可用密码

private:
    struct CandTarget {
        OnlineGuessTarget target;
        bool isOpen = false;
        std::vector<std::optional<std::string>> candidates; // 已存置顶 + 字典去重；开放 = 单 nullopt
        std::optional<std::string> savedFirst; // 预跑去重用（开放/无已存 = nullopt）
    };

    void run();
    void finishLocked(int exitCode, const QString& statusText);
    /// 组合间隙取消：打"任务已取消"行。卡在单次连接内返回时调静默版（不打该行）。
    bool takeGapCancel();
    /// 组合间隙暂停等待：暂停时每片 sleep 并保持响应 cancel；
    /// 返回 true=期间被取消（已打"任务已取消"行，调用方补"任务结束"+finishLocked(1)）。
    bool waitIfPaused();
    /// 进度指纹（网卡/目标/字典/循环顺序/超时）：任一变化则旧进度作废。
    static QString progressFingerprint(const OnlineGuessConfig& cfg);
    /// 读进度文件（指纹一致才返回位置，否则 nullopt）。
    static std::optional<qlonglong> readProgress(const OnlineGuessConfig& cfg);
    /// 带缓存指纹的读进度（run 线程内用：指纹只算一次，避免每组合重哈希全量字典）。
    static std::optional<qlonglong> readProgress(const OnlineGuessConfig& cfg,
                                                 const QString& fingerprint);
    /// 写进度文件（已完成组合数 + 指纹 + 总数 + 时间）。
    static void writeProgress(const OnlineGuessConfig& cfg, qlonglong doneCombos,
                              qlonglong total);
    /// 带缓存指纹的写进度（run 线程内用）。
    static void writeProgress(const OnlineGuessConfig& cfg, qlonglong doneCombos,
                              qlonglong total, const QString& fingerprint);
    /// 任务正常结束/取消后删除进度文件（不断点残留）。
    static void clearProgress(const OnlineGuessConfig& cfg);
    QVariantMap statusSnapshot(const OnlineGuessConfig& cfg, const QString& dictName,
                               const QString& progressText, const QString& statusText) const;
    void emitStatus(const OnlineGuessConfig& cfg, const QString& dictName,
                    const QString& progressText, const QString& statusText);
    bool waitConnected(const OnlineNetshOps& ops, const QString& iface, const std::string& ssid,
                       const OnlineGuessConfig& cfg);
    bool waitDisconnected(const OnlineNetshOps& ops, const QString& iface,
                          const std::string& ifaceName, const OnlineGuessConfig& cfg);
    /// 单次组合尝试（含网卡轮试）。true = 连上。
    bool tryCombo(const OnlineNetshOps& ops, const OnlineGuessConfig& cfg,
                  const CandTarget& cand, const std::optional<std::string>& password,
                  const QString& attemptLabel, const QString& progressText,
                  const QString& dictName,
                  OnlinePasswordStore* passwords, OnlineAttemptedStore* attempted);
    void sleepSlice(int totalMs);
    static QString profileFileName(const std::string& ifaceName);
    static QString opDetail(const NetshResult& r, const QString& fallback);

    mutable std::mutex m_mutex;
    OnlineGuessConfig m_config;
    OnlineNetshOps m_ops;
    bool m_hasOps = false;

    std::mutex m_lifeMutex;
    std::thread m_worker;
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_cancel{false};
    std::atomic<bool> m_paused{false};

    // worker 线程内部状态（仅 run 线程读写）
    std::unordered_set<std::string> m_cracked;
    std::deque<qint64> m_samples; // 最近真实连接耗时 ms
    qlonglong m_done = 0;
    qlonglong m_total = 1;
    qlonglong m_attemptSeq = 0;
    int m_statusCachePct = -1;
};

} // namespace wifitools
