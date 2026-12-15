"""Draws the EdgeCross app icon into ui/build-resources.

Two screens side by side with an arrow crossing the edge between them. The
installers take icon.png (Ubuntu) and icon.ico (Windows) from there. Run it
again after changing the drawing: python3 tools/make_icon.py
"""

from pathlib import Path

from PIL import Image, ImageDraw

SIZE = 1024
OUT = Path(__file__).resolve().parent.parent / 'ui' / 'build-resources'

BACKGROUND = (30, 64, 124)
SCREEN = (235, 242, 252)
ARROW = (255, 176, 32)


def draw(size: int) -> Image.Image:
    image = Image.new('RGBA', (size, size), (0, 0, 0, 0))
    pen = ImageDraw.Draw(image)

    def at(value: float) -> int:
        return round(value * size)

    pen.rounded_rectangle((0, 0, size - 1, size - 1), radius=at(0.2), fill=BACKGROUND)
    # Two screens with a gap between them: the edge EdgeCross crosses.
    pen.rounded_rectangle((at(0.12), at(0.28), at(0.46), at(0.66)), radius=at(0.04), fill=SCREEN)
    pen.rounded_rectangle((at(0.54), at(0.28), at(0.88), at(0.66)), radius=at(0.04), fill=SCREEN)
    # Stands under them.
    pen.rectangle((at(0.26), at(0.66), at(0.32), at(0.74)), fill=SCREEN)
    pen.rectangle((at(0.68), at(0.66), at(0.74), at(0.74)), fill=SCREEN)
    pen.rounded_rectangle((at(0.2), at(0.73), at(0.38), at(0.77)), radius=at(0.02), fill=SCREEN)
    pen.rounded_rectangle((at(0.62), at(0.73), at(0.8), at(0.77)), radius=at(0.02), fill=SCREEN)
    # An arrow from the left screen to the right one.
    pen.rectangle((at(0.24), at(0.435), at(0.64), at(0.505)), fill=ARROW)
    pen.polygon([(at(0.62), at(0.36)), (at(0.78), at(0.47)), (at(0.62), at(0.58))], fill=ARROW)
    return image


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    big = draw(SIZE)
    big.resize((512, 512), Image.LANCZOS).save(OUT / 'icon.png')
    sizes = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)]
    big.resize((256, 256), Image.LANCZOS).save(OUT / 'icon.ico', sizes=sizes)


if __name__ == '__main__':
    main()
