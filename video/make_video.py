# -*- coding: utf-8 -*-
"""
生成抖音竖屏短视频（1080x1920, 30fps, H.264 + AAC）
依赖：pillow、imageio-ffmpeg、以及 video/voice/sceneN.wav (由 make_voice.ps1 生成)

用法：
  python make_video.py              # 生成 opensteamtool-douyin.mp4 + cover.png
  python make_video.py --preview    # 只输出若干预览帧，检查排版
"""
import os
import sys
import math
import wave
import struct
import subprocess
import array
import random

from PIL import Image, ImageDraw, ImageFont, ImageOps

try:
    import imageio_ffmpeg
except ImportError:
    imageio_ffmpeg = None

HERE = os.path.dirname(os.path.abspath(__file__))
VOICE_DIR = os.path.join(HERE, 'voice')
OUT_MP4 = os.path.join(HERE, 'opensteamtool-douyin.mp4')
OUT_COVER = os.path.join(HERE, 'cover.png')
W, H = 1080, 1920
FPS = 30

# ── 配色 ─────────────────────────────────────────────────────
BG_TOP = (7, 11, 22)
BG_BOT = (15, 27, 48)
CYAN = (34, 211, 238)
GREEN = (52, 211, 153)
RED = (248, 113, 113)
PURPLE = (167, 139, 250)
AMBER = (251, 191, 36)
WHITE = (241, 245, 249)
MUTED = (148, 163, 184)
CARD = (17, 27, 46, 235)
CARD_BORDER = (51, 65, 85, 255)

FONT_BOLD = 'C:/Windows/Fonts/msyhbd.ttc'
FONT_REG = 'C:/Windows/Fonts/msyh.ttc'
FONT_MONO = 'C:/Windows/Fonts/consola.ttf'

_font_cache = {}


def font(size, bold=False, mono=False):
    key = (size, bold, mono)
    if key not in _font_cache:
        path = FONT_MONO if mono else (FONT_BOLD if bold else FONT_REG)
        _font_cache[key] = ImageFont.truetype(path, size)
    return _font_cache[key]


# ── 文本工具 ─────────────────────────────────────────────────
def ease_out(x):
    x = max(0.0, min(1.0, x))
    return 1 - (1 - x) ** 3


def ease_in_out(x):
    x = max(0.0, min(1.0, x))
    return 3 * x * x - 2 * x * x * x


def text_w(d, s, f):
    b = d.textbbox((0, 0), s, font=f)
    return b[2] - b[0]


def wrap_text(d, text, f, max_w):
    """按宽度折行：CJK 按字，ASCII 按词。"""
    tokens = []
    buf = ''
    for ch in text:
        if ch.isascii() and ch not in ' \n':
            buf += ch
        else:
            if buf:
                tokens.append(buf)
                buf = ''
            tokens.append(ch)
    if buf:
        tokens.append(buf)

    lines, cur = [], ''
    for tk in tokens:
        if tk == '\n':
            lines.append(cur)
            cur = ''
            continue
        if text_w(d, cur + tk, f) > max_w and cur:
            lines.append(cur.rstrip())
            cur = tk.lstrip() if tk.isspace() else tk
        else:
            cur += tk
    if cur:
        lines.append(cur)
    return lines


def draw_text(d, xy, s, f, fill, anchor='lt'):
    d.text(xy, s, font=f, fill=fill, anchor=anchor)


def pill(d, cx, y, text, f, fg, bg=None, border=None, pad_x=34, pad_y=18, anchor='mt'):
    """返回 (x0, y0, x1, y1)。cx 为 pill 中心 x（anchor='mt'）。"""
    tw = text_w(d, text, f)
    th = f.size
    x0 = cx - tw / 2 - pad_x
    x1 = cx + tw / 2 + pad_x
    y0 = y
    y1 = y + th + pad_y * 2
    d.rounded_rectangle((x0, y0, x1, y1), radius=(y1 - y0) / 2,
                        fill=bg if bg else (15, 23, 42, 235),
                        outline=border if border else None, width=3)
    d.text((cx, y0 + pad_y - 2), text, font=f, fill=fg, anchor='mt')
    return (x0, y0, x1, y1)


# ── 背景 ─────────────────────────────────────────────────────
def make_background():
    img = Image.new('RGB', (W, H), BG_TOP)
    d = ImageDraw.Draw(img)
    for y in range(H):
        k = y / (H - 1)
        c = (int(BG_TOP[0] + (BG_BOT[0] - BG_TOP[0]) * k),
             int(BG_TOP[1] + (BG_BOT[1] - BG_TOP[1]) * k),
             int(BG_TOP[2] + (BG_BOT[2] - BG_TOP[2]) * k))
        d.line((0, y, W, y), fill=c)

    # 网格
    d = ImageDraw.Draw(img, 'RGBA')
    for x in range(0, W, 90):
        d.line((x, 0, x, H), fill=(148, 163, 184, 13), width=1)
    for y in range(0, H, 90):
        d.line((0, y, W, y), fill=(148, 163, 184, 13), width=1)
    return img


def make_glow(size, color):
    g = Image.radial_gradient('L').resize((size, size))
    g = ImageOps.invert(g)
    g = g.point(lambda p: int((p / 255.0) ** 2 * 255))
    rgba = Image.new('RGBA', (size, size), (color[0], color[1], color[2], 0))
    rgba.putalpha(g)
    return rgba


BG = make_background()
BG_RGBA = BG.convert('RGBA')
GLOW_CYAN = make_glow(820, (14, 116, 144))
GLOW_PURPLE = make_glow(920, (88, 28, 135))
GLOW_GREEN = make_glow(680, (6, 95, 70))


def draw_bg(t):
    """动态极光背景（3 个缓慢漂移的柔光）。"""
    img = BG_RGBA.copy()
    ax = 870 + 70 * math.sin(t * 0.22)
    ay = 330 + 45 * math.cos(t * 0.18)
    img.paste(GLOW_CYAN, (int(ax - 410), int(ay - 410)), GLOW_CYAN)
    bx = 140 + 65 * math.sin(t * 0.17 + 1.7)
    by = 1540 + 45 * math.cos(t * 0.21 + 1.0)
    img.paste(GLOW_PURPLE, (int(bx - 460), int(by - 460)), GLOW_PURPLE)
    cx = 720 + 90 * math.sin(t * 0.13 + 3.0)
    cy = 1000 + 60 * math.cos(t * 0.16 + 2.0)
    img.paste(GLOW_GREEN, (int(cx - 340), int(cy - 340)), GLOW_GREEN)
    return img

# 粒子
_rnd = random.Random(20261218)
PARTICLES = [(_rnd.uniform(0, W), _rnd.uniform(0, H), _rnd.uniform(8, 30),
              _rnd.uniform(1.2, 2.8), _rnd.uniform(0.10, 0.35)) for _ in range(46)]


def draw_particles(img, t):
    d = ImageDraw.Draw(img, 'RGBA')
    for (x, y0, speed, r, a) in PARTICLES:
        y = (y0 - speed * t) % H
        d.ellipse((x - r, y - r, x + r, y + r), fill=(125, 211, 252, int(a * 255)))


# ── 场景时间表 ───────────────────────────────────────────────
SCENE_GAP = 0.55
SCENE_LEAD = 0.30


def wav_duration(path):
    w = wave.open(path, 'rb')
    dur = w.getnframes() / float(w.getframerate())
    w.close()
    return dur


SCENES = []
_t = 0.0
for i in range(1, 8):
    vp = os.path.join(VOICE_DIR, 'scene%d.wav' % i)
    vd = wav_duration(vp) if os.path.exists(vp) else 4.0
    dur = SCENE_LEAD + vd + SCENE_GAP
    SCENES.append(dict(idx=i, start=_t, dur=dur, voice_path=vp, voice_dur=vd))
    _t += dur
TOTAL = _t


# ── 各场景绘制 ───────────────────────────────────────────────
def draw_runs(d, cx, y, runs, f, alpha=255, anchor_mid=True):
    """多段彩色文字：runs=[(text, color), ...]"""
    widths = [text_w(d, t, f) for t, _ in runs]
    total = sum(widths)
    x = cx - total / 2 if anchor_mid else cx
    for (text, col), w in zip(runs, widths):
        d.text((x, y), text, font=f, fill=(col[0], col[1], col[2], alpha), anchor='lt')
        x += w


def scene1(ld, lt, sc):
    f_big = font(108, bold=True)
    f_sub = font(88, bold=True)

    k1 = ease_out(lt / 0.45)
    y1 = 330 + (1 - k1) * 40
    pill(ld, W / 2, y1, '注意：Steam 又自动更新了', font(40, bold=True),
         RED, bg=(60, 20, 28, 235), border=(248, 113, 113, 160))

    k2 = ease_out((lt - 0.25) / 0.5)
    if k2 > 0:
        draw_runs(ld, W / 2, 470 + (1 - k2) * 50,
                  [('Steam ', WHITE), ('又更新了？', RED)], f_big, int(255 * k2))

    k3 = ease_out((lt - 0.6) / 0.5)
    if k3 > 0:
        draw_runs(ld, W / 2, 610 + (1 - k3) * 50,
                  [('解锁工具', WHITE), ('全失效？', RED)], f_sub, int(255 * k3))

    # 错误终端卡片
    k4 = ease_out((lt - 1.0) / 0.5)
    if k4 > 0:
        dy = (1 - k4) * 60
        a = int(255 * k4)
        x0, y0, x1, y1c = 90, 800 + dy, 990, 1080 + dy
        ld.rounded_rectangle((x0, y0, x1, y1c), radius=26, fill=(13, 20, 36, int(235 * k4)),
                             outline=(51, 65, 85, a), width=2)
        for j, c in enumerate([(248, 113, 113), (251, 191, 36), (52, 211, 153)]):
            ld.ellipse((x0 + 34 + j * 34, y0 + 30, x0 + 56 + j * 34, y0 + 52),
                       fill=(c[0], c[1], c[2], a))
        ld.text((x0 + 160, y0 + 26), 'steamclient64 / SteamUI', font=font(30, mono=True),
                fill=(MUTED[0], MUTED[1], MUTED[2], a), anchor='lt')
        ld.line((x0 + 28, y0 + 84, x1 - 28, y0 + 84), fill=(51, 65, 85, a), width=2)
        lines = [
            ('x signature file not found', RED),
            ('x failed to load steamui.dll', RED),
            ('x 内容配置无效 / 0 B', AMBER),
        ]
        for j, (text, col) in enumerate(lines):
            ld.text((x0 + 44, y0 + 112 + j * 56), text, font=font(32, mono=True),
                    fill=(col[0], col[1], col[2], a), anchor='lt')

    # “续上了” 提示
    k5 = ease_out((lt - 2.2) / 0.5)
    if k5 > 0:
        pulse = 0.75 + 0.25 * math.sin(lt * 5.0)
        pill(ld, W / 2, 1180 + (1 - k5) * 30, '社区续作来了  ↓', font(52, bold=True),
             CYAN, bg=(8, 47, 73, int(235 * k5)), border=(34, 211, 238, int(200 * k5 * pulse)))


def scene2(ld, lt, sc):
    k1 = ease_out(lt / 0.45)
    ld.text((W / 2, 300 + (1 - k1) * 30), '社区续作', font=font(116, bold=True),
            fill=(WHITE[0], WHITE[1], WHITE[2], int(255 * k1)), anchor='mt')

    k2 = ease_out((lt - 0.25) / 0.45)
    if k2 > 0:
        ld.text((W / 2, 440 + (1 - k2) * 24), 'OpenSteamTool Continue', font=font(60, bold=True),
                fill=(CYAN[0], CYAN[1], CYAN[2], int(255 * k2)), anchor='mt')

    k3 = ease_out((lt - 0.55) / 0.45)
    if k3 > 0:
        pill(ld, W / 2, 550, '已适配 Steam build 1797451042', font(40, bold=True),
             GREEN, bg=(6, 46, 34, int(235 * k3)), border=(52, 211, 153, int(180 * k3)))

    cards = [
        ('25 / 25', 'steamclient 签名', CYAN),
        ('9 / 9', 'SteamUI 签名', PURPLE),
        ('IPC', '6 方法 · 2 接口', GREEN),
        ('代理链', '启动崩溃修复', AMBER),
    ]
    for i, (big, sub, col) in enumerate(cards):
        k = ease_out((lt - 0.85 - i * 0.18) / 0.4)
        if k <= 0:
            continue
        a = int(255 * k)
        cx = 80 + (i % 2) * 460
        cy = 690 + (i // 2) * 250 + (1 - k) * 40
        cw, ch = 420, 210
        ld.rounded_rectangle((cx, cy, cx + cw, cy + ch), radius=28,
                             fill=(CARD[0], CARD[1], CARD[2], int(CARD[3] * k)),
                             outline=(col[0], col[1], col[2], int(140 * k)), width=3)
        ld.text((cx + 34, cy + 40), big, font=font(76, bold=True),
                fill=(col[0], col[1], col[2], a), anchor='lt')
        ld.text((cx + 34, cy + 138), sub, font=font(32),
                fill=(MUTED[0], MUTED[1], MUTED[2], a), anchor='lt')

    k4 = ease_out((lt - 2.0) / 0.5)
    if k4 > 0:
        ld.text((W / 2, 1210), '别等上游停更 —— 社区仍在维护', font=font(40, bold=True),
                fill=(MUTED[0], MUTED[1], MUTED[2], int(230 * k4)), anchor='mt')


def scene3(ld, lt, sc):
    k1 = ease_out(lt / 0.45)
    ld.text((W / 2, 290 + (1 - k1) * 30), '一键入库 · 自动取码', font=font(92, bold=True),
            fill=(WHITE[0], WHITE[1], WHITE[2], int(255 * k1)), anchor='mt')
    k1b = ease_out((lt - 0.3) / 0.45)
    if k1b > 0:
        pill(ld, W / 2, 430, '不再手动搬 manifest', font(38, bold=True), GREEN,
             bg=(6, 46, 34, int(230 * k1b)), border=(52, 211, 153, int(160 * k1b)))

    # 代码卡片
    k2 = ease_out((lt - 0.6) / 0.45)
    if k2 > 0:
        a = int(255 * k2)
        x0, y0, x1, y1 = 80, 540, 1000, 830
        ld.rounded_rectangle((x0, y0, x1, y1), radius=26,
                             fill=(10, 16, 30, int(240 * k2)),
                             outline=(51, 65, 85, a), width=2)
        for j, c in enumerate([(248, 113, 113), (251, 191, 36), (52, 211, 153)]):
            ld.ellipse((x0 + 34 + j * 32, y0 + 28, x0 + 54 + j * 32, y0 + 48),
                       fill=(c[0], c[1], c[2], a))
        ld.text((x0 + 150, y0 + 24), 'config/lua/1158310_ck3.lua', font=font(28, mono=True),
                fill=(MUTED[0], MUTED[1], MUTED[2], a), anchor='lt')
        ld.line((x0 + 28, y0 + 78, x1 - 28, y0 + 78), fill=(51, 65, 85, a), width=2)

        code = [
            ('addappid(1158310)', CYAN),
            ('addappid(1158311,0,"d2ead3e2…")', GREEN),
            ('addappid(228980)', PURPLE),
        ]
        # 打字机效果
        typed = max(0.0, (lt - 0.9) * 42)
        consumed = 0
        for j, (line, col) in enumerate(code):
            if typed <= consumed:
                break
            vis = line[:int(min(len(line), typed - consumed))]
            ld.text((x0 + 44, y0 + 110 + j * 54), vis, font=font(34, mono=True),
                    fill=(col[0], col[1], col[2], a), anchor='lt')
            consumed += len(line) + 4

    # 流程步骤
    steps = ['写 lua', '库中可见', '点安装', '自动下载']
    for i, s in enumerate(steps):
        k = ease_out((lt - 1.9 - i * 0.22) / 0.35)
        if k <= 0:
            continue
        a = int(255 * k)
        cw = 214
        cx = 68 + i * 238
        cy = 880
        active = (i == min(3, int(max(0, lt - 2.0) / 1.3)))
        col = CYAN if active else MUTED
        ld.rounded_rectangle((cx, cy, cx + cw, cy + 86), radius=43,
                             fill=(15, 23, 42, int(240 * k)),
                             outline=(col[0], col[1], col[2], int((255 if active else 110) * k)), width=3)
        ld.text((cx + cw / 2, cy + 20), s, font=font(32, bold=True),
                fill=(col[0], col[1], col[2], a), anchor='mt')
        if i < 3:
            ld.text((cx + cw + 4, cy + 18), '›', font=font(48, bold=True), fill=(MUTED[0], MUTED[1], MUTED[2], a))

    # 下载卡
    k3 = ease_out((lt - 2.4) / 0.5)
    if k3 > 0:
        a = int(255 * k3)
        x0, y0, x1, y1 = 80, 1010, 1000, 1230
        ld.rounded_rectangle((x0, y0, x1, y1), radius=26,
                             fill=(13, 20, 36, int(235 * k3)),
                             outline=(52, 211, 153, int(120 * k3)), width=2)
        ld.ellipse((x0 + 36, y0 + 36, x0 + 60, y0 + 60), fill=(52, 211, 153, a))
        ld.text((x0 + 78, y0 + 28), 'manifest request received 200 (OK)', font=font(30, mono=True),
                fill=(GREEN[0], GREEN[1], GREEN[2], a), anchor='lt')
        prog = (min(1.0, max(0.0, (lt - 2.7) / 3.0)))
        bx0, bx1 = x0 + 44, x1 - 44
        ld.rounded_rectangle((bx0, y0 + 108, bx1, y0 + 130), radius=11, fill=(30, 41, 59, a))
        if prog > 0.02:
            ld.rounded_rectangle((bx0, y0 + 108, bx0 + (bx1 - bx0) * prog, y0 + 130),
                                 radius=11, fill=(52, 211, 153, a))
        ld.text((x0 + 44, y0 + 150), 'Downloading chunks for depot 1158311',
                font=font(28, mono=True), fill=(MUTED[0], MUTED[1], MUTED[2], a), anchor='lt')
        ld.text((x1 - 44, y0 + 150), '%d%%' % int(prog * 100), font=font(30, mono=True),
                fill=(WHITE[0], WHITE[1], WHITE[2], a), anchor='rt')


def scene4(ld, lt, sc):
    k1 = ease_out(lt / 0.45)
    ld.text((W / 2, 300 + (1 - k1) * 30), '顺手修好了这些坑', font=font(92, bold=True),
            fill=(WHITE[0], WHITE[1], WHITE[2], int(255 * k1)), anchor='mt')
    k1b = ease_out((lt - 0.25) / 0.4)
    if k1b > 0:
        ld.text((W / 2, 420), '都是实际会踩到的', font=font(40),
                fill=(MUTED[0], MUTED[1], MUTED[2], int(230 * k1b)), anchor='mt')

    items = [
        ('家庭共享标签', '误显示 “Shared from Family”'),
        ('0 B / 自动卸载', '空 depot 保护 + appinfo 合成'),
        ('首次更新报错', '「内容配置无效」不再出现'),
        ('启动崩溃', 'failed to load steamui.dll'),
    ]
    for i, (t1, t2) in enumerate(items):
        k = ease_out((lt - 0.55 - i * 0.28) / 0.4)
        if k <= 0:
            continue
        a = int(255 * k)
        x0, y0 = 80, 530 + i * 200 + (1 - k) * 36
        x1, y1 = 1000, y0 + 168
        ld.rounded_rectangle((x0, y0, x1, y1), radius=26,
                             fill=(CARD[0], CARD[1], CARD[2], int(CARD[3] * k)),
                             outline=(CARD_BORDER[0], CARD_BORDER[1], CARD_BORDER[2], a), width=2)
        # 红色叉号圆
        cx, cy = x0 + 74, y0 + 84
        ld.ellipse((cx - 36, cy - 36, cx + 36, cy + 36), fill=(60, 20, 28, int(240 * k)),
                   outline=(248, 113, 113, int(200 * k)), width=3)
        ld.line((cx - 14, cy - 14, cx + 14, cy + 14), fill=(RED[0], RED[1], RED[2], a), width=4)
        ld.line((cx - 14, cy + 14, cx + 14, cy - 14), fill=(RED[0], RED[1], RED[2], a), width=4)
        # 箭头
        ld.text((x0 + 132, cy - 26), '→', font=font(46, bold=True),
                fill=(MUTED[0], MUTED[1], MUTED[2], a), anchor='lt')
        # 绿色勾圆
        gx = x0 + 208
        ld.ellipse((gx - 36, cy - 36, gx + 36, cy + 36), fill=(6, 46, 34, int(240 * k)),
                   outline=(52, 211, 153, int(200 * k)), width=3)
        ld.line((gx - 15, cy + 2, gx - 3, cy + 15), fill=(GREEN[0], GREEN[1], GREEN[2], a), width=4)
        ld.line((gx - 3, cy + 15, gx + 18, cy - 13), fill=(GREEN[0], GREEN[1], GREEN[2], a), width=4)

        ld.text((x0 + 272, y0 + 42), t1, font=font(46, bold=True),
                fill=(WHITE[0], WHITE[1], WHITE[2], a), anchor='lt')
        ld.text((x0 + 272, y0 + 108), t2, font=font(30),
                fill=(MUTED[0], MUTED[1], MUTED[2], a), anchor='lt')


def scene5(ld, lt, sc):
    k1 = ease_out(lt / 0.45)
    ld.text((W / 2, 280 + (1 - k1) * 30), '三步用起来', font=font(108, bold=True),
            fill=(WHITE[0], WHITE[1], WHITE[2], int(255 * k1)), anchor='mt')

    steps = [
        ('01', '完全退出 Steam', '托盘图标也要退出'),
        ('02', '运行 install.ps1', '自动校验版本 / 备份 / 安装'),
        ('03', '启动 Steam → 点安装', '直接进入下载'),
    ]
    for i, (num, t1, t2) in enumerate(steps):
        k = ease_out((lt - 0.5 - i * 0.4) / 0.42)
        if k <= 0:
            continue
        a = int(255 * k)
        x0, y0 = 80, 470 + i * 186 + (1 - k) * 34
        x1, y1 = 1000, y0 + 156
        ld.rounded_rectangle((x0, y0, x1, y1), radius=28,
                             fill=(CARD[0], CARD[1], CARD[2], int(CARD[3] * k)),
                             outline=(34, 211, 238, int(120 * k)), width=2)
        ld.ellipse((x0 + 30, y0 + 34, x0 + 118, y0 + 122), fill=(8, 47, 73, a),
                   outline=(CYAN[0], CYAN[1], CYAN[2], a), width=3)
        ld.text((x0 + 74, y0 + 50), num, font=font(40, bold=True),
                fill=(CYAN[0], CYAN[1], CYAN[2], a), anchor='mt')
        ld.text((x0 + 148, y0 + 30), t1, font=font(52, bold=True),
                fill=(WHITE[0], WHITE[1], WHITE[2], a), anchor='lt')
        ld.text((x0 + 148, y0 + 98), t2, font=font(30),
                fill=(MUTED[0], MUTED[1], MUTED[2], a), anchor='lt')

    # 终端示意
    k = ease_out((lt - 2.0) / 0.5)
    if k > 0:
        a = int(255 * k)
        x0, y0, x1, y1 = 80, 1070, 1000, 1290
        ld.rounded_rectangle((x0, y0, x1, y1), radius=24,
                             fill=(10, 16, 30, int(240 * k)),
                             outline=(51, 65, 85, a), width=2)
        ld.text((x0 + 36, y0 + 28), '> powershell -File install.ps1', font=font(30, mono=True),
                fill=(WHITE[0], WHITE[1], WHITE[2], a), anchor='lt')
        out = [
            '[OK] steamclient 版本匹配',
            '[OK] 已复制 OpenSteamTool.dll / dwmapi.dll',
            '[OK] 已生成 dwmapi_real.dll',
        ]
        typed = max(0.0, (lt - 2.3) * 3)
        for j, line in enumerate(out):
            if typed < j + 0.2:
                break
            ld.text((x0 + 36, y0 + 84 + j * 48), line, font=font(28, mono=True),
                    fill=(GREEN[0], GREEN[1], GREEN[2], a), anchor='lt')

    k2 = ease_out((lt - 3.0) / 0.5)
    if k2 > 0:
        ld.text((W / 2, 1300), 'lua 放 config\\lua；新游戏运行中重存一次 lua 即出现',
                font=font(30), fill=(MUTED[0], MUTED[1], MUTED[2], int(230 * k2)), anchor='mt')


def scene6(ld, lt, sc):
    k1 = ease_out(lt / 0.45)
    if k1 > 0:
        pill(ld, W / 2, 330, '开源 · 免费 · GPL-3.0', font(44, bold=True), GREEN,
             bg=(6, 46, 34, int(235 * k1)), border=(52, 211, 153, int(180 * k1)))

    k2 = ease_out((lt - 0.4) / 0.45)
    if k2 > 0:
        ld.text((W / 2, 500 + (1 - k2) * 30), 'GitHub 搜索', font=font(54, bold=True),
                fill=(WHITE[0], WHITE[1], WHITE[2], int(255 * k2)), anchor='mt')

    k3 = ease_out((lt - 0.7) / 0.45)
    if k3 > 0:
        a = int(255 * k3)
        x0, y0, x1, y1 = 70, 600, 1010, 900
        ld.rounded_rectangle((x0, y0, x1, y1), radius=30,
                             fill=(10, 16, 30, int(240 * k3)),
                             outline=(34, 211, 238, int(160 * k3)), width=3)
        ld.text((W / 2, y0 + 40), 'opensteamtool-continue', font=font(58, bold=True),
                fill=(CYAN[0], CYAN[1], CYAN[2], a), anchor='mt')
        ld.text((W / 2, y0 + 138), 'github.com/kingodragon/', font=font(36, mono=True),
                fill=(MUTED[0], MUTED[1], MUTED[2], a), anchor='mt')
        ld.text((W / 2, y0 + 190), 'opensteamtool-continue', font=font(42, mono=True),
                fill=(WHITE[0], WHITE[1], WHITE[2], a), anchor='mt')

    k4 = ease_out((lt - 1.4) / 0.5)
    if k4 > 0:
        pulse = 0.78 + 0.22 * math.sin(lt * 4.0)
        pill(ld, W / 2, 1010, 'Star ★ 支持一下', font(58, bold=True), (255, 255, 255),
             bg=(8, 47, 73, int(235 * k4)), border=(251, 191, 36, int(220 * k4 * pulse)))

    k5 = ease_out((lt - 2.0) / 0.5)
    if k5 > 0:
        ld.text((W / 2, 1180), '安装包 / 使用说明 / 适配记录 都在仓库里',
                font=font(34), fill=(MUTED[0], MUTED[1], MUTED[2], int(230 * k5)), anchor='mt')
        ld.text((W / 2, 1240), '需要新版本适配或有问题 → 去 Issues 提',
                font=font(34), fill=(MUTED[0], MUTED[1], MUTED[2], int(230 * k5)), anchor='mt')


def scene7(ld, lt, sc):
    k1 = ease_out(lt / 0.45)
    ld.text((W / 2, 620 + (1 - k1) * 24), '仅供技术学习研究', font=font(88, bold=True),
            fill=(WHITE[0], WHITE[1], WHITE[2], int(255 * k1)), anchor='mt')
    k2 = ease_out((lt - 0.35) / 0.45)
    if k2 > 0:
        ld.text((W / 2, 780), '请支持正版游戏', font=font(76, bold=True),
                fill=(GREEN[0], GREEN[1], GREEN[2], int(255 * k2)), anchor='mt')
    k3 = ease_out((lt - 0.8) / 0.5)
    if k3 > 0:
        ld.text((W / 2, 950), 'OpenSteamTool Continue · GPL-3.0', font=font(38, bold=True),
                fill=(CYAN[0], CYAN[1], CYAN[2], int(230 * k3)), anchor='mt')
        ld.text((W / 2, 1020), 'github.com/kingodragon/opensteamtool-continue', font=font(32, mono=True),
                fill=(MUTED[0], MUTED[1], MUTED[2], int(220 * k3)), anchor='mt')


SCENE_FUNCS = {1: scene1, 2: scene2, 3: scene3, 4: scene4, 5: scene5, 6: scene6, 7: scene7}

CAPTIONS = {
    1: 'Steam 又更新了，解锁工具又失效了？',
    2: '别急，社区续作 OpenSteamTool Continue 来了，已适配最新版 Steam。',
    3: '写个 lua 配置，游戏直接入库，清单自动取码，不用再手动放 manifest。',
    4: '还修好了几个老问题：家庭共享标签、零字节自动卸载、首次更新报错。',
    5: '用法很简单：退出 Steam，运行 install 脚本，再启动 Steam，点安装直接下载。',
    6: 'GitHub 搜索 opensteamtool-continue，开源免费，点个 Star 支持一下。',
    7: '仅供学习研究，请支持正版。',
}


def find_scene(t):
    for sc in SCENES:
        if sc['start'] <= t < sc['start'] + sc['dur']:
            return sc
    return SCENES[-1]


def draw_header(d, t):
    # 顶部进度条
    prog = t / TOTAL
    d.rectangle((0, 0, W, 8), fill=(30, 41, 59, 255))
    d.rectangle((0, 0, int(W * prog), 8), fill=(34, 211, 238, 255))

    # 品牌 chip
    a = 200
    d.rounded_rectangle((60, 62, 60 + 460, 62 + 62), radius=31, fill=(15, 23, 42, 210),
                        outline=(34, 211, 238, 90), width=2)
    d.ellipse((78, 78, 106, 106), fill=(34, 211, 238, a))
    d.text((124, 78), 'OpenSteamTool Continue', font=font(28, bold=True), fill=(226, 232, 240, 230), anchor='lt')

    # 右侧版本 chip
    d.rounded_rectangle((W - 60 - 160, 62, W - 60, 62 + 62), radius=31, fill=(15, 23, 42, 210),
                        outline=(148, 163, 184, 90), width=2)
    d.text((W - 60 - 80, 78), 'v1.0.0', font=font(26, bold=True),
           fill=(203, 213, 225, 230), anchor='mt')


def draw_footer(d):
    d.text((W / 2, 1640), 'OpenSteamTool Continue · 社区续作', font=font(26),
           fill=(100, 116, 139, 200), anchor='mt')


def draw_caption(d, text, alpha):
    if not text:
        return
    f = font(42, bold=True)
    lines = wrap_text(d, text, f, 900)
    lh = 60
    block_h = len(lines) * lh + 48
    y0 = 1450 - block_h / 2
    d.rounded_rectangle((80, y0, W - 80, y0 + block_h), radius=24,
                        fill=(2, 6, 16, int(200 * alpha)))
    for i, line in enumerate(lines):
        d.text((W / 2, y0 + 20 + i * lh), line, font=f,
               fill=(241, 245, 249, int(255 * alpha)), anchor='mt')


def render_frame(t, with_caption=True):
    img = draw_bg(t)
    draw_particles(img, t)
    d = ImageDraw.Draw(img)
    draw_header(d, t)

    sc = find_scene(t)
    lt = t - sc['start']
    layer = Image.new('RGBA', (W, H), (0, 0, 0, 0))
    ld = ImageDraw.Draw(layer)
    SCENE_FUNCS[sc['idx']](ld, lt, sc)

    # 场景淡入淡出
    a_in = min(1.0, lt / 0.22)
    a_out = min(1.0, (sc['dur'] - lt) / 0.20)
    a = max(0.0, min(a_in, a_out))
    if a < 1.0:
        layer.putalpha(layer.getchannel('A').point(lambda p: int(p * a)))
    img = Image.alpha_composite(img, layer)

    d2 = ImageDraw.Draw(img)
    if with_caption:
        cap_a = min(1.0, lt / 0.3)
        draw_caption(d2, CAPTIONS.get(sc['idx'], ''), cap_a)
    draw_footer(d2)
    return img.convert('RGB')


# ── 音频 ─────────────────────────────────────────────────────
def read_wav_pcm(path):
    w = wave.open(path, 'rb')
    assert w.getnchannels() == 1 and w.getsampwidth() == 2, path
    rate = w.getframerate()
    data = w.readframes(w.getnframes())
    w.close()
    return rate, array.array('h', data)


def build_audio():
    rate = 22050
    total_frames = int(TOTAL * rate)
    speech = array.array('h', [0]) * total_frames

    for sc in SCENES:
        vp = sc['voice_path']
        if not os.path.exists(vp):
            continue
        r, data = read_wav_pcm(vp)
        if r != rate:
            # 简单重采样（只处理 22050）
            raise RuntimeError('voice rate mismatch: %d' % r)
        start = int((sc['start'] + SCENE_LEAD) * rate)
        for i, v in enumerate(data):
            idx = start + i
            if idx < total_frames:
                speech[idx] = v

    # 轻柔背景和弦（A 小调 → F → G → C，每 4 秒换一次）
    chords = [
        (110.0, 164.81, 220.0, 261.63),
        (87.31, 130.81, 174.61, 220.0),
        (98.0, 146.83, 196.0, 246.94),
        (130.81, 196.0, 261.63, 329.63),
    ]
    out = array.array('h', [0]) * total_frames
    for i in range(total_frames):
        t = i / rate
        chord = chords[int(t // 4.0) % len(chords)]
        local = t % 4.0
        env = min(1.0, local / 0.6) * min(1.0, (4.0 - local) / 0.6)
        pad = 0.0
        for f0 in chord:
            pad += math.sin(2 * math.pi * f0 * t)
        pad = pad / len(chord) * 0.07 * env   # 很轻的背景
        # 场景切换提示音（轻柔的铃声）
        chime = 0.0
        for sc in SCENES:
            dt = t - (sc['start'] + 0.05)
            if 0.0 <= dt < 0.5:
                chime += (math.sin(2 * math.pi * 1318.5 * dt) + 0.5 * math.sin(2 * math.pi * 1975.5 * dt)) * 0.10 * math.exp(-dt / 0.16)
        v = int((speech[i] / 32768.0 * 1.35 + pad + chime) * 32767)
        out[i] = max(-32768, min(32767, v))

    wav_path = os.path.join(VOICE_DIR, 'narration.wav')
    w = wave.open(wav_path, 'wb')
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(rate)
    w.writeframes(out.tobytes())
    w.close()
    return wav_path


# ── 封面 ─────────────────────────────────────────────────────
def make_cover():
    img = BG.copy().convert('RGBA')
    d = ImageDraw.Draw(img)
    pill(d, W / 2, 300, 'Steam 又更新了？', font(42, bold=True), RED,
         bg=(60, 20, 28, 240), border=(248, 113, 113, 200))
    d.text((W / 2, 430), '解锁工具', font=font(150, bold=True), fill=(WHITE[0], WHITE[1], WHITE[2], 255), anchor='mt')
    d.text((W / 2, 610), '续上了', font=font(180, bold=True), fill=(CYAN[0], CYAN[1], CYAN[2], 255), anchor='mt')

    d.rounded_rectangle((70, 890, 1010, 1130), radius=32, fill=(15, 23, 42, 230),
                        outline=(34, 211, 238, 180), width=4)
    d.text((W / 2, 920), '已适配最新 Steam', font=font(50, bold=True), fill=(WHITE[0], WHITE[1], WHITE[2], 255), anchor='mt')
    d.text((W / 2, 1000), '1797451042 · 一键安装 · 自动取码', font=font(36), fill=(MUTED[0], MUTED[1], MUTED[2], 255), anchor='mt')

    pill(d, W / 2, 1200, 'opensteamtool-continue', font(48, bold=True), CYAN,
         bg=(8, 47, 73, 240), border=(34, 211, 238, 200))
    d.text((W / 2, 1330), 'GitHub 开源免费 · Star 支持', font=font(40, bold=True), fill=(GREEN[0], GREEN[1], GREEN[2], 255), anchor='mt')
    d.text((W / 2, 1420), '仅供技术学习研究，请支持正版', font=font(30), fill=(MUTED[0], MUTED[1], MUTED[2], 220), anchor='mt')

    img.convert('RGB').save(OUT_COVER)
    print('[OK] cover ->', OUT_COVER)


# ── 主流程 ───────────────────────────────────────────────────
def main():
    preview = '--preview' in sys.argv
    make_cover()

    if preview:
        for name, t in [('s1', 2.2), ('s2', 4.5), ('s3', 14.0), ('s4', 24.0),
                        ('s5', 31.0), ('s6', 40.0), ('s7', 46.0)]:
            img = render_frame(min(t, TOTAL - 0.1))
            img.save(os.path.join(HERE, 'preview_%s.png' % name))
            print('[preview]', name)
        return

    wav_path = build_audio()
    print('[OK] narration ->', wav_path)

    ffmpeg = imageio_ffmpeg.get_ffmpeg_exe() if imageio_ffmpeg else 'ffmpeg'
    cmd = [
        ffmpeg, '-y', '-hide_banner', '-loglevel', 'error',
        '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', '%dx%d' % (W, H), '-r', str(FPS), '-i', '-',
        '-i', wav_path,
        '-c:v', 'libx264', '-preset', 'medium', '-crf', '19', '-pix_fmt', 'yuv420p',
        '-c:a', 'aac', '-b:a', '160k', '-shortest',
        '-movflags', '+faststart',
        OUT_MP4,
    ]
    proc = subprocess.Popen(cmd, stdin=subprocess.PIPE)
    n_frames = int(TOTAL * FPS)
    t0 = __import__('time').time()
    for i in range(n_frames):
        t = i / FPS
        img = render_frame(t)
        proc.stdin.write(img.tobytes())
        if i % 150 == 0:
            print('  frame %d/%d (%.0f%%)' % (i, n_frames, 100.0 * i / n_frames), flush=True)
    proc.stdin.close()
    rc = proc.wait()
    print('[OK] video ->', OUT_MP4, 'rc=%d, %.1fs' % (rc, __import__('time').time() - t0))


if __name__ == '__main__':
    main()
