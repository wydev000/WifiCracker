#pragma once

// 在线猜密码编排器（Qt 侧唯一入口，QML_ELEMENT）。
//
// 设计要点（对照 .agents/COMPARE-ONLINE-GUESS-2026-10-19.md §5 的修补清单）：
//   - **每 BSSID 一个游标**：身份键 = BSSID（缺失时退回 SSID）。已猜中/已试/进度
//     全部按身份分开，同名不同 AP 不再互相污染（P0-6）。
//   - **三态结果**：Hit / Rejected / Unresolved（另有 Cancelled / SetupFailed）。
//     只有 Rejected 才推进并记为「已试」；Unresolved 原地重试、仍不确定则进 pending，
//     **不写任何「已试」**，下次/收尾再试（P0-1/P0-2）。
//   - **取消不吞候选**：Cancelled 不推进游标、不写结果、不进 pending。
//   - **临时 profile 唯一名 + RAII 清理**（WiFiTools-<20hex>），绝不 delete 用户的
//     SSID 同名配置；成功判定还要核对 `netsh wlan show interfaces` 的 profile 名（P0-3/4）。
//   - **不支持的安全类型一次都不试**：classify() 白名单，企业级/OWE/空认证直接跳过并说明（P0-5）。
//   - **原子写 + 损坏隔离**：进度/结果文件由 OnlineProgressStore / OnlineResultStore 负责。
//   - **结果文件独立**：已猜中.txt 只属于猜密码模块，与跑包 cracked.txt/potfile 零共享。
//
// 线程模型照抄 PipelineRunner：后台 std::thread 跑 run()，信号回主线程；cancel 置 atomic
//（NetshClient 200ms 切片可即时杀掉 in-flight netsh）。析构 join。
//
// ⚠️ 形参/变量一律叫 iface 不叫 interface：Windows SDK rpc.h 把 interface 定义成宏。

#include "NetshClient.h"
#include "NetshOutput.h"
#include "OnlineProfileXml.h"

#include <QObject>
#include <QString>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <chrono>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

namespace wifitools {

class OnlineResultStore;
class OnlineProgressStore;
struct OnlineTargetProgress;

/// 单次尝试的结论（替代旧 bool）。
enum class AttemptOutcome {
    Hit = 0,          ///< 连上且 profile 名核对通过
    Rejected = 1,     ///< 接口全程可读、无其它网络占用、尝试后回到断开 → 判定凭据被拒
    Unresolved = 2,   ///< 无法判定（读状态失败/网卡消失/被别的网络占用）
    Cancelled = 3,    ///< 用户取消：不推进、不记录
    SetupFailed = 4,  ///< 写 XML/导入 profile 失败（不是密码问题）
};

struct OnlineGuessNic {
    std::string name;
    std::string description;
    std::string label() const { return description.empty() ? name : description; }
};

struct OnlineGuessTarget {
    std::string ssid;
    std::string authentication;
    std::string encryption;
    /// 身份键：BSSID。旧数据/测试可为空，此时 identity() 退回 SSID。
    std::string bssid;
    std::vector<OnlineNicSignal> nicSignals;

    std::string identity() const { return bssid.empty() ? ssid : bssid; }

    bool isVisibleOn(const std::string& nicName) const {
        if (nicSignals.empty())
            return true;
        for (const auto& s : nicSignals) {
            if (s.nicName == nicName)
                return true;
        }
        return false;
    }

    int signalOn(const std::string& nicName) const {
        if (nicSignals.empty())
            return 50;
        for (const auto& s : nicSignals) {
            if (s.nicName == nicName)
                return s.signal;
        }
        return 0;
    }

    int bestSignal() const {
        if (nicSignals.empty())
            return 50;
        int maxSig = 0;
        for (const auto& s : nicSignals) {
            if (s.signal > maxSig)
                maxSig = s.signal;
        }
        return maxSig;
    }

    std::string bestNic() const {
        if (nicSignals.empty())
            return {};
        int maxSig = -1;
        std::string res;
        for (const auto& s : nicSignals) {
            if (s.signal > maxSig) {
                maxSig = s.signal;
                res = s.nicName;
            }
        }
        return res;
    }
};

struct OnlineGuessConfig {
    std::vector<OnlineGuessNic> interfaces;
    std::vector<OnlineGuessTarget> targets;
    std::vector<std::filesystem::path> dictPaths;
    /// 已猜中结果文件（已猜中.txt）。空 = 不落盘（仅测试用）。
    std::filesystem::path resultFile;
    /// 进度文件（每目标游标 + pending 区间）。空 = 不记录。
    std::filesystem::path progressFile;
    /// 临时 profile 目录（空 = 系统临时目录/WiFiTools）。
    std::filesystem::path tempDir;
    /// 旧版 online_passwords.json（只用于一次性迁移）。
    std::filesystem::path legacyPasswordFile;
    /// 旧版 online_attempted.json（含明文密码，启动时直接删除）。
    std::filesystem::path legacyAttemptedFile;
    int connectTimeoutSec = 8;
    int disconnectTimeoutSec = 5;
    int connectPollMs = 1000;
    int disconnectPollMs = 500;
    /// 组合之间的最小间隔（毫秒）。
    int intervalMs = 2000;
    /// 无法判定时的原地重试次数（不含首次）。
    int retryCount = 3;
    int retryIntervalMs = 2000;
    QString loopOrder = QStringLiteral("passwordOuter"); // passwordOuter | wifiOuter
    bool stopOnFirstSuccess = false;
    bool resumeEnabled = false;
    bool rememberAndConnect = true;
    bool adaptiveTiming = true;
};

/// profile 写入请求（注入点用；字段不可随意增删，Fake 依赖它）。
struct OnlineProfileWriteRequest {
    std::filesystem::path dir;
    std::string fileName;
    std::string profileName;
    std::string ssid;
    std::optional<std::string> password;
    std::string authentication;
    std::string encryption;
};

/// netsh 操作注入点（默认真实调用；测试注入 Fake）。
struct OnlineNetshOps {
    std::function<NetshResult(const QString& iface)> disconnect;
    std::function<NetshResult(const QString& profileName, const QString& iface)> deleteProfile;
    std::function<bool(const OnlineProfileWriteRequest& req)> writeProfile;
    std::function<NetshResult(const QString& absProfilePath, const QString& iface)> addProfile;
    std::function<NetshResult(const QString& profileName, const QString& ssid, const QString& iface)>
        connect;
    std::function<NetshResult(const QString& iface)> showInterfaces;
};

class OnlineGuessRunner : public QObject {
    Q_OBJECT
    QML_ELEMENT
public:
    /// 字典上限：超过即停并记警告（避免 2M 条内存爆掉）。
    static constexpr size_t kMaxPasswords = 2000000;
    /// 速率滑动窗口样本数。
    static constexpr size_t kSpeedWindow = 5;
    /// pending 区间上限（与 WiKey 一致；超出合并）。
    static constexpr size_t kMaxPendingRanges = 4096;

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
    Q_INVOKABLE void setPaused(bool paused);
    Q_INVOKABLE bool isPaused() const;
    /// 续跑确认后调用（本次 start 从进度位置继续）。
    Q_INVOKABLE void setResumeEnabled(bool resume);
    /// 丢弃已存进度（续跑选「从头开始」时调用）。
    Q_INVOKABLE void discardProgress();
    Q_INVOKABLE bool hasResumableProgress();
    /// 续跑确认框文案（每目标进度汇总）。
    Q_INVOKABLE QString resumeInfoText();

    static QString formatEta(qint64 totalSeconds);
    static bool isConnectedState(const std::string& state);
    /// 计算单次连接超时（秒）。关闭自适应时尊重用户配置（保底 >=1s）；开启时依信号缩放并限制在 [4, 25]s。
    static int calculateTimeoutSec(int baseTimeoutSec, int signal, bool adaptiveTiming);
    /// 计算尝试间隔（毫秒）。baseIntervalMs <= 0 时直接返回 0（无间隔）；关闭自适应时尊重基准值；开启时限制在 [1000, 10000]ms。
    static int calculateIntervalMs(int baseIntervalMs, int signal, bool adaptiveTiming);
    QString nicCode(const QString& ifaceName) const;
    QString nicDisplayName(const QString& ifaceName) const;

signals:
    void logMessage(const QString& line);
    void progressChanged(const QString& msg);
    /// 进度六格：dict/speed/progress/progressText/cracked/total/status/eta
    void guessStatusChanged(const QVariantMap& info);
    /// identity + 三态结果码（0=Hit 1=Rejected 2=Unresolved 3=Cancelled 4=SetupFailed）。
    void attemptFinished(const QString& identity, const QString& ssid, int outcome, qint64 tried,
                         qint64 total);
    void networkCracked(const QString& bssid, const QString& ssid, const QString& password);
    /// 每目标状态（等待/尝试中/已猜中/没试出来/不可猜/待重试/已取消）。
    void targetStatusChanged(const QString& identity, const QString& ssid, const QString& status,
                             qint64 tried, qint64 total, const QString& note);
    void pausedChanged(bool paused);
    void finished(int exitCode); // 0=跑完（无论有无成功），1=取消/配置错误/写盘失败

private:
    static constexpr int kMaxConsecutiveUnresolved = 3;

    struct TargetRuntime {
        OnlineGuessTarget target;
        std::string identity;
        AuthClass authClass = AuthClass::Unsupported;
        bool isOpen = false;
        bool cracked = false;
        bool completed = false;
        bool unreachable = false;
        int consecutiveUnresolved = 0;
        QString note;
        std::vector<std::optional<std::string>> candidates; // 已存置顶 + 字典（去重）
        std::vector<qint64> unionIdx; // passwordOuter：候选位置 → 全局密码序号（升序）
        OnlineTargetProgress* progress = nullptr;
    };

    struct AttemptInfo {
        AttemptOutcome outcome = AttemptOutcome::Unresolved;
        QString detail;
    };

    void run();
    /// 条目级并行（多网卡）：每张网卡一个线程，线程内自行领取一个目标并跑完它的候选与重试。
    void runParallel(const OnlineNetshOps& ops, const OnlineGuessConfig& cfg,
                     const QString& dictName, const std::vector<QString>& ifaces);
    /// 「一码扫全网」的并行版：按密码轮推进，同一轮的多个 WiFi 分给各张网卡同时试。
    void runParallelPasswordOuter(const OnlineNetshOps& ops, const OnlineGuessConfig& cfg,
                                  const QString& dictName, const std::vector<QString>& ifaces,
                                  const std::vector<std::optional<std::string>>& unionPw);
    /// 单次候选尝试（串行/并行共用；统计与落盘自带锁）。
    bool processPosition(const OnlineNetshOps& ops, const OnlineGuessConfig& cfg,
                         const QString& dictName, const std::vector<QString>& ifaces,
                         TargetRuntime& t, qint64 pos, bool retryPass,
                         std::chrono::steady_clock::time_point& lastAttemptEnd);
    void writeDiagnostics(const OnlineGuessConfig& cfg, const QString& reason);
    void finishLocked(int exitCode, const QString& statusText);
    bool takeGapCancel();
    bool waitIfPaused();
    void sleepSlice(int totalMs);

    static QString progressFingerprint(const OnlineGuessConfig& cfg);
    static QString dictLabel(const std::vector<std::filesystem::path>& paths);
    QVariantMap statusSnapshot(const OnlineGuessConfig& cfg, const QString& dictName,
                               const QString& progressText, const QString& statusText) const;
    void emitStatus(const OnlineGuessConfig& cfg, const QString& dictName,
                    const QString& progressText, const QString& statusText);
    void setTargetStatus(TargetRuntime& t, const QString& status, const QString& note = {});
    void updateTraversed();
    void updateTraversedLocked();

    AttemptInfo tryCombo(const OnlineNetshOps& ops, const OnlineGuessConfig& cfg,
                         const TargetRuntime& t, const std::optional<std::string>& password,
                         const QString& dictName, qint64 position,
                         const std::vector<QString>& ifaces);
    AttemptInfo tryOnIface(const OnlineNetshOps& ops, const OnlineGuessConfig& cfg,
                           const TargetRuntime& t, const std::optional<std::string>& password,
                           const QString& iface);
    AttemptInfo waitConnected(const OnlineNetshOps& ops, const OnlineGuessConfig& cfg,
                              const QString& iface, const std::string& ssid,
                              const QString& profileName, int timeoutSec);
    bool waitDisconnected(const OnlineNetshOps& ops, const OnlineGuessConfig& cfg,
                          const QString& iface, const std::string& ifaceName);
    bool recordCracked(const OnlineGuessConfig& cfg, const TargetRuntime& t,
                       const std::optional<std::string>& password);
    bool saveProgress(const OnlineGuessConfig& cfg);

    mutable std::mutex m_mutex;
    /// 并行尝试时保护计数/进度落盘/结果文件（递归：helpers 之间会互相调用）。
    mutable std::recursive_mutex m_stateMutex;
    OnlineGuessConfig m_config;
    OnlineNetshOps m_ops;
    bool m_hasOps = false;

    std::mutex m_lifeMutex;
    std::thread m_worker;
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_cancel{false};
    std::atomic<bool> m_paused{false};
    /// 首个成功即停时置位：所有工作线程收工（与 cancel 区分：不写「已取消」）。
    std::atomic<bool> m_stopAll{false};
    /// 本次并行度（1 = 串行），仅用于诊断输出。
    int m_parallelNics = 1;

    // ── 以下仅 run 线程读写 ──
    std::unique_ptr<OnlineResultStore> m_results;
    std::unique_ptr<OnlineProgressStore> m_progress;
    std::vector<TargetRuntime> m_targets;
    QString m_fingerprint;
    QString m_dictName;
    std::deque<qint64> m_samples; // 最近真实连接耗时 ms
    qint64 m_traversed = 0;       // 已遍历候选数（含跳过/命中）
    qint64 m_total = 0;           // 全部候选数（不含不可猜目标）
    qint64 m_triedTotal = 0;      // 真实发起连接次数
    qint64 m_crackedCount = 0;
    qint64 m_setupFailures = 0;
    int m_statusCachePct = -1;
    std::atomic<bool> m_fatal{false};
    std::atomic<bool> m_progressWriteFailed{false};
    std::atomic<bool> m_warnedProfileFallback{false};
};

} // namespace wifitools
