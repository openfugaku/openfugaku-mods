"""IMAGE SIZE badges are drawn from icons/size_*.svg and fill the native size records."""
import importlib.util
from pathlib import Path
import sys
import unittest
import unittest.mock

import numpy as np

ROOT = Path(__file__).resolve().parents[4]
DIRECTORY = ROOT/'decomp/mods/lib/menu-stock-choices/image-size-xt3'
import tools.fdl  # noqa: E402
import tools.gvff  # noqa: E402
from tools.gvff import GVFF, render  # noqa: E402

spec = importlib.util.spec_from_file_location('shape_native_size_artwork', DIRECTORY/'generate.py')
artwork = importlib.util.module_from_spec(spec)
sys.modules[spec.name] = artwork
spec.loader.exec_module(artwork)
size_badges = artwork.size_badges

CASES = ((artwork.Size.LARGE, 1), (artwork.Size.MEDIUM, 5), (artwork.Size.SMALL, 9))


def refuse(*_args, **_kwargs):
    raise AssertionError('IMAGE SIZE artwork read firmware')


def no_firmware():
    patches = (unittest.mock.patch.object(tools.fdl, 'stock_firmware', refuse),
               unittest.mock.patch.object(tools.gvff, 'catalog', refuse))
    for patch in patches:
        patch.start()
    return patches


def drawn_resources():
    patches = no_firmware()
    try:
        return artwork.resources()
    finally:
        for patch in patches:
            patch.stop()


def lcd(vector):
    """Coverage at LCD pixels (one unit across is 9/8 px), thresholded."""
    from PIL import Image
    width, height = vector.size
    mask = render(vector, scale=8, background=(0, 0, 0, 0)).getchannel('A')
    return np.asarray(mask.resize((round(width * 9 / 8), round(height)), Image.BOX)) >= 128


class ArtworkTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.resources = drawn_resources()

    def test_badges_come_from_the_svg_sources(self):
        self.assertEqual(set(self.resources), set(artwork.Size))
        for source in size_badges.SOURCES.values():
            text = source.read_text()
            self.assertNotIn('transform', text)
            self.assertIn('<path id="plate" fill-rule="evenodd"', text)

    def test_badges_keep_the_native_record_layout(self):
        for size, vector in self.resources.items():
            with self.subTest(size=size):
                blob = vector.serialize()
                self.assertEqual(GVFF.parse(blob).serialize(), blob)
                self.assertEqual(vector.size, (72, 36))
                self.assertEqual(len(vector.paints), 3)
                background, ink = vector.paths
                self.assertEqual(background.words[:5], [2, 0, 1, 0, 2])
                self.assertEqual(ink.words[:5], [3, 0, 1, 0, 1])
                c = ink.coordinates
                self.assertAlmostEqual(min(c[::2]), 2, places=4)
                self.assertAlmostEqual(max(c[::2]), 34, places=4)
                self.assertAlmostEqual(min(c[1::2]), -31, places=4)
                self.assertAlmostEqual(max(c[1::2]), -5, places=4)

    def test_letters_are_legible_cutouts(self):
        holes = {}
        for size, vector in self.resources.items():
            with self.subTest(size=size):
                mask = lcd(GVFF(vector.header, [], vector.paints, [vector.paths[1]]))
                self.assertFalse(mask[:, 40:].any(), 'ink right of the plate')
                letter = ~mask[6:30, 6:33]
                self.assertGreater(int(letter.sum()), 90)
                columns = np.flatnonzero(letter.any(axis=0))
                rows = np.flatnonzero(letter.any(axis=1))
                self.assertGreaterEqual(columns[-1] - columns[0] + 1, 13)
                self.assertGreaterEqual(rows[-1] - rows[0] + 1, 15)
                holes[size] = letter.tobytes()
        self.assertEqual(len(set(holes.values())), 3)

    def test_xpp_cells_place_the_same_drawing(self):
        from decomp.mods.lib.menu_stock_choices.image_size_xt3.xpp import gen_icons
        patches = no_firmware()
        try:
            items = dict(gen_icons.size_artwork())
        finally:
            for patch in patches:
                patch.stop()
        self.assertEqual(len(items), 3 * len(gen_icons.SIZE_CELLS))
        for name, blob in items.items():
            cell = gen_icons.SIZE_CELLS[name.split('_', 2)[2]]
            self.assertEqual(GVFF.parse(blob).size, (cell.width, cell.height))


class NativeArtworkTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from decomp.mods.lib.tests import modtest
        cls.build = modtest.shared('x70-release')
        cls.symbols = modtest.mod.build.read_symbols('app')
        cls.resources = drawn_resources()

    def test_native_size_queries_resolve_size_only_bitmap_data(self):
        from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
        fixture = NativeFixture(self.build, extra_sections=('overlay4a', 'overlay4b'))
        for size, key in CASES:
            with self.subTest(size=size):
                resource = fixture.call(self.symbols['ui_menu_read_child_record_word'], (1, 0x18b, key, 5))
                self.assertEqual(fixture.call(self.symbols['ov48b_bitmap_width'], (resource,)), 72)
                self.assertEqual(fixture.call(self.symbols['ov48b_bitmap_height'], (resource,)), 36)
                self.assertEqual(fixture.call(self.symbols['ov48b_bitmap_kind'], (resource,)), 1)
                self.assertEqual(fixture.call(self.symbols['ov48b_classify_resource'], (resource,)), 5)
                data = fixture.call(self.symbols['ov48b_resource_text'], (resource, 0))
                self.assertNotEqual(data, 0)
                blob = self.resources[size].serialize()
                self.assertEqual(bytes(fixture.h.read(data, len(blob))), blob)


if __name__ == '__main__':
    unittest.main()
