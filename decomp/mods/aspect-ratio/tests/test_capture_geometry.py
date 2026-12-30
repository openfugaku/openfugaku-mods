"""Added aspects crop the stock 3:2 capture at the JPEG encoder boundary, on ARM."""
from pathlib import Path
import struct
import unittest

from elftools.elf.elffile import ELFFile

DIRECTORY = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from decomp.mods.aspect_ratio.tests.aspect_ratios import PRESETS, NATIVE, ratio

# Menu order and mod codes; 3:2, 16:9 and 1:1 are native and never cropped.
ORDER = PRESETS
RATIOS = {ratio(*value):value for value in ((4,3),(65,24),(17,6),(47,20),(7,6),(5,4))}
FRAMES = ((4896, 3264), (3456, 2304), (2496, 1664))
PAD = 16  # row padding of the stock buffer: pitch = width + PAD


def bounds(ratio, width, height):
    """geometry.c image_aspect_bounds_for with 16/8 alignment."""
    numerator, denominator = ratio
    def aligned(n, d, a, maximum):
        value = ((n + d * a // 2) // (d * a)) * a
        return maximum - maximum % a if value > maximum else value
    w, h = width, height
    if width * denominator > height * numerator:
        w = aligned(height * numerator, denominator, 16, width)
    else:
        h = aligned(width * denominator, numerator, 8, height)
    return ((width - w) // 2) & ~1, ((height - h) // 2) & ~1, w, h


class CaptureGeometry:
    @classmethod
    def setUpClass(cls):
        cls.build = (modtest.shared('x70-release') if cls.build_mode == 'image'
                     else modtest.runtime('aspect-ratio'))
        cls.symbols = modtest.mod.build.read_symbols('app')
        with (cls.build / 'mods.elf').open('rb') as stream:
            cls.symbols.update({s.name: s['st_value'] for s in
                                ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})

    def fixtures(self):
        f = NativeFixture(self.build, extra_sections=('overlay4a', 'overlay4b'),
                          stages=('overlays',), menu_posts='drain')
        f.symbols = self.symbols.copy()
        f.h.stub(f.symbols['playback_post_event_41e9'], 0, label='Asynchronous UI redraw queue boundary')
        for name in ('ui_save_aspect_input_code', 'ui_reconcile_record_setting_availability',
                     'ui_reset_and_save_electronic_zoom_position'):
            f.h.stub(f.symbols[name], 0, label='Isolated profile/availability service boundary')
        f.put(f.symbols['ui_input_settings'], 1)  # a still record mode allowing 16:9
        yield f

    def select(self, f, item, index):
        setting = f.call(f.symbols['x70_menu_item_setting'], (f.symbols[item],))
        f.call(f.symbols['x70_mod_setting_apply'], (setting, index))

    def encode(self, f, function, width, height, resize=None):
        if not hasattr(f, 'buffers'):
            f.buffers = (f.h.alloc(256), f.h.alloc(28), f.h.alloc(0xf344), f.h.alloc(44))
        source, owner, image, primary = f.buffers
        f.h.write(owner, bytes(28)); f.h.write(image, bytes(0xf344))
        packet = 0
        if resize is not None:
            packet = f.h.alloc(80)
            f.h.write(packet, struct.pack('<20I', *resize))
        incoming = struct.pack('<11I', width, PAD, height, source, 256, 0, 0, 0, 0, packet, 0)
        f.h.write(primary, incoming)
        args = ((image, source, 0, primary, 0, 10, 1, 0, 0, 1)
                if function == 'desqueeze_setup_descriptors' else
                (image, source, owner, 0, primary, 0, 10, 1, 0, 0))
        f.call(f.symbols[function], args)
        self.assertEqual(f.h.read(primary, len(incoming)), incoming)  # caller's input untouched
        if resize is not None:
            self.assertEqual(f.h.read(packet, 80), struct.pack('<20I', *resize))
        return image, source

    def exif(self, f, width, height):
        """ExifImageWidth/Height after the hooked stock metadata builder."""
        if not hasattr(f, 'exif_offsets'):
            f.h.stub(f.symbols['capture_build_metadata_blocks'], 0, label='Stock metadata builder boundary')
            table = f.call(f.symbols['exif_select_ifd_table'], (1,))
            count = f.call(f.symbols['exif_ifd_table_count'], (1,))
            rules = [struct.unpack('<4H5Ii', f.h.read(table + 32 * i, 32)) for i in range(count)]
            f.exif_offsets = {r[0]: r[-1] for r in rules if r[0] in (0xa002, 0xa003) and r[2] == 4}
            f.common = f.h.alloc(0x344)
        offsets = f.exif_offsets
        f.put(f.common + offsets[0xa002], width); f.put(f.common + offsets[0xa003], height)
        f.call(f.symbols['x70_record_metadata_build'], (0, 0, 0, f.common, 0, 0, 0))
        return f.get(f.common + offsets[0xa002]), f.get(f.common + offsets[0xa003])

class CaptureGeometryCases(CaptureGeometry):
    def test_added_aspects_encode_a_centered_crop_of_the_stock_frame(self):
        for f in self.fixtures():
            self.select(f, 'shape_desqueeze_item', 0)
            for function in ('desqueeze_setup_descriptors', 'desqueeze_initialize_stream'):
                for index, aspect in enumerate(ORDER):
                    self.select(f, 'shape_aspect_item', index)
                    self.assertEqual(f.get(f.symbols['shape_aspect_ratio']), aspect)
                    self.assertEqual(f.get(f.symbols['ui_input_settings'] + 0x68), NATIVE.get(aspect,1))
                    for width, height in FRAMES:
                        with self.subTest(build=f.manifest['mode'], function=function, aspect=aspect, size=width):
                            image, source = self.encode(f, function, width, height)
                            if aspect not in RATIOS:
                                self.assertEqual((f.get(image + 0xf4), f.get(image + 0xf8)), (width, height))
                                self.assertEqual(f.get(image + 0x114), 0)  # no packet: stock encoder input
                                self.assertEqual(self.exif(f, width, height), (width, height))
                                continue
                            left, top, w, h = bounds(RATIOS[aspect], width, height)
                            self.assertEqual((f.get(image + 0xf4), f.get(image + 0xf8)), (w, h))
                            controls = struct.unpack('<20I', f.h.read(image + 0x130, 80))
                            pitch = width + PAD
                            self.assertEqual(controls[2:4], (4096, 4096))
                            self.assertEqual(controls[4:10], (source + (top * pitch + left) * 2, pitch,
                                                              w, h, w - 1, h - 1))
                            self.assertEqual(controls[11:18], (w, 0, 0, w, h, w - 1, h - 1))
                            self.assertTrue(w <= width and h <= height and w % 16 == 0 and h % 8 == 0)
                            self.assertLessEqual(abs(w * RATIOS[aspect][1] - h * RATIOS[aspect][0]),
                                                 16 * max(RATIOS[aspect]))
                            self.assertEqual(self.exif(f, width, height), (w, h))

    def test_custom_portrait_and_panorama_crop_and_exif(self):
        for f in self.fixtures():
            for dimensions in ((3,4),(2,1),(9,16)):
                selected=ratio(*dimensions)
                self.assertEqual(f.call(f.symbols['shape_aspect_ratio_edit'],(0,selected)),1)
                count=f.call(f.symbols['shape_aspect_ratio_count'],(1,))
                index=next(i for i in range(count) if f.call(f.symbols['shape_aspect_ratio_at'],(i,1))==selected)
                self.select(f,'shape_aspect_item',index)
                for function in ('desqueeze_setup_descriptors','desqueeze_initialize_stream'):
                    image,_=self.encode(f,function,4896,3264)
                    expected=bounds(dimensions,4896,3264)[2:]
                    self.assertEqual((f.get(image+0xf4),f.get(image+0xf8)),expected)
                    self.assertEqual(self.exif(f,4896,3264),expected)

    def test_desqueeze_expands_the_cropped_frame(self):
        for f in self.fixtures():
            self.select(f, 'shape_desqueeze_item', 3)  # 1.50x
            self.select(f, 'shape_aspect_item', ORDER.index(ratio(4,3)))  # 4:3
            image, source = self.encode(f, 'desqueeze_setup_descriptors', 4896, 3264)
            left, top, w, h = bounds((4, 3), 4896, 3264)
            expanded = ((w * 150 + 1599) // 1600) * 16
            self.assertEqual((f.get(image + 0xf4), f.get(image + 0xf8)), (expanded, h))
            controls = struct.unpack('<20I', f.h.read(image + 0x130, 80))
            self.assertEqual(controls[4:8], (source + (top * (4896 + PAD) + left) * 2, 4896 + PAD, w, h))
            self.assertEqual(controls[2], 4096 * (w - 1) // (expanded - 1))
            self.assertEqual(self.exif(f, 4896, 3264), (expanded, h))

    def test_scaled_small_crops_pass_the_stock_warp_address_alignment_guard(self):
        # The observed S capture uses Q12 scale 0x1f64 and a 4944-pixel pitch.
        # A 4:3 crop's nominal source left is 266 pixels: even, but its byte
        # address fails stock 0x97b21c..0x97b228's 16-byte alignment guard.
        for f in self.fixtures():
            self.select(f, 'shape_desqueeze_item', 0)
            for function in ('desqueeze_setup_descriptors', 'desqueeze_initialize_stream'):
                for aspect in RATIOS:
                    self.select(f, 'shape_aspect_item', ORDER.index(aspect))
                    resize = [1, 0, 8036, 8036, 0x3000000, 4944, 4896, 3264,
                              4895, 3263, 0, 2496, 0, 0, 2496, 1664, 2495, 1663, 0, 0]
                    image, _ = self.encode(f, function, 2496, 1664, resize)
                    packet = image + 0x130
                    controls = struct.unpack('<20I', f.h.read(packet, 80))
                    self.assertEqual(controls[4] % 16, 0, (aspect, controls))
                    self.assertEqual(controls[14:16], bounds(RATIOS[aspect], 2496, 1664)[2:])
                    parameters = f.h.alloc(0x100)
                    self.assertEqual(f.call(f.symbols['image_warp_build_parameters'], (packet, parameters)), 0)

    def test_scaled_crops_cover_the_centered_q12_span(self):
        # The radial engine maps destination d to limit/2 + (d - (D-1)/2) * scale/4096
        # (image_radial_search.c). M 65:24 at Q12 5803 programmed limit 1812 for a
        # 1812.02-row span; that shot froze the camera with HIGH PERFORMANCE on
        # (2026-11-01, on the camera).
        for f in self.fixtures():
            self.select(f, 'shape_desqueeze_item', 0)
            for function in ('desqueeze_setup_descriptors', 'desqueeze_initialize_stream'):
                for aspect in RATIOS:
                    self.select(f, 'shape_aspect_item', ORDER.index(aspect))
                    # The RAF's 1920 x 1280 preview packet (shift 1, Q12 5222/5223) is
                    # the one every L FINE+RAW shot hung on
                    # (a RAM capture's record_compression_state).
                    for shift, scale_x, scale_y, width, height in ((0, 5803, 5803, 3456, 2304),
                                                                   (0, 8036, 8036, 2496, 1664),
                                                                   (1, 5222, 5223, 1920, 1280)):
                        with self.subTest(build=f.manifest['mode'], function=function, aspect=aspect, scale=scale_x):
                            limit_x, limit_y = (((4896 >> shift) - 1) << shift, ((3264 >> shift) - 1) << shift)
                            resize = [1, shift, scale_x, scale_y, 0x3000000, 4944, 4896, 3264,
                                      limit_x, limit_y, 0, width, 0, 0, width, height, width - 1, height - 1, 0, 0]
                            image, _ = self.encode(f, function, width, height, resize)
                            packet = image + 0x130
                            c = struct.unpack('<20I', f.h.read(packet, 80))
                            w, h = bounds(RATIOS[aspect], width, height)[2:]
                            self.assertEqual(c[14:16], (w, h))
                            # Decimated limits must reach the last decimated sample.
                            self.assertGreaterEqual((c[8] >> shift) * 4096, (w - 1) * c[2], c)
                            self.assertGreaterEqual((c[9] >> shift) * 4096, (h - 1) * c[3], c)
                            self.assertEqual((c[8], c[9]), (((c[6] >> shift) - 1) << shift,
                                                            ((c[7] >> shift) - 1) << shift))
                            self.assertLessEqual(c[4] - 0x3000000 + 2 * ((c[7] - 1) * 4944 + c[6]), 2 * 4944 * 3264)
                            self.assertEqual(c[4] % 16, 0, c)
                            parameters = f.h.alloc(0x100)
                            self.assertEqual(f.call(f.symbols['image_warp_build_parameters'], (packet, parameters)), 0)

    def test_lens_correction_axis_moves_with_the_crop(self):
        # RAW+JPEG development attaches the stock lens-correction record to the
        # compression packet (record_current_resize_planes). Its limits are twice
        # the optical axis in source pixels (image_radial_search.c). A 65:24 L
        # FINE+RAW shot hung in record_prepare_capture_compression's encoder wait
        # (2026-11-01, on the camera).
        for f in self.fixtures():
            self.select(f, 'shape_desqueeze_item', 0)
            for function in ('desqueeze_setup_descriptors', 'desqueeze_initialize_stream'):
                for aspect in RATIOS:
                    self.select(f, 'shape_aspect_item', ORDER.index(aspect))
                    with self.subTest(build=f.manifest['mode'], function=function, aspect=aspect):
                        stock = [1, 4096, 4096, 0x00010001, 0x00010001, 4895, 3263] + [0x10000] * 31
                        record = f.h.alloc(4 * 38)
                        f.h.write(record, struct.pack('<38I', *stock))
                        resize = [1, 0, 4096, 4096, 0x3000000, 4896, 4896, 3264,
                                  4895, 3263, 0, 4896, 0, 0, 4896, 3264, 4895, 3263, record, 0]
                        image, _ = self.encode(f, function, 4896, 3264, resize)
                        c = struct.unpack('<20I', f.h.read(image + 0x130, 80))
                        left = (c[4] - 0x3000000) // 2 % 4896
                        top = (c[4] - 0x3000000) // 2 // 4896
                        self.assertNotEqual(c[18], record)
                        self.assertEqual(f.h.read(record, 4 * 38), struct.pack('<38I', *stock))
                        moved = struct.unpack('<38I', f.h.read(c[18], 4 * 38))
                        self.assertEqual(moved[5:7], (4895 - 2 * left, 3263 - 2 * top))
                        self.assertEqual(moved[:5] + moved[7:], tuple(stock[:5] + stock[7:]))
                        self.assertLessEqual(abs(moved[6] - c[9]), 2)  # centered crop: axis near its center
                        parameters = f.h.alloc(0x100)
                        self.assertEqual(f.call(f.symbols['image_warp_build_parameters'], (image + 0x130, parameters)), 0)

    def test_record_modes_without_added_aspects_encode_stock_3_2(self):
        for f in self.fixtures():
            self.select(f, 'shape_desqueeze_item', 0)
            self.select(f, 'shape_aspect_item', ORDER.index(ratio(65,24)))  # 65:24
            f.put(f.symbols['ui_input_settings'], 0x2c)
            image, _ = self.encode(f, 'desqueeze_setup_descriptors', 4896, 3264)
            self.assertEqual((f.get(image + 0xf4), f.get(image + 0xf8)), (4896, 3264))
            self.assertEqual(f.get(image + 0x114), 0)
            self.assertEqual(self.exif(f, 4896, 3264), (4896, 3264))


class TestReleaseCaptureGeometry(CaptureGeometryCases, unittest.TestCase):
    build_mode = 'image'


class TestRuntimeCaptureGeometry(CaptureGeometryCases, unittest.TestCase):
    build_mode = 'runtime'


if __name__ == '__main__':
    unittest.main()
