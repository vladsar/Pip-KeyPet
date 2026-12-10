#!/usr/bin/env python3
"""The aquarium's pictures -> ui/aqua_bg.c, ui/aqua_fish.c, ui/aqua_front.c (declared in ui/art.h).
Edit the pictures in assets/art/aqua, then run: python3 tools/aqua2c.py
  bg.png                 the scene behind the fish (any size; cropped square, shrunk to 466 px; RGB565)
  fish0.png .. fish2.png three fish, side view, FACING RIGHT, transparent around them (cropped, 180 px wide; ARGB8888)
                         fish0 swims nearest, fish2 farthest
  front.png (optional)   plants in front of the fish, transparent elsewhere (466 px square; RGB565 + an alpha plane)
Each output stays a separate file of a few MB (the web uploader takes 3.8 MB at a time)."""
import os, sys
from PIL import Image

src = sys.argv[1] if len(sys.argv) > 1 else "assets/art/aqua"
SCR, FISH_W = 466, 180
HEAD = "/* Made by tools/aqua2c.py from assets/art/aqua: edit the pictures, not this. */\n#include <stdint.h>\n#include <stddef.h>\n\n"

def square(im):
    s = min(im.size)
    return im.crop(((im.width - s) // 2, (im.height - s) // 2, (im.width + s) // 2, (im.height + s) // 2))

def rows(data):
    return "\n".join(",".join(f"0x{v:02X}" for v in data[i:i + 40]) + "," for i in range(0, len(data), 40))

def rgb565(px, step):
    data = bytearray()
    for i in range(0, len(px), step):
        v = (px[i] >> 3) << 11 | (px[i + 1] >> 2) << 5 | px[i + 2] >> 3
        data += bytes((v & 255, v >> 8))
    return data

def cutout(im):
    im = im.convert("RGBA")
    a = im.getchannel("A").point(lambda v: v if v >= 8 else 0)  # generators leave faint specks
    im.putalpha(a)
    return im.crop(a.getbbox())

def shrink(im, w, h):  # premultiplied, so the edges do not go dark
    return im.convert("RGBa").resize((w, h), Image.LANCZOS).convert("RGBA")

bg = square(Image.open(os.path.join(src, "bg.png")).convert("RGB")).resize((SCR, SCR), Image.LANCZOS)
with open("ui/aqua_bg.c", "w") as f:
    f.write(HEAD + f"const uint8_t aqua_bg[{SCR} * {SCR} * 2] = {{ /* RGB565, little-endian */\n{rows(rgb565(bg.tobytes(), 3))}\n}};\n")

with open("ui/aqua_fish.c", "w") as f:
    f.write(HEAD)
    hs = []
    for i in range(3):
        im = cutout(Image.open(os.path.join(src, f"fish{i}.png")))
        h = max(1, round(im.height * FISH_W / im.width))
        px = shrink(im, FISH_W, h).tobytes()
        data = bytearray()
        for k in range(0, len(px), 4):
            data += bytes((px[k + 2], px[k + 1], px[k], px[k + 3]))
        hs.append(h)
        f.write(f"static const uint8_t fish{i}[{FISH_W} * {h} * 4] = {{ /* ARGB8888: B, G, R, A */\n{rows(data)}\n}};\n\n")
    f.write("const uint8_t *const aqua_fish[3] = {fish0, fish1, fish2};\n")
    f.write(f"const int aqua_fish_w = {FISH_W}, aqua_fish_h[3] = {{{', '.join(map(str, hs))}}};\n")

front = os.path.join(src, "front.png")
with open("ui/aqua_front.c", "w") as f:
    f.write(HEAD)
    if os.path.exists(front):
        im = shrink(square(Image.open(front).convert("RGBA")), SCR, SCR)
        px = im.tobytes()
        data = rgb565(px, 4) + bytes(px[3::4])
        f.write(f"static const uint8_t front[{SCR} * {SCR} * 3] = {{ /* RGB565A8: the colours, then the alpha plane */\n{rows(data)}\n}};\n")
        f.write("const uint8_t *const aqua_front = front;\n")
    else:
        f.write("const uint8_t *const aqua_front = NULL; /* no front.png */\n")
