"""Measures CHud's help box in a frame: the box's rectangle and its text's bounding box, so a frame
of the original and one of the port can be compared (bug 126: the text's padding).

The box is translucent black, so its colour follows what is behind it: the frame has to show the
sky behind the box (the help box shots of tools/capture_original.ps1 and the port's capture at
Grove Street at noon do). From --seed (a point inside the box, away from the text) the box's
edges are the first sky pixels (blue well above red) along the seed's row and column; the text is
the grey pixels inside (bright, blue close to red). Sizes are printed in pixels and in the
640 x 448 units CHud::DrawHelpText works in.

Usage: python tools/measure_help_box.py <frame.png|bmp> [--seed X,Y] [--text-min 400]
"""
import argparse
from PIL import Image


def sky(p):
    return p[2] - p[0] > 80 and p[2] > 150


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('frame')
    parser.add_argument('--seed', default='0.0586,0.108', help='a point inside the box, as fractions of the frame')
    parser.add_argument('--text-min', type=int, default=400)
    args = parser.parse_args()
    image = Image.open(args.frame).convert('RGB')
    width, height = image.size
    pixels = image.load()
    fx, fy = (float(v) for v in args.seed.split(','))
    sx0, sy0 = int(fx * width), int(fy * height)
    if sky(pixels[sx0, sy0]):
        print('the seed is not inside the box', pixels[sx0, sy0])
        return

    def walk(dx, dy):
        x, y = sx0, sy0
        while 0 <= x + dx < width and 0 <= y + dy < height and not sky(pixels[x + dx, y + dy]):
            x, y = x + dx, y + dy
        return x if dx else y

    left, right, top, bottom = walk(-1, 0), walk(1, 0), walk(0, -1), walk(0, 1)
    text = [(x, y) for y in range(top, bottom + 1) for x in range(left, right + 1)
            if sum(pixels[x, y]) > args.text_min and abs(pixels[x, y][2] - pixels[x, y][0]) < 40]
    sx, sy = width / 640.0, height / 448.0
    print(f'frame {width}x{height}')
    print(f'box   x {left}..{right}, y {top}..{bottom}  ({left / sx:.2f}..{right / sx:.2f}, {top / sy:.2f}..{bottom / sy:.2f} in 640x448)')
    if text:
        tl, tr = min(p[0] for p in text), max(p[0] for p in text)
        tt, tb = min(p[1] for p in text), max(p[1] for p in text)
        print(f'text  x {tl}..{tr}, y {tt}..{tb}  (height {(tb - tt) / sy:.2f})')
        print(f'padding left {(tl - left) / sx:.2f}, right {(right - tr) / sx:.2f}, top {(tt - top) / sy:.2f}, '
              f'bottom {(bottom - tb) / sy:.2f} (640x448 units)')


if __name__ == '__main__':
    main()
