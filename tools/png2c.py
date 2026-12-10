#!/usr/bin/env python3
"""A picture with transparency -> an ARGB8888 C array for LVGL (bytes B, G, R, A), cropped to what is drawn, centred
in a square and shrunk to size x size (premultiplied while shrinking, so the edges do not go dark).
Usage: python3 tools/png2c.py assets/art/glove.png ui/glove_art.c glove_art 80"""
import sys
from PIL import Image

src, out, name, size = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4])
im = Image.open(src).convert("RGBA")
alpha = im.getchannel("A").point(lambda v: v if v >= 8 else 0)  # generators leave faint specks far from the picture
im.putalpha(alpha)
im = im.crop(alpha.getbbox())
side = max(im.size)
sq = Image.new("RGBA", (side, side), (0, 0, 0, 0))
sq.paste(im, ((side - im.width) // 2, (side - im.height) // 2))
im = sq.convert("RGBa").resize((size, size), Image.LANCZOS).convert("RGBA")
px = im.tobytes()
data = bytearray()
for i in range(0, len(px), 4):
    data += bytes((px[i + 2], px[i + 1], px[i], px[i + 3]))
rows = [", ".join(f"0x{v:02X}" for v in data[i:i + 24]) for i in range(0, len(data), 24)]
with open(out, "w") as f:
    f.write(f"/* {src} at {size}x{size}, ARGB8888 (B, G, R, A). Made by tools/png2c.py: edit the picture, not this. */\n")
    f.write("#include <stdint.h>\n\n")
    f.write(f"const int {name}_size = {size};\n")
    f.write(f"const uint8_t {name}[{size} * {size} * 4] = {{\n    " + ",\n    ".join(rows) + "\n};\n")
