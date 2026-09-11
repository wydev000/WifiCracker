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
$staging  = Join-Path $dist 'staging\WifiTools'
$nsi      = Join-Path $dist 'installer.nsi'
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
if (-not (Test-Path -LiteralPath "$appDir\WifiTools.exe")) { throw "未找到 $appDir\WifiTools.exe" }

# --- 2. 暂存（排除 config / 测试 exe / 非 ASCII 使用说明目录） ---
Step "暂存到 $staging"
$exclDir = @(Get-ChildItem -LiteralPath $appDir -Directory | Where-Object { $_.Name -notmatch '^[\x20-\x7E]+$' }).FullName
if (Test-Path -LiteralPath $staging) { Remove-Item -LiteralPath $staging -Recurse -Force }
New-Item -ItemType Directory -Path $staging -Force | Out-Null
$robo = robocopy $appDir $staging /E /XD $exclDir /XF test_*.exe WifiToolsTest.exe /NFL /NDL /NJH /NJS /NP
if ($LASTEXITCODE -ge 8) { throw "robocopy 失败（exit=$LASTEXITCODE）" }
$LASTEXITCODE = 0
Remove-Item -LiteralPath "$staging\config"            -Recurse -Force -EA SilentlyContinue
Remove-Item -LiteralPath "$staging\WifiToolsTest.exe" -Force       -EA SilentlyContinue

# --- 3. 确保 installer.nsi 为 UTF-8 带 BOM（否则 makensis 按 GBK 解析中文报错） ---
Step "检查 installer.nsi 编码"
$text = [IO.File]::ReadAllText($nsi, [Text.Encoding]::UTF8)
if (-not $text.StartsWith([char]0xFEFF)) {
    [IO.File]::WriteAllText($nsi, $text, [Text.UTF8Encoding]::new($true))
    Write-Host "  已补 BOM"
}

# --- 4. NSIS 打包 ---
Step "makensis 打包"
if (-not (Test-Path -LiteralPath $makensis)) { throw "未找到 $makensis（NSIS 未安装）" }
Push-Location $dist
try { & $makensis $nsi; if ($LASTEXITCODE -ne 0) { throw "makensis 失败（exit=$LASTEXITCODE）" } }
finally { Pop-Location }

# --- 5. 完成 ---
$setup = Get-ChildItem -LiteralPath $dist -Filter 'WifiTools-*-setup.exe' | Sort-Object LastWriteTime -Descending | Select-Object -First 1
$stagingMB = [math]::Round((Get-ChildItem -LiteralPath $staging -Recurse -File | Measure-Object Length -Sum).Sum/1MB,1)
Write-Host "`n+--------------------------------------------------------------"
Write-Host "  打包完成: $($setup.FullName)"
Write-Host ("  暂存: {0} MB  →  安装包: {1} MB (LZMA 压缩)" -f $stagingMB, [math]::Round($setup.Length/1MB,1))
Write-Host "  子系统: Windows GUI（无黑窗口）"
Write-Host "+--------------------------------------------------------------" -ForegroundColor Green