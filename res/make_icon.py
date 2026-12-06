"""Draws res/app.ico: a white Claude-style starburst on a terracotta rounded square. Needs Pillow.
Run: python res/make_icon.py"""
import math
import os
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
S = 1024  # drawn large, Pillow scales it down for each icon size
img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
d = ImageDraw.Draw(img)
d.rounded_rectangle([0, 0, S - 1, S - 1], radius=S * 0.22, fill=(217, 119, 87, 255))  # Claude terracotta

c = S / 2
# Tapered rays of slightly uneven length, like the hand-drawn Claude mark.
lengths = [0.40, 0.33, 0.38, 0.31, 0.40, 0.34, 0.37, 0.30, 0.39, 0.33, 0.38, 0.32]
for i, length in enumerate(lengths):
    a = math.radians(i * 360 / len(lengths) - 90)
    tip = (c + math.cos(a) * S * length, c + math.sin(a) * S * length)
    w = S * 0.07
    d.line([(c, c), tip], fill="white", width=int(w))
    d.ellipse([tip[0] - w / 2, tip[1] - w / 2, tip[0] + w / 2, tip[1] + w / 2], fill="white")  # rounded end
d.ellipse([c - S * 0.07, c - S * 0.07, c + S * 0.07, c + S * 0.07], fill="white")

img.save(os.path.join(HERE, "app.ico"), sizes=[(16, 16), (20, 20), (24, 24), (32, 32), (48, 48), (64, 64), (256, 256)])
img.resize((256, 256), Image.LANCZOS).save(os.path.join(HERE, "app_preview.png"))

# README banner: the icon and the name on a dark card (assets/banner.png)
from PIL import ImageFont
W, H = 1040, 260
banner = Image.new("RGBA", (W, H), (0, 0, 0, 0))
b = ImageDraw.Draw(banner)
b.rounded_rectangle([0, 0, W - 1, H - 1], radius=36, fill=(32, 33, 38, 255))
banner.alpha_composite(img.resize((170, 170), Image.LANCZOS), (45, 45))
title = ImageFont.truetype("C:/Windows/Fonts/seguisb.ttf", 64)
sub = ImageFont.truetype("C:/Windows/Fonts/segoeui.ttf", 30)
b.text((250, 62), "Claude Usage Monitor", font=title, fill=(242, 242, 242))
b.text((252, 150), "Seu uso do Claude na barra de tarefas", font=sub, fill=(170, 170, 170))
os.makedirs(os.path.join(HERE, "..", "assets"), exist_ok=True)
banner.save(os.path.join(HERE, "..", "assets", "banner.png"))
