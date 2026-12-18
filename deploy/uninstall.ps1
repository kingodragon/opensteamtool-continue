# ============================================================
#  OpenSteamTool Continue - 卸载脚本
#  用法：先完全退出 Steam，再运行本脚本。可选 -RestoreBackup 恢复最近一次备份。
# ============================================================
param(
    [string]$SteamPath = '',
    [switch]$RestoreBackup
)
$ErrorActionPreference = 'Stop'

if (-not $SteamPath) {
    $SteamPath = (Get-ItemProperty 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue).SteamPath
}
if (-not $SteamPath) {
    $SteamPath = Read-Host '请输入 Steam 安装目录（例如 F:\Steam）'
}
$SteamPath = $SteamPath.Trim('"').TrimEnd('\')

if (Get-Process steam -ErrorAction SilentlyContinue) {
    Write-Host '[X] Steam 正在运行，请先完全退出 Steam。' -ForegroundColor Red
    exit 1
}

$files = @('OpenSteamTool.dll', 'dwmapi.dll', 'xinput1_4.dll', 'dwmapi_real.dll', 'opensteamtool.toml')
foreach ($f in $files) {
    $p = Join-Path $SteamPath $f
    if (Test-Path $p) { Remove-Item $p -Force; Write-Host "[*] 已删除 $f" }
}

$dir = Join-Path $SteamPath 'opensteamtool'
if (Test-Path $dir) {
    Remove-Item $dir -Recurse -Force
    Write-Host '[ * ] 已删除 opensteamtool\ 目录'
}

Write-Host '[OK] 已移除 OST 文件（lua 配置与游戏文件未动）' -ForegroundColor Green

if ($RestoreBackup) {
    $root = Join-Path $env:LOCALAPPDATA 'OST-Continue'
    $latest = Get-ChildItem $root -Directory -ErrorAction SilentlyContinue |
        Sort-Object Name -Descending | Select-Object -First 1
    if ($latest) {
        Copy-Item (Join-Path $latest.FullName '*') $SteamPath -Force
        Write-Host "[OK] 已恢复备份 $($latest.FullName) 到 Steam 目录" -ForegroundColor Green
    } else {
        Write-Host '[!] 没找到备份目录' -ForegroundColor Yellow
    }
}
