# 生成抖音短视频配音（Windows SAPI 中文语音）
# 用法：powershell -ExecutionPolicy Bypass -File .\make_voice.ps1
$ErrorActionPreference = 'Stop'
$outDir = Join-Path $PSScriptRoot 'voice'
New-Item $outDir -ItemType Directory -Force | Out-Null

$lines = @(
    "Steam 又更新了，解锁工具又失效了？",
    "别急，社区续作 OpenSteamTool Continue 来了，已经完整适配最新版 Steam。",
    "写个 lua 配置，游戏直接入库，清单自动取码，不用再手动放 manifest。",
    "还修好了几个老问题：家庭共享标签、零字节自动卸载、首次更新报错。",
    "用法很简单：完全退出 Steam，运行 install 脚本，再启动 Steam，点安装，直接下载。",
    "GitHub 搜索 opensteamtool-continue，开源免费，点个 Star 支持一下。",
    "仅供学习研究，请支持正版。"
)

Add-Type -AssemblyName System.Speech
$synth = New-Object System.Speech.Synthesis.SpeechSynthesizer
# 选择中文语音（本机：Microsoft Huihui Desktop）
try { $synth.SelectVoice('Microsoft Huihui Desktop') } catch { }
$synth.Rate = 1
$synth.Volume = 100

for ($i = 0; $i -lt $lines.Count; $i++) {
    $path = Join-Path $outDir ("scene{0}.wav" -f ($i + 1))
    $synth.SetOutputToWaveFile($path)
    $synth.Speak($lines[$i])
    $synth.SetOutputToNull()
    Write-Host "[OK] $path"
}
$synth.Dispose()
Write-Host '配音生成完成'
