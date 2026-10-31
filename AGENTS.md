# WifiCracker（Wifi 破解者） — 项目主文档

> WiFi 握手包批量破解工具（hashcat 前端），基于 Qt 6.11 + C++23 + QML。
> 从 `J:\跑包\hashcat-7.1.2` 目录下的 PowerShell 脚本链移植而来。

---

## 📚 文档索引

| 文档 | 路径 | 内容 |
|------|------|------|
| **模块设计文档** | [.agents/DESIGN.md](.agents/DESIGN.md) | C++23 模块架构、15+ 个模块的接口设计、依赖关系、数据流、异步执行模型、开发顺序 |
| **UI 设计文档** | [.agents/UI-DESIGN.md](.agents/UI-DESIGN.md) | QML 界面布局、握手包/字典管理、参数面板、日志面板、状态机 |
| **更新日志** | [CHANGELOG.md](CHANGELOG.md) | 正式发行说明（用户可见文案）。**同时被打包进程序**（资源 `:/CHANGELOG.md`），由「帮助 → 更新日志」对话框渲染；改这份文档等于改应用内的更新日志 |

---

## 🏗 项目结构

```
WifiTools/
├── CMakeLists.txt          # CMake 构建配置
├── CMakePresets.json       # 构建预设 (mingw/clang × debug/release)
├── main.cpp                # 程序入口
├── Main.qml                # 主界面
├── AGENTS.md               # 本文档
├── CHANGELOG.md            # 正式发行说明（= 应用内「帮助 → 更新日志」内容）
├── assets/                 # 应用图标 (app.ico, app.rc)
├── .agents/
│   ├── DESIGN.md           # C++23 模块设计文档
│   └── UI-DESIGN.md        # UI 设计文档
├── （运行时配置 app_config.json 不在仓库里：默认工作目录 = 我的文档/WifiCracker，
│   运行时创建 转换/、输出/、跑过/、字典列表.txt；外部工具 hashcat/hcxpcapngtool
│   由打包脚本从 app/clang/release/tools 暂存进安装包，根目录没有 tools/）
├── dist/                   # 打包产物（staging/、*.setup.exe；整目录被 .gitignore 忽略）
├── dev_tools/              # 开发/打包脚本 (build-package.ps1 一键打包, installer.nsi 安装器脚本)
├── third_party/vcredist/  # MSVC 运行库 x64 三件套（PoCL 依赖，见该目录 README.md）
├── src/                    # C++ 源码
│   ├── crypto/             # 密码学原语 (HMAC-SHA1, PRF-512, PMKID, PTK)
│   ├── model/              # 数据模型 (Hc22000Record)
│   ├── parser/             # 文件解析 (hc22000, potfile)
│   ├── decoder/            # ESSID 解码
│   ├── quality/            # 握手质量评分
│   ├── merger/             # 合并去重
│   ├── filter/             # 排除已跑 AP
│   ├── export/             # 已破解导出
│   ├── loader/             # 字典列表加载
│   ├── config/             # 应用配置 (AppConfig, app_config.json)
│   ├── tools/              # 外部工具封装 (hcxpcapngtool, hashcat) + HashcatConfig/HashcatConfigKeys
│   ├── pipeline/           # 流程编排 (PipelineRunner, 后台线程)
│   ├── online/             # 在线猜密码（netsh 在线连接尝试 + 进度/结果存储）
│   └── ui/                 # QML 数据模型 (5 个 QAbstractListModel + HashcatConfigModel + AppInfo)
└── tests/                  # 所有测试用例统一放在此文件夹 (37 个 C++ 测试文件 + 2 个 QML)
```

---

## 🚀 快速开始

### 构建

```powershell
# MinGW Debug
& "C:\Program Files\CMake\bin\cmake.exe" --preset qt-mingw-debug -S "X:\Code\WifiTools"
& "C:\Qt\Tools\Ninja\ninja.exe" -C "X:\Code\WifiTools\build\debug"

# Clang Release
& "C:\Program Files\CMake\bin\cmake.exe" --preset qt-clang-release -S "X:\Code\WifiTools"
& "C:\Qt\Tools\Ninja\ninja.exe" -C "X:\Code\WifiTools\build\clang-release"
```

> ⚠️ 踩坑：本机 ninja 默认并行编译（多文件改动触发重编时）可能让**所有** g++ 子进程
> 瞬间失败且零诊断输出（像是 cc1plus spawn 被拒）。遇此情况加 `-j1` 串行重编即可：
> `& "C:\Qt\Tools\Ninja\ninja.exe" -j1 -C "X:\Code\WifiTools\build\debug" WifiToolsTest`
>
> 🚨 2026-09-26：`-j1` 也救不回来了 —— `C:\Qt\Tools\mingw1310_64\bin\g++.exe`
> 连 `int main(){return 0;}` 都编译失败（退出码 1、零输出），整个 MinGW 工具链当前不可用。
> **直接用 Clang 工具链**（也是唯一打包用的工具链，且并行 `-j4` 正常）：
> 🚨 2026-10-02（已实锤）：**DSH 会话的 `workspace-write` 沙箱禁止间接子进程创建**，
> 任何构建链在此环境下都不可用 —— 现象是 ninja/cmake 进程 CPU=0 卡死、零输出（不是 hang，
> 而是孙进程 spawn 被拒后静默等死）。证据链：`ninja -d explain -v` 本体正常；
> 手动跑 `cmake_autogen` 报 `libuv process spawn failed: operation not permitted`；
> 全新 `cmake --preset` 卡在 `Detecting CXX compiler ABI info`；
> 但 `Start-Process` 直接起 `moc.exe`（不再 spawn 孙进程）一次成功。
> **结论：DSH 会话里只改代码不构建**，构建+测试验证一律走 VSCode 终端
> （`build-clang-release` 任务），不要在 DSH 里重试 ninja/cmake（必卡死，只能 kill 收尸，
> 且会残留 `.ninja_lock` / 半成品 `build/`，收尸后必须删掉）。
> ✅ 2026-10-02 修正：用户给了完全权限（`danger-full-access`）后构建链可用，
> configure 20s 一次通过、ninja 178/178 全绿。旧结论仅适用于 workspace-write 沙箱。
> 🚨 2026-10-02（新实锤）：**X 盘启动的进程写系统 Temp 被 OS 拒绝（err=5）**，
> 同 exe 拷到 C 盘即过。13 个用 QTemporaryDir 的测试因此全挂。已修：
> `tests/CMakeLists.txt` 的 `_test_env` 追加 `TEMP/TMP=<build>/tmp`，
> 外加 `tst_MainSmoke.qml` 缺 `import QtQuick.Layouts`（`rail.Layout` 为 undefined）。
> 修后 **19/19 CTest 全绿**（含 QML 144 项）。
>
> ```powershell
> & "C:\Program Files\CMake\bin\cmake.exe" --preset qt-clang-release -S "X:\Code\WifiTools"
> & "C:\Qt\Tools\Ninja\ninja.exe" -j4 -C "X:\Code\WifiTools\build\clang-release"
> & "C:\Program Files\CMake\bin\ctest.exe" --test-dir "X:\Code\WifiTools\build\clang-release"
> ```
> ⚠️ 别用 PowerShell 的 `Get-Content -Raw` + `WriteAllText` 改含中文的源码：
> PS 5.1 按 GBK 读无 BOM 文件再按 UTF-8 写回 → 中文注释全变乱码（有损，不可逆）。
> 要程序化改文件必须 `[System.IO.File]::ReadAllBytes` + `UTF8.GetString` 显式按 UTF-8 读写。
```

### 运行

```powershell
# 运行前设置 PATH
$env:PATH = "C:\Qt\6.11.2\mingw_64\bin;C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\Ninja;" + $env:PATH
.\app\mingw\debug\wifitools.exe
```

### 测试（QML 测试运行配方，非常重要）

> ⚠️ 踩坑：本机上 `WifiToolsTest.exe`（Qt Quick Test）**任何形式的 stdout 重定向都可能静默崩溃**
> （退出码 `-1073740286`=0xC0000602 或 `-1073741515`=0xC0000275，输出文件 0 字节）。
> 直接 `& exe 2>&1`、`*> file`、`cmd /c "> file"` 全都不可靠。

**可靠配方**：让 QtTest 自己写报告文件（`-o <文件>,txt`），stdout 重定向丢给 `$null`：

```powershell
# 已验证可用（clang release，18/18 CTest；MinGW 工具链已失效，见上方"构建"一节）
& "C:\Program Files\CMake\bin\cmake.exe" -E env `
  "PATH=C:\Qt\Tools\llvm-mingw2217_64\bin;C:\Qt\6.11.2\llvm-mingw_64\bin;$env:PATH;C:\Program Files\CMake\bin" `
  "QT_PLUGIN_PATH=C:\Qt\6.11.2\llvm-mingw_64\plugins" `
  "X:\Code\WifiTools\app\clang\release\WifiToolsTest.exe" `
  -platform offscreen -o "C:\Users\WY\AppData\Local\Temp\opencode\report.txt,txt" *> $null

# 然后读报告
Select-String -Path "...\report.txt" -Pattern "FAIL!|Totals:.*passed|Finished testing"
```

要点：
- PATH **编译器 bin 目录在前、Qt bin 在后**（Qt 自带 libc++ 与 LLVM-MinGW 版本不匹配，顺序反了会 0xC0000139）。
- `QT_PLUGIN_PATH` 指向 `C:\Qt\6.11.2\mingw_64\plugins`，漏了报"找不到 Qt 平台插件"。但 `app\mingw\debug\` 已 windeployqt 部署齐全，只跑打包掉的所有 QML 测试、没设变量也常能过。
- ⚠️ **Qt 路径按工具链不同，不能混用**（clang 版最易踩）：权威值见 `.vscode/launch.json` 的 `environment.PATH`。
  - MinGW：`C:\Qt\6.11.2\mingw_64\bin` + `QT_PLUGIN_PATH=C:\Qt\6.11.2\mingw_64\plugins`
  - Clang：`C:\Qt\6.11.2\llvm-mingw_64\bin` + `QT_PLUGIN_PATH=C:\Qt\6.11.2\llvm-mingw_64\plugins`
  - 用 MinGW 的 Qt 去跑 clang 编的 exe（或反之）→ 插件加载失败、进程直接 `0xC0000409` 退出且**不产生任何报告文件**，看起来像"测试全崩"，其实只是 DLL/插件错配。ctest 自己会用对应工具链的 Qt（`tests/CMakeLists.txt` 从 `Qt6::Core` 推导），所以命令行手跑时必须自己配对。
- **QML 测试从源码目录 `tests/tst_QmlComponents.qml` 运行时加载，改它不用重新编译**——直接重跑 exe 即可。
- 报告文件是唯一可信输出；qt 平台插件 / 崩溃类问题优先看 `-1073741515`/`-1073740286` 这类非 0 退出码。
- QML 测试里 `findByName` 不能穿透 ListView 的虚代理（delegate），必须用 `list.itemAtIndex(i)` 先取到 delegate 再在其中查找子项；且查找要在 `waitUntil` 轮询 *内部* 每次重新求值，不能先算好再轮询。

---

## 📦 打包发布（Clang Release → NSIS 安装器）

**打包偏好（用户约定，勿改动）：**
1. 只打包 **Clang Release**（`build/clang-release` → `app/clang/release`），不打包 mingw 版本；测试 exe（`test_*.exe`、`WifiCrackerTest.exe`）一律不打包。
2. 安装器用 **NSIS**（`C:\Program Files (x86)\NSIS\makensis.exe`；脚本 `dev_tools/installer.nsi`，与打包脚本同放、纳入版本控制 —— `dist/` 整目录被忽略，源文件不能放那儿）。脚本必须 **UTF-8 带 BOM**，否则 makensis 按 GBK 解析中文报 "Bad text encoding"。安装位置 `$LOCALAPPDATA\Programs\WifiCracker`（免管理员）。
3. **打包内容**：应用本体（WifiCracker.exe + windeployqt 产物 + clang 运行时 DLL libc++/libunwind/libwinpthread）+ `tools/` 全部外部工具（hashcat、MSYS2/hcxtools、PoCL + 其 MSVC 运行库）+ 图标。
4. **不要打包**：`config/`（含本机路径/字典信息）、`test_*.exe`、`WifiCrackerTest.exe`、`使用说明/`（示例抓包数据目录）。NSIS 从暂存目录 `dist/staging/WifiCracker` 打 `/r`，所以暂存时就要排除干净。
5. exe 必须 **GUI 子系统（无控制台黑窗口）**：CMakeLists 已设 `WIN32_EXECUTABLE TRUE`；用 `llvm-objdump -p <exe> | Select-String Subsystem` 验证应为 `Windows GUI`。
6. 图标三处齐全：exe PE 资源（`assets/app.rc`，windres 需 `-IX:/.../assets` 才能找到 ico）、窗口（`main.cpp` `setWindowIcon` 读 `:/app.ico`，靠 `qt_add_resources(BASE assets)` 把资源路径钉死）、NSIS 安装器/卸载器（`Icon`/`UninstallIcon`，路径由脚本 `/DAPPICON=` 传入）。图标来自 icons8 免费版，需在应用"关于"页署名 `https://icons8.com`。

**重打包流程**（一键脚本，推荐）：
```powershell
# 编译部署 + 暂存清理 + NSIS 打包，一步完成（-SkipBuild 可跳过编译直接用现有 exe）
powershell -ExecutionPolicy Bypass -File X:\Code\WifiTools\dev_tools\build-package.ps1
```
产物：`dist\WifiCracker-v<version>-clang-release-setup.exe`（约 40 MB）。

**打包注意事项：**
- ⚠️ `dev_tools\installer.nsi` 与 `dev_tools\build-package.ps1` 都含中文，必须 **UTF-8 带 BOM**：
  PowerShell 5.1 无 BOM 的 .ps1 按 GBK 解析会崩；脚本内部会顺带确保 installer.nsi 带 BOM。改完这两个文件后若报中文乱码，先补 BOM。
- ⚠️ **脚本可随意移动，不依赖自身位置**：所有路径从项目根 `WifiTools/` 自动推导（`$PSScriptRoot` 的上级目录），只要放在项目内的任何目录都可运行。
- ⚠️ **installer.nsi 里不要用相对路径**：`/DOUTFILE=`、`/DSTAGING=`、`/DAPPICON=` 三个路径一律由
  `build-package.ps1` 以**绝对路径**传入（makensis 把相对路径按当前工作目录/脚本目录解析，
  脚本挪位置产物就会静默落到别处；兜底默认值只供手工从项目根跑 makensis）。
- ⚠️ **输出 exe 被占用时 makensis 报 "Can't open output file"**：若本机有开着的安装程序窗口/正在运行的旧 setup.exe，会锁住 `dist\WifiCracker-*-setup.exe`，先关掉再打。
- 暂存目录 `dist/staging/WifiCracker` 每次打包前整体重建（robocopy 排除 config、`test_*.exe`、`WifiCrackerTest.exe`、`使用说明/`）。
- ⚠️ **VC++ 运行库是从 `third_party/vcredist/` 拷进 `app/*/tools/pocl/bin/` 的，不在 `app/` 里预先放好**：
  脚本在 robocopy **之前**拷贝（让开发树与安装版一致，robocopy 自然带进 staging），
  暂存后再逐个自检三个 DLL 都在，缺任一个就 `throw` 中止打包。
  漏掉它们不会让打包报错，只会让"干净系统上的 CPU 后端"静默消失（见内置 PoCL 一节）。
- 工具目录 `app/clang/release/tools` 的 hashcat 已人工精简（仅 Windows 所需：`modules/*.dll`、hashcat.exe、OpenCL、kernels、rules、masks、charsets、layouts、hashcat.hcstat2 等；已删 Linux `.so`/ELF `hashcat.bin`/docs/示例/运行残留）。

---

## 🧩 核心模块一览

| 模块 | 文件 | 职责 |
|------|------|------|
| `CryptoUtils` | `src/crypto/CryptoUtils.h/.cpp` | HMAC-SHA1、PRF-512、PMKID、PTK、EAPOL MIC 验证 |
| `Hc22000Record` | `src/model/Hc22000Record.h/.cpp` | hc22000 单条记录模型（`parse` 接受 type 01 空 msgpair 的规范 PMKID 形态） |
| `Hc22000Parser` | `src/parser/Hc22000Parser.h/.cpp` | hc22000 文件解析 |
| `PotfileParser` | `src/parser/PotfileParser.h/.cpp` | hashcat potfile 解析 |
| `EssidDecoder` | `src/decoder/EssidDecoder.h` | hex ESSID ↔ UTF-8 |
| `HandshakeQuality` | `src/quality/HandshakeQuality.h` | 握手质量评分 |
| `HashMerger` | `src/merger/HashMerger.h` | 按 AP MAC 去重 |
| `RanApExcluder` | `src/filter/RanApExcluder.h/.cpp` | 排除已跑 AP |
| `PotfileExporter` | `src/export/PotfileExporter.h/.cpp` | 已破解握手导出 |
| `DictionaryLoader` | `src/loader/DictionaryLoader.h` | 字典列表加载/保存 |
| `AppConfig` | `src/config/AppConfig.h/.cpp` | 全局配置读写 (app_config.json) |
| `PcapConverter` | `src/tools/PcapConverter.h/.cpp` | hcxpcapngtool 封装 |
| `HashcatRunner` | `src/tools/HashcatRunner.h/.cpp` | hashcat 封装 |
| `HashcatConfig` | `src/tools/HashcatConfig.h` | 跑包参数结构体（**默认值唯一真源**，独立成头避免 ui→tools 层边）；`poclCpuMaxCu` = PoCL CPU 负载（非命令行参数，走子进程环境） |
| `HashcatConfigKeys` | `src/tools/HashcatConfigKeys.h` | 参数面板 QVariantMap 键名常量（模型产出/跑包消费共用） |
| `OutputFramer` | `src/utils/OutputFramer.h` | hashcat 字节流分帧（`\n`/`\r`/缓存前缀），扫描水位 + 百分比解析 |
| `EncodingUtils` | `src/utils/Encoding.h` | StreamDecoder：跨块 UTF-8 逐记录自愈解码 |
| `PipelineRunner` | `src/pipeline/PipelineRunner.h/.cpp` | 流程编排 (后台线程 + 信号) |
| `HandshakeListModel` | `src/ui/HandshakeListModel.h/.cpp` | 抓包文件列表 (QAbstractListModel) |
| `WifiListModel` | `src/ui/WifiListModel.h/.cpp` | WIFI 列表 + 破解状态 (绿色=已破解) |
| `DictionaryListModel` | `src/ui/DictionaryListModel.h/.cpp` | 字典列表 (QAbstractListModel) |
| `LogListModel` | `src/ui/LogListModel.h/.cpp` | 日志列表 (分级着色) |
| `HashcatConfigModel` | `src/ui/HashcatConfigModel.h/.cpp` | 参数面板绑定 (QObject) |
| `RanApListModel` | `src/ui/RanApListModel.h/.cpp` | 跑过/已破解文件列表 (QAbstractListModel，追加去重) |
| `CrackedListParser` | `src/parser/CrackedListParser.h/.cpp` | 已破解清单 5 字段格式解析/序列化（含 $HEX ESSID） |
| `DictLineReader` | `src/dict/DictLineReader.h/.cpp` | 字典工具：流式二进制行读取器（`\r\n`/`\r`/`\n` 统一识别，行可含 `\0`） |
| `DictTypes` | `src/dict/DictTypes.h` | 字典工具：四引擎共用纯数据类型（`WriteTarget`/`SourceFile`/`FileResult`/`Estimate`） |
| `DictIo` | `src/dict/DictIo.h/.cpp` | 字典工具：四引擎共用 IO 原语（展开/输出路径分配/`.part` 原子写） |
| `DictText` | `src/dict/DictText.h` | 字典工具：过滤行内容纯函数（UTF-8 字符数 + 汉字判定，header-only） |
| `DedupEngine` | `src/dict/DedupEngine.h/.cpp` | 字典工具：多文件/参考去重核心（内存 + 磁盘排序双路径，保序剔除） |
| `DictFilter` | `src/dict/DictFilter.h/.cpp` | 字典工具：过滤核心（长度/汉字/包含/排除，单遍流式） |
| `DictMerge` | `src/dict/DictMerge.h/.cpp` | 字典工具：合并核心（按序原样拼接，单遍流式） |
| `DictSplit` | `src/dict/DictSplit.h/.cpp` | 字典工具：拆分核心（按份数两遍 / 按大小单遍，内存 O(1)） |
| `DictToolRunner` | `src/dict/DictToolRunner.h/.cpp` | 字典工具：QML 门面（去重/过滤/合并/拆分四入口 + 预估分派，后台线程 + 信号，与 `PipelineRunner` 同构但独立实现） |
| `AppInfo` | `src/ui/AppInfo.h/.cpp` | QML 单例：读 `:/CHANGELOG.md` 供「帮助 → 更新日志」渲染（裁掉文档一级标题） |
| `OnlineGuessRunner` | `src/online/OnlineGuessRunner.h/.cpp` | 在线猜密码编排：**多网卡并行**（一码扫全网按密码轮、一网跑全码按目标）+ 三态结果（Hit/Rejected/Unresolved）+ 每 BSSID 游标 + 诊断文件；netsh 操作可注入（测试用 Fake） |
| `OnlineProfileXml` | `src/online/OnlineProfileXml.h` | 临时 WLAN profile XML 生成 + `classify()` 安全类型白名单（企业级/OWE/未知直接判不可猜） |
| `OnlineProfileGuard` | `src/online/OnlineProfileGuard.h` | 临时 profile 唯一名（`WiFiCracker-<20hex>`）+ 归属标记 + RAII 清理 + 崩溃残留清理 |
| `OnlineProgressStore` | `src/online/OnlineProgressStore.h/.cpp` | 进度 v2（每 BSSID 游标 + pending 区间 + 指纹），原子写、损坏隔离 |
| `OnlineResultStore` | `src/online/OnlineResultStore.h/.cpp` | 已猜中.txt（Tab 5 字段、转义、去重、旧 JSON 迁移），原子写、损坏隔离 |
| `OnlineAtomicFile` | `src/online/OnlineAtomicFile.h/.cpp` | tmp+fsync+原子替换 / 损坏文件隔离（`.broken-时间戳`）通用原语 |
| `OnlineScanBridge` | `src/online/OnlineScanBridge.h/.cpp` | QML 门面：网卡/WiFi 扫描 + 进度摘要 + 已猜中记录回灌；关闭时取消 in-flight netsh |
| `OnlineWifiModel` | `src/online/OnlineWifiModel.h/.cpp` | 在线 WiFi 列表（身份键 BSSID；status/tried/total 角色；绿标按 BSSID） |

> ⚠️ **字典工具与跑包完全解耦**：不碰 `PipelineRunner` / `HashcatRunner`、不复用跑包页的
> 模型实例与配置项，仅复用 `PathUtils`、`DictionaryListModel`（类）、`LogListModel` 通用底座。
> ⚠️ **字典工具四个功能行顺序绝不修改**：任一结果文件的内容是其源文件的子序列
> （只删不排）；去重合并文件 = 各结果按处理顺序拼接；过滤/合并同样保序；拆分各片拼回即源行序。

### 📶 在线猜密码（在线弱口令猜解）

> 用 `netsh wlan` 把每个候选密码写成临时 profile 逐个连接尝试——**成功率极低、速度极慢**
> （约数条/分钟）。页面已明示「能离线跑包优先离线跑包」，此功能只作离线跑不到时的兜底。

**为什么不能直接把 SSID 当 profile 名（历史事故）**：旧实现用 SSID 作 profile 名，
`netsh wlan delete profile` 删的是**机器上该 SSID 的既有配置**（用户自己的），
一次失败尝试就把用户的网络配置删了。现在一律用 `WiFiCracker-<20 位 hex>` 唯一名，
删的永远是自己创建的那份（`OnlineProfileGuard` 写 `.owner.json` 标记，崩溃残留启动时清）。

**身份键 = BSSID**（`aa:bb:cc:dd:ee:01`），不是 SSID：同名不同 AP 的密码不能互相顶替。
只有旧数据没有 BSSID 时才退回 SSID。

**三态结果**（`AttemptOutcome`）——「读不到状态」绝不能当「密码错」：

| 结果 | 触发条件 | 游标 | 记录 |
|------|----------|------|------|
| `Hit` | 连上 + profile 名是我们导入的那份 + SSID 匹配 | 推进 | 写已猜中 |
| `Rejected` | 轮询全程读得到状态、没出现别家 SSID、超时后仍断开 | 推进 | 计「已试」 |
| `Unresolved` | 读不到状态 / 被别家配置抢占 / 未收敛 | 推进 | 记入 pending，**不算已试** |
| `Cancelled` | 用户取消 | **不动** | 不记（下次还试这条） |
| `SetupFailed` | 写临时配置/导入失败 | 不动 | 计数，全失败则非 0 退出 |

**数据文件（与离线跑包零共享）**：`工作目录/在线猜密码/进度.json`（v2：每 BSSID 游标 +
pending 区间 + 配置指纹，原子写、损坏隔离成 `.broken-<时间戳>`）与
`工作目录/在线猜密码/已猜中.txt`（Tab 5 字段 `ssid/bssid/encryption/password/crackedAt`，
去重键 = identity+密码，**刻意不并进 `跑过的/cracked.txt`**：那是「持有握手包」的密码学证据，
混写会让 `RanApExcluder` 把在线猜过的 AP 当「已跑过」跳过）。
旧版的 `跑过的/online_passwords.json` 启动时迁移进 `已猜中.txt`（旧文件改名 `.migrated`，
失败不删旧文件）；旧 `online_attempted.json` 改名 `.retired`（明文密码不再保存）。

**不可猜的类型一律零 netsh 调用**：`OnlineProfileXml::classify()` 白名单只认
开放 / WPA-Personal / WPA2-Personal / WPA3-Personal（含中文「个人」「预共享」）；
企业级、OWE、未知类型直接标「不可猜」并从进度总数里剔除。

**多网卡并行（P1-1）**：勾选 N 张网卡 → N 个工作线程，两种循环方式都真并行、且**发现顺序与
串行一致**：

- **一码扫全网（`passwordOuter`，默认）**：外层仍是密码（并集序号 `k` 严格递增），把「第 k 个
  密码要试的那些 WiFi」分给各卡同时试，一轮跑完再进 k+1。所以第一轮就覆盖全部 WiFi，
  常见弱口令立刻命中。屏障只在同一轮的多个 WiFi 之间，**一轮耗时 = 最慢那张卡**。
- **一网跑全码（`wifiOuter`）**：并行单位是目标，每张卡各领一个 WiFi 跑完（含 pending 重试）
  再领下一个。单目标时利用率最高。

两者都不按候选分片，因此**每目标游标永远只被一个线程推进**（「已处理前缀」语义不变，
不需要进度格式 v3）；统计量、进度落盘、结果文件由 `m_stateMutex`（递归锁）保护。
「首个成功即停」用独立 `m_stopAll` 置位（与 `m_cancel` 区分，不写「已取消」）。
⚠️ 单目标 + 多卡：一码扫全网下该轮只有 1 个任务，退化为一张卡在试（其余卡空等）——目标数少于
网卡数时本就无并行可言；要单目标提速只能按候选分片，那会让游标变成「分片游标」，本期不做。
⚠️ 进度/结果文件**全局只有一份**（`进度.json`、`已猜中.txt`），由一把锁串行化写入。按线程拆
文件是错的：尝试速率被 netsh 连接超时限制在「十几秒一次」，N 卡也就每几秒一次写，锁竞争为零；
拆开反而要在续跑时合并多份游标、处理「同一目标出现在两份文件」的歧义，并把界面上的续跑汇总
改成扫目录。只有写入频率到每秒上千次时拆分才有意义，本功能永远到不了那个量级。

**诊断文件**：每次运行在 `工作目录/在线猜密码/最近一次运行.txt` 写一份 UTF-8（带 BOM）现场记录：
时间、网卡与并行度、目标数/候选数/真实尝试数/已猜中数、结束原因、每目标状态与已试数量
（**不含密码**）。

**其它约定**：日志前缀 `[信息]/[警告]/[错误]`（`Main.qml` 按前缀着色）；猜中即进度 100%；
已猜中记录里的密码在页面上默认打码（`••••••`），点按钮才显示；关闭窗口会取消
in-flight netsh（200ms 切片），不会干等 25s 超时。

### 版本号与更新日志（v0.3 起）

- **版本号唯一真源** = `CMakeLists.txt` 的 `project(WifiCracker VERSION x.y.z)`；经 `WIFICRACKER_VERSION`
  编译宏注入主程序与 `WifiCrackerTest`（各自 `QCoreApplication::setApplicationVersion`），
  QML 侧一律读 `Qt.application.version`。`dev_tools/build-package.ps1` 从同一行解析后
  传给 `makensis /DVERSION=`（`dev_tools/installer.nsi` 不再硬编码版本）。
- `CHANGELOG.md` 是**用户可见的正式发行说明**，同时以资源 `:/CHANGELOG.md` 打进主程序与
  测试程序（两边路径相同）。
- ⚠️ **资源必须注册进每个可执行文件，不能只挂在 `wificracker_lib` 上**：资源初始化靠目标内的
  全局构造函数，静态库里的资源不会自动被链接进 exe（两个可执行文件都读不到）。任何链接
  `wificracker_lib` 且会用 `AppInfo` 的可执行文件都得注册 `:/CHANGELOG.md`。
  另注意 `qt_add_resources` 的三个坑：① `FILES` 只接受**相对当前目录**的路径（绝对路径直接
  报错）；② `ALIAS` 只替换**文件名**、保留源目录层级（`FILES assets/app.ico` + `ALIAS app.ico`
  实际是 `:/assets/app.ico`！想与源目录解耦要用 `BASE`）；③ 两个目标的输出名不能同名
  （Qt 按输出名生成 `qrc_<name>.cpp`，会撞同一条路径）。
- ⚠️ **"代码写的资源路径"与"实际注册的路径"对不上是静默失败**（QIcon 变空、QFile 打不开，
  程序照跑不误）。`tests/test_resources.cpp` 把 `:/app.ico`、`:/CHANGELOG.md` 两条路径钉死，
  改 `qt_add_resources` 后跑一次 `ctest` 即可发现。
- QML 测试里 `Dialog` 的 `contentItem` 是**懒创建**的：未 `open()` 前根本不存在正文，
  测试必须先 `open()` 再查找子项。
- QML 测试里找菜单动作要用 `menuBar.menus[i].contentData`：`MenuBar.data` 里**没有**那些
  `Menu` 子项，而 `QObject.actions()` 在 QML 不可见（`menus[i].actions` 会 Type error）。

---

### 内置 PoCL CPU 后端（hashcat 无原生 CPU 支持）
hashcat 5.0 起**没有原生 CPU 后端**，CPU 必须由一个 OpenCL CPU 运行时提供，否则参数面板勾选
「设备类型=CPU」时 hashcat 枚举不到任何 CPU 设备、直接退出。随安装包分发 **PoCL 7.2**（MIT，
唯一可再分发的 CPU OpenCL）解决，用户无需自行安装任何东西。
- **注册方式（Windows 关键坑）**：Khronos ICD loader 规定，**Windows 上 `OCL_ICD_VENDORS` 与
  `OPENCL_VENDOR_PATH` 只对 Linux/Android 生效**（那是「改环境变量指目录、改目录扫描」的机制），
  Windows 唯一有效变量是 **`OCL_ICD_FILENAMES`**，值为**显式 DLL 路径**（多个用 `;` 分隔）。
  它的语义是**追加** ICD 列表、**枚举排最前、不替换注册表默认机制**——所以系统已装的
  NVIDIA/AMD 驱动照常枚举，PoCL 只是排在前面（实测 `hashcat -I` 同时出现 PoCL CPU + NVIDIA）。
- `HashcatRunner::prepareChildEnvironment`（`src/tools/HashcatRunner.cpp`）在**存在
  `<hashcat 同级>/pocl/bin/pocl.dll`** 时，把它注入 hashcat 子进程的 `OCL_ICD_FILENAMES`；
  否则不注入（行为与从前完全一致）。这也是 CPU 选项能真正生效的唯一开关。
  ⚠️ 该变量语义是「**追加**」，所以父进程已有值时必须 `;` 拼接并把 PoCL 排最前，
  **不能 `insert` 直接覆盖**（否则用户自己配的第三方 ICD 如 Intel 核显凭空消失）。
- **目录布局必须原样保持官方安装器的 `bin`/`share` 结构**（`pocl.dll` 按自身位置解析
  `../share/pocl`）：`tools/pocl/bin/pocl.dll`（+ 同目录依赖 DLL：`zlib`/`zstd`/`libxml2`/
  `iconv`/`charset`/`icu*`）与 `tools/pocl/share/pocl/*`。
  ⚠️ **`share/pocl/include/*.h` 头文件必须随包**——PoCL JIT 编译 hashcat 内核时按该相对路径找
  `pocl_types.h`，缺失会报 `...share/pocl/include/pocl_types.h' file not found` → 内核编译失败。
  顶层 `include/CL/*.h`（OpenCL 开发头）和 `lib/`（`pocl.lib`）运行时用不到，可裁掉。
- **VC++ 运行库必须 app-local 内置**（`third_party/vcredist/`，见该目录 README.md）：
  `pocl.dll` 由 MSVC 编译，导入 `MSVCP140`/`VCRUNTIME140`/`VCRUNTIME140_1`。
  - 🚨 **只有 UCRT（`api-ms-win-crt-*`）是 Win10+ 自带的系统组件**；上面三个来自
    「VC++ 2015-2022 可再发行组件包」，**干净系统上不一定有**（曾在本文件里被错写成
    "Win10+ 自带"，已更正）。
  - 🚨 **缺失时的失败是完全静默的**：`pocl.dll` 加载失败不会让 hashcat 报错，只是 PoCL
    平台从 `hashcat -I` 里消失、只剩 GPU，**一行错误都没有**。复现方式：往
    `pocl/bin/` 放一个内容是垃圾的 `msvcp140.dll`（已实测）。
  - 放 `tools/pocl/bin/` 即可，**不用装 redistributable、不用管理员权限、不动用户 PATH**：
    加载器解析 `pocl.dll` 依赖时**先搜它自身所在目录**，且同目录同名文件会**顶掉**
    System32 那份（同一实验已证明，否则垃圾文件不会导致平台消失）。
  - 依赖闭包经 `llvm-objdump -p` 验证就是这三个（**不含** `concrt140`/
    `msvcp140_atomic_wait`/`msvcp140_codecvt_ids`），`api-ms-win-crt-*` 不要附带。
  - `dev_tools/build-package.ps1` 每次打包把它们从 `third_party/vcredist/` 复制进
    `app/*/tools/pocl/bin/`（robocopy 之前），并在暂存后**自检三个文件都在**，缺则中止打包。
- **CPU 速度参考（本机 i7-8700K 6核12线程 + GTX 1060 实测，2026-09-27）**：
  `hashcat -m 22000` PoCL CPU **14–24 kH/s**、GPU **225 kH/s**（CPU 约为 GPU 的 1/10）。
  CPU 后端主要用于「无可用 GPU / 验证 hashcat 正常」的兜底，不是性能选项。
  首次运行 JIT 编译内核较慢（数十秒），之后走 PoCL 缓存。
  - ⚠️ **别再拿「1 H/s」当 CPU 速度基准**：那是用 1 词字典测出来的假数字
    （`hashcat` 用极小 keyspace 报的 Speed 毫无意义）。真实吞吐看上面的 kH/s。

### ⚠️ PoCL 只用 4 个核心 / 30% CPU 的原因与「CPU 负载」参数（2026-09-27）

PoCL 默认 `POCL_CPU_MAX_CU_COUNT=4`（**与 CPU 核数无关，恒为 4**），而 hashcat 的 CPU
后端只发 1 个内核（状态行 `Thr:1` 恒不变），于是 4 个 CU 恰好等于 4 个工作线程并行 →
6 核 12 线程的机器上只用到约 30% CPU、任务管理器看着像"只用了一半机器"。

实测（`-m 22000`，其余参数相同）：

| 配置 | 速度 | 占用 |
|------|------|------|
| PoCL 默认（4 CU） | 13.8 kH/s | 3.6 核 / 30% |
| `POCL_CPU_MAX_CU_COUNT=6`（物理核） | 18.6 kH/s | 5.3 核 / 44% |
| `POCL_CPU_MAX_CU_COUNT=12`（逻辑核） | **23.5 kH/s** | ~10 核 / 82% |
| NVIDIA GPU | 225 kH/s | — |

- 结论：**主旋钮是 `POCL_CPU_MAX_CU_COUNT`**（1.7x，远大于其它）。
  ⚠️ 但**别把 `-w` 当成 GPU 专属**：它是 hashcat 的内核启动档位，对**所有**被选中的
  OpenCL/CUDA 设备都生效，PoCL CPU 也不例外 —— 实测 CPU 设备上的
  `Accel` 随档位变化（1/2/3/4 → 67/100/790/1024），吞吐 21.0 → 23.7 kH/s（**+13%**）。
  `3` 与 `4` 之间几乎无差（23.6 vs 23.7），`POCL_MAX_PTHREAD_COUNT` 完全无效果。
  逻辑核数比物理核数快（PBKDF2 仍能填满执行单元）。
- 参数面板新增 **「CPU 线程数」**（`HashcatConfig::poclCpuMaxCu`，键 `poclCpuMaxCu`；用户把标签
  从「CPU 负载」改名为「CPU 线程数」，代码里的 `poclCpuMaxCu` 保持不变）：
  **`0` = 自动（用满全部逻辑核心线程，默认）**/`>0` = 固定 CU 数。
  由 `HashcatRunner::resolvePoclCpuMaxCu` 解析后注入子进程环境；
  **设备类型不含 CPU（`-D 2`）时不注入**（PoCL 压根不会被加载），面板同时把该微调框置灰。
  历史遗留的 `-1` 一律按"自动"处理，旧 `app_config.json` 无需迁移。
- ⚠️ **这一项是手动输入的 `ModernSpinBox`，不是下拉框**（写过一版档位下拉
  `[-1,2,4,6,8,12,16,0]`，两个毛病：32 线程机器上手动选不到 20/24 以上，
  而 4 线程机器上却冒出 6/8/12/16 这些**超过核心数**的档位）。改成动态生成阶梯也不理想，
  用户要的就是能随便填。微调框 `from: 0`、`to: 1024`（刻意不设成逻辑核心数：
  超额值是合法的压测用法，且 C++ 侧对任意正值原样透传）。
  用 `onValueChanged` 回写而**不是** `onValueModified`——后者只由用户交互触发，
  程序化改 value（外部改配置、「恢复默认」）就回写不去了。
- 面板里两项**相邻**（`设备类型 → 工作负载 → CPU 线程数`）：`工作负载` 是 hashcat
  命令行参数、对 GPU/CPU 都生效，`CPU 线程数` 只走 PoCL 环境变量、只对 CPU 后端生效，
  提示文案必须说清这个区别，否则用户会以为二者二选一。
  ⚠️ 更新日志是**用户可见**文案（`:/CHANGELOG.md`，由「帮助 → 更新日志」渲染），
  **不要在里面写 PoCL / CU / Accel 这类内部实现名**（基准细节留在本文档里），
  标签名也要与面板一致（已从「CPU 负载」改名「CPU 线程数」）。
- ⚠️ **`SpinBox` 不是 `TextField`/`ComboBox`**：没有 `color`/`selectionColor`/
  `selectedTextColor`/`indicator` 这些属性，赋到不存在的属性是**硬编译错误**，整个类型
  变成 `Type ModernSpinBox unavailable`（表现为该组件所在文件加载失败，一挂就是 20 个
  QML 测试全红，**不是**某一个用例失败，很容易误判成别的问题）。Qt 6.11 也没有
  `TextField.onTextColor` 这类 attached property（实测 `Qt6QuickControls2.dll` 里没有）。
  唯一能给数字上色的办法是**自己覆写 `contentItem`**（模板里它就是 `TextInput`，
  绑 `control.displayText`），参考 `qml/QtQuick/Controls/Basic/SpinBox.qml`；
  箭头分别覆写 `up.indicator` / `down.indicator`。
  ⚠️ **画 chevron 千万别写"两根整宽条各转 ±45°"**——那两条会在中心交叉成 ✕ 而不是箭头
  （已踩过一次）。要照 `ModernCombo` 的几何：条长只取 `0.62w`、第二根横向错开 `0.38w`，
  让两条的**端点**相交成顶点；上箭头再用 `rotation: 180` 翻指向下的版本，比算两套坐标可靠。
  ⚠️ **光靠肉眼验不了 UI 就把像素画成 ASCII**：无头环境下 `grabToImage()` 存 PNG，
  用 .NET `System.Drawing` 读像素、按亮度/与背景色差打印 `#`/`+`/空格即可看出形状
  （本机解析出的是**浅色**主题，`textPrimary=#1C1B1F` 亮度只有 27，用固定亮度阈值会漏掉文字）。
  排查手段：`qmllint --bare -I C:\Qt\6.11.2\llvm-mingw_64\qml <file>`（少给 `-I` 会报
  一堆"import 失败"的假警告，掩盖真正的 `missing-property`）。
- 回归测试：`tests/test_hashcat_run.cpp::testResolvePoclCpuMaxCu`（三条规则：不含 CPU 不注入、
  0 与 -1 都 = 逻辑核心数且绝不为 0、正值原样透传）+ `tst_QmlComponents.qml::test_poclCpuCuSpinUpdatesConfig`。
- 测试：`tests/test_hashcat_run.cpp::testCpuBackend` 用 `-D 1` 强制只跑 CPU，验证 PoCL 设备
  被枚举 + 官方 example hash 被破解；未部署 `tools/pocl` 时 QSKIP。
- 下载：官方 GitHub 直连被限速，可用镜像
  `https://gh.llkk.cc/https://github.com/pocl/pocl/releases/download/v7.2/PoCL-7.2.0-win64.exe`
  （官方包只做 GPG 签名、无微软签名，SmartScreen 会提示，**免安装运行不需执行它**，
  按 bin/share 结构解压即可）。

### ⚠️ hc22000 记录解析的形态陷阱（2026-09-27 修）

hashcat 22000 模块**只接受**两种形态（`hashcat --example-hashes -m 22000` 自证）：

| 形态 | 字段数 | 例 |
|------|--------|-----|
| 纯 PMKID（type 01） | **9**（末三段 nonce/eapol/msgpair **全空**） | `WPA*01*<pmkid>*<ap>*<sta>*<essid>***` |
| 握手（type 02） | 9（全填） | `WPA*02*<mic>*<ap>*<sta>*<essid>*<nonce>*<eapol>*<01>` |

- 9 段是 `splitStar` 保留空字段切出来的：`WPA*01*x*y*z*w***` = 9 段（不是 6 段）。
  自造「9 段但 msgpair 填值」的形态（`*<mic>*00*<nonce>*00`）**两边都不认**：hashcat 报
  `Token length exception`，app 旧版 `parse` 虽过但整包被 hashcat 拒。
- `Hc22000Record::parse` 原先要求 `parts[8]`（msgpair）非空 → **纯 PMKID 规范行被整条丢弃**，
  合并出 **0 字节** hc22000，hashcat 直接 `hashfile is empty or corrupt`，一个都跑不了。
  已修：type 01 允许空 msgpair（按 0），type 02 仍强制要求（`testEapolStillRequiresMessagePair` 钉住）。
- 教训：合成测试记录**必须照抄 `hashcat --example-hashes -m 22000` 的真实形态**，
  且断言前先手工跑一次 CLI 确认 hashcat 真的能破，否则「0 字节 / Token length exception」
  这类失败要靠翻管线日志才看得见（`PipelineRunner` 写合并文件→`[信息] 已写入 … (0 字节)` 是明确信号）。

## 🗂 已破解文件格式（v0.2 设计决策 2026-09-22）

> 应用 WifiTools 的历史累计破解记录（文件：`跑过的/cracked.txt`，替代旧 `跑过的/cracked.hc22000`）。
>
> 不再支持旧 `cracked.hc22000`（9 字段无密码）向 `cracked.txt` 的一次性启动迁移；
> 仅 `RanApListModel` 双格式 reload 仍可显示旧 9 字段记录。

**行格式（与 hashcat `-o` password.txt 完全一致，5 个冒号字段）：**
```
<field1>:<apmac12hex>:<stamac12hex>:<essid>:<password>
```
- `field1` = hc22000 记录中的 PMKID/MIC（密码学证据字段，逐字符一致；**不是 hashcat 行 ID**）。
- `apmac`/`stamac` = 小写无分隔 12 位 hex。
- `essid` = 可打印 ASCII **且不含 ':'** 才写文本，否则写 `$HEX[<hex>]`（镜像 hashcat 惯例，非 ASCII 或含分隔符一律 `$HEX`）。第 4 字段由此保证不含 ':'，解析无歧义；密码可取第 4 个冒号后的整段（密码自身可含 ':'）。
- 去重键 = `(apmac + '\x1F' + essidText)`（与 `RanApExcluder::apKey` 一致）。

**为什么（实测结论 2026-09-22）：**
- hashcat 7.1.2 `-o`（password.txt）**追加不覆盖**：换字典重跑保留旧行，同 hash 再破解产生重复行 ⇒ 并入必须按 key 去重。
- 每个密码行 field1 与 hc22000 记录的 mic/pmkid 逐字符一致，可直接定位记录（不用 hashcat in[0] 计数）。
- potfile 首字段 = PMK（PBKDF2 的 64 hex），**不含 MAC**，无法直接定位 ⇒ potfile 只能经**加密学匹配**（`PotfileExporter::match`）回「已跑过」列表定位记录。
- hashcat stdout 破解行的 ASCII 输出被 `[s]tatus` 菜单重绘刷屏、不可靠 ⇒ 实时追加靠**轮询 outfile**，收尾再用 potfile 兜底归并。

**输入来源（两种）：**
1. `password.txt`（hashcat `-o`）→ 5 字段直解析，按 key 去重后追加。
2. potfile → 读「已跑过」记录（`AppConfig.historyFile`）= `Hc22000Parser` 全量记录，`PotfileExporter::match` 定位 → 构造成 5 字段行追加。任意时刻可读。
- **拒绝**向已破解列表拖入 `.hc22000`（9 字段无密码，不再支持）。
- 已跑过列表（`ran.hc22000`）**保持 hc22000 9 字段格式不变**，仅读接口复用。

**持久化：**
- `PipelineRunner` 收尾/cancel 时把本次破解结果以 5 字段格式**合并附加**到 `跑过的/cracked.txt`（按 key 去重；同轮立即追加=True 时每发现一个即轮询 outfile 归并）。
- `AppConfig::deriveChildPaths`：`crackedFile = 跑过的/cracked.txt`（原 cracked.hc22000 变更）。
- WIFI 列表绿标过滤键不变 `(apmac+essidText)`；`applyCrackedInfos` 禁止空密码覆盖已破解项。

---

## 🔗 源脚本映射

| 源脚本 (hashcat-7.1.2) | 对应 C++ 模块 |
|------------------------|---------------|
| `00-hashcat_run_7.1.2.ps1` | `PipelineRunner` + `DictionaryLoader` + `HashcatRunner` + `WifiListModel` |
| `scripts/Convert-And-Merge.ps1` | `PcapConverter` + `HashMerger` + `HandshakeQuality` + `WifiListModel` |
| `scripts/Exclude-RanAP.ps1` | `RanApExcluder` |
| `scripts/Export-CrackedToRanAP.ps1` | `PotfileExporter` + `PotfileParser` + `CryptoUtils` |
| `scripts/extract_essid.ps1` | `EssidDecoder` + `WifiListModel` |

---

## 📋 开发进度

- [x] 需求分析（脚本功能总结）
- [x] 模块设计文档 (`.agents/DESIGN.md`)
- [x] UI 设计文档 (`.agents/UI-DESIGN.md`)
- [x] Phase 1: 基础层（CryptoUtils, Hc22000Record, EssidDecoder, HandshakeQuality）
- [x] Phase 2: 解析/合并层（Hc22000Parser, PotfileParser, HashMerger, DictionaryLoader）
- [x] Phase 3: 过滤/导出层（RanApExcluder, PotfileExporter）
- [x] Phase 4: 外部工具层（PcapConverter, HashcatRunner）
- [x] Phase 5: 编排 + 配置（AppConfig, PipelineRunner 后台线程 + 信号）
- [x] Phase 6: UI 模型层 + QML 界面（src/ui/ 5 个模型 + Main.qml）
- [x] Phase 7: 单元测试（37 个 C++ 测试文件 + 2 个 QML，ctest 全绿）
- [x] Phase 8: 代码审查修复（`.agents/REVIEW-2026-09-26.md`：P0 全部、P1 全部、关键 P2/M 项）
- [x] v0.3: 正式发行说明（`CHANGELOG.md`）+「帮助 → 更新日志」对话框 + 版本号统一（CMake 唯一真源）
- [x] 字典去重工具（2026-10-03，见 `.agents/PLAN-DICT-DEDUP-2026-10-03.md`）
- [x] 字典工具 Phase2（2026-10-05，去重保序重构 + 过滤/合并/拆分，见 `.agents/PLAN-DICT-TOOLS-PHASE2-2026-10-05.md`）
- [x] 在线猜密码修补（2026-10-19，见 `.agents/COMPARE-ONLINE-GUESS-2026-10-19.md`：临时 profile 唯一名 / 三态判定 / 进度 v2 / 已猜中独立文件）
- [x] 在线猜密码多网卡并行 + 诊断文件（2026-10-19：一码扫全网按密码轮并行 / 一网跑全码按目标并行、最近一次运行.txt、串行路径零改动）
- [x] v0.5: 跑包大表格重构、定时休息与完成后电源管理、字典工具箱、握手包工具箱、在线猜密码重构与多网卡并行（2026-10-26）

---

## 🛠 开发环境

| 组件 | 版本/路径 |
|------|----------|
| Qt | 6.11.2 (`C:\Qt\6.11.2`) |
| MinGW | g++ 13.1.0 (`C:\Qt\Tools\mingw1310_64`) |
| Clang | LLVM-MinGW 22.1.7 (`C:\Qt\Tools\llvm-mingw2217_64`) |
| Ninja | 1.12.1 (`C:\Qt\Tools\Ninja`) |
| CMake | 4.4.3 (系统) |
| C++ 标准 | C++23 |

> ⚠️ 注意：Qt toolchain 文件中的编译器路径是占位符，必须在 `CMakePresets.json` 中显式指定 `CMAKE_CXX_COMPILER`。

## ✍️ 编码约定

- 能用 **C++23 新特性**（`std::optional`、`std::expected`、`std::ranges`、CTAD、`std::string_view`、模块化等）和 **Qt 6 新特性**（`qobject_cast`/`QVariantMap` 便捷 API、`QML_ELEMENT`、`required property`、作用域枚举信号槽、`QtQuick.Layouts` 等）更简单地实现时，**优先使用新特性**。
- 不因兼容旧编译器/旧 Qt 版本而写繁琐的旧写法；本项目不要求降级兼容。
- 添加新特性前先确认该特性在当前工具链（MinGW 13 / Clang 22）与 Qt 6.11.2 中可用。
- ⚠️ `FlexLayout` 在 Qt 6.11 只有 private 头、未导出为 QML 类型，**不可用**（需 "固定格宽 + 自动换行" 用 `Flow` + 固定 `Layout.preferredWidth` 实现）。
- **优先使用 QML 原生声明式绑定（Declarative Property Binding）**：
  - 属性联动（例如窗口尺寸随缩放比例变化 `width: Math.round(1200 * themeManager.uiScale)`、坐标对齐、动态显隐、自适应布局等），**必须优先使用 QML 响应式属性绑定表达式**；
  - **严禁舍本逐末编写过程式命令代码**（如手动维护 resize 函数、事件监听器、标志位防重入、手动计算后过程式赋值等）；
  - 充分发挥 QML 响应式数据流天然高效、无状态泄漏、代码极简明了的优势。