# ============================================================
#  OpenSteamTool Continue - 一键安装脚本
# ------------------------------------------------------------
#  用法（在解压后的部署包根目录）：
#    PowerShell 中执行：  powershell -ExecutionPolicy Bypass -File .\install.ps1
#    或右键本文件 → “使用 PowerShell 运行”
#
#  参数：
#    -SteamPath "D:\Steam"   指定 Steam 目录（默认从注册表读取）
#    -Force                  跳过 Steam 版本不匹配的警告，强制安装
#    -NoLua                  不询问是否复制 lua 样例
# ============================================================
param(
    [string]$SteamPath = '',
    [switch]$Force,
    [switch]$NoLua
)

$ErrorActionPreference = 'Stop'
$pkgDir = $PSScriptRoot

function Write-Step([string]$text) { Write-Host "[*] $text" -ForegroundColor Cyan }
function Write-Ok  ([string]$text) { Write-Host "[OK] $text" -ForegroundColor Green }
function Write-Warn([string]$text) { Write-Host "[!] $text" -ForegroundColor Yellow }
function Fail([string]$text) { Write-Host "[X] $text" -ForegroundColor Red; exit 1 }

Write-Host ''
Write-Host '  OpenSteamTool Continue 安装程序  ' -ForegroundColor Cyan
Write-Host '  ================================' -ForegroundColor Cyan
Write-Host ''

# ── 1. 定位 Steam ─────────────────────────────────────────────
if (-not $SteamPath) {
    $SteamPath = (Get-ItemProperty 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue).SteamPath
}
if (-not $SteamPath) {
    $SteamPath = (Get-ItemProperty 'HKLM:\SOFTWARE\WOW6432Node\Valve\Steam' -ErrorAction SilentlyContinue).InstallPath
}
if (-not $SteamPath) {
    $SteamPath = Read-Host '未在注册表找到 Steam，请输入 Steam 安装目录（例如 F:\Steam）'
}
$SteamPath = $SteamPath.Trim('"').TrimEnd('\')
if (-not (Test-Path (Join-Path $SteamPath 'steam.exe'))) {
    Fail "目录不对：$SteamPath 下没有 steam.exe"
}
Write-Step "Steam 目录: $SteamPath"

# ── 2. Steam 必须完全退出 ─────────────────────────────────────
if (Get-Process steam -ErrorAction SilentlyContinue) {
    Fail 'Steam 正在运行。请先从托盘完全退出 Steam，然后重新运行本脚本。'
}

# ── 3. Steam 版本检查 ────────────────────────────────────────
# 签名（pattern/ipc）与 Steam 客户端版本一一对应。当前签名适配：
#   client build 1797451042 (2026-12-16)
$expect = @(
    @{ file = 'steamclient64.dll'; sha = 'AB7EDED105E9C88BCD7A45FB34FC52A339AC99142725C53265AE98BF49F4D6B5'; name = 'steamclient' },
    @{ file = 'SteamUI.dll';       sha = 'B14FF6E7B5B28E64C18CBBD71A8E23CDBF0C6CF9FD4B35F5E1CDD792E3C9AF21'; name = 'steamui' }
)

$mismatch = $false
foreach ($e in $expect) {
    $p = Join-Path $SteamPath $e.file
    if (-not (Test-Path $p)) { Write-Warn "找不到 $($e.file)"; $mismatch = $true; continue }
    $h = (Get-FileHash $p -Algorithm SHA256).Hash
    if ($h -eq $e.sha) {
        Write-Ok "$($e.name) 版本匹配 ($($h.Substring(0,12))…)"
    } else {
        $mismatch = $true
        Write-Warn "$($e.name) 版本不匹配：本机 SHA256=$h"
        Write-Warn "本部署包适配的是 build 1797451042 的签名。版本不符时 hook 会失效。"
    }
}
if ($mismatch) {
    Write-Host ''
    Write-Host '  处理方式：' -ForegroundColor Yellow
    Write-Host '   1) 等待项目发布新版本签名（GitHub Releases / Issues）' -ForegroundColor Yellow
    Write-Host '   2) 或把目标电脑的 Steam 更新/回退到相同版本' -ForegroundColor Yellow
    Write-Host ''
    if (-not $Force) {
        $ans = Read-Host '仍要继续安装吗？(y=继续 / N=退出)'
        if ($ans -ne 'y' -and $ans -ne 'Y') { exit 1 }
    }
}

# ── 4. 备份现有 OST 文件 ─────────────────────────────────────
$backupDir = Join-Path $env:LOCALAPPDATA ("OST-Continue\backup-" + (Get-Date -Format 'yyyyMMdd-HHmmss'))
$oldFiles = @('OpenSteamTool.dll', 'dwmapi.dll', 'xinput1_4.dll', 'dwmapi_real.dll', 'opensteamtool.toml')
$needBackup = $false
foreach ($f in $oldFiles) { if (Test-Path (Join-Path $SteamPath $f)) { $needBackup = $true; break } }
if ($needBackup) {
    New-Item $backupDir -ItemType Directory -Force | Out-Null
    foreach ($f in $oldFiles) {
        $src = Join-Path $SteamPath $f
        if (Test-Path $src) { Copy-Item $src (Join-Path $backupDir $f) -Force }
    }
    Write-Step "已备份旧文件到 $backupDir"
}

# ── 5. 拷贝 OST 主文件 ───────────────────────────────────────
$steamSrc = Join-Path $pkgDir 'Steam'
if (-not (Test-Path $steamSrc)) { Fail "部署包不完整：缺少 $steamSrc" }

$copyFiles = @('OpenSteamTool.dll', 'dwmapi.dll', 'xinput1_4.dll', 'opensteamtool.toml')
foreach ($f in $copyFiles) {
    $src = Join-Path $steamSrc $f
    if (-not (Test-Path $src)) { Fail "部署包不完整：缺少 $src" }
    Copy-Item $src (Join-Path $SteamPath $f) -Force
}
Write-Ok '已复制 OpenSteamTool.dll / dwmapi.dll / xinput1_4.dll / opensteamtool.toml'

# opensteamtool 目录（pattern + ipc）
$tgtOstDir = Join-Path $SteamPath 'opensteamtool'
New-Item $tgtOstDir -ItemType Directory -Force | Out-Null
Copy-Item (Join-Path $steamSrc 'opensteamtool\*') $tgtOstDir -Recurse -Force
Write-Ok "已复制 opensteamtool\（签名与 IPC 元数据）→ $tgtOstDir"

# ── 6. 生成 dwmapi_real.dll（从系统目录拷贝，避免分发系统 DLL）──
# dwmapi.dll 代理把导出转发到 DWMAPI_REAL.*，后者是 System32\dwmapi.dll 的
# 一个 64 位副本。build 1797451042 起 SteamUI 会静态导入 dwmapi，必须这样做
# 才能避免转发器自循环（否则报 "failed to load steamui.dll"）。
$sys32 = $env:SystemRoot + '\System32'
if (-not [Environment]::Is64BitProcess) {
    $sys32 = $env:SystemRoot + '\Sysnative'
}
$sysDwm = Join-Path $sys32 'dwmapi.dll'
if (Test-Path $sysDwm) {
    Copy-Item $sysDwm (Join-Path $SteamPath 'dwmapi_real.dll') -Force
    Write-Ok '已生成 dwmapi_real.dll（系统 dwmapi.dll 副本）'
} else {
    Write-Warn "找不到 $sysDwm，请手动把 64 位的 dwmapi.dll 复制为 $SteamPath\dwmapi_real.dll"
}

# ── 7. 可选：复制 lua 样例 ───────────────────────────────────
$luaSampleDir = Join-Path $pkgDir 'lua样例'
if (-not $NoLua -and (Test-Path $luaSampleDir)) {
    $ans = Read-Host '是否把 lua样例\ 复制到 config\lua？(y=复制 / N=跳过)'
    if ($ans -eq 'y' -or $ans -eq 'Y') {
        $luaDir = Join-Path $SteamPath 'config\lua'
        New-Item $luaDir -ItemType Directory -Force | Out-Null
        Copy-Item (Join-Path $luaSampleDir '*.lua') $luaDir -Force
        Write-Ok "lua 样例已复制到 $luaDir"
    }
}

# ── 8. 完成 ─────────────────────────────────────────────────
Write-Host ''
Write-Host '  ================================' -ForegroundColor Cyan
Write-Host '  安装完成！现在启动 Steam 验证。' -ForegroundColor Green
Write-Host '  ================================' -ForegroundColor Cyan
Write-Host ''
Write-Host '验证清单：'
Write-Host '  1) 启动 Steam 无弹窗、能正常登录；'
Write-Host '  2) 库里出现 lua 里配置的游戏；'
Write-Host '  3) 新游戏点安装 → 直接进入下载（Reconfiguring → Preallocating → Downloading）。'
Write-Host ''
Write-Host '如需卸载请运行 uninstall.ps1。'
Write-Host ''
