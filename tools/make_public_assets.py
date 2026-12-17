"""Generate the public build's original clock atlas and opening chimes."""

import math
import struct
from pathlib import Path

from PIL import Image, ImageDraw

PROJECT_ROOT = Path(__file__).resolve().parents[1]
MAIN = PROJECT_ROOT / "main"


def make_clock_atlas() -> None:
    segments = {
        0: "abcdef",
        1: "bc",
        2: "abged",
        3: "abgcd",
        4: "fgbc",
        5: "afgcd",
        6: "afgecd",
        7: "abc",
        8: "abcdefg",
        9: "abfgcd",
        10: "",
        11: "g",
    }
    shapes = {
        "a": (21, 5, 75, 17),
        "g": (21, 58, 75, 70),
        "d": (21, 111, 75, 123),
        "f": (10, 12, 22, 61),
        "b": (74, 12, 86, 61),
        "e": (10, 67, 22, 116),
        "c": (74, 67, 86, 116),
    }
    atlas = bytearray()
    for glyph in range(12):
        image = Image.new("L", (384, 512), 0)
        draw = ImageDraw.Draw(image)
        if glyph == 10:
            draw.rounded_rectangle((168, 152, 216, 200), radius=24, fill=255)
            draw.rounded_rectangle((168, 312, 216, 360), radius=24, fill=255)
        else:
            for name, box in shapes.items():
                if name in segments[glyph]:
                    draw.rounded_rectangle(
                        tuple(value * 4 for value in box), radius=20, fill=255
                    )
        atlas.extend(image.resize((96, 128), Image.Resampling.LANCZOS).tobytes())
    (MAIN / "clock_digits.bin").write_bytes(atlas)


def make_chime(path: Path, notes: list[tuple[int, float]]) -> None:
    sample_rate = 16_000
    frames = bytearray()
    for frequency, duration in notes:
        sample_count = int(sample_rate * duration)
        for index in range(sample_count):
            fade = min(1.0, index / 240, (sample_count - index) / 600)
            sample = int(
                7_800
                * max(0.0, fade)
                * math.sin(2 * math.pi * frequency * index / sample_rate)
            )
            frames.extend(struct.pack("<hh", sample, sample))
    path.write_bytes(frames)


def main() -> None:
    MAIN.mkdir(exist_ok=True)
    make_clock_atlas()
    make_chime(MAIN / "morning.pcm", [(660, 0.20), (880, 0.28), (1047, 0.36)])
    make_chime(MAIN / "noon.pcm", [(784, 0.20), (988, 0.28), (1175, 0.36)])


if __name__ == "__main__":
    main()
