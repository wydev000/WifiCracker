<#
.SYNOPSIS
    一键打包：Clang Release 编译/部署 → 暂存清理 → NSIS 安装包
.DESCRIPTION
    不依赖脚本位置，所有路径从项目根 (WifiTools/) 自动推导。
    用法：powershell -ExecutionPolicy Bypass -File dev_tools\build-package.ps1 [-SkipBuild]
.PARAMETER SkipBuild
    跳过 ninja deploy，直接用 app\clang\release 现有产物打包（适合只改工具/配置后的纯打包）。
#>
[CmdletBinding()]
param(
    [switch]$SkipBuild
)
$ErrorActionPreference = 'Stop'

# ---- 路径推导（不依赖脚本位置） ----
$root     = Split-Path -Parent $PSScriptRoot   # dev_tools/.. = 项目根
$dist     = Join-Path $root 'dist'
$appDir   = Join-Path $root 'app\clang\release'
$staging  = Join-Path $dist 'staging\WifiCracker'
$nsi      = Join-Path $root 'dev_tools\installer.nsi'   # 源文件与本脚本同放（dist/ 已被 .gitignore 忽略）
$appIcon  = Join-Path $root 'assets\app.ico'
$makensis = 'C:\Program Files (x86)\NSIS\makensis.exe'
$ninja    = 'C:\Qt\Tools\Ninja\ninja.exe'
$buildDir = Join-Path $root 'build\clang-release'

function Step([string]$msg) { Write-Host "`n==> $msg" -ForegroundColor Cyan }

# --- 1. 编译 + 部署（windeployqt + clang 运行时 DLL） ---
if (-not $SkipBuild) {
    Step "ninja deploy (clang release)"
    $oldPath = $env:PATH
    $env:PATH = "C:\Qt\Tools\Ninja;C:\Qt\Tools\llvm-mingw2217_64\bin;C:\Qt\6.11.2\llvm-mingw_64\bin;" + $env:PATH
    & $ninja -C $buildDir deploy
    if ($LASTEXITCODE -ne 0) { throw "ninja deploy 失败（exit=$LASTEXITCODE）" }
    $env:PATH = $oldPath
} else {
    Step "跳过编译（-SkipBuild）"
}
if (-not (Test-Path -LiteralPath "$appDir\WifiCracker.exe")) { throw "未找到 $appDir\WifiCracker.exe" }

# --- 2. 暂存（排除 config / 测试 exe / 非 ASCII 使用说明目录） ---
Step "暂存到 $staging"
$exclDir = @(Get-ChildItem -LiteralPath $appDir -Directory | Where-Object { $_.Name -notmatch '^[\x20-\x7E]+$' }).FullName

# ---- 排除清单（安全网：app 目录被重新填充时也不会流进包里）----
# 一、非 Windows 死重：Windows 版 hashcat 只加载 .dll，.so 永远读不到。
#     实测 589 个 .so = 175.4 MB，占 tools/ 的 43%。hashcat.bin 同为 ELF。
#     ⚠️ 绝不要按"没被代码引用"来删 Windows 二进制：hcxtools 里 10 个 exe 只有
#        hcxpcapngtool 被调用，但其余 9 个是官方 Windows 工具，保留。
# 二、运行时状态/日志：hashcat.restore 是**明文**含完整命令行 + 本机绝对路径
#     （用户名/盘符/目录结构），装到别人机器上等于泄露打包机信息。
#     dictstat2 的条目键是路径哈希，换机器必然全失效 = 死条目。
# 三、仅本地开发/测试用：Qt6Test + Qt6QuickTest + qml/QtTest + qmltooling +
#     qml/QtQuick/tooling（QML 调试器/性能分析器），发布版用不到。
#     保留在 app 目录里，本地跑 ctest / QML 调试不受影响。
# ⚠️ hashcat.hcstat2 务必保留：官方发行包自带的空框架（各副本时间戳一致），排掉可能影响后端初始化。
# ⚠️ 运行期 hashcat 仍会往安装目录写 dictstat2/potfile/restore/log，那是必须的
#    （cwd 必须是安装目录才能加载 ./OpenCL/，索引也只能落在那里），与打包排除不冲突。
$xfExclude = @(
    'test_*.exe', 'WifiCrackerTest.exe', 'temp_verify.exe'   # 测试产物（temp_verify 不匹配 test_*）
    'Qt6Test.dll', 'Qt6QuickTest.dll'                     # 仅测试 exe 使用
    '*.so'                                               # Linux 共享库，Windows 永不加载
    '*.7z', '*.zip', '*.tar*', '*.tmp*'                  # 外部下载/备份压缩包及临时文件，严禁入包
    'hashcat.bin'                                        # ELF，magic 7f 45 4c 46
    'example*'                                           # 官方示例字典/哈希/脚本
    'hashcat.dictstat2', 'hashcat.restore', 'hashcat.potfile'  # 运行时状态
    'hashcat.pid', 'stdout.pid'                          # 失效 pid
    'hashcat.log', 'show.log', 'left.log'                # 本机日志
)
$xdExclude = @(
    'qmltooling'                                         # QML 调试器
    'qml\QtQuick\tooling'                                # QML 调试器
    'qml\QtTest'                                         # 仅测试使用
    'tools\hashcat\Rust\target\release'                  # Rust Linux 构建产物
)

if (Test-Path -LiteralPath $staging) { Remove-Item -LiteralPath $staging -Recurse -Force }
New-Item -ItemType Directory -Path $staging -Force | Out-Null

# --- 2b. 外部工具与默认资源同步（确保 tools 与 defaults 同步到 app 目录）---
Step "同步外部工具与默认资源到 $appDir"
$cmakeExe = 'C:\Program Files\CMake\bin\cmake.exe'
& $cmakeExe -DSRC_ROOT="$root" -DAPP_BIN_DIR="$appDir" -P "$root\cmake\DeployAssets.cmake"
if ($LASTEXITCODE -ne 0) { throw "DeployAssets 同步失败（exit=$LASTEXITCODE）" }

# VC++ 运行库 app-local 部署到 PoCL 旁（必须在 robocopy 之前）
$vcRedist = Join-Path $root 'third_party\vcredist'
$vcDlls   = @('msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll')
if (-not (Test-Path -LiteralPath $vcRedist)) {
    throw "未找到 $vcRedist（PoCL 依赖的 VC++ 运行库来源，见该目录 README.md）"
}
$poclBin = Join-Path $appDir 'tools\pocl\bin'
if (-not (Test-Path -LiteralPath $poclBin)) {
    throw "未找到 $poclBin"
}
foreach ($dll in $vcDlls) {
    $src = Join-Path $vcRedist $dll
    if (-not (Test-Path -LiteralPath $src)) { throw "third_party\vcredist 缺少 $dll" }
    Copy-Item -LiteralPath $src -Destination $poclBin -Force
}
Write-Host "  VC++ 运行库 → tools\pocl\bin（$($vcDlls.Count) 个 DLL）"

$robo = robocopy $appDir $staging /E /XD $exclDir $xdExclude /XF $xfExclude /NFL /NDL /NJH /NJS /NP
if ($LASTEXITCODE -ge 8) { throw "robocopy 失败（exit=$LASTEXITCODE）" }
$LASTEXITCODE = 0
Remove-Item -LiteralPath "$staging\config"            -Recurse -Force -EA SilentlyContinue
Remove-Item -LiteralPath "$staging\WifiCrackerTest.exe" -Force -EA SilentlyContinue
# 双保险：robocopy /XF 按文件名匹配、/XD 按目录名匹配，漏网的再删一次（发布前自检）
foreach ($junk in $xfExclude) {
    Remove-Item -Path "$staging\*\hashcat\$junk", "$staging\tools\hashcat\$junk", "$staging\$junk" -Force -EA SilentlyContinue
}
foreach ($junk in @('qmltooling', 'qml\QtQuick\tooling', 'qml\QtTest', 'tools\hashcat\Rust\target\release')) {
    Remove-Item -LiteralPath "$staging\$junk" -Recurse -Force -EA SilentlyContinue
}
# VC 运行库必须真的进了包：漏了不会报错，只会让"干净机器上的 CPU 后端"静默消失，
# 装到用户机器上要等到对方报"CPU 设备列表是空的"才发现（见 third_party\vcredist\README.md）
foreach ($dll in $vcDlls) {
    if (-not (Test-Path -LiteralPath "$staging\tools\pocl\bin\$dll")) {
        throw "暂存目录缺少 tools\pocl\bin\$dll —— 干净系统上 PoCL 会静默加载失败"
    }
}
if (-not (Test-Path -LiteralPath "$staging\defaults\内置常用密码.txt")) {
    throw "暂存目录缺少 defaults\内置常用密码.txt —— 默认字典目录未打包"
}

# --- 3. 确保 installer.nsi 为 UTF-8 带 BOM（否则 makensis 按 GBK 解析中文报错） ---
Step "检查 installer.nsi 编码"
$text = [IO.File]::ReadAllText($nsi, [Text.Encoding]::UTF8)
if (-not $text.StartsWith([char]0xFEFF)) {
    [IO.File]::WriteAllText($nsi, $text, [Text.UTF8Encoding]::new($true))
    Write-Host "  已补 BOM"
}

# --- 4. NSIS 打包 ---
# 版本号从 CMakeLists.txt 的 project(VERSION) 解析（唯一真源，main.cpp/QML 也用它），
# 以 /DVERSION= 传给 makensis。刻意不读构建目录的 CMakeCache：改了 CMakeLists
# 但没重新 configure 时，缓存里的版本是旧的，会静默打出错版本号的安装包。
Step "解析版本号"
$cmakeTxtPath = Join-Path $root 'CMakeLists.txt'
$cmakeTxt = [IO.File]::ReadAllText($cmakeTxtPath, [Text.Encoding]::UTF8)
if ($cmakeTxt -notmatch '(?s)project\s*\([^)]*?\bVERSION\s+([0-9]+(?:\.[0-9]+)*)') {
    throw "无法从 $cmakeTxtPath 解析 project(VERSION)"
}
$version = $Matches[1]

# 规范化 4 段版本号供 NSIS VIProductVersion 使用（必须严格为 X.X.X.X 格式）
$parts = [System.Collections.Generic.List[string]]$version.Split('.')
while ($parts.Count -lt 4) { $parts.Add('0') }
$viVersion = ($parts[0..3]) -join '.'
Write-Host "  版本: $version (VIProductVersion: $viVersion)"

# 产物路径先算出来：下面以绝对路径传给 makensis（/DOUTFILE= /DSTAGING= /DAPPICON=），
# 免得依赖 makensis 的当前目录——installer.nsi 已从 dist/ 挪到 dev_tools/，
# 相对路径会解析到不同地方去。
$setup = Join-Path $dist "WifiCracker-v$version-clang-release-setup.exe"

Step "makensis 打包"
if (-not (Test-Path -LiteralPath $makensis)) { throw "未找到 $makensis（NSIS 未安装）" }
& $makensis "/DVERSION=$version" "/DVIVERSION=$viVersion" "/DOUTFILE=$setup" "/DSTAGING=$staging" "/DAPPICON=$appIcon" $nsi
if ($LASTEXITCODE -ne 0) { throw "makensis 失败（exit=$LASTEXITCODE）" }

# --- 5. 完成 ---
if (-not (Test-Path -LiteralPath $setup)) { throw "未产出预期的安装包：$setup" }
$stagingMB = [math]::Round((Get-ChildItem -LiteralPath $staging -Recurse -File | Measure-Object Length -Sum).Sum/1MB,1)
$setupMB = [math]::Round((Get-Item -LiteralPath $setup).Length/1MB,1)
Write-Host "`n+--------------------------------------------------------------"
Write-Host "  打包完成: $setup"
Write-Host ("  暂存: {0} MB  →  安装包: {1} MB (LZMA 压缩)" -f $stagingMB, $setupMB)
Write-Host "  子系统: Windows GUI（无黑窗口）"
Write-Host "+--------------------------------------------------------------" -ForegroundColor Green