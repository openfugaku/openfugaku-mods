"""Run the linked film-grain mod on the Rust CPU against synthetic requests.

Stock boundaries (begin, start, submit, the file counter), the grain
engine's entry points and lib/still-passes/exr2/workers's traversal (which runs grain's
rows) are stubbed at their own addresses, so these tests
check the mod's decisions: which shot gets grain, with which engine values,
the continuous-drive and prebuild skips, the size-bound raise and the recipe
mapping. The engine itself is tested in grain-probe; shots on a booted board
are the walkthroughs.
"""
import json
from pathlib import Path
import struct
import unittest

from elftools.elf.elffile import ELFFile

DIRECTORY = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from decomp.mods.lib.films.native_records import record, still, stub_still

WIDTH, HEIGHT, PITCH = 4896, 3264, 9888
PLANE = 0x46aa47c0
UNCACHED_ALIAS = 1 << 30
CACHED_PLANE = PLANE & ~UNCACHED_ALIAS    # the request holds the uncached view
# Engine strengths (Q4 luma sd): [SMALL, LARGE][OFF, WEAK, STRONG] at ISO class 1 (grain_exr2.h graininess_strength,
# iso_unit_q8, SMALL_Q8, LARGE_Q8).
ENGINE_STRENGTH = ((0, 138, 276), (0, 58, 116))
# AUTO's lightest strength, ISO class 3, per size: level 4.
AUTO_LIGHTEST = (69, 29)
ENGINE_SIZE = (1, 2)               # SMALL, LARGE: X70_GRAIN_SIZE_SMALL, _MEDIUM
VARIANT_DEFAULT = 0  # x70_grain.h: preloads, 64-pair table
END_KEY = 0x7ffffffe            # X70_MENU_CHILD_END_KEY
CONTINUOUS_DRIVE = 1
UI_MODE, SHOOTING = 0xcbd3e0, 3     # X70 current UI mode byte (lib/resources/native-state)


class FilmGrainFixture(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        # With recipes, which holds the only references to the recipe functions.
        cls.build = modtest.runtime('film-grain')
        cls.menu = {item['name']: item for item in
                    json.loads((cls.build/'menu-manifest.json').read_text())['items']}
        cls.symbols = modtest.mod.build.read_symbols('app')
        with (cls.build/'mods.elf').open('rb') as stream:
            symtab = ELFFile(stream).get_section_by_name('.symtab')
            cls.symbols.update({s.name: s['st_value'] for s in symtab.iter_symbols()})
            cls.shooting_children_size = symtab.get_symbol_by_name('x70_menu_shooting_children')[0]['st_size']

    def setUp(self):
        self.f = NativeFixture(self.build, extra_sections=('overlay4a', 'overlay4b'))
        s, h = self.symbols, self.f.h
        self.s = s
        self.begun, self.started, self.submitted, self.targets, self.saves = [], [], [], [], []
        self.runs, self.prebuilds = [], []
        self.plane_result = 1
        self.counter = 4981
        h.stub(s['profile_read_counter'], lambda c: self.counter, label='File counter declared by the test')
        h.stub(s['metadata_begin_compression'], lambda c: self.begun.append(c.arg(0)) or 0,
               label='Stock begin handler: runs once per entry')
        h.stub(s['metadata_start_compression'], lambda c: self.started.append(c.arg(1)) or 0,
               label='Stock compression start')
        def submit(context):
            channel = context.arg(0) + 0xa0
            self.submitted.append((self.f.get(channel + 0x10), self.f.get(channel + 0x14)))
            self.targets.append(self.f.get(self.f.get(context.arg(0) + 0x14)))
            return 0
        h.stub(s['metadata_submit_compression'], submit, label='Stock submit: records the bound it sees')
        # With self.grain set, the engine changes the plane: every byte of the
        # row the first row of lib/plane-mark's grid samples.
        self.grain, self.developed = False, {}
        def plane(context):
            run = struct.unpack('<10I', self.f.h.read(context.arg(0), 40))
            self.runs.append(run)
            self.flags_in_plane = (self.f.get(s['film_grain_applying']), self.f.get(s['film_grain_building']))
            if self.grain and self.plane_result:
                data, pitch, width, height = run[:4]
                address = (data + height // 64 * pitch) | UNCACHED_ALIAS
                row = self.f.h.read(address, width * 2)
                self.developed.setdefault(address, row)
                self.f.h.write(address, bytes(b ^ 1 for b in row))
            return self.plane_result
        h.stub(s['x70_grain_rows'], plane, label='Grain engine: records the row stage run')
        h.stub(s['x70_grain_timer_counts'], 0, label='Kernel-timer counts for the fused shot (the harness timer is still)')
        def prebuild(context):
            if self.f.get(s['film_grain_applying']):
                return self.plane_result
            self.prebuilds.append(struct.unpack('<10I', self.f.h.read(context.arg(0), 40)))
            self.flags_in_prebuild = (self.f.get(s['film_grain_applying']), self.f.get(s['film_grain_building']))
            return 1
        h.stub(s['x70_grain_prebuild'], prebuild, label='Grain engine field build')
        h.stub(s['FM_NativeSettingsRequestSave'], lambda c: self.saves.append(c.arg(0)) or 1,
               label='Settings save request')
        # By-line maintenance of a whole plane (about a million lines) runs past the isolated
        # driver's instruction bound; the shot's ranges are recorded instead (lib/caches tests the lines).
        self.cache = []
        for name in ('FM_Caches_transfer', 'FM_Caches_transferEnclosing'):
            h.stub(s[name], lambda c: self.cache.append((c.arg(0), c.arg(1), c.arg(2))) or 1,
                   label='Cache maintenance: recorded')
        self.request = h.alloc(0x148)
        self.f.put(self.request + 0x14, h.alloc(12))
        state, self.event = h.alloc(0x30), h.alloc(0x20)
        self.f.put(state + 0x28, self.request)
        self.f.put(self.event + 0x1c, state)
        self.f.h.write(UI_MODE, bytes([SHOOTING]))
        self.set_drive(0)
        self.settings(0, 0)

    def set_drive(self, mode):
        self.f.put(self.s['ui_input_settings'] + 0x10, mode)

    def settings(self, graininess, size):
        # The settings live in the mod's payload: load them as SETTINGS.JSN does.
        section = dict(roughness=('off', 'weak', 'strong', 'auto')[graininess], size=('small', 'large')[size])
        text = json.dumps(section).encode()
        address = self.f.h.alloc(len(text) + 1, data=text + b'\0')
        assert self.f.call(self.s['grain_decode'], (address, len(text))) == 1, text

    def request_fields(self, *, kind=1, synchronized=1, width=WIDTH, height=HEIGHT, plane=PLANE, pitch=PITCH,
                       scale=(0x1000, 0x1000), destination=None, desired=4_000_000, bound=3_000_000):
        """The primary request; width, height, plane and pitch are its Resize
        packet's source, destination the encoded size (default the source)."""
        f, r = self.f, self.request
        out_width, out_height = destination or (width, height)
        f.put(r + 0x0c, kind)
        f.put(r + 0xc0, synchronized)
        f.put(r + 0xa0, out_width)
        f.put(r + 0xa4, out_height)
        f.put(r + 0xa0 + 0x10, desired)
        f.put(r + 0xa0 + 0x14, bound)
        f.put(f.get(r + 0x14), bound * 95 // 100)      # begin's retry target
        # channel_a0.controls_3c holds the current_resize_packet inline.
        controls = [scale[0], scale[1], plane, pitch // 2, width, height]
        f.h.write(r + 0xa0 + 0x3c + 8, struct.pack('<6I', *controls))

    def arm(self):
        self.f.call(self.s['x70_still_start_stream_primary'], (2, self.request, 0))
        self.assertEqual(self.started[-1], self.request)

    def develop(self):
        """A new exposure of the same scene: development rewrites the rows the
        engine changed with their developed bytes."""
        for address, row in self.developed.items():
            self.f.h.write(address, row)
        self.developed.clear()

    def shot(self, arm=True):
        """Start (optionally), begin and submit the primary request."""
        if arm:
            self.arm()
            self.counter += 1           # a new file per shot
        before = len(self.begun)
        self.f.call(self.s['x70_still_begin'], (self.event,))
        self.assertEqual(len(self.begun), before + 1, 'stock begin must run exactly once per entry')
        self.f.call(self.s['film_grain_begin_submit'], (self.request,))
        return self.submitted[-1]


class ShotTests(FilmGrainFixture):
    def test_early_grain_raises_both_primary_encode_bounds_without_reapplying(self):
        self.settings(2, 0)
        self.f.put(self.s['ui_input_settings'] + 0x6c, 2)
        stage = self.f.h.alloc(0x500, data=bytes(0x500))
        span = (HEIGHT - 1) * PITCH + WIDTH * 2
        image = self.f.h.alloc(28, data=struct.pack('<7I', 0, PLANE, span, PITCH,
                                                   WIDTH * 2, HEIGHT, 0))
        self.f.call(self.s['FM_StillCapturePrepare'], (stage, image))
        self.assertEqual(len(self.runs), 1)
        self.f.call(self.s['FM_StillCaptureSelectEncode'], (stage, image))
        for size in ((1920, 1280), (WIDTH, HEIGHT)):
            self.request_fields(destination=size)
            self.assertEqual(self.shot(), (4_000_000, 3_360_000))
        self.assertEqual(len(self.runs), 1)

    def test_off_runs_stock_only(self):
        self.request_fields()
        self.assertEqual(self.shot(), (4_000_000, 3_000_000))
        self.assertEqual(self.targets[-1], 2_850_000)
        self.assertEqual(self.runs, [])

    def test_every_graininess_and_size_reaches_the_engine_from_the_tables(self):
        self.request_fields()
        for graininess in (1, 2):
            for size in (0, 1):
                with self.subTest(graininess=graininess, size=size):
                    self.settings(graininess, size)
                    self.shot()
                    plane, pitch, width, height, engine_strength, engine_size, _seed, variant, _zoom, _soft = self.runs[-1]
                    self.assertEqual((plane, pitch, width, height), (CACHED_PLANE, PITCH, WIDTH, HEIGHT))
                    self.assertEqual((engine_strength, engine_size),
                                     (ENGINE_STRENGTH[size][graininess], ENGINE_SIZE[size]))
                    self.assertEqual(variant, VARIANT_DEFAULT)
        self.assertEqual(len({run[6] for run in self.runs}), 2 * 2, 'every shot needs its own seed')

    def test_auto_follows_the_iso_class_at_each_size(self):
        # This build has no lib/films still pass, so AUTO uses ISO 200's level: none. The store of the menu's
        # SIZE is ready all the same.
        self.request_fields()
        for size in (0, 1):
            with self.subTest(size=size):
                self.settings(3, size)
                self.assertEqual(self.prebuilds[-1][4:6], (AUTO_LIGHTEST[size], ENGINE_SIZE[size]))
                self.shot()
                self.assertEqual(self.runs, [])

    def test_acros_reads_an_out_of_range_noise_reduction_as_nr_0(self):
        self.nr = 2
        stub_still(self.f, self.s, lambda: still(0, 1, 1, self.nr), 'Still record: ACROS at the test NR')
        self.request_fields()
        self.settings(1, 0)
        strengths = []
        for self.nr in (2, 5):
            self.shot()
            strengths.append(self.runs[-1][4])
        self.assertEqual(strengths[1], strengths[0])

    def test_strength_follows_the_measured_iso_units(self):
        # (film, ACROS, ISO class), all times SMALL_Q8 or ACROS_SMALL_Q8: WEAK SMALL at 0.91 sd per level to ISO 800
        # and 0.64 from 6400; ACROS at NR 0,
        # ISO 200: WEAK (8 + ISO term 2) at 1.08 and STRONG (16 + 2) at 0.89 of that; ISO 12800 (class 7, the
        # X100VI's step 8): WEAK (8 + 5) at 0.62 and STRONG (16 + 5) at 1.0 of that.
        cases = (((0, 0, 3), 1, 138), ((0, 0, 6), 1, 97), ((0, 1, 1), 1, 183), ((0, 1, 1), 2, 290),
                 ((0, 1, 7), 1, 137), ((0, 1, 7), 2, 219))
        stub_still(self.f, self.s, lambda: still(*self.latched), 'Still record at the test ISO class')
        for (film, acros, iso), graininess, expected in cases:
            with self.subTest(acros=acros, iso=iso, graininess=graininess):
                self.latched = (film, acros, iso, 2)
                self.request_fields()
                self.settings(graininess, 0)
                self.shot()
                self.assertEqual(self.runs[-1][4], expected)

    def test_a_grain_shot_reserves_twice_stock_output(self):
        s = self.s
        self.assertEqual(self.f.call(s['FM_StillJpeg_registerDemand'], (s['grain_output'],)), 1)
        self.f.h.stub(s['conversion_lookup_buffer_size'], lambda c: 8_337_760, label='Stock L FINE 3:2 output bytes')
        for graininess, drive, expected in ((0, 0, 8_337_760), (1, 0, 16_675_520), (1, CONTINUOUS_DRIVE, 16_675_520)):
            with self.subTest(graininess=graininess, drive=drive):
                self.settings(graininess, 0)
                self.set_drive(drive)
                self.assertEqual(self.f.call(s['jpeg_current_output_allocation'], (0, 1, 1)), expected)
        self.set_drive(0)
        def latch(context):
            if self.latched is None:
                return 0                # power-on: no still yet
            for argument, value in enumerate((0, 0, self.latched, 2)):
                self.f.put(context.arg(argument), value)
            return 1
        self.f.h.stub(s['film_still_pass'], latch, label='The still before, at the test ISO class')
        for graininess, expected in ((0, 8_337_760), (3, 16_675_520)):
            for self.latched in (None, *range(10)):
                with self.subTest(graininess=graininess, previous_iso_class=self.latched):
                    self.settings(graininess, 0)
                    self.assertEqual(self.f.call(s['jpeg_current_output_allocation'], (0, 1, 1)), expected)

    def test_a_grain_shot_raises_its_acceptance_bound_and_retry_target(self):
        self.settings(2, 0)
        self.request_fields(desired=4_000_000, bound=3_000_000)
        self.assertEqual(self.shot(), (4_000_000, 3_360_000))
        self.assertEqual(self.targets[-1], 3_192_000, '95% of the raised bound')
        self.request_fields(desired=4_000_000, bound=3_800_000)
        self.assertEqual(self.shot(), (4_000_000, 4_000_000 - 80_000), 'clamped to capacity minus 1/50')
        self.assertEqual(self.targets[-1], 3_724_000)
        self.request_fields(desired=4_000_000, bound=3_000_000)
        self.f.call(self.s['film_grain_begin_submit'], (self.request,))
        self.assertEqual(self.submitted[-1], (4_000_000, 3_000_000), 'a retry submit is not raised again')
        self.assertEqual(self.targets[-1], 2_850_000)

    def test_a_refused_plane_keeps_the_stock_bound(self):
        self.settings(2, 0)
        self.plane_result = 0
        self.request_fields()
        self.assertEqual(self.shot(), (4_000_000, 3_000_000))

    def test_continuous_drive_grains_every_frame(self):
        self.settings(2, 0)
        self.set_drive(CONTINUOUS_DRIVE)
        for frame in range(1, 4):
            self.request_fields()
            self.assertEqual(self.shot(), (4_000_000, 3_360_000))
            self.assertEqual(len(self.runs), frame)
            self.assertEqual(self.f.get(self.s['film_grain_last_skipped']), 0)

    def test_a_begin_without_a_start_or_with_other_requests_does_nothing(self):
        self.settings(2, 0)
        self.request_fields()
        self.shot(arm=False)
        for fields in (dict(kind=2), dict(synchronized=0), dict(width=WIDTH + 32), dict(width=4085),
                       dict(height=HEIGHT + 8), dict(pitch=WIDTH * 2 - 8), dict(plane=PLANE + 4),
                       dict(plane=PLANE + 8), dict(plane=0)):
            with self.subTest(**fields):
                self.request_fields(**fields)
                self.shot()
        self.assertEqual(self.runs, [])

    def test_every_source_rectangle_is_grained(self):
        """The source image_warp reads (emulator probe, halation-setting.md
        "Sources"): RAW+JPEG's plane 16 bytes into a cache line, aspect crops,
        native 16:9 and 1:1 windows of the plane, M and S scaling."""
        self.settings(2, 0)
        sources = {
            'FINE+RAW 3:2': dict(plane=PLANE + 0x30),
            '65:24': dict(plane=PLANE + 728 * PITCH, height=1808),
            '5:4': dict(plane=PLANE + 408 * 2, width=4080),
            '16:9': dict(scale=(0x1000, 4087), destination=(WIDTH, 2760)),
            '1:1': dict(destination=(3264, 3264)),
            'M 3:2': dict(scale=(5803, 5803), destination=(3456, 2304)),
            'S 65:24': dict(plane=PLANE + 724 * PITCH, height=1816, scale=(8036, 8036), destination=(2496, 920)),
        }
        for name, fields in sources.items():
            with self.subTest(name):
                self.request_fields(**fields)
                self.shot()
                plane, pitch, width, height = self.runs[-1][:4]
                self.assertEqual((plane, pitch, width, height),
                                 (fields.get('plane', PLANE) & ~UNCACHED_ALIAS, PITCH,
                                  fields.get('width', WIDTH), fields.get('height', HEIGHT)))
        self.assertEqual(len(self.runs), len(sources))

    def jpeg_of_the_same_capture(self, **fields):
        """The JPEG's start and begin after the RAF preview's, file counter unchanged."""
        self.request_fields(**fields)
        self.counter -= 1
        return self.shot()

    def test_raw_jpeg_grains_each_capture_once(self):
        """RAW+JPEG begins the same request twice per capture: the RAF's
        preview (1920 x 1280 from the whole plane), then the JPEG. Only the
        first is grained; the JPEG keeps the raised bound. A 65:24
        preview's source contains the JPEG's crop. The next capture of the
        same scene is grained again."""
        self.f.put(self.s['ui_input_settings'] + 0x6c, 2)      # IMAGE QUALITY RAW+JPEG (ccd_raw 2)
        self.settings(2, 0)
        self.grain = True
        for preview, jpeg in ((dict(destination=(1920, 1280), scale=(10443, 10446)), dict()),
                              (dict(plane=PLANE + 724 * PITCH, height=1816, destination=(1920, 712)),
                               dict(plane=PLANE + 728 * PITCH, height=1808))):
            for capture in range(2):
                with self.subTest(preview=preview, capture=capture):
                    self.develop()
                    runs = len(self.runs)
                    self.request_fields(**preview)
                    self.assertEqual(self.shot(), (4_000_000, 3_360_000))
                    self.assertEqual(self.f.get(self.s['film_grain_last_skipped']), 0)
                    self.assertEqual(self.jpeg_of_the_same_capture(**jpeg), (4_000_000, 3_360_000),
                                     'the JPEG keeps the raised bound')
                    self.assertEqual(len(self.runs), runs + 1, 'one grain pass per capture')
                    self.assertEqual(self.f.get(self.s['film_grain_last_skipped']), 3)

    def test_a_fresh_capture_after_a_failed_write_is_grained(self):
        """A capture whose write failed leaves the file counter; the next
        capture of the same scene into the same plane is grained."""
        self.settings(2, 0)
        self.grain = True
        self.request_fields()
        self.shot()
        self.develop()
        self.counter -= 1
        self.shot()
        self.assertEqual((len(self.runs), self.f.get(self.s['film_grain_last_skipped'])), (2, 0))

    def test_s_size_aspect_widths_are_grained(self):
        """S 4:3 and 7:6 read 4364 and 3798 source pixels (not multiples of 8)."""
        self.settings(2, 0)
        for width in (4364, 3798):
            with self.subTest(width=width):
                self.request_fields(plane=PLANE + 272, width=width, scale=(8036, 8036), destination=(2224, 1664))
                self.shot()
                self.assertEqual(self.runs[-1][2], width)
        self.assertEqual(len(self.runs), 2)

    def test_a_shot_raises_its_flag_while_the_engine_runs(self):
        self.settings(2, 0)
        self.request_fields()
        self.shot()
        self.assertEqual(self.flags_in_plane, (1, 0))
        self.assertEqual(self.f.get(self.s['film_grain_applying']), 0)


class RecipeAndPrebuildTests(FilmGrainFixture):
    GRAIN_EFFECT = 0   # enum fm_custom_setting_id FM_CUSTOM_GRAIN_EFFECT

    def current(self):
        out = self.f.h.alloc(16)
        ok = self.f.call(self.s['FM_CustomSetting_current'], (self.GRAIN_EFFECT, out))
        return ok, self.f.get(out), self.f.get(out + 4)

    def apply(self, graininess, size, persist):
        values = self.f.h.alloc(16)
        self.f.h.write(values, struct.pack('<4i', graininess, size, 0, 0))
        self.f.call(self.s['FM_CustomSetting_apply'], (self.GRAIN_EFFECT, values, persist))

    def test_recipe_values_of_every_setting(self):
        expected = {
            (0, 0): (1, 0, 0), (0, 1): (1, 0, 0),
            (1, 0): (1, 1, 0), (1, 1): (1, 1, 1),
            (2, 0): (1, 2, 0), (2, 1): (1, 2, 1),
            (3, 0): (0, 0, 0), (3, 1): (0, 0, 0),
        }
        for (graininess, size), want in expected.items():
            with self.subTest(graininess=graininess, size=size):
                self.settings(graininess, size)
                self.assertEqual(self.current(), want)

    def test_applying_recipe_values(self):
        self.settings(2, 1)
        # The section's own load builds the template (STRONG LARGE, X100VI); only the previews below may not.
        self.prebuilds.clear()
        for (graininess, size), want in {(1, 0): (1, 0), (2, 1): (2, 1), (1, 1): (1, 1)}.items():
            self.apply(graininess, size, 0)
            self.assertEqual((self.f.get(self.s['film_grain_graininess']), self.f.get(self.s['film_grain_size'])), want)
        self.apply(0, 0, 0)
        self.assertEqual((self.f.get(self.s['film_grain_graininess']), self.f.get(self.s['film_grain_size'])), (0, 0),
                         'Off is Off / Small: LARGE does not carry over into a later GRAIN EFFECT ON')
        self.assertEqual((self.saves, self.prebuilds), ([], []), 'previews neither save nor build')
        self.apply(4, 0, 1)
        self.assertEqual(self.f.get(self.s['film_grain_graininess']), 0, 'out-of-range values are ignored')
        self.apply(2, 0, 1)
        self.assertEqual(self.saves, [self.s['film_grain_settings']])
        self.assertEqual(self.prebuilds[-1][4:6], (ENGINE_STRENGTH[0][2], ENGINE_SIZE[0]))
        self.apply(3, 1, 0)     # a recipe's auto
        self.assertEqual((self.f.get(self.s['film_grain_graininess']), self.f.get(self.s['film_grain_size'])), (3, 1))

    def test_snapshot_restores_values_without_a_recipe_form(self):
        self.settings(2, 1)
        snapshot = self.f.call(self.s['film_grain_custom_snapshot'], ())
        self.apply(2, 1, 0)
        self.f.call(self.s['film_grain_custom_restore'], (snapshot,))
        self.assertEqual((self.f.get(self.s['film_grain_graininess']), self.f.get(self.s['film_grain_size'])), (2, 1))
        self.assertEqual(self.saves, [])

    def test_prebuild_waits_for_pending_shots_and_skips_off(self):
        self.apply(0, 0, 1)
        self.assertEqual(self.prebuilds, [], 'OFF builds nothing')
        self.request_fields()
        self.arm()
        self.apply(1, 1, 1)
        self.assertEqual(self.prebuilds, [], 'an armed shot builds what it needs itself')
        self.shot(arm=False)
        self.apply(1, 1, 1)
        self.assertEqual(self.prebuilds[-1][4:6], (ENGINE_STRENGTH[1][1], ENGINE_SIZE[1]))
        self.assertEqual(self.flags_in_prebuild, (0, 1))
        self.assertEqual(self.f.get(self.s['film_grain_building']), 0)


class MenuPlacementTests(FilmGrainFixture):
    """GRAIN EFFECT after FILM SIMULATION, COLOR CHROME after SHADOW TONE,
    and the GRAIN EFFECT page's rows and value."""
    FILM_SIMULATION, SHADOW_TONE = 0x16, 0x1e
    STOCK_ROWS = 33

    def rows(self, table, count):
        return list(struct.iter_unpack('<2I', self.f.h.read(table, 8 * count)))

    def test_grain_effect_follows_film_simulation(self):
        s = self.s
        grain_effect = self.menu['film_grain_effect_item']['key']
        color_chrome = self.menu['color_chrome_item']['key']
        expected = [key for key, _ in self.rows(s['ui_shooting_menu_children'], self.STOCK_ROWS)]
        expected.insert(expected.index(self.FILM_SIMULATION) + 1, grain_effect)
        expected.insert(expected.index(self.SHADOW_TONE) + 1, color_chrome)
        self.f.call(s['x70_menu_shooting_init'], ())
        self.assertEqual(self.f.get(s['x70_menu_status']), 0)
        rows = self.rows(s['x70_menu_shooting_children'], self.shooting_children_size // 8)
        end = next((index for index, (key, _) in enumerate(rows) if key == END_KEY), None)
        self.assertIsNotNone(end, 'SHOOTING MENU terminates within the compiled table')
        self.assertEqual(rows[end], (END_KEY, 0))
        keys = [key for key, _ in rows[:end]]
        # Other mods can add rows and replace stock nodes. The original keys
        # and both mod rows still follow their stock order and anchors.
        placement_keys = set(expected)
        self.assertEqual([key for key in keys if key in placement_keys], expected)
        node = s['ui_shooting_menu_node']
        items = [self.f.call(s['x70_menu_row_item'], (node, row)) for row in range(end)]
        for key, name in ((grain_effect, 'film_grain_effect_item'), (color_chrome, 'color_chrome_item')):
            self.assertEqual(items[keys.index(key)], s[name])
            self.assertEqual(items.count(s[name]), 1)
        for child in ('film_grain_graininess_item', 'film_grain_size_item'):
            self.assertNotIn(s[child], items, 'GRAININESS and SIZE are rows of the GRAIN EFFECT page')

    def test_page_rows_are_graininess_then_size(self):
        s = self.s
        self.f.call(s['x70_menu_shooting_init'], ())
        self.assertEqual(self.f.get(s['x70_menu_status']), 0)
        page = self.f.call(s['x70_menu_item_node'], (s['film_grain_effect_item'],))
        self.assertTrue(page)
        children = self.f.get(page + 0x18)
        self.assertEqual([self.f.call(s['x70_menu_row_item'], (page, row)) for row in range(2)],
                         [s['film_grain_graininess_item'], s['film_grain_size_item']])
        self.assertEqual(self.rows(children, 3)[2][0], END_KEY)

    def test_shooting_list_shows_the_effect_value_not_a_row_label(self):
        s = self.s
        self.f.call(s['x70_menu_shooting_init'], ())
        passed = []
        self.f.h.stub(s['ui_menu_read_child_record_word'], lambda c: passed.append(c.arg(1)) or 0x1234,
                      label='Stock record lookup: other rows')
        effect = self.f.call(s['x70_menu_item_setting'], (s['film_grain_effect_item'],))
        graininess = self.f.call(s['x70_menu_item_setting'], (s['film_grain_graininess_item'],))
        for word in (0, 1):
            value = self.f.call(s['x70_menu_list_value_resource'], (0, effect, 0, word))
            self.assertEqual(value, self.f.call(s['x70_menu_item_value_resource'], (s['film_grain_effect_item'],)))
            self.assertNotEqual(value, 0x1234)
        self.assertEqual(passed, [])
        self.assertEqual(self.f.call(s['x70_menu_list_value_resource'], (0, graininess, 0, 0)), 0x1234)
        self.assertEqual(passed, [graininess])

    def rendered_value(self):
        """The GRAIN EFFECT value text, as its declared page writes it. A
        runtime build links no declared menu tables, so the text function is
        only there in an image build."""
        if 'FilmGrain_effectText' not in self.s:
            self.skipTest('a runtime build links no menu tables')
        layout = struct.Struct('<I48s')            # struct FM_Text: resource, utf8[48]
        text = self.f.h.alloc(layout.size)
        self.f.call(self.s['FilmGrain_effectText'], (text,))
        resource, utf8 = layout.unpack(self.f.h.read(text, layout.size))
        self.assertEqual(resource, 0)
        return utf8[:utf8.index(0)].decode()

    def test_grain_effect_reads_off_on_or_auto(self):
        self.f.call(self.s['x70_menu_shooting_init'], ())
        for r in range(4):
            for z in range(2):
                with self.subTest(graininess=r, size=z):
                    self.settings(r, z)
                    self.assertEqual(self.rendered_value(), ('OFF', 'ON', 'ON', 'AUTO')[r])


class SettingsFileTests(FilmGrainFixture):
    """The grain section of FUJIMOD/SETTINGS.JSN."""

    def decode(self, text):
        data = text.encode()
        address = self.f.h.alloc(len(data) + 1, data=data + b'\0')
        result = self.f.call(self.s['grain_decode'], (address, len(data)))
        return result - (1 << 32) if result >= 1 << 31 else result, \
            (self.f.get(self.s['film_grain_graininess']), self.f.get(self.s['film_grain_size']))

    def test_current_names(self):
        for text, want in {'{}': (0, 0), '{"roughness": "weak"}': (1, 0),
                           '{"roughness": "strong", "size": "large"}': (2, 1),
                           '{"roughness": "weak", "size": "small"}': (1, 0),
                           '{"roughness": "auto", "size": "large"}': (3, 1)}.items():
            with self.subTest(text=text):
                self.settings(2, 1)
                self.assertEqual(self.decode(text), (1, want))

    def test_retired_values_are_refused_and_keep_the_settings(self):
        # MEDIUM graininess and size, and the strength and size names of the first section format.
        for text in ('{"roughness": "medium"}', '{"size": "medium"}', '{"roughness": "medium", "size": "medium"}',
                     '{"strength": "Light"}', '{"strength": "Medium", "size": "Large"}',
                     '{"strength": "Heavy", "size": "Medium"}', '{"size": "Large"}'):
            with self.subTest(text=text):
                self.settings(2, 1)
                self.assertEqual(self.decode(text), (-22, (2, 1)))

    def test_other_content_is_refused_and_keeps_the_settings(self):
        for text in ('{"roughness": "Light"}', '{"roughness": "Weak"}', '{"strength": "Heavy", "extra": 1}',
                     '{"roughness": "strong", "extra": 1}', '{"size": "Huge"}', '[]'):
            with self.subTest(text=text):
                self.settings(2, 1)
                self.assertEqual(self.decode(text), (-22, (2, 1)))

    def test_saves_use_the_current_names(self):
        writer, out = self.f.h.alloc(36), self.f.h.alloc(128)
        # struct x70_json_writer: out, capacity, length, error, pretty, depth, ...
        self.f.h.write(writer, struct.pack('<9I', out, 128, 0, 0, 0, 0, 0, 0, 0))
        # The writer omits values equal to the schema defaults (roughness Off, size Small).
        cases = {(2, 1): {'roughness': 'strong', 'size': 'large'},
                 (3, 0): {'roughness': 'auto'}}
        for (graininess, size), want in cases.items():
            with self.subTest(graininess=graininess, size=size):
                self.f.h.write(writer, struct.pack('<9I', out, 128, 0, 0, 0, 0, 0, 0, 0))
                self.settings(graininess, size)
                self.assertGreaterEqual(self.f.call(self.s['grain_encode'], (writer,)), 0)
                length = self.f.call(self.s['x70_json_finish'], (writer,))
                self.assertEqual(json.loads(self.f.h.read(out, length)), want)


ACROS_BUILD = (('film-grain', 'film-sims', 'film-editor'), 'image')


@modtest.declared(*ACROS_BUILD, in_place=False)
class MonochromeAfterAcros(unittest.TestCase):
    """The still latch on a build with film-sims, whose built-in films (ACROS) are registered at boot."""
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.request_build(*ACROS_BUILD, in_place=False)
        cls.symbols = modtest.mod.build.read_symbols('app')
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols.update({s.name: s['st_value'] for s in
                ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})

    def setUp(self):
        self.f = NativeFixture(self.build, extra_sections=('overlay4a', 'overlay4b'))

    def test_monochrome_after_acros_gets_no_acros_grain(self):
        """MONOCHROME and SEPIA return from scan_compute_base_coefficients before its chroma lookup, so the still
        latch is written at the builder's entry (film_still_thunk at +0x10): a MONOCHROME development after an ACROS
        one must not keep ACROS's pass, which would add ACROS's built-in ISO grain (x100vi-stage-audit 7)."""
        s, h = self.symbols, self.f.h
        acros, monochrome = 20, 7                           # lib/films identity: Acros, Monochrome STD
        out = h.alloc(16)

        stage = h.alloc(0x4000)

        h.stub(s['record_import_scan_stage_configuration'], 0, label='Stock import: the test fills the options')

        def developing(options):                            # film_still_import names the stage it imports
            self.f.call(s['film_still_import'], (stage, options, 0, 0, 0))

        def encoded():
            filed = self.f.call(s['film_still_encode'], (stage,))
            self.assertNotEqual(filed, 0)
            values = record(h, filed)
            return [values[name] for name in ('film', 'detail', 'iso_class', 'noise_reduction')]
        first = h.alloc(0x400)                              # an ACROS still: its pass carries ACROS
        self.f.call(s['film_translate_filter'], (first + 0x114, acros))
        for offset, value in ((0x104, 1), (0xf4, 1), (0x198, 2)):     # a plain still (0x108, 0xe8, 0xec 0)
            self.f.put(first + offset, value)
        developing(first)
        self.f.call(s['film_still_latch'], (first,))
        self.assertEqual(encoded(), [acros, 1, 1, 2])
        options, output = h.alloc(0x400), h.alloc(0x40)     # then MONOCHROME through the stock builder
        for offset, value in ((0x108, 2), (0x114, monochrome), (0xf4, 1), (0x198, 2)):
            self.f.put(options + offset, value)
        developing(options)
        self.f.call(s['scan_compute_base_coefficients'], (output, options))
        self.assertEqual(encoded(), [monochrome, 0, 1, 2])


if __name__ == '__main__':
    unittest.main()
