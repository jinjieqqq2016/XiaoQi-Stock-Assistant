#!/usr/bin/env python3
"""生成朋友圈宣传图：去背景实拍设备 + 深色排版。

依赖：promo/cutout/*.png（整机，含挂绳）与 promo/cutout_disc/*.png（纯圆盘）
用法：python3 promo/make_posters.py
输出：promo/朋友圈-竖版主图.png、promo/朋友圈-功能方图.png
"""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parent.parent
FULL = ROOT / "promo" / "cutout"
DISC = ROOT / "promo" / "cutout_disc"
OUT = ROOT / "promo"

FONT_PATH = "/System/Library/Fonts/Hiragino Sans GB.ttc"
W3, W6 = 0, 2

BG_TOP = (8, 9, 11)
BG_BOTTOM = (17, 19, 22)
INK = (247, 248, 250)
DIM = (132, 140, 150)
TEAL = (52, 211, 190)
ROSE = (245, 118, 146)

TILES = [
    ("02-分钟K线-实机.png", "1 分钟 K 线", "日线 / 三股同屏"),
    ("03-个股新闻-实机.png", "个股新闻", "标题 · 来源 · 摘要"),
    ("05-待机时钟-实机.png", "待机时钟", "短按电源键切换"),
]


def font(size, weight=W6):
    return ImageFont.truetype(FONT_PATH, size, index=weight)


def vertical_gradient(w, h, top, bottom):
    img = Image.new("RGB", (w, h), top)
    d = ImageDraw.Draw(img)
    for y in range(h):
        t = y / max(h - 1, 1)
        d.line([(0, y), (w, y)], fill=tuple(int(top[i] + (bottom[i] - top[i]) * t) for i in range(3)))
    return img


def add_glow(img, center, radius, color, strength):
    w, h = img.size
    mask = Image.new("L", (w, h), 0)
    cx, cy = center
    ImageDraw.Draw(mask).ellipse([cx - radius, cy - radius, cx + radius, cy + radius], fill=strength)
    mask = mask.filter(ImageFilter.GaussianBlur(radius * 0.7))
    return Image.composite(Image.new("RGB", (w, h), color), img, mask)


def draw_tracked(draw, y, text, fnt, fill, tracking=0):
    widths = [draw.textlength(ch, font=fnt) for ch in text]
    total = sum(widths) + tracking * (len(text) - 1)
    x = (draw.im.size[0] - total) / 2
    for ch, cw in zip(text, widths):
        draw.text((x, y), ch, font=fnt, fill=fill)
        x += cw + tracking


def soft_shadow(base, center_x, bottom_y, width, alpha=140):
    layer = Image.new("RGBA", base.size, (0, 0, 0, 0))
    sw, sh = width * 0.72, width * 0.11
    ImageDraw.Draw(layer).ellipse(
        [center_x - sw / 2, bottom_y - sh, center_x + sw / 2, bottom_y + sh * 0.2], fill=(0, 0, 0, alpha)
    )
    base.alpha_composite(layer.filter(ImageFilter.GaussianBlur(width * 0.06)))


def paste_scaled(base, path, center_x, top_y, width, shadow=True, ring=None):
    dev = Image.open(path).convert("RGBA")
    scale = width / dev.width
    dev = dev.resize((width, int(dev.height * scale)), Image.LANCZOS)
    if shadow:
        soft_shadow(base, center_x, top_y + dev.height * 0.99, width)
    base.alpha_composite(dev, (int(center_x - dev.width / 2), int(top_y)))
    if ring:
        d = ImageDraw.Draw(base)
        d.ellipse([center_x - width / 2, top_y, center_x + width / 2, top_y + width],
                  outline=ring, width=2)
    return dev


def hero_card():
    W, H = 1080, 1440
    img = vertical_gradient(W, H, BG_TOP, BG_BOTTOM)
    img = add_glow(img, (W // 2, 800), 460, (16, 62, 58), 108).convert("RGBA")
    d = ImageDraw.Draw(img)

    draw_tracked(d, 84, "OPEN SOURCE FIRMWARE  ·  ESP32-S3", font(22, W3), (104, 114, 124), tracking=3.6)
    draw_tracked(d, 138, "圆盯", font(104), INK, tracking=14)
    draw_tracked(d, 286, "DOTWATCH", font(22, W3), TEAL, tracking=9)
    sub = "把一块 1.75 英寸圆屏，放上桌当看盘窗口"
    d.text(((W - d.textlength(sub, font=font(32, W3))) / 2, 338), sub, font=font(32, W3), fill=(190, 197, 206))

    paste_scaled(img, FULL / "01-自选行情-实机.png", W / 2, 430, 686)

    d = ImageDraw.Draw(img)
    y = 1236
    cols = [("A 股 · 美股", "实时报价", TEAL), ("20 只自选", "左右滑切换", INK), ("涨跌提醒", "到价响铃", ROSE)]
    slot = W // 3
    for i, (text, label, color) in enumerate(cols):
        cx = slot * i + slot / 2
        d.text((cx - d.textlength(text, font=font(32)) / 2, y), text, font=font(32), fill=color)
        d.text((cx - d.textlength(label, font=font(19, W3)) / 2, y + 52), label, font=font(19, W3), fill=DIM)

    repo = "github.com/jinjieqqq2016/XiaoQi-Stock-Assistant"
    d.text(((W - d.textlength(repo, font=font(21, W3))) / 2, 1332), repo, font=font(21, W3), fill=TEAL)

    d.line([(150, 1372), (W - 150, 1372)], fill=(255, 255, 255, 24), width=1)
    foot = "ESP32-S3-Touch-AMOLED-1.75C  ·  466×466  ·  Apache-2.0"
    d.text(((W - d.textlength(foot, font=font(21, W3))) / 2, 1396), foot, font=font(21, W3), fill=(116, 124, 134))

    path = OUT / "朋友圈-竖版主图.png"
    img.convert("RGB").save(path)
    return path


def feature_square():
    W = H = 1080
    img = vertical_gradient(W, H, BG_TOP, BG_BOTTOM)
    img = add_glow(img, (W // 2, 400), 420, (16, 62, 58), 96).convert("RGBA")
    d = ImageDraw.Draw(img)

    draw_tracked(d, 110, "DOTWATCH  ·  REAL DEVICE  ·  466×466 AMOLED", font(20, W3), TEAL, tracking=4.0)
    d.text(((W - d.textlength("一块圆屏，三种看盘姿势", font=font(60))) / 2, 152), "一块圆屏，三种看盘姿势",
           font=font(60), fill=INK)

    size = 296
    gap = 34
    x = (W - (size * 3 + gap * 2)) / 2
    top = 282
    for name, caption, note in TILES:
        paste_scaled(img, DISC / name, x + size / 2, top, size, shadow=True)
        d = ImageDraw.Draw(img)
        d.text((x + (size - d.textlength(caption, font=font(31))) / 2, top + size + 34), caption,
               font=font(31), fill=INK)
        d.text((x + (size - d.textlength(note, font=font(19, W3))) / 2, top + size + 82), note,
               font=font(19, W3), fill=DIM)
        x += size + gap

    d = ImageDraw.Draw(img)
    line = "左右滑看自选   ·   点开看走势   ·   到价响铃"
    d.text(((W - d.textlength(line, font=font(28, W3))) / 2, 756), line, font=font(28, W3), fill=(203, 210, 219))

    d.line([(150, 838), (W - 150, 838)], fill=(255, 255, 255, 24), width=1)
    tag = "开源固件 · 可自行编译烧录 · 配网和自选在手机网页上改"
    d.text(((W - d.textlength(tag, font=font(22, W3))) / 2, 866), tag, font=font(22, W3), fill=DIM)
    repo = "github.com/jinjieqqq2016/XiaoQi-Stock-Assistant"
    d.text(((W - d.textlength(repo, font=font(23, W3))) / 2, 904), repo, font=font(23, W3), fill=TEAL)
    note = "仓库名沿用上游  ·  产品与固件品牌：圆盯 DotWatch"
    d.text(((W - d.textlength(note, font=font(17, W3))) / 2, 940), note, font=font(17, W3), fill=DIM)

    disclaimer = "行情数据来自第三方公开接口 · 仅供个人参考，不构成投资建议"
    d.text(((W - d.textlength(disclaimer, font=font(18, W3))) / 2, 982), disclaimer, font=font(18, W3), fill=(96, 104, 114))

    path = OUT / "朋友圈-功能方图.png"
    img.convert("RGB").save(path)
    return path


if __name__ == "__main__":
    for p in (hero_card(), feature_square()):
        print(p, Image.open(p).size)
