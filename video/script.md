# 抖音短视频脚本

- 时长：46 秒 ｜ 分辨率：1080×1920（竖屏 9:16）｜ 30fps
- 成品：`opensteamtool-douyin.mp4` ｜ 封面：`cover.png`
- 配音：**edge-tts 神经网络语音**（`zh-CN-YunxiNeural`，自然男声）；`make_voice_edge.py` 生成
  （旧的 `make_voice.ps1` 是 Windows SAPI 机械音，已弃用，仅作离线兜底）

| # | 时间 | 画面 | 口播 / 字幕 |
|---|---|---|---|
| 1 | 0:00–0:04 | 动态极光背景 + 红字警告 + 终端报错卡（signature not found / failed to load steamui.dll） | **Steam 又更新了，解锁工具又失效了？** |
| 2 | 0:05–0:11 | "社区续作 OpenSteamTool Continue" + 适配 build 1797451042 + 2×2 数据卡 | **别急，社区续作 OpenSteamTool Continue 来了，已适配最新版 Steam。**（25/25 签名 · 9/9 UI · IPC 恢复 · 代理链修复） |
| 3 | 0:12–0:19 | 代码卡（lua 打字机）+ 流程「写 lua → 库中可见 → 点安装 → 自动下载」+ 下载进度条 | **写个 lua 配置，游戏直接入库，清单自动取码，不用再手动放 manifest。** |
| 4 | 0:19–0:26 | 4 行「× → √」修复卡片，逐条弹出 | **还修好了几个老问题：家庭共享标签、零字节自动卸载、首次更新报错。** |
| 5 | 0:27–0:35 | 三步卡片（退出 Steam / 运行 install / 启动点安装）+ 终端示意 | **用法很简单：完全退出 Steam，运行 install 脚本，再启动 Steam，点安装直接下载。** |
| 6 | 0:35–0:41 | 大号仓库名 + 发光 Star 按钮 | **GitHub 搜索 opensteamtool-continue，开源免费，点个 Star 支持一下。** |
| 7 | 0:42–0:46 | 免责声明 | **仅供学习研究，请支持正版。** |

## 封面文案（`cover.png` 已生成）

- 主标：**Steam 又更新了？**
- 副标：**解锁工具「续上了」**
- 小字：已适配最新 Steam 1797451042 · 一键安装 · 自动取码
- 底部：`opensteamtool-continue` · GitHub 开源免费

## 重新生成

```powershell
# 1) 自然中文配音（edge-tts 神经网络音色，需联网）
python make_voice_edge.py zh-CN-YunxiNeural "+6%"
#    其他可选音色：zh-CN-XiaoxiaoNeural（女声） / zh-CN-YunjianNeural / zh-CN-YunyangNeural
# 2) 渲染视频（需要 pillow + imageio-ffmpeg）
python make_video.py
# 可选：只出预览帧检查排版
python make_video.py --preview
```
