"""Build the 20 px screen font and the Tencent quote name conversion table."""

import argparse
from pathlib import Path
import struct

from fontTools.ttLib import TTFont
from PIL import ImageFont


def make_font(source: Path, target: Path) -> None:
    with TTFont(source) as ttf:
        chars = sorted(cp for cp in ttf.getBestCmap() if cp >= 32 and cp != 127)
    font = ImageFont.truetype(str(source), 20)
    descriptors = bytearray()
    bitmaps = bytearray()
    for codepoint in chars:
        char = chr(codepoint)
        mask, (left, top) = font.getmask2(char, mode="L", anchor="ls")
        width, height = mask.size
        step = (width + 3) // 4
        packed = bytearray(step * height)
        for i, opacity in enumerate(mask):
            y, x = divmod(i, width)
            packed[y * step + x // 4] |= ((opacity + 42) // 85) << (6 - 2 * (x % 4))
        advance = round(font.getlength(char))
        descriptors.extend(struct.pack("<IIBBBbbx", codepoint, len(bitmaps), advance, width,
                                       height, left, -top - height))
        bitmaps.extend(packed)
    target.write_bytes(struct.pack("<I", len(chars)) + descriptors + bitmaps)


def make_gbk(target: Path) -> None:
    lookup = bytearray()
    for lead in range(0x81, 0xFF):
        for tail in range(0x40, 0xFF):
            if tail == 0x7F:
                continue
            try:
                codepoint = ord(bytes((lead, tail)).decode("gbk"))
            except UnicodeDecodeError:
                codepoint = 0
            lookup.extend(struct.pack("<H", codepoint))
    target.write_bytes(lookup)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("font", type=Path, help="NotoSansCJKsc-Regular.otf")
    args = parser.parse_args()
    main = Path(__file__).resolve().parents[1] / "main"
    make_font(args.font, main / "stock_font.bin")
    make_gbk(main / "gbk_table.bin")
