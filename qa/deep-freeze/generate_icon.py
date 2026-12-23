# SPDX-License-Identifier: GPL-3.0-only
"""Builds deepfreeze.ico and the SVG icon from program_info/deepfreeze-kitten.png.

The 64x64 PNG is the editable source. Run from the repository root; needs Pillow.
"""
import base64
import io
from pathlib import Path

from PIL import Image, ImageDraw

INFO = Path("program_info")
SIZES = (16, 20, 24, 32, 40, 48, 64, 96, 128, 256)


def icon(kitten, size):
    whole = size % kitten.width == 0
    image = kitten.resize((size, size), Image.NEAREST if whole else Image.LANCZOS).convert("RGBA")
    mask = Image.new("L", (size * 8, size * 8))
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, size * 8 - 1, size * 8 - 1), size * 8 // 5, fill=255)
    image.putalpha(mask.resize((size, size), Image.LANCZOS))
    return image


def main():
    kitten = Image.open(INFO / "deepfreeze-kitten.png").convert("RGB")
    frames = [icon(kitten, size) for size in SIZES]
    frames[-1].save(INFO / "deepfreeze.ico", sizes=[(s, s) for s in SIZES], append_images=frames[:-1])
    png = io.BytesIO()
    frames[-1].save(png, "PNG", optimize=True)
    svg = (
        '<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" '
        'width="256" height="256" viewBox="0 0 256 256" role="img">\n'
        "  <title>Deep Freeze</title>\n"
        '  <image width="256" height="256" xlink:href="data:image/png;base64,'
        + base64.b64encode(png.getvalue()).decode()
        + '"/>\n</svg>\n'
    )
    (INFO / "io.github.BrainMcLore.DeepFreeze.svg").write_text(svg, encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
