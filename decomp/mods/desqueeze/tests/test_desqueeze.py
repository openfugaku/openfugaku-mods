"""JPEG descriptor lifetime and live-view desqueeze packets on ARM."""
from pathlib import Path
import struct
import unittest

import pytest

from elftools.elf.elffile import ELFFile

DIRECTORY = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture




class DesqueezeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.builds = [modtest.shared('x70-release'), modtest.runtime('desqueeze')]

    def fixtures(self):
        for build in self.builds:
            f = NativeFixture(build, extra_sections=('overlay4a', 'overlay4b'))
            f.symbols = modtest.mod.build.read_symbols('app')
            with (build / 'mods.elf').open('rb') as stream:
                f.symbols.update({s.name: s['st_value'] for s in
                                  ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})
            f.h.stub(f.symbols['playback_post_event_41e9'], 0,
                     label='Asynchronous UI redraw queue boundary')
            yield f

    def select(self, f, item, index):
        # The generated row commits through its projected choice callbacks.
        record = f.symbols[item]
        f.call(f.symbols['FM_Projection_apply'], (record, index))
        self.assertEqual(f.call(f.symbols['FM_Projection_current'], (record,)), index)

    def test_playback_accepts_expanded_stills_without_changing_source_or_other_limits(self):
        for f in self.fixtures():
            def classify(width, height=3264, *, depth=2, encoding=2, option=0, forced=0, flags=0):
                record = bytearray(0x6ac)
                record[0x15], record[0x16] = depth, option
                record[0x37], record[0x38] = encoding, forced
                struct.pack_into('<2I', record, 0x1c, width, height)
                struct.pack_into('<I', record, 0x6a8, flags)
                source = f.h.alloc(len(record), data=record)
                stock = f.call(f.symbols['playback_classify_source_format_capabilities'], (source,))
                actual = f.call(f.symbols['shape_classify_playback_source'], (source,))
                self.assertEqual(f.h.read(source, len(record)), record)
                return stock, actual

            for width in (6128, 6512, 7344, 7840, 8816, 9792):
                with self.subTest(build=f.build, width=width):
                    self.assertEqual(classify(width), (2, 0))
                    self.assertEqual(classify(width, option=1), (1, 0))
                    self.assertEqual(classify(width, encoding=3), (2, 0))
            # Parsed fields observed at stock call 0x1d383a8 for the guide's
            # 1.25X JPEG: width rejection selects thumbnail fallback, not 2.
            self.assertEqual(classify(6128, depth=3, option=1, forced=1), (1, 0))
            for width, height, options in (
                    (4896, 3264, {}), (9808, 3264, {}), (6129, 3264, {}),
                    (6128, 3272, {}), (6128, 112, {}), (6128, 3263, {}),
                    (6128, 3264, {'depth': 1}), (6128, 3264, {'encoding': 1}),
                    (6128, 3264, {'option': 1, 'encoding': 1}),
                    (6128, 3264, {'forced': 2}),
                    (9792, 2160, {'flags': 0x20}), (9600, 2160, {'flags': 0x20})):
                with self.subTest(build=f.build, width=width, height=height, options=options):
                    stock, actual = classify(width, height, **options)
                    self.assertEqual(actual, stock)

    def test_large_playback_surfaces_and_codec_share_half_resolution_but_keep_logical_header(self):
        for f in self.fixtures():
            for width, height, shift in ((6128,3264,0),(6352,3264,0),(6416,3232,1),
                                          (6512,3264,1),(9792,3264,1),(6912,2304,0)):
                with self.subTest(build=f.build, width=width, height=height):
                    header = bytearray(0x480)
                    struct.pack_into('<2I', header, 0x1c, width, height)
                    header[0x37] = 2
                    image = f.h.alloc(len(header), data=header)
                    metadata = f.h.alloc(0x614)
                    f.call(f.symbols['shape_align_playback_source'], (metadata,image))
                    f.call(f.symbols['shape_set_playback_geometry'], (metadata,width,height,0,0))
                    active_width, active_height = width >> shift, height >> shift
                    stride, rows = (active_width+15)&~15, (active_height+7)&~7
                    self.assertEqual(struct.unpack('<4H',f.h.read(metadata+4,8)),
                                     (stride,rows,active_width&~7,active_height&~7))
                    self.assertEqual(f.h.read(image,len(header)), header)
                    request = f.h.alloc(0x84)
                    f.put(request+4,image)
                    f.put(f.symbols['playback_stream_processing_state'],request)
                    for packet_width, packet_height, expected_shift in ((stride,rows,shift),(320,240,0)):
                        packet = struct.pack('<4I2H5I',0,0,0,0,packet_width,packet_height,0x4760b000,4096,0x44e6b400,0,0)
                        address = f.h.alloc(len(packet),data=packet)
                        f.call(f.symbols['shape_configure_playback_jpeg'], (address,))
                        state = f.symbols['g_0194c5a4']
                        self.assertEqual((f.get(state+8),f.get(state+12),f.get(state+0x34)),
                            (width if expected_shift else packet_width,
                             height if expected_shift else packet_height,expected_shift))
                        self.assertEqual(f.h.read(address,len(packet)),packet)

    def test_playback_aligns_output_without_expanding_decoded_rows(self):
        for f in self.fixtures():
            requests = []
            f.h.stub(f.symbols['playback_prepare_image_warp'],
                     lambda ctx: requests.append(ctx.read(ctx.arg(0), 48)) or 0,
                     label='Observe the stock playback warp request boundary')
            for source_width, source_height, width, height, expected in (
                    (6128, 3264, 1440, 766, 768),
                    (3920, 1632, 1440, 598, 600),
                    (4408, 1632, 1440, 533, 536),
                    (4896, 3264, 720, 480, 480),
                    (320, 48, 720, 108, 108),
                    (320, 72, 720, 162, 162)):
                with self.subTest(build=f.build, source_width=source_width, height=height):
                    raw = struct.pack('<12I', 0x44000000, 0x45000000,
                        source_width, source_height, width, height,
                        (source_width+15)&~15, width, 0, 0, 0, 0)
                    request = f.h.alloc(len(raw), data=raw)
                    f.call(f.symbols['shape_prepare_playback_warp'], (request,))
                    actual = struct.unpack('<12I', requests[-1])
                    self.assertEqual(actual[:5], struct.unpack('<12I', raw)[:5])
                    self.assertEqual(actual[5], expected)
                    self.assertEqual(actual[6:], struct.unpack('<12I', raw)[6:])
                    self.assertEqual(f.h.read(request, len(raw)), raw)

    def test_jpeg_initializers_copy_resizer_controls_and_preserve_input(self):
        for f in self.fixtures():
            source = f.h.alloc(256)
            owner = f.h.alloc(28)
            image = f.h.alloc(0xf344)
            for function in ('desqueeze_setup_descriptors', 'desqueeze_initialize_stream'):
                for index, ratio in ((0, 100), (1,125), (2,133), (3,150), (4,160), (5,180), (6,200)):
                    with self.subTest(build=f.build, function=function, ratio=ratio):
                        self.select(f, 'shape_desqueeze_item', index)
                        incoming = struct.pack('<11I', 4896, 16, 3264, source,
                                               256, 0, 0, 0, 0, 0, 0)
                        primary = f.h.alloc(len(incoming), data=incoming)
                        args = ((image, source, 0, primary, 0, 10, 1, 0, 0, 1)
                                if function == 'desqueeze_setup_descriptors' else
                                (image, source, owner, 0, primary, 0, 10, 1, 0, 0))
                        f.call(f.symbols[function], args)
                        width = ((4896 * ratio + 1599) // 1600) * 16
                        self.assertEqual(f.get(image + 0xf4), width)
                        self.assertEqual(f.get(image + 0xf8), 3264)
                        self.assertEqual(f.h.read(primary, len(incoming)), incoming)
                        if ratio == 100:
                            self.assertEqual(f.get(image + 0x114), 0)
                            continue
                        # metadata_initialize_request must have copied all 80
                        # bytes before the hook's local packet goes out of scope.
                        controls = struct.unpack('<20I', f.h.read(image + 0x130, 80))
                        self.assertEqual(controls[4:10], (source, 4912, 4896, 3264, 4895, 3263))
                        self.assertEqual(controls[11:18], (width, 0, 0, width, 3264,
                                                          width - 1, 3263))
                        self.assertEqual(controls[2],
                                         4096 * 4895 // (width - 1))
                        self.assertLessEqual((width - 1) * controls[2], controls[8] * 4096)
                        self.assertEqual(controls[3], 4096)

    def test_every_desqueeze_scale_fits_the_retained_source_limits(self):
        for f in self.fixtures():
            source, image, owner = f.h.alloc(256), f.h.alloc(0xf344), f.h.alloc(28)
            for function in ('desqueeze_setup_descriptors', 'desqueeze_initialize_stream'):
                for index in range(1, 7):
                    self.select(f, 'shape_desqueeze_item', index)
                    for width, height, shift, scale in ((4896, 3264, 0, 4096),
                                                        (2496, 1664, 0, 8036),
                                                        (1920, 1280, 1, 5222)):
                        with self.subTest(build=f.build, function=function, index=index,
                                          width=width, shift=shift):
                            limit = ((4896 >> shift) - 1) << shift
                            controls = (1, shift, scale, scale, source, 4944, 4896, 3264,
                                        limit, 3263, 0, width, 0, 0, width, height,
                                        width-1, height-1, 0, 0)
                            packet = f.h.alloc(80, data=struct.pack('<20I', *controls))
                            primary = f.h.alloc(44, data=struct.pack('<11I', width, 0, height,
                                source, 256, 0, 0, 0, 0, packet, 0))
                            args = ((image, source, 0, primary, 0, 10, 1, 0, 0, 1)
                                    if function == 'desqueeze_setup_descriptors' else
                                    (image, source, owner, 0, primary, 0, 10, 1, 0, 0))
                            f.call(f.symbols[function], args)
                            actual = struct.unpack('<20I', f.h.read(image + 0x130, 80))
                            self.assertEqual(actual[4:10], controls[4:10])
                            self.assertGreater(actual[14], width)
                            self.assertLessEqual(((actual[14]-1) * actual[2]) << shift,
                                                 limit * 4096)
                            self.assertEqual(f.h.read(packet, 80), struct.pack('<20I', *controls))

    def test_small_desqueeze_keeps_last_sample_inside_native_source_limit(self):
        for f in self.fixtures():
            source, image = f.h.alloc(256), f.h.alloc(0xf344)
            self.select(f, 'shape_desqueeze_item', 4)
            # A rounded native S packet can already touch the source edge.
            # 1.60X must not extend its 4000th sample beyond source x4895.
            words = (1, 0, 8037, 8034, source, 4896, 4896, 3264, 4895, 3263,
                     0, 2496, 0, 0, 2496, 1664, 2495, 1663, 0, 0)
            raw = struct.pack('<20I', *words)
            packet = f.h.alloc(len(raw), data=raw)
            incoming = struct.pack('<11I', 2496, 0, 1664, source, 256, 0, 0, 0, 0, packet, 0)
            primary = f.h.alloc(len(incoming), data=incoming)
            f.call(f.symbols['desqueeze_setup_descriptors'],
                   (image, source, 0, primary, 0, 10, 1, 0, 0, 1))
            controls = struct.unpack('<20I', f.h.read(image + 0x130, 80))
            self.assertEqual((f.get(image + 0xf4), f.get(image + 0xf8)), (4000, 1664))
            self.assertEqual(controls[8], 4895)
            span = (controls[14] - 1) * controls[2] * (1 << controls[1])
            self.assertLessEqual(span, controls[8] * 4096)
            self.assertGreater(span + (controls[14] - 1), controls[8] * 4096)
            self.assertEqual(f.h.read(packet, len(raw)), raw)
            self.assertEqual(f.h.read(primary, len(incoming)), incoming)

    def test_jpeg_off_keeps_native_encoder_shape_with_live_desqueeze_enabled(self):
        for f in self.fixtures():
            self.select(f,'shape_desqueeze_item',6)
            self.select(f,'shape_jpeg_item',1) # OFF
            self.assertEqual(f.call(f.symbols['shape_desqueeze_ratio']),200)
            source=f.h.alloc(256);image=f.h.alloc(0xf344)
            incoming=struct.pack('<11I',4896,16,3264,source,256,0,0,0,0,0,0)
            primary=f.h.alloc(len(incoming),data=incoming)
            f.call(f.symbols['desqueeze_setup_descriptors'],(image,source,0,primary,0,10,1,0,0,1))
            self.assertEqual((f.get(image+0xf4),f.get(image+0xf8)),(4896,3264))
            self.assertEqual(f.h.read(primary,len(incoming)),incoming)

    def test_existing_resizer_keeps_source_shape_and_rejects_padded_output(self):
        for f in self.fixtures():
            self.select(f, 'shape_desqueeze_item', 3)
            source = f.h.alloc(256)
            distortion = f.h.alloc(152)
            image = f.h.alloc(0xf344)
            for margin in (0, 16):
                controls = (1, 3, 8192, 6144, source, 2560, 2400, 1200, 2399, 1199,
                            0, 1280, margin, 0, 1280, 720, 1279, 719, distortion, 0)
                packet = f.h.alloc(80, data=struct.pack('<20I', *controls))
                incoming = struct.pack('<11I', 1280, 0, 720, source,
                                       256, 0, 0, 0, 0, packet, 0)
                primary = f.h.alloc(len(incoming), data=incoming)
                f.call(f.symbols['desqueeze_setup_descriptors'],
                       (image, source, 0, primary, 0, 10, 1, 0, 0, 1))
                actual = struct.unpack('<20I', f.h.read(image + 0x130, 80))
                self.assertEqual(actual[:2], controls[:2])
                self.assertEqual(actual[3:11], controls[3:11])
                self.assertEqual(actual[18], distortion)
                # The stock channel overlays its halt callback on the last
                # word after copying the controls, for both changed/stock input.
                self.assertEqual(actual[19], f.symbols['movie_request_halt'])
                self.assertEqual(f.h.read(packet, 80), struct.pack('<20I', *controls))
                self.assertEqual(f.h.read(primary, len(incoming)), incoming)
                if margin:
                    self.assertEqual(f.get(image + 0xf4), 1280)
                    self.assertEqual(actual[:19], controls[:19])
                else:
                    self.assertEqual(f.get(image + 0xf4), 1920)
                    self.assertEqual(actual[11:18], (1920, 0, 0, 1920, 720, 1919, 719))

    def test_live_view_fits_and_centers_both_outputs_including_unity_axis(self):
        for f in self.fixtures():
            s = f.symbols
            self.select(f, 'shape_desqueeze_item', 3)  # 1.5x
            f.put(s['frame_policy'] + 0xce08, 3)
            packets = []
            f.h.stub(s['display_write_scale_registers'],
                     lambda ctx: packets.append((ctx.arg(0), ctx.read(ctx.arg(1), 28))) or 0,
                     label='Observe hardware scaler register submission')
            for bridge, engine in ((0, 1), (1, 0)):
                f.put(s['display_configuration_selection'] + 0x2c, bridge)
                for source_width, source_height, width, height, origin in (
                    (720, 480, 720, 480, (0, 80)),
                    (720, 480, 1920, 1080, (0, 113)),
                    # At unity scale the source origin becomes a destination
                    # offset. The letterbox/pillarbox offset still applies.
                    (720, 320, 1080, 720, (0, 200)),
                    (640, 480, 960, 320, (160, 0)),
                ):
                    state = f.h.alloc(24, data=struct.pack('<8HiB3x',
                        0, 0, source_width, source_height, width, height, 0, 0, 0, 0))
                    packets.clear()
                    f.call(s['shape_apply_live_view_scale'], (state,))
                    selected, packet = packets[-1]
                    self.assertEqual(selected, engine)
                    self.assertEqual(struct.unpack_from('<2H', packet), origin)


if __name__ == '__main__':
    unittest.main(verbosity=2)
