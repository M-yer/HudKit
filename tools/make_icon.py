#!/usr/bin/env python3
"""Draw art/icon.png: a HUD heart being resized above a hotbar, as 32x32 pixel art scaled up 8 times.

Usage: python3 tools/make_icon.py   (needs Pillow)
"""
from pathlib import Path

from PIL import Image, ImageColor, ImageDraw

SIZE, SCALE = 32, 8
PALETTE = {
    "k": "#1b1020", "r": "#e8202a", "d": "#a80f22", "p": "#ff7a78", "w": "#ffffff",
    "g": "#45f08a", "e": "#0f8f4a",
}
HEART = """
..kkk...kkk..
.krrrk.krrrk.
krpprrkrrrrdk
krpwrrrrrrrdk
krprrrrrrrrdk
krrrrrrrrrrdk
.krrrrrrrrdk.
..krrrrrrdk..
...krrrrdk...
....krrdk....
.....kdk.....
......k......
"""
CURSOR = """
kk.....
kwk....
kwwk...
kwwwk..
kwwwwk.
kwwwwwk
kwwkkkk
kkk....
"""


def paste(image, sprite, left, top):
    for y, row in enumerate(sprite.split()):
        for x, key in enumerate(row):
            if key != ".":
                image.putpixel((left + x, top + y), ImageColor.getrgb(PALETTE[key]))


def draw():
    image = Image.new("RGB", (SIZE, SIZE))
    pen = ImageDraw.Draw(image)
    for y in range(SIZE):  # three flat sky bands
        pen.line((0, y, SIZE, y), fill=("#2f6fe0", "#3d86f0", "#57a3fa")[min(y // 9, 2)])

    pen.rectangle((6, 2, 24, 19), outline=PALETTE["e"])
    pen.rectangle((5, 1, 23, 18), outline=PALETTE["g"])
    paste(image, HEART, 8, 4)
    for x, y in ((5, 1), (23, 1), (5, 18), (23, 18)):
        pen.rectangle((x - 1, y - 1, x + 1, y + 1), fill=PALETTE["w"], outline=PALETTE["e"])

    pen.rectangle((1, 24, 29, 31), fill=PALETTE["k"])
    for left in (2, 9, 16, 23):
        pen.rectangle((left, 25, left + 6, 30), fill="#c6c6c6")
        pen.rectangle((left + 1, 26, left + 6, 30), fill="#8b8b8b")
        pen.line((left + 6, 25, left + 6, 30), fill=PALETTE["k"])
    paste(image, CURSOR, 23, 17)
    return image.resize((SIZE * SCALE,) * 2, Image.Resampling.NEAREST)


if __name__ == "__main__":
    draw().save(Path(__file__).parent.parent / "art" / "icon.png", optimize=True)
