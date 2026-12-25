# ============================================================
#  OpenSteamTool Continue - 一键发布到 GitHub
# ------------------------------------------------------------
#  先在本目录 git init 并提交（或使用初始提交），然后运行：
#
#    $env:GITHUB_TOKEN = "ghp_xxx"      # classic PAT，需要 repo 权限
#    powershell -ExecutionPolicy Bypass -File .\scripts\publish-github.ps1
#
#  可选项：
#    -Owner kingodragon   仓库所属用户/组织
#    -RepoName opensteamtool-continue
#    -Private             建成私有仓库
#    -Proxy http://127.0.0.1:7890    git 推送走代理（国内网络常用，按需修改端口）
#    -ReleaseTag v1.1.0   如果存在 dist\OpenSteamTool-Continue-<tag>-win64.zip，
#                          同时创建 GitHub Release 并上传该 zip
# ============================================================
param(
    [string]$Owner = 'kingodragon',
    [string]$RepoName = 'opensteamtool-continue',
    [string]$Token = $env:GITHUB_TOKEN,
    [switch]$Private,
    [string]$Proxy = '',
    [string]$ReleaseTag = ''
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path $PSScriptRoot -Parent
Set-Location $repoRoot

function Fail([string]$msg) { Write-Host "[X] $msg" -ForegroundColor Red; exit 1 }

if (-not (Test-Path (Join-Path $repoRoot '.git'))) {
    Fail "当前目录不是 git 仓库：$repoRoot（先 git init && git add -A && git commit）"
}

$branch = (git rev-parse --abbrev-ref HEAD).Trim()
Write-Host "[*] 当前分支: $branch"

if (-not $Token) {
    Write-Host ''
    Write-Host '[!] 未提供 GITHUB_TOKEN，无法自动创建仓库/推送。' -ForegroundColor Yellow
    Write-Host '    方式 A（自动）：设置 GITHUB_TOKEN 后重跑本脚本（PAT 需 repo 权限）'
    Write-Host '    方式 B（手动）：在 GitHub 网页新建空仓库（不要勾选 README），然后执行：'
    Write-Host "      git remote add origin https://github.com/$Owner/$RepoName.git"
    Write-Host "      git push -u origin $branch"
    exit 0
}

$apiHeaders = @{
    Authorization          = "token $Token"
    'User-Agent'           = 'OpenSteamTool-Continue-Publisher'
    Accept                 = 'application/vnd.github+json'
}

# ── 1. 检查/创建仓库 ─────────────────────────────────────────
$repoUrl = "https://api.github.com/repos/$Owner/$RepoName"
$existing = $false
try {
    $webParams = @{ Uri = $repoUrl; Headers = $apiHeaders; UseBasicParsing = $true; TimeoutSec = 30 }
    if ($Proxy) { $webParams['Proxy'] = $Proxy }
    $r = Invoke-WebRequest @webParams
    if ($r.StatusCode -eq 200) { $existing = $true }
} catch {
    if ($_.Exception.Response -and $_.Exception.Response.StatusCode.value__ -eq 404) { $existing = $false }
    else { throw }
}

if (-not $existing) {
    $body = @{
        name        = $RepoName
        description = 'Community continuation of OpenSteamTool: Steam library unlock, manifest auto-fetch, and Steam version adaptation (build 1797911173).'
        private     = [bool]$Private
        has_issues  = $true
        has_wiki    = $false
    } | ConvertTo-Json
    try {
        $createParams = @{ Method = 'Post'; Uri = 'https://api.github.com/user/repos'; Headers = $apiHeaders; Body = $body; ContentType = 'application/json'; TimeoutSec = 30 }
        if ($Proxy) { $createParams['Proxy'] = $Proxy }
        Invoke-RestMethod @createParams | Out-Null
        Write-Host "[OK] 已创建仓库 https://github.com/$Owner/$RepoName" -ForegroundColor Green
    } catch {
        Fail "创建仓库失败：$($_.Exception.Message)。如果 -Owner 是组织，请改用 /orgs/$Owner/repos 或手动创建。"
    }
} else {
    Write-Host "[*] 仓库已存在：https://github.com/$Owner/$RepoName"
}

# ── 2. git push（用临时 Authorization 头，不把 token 写进 remote）──
$pushUrl = "https://github.com/$Owner/$RepoName.git"
$auth = [Convert]::ToBase64String([Text.Encoding]::ASCII.GetBytes("x-access-token:$Token"))
$gitArgs = @(
    '-c', ('http.extraheader=Authorization: Basic ' + $auth),
    '-c', 'core.askPass='
)
if ($Proxy) { $gitArgs += @('-c', "http.proxy=$Proxy") }

Write-Host "[*] 推送 $branch → $pushUrl ..."
$pushArgs = $gitArgs + @('push', $pushUrl, "${branch}:${branch}")
& git @pushArgs
if ($LASTEXITCODE -ne 0) { Fail 'git push 失败（检查 token 权限 / 网络代理）' }
Write-Host '[OK] 推送成功' -ForegroundColor Green

# ── 3. 可选：创建 Release 并上传部署包 ──────────────────────
if ($ReleaseTag) {
    $asset = Join-Path $repoRoot "dist\OpenSteamTool-Continue-$ReleaseTag-win64.zip"
    $relBody = @{
        tag_name         = $ReleaseTag
        name             = "OpenSteamTool Continue $ReleaseTag"
        body             = "Steam build 1797911173 adaptation. Download the win64 zip, exit Steam, run install.ps1."
        draft            = $false
        prerelease       = $false
    } | ConvertTo-Json
    $relApi = "https://api.github.com/repos/$Owner/$RepoName/releases"
    $relParams = @{ Method = 'Post'; Uri = $relApi; Headers = $apiHeaders; Body = $relBody; ContentType = 'application/json'; TimeoutSec = 60 }
    if ($Proxy) { $relParams['Proxy'] = $Proxy }
    $rel = Invoke-RestMethod @relParams
    Write-Host "[OK] 已创建 Release: $($rel.html_url)" -ForegroundColor Green
    if (Test-Path $asset) {
        $uploadUrl = ($rel.upload_url -replace '\{\?name,label\}', '') + "?name=$([uri]::EscapeDataString((Split-Path $asset -Leaf)))"
        # 用 curl.exe 上传二进制，避免 PowerShell 5.1 对 byte[] body 的编码问题
        $curlArgs = @('-sS', '-X', 'POST', $uploadUrl,
            '-H', "Authorization: token $Token",
            '-H', 'Content-Type: application/zip',
            '-H', 'User-Agent: OpenSteamTool-Continue-Publisher',
            '-H', 'Accept: application/vnd.github+json',
            '--data-binary', "@$asset")
        if ($Proxy) { $curlArgs = @('-x', $Proxy) + $curlArgs }
        $resp = & curl.exe @curlArgs
        if ($LASTEXITCODE -eq 0) {
            Write-Host "[OK] 已上传 $(Split-Path $asset -Leaf)" -ForegroundColor Green
        } else {
            Write-Warning "上传部署包失败：$resp"
        }
    } else {
        Write-Warning "没找到部署包 $asset（先运行 scripts\build-release.ps1）"
    }
}

Write-Host ''
Write-Host "[OK] 发布完成：https://github.com/$Owner/$RepoName" -ForegroundColor Green
