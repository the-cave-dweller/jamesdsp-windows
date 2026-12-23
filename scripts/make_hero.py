#!/usr/bin/env python3
"""Joins captures of the program into docs/img/hero.png.
usage: make_hero.py CAPTURE.png...   (all of the same size)"""
import pathlib
import sys
from PIL import Image, ImageDraw, ImageFilter

shots = [Image.open(p).convert("RGB") for p in sys.argv[1:]]
w, h = shots[0].size
gap, margin, radius = w // 9, w // 7, w // 18
out = Image.new("RGB", (len(shots) * w + (len(shots) - 1) * gap + 2 * margin, h + 2 * margin), "#3b2f63")
mask = Image.new("L", (w, h))
ImageDraw.Draw(mask).rounded_rectangle((0, 0, w - 1, h - 1), radius, fill=255)
for i, shot in enumerate(shots):
    x, y = margin + i * (w + gap), margin
    shadow = Image.new("L", out.size)
    shadow.paste(mask.point(lambda v: v // 2), (x, y + gap // 5))
    out.paste("#120c24", mask=shadow.filter(ImageFilter.GaussianBlur(gap // 4)))
    out.paste(shot, (x, y), mask)
out = out.resize((1840, out.height * 1840 // out.width), Image.LANCZOS)
target = pathlib.Path(__file__).resolve().parent.parent / "docs/img/hero.png"
out.quantize(256, dither=Image.Dither.NONE).save(target, optimize=True)
