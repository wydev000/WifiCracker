<#
.SYNOPSIS
    外部工具链管理脚本：打包导出或自动下载部署 tools 到本地开发环境。
.DESCRIPTION
    支持两种模式：
    1. 打包模式（-Pack）：
       将 app\clang\release\tools 打包为 dist\WifiCracker-tools-win64.7z（采用 LZMA2 极限固实压缩，
       自动排除日志、运行缓存与非必要文件），生成的 7z 包用于上传到 GitHub Releases 附件。
    2. 安装/部署模式（默认）：
       从 GitHub Releases 下载最新的 WifiCracker-tools-win64.7z（或使用 -FromFile 传入本地 7z/zip 文件），
       解压部署到 app\clang\release\tools，并自动补齐 VC++ 运行库与自检。
.EXAMPLE
    # 将本地 tools 极限固实压缩打包为 7z（准备上传 GitHub Releases）：
    powershell -ExecutionPolicy Bypass -File dev_tools\setup-tools.ps1 -Pack

    # 在全新机器上一键下载部署（从 GitHub Releases 官方资产库）：
    powershell -ExecutionPolicy Bypass -File dev_tools\setup-tools.ps1

    # 国内网络加速下载部署：
    powershell -ExecutionPolicy Bypass -File dev_tools\setup-tools.ps1 -Mirror

    # 从本地已有 7z 或 zip 文件解压部署：
    powershell -ExecutionPolicy Bypass -File dev_tools\setup-tools.ps1 -FromFile "D:\WifiCracker-tools-win64.7z"
#>

[CmdletBinding()]
param(
    [switch]$Pack,
    [string]$FromFile = '',
    [string]$Url = 'https://github.com/wydev000/WifiCracker/releases/download/tools/WifiCracker-tools-win64.7z',
    [switch]$Mirror,
    [string]$Destination = ''
)

$ErrorActionPreference = 'Stop'

# 确保启用 TLS 1.2 / TLS 1.3 并加载必要的网络程序集（兼容 Windows PowerShell 5.1）
[System.Net.ServicePointManager]::SecurityProtocol = [System.Net.SecurityProtocolType]::Tls12 -bor [System.Net.SecurityProtocolType]::Tls13
try { Add-Type -AssemblyName System.Net.Http -ErrorAction SilentlyContinue } catch {}

# ---- 路径推导（不依赖工作目录） ----
$root       = Split-Path -Parent $PSScriptRoot
$rootTools  = Join-Path $root 'tools'
$appDir     = Join-Path $root 'app\clang\release'
$appTools   = Join-Path $appDir 'tools'
$distDir    = Join-Path $root 'dist'
$defaultArchive = Join-Path $distDir 'WifiCracker-tools-win64.7z'

if ([string]::IsNullOrWhiteSpace($Destination)) {
    # 遵循项目规范：以根目录 tools 作为唯一权威资产源头
    $Destination = $rootTools
}

function Step([string]$msg) {
    Write-Host "`n==> $msg" -ForegroundColor Cyan
}

function Find-7z {
    $cmd = Get-Command '7z' -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $p = 'C:\Program Files\7-Zip\7z.exe'
    if (Test-Path -LiteralPath $p) { return $p }
    return $null
}

# =====================================================================
# 模式一：打包 tools 目录 (-Pack)
# =====================================================================
if ($Pack) {
    $packSource = $Destination
    $packParent = Split-Path -Parent $packSource
    if (-not (Test-Path -LiteralPath $packSource)) {
        if (Test-Path -LiteralPath $appTools) {
            $packSource = $appTools
            $packParent = $appDir
        } else {
            throw "未找到源目录 $packSource，无法打包！"
        }
    }
    Step "检查源目录: $packSource"

    if (-not (Test-Path -LiteralPath $distDir)) {
        New-Item -ItemType Directory -Path $distDir -Force | Out-Null
    }

    if (Test-Path -LiteralPath $defaultArchive) {
        Remove-Item -LiteralPath $defaultArchive -Force
    }

    Step "正在压缩打包 tools 目录到 $defaultArchive ..."
    $sw = [System.Diagnostics.Stopwatch]::StartNew()

    # 排除运行时残留、日志与 Linux 共享库
    $excludes = @(
        '-xr!hashcat.dictstat2',
        '-xr!hashcat.restore',
        '-xr!hashcat.potfile',
        '-xr!hashcat.pid',
        '-xr!stdout.pid',
        '-xr!*.log',
        '-xr!*.so',
        '-xr!hashcat.bin'
    )

    $sevenZip = Find-7z
    if ($sevenZip) {
        Write-Host "使用 7-Zip 进行 LZMA2 极限固实压缩 (-mx=9 -ms=on)..."
        Push-Location $packParent
        try {
            & $sevenZip a -t7z -m0=lzma2 -mx=9 -ms=on $defaultArchive 'tools' $excludes | Out-Null
        } finally {
            Pop-Location
        }
    } else {
        Write-Host "未找到 7z，使用系统内置 tar.exe 打包..."
        $tarCmd = Get-Command 'tar.exe' -ErrorAction SilentlyContinue
        if ($tarCmd) {
            Push-Location $packParent
            try {
                & tar.exe -cf $defaultArchive --exclude='*.so' --exclude='*.log' --exclude='hashcat.dictstat2' --exclude='hashcat.restore' --exclude='hashcat.potfile' tools
            } finally {
                Pop-Location
            }
        } else {
            throw "未找到 7-Zip 或 tar.exe，无法完成压缩打包！"
        }
    }

    $sw.Stop()
    $fileSizeMB = [math]::Round(((Get-Item -LiteralPath $defaultArchive).Length / 1MB), 2)
    Write-Host "打包成功！产物：$defaultArchive ($fileSizeMB MB，耗时 $($sw.Elapsed.TotalSeconds.ToString('0.0')) 秒)" -ForegroundColor Green

    Write-Host "`n【上传指南】" -ForegroundColor Yellow
    Write-Host "1. 打开浏览器访问您的 GitHub 仓库 Releases 页面（https://github.com/wydev000/WifiCracker/releases）"
    Write-Host "2. 建议创建一个固定资产标签（例如 Tag 填 assets，Release 标题填 'WifiCracker Persistent Assets'）"
    Write-Host "3. 在附件区域拖入："
    Write-Host "   $defaultArchive" -ForegroundColor Cyan
    Write-Host "4. 点击 'Publish release' 发布后，所有开发者即可获得永久不变的极速下载直链！"
    exit 0
}

# =====================================================================
# 模式二：下载 / 解压部署 tools (默认)
# =====================================================================
$archiveToExtract = $FromFile
if (-not [string]::IsNullOrWhiteSpace($archiveToExtract)) {
    if (Test-Path -LiteralPath $archiveToExtract) {
        $archiveToExtract = (Resolve-Path -LiteralPath $archiveToExtract).Path
    } else {
        throw "指定的本地压缩包不存在: $archiveToExtract"
    }
}

if ([string]::IsNullOrWhiteSpace($archiveToExtract)) {
    # 构造下载链接
    $downloadUrl = $Url
    if ($Mirror) {
        $downloadUrl = "https://ghproxy.net/" + $downloadUrl
        Write-Host "已启用国内加速镜像源: $downloadUrl" -ForegroundColor Cyan
    }

    $ext = [System.IO.Path]::GetExtension($Url)
    if ([string]::IsNullOrWhiteSpace($ext)) { $ext = '.7z' }
    $tempArchive = Join-Path $env:TEMP ("WifiCracker-tools-win64" + $ext)
    if (Test-Path -LiteralPath $tempArchive) { Remove-Item -LiteralPath $tempArchive -Force }

    Step "正在从 GitHub Releases 下载工具包..."
    Write-Host "下载地址: $downloadUrl"
    Write-Host "保存位置: $tempArchive"

    # 使用带有进度的 WebRequest 下载
    try {
        $hasHttpClient = $false
        try {
            if ([System.Type]::GetType('System.Net.Http.HttpClient, System.Net.Http') -or [System.Type]::GetType('System.Net.Http.HttpClient')) {
                $hasHttpClient = $true
            }
        } catch {}

        if ($hasHttpClient) {
            $client = [System.Net.Http.HttpClient]::new()
            try {
                $response = $client.GetAsync($downloadUrl, [System.Net.Http.HttpCompletionOption]::ResponseHeadersRead).GetAwaiter().GetResult()
                if (-not $response.IsSuccessStatusCode) {
                    throw "下载失败，HTTP 状态码: $($response.StatusCode) ($([int]$response.StatusCode))"
                }
                $totalBytes = $response.Content.Headers.ContentLength
                $stream = $response.Content.ReadAsStreamAsync().GetAwaiter().GetResult()
                $fs = [System.IO.File]::Create($tempArchive)
                $buffer = [byte[]]::new(64 * 1024)
                $readBytes = 0
                $lastReport = [System.DateTime]::Now

                while (($count = $stream.Read($buffer, 0, $buffer.Length)) -gt 0) {
                    $fs.Write($buffer, 0, $count)
                    $readBytes += $count
                    if (([System.DateTime]::Now - $lastReport).TotalMilliseconds -gt 500) {
                        if ($totalBytes -gt 0) {
                            $pct = [math]::Round(($readBytes / $totalBytes) * 100, 1)
                            $mb = [math]::Round($readBytes / 1MB, 1)
                            Write-Progress -Activity "下载 tools 工具包" -Status "$mb MB / $([math]::Round($totalBytes / 1MB, 1)) MB ($pct%)" -PercentComplete $pct
                        }
                        $lastReport = [System.DateTime]::Now
                    }
                }
                Write-Progress -Activity "下载 tools 工具包" -Completed
                $fs.Close()
                $stream.Close()
            } finally {
                $client.Dispose()
            }
        } else {
            Write-Host "使用 WebClient 下载..."
            $wc = New-Object System.Net.WebClient
            $wc.DownloadFile($downloadUrl, $tempArchive)
        }
    } catch {
        if (Test-Path -LiteralPath $tempArchive) {
            Remove-Item -LiteralPath $tempArchive -Force -ErrorAction SilentlyContinue
        }
        Write-Host "`n[ERROR] 下载外部工具包失败！" -ForegroundColor Red
        Write-Host "错误原因: $($_.Exception.Message)" -ForegroundColor DarkRed

        $localArchive = Join-Path $distDir 'WifiCracker-tools-win64.7z'
        if (Test-Path -LiteralPath $localArchive) {
            Write-Host "`n-----------------------------------------------------------" -ForegroundColor Yellow
            Write-Host "[提示] 检测到本地已存在完整的工具压缩包: $localArchive" -ForegroundColor Yellow
            Write-Host "无需从云端下载，您可以直接使用本地包进行解压部署：" -ForegroundColor Yellow
            Write-Host "  powershell -ExecutionPolicy Bypass -File dev_tools\setup-tools.ps1 -FromFile `"$localArchive`"" -ForegroundColor Cyan
            Write-Host "-----------------------------------------------------------`n" -ForegroundColor Yellow
        }

        Write-Host "【排查建议】" -ForegroundColor Yellow
        Write-Host "1. 云端资产未发布：请确认 GitHub 仓库 Releases 中已创建 Tag 为 'tools' 的 Release，并上传了 WifiCracker-tools-win64.7z 附件。"
        Write-Host "2. 仓库私有权限：若仓库为 Private，匿名直链下载会被 GitHub 拦截并返回 404。"
        Write-Host "3. 若要在其他环境使用，请先在已配置好的机器上运行选项 [3] 打包并上传至 GitHub Releases。"
        throw "云端工具包下载失败。"
    }
    $archiveToExtract = $tempArchive
}

Step "检查并准备目标目录: $Destination"
if (-not (Test-Path -LiteralPath $Destination)) {
    New-Item -ItemType Directory -Path $Destination -Force | Out-Null
}

Step "正在解压工具包: $archiveToExtract ..."
$sevenZip = Find-7z
$targetParent = Split-Path -Parent $Destination

if ($sevenZip) {
    Write-Host "使用 7-Zip 解压..."
    & $sevenZip x -y -o"$targetParent" "$archiveToExtract" | Out-Null
} elseif (Get-Command 'tar.exe' -ErrorAction SilentlyContinue) {
    Write-Host "使用系统 tar.exe 解压..."
    & tar.exe -xf "$archiveToExtract" -C "$targetParent"
} elseif ($archiveToExtract.EndsWith('.zip', [System.StringComparison]::OrdinalIgnoreCase)) {
    Write-Host "使用 Expand-Archive 解压..."
    Expand-Archive -LiteralPath $archiveToExtract -DestinationPath $targetParent -Force
} else {
    throw "未找到 7-Zip 或 tar.exe，无法解压 .7z 格式！请安装 7-Zip 或更新 Windows。"
}

# --- 补齐 VC++ 运行库到 tools\pocl\bin ---
Step "检查并补齐 PoCL 所需的 VC++ 运行库..."
$vcRedist = Join-Path $root 'third_party\vcredist'
$vcDlls   = @('msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll')
$poclBin  = Join-Path $Destination 'pocl\bin'

if ((Test-Path -LiteralPath $vcRedist) -and (Test-Path -LiteralPath $poclBin)) {
    foreach ($dll in $vcDlls) {
        $src = Join-Path $vcRedist $dll
        if (Test-Path -LiteralPath $src) {
            Copy-Item -LiteralPath $src -Destination $poclBin -Force
        }
    }
    Write-Host "已同步 VC++ 运行库三件套到 pocl\bin" -ForegroundColor Gray
}

# --- 完整性自检 ---
Step "校验工具链完整性..."
$hashcatExe = Join-Path $Destination 'hashcat\hashcat.exe'
$hcxExe     = Join-Path $Destination 'MSYS2\hcxtools\hcxpcapngtool.exe'
$poclDll    = Join-Path $Destination 'pocl\bin\pocl.dll'

$allOk = $true
foreach ($item in @(
    @{ Name = 'hashcat'; Path = $hashcatExe },
    @{ Name = 'hcxpcapngtool'; Path = $hcxExe },
    @{ Name = 'pocl.dll (CPU OpenCL)'; Path = $poclDll }
)) {
    if (Test-Path -LiteralPath $item.Path) {
        Write-Host "  [OK] $($item.Name)" -ForegroundColor Green
    } else {
        Write-Host "  [MISSING] 未找到 $($item.Name): $($item.Path)" -ForegroundColor Red
        $allOk = $false
    }
}

if ($allOk) {
    # 若 tools 部署在项目根目录，且存在 app\clang\release，自动同步一次
    $deployCmake = Join-Path $root 'cmake\DeployAssets.cmake'
    $cmakeExe    = 'C:\Program Files\CMake\bin\cmake.exe'
    if (($Destination -eq $rootTools) -and (Test-Path -LiteralPath $deployCmake) -and (Test-Path -LiteralPath $appDir)) {
        if (Test-Path -LiteralPath $cmakeExe) {
            Step "自动同步 tools 到应用输出目录: $appDir ..."
            & $cmakeExe -DSRC_ROOT="$root" -DAPP_BIN_DIR="$appDir" -P "$deployCmake" | Out-Null
            Write-Host "已同步最新 tools 到 $appDir" -ForegroundColor Gray
        }
    }
    Write-Host "`n外部工具链已就绪！您可以正常运行或打包 WifiCracker 了。" -ForegroundColor Green
} else {
    throw "工具链校验未通过，部分关键文件缺失，请检查压缩包内容！"
}
