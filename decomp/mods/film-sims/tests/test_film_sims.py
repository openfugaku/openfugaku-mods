#!/usr/bin/env python3
"""Native menu/settings and processing integration through FirmwareHarness.

No USB. Stock execution only in the Rust emulator; all patches, cfg/RAM
fixtures, payloads and per-call stores are recorded in ignored output.
Run: .venv/bin/python decomp/tools/mod.py test film-sims
Or: this_script --build DIR [--build DIR]
"""
import argparse
import importlib.util
import itertools
import json
from pathlib import Path
import struct
import unittest

import pytest

from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness
from tools.film_sim_recipes import Firmware, DEFAULT_ELF, film_index, filter_index

MOD = 'film-sims'
DIRECTORY = modtest.MODS/MOD
from decomp.mods.lib.tests.film_fixture import Fixture, gen, MODS as FILM_SPECS, RESULTS

BUILDS = []


from decomp.mods.lib.tests.native_ui_fixture import stock_symbols
from decomp.mods.lib.native_ui import allocation, CATALOG_ALLOCATIONS




BUILTIN_CARDS = 1   # LEICA X (card-films builtin/)
NATIVE_MODE_COUNT = 23


class FilmTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.builds = BUILDS or [modtest.shared('x70-release'), modtest.runtime('film-sims')]
        gen.generate(DIRECTORY/'out/gen', 'x70-110')
        cls.provenance = json.loads((DIRECTORY/'out/gen/film-provenance.json').read_text())
        fw = Firmware(DEFAULT_ELF)
        cls.native_modes = [fw.u32(0xab3ba4+i*4) for i in range(NATIVE_MODE_COUNT)]

    def setUp(self):
        self.addCleanup(RESULTS.clear)

    def fixtures(self):
        for build in self.builds:
            yield Fixture(build)

    def test_native_conversion_and_availability(self):
        fw = Firmware(DEFAULT_ELF)
        modes = [fw.u32(0xab3ba4+i*4) for i in range(23)]
        for f in self.fixtures():
            for selected in range(gen.FIRST, gen.FIRST+gen.PROFILE_COUNT):
                for source, target in itertools.product((0, 1, 2, 3), repeat=2):
                    code = selected if source != 2 else selected-3
                    expected = selected if target != 2 else selected-3
                    with self.subTest(build=f.build, selected=selected, source=source, target=target):
                        self.assertEqual(f.call(0x8b68bc, (0x19a, code, source, target)), expected)
                for setting in (0x19a, 0x19d, 0x19e, 0x19f):
                    for mode in modes:
                        self.assertEqual(f.call(0x8b6a20, (mode, setting, selected)),
                                         f.call(0x8b6a20, (mode, setting, 13)))
                for setting in range(0x19d, 0x1a3):
                    self.assertEqual(f.call(0x8b68bc, (setting, selected, 1, 3)), selected)
                    self.assertEqual(f.call(0x8b68bc, (setting, selected, 3, 1)), selected)
            # card-films publishes the five built-in card films at boot.
            for mode, expected in [(0x1d, len(gen.CHOICES)+gen.PROFILE_COUNT+BUILTIN_CARDS),
                                   (0x1f, len(gen.CHOICES)+gen.PROFILE_COUNT+BUILTIN_CARDS), (0x20, 1), (0x21, 0)]:
                self.assertEqual(f.call(0x9118fc, (mode, 0x19a)), expected)

    def neutral_lines(self):
        return json.loads((DIRECTORY.parent/'lib/films/descriptions.json').read_text())['films']['neutral']

    # Every picker node, profile and resource through isolated native calls;
    # each call installs and removes its guard hooks (about 10 ms).
    @pytest.mark.timeout(120)
    def test_all_native_picker_nodes_and_text(self):
        fw = Firmware(DEFAULT_ELF)
        slugs = {row['enum']: row['slug'] for row in self.provenance['picker_order']}
        icons = {row['slug']: row for row in self.provenance['ui']['film_icons']}
        for f in self.fixtures():
            order = self.picker_order()
            sd_card_first = gen.FIRST + gen.PROFILE_COUNT
            order.insert(order.index(gen.enum(gen.PROFILE_COUNT - 1)), sd_card_first + 213 - gen.USER_FIRST)
            for children, records, slots in gen.MENUS:
                for slot in slots:
                    node = slot-0x18
                    self.assertEqual(f.call(0xf5b01c, (0x39, node, 0)), len(order))
                    keys = [f.get(f.get(slot)+i*8) for i in range(len(order)+1)]
                    self.assertEqual(keys, order+[gen.END])
                    for word, role in enumerate(struct.unpack('<8I',fw.read(records,32))):
                        if role==0x3f5:
                            # Neutral has a description (descriptions.json): its
                            # native panel resource is the generated description.
                            neutral = next(d for d in self.provenance['ui']['descriptions']
                                           if d['display_lines'] == self.neutral_lines())
                            self.assertEqual(f.call(0xf5a9f0,(fw.u32(node),fw.u32(node+8),gen.enum(gen.PROFILE_COUNT-1),word)),
                                             neutral['resource'], 'Neutral must show its description panel')
                    # The node's own namespace either points at the node or
                    # its parent. Use the unmodified production root table.
                    namespace = fw.u32(node)
                    setting = fw.u32(node+8)
                    f.put(0xca6cf0, 0x1d)
                    for profile in range(gen.FIRST, gen.FIRST+gen.PROFILE_COUNT):
                        selected = profile
                        label = gen.LABELS[gen.ENUM_ORDER[profile-gen.FIRST]]
                        icon_slug = slugs[profile]
                        profile_icon = icons[icon_slug]
                        # Stock traversal of the production namespace, through
                        # the same per-choice availability call the UI uses.
                        self.assertEqual(f.call(0xf5a5fc, (namespace, setting,
                                                         order.index(selected), f.aux)), 1)
                        self.assertEqual(f.get(f.aux), selected)
                        self.assertEqual(f.get(f.aux+4), 0)
                        if fw.u32(records+5*4) == 0xff00042a:
                            self.assertEqual(f.call(0xf5a9f0, (namespace, setting, selected, 5)),
                                             profile_icon['picker'])
                        resource = f.call(0xf5a9f0, (namespace, setting, selected, 0))
                        if records == 0xa941b0:
                            self.assertEqual(resource, profile_icon['q'])
                            self.assertEqual(f.call(0x1b386e4, (resource,)), 5)
                            continue
                        if any(fw.u32(slot-0x18) == 1 for slot in slots):
                            self.assertEqual(resource, profile_icon['picker'])
                            self.assertEqual(f.call(0x1b386e4, (resource,)), 5)
                            # Popup list names remain text in word 1.
                            resource = f.call(0xf5a9f0, (namespace, setting, selected, 1))
                        self.assertGreaterEqual(resource, 0xde7)
                        self.assertEqual(f.call(0x1b386e4, (resource,)), 1)
                        text = f.call(0x1b38748, (resource, 0))
                        codes = struct.unpack('<28H', f.h.read(text, 56))
                        name = ''.join(chr(v-0xe100) for v in codes if v)
                        self.assertEqual(name, label)
                        # Verify actual stock text encoding for every label.
                        f.h.write(f.aux, name.encode('ascii')+b'\0')
                        f.h.write(f.aux+0x40, bytes(56))
                        f.call(0x1b3784c, (f.aux, f.aux+0x40))
                        self.assertEqual(f.h.read(text, 56), f.h.read(f.aux+0x40, 56))
                    # Only shooting parent word 0 changes; picker names stay stock.
                    published = f.get(slot+4)
                    for row, value in enumerate(gen.CHOICES):
                        at = order.index(value)       # published order, LEICA X included
                        expected = bytearray(fw.read(records+row*32, 32))
                        if any(fw.u32(slot-0x18) == 1 for slot in slots):
                            icon = fw.u32(gen.MENUS[1][1] + row*32 + 20)
                            struct.pack_into('<I', expected, 0, icon)
                        self.assertEqual(f.h.read(published+at*32, 32), expected, value)
            first, last = self.provenance['resource_range']
            descriptions = {d['resource']: d for d in self.provenance['ui']['descriptions']}
            gen_h = (DIRECTORY/'out/gen/film_gen.h').read_text()
            consts = {l.split()[1]: int(l.split()[2].rstrip('u'), 0) for l in gen_h.splitlines()
                      if l.startswith('#define FILM_') and len(l.split()) == 3}
            card_descriptions = range(consts['FILM_USER_DESCRIPTION_FIRST'],
                                      consts['FILM_USER_DESCRIPTION_FIRST']+consts['FILM_USER_CAPACITY'])
            for resource in range(first, last+1):
                for entry, expected in [(0x1b3cdb8, 30), (0x1b3ce38, 36),
                                        (0x1b3ceb8, 48), (0x1b3d150, 50),
                                        (0x1b3d274, 0)]:
                    self.assertEqual(f.call(entry, (resource, 0, 1)), expected)
                if resource in card_descriptions:
                    continue    # card film captions (the built-ins at boot): card-films tests
                count = len(descriptions[resource]['display_lines']) if resource in descriptions else 1
                for entry in (0x1b3cf38, 0x1b3cf80):
                    self.assertEqual(f.call(entry, (resource,)), count)
            # Previously supplied supplementary resources survive relocation.
            for resource in range(0xde0, 0xde7):
                text = f.call(0x1b3d2d8, (resource, 0))
                self.assertEqual(f.h.read(text, 56), fw.read(0x371f58+(resource-0xde0)*66, 56))
            for resource in range(first, last+1):
                # Native coordinate lookup pair, including its max-1 bound.
                f.call(0x1b3cd70, (resource, f.aux, f.aux+2))
                if resource in descriptions or resource in card_descriptions:
                    self.assertEqual(f.h.read(f.aux, 4), fw.read(0x130000+0x3f5*10, 4))
                    continue
                text = f.call(0x1b3d2d8, (resource, 0))
                self.assertEqual(f.h.read(f.aux, 4), f.h.read(text+56, 4))

    def picker_order(self):
        return [row['enum'] for row in self.provenance['picker_order']]

    def test_picker_order_keeps_enums_and_puts_monochrome_last(self):
        order = self.picker_order()
        self.assertEqual(sorted(order), sorted(gen.CHOICES + list(range(gen.FIRST, gen.FIRST+gen.PROFILE_COUNT))))
        slugs = [row['slug'] for row in self.provenance['picker_order']]
        self.assertEqual(slugs[-5:], ['monochrome', 'mono-ye', 'mono-r', 'mono-g', 'sepia'])
        self.assertEqual(dict(zip(slugs, order))['classic-neg'], 15)

    def test_original_icons_and_profile_descriptions(self):
        stock = Fixture()
        for f in self.fixtures():
            for icon in self.provenance['ui']['icons']:
                resource = icon['resource']
                self.assertEqual(f.call(0x1b386e4, (resource,)), 5)
                for entry, field in [(0x1b3d340, 'width'), (0x1b3d39c, 'height')]:
                    self.assertEqual(f.call(entry, (resource,)), icon[field])
                self.assertEqual(f.call(0x1b3d3f8, (resource,)), 1)
                blob = f.call(0x1b38748, (resource, 0))
                self.assertEqual(blob, f.call(0x1b3d454, (resource,)))
                self.assertEqual(modtest.sha256(f.h.read(blob, icon['size'])), icon['sha256'])
            # Both sides of the main/special catalog boundary retain all four
            # getter results. The key beyond the shared catalog stays invalid.
            for resource in (0xff000000, 0xff00044a, 0xff0006fd, 0xff0006fe):
                for entry in (0x1b386e4, 0x1b3d340, 0x1b3d39c, 0x1b3d3f8, 0x1b3d454):
                    self.assertEqual(f.call(entry, (resource,)), stock.call(entry, (resource,)))
            first_past = max(allocation(owner)[1] + allocation(owner)[3]
                             for owner in CATALOG_ALLOCATIONS)
            self.assertEqual(f.call(0x1b386e4, (first_past,)), 0)
            table = json.loads((DIRECTORY.parent/'lib/films/descriptions.json').read_text())['films']
            slugs = gen.X100VI_SLUGS + [gen.NEUTRAL_SLUG]
            for index, description in enumerate(self.provenance['ui']['descriptions']):
                resource = description['resource']
                expected = table[slugs[index]]
                self.assertEqual(description['display_lines'], expected)
                self.assertTrue(1 <= len(expected) <= 3)
                for line, text in enumerate(expected):
                    self.assertLessEqual(len(text), 22, text)
                    pointer = f.call(0x1b38748, (resource, line))
                    size = 2*(len(text)+1)
                    values = struct.unpack(f'<{size//2}H', f.h.read(pointer, size))
                    # Plain Unicode as stock text: the proportional help font.
                    self.assertEqual(values, tuple([ord(ch) for ch in text]+[0]))
                self.assertEqual(f.call(0x1b3d2d8, (resource, len(expected))), 0)

    def _check_full_native_ui_availability_and_setting_query(self, build_index, mode_indices):
        stock = Fixture()
        f = Fixture(self.builds[build_index])
        for mode_index, srauto in itertools.product(mode_indices, (0, 1)):
            mode = self.native_modes[mode_index]
            for fixture in (stock, f):
                fixture.put(0xca6cf0, mode)
                fixture.put(0xca6cf0+0xc, srauto)
            with self.subTest(build=f.build, mode=mode, srauto=srauto):
                for selected in range(14):
                    self.assertEqual(f.call(0x1087430, (0x19a, selected)),
                                     stock.call(0x1087430, (0x19a, selected)))
                expected = f.call(0x1087430, (0x19a, 13))
                for selected in range(gen.FIRST, gen.FIRST+gen.PROFILE_COUNT):
                    self.assertEqual(f.call(0x1087430, (0x19a, selected)), expected)
                # Both native callers still query the setting, rather than
                # accidentally querying ETERNA. The setting-level sentinel
                # itself follows exactly the original stock branch.
                self.assertEqual(f.call(0x1087430, (0x19a, gen.FIRST+gen.PROFILE_COUNT)),
                                 stock.call(0x1087430, (0x19a, 14)))
                for args in ((5, 0x16), (0x276, 5)):
                    self.assertEqual(f.call(0x1087430, args),
                                     stock.call(0x1087430, args))

    def test_native_storage_roundtrips(self):
        for f in self.fixtures():
            for selected, image, custom in itertools.product(
                    range(gen.FIRST, gen.FIRST+gen.PROFILE_COUNT), range(2), range(8)):
                with self.subTest(build=f.build, selected=selected, image=image, custom=custom):
                    self.assertEqual(f.call(0x8aabb4, (0x19a, selected, image, custom)), 1)
                    self.assertEqual(f.call(0x8a40dc, (0x19a, image, 0, custom)), selected)
                    offset = 0xd9 if custom == 7 else 0xf04+custom*0x100+0x26
                    self.assertEqual(f.h.read(0xc9bef0+image*0x170c+offset, 1), bytes([selected]))
            for setting, selected, image in itertools.product(
                    range(0x19d, 0x1a3), range(gen.FIRST, gen.FIRST+gen.PROFILE_COUNT), range(2)):
                self.assertEqual(f.call(0x8aabb4, (setting, selected, image, 7)), 1)
                self.assertEqual(f.call(0x8a40dc, (setting, image, 0, 7)), selected)
            settings = f.h.alloc(0x100)
            f.put(settings+0x60, 1)  # Unrestricted stock compatibility context.
            for selected in range(gen.FIRST, gen.FIRST+gen.PROFILE_COUNT):
                f.put(settings+0x18, selected)
                self.assertEqual(f.call(0x8a22d0, (settings, 0, 0)), selected)

    def test_native_compatibility_resolver_and_weight_records(self):
        stock = Fixture()
        settings = stock.h.alloc(0x11c)
        for f in self.fixtures():
            changed = f.h.alloc(0x11c)
            for mode, auto, drive in itertools.product((0, 4, 0x1d, 0x20, 0x2c),
                                                       (0, 1), (0, 6)):
                for selected in range(gen.FIRST, gen.FIRST+gen.PROFILE_COUNT):
                    for fixture, buffer, film in ((stock, settings, 13), (f, changed, selected)):
                        fixture.h.write(buffer, bytes(0x11c))
                        for offset, value in ((0, mode), (0x60, auto), (0x74, drive), (0x18, film)):
                            fixture.put(buffer+offset, value)
                        fixture.h.write(fixture.aux, bytes(12))
                    original = stock.call(0x8a22d0, (settings, stock.aux, 3))
                    result = f.call(0x8a22d0, (changed, f.aux, 3))
                    self.assertEqual(result, selected if original == 13 else original)
                    self.assertEqual(f.h.read(f.aux, 12), stock.h.read(stock.aux, 12))
                    self.assertEqual(f.get(changed+0x18), selected)

    def test_native_selection_reapplication(self):
        fw = Firmware(DEFAULT_ELF)
        modes = [fw.u32(0xab3ba4+i*4) for i in range(23)]
        for f in self.fixtures():
            for selected in range(gen.FIRST, gen.FIRST+gen.PROFILE_COUNT):
                for mode in modes:
                    if not f.call(0x8b6a20, (mode, 0x19a, selected)) or mode == 0x20:
                        continue
                    f.call(0x8aabb4, (0x19a, selected, 0, 7))
                    f.put(0xca6cf0, mode)     # ui_input_settings.record_mode
                    f.put(0xccd6ac, selected) # saved native fsim candidate
                    f.call(0x90f668, (mode,))
                    self.assertEqual(f.get(0xca6cf0+0x8c), selected)

    def test_translators_latch_each_context_and_clear_on_old_selection(self):
        for f in self.fixtures():
            selections = {value: value for value in range(gen.FIRST, gen.FIRST+gen.PROFILE_COUNT)}
            contexts = {selected: f.h.alloc(0x400) for selected in selections}
            for selected, dev in contexts.items():
                f.call(0x10a6b0c, (dev, selected))
                self.assertEqual(f.get(dev+0x108), 0)
                self.assertEqual(f.get(dev+0x114), selections[selected])
                f.call(0x10a65c8, (dev, selected))
            for selected, dev in contexts.items():
                self.assertEqual(f.get(dev+0x114), selections[selected])
                f.call(0x10a6b0c, (dev, 0))
                self.assertEqual(f.get(dev+0x114), 0)
            for selected in range(14):
                f.options(selected)
                self.assertEqual(f.get(f.dev+0x108), film_index(selected))
                self.assertEqual(f.get(f.dev+0x114), filter_index(selected))

    def test_metadata_distinguishes_approximations(self):
        stock = Fixture()
        for f in self.fixtures():
            capture = f.h.alloc(0x700)
            original_capture = stock.h.alloc(0x700)
            for mode, selected in itertools.product(range(0x2e), range(gen.FIRST+gen.PROFILE_COUNT)):
                f.put(capture+0x4b8, mode)
                f.put(capture+0x50c, selected)
                stock.put(original_capture+0x4b8, mode)
                stock.put(original_capture+0x50c, selected)
                original = stock.call(0x11c9000, (original_capture,))
                expected = 0xf100+selected-14 if selected >= 14 and original == 0 else original
                f.call(0x11c9120, (capture, f.aux))
                self.assertEqual(f.h.read(f.aux+0xf4, 2), struct.pack('<H', expected))

    def test_modern_processing_inputs_and_both_adapters(self):
        for f in self.fixtures():
            scales = {}
            for profile in self.provenance['profiles']:
                selected = profile['enum']
                for cs in (0, 1):
                    f.options(selected, o10c=cs)
                    matrix, chroma, luma, curve = f.processing()
                    self.assertEqual(matrix[0], 1)
                    self.assertEqual(list(struct.unpack('<9h', matrix[2:])), profile['matrix'])
                    expected_chroma = tuple(profile['chroma'][i] for i in (0, 3, 1, 2))
                    still = struct.unpack('<4h', chroma[2:])
                    self.assertEqual(still, expected_chroma)
                    # Live view: the recipe's chroma times the builder's stock scale,
                    # the same scale for every mod film (stock lookup values would not fit).
                    live = struct.unpack('<4h', f.live_chroma[2:])
                    if not any(expected_chroma):     # monochrome (ACROS): no chroma in either path
                        self.assertEqual(live, expected_chroma)
                    else:
                        scale = scales.setdefault(cs, live[0] / expected_chroma[0])
                        for a, b in zip(live, expected_chroma):
                            self.assertLessEqual(abs(a - b*scale), 2 + abs(b)*0.002, (profile['slug'] if 'slug' in profile else selected, live, still))
                    self.assertEqual(list(luma[:4]), profile['bounds'])
                    self.assertEqual(list(struct.unpack('<10h', luma[4:])),
                                     [v for pair in zip(profile['corrections'], profile['gains']) for v in pair])
                    self.assertEqual(list(curve[:9]), profile['segments'])
                    self.assertEqual(list(struct.unpack('<28H', curve[9:65])), profile['points'])
                    # Alternative curve ABI, including fifth stack argument.
                    f.call(0x109ad78, (f.dev, f.out, f.out+0x20, f.aux, f.aux+2))
                    self.assertEqual(list(f.h.read(f.out, 9)), profile['segments'])
                    self.assertEqual(list(struct.unpack('<28H', f.h.read(f.out+0x20, 56))), profile['points'])
                    # Aggregate serializer reaches the other luma-band hook.
                    f.put(f.dev+15*4, 1)
                    f.call(0x1095288, (f.dev, f.out))
                    self.assertEqual(f.h.read(f.out+0xf24+0x5c, 24), luma)

    def _check_stock_films_are_unchanged(self, build_index, selected):
        stock = Fixture()
        f = Fixture(self.builds[build_index])
        baseline = {}
        for cs, dr, level in itertools.product((0, 1), (0, 1, 2, 4), (0, 2, 4)):
            with self.subTest(build=f.build, selected=selected, cs=cs, dr=dr, level=level):
                fields = dict(o10c=cs, o140=dr, o118=level, ofc=level, o100=4-level)
                key = selected, cs, dr, level
                if key not in baseline:
                    stock.options(selected, **fields)
                    baseline[key] = stock.processing()
                f.options(selected, **fields)
                self.assertEqual(f.processing(), baseline[key])

    def test_modern_film_scalar_controls_are_unchanged(self):
        # PROVIA's oracle depends only on the scalar controls shared by the profiles.
        stock = Fixture()
        baseline = {}
        serialize = stock_symbols()['scan_compute_configuration_parts']

        def controls(f):
            f.call(serialize, (f.dev, f.out))
            return f.h.read(f.out+0x82, 4), f.h.read(f.dev+0x1cc, 4)

        for f in self.fixtures():
            for selected, dr, level, mode in itertools.product(
                    range(gen.FIRST, gen.FIRST+gen.PROFILE_COUNT), (0, 1, 2, 4),
                    (0, 2, 4), (0, 1, 2, 3, 4)):
                fields = dict(o140=dr, o118=level, ofc=level, o100=4-level, oe4=mode)
                key = dr, level, mode
                if key not in baseline:
                    stock.options(0, **fields)
                    baseline[key] = controls(stock)
                f.options(selected, **fields)
                self.assertEqual(controls(f), baseline[key], (selected, dr, level, mode))

    def test_acros_detail(self):
        """Aggregate serializer: ACROS films get the X100VI ACROS detail kernel
        and curve and 10/24 of the detail gain; PROVIA stays stock."""
        def serialize(fixture, selected):
            fixture.options(selected, o84=2)
            fixture.h.write(fixture.out, bytes(0x2400))
            fixture.call(0x1095288, (fixture.dev, fixture.out))
            rec = fixture.out+0xfd8
            return (struct.unpack('<10h', fixture.h.read(rec+2, 20)), fixture.h.read(rec+0x1d, 8),
                    fixture.h.read(rec+0x25, 1)[0])
        stock = Fixture()
        stock_gain = serialize(stock, 0)[2]
        self.assertGreater(stock_gain, 0)
        acros = [row['enum'] for row in self.provenance['profiles'] if row['name'].startswith('ACROS')]
        self.assertEqual(len(acros), 4)
        for f in self.fixtures():
            self.assertEqual(serialize(f, 0), serialize(stock, 0))
            for selected in acros:
                self.assertEqual(serialize(f, selected), ((256, 14, -59, -16, -11, 17, 2, 0, 0, 0),
                                                          bytes([8, 32, 128, 0, 128, 0, 0, 32]), stock_gain*10//24))

    def test_acros_noise_reduction_one_step_lower(self):
        """noise-reduction's NR import hook: ACROS films take the NR option one step below
        the menu's (option 0x198 = NR + 2, never below -2); other films keep it."""
        acros = [row['enum'] for row in self.provenance['profiles'] if row['name'].startswith('ACROS')]
        checked = 0
        for f in self.fixtures():
            names = {s['name']: s for s in f.manifest['symbols']}
            if 'noise_reduction_set_option_198' not in names:
                continue
            entry = names['noise_reduction_set_option_198']
            hook = int(entry.get('load_address', entry['address']), 16)
            for selected in [0, *acros]:
                for value in range(5):
                    f.options(selected)
                    f.call(hook, (f.dev, value))
                    want = max(value - 1, 0) if selected in acros else value
                    self.assertEqual(f.get(f.dev + 0x198), want, (selected, value))
            checked += 1
        self.assertTrue(checked, 'no build carries noise-reduction')

    def test_neutral_uses_identity_transforms_and_complete_unity_gain(self):
        profile, = (row for row in self.provenance['profiles'] if row.get('slug')=='neutral')
        self.assertEqual(profile['matrix'], [1024,0,0,0,1024,0,0,0,1024])
        self.assertEqual(profile['chroma'], [1024,0,0,1024])
        self.assertEqual(profile['corrections'], [0]*5)
        self.assertEqual(profile['gains'], [256]*5)
        for value in range(1025):
            x=value/1024
            self.assertLessEqual(abs(gen.evaluate(profile,x)-x*16383),1)
        for f in self.fixtures():
            for color_space in (0,1):
                f.options(profile['enum'],o10c=color_space)
                self.assertEqual(f.gain_table(),struct.pack('<22H',*([512]*22)))

    def test_advanced_branches_keep_stock(self):
        stock = Fixture()
        for f in self.fixtures():
            for selected, fields in itertools.product(range(gen.FIRST, gen.FIRST+gen.PROFILE_COUNT),
                    [dict(o104=0), dict(oe8=1), dict(oec=1)]):
                stock.options(0, **fields)
                f.options(selected, **fields)
                self.assertEqual(f.processing(), stock.processing())


def _register_matrix_cases(build_count):
    """Collect bounded cases for the exhaustive native UI and stock-film matrices."""
    prefixes = ('test_full_native_ui_availability_and_setting_query_',
                'test_stock_films_are_unchanged_')
    for name in tuple(vars(FilmTests)):
        if name.startswith(prefixes):
            delattr(FilmTests, name)

    build_count = build_count or 2
    labels = ('release', 'runtime') if build_count == 2 else tuple(
        f'build_{index}' for index in range(build_count))
    for build_index, label in enumerate(labels):
        for chunk_index, start in enumerate(range(0, NATIVE_MODE_COUNT, 6)):
            mode_indices = tuple(range(start, min(start+6, NATIVE_MODE_COUNT)))

            def run_native_ui_case(self, build_index=build_index, mode_indices=mode_indices):
                self._check_full_native_ui_availability_and_setting_query(build_index, mode_indices)

            run_native_ui_case.__name__ = (
                f'test_full_native_ui_availability_and_setting_query_{label}_{chunk_index:02}')
            setattr(FilmTests, run_native_ui_case.__name__, run_native_ui_case)

        for selected in range(14):
            def run_stock_films_case(self, build_index=build_index, selected=selected):
                self._check_stock_films_are_unchanged(build_index, selected)

            run_stock_films_case.__name__ = f'test_stock_films_are_unchanged_{label}_{selected:02}'
            setattr(FilmTests, run_stock_films_case.__name__, run_stock_films_case)


_register_matrix_cases(2)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, action='append', default=[])
    args = parser.parse_args()
    BUILDS = args.build
    _register_matrix_cases(len(BUILDS) or 2)
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(FilmTests)
    run = unittest.TextTestRunner(verbosity=2).run(suite)
    raise SystemExit(0 if run.wasSuccessful() else 1)
