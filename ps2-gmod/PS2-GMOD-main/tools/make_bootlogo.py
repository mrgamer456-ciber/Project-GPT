"""Draws the disc's boot logo: the image the PS2 BIOS shows on its start-up screen, where retail discs
have the "PlayStation 2" logo. Without one the BIOS shows a white box.

    python3 make_bootlogo.py [out.raw]

Writes 384x64 8-bit greyscale (the NTSC logo size; 0 black, 255 white) to tools/bootlogo.raw, plus
bootlogo.png to look at. mkiso.py scrambles it into the disc's first 12 sectors.
"""

import os
import sys

from PIL import Image, ImageDraw, ImageFont

W, H = 384, 64
FONTS = {
    "bold": ["/mnt/c/Windows/Fonts/tahomabd.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"],
    "regular": ["/mnt/c/Windows/Fonts/tahoma.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"],
}


def font(kind, size):
    for p in FONTS[kind]:
        if os.path.exists(p):
            return ImageFont.truetype(p, size)
    raise FileNotFoundError(f"no {kind} font found")


def centred(draw, y, text, f, fill):
    box = draw.textbbox((0, 0), text, font=f)
    draw.text(((W - (box[2] - box[0])) // 2 - box[0], y - box[1]), text, font=f, fill=fill)


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, "bootlogo.raw")
    img = Image.new("L", (W, H), 0)
    d = ImageDraw.Draw(img)
    centred(d, 4, "PS2GMOD", font("bold", 40), 255)
    centred(d, 48, "by Retcon", font("regular", 13), 190)
    with open(out, "wb") as f:
        f.write(img.tobytes())
    img.save(os.path.splitext(out)[0] + ".png")
    print(f"{out}: {W}x{H}")


if __name__ == "__main__":
    main()
