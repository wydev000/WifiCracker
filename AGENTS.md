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
├── doc/
│   ├── DESIGN.md           # C++23 模块设计文档
│   └── UI-DESIGN.md        # UI 设计文档
├── config/                 # 运行时配置 (hashcat_config.json, app_config.json)
├── tools/                  # 外部工具 (hashcat.exe, hcxpcapngtool.exe)
├── 握手包/                 # 默认工作目录 (输入包, 跑过的/, HB.hc22000, password.txt)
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
└── tests/                  # 所有测试用例统一放在此文件夹 (10 个测试文件)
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

### 运行

```powershell
# 运行前设置 PATH
$env:PATH = "C:\Qt\6.11.2\mingw_64\bin;C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\Ninja;" + $env:PATH
.\app\mingw\debug\wifitools.exe
```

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
- [ ] Phase 1: 基础层（CryptoUtils, Hc22000Record, EssidDecoder, HandshakeQuality）
- [ ] Phase 2: 解析/合并层（Hc22000Parser, PotfileParser, HashMerger, DictionaryLoader）
- [ ] Phase 3: 过滤/导出层（RanApExcluder, PotfileExporter）
- [ ] Phase 4: 外部工具层（PcapConverter, HashcatRunner）
- [ ] Phase 5: 编排 + 配置（AppConfig, PipelineRunner 后台线程 + 信号）
- [ ] Phase 6: UI 模型层 + QML 界面（src/ui/ 5 个模型 + Main.qml）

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