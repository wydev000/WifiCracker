# third_party/vcredist —— Microsoft Visual C++ 运行库（x64）

## 为什么随包分发

随包的 PoCL CPU 后端（`tools/pocl/bin/pocl.dll`）是 MSVC 编译的，PE 导入表依赖：

- `MSVCP140.dll`
- `VCRUNTIME140.dll`
- `VCRUNTIME140_1.dll`
- UCRT `api-ms-win-crt-*` / `ucrtbase.dll`

**只有 UCRT 是 Windows 10+ 自带的系统组件**；上面三个来自「VC++ 2015-2022 可再发行
组件包（vc_redist.x64.exe）」，干净系统上不一定存在（装了 Office / Visual Studio /
大部分 .NET 与 C++ 应用的机器上通常有，但不能指望）。

### 缺失时的失败是**完全静默**的

`pocl.dll` 加载失败不会让 hashcat 报错，只是**PoCL 平台从 `hashcat -I` 里凭空消失**，
只剩 GPU 设备，**没有任何错误信息**。实测复现方式：往 `pocl/bin/` 里放一个内容是垃圾的
`msvcp140.dll`，`hashcat -I` 的 OpenCL 段就只剩 NVIDIA。

所以这不是"日志里能看出问题"的缺失依赖，而是"用户勾了 CPU 但 CPU 设备列表是空的"。

## 依赖闭包已验证完整（`llvm-objdump -p`）

| DLL | 直接导入的 DLL |
|-----|----------------|
| `pocl.dll` | `MSVCP140` / `VCRUNTIME140` / `VCRUNTIME140_1` + `api-ms-win-crt-*` + `zlib`/`zstd`/`libxml2`（PoCL 自带）+ `KERNEL32` 等系统 DLL |
| `msvcp140.dll` | `VCRUNTIME140` / `VCRUNTIME140_1` + `api-ms-win-crt-*` + `KERNEL32` |
| `vcruntime140.dll` | `api-ms-win-crt-*` + `KERNEL32` |
| `vcruntime140_1.dll` | `VCRUNTIME140` + `api-ms-win-crt-*` + `KERNEL32` |

闭包里**没有** `concrt140.dll`、`msvcp140_atomic_wait.dll`、`msvcp140_codecvt_ids.dll`
（新版 redist 里常见的传递依赖），所以这三个文件就够了 —— 少一个会在干净系统上
再次变成"平台静默消失"。新增/升级 DLL 后请重跑一遍这张表。

`api-ms-win-crt-*` 是 Win10 自带的 UCRT API set，**不要**随包附带（附带反而可能
与系统 api-set 转发机制冲突）。

## 放在 tools/pocl/bin/ 就够（不用装 redistributable）

Windows 加载器解析 `pocl.dll` 的依赖时**先搜 `pocl.dll` 自身所在目录**，同一实验已经证明
同目录的同名文件会**顶掉** System32 里的那份（否则放垃圾文件不会导致平台消失）。
因此把三个 DLL 放在 `tools/pocl/bin/`，免安装、免管理员权限、不污染用户 PATH，
也不会覆盖系统已装的新版本（加载器只会用同目录那份，我们的版本 ≥ 任何 Win10 预装版本）。

## 许可

Visual Studio 许可（Microsoft Visual Studio 2015-2022 EULA，"Redistributable
Components" 条款）明确允许把这些 CRT 运行库 DLL **随自建应用一起再分发**，无论
app-local（放在 exe/DLL 同目录）还是随安装包附带。本目录的三个文件即取自官方
可再发行包。

## 版本

| 文件 | 版本 | 大小 |
|------|------|------|
| msvcp140.dll | 14.44.35211.0 | 544.7 KB |
| vcruntime140.dll | 14.44.35211.0 | 121.6 KB |
| vcruntime140_1.dll | 14.44.35211.0 | 48.6 KB |

均为 **x64**（`System32` 下的即 64 位版本；`SysWOW64` 里是 32 位，**不要**用）。

升级方式：装/解包新版 `vc_redist.x64.exe`，或从更新版的
`C:\Windows\System32\` 覆盖同名文件，然后确认版本号已变（`FileVersion`）。
`dev_tools/build-package.ps1` 每次打包都会把本目录的文件复制进
`app/*/tools/pocl/bin/`，并校验暂存目录里确实有这三个文件（缺了就中止打包）。
