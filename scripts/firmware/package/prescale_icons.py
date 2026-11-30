#!/usr/bin/env python3
"""Pre-scale the Home tile icons into LVGL RGB565A8 .bin files beside their PNGs.

usage: prescale_icons.py THEME2_DIR --px N

Writes launcher/music.132x132.bin next to launcher/music.png, sized exactly as
the player draws it on the Home screen (longest edge N px). The player loads the
.bin when it exists and has that size, so the first Home frame needs no PNG
decode and no scaling; otherwise it keeps using the PNG. Run by repack_upt.sh on
the image root. Needs Pillow.
"""
import argparse
import os
import struct
import sys

from PIL import Image

HOME_ICONS = [f"launcher/{n}{s}.png"
              for n in ("music", "stream_media", "wireless", "book", "sys_set", "dac")
              for s in ("", "_s")]
RGB565A8 = 0x14


def drawn_size(w, h, px):
    """The player's size: scale = 256*px/longest edge, sizes truncated."""
    scale = px * 256 // max(w, h)
    return w * scale // 256, h * scale // 256


def prescale(path, px):
    img = Image.open(path).convert("RGBA")
    w, h = drawn_size(*img.size, px)
    # Scale on premultiplied colour so transparent edges do not bleed their RGB in.
    small = img.convert("RGBa").resize((w, h), Image.LANCZOS).convert("RGBA")
    rgb, alpha = bytearray(), bytearray()
    raw = small.tobytes()
    for r, g, b, a in zip(raw[0::4], raw[1::4], raw[2::4], raw[3::4]):
        v = ((r * 31 + 127) // 255 << 11) | ((g * 63 + 127) // 255 << 5) | ((b * 31 + 127) // 255)
        rgb += struct.pack("<H", v)
        alpha.append(a)
    # LVGL header: magic, cf, flags, w, h, stride (bytes per colour row), reserved.
    header = struct.pack("<BBHHHHH", 0x19, RGB565A8, 0, w, h, w * 2, 0)
    return w, h, header + bytes(rgb) + bytes(alpha)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("theme_dir")
    ap.add_argument("--px", type=int, required=True)
    args = ap.parse_args()
    for rel in HOME_ICONS:
        src = os.path.join(args.theme_dir, rel)
        if not os.path.exists(src):
            print(f"skip {rel}: missing", file=sys.stderr)
            continue
        w, h, data = prescale(src, args.px)
        out = f"{src[:-4]}.{w}x{h}.bin"
        with open(out, "wb") as f:
            f.write(data)
        print(f"{out}: {len(data)} bytes")


if __name__ == "__main__":
    main()
