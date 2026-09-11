# WifiTools — 项目主文档

> WiFi 握手包批量破解工具（hashcat 前端），基于 Qt 6.11 + C++23 + QML。
> 从 `hashcat-7.1.2` 目录下的 PowerShell 脚本链移植而来。

---

## 📚 文档索引

| 文档 | 路径 | 内容 |
|------|------|------|
| **模块设计文档** | [doc/DESIGN.md](doc/DESIGN.md) | C++23 模块架构、15+ 个模块的接口设计、依赖关系、数据流、异步执行模型、开发顺序 |
| **UI 设计文档** | [doc/UI-DESIGN.md](doc/UI-DESIGN.md) | QML 界面布局、握手包/字典管理、参数面板、日志面板、状态机 |

---

## 🏗 项目结构

```
WifiTools/
├── CMakeLists.txt          # CMake 构建配置
├── CMakePresets.json       # 构建预设 (mingw/clang × debug/release)
├── main.cpp                # 程序入口
├── Main.qml                # 主界面
├── AGENTS.md               # 本文档
├── assets/                 # 应用图标 (app.ico, app.rc)
├── doc/
│   ├── DESIGN.md           # C++23 模块设计文档
│   └── UI-DESIGN.md        # UI 设计文档
├── config/                 # 运行时配置 (app_config.json；默认工作目录写入 我的文档/WifiTools)
├── tools/                  # 外部工具 (hashcat.exe, hcxpcapngtool.exe)
├── dist/                   # 打包发布 (installer.nsi, staging/, *.setup.exe)
├── dev_tools/              # 开发辅助脚本 (build-package.ps1 一键打包)
├── （默认工作目录 = 我的文档/WifiTools，运行时创建：转换/、输出/、跑过/、字典列表.txt）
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
│   ├── tools/              # 外部工具封装 (hcxpcapngtool, hashcat)
│   ├── pipeline/           # 流程编排 (PipelineRunner, 后台线程)
│   └── ui/                 # QML 数据模型 (5 个 QAbstractListModel/QObject)
└── tests/                  # 所有测试用例统一放在此文件夹 (15 个测试文件)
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
# 已验证可用（mingw debug，16/16 CTest）
& "C:\Program Files\CMake\bin\cmake.exe" -E env `
  "PATH=C:\Qt\Tools\mingw1310_64\bin;C:\Qt\6.11.2\mingw_64\bin;$env:PATH;C:\Program Files\CMake\bin" `
  "QT_PLUGIN_PATH=C:\Qt\6.11.2\mingw_64\plugins" `
  "X:\Code\WifiTools\app\mingw\debug\WifiToolsTest.exe" `
  -platform offscreen -o "C:\Users\WY\AppData\Local\Temp\opencode\report.txt,txt" *> $null

# 然后读报告
Select-String -Path "...\report.txt" -Pattern "FAIL!|Totals:.*passed|Finished testing"
```

要点：
- PATH **编译器 bin 目录在前、Qt bin 在后**（Qt 自带 libc++ 与 LLVM-MinGW 版本不匹配，顺序反了会 0xC0000139）。
- `QT_PLUGIN_PATH` 指向 `C:\Qt\6.11.2\mingw_64\plugins`，漏了报"找不到 Qt 平台插件"。但 `app\mingw\debug\` 已 windeployqt 部署齐全，只跑打包掉的所有 QML 测试、没设变量也常能过。
- **QML 测试从源码目录 `tests/tst_QmlComponents.qml` 运行时加载，改它不用重新编译**——直接重跑 exe 即可。
- 报告文件是唯一可信输出；qt 平台插件 / 崩溃类问题优先看 `-1073741515`/`-1073740286` 这类非 0 退出码。
- QML 测试里 `findByName` 不能穿透 ListView 的虚代理（delegate），必须用 `list.itemAtIndex(i)` 先取到 delegate 再在其中查找子项；且查找要在 `waitUntil` 轮询 *内部* 每次重新求值，不能先算好再轮询。

---

## 📦 打包发布（Clang Release → NSIS 安装器）

**打包偏好（用户约定，勿改动）：**
1. 只打包 **Clang Release**（`build/clang-release` → `app/clang/release`），不打包 mingw 版本；测试 exe（`test_*.exe`、`WifiToolsTest.exe`）一律不打包。
2. 安装器用 **NSIS**（`C:\Program Files (x86)\NSIS\makensis.exe`；脚本 `dist/installer.nsi`）。脚本必须 **UTF-8 带 BOM**，否则 makensis 按 GBK 解析中文报 "Bad text encoding"。安装位置 `$LOCALAPPDATA\Programs\WifiTools`（免管理员）。
3. **打包内容**：应用本体（WifiTools.exe + windeployqt 产物 + clang 运行时 DLL libc++/libunwind/libwinpthread）+ `tools/` 全部外部工具（hashcat、MSYS2/hcxtools）+ 图标。
4. **不要打包**：`config/`（含本机路径/字典信息）、`test_*.exe`、`WifiToolsTest.exe`、`使用说明/`（示例抓包数据目录）。NSIS 从暂存目录 `dist/staging/WifiTools` 打 `/r`，所以暂存时就要排除干净。
5. exe 必须 **GUI 子系统（无控制台黑窗口）**：CMakeLists 已设 `WIN32_EXECUTABLE TRUE`；用 `llvm-objdump -p <exe> | Select-String Subsystem` 验证应为 `Windows GUI`。
6. 图标三处齐全：exe PE 资源（`assets/app.rc`，windres 需 `-IX:/.../assets` 才能找到 ico）、窗口（`main.cpp` `setWindowIcon` + `qt_add_resources` 前缀 `/`）、NSIS 安装器/卸载器（`Icon`/`UninstallIcon`）。图标来自 icons8 免费版，需在应用"关于"页署名 `https://icons8.com`。

**重打包流程**（一键脚本，推荐）：
```powershell
# 编译部署 + 暂存清理 + NSIS 打包，一步完成（-SkipBuild 可跳过编译直接用现有 exe）
powershell -ExecutionPolicy Bypass -File X:\Code\WifiTools\dev_tools\build-package.ps1
```
产物：`dist\WifiTools-<version>-clang-release-setup.exe`（约 40 MB）。

**打包注意事项：**
- ⚠️ `dist\installer.nsi` 与 `dev_tools\build-package.ps1` 都含中文，必须 **UTF-8 带 BOM**：
  PowerShell 5.1 无 BOM 的 .ps1 按 GBK 解析会崩；脚本内部会顺带确保 installer.nsi 带 BOM。改完这两个文件后若报中文乱码，先补 BOM。
- ⚠️ **脚本可随意移动，不依赖自身位置**：所有路径从项目根 `WifiTools/` 自动推导（`$PSScriptRoot` 的上级目录），只要放在项目内的任何目录都可运行。
- ⚠️ **输出 exe 被占用时 makensis 报 "Can't open output file"**：若本机有开着的安装程序窗口/正在运行的旧 setup.exe，会锁住 `dist\WifiTools-*-setup.exe`，先关掉再打。
- 暂存目录 `dist/staging/WifiTools` 每次打包前整体重建（robocopy 排除 config、`test_*.exe`、`WifiToolsTest.exe`、`使用说明/`）。
- 工具目录 `app/clang/release/tools` 的 hashcat 已人工精简（仅 Windows 所需：`modules/*.dll`、hashcat.exe、OpenCL、kernels、rules、masks、charsets、layouts、hashcat.hcstat2 等；已删 Linux `.so`/ELF `hashcat.bin`/docs/示例/运行残留）。

---

## 🧩 核心模块一览

| 模块 | 文件 | 职责 |
|------|------|------|
| `CryptoUtils` | `src/crypto/CryptoUtils.h/.cpp` | HMAC-SHA1、PRF-512、PMKID、PTK、EAPOL MIC 验证 |
| `Hc22000Record` | `src/model/Hc22000Record.h/.cpp` | hc22000 单条记录模型 |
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
| `PipelineRunner` | `src/pipeline/PipelineRunner.h/.cpp` | 流程编排 (后台线程 + 信号) |
| `HandshakeListModel` | `src/ui/HandshakeListModel.h/.cpp` | 抓包文件列表 (QAbstractListModel) |
| `WifiListModel` | `src/ui/WifiListModel.h/.cpp` | WIFI 列表 + 破解状态 (绿色=已破解) |
| `DictionaryListModel` | `src/ui/DictionaryListModel.h/.cpp` | 字典列表 (QAbstractListModel) |
| `LogListModel` | `src/ui/LogListModel.h/.cpp` | 日志列表 (分级着色) |
| `HashcatConfigModel` | `src/ui/HashcatConfigModel.h/.cpp` | 参数面板绑定 (QObject) |
| `RanApListModel` | `src/ui/RanApListModel.h/.cpp` | 跑过/已破解文件列表 (QAbstractListModel，追加去重) |
| `CrackedListParser` | `src/parser/CrackedListParser.h/.cpp` | 已破解清单 5 字段格式解析/序列化（含 $HEX ESSID） |

---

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
- [x] 模块设计文档 (`doc/DESIGN.md`)
- [x] UI 设计文档 (`doc/UI-DESIGN.md`)
- [x] Phase 1: 基础层（CryptoUtils, Hc22000Record, EssidDecoder, HandshakeQuality）
- [x] Phase 2: 解析/合并层（Hc22000Parser, PotfileParser, HashMerger, DictionaryLoader）
- [x] Phase 3: 过滤/导出层（RanApExcluder, PotfileExporter）
- [x] Phase 4: 外部工具层（PcapConverter, HashcatRunner）
- [x] Phase 5: 编排 + 配置（AppConfig, PipelineRunner 后台线程 + 信号）
- [x] Phase 6: UI 模型层 + QML 界面（src/ui/ 5 个模型 + Main.qml）
- [x] Phase 7: 单元测试（15 个测试文件，16/16 CTest + QML 123/123 通过）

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