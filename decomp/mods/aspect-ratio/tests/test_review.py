"""Review masks cover added aspects while preserving native review drawing."""
from pathlib import Path
import struct
import unittest

from elftools.elf.elffile import ELFFile

DIRECTORY = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from decomp.mods.aspect_ratio.tests.aspect_ratios import PRESETS, NATIVE


class ReviewTests(unittest.TestCase):
    def test_review_uses_opaque_masks_independently_of_surround(self):
        build = modtest.shared('x70-release')
        f = NativeFixture(build, extra_sections=('overlay4a', 'overlay4b'),
                          stages=('overlays',), menu_posts='drain')
        f.symbols = modtest.mod.build.read_symbols('app')
        with (build / 'mods.elf').open('rb') as stream:
            f.symbols.update({s.name: s['st_value'] for s in
                ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})
        events = []
        def draw(c):
            events.append(('mask', c.read(c.arg(0), 92)))
            return 0
        f.h.stub(f.symbols['overlay_draw_canvas_packet'], draw,
                 label='Review canvas submission boundary')
        for name in ('playback_post_event_41e9', 'ui_save_aspect_input_code',
                     'ui_reconcile_record_setting_availability', 'ui_reset_and_save_electronic_zoom_position'):
            f.h.stub(f.symbols[name], 0, label='Isolated settings service boundary')
        f.put(f.symbols['ui_input_settings'], 1)
        def select(item, index):
            setting = f.call(f.symbols['x70_menu_item_setting'], (f.symbols[item],))
            f.call(f.symbols['x70_mod_setting_apply'], (setting, index))
        for stock in ('update_descriptor_pair_01a49490', 'update_descriptor_pair_01a4a9d0'):
            f.h.stub(f.symbols[stock], lambda c: events.append(('stock', c.arg(0), c.arg(1))) or 0,
                     label='Review information drawing boundary')
        for index, aspect in enumerate(PRESETS):
            select('shape_aspect_item', index)
            for surround in range(3):
                select('shape_surround_item', surround)
                for name, width in (('FM_Exr2Framing_reviewCompact', 640), ('FM_Exr2Framing_reviewWide', 720)):
                    with self.subTest(aspect=aspect, surround=surround, width=width):
                        events.clear()
                        f.call(f.symbols[name], (0, 88))
                        self.assertEqual(events[-1], ('stock', 0, 88))
                        masks = [packet for kind, *rest in events if kind == 'mask' for packet in rest]
                        self.assertEqual(bool(masks), aspect not in NATIVE)
                        if aspect == (65 | 24 << 16):
                            self.assertEqual([struct.unpack_from('<hhHH', p, 40) for p in masks],
                                             [(0, 0, width, 107), (0, 373, width, 107)])
                        for packet in masks:
                            self.assertEqual(struct.unpack_from('<I', packet, 64)[0], 100)
                            x, y, w, h = struct.unpack_from('<hhHH', packet, 40)
                            self.assertGreater(w * h, 0)
                            self.assertLessEqual(x + w, width)
                            self.assertLessEqual(y + h, 480)


if __name__ == '__main__':
    unittest.main()
