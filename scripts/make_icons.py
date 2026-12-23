#!/usr/bin/env python3
"""Makes the icons of the program from the one of the mobile app.
usage: make_icons.py PATH_TO_RootlessJamesDSP   (needs rsvg-convert and Pillow)"""
import io
import pathlib
import subprocess
import sys
from PIL import Image

source = pathlib.Path(sys.argv[1]) / "img/icon_no_shadow.svg"
out = pathlib.Path(__file__).resolve().parent.parent / "app/res"
out.mkdir(exist_ok=True)
big = Image.open(io.BytesIO(subprocess.run(["rsvg-convert", "-w", "1024", "-h", "1024", source], check=True, capture_output=True).stdout)).convert("RGBA")
big = big.crop(big.getbbox())
side = max(big.size)
square = Image.new("RGBA", (side, side))
square.paste(big, ((side - big.width) // 2, (side - big.height) // 2))
sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]


def save(image, name):
    layers = [image.resize((s, s), Image.LANCZOS) for s in sizes]
    layers[-1].save(out / name, sizes=[(s, s) for s in sizes], append_images=layers[:-1])


save(square, "app.ico")
grey = square.convert("LA").convert("RGBA")  # sound not processed
save(grey, "off.ico")
square.resize((256, 256), Image.LANCZOS).save(out / "icon.png")
