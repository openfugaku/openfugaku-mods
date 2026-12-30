"""lib/films/xt3 processing hooks, executed in the strict A7 routine harness.

The film-sims mod is built for xt3-511; its region is a payload over the stock images, and the
manifest's three film words (film_slot_for_stored, film_matrix_row_read, film_curve_select) are
the only patches. The harness runs the stock routines themselves from the kernel and both
application streams. Nothing is stubbed: the cfg store is a byte array at its stock base
(0x3e68000, pointer 0x15838bc), which the stock getters index by id, so the test chooses the
values the stock curve selection reads.

- No film latched: film_curve_select writes the stock registry curve (ids 0, 2, 7, 8: PROVIA,
  VELVIA, ETERNA, ACROS) to all three channels.
- Film key latched (film_slot_for_stored with stored 0, recipe 1, Bleach Bypass): the three curves
  are the recipe's 31 knots; only a profile with slot 0 and alternate-mode byte 0 takes them.
- Stored value 2 shares slot 0 with PROVIA but clears the latch.
- The matrix row: the recipe's coefficients, with stock's identity-row and scale adjustments.
- The stock __aeabi_uldivmod the target names divides like Python."""
import json
import os
from pathlib import Path
import struct
import subprocess
import sys

import pytest

HERE = Path(__file__).resolve().parent
MODS = HERE.parents[2]
ROOT = MODS.parents[1]
from decomp.mods.lib.films.xt3 import curve_registry  # noqa: E402

FIRMWARE = 'xt3-511'
TARGET = json.loads((MODS / 'targets/xt3-511.json').read_text())
SYMBOLS = {name: int(value, 16) for name, value in TARGET['symbols'].items()}
FILM_HOOKS = ('film_slot_for_stored', 'film_matrix_row_read', 'film_curve_select', 'film_chroma_build',
              'film_chroma_base_read', 'film_luma_band_build', 'film_highlight_family_get',
              'film_still_profile_slot_call')
CFGSTORE = 0x3e68000                # stock cfg store base (cfgstore_load)
CFGSTORE_SIZE = 0x10000             # ids to 0xffff
CFGSTORE_POINTER = SYMBOLS['cfgstore_base_ptr']
SEGMENTS = bytes((3, 3, 4, 5, 6, 6, 6, 7, 6, 6))
FIRST_KEY = 0x20
BLEACH_BYPASS = 1                   # recipe index; key FIRST_KEY + 1

# film_curve_select reads cfg 0xb5 (1: a film record chosen by the id at 0xf827), then
# fetches that registry record into out (out + 0xba header; knots at out, 0x3e, 0x7c).
CFG_RECORD_FLAG, CFG_RECORD_ID = 0xb5, 0xf827


@pytest.fixture(scope='module')
def read():
    try:
        return curve_registry.firmware_reader(FIRMWARE)
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))


@pytest.fixture(scope='module')
def built(tmp_path_factory, read):
    output = tmp_path_factory.mktemp('xt3-film-processing') / 'build'
    env = dict(os.environ, FUJIMOD_SHA='abcdef0', FUJIMOD_DATE='2026-01-01')
    result = subprocess.run([sys.executable, str(ROOT / 'decomp/tools/mod.py'), 'build', '--mod', 'film-sims',
                             '--target', FIRMWARE, '--out', str(output)], env=env, capture_output=True, text=True)
    if result.returncode:
        pytest.fail(result.stdout + result.stderr)
    manifest = json.loads((output / 'manifest.json').read_text())
    regions = [(int(r['address'], 16), bytearray((output / r['file']).read_bytes()))
               for r in manifest['regions'] if r['name'] in ('located-0', 'located-0-data')]
    words = {int(w['address'], 16): w for w in manifest['words']}
    return dict(manifest=manifest, regions=regions,
                symbols={k: int(v, 16) for k, v in manifest['symbols'].items()},
                local_symbols=local_symbols(output / 'mods.elf', ('bracket1', 'bracket2', 'bracket3')),
                recipe_size=recipe_size(output / 'mods.elf'),
                words=[w for w in words.values() if int(w['address'], 16) in {SYMBOLS[h] for h in FILM_HOOKS}],
                text=text_range(output / 'mods.elf'))


def local_symbols(path, names):
    from elftools.elf.elffile import ELFFile
    wanted = set(names)
    found = {}
    with open(path, 'rb') as stream:
        symtab = ELFFile(stream).get_section_by_name('.symtab')
        for symbol in symtab.iter_symbols():
            if symbol.name in wanted:
                found[symbol.name] = symbol['st_value']
    missing = wanted - set(found)
    if missing:
        raise KeyError(sorted(missing))
    return found


def text_range(path):
    from elftools.elf.elffile import ELFFile
    with open(path, 'rb') as stream:
        section = ELFFile(stream).get_section_by_name('.text')
        return section['sh_addr'], section['sh_addr'] + section['sh_size']


def recipe_size(path):
    """sizeof(struct xt3_film_recipe) in the build under test: the linked array's size over its count."""
    from elftools.elf.elffile import ELFFile
    with open(path, 'rb') as stream:
        symbol, = ELFFile(stream).get_section_by_name('.symtab').get_symbol_by_name('xt3_film_recipes')
        size, remainder = divmod(symbol['st_size'], len(parse_recipes()))
    assert size and not remainder, symbol['st_size']
    return size


class Camera:
    """The three stock images and the mod region in the A7 routine harness."""

    def __init__(self, built, cfg, film_key=0, hooked=True, family=None, bracket_slots=None, ui_mode=None,
                 recipe=None):
        from tools import firmware_registry as registry
        from tools.emulator.prepare.harness import FirmwareHarness
        from emulator.boards.boot_profile import resolve_boot
        self.symbols = built['symbols']
        regions = [(base, bytearray(data)) for base, data in built['regions']]

        def place(address):
            for base, data in regions:
                if base <= address < base + len(data):
                    return data, address - base
            raise KeyError(hex(address))
        for name, value in (('film_choice_key', film_key), ('film_builtin_enabled', 1)):
            data, offset = place(self.symbols[name])
            struct.pack_into('<I', data, offset, value)
        if bracket_slots is not None:
            for index, value in enumerate(bracket_slots):
                slot_addr = built['local_symbols'][f'bracket{index + 1}']
                data, offset = place(slot_addr + 4)
                struct.pack_into('<I', data, offset, value)
        blob = bytearray(CFGSTORE_SIZE)
        for cfg_id, value in cfg.items():
            blob[cfg_id] = value
        if family is not None:              # recipe index -> Highlight/Shadow family, in the recipe data
            data, base = place(built['symbols']['xt3_film_recipes'])
            for index, value in family.items():
                data[base + index * built['recipe_size'] + 1] = value
        if recipe is not None:              # a card film's converted recipe in place of the first added film's
            data, base = place(built['symbols']['xt3_film_recipes'])
            assert len(recipe) == built['recipe_size']
            data[base:base + len(recipe)] = recipe
        patches = [(int(w['address'], 16), struct.pack('<I', int(w['new'], 16))) for w in built['words']] if hooked else []
        ram_fixture = [(CFGSTORE, bytes(blob)), (CFGSTORE_POINTER, struct.pack('<I', CFGSTORE))]
        if ui_mode is not None:
            ram_fixture.append((SYMBOLS['ui_mode'], bytes([ui_mode])))
        profile = resolve_boot(FIRMWARE, configuration_id=FIRMWARE)
        self.harness = FirmwareHarness(
            profile=profile, sections=('kernel', 'stream-00260274', 'stream-00540274'),
            payloads=[(base, bytes(data)) for base, data in regions], patches=patches,
            ram_fixture=ram_fixture)
        self.code = [(s['address'], s['address'] + s['size']) for s in self.harness.profile.sections
                     if s['name'] in ('kernel', 'stream-00260274', 'stream-00540274')] + [built['text']]

    def call(self, entry, *args, **options):
        result = self.harness.call(entry, args, allowed_code=self.code, max_instructions=200000, **options)
        assert result['failure'] is None and result['returned'], result['failure']
        return result

    def mod_word(self, name):
        return struct.unpack('<I', self.harness.read(self.symbols[name], 4))[0]

    def profile(self, slot=0, special=0, fields=None):
        address = self.harness.alloc(0x200)
        self.harness.write(address + 0x58, bytes([slot]))
        self.harness.write(address + 0x13a, bytes([special]))
        for offset, value in (fields or {}).items():
            self.harness.write(address + offset, bytes([value]))
        return address

    def curves(self, profile):
        out = self.harness.alloc(0x100)
        self.call(SYMBOLS['film_curve_select'], profile, out)
        data = self.harness.read(out, 0xc4)
        return [struct.unpack_from('<31H', data, offset) for offset in (0, 0x3e, 0x7c)], data[0xba:0xc4]

    def stock_read(self, address, size):
        return self.harness.read(address, size)

    def latch(self, stored):
        slot = self.harness.alloc(4)
        self.call(SYMBOLS['film_slot_for_stored'], slot, stored)
        return self.harness.read(slot, 1)[0]


@pytest.fixture(scope='module')
def registry_curves(read):
    return curve_registry.read_registry(read)


def parse_recipes():
    """[{key, channels, points, points2, points3}] from films.generated.c, recipe order."""
    import re
    text = (HERE / 'films.generated.c').read_text()
    body = text[text.index('= {'):]
    out = []
    for block in re.split(r'\n    /\* ', body)[1:]:
        lists = [tuple(int(v) for v in group.split(',')) for group in re.findall(r'\{ ([\d, -]+) \}', block)]
        head = re.search(r'\{ (\d+), (\d+), (\d+), (\d+),', block)
        knots = [g for g in lists if len(g) == 31]
        channels = int(head.group(4))
        out.append(dict(key=int(head.group(1)), channels=channels, points=knots[0],
                        points2=knots[1] if channels else knots[0], points3=knots[2] if channels else knots[0]))
    return out


@pytest.mark.requires_mod_image
def test_no_film_latched_the_curves_are_stock(built, registry_curves):
    for curve_id in (0, 2, 7, 8):
        camera = Camera(built, {CFG_RECORD_FLAG: 1, CFG_RECORD_ID: curve_id})
        assert camera.latch(0) == 0
        curves, header = camera.curves(camera.profile())
        stock = registry_curves[curve_id]
        assert curves == [stock.knots] * 3 and header == bytes(stock.segments), curve_id
        assert camera.mod_word('film_sims_applied') == 0


@pytest.mark.requires_mod_image
def test_the_latched_recipe_replaces_all_three_curves(built):
    recipe = parse_recipes()[BLEACH_BYPASS]
    assert recipe['key'] == FIRST_KEY + BLEACH_BYPASS and not recipe['channels']
    camera = Camera(built, {CFG_RECORD_FLAG: 1, CFG_RECORD_ID: 0}, film_key=FIRST_KEY + BLEACH_BYPASS)
    assert camera.latch(0) == 0                         # the slot stays PROVIA's
    assert camera.mod_word('film_sims_active') == BLEACH_BYPASS + 1
    curves, header = camera.curves(camera.profile())
    assert curves == [recipe['points']] * 3 and header == SEGMENTS
    assert camera.mod_word('film_sims_applied') == 1


@pytest.mark.requires_mod_image
def test_a_recipe_with_a_curve_per_channel_fills_each_channel(built):
    recipe = parse_recipes()[2]                         # Nostalgic Neg.
    assert recipe['channels']
    camera = Camera(built, {CFG_RECORD_FLAG: 1, CFG_RECORD_ID: 0}, film_key=FIRST_KEY + 2)
    camera.latch(0)
    curves, _ = camera.curves(camera.profile())
    assert curves == [recipe['points'], recipe['points2'], recipe['points3']]


@pytest.mark.requires_mod_image
def test_only_a_normal_slot_zero_profile_takes_the_recipe(built, registry_curves):
    recipe = parse_recipes()[BLEACH_BYPASS]
    camera = Camera(built, {CFG_RECORD_FLAG: 1, CFG_RECORD_ID: 7}, film_key=FIRST_KEY + BLEACH_BYPASS)
    camera.latch(0)
    stock = [registry_curves[7].knots] * 3
    assert camera.curves(camera.profile(slot=9))[0] == stock            # ETERNA's slot
    assert camera.curves(camera.profile(special=1))[0] == stock         # alternate cfg ids
    assert camera.curves(camera.profile(special=2))[0] == stock
    assert camera.curves(camera.profile())[0] == [recipe['points']] * 3


@pytest.mark.requires_mod_image
def test_stored_value_two_shares_the_slot_but_clears_the_latch(built, registry_curves):
    camera = Camera(built, {CFG_RECORD_FLAG: 1, CFG_RECORD_ID: 0}, film_key=FIRST_KEY + BLEACH_BYPASS)
    assert camera.latch(0) == 0 and camera.mod_word('film_sims_active')
    assert camera.latch(2) == 0                          # stock maps stored 2 to slot 0 as well
    assert camera.mod_word('film_sims_active') == 0
    assert camera.curves(camera.profile())[0] == [registry_curves[0].knots] * 3
    assert camera.latch(0) == 0 and camera.mod_word('film_sims_active') == BLEACH_BYPASS + 1
    assert camera.latch(0x12) == 9                       # ETERNA keeps its own slot and stock data
    assert camera.mod_word('film_sims_active') == 0


@pytest.mark.requires_mod_image
def test_the_matrix_is_the_recipes_with_stock_adjustments(built):
    recipe_matrix = (905, 89, 29, -38, 1085, -23, -78, 31, 1071)     # Bleach Bypass (films.generated.c)
    camera = Camera(built, {}, film_key=FIRST_KEY + BLEACH_BYPASS)
    camera.latch(0)

    def matrix(profile):
        out = camera.harness.alloc(32)
        camera.call(SYMBOLS['film_matrix_row_read'], out, profile)
        data = camera.harness.read(out, 20)
        return data[0], struct.unpack_from('<9h', data, 2)

    assert matrix(camera.profile())[1] == recipe_matrix
    identity = camera.profile(fields={0x4a: 0x18})
    assert matrix(identity)[1] == (1024, 0, 0, *recipe_matrix[3:])
    scaled = camera.profile(fields={0x73: 7, 0x97: 1, 0x96: 3})
    assert matrix(scaled)[1] == tuple(int(v * 400 / 100) for v in recipe_matrix)
    alternate = camera.profile(special=1)
    assert matrix(alternate)[1] != recipe_matrix

    # Strict A7 harness check of shared lib/films/xt20-brackets capture dispatch on X-T3 5.11.
    import re
    recipes_text = (HERE / 'films.generated.c').read_text()
    blocks = re.split(r'\n    /\* ', recipes_text[recipes_text.index('= {'):])[1:]
    lists3 = [tuple(int(v) for v in g.split(',')) for g in re.findall(r'\{ ([\d, -]+) \}', blocks[3])]
    reala_matrix = [g for g in lists3 if len(g) == 9][0]
    slot_call_patch = next(w for w in built['words'] if int(w['address'], 16) == SYMBOLS['film_still_profile_slot_call'])
    assert slot_call_patch['name'] == 'FM_filmBracketSlotCall'
    new_bl = int(slot_call_patch['new'], 16)
    assert new_bl >> 24 == 0xeb
    offset = new_bl & 0xffffff
    if offset & 0x800000:
        offset -= 1 << 24
    bl_target = SYMBOLS['film_still_profile_slot_call'] + 8 + offset * 4
    lo, hi = built['text']
    assert lo <= bl_target < hi

    def run_bracket(mode, drive, ordinal, stored):
        cam = Camera(built, {}, film_key=FIRST_KEY,
                     bracket_slots=(FIRST_KEY + 1, 0x7ffffffe, FIRST_KEY + 3),
                     ui_mode=mode)
        shot = cam.harness.alloc(0x3400)
        metadata = cam.harness.alloc(0x40)
        profile = cam.harness.alloc(0x200)
        cam.harness.write(metadata + 0x14, struct.pack('<I', shot + 0x3390))
        cam.harness.write(metadata + 2, bytes([drive]))
        cam.harness.write(shot + 0x2d2c, struct.pack('<H', ordinal))
        cam.harness.write(profile + 0x58, bytes([0xff]))
        cam.call(built['symbols']['FM_filmBracketProfileSlot'], profile + 0x58, stored, metadata)
        slot = cam.harness.read(profile + 0x58, 1)[0]
        active = cam.mod_word('film_sims_active')
        out = cam.harness.alloc(32)
        cam.call(SYMBOLS['film_matrix_row_read'], out, profile)
        got_matrix = struct.unpack_from('<9h', cam.harness.read(out, 20), 2)
        return slot, active, got_matrix

    stock_cam = Camera(built, {}, hooked=False)
    stock_out = stock_cam.harness.alloc(32)
    stock_cam.call(SYMBOLS['film_matrix_row_read'], stock_out, stock_cam.profile(slot=0))
    stock_provia_matrix = struct.unpack_from('<9h', stock_cam.harness.read(stock_out, 20), 2)

    assert run_bracket(3, 6, 1, 0) == (0, 2, recipe_matrix)       # Frame 1: Bleach Bypass
    assert run_bracket(3, 6, 2, 0) == (0, 0, stock_provia_matrix) # Frame 2: stock PROVIA (no live-view leak)
    assert run_bracket(3, 6, 3, 0) == (0, 4, reala_matrix)        # Frame 3: REALA ACE
    slot, active, _ = run_bracket(3, 6, 1, 3)                     # Non-PROVIA Velvia stays stock
    assert (slot, active) == (4, 0)
    slot, active, _ = run_bracket(3, 6, 3, 0x12)                  # Non-PROVIA ETERNA stays stock
    assert (slot, active) == (9, 0)
    assert run_bracket(3, 6, 0, 0) == (0, 0, stock_provia_matrix) # Ordinal 0 falls back
    assert run_bracket(3, 6, 4, 0) == (0, 0, stock_provia_matrix) # Ordinal 4 falls back
    slot, active, _ = run_bracket(3, 0, 1, 0)                     # Non-bracket still uses live view
    assert (slot, active) == (0, 1)
    slot, active, _ = run_bracket(4, 6, 1, 0)                     # PLAY mode bypasses bracket hook
    assert (slot, active) == (0, 1)


@pytest.mark.requires_mod_image
def test_stock_uldivmod_divides(built):
    camera = Camera(built, {})
    entry = SYMBOLS['__aeabi_uldivmod']
    assert entry == 0x5aec8
    for n, d in ((100, 7), (1 << 40, 12345), (0xffffffffffffffff, 3), (5, 9), (1 << 63, 1), (0x123456789abcdef0, 0x1000000001)):
        result = camera.call(entry, n & 0xffffffff, n >> 32, d & 0xffffffff, d >> 32)
        r = result['registers']
        assert (r['r1'] << 32 | r['r0'], r['r3'] << 32 | r['r2']) == divmod(n, d), (n, d)


# ---- chroma, luma bands and Highlight/Shadow family -------------------------------------------

CHROMA_SELECT_TABLE, CHROMA_ROWS = 0x2200aec, 0x2200b34
RECIPE_CHROMA = {1: (525, 640, 1, 170), 2: (1231, 1361, 138, -88)}        # store order c0..c3
FILM_KEYED = {0x57: 1}


def put16(cfg, cfg_id, value):
    cfg[cfg_id], cfg[cfg_id + 1] = value & 0xff, (value >> 8) & 0xff


CHROMA_SCALE_TABLES = (0x2200bac, 0x2200bc0, 0x2200be0)      # cfg ids of the COLOR scale bytes
CHROMA_SCALE_IDS = 0x14


def chroma_cfg(read, row, values):
    """cfg store with slot 0's chroma row number and the row's four 16-bit values (store order).
    The COLOR scale bytes read 0x40 (stock's own default is 0x80, 0x80, 0x40), so the build's
    output carries the base row."""
    cfg = {0xa448: row}                 # slot 0's row id (table 0x2200aec)
    for table in CHROMA_SCALE_TABLES:
        for i in range(CHROMA_SCALE_IDS):
            cfg[struct.unpack('<H', read(table + 2 * i, 2))[0]] = 0x40
    for k, value in enumerate(values):
        put16(cfg, 0xa3d0 + 8 * (row - 1) + 2 * k, value)
    return cfg


def chroma(camera, profile):
    """Stock's film_chroma_build over a profile: the row number it selects and the 0x200 bytes
    it fills (the base row after the profile's scale bytes; the hooks act inside this call)."""
    out = camera.harness.alloc(0x200)
    camera.harness.write(out, bytes(0x200))
    camera.call(SYMBOLS['film_chroma_build'], profile, out)
    return camera.harness.read(out, 0x200)


def stock_chroma(built, read, row_values, profile_fields):
    """What the unhooked camera builds when its cfg store holds row_values (store order c0..c3)
    as slot 0's chroma row: the oracle a recipe's chroma must reproduce."""
    camera = Camera(built, chroma_cfg(read, 3, row_values), hooked=False)
    return chroma(camera, camera.profile(fields=profile_fields))


STOCK_CHROMA = (300, -20, 50, 700)          # c0..c3 in the cfg store (sign: s13)


@pytest.mark.requires_mod_image
def test_chroma_stock_without_a_latch(built, read):
    cfg = chroma_cfg(read, 3, STOCK_CHROMA)
    camera = Camera(built, cfg)
    camera.latch(0)
    assert chroma(camera, camera.profile(fields=FILM_KEYED)) == stock_chroma(built, read, STOCK_CHROMA, FILM_KEYED)
    assert camera.mod_word('film_sims_chroma_applied') == 0


@pytest.mark.requires_mod_image
def test_chroma_latched_recipe_replaces_the_base_row(built, read):
    cfg = chroma_cfg(read, 3, STOCK_CHROMA)
    for index in (1, 2):
        camera = Camera(built, cfg, film_key=FIRST_KEY + index)
        camera.latch(0)
        c = RECIPE_CHROMA[index]
        built_row = chroma(camera, camera.profile(fields=FILM_KEYED))
        assert built_row != stock_chroma(built, read, STOCK_CHROMA, FILM_KEYED)
        # COLOR and the other scaling still run over the recipe's row: it equals the stock build
        # of a camera whose store holds the recipe's values.
        assert built_row == stock_chroma(built, read, c, FILM_KEYED)
        assert camera.mod_word('film_sims_chroma_applied') == 1
        # the recipe is consumed by the one read: a read outside a build is stock
        out = camera.harness.alloc(32)
        camera.call(SYMBOLS['film_chroma_base_read'], out, 2)
        assert struct.unpack('<4q', camera.harness.read(out, 32)) == (300, 50, 700, -20)
        assert camera.mod_word('film_sims_chroma_applied') == 1
        # a second build decides afresh
        assert chroma(camera, camera.profile(fields=FILM_KEYED)) == built_row
        assert camera.mod_word('film_sims_chroma_applied') == 2


@pytest.mark.requires_mod_image
def test_chroma_decision_follows_each_build(built, read):
    """No state outlives a build: a stock build after a recipe build, and back, stays right."""
    cfg = chroma_cfg(read, 3, STOCK_CHROMA)
    camera = Camera(built, cfg, film_key=FIRST_KEY + 1)
    camera.latch(0)
    recipe_row = stock_chroma(built, read, RECIPE_CHROMA[1], FILM_KEYED)
    stock_row = stock_chroma(built, read, STOCK_CHROMA, FILM_KEYED)
    for profile, expected in ((camera.profile(slot=9, fields=FILM_KEYED), None),
                              (camera.profile(fields=FILM_KEYED), recipe_row),
                              (camera.profile(special=1, fields=FILM_KEYED), None),
                              (camera.profile(fields=FILM_KEYED), recipe_row)):
        got = chroma(camera, profile)
        if expected is None:
            assert got != recipe_row
        else:
            assert got == expected
    assert camera.mod_word('film_sims_chroma_applied') == 2
    assert stock_row != recipe_row


@pytest.mark.requires_mod_image
def test_chroma_stays_stock_off_the_film_keyed_normal_path(built, read):
    cfg = chroma_cfg(read, 3, STOCK_CHROMA)
    put16(cfg, 0xa449, 0)
    camera = Camera(built, cfg, film_key=FIRST_KEY + 1)
    camera.latch(0)
    plain = Camera(built, cfg, hooked=False)
    for fields, kwargs in (({}, {}),                                   # stock's film-independent id
                           (FILM_KEYED, dict(slot=9)),
                           (FILM_KEYED, dict(special=1)),
                           ({0x57: 1, 0x4a: 0x17}, {})):               # shared chroma row
        assert (chroma(camera, camera.profile(fields=fields, **kwargs))
                == chroma(plain, plain.profile(fields=fields, **kwargs))), (fields, kwargs)
        assert camera.mod_word('film_sims_chroma_applied') == 0
    other = chroma(camera, camera.profile(fields={0x4b: 1}))           # the other film-keyed flag
    assert other == stock_chroma(built, read, RECIPE_CHROMA[1], {0x4b: 1})
    assert camera.mod_word('film_sims_chroma_applied') == 1


def luma(camera, profile):
    params = camera.harness.alloc(0x100)
    camera.call(SYMBOLS['film_luma_band_build'], profile, params)
    data = camera.harness.read(params, 0x80)
    return data[4], tuple(data[0x5c:0x60]), struct.unpack_from('<10h', data, 0x60)


@pytest.mark.requires_mod_image
def test_luma_bands(built):
    unhooked = Camera(built, {}, hooked=False)
    slot0_id = struct.unpack('<H', unhooked.stock_read(0x230e7fc, 2))[0]
    cfg = {slot0_id: 3}                                   # a stock preset for slot 0 (its band data reads as zero cfg bytes)
    reference = Camera(built, cfg, hooked=False)
    stock = luma(reference, reference.profile(fields=FILM_KEYED))
    assert stock[0] == 1 and stock[1] != (45, 105, 150, 212)
    plain = Camera(built, cfg)
    plain.latch(0)
    reference = Camera(built, cfg, hooked=False)
    assert luma(plain, plain.profile(fields=FILM_KEYED)) == luma(reference, reference.profile(fields=FILM_KEYED))
    assert plain.mod_word('film_sims_luma_applied') == 0
    camera = Camera(built, cfg, film_key=FIRST_KEY + BLEACH_BYPASS)
    camera.latch(0)
    enable, edges, pairs = luma(camera, camera.profile(fields=FILM_KEYED))
    assert enable == 1 and edges == (45, 105, 150, 212)
    assert pairs == (0, 256, -150, 282, 0, 220, 150, 132, 0, 256)
    assert camera.mod_word('film_sims_luma_applied') == 1
    # a recipe without luma bands switches them off
    camera = Camera(built, cfg, film_key=FIRST_KEY)
    camera.latch(0)
    assert luma(camera, camera.profile(fields=FILM_KEYED)) == (0, (0, 0, 0, 0), (0, 256) * 5)
    # off the film-keyed normal path: stock
    camera = Camera(built, cfg, film_key=FIRST_KEY + BLEACH_BYPASS)
    camera.latch(0)
    for fields, slot, special in (({}, 0, 0), ({0x57: 1, 0x7d: 1}, 0, 0), (FILM_KEYED, 9, 0), (FILM_KEYED, 0, 1)):
        reference = Camera(built, cfg, hooked=False)
        want = luma(reference, reference.profile(slot=slot, special=special, fields=fields))
        assert luma(camera, camera.profile(slot=slot, special=special, fields=fields)) == want, (fields, slot, special)
    assert camera.mod_word('film_sims_luma_applied') == 0


def family(camera, profile, index=0):
    out = camera.harness.alloc(4)
    camera.harness.write(out, bytes([0xee]))
    camera.call(SYMBOLS['film_highlight_family_get'], profile, index, out)
    return camera.harness.read(out, 1)[0]


@pytest.mark.requires_mod_image
def test_highlight_family(built):
    table = 0x2200690
    for index in (0, 1):
        cfg_id = struct.unpack('<H', Camera(built, {}).stock_read(table + 2 * (0 + 16 * index), 2))[0]
        cfg = {cfg_id: 5}
        plain = Camera(built, cfg, film_key=FIRST_KEY + 1)
        plain.latch(0)
        assert family(plain, plain.profile(), index) == 5               # recipes name no family: stock
        assert plain.mod_word('film_sims_family_applied') == 0
        named = Camera(built, cfg, film_key=FIRST_KEY + 1, family={1: 9})
        named.latch(0)
        assert family(named, named.profile(), index) == 9
        reference = Camera(built, cfg, hooked=False)
        assert family(named, named.profile(slot=9), index) == family(reference, reference.profile(slot=9), index)
        assert family(named, named.profile(special=1), index) != 9
        assert named.mod_word('film_sims_family_applied') == 1
        unlatched = Camera(built, cfg, family={1: 9})
        unlatched.latch(0)
        assert family(unlatched, unlatched.profile(), index) == 5
