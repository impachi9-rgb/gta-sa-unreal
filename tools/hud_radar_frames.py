"""Says in which captured frames the HUD radar is drawn (bug 147: FLASH_HUD_OBJECT 8).

The radar disc is drawn black under the map (CRadar::DrawRadarMask, 640 x 448 layout x 40..130,
y 345..420); with the radar skipped that area shows the 3D view. A frame counts as "radar" when
more than 10 % of the area is near-black.

    python tools/hud_radar_frames.py <screenshot folder> <capture name>

reads <name>.png and <name>_burst_NN.png (tools/run_one_offscreen.ps1 with -SaBootstrapCapture
-SaCaptureHud -SaCaptureName=<name> -SaCaptureBurst=N) and prints one line per frame and the
lengths of the shown and hidden runs. Exit code 1 when the radar never changes.
"""
import glob
import os
import sys

from PIL import Image


def dark_fraction(path):
    image = Image.open(path).convert('RGB')
    width, height = image.size
    box = (int(40 * width / 640), int(345 * height / 448), int(130 * width / 640), int(420 * height / 448))
    area = image.crop(box)
    pixels = area.width * area.height
    dark = sum(count for count, colour in area.getcolors(pixels) if max(colour) < 25)
    return dark / pixels


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    folder, name = sys.argv[1], sys.argv[2]
    frames = sorted(glob.glob(os.path.join(folder, glob.escape(name) + '_burst_*.png')))
    if not frames:
        print('no burst frames for', name, 'in', folder)
        return 2
    shown = []
    for path in frames:
        fraction = dark_fraction(path)
        shown.append(fraction > 0.1)
        print('%s dark %.3f radar %s' % (os.path.basename(path), fraction, 'shown' if shown[-1] else 'hidden'))
    runs = []
    for value in shown:
        if runs and runs[-1][0] == value:
            runs[-1][1] += 1
        else:
            runs.append([value, 1])
    print('runs:', ' '.join(('S' if value else 'H') + str(length) for value, length in runs))
    print('%d of %d frames with the radar' % (sum(shown), len(shown)))
    return 0 if len(runs) > 1 else 1


if __name__ == '__main__':
    sys.exit(main())
