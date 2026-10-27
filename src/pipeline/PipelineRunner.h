#pragma once
#include <QMetaType>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include "../model/Hc22000Record.h"

#include <atomic>
#include <filesystem>
#include <functional>
#include <ios>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace wifitools {

/// 管线配置
struct PipelineConfig {
    std::filesystem::path workDir;           // 工作目录（默认 握手包/）
    std::filesystem::path mergedHashFile;    // 合并输出（默认 工作目录/HB.hc22000）
    std::vector<std::filesystem::path> inputFiles; // 抓包文件列表（来自 HandshakeListModel）
    std::vector<std::filesystem::path> dictPaths;  // 勾选的字典路径
    std::vector<std::string> recordsLines;   // WIFI 列表当前勾选的 hc22000 行（非空则跳过转换直接跑包）
    std::filesystem::path hashcatToolPath;   // hashcat.exe 路径
    std::filesystem::path hcxToolPath;       // hcxpcapngtool.exe 路径
    std::filesystem::path historyFile;       // 跑过文件（用户维护的已跑 AP 清单，hc22000）
    std::filesystem::path crackedFile;       // 已破解文件（自动导出已破解 AP，password.txt 同款 5 字段清单格式）
    std::filesystem::path potfilePath;       // hashcat.potfile 路径
    std::filesystem::path outFile;           // 破解结果输出文件（默认 工作目录/password.txt）
    bool autoAppendRan = false;               // 跑包结束自动把已破解 AP 追加到 跑过文件
    bool autoExportCracked = true;           // 跑包结束自动把已破解 AP 导出到 已破解文件
    QVariantMap hashcatParams;               // 参数面板 hashcat 参数快照（HashcatConfigModel.toMap）
};

/// 管线阶段枚举
enum class PipelineStage {
    Idle,
    ConvertingPcap,     // 阶段1: 转换 pcap → hc22000 记录
    MergingHashes,      // 阶段2: 合并去重 → HB.hc22000
    ExcludingRanAp,     // 阶段3: 排除已跑 AP
    LoadingDictionaries,// 阶段4: 加载字典
    Cracking,           // 阶段5: 跑包
    Done,
    Error
};

/// 单条破解结果（跑包过程中实时更新 WIFI 列表状态）
struct CrackResult {
    std::string macAp;      // AP MAC（hex，无冒号）
    std::string essid;      // ESSID 文本（UTF-8）
    std::string password;   // 破解密码
};

/// 管线进度回调
using PipelineProgressCallback = std::function<void(PipelineStage stage, const std::string& msg)>;

/// 流程编排器（对应源脚本 00-hashcat_run_7.1.2.ps1 主流程）
/// 后台线程执行，通过 Qt 信号（队列连接）把进度/日志/结果发回主线程。
class PipelineRunner : public QObject {
    Q_OBJECT
    QML_ELEMENT
public:
    explicit PipelineRunner(QObject* parent = nullptr);
    ~PipelineRunner() override;

    /// 设置配置
    void setConfig(const PipelineConfig& config);

    /// 读取当前配置快照（线程安全；诊断与测试用）
    PipelineConfig config() const;

    /// 从 QML JavaScript 对象设置配置（逐键合并进现有配置，map 中未出现的键保持原值）
    Q_INVOKABLE void setConfigMap(const QVariantMap& map);

    /// 设置进度回调（内部转发到信号）
    void setProgressCallback(PipelineProgressCallback cb);

    /// 异步启动完整管线（后台线程执行，立即返回）
    /// 流程：转换 → 合并 → 排除 → 跑包 → 自动导出已破解到 跑过的/
    /// 完成/失败通过 finished(int exitCode) / errorOccurred(QString) 信号通知
    Q_INVOKABLE void start();

    /// 异步执行转换+合并+排除（不跑包）
    /// 拖拽/添加握手包后自动调用（UI 无独立按钮）：
    /// 转换结果直接进 WifiListModel，合并写入 HB.hc22000
    Q_INVOKABLE void startConvertMerge();

    /// 取消正在运行的管线（置 cancelFlag，各阶段检查后终止）
    Q_INVOKABLE void cancel();

    /// 暂停/恢复正在运行的 hashcat（Windows 线程挂起/恢复）
    Q_INVOKABLE void setPaused(bool paused);

    /// 请求正常结束当前攻击（同 hashcat 的 Finish/Ctrl+C，保存进度后退出）
    Q_INVOKABLE void requestFinish();

    /// 获取当前阶段（线程安全）
    PipelineStage currentStage() const;

    /// 获取已破解结果（跑包过程中实时更新 WIFI 列表状态）
    const std::vector<CrackResult>& crackedResults() const;

    /// 将 hashcat 输出的英文剩余时间（例如 "1 min, 24 secs"）转换为中文显示（"1 分 24 秒"）
    static QString translateEta(const QString& raw);

signals:
    /// 阶段/进度变化（主线程接收）
    void progressChanged(PipelineStage stage, const QString& msg);
    /// 日志行（主线程接收）
    void logMessage(const QString& line);
    /// 管线完成（exitCode 0=成功）
    void finished(int exitCode);
    /// 管线出错
    void errorOccurred(const QString& message);
    /// 转换结果（每完成一个文件发一次，直接进 WifiListModel）
    /// exitCode: 0 且 !success 表示无有效握手包，非 0 或 -1 表示底层工具异常/执行失败
    void convertResultReady(const QString& inputFile, const QString& message,
                            bool success, int pairsWritten, int exitCode = 0);
    /// 转换出的握手记录（mac/essid/sourceFile 三元组，主线程更新 WifiListModel）
    void recordsReady(const QVariantList& records);
    /// 合并去重统计（每文件 {filePath, total, kept}，主线程更新握手包列表状态）
    void mergeStatsReady(const QVariantList& stats);
    /// 历史「跑过」文件中已存在的 AP 复合键（转换阶段标记，供 WIFI 列表「已跳过」过滤。
    /// 复合键 = 规范化MAC + \x1F + ESSID 文本，同一 MAC 不同名字视为不同 AP）
    void skippedApKeysReady(const QStringList& keys);
    /// hashcat 实时状态（跑包时每个状态块推一次；map 键：
    /// dict/speed/progress/progressText/cracked/total/status/eta）
    void crackStatusChanged(const QVariantMap& info);
    /// 已破解记录（[{line, password, key}]，来自已破解文件键集，主线程刷 WIFI 列表变绿）
    void crackedRecordsReady(const QVariantList& infos);
    /// 已破解文件被实时并入新记录（每次实时写入的条数；主线程重载「已破解」列表）
    void crackedFileUpdated(int addedCount);
    /// 本次实时并入的完整 5 字段行（已写盘），主线程增量插入「已破解」模型，
    /// 避免整表 reload 造成滚动位置重置（B7）
    void crackedLinesAdded(const QStringList& lines);
    /// 暂停状态变化（setPaused 触发，主线程同步 UI）
    void pausedChanged(bool paused);

private:
    void runPipeline(bool crack);
    /// 管线收尾：复位运行标志；若有排队中的跑包请求则立即启动（转换→跑包串联）
    void finalize(int exitCode);
    /// 发一条日志。主路径是 QStringView（免拷贝接收，省掉 QString→UTF-8→QString
    /// 的往返：每条 hashcat 记录本来就已经是 QString，转 std::string 再解回来
    /// 是纯浪费）。用 QStringView 而非 QString 重载是为了让 `emitLog("字面量")`
    /// 仍能无歧义地匹配 std::string 版。
    void emitLog(QStringView line);
    void emitLog(const std::string& line);
    void emitProgress(PipelineStage stage, const std::string& msg);
    /// 解析 hashcat 状态行，状态块收尾时发射 crackStatusChanged
    void parseCrackLine(const std::string& line, const std::filesystem::path& dict,
                        const PipelineConfig& cfg);
    /// 同上，但入参已是 QString（分帧器产出的记录），省掉一次 UTF-8 编解码往返
    void parseCrackLine(const QString& line, const std::filesystem::path& dict,
                        const PipelineConfig& cfg);
    /// 把当前 m_status* 缓存组包发射 crackStatusChanged（跑包启动/暂停/恢复/状态块共用）。
    /// 自行取 m_statusMutex 快照，两个线程都能安全调用
    void emitStatusInfo();
    /// 同上，但**调用者已持有 m_statusMutex**（供 worker 持锁更新后立即补发）
    void emitStatusInfoLocked();
    /// 在 m_statusMutex 保护下把 m_status* 拷进 QVariantMap（调用者持锁）
    QVariantMap statusSnapshotLocked() const;

    /// 重置状态缓存为“开始跑某字典”的初始值并立即发射（切换字典时进度/状态即时刷新，
    /// 不必等 hashcat 加载完字典吐出首个状态块）
    void resetStatusForDict(const std::filesystem::path& dict,
                            const PipelineConfig& cfg);
    /// 解析已破解文件（cracked.txt）状态 + 并入 password.txt 尾部后，把全部记录中
    /// 键已命中的 {line, password, key} 发回主线程（绿标唯一真相 = cracked.txt 键集）。
    /// 每次先把 hashcat -o（password.txt）新增尾部并入已破解文件，保证本次会话的
    /// 破解立即落盘持久（autoExportCracked 开启时），密码从 worker 缓存取。
    void emitCrackedRecords(const PipelineConfig& cfg);
    /// 加载一次已破解文件状态（键 + 密码）到 worker 缓存，供 emitCrackedRecords/增量并入复用
    void loadCrackedFileState(const PipelineConfig& cfg);
    /// 实时：轮询 hashcat -o（password.txt）尾部，仅读本次新增完整行，把新破出的
    /// 5 字段行解析进 worker 缓存并按 (MAC, ESSID) 去重——新行始终进缓存（刷新绿标，
    /// 不依赖 autoExportCracked）；仅当开关开启时才并入已破解文件并发信号
    /// （crackedLinesAdded / crackedFileUpdated）。满足「破开一个立即刷绿」。
    /// 末尾未换行的半行（hashcat 正在写）不并入、下次状态块续读（I1）
    void appendNewCrackedFromOutfile(const PipelineConfig& cfg);
    /// 把速度（H/s）格式化为可读文本
    static QString formatSpeed(double hs);

    std::atomic<bool> m_cancel{false};
    std::atomic<bool> m_paused{false};
    std::atomic<bool> m_finish{false};
    std::atomic<bool> m_running{false}; // 是否正在执行管线
    std::atomic<bool> m_pendingCrack{false}; // 跑包请求排队（等当前转换结束自动启动）
    std::atomic<bool> m_pendingConvert{false}; // 转换请求排队（等当前管线结束后自动再转）
    std::atomic<PipelineStage> m_stage{PipelineStage::Idle};
    std::vector<CrackResult> m_cracked;
    PipelineConfig m_config;
    PipelineProgressCallback m_progressCb;
    std::mutex m_lifeMutex;   // 保护 m_worker/m_running/m_pendingCrack 的变更
    /// 保护 m_config（B5）：主线程 setConfig/setConfigMap 与 worker 启动快照互斥。
    /// worker 只在 runPipeline 入口经锁快照一次局部 cfg，之后全部用局部 cfg，
    /// 不再把 m_config 写成跨线程共享的漂移数据
    mutable std::mutex m_configMutex;
    std::thread m_worker;   // 后台执行线程（一次一个管线）

    // 拖入阶段的转换结果缓存（仅内存，跑包时直接复用，不必重新转换）
    std::vector<Hc22000Record> m_cacheMerged;
    std::vector<std::filesystem::path> m_cacheInputs;
    bool m_cacheValid{false};
    /// 当前输入包列表与缓存是否一致（决定能否复用缓存）
    bool cacheMatchesInputs(const PipelineConfig& cfg) const;

    // ── 状态栏共享状态 ──
    // 整组状态由 m_statusMutex 统一保护：worker 在 parseCrackLine /
    // resetStatusForDict 里写，主线程 setPaused 也会写并读（补发状态），
    // 而 emitStatusInfo() 在两个线程里都会被调用。整组一把锁、一次快照，
    // 避免 QString 的读侧与 worker 的 clear() 构成 UAF。
    // m_statusBlockStart / m_statusCachePct 是纯 worker 内部的解析节流状态，
    // 不参与对外发射，仍只在 worker 线程访问，无需进锁。
    std::mutex m_statusMutex;
    bool    m_statusBlockStart{false};
    double  m_statusSpeedHs{0.0};
    QString m_statusProgressText;
    double  m_statusProgress{0.0};
    int     m_statusCracked{0};
    int     m_statusTotal{0};
    QString m_statusDict;
    /// hashcat「构建字典缓存」阶段已上报的整数百分比（-1=本轮还没上报过），
    /// 进度点很密，用它做整数百分比节流，避免刷屏 + 信号风暴
    int m_statusCachePct{-1};
    QString m_statusStatus;
    QString m_statusEta;

    /// 当前全量记录（后台线程，供已破解键集匹配刷绿；仅 worker 线程读写）
    std::vector<Hc22000Record> m_recordsAll;

    // ── 已破解文件 worker 侧缓存（B7：避免每状态块重读文件）──
    bool m_crackedStateLoaded{false};
    std::unordered_set<std::string> m_crackedKeys;   // cracked.txt 中全部复合键
    std::unordered_map<std::string, std::string> m_crackedPwdByKey; // 键 → 密码

    // ── outfile 尾部读取游标（B7/I1；仅 worker 线程读写）──
    bool m_outfileStateValid{false};
    std::streamoff m_outfileOffset{0};
    /// 文件头 64 字节指纹：检测 password.txt 被外部整文件重写
    /// （新文件长度 ≥ 游标时 size 检测不到）。互为前缀即视为同一文件，
    /// 避免首行尚未写完时误判。
    bool m_outfileSigValid{false};
    std::string m_outfileSig;
};

} // namespace wifitools

Q_DECLARE_METATYPE(wifitools::PipelineStage)