# -*- coding: utf-8 -*-
"""
用 edge-tts 生成自然中文配音（替代 Windows SAPI 机械音）
用法：
    python make_voice_edge.py                    # 默认 zh-CN-YunxiNeural
    python make_voice_edge.py zh-CN-XiaoxiaoNeural
输出：video/voice/sceneN.wav（22050Hz mono 16bit），并覆盖 make_voice.ps1 的产物。
"""
import asyncio
import os
import subprocess
import sys

import edge_tts
import imageio_ffmpeg

HERE = os.path.dirname(os.path.abspath(__file__))
VOICE_DIR = os.path.join(HERE, 'voice')
os.makedirs(VOICE_DIR, exist_ok=True)

LINES = [
    "Steam 又更新了，解锁工具又失效了？",
    "别急，社区续作 OpenSteamTool Continue 来了，已经完整适配最新版 Steam。",
    "写个 lua 配置，游戏直接入库，清单自动取码，不用再手动放 manifest。",
    "还修好了几个老问题：家庭共享标签、零字节自动卸载、首次更新报错。",
    "用法很简单：完全退出 Steam，运行 install 脚本，再启动 Steam，点安装，直接下载。",
    "GitHub 搜索 opensteamtool-continue，开源免费，点个 Star 支持一下。",
    "仅供学习研究，请支持正版。",
]

VOICE = sys.argv[1] if len(sys.argv) > 1 else 'zh-CN-YunxiNeural'
RATE = sys.argv[2] if len(sys.argv) > 2 else '+6%'


async def synth(text, mp3_path):
    tts = edge_tts.Communicate(text, VOICE, rate=RATE)
    await tts.save(mp3_path)


def main():
    ffmpeg = imageio_ffmpeg.get_ffmpeg_exe()
    for i, text in enumerate(LINES, 1):
        mp3 = os.path.join(VOICE_DIR, 'scene%d.mp3' % i)
        wav = os.path.join(VOICE_DIR, 'scene%d.wav' % i)
        asyncio.run(synth(text, mp3))
        subprocess.run([ffmpeg, '-y', '-hide_banner', '-loglevel', 'error',
                        '-i', mp3, '-ar', '22050', '-ac', '1', '-sample_fmt', 's16', wav],
                       check=True)
        # 清掉尾部静音（edge-tts 偶尔带 0.3s 尾巴）——保留原有即可，时长由 wave 读取
        print('[OK] scene%d.wav (%s)' % (i, text))


if __name__ == '__main__':
    main()
