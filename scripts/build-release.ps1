# ============================================================
#  OpenSteamTool Continue - 组装 Release 部署包
# ------------------------------------------------------------
#  先用源码编译出 Release DLL（build.bat 或 cmake），然后运行本脚本：
#    powershell -ExecutionPolicy Bypass -File .\scripts\build-release.ps1
#
#  产物：
#    dist\OpenSteamTool-Continue-<version>-win64\
#    dist\OpenSteamTool-Continue-<version>-win64.zip
# ============================================================
param(
    [string]$Version = 'v1.0.0',
    [string]$BuildDir = ''      # 默认可自动搜索 build\Release / build
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path $PSScriptRoot -Parent

function Find-Dll([string]$name) {
    $candidates = @()
    if ($BuildDir) { $candidates += $BuildDir }
    $candidates += @(
        (Join-Path $repoRoot 'build\Release'),
        (Join-Path $repoRoot 'build'),
        (Join-Path $repoRoot 'build-debug'),
        (Join-Path $repoRoot 'build\Debug')
    )
    foreach ($d in $candidates) {
        $p = Join-Path $d $name
        if (Test-Path $p) { return (Resolve-Path $p).Path }
    }
    throw "找不到 $name，请先编译 Release 并确认 build\Release\ 或 build\ 下有产物"
}

$dlls = @{
    'OpenSteamTool.dll' = Find-Dll 'OpenSteamTool.dll'
    'dwmapi.dll'        = Find-Dll 'dwmapi.dll'
    'xinput1_4.dll'     = Find-Dll 'xinput1_4.dll'
}

$stageRoot = Join-Path $repoRoot "dist\OpenSteamTool-Continue-$Version-win64"
if (Test-Path $stageRoot) { Remove-Item $stageRoot -Recurse -Force }
$steamDir = Join-Path $stageRoot 'Steam'
New-Item $steamDir -ItemType Directory -Force | Out-Null

# 1. 主 DLL
foreach ($k in $dlls.Keys) {
    Copy-Item $dlls[$k] (Join-Path $steamDir $k) -Force
}

# 2. 配置、脚本、README
Copy-Item (Join-Path $repoRoot 'deploy\install.ps1')   (Join-Path $stageRoot 'install.ps1') -Force
Copy-Item (Join-Path $repoRoot 'deploy\uninstall.ps1') (Join-Path $stageRoot 'uninstall.ps1') -Force
Copy-Item (Join-Path $repoRoot 'deploy\opensteamtool.toml') (Join-Path $steamDir 'opensteamtool.toml') -Force
Copy-Item (Join-Path $repoRoot 'README.md') (Join-Path $stageRoot 'README.md') -Force
if (Test-Path (Join-Path $repoRoot 'README_EN.md')) {
    Copy-Item (Join-Path $repoRoot 'README_EN.md') (Join-Path $stageRoot 'README_EN.md') -Force
}

# 3. 签名与 IPC 元数据
$ostDir = Join-Path $steamDir 'opensteamtool'
New-Item $ostDir -ItemType Directory -Force | Out-Null
Copy-Item (Join-Path $repoRoot 'pattern') (Join-Path $ostDir 'pattern') -Recurse -Force
Copy-Item (Join-Path $repoRoot 'ipc')     (Join-Path $ostDir 'ipc') -Recurse -Force

# 4. lua 样例
$luaStage = Join-Path $stageRoot 'lua样例'
New-Item $luaStage -ItemType Directory -Force | Out-Null
Copy-Item (Join-Path $repoRoot 'examples\lua\*.lua') $luaStage -Force

# 5. 打 zip
$zip = Join-Path $repoRoot "dist\OpenSteamTool-Continue-$Version-win64.zip"
if (Test-Path $zip) { Remove-Item $zip -Force }
Compress-Archive -Path (Join-Path $stageRoot '*') -DestinationPath $zip -Force

Write-Host ''
Write-Host "[OK] 部署包已生成：" -ForegroundColor Green
Write-Host "     $stageRoot"
Write-Host "     $zip  ($([Math]::Round((Get-Item $zip).Length/1KB)) KB)"
Write-Host ''
Write-Host '主 DLL SHA256：'
foreach ($f in $dlls.Keys) {
    $h = (Get-FileHash (Join-Path $steamDir $f) -Algorithm SHA256).Hash
    Write-Host ("  {0,-20} {1}" -f $f, $h)
}
