"""Wire AA tools without Unreal (ADR 0203): the wire texture test and the continuity measure."""
from pathlib import Path
import sys
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import wire_continuity  # noqa: E402
import wire_textures  # noqa: E402

REFERENCE = wire_textures.DRAW_LAST_REFERENCE


def sagging_wire(width=256, height=32, thickness=2, alpha=170):
    """telewireslong's shape: one line sagging across the card."""
    texture = np.zeros((height, width), dtype=np.uint8)
    for x in range(width):
        centre = 4 + (height - 10) * (1 - ((x - width / 2) / (width / 2)) ** 2)
        top = int(round(centre))
        texture[top:top + thickness, x] = alpha
    return texture


class WireTextures(unittest.TestCase):
    def test_a_sagging_line_is_a_wire(self):
        wire, reason = wire_textures.classify(sagging_wire(), REFERENCE)
        self.assertTrue(wire, reason)

    def test_parallel_stripes_are_wires(self):
        texture = np.zeros((32, 32), dtype=np.uint8)
        texture[:, [4, 5, 16, 17, 24, 25]] = 255  # telewires_law: three vertical lines
        wire, reason = wire_textures.classify(texture, REFERENCE)
        self.assertTrue(wire, reason)

    def test_a_line_dashed_by_its_alpha_is_a_wire(self):
        texture = np.maximum(sagging_wire(), np.roll(sagging_wire(), -3, axis=0))  # two wires
        texture[:4, 60:64] = 90  # the upper one dips under the test in places, as in telewireslong2
        texture[:4, 150:153] = 90
        wire, reason = wire_textures.classify(texture, REFERENCE)
        self.assertTrue(wire, reason)

    def test_a_line_under_the_reference_is_not(self):
        wire, _reason = wire_textures.classify(sagging_wire(alpha=90), REFERENCE)
        self.assertFalse(wire)

    def test_a_chain_link_fence_is_not(self):
        texture = np.zeros((64, 64), dtype=np.uint8)
        for offset in range(0, 64, 16):
            for i in range(64):
                texture[i, (i + offset) % 64] = 255
                texture[i, (offset - i) % 64] = 255
        wire, reason = wire_textures.classify(texture, REFERENCE)
        self.assertFalse(wire, reason)
        # Its cells stay closed however few strokes a line across it meets.
        self.assertGreater(wire_textures.enclosed_share(texture >= 100), wire_textures.MAX_ENCLOSED)

    def test_a_thick_band_is_not(self):
        texture = np.zeros((32, 256), dtype=np.uint8)
        texture[10:16, :] = 255
        wire, reason = wire_textures.classify(texture, REFERENCE)
        self.assertFalse(wire)
        self.assertIn("wider", reason)

    def test_branches_crossing_a_line_many_times_are_not(self):
        texture = np.zeros((128, 128), dtype=np.uint8)
        texture[100, :] = 255  # a branch across the card
        for start in range(0, 128, 6):  # twigs off it, slanting: a column meets several
            for step in range(40):
                texture[99 - step, (start + step) % 128] = 255
        wire, reason = wire_textures.classify(texture, REFERENCE)
        self.assertFalse(wire, reason)

    def test_specks_are_not(self):
        texture = np.zeros((64, 64), dtype=np.uint8)
        texture[10, 10] = texture[40, 50] = 255
        wire, reason = wire_textures.classify(texture, REFERENCE)
        self.assertFalse(wire)
        self.assertIn("crosses", reason)

    def test_an_empty_texture_is_not(self):
        wire, _reason = wire_textures.classify(np.zeros((16, 16), dtype=np.uint8), REFERENCE)
        self.assertFalse(wire)


def sky_with_wire(dashed, width=600, height=80):
    frame = np.full((height, width, 3), 200, dtype=np.uint8)
    for x in range(width):
        if dashed and (x // 6) % 2:
            continue
        y = 30 + int(10 * np.sin(x / 90.0))
        frame[y, x] = 120
    return frame


class WireContinuity(unittest.TestCase):
    def test_a_whole_wire_is_unbroken(self):
        result = wire_continuity.measure(sky_with_wire(dashed=False))
        self.assertGreater(result["unbroken"], 0.99)
        self.assertEqual(result["pieces"], 1)
        self.assertEqual(result["longest"], 600)
        self.assertEqual(result["columns"], 1.0)

    def test_dashes_are_broken(self):
        result = wire_continuity.measure(sky_with_wire(dashed=True))
        self.assertEqual(result["unbroken"], 0.0)
        self.assertGreater(result["pieces"], 40)
        self.assertLess(result["columns"], 0.6)

    def test_a_faint_continuous_wire_counts_with_a_low_threshold(self):
        frame = sky_with_wire(dashed=False)
        frame[frame == 120] = 192  # an energy-correct wire much thinner than its pixel
        self.assertEqual(wire_continuity.measure(frame)["wire_px"], 600)
        self.assertEqual(wire_continuity.measure(frame, threshold=10)["wire_px"], 0)

    def test_the_sky_gradient_is_not_a_wire(self):
        frame = np.zeros((80, 300, 3), dtype=np.uint8)
        frame[...] = np.linspace(120, 240, 80, dtype=np.uint8)[:, None, None]
        self.assertEqual(wire_continuity.measure(frame)["wire_px"], 0)


if __name__ == "__main__":
    unittest.main()
